// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2014 Ilya Zhuravlev

#pragma once

#include <QString>
#include <QStringList>
#include <QStringView>

#include <cstdint>
#include <optional>

#include "modcatalogue.h"
#include "modtable.h"

class GameData;

// What becomes of a line that fits no mod name of the game data (#429).
// Filed under its own text, each number is written "#" (a sign before it
// stays in the text) and the value is the mean of the numbers, 0 if there
// are none. Item::unnamed_lines says which items' lines are filed.
enum class UnnamedLine { Dropped, FiledUnderItsText };

// What a mod line says, whatever item it is on: the mod it is of and the
// numbers it has. Its value is their mean (MeanOf). With the game data and
// the line's sources, all that AddModToTable files follows from it.
struct ModReading
{
    // The mod: a mod name of the game data, or the line's own text with "#"
    // for its numbers. Nothing for a line that is not filed.
    std::optional<ModCatalogue::Match> mod;
    // Whether the mod is one the game data names.
    bool is_known = false;
    // Only for a line the game data does not know: the mod the pseudo-mods
    // count it as, where one of them sums it. The rewrite is not that of its
    // own text (a run of digits and points is one number here), so the
    // numbers are not always the same.
    std::optional<ModCatalogue::Match> summed;
};

ModReading ReadModLine(const GameData &game_data,
                       const QString &line,
                       UnnamedLine unnamed = UnnamedLine::Dropped);

// Adds a mod line to the table under the name the game data gives it, and
// under that name with each of the line's sources before it (SourcedName).
void AddModToTable(const GameData &game_data,
                   const QString &mod,
                   ModTable &output,
                   UnnamedLine unnamed = UnnamedLine::Dropped,
                   const QStringList &sources = {});

// The sources of the trade site's stats that a line can have here: explicit,
// implicit, crafted, fractured and enchant. Item::LoadModifiers says which
// a line has.
const QStringList &StatSources();

// The same, each by its place in StatSources().
enum class ModSource : std::uint8_t { Explicit, Implicit, Crafted, Fractured, Enchant };

// The bit of a source among those a line has (ItemModLine::sources).
constexpr std::uint8_t SourceBit(ModSource source)
{
    return static_cast<std::uint8_t>(1U << static_cast<unsigned>(source));
}

// The words of the sources whose bits are set, in the order of StatSources().
QStringList SourcesIn(std::uint8_t bits);

// A stat of one source is a mod name of its own: "implicit +# to maximum
// Life" beside "+# to maximum Life", which is the stat of any source.
QString SourcedName(const QString &source, const QString &name);

// The name after the source `name` begins with; empty if it begins with
// none. A source is in lower case, which the mods of the game that begin
// with such a word ("Implicit Modifiers Cannot Be Changed") are not.
QString WithoutSource(const QString &name);
