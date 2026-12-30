// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QString>

#include <algorithm>
#include <optional>
#include <variant>
#include <vector>

struct FilterSpec;

// Every state is comparable: Search uses equality to tell whether a save
// actually changed anything, which is what keeps the tab-change refilter
// short-circuit honest (see Search::FilterItems).

struct TextState
{
    QString query;
    bool isActive() const { return !query.isEmpty(); }
    bool operator==(const TextState &) const = default;
};

struct ComboState
{
    QString value;
    bool isActive() const { return !value.isEmpty(); }
    bool operator==(const ComboState &) const = default;
};

struct MinMaxState
{
    std::optional<double> min;
    std::optional<double> max;
    bool isActive() const { return min.has_value() || max.has_value(); }
    bool operator==(const MinMaxState &) const = default;
};

// What is asked of an item's sockets, or of one group of linked ones: how
// many of each colour at the least, and how many in all.
struct SocketsState
{
    std::optional<int> r{};
    std::optional<int> g{};
    std::optional<int> b{};
    std::optional<int> w{};
    std::optional<double> min{};
    std::optional<double> max{};
    bool isActive() const { return *this != SocketsState{}; }
    bool operator==(const SocketsState &) const = default;
};

struct BoolState
{
    // Whether an item must have the flag or must lack it.
    std::optional<bool> choice;
    bool isActive() const { return choice.has_value(); }
    bool operator==(const BoolState &) const = default;
};

struct ModRow
{
    QString mod;
    std::optional<double> min = std::nullopt;
    std::optional<double> max = std::nullopt;
    // What a match adds to a Weighted Sum is its value times this; 1 when
    // absent.
    std::optional<double> weight = std::nullopt;
    bool enabled = true;
    // Whether the row names a stat. Any text is a name here, one of white
    // space too: the search form trims what is typed, so it holds none such.
    // What a search leaves out of what it writes for a caller is what this
    // says is no name (WriteFilters, searchjson.h).
    bool named() const { return !mod.isEmpty(); }
    // Only a row that is switched on and names a stat decides anything: a
    // blank row (just added) must not make the search filtered (#271).
    bool takesPart() const { return enabled && named(); }
    bool operator==(const ModRow &) const = default;
};

enum class StatGroupType { And, Not, If, Count, WeightedSum };

struct StatGroup
{
    StatGroupType type = StatGroupType::And;
    std::vector<ModRow> rows = {};
    // The bounds of a Count or a Weighted Sum. The other types ignore them,
    // and keep them for when the type is changed back.
    std::optional<double> min = std::nullopt;
    std::optional<double> max = std::nullopt;
    bool enabled = true;
    // Only a group that is switched on and has a row that takes part decides
    // anything.
    bool takesPart() const { return enabled && std::ranges::any_of(rows, &ModRow::takesPart); }
    bool operator==(const StatGroup &) const = default;
};

struct ModsState
{
    // One empty And group to start with.
    std::vector<StatGroup> groups = std::vector<StatGroup>(1);
    bool isActive() const { return std::ranges::any_of(groups, &StatGroup::takesPart); }
    bool operator==(const ModsState &) const = default;
};

using FilterState
    = std::variant<TextState, ComboState, MinMaxState, SocketsState, BoolState, ModsState>;

bool IsActive(const FilterState &state);
FilterState MakeDefaultState(const FilterSpec &spec);
