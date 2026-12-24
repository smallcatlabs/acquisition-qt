// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QSet>
#include <QString>
#include <QStringList>

#include <vector>

// One of the trade site's item categories that is made of whole item classes
// of the game data. The Type list, its matcher and the trade link import read
// this one table.
struct ItemCategory
{
    QString id; // the site's: "accessory.ring"
    // For a category that is one class, the class: "Rings". For a set of
    // classes, a name of its own, which the Type list offers: "Any Accessory".
    QString name;
    QStringList classes = {}; // of a set only
    // What of the classes the site keeps out of its category.
    QString left_out = {};
};

// In the site's order.
const std::vector<ItemCategory> &ItemCategories();

// The classes of the set with this name, or null when no set has it. In lower
// case, as the Type filter and an item hold them.
const QSet<QString> *ClassesOfSet(const QString &name);
