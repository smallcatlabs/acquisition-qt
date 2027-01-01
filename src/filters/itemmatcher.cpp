// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "filters/itemmatcher.h"

#include <algorithm>
#include <variant>

#include "filters/filtermatchers.h"

void ItemMatcher::add(const FilterSpec &spec, const FilterState &state)
{
    Filter &filter = m_filters.emplace_back(Filter{&spec, &state, std::nullopt});
    if (const auto *mods = std::get_if<ModsState>(&state)) {
        filter.mods.emplace(*mods);
    }
}

bool ItemMatcher::matches(const Item &item)
{
    return std::ranges::all_of(m_filters, [&item](Filter &filter) {
        return filter.mods ? filter.mods->matches(item)
                           : matchesFilter(item, *filter.spec, *filter.state);
    });
}
