// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QByteArray>
#include <QString>
#include <QStringList>

#include <expected>
#include <set>
#include <utility>
#include <vector>

#include "filters/filterspec.h"
#include "filters/filterstate.h"

class GameData;

// What a search of the trade site becomes here: a state for each filter of the
// catalogue, in its order, the groups that are switched off, and a sentence for
// each thing of the search that was not taken over or is read differently here.
struct TradeSearch
{
    std::vector<FilterState> states;
    // The groups the link has switched off, whose filters are in `states`.
    std::set<FilterGroup> groups_off;
    QStringList notes;
};

// Reads a search link of the Path of Exile 1 trade site, or only the id at its
// end. The id holds the whole search (T36), so nothing is asked of the site.
// The league and the realm of the link are not read. The error is one sentence
// that says why there is no search.
std::expected<TradeSearch, QString> ReadTradeLink(const QString &link,
                                                  const FilterCatalog &catalog,
                                                  const GameData &gameData);

// The same for the search itself, the JSON the id holds.
std::expected<TradeSearch, QString> ReadTradeQuery(const QByteArray &json,
                                                   const FilterCatalog &catalog,
                                                   const GameData &gameData);

// The site's item categories that are one item class of the game data, each
// with that class's name: "accessory.ring", "Rings".
const std::vector<std::pair<QString, QString>> &TradeCategories();
