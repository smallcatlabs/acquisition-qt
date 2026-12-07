// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QString>

#include <vector>

namespace repoe {

    // The full schema is here https://repoe-fork.github.io/data-formats/mods.json
    //
    // Only the parts used by acquisition are defined here: what says which
    // side of an item an affix takes and which items it can be on (#551).
    struct ModStat
    {
        QString id;
    };

    struct ModSpawnWeight
    {
        QString tag;
        int weight{0};
    };

    struct Mod
    {
        QString domain;
        // "prefix", "suffix", or one of the kinds that are not affixes
        // ("unique", "corrupted", "enchantment" and the rest).
        QString generation_type;
        bool is_essence_only{false};
        // In the game's order: the first tag an item has gives the weight.
        std::vector<ModSpawnWeight> spawn_weights;
        std::vector<ModStat> stats;
    };

} // namespace repoe
