// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QString>
#include <QStringView>

#include <span>
#include <vector>

class GameData;
class Item;

namespace poe {

    struct Item;

}

// A legacy item is one that was acquired in an older version of Path of
// Exile and cannot be created in the current one (#835). The game never says
// so: an item arrives as lines and flags. Each kind of legacy item is
// recognised by a rule of its own, and an item can be of several kinds.
//
// A kind is a name here, a rule in a file of its own in this directory
// (rules.h), and a line of the table in itemlegacy.cpp. Nothing else names
// the kinds one by one: the Legacy filter's choices and what an item shows
// are read from the table.
enum class LegacyKind : unsigned char {
    Crucible,                // has a crucible tree (crucible.cpp)
    Scourged,                // is scourged, or has a scourge mod (scourged.cpp)
    Synthesised,             // is synthesised in a way no item can be today (synthesised.cpp)
    FracturedUnique,         // a unique with a fractured line (fracturedunique.cpp)
    LabyrinthEnchantment,    // has an enchantment of the Labyrinth's font (labyrinth.cpp)
    Incubated,               // has an incubator applied (incubated.cpp)
    HarvestFlaskEnchantment, // a flask with an enchantment of the Sacred Grove (harvestflask.cpp)
    // Of an item type that can no longer be obtained, or a unique that
    // cannot (discontinued.cpp).
    Discontinued,
    RenamedUnique, // a unique under a name new copies do not have (renamedunique.cpp)
    // A unique in a form it had before some version: a line, a value, an
    // implicit or a base type of then (uniquevariant.cpp).
    UniqueVariant,
    // has a line that can no longer roll on its kind of item (retiredmod.cpp)
    RetiredMod,
    // has a line at a value no modifier gives it today (oldvalue.cpp)
    OldValue,
    BaseImplicit, // has an implicit its base does not have today (baseimplicit.cpp)
};

// A kind an item is of, and the line or field of the item that decided it,
// as a sentence's end: "has a crucible passive skill tree".
struct ItemLegacy
{
    LegacyKind kind;
    QString reason;
    bool operator==(const ItemLegacy &) const = default;
};

// Every kind, in the order the Legacy filter offers them and an item shows
// them.
std::span<const LegacyKind> legacyKinds();

// The kind as the user reads it: "Crucible".
const QString &legacyKindName(LegacyKind kind);

// What a rule is given: the item as the game sent it, the item built from
// it, and the game data it was built from. The item is whole but for its
// legacy kinds, which are worked out last (Item::Item).
//
// Where the item has an answer, a rule asks the item and not the reply: the
// item has settled what the reply leaves open. `item.corrupted()` is true
// for a reply with `doubleCorrupted` alone, and `reply.corrupted` is not
// (ruled 2026-11-12; #915).
struct LegacySubject
{
    const poe::Item &reply;
    const Item &item;
    const GameData &game_data;
};

// The legacy kinds of an item, each once, in the order of legacyKinds().
//
// An item has none unless it is in a permanent league of Path of Exile 1,
// whatever its lines say (legacyGate): what is in a challenge league was
// made in the current version of the game.
std::vector<ItemLegacy> legacyOf(const LegacySubject &subject);

// Whether an item sent with this league under this realm can be a legacy
// item at all. The realm is the one the item's location was read under
// (ItemLocation::realm); an item of Path of Exile 2 has no legacy kinds for
// now (ruled 2026-12-24, #836). A location made by hand in a test has no
// realm, and is taken as Path of Exile 1's.
bool legacyGate(QStringView realm, QStringView league);

// Whether the league is one that never ends: Standard, Hardcore, and their
// Solo Self-Found and Ruthless forms. Those are named with a handful of
// words and nothing else ("Hardcore", "Solo Self-Found", "Hardcore
// Ruthless"), and every other league adds a name of its own ("Hardcore
// Covens", "SSF Covens", a private league's "Covens (PL12345)"). So a league
// is permanent when its name is made of those words alone.
bool isPermanentLeague(QStringView league);
