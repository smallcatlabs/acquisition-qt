// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2025 Tom Holz

#pragma once

#include <QString>

#include <vector>

namespace repoe {

    // The full schema is here https://repoe-fork.github.io/data-formats/base_items.json
    //
    // Only the parts used by acquisition are defined here.
    struct BaseItem
    {
        // "item", "flask", "jewel", "area": a mod of the same domain is on
        // items of that domain only (#551).
        QString domain;
        QString item_class;
        QString name;
        QString release_state;
        // The ids of the mods (mods.json) that are the base item's
        // implicits (#838).
        std::vector<QString> implicits;
    };

} // namespace repoe
