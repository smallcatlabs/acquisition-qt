// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "tradelink.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QUrl>

#include <algorithm>
#include <map>
#include <optional>
#include <string_view>

#include "filters/filterspec.h"
#include "filters/itemcategories.h"
#include "gamedata.h"
#include "itemlegacy/itemlegacy.h"
#include "modlist.h"
#include "pseudomods.h"
#include "util/gunzip.h"
#include "util/json_glaze.h"

// The site's query as it writes it, cut to what is read here. The site writes
// null for a value that was emptied.
namespace trade_query {

    struct StatValue
    {
        std::optional<double> min{};
        std::optional<double> max{};
        std::optional<double> weight{};
        std::optional<glz::raw_json> option{};
    };

    struct Stat
    {
        QString id{};
        std::optional<StatValue> value{};
        std::optional<bool> disabled{};
    };

    struct Stats
    {
        QString type{};
        std::vector<Stat> filters{};
        std::optional<StatValue> value{};
        std::optional<bool> disabled{};
    };

    struct FilterValue
    {
        std::optional<QString> option{};
        std::optional<QString> input{};
        std::optional<double> min{};
        std::optional<double> max{};
        std::optional<int> r{};
        std::optional<int> g{};
        std::optional<int> b{};
        std::optional<int> w{};

        // An emptied filter, and one left at the site's "Any".
        bool asksNothing() const
        {
            return (!option || (*option == QStringLiteral("any"))) && !input && !min && !max && !r
                   && !g && !b && !w;
        }
    };

    struct Filters
    {
        std::optional<bool> disabled{};
        std::map<QString, std::optional<FilterValue>> filters{};
    };

    // A name or a type that has variants. One without is a plain string.
    struct Variant
    {
        std::optional<QString> option{};
        std::optional<QString> discriminator{};
    };

    struct Query
    {
        // Only written: the choice of listings, which are the site's.
        std::optional<glz::raw_json> status{};
        std::optional<QString> term{};
        // Each a string or a Variant. Reader::ReadName reads them, and leaves
        // here what it read of them.
        std::optional<glz::raw_json> name{};
        std::optional<glz::raw_json> type{};
        std::optional<std::vector<Stats>> stats{};
        std::optional<std::map<QString, std::optional<Filters>>> filters{};
    };

} // namespace trade_query

namespace {

    using namespace trade_query;

    template<typename T>
    bool Parse(std::string_view json, T &value)
    {
        return !glz::read<glz::opts{.error_on_unknown_keys = false}>(value, json);
    }

    // Into a string, nothing here can fail to be written.
    template<typename T>
    std::string Written(const T &value)
    {
        struct WriteOptions : glz::opts
        {
            bool escape_control_characters = true;
        };
        std::string json;
        std::ignore = glz::write<WriteOptions{}>(value, json);
        return json;
    }

    const QString UNREADABLE = QStringLiteral("The search in this link could not be read.");

    // The form builds its widgets for every stat, and a few bytes of gzip can
    // hold thousands of them.
    constexpr size_t MAX_STATS = 100;

    // What the site calls the types of a stat group.
    const std::map<QString, StatGroupType> GROUP_TYPES{
        {"and", StatGroupType::And},
        {"not", StatGroupType::Not},
        {"if", StatGroupType::If},
        {"count", StatGroupType::Count},
        {"weight", StatGroupType::WeightedSum},
        {"weight2", StatGroupType::WeightedSum},
    };

    // The site's rarities, each with the choice of the Rarity list it is.
    const std::map<QString, QString> RARITIES{
        {"normal", "Normal"},
        {"magic", "Magic"},
        {"rare", "Rare"},
        {"unique", "Unique"},
        {"uniquefoil", "Unique (Foil)"},
        {"nonunique", "Any Non-Unique"},
    };

    const QStringList AT_MAXIMUM_QUALITY{"armour_filters.ar",
                                         "armour_filters.ev",
                                         "armour_filters.es",
                                         "armour_filters.ward",
                                         "weapon_filters.dps",
                                         "weapon_filters.pdps"};
    const QString QUALITY_DIFFERS = QStringLiteral(
        "Armour, evasion, energy shield, ward and damage per second are compared as the item shows "
        "them; the site compares them at maximum quality.");

    bool IsBounded(const ModRow &row)
    {
        return row.min || row.max;
    }

    // Whether the site's stat `id` is a total of added damage that is no
    // pseudo-mod here, only the plain stat `mod_name` of the same text.
    bool IsTotalReadAsPlain(const QString &id, const QString &mod_name)
    {
        return id.startsWith("pseudo.pseudo_adds_") && !PseudoMods().contains(mod_name);
    }

    // Fills the search it is given from one query.
    class Reader
    {
    public:
        Reader(const FilterCatalog &catalog, const GameData &gameData, TradeSearch &search)
            : m_catalog(catalog)
            , m_game_data(gameData)
            , m_search(search)
        {
            for (const FilterSpec &spec : catalog) {
                m_search.states.push_back(MakeDefaultState(spec));
            }
        }

        // False when a name is neither of the forms the site writes. A name
        // or a type of `query` that is an object is left as what was read of
        // it, so that the query holds what was read and nothing else, as it
        // does of every other member (ReadTradeQuery). Without an option
        // that is nothing: the option is what such an object asks. A name
        // that is empty is not read either, and is not left here.
        bool ReadName(Query &query)
        {
            QStringList words;
            for (auto *part : {&query.name, &query.type}) {
                if (!*part) {
                    continue;
                }
                QString name;
                if (Parse((*part)->str, name)) {
                    if (name.isEmpty()) {
                        part->reset();
                    } else {
                        words.append(name);
                    }
                    continue;
                }
                Variant variant;
                if (!Parse((*part)->str, variant)) {
                    return false;
                }
                if (!variant.option || variant.option->isEmpty()) {
                    variant = {};
                }
                (*part)->str = Written(variant);
                if (!variant.option) {
                    continue;
                }
                words.append(*variant.option);
                if (variant.discriminator) {
                    Note(QString("The variant \"%1\" of \"%2\" is not told apart from the others.")
                             .arg(*variant.discriminator, *variant.option));
                }
            }
            if (query.term) {
                words.append(*query.term);
            }
            // The Name filter reads an item's name and its type, in this
            // order with a space between them (Item::PrettyName).
            Set("acquisition.name", TextState{words.join(' ')});
            return true;
        }

        // Leaves in each value that becomes a state what was read of it
        // (StateFor).
        void ReadFilters(std::map<QString, std::optional<Filters>> &groups)
        {
            for (auto &[group_id, group] : groups) {
                if (!group) {
                    continue;
                }
                const auto asks = [](const auto &filter) {
                    return filter.second && !filter.second->asksNothing();
                };
                const bool off = group->disabled.value_or(false);
                // The site's group of Type and Rarity, which have no switch here.
                if (off && (group_id == "type_filters")) {
                    if (std::ranges::any_of(group->filters, asks)) {
                        Note(QString("\"%1\" is switched off in the link.").arg(group_id));
                    }
                    continue;
                }
                for (auto &filter : group->filters) {
                    if (asks(filter)) {
                        ReadFilter(group_id, filter.first, *filter.second, off);
                    }
                }
            }
        }

        void ReadStats(const std::vector<Stats> &groups)
        {
            ModsState state{.groups = {}};
            for (const Stats &group : groups) {
                const auto type = GROUP_TYPES.find(group.type);
                if (type == GROUP_TYPES.end()) {
                    Note(QString("A stat group of the type \"%1\" has no counterpart here.")
                             .arg(group.type));
                    continue;
                }
                StatGroup read{.type = type->second, .enabled = !group.disabled.value_or(false)};
                if (group.value) {
                    read.min = group.value->min;
                    read.max = group.value->max;
                }
                for (const Stat &stat : group.filters) {
                    ReadStat(stat, read.rows);
                }
                if (read.rows.empty()) {
                    continue;
                }
                if ((group.type == "weight") && std::ranges::any_of(read.rows, IsBounded)) {
                    Note("The site's \"Weighted Sum\" group is opened as a \"Weighted Sum v2\" "
                         "group, which reads the min and max of a stat differently.");
                }
                state.groups.push_back(std::move(read));
            }
            if (!state.groups.empty()) {
                Set("acquisition.stats", std::move(state));
            }
        }

    private:
        void Note(const QString &sentence) { m_search.notes.append(sentence); }

        void NoteOnce(const QString &sentence)
        {
            if (!m_search.notes.contains(sentence)) {
                Note(sentence);
            }
        }

        void Set(const QString &id, FilterState state)
        {
            const qsizetype index = m_catalog.indexOf(id);
            Q_ASSERT(index >= 0);
            m_search.states.at(static_cast<size_t>(index)) = std::move(state);
        }

        void ReadFilter(const QString &group_id,
                        const QString &filter_id,
                        FilterValue &value,
                        bool off)
        {
            const QString id = group_id + '.' + filter_id;
            if (group_id == "trade_filters") {
                Note(QString("\"%1\" is about a listing on the site and has no meaning here.")
                         .arg(id));
                return;
            }
            const qsizetype index = m_catalog.indexOf(id);
            if (index < 0) {
                Note(QString("There is no filter here for \"%1\".").arg(id));
                return;
            }
            FilterState state = StateFor(m_catalog[index], value);
            if (!IsActive(state)) {
                // Where nothing of the value was read, each key of it is
                // said as one that nothing reads (ReadTradeQuery).
                if (!value.asksNothing()) {
                    Note(value.option ? QString("There is no choice here for \"%1\" of \"%2\".")
                                            .arg(*value.option, id)
                                      : QString("What \"%1\" asks could not be read.").arg(id));
                }
                return;
            }
            Set(id, std::move(state));
            if (off) {
                m_search.groups_off.insert(m_catalog[index].group);
            }
            if (AT_MAXIMUM_QUALITY.contains(id)) {
                NoteOnce(QUALITY_DIFFERS);
            }
        }

        // What `value` asks of the filter; nothing when it is not of the
        // filter's kind. This is where a value becomes a state, and it
        // leaves in `value` the members the filter's kind read, so that the
        // query holds what was read and nothing else (ReadTradeQuery): a
        // member written beside them is then a key that nothing read.
        static FilterState StateFor(const FilterSpec &spec, FilterValue &value)
        {
            FilterState state = MakeDefaultState(spec);
            FilterValue read;
            if (auto *bounds = std::get_if<MinMaxState>(&state)) {
                read = {.min = value.min, .max = value.max};
                *bounds = {.min = read.min, .max = read.max};
            } else if (auto *sockets = std::get_if<SocketsState>(&state)) {
                read = {.min = value.min,
                        .max = value.max,
                        .r = value.r,
                        .g = value.g,
                        .b = value.b,
                        .w = value.w};
                *sockets = {.r = read.r,
                            .g = read.g,
                            .b = read.b,
                            .w = read.w,
                            .min = read.min,
                            .max = read.max};
            } else if (auto *flag = std::get_if<BoolState>(&state)) {
                read = {.option = value.option};
                if ((read.option == "true") || (read.option == "false")) {
                    flag->choice = (read.option == "true");
                }
            } else if (auto *choice = std::get_if<ComboState>(&state)) {
                read = {.option = value.option};
                const auto &payload = std::get<ComboPayload>(spec.payload);
                choice->value = ChoiceFor(payload, read.option.value_or(QString()));
            }
            value = std::move(read);
            return state;
        }

        // The choice of the list the site's option is, or nothing.
        static QString ChoiceFor(const ComboPayload &payload, const QString &option)
        {
            if (payload.matchKind == ComboMatchKind::Rarity) {
                const auto rarity = RARITIES.find(option);
                return rarity == RARITIES.end() ? QString() : rarity->second;
            }
            const auto category = std::ranges::find(ItemCategories(), option, &ItemCategory::id);
            // The filter holds a category in lower case, as an item does.
            return (category != ItemCategories().end()) && payload.choices.contains(category->name)
                       ? category->name.toLower()
                       : QString();
        }

        // The mod the site's stat `id` asks for: `mod_name` from the source
        // that begins the id, or by itself for a pseudo stat. Empty when a
        // source is not told apart here ("scourge"), as its lines are not
        // found by another's name.
        static QString ModOf(const QString &id, const QString &mod_name)
        {
            const QString source = id.section('.', 0, 0);
            if (mod_name.isEmpty() || (source == "pseudo")) {
                return mod_name;
            }
            return StatSources().contains(source) ? SourcedName(source, mod_name) : QString();
        }

        void ReadStat(const Stat &stat, std::vector<ModRow> &rows)
        {
            const auto [text, mod_name] = m_game_data.TradeStatOf(stat.id);
            const QString shown = text.isEmpty()
                                      ? QString("\"%1\"").arg(stat.id)
                                      : QString("\"%1\" (%2)").arg(text.simplified(), stat.id);
            const StatValue value = stat.value.value_or(StatValue{});
            if (value.option) {
                Note(QString("The stat %1 is asked with an option, which has no counterpart here.")
                         .arg(shown));
                return;
            }
            const QString mod = ModOf(stat.id, mod_name);
            if (mod.isEmpty()) {
                Note(QString("The stat %1 has no counterpart here.").arg(shown));
                return;
            }
            if (IsTotalReadAsPlain(stat.id, mod)) {
                NoteOnce("The site's totals of added damage, other than those to Attacks, are "
                         "read here as the plain stat of the same text, which can find other "
                         "items.");
            }
            const ModRow read{.mod = mod,
                              .min = value.min,
                              .max = value.max,
                              .weight = value.weight,
                              .enabled = !stat.disabled.value_or(false)};
            // Twice in a group, one mod of an item would count twice.
            const auto same = [&read](const ModRow &row) {
                return row.enabled && read.enabled && (row.mod == read.mod);
            };
            if (std::ranges::any_of(rows, same)) {
                NoteOnce("Two of the site's stats are one mod here, which a group asks for once, "
                         "with the bounds of the first.");
                return;
            }
            rows.push_back(read);
        }

        const FilterCatalog &m_catalog;
        const GameData &m_game_data;
        TradeSearch &m_search;
    };

    // Reader the other way round: one query from the search it is given.
    class Writer
    {
    public:
        Writer(const TradeSearch &search,
               const FilterCatalog &catalog,
               const GameData &gameData,
               QStringList &notes)
            : m_search(search)
            , m_catalog(catalog)
            , m_game_data(gameData)
            , m_notes(notes)
        {}

        Query Write()
        {
            Query query{.status = glz::raw_json{R"({"option":"any"})"}};
            ModsState stats{.groups = {}};
            std::map<QString, std::optional<Filters>> filters;
            for (qsizetype index = 0; index < m_catalog.size(); ++index) {
                const FilterSpec &spec = m_catalog[index];
                const FilterState &state = m_search.states.at(static_cast<size_t>(index));
                if (const auto *mods = std::get_if<ModsState>(&state)) {
                    stats = *mods;
                } else if (!IsActive(state)) {
                    continue;
                } else if (spec.id == "acquisition.name") {
                    query.term = std::get<TextState>(state).query;
                } else {
                    WriteFilter(spec, state, filters);
                }
            }
            if (!filters.empty()) {
                query.filters = std::move(filters);
            }
            // Last, as a stat can depend on the Type.
            query.stats = WriteStats(stats);
            return query;
        }

    private:
        void NoteOnce(const QString &sentence)
        {
            if (!m_notes.contains(sentence)) {
                m_notes.append(sentence);
            }
        }

        void WriteFilter(const FilterSpec &spec,
                         const FilterState &state,
                         std::map<QString, std::optional<Filters>> &groups)
        {
            const bool off = m_search.groups_off.contains(spec.group);
            if (spec.id == "acquisition.legacy") {
                WriteLegacy(std::get<ComboState>(state).value, off, groups);
                return;
            }
            if (spec.id.startsWith("acquisition.")) {
                if (!off) {
                    NoteOnce(QString("The site has no filter \"%1\".").arg(spec.caption));
                }
                return;
            }
            const FilterValue value = ValueFor(spec, state);
            if (value.asksNothing()) {
                NoteOnce(
                    QString("The site has no type \"%1\".").arg(std::get<ComboState>(state).value));
                return;
            }
            if (spec.id == "type_filters.category") {
                m_category = *value.option;
                const auto type = std::ranges::find(ItemCategories(), m_category, &ItemCategory::id);
                if (!type->left_out.isEmpty()) {
                    NoteOnce(QString("The site's type for \"%1\" leaves out %2.")
                                 .arg(type->name, type->left_out));
                }
            }
            Put(spec.id, value, off, groups);
            if (AT_MAXIMUM_QUALITY.contains(spec.id)) {
                NoteOnce(QUALITY_DIFFERS);
            }
        }

        // Asks `value` of the site's filter `id`, "group.filter".
        static void Put(const QString &id,
                        const FilterValue &value,
                        bool off,
                        std::map<QString, std::optional<Filters>> &groups)
        {
            auto &group = groups[id.section('.', 0, 0)];
            if (!group) {
                group = Filters{.disabled = off, .filters = {}};
            }
            group->filters[id.section('.', 1)] = value;
        }

        // The Legacy filter is the application's own, and the site has a
        // filter of its own for some of the kinds: the kind chosen is asked
        // of that one. A kind the site has no filter for, and the choice of
        // any kind, is left out with a note (#836).
        void WriteLegacy(const QString &choice,
                         bool off,
                         std::map<QString, std::optional<Filters>> &groups)
        {
            if (choice == LegacyKindName(LegacyKind::Crucible)) {
                Put("misc_filters.crucible_item", FilterValue{.option = "true"}, off, groups);
            } else if (choice == LegacyKindName(LegacyKind::Scourged)) {
                Put("misc_filters.scourge_tier", FilterValue{.min = 1}, off, groups);
            } else if (!off) {
                NoteOnce(QString("The site has no filter for \"Legacy: %1\".").arg(choice));
            }
        }

        // Nothing when a list holds a text that is none of the site's options.
        static FilterValue ValueFor(const FilterSpec &spec, const FilterState &state)
        {
            FilterValue value;
            if (const auto *bounds = std::get_if<MinMaxState>(&state)) {
                value.min = bounds->min;
                value.max = bounds->max;
            } else if (const auto *sockets = std::get_if<SocketsState>(&state)) {
                value = {.min = sockets->min,
                         .max = sockets->max,
                         .r = sockets->r,
                         .g = sockets->g,
                         .b = sockets->b,
                         .w = sockets->w};
            } else if (const auto *flag = std::get_if<BoolState>(&state)) {
                value.option = *flag->choice ? "true" : "false";
            } else if (const auto *choice = std::get_if<ComboState>(&state)) {
                value.option = OptionFor(std::get<ComboPayload>(spec.payload), choice->value);
            }
            return value;
        }

        static std::optional<QString> OptionFor(const ComboPayload &payload, const QString &choice)
        {
            if (payload.matchKind == ComboMatchKind::Rarity) {
                const auto rarity = std::ranges::find(RARITIES, choice, [](const auto &entry) {
                    return entry.second;
                });
                return rarity == RARITIES.end() ? std::nullopt : std::optional(rarity->first);
            }
            const auto category = std::ranges::find_if(ItemCategories(),
                                                       [&choice](const ItemCategory &entry) {
                                                           return entry.name.toLower() == choice;
                                                       });
            return category == ItemCategories().end() ? std::nullopt : std::optional(category->id);
        }

        std::vector<Stats> WriteStats(const ModsState &state)
        {
            std::vector<Stats> groups;
            for (const StatGroup &group : state.groups) {
                const bool sum = (group.type == StatGroupType::WeightedSum);
                Stats written;
                for (const ModRow &row : group.rows) {
                    if (!row.mod.isEmpty()) {
                        WriteStat(row, sum, written.filters);
                    }
                }
                if (written.filters.empty()) {
                    continue;
                }
                // The weighted sum here is the site's second.
                const auto type = std::ranges::find(GROUP_TYPES, group.type, [](const auto &entry) {
                    return entry.second;
                });
                written.type = sum ? "weight2" : type->first;
                if ((sum || (group.type == StatGroupType::Count)) && (group.min || group.max)) {
                    written.value = StatValue{.min = group.min, .max = group.max};
                }
                if (!group.enabled) {
                    written.disabled = true;
                }
                groups.push_back(std::move(written));
            }
            // The first group of the site's form is always this one.
            if (groups.empty() || (groups.front().type != "and")) {
                groups.insert(groups.begin(), Stats{.type = "and"});
            }
            return groups;
        }

        void WriteStat(const ModRow &row, bool weighted, std::vector<Stat> &stats)
        {
            // A source is found whatever its case, as a name is, but some mods
            // begin with such a word themselves.
            const QString first = row.mod.section(' ', 0, 0).toLower();
            const bool sourced = StatSources().contains(first) && !m_game_data.IsModName(row.mod);
            const QString name = sourced ? row.mod.section(' ', 1) : row.mod;
            // Of any source, a mod is the site's pseudo stat of the same text,
            // which adds up the sources too, or else the first there is.
            const QStringList sources = sourced ? QStringList{first}
                                                : QStringList{"pseudo"} + StatSources();
            const QString negated_name = m_game_data.NegatedNameOf(name);
            QString id = IdOfStat(sources, name);
            const bool negated = id.isEmpty() && !negated_name.isEmpty();
            if (negated) {
                id = IdOfStat(sources, negated_name);
            }
            if (id.isEmpty()) {
                NoteOnce(QString("The site has no stat \"%1\".").arg(row.mod.simplified()));
                return;
            }
            if (!sourced && !id.startsWith("pseudo.")) {
                NoteOnce("A stat with no source before its name is one of any source here; the "
                         "link asks for the explicit one, or for that of the first source the site "
                         "has.");
            }

            StatValue value{.min = row.min, .max = row.max};
            if (weighted) {
                value.weight = row.weight.value_or(1);
            }
            if (negated) {
                // The site's value is this one's below zero (T37), so what
                // is asked there is not only of the lines with this text.
                NoteOnce(QString("\"%1\" is asked for as the site's \"%2\", below zero.")
                             .arg(name, negated_name));
                const auto below = [](double number) { return 0.0 - number; };
                value.min = row.max.transform(below);
                value.max = below(std::max(0.0, row.min.value_or(0)));
                value.weight = value.weight.transform(below);
            }
            Stat stat{.id = id};
            if (value.min || value.max || value.weight) {
                stat.value = value;
                stat.disabled = false;
            }
            if (!row.enabled) {
                stat.disabled = true;
            }
            stats.push_back(std::move(stat));
        }

        // The site's stat for the mod `name` from the first of `sources` that
        // has it (ModOf); empty when none has.
        QString IdOfStat(const QStringList &sources, const QString &name)
        {
            const QStringList all = m_game_data.TradeIdsOf(name);
            for (const QString &source : sources) {
                QStringList ids = all.filter(QRegularExpression("^" + source + "\\."));
                ids.removeIf([this](const QString &id) {
                    return IsTotalReadAsPlain(id, m_game_data.TradeStatOf(id).mod_name);
                });
                if (ids.size() > 1) {
                    return OneOf(ids, name);
                }
                if (!ids.isEmpty()) {
                    return ids.first();
                }
            }
            return {};
        }

        // The site can have several stats of one text. One it marks "(Local)"
        // is of the item the line is on: an armour's defences, and the rest of a
        // weapon. The Type tells. Else the first is written.
        QString OneOf(QStringList ids, const QString &name)
        {
            const auto is_local = [this](const QString &id) {
                return m_game_data.TradeStatOf(id).text.endsWith("(Local)");
            };
            if (!m_category.isEmpty()) {
                static const QRegularExpression defence("Armour|Evasion Rating|Energy Shield",
                                                        QRegularExpression::CaseInsensitiveOption);
                const bool local = m_category.startsWith(name.contains(defence) ? "armour"
                                                                                : "weapon");
                if (std::ranges::contains(ids, local, is_local)) {
                    ids.removeIf([&](const QString &id) { return is_local(id) != local; });
                }
            }
            if (ids.size() > 1) {
                NoteOnce(
                    QString("The site has several stats \"%1\"; the link asks for \"%2\" (%3).")
                        .arg(name, m_game_data.TradeStatOf(ids.first()).text, ids.first()));
            }
            return ids.first();
        }

        const TradeSearch &m_search;
        const FilterCatalog &m_catalog;
        const GameData &m_game_data;
        QStringList &m_notes;
        QString m_category; // the site's, when the Type is one of them
    };

    // The keys of `asked` that `read` has not, each by its path. `read` is
    // what was read of `asked`, written again, so a key it lacks is one that
    // no member of the query stands for: it was written, and asks nothing
    // here. A null is what the site writes for a value that was emptied.
    //
    // This holds as far as the query is what was read. Two members of it are
    // text as it was written, and each is accounted for where it is used:
    // `status`, the site's choice of listings, which nothing reads and
    // nothing says, and a stat's `option`, which always gets a note.
    void AddUnread(const QJsonValue &asked,
                   const QJsonValue &read,
                   const QString &path,
                   QStringList &unread)
    {
        if (asked.isArray()) {
            const QJsonArray entries = asked.toArray();
            for (qsizetype i = 0; i < entries.size(); ++i) {
                AddUnread(entries.at(i),
                          read.toArray().at(i),
                          QString("%1[%2]").arg(path).arg(i),
                          unread);
            }
            return;
        }
        const QJsonObject keys = asked.toObject();
        const QJsonObject known = read.toObject();
        for (auto key = keys.begin(); key != keys.end(); ++key) {
            const QString at = path.isEmpty() ? key.key() : path + '.' + key.key();
            if (key.value().isNull()) {
                continue;
            }
            if (!known.contains(key.key())) {
                unread.append(at);
            } else {
                AddUnread(key.value(), known.value(key.key()), at, unread);
            }
        }
    }

    // The id at the end of a link, or why there is none.
    std::expected<QString, QString> IdOf(const QString &link)
    {
        static const QRegularExpression id(R"(^[\w-]+=*$)");
        // The site's address, then a realm (not for pc), a league and the id,
        // then "live" for the live view of the same search.
        static const QRegularExpression
            url(R"(^(?:https?://)?(?:\w+\.)?pathofexile\.com/(trade2?)/search/)"
                R"((?:(xbox|sony|poe2)/)?[^/?#]+/([^/?#]+)(?:/live)?/?(?:[?#].*)?$)",
                QRegularExpression::CaseInsensitiveOption);

        const QString text = link.trimmed();
        if (id.match(text).hasMatch()) {
            return text;
        }
        const auto match = url.match(text);
        if (!match.hasMatch()) {
            return std::unexpected("This is not a search link of the Path of Exile trade site.");
        }
        if ((match.captured(1).toLower() == "trade2") || (match.captured(2).toLower() == "poe2")) {
            return std::unexpected(
                "This is a link of the Path of Exile 2 trade site; only links of "
                "the Path of Exile 1 trade site can be opened here.");
        }
        return match.captured(3);
    }

} // namespace

std::expected<TradeSearch, QString> ReadTradeLink(const QString &link,
                                                  const FilterCatalog &catalog,
                                                  const GameData &gameData)
{
    const auto id = IdOf(link);
    if (!id) {
        return std::unexpected(id.error());
    }
    const auto decoded
        = QByteArray::fromBase64Encoding(id->toLatin1(),
                                         QByteArray::Base64UrlEncoding
                                             | QByteArray::AbortOnBase64DecodingErrors);
    if (!decoded || !(*decoded).startsWith("\x1f\x8b")) {
        return std::unexpected("This link does not hold its search. The site's older, short links "
                               "are only a name the site knew the search by.");
    }
    const auto json = Util::Gunzip(*decoded);
    if (!json) {
        return std::unexpected(UNREADABLE);
    }
    return ReadTradeQuery(*json, catalog, gameData);
}

std::expected<TradeSearch, QString> ReadTradeQuery(const QByteArray &json,
                                                   const FilterCatalog &catalog,
                                                   const GameData &gameData)
{
    Query query;
    TradeSearch search;
    Reader reader(catalog, gameData, search);

    // The text is parsed once, here, and whole: text after a search makes
    // it none. `asked` is the search as it was written. What is read is
    // `asked` written again, and what is compared with `asked` afterwards is
    // the query that was read, written again: so a key is read from the
    // same search it is looked for in, and one that nothing read is found.
    QJsonParseError met;
    const QJsonDocument document = QJsonDocument::fromJson(json, &met);
    if ((met.error != QJsonParseError::NoError) || !document.isObject()) {
        return std::unexpected(UNREADABLE);
    }
    QJsonObject asked = document.object();
    // The site's API takes a search as the `query` of an object, beside the
    // order of the listings, and whoever writes a search by hand writes it
    // so: the search is then that `query`.
    if (const QJsonValue wrapped = asked.value("query"); wrapped.isObject()) {
        for (auto key = asked.begin(); key != asked.end(); ++key) {
            if (key.key() == "sort") {
                search.notes.append("\"sort\" is about the order of the site's listings and "
                                    "has no meaning here.");
            } else if ((key.key() != "query") && !key.value().isNull()) {
                search.unread.append(key.key());
            }
        }
        asked = wrapped.toObject();
    }

    const QByteArray text = QJsonDocument(asked).toJson(QJsonDocument::Compact);
    if (!Parse({text.constData(), static_cast<size_t>(text.size())}, query)
        || !reader.ReadName(query)) {
        return std::unexpected(UNREADABLE);
    }
    if (query.filters) {
        reader.ReadFilters(*query.filters);
    }
    if (query.stats) {
        size_t count = 0;
        for (const trade_query::Stats &group : *query.stats) {
            count += group.filters.size();
        }
        if (count > MAX_STATS) {
            return std::unexpected(
                QString("The search in this link has more than %1 stats.").arg(MAX_STATS));
        }
        reader.ReadStats(*query.stats);
    }

    AddUnread(asked,
              QJsonDocument::fromJson(QByteArray::fromStdString(Written(query))).object(),
              QString(),
              search.unread);
    for (const QString &key : std::as_const(search.unread)) {
        search.notes.append(QString("Nothing here reads \"%1\" of the link's search.").arg(key));
    }
    return search;
}

QByteArray TradeQueryExample()
{
    return QByteArray::fromStdString(Written(
        Query{.status = glz::raw_json{R"({"option":"any"})"},
              .term = "kaom",
              .name = glz::raw_json{R"("Kaom's Heart")"},
              .type = glz::raw_json{R"("Glorious Plate")"},
              .stats = {{{.type = "count",
                          .filters = {{.id = "explicit.stat_3299347043",
                                       .value = StatValue{.min = 60, .max = 90},
                                       .disabled = false}},
                          .value = StatValue{.min = 1},
                          .disabled = false}}},
              .filters = {{{"misc_filters",
                            Filters{.disabled = false,
                                    .filters = {{"ilvl", FilterValue{.min = 75, .max = 86}}}}},
                           {"type_filters",
                            Filters{.filters = {{"category",
                                                 FilterValue{.option = "accessory.ring"}}}}}}}}));
}

TradeLink WriteTradeLink(const TradeSearch &search,
                         const FilterCatalog &catalog,
                         const GameData &gameData,
                         const QString &realm,
                         const QString &league)
{
    TradeLink written;
    const QByteArray id = Util::Gzip(WriteTradeQuery(search, catalog, gameData, written.notes))
                              .toBase64(QByteArray::Base64UrlEncoding
                                        | QByteArray::OmitTrailingEquals);
    // The realm is not for pc (T36).
    written.link = "https://www.pathofexile.com/trade/search/"
                   + (realm == "pc" ? QString() : realm + '/')
                   + QString::fromLatin1(QUrl::toPercentEncoding(league) + '/' + id);
    return written;
}

QByteArray WriteTradeQuery(const TradeSearch &search,
                           const FilterCatalog &catalog,
                           const GameData &gameData,
                           QStringList &notes)
{
    return QByteArray::fromStdString(Written(Writer(search, catalog, gameData, notes).Write()));
}
