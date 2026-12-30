// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "searchjson.h"

#include <QRegularExpression>
#include <QStringList>

#include <algorithm>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "filters/filterspec.h"
#include "filters/filterstate.h"
#include "modlist.h"
#include "modnamelist.h"
#include "search.h"
#include "util/json_glaze.h"
#include "util/spdlog_qt.h" // IWYU pragma: keep

// The names the values are stored under: a number would tie what is stored to
// the order of the enumerators.
template<>
struct glz::meta<Search::ViewMode>
{
    using enum Search::ViewMode;
    static constexpr auto value = enumerate("by_tab", ByTab, "by_item", ByItem);
};

template<>
struct glz::meta<FilterGroup>
{
    using enum FilterGroup;
    static constexpr auto value = enumerate("top",
                                            TopForm,
                                            "weapon",
                                            Weapon,
                                            "armour",
                                            Armour,
                                            "sockets",
                                            Sockets,
                                            "requirements",
                                            Requirements,
                                            "map",
                                            Map,
                                            "misc",
                                            Misc,
                                            "stats",
                                            Mods);
};

template<>
struct glz::meta<StatGroupType>
{
    using enum StatGroupType;
    static constexpr auto value
        = enumerate("and", And, "not", Not, "if", If, "count", Count, "weighted_sum", WeightedSum);
};

namespace search_json {

    // Raised when a build of the format before could not read what is written.
    constexpr int FORMAT = 1;

    struct Format
    {
        int version = 0;
    };

    struct StoredSearch
    {
        int version = FORMAT;
        QString name;
        Search::ViewMode view = Search::ViewMode::ByTab;
        std::set<FilterGroup> off;
        std::map<QString, glz::raw_json> filters;
    };

    // What a caller writes of it (ReadFilters), and what is written for one
    // (WriteFilters).
    struct AskedFilters
    {
        std::map<QString, glz::raw_json> filters;
        // By the names they are stored under. Which of them a caller can
        // switch off is not the format's to say (SwitchedGroups).
        std::vector<QString> off;
    };

} // namespace search_json

namespace {

    using namespace search_json;

    struct WriteOptions : glz::opts
    {
        bool escape_control_characters = true;
    };

    // A key that is not known is refused, unless the options say otherwise.
    struct ReadOptions : glz::opts
    {
        bool validate_trailing_whitespace = true;
    };

    template<typename T>
    std::string Write(const T &value)
    {
        std::string json;
        if (const auto error = glz::write<WriteOptions{}>(value, json)) {
            spdlog::error("WriteSearch: {}", glz::format_error(error, json));
        }
        return json;
    }

    // A filter of a search that was not read, and why.
    struct NotRead
    {
        QString id;
        // The filter of that id; null where the catalogue has none.
        const FilterSpec *spec;
        // What was asked of it, as it was written.
        std::string_view asked;
        // What glaze says of it.
        std::string why;
    };

    // Reads the filters of a search, as WriteSearch wrote them by their ids:
    // gives `set` the state of each with its place in the catalogue, and
    // `refuse` each that is not understood, which is one of no id in the
    // catalogue or one whose state is not of its kind. Every reading of a
    // search reads its filters here, and what `refuse` does is all they
    // differ in.
    void ReadStates(const std::map<QString, glz::raw_json> &filters,
                    const FilterCatalog &catalog,
                    const std::function<void(qsizetype, FilterState)> &set,
                    const std::function<void(const NotRead &)> &refuse)
    {
        for (const auto &[id, asked] : filters) {
            const qsizetype index = catalog.indexOf(id);
            if (index < 0) {
                refuse({.id = id, .spec = nullptr, .asked = asked.str, .why = {}});
                continue;
            }
            FilterState state = MakeDefaultState(catalog[index]);
            if (const auto error
                = std::visit([&asked](
                                 auto &value) { return glz::read<ReadOptions{}>(value, asked.str); },
                             state)) {
                refuse({.id = id,
                        .spec = &catalog[index],
                        .asked = asked.str,
                        .why = glz::format_error(error, asked.str)});
                continue;
            }
            set(index, std::move(state));
        }
    }

    // What each of `states` that is not empty asks, as it is stored, by its
    // filter's id: the `filters` of every text a search is written as. The
    // states are those of `catalog`, in its order.
    std::map<QString, glz::raw_json> StoredFilters(const FilterCatalog &catalog,
                                                   const std::vector<FilterState> &states)
    {
        std::map<QString, glz::raw_json> filters;
        for (qsizetype index = 0; index < catalog.size(); ++index) {
            const FilterSpec &spec = catalog[index];
            const FilterState &state = states.at(static_cast<size_t>(index));
            // Not only what is active: stats that are all switched off are
            // kept.
            if (state != MakeDefaultState(spec)) {
                filters[spec.id].str = std::visit([](const auto &value) { return Write(value); },
                                                  state);
            }
        }
        return filters;
    }

} // namespace

QString WriteSearch(const Search &search)
{
    return QString::fromStdString(
        Write(StoredSearch{.name = search.caption(),
                           .view = search.GetViewMode(),
                           .off = search.groupsOff(),
                           .filters = StoredFilters(search.catalog(), search.filterStates())}));
}

std::expected<void, QString> ReadSearch(const QString &json, Search &search)
{
    const std::string text = json.toStdString();
    Format format;
    if (const auto error = glz::read<ReadOptions{{.error_on_unknown_keys = false}}>(format, text)) {
        return std::unexpected(QString::fromStdString(glz::format_error(error, text)));
    }
    if (format.version != FORMAT) {
        return std::unexpected(
            QString("its format is %1 and not %2").arg(format.version).arg(FORMAT));
    }
    StoredSearch stored;
    if (const auto error = glz::read<ReadOptions{}>(stored, text)) {
        return std::unexpected(QString::fromStdString(glz::format_error(error, text)));
    }

    search.RenameCaption(stored.name);
    search.SetViewMode(stored.view);
    search.setGroupsOff(std::move(stored.off));
    ReadStates(
        stored.filters,
        search.catalog(),
        [&search](qsizetype index, FilterState state) {
            search.setFilterState(index, std::move(state));
        },
        // Left out, and said in the log.
        [&stored](const NotRead &filter) {
            if (!filter.spec) {
                spdlog::warn(
                    "ReadSearch: '{}' has a filter '{}', which there is none of; it is left out",
                    stored.name,
                    filter.id);
            } else {
                spdlog::warn("ReadSearch: what '{}' asks of '{}' is left out: {}",
                             stored.name,
                             filter.id,
                             filter.why);
            }
        });
    return {};
}

namespace {

    // A value as it is stored.
    template<typename T>
    QString Stored(const T &value)
    {
        return QString::fromStdString(Write(value));
    }

    // Names for a sentence: `a`, `b`, `c`.
    QString Named(const QStringList &names)
    {
        return '`' + names.join("`, `") + '`';
    }

    // What glaze says of text it did not read, in a few words: where, by line
    // and column, and what it met there ("1:2: unknown_key").
    QString Met(const std::string &format_error)
    {
        return QString::fromStdString(format_error).section('\n', 0, 0);
    }

    // A kind of filter, for a sentence about one: what the kind is called,
    // and how a state of it is written. The state is written here as any is
    // stored, so a member renamed in filters/filterstate.h is renamed in the
    // sentence.
    struct Kind
    {
        QString name;
        // What a caller writes for a filter of the kind, in the plainest
        // form the kind has (PlainValue), and what of it may be left out or
        // put in its place.
        QString plain;
        // A state as it is stored, likewise.
        QString stored;
        // What such a state asks of an item (DescribeFilters).
        QString asks;
    };

    // How the stats are asked, for DescribeFilters: what a group of each
    // type asks (MatchesGroup, filters/filtermatchers.cpp), and how a
    // modifier is named.
    QString ModsAsk()
    {
        // No default: a new type of group does not compile here until it is
        // said.
        const auto asks = [](StatGroupType type) -> QString {
            switch (type) {
            case StatGroupType::And:
                return "every row matches";
            case StatGroupType::Not:
                return "no row matches";
            case StatGroupType::If:
                return "every row whose modifier the item has matches";
            case StatGroupType::Count:
                return "the number of rows that match is within the group's `min` and `max`";
            case StatGroupType::WeightedSum:
                return "the values of the rows that match, each times its row's `weight`, add "
                       "up to within the group's `min` and `max`";
            }
            return {};
        };
        QStringList types;
        for (const StatGroupType type : {StatGroupType::And,
                                         StatGroupType::Not,
                                         StatGroupType::If,
                                         StatGroupType::Count,
                                         StatGroupType::WeightedSum}) {
            types << QString("`%1` (%2)").arg(Stored(type).remove('"'), asks(type));
        }
        return QString("An item matches when it matches every group. A row matches when the item "
                       "has the modifier, with a value within the row's `min` and `max`. A group's "
                       "`type` is %1. `\"enabled\":false` switches a row or a group off. `mod` is "
                       "the modifier's name: its line as the game writes it, with `#` for each "
                       "number (`+#% to Cold Resistance`); a source and a space before that, for "
                       "the lines of that source alone (`implicit +# to maximum Life`; the sources "
                       "are %2); or a total that several lines add up to (`+#% total to Cold "
                       "Resistance`). A name that is no modifier's is refused with the nearest "
                       "names, so part of a name finds the whole")
            .arg(types.join(", "), Named(StatSources()));
    }

    // No case for the rest: a new kind of filter does not compile here until
    // it has a name.
    struct KindOf
    {
        Kind operator()(const TextPayload &) const
        {
            return {"text",
                    Stored(QString("dump")),
                    Stored(TextState{.query = "dump"}),
                    "What the filter reads holds the text, case ignored"};
        }
        Kind operator()(const ComboPayload &) const
        {
            return {"list",
                    Stored(QString("Rare")) + " with one of its choices",
                    Stored(ComboState{.value = "Rare"}) + " with one of its choices",
                    "The choice, written in any case"};
        }
        // A range and sockets have no plainer form than the stored one.
        Kind operator()(const MinMaxPayload &) const
        {
            const QString written = Stored(MinMaxState{.min = 1, .max = 2})
                                    + " with either or both";
            return {"range",
                    written,
                    written,
                    "The item's number is within the bounds; an item that has no such number "
                    "matches no bound"};
        }
        Kind operator()(const BoolPayload &) const
        {
            return {"flag",
                    "true or false",
                    Stored(BoolState{.choice = true}) + " or false",
                    "The item has it, or with false has it not"};
        }
        Kind operator()(const SocketsPayload &) const
        {
            const QString written
                = Stored(SocketsState{.r = 1, .g = 1, .b = 1, .w = 1, .min = 4, .max = 6})
                  + " with any of them";
            return {"sockets",
                    written,
                    written,
                    "At least so many red, green, blue and white sockets, and a number of "
                    "sockets within `min` and `max`, among those the filter is of"};
        }
        Kind operator()(const ModsPayload &) const
        {
            const QString written
                = Stored(ModsState{
                      .groups
                      = {{.type = StatGroupType::Count,
                          .rows = {{.mod = "+# to maximum Life", .min = 60, .max = 90, .weight = 2}},
                          .min = 1,
                          .max = 2}}})
                  + ", where a row needs only its `mod` and a group only its `rows`";
            return {"mods", written, written, ModsAsk()};
        }
    };

    // What a caller wrote for a filter in the plain form of its kind, as the
    // state that is stored for it: true for {"choice":true}, and a text for
    // {"value":"Rare"} of a list or {"query":"dump"} of a text. So a plain
    // value is told from a stored state by what it is, a flag or a text
    // where a state is an object, and is read from there on by the code
    // that reads a state. Nothing where `written` is not the kind's plain
    // form: it is then a stored state, or is refused for being neither.
    struct PlainValue
    {
        std::string_view written;

        template<typename T>
        std::optional<T> as() const
        {
            T value{};
            if (glz::read<ReadOptions{}>(value, written)) {
                return std::nullopt;
            }
            return value;
        }
        std::optional<std::string> operator()(const TextPayload &) const
        {
            const auto text = as<QString>();
            return text ? std::optional(Write(TextState{.query = *text})) : std::nullopt;
        }
        std::optional<std::string> operator()(const ComboPayload &) const
        {
            const auto choice = as<QString>();
            return choice ? std::optional(Write(ComboState{.value = *choice})) : std::nullopt;
        }
        std::optional<std::string> operator()(const BoolPayload &) const
        {
            const auto flag = as<bool>();
            return flag ? std::optional(Write(BoolState{.choice = *flag})) : std::nullopt;
        }
        // No plainer form than the stored one.
        std::optional<std::string> operator()(const MinMaxPayload &) const { return std::nullopt; }
        std::optional<std::string> operator()(const SocketsPayload &) const { return std::nullopt; }
        std::optional<std::string> operator()(const ModsPayload &) const { return std::nullopt; }
    };

    // The name a group is stored under.
    QString GroupName(FilterGroup group)
    {
        return Stored(group).remove('"');
    }

    // The groups a caller can switch off: those the search form has a switch
    // for, which are all but the top row and the stats (SearchForm). A
    // search with one of those two off would ask less than the form shows of
    // it. In the catalogue's order.
    std::vector<FilterGroup> SwitchedGroups(const FilterCatalog &catalog)
    {
        std::vector<FilterGroup> groups;
        for (const FilterSpec &spec : catalog) {
            if ((spec.group != FilterGroup::TopForm) && (spec.group != FilterGroup::Mods)
                && !std::ranges::contains(groups, spec.group)) {
                groups.push_back(spec.group);
            }
        }
        return groups;
    }

    // The names of the list nearest to what was written for a modifier:
    // those that hold it, or else those that hold its words in any order
    // (ModNameList::Matches). A number is read as the `#` a name has for it.
    QStringList NearestNames(const ModNameList &mod_names, const QString &written)
    {
        static const QRegularExpression number(R"(\d+(?:\.\d+)?)");
        constexpr qsizetype most = 8;
        const QString text = QString(written).replace(number, "#");
        const QStringList holding = mod_names.Matches(text, most);
        return holding.isEmpty() ? mod_names.Matches('~' + text, most) : holding;
    }

    // What a caller may not ask of a filter and a store may hold: why
    // `state`, which was read, is refused, or nothing. A choice is put as
    // the search form holds it, and a modifier's name without the white
    // space around it. `name` is the filter as the caller named it.
    QString RefusedOf(const FilterSpec &spec,
                      const QString &name,
                      FilterState &state,
                      const ModNameList &mod_names)
    {
        if (auto *choice = std::get_if<ComboState>(&state)) {
            const auto &list = std::get<ComboPayload>(spec.payload);
            const QString written = choice->value;
            const auto same = [&written](const QString &entry) {
                return entry.compare(written, Qt::CaseInsensitive) == 0;
            };
            if (written.isEmpty() || same(list.anySentinel)) {
                choice->value.clear();
            } else if (const auto entry = std::ranges::find_if(list.choices, same);
                       entry != list.choices.end()) {
                // The Type list's choice is held in lower case, as an
                // item's class is (ComboFilterForm::saveTo).
                choice->value = (list.matchKind == ComboMatchKind::CategoryContains)
                                    ? entry->toLower()
                                    : *entry;
            } else {
                QStringList choices = list.choices;
                choices.removeAll(list.anySentinel);
                const QStringList near = choices.filter(written, Qt::CaseInsensitive);
                return QString("`%1` has no choice `%2`: %3 %4")
                    .arg(name,
                         written,
                         near.isEmpty() ? "its choices are" : "it has",
                         Named(near.isEmpty() ? choices : near));
            }
        } else if (auto *mods = std::get_if<ModsState>(&state)) {
            for (StatGroup &group : mods->groups) {
                // A group without rows takes no part in a search
                // (StatGroup::takesPart): written, it would be passed over,
                // and its bounds with it.
                if (group.rows.empty()) {
                    return QString("a group of `%1` has no rows: a group asks what its `rows` "
                                   "name, each a modifier by its `mod`")
                        .arg(name);
                }
                for (ModRow &row : group.rows) {
                    row.mod = row.mod.trimmed();
                    if (row.mod.isEmpty()) {
                        return QString("a row of `%1` names no modifier: its `mod` is the "
                                       "modifier's name")
                            .arg(name);
                    }
                    if (mod_names.contains(row.mod)) {
                        continue;
                    }
                    const QStringList near = NearestNames(mod_names, row.mod);
                    return QString("`%1` asks for a modifier `%2`, which no item and no game "
                                   "data has: %3")
                        .arg(name,
                             row.mod,
                             near.isEmpty()
                                 ? QString("a modifier's name is its line as the game writes it, "
                                           "with `#` for each number, and may have a source "
                                           "before it (%1)")
                                       .arg(Named(StatSources()))
                                 : "the nearest names are " + Named(near));
                }
            }
        }
        return {};
    }

} // namespace

std::expected<SearchFilters, QString> ReadFilters(const QString &json,
                                                  const FilterCatalog &catalog,
                                                  const ModNameList &mod_names)
{
    const std::string text = json.toStdString();
    AskedFilters asked;
    if (const auto error = glz::read<ReadOptions{}>(asked, text)) {
        return std::unexpected(
            QString("this is no search (%1): one is written as `filters`, a JSON object with "
                    "what each filter asks under the filter's key, and beside it `off`, a list "
                    "of the groups that are switched off")
                .arg(Met(glz::format_error(error, text))));
    }

    SearchFilters read;
    QStringList switched;
    for (const FilterGroup group : SwitchedGroups(catalog)) {
        switched << GroupName(group);
        if (std::erase(asked.off, switched.last()) > 0) {
            read.groups_off.insert(group);
        }
    }
    if (!asked.off.empty()) {
        return std::unexpected(QString("`off` has no group `%1`: the groups that can be "
                                       "switched off are %2")
                                   .arg(asked.off.front(), Named(switched)));
    }

    for (const FilterSpec &spec : catalog) {
        read.states.push_back(MakeDefaultState(spec));
    }
    // The first thing refused is said: one sentence, and the next call says
    // the next.
    QString refused;
    const auto refuse = [&refused](const QString &why) {
        if (refused.isEmpty()) {
            refused = why;
        }
    };

    // A caller names a filter by its key or by its id. What was asked is
    // put under the ids here, which is how a search is stored and how
    // ReadStates reads one, with the name each filter was given, for the
    // sentence that refuses something of it. A name that is neither stays
    // as it is, and is refused below as an id that no filter has.
    //
    // A value in the plain form of the filter's kind is put as the state
    // that is stored for it (PlainValue), so one reading reads both.
    struct Written
    {
        QString name;
        std::string_view value;
    };
    std::map<QString, glz::raw_json> stored;
    std::map<QString, Written> written;
    for (const auto &[name, value] : asked.filters) {
        const qsizetype by_key = catalog.indexOfKey(name);
        const qsizetype index = (by_key < 0) ? catalog.indexOf(name) : by_key;
        if (index < 0) {
            stored[name] = value;
            continue;
        }
        const FilterSpec &spec = catalog[index];
        if (const auto [first, is_new] = written.try_emplace(spec.id, name, value.str); !is_new) {
            refuse(QString("`%1` and `%2` are one filter, asked twice: a filter is asked "
                           "once, under its key or under its id")
                       .arg(first->second.name, name));
            continue;
        }
        stored[spec.id].str = std::visit(PlainValue{value.str}, spec.payload).value_or(value.str);
    }
    ReadStates(
        stored,
        catalog,
        [&](qsizetype index, FilterState state) {
            const FilterSpec &spec = catalog[index];
            if (const QString why = RefusedOf(spec, written.at(spec.id).name, state, mod_names);
                !why.isEmpty()) {
                refuse(why);
            }
            read.states[static_cast<size_t>(index)] = std::move(state);
        },
        [&](const NotRead &filter) {
            if (!filter.spec) {
                QStringList keys;
                for (const FilterSpec &spec : catalog) {
                    keys << spec.key;
                }
                refuse(QString("there is no filter `%1`: the filters are %2")
                           .arg(filter.id, Named(keys)));
                return;
            }
            const Kind kind = std::visit(KindOf{}, filter.spec->payload);
            const Written &as = written.at(filter.id);
            refuse(QString("`%1` is a filter of the kind %2, written %3: %4 is not read (%5)")
                       .arg(as.name,
                            kind.name,
                            kind.plain,
                            QString::fromUtf8(as.value.data(), qsizetype(as.value.size())),
                            Met(filter.why)));
        });
    if (!refused.isEmpty()) {
        return std::unexpected(refused);
    }
    return read;
}

namespace {

    // `state` without the stats that name no modifier: a row without one,
    // and a group without a row that has one. The search form holds a row the
    // user added and has not filled and a group that has none yet; they ask
    // nothing, and a caller is refused both (RefusedOf). What a name is, the
    // matching says (ModRow::named, which ModRow::takesPart asks), and
    // nothing here: a row is left out only where the search passes it over
    // for having none, so what is written asks what the search asks. What is
    // switched off and names a modifier stays: it is the user's, and a
    // caller's to write. Stats left without a group are those of a filter
    // that asks nothing, which is not written.
    FilterState WithoutUnnamedStats(FilterState state)
    {
        if (auto *mods = std::get_if<ModsState>(&state)) {
            for (StatGroup &group : mods->groups) {
                std::erase_if(group.rows, [](const ModRow &row) { return !row.named(); });
            }
            std::erase_if(mods->groups, [](const StatGroup &group) { return group.rows.empty(); });
            if (mods->groups.empty()) {
                *mods = ModsState{};
            }
        }
        return state;
    }

} // namespace

QString WriteFilters(const Search &search)
{
    std::vector<FilterState> states = search.filterStates();
    std::ranges::transform(states, states.begin(), WithoutUnnamedStats);
    AskedFilters asked{.filters = StoredFilters(search.catalog(), states), .off = {}};
    for (const FilterGroup group : search.groupsOff()) {
        asked.off.push_back(GroupName(group));
    }
    return QString::fromStdString(Write(asked));
}

QString DescribeFilters(const FilterCatalog &catalog)
{
    QStringList switched;
    for (const FilterGroup group : SwitchedGroups(catalog)) {
        switched << GroupName(group);
    }
    QStringList lines{
        QString("`filters` of `search` is what each filter of Acquisition's search form asks, "
                "as Acquisition stores a search: {\"<id>\": <state>, ...}, with a key for each "
                "filter that asks something. An item matches when it matches every filter. "
                "`off`, beside `filters`, lists the groups of filters that are switched off and "
                "ask nothing, of %1: {\"filters\": {...}, \"off\": [\"%2\"]}. What is not read "
                "whole is refused, and the sentence names what there is.")
            .arg(Named(switched), switched.value(0)),
        QString(),
        "A state is written by the filter's kind:",
    };

    // Each kind once, at the first filter of it, and the filters by their
    // groups, both in the catalogue's order.
    QStringList kinds;
    std::vector<std::pair<FilterGroup, QStringList>> groups;
    for (const FilterSpec &spec : catalog) {
        const Kind kind = std::visit(KindOf{}, spec.payload);
        if (!kinds.contains(kind.name)) {
            kinds << kind.name;
            lines << QString("  %1: %2. %3.").arg(kind.name, kind.stored, kind.asks);
        }
        QString line = QString("  %1 (%2): %3").arg(spec.id, spec.caption, kind.name);
        if (const auto *list = std::get_if<ComboPayload>(&spec.payload)) {
            QStringList choices = list->choices;
            choices.removeAll(list->anySentinel);
            line += ": " + choices.join(", ");
        } else if (const auto *sockets = std::get_if<SocketsPayload>(&spec.payload)) {
            line += (sockets->scope == SocketsScope::Item) ? ", of the item"
                                                           : ", of one group of linked sockets";
        }
        if (groups.empty() || (groups.back().first != spec.group)) {
            groups.push_back({spec.group, {}});
        }
        groups.back().second << line;
    }

    lines << QString()
          << "The filters, as `id (its name): kind`, and for "
             "a list its choices, by group:";
    for (const auto &[group, filters] : groups) {
        lines << GroupName(group);
        lines << filters;
    }
    return lines.join('\n');
}
