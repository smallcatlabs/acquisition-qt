// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QHashFunctions>
#include <QString>

#include <cstddef>
#include <unordered_map>

// A mod name is one name whatever its case (#541). The game data spells a
// few mods two ways, for two stats ("+#% Chance to Block Spell Damage while
// holding a Shield" and "+#% chance to ..."); an item's lines of both are one
// mod, and a Mods row of either spelling finds it.
struct ModNameHash
{
    size_t operator()(const QString &name) const { return qHash(name.toCaseFolded()); }
};

struct ModNameEqual
{
    bool operator()(const QString &a, const QString &b) const
    {
        return a.compare(b, Qt::CaseInsensitive) == 0;
    }
};

// An item's mods: each name, as the first of its lines spells it, with the
// sum of their values.
using ModTable = std::unordered_map<QString, double, ModNameHash, ModNameEqual>;

// A mod name for each of some mod names.
using ModNameMap = std::unordered_map<QString, QString, ModNameHash, ModNameEqual>;
