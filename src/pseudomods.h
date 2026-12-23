// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2025 Tom Holz

#pragma once

#include <QHashFunctions> // Needed for std::unordered_map<QString, ...>
#include <QString>

#include <unordered_map>
#include <vector>

struct PseudoMod
{
    // The trade site's id of the same total; empty when it has none by this
    // name.
    QString trade_id;
    // The mods whose values it sums. A mod listed n times is counted n times
    // (an all-elemental line counts three times toward the total elemental
    // resistance). Lines of every section of an item feed the sums.
    std::vector<QString> sums;
};

// By the name of the pseudo-mod.
using PseudoModMap = std::unordered_map<QString, PseudoMod>;
// The names of the pseudo-mods that sum a mod, by the mod; a name is listed as
// often as the mod is counted.
using PseudoModLookup = std::unordered_map<QString, std::vector<QString>>;

class PseudoModManager
{
public:
    static const PseudoModMap SUMMING_MODS;
    static const PseudoModLookup SUMMING_MODS_LOOKUP;

private:
    static PseudoModLookup reverseMap(const PseudoModMap &map);
};
