// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2014 Ilya Zhuravlev

#pragma once

#include <QString>
#include <QStringList>
#include <QStringView>

#include "modtable.h"

class GameData;

// What becomes of a line that fits no mod name of the game data (#429).
// Filed under its own text, each number is written "#" (a sign before it
// stays in the text) and the value is the mean of the numbers, 0 if there
// are none. Item::unnamed_lines says which items' lines are filed.
enum class UnnamedLine { Dropped, FiledUnderItsText };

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

// A stat of one source is a mod name of its own: "implicit +# to maximum
// Life" beside "+# to maximum Life", which is the stat of any source.
QString SourcedName(const QString &source, const QString &name);

// The name after the source `name` begins with; empty if it begins with
// none. A source is in lower case, which the mods of the game that begin
// with such a word ("Implicit Modifiers Cannot Be Changed") are not.
QString WithoutSource(const QString &name);
