// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QString>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

#include "filters/filterstate.h"
#include "modlinetable.h"

class Item;

// What the items of one scan have of one mod: the sum of their lines, by the
// name a search asks for (#1003). The name can be one line's own text, a
// total's (PseudoMods), or either kind of name with the word of a source
// before it, in any case.
//
// The first item asked has the table of all lines read once, for what each
// of them adds to the name. After that an item is a look-up by id for each
// of its lines: no text, no hash, no lock, nothing that another thread
// writes.
//
// One lives as long as a scan and is made again for the next: reading the
// table is far cheaper than a scan of many items, and a search that is not
// being matched then holds nothing, whatever number of tabs a window has.
class ModSum
{
public:
    explicit ModSum(QString name)
        : m_name(std::move(name))
    {}

    // The sum, or nothing for an item that has no line of the mod. That is
    // not 0, which a mod without a number has ("Cannot be Frozen").
    std::optional<double> of(const Item &item);

private:
    // Whether the table was read when it held all of the item's lines.
    bool covers(const Item &item) const;
    void readTable(const ModLineTable &table);

    QString m_name;
    const ModLineTable *m_table{nullptr};
    // By a line's id, what it adds to the name, and what it adds where it
    // has the source asked for; kNothing for most. Empty where no line of
    // the table adds anything.
    std::vector<double> m_added;
    std::vector<double> m_added_by_source;
    std::uint8_t m_source{0};
    size_t m_line_count{0}; // of the table when it was read
};

// The mods filter over one scan. The state it is made of must live as long.
class ModsMatcher
{
public:
    explicit ModsMatcher(const ModsState &state);
    bool matches(const Item &item);

private:
    // What takes part of the state: a row decides nothing without a name.
    struct Row
    {
        const ModRow *asked;
        ModSum sum;
    };
    struct Group
    {
        const StatGroup *asked;
        std::vector<Row> rows;
    };
    static bool matchesGroup(const Item &item, Group &group);

    std::vector<Group> m_groups;
};
