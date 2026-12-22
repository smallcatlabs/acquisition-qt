// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QDir>
#include <QString>

#include <array>
#include <cstddef>
#include <expected>
#include <initializer_list>
#include <memory>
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

// Why a session's league settings could not be opened (#295). The session is
// not started on them, and the user is told which of these it was.
struct LeagueSettingsError
{
    enum class Kind {
        // The file could not be opened, or a setting in it could not be
        // read.
        Unreadable,
        // The file, or the folder it is in, cannot be written: it could not
        // be created, renamed to its current name, or written.
        NotWritable,
    };
    Kind kind;
    // The file, so the user can find it.
    QString path;

    // What the user is told: what happened, what to do, and the file.
    QString message() const;
};

// The settings a session keeps per account and league (#295, F22): the forum
// shop's threads, template, last posted hash and what that post listed
// (#521), the Refresh Checked boxes,
// and the currency ratios, last value and history. It is the only thing that
// knows where and under which keys they are stored; the consumers (Shop,
// BuyoutManager, CurrencyManager) parse and serialize the values.
//
// It exists only loaded: open() reads every setting up front, or says why it
// could not, and the session is not started without them. A value read here
// is the value in force until a write of it succeeds; a write that fails
// changes nothing, here or in the file, and says so to the caller, which
// must look. A write of more than one value is one transaction.
//
// Stored for now in the per-league key-value file of earlier versions,
// data/<SqliteDataStore::MakeFilename(account, league)>, in its tables
// data(key, value) and currency(timestamp, value), byte for byte as before.
// Main thread only.
class LeagueSettings
{
public:
    // Opens the settings of `scope` under `data_dir`. A missing file is a new
    // league: the file is created and every setting is empty. The settings
    // are read before anything in the file is changed, so a refusal leaves
    // it as it was.
    static std::expected<std::unique_ptr<LeagueSettings>, LeagueSettingsError> open(
        const QDir &data_dir, const SessionIdentity &scope);
    ~LeagueSettings();
    LeagueSettings(const LeagueSettings &) = delete;

    // The tables these settings move to in the user store (#536), for a
    // fresh store and for the step to schema 4. Nothing reads or writes
    // them yet.
    static bool ensureSchema(QSqlDatabase &db);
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

    explicit LeagueSettings(const QString &filename);

    const QString &value(Key key) const { return m_values[static_cast<std::size_t>(key)]; }
    // Writes every value, in one transaction when there is more than one,
    // and holds them only once they are stored.
    bool write(std::initializer_list<std::pair<Key, QString>> values);
    // Reads every setting, and the history's shape, through the open
    // connection.
    std::expected<Values, QString> readAll();
    // Makes the tables the file lacks and finds a file that cannot be
    // written, in one transaction; why not, when it cannot.
    std::optional<LeagueSettingsError::Kind> prepareForWrites(const QString &filename);

    QString m_filename;
    // Not a member by value: the header stays free of Qt SQL for its
    // includers.
    std::unique_ptr<QSqlDatabase> m_db;
    Values m_values;
};
