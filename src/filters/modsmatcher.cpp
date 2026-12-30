// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "filters/modsmatcher.h"

#include <QtGlobal>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <utility>

#include "filters/filtermatchers.h"
#include "item.h"
#include "modelprobes.h"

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
    if (m_table != item.mod_line_table()) {
        readNewLines(item); // the first item, or one of other game data (a test's)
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
    const std::uint8_t source = m_asked ? m_asked->source : 0;
    for (const ItemModLine &line : item.mod_lines()) {
        if (line.id >= m_line_count) {
            // A line that came since. Now that it is read, so are all the
            // item has, and the sum starts again.
            readNewLines(item);
            return of(item);
        }
        if (!m_added.empty()) {
            take(m_added[line.id]);
        }
        if (((line.sources & source) != 0) && !m_added_by_source.empty()) {
            take(m_added_by_source[line.id]);
        }
    }
    return has_it ? std::optional(sum) : std::nullopt;
}

void ModSum::readNewLines(const Item &item)
{
    if (m_table != item.mod_line_table()) {
        m_table = item.mod_line_table();
        m_asked.reset();
        m_added.clear();
        m_added_by_source.clear();
        m_line_count = 0;
    }
    const ModLineTable::Reader lines = m_table->read();
    const size_t first = std::exchange(m_line_count, lines.lineCount());
    if (auto &probes = ModelProbes::instance(); probes.enabled) {
        probes.mod_lines_read += static_cast<std::int64_t>(m_line_count - first);
    }
    if (!m_asked) {
        // No line read before adds to a name that was not there; the new
        // ones may.
        m_asked = lines.find(m_name);
        if (!m_asked) {
            return;
        }
    }
    const auto add_to = [this](std::vector<double> &added, size_t id, double value) {
        if (added.empty()) {
            added.assign(m_line_count, kNothing);
        }
        Add(added[id], value);
    };
    for (std::vector<double> *added : {&m_added, &m_added_by_source}) {
        if (!added->empty()) {
            added->resize(m_line_count, kNothing);
        }
    }
    for (size_t id = first; id < m_line_count; ++id) {
        lines.forEachAddend(static_cast<ModLineTable::LineId>(id),
                            [&](const ModLineTable::Addend &addend, double value, size_t) {
                                if (addend.key == m_asked->key) {
                                    add_to(m_added, id, value);
                                } else if ((m_asked->source != 0) && addend.has_sources
                                           && (addend.name_id == m_asked->sourced_name)) {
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
