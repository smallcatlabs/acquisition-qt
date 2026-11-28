// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2014 Ilya Zhuravlev

#pragma once

#include <QString>
#include <QStringList>
#include <QStringListModel>
#include <QStringView>

#include <memory>
#include <unordered_map>
#include <vector>

class GameData;
class Item;
typedef std::unordered_map<QString, double> ModTable;

// The names the Mods filter offers. Main thread only.
QStringListModel &mod_list_model();

// Sets the Mods filter's list to the game data's mod names
// (GameData::mod_names), dropping the names AddOwnTextModNames added. Main
// thread only.
void SetModListNames(const GameData &game_data);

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

// Adds the items' own-text names (Item::own_text_mods) to the list of names
// the Mods filter offers, each once and in its place in the order, as
// inserted rows: a reset would clear the text of every mod row (#429).
// Names stay in the list until the game data is loaded again. Main thread
// only: the list is a model the search form's widgets read.
void AddOwnTextModNames(const std::vector<std::shared_ptr<Item>> &items);
