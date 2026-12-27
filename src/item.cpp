// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2014 Ilya Zhuravlev

#include "item.h"

#include <QMutex>
#include <QRegularExpression>
#include <QRegularExpressionMatch>
#include <QString>
#include <QStringList>

#include <algorithm>
#include <array>
#include <atomic>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include "gamedata.h"
#include "itemlocation.h"
#include "modlist.h"
#include "poe/realm.h"
#include "poe/types/displaymode.h"
#include "poe/types/item.h"
#include "util/spdlog_qt.h"
#include "util/text.h"

static QString item_unique_properties(const std::optional<std::vector<poe::ItemProperty>> &props)
{
    if (!props) {
        return "";
    }
    QString result;
    for (const auto &prop : *props) {
        result += prop.name + "~";
        for (const auto &value : prop.values) {
            result += std::get<0>(value) + "~";
        }
    }
    return result;
}

// A property as the tooltip shows it.
static ItemProperty display_property(const poe::ItemProperty &prop)
{
    ItemProperty property;
    property.name = Util::WithoutMarkup(prop.name);
    property.display_mode = static_cast<int>(
        prop.displayMode.value_or(poe::DisplayMode::InsertedValues));
    for (const auto &[str, type] : prop.values) {
        property.values.emplace_back(Util::WithoutMarkup(str), type);
    }
    return property;
}

// Fix up names, remove all <<set:X>> modifiers
static QString fixup_name(const QString &name)
{
    const auto k = name.lastIndexOf(">>");
    if (k >= 0) {
        return name.sliced(k + 2);
    } else {
        return name;
    }
}

// True the first time this message is reported in this process.
//
// probe_flags, which asks through occurrence_of below, is a probe into GGG's
// data: it fires per item, so a single wrong assumption becomes one log line
// per item — tens of thousands on a large account, in the UI panel (whose
// sink is at warn), burying everything that matters. It warns on the first
// report and drops to debug afterwards.
//
// Those follow-ups are recorded only when the logging level is debug or
// lower — the level gates before the sinks, so the file sink being at trace
// is not enough on its own. That is the default in QT_DEBUG builds; release
// builds default to info, where only the first report survives unless the
// level is raised (--log-level, the login dialog, or the Logging menu). That
// is the intended trade: the first report says the assumption broke, and
// anyone counting instances is already turning the level up.
//
// Per process, not per refresh: the question these probes answer is "does
// this happen at all", and re-arming every refresh would only slow the flood
// down. A restart re-arms them.
//
// Keyed on the message, which names the section (implicit or explicit) and
// the flags.
//
// Item is constructed on the cache-load thread (src/cacheload.cpp) and on the
// main thread during a refresh, so the lock is not optional. It is only ever
// reached on the anomalous path.
static bool first_report_of(std::string_view message)
{
    static QMutex mutex;
    static std::set<std::string, std::less<>> seen;
    QMutexLocker locker(&mutex);
    return seen.emplace(message).second;
}

// How many Item::ReportEveryOccurrence live. Atomic for the reason
// first_report_of locks: items are built on two threads.
static std::atomic<int> every_occurrence_scopes{0};

Item::ReportEveryOccurrence::ReportEveryOccurrence()
{
    ++every_occurrence_scopes;
}

Item::ReportEveryOccurrence::~ReportEveryOccurrence()
{
    --every_occurrence_scopes;
}

namespace {

    // How one occurrence of a report that can repeat for every item is made.
    enum class Occurrence {
        First,  // the first of this process: at warning, saying where the rest go
        Repeat, // any later one: at debug
        Every,  // while an Item::ReportEveryOccurrence lives: at warning
    };

    // While every occurrence is reported, first_report_of is neither asked
    // nor told: the next report after that is the first or a repeat as it
    // would have been.
    Occurrence occurrence_of(std::string_view message)
    {
        if (every_occurrence_scopes.load() > 0) {
            return Occurrence::Every;
        }
        return first_report_of(message) ? Occurrence::First : Occurrence::Repeat;
    }

    // One allocated node of a crucible tree: its tier, when the API sends
    // one, and its lines as the game shows them.
    struct AllocatedCrucibleNode
    {
        std::optional<unsigned> tier;
        ItemMods stats;
    };

    // The allocated nodes of a crucible tree, in the order of their numbers,
    // each with the lines the game's copy writes under its header (#666).
    // The API sends the nodes as a dictionary under those numbers, which the
    // wire type keeps in no order. The game's copy of an item with nodes 0,
    // 2, 4 and 8 allocated writes them in that order; a node's number grows
    // with its `orbit` in every tree seen, so no item says which of the two
    // the game goes by.
    //
    // A node's lines are its `stats`. A node that gives a support gem
    // arrives with none (`"stats": []`): its line is the one in
    // `crucible_mods`, the item's `crucibleMods`, that no allocated node's
    // stat lines account for, and the game writes it under that node's own
    // header, as it writes any other node. A stat line accounts for one line
    // of the same text, the game's markup read as text in both.
    //
    // One such node and one line left over is all that any item seen has.
    // With several of each, the nodes in the order of their numbers take the
    // lines in the order `crucibleMods` has them, one each: that pairing is
    // a guess, which no copy from the game shows. A node without stat lines
    // that no line is left for is left out, since nothing would stand under
    // its header, and a line that no node is left for is not kept, since
    // nothing says whose it is.
    std::vector<AllocatedCrucibleNode> allocated_crucible_nodes(
        const poe::Item::CrucibleInfo &crucible,
        const std::optional<std::vector<poe::ItemModOrText>> &crucible_mods)
    {
        struct Numbered
        {
            unsigned number;
            const QString *key;
            const poe::CrucibleNode *node;
        };
        std::vector<Numbered> allocated;
        for (const auto &[key, node] : crucible.nodes) {
            if (node.allocated.value_or(false)) {
                allocated.push_back({key.toUInt(), &key, &node});
            }
        }
        // By the key as well, so that keys that are no numbers, which none
        // seen is, still have one order.
        std::ranges::sort(allocated, [](const Numbered &a, const Numbered &b) {
            return std::tie(a.number, *a.key) < std::tie(b.number, *b.key);
        });

        std::vector<QString> left_over;
        if (crucible_mods) {
            for (const auto &[mod] : *crucible_mods) {
                left_over.push_back(Util::WithoutMarkup(mod.description));
            }
        }
        std::vector<AllocatedCrucibleNode> nodes;
        for (const Numbered &numbered : allocated) {
            AllocatedCrucibleNode node{numbered.node->tier, {}};
            if (numbered.node->stats) {
                for (const QString &stat : *numbered.node->stats) {
                    QString line = Util::WithoutMarkup(stat);
                    const auto accounted_for = std::ranges::find(left_over, line);
                    if (accounted_for != left_over.end()) {
                        left_over.erase(accounted_for);
                    }
                    node.stats.push_back(std::move(line));
                }
            }
            nodes.push_back(std::move(node));
        }
        auto line = left_over.begin();
        for (AllocatedCrucibleNode &node : nodes) {
            if (node.stats.empty() && line != left_over.end()) {
                node.stats.push_back(std::move(*line));
                ++line;
            }
        }
        std::erase_if(nodes, [](const AllocatedCrucibleNode &node) { return node.stats.empty(); });
        return nodes;
    }

} // namespace

Item::Item(const GameData &game_data, const poe::Item &item, const ItemLocation &base_location)
{
    m_name = fixup_name(item.name);
    m_location = base_location.getItemLocation(item);

    if (item.hybrid) {
        const auto &hybrid = item.hybrid.value();
        if (hybrid.isVaalGem.value_or(false)) {
            // Do not use the base type for vaal gems.
            m_typeLine = item.typeLine;
        } else {
            // Use base type for other hybrid items.
            m_typeLine = hybrid.baseTypeName;
        }
    } else {
        m_typeLine = item.typeLine;
    }
    m_typeLine = fixup_name(m_typeLine);
    m_baseType = fixup_name(item.baseType);
    m_identified = item.identified;

    if (item.corrupted) {
        m_corrupted = *item.corrupted;
    }
    if (item.doubleCorrupted.value_or(false)) {
        // A double-corrupted item is corrupted for every purpose that reads
        // corrupted(), whether or not GGG also sends "corrupted" with it.
        m_corrupted = true;
        m_double_corrupted = true;
    }
    m_mirrored = item.duplicated.value_or(false);
    if (item.scourged) {
        m_scourge_tier = item.scourged->tier;
    }
    m_foil_variation = item.foilVariation.value_or(0);
    if (item.utilityMods) {
        for (const auto &[mod] : *item.utilityMods) {
            m_utility_mods.push_back(Util::WithoutMarkup(mod.description));
        }
    }
    if (item.scourgeMods) {
        for (const auto &[mod] : *item.scourgeMods) {
            m_scourge_mods.push_back(Util::WithoutMarkup(mod.description));
        }
    }
    if (item.fractured) {
        m_fractured = *item.fractured;
    }
    if (item.split) {
        m_split = *item.split;
    }
    if (item.synthesised) {
        m_synthesized = *item.synthesised;
    }
    if (item.mutated) {
        m_mutated = *item.mutated;
    }

    LoadInfluences(item);

    if (item.veiledMods) {
        // Both name the side: the image is an identifier such as Suffix02, and
        // the description is "Veiled Suffix" (N58).
        const auto names = [](const poe::ItemMod &mod, const QString &side) {
            return mod.image ? mod.image->startsWith(side) : mod.description.endsWith(side);
        };
        for (const poe::ItemMod &mod : *item.veiledMods) {
            if (names(mod, QStringLiteral("Prefix"))) {
                ++m_veiled_prefixes;
            } else if (names(mod, QStringLiteral("Suffix"))) {
                ++m_veiled_suffixes;
            } else {
                spdlog::debug("Item: a veiled mod names no side: '{}' ('{}')",
                              mod.description,
                              mod.image.value_or(QString()));
            }
        }
    }

    m_w = item.w;
    m_h = item.h;
    if (item.frameType) {
        m_frameType = static_cast<int>(*item.frameType);
    }
    m_icon = item.icon;

    // Other code assumes icon is proper size so force quad=1 to quad=0 here as it's clunky
    // to handle elsewhere
    m_icon.replace("quad=1", "quad=0");

    // quad stashes, currency stashes, etc
    m_icon.replace("scaleIndex=", "scaleIndex=0&");

    const GameData::ItemClass item_class = game_data.ClassOf(m_baseType,
                                                             item.frameType,
                                                             item.properties);
    m_item_class = item_class.name;
    m_category = item_class.category();
    m_wearable = item_class.path_of_building
                 && poe::RealmServes(m_location.realm(), poe::RealmService::PathOfBuildingCopy);

    // The item's class says which affixes can be on it.
    LoadModifiers(game_data, item, [&game_data, &item_class](const QString &line) {
        return game_data.SideOf(item_class, line);
    });

    if (item.id) {
        m_uid = *item.id;
    }
    m_stacks = item.maxStackSize.has_value();
    if (item.note) {
        m_note = *item.note;
        const Buyout noted = ParseItemNote(m_note);
        if (!noted.IsRatio() || m_stacks) {
            m_note_price = noted;
        }
    }

    if (item.properties) {
        LoadProperties(*item.properties);
    }

    if (!m_numeric_properties.contains(QStringLiteral("Map Tier"))) {
        // Maps carry their tier in the base type, "Map (Tier 16)", and no
        // "Map Tier" property (#229). A blighted or blight-ravaged map is
        // named after its map, "Blighted Map (Tier 11)" (#669): the two
        // words GameData::ClassOf takes off to find a map's class.
        static const QRegularExpression map_tier(
            R"(^(?:Blighted |Blight-ravaged )?Map \(Tier ([1-9][0-9]?)\)$)");
        // Tier 1 is monster level 68, and each tier is one level more.
        constexpr int level_below_tier_1 = 67;
        const QRegularExpressionMatch match = map_tier.match(m_baseType);
        if (match.hasMatch()) {
            m_numeric_properties[QStringLiteral("Map Tier")] = match.captured(1).toInt();
        } else if (item.monsterLevel.value_or(0) > level_below_tier_1) {
            // A map named without a tier ("Nightmare Map", "Valdo Map") has
            // the one its monster level gives, as on the trade site. The name
            // comes first: a blight-ravaged map's monsters are above the
            // level of its tier (trade-ground-truth T49). Only a map is sent
            // with a monster level (the map-tier rule, tests/corpusrules.h).
            m_numeric_properties[QStringLiteral("Map Tier")] = *item.monsterLevel
                                                               - level_below_tier_1;
        }
    }

    if (item.requirements) {
        LoadRequirements(*item.requirements);
    }

    if (item.grantedSkills) {
        for (const auto &skill : *item.grantedSkills) {
            m_granted_skills.push_back(display_property(skill));
        }
    }

    if (item.sockets) {
        LoadSockets(*item.sockets);
    }

    CalculateHash(item);

    m_ilvl = item.ilvl;

    // Last: a rule reads the item as it has been built.
    if (LegacyGate(m_location.realm(), item.league.value_or(QString()))) {
        m_legacy = LegacyOf({item, *this, game_data});
    }
}

QString Item::PrettyName() const
{
    if (!m_name.isEmpty()) {
        return m_name + " " + m_typeLine;
    } else {
        return m_typeLine;
    }
}

void Item::LoadInfluences(const poe::Item &item)
{
    if (item.influences) {
        if (item.influences->shaper.value_or(false)) {
            m_influenceList.push_back(SHAPER);
        }
        if (item.influences->elder.value_or(false)) {
            m_influenceList.push_back(ELDER);
        }
        if (item.influences->crusader.value_or(false)) {
            m_influenceList.push_back(CRUSADER);
        }
        if (item.influences->redeemer.value_or(false)) {
            m_influenceList.push_back(REDEEMER);
        }
        if (item.influences->hunter.value_or(false)) {
            m_influenceList.push_back(HUNTER);
        }
        if (item.influences->warlord.value_or(false)) {
            m_influenceList.push_back(WARLORD);
        }
    }
    if (item.synthesised.value_or(false)) {
        m_influenceList.push_back(SYNTHESISED);
    }
    if (item.fractured.value_or(false)) {
        m_influenceList.push_back(FRACTURED);
    }
    if (item.searing.value_or(false)) {
        m_influenceList.push_back(SEARING_EXARCH);
    }
    if (item.tangled.value_or(false)) {
        m_influenceList.push_back(EATER_OF_WORLDS);
    }
}

namespace {

    // The sections an item's mod lines are shown and searched in. The
    // crucible section holds the lines of the allocated nodes of a crucible
    // tree (#675). They arrive apart from the arrays of mods
    // (allocated_crucible_nodes), and no line of those arrays is sent there.
    enum class ModSection {
        Enchant,
        Rune,
        Implicit,
        Fractured,
        Explicit,
        Crafted,
        Mutated,
        Vestigial,
        Crucible
    };

    constexpr std::array kModSections = {ModSection::Enchant,
                                         ModSection::Rune,
                                         ModSection::Implicit,
                                         ModSection::Fractured,
                                         ModSection::Explicit,
                                         ModSection::Crafted,
                                         ModSection::Mutated,
                                         ModSection::Vestigial,
                                         ModSection::Crucible};

    QString section_key(ModSection section)
    {
        switch (section) {
        case ModSection::Enchant:
            return QStringLiteral("enchantMods");
        case ModSection::Rune:
            return QStringLiteral("runeMods");
        case ModSection::Implicit:
            return QStringLiteral("implicitMods");
        case ModSection::Fractured:
            return QStringLiteral("fracturedMods");
        case ModSection::Explicit:
            return QStringLiteral("explicitMods");
        case ModSection::Crafted:
            return QStringLiteral("craftedMods");
        case ModSection::Mutated:
            return QStringLiteral("mutatedMods");
        case ModSection::Vestigial:
            return QStringLiteral("vestigialMods");
        case ModSection::Crucible:
            return QStringLiteral("crucibleMods");
        }
        return {};
    }

    // The section a mod line goes to. Fractured, mutated, crafted and
    // vestigial mods have sections of their own; every other mod, flagged or
    // not, stays in the section of the array it arrived in, so no line the
    // game sends is dropped (#266). rareonly says where a mod can roll, not
    // what it is. A line both fractured and crafted is a fractured line: the
    // game's copy of an item puts it where it puts one, and only the header
    // above it names both kinds (crafted_and_fractured, #668).
    ModSection route_mod(ModSection arrived_in, const poe::ItemMod::Flags &flags)
    {
        if (flags.fractured.value_or(false)) {
            return ModSection::Fractured;
        }
        if (flags.mutated.value_or(false)) {
            return ModSection::Mutated;
        }
        if (flags.crafted.value_or(false)) {
            return ModSection::Crafted;
        }
        if (flags.vestigial.value_or(false)) {
            return ModSection::Vestigial;
        }
        return arrived_in;
    }

    // The sources of the trade site's stats that a line of the implicit or
    // the explicit mods has. An explicit stat takes every line of the
    // explicit mods, the fractured, the crafted and the mutated ones too
    // (trade-ground-truth T39 to T41); a vestigial line is an implicit (T35).
    QStringList sources_of(ModSection arrived_in, const poe::ItemMod::Flags &flags)
    {
        if (arrived_in == ModSection::Implicit) {
            return {QStringLiteral("implicit")};
        }
        QStringList sources{QStringLiteral("explicit")};
        if (flags.crafted.value_or(false)) {
            sources << QStringLiteral("crafted");
        }
        if (flags.fractured.value_or(false)) {
            sources << QStringLiteral("fractured");
        }
        return sources;
    }

    // Whether a line's header names a side (Item::GameText), so that the
    // side of its affix is looked up: a fractured, a crafted and a rare-only
    // line. Only an explicit mod is an affix. The flags say which header the
    // line gets and nothing about the side: a line both crafted and
    // fractured is filed as fractured (route_mod) and has the side it would
    // have with either flag alone, under a header that names both kinds
    // (#668).
    bool side_asked(ModSection arrived_in, ModSection routed_to, const poe::ItemMod::Flags &flags)
    {
        if (arrived_in != ModSection::Explicit) {
            return false;
        }
        switch (routed_to) {
        case ModSection::Fractured:
        case ModSection::Crafted:
            return true;
        case ModSection::Explicit:
            return flags.rareonly.value_or(false);
        case ModSection::Enchant:
        case ModSection::Rune:
        case ModSection::Implicit:
        case ModSection::Mutated:
        case ModSection::Vestigial:
        case ModSection::Crucible:
            return false;
        }
        return false;
    }

    // Whether the game flags a line fractured and crafted, whatever else it
    // flags it: Item::GameText then writes the header the game's copy has
    // for such a line, which names both kinds (#668).
    bool crafted_and_fractured(const poe::ItemMod::Flags &flags)
    {
        return flags.fractured.value_or(false) && flags.crafted.value_or(false);
    }

    // Reports flags the code assumes the game does not send: more than one
    // kind on a line, an implicit that is fractured, mutated, crafted or
    // desecrated, and an explicit that is vestigial. The line is kept either
    // way.
    //
    // One pair of kinds is not reported: an explicit line that is fractured
    // and crafted and nothing else. The game sends it and has a header of
    // its own for it, which GameText writes (#668): nothing is assumed about
    // it that a report could show to be wrong. With a third kind, or on an
    // implicit, the line is reported as before.
    void probe_flags(const poe::Item &item,
                     const poe::ItemMod &mod,
                     const poe::ItemMod::Flags &flags,
                     ModSection arrived_in)
    {
        const std::array<std::pair<const char *, bool>, 5> set{{
            {"fractured", flags.fractured.value_or(false)},
            {"mutated", flags.mutated.value_or(false)},
            {"crafted", flags.crafted.value_or(false)},
            {"desecrated", flags.desecrated.value_or(false)},
            {"vestigial", flags.vestigial.value_or(false)},
        }};
        std::string names;
        int count = 0;
        for (const auto &[name, on] : set) {
            if (on) {
                names += (count++ > 0) ? "+" : "";
                names += name;
            }
        }
        const bool implicit = (arrived_in == ModSection::Implicit);
        const bool known_pair = (count == 2) && crafted_and_fractured(flags);
        const bool unexpected = ((count > 1) && !known_pair)
                                || (implicit && (count > 0) && !flags.vestigial.value_or(false))
                                || (!implicit && flags.vestigial.value_or(false));
        if (!unexpected) {
            return;
        }
        const std::string message = (implicit ? "implicit " : "explicit ") + names;
        switch (occurrence_of(message)) {
        case Occurrence::First:
            spdlog::warn("Modifier on {} is {}: {} (further occurrences at debug)",
                         item.name,
                         message,
                         mod.description);
            break;
        case Occurrence::Repeat:
            spdlog::debug("Modifier on {} is {}: {}", item.name, message, mod.description);
            break;
        case Occurrence::Every:
            spdlog::warn("Modifier on {} is {}: {}", item.name, message, mod.description);
            break;
        }
    }

} // namespace

void Item::LoadModifiers(const GameData &game_data, const poe::Item &item, const SideOf &side_of)
{
    std::array<ItemMods, kModSections.size()> sections;
    // The side of each line, beside it.
    std::array<std::vector<AffixSide>, kModSections.size()> sides;
    // And its sources, by the section's key as in m_text_mods.
    std::map<QString, std::vector<QStringList>> sources;
    // Gives the place the line took among its section's. The lines of a rune
    // and of a crucible node have none of the sources searched for here.
    const auto add = [&sections, &sides, &sources](ModSection section,
                                                   const QString &line,
                                                   AffixSide side,
                                                   const QStringList &line_sources = {}) {
        sections[static_cast<size_t>(section)].push_back(line);
        sides[static_cast<size_t>(section)].push_back(side);
        sources[section_key(section)].push_back(line_sources);
        return sections[static_cast<size_t>(section)].size() - 1;
    };

    if (item.enchantMods) {
        for (const auto &[mod] : *item.enchantMods) {
            add(ModSection::Enchant,
                Util::WithoutMarkup(mod.description),
                AffixSide::Undecided,
                {QStringLiteral("enchant")});
        }
    }

    // What a rune gives the item. A line that begins "Bonded:" works for one
    // class only; the word stays in it, so it adds to no other mod (#645).
    if (item.runeMods) {
        for (const auto &[mod] : *item.runeMods) {
            add(ModSection::Rune, Util::WithoutMarkup(mod.description), AffixSide::Undecided);
        }
    }

    const auto addArray =
        [this, &item, &add, &side_of](const std::optional<std::vector<poe::ItemMod>> &mods,
                                      ModSection arrived_in) {
            if (!mods) {
                return;
            }
            for (const auto &mod : *mods) {
                const poe::ItemMod::Flags flags = mod.flags.value_or(poe::ItemMod::Flags{});
                probe_flags(item, mod, flags, arrived_in);
                const ModSection section = route_mod(arrived_in, flags);
                const QString line = Util::WithoutTags(Util::WithoutMarkup(mod.description));
                const size_t place = add(section,
                                         line,
                                         side_asked(arrived_in, section, flags)
                                             ? side_of(line)
                                             : AffixSide::Undecided,
                                         sources_of(arrived_in, flags));
                // Among the fractured lines, where route_mod sent it.
                if (crafted_and_fractured(flags)) {
                    m_fractured_crafted.push_back(place);
                }
            }
        };
    addArray(item.implicitMods, ModSection::Implicit);
    addArray(item.explicitMods, ModSection::Explicit);

    // The lines of the allocated nodes of the crucible tree: each node's
    // together, the nodes in the order of their numbers. Of a node itself
    // only what GameText writes over its lines is kept (#666).
    if (item.crucible) {
        for (const AllocatedCrucibleNode &node :
             allocated_crucible_nodes(*item.crucible, item.crucibleMods)) {
            m_crucible_nodes.push_back({node.tier, node.stats.size()});
            for (const QString &line : node.stats) {
                add(ModSection::Crucible, line, AffixSide::Undecided);
            }
        }
    }

    m_enchanted = (item.enchantMods && !item.enchantMods->empty());
    // A crafted line makes the item crafted, also one that is fractured as
    // well and so filed among the fractured lines (route_mod): the game
    // still calls it Master Crafted (#680).
    m_crafted = !sections[static_cast<size_t>(ModSection::Crafted)].empty()
                || !m_fractured_crafted.empty();

    for (const ModSection section : kModSections) {
        const auto index = static_cast<size_t>(section);
        m_text_mods[section_key(section)] = std::move(sections[index]);
        if (std::ranges::any_of(sides[index],
                                [](AffixSide side) { return side != AffixSide::Undecided; })) {
            m_affix_sides[section_key(section)] = std::move(sides[index]);
        }
    }

    // Every section is counted, the vestigial one too: the trade site
    // counts a vestigial line as an implicit stat and in its pseudo totals
    // (#360; trade-ground-truth T35). So is the crucible one: an allocated
    // node's line is part of what the item does, so it adds to the same mod
    // of another section and feeds the pseudo-mods as any line does (#675).
    for (const auto &[name, mods] : m_text_mods) {
        for (size_t i = 0; i < mods.size(); ++i) {
            AddModToTable(game_data, mods[i], m_mod_table, unnamed_lines(), sources[name][i]);
        }
    }
    // The scourge lines are no section of m_text_mods, but the trade site
    // counts them in its pseudo totals (#797; trade-ground-truth T48), so
    // they are in the table as well, with no source of those searched for
    // here.
    for (const QString &line : m_scourge_mods) {
        AddModToTable(game_data, line, m_mod_table, unnamed_lines());
    }

    for (const auto &[name, value] : m_mod_table) {
        if (!game_data.IsModName(name)) {
            m_own_text_mods.push_back(name);
        }
    }
}

UnnamedLine Item::unnamed_lines() const
{
    switch (static_cast<poe::FrameType>(m_frameType)) {
    case poe::FrameType::Gem:
    case poe::FrameType::Currency:
    case poe::FrameType::DivinationCard:
        return UnnamedLine::Dropped;
    default:
        return UnnamedLine::FiledUnderItsText;
    }
}

// Path of Exile 1 sends the damage of every element as the values of one
// property; Path of Exile 2 sends a property for each element (#645).
static bool is_elemental_damage(const QString &name)
{
    return name == "Elemental Damage" || name == "Fire Damage" || name == "Cold Damage"
           || name == "Lightning Damage";
}

// The name a property's value is kept under: Path of Exile 1's, where Path of
// Exile 2 has another for the same thing (#645).
static QString property_key(const QString &name)
{
    if (name == "Critical Hit Chance") {
        return QStringLiteral("Critical Strike Chance");
    }
    if (name == "Block chance") {
        return QStringLiteral("Chance to Block");
    }
    return name;
}

void Item::LoadProperties(const std::vector<poe::ItemProperty> &properties)
{
    bool seen_plain_quality = false;
    for (const auto &prop : properties) {
        const QString name = Util::WithoutMarkup(prop.name);
        const auto &values = prop.values;

        if (is_elemental_damage(name)) {
            for (const auto &value : values) {
                // We use std::get to explicitly convert from std::tuple to std::pair.
                m_elemental_damage.emplace_back(std::get<0>(value), std::get<1>(value));
            }
        } else if (!values.empty()) {
            const auto &firstValue = values[0];
            QString strval = Util::WithoutMarkup(std::get<0>(firstValue));
            if (name == "Quality") {
                // Quality is stored like "+23%" but we want to use "23".
                if (strval.startsWith("+")) {
                    strval.removeFirst();
                }
                if (strval.endsWith("%")) {
                    strval.chop(1);
                }
            } else if (name == "Level") {
                // Some items like gems at max level have the text "(Max)" after the
                // level number. This needs to be removed so the search field can be
                // matched.
                if (strval.endsWith("(Max)")) {
                    // Remove "(Max)" and the space before it.
                    strval.chop(6);
                }
            } else if (name == "Stack Size") {
                // "123/5000": the count is the part before the slash.
                const auto n = strval.indexOf("/");
                m_count = (n >= 0 ? strval.first(n) : strval).toInt();
            }
            const QString key = property_key(name);
            m_properties[key] = strval;

            // The filters need numbers, but values arrive in display form:
            // "8.00%", "+20%". Keep the display string above and store the
            // number separately when the value is a single number.
            QString numeric = strval.trimmed();
            if (numeric.startsWith("+")) {
                numeric.removeFirst();
            }
            if (numeric.endsWith("%")) {
                numeric.chop(1);
            }
            bool ok = false;
            const double number = numeric.toDouble(&ok);
            if (ok) {
                m_numeric_properties[key] = number;
                if (name.startsWith("Quality (")) {
                    // Catalyst quality: "Quality (Attribute Modifiers)". It
                    // counts as Quality unless the item has plain Quality.
                    if (!seen_plain_quality) {
                        m_numeric_properties["Quality"] = number;
                    }
                } else if (name == "Quality") {
                    seen_plain_quality = true;
                }
            }
        }

        m_text_properties.push_back(display_property(prop));
    }
}

void Item::LoadRequirements(const std::vector<poe::ItemProperty> &requirements)
{
    for (const auto &req : requirements) {
        const auto &values = req.values;
        if (values.empty()) {
            continue;
        }
        const QString name = Util::WithoutMarkup(req.name);
        const auto &[str, type] = values[0];
        // The game spells stat requirements both ways ("Int" and
        // "Intelligence"); the numeric map uses the short form. The display
        // list keeps the name the game shows.
        QString key = name;
        if (name == "Strength") {
            key = QStringLiteral("Str");
        } else if (name == "Dexterity") {
            key = QStringLiteral("Dex");
        } else if (name == "Intelligence") {
            key = QStringLiteral("Int");
        }
        // A requirement whose value is a text is shown and is not a number:
        // Forbidden Flame's class, sent as "Class:" and "Witch" (#914).
        bool is_number = false;
        const int number = str.toInt(&is_number);
        if (is_number) {
            m_requirements[key] = number;
        }

        // The display list keeps every value and the display mode: where
        // the mode is 3 the name is a pattern, "Level {0} in {1}", and the
        // values go in its places (#677). A requirement sent without a mode
        // is shown as one with mode 0 is, the name and then the value.
        ItemRequirement requirement;
        requirement.name = name;
        requirement.display_mode = static_cast<int>(
            req.displayMode.value_or(poe::DisplayMode::NameFirst));
        for (const auto &[value, value_type] : values) {
            requirement.values.emplace_back(Util::WithoutMarkup(value), value_type);
        }
        m_text_requirements.push_back(std::move(requirement));
    }
}

static std::optional<SocketKind> socket_kind(const poe::ItemSocket &socket)
{
    // The attribute and the colour name the same thing in two alphabets; PoE2
    // sockets carry neither.
    if (socket.attr) {
        const QString &attr = *socket.attr;
        if (attr == "S") {
            return SocketKind::Red;
        } else if (attr == "D") {
            return SocketKind::Green;
        } else if (attr == "I") {
            return SocketKind::Blue;
        } else if (attr == "G") {
            return SocketKind::White;
        } else if (attr == "A") {
            return SocketKind::Abyss;
        } else if (attr == "DV") {
            return SocketKind::Resonator;
        }
        return SocketKind::Unknown;
    }
    if (socket.sColour) {
        const QString &colour = *socket.sColour;
        if (colour == "R") {
            return SocketKind::Red;
        } else if (colour == "G") {
            return SocketKind::Green;
        } else if (colour == "B") {
            return SocketKind::Blue;
        } else if (colour == "W") {
            return SocketKind::White;
        } else if (colour == "A") {
            return SocketKind::Abyss;
        } else if (colour == "DV") {
            return SocketKind::Resonator;
        }
        return SocketKind::Unknown;
    }
    return std::nullopt;
}

void Item::LoadSockets(const std::vector<poe::ItemSocket> &sockets)
{
    ItemSocketGroup current_group = {0, 0, 0, 0};
    m_sockets_cnt = static_cast<int>(sockets.size());
    int counter = 0;
    int prev_group = -1;
    for (const auto &socket : sockets) {
        const auto kind = socket_kind(socket);
        if (!kind) {
            continue;
        }

        const ItemSocket current_socket = {static_cast<unsigned char>(socket.group), *kind};
        m_text_sockets.push_back(current_socket);
        if (prev_group != current_socket.group) {
            counter = 0;
            m_socket_groups.push_back(current_group);
            current_group = {0, 0, 0, 0};
        }
        prev_group = current_socket.group;
        ++counter;
        m_links_cnt = std::max(m_links_cnt, counter);
        // Abyss and resonator sockets count as sockets and links, with no
        // colour.
        switch (*kind) {
        case SocketKind::Red:
            m_sockets.r++;
            current_group.r++;
            break;
        case SocketKind::Green:
            m_sockets.g++;
            current_group.g++;
            break;
        case SocketKind::Blue:
            m_sockets.b++;
            current_group.b++;
            break;
        case SocketKind::White:
            m_sockets.w++;
            current_group.w++;
            break;
        case SocketKind::Abyss:
        case SocketKind::Resonator:
        case SocketKind::Unknown:
            break;
        }
    }
    m_socket_groups.push_back(current_group);
}

double Item::DPS() const
{
    return pDPS() + eDPS() + cDPS();
}

static double AverageDamage(const QString &s)
{
    const QStringList parts = s.split("-");
    if (parts.size() < 2) {
        return s.toDouble();
    } else {
        return (parts[0].toDouble() + parts[1].toDouble()) / 2;
    }
}

double Item::pDPS() const
{
    const auto phys = m_properties.find(QStringLiteral("Physical Damage"));
    if (phys == m_properties.end()) {
        return 0;
    }
    const auto aps = m_properties.find(QStringLiteral("Attacks per Second"));
    if (aps == m_properties.end()) {
        return 0;
    }
    const double attacks = aps->second.toDouble();
    const QString hit = phys->second;
    return attacks * AverageDamage(hit);
}

double Item::eDPS() const
{
    if (m_elemental_damage.empty()) {
        return 0;
    }
    const auto aps = m_properties.find(QStringLiteral("Attacks per Second"));
    if (aps == m_properties.end()) {
        return 0;
    }
    double damage = 0;
    for (auto &x : m_elemental_damage) {
        damage += AverageDamage(x.first);
    }
    const double attacks = aps->second.toDouble();
    return attacks * damage;
}

double Item::cDPS() const
{
    const auto chaos = m_properties.find(QStringLiteral("Chaos Damage"));
    if (chaos == m_properties.end()) {
        return 0;
    }

    const auto aps = m_properties.find(QStringLiteral("Attacks per Second"));
    if (aps == m_properties.end()) {
        return 0;
    }
    const double attacks = aps->second.toDouble();
    const QString hit = chaos->second;

    return attacks * AverageDamage(hit);
}

void Item::CalculateHash(const poe::Item &json)
{
    QString unique_new = m_name + "~" + m_typeLine + "~";

    QString unique_common;

    if (json.explicitMods) {
        for (const auto &mod : *json.explicitMods) {
            unique_common += mod.description + "~";
        }
    }
    if (json.implicitMods) {
        for (const auto &mod : *json.implicitMods) {
            unique_common += mod.description + "~";
        }
    }

    unique_common += item_unique_properties(json.properties) + "~";
    unique_common += item_unique_properties(json.additionalProperties) + "~";

    if (json.sockets) {
        for (const auto &socket : *json.sockets) {
            if (!socket.attr) {
                continue;
            }
            const int group = socket.group;
            const QString attr = *socket.attr;
            unique_common += QString::number(group) + "~" + attr + "~";
        }
    }

    unique_common += "~" + m_location.GetLegacyHash();

    unique_new += unique_common;

    m_hash = Util::Md5(unique_new);
}

bool Item::operator<(const Item &rhs) const
{
    const QString name = PrettyName();
    const QString rhs_name = rhs.PrettyName();
    return tie_break(name) < rhs.tie_break(rhs_name);
}

QString Item::GameText() const
{
    // The game's text is sections of lines, a line of dashes between them.
    std::vector<QStringList> sections;

    QStringList plate;
    if (!m_item_class.isEmpty()) {
        plate << "Item Class: " + m_item_class;
    }
    // clang-format off
    switch (m_frameType) {
    case  0: plate << "Rarity: Normal"; break;
    case  1: plate << "Rarity: Magic"; break;
    case  2: plate << "Rarity: Rare"; break;
    case  3: plate << "Rarity: Unique"; break;
    case  4: // gem
    case  5: // currency
    case  6: // divination card
    case  7: // quest
    case  8: spdlog::error("Cannot build the game's text: unsupported frameType: {}", m_frameType); break; // prophecy (legacy)
    case  9: plate << "Rarity: Unique"; break; // foil
    case 10: plate << "Rarity: Unique"; break; // supporter foil
    case 11: spdlog::error("Cannot build the game's text: unsupported frameType: {}", m_frameType); break; // necropolis
    default: spdlog::error("Cannot build the game's text: unrecognized frameType: {}", m_frameType); break;
    }
    // clang-format on
    if (!m_name.isEmpty()) {
        plate << m_name;
    }
    plate << m_typeLine;
    sections.push_back(plate);

    // The properties as the API lists them, which is the game's order: a
    // weapon's kind ("Bow"), quality, damage, crit, speed, range; armour,
    // evasion, energy shield, block; a flask's recovery and charges. A
    // value the game shows blue (type 1) is followed by " (augmented)", and
    // so is a damage value in its element's colour: fire 4 and cold 5 as a
    // copy from the game shows, lightning 6 and chaos 7 taken to be alike.
    QStringList properties;
    for (const auto &property : m_text_properties) {
        const auto value = [](const ItemPropertyValue &v) {
            const bool augmented = v.type == 1 || (v.type >= 4 && v.type <= 7);
            return augmented ? v.str + " (augmented)" : v.str;
        };
        if (property.display_mode == 3) {
            // "Lasts {0} Seconds": the values go in their places.
            QString line = property.name;
            for (size_t i = 0; i < property.values.size(); ++i) {
                line.replace(QString("{%1}").arg(i), value(property.values[i]));
            }
            properties << line;
            continue;
        }
        QStringList values;
        for (const auto &v : property.values) {
            values << value(v);
        }
        if (values.isEmpty()) {
            properties << property.name;
        } else if (property.name.isEmpty()) {
            properties << values.join(", ");
        } else {
            properties << property.name + ": " + values.join(", ");
        }
    }
    // A flask's utility mod ends the section, after its charges.
    for (const auto &mod : m_utility_mods) {
        properties << mod;
    }
    if (!properties.isEmpty()) {
        sections.push_back(properties);
    }

    // A requirement a mod on the item has changed has the value type the
    // game shows blue (type 1), and is followed by " (augmented)" as such a
    // property is (#667). The suffix the API sends with a requirement,
    // "(gem)" or "(jewel)", is not in the game's text and is not written
    // (#586). A name that is a pattern for its values is not filled here:
    // only heist gear has one, which is not copied (#264), and what the
    // game's copy writes for it has not been seen (#677).
    if (!m_text_requirements.empty()) {
        QStringList requirements{QStringLiteral("Requirements:")};
        for (const auto &requirement : m_text_requirements) {
            const ItemPropertyValue &value = requirement.values.front();
            QString line = requirement.name + ": " + value.str;
            if (value.type == 1) {
                line += QStringLiteral(" (augmented)");
            }
            requirements << line;
        }
        sections.push_back(requirements);
    }

    if (!m_text_sockets.empty()) {
        QString line = QStringLiteral("Sockets: ");
        ItemSocket prev = {255, SocketKind::Unknown};
        size_t i = 0;
        for (const auto &socket : m_text_sockets) {
            bool link = socket.group == prev.group;
            if (i > 0) {
                line += (link ? "-" : " ");
            }
            switch (socket.kind) {
            case SocketKind::Red:
                line += "R";
                break;
            case SocketKind::Green:
                line += "G";
                break;
            case SocketKind::Blue:
                line += "B";
                break;
            case SocketKind::White:
                line += "W";
                break;
            case SocketKind::Abyss:
                line += "A";
                break;
            case SocketKind::Resonator:
                line += "DV";
                break;
            case SocketKind::Unknown:
                line += "?";
                break;
            }
            prev = socket;
            ++i;
        }
        line += " "; // the game ends the line with a space: "Sockets: B G "
        sections.push_back({line});
    }

    sections.push_back({QString("Item Level: %1").arg(m_ilvl)});

    // The game also writes a scourge mod's reminder text, which the API
    // does not send.
    QStringList scourge;
    for (const auto &mod : m_scourge_mods) {
        scourge << mod + " (scourge)";
    }
    if (!scourge.isEmpty()) {
        sections.push_back(scourge);
    }

    // Each mod has a header line in braces, which the readers need to
    // see the lines below it as mods. The game names the affix's side,
    // name and tier; the API sends none of them, so the header names only
    // the kind of mod. The words are the game's where it has words for
    // the kind without the side.
    //
    // The side is the game data's, for the kinds Awakened PoE Trade knows
    // only with a side (#551): `sided` is the header up to the side, and a
    // line whose side the game data did not decide keeps `header`. Path of
    // Building computes with the side, so none is ever guessed.
    //
    // `master_crafted` holds the places of the section's lines that are
    // crafted as well. The game names both kinds of such a line, the
    // section's and then "Master Crafted", before the side or without one
    // (#668): "{ Fractured Master Crafted Suffix Modifier }".
    const auto modLines = [this](const char *section,
                                 const QString &header,
                                 const QString &sided = {},
                                 const std::vector<size_t> &master_crafted = {}) {
        QStringList lines;
        const auto &mods = m_text_mods.at(section);
        const auto sides = m_affix_sides.find(section);
        for (size_t i = 0; i < mods.size(); ++i) {
            const AffixSide side = (sides != m_affix_sides.end()) ? sides->second.at(i)
                                                                  : AffixSide::Undecided;
            const bool both = std::ranges::contains(master_crafted, i);
            const QString kinds = both ? sided + " Master Crafted" : sided;
            switch (side) {
            case AffixSide::Undecided:
                lines << (both ? kinds + " Modifier }" : header);
                break;
            case AffixSide::Prefix:
                lines << kinds + " Prefix Modifier }";
                break;
            case AffixSide::Suffix:
                lines << kinds + " Suffix Modifier }";
                break;
            }
            lines << mods[i];
        }
        return lines;
    };

    QStringList enchants;
    for (const auto &mod : m_text_mods.at("enchantMods")) {
        enchants << mod + " (enchant)";
    }
    if (!enchants.isEmpty()) {
        sections.push_back(enchants);
    }

    // A vestigial line is written with the implicits, where the game
    // documents the flag (#360).
    const QStringList implicits = modLines("implicitMods", "{ Implicit Modifier }")
                                  + modLines("vestigialMods", "{ Vestigial Implicit Modifier }");
    if (!implicits.isEmpty()) {
        sections.push_back(implicits);
    }

    const bool unique = (m_frameType == 3 || m_frameType == 9 || m_frameType == 10);
    // Of the explicit section's lines only a rare-only one has a side.
    QStringList explicits
        = modLines("fracturedMods", "{ Fractured Modifier }", "{ Fractured", m_fractured_crafted)
          + modLines("explicitMods",
                     unique ? "{ Unique Modifier }" : "{ Explicit Modifier }",
                     "{ Rare-only")
          + modLines("craftedMods", "{ Master Crafted Modifier }", "{ Master Crafted")
          + modLines("mutatedMods", "{ Foulborn Unique Modifier }");
    // A veiled mod has one name on each side, which the game writes and
    // Awakened PoE Trade reads the mod by.
    for (int i = 0; i < m_veiled_prefixes; ++i) {
        explicits << R"({ Prefix Modifier "Veiled" })" << "Veiled Prefix";
    }
    for (int i = 0; i < m_veiled_suffixes; ++i) {
        explicits << R"({ Suffix Modifier "of the Veil" })" << "Veiled Suffix";
    }
    if (!explicits.isEmpty()) {
        sections.push_back(explicits);
    }

    if (!m_identified) {
        sections.push_back({QStringLiteral("Unidentified")});
    }
    if (m_split) {
        sections.push_back({QStringLiteral("Split")});
    }
    if (m_mirrored) {
        sections.push_back({QStringLiteral("Mirrored")});
    }
    if (m_double_corrupted) {
        sections.push_back({QStringLiteral("Twice Corrupted")});
    } else if (m_corrupted) {
        sections.push_back({QStringLiteral("Corrupted")});
    }
    if (m_scourge_tier) {
        sections.push_back({QStringLiteral("Scourged")});
    }

    // Shaper, Elder and the conquerors share a section. The eldritch lines
    // have none of their own: the game appends them to the last section.
    QStringList influences;
    QStringList eldritch;
    for (const INFLUENCE_TYPES influence : m_influenceList) {
        switch (influence) {
        case SHAPER:
            influences << "Shaper Item";
            break;
        case ELDER:
            influences << "Elder Item";
            break;
        case CRUSADER:
            influences << "Crusader Item";
            break;
        case REDEEMER:
            influences << "Redeemer Item";
            break;
        case HUNTER:
            influences << "Hunter Item";
            break;
        case WARLORD:
            influences << "Warlord Item";
            break;
        case SEARING_EXARCH:
            eldritch << "Searing Exarch Item";
            break;
        case EATER_OF_WORLDS:
            eldritch << "Eater of Worlds Item";
            break;
        case NONE:
        case SYNTHESISED: // m_synthesized
        case FRACTURED:   // m_fractured
            break;
        }
    }
    if (!influences.isEmpty()) {
        sections.push_back(influences);
    }
    if (m_synthesized) {
        sections.push_back({QStringLiteral("Synthesised Item")});
    }
    if (m_fractured) {
        sections.push_back({QStringLiteral("Fractured Item")});
    }
    sections.back() << eldritch;

    // A foil names its variation, foilVariation 1 to 12 as Path of
    // Building's account import names them; a foil the API names none for
    // is "Foil Unique" alone, the line Awakened PoE Trade reads.
    if (m_frameType == 9 || m_frameType == 10) {
        static const std::array<const char *, 12> kFoils = {"Amethyst",
                                                            "Verdant",
                                                            "Ruby",
                                                            "Cobalt",
                                                            "Sunset",
                                                            "Aureate",
                                                            "Celestial Quartz",
                                                            "Celestial Ruby",
                                                            "Celestial Emerald",
                                                            "Celestial Aureate",
                                                            "Celestial Pearl",
                                                            "Celestial Amethyst"};
        QString foil = QStringLiteral("Foil Unique");
        if (m_foil_variation >= 1 && m_foil_variation <= static_cast<int>(kFoils.size())) {
            foil += QString(" (%1)").arg(kFoils[static_cast<size_t>(m_foil_variation - 1)]);
        } else if (m_foil_variation != 0) {
            spdlog::debug("Item: no name for foilVariation {}", m_foil_variation);
        }
        sections.push_back({foil});
    }

    // The allocated nodes of the crucible tree: a section of their own, each
    // node under a header that names its tier, with its lines (#666). It is
    // the last section of each of the game's copies seen: after the mods,
    // after a flavour text, which is not written here, and after an
    // influence line ("Redeemer Item"). Beside the other lines above
    // ("Corrupted", "Mirrored", "Fractured Item", a foil's line) and beside a
    // note no copy shows it: it is taken to be the last there too, with the
    // note after it. It is pushed after the eldritch lines are appended, so
    // they are never appended to it.
    QStringList crucible;
    const ItemMods &crucible_lines = m_text_mods.at("crucibleMods");
    size_t next_line = 0;
    for (const ItemCrucibleNode &node : m_crucible_nodes) {
        crucible << (node.tier
                         ? QString("{ Allocated Crucible Passive Skill (Tier: %1) }").arg(*node.tier)
                         : QStringLiteral("{ Allocated Crucible Passive Skill }"));
        for (size_t i = 0; i < node.lines; ++i) {
            crucible << crucible_lines.at(next_line++);
        }
    }
    if (!crucible.isEmpty()) {
        sections.push_back(crucible);
    }

    // The note is the last section.
    if (!m_note.isEmpty()) {
        sections.push_back({"Note: " + m_note});
    }

    QStringList text;
    for (const QStringList &section : sections) {
        text << section.join('\n');
    }
    return text.join(QStringLiteral("\n--------\n"));
}
