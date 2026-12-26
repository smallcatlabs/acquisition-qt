// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QString>

#include <optional>
#include <vector>

namespace repoe {

    // The full schema is here https://repoe-fork.github.io/data-formats/mods.json
    //
    // Only the parts used by acquisition are defined here: what says which
    // side of an item an affix takes, which lines it shows and which items
    // it is asked on (#551), and which mods keep each other off an item (#845).
    struct Mod
    {
        // A base item's domain ("item", "flask", "jewel"), or one that
        // names how the mod comes onto an item ("crafted", "delve").
        QString domain;
        // "prefix", "suffix", or one of the kinds that are not affixes
        // ("unique", "corrupted", "enchantment" and the rest).
        QString generation_type;
        // What the mod shows, as the game data writes it: one line for each
        // line of the item, joined by "\n", a value that is rolled as its
        // range ("+(20-35)% to Fire Resistance") and the game's markup left
        // in. Absent for a mod that shows nothing, and for most monsters'
        // mods.
        std::optional<QString> text;
        // The groups the mod is in. An item has one mod of a group at most:
        // the tiers of one affix are a group.
        std::vector<QString> groups;
    };

} // namespace repoe
