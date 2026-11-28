// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2014 Ilya Zhuravlev

#pragma once

#include <QString>
#include <QStringList>
#include <QStringView>

#include <unordered_map>

class GameData;
typedef std::unordered_map<QString, double> ModTable;

// What becomes of a line that fits no mod name of the game data (#429).
// Filed under its own text, each number is written "#" (a sign before it
// stays in the text) and the value is the mean of the numbers, 0 if there
// are none. Item::unnamed_lines says which items' lines are filed.
enum class UnnamedLine { Dropped, FiledUnderItsText };

// Adds a mod line to the table under the name the game data gives it.
void AddModToTable(const GameData &game_data,
                   const QString &mod,
                   ModTable &output,
                   UnnamedLine unnamed = UnnamedLine::Dropped);
