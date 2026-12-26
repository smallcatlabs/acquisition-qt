// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "datastore/leaguesettings.h"

#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QStringList>

#include <array>

#include "datastore/datastore_utils.h"
#include "util/spdlog_qt.h" // IWYU pragma: keep

namespace {

    // A row of `leagues` means the store has set the league up: its settings
    // were copied from the file of an earlier version, or it had none.
    constexpr const char *CREATE_LEAGUES_TABLE{R"(
CREATE TABLE IF NOT EXISTS leagues (
    realm   TEXT NOT NULL,
    league  TEXT NOT NULL,
    PRIMARY KEY (realm, league)
)
)"};

    // `value` has no affinity, as the column an earlier version kept these
    // in had none, so a copied value keeps its storage class and bytes.
    constexpr const char *CREATE_LEAGUE_SETTINGS_TABLE{R"(
CREATE TABLE IF NOT EXISTS league_settings (
    realm   TEXT NOT NULL,
    league  TEXT NOT NULL,
    key     TEXT NOT NULL,
    value   BLOB,
    PRIMARY KEY (realm, league, key)
)
)"};

    constexpr const char *CREATE_CURRENCY_HISTORY_TABLE{R"(
CREATE TABLE IF NOT EXISTS currency_history (
    realm       TEXT NOT NULL,
    league      TEXT NOT NULL,
    timestamp   INTEGER NOT NULL,
    value       TEXT,
    PRIMARY KEY (realm, league, timestamp)
)
)"};

    // The realms an earlier version could log into, and so the only ones
    // the file of one can hold the settings of. A fixed list, by ruling
    // (#536): a realm added later starts empty, or Path of Exile 2's
    // Standard would take over the shop threads of Path of Exile 1's.
    const QStringList kRealmsOfOldFiles{"pc", "sony", "xbox"};

    // The key each setting is stored under, as earlier versions stored it.
    QString keyName(std::size_t key)
    {
        static const std::array<QString, 9> names{
            "shop",                  // ShopThreads
            "shop_template",         // ShopTemplate
            "shop_hash",             // ShopHash
            "refresh_checked_state", // RefreshChecked
            "currency_items_divine", // CurrencyItems
            "currency_items",        // ExaltedCurrencyItems
            "currency_base",         // CurrencyBase
            "currency_last_value",   // CurrencyLastValue
            "shop_last_post",        // ShopLastPost
        };
        return names.at(key);
    }

    // The name of the file an earlier version kept the settings of an account
    // and league in: "Name#1234" and "Standard" give the MD5 of
    // "Name|Standard", then "-1234".
    QString oldFileName(const QString &account, const QString &league)
    {
        const QStringList parts = account.split('#');
        const QByteArray key = (parts[0] + "|" + league).toUtf8();
        const QString name = QCryptographicHash::hash(key, QCryptographicHash::Md5).toHex();
        return (parts.size() > 1) ? name + "-" + parts[1] : name;
    }

    // The file an earlier version kept the settings of `scope` in, when the
    // realm is one of its realms and the file exists: under the name with
    // the account's discriminator, or else the name from before
    // discriminators, which is that name without it. Asked before the file
    // is attached, because SQLite creates a file that does not exist. A link
    // is a file even when its target is missing, whatever exists() says of
    // one on this system: stageOldFile refuses it.
    QString findOldFile(const QDir &data_dir, const SessionIdentity &scope)
    {
        if (!kRealmsOfOldFiles.contains(scope.realm())) {
            return {};
        }
        const QString filename = data_dir.absoluteFilePath(
            oldFileName(scope.account(), scope.league()));
        for (const QString &name : {filename, filename.chopped(5)}) {
            const QFileInfo file(name);
            if (file.exists() || file.isSymbolicLink()) {
                return name;
            }
        }
        return {};
    }

    bool run(QSqlQuery &q, const QString &sql)
    {
        if (!q.exec(sql)) {
            ds::logQueryError("LeagueSettings", q);
            return false;
        }
        return true;
    }

} // namespace

LeagueSettings::LeagueSettings(QSqlDatabase &db, const QDir &data_dir, const SessionIdentity &scope)
    : m_db(db)
    , m_realm(scope.realm())
    , m_league(scope.league())
    , m_old_file(findOldFile(data_dir, scope))
{
    static_assert(kKeyCount == 9, "every key has a name in keyName()");
}

bool LeagueSettings::ensureSchema(QSqlDatabase &db)
{
    QSqlQuery q(db);
    return run(q, CREATE_LEAGUES_TABLE) && run(q, CREATE_LEAGUE_SETTINGS_TABLE)
           && run(q, CREATE_CURRENCY_HISTORY_TABLE);
}

std::optional<bool> LeagueSettings::isSetUp()
{
    QSqlQuery q(m_db);
    q.prepare("SELECT 1 FROM leagues WHERE realm = ? AND league = ?");
    q.addBindValue(m_realm);
    q.addBindValue(m_league);
    if (!q.exec()) {
        ds::logQueryError("LeagueSettings::isSetUp", q);
        return std::nullopt;
    }
    const bool set_up = q.next();
    if (q.lastError().isValid()) {
        ds::logQueryError("LeagueSettings::isSetUp", q);
        return std::nullopt;
    }
    return set_up;
}

std::optional<bool> LeagueSettings::copiesOldFile()
{
    if (m_old_file.isEmpty()) {
        return false;
    }
    // A store from before schema 4 has no table of leagues yet, and so has
    // set none up.
    QSqlQuery q(m_db);
    if (!q.exec("SELECT 1 FROM sqlite_master WHERE type = 'table' AND name = 'leagues'")) {
        ds::logQueryError("LeagueSettings::copiesOldFile", q);
        return std::nullopt;
    }
    const bool has_table = q.next();
    if (q.lastError().isValid()) {
        ds::logQueryError("LeagueSettings::copiesOldFile", q);
        return std::nullopt;
    }
    q.finish();
    if (!has_table) {
        return true;
    }
    return isSetUp().transform([](bool set_up) { return !set_up; });
}

// The file is attached as the store's own connection opens files: for
// reading and writing, which lets SQLite roll back a journal an earlier
// version left when it died (ruled on #536; a read-only connection cannot
// read such a file). Only SELECT is run on it. It is detached before the
// store's transaction begins, so that transaction takes no lock on it.
bool LeagueSettings::stageOldFile()
{
    // The system is asked, not SQLite, which creates what it does not find
    // (on Windows also the missing target of a link): a file that cannot be
    // opened for reading is refused before it is attached. The probe is
    // closed first, since closing a second descriptor of a file drops the
    // locks SQLite holds on it.
    if (QFile probe(m_old_file); !probe.open(QIODevice::ReadOnly)) {
        spdlog::error("LeagueSettings: cannot open {}: {}", m_old_file, probe.errorString());
        return false;
    }
    QSqlQuery q(m_db);
    q.prepare("ATTACH DATABASE ? AS old_league");
    q.addBindValue(m_old_file);
    if (!q.exec()) {
        spdlog::error("LeagueSettings: cannot open {}: {}", m_old_file, q.lastError().text());
        return false;
    }
    bool staged = run(q, "CREATE TEMP TABLE old_league_settings(key TEXT, value BLOB)")
                  && run(q, "CREATE TEMP TABLE old_currency_history(timestamp INTEGER, value TEXT)");
    // A file without a table holds none of what the table keeps: every
    // earlier version would make the table, empty, and read nothing from it.
    QStringList tables;
    staged = staged && run(q, "SELECT name FROM old_league.sqlite_master WHERE type = 'table'");
    while (staged && q.next()) {
        tables << q.value(0).toString();
    }
    if (q.lastError().isValid()) {
        ds::logQueryError("LeagueSettings::stageOldFile", q);
        staged = false;
    }
    if (tables.contains("data")) {
        // The nine settings by name. The table can also hold what only the
        // legacy importer reads (`buyouts`, `tab_buyouts`), which stays.
        QStringList keys;
        for (std::size_t key = 0; key < kKeyCount; ++key) {
            keys << "'" + keyName(key) + "'";
        }
        staged = staged
                 && run(q,
                        "INSERT INTO temp.old_league_settings SELECT key, value "
                        "FROM old_league.data WHERE key IN ("
                            + keys.join(", ") + ")");
    }
    if (tables.contains("currency")) {
        staged = staged
                 && run(q,
                        "INSERT INTO temp.old_currency_history SELECT timestamp, value "
                        "FROM old_league.currency");
    }
    q.finish();
    staged = run(q, "DETACH DATABASE old_league") && staged;
    if (!staged) {
        spdlog::error("LeagueSettings: cannot read {}", m_old_file);
    }
    return staged;
}

bool LeagueSettings::setUp()
{
    const std::optional<bool> set_up = isSetUp();
    if (!set_up) {
        return false;
    }
    if (!*set_up) {
        QSqlQuery q(m_db);
        const auto insert = [&](const char *sql) {
            q.prepare(sql);
            q.addBindValue(m_realm);
            q.addBindValue(m_league);
            if (!q.exec()) {
                ds::logQueryError("LeagueSettings::setUp", q);
                return false;
            }
            return true;
        };
        // With an old file and nothing staged from it, the statements fail
        // on the missing tables: the league is not set up without its copy.
        const bool copied
            = m_old_file.isEmpty()
              || (insert("INSERT INTO league_settings (realm, league, key, value) "
                         "SELECT ?, ?, key, value FROM temp.old_league_settings")
                  && insert("INSERT INTO currency_history (realm, league, timestamp, value) "
                            "SELECT ?, ?, timestamp, value FROM temp.old_currency_history"));
        if (!copied || !insert("INSERT INTO leagues (realm, league) VALUES (?, ?)")) {
            return false;
        }
        if (!m_old_file.isEmpty()) {
            spdlog::info("LeagueSettings: copied the settings of {} in {} from {}",
                         m_league,
                         m_realm,
                         m_old_file);
        }
    }
    return load();
}

void LeagueSettings::dropStaged()
{
    QSqlQuery q(m_db);
    run(q, "DROP TABLE IF EXISTS temp.old_league_settings");
    run(q, "DROP TABLE IF EXISTS temp.old_currency_history");
}

bool LeagueSettings::load()
{
    QSqlQuery q(m_db);
    q.prepare("SELECT key, value FROM league_settings WHERE realm = ? AND league = ?");
    q.addBindValue(m_realm);
    q.addBindValue(m_league);
    if (!q.exec()) {
        ds::logQueryError("LeagueSettings::load", q);
        return false;
    }
    Values values;
    while (q.next()) {
        const QString name = q.value(0).toString();
        for (std::size_t key = 0; key < kKeyCount; ++key) {
            if (keyName(key) == name) {
                // As earlier versions read a value, whatever class it has.
                values[key] = QString(q.value(1).toByteArray());
            }
        }
    }
    if (q.lastError().isValid()) {
        ds::logQueryError("LeagueSettings::load", q);
        return false;
    }
    m_values = std::move(values);
    return true;
}

bool LeagueSettings::write(std::initializer_list<std::pair<Key, QString>> values)
{
    const bool transaction = values.size() > 1;
    if (transaction && !m_db.transaction()) {
        spdlog::error("LeagueSettings: cannot begin a write: {}", m_db.lastError().text());
        return false;
    }
    {
        QSqlQuery query(m_db);
        query.prepare("INSERT OR REPLACE INTO league_settings (realm, league, key, value) "
                      "VALUES (?, ?, ?, ?)");
        for (const auto &[key, value] : values) {
            const QString name = keyName(static_cast<std::size_t>(key));
            query.bindValue(0, m_realm);
            query.bindValue(1, m_league);
            query.bindValue(2, name);
            query.bindValue(3, value);
            if (!query.exec()) {
                spdlog::error("LeagueSettings: cannot store {}: {}", name, query.lastError().text());
                if (transaction) {
                    query.finish();
                    m_db.rollback();
                }
                return false;
            }
        }
    }
    if (transaction && !m_db.commit()) {
        spdlog::error("LeagueSettings: cannot commit a write: {}", m_db.lastError().text());
        m_db.rollback();
        return false;
    }
    for (const auto &[key, value] : values) {
        m_values[static_cast<std::size_t>(key)] = value;
    }
    return true;
}

bool LeagueSettings::setShopThreads(const QString &threads)
{
    return write({{Key::ShopThreads, threads}, {Key::ShopHash, QString("")}});
}

bool LeagueSettings::setShopTemplate(const QString &shop_template)
{
    return write({{Key::ShopTemplate, shop_template}});
}

bool LeagueSettings::setShopHash(const QString &hash)
{
    return write({{Key::ShopHash, hash}});
}

bool LeagueSettings::setShopPost(const QString &hash, const QString &post)
{
    return write({{Key::ShopHash, hash}, {Key::ShopLastPost, post}});
}

bool LeagueSettings::setRefreshChecked(const QString &state)
{
    return write({{Key::RefreshChecked, state}});
}

bool LeagueSettings::setCurrencyItems(const QString &items)
{
    return write({{Key::CurrencyItems, items}});
}

bool LeagueSettings::setCurrencyItemsFromBase(const QString &items)
{
    return write({{Key::CurrencyItems, items}, {Key::CurrencyBase, QString("")}});
}

bool LeagueSettings::setCurrencyLastValue(const QString &value)
{
    return write({{Key::CurrencyLastValue, value}});
}

bool LeagueSettings::addCurrencyUpdate(const CurrencyUpdate &update)
{
    if (!m_db.transaction()) {
        spdlog::error("LeagueSettings: cannot begin a currency update: {}", m_db.lastError().text());
        return false;
    }
    {
        QSqlQuery query(m_db);
        // The key is a time in seconds, so two updates in the same second
        // would collide; the later one replaces the earlier (#285).
        query.prepare("INSERT OR REPLACE INTO currency_history (realm, league, timestamp, value) "
                      "VALUES (?, ?, ?, ?)");
        query.bindValue(0, m_realm);
        query.bindValue(1, m_league);
        query.bindValue(2, update.timestamp);
        query.bindValue(3, update.value);
        bool stored = query.exec();
        if (stored) {
            query.prepare("INSERT OR REPLACE INTO league_settings (realm, league, key, value) "
                          "VALUES (?, ?, ?, ?)");
            query.bindValue(0, m_realm);
            query.bindValue(1, m_league);
            query.bindValue(2, keyName(static_cast<std::size_t>(Key::CurrencyLastValue)));
            query.bindValue(3, update.value);
            stored = query.exec();
        }
        if (!stored) {
            spdlog::error("LeagueSettings: cannot store a currency update: {}",
                          query.lastError().text());
            query.finish();
            m_db.rollback();
            return false;
        }
    }
    if (!m_db.commit()) {
        spdlog::error("LeagueSettings: cannot commit a currency update: {}",
                      m_db.lastError().text());
        m_db.rollback();
        return false;
    }
    m_values[static_cast<std::size_t>(Key::CurrencyLastValue)] = update.value;
    return true;
}

std::expected<std::vector<CurrencyUpdate>, QString> LeagueSettings::currencyHistory()
{
    QSqlQuery query(m_db);
    query.prepare("SELECT timestamp, value FROM currency_history "
                  "WHERE realm = ? AND league = ? ORDER BY timestamp ASC");
    query.addBindValue(m_realm);
    query.addBindValue(m_league);
    if (!query.exec()) {
        const QString error = query.lastError().text();
        spdlog::error("LeagueSettings: cannot read the currency history: {}", error);
        return std::unexpected(error);
    }
    std::vector<CurrencyUpdate> history;
    while (query.next()) {
        history.push_back(CurrencyUpdate{.timestamp = query.value(0).toLongLong(),
                                         .value = query.value(1).toString()});
    }
    if (query.lastError().isValid()) {
        const QString error = query.lastError().text();
        spdlog::error("LeagueSettings: cannot read the currency history: {}", error);
        return std::unexpected(error);
    }
    return history;
}
