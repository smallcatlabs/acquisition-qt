// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <optional>

#include "filters/filterspec.h"
#include "filters/filterstate.h"

class Item;

bool MatchesAltart(const Item &item);

// Whether a value is in a range either end of which can be open.
bool Within(double value, const std::optional<double> &min, const std::optional<double> &max);

// The item's rarity in the word the Rarity filter has for it: the choice of
// RarityChoices() that means this item's frame and no other, `Rare` or
// `Unique (Foil)`. Empty for an item that has no rarity: a gem, a currency
// item, a divination card. The filter matches by it, so what it says of an
// item is a choice that finds the item.
QString RarityOf(const Item &item);

// The item's category as the Category filter's list spells it: the choice
// of that filter in `catalog` that is the item's category, which the item
// has in lower case (`Abyss Jewels` for `abyss jewels`). The filter reads a
// choice in any case, so either finds the item; this is the one a reader of
// the list knows. Where the list has no such choice, the category as the
// item has it. Empty for an item without a category: one whose base type
// the game data does not have.
QString CategoryOf(const Item &item, const FilterCatalog &catalog);

bool matches(const Item &item, const TextState &state, const TextPayload &payload);
bool matches(const Item &item, const ComboState &state, const ComboPayload &payload);
bool matches(const Item &item, const MinMaxState &state, const MinMaxPayload &payload);
bool matches(const Item &item, const SocketsState &state, const SocketsPayload &payload);
bool matches(const Item &item, const BoolState &state, const BoolPayload &payload);
bool matches(const Item &item, const ModsState &state, const ModsPayload &payload);
// One filter asked of one item. A search asks an ItemMatcher (itemmatcher.h),
// which works out once what the mods filter asks and not for every item.
bool MatchesFilter(const Item &item, const FilterSpec &spec, const FilterState &state);
