// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QDir>
#include <QString>

#include <array>
#include <cstddef>
#include <expected>
#include <initializer_list>
#include <optional>
#include <utility>
#include <vector>

#include "sessionidentity.h"

class QSqlDatabase;

// One entry of the currency history: when, and the total and counts, as
// CurrencyManager writes them.
struct CurrencyUpdate
{
    long long timestamp{0};
    QString value;
};

// The settings a session keeps per realm and league (#295, #536, F22): the
// forum shop's threads, template, last posted hash and what that post listed
// (#521), the Refresh Checked boxes, and the currency ratios, last value and
// history. It is the only thing that knows where and under which keys they
// are stored; the consumers (Shop, BuyoutManager, CurrencyManager) parse and
// serialize the values.
//
// It is a part of the user store (UserStore::league()), in the tables
// league_settings(realm, league, key, value) and currency_history(realm,
// league, timestamp, value), and exists only loaded: UserStore::open reads
// every setting of the session's league, or refuses. A value read here is
// the value in force until a write of it succeeds; a write that fails
// changes nothing, here or in the store, and says so to the caller, which
// must look. A write of more than one value is one transaction.
//
// Versions before schema 4 kept them in a file per account and league,
// data/<SqliteDataStore::MakeFilename(account, league)>, in its tables
// data(key, value) and currency(timestamp, value). The store's open copies
// them from there once for each realm and league, byte for byte: the nine
// keys and the history, and nothing else of the file, which is only read
// and stays as input to the buyout importer. The file's name has no realm,
// so each realm an earlier version could log into copies it at its first
// session; any other realm starts empty (ruled on #536). Main thread only.
class LeagueSettings
{
public:
    LeagueSettings(const LeagueSettings &) = delete;
    LeagueSettings &operator=(const LeagueSettings &) = delete;

    // The forum shop: its threads, ';'-joined; its template; and the hash of
    // what was last posted to them.
    const QString &shopThreads() const { return value(Key::ShopThreads); }
    const QString &shopTemplate() const { return value(Key::ShopTemplate); }
    const QString &shopHash() const { return value(Key::ShopHash); }
    // Stores the threads and empties the hash, together or not at all: new
    // threads with the old hash would skip posting to them.
    [[nodiscard]] bool setShopThreads(const QString &threads);
    [[nodiscard]] bool setShopTemplate(const QString &shop_template);
    [[nodiscard]] bool setShopHash(const QString &hash);
    // What the last post listed, as Shop writes it (WriteShopPost), so that
    // the next update, in this session or a later one, is compared with it
    // (#521). Stored with the post's hash, together or not at all: the two
    // describe the same post.
    const QString &shopLastPost() const { return value(Key::ShopLastPost); }
    [[nodiscard]] bool setShopPost(const QString &hash, const QString &post);

    // The Refresh Checked boxes, as BuyoutManager serializes them.
    const QString &refreshChecked() const { return value(Key::RefreshChecked); }
    [[nodiscard]] bool setRefreshChecked(const QString &state);

    // The currency ratios against the Divine Orb (#38).
    const QString &currencyItems() const { return value(Key::CurrencyItems); }
    [[nodiscard]] bool setCurrencyItems(const QString &items);
    // What earlier versions stored, which CurrencyManager converts once: the
    // ratios against the Exalted Orb, never written here (a version from
    // before #38 still reads them), and the list from before the JSON format.
    const QString &exaltedCurrencyItems() const { return value(Key::ExaltedCurrencyItems); }
    const QString &currencyBase() const { return value(Key::CurrencyBase); }
    // Stores the ratios converted from currencyBase() and empties it, so it
    // is converted once.
    [[nodiscard]] bool setCurrencyItemsFromBase(const QString &items);
    // The last value recorded in the history.
    const QString &currencyLastValue() const { return value(Key::CurrencyLastValue); }
    [[nodiscard]] bool setCurrencyLastValue(const QString &value);
    // Adds an entry to the history and makes its value the last value,
    // together or not at all (#285). An entry in the same second as another
    // replaces it.
    [[nodiscard]] bool addCurrencyUpdate(const CurrencyUpdate &update);
    // The history, oldest first, or why it could not be read.
    std::expected<std::vector<CurrencyUpdate>, QString> currencyHistory();

private:
    enum class Key : std::size_t {
        ShopThreads,
        ShopTemplate,
        ShopHash,
        RefreshChecked,
        CurrencyItems,
        ExaltedCurrencyItems,
        CurrencyBase,
        CurrencyLastValue,
        ShopLastPost,
        Count,
    };
    static constexpr std::size_t kKeyCount = static_cast<std::size_t>(Key::Count);
    using Values = std::array<QString, kKeyCount>;

    // Only the store makes one, and only its open sets it up, in the order
    // of the steps below.
    friend class UserStore;
    LeagueSettings(QSqlDatabase &db, const QDir &data_dir, const SessionIdentity &scope);

    // The tables, for a fresh store and for the step to schema 4.
    static bool ensureSchema(QSqlDatabase &db);
    // The file of an earlier version that this league's settings are copied
    // from; empty when the realm copies none, or there is no file.
    const QString &oldFile() const { return m_old_file; }
    // 1. Before the store's transaction: whether the old file is still to
    //    be copied, which it is until the store has set the league up; empty
    //    when the store could not be asked.
    std::optional<bool> copiesOldFile();
    // 2. Before the store's transaction, since SQLite attaches no file
    //    inside one: reads what the copy takes from the old file into
    //    temporary tables. False when the file could not be read: it is
    //    never taken for an empty one.
    bool stageOldFile();
    // 3. Inside the store's transaction, once the tables exist: a league
    //    the store has not set up gets what was staged, and its row in
    //    `leagues`, so it is copied once. Then every setting is read.
    bool setUp();
    // 4. After the transaction, however it ended.
    void dropStaged();

    const QString &value(Key key) const { return m_values[static_cast<std::size_t>(key)]; }
    // Whether the league has its row in `leagues`; empty when that could
    // not be read.
    std::optional<bool> isSetUp();
    // Reads every setting of the league.
    bool load();
    // Writes every value, in one transaction when there is more than one,
    // and holds them only once they are stored.
    bool write(std::initializer_list<std::pair<Key, QString>> values);

    QSqlDatabase &m_db;
    const QString m_realm;
    const QString m_league;
    const QString m_old_file;
    Values m_values;
};
