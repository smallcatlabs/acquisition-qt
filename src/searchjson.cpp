// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "searchjson.h"

#include <QRegularExpression>
#include <QStringList>

#include <algorithm>
#include <functional>
#include <map>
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

    // What a caller writes of it (ReadFilters).
    struct AskedFilters
    {
        // By the names they are stored under. Which of them a caller can
        // switch off is not the format's to say (SwitchedGroups).
        std::vector<QString> off;
        std::map<QString, glz::raw_json> filters;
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

} // namespace

QString WriteSearch(const Search &search)
{
    StoredSearch stored{.name = search.caption(),
                        .view = search.GetViewMode(),
                        .off = search.groupsOff(),
                        .filters = {}};
    for (qsizetype index = 0; index < search.filterStateCount(); ++index) {
        const FilterSpec &spec = search.catalog()[index];
        const FilterState &state = search.filterStateAt(index);
        // Not only what is active: stats that are all switched off are kept.
        if (state != MakeDefaultState(spec)) {
            stored.filters[spec.id].str = std::visit([](const auto &value) { return Write(value); },
                                                     state);
        }
    }
    return QString::fromStdString(Write(stored));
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
        // A state as it is stored, and what of it may be left out or put in
        // its place.
        QString written;
    };

    // No case for the rest: a new kind of filter does not compile here until
    // it has a name.
    struct KindOf
    {
        Kind operator()(const TextPayload &) const
        {
            return {"text", Stored(TextState{.query = "dump"})};
        }
        Kind operator()(const ComboPayload &) const
        {
            return {"list", Stored(ComboState{.value = "Rare"}) + " with one of its choices"};
        }
        Kind operator()(const MinMaxPayload &) const
        {
            return {"range", Stored(MinMaxState{.min = 1, .max = 2}) + " with either or both"};
        }
        Kind operator()(const BoolPayload &) const
        {
            return {"flag", Stored(BoolState{.choice = true}) + " or false"};
        }
        Kind operator()(const SocketsPayload &) const
        {
            return {"sockets",
                    Stored(SocketsState{.r = 1, .g = 1, .b = 1, .w = 1, .min = 4, .max = 6})
                        + " with any of them"};
        }
        Kind operator()(const ModsPayload &) const
        {
            return {"mods",
                    Stored(ModsState{.groups = {{.type = StatGroupType::Count,
                                                 .rows = {{.mod = "+# to maximum Life",
                                                           .min = 60,
                                                           .max = 90,
                                                           .weight = 2}},
                                                 .min = 1,
                                                 .max = 2}}})
                        + ", where a row needs only its `mod` and a group only its `rows`"};
        }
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
    // space around it.
    QString RefusedOf(const FilterSpec &spec, FilterState &state, const ModNameList &mod_names)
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
                    .arg(spec.id,
                         written,
                         near.isEmpty() ? "its choices are" : "it has",
                         Named(near.isEmpty() ? choices : near));
            }
        } else if (auto *mods = std::get_if<ModsState>(&state)) {
            for (StatGroup &group : mods->groups) {
                for (ModRow &row : group.rows) {
                    row.mod = row.mod.trimmed();
                    if (row.mod.isEmpty()) {
                        return QString("a row of `%1` names no modifier: its `mod` is the "
                                       "modifier's name")
                            .arg(spec.id);
                    }
                    if (mod_names.contains(row.mod)) {
                        continue;
                    }
                    const QStringList near = NearestNames(mod_names, row.mod);
                    return QString("`%1` asks for a modifier `%2`, which no item and no game "
                                   "data has: %3")
                        .arg(spec.id,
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
                    "what each filter asks under the filter's id, and beside it `off`, a list of "
                    "the groups that are switched off")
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
    ReadStates(
        asked.filters,
        catalog,
        [&](qsizetype index, FilterState state) {
            const FilterSpec &spec = catalog[index];
            if (const QString why = RefusedOf(spec, state, mod_names); !why.isEmpty()) {
                refuse(why);
            }
            read.states[static_cast<size_t>(index)] = std::move(state);
        },
        [&](const NotRead &filter) {
            if (!filter.spec) {
                QStringList ids;
                for (const FilterSpec &spec : catalog) {
                    ids << spec.id;
                }
                refuse(QString("there is no filter `%1`: the filters are %2")
                           .arg(filter.id, Named(ids)));
                return;
            }
            const Kind kind = std::visit(KindOf{}, filter.spec->payload);
            refuse(QString("`%1` is a filter of the kind %2, written %3: %4 is not read (%5)")
                       .arg(filter.id,
                            kind.name,
                            kind.written,
                            QString::fromUtf8(filter.asked.data(), qsizetype(filter.asked.size())),
                            Met(filter.why)));
        });
    if (!refused.isEmpty()) {
        return std::unexpected(refused);
    }
    return read;
}
