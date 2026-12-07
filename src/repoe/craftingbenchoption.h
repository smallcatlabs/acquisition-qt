// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QString>

#include <optional>
#include <vector>

namespace repoe {

    // The full schema is here
    // https://repoe-fork.github.io/data-formats/crafting_bench_options.json
    //
    // Only the parts used by acquisition are defined here: the mod a craft
    // adds and the item classes the bench offers it for (#551).
    struct CraftingBenchActions
    {
        // A key of mods.json. A craft that adds no explicit mod (sockets,
        // links, an enchantment) has none.
        std::optional<QString> add_explicit_mod;
    };

    struct CraftingBenchOption
    {
        CraftingBenchActions actions;
        // Keys of item_classes.json: "Body Armour", "Ring".
        std::vector<QString> item_classes;
    };

} // namespace repoe
