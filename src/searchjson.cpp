// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "searchjson.h"

#include <map>
#include <set>
#include <string>
#include <utility>
#include <variant>

#include "filters/filterspec.h"
#include "filters/filterstate.h"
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
    for (const auto &[id, asked] : stored.filters) {
        const qsizetype index = search.catalog().indexOf(id);
        if (index < 0) {
            spdlog::warn(
                "ReadSearch: '{}' has a filter '{}', which there is none of; it is left out",
                stored.name,
                id);
            continue;
        }
        FilterState state = MakeDefaultState(search.catalog()[index]);
        if (const auto error
            = std::visit([&asked](
                             auto &value) { return glz::read<ReadOptions{}>(value, asked.str); },
                         state)) {
            spdlog::warn("ReadSearch: what '{}' asks of '{}' is left out: {}",
                         stored.name,
                         id,
                         glz::format_error(error, asked.str));
            continue;
        }
        search.setFilterState(index, std::move(state));
    }
    return {};
}
