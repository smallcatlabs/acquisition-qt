// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "filters/modsmatcher.h"

#include <QtGlobal>

#include <algorithm>
#include <cmath>
#include <limits>

#include "filters/filtermatchers.h"
#include "item.h"

namespace {

    // For a line that does not add to the name. No line adds this: its
    // numbers are finite.
    constexpr double kNothing = std::numeric_limits<double>::quiet_NaN();

    void Add(double &added, double value)
    {
        added = std::isnan(added) ? value : added + value;
    }

} // namespace

std::optional<double> ModSum::of(const Item &item)
{
    if (!covers(item)) {
        readTable(item.mod_line_table());
    }
    // In the order of the lines, on which a sum of fractions depends in its
    // last digit.
    bool has_it = false;
    double sum = 0;
    const auto take = [&has_it, &sum](double added) {
        if (!std::isnan(added)) {
            has_it = true;
            sum += added;
        }
    };
    for (const ItemModLine &line : item.mod_lines()) {
        if (!m_added.empty()) {
            take(m_added[line.id]);
        }
        if (((line.sources & m_source) != 0) && !m_added_by_source.empty()) {
            take(m_added_by_source[line.id]);
        }
    }
    return has_it ? std::optional(sum) : std::nullopt;
}

bool ModSum::covers(const Item &item) const
{
    // The items of a scan were built before it, so all but the first are
    // covered, unless they are of other game data (a test's).
    return (m_table == &item.mod_line_table())
           && std::ranges::all_of(item.mod_lines(), [this](const ItemModLine &line) {
                  return line.id < m_line_count;
              });
}

void ModSum::readTable(const ModLineTable &table)
{
    const ModLineTable::Reader lines = table.read();
    m_table = &table;
    m_line_count = lines.lineCount();
    m_added.clear();
    m_added_by_source.clear();
    m_source = 0;
    const auto asked = lines.find(m_name);
    if (!asked) {
        return;
    }
    m_source = asked->source;
    const auto add_to = [this](std::vector<double> &added, size_t id, double value) {
        if (added.empty()) {
            added.assign(m_line_count, kNothing);
        }
        Add(added[id], value);
    };
    for (size_t id = 0; id < m_line_count; ++id) {
        lines.forEachAddend(static_cast<ModLineTable::LineId>(id),
                            [&](const ModLineTable::Addend &addend, double value, size_t) {
                                if (addend.key == asked->key) {
                                    add_to(m_added, id, value);
                                } else if ((m_source != 0) && addend.has_sources
                                           && (addend.name_id == asked->sourced_name)) {
                                    add_to(m_added_by_source, id, value);
                                }
                            });
    }
}

ModsMatcher::ModsMatcher(const ModsState &state)
{
    for (const StatGroup &group : state.groups) {
        if (!group.takesPart()) {
            continue;
        }
        Group &taken = m_groups.emplace_back(Group{&group, {}});
        for (const ModRow &row : group.rows) {
            if (row.takesPart()) {
                taken.rows.push_back({&row, ModSum(row.mod)});
            }
        }
    }
}

bool ModsMatcher::matches(const Item &item)
{
    return std::ranges::all_of(m_groups,
                               [&item](Group &group) { return matchesGroup(item, group); });
}

bool ModsMatcher::matchesGroup(const Item &item, Group &group)
{
    int absent = 0;  // the rows whose stat the item lacks
    int matched = 0; // and the ones that match
    double sum = 0;
    for (Row &row : group.rows) {
        const std::optional<double> stat = row.sum.of(item);
        if (!stat) {
            ++absent;
        } else if (Within(*stat, row.asked->min, row.asked->max)) {
            ++matched;
            sum += *stat * row.asked->weight.value_or(1);
        }
    }

    const int rows = static_cast<int>(group.rows.size());
    const StatGroup &asked = *group.asked;
    switch (asked.type) {
    case StatGroupType::And:
        return matched == rows;
    case StatGroupType::Not:
        return matched == 0;
    case StatGroupType::If:
        return matched + absent == rows;
    case StatGroupType::Count:
        return Within(matched, asked.min, asked.max);
    case StatGroupType::WeightedSum:
        // To six decimals: in binary, 12 * 0.1 is a hair more than 1.2.
        return Within(std::round(sum * 1e6) / 1e6, asked.min, asked.max);
    }

    Q_ASSERT(false);
    return false;
}
