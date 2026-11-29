// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "datastore/leaguesettings.h"

#include <QFile>
#include <QFileInfo>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>

#include <optional>

#include "datastore/sqlitedatastore.h"
#include "util/spdlog_qt.h" // IWYU pragma: keep

namespace {

    // The tables of the per-league file, as every earlier version creates
    // them; the statement is built as they build it, so a new file's schema
    // is theirs to the byte.
    constexpr std::array<std::pair<const char *, const char *>, 2> kTables{{
        {"data", "key TEXT PRIMARY KEY, value BLOB"},
        {"currency", "timestamp INTEGER PRIMARY KEY, value TEXT"},
    }};

    // Closes a connection and removes it by name, once nothing uses it.
    void removeConnection(QSqlDatabase &db)
    {
        if (db.isValid()) {
            db.close();
        }
        const QString connection = db.connectionName();
        db = QSqlDatabase();
        if (QSqlDatabase::contains(connection)) {
            QSqlDatabase::removeDatabase(connection);
        }
    }

    // Opens `db` on `filename`, which is created when it does not exist, as
    // SqliteDataStore opens it.
    bool openConnection(QSqlDatabase &db, const QString &filename)
    {
        db.setDatabaseName(filename);
        if (!db.open()) {
            spdlog::error("LeagueSettings: cannot open {}: {}", filename, db.lastError().text());
            return false;
        }
        // As SqliteDataStore does: deleted and replaced content is
        // overwritten, not left in free space.
        QSqlQuery pragma(db);
        if (!pragma.exec("PRAGMA secure_delete=ON")) {
            spdlog::error("LeagueSettings: failed to enable secure_delete on {}: {}",
                          filename,
                          pragma.lastError().text());
        }
        return true;
    }

} // namespace

QString LeagueSettingsError::message() const
{
    switch (kind) {
    case Kind::Unreadable:
        return QString("The settings of this account for this league (the forum shop, the "
                       "Refresh Checked tabs and the currency) could not be opened or read; the "
                       "log says why. The file is:\n%1")
            .arg(QDir::toNativeSeparators(path));
    case Kind::NotWritable:
        return QString("The settings of this account for this league could not be created: "
                       "Acquisition needs permission to write the file and the folder it is in. "
                       "The log says why. The file is:\n%1")
            .arg(QDir::toNativeSeparators(path));
    }
    return {};
}

namespace {

    // The key each setting is stored under, as earlier versions stored it.
    QString keyName(std::size_t key)
    {
        static const std::array<QString, 8> names{
            "shop",                  // ShopThreads
            "shop_template",         // ShopTemplate
            "shop_hash",             // ShopHash
            "refresh_checked_state", // RefreshChecked
            "currency_items_divine", // CurrencyItems
            "currency_items",        // ExaltedCurrencyItems
            "currency_base",         // CurrencyBase
            "currency_last_value",   // CurrencyLastValue
        };
        return names.at(key);
    }

} // namespace

LeagueSettings::LeagueSettings(const QString &filename)
    : m_filename(filename)
{
    static_assert(kKeyCount == 8, "every key has a name in keyName()");
    const QString uuid = QUuid::createUuid().toString(QUuid::WithoutBraces);
    m_db = std::make_unique<QSqlDatabase>(
        QSqlDatabase::addDatabase("QSQLITE", "LeagueSettings:" + uuid));
}

LeagueSettings::~LeagueSettings()
{
    removeConnection(*m_db);
}

// Nothing in either file changes before every setting is read: a file that
// cannot be read is refused as it is. Then the file of earlier versions is
// brought into use as they do it: an old one from before account
// discriminators is renamed, a missing one is created, and missing tables
// are made.
std::expected<std::unique_ptr<LeagueSettings>, LeagueSettingsError> LeagueSettings::open(
    const QDir &data_dir, const SessionIdentity &scope)
{
    using Kind = LeagueSettingsError::Kind;
    const QString filename = data_dir.absoluteFilePath(
        SqliteDataStore::MakeFilename(scope.account(), scope.league()));
    std::unique_ptr<LeagueSettings> settings(new LeagueSettings(filename));
    if (!settings->m_db->isValid()) {
        spdlog::error("LeagueSettings: no database connection: {}",
                      settings->m_db->lastError().text());
        return std::unexpected(LeagueSettingsError{Kind::Unreadable, filename});
    }

    std::optional<Values> values;
    // The name from before account discriminators: the file's own without
    // the discriminator.
    const QString old_filename = filename.chopped(5);
    if (!QFileInfo::exists(filename) && QFileInfo::exists(old_filename)) {
        if (!openConnection(*settings->m_db, old_filename)) {
            return std::unexpected(LeagueSettingsError{Kind::Unreadable, old_filename});
        }
        auto read = settings->readAll();
        settings->m_db->close();
        if (!read) {
            return std::unexpected(LeagueSettingsError{Kind::Unreadable, old_filename});
        }
        values = std::move(*read);
        spdlog::warn("Renaming old data file with new account discriminator: {}", filename);
        if (!QFile::rename(old_filename, filename)) {
            spdlog::error("LeagueSettings: unable to rename {} to {}", old_filename, filename);
            return std::unexpected(LeagueSettingsError{Kind::NotWritable, old_filename});
        }
    }

    if (!QDir().mkpath(data_dir.absolutePath())) {
        spdlog::error("LeagueSettings: unable to create directory: {}", data_dir.absolutePath());
        return std::unexpected(LeagueSettingsError{Kind::NotWritable, filename});
    }
    const bool existed = QFileInfo::exists(filename);
    if (!openConnection(*settings->m_db, filename)) {
        return std::unexpected(
            LeagueSettingsError{existed ? Kind::Unreadable : Kind::NotWritable, filename});
    }
    if (!values) {
        auto read = settings->readAll();
        if (!read) {
            return std::unexpected(LeagueSettingsError{Kind::Unreadable, filename});
        }
        values = std::move(*read);
    }
    // Every earlier version makes the tables it lacks; an existing file has
    // them, and the statement changes nothing in it.
    for (const auto &[table, fields] : kTables) {
        QSqlQuery query(*settings->m_db);
        if (!query.exec(QString("CREATE TABLE IF NOT EXISTS %1(%2)").arg(table, fields))) {
            spdlog::error("LeagueSettings: failed to create {} in {}: {}",
                          table,
                          filename,
                          query.lastError().text());
            return std::unexpected(LeagueSettingsError{Kind::NotWritable, filename});
        }
    }
    settings->m_values = std::move(*values);
    return settings;
}

std::expected<LeagueSettings::Values, QString> LeagueSettings::readAll()
{
    // A file without the key-value table holds no setting: every earlier
    // version would make the table, empty, and read nothing from it.
    QSqlQuery query(*m_db);
    if (!query.exec("SELECT count(*) FROM sqlite_master WHERE type = 'table' AND name = 'data'")
        || !query.next()) {
        const QString error = query.lastError().text();
        spdlog::error("LeagueSettings: cannot read the tables of {}: {}", m_filename, error);
        return std::unexpected(error);
    }
    Values values;
    if (query.value(0).toInt() == 0) {
        return values;
    }
    query.prepare("SELECT value FROM data WHERE key = ?");
    for (std::size_t key = 0; key < kKeyCount; ++key) {
        query.bindValue(0, keyName(key));
        if (!query.exec()) {
            const QString error = query.lastError().text();
            spdlog::error("LeagueSettings: cannot read {}: {}", keyName(key), error);
            return std::unexpected(error);
        }
        if (query.next()) {
            values[key] = QString(query.value(0).toByteArray());
        } else if (!query.isActive() || query.lastError().isValid()) {
            const QString error = query.lastError().text();
            spdlog::error("LeagueSettings: cannot read the result for {}: {}", keyName(key), error);
            return std::unexpected(error);
        }
        query.finish();
    }
    return values;
}

bool LeagueSettings::write(std::initializer_list<std::pair<Key, QString>> values)
{
    const bool transaction = values.size() > 1;
    if (transaction && !m_db->transaction()) {
        spdlog::error("LeagueSettings: cannot begin a write: {}", m_db->lastError().text());
        return false;
    }
    {
        QSqlQuery query(*m_db);
        query.prepare("INSERT OR REPLACE INTO data (key, value) VALUES (?, ?)");
        for (const auto &[key, value] : values) {
            const QString name = keyName(static_cast<std::size_t>(key));
            query.bindValue(0, name);
            query.bindValue(1, value);
            if (!query.exec()) {
                spdlog::error("LeagueSettings: cannot store {}: {}", name, query.lastError().text());
                if (transaction) {
                    query.finish();
                    m_db->rollback();
                }
                return false;
            }
        }
    }
    if (transaction && !m_db->commit()) {
        spdlog::error("LeagueSettings: cannot commit a write: {}", m_db->lastError().text());
        m_db->rollback();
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
    if (!m_db->transaction()) {
        spdlog::error("LeagueSettings: cannot begin a currency update: {}",
                      m_db->lastError().text());
        return false;
    }
    {
        QSqlQuery query(*m_db);
        // The key is a time in seconds, so two updates in the same second
        // would collide; the later one replaces the earlier (#285).
        query.prepare("INSERT OR REPLACE INTO currency (timestamp, value) VALUES (?, ?)");
        query.bindValue(0, update.timestamp);
        query.bindValue(1, update.value);
        bool stored = query.exec();
        if (stored) {
            query.prepare("INSERT OR REPLACE INTO data (key, value) VALUES (?, ?)");
            query.bindValue(0, keyName(static_cast<std::size_t>(Key::CurrencyLastValue)));
            query.bindValue(1, update.value);
            stored = query.exec();
        }
        if (!stored) {
            spdlog::error("LeagueSettings: cannot store a currency update: {}",
                          query.lastError().text());
            query.finish();
            m_db->rollback();
            return false;
        }
    }
    if (!m_db->commit()) {
        spdlog::error("LeagueSettings: cannot commit a currency update: {}",
                      m_db->lastError().text());
        m_db->rollback();
        return false;
    }
    m_values[static_cast<std::size_t>(Key::CurrencyLastValue)] = update.value;
    return true;
}

std::expected<std::vector<CurrencyUpdate>, QString> LeagueSettings::currencyHistory()
{
    QSqlQuery query(*m_db);
    if (!query.exec("SELECT timestamp, value FROM currency ORDER BY timestamp ASC")) {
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
