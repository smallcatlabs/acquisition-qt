// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2025 Tom Holz

#pragma once

#include <QString>
#include <QStringList>

namespace repoe {

    // The full schema is here https://repoe-fork.github.io/data-formats/base_items.json
    //
    // Only the parts used by acquisition are defined here.
    struct BaseItem
    {
        // Which mods can be on the item: those of its domain ("item",
        // "flask", "area") that one of its tags gives a spawn weight (#551).
        QString domain;
        QString item_class;
        QString name;
        QString release_state;
        QStringList tags;
    };

} // namespace repoe
