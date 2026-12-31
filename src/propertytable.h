// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QString>

#include <cstddef>
#include <mutex>
#include <optional>
#include <unordered_set>
#include <vector>

#include "poe/types/displaymode.h"

struct ItemPropertyValue
{
    QString str;
    int type;

    bool operator==(const ItemPropertyValue &) const = default;
};

// A property as an item shows it, the game's markup read as text.
struct ItemProperty
{
    QString name;
    std::vector<ItemPropertyValue> values;
    poe::DisplayMode display_mode;

    bool operator==(const ItemProperty &) const = default;
};

// A requirement has the shape of a property, in the API too, and at least
// one value: one the API sends without any is not kept. Most are a name and
// a value to follow it ("Level", "68"). The name of one with display mode 3
// is a pattern its values go into: "Level {0} in {1}" with "4" and "Any
// Job", on heist gear (#677).
using ItemRequirement = ItemProperty;

enum class PropertyKind : unsigned char {
    Property,
    Requirement,
    // The property "Stack Size" without its count, which the item holds: the
    // value is what follows the count ("/5000"). A count is the item's own
    // and changes from one refresh to the next, so it is in no table.
    StackSize
};

// One line of an item's properties or requirements, and what is read of it.
struct PropertyLine
{
    PropertyKind kind;
    ItemProperty shown;
    // The name it is looked up by, which is not always the one it shows
    // (Item::property_text, Item::requirement). None for a line that has no
    // value and for the damage of an element.
    std::optional<QString> key{};
    // Its first value, without what decorates it: "20" of "+20%" quality.
    QString text{};
    // The value, where it is a single number: 8 of "8.00%".
    std::optional<double> number{};
    // What the damage per second counts of it: the middle of a range, and of
    // the damage of elements the sum of the middles.
    double damage{0.0};
    // The damage of one element or of several, each a value.
    bool elemental{false};
    // "Quality (Attribute Modifiers)": a catalyst's.
    bool catalyst_quality{false};
};

// The property and requirement lines of all items, each distinct one held
// once (#1003). It is the table of mod lines over again (modlinetable.h), and
// simpler, since nothing is asked of it but a line: an item points at its
// lines, and a line never moves or changes once it is here, so it is read
// without the lock. The game data owns the table, and so does every item
// built from it.
//
// It does not shrink in a session.
class PropertyTable
{
public:
    PropertyTable() = default;
    PropertyTable(const PropertyTable &) = delete;
    PropertyTable &operator=(const PropertyTable &) = delete;

    // The table's line for `shown`, made if it is not there.
    const PropertyLine *lineOf(PropertyKind kind, ItemProperty shown);

    size_t lineCount() const;

private:
    struct Asked
    {
        PropertyKind kind;
        const ItemProperty &shown;
    };
    struct Hash
    {
        using is_transparent = void;
        size_t operator()(const Asked &asked) const;
        size_t operator()(const PropertyLine &line) const
        {
            return (*this)(Asked{line.kind, line.shown});
        }
    };
    struct Equal
    {
        using is_transparent = void;
        bool operator()(const PropertyLine &a, const PropertyLine &b) const
        {
            return (a.kind == b.kind) && (a.shown == b.shown);
        }
        bool operator()(const Asked &a, const PropertyLine &b) const
        {
            return (a.kind == b.kind) && (a.shown == b.shown);
        }
        bool operator()(const PropertyLine &a, const Asked &b) const { return (*this)(b, a); }
    };

    mutable std::mutex m_mutex;
    // Its elements keep their addresses when it grows.
    std::unordered_set<PropertyLine, Hash, Equal> m_lines;
};
