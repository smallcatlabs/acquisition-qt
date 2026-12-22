// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <cstddef>
#include <functional>
#include <vector>

#include "item.h"

class GameData;
class ItemLocation;

namespace poe {
    struct Character;
    struct Item;
    struct StashTab;
} // namespace poe

// The one walk from a wire payload to Items, shared by the startup cache load
// and the live refresh handlers so the two cannot disagree about which items
// a payload holds (#260): each item, then — recursively — the items socketed
// into it. An item's location is the base location placed at that item; a
// socketed item is placed relative to the item it sits in.
//
// These append to `out`: discarding a folder's items, reserving and what is
// logged about a payload stay with the callers. Every item is built from
// `game_data`.
//
// One line is logged here, because only the walk tells an item of a
// payload's own arrays from one socketed in another: an item of the first
// kind that has no id is named in the log at error, each time its payload is
// walked (#655), and is appended like any other. An item socketed in another
// is never named, whatever its id.

// Append the items of one wire array.
void AppendWireItems(const GameData &game_data,
                     const std::vector<poe::Item> &items,
                     const ItemLocation &base,
                     Items &out);

// Append a stash's items, if it carries any.
void AppendWireItems(const GameData &game_data,
                     const poe::StashTab &stash,
                     const ItemLocation &base,
                     Items &out);

// Called once per character container that is present, before its items are
// appended, with the container's name and its top-level item count.
using CharacterContainerVisitor = std::function<void(const char *name, size_t count)>;

// Append a character's items from every container Acquisition ingests:
// equipment, inventory, rucksack and jewels, then guardian, wickerman and
// skills, all at the character's location; the last three marked as where they
// sit (ItemLocation::Container), so they cannot be listed. This is the only
// place that list is written down. A skill that a piece of equipment grants
// is sent in that item and again in `skills` (N44): it is appended once, in
// the item.
void AppendWireItems(const GameData &game_data,
                     const poe::Character &character,
                     const ItemLocation &base,
                     Items &out,
                     const CharacterContainerVisitor &visit = {});
