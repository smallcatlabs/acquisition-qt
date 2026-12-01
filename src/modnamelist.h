// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QString>
#include <QStringList>

#include <map>
#include <memory>
#include <vector>

class GameData;
class Item;

// The names the Mods filter offers: the game data's mod names and the
// own-text names of the loaded items (#429). The main window owns one and
// gives it to the search form, whose rows ask it for the names that match
// what is typed (#541). Names that differ only in case are one name, as in
// an item's mod table (ModTable), spelled as the first of them in code-point
// order. Main thread only.
class ModNameList
{
public:
    // Starts the list over with `names`, dropping the names AddOwnTextNames
    // added.
    void SetNames(const QStringList &names);

    // SetNames with the game data's mod names (GameData::mod_names).
    void SetGameData(const GameData &game_data);

    // Adds the items' own-text names (Item::own_text_mods), each once. Names
    // stay in the list until SetNames.
    void AddOwnTextNames(const std::vector<std::shared_ptr<Item>> &items);

    bool contains(const QString &name) const { return m_names.contains(name.toCaseFolded()); }
    qsizetype size() const { return static_cast<qsizetype>(m_names.size()); }

    // The first `limit` names that hold every word of `query`, case ignored
    // and in any order, a word perhaps inside a longer one. Names in which
    // more of the words start a word come first, then shorter names, then by
    // name, case ignored. A word starts at the start of the name or after a
    // character that is not a letter or a digit. A query of no words matches
    // no name.
    QStringList Matches(const QString &query, qsizetype limit) const;

private:
    void Add(const QString &name);

    // Each name's spelling, by its case-folded form, which Matches reads.
    std::map<QString, QString> m_names;
};
