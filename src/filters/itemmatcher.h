// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <optional>
#include <vector>

#include "filters/filterspec.h"
#include "filters/filterstate.h"
#include "filters/modsmatcher.h"

class Item;

// The filters a search has in force, asked of the items of one scan. It is
// made for a scan and dropped after it (Search::activeFilters), with what the
// mods filter works out for a scan (ModSum). The filters and the states it is
// given must live as long.
class ItemMatcher
{
public:
    void add(const FilterSpec &spec, const FilterState &state);

    // Whether every filter takes the item. They are asked in the order they
    // were added, up to the first that does not.
    bool matches(const Item &item);

private:
    struct Filter
    {
        const FilterSpec *spec;
        const FilterState *state;
        std::optional<ModsMatcher> mods; // for the mods filter
    };
    std::vector<Filter> m_filters;
};
