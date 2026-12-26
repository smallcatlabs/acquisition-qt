// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2025 Tom Holz

#pragma once

#include <QHashFunctions> // Needed for std::unordered_map<QString, ...>
#include <QString>

#include <unordered_map>
#include <utility>
#include <vector>

// A mod a pseudo-mod sums, and how much of its value counts: half the Strength
// toward the total life, three times an all-elemental line toward the total
// elemental resistance. A mod by itself counts once.
struct SummedMod
{
    // NOLINTNEXTLINE(google-explicit-constructor): the tables write a mod as its text
    SummedMod(const char *mod, double weight = 1.0)
        : mod(mod)
        , weight(weight)
    {}

    QString mod;
    double weight;
};

struct PseudoMod
{
    // The trade site's id of the same total.
    QString trade_id;
    // The mods whose values it sums, each named once. Lines of every section
    // of an item feed the sums.
    std::vector<SummedMod> sums;
};

// By the name of the pseudo-mod.
using PseudoModMap = std::unordered_map<QString, PseudoMod>;
// The names of the pseudo-mods that sum a mod, each with the mod's weight in
// it, by the mod.
using PseudoModLookup = std::unordered_map<QString, std::vector<std::pair<QString, double>>>;

// `name` with the word "pseudo" before it, unless it begins with it: the kind
// of stat a pseudo-mod is, as a source is of a mod (SourcedName).
QString WithPseudo(const QString &name);

class PseudoModManager
{
public:
    static const PseudoModMap SUMMING_MODS;
    static const PseudoModLookup SUMMING_MODS_LOOKUP;

private:
    static PseudoModLookup reverseMap(const PseudoModMap &map);
};
