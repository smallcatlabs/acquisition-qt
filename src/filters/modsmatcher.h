// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QString>

#include <cstddef>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include "filters/filterstate.h"
#include "modlinetable.h"

class Item;

// What items have of one mod: the sum of their lines, by the name a search
// asks for (#1003). The name can be one line's own text, a
// total's (PseudoMods), or either kind of name with the word of a source
// before it, in any case.
//
// The first item asked has the table of all lines read, for what each of
// them adds to the name. After that an item is a look-up by id for each of
// its lines: no text, no hash, no lock, nothing that another thread writes.
// An item with a line the table did not have then has the lines read that
// have come since, and no other: what a reply costs follows the reply (M3
// D3), not all that the session has seen.
//
// It holds eight bytes for each line of the table, twice that for a name
// with a source, where any line adds to the name (Search::ReleaseMatcher).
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
    // Whether the lines read so far have all of the item's.
    bool covers(const Item &item) const;
    // Reads the lines of the item's table that were not read before.
    void readNewLines(const Item &item);

    QString m_name;
    // What the name is in the table; nothing while no line adds to it.
    std::optional<ModLineTable::Asked> m_asked;
    // Shared, so that no other table can come to be at its address.
    std::shared_ptr<const ModLineTable> m_table;
    // By a line's id, what it adds to the name, and what it adds where it
    // has the source asked for; kNothing for most. Empty where no line of
    // the table adds anything.
    std::vector<double> m_added;
    std::vector<double> m_added_by_source;
    size_t m_line_count{0}; // of the lines read
};

// The mods filter, for as long as its state stays as it is: the state must
// live as long.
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
