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
#include "repoe/craftingbenchoption.h"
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
    // handlers' names and strings in game data 3.30.0.4 (#429), not checked
    // against the game. A handler wrongly here costs nothing: the lines of
    // its strings are still filed under their own text.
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
        QLatin1StringView{"display_indexable_non_active_support"},
        QLatin1StringView{"display_indexable_skill"},
        QLatin1StringView{"display_indexable_support"},
        QLatin1StringView{"elder_guardian_index"},
        QLatin1StringView{"fishing_hook_type"},
        QLatin1StringView{"fishing_lure_type"},
        QLatin1StringView{"minion_doubling_type"},
        QLatin1StringView{"mod_value_to_item_class"},
        QLatin1StringView{"passive_hash"},
        QLatin1StringView{"passive_jewel_radius"},
        QLatin1StringView{"pelagic_pearl_slot"},
        QLatin1StringView{"shaper_apparition_ability"},
        QLatin1StringView{"tree_expansion_jewel_passive"},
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

    // The mod names each stat is shown by: those of the translation that
    // names the stat.
    using NamesByStat = std::unordered_map<QString, std::vector<QString>>;

    // The mod names one stat translation file gives, and under each of its
    // stats the names that stat is shown by.
    void AddModNames(const std::vector<repoe::StatTranslation> &translations,
                     std::set<QString> &names,
                     NamesByStat &names_by_stat)
    {
        for (const auto &translation : translations) {
            for (const auto &stat : translation.English) {
                if (stat.is_markup.value_or(false)) {
                    // This was added with the change to process json files inside
                    // the stat_translations directory. In this case, the necropolis
                    // mods from 3.24 have some kind of duplicate formatting with
                    // markup that acquisition has not had to deal with before.
                    //
                    // It's possible this is true for other files in the stat_translations
                    // folder, but acquisition has never needed to load modifiers from those
                    // files before.
                    continue;
                }
                // The game's markup is not part of a mod's name: items hold
                // their lines without it (#391).
                QString stat_string = Util::WithoutMarkup(stat.string);
                if (displaysAName(stat, stat_string)) {
                    continue;
                }
                // A stat whose format is "ignore" is not displayed and has no
                // placeholder in the string; every other stat's placeholder is
                // replaced, whichever stat comes first (#265).
                for (size_t i = 0; i < stat.format.size(); i++) {
                    if (stat.format[i] != QLatin1String("ignore")) {
                        stat_string.replace(QStringLiteral("{%1}").arg(i), stat.format[i]);
                    }
                }
                if (stat_string.length() > 0) {
                    names.insert(stat_string);
                    for (const QString &id : translation.ids) {
                        auto &shown_by = names_by_stat[id];
                        if (std::ranges::find(shown_by, stat_string) == shown_by.end()) {
                            shown_by.push_back(stat_string);
                        }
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

    // The mod names of the lines a mod shows: those of each of its stats.
    // Every wording a translation has for a stat is among them ("increased"
    // and "reduced"), also one the mod's values never reach. A line of that
    // wording then asks one mod more, which can leave it without a side and
    // cannot give it a wrong one: a side is given only when every mod asked
    // agrees.
    std::vector<QString> NamesOf(const repoe::Mod &mod, const NamesByStat &names_by_stat)
    {
        std::vector<QString> names;
        for (const repoe::ModStat &stat : mod.stats) {
            const auto shown_by = names_by_stat.find(stat.id);
            if (shown_by == names_by_stat.end()) {
                continue;
            }
            for (const QString &name : shown_by->second) {
                if (std::ranges::find(names, name) == names.end()) {
                    names.push_back(name);
                }
            }
        }
        return names;
    }

    // The domain of the mods the crafting bench adds.
    constexpr QLatin1StringView kCraftedDomain{"crafted"};

    // The affix table of the whole mods file (#551). The file is by far the
    // largest read, and nearly all of it is left behind: of each prefix and
    // suffix only its side and what says which items it can be on are kept
    // (AffixTable), under the mod names of its stats.
    AffixTable BuildAffixes(const std::unordered_map<QString, repoe::Mod> &mods,
                            const std::vector<repoe::CraftingBenchOption> &bench,
                            const NamesByStat &names_by_stat)
    {
        // The item classes the bench offers each of its mods for.
        std::unordered_map<QString, std::vector<QString>> offered_for;
        for (const repoe::CraftingBenchOption &option : bench) {
            if (option.actions.add_explicit_mod) {
                auto &classes = offered_for[*option.actions.add_explicit_mod];
                classes.insert(classes.end(),
                               option.item_classes.begin(),
                               option.item_classes.end());
            }
        }

        AffixTable table;
        for (const auto &[mod_key, mod] : mods) {
            const AffixSide side = SideNamed(mod.generation_type);
            if (side == AffixSide::Undecided) {
                continue;
            }
            const std::vector<QString> names = NamesOf(mod, names_by_stat);
            if (names.empty()) {
                continue;
            }
            std::vector<std::pair<QString, int>> spawn_weights;
            for (const repoe::ModSpawnWeight &spawn : mod.spawn_weights) {
                spawn_weights.emplace_back(spawn.tag, spawn.weight);
            }
            const AffixTable::Tags only_on = AffixTable::NamedTags(spawn_weights);
            // A craft is the bench's for the classes it is offered for, or
            // a former one; any other mod is one an item rolls, and the
            // bench's too if the bench should offer it.
            const bool craft = (mod.domain == kCraftedDomain);
            const auto offered = offered_for.find(mod_key);
            for (const QString &name : names) {
                if (offered != offered_for.end()) {
                    for (const QString &item_class : offered->second) {
                        table.AddCrafted(name, item_class, side);
                    }
                } else if (craft) {
                    table.AddFormerCraft(name, {.side = side, .only_on = only_on});
                }
                if (!craft) {
                    table.AddRolled(name, {.side = side, .domain = mod.domain, .only_on = only_on});
                }
            }
        }
        return table;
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
    if (const auto error = Parse(files.base_items, base_items)) {
        data->m_errors.append("Error parsing RePoE base items: " + *error);
    } else {
        // An entry marked unreleased is kept: an item in a stash has been
        // released, whatever its entry says (Blade Trap, #561).
        for (const auto &[item_key, item_info] : base_items) {
            const QString &name{item_info.name};
            if (name.isEmpty() || name.startsWith("[DO NOT USE]") || name.startsWith("[UNUSED]")
                || name.startsWith("[DNT")) {
                continue;
            }
            data->m_base_items[name].push_back({.class_id = item_info.item_class,
                                                .domain = item_info.domain,
                                                .tags = item_info.tags});
        }
    }

    std::set<QString> mod_names = PseudoModNames();
    NamesByStat names_by_stat;
    bool every_translation_read = true;
    for (size_t i = 0; i < files.stat_translations.size(); ++i) {
        std::vector<repoe::StatTranslation> translations;
        if (const auto error = Parse(files.stat_translations[i], translations)) {
            // Its place among the files given says which one to replace.
            data->m_errors.append(QString("Unable to parse RePoE stat translations (file %1): %2")
                                      .arg(i + 1)
                                      .arg(*error));
            every_translation_read = false;
            continue;
        }
        AddModNames(translations, mod_names, names_by_stat);
    }
    data->SetModNames(mod_names);

    // The affixes (#551). A line's side is the one every mod that can show
    // it agrees on, so the table answers only when it holds every such mod:
    // it is built from the whole mods file, filed by every stat translation
    // file, or not at all. A parse that fails can leave the entries read
    // before the error in `mods`, and they are not used.
    std::unordered_map<QString, repoe::Mod> mods;
    const auto mods_error = Parse(files.mods, mods);
    if (mods_error) {
        data->m_errors.append("Error parsing RePoE mods: " + *mods_error);
    }

    // The crafting bench says which item classes it offers each of its mods
    // for; the mods file does not. Options read before an error are not the
    // bench: they would say a craft is for the classes that came first and
    // no other. Without the bench every craft is one it does not offer.
    std::vector<repoe::CraftingBenchOption> bench;
    if (const auto error = Parse(files.crafting_bench_options, bench)) {
        data->m_errors.append("Error parsing RePoE crafting bench options: " + *error);
        bench.clear();
    }

    if (!mods_error && every_translation_read) {
        data->m_affixes = BuildAffixes(mods, bench, names_by_stat);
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
                .id = {},
                .domain = {},
                .tags = {}};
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
            .id = entry.class_id,
            .domain = entry.domain,
            .tags = entry.tags};
}

AffixSide GameData::SideOf(const ItemClass &item_class,
                           AffixOrigin origin,
                           const QString &line) const
{
    const auto match = m_mods.match(line, ModCatalogue::generic(line));
    if (!match) {
        return AffixSide::Undecided;
    }
    return m_affixes.SideOf(match->name, origin, item_class.id, item_class.domain, item_class.tags);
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
