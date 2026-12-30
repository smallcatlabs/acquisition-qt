// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QByteArray>
#include <QString>
#include <QStringList>

#include <expected>
#include <set>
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
    // The keys of the search that nothing here reads, each by its path in
    // the search ("filters.misc_filters.filters.ilvl.minimum"), and each
    // said in `notes` too. The site writes none, so a search that has one
    // was written by hand, and wrongly: whoever cannot be shown a note
    // refuses such a search rather than run the rest of it.
    QStringList unread;
};

// A search as a link of the trade site, and a sentence for each thing of the
// search that the link leaves out or that the site reads differently.
struct TradeLink
{
    QString link;
    QStringList notes;
};

// Reads a search link of the Path of Exile 1 trade site, or only the id at its
// end. The id holds the whole search (T36), so nothing is asked of the site.
// The league and the realm of the link are not read. The error is one sentence
// that says why there is no search.
std::expected<TradeSearch, QString> ReadTradeLink(const QString &link,
                                                  const FilterCatalog &catalog,
                                                  const GameData &gameData);

// The same for the search itself, the JSON the id holds. One written as the
// site's API takes it, as the `query` of an object, is read as that `query`.
// A key that nothing reads is in the search's `unread` and its `notes`,
// wherever it is, also in a name or a type that is written as an object.
// The text is one JSON object and nothing else, or it is no search.
std::expected<TradeSearch, QString> ReadTradeQuery(const QByteArray &json,
                                                   const FilterCatalog &catalog,
                                                   const GameData &gameData);

// A search as the site writes one, with each key that is read here: for a
// sentence that says how one is written. It is written from what a search is
// read into, so it has the keys that are read and no other.
QByteArray TradeQueryExample();

// Writes what ReadTradeLink reads: a link of the Path of Exile 1 trade site to
// the search `search` asks for, in `league` of `realm`. The search's own notes
// are not read.
TradeLink WriteTradeLink(const TradeSearch &search,
                         const FilterCatalog &catalog,
                         const GameData &gameData,
                         const QString &realm,
                         const QString &league);

// The search itself, the JSON the id of the link holds. What has to be said of
// it is added to `notes`.
QByteArray WriteTradeQuery(const TradeSearch &search,
                           const FilterCatalog &catalog,
                           const GameData &gameData,
                           QStringList &notes);
