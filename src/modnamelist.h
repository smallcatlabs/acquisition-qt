// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QStringListModel>

#include <memory>
#include <vector>

class GameData;
class Item;

// The names the Mods filter's drop-down offers: the game data's mod names
// and the own-text names of the loaded items (#429). The main window owns
// one and gives its model to the search form. Main thread only: the model
// is read by the form's widgets.
class ModNameList
{
public:
    // What the form's widgets read.
    QStringListModel &model() { return m_model; }

    // Starts the list over with the game data's mod names
    // (GameData::mod_names), dropping the names AddOwnTextNames added.
    void SetGameData(const GameData &game_data);

    // Adds the items' own-text names (Item::own_text_mods), each once and in
    // its place in the order, as inserted rows: a reset would clear the text
    // of every mod row (#429). Names stay in the list until SetGameData.
    void AddOwnTextNames(const std::vector<std::shared_ptr<Item>> &items);

private:
    QStringListModel m_model;
};
