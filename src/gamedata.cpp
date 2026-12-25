// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "gamedata.h"

#include <QSet>

#include <algorithm>
#include <array>
#include <optional>
#include <ranges>
#include <string_view>
#include <unordered_map>

#include "pseudomods.h"
#include "repoe/baseitem.h"
#include "repoe/itemclass.h"
#include "repoe/mod.h"
#include "repoe/stattranslation.h"
#include "util/json_glaze.h"
#include "util/spdlog_qt.h" // IWYU pragma: keep
#include "util/util.h"

namespace {

    constexpr glz::opts permissive{.error_on_unknown_keys = false};

    // Parse one file, or say why it cannot be.
    template<typename T>
    std::optional<QString> Parse(const QByteArray &bytes, T &value)
    {
        const std::string_view sv{bytes.constData(), size_t(bytes.size())};
        const auto ec = glz::read<permissive>(value, sv);
        if (ec) {
            return QString::fromStdString(glz::format_error(ec, sv));
        }
        return std::nullopt;
    }

    // The index handlers of a placeholder the game fills with a name, not a
    // number: a passive, a gem, a map's boss and the like. Read from the
    // handlers' names and strings in game data 3.30.0.4 (#429) and in Path of
    // Exile 2's 1.0.0.5.3 (#644), not checked against the game. A handler
    // wrongly here costs nothing: the lines of its strings are still filed
    // under their own text.
    //
    // Review this list whenever the game data version moves. A name handler
    // the game adds and this list misses costs a Mods drop-down entry no line
    // can match ("Allocates #" again); the lines it stands for are still
    // filed under their own text, since no number fills the name's place.
    constexpr std::array NAME_HANDLERS{
        QLatin1StringView{"affliction_reward_type"},
        QLatin1StringView{"alternate_tree_version_keystone"},
        QLatin1StringView{"alternate_tree_version_name"},
        QLatin1StringView{"atlas_exile_citadel_index"},
        QLatin1StringView{"conquerors_reforge_currency_hash_index"},
        QLatin1StringView{"display_indexable_non_active_support"},
        QLatin1StringView{"display_indexable_skill"},
        QLatin1StringView{"display_indexable_support"},
        QLatin1StringView{"elder_guardian_index"},
        QLatin1StringView{"fishing_hook_type"},
        QLatin1StringView{"fishing_lure_type"},
        QLatin1StringView{"greater_affinity"},
        QLatin1StringView{"headhunter_indexable_monster_mod_name"},
        QLatin1StringView{"lesser_affinity"},
        QLatin1StringView{"mages_legacy_index"},
        QLatin1StringView{"medium_affinity"},
        QLatin1StringView{"minion_doubling_type"},
        QLatin1StringView{"mod_value_to_item_class"},
        QLatin1StringView{"passive_hash"},
        QLatin1StringView{"passive_jewel_radius"},
        QLatin1StringView{"passive_keystone_index"},
        QLatin1StringView{"pelagic_pearl_slot"},
        QLatin1StringView{"shaper_apparition_ability"},
        QLatin1StringView{"soul_entrapment_soul_name"},
        QLatin1StringView{"specific_skill"},
        QLatin1StringView{"tree_expansion_jewel_passive"},
        QLatin1StringView{"ultimatum_wager_type_hash"},
        QLatin1StringView{"weapon_tree_unique_base_type_name"},
    };

    // Whether a placeholder the stat's text displays, its markup read as
    // its text, stands for a name. Such a stat gives no mod name (#430,
    // ruling 7): the name would have a number where the game prints a name
    // ("Allocates #" for "Allocates Watchtowers"), and no line could reach
    // it.
    bool displaysAName(const repoe::EnglishTranslation &stat, const QString &text)
    {
        const auto is_name = [](const QString &handler) {
            return std::ranges::find(NAME_HANDLERS, handler) != NAME_HANDLERS.end();
        };
        for (size_t i = 0; i < stat.index_handlers.size(); ++i) {
            if (text.contains(QStringLiteral("{%1}").arg(i))
                && std::ranges::any_of(stat.index_handlers[i], is_name)) {
                return true;
            }
        }
        return false;
    }

    // The mod name one text of a stat translation gives; empty when it gives
    // none.
    QString ModNameOf(const repoe::EnglishTranslation &stat)
    {
        if (stat.is_markup.value_or(false)) {
            // This was added with the change to process json files inside
            // the stat_translations directory. In this case, the necropolis
            // mods from 3.24 have some kind of duplicate formatting with
            // markup that acquisition has not had to deal with before.
            //
            // It's possible this is true for other files in the stat_translations
            // folder, but acquisition has never needed to load modifiers from those
            // files before.
            return {};
        }
        // The game's markup is not part of a mod's name: items hold
        // their lines without it (#391).
        QString stat_string = Util::WithoutMarkup(stat.string);
        if (displaysAName(stat, stat_string)) {
            return {};
        }
        // A stat whose format is "ignore" is not displayed and has no
        // placeholder in the string; every other stat's placeholder is
        // replaced, whichever stat comes first (#265).
        for (size_t i = 0; i < stat.format.size(); i++) {
            if (stat.format[i] != QLatin1String("ignore")) {
                stat_string.replace(QStringLiteral("{%1}").arg(i), stat.format[i]);
            }
        }
        return stat_string;
    }

    // The mod names one stat translation file gives.
    void AddModNames(const std::vector<repoe::StatTranslation> &translations,
                     std::set<QString> &names)
    {
        for (const auto &translation : translations) {
            for (const auto &stat : translation.English) {
                const QString name = ModNameOf(stat);
                if (!name.isEmpty()) {
                    names.insert(name);
                }
            }
        }
    }

    // A text of the trade site without what the site adds at its end to tell
    // two stats apart ("+# to Armour (Local)").
    QString WithoutSuffix(const QString &text)
    {
        return text.first(std::max(qsizetype{0}, text.lastIndexOf(" (")));
    }

    // The one number a text of a stat translation displays: which of the
    // stats it is, and whether the game prints it negated.
    struct ShownNumber
    {
        size_t stat;
        bool negated;
    };

    // Nothing when the text displays no number or several.
    std::optional<ShownNumber> OneNumberOf(const repoe::EnglishTranslation &stat)
    {
        std::optional<ShownNumber> shown;
        for (size_t i = 0; i < stat.index_handlers.size(); ++i) {
            if (!stat.string.contains(QStringLiteral("{%1}").arg(i))) {
                continue;
            }
            if (shown) {
                return std::nullopt;
            }
            // "negate", and the few that do more besides ("negate_and_double").
            const bool negated = std::ranges::any_of(stat.index_handlers[i],
                                                     [](const QString &handler) {
                                                         return handler.contains("negate");
                                                     });
            shown = ShownNumber{i, negated};
        }
        return shown;
    }

    // The names one stat translation file gives that are another name's
    // number negated (GameData::NegatedNameOf).
    void AddNegatedNames(const std::vector<repoe::StatTranslation> &translations,
                         ModNameMap &negated_names)
    {
        for (const auto &translation : translations) {
            if (!translation.trade_stats) {
                continue;
            }
            const auto is_the_sites = [&translation](const QString &name) {
                return std::ranges::any_of(*translation.trade_stats,
                                           [&name](const repoe::TradeStat &stat) {
                                               const ModNameEqual same;
                                               return same(stat.text, name)
                                                      || same(WithoutSuffix(stat.text), name);
                                           });
            };
            for (const auto &site : translation.English) {
                const QString site_name = ModNameOf(site);
                const auto site_number = OneNumberOf(site);
                if (site_name.isEmpty() || !site_number || !is_the_sites(site_name)) {
                    continue;
                }
                for (const auto &other : translation.English) {
                    const QString name = ModNameOf(other);
                    const auto number = OneNumberOf(other);
                    if (!name.isEmpty() && number && (number->stat == site_number->stat)
                        && (number->negated != site_number->negated) && !is_the_sites(name)) {
                        negated_names.emplace(name, site_name);
                    }
                }
            }
        }
    }

    // The side a mod of the game data takes, by its generation type; a mod
    // that is not an affix (a unique's, an implicit, an enchantment) has
    // none.
    AffixSide SideNamed(const QString &generation_type)
    {
        if (generation_type == QLatin1StringView{"prefix"}) {
            return AffixSide::Prefix;
        }
        if (generation_type == QLatin1StringView{"suffix"}) {
            return AffixSide::Suffix;
        }
        return AffixSide::Undecided;
    }

    // The affix table of the whole mods file (#551). The file is by far the
    // largest read, and nearly all of it is left behind: of each prefix and
    // suffix only its side, its domain, its groups and its values are kept
    // (AffixTable), under the lines of its own text. A mod the game data gives no text shows no
    // line, and is filed nowhere.
    AffixTable BuildAffixes(const std::unordered_map<QString, repoe::Mod> &mods,
                            std::set<QString> item_domains)
    {
        AffixTable table(std::move(item_domains));
        for (const auto &[mod_key, mod] : mods) {
            const AffixSide side = SideNamed(mod.generation_type);
            if ((side == AffixSide::Undecided) || !mod.text) {
                continue;
            }
            // Items hold their lines without the game's markup (#391).
            table.Add(Util::WithoutMarkup(*mod.text), mod.domain, side, mod.groups);
        }
        return table;
    }

    // The sources of enchantment lines (#837): the mods of the two sources
    // that give no enchantment any more, each under the lines of its own
    // text, as an affix is filed (AffixTable::KeysOf). The game data marks
    // the Labyrinth's by their generation type and the Horticrafting Bench's
    // flask enchantments by their key alone.
    std::unordered_map<QString, EnchantmentSource> BuildEnchantmentSources(
        const std::unordered_map<QString, repoe::Mod> &mods)
    {
        std::unordered_map<QString, EnchantmentSource> sources;
        for (const auto &[mod_key, mod] : mods) {
            if (!mod.text) {
                continue;
            }
            EnchantmentSource source = EnchantmentSource::Other;
            if (mod.generation_type == QLatin1StringView{"enchantment"}) {
                source = EnchantmentSource::Labyrinth;
            } else if (mod_key.startsWith(QLatin1StringView{"HarvestFlaskEnchantment"})) {
                source = EnchantmentSource::HarvestFlask;
            } else {
                continue;
            }
            for (const QString &key : AffixTable::KeysOf(Util::WithoutMarkup(*mod.text))) {
                sources.emplace(key, source);
            }
        }
        return sources;
    }

    // The texts of a base item's implicits, from the ids of their mods
    // (GameData::BaseImplicitsOf). Not known when the mods were not read
    // whole, or do not have one of the ids.
    std::optional<QStringList> ImplicitTexts(const std::optional<QStringList> &ids,
                                             const std::unordered_map<QString, repoe::Mod> &mods,
                                             bool mods_read)
    {
        if (!ids || !mods_read) {
            return std::nullopt;
        }
        QStringList texts;
        for (const QString &id : *ids) {
            const auto mod = mods.find(id);
            if (mod == mods.end()) {
                return std::nullopt;
            }
            if (mod->second.text) {
                texts.append(Util::WithoutMarkup(*mod->second.text));
            }
        }
        return texts;
    }

    // Whether an item of this frame can be of this item class, as far as the
    // frame says: a gem's frame is the gem classes', and theirs only. A reply
    // that sends no frame says nothing.
    bool FrameFits(std::optional<poe::FrameType> frame, const QString &class_id)
    {
        static const QStringList gem_classes{"Active Skill Gem", "Support Skill Gem"};
        return !frame || (*frame == poe::FrameType::Gem) == gem_classes.contains(class_id);
    }

    // The application's own item class, for the captured beasts the game
    // data has none for (#561).
    const QString &CapturedBeastsClassName()
    {
        static const QString name{"Captured Beasts"};
        return name;
    }

    // Whether an item is a captured beast: every beast carries its genus,
    // family and group as properties, and no other item does.
    bool IsCapturedBeast(const std::optional<std::vector<poe::ItemProperty>> &properties)
    {
        return properties
               && std::ranges::any_of(*properties, [](const poe::ItemProperty &property) {
                      return property.name == QStringLiteral("Genus");
                  });
    }

    // The pseudo-mods are mod names whatever the files hold.
    std::set<QString> PseudoModNames()
    {
        std::set<QString> names;
        for (const auto &[pseudo_mod, real_mods] : PseudoModManager::SUMMING_MODS) {
            names.insert(pseudo_mod);
        }
        return names;
    }

} // namespace

GameData::GameData()
{
    SetModNames(PseudoModNames());
    SetCategories({});
}

void GameData::SetCategories(QSet<QString> names)
{
    // The application's own class is a category whatever the files hold.
    names.insert(CapturedBeastsClassName());
    m_categories = names.values();
    m_categories.sort();
}

void GameData::SetModNames(const std::set<QString> &names)
{
    m_mods = ModCatalogue(names);
    m_mod_names = QStringList(names.begin(), names.end());
    m_mod_names.sort(Qt::CaseInsensitive);
}

std::shared_ptr<const GameData> GameData::Build(const GameDataFiles &files)
{
    auto data = std::make_shared<GameData>();

    std::unordered_map<QString, repoe::ItemClass> item_classes;
    if (const auto error = Parse(files.item_classes, item_classes)) {
        data->m_errors.append("Error parsing RePoE item classes: " + *error);
    } else {
        QSet<QString> categories;
        for (const auto &[class_key, class_info] : item_classes) {
            if (class_info.influence_tags) {
                data->m_gear_class_ids.insert(class_key);
            }
            if (class_info.name.isEmpty()) {
                continue;
            }
            data->m_class_names[class_key] = class_info.name;
            categories.insert(class_info.name);
        }
        data->SetCategories(categories);
    }

    // By key, in order: the game data gives some names entries of several
    // item classes, and ClassOf takes the last of those the frame leaves. In an
    // unordered table that depended on what else was loaded (#390).
    std::map<QString, repoe::BaseItem> base_items;
    // The domains base items have, which say where a mod of one of them can
    // be (AffixTable): those of every entry, also of one no item is found
    // by.
    std::set<QString> item_domains;
    if (const auto error = Parse(files.base_items, base_items)) {
        data->m_errors.append("Error parsing RePoE base items: " + *error);
    } else {
        // An entry marked unreleased is kept: an item in a stash has been
        // released, whatever its entry says (Blade Trap, #561).
        for (const auto &[item_key, item_info] : base_items) {
            item_domains.insert(item_info.domain);
            const QString &name{item_info.name};
            if (name.isEmpty() || name.startsWith("[DO NOT USE]") || name.startsWith("[UNUSED]")
                || name.startsWith("[DNT")) {
                continue;
            }
            data->m_base_items[name].push_back(
                {.class_id = item_info.item_class,
                 .domain = item_info.domain,
                 .implicits = QStringList(item_info.implicits.begin(), item_info.implicits.end())});
        }
    }

    std::set<QString> mod_names;
    for (size_t i = 0; i < files.stat_translations.size(); ++i) {
        std::vector<repoe::StatTranslation> translations;
        if (const auto error = Parse(files.stat_translations[i], translations)) {
            // Its place among the files given says which one to replace.
            data->m_errors.append(QString("Unable to parse RePoE stat translations (file %1): %2")
                                      .arg(i + 1)
                                      .arg(*error));
            continue;
        }
        AddModNames(translations, mod_names);
        AddNegatedNames(translations, data->m_negated_names);
        for (const auto &translation : translations) {
            if (translation.trade_stats) {
                for (const auto &stat : *translation.trade_stats) {
                    data->m_trade_stats.emplace_back(stat.id, stat.text);
                }
            }
        }
        if (i == 0) {
            data->m_names_mods = !mod_names.empty();
        }
    }
    mod_names.merge(PseudoModNames());
    data->SetModNames(mod_names);

    // The affixes (#551). A line's side is the one every mod that can show
    // it agrees on, so the table answers only when it holds every such mod:
    // it is built from the whole mods file or not at all. A parse that
    // fails can leave the entries read before the error in `mods`, and they
    // are not used. Base items that failed need no such care: no item then
    // has a domain to ask with. The stat translations are not read for it.
    // The sources of enchantment lines (#837) are read from the same whole
    // file, and from nothing else.
    std::unordered_map<QString, repoe::Mod> mods;
    const auto mods_error = Parse(files.mods, mods);
    if (mods_error) {
        data->m_errors.append("Error parsing RePoE mods: " + *mods_error);
    } else {
        data->m_affixes = BuildAffixes(mods, std::move(item_domains));
        data->m_enchantment_sources = BuildEnchantmentSources(mods);
    }
    // The base items named their implicits by mod id: the mods have the
    // texts (#838). Without the mods no base item's implicits are known.
    for (auto &[name, entries] : data->m_base_items) {
        for (BaseItem &entry : entries) {
            entry.implicits = ImplicitTexts(entry.implicits, mods, !mods_error);
        }
    }

    // Not RePoE's, and not every game's: no bytes are no error (#840).
    if (const auto error = LegacyReference::Read(files.legacy_reference, data->m_legacy_reference)) {
        data->m_errors.append("Error parsing the legacy reference dataset: " + *error);
    }

    return data;
}

GameData::ItemClass GameData::ClassOf(
    const QString &base_type,
    std::optional<poe::FrameType> frame,
    const std::optional<std::vector<poe::ItemProperty>> &properties) const
{
    if (IsCapturedBeast(properties)) {
        return {.base_name = {},
                .name = CapturedBeastsClassName(),
                .path_of_building = false,
                .domain = {}};
    }

    auto found = m_base_items.find(base_type);
    if (found == m_base_items.end()) {
        // The game names some items by a base item and a word the game
        // data does not have: "Blighted Map (Tier 1)", "Blight-ravaged Map
        // (Tier 16)", "Greater Justicar's Helm" (#561). These words only:
        // taking off words until something matches would find wrong entries.
        static const QStringList prefixes{"Blighted ", "Blight-ravaged ", "Greater "};
        for (const QString &prefix : prefixes) {
            if (base_type.startsWith(prefix)) {
                found = m_base_items.find(base_type.sliced(prefix.size()));
                break;
            }
        }
    }
    if (found == m_base_items.end()) {
        // A transfigured gem is named after its gem: "Summon Stone Golem of
        // Safeguarding". Its suffix comes last, and the gem's own name can
        // hold an " of ": "Eye of Winter of Transience" (#561).
        const auto of = base_type.lastIndexOf(" of ");
        if (of >= 0) {
            found = m_base_items.find(base_type.first(of));
        }
    }
    // A table a file failed to fill is empty, and logs nothing: errors() said
    // once that the file failed, and every item asks.
    if (found == m_base_items.end()) {
        spdlog::trace("GameData::ClassOf: no base item is named '{}'", base_type);
        return {};
    }

    const auto &[name, entries] = *found;
    const auto last_first = entries | std::views::reverse;
    const auto by_frame = std::ranges::find_if(last_first, [frame](const BaseItem &entry) {
        return FrameFits(frame, entry.class_id);
    });
    const BaseItem &entry = by_frame != last_first.end() ? *by_frame : entries.back();
    const auto class_name = m_class_names.find(entry.class_id);
    return {.base_name = name,
            .name = class_name != m_class_names.end() ? class_name->second : QString(),
            .path_of_building = IsPathOfBuildingItemClass(entry.class_id),
            .domain = entry.domain};
}

std::optional<QStringList> GameData::BaseImplicitsOf(const ItemClass &item_class) const
{
    const auto found = m_base_items.find(item_class.base_name);
    if (item_class.base_name.isEmpty() || (found == m_base_items.end())) {
        return std::nullopt;
    }
    QStringList texts;
    for (const BaseItem &entry : found->second) {
        if (entry.domain != item_class.domain) {
            continue;
        }
        if (!entry.implicits) {
            return std::nullopt;
        }
        for (const QString &text : *entry.implicits) {
            if (!texts.contains(text)) {
                texts.append(text);
            }
        }
    }
    return texts;
}

QString GameData::NegatedNameOf(const QString &name) const
{
    const auto found = m_negated_names.find(name);
    return found != m_negated_names.end() ? found->second : QString();
}

GameData::TradeStat GameData::TradeStatOf(const QString &id) const
{
    // The pseudo-mods first: the game data gives some of the site's totals the
    // mod of the same text, which is not what the site counts.
    for (const auto &[name, pseudo_mod] : PseudoModManager::SUMMING_MODS) {
        if (pseudo_mod.trade_id == id) {
            return {.text = name, .mod_name = name};
        }
    }
    const auto found = std::ranges::find(m_trade_stats, id, &std::pair<QString, QString>::first);
    if (found == m_trade_stats.end()) {
        return {};
    }
    const QString &text = found->second;
    if (IsModName(text)) {
        return {.text = text, .mod_name = text};
    }
    const QString shorter = WithoutSuffix(text);
    return {.text = text, .mod_name = IsModName(shorter) ? shorter : QString()};
}

QStringList GameData::TradeIdsOf(const QString &name) const
{
    // A stat of the site's that has no mod here has no name, and is not
    // the stat of an empty one.
    if (name.isEmpty()) {
        return {};
    }
    const ModNameEqual same;
    QStringList ids;
    for (const auto &[pseudo_name, pseudo_mod] : PseudoModManager::SUMMING_MODS) {
        if (same(pseudo_name, name)) {
            ids.append(pseudo_mod.trade_id);
        }
    }
    for (const auto &[id, text] : m_trade_stats) {
        // The text begins with the name, which spares most stats the rest.
        if (text.startsWith(name, Qt::CaseInsensitive) && !ids.contains(id)
            && same(TradeStatOf(id).mod_name, name)) {
            ids.append(id);
        }
    }
    return ids;
}

EnchantmentSource GameData::EnchantmentSourceOf(const QString &line) const
{
    const auto found = m_enchantment_sources.find(AffixTable::KeyOf(line));
    return (found == m_enchantment_sources.end()) ? EnchantmentSource::Other : found->second;
}

AffixSide GameData::SideOf(const ItemClass &item_class, const QString &line) const
{
    return m_affixes.SideOf(line, item_class.domain);
}

std::vector<AffixTable::Affix> GameData::AffixesOf(const ItemClass &item_class,
                                                   const QString &line_key) const
{
    return m_affixes.AffixesOf(line_key, item_class.domain);
}

QStringList GameData::BaseTypesOfClass(const QString &class_id) const
{
    QStringList names;
    for (const auto &[name, entries] : m_base_items) {
        if (std::ranges::contains(entries, class_id, &BaseItem::class_id)) {
            names.append(name);
        }
    }
    return names;
}

bool GameData::IsPathOfBuildingItemClass(const QString &class_id) const
{
    return m_gear_class_ids.contains(class_id)
           || PathOfBuildingNonGearClassIds().contains(class_id);
}

const QStringList &PathOfBuildingNonGearClassIds()
{
    // Tinctures, heist gear, relics and the rest are left out (#264).
    static const QStringList ids{"LifeFlask",
                                 "ManaFlask",
                                 "HybridFlask",
                                 "UtilityFlask",
                                 "Jewel",
                                 "AbyssJewel"};
    return ids;
}
