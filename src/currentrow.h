// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QString>

#include <memory>
#include <variant>

#include "item.h"
#include "itemlocation.h"

// What is current in the item tree (M3 R1-3 as amended by #282; #298): the
// row the details pane describes, which a refresh keeps by stable id. One of
// four states, and no other combination exists.

// No row is current.
struct NothingCurrent
{};

// A bucket header is current: a tab, a folder, a character, or the By-Item
// header.
struct CurrentBucket
{
    ItemLocation location;
};

// An item's row is current.
struct CurrentItem
{
    std::shared_ptr<Item> item;
    // Whether its row was selected, as recorded before the last pass that
    // could remove it (a delta, the final snapshot, a refilter): it is what
    // a lapse remembers.
    bool selected{true};
};

// The current item's row has left, and its stable id is remembered: the
// selection intent. While a refresh runs, the item is made current again
// where any delta shows it, and selected again only if it was selected when
// it left. An item without an id leaves nothing to remember.
struct LapsedItem
{
    QString id;
    bool was_selected{true};
};

using CurrentRow = std::variant<NothingCurrent, CurrentBucket, CurrentItem, LapsedItem>;

// How a change of what is current is drawn.
enum class CurrentRowDraw {
    // A selection that may still move (the user's, or a reselection made
    // for the user): an item is drawn once the selection settles, so a run
    // of selections draws only the last.
    WhenSettled,
    // At once: a search switch, once its reset has settled.
    Now,
    // Only the current item's location line, from its tab's canonical
    // metadata, which a delta can rename without replacing the item.
    LocationLine,
};

// What remains when the current row leaves: an item is remembered by its id;
// anything else leaves nothing.
inline CurrentRow Lapse(const CurrentRow &row)
{
    if (const auto *current = std::get_if<CurrentItem>(&row)) {
        if (current->item->id().isEmpty()) {
            return NothingCurrent{};
        }
        return LapsedItem{current->item->id(), current->selected};
    }
    if (std::holds_alternative<LapsedItem>(row)) {
        return row;
    }
    return NothingCurrent{};
}

// The selection recorded for the current or lapsed item; true when there is
// none.
inline bool RecordedSelection(const CurrentRow &row)
{
    if (const auto *current = std::get_if<CurrentItem>(&row)) {
        return current->selected;
    }
    if (const auto *lapsed = std::get_if<LapsedItem>(&row)) {
        return lapsed->was_selected;
    }
    return true;
}
