// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2025 Tom Holz

#pragma once

#include <QHashFunctions> // Needed for std::unordered_map<QString, ...>
#include <QString>

#include <unordered_map>
#include <vector>

using PseudoModMap = std::unordered_map<QString, std::vector<QString>>;

class PseudoModManager
{
public:
    // Key: a pseudo-mod; value: the mods whose values it sums. A mod listed
    // n times is counted n times (an all-elemental line counts three times
    // toward the total elemental resistance). Lines of every section of an
    // item feed the sums. The list follows the one poe.trade used.
    static const PseudoModMap SUMMING_MODS;
    static const PseudoModMap SUMMING_MODS_LOOKUP;

private:
    static PseudoModMap reverseMap(const PseudoModMap &map);
};
