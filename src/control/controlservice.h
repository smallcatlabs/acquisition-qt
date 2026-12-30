// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QDateTime>
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>

#include <chrono>
#include <expected>
#include <functional>
#include <vector>

#include "control/placeselector.h"
#include "refreshoutcome.h"
#include "util/mcpprotocol.h"

class BuyoutManager;
class CharacterRepo;
class ItemsManager;
class MainWindow;
class RefreshWorker;
class RowSelector;
class Search;
class SessionIdentity;
class Shop;
class StashRepo;

// Which of the rows there are a tool answers: after `offset` of them, at
// most `limit`. A call says it by its arguments of those names.
struct ControlPage
{
    qsizetype offset = 0;
    qsizetype limit = 0;
};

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
                   StashRepo &stashes,
                   CharacterRepo &characters,
                   MainWindow &main_window,
                   QObject *parent = nullptr);

    // Does the tool, which is one of ControlTools(), and answers it: before
    // it returns, but for a call that waits (below).
    void call(const mcp::Tool &tool, const QJsonObject &arguments, mcp::Protocol::Answer answer);

    // The calls that wait (`wait`, #985). A call that asks to wait while
    // Acquisition is not idle is kept here with what answers it, and
    // nowhere else; every tool that waits asks answerWhenIdle. Idle is: the
    // stored items are loaded and no refresh runs (isIdle). A call is in the
    // list from when it is kept until it leaves in one of these ways, and
    // each is answered once at most:
    //
    //   what happens                            | the calls that wait
    //   ----------------------------------------|---------------------------
    //   a refresh has ended, or the stored      | if Acquisition is idle on
    //   items are loaded (answerIfIdle, on the  | that turn, all are answered
    //   turn after the signal)                  | and leave; if not, all stay
    //   a call's seconds have passed (its own   | that call is answered and
    //   single-shot timer)                      | leaves; the others stay
    //   the control is switched off             | all leave unanswered
    //   (dropWaiting)                           |
    //   the session ends (the destructor)       | all leave unanswered
    //
    // An answer is read when it is given, never when the call was made. A
    // client that leaves alone is not heard of: its call stays until one of
    // the above, and its answer is then dropped by the socket
    // (ControlServer).

    // How many calls wait for their answer.
    qsizetype waiting() const { return qsizetype(m_waiting.size()); }
    // Nobody is there to be answered any more: the user has switched the
    // control off, which closed every connection.
    void dropWaiting();

private:
    mcp::Called help(const QJsonObject &arguments) const;
    mcp::Called status() const;
    void status(const QJsonObject &arguments, mcp::Protocol::Answer answer);
    mcp::Called places(const QJsonObject &arguments) const;
    void refresh(const QJsonObject &arguments, mcp::Protocol::Answer answer);
    // What `refresh` has started: the rows of the places as the call found
    // them, which its answer has only where it cannot read them again when
    // it is given; whether a refresh ran when the window had been asked for
    // it; and whether the call was to start one, which it is not where its
    // keys select no place.
    struct Started
    {
        QJsonObject places;
        bool running = false;
        bool expected = false;
    };
    // Asks the window for the refresh a call of `refresh` means, or says
    // why the call is refused, with nothing started.
    std::expected<Started, QString> startRefresh(const QJsonObject &arguments);
    mcp::Called check(const QJsonObject &arguments);
    mcp::Called items(const QJsonObject &arguments) const;
    mcp::Called searches(const QJsonObject &arguments) const;
    mcp::Called openSearch(const QJsonObject &arguments);
    mcp::Called closeSearch(const QJsonObject &arguments);

    // The stored items are loaded and no refresh runs.
    bool isIdle() const;
    // Answers a call with what `says` gives: now where `wait` is none or
    // Acquisition is idle, and otherwise when it is idle or `wait` has
    // passed, whichever is first. `says` is asked when the answer is given.
    void answerWhenIdle(std::chrono::seconds wait,
                        std::function<mcp::Called()> says,
                        mcp::Protocol::Answer answer);
    // Answers every call that waits, if Acquisition is idle.
    void answerIfIdle();
    // The same on the next turn of the event loop, for a signal that can
    // mean Acquisition has become idle: the worker is not idle while it
    // sends the last signals of a refresh, and the window and the shop hear
    // them too, in no order to rely on.
    void lookForIdleNext();

    // What the fields of a place are read from besides the place
    // (placeselector.h): the places published now, the buyout manager, the
    // items published now, and the store, for when a place's reply was
    // fetched.
    PlaceFacts placeFacts() const;

    // The places a tool's argument `places` means (placeselector.h), of
    // those published now. Every tool that takes places asks here.
    std::expected<PlaceSelection, QString> selectPlaces(const QJsonObject &arguments) const;

    // The same for a tool that acts on the places, which is told what it
    // acts on: a call of `tool` that does not give `places` is refused.
    std::expected<PlaceSelection, QString> selectPlacesToActOn(const char *tool,
                                                               const QJsonObject &arguments) const;

    // What `places` answers for the places selected: how many there are, a
    // row for each of those `page` asks for (PlaceRow), how many there are
    // after them, and what of the argument matched nothing, under the
    // argument's name. Every tool that answers places answers this, so a
    // place has one row.
    QJsonObject placesAnswer(const PlaceSelection &selected, const ControlPage &page) const;

    // Puts on `search`, which is the call's own, what a tool's argument
    // `search` asks: filters written out, the search of a trade link, or
    // that of one of the window's search tabs. Gives the notes of a trade
    // link, a sentence for each thing it asks that the search does not;
    // none for anything else. An argument that is not read whole is refused,
    // and `search` is as it was. Every tool that takes a search asks here.
    std::expected<QStringList, QString> setSearch(const QJsonObject &arguments,
                                                  Search &search) const;

    // What a call asks of the items it is answered, beside the search and
    // the places.
    struct RowsAsked
    {
        // Which of the items are rows. Without one, none: the count alone.
        ControlPage page = {};
        // The ids of the items meant, of which an item has one; null where
        // the call names none, and every item is meant.
        const QSet<QString> *named = nullptr;
        // What the call's argument `items` asks of an item's row; null where
        // it asks nothing, and every item is meant.
        const RowSelector *items = nullptr;
        // Each row in full: with the item's text, why it is legacy, and its
        // influences (`detail` as `full`).
        bool full = false;
    };

    // What a search of a call's own shows in `in_places`: how many items, and
    // a row for each of those `asked` says, place after place. `search`
    // has its filters set (setSearch, Search::setFilters) and filters the
    // published items here, once (Search::FilterItems). `items` answers
    // this, and `searches` counts a search tab with it.
    struct Found
    {
        qint64 matched = 0;
        QJsonArray rows;
    };
    Found find(Search &search,
               const std::vector<ItemLocation> &in_places,
               const RowsAsked &asked) const;

    // A search tab of the window as a row of an answer: its name, what it
    // asks, how many items match that now and whether the window shows it;
    // in `full`, which `searches` answers where its `detail` asks, also its
    // search as a trade link. Every tool that answers a search tab answers
    // this, so a tab has one row. `everywhere` is everyPlace(): a tab's
    // count is of all the items that match it.
    QJsonObject searchRow(const Search &tab,
                          const std::vector<ItemLocation> &everywhere,
                          bool full) const;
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
    // The session's store of replies, read for when each was fetched and
    // for nothing else. Not const: a repo's reads are not const functions.
    StashRepo &m_stashes;
    CharacterRepo &m_characters;
    // Not const: an act is the window's to do (rule 1).
    MainWindow &m_main_window;
    // How the last refresh of this run ended: `none` before any did. And
    // when, in UTC: no time before any did.
    QString m_last_refresh{"none"};
    QDateTime m_last_refresh_ended;

    // A call that waits: what it is answered, asked when it is answered,
    // and what takes the answer. `id` is what its timer knows it by.
    struct Waiting
    {
        quint64 id = 0;
        std::function<mcp::Called()> says;
        mcp::Protocol::Answer answer;
    };
    std::vector<Waiting> m_waiting;
    quint64 m_last_waiting_id = 0;
};
