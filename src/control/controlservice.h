// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QJsonArray>
#include <QObject>
#include <QString>
#include <QStringList>

#include <expected>
#include <vector>

#include "control/placeselector.h"
#include "refreshoutcome.h"
#include "util/mcpprotocol.h"

class QAction;

class BuyoutManager;
class ItemsManager;
class MainWindow;
class RefreshWorker;
class Search;
class SessionIdentity;
class Shop;

// What the tools of the control do (controltools.h, which has the rules
// every tool keeps; #930), in the session they are called on. A tool that
// looks reads the session through const access; one that acts goes through
// the window.
class ControlService : public QObject
{
    Q_OBJECT
public:
    ControlService(const SessionIdentity &identity,
                   const ItemsManager &items_manager,
                   const BuyoutManager &buyout_manager,
                   const RefreshWorker &items_worker,
                   const Shop &shop,
                   MainWindow &main_window,
                   QObject *parent = nullptr);

    // Does the tool, which is one of ControlTools().
    mcp::Called call(const mcp::Tool &tool, const QJsonObject &arguments);

private:
    mcp::Called help(const QJsonObject &arguments) const;
    mcp::Called status() const;
    mcp::Called tabs(const QJsonObject &arguments) const;
    mcp::Called menu(const QJsonObject &arguments);
    mcp::Called refresh(const QJsonObject &arguments);
    mcp::Called check(const QJsonObject &arguments);
    mcp::Called items(const QJsonObject &arguments) const;
    mcp::Called show(const QJsonObject &arguments) const;
    mcp::Called searches() const;
    mcp::Called openSearch(const QJsonObject &arguments);
    mcp::Called closeSearch(const QJsonObject &arguments);

    // The window's action of that name, where `menu` serves it
    // (ControlMenuActions); null for any other name.
    QAction *servedAction(const QString &name) const;

    // The places a tool's argument `places` means (placeselector.h), of
    // those published now. Every tool that takes places asks here.
    std::expected<PlaceSelection, QString> selectPlaces(const QJsonObject &arguments) const;

    // The same for a tool that acts on the places, which is told what it
    // acts on: a call of `tool` that does not give `places` is refused.
    std::expected<PlaceSelection, QString> selectPlacesToActOn(const char *tool,
                                                               const QJsonObject &arguments) const;

    // What `tabs` answers for the places selected: how many there are, a row
    // for each of the first `limit`, and what of the argument matched
    // nothing. Every tool that answers places answers this, so a place has
    // one row.
    QJsonObject placesAnswer(const PlaceSelection &selected, qsizetype limit) const;

    // Puts on `search`, which is the call's own, what a tool's argument
    // `search` asks: filters written out, the search of a trade link, or
    // that of one of the window's search tabs. Gives the notes of a trade
    // link, a sentence for each thing it asks that the search does not;
    // none for anything else. An argument that is not read whole is refused,
    // and `search` is as it was. Every tool that takes a search asks here.
    std::expected<QStringList, QString> setSearch(const QJsonObject &arguments,
                                                  Search &search) const;

    // What a search of a call's own shows in `places`: how many items, and
    // a row for each of the first `limit`, place after place. `search` has
    // its filters set (setSearch, Search::setFilters) and filters the
    // published items here, once (Search::FilterItems). `items` answers
    // this, and `searches` counts a search tab with it.
    struct Found
    {
        qint64 matched = 0;
        QJsonArray rows;
    };
    Found find(Search &search, const std::vector<ItemLocation> &places, qsizetype limit) const;

    // A search tab of the window as a row of an answer: its name, what it
    // asks, how many items match that now, whether the window shows it, and
    // its search as a trade link. Every tool that answers a search tab
    // answers this, so a tab has one row. `everywhere` is everyPlace(): a
    // tab's count is of all the items that match it.
    QJsonObject searchRow(const Search &tab, const std::vector<ItemLocation> &everywhere) const;
    std::vector<ItemLocation> everyPlace() const;

    // The window's search tabs named `name`, each by its place in
    // MainWindow::SearchTabs(). A name is no id: two tabs can have one, and
    // nothing then says which is meant. So wherever a call names a tab
    // (`name` of open_search and close_search, `tab` of a search), a name
    // that two or more have is refused, and this is the one lookup.
    std::vector<int> searchTabsNamed(const QString &name) const;
    // The names of the window's search tabs, in their order there.
    QStringList searchTabNames() const;
    // The sentence that refuses a name no search tab has, which names those
    // there are.
    QString noSearchTabNamed(const QString &name) const;
    // The sentence that refuses a name `count` search tabs have. `so` says
    // what was not done for it, and what the caller can do.
    QString severalSearchTabsNamed(const QString &name, size_t count, const QString &so) const;

    const SessionIdentity &m_identity;
    const ItemsManager &m_items_manager;
    const BuyoutManager &m_buyout_manager;
    const RefreshWorker &m_items_worker;
    const Shop &m_shop;
    // Not const: an act is the window's to do (rule 1).
    MainWindow &m_main_window;
    // How the last refresh of this run ended: `none` before any did.
    QString m_last_refresh{"none"};
};
