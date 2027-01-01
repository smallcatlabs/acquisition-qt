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

// The names the Mods filter offers: the game data's mod names and those only
// the loaded items give, a line's own text (#429) and the names with a
// source (SourcedName), each with the number of loaded items that have it,
// which orders them (#541). The main window owns one and gives it to the
// search form, whose rows ask it for the names that match what is typed.
// Names that differ only in case are one name, as they are to a search
// (ModNameEqual), spelled as the first of them in code-point order. Main thread
// only.
class ModNameList
{
public:
    // Starts the list over with `names`, dropping the names AddOwnTextNames
    // added and what CountItems counted.
    void setNames(const QStringList &names);

    // SetNames with the game data's mod names (GameData::mod_names).
    void setGameData(const GameData &game_data);

    // Adds the names of the items' mods that the game data does not have: a
    // line's own text, and every name with a source (SourcedName). An item
    // spells a name as the first of its lines does. Names stay in the list
    // until SetNames.
    void addOwnTextNames(const std::vector<std::shared_ptr<Item>> &items);

    // Counts, for each name of the list, the items of `items` that have it:
    // the items a Mods row of that name finds. An item counts once for a
    // name, however many of its lines add to it, and counts for each
    // pseudo-mod its lines feed. The count takes the place of the last
    // one. It is one pass over every item's lines, so it is made where
    // the loaded items are at hand whole (a snapshot), not for each reply
    // of a refresh. A name the list does not hold is not counted.
    void countItems(const std::vector<std::shared_ptr<Item>> &items);

    // Whether `name` is a name of the list, or a mod's with a source before
    // it: that is a stat's name whether or not a loaded item has it. A
    // pseudo-mod has no source.
    bool contains(const QString &name) const;
    qsizetype size() const { return static_cast<qsizetype>(m_names.size()); }

    // The first `limit` names that hold `query`, case and the white space
    // around it ignored. A query that begins with "~" is terms, split at
    // white space: a name holds it when it holds each term, in any order and
    // perhaps inside a longer word (#800). A pseudo-mod is matched as if its
    // name began with "pseudo", as some do. Names with a source come after
    // all those without. Within each kind, names that more of the counted
    // items have come first (CountItems), so a name no item has comes after
    // those some item has. Among names that as many items have, those in
    // which more of the terms start a word come first, then shorter names,
    // then by name, case ignored. A word starts at the start of the name or
    // after a character that is not a letter or a digit. A query of no terms
    // matches no name.
    QStringList matches(const QString &query, qsizetype limit) const;

private:
    struct Name
    {
        QString spelling;
        QString matched;     // what Matches looks in, case folded; never shown
        qsizetype items = 0; // what CountItems counted
    };

    void add(const QString &name);

    // Each name by its case-folded form.
    std::map<QString, Name> m_names;
};
