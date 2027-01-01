// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "searchjson.h"

#include <QRegularExpression>
#include <QStringList>

#include <algorithm>
#include <expected>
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
    std::string write(const T &value)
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
    void readStates(const std::map<QString, glz::raw_json> &filters,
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
            FilterState state = makeDefaultState(catalog[index]);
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
    std::map<QString, glz::raw_json> storedFilters(const FilterCatalog &catalog,
                                                   const std::vector<FilterState> &states)
    {
        std::map<QString, glz::raw_json> filters;
        for (qsizetype index = 0; index < catalog.size(); ++index) {
            const FilterSpec &spec = catalog[index];
            const FilterState &state = states.at(static_cast<size_t>(index));
            // Not only what is active: stats that are all switched off are
            // kept.
            if (state != makeDefaultState(spec)) {
                filters[spec.id].str = std::visit([](const auto &value) { return write(value); },
                                                  state);
            }
        }
        return filters;
    }

} // namespace

QString writeSearch(const Search &search)
{
    return QString::fromStdString(
        write(StoredSearch{.name = search.caption(),
                           .view = search.getViewMode(),
                           .off = search.groupsOff(),
                           .filters = storedFilters(search.catalog(), search.filterStates())}));
}

std::expected<void, QString> readSearch(const QString &json, Search &search)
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

    search.renameCaption(stored.name);
    search.setViewMode(stored.view);
    search.setGroupsOff(std::move(stored.off));
    readStates(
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
    QString stored(const T &value)
    {
        return QString::fromStdString(write(value));
    }

    // Names for a sentence: `a`, `b`, `c`.
    QString named(const QStringList &names)
    {
        return '`' + names.join("`, `") + '`';
    }

    // What a list offers a caller: its choices without the one that asks
    // nothing.
    QStringList choicesOf(const ComboPayload &list)
    {
        QStringList choices = list.choices;
        choices.removeAll(list.anySentinel);
        return choices;
    }

    // What glaze says of text it did not read, in a few words: where, by line
    // and column, and what it met there ("1:2: unknown_key").
    QString met(const std::string &format_error)
    {
        return QString::fromStdString(format_error).section('\n', 0, 0);
    }

    // A kind of filter, for a sentence about one: what the kind is called,
    // and how what a filter of it asks is written, plainly and as it is
    // stored. A state is written here as any is stored, so a member renamed
    // in filters/filterstate.h is renamed in the sentence.
    struct Kind
    {
        QString name;
        // What a caller writes for a filter of the kind, in the plainest
        // form the kind has (StoredOf), and what of it may be left out or
        // put in its place.
        QString plain;
        // What that asks of an item (DescribeFilters).
        QString asks;
        // A state as it is stored, likewise, where that is another form
        // than the plain one, and what it asks that the plain form cannot.
        QString stored = {};
        QString stored_asks = {};
    };

    // What the stats ask as they are stored, in groups, for
    // DescribeFilters: what a group of each type asks (MatchesGroup,
    // filters/filtermatchers.cpp).
    QString groupsAsk()
    {
        // No default: a new type of group does not compile here until it is
        // said.
        const auto asks = [](StatGroupType type) -> QString {
            switch (type) {
            case StatGroupType::And:
                return "every row matches";
            case StatGroupType::Not:
                return "none does";
            case StatGroupType::If:
                return "every row whose modifier the item has does";
            case StatGroupType::Count:
                return "the number that match is within the group's `min` and `max`";
            case StatGroupType::WeightedSum:
                return "so is the sum of the values that match, each times its row's `weight`";
            }
            return {};
        };
        QStringList types;
        for (const StatGroupType type : {StatGroupType::And,
                                         StatGroupType::Not,
                                         StatGroupType::If,
                                         StatGroupType::Count,
                                         StatGroupType::WeightedSum}) {
            types << QString("`%1`, %2").arg(stored(type).remove('"'), asks(type));
        }
        return QString("An item matches every group, and a row matches when the item has its "
                       "`mod` within the row's `min` and `max`. By its `type` a group asks: %1. "
                       "`\"enabled\":false` switches either off")
            .arg(types.join("; "));
    }

    // No case for the rest: a new kind of filter does not compile here until
    // it has a name.
    struct KindOf
    {
        Kind operator()(const TextPayload &) const
        {
            return {.name = "text",
                    .plain = stored(QString("dump")),
                    .asks = "What the filter reads holds the text, case ignored",
                    .stored = stored(TextState{.query = "dump"})};
        }
        Kind operator()(const ComboPayload &) const
        {
            return {.name = "list",
                    .plain = stored(QString("Rare")) + " with one of its choices",
                    .asks = "Case ignored",
                    .stored = stored(ComboState{.value = "Rare"})};
        }
        // A range and sockets have no plainer form than the stored one.
        Kind operator()(const MinMaxPayload &) const
        {
            return {.name = "range",
                    .plain = stored(MinMaxState{.min = 1, .max = 2}) + " with either or both",
                    .asks = "The item's number is within them; without one it matches no "
                            "bound, unless its filter says what none is"};
        }
        Kind operator()(const BoolPayload &) const
        {
            return {.name = "flag",
                    .plain = "true or false",
                    .asks = "Whether the item has it",
                    .stored = stored(BoolState{.choice = true})};
        }
        Kind operator()(const SocketsPayload &) const
        {
            return {.name = "sockets",
                    .plain = stored(SocketsState{.r = 1, .g = 1, .b = 1, .w = 1, .min = 4, .max = 6})
                             + " with any of them",
                    .asks = "At least that many red, green, blue and white sockets, and `min` "
                            "to `max` in all, among those the filter is of"};
        }
        Kind operator()(const ModsPayload &) const
        {
            return {.name = "mods",
                    .plain = QString(
                                 "{%1:%2,%3:true}, a range or true under the name of each modifier")
                                 .arg(stored(QString("+# to maximum Life")),
                                      stored(MinMaxState{.min = 60, .max = 90}),
                                      stored(QString("+#% to Cold Resistance"))),
                    .asks = QString("The item has every modifier named, within the range. A "
                                    "name is the modifier's line as the game writes it, with "
                                    "`#` for each number; that after a source and a space, for "
                                    "that source's lines alone (`implicit +# to maximum Life`; "
                                    "of %1); or a total of several lines (`+#% total to Cold "
                                    "Resistance`)")
                                .arg(named(statSources())),
                    .stored = stored(ModsState{.groups = {{.type = StatGroupType::Count,
                                                           .rows = {{.mod = "+# to maximum Life",
                                                                     .min = 60,
                                                                     .max = 90,
                                                                     .weight = 2}},
                                                           .min = 1,
                                                           .max = 2}}})
                              + ", where a row needs only its `mod` and a group only its `rows`",
                    .stored_asks = groupsAsk()};
        }
    };

    // What was written, read as a `T`; nothing where it is not one.
    template<typename T>
    std::optional<T> readAs(std::string_view written)
    {
        T value{};
        if (glz::read<ReadOptions{}>(value, written)) {
            return std::nullopt;
        }
        return value;
    }

    // The keys a state of the kind `State` is stored with: those of one
    // written as any is stored, so a member renamed in
    // filters/filterstate.h is renamed here.
    template<typename State>
    QStringList storedKeys()
    {
        QStringList keys;
        if (const auto members = readAs<std::map<QString, glz::raw_json>>(write(State{}))) {
            for (const auto &member : *members) {
                keys << member.first;
            }
        }
        return keys;
    }

    // What a caller wrote for a filter, as the state that is stored for it:
    // a value in the plain form of the filter's kind is put as that state,
    // and anything else stays as it was written, which is then a stored
    // state, or is refused by the reading for being neither. So a plain
    // value is read from here on by the code that reads a state.
    //
    // A plain value is told from a state by what it is. A flag is true or
    // false, for {"choice":true}; a list's is the choice and a text's the
    // text, for {"value":"Rare"} and {"query":"dump"}: each a flag or a
    // text where a state is an object. A range and sockets have no plainer
    // form. The modifiers' short form is an object as their state is, and is
    // told from it by the keys: a state has its own (StoredKeys), and the
    // short form has names of modifiers.
    //
    // The one thing refused here is of the short form, which has values of
    // its own: `name` is the filter as the caller named it, for that
    // sentence.
    struct StoredOf
    {
        const QString &name;
        std::string_view written;

        using Read = std::expected<std::string, QString>;
        std::string asWritten() const { return std::string(written); }

        Read operator()(const TextPayload &) const
        {
            const auto text = readAs<QString>(written);
            return text ? write(TextState{.query = *text}) : asWritten();
        }
        Read operator()(const ComboPayload &) const
        {
            const auto choice = readAs<QString>(written);
            return choice ? write(ComboState{.value = *choice}) : asWritten();
        }
        Read operator()(const BoolPayload &) const
        {
            const auto flag = readAs<bool>(written);
            return flag ? write(BoolState{.choice = *flag}) : asWritten();
        }
        Read operator()(const MinMaxPayload &) const { return asWritten(); }
        Read operator()(const SocketsPayload &) const { return asWritten(); }
        // The short form: under the name of each modifier a range, or true
        // for an item that has it. It is one group that asks all of them,
        // which is the group the search form starts with for the stats
        // (ModsState). The names are checked where a row's are (RefusedOf).
        // An object without a key is the state without one, as before.
        Read operator()(const ModsPayload &) const
        {
            const auto asked = readAs<std::map<QString, glz::raw_json>>(written);
            static const QStringList of_a_state = storedKeys<ModsState>();
            if (!asked || asked->empty()
                || std::ranges::any_of(of_a_state, [&asked](const QString &key) {
                       return asked->contains(key);
                   })) {
                return asWritten();
            }
            StatGroup all{.type = StatGroupType::And};
            for (const auto &[mod, value] : *asked) {
                const auto has = readAs<bool>(value.str);
                const auto range = readAs<MinMaxState>(value.str);
                if (!has.value_or(false) && !range) {
                    return std::unexpected(
                        QString("`%1` asks of the modifier `%2` what is not read, %3: a "
                                "modifier takes %4, or true for an item that has it, and what "
                                "else the stats ask (an item without it, a count, a weighted "
                                "sum) is written as it is stored, under `%5`")
                            .arg(name,
                                 mod,
                                 QString::fromStdString(value.str),
                                 std::visit(KindOf{}, FilterPayload(MinMaxPayload{})).plain,
                                 of_a_state.join("`, `")));
                }
                all.rows.push_back({.mod = mod,
                                    .min = range ? range->min : std::nullopt,
                                    .max = range ? range->max : std::nullopt});
            }
            return write(ModsState{.groups = {std::move(all)}});
        }
    };

    // The name a group is stored under.
    QString groupName(FilterGroup group)
    {
        return stored(group).remove('"');
    }

    // The groups a caller can switch off: those the search form has a switch
    // for, which are all but the top row and the stats (SearchForm). A
    // search with one of those two off would ask less than the form shows of
    // it. In the catalogue's order.
    std::vector<FilterGroup> switchedGroups(const FilterCatalog &catalog)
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
    QStringList nearestNames(const ModNameList &mod_names, const QString &written)
    {
        static const QRegularExpression number(R"(\d+(?:\.\d+)?)");
        constexpr qsizetype most = 8;
        const QString text = QString(written).replace(number, "#");
        const QStringList holding = mod_names.matches(text, most);
        return holding.isEmpty() ? mod_names.matches('~' + text, most) : holding;
    }

    // What a caller may not ask of a filter and a store may hold: why
    // `state`, which was read, is refused, or nothing. A choice is put as
    // the search form holds it, and a modifier's name without the white
    // space around it. `name` is the filter as the caller named it.
    QString refusedOf(const FilterSpec &spec,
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
                const QStringList choices = choicesOf(list);
                const QStringList near = choices.filter(written, Qt::CaseInsensitive);
                return QString("`%1` has no choice `%2`: %3 %4")
                    .arg(name,
                         written,
                         near.isEmpty() ? "its choices are" : "it has",
                         named(near.isEmpty() ? choices : near));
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
                    const QStringList near = nearestNames(mod_names, row.mod);
                    return QString("`%1` asks for a modifier `%2`, which no item and no game "
                                   "data has: %3")
                        .arg(name,
                             row.mod,
                             near.isEmpty()
                                 ? QString("a modifier's name is its line as the game writes it, "
                                           "with `#` for each number, and may have a source "
                                           "before it (%1)")
                                       .arg(named(statSources()))
                                 : "the nearest names are " + named(near));
                }
            }
        }
        return {};
    }

} // namespace

std::expected<SearchFilters, QString> readFilters(const QString &json,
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
                .arg(met(glz::format_error(error, text))));
    }

    SearchFilters read;
    QStringList switched;
    for (const FilterGroup group : switchedGroups(catalog)) {
        switched << groupName(group);
        if (std::erase(asked.off, switched.last()) > 0) {
            read.groups_off.insert(group);
        }
    }
    if (!asked.off.empty()) {
        return std::unexpected(QString("`off` has no group `%1`: the groups that can be "
                                       "switched off are %2")
                                   .arg(asked.off.front(), named(switched)));
    }

    for (const FilterSpec &spec : catalog) {
        read.states.push_back(makeDefaultState(spec));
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
    // that is stored for it (StoredOf), so one reading reads both.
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
        auto state = std::visit(StoredOf{name, value.str}, spec.payload);
        if (!state) {
            refuse(state.error());
            continue;
        }
        stored[spec.id].str = std::move(*state);
    }
    readStates(
        stored,
        catalog,
        [&](qsizetype index, FilterState state) {
            const FilterSpec &spec = catalog[index];
            if (const QString why = refusedOf(spec, written.at(spec.id).name, state, mod_names);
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
                           .arg(filter.id, named(keys)));
                return;
            }
            Kind kind = std::visit(KindOf{}, filter.spec->payload);
            // A list by a choice of its own, and with its choices, as a
            // choice it does not have is refused (RefusedOf): the kind's
            // example is another list's.
            if (const auto *list = std::get_if<ComboPayload>(&filter.spec->payload)) {
                if (const QStringList choices = choicesOf(*list); !choices.isEmpty()) {
                    kind.plain = QString("%1 with one of its choices, %2")
                                     .arg(::stored(choices.first()), named(choices));
                }
            }
            const Written &as = written.at(filter.id);
            // What glaze met is of a state, an object. It is said where an
            // object was written or is what the kind takes, and not where
            // it would name a brace that the caller is not to write.
            const bool of_an_object = as.value.starts_with('{') || kind.plain.startsWith('{');
            refuse(QString("`%1` is a filter of the kind %2, written %3: %4 is not read%5")
                       .arg(as.name,
                            kind.name,
                            kind.plain,
                            QString::fromUtf8(as.value.data(), qsizetype(as.value.size())),
                            of_an_object ? QString(" (%1)").arg(met(filter.why)) : QString()));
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
    FilterState withoutUnnamedStats(FilterState state)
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

QString writeFilters(const Search &search)
{
    std::vector<FilterState> states = search.filterStates();
    std::ranges::transform(states, states.begin(), withoutUnnamedStats);
    AskedFilters asked{.filters = storedFilters(search.catalog(), states), .off = {}};
    for (const FilterGroup group : search.groupsOff()) {
        asked.off.push_back(groupName(group));
    }
    return QString::fromStdString(write(asked));
}

QString describeFilters(const FilterCatalog &catalog)
{
    QStringList switched;
    for (const FilterGroup group : switchedGroups(catalog)) {
        switched << groupName(group);
    }
    QStringList lines{
        QString("`filters` of `search` is what each filter of Acquisition's search form asks, "
                "under the filter's key, which is that of an item's row where a row "
                "says the same: {\"<key>\": <value>, ...}. An item must match every "
                "filter. `off`, beside `filters`, lists the groups of filters switched "
                "off, which ask nothing, of %1: \"off\": [\"%2\"]. What is not read whole "
                "is refused, and the sentence names what there is. `searches` answers "
                "each filter under its id with its stored state, and that form is read "
                "too.")
            .arg(named(switched), switched.value(0)),
        QString(),
        "A value is written by the filter's kind:",
    };

    // Each kind once, at the first filter of it, with its stored form after
    // the plain one where it has another, and the filters by their groups,
    // both in the catalogue's order.
    QStringList kinds;
    std::vector<std::pair<FilterGroup, QStringList>> groups;
    for (const FilterSpec &spec : catalog) {
        const Kind kind = std::visit(KindOf{}, spec.payload);
        if (!kinds.contains(kind.name)) {
            kinds << kind.name;
            QString line = QString("  %1: %2. %3.").arg(kind.name, kind.plain, kind.asks);
            if (!kind.stored.isEmpty()) {
                line += QString(" Stored: %1.").arg(kind.stored);
            }
            if (!kind.stored_asks.isEmpty()) {
                line += QString(" %1.").arg(kind.stored_asks);
            }
            lines << line;
        }
        QString line = QString("  %1 (%2): %3").arg(spec.key, spec.id, kind.name);
        if (const auto *list = std::get_if<ComboPayload>(&spec.payload)) {
            line += ": " + choicesOf(*list).join(", ");
        } else if (const auto *range = std::get_if<MinMaxPayload>(&spec.payload);
                   range && range->absent) {
            line += QString(", none is %1").arg(*range->absent);
        } else if (const auto *sockets = std::get_if<SocketsPayload>(&spec.payload)) {
            line += (sockets->scope == SocketsScope::Item) ? ", of the item"
                                                           : ", of one linked group";
        }
        if (groups.empty() || (groups.back().first != spec.group)) {
            groups.push_back({spec.group, {}});
        }
        groups.back().second << line;
    }

    lines << QString() << "The filters, as `key (id): kind`, by group:";
    for (const auto &[group, filters] : groups) {
        lines << groupName(group);
        lines << filters;
    }
    return lines.join('\n');
}
