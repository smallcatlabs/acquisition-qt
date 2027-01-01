// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QHashFunctions> // Needed for std::unordered_map<QString, ...>
#include <QString>
#include <QStringList>

#include <unordered_map>

#include "modlinetable.h"
#include "modlist.h"
#include "modnamemap.h"

class GameData;
class Item;

// The sums of an item's mods as one table: each name, as the first of its
// lines spells it, with the sum of what they add to it. The application held
// one for every item until #1003. It now sums by id, for the names a search
// asks (ModSum), and only the tests have the whole table.
using ModTable = std::unordered_map<QString, double, ModNameHash, ModNameEqual>;

// The table of an item, from what the application's table of lines says each
// of its lines adds: what the golden files print.
ModTable modTableOf(const Item &item);

// What one line adds, by the same table.
ModTable modTableOf(const ModLineTable &lines, ModLineTable::LineId id);

// The filing as the application did it until #1003: each line read again,
// and added name by name. The rule of the sums (modSumDifferences,
// corpusrules.h) holds the application's against it, bit for bit, so it
// follows no change made there.
//
// Adds a mod line to the table under the name the game data gives it, and
// under that name with each of the line's sources before it (SourcedName).
void addModToTable(const GameData &game_data,
                   const QString &mod,
                   ModTable &output,
                   UnnamedLine unnamed = UnnamedLine::Dropped,
                   const QStringList &sources = {});

// An item's table by that filing, its lines in the order it holds them.
// `game_data` is what the item was built from.
ModTable filedLineByLine(const GameData &game_data, const Item &item);
