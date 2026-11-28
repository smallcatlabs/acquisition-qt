// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2025 Tom Holz

#include "datastore/userstore.h"

#include <QFileInfo>
#include <QSqlDriver>
#include <QSqlError>
#include <QSqlQuery>
#include <QUrl>
#include <QUuid>

#include "datastore/buyoutrepo.h"
#include "datastore/characterrepo.h"
#include "datastore/datastore_utils.h"
#include "datastore/stashrepo.h"
#include "util/spdlog_qt.h" // IWYU pragma: keep

// Shape of the tables. Bump when the DDL changes and add a ladder step in
// migrate(). This is separate from json::PAYLOAD_VERSION, which versions the
// json stored inside them: a payload change needs no schema bump, and this
// one is compared with '<' (migrations replay forward) where the payload
// version is compared with '!=' (a downgrade must not misparse newer blobs).
static constexpr int SCHEMA_VERSION = 3;

constexpr unsigned int QSQLITE_BUSY_TIMEOUT{5000};

// Settings of the connection alone: none of them is written to the file.
constexpr std::array CONNECTION_PRAGMAS{
    "PRAGMA busy_timeout=5000",
    "PRAGMA temp_store=MEMORY",
    "PRAGMA synchronous=NORMAL",
    "PRAGMA foreign_keys=OFF",
};

// Written into the file's header, so set only once the file is known to be
// this build's to write (#295).
constexpr const char *JOURNAL_MODE_PRAGMA = "PRAGMA journal_mode=WAL";

namespace {

    // Judges an existing file before anything opens it for writing (#295):
    // a connection that can write would change a refused file on its own,
    // by replaying a hot rollback journal, or by checkpointing a newer
    // build's WAL file into it when it closes. This one is read-only, and
    // reads the version alone. Nullopt when the file may be opened.
    std::optional<UserStoreError::Kind> judgeExistingFile(const QString &filename)
    {
        using Kind = UserStoreError::Kind;
        const QString connection = "UserStore:judge:"
                                   + QUuid::createUuid().toString(QUuid::WithoutBraces);
        std::optional<Kind> refused;
        {
            QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", connection);
            // With no journal beside it the file alone holds the database,
            // and it is read as an immutable file: then even a file in WAL
            // mode gets no -wal or -shm file of ours. With one, the journal
            // may hold the newest version, so it is read as SQLite reads it;
            // a WAL file then gets its -shm, and both stay (a read-only
            // connection removes nothing).
            const bool journal_beside = QFileInfo::exists(filename + "-wal")
                                        || QFileInfo::exists(filename + "-journal");
            if (journal_beside) {
                db.setDatabaseName(filename);
                db.setConnectOptions(QString("QSQLITE_OPEN_READONLY;QSQLITE_BUSY_TIMEOUT=%1")
                                         .arg(QSQLITE_BUSY_TIMEOUT));
            } else {
                db.setDatabaseName(QUrl::fromLocalFile(filename).toString(QUrl::FullyEncoded)
                                   + "?mode=ro&immutable=1");
                db.setConnectOptions("QSQLITE_OPEN_READONLY;QSQLITE_OPEN_URI");
            }
            if (!db.open()) {
                spdlog::error("UserStore: error opening '{}' to read its version: {}",
                              filename,
                              db.lastError().text());
                refused = Kind::Unreadable;
            } else {
                QSqlQuery q(db);
                if (!q.exec("PRAGMA user_version") || !q.next()) {
                    spdlog::error("UserStore: error reading the version of '{}': {}",
                                  filename,
                                  q.lastError().text());
                    refused = Kind::Unreadable;
                } else if (const int version = q.value(0).toInt(); version > SCHEMA_VERSION) {
                    // A newer build wrote this database (#257). Its shape is
                    // not ours to migrate, and nothing here may touch it.
                    spdlog::error("UserStore: user_version {} is newer than this build's schema "
                                  "version {}",
                                  version,
                                  SCHEMA_VERSION);
                    refused = Kind::NewerVersion;
                }
            }
            db.close();
        }
        QSqlDatabase::removeDatabase(connection);
        return refused;
    }

} // namespace

QString UserStoreError::message() const
{
    switch (kind) {
    case Kind::NewerVersion:
        return QString("The data for this account was written by a newer version of "
                       "Acquisition, which this version cannot use. Please run that version "
                       "or a later one. The file is %1")
            .arg(QDir::toNativeSeparators(path));
    case Kind::Unreadable:
        return QString("The data for this account could not be opened or read; the log says "
                       "why. The file is %1")
            .arg(QDir::toNativeSeparators(path));
    case Kind::MigrationFailed:
        return QString("The data for this account could not be updated for this version of "
                       "Acquisition; the log says why. The file is %1")
            .arg(QDir::toNativeSeparators(path));
    }
    return {};
}

std::expected<std::unique_ptr<UserStore>, UserStoreError> UserStore::open(const QDir &dir,
                                                                          const QString &username)
{
    const QString filename = dir.absoluteFilePath("userstore-" + username + ".db");
    // A file that exists is judged before it is opened for writing. One that
    // does not is this build's to create, with the directory it goes in.
    if (QFileInfo::exists(filename)) {
        if (const auto refused = judgeExistingFile(filename)) {
            spdlog::error("UserStore: the store for '{}' cannot be used", username);
            return std::unexpected(UserStoreError{*refused, filename});
        }
    }
    std::unique_ptr<UserStore> store(new UserStore(username));
    if (!QDir().mkpath(dir.absolutePath())) {
        spdlog::error("UserStore: unable to create directory: {}", dir.absolutePath());
        return std::unexpected(UserStoreError{UserStoreError::Kind::Unreadable, filename});
    }
    if (const auto failed = store->openDatabase(filename)) {
        spdlog::error("UserStore: the store for '{}' cannot be used", username);
        return std::unexpected(UserStoreError{*failed, filename});
    }
    return store;
}

UserStore::UserStore(const QString &username)
{
    const QString uuid = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const QString connection = "UserStore:" + username + ":" + uuid;
    m_db = QSqlDatabase::addDatabase("QSQLITE", connection);

    m_characters = std::make_unique<CharacterRepo>(m_db);
    m_stashes = std::make_unique<StashRepo>(m_db);
    m_buyouts = std::make_unique<BuyoutRepo>(m_db);
}

std::optional<UserStoreError::Kind> UserStore::openDatabase(const QString &filename)
{
    using Kind = UserStoreError::Kind;
    if (!m_db.isValid()) {
        spdlog::error("UserStore: database is not valid: {}", m_db.lastError().text());
        return Kind::Unreadable;
    }

    m_db.setDatabaseName(filename);
    m_db.setConnectOptions(QString("QSQLITE_BUSY_TIMEOUT=%1").arg(QSQLITE_BUSY_TIMEOUT));
    spdlog::debug("UserStore: created database connection '{}' to '{}'",
                  m_db.connectionName(),
                  m_db.databaseName());

    if (!m_db.open()) {
        spdlog::error("UserStore: error opening database connection '{}' to '{}': {}",
                      m_db.connectionName(),
                      m_db.databaseName(),
                      m_db.lastError().text());
        return Kind::Unreadable;
    }

    QSqlQuery q(m_db);
    for (const auto &pragma : CONNECTION_PRAGMAS) {
        if (!q.exec(pragma)) {
            spdlog::warn("UserStore: pragma failed: {} ({})", pragma, q.lastError().text());
        }
    }

    const std::optional<int> version = userVersion();
    if (!version) {
        // Not readable is not "fresh": treating it as version 0 would rebuild
        // the cache tables of a database we cannot see into.
        return Kind::Unreadable;
    }
    spdlog::debug("UserStore: user_version is {}, schema version is {}", *version, SCHEMA_VERSION);
    if (*version > SCHEMA_VERSION) {
        // A newer build wrote this database (#257). Its shape is not ours to
        // migrate, and nothing here may stamp an older version over it.
        spdlog::error("UserStore: user_version {} is newer than this build's schema version {}",
                      *version,
                      SCHEMA_VERSION);
        return Kind::NewerVersion;
    }
    // Only now is the file this build's to write: the journal mode goes into
    // its header.
    {
        QSqlQuery journal(m_db);
        if (!journal.exec(JOURNAL_MODE_PRAGMA)) {
            spdlog::warn("UserStore: pragma failed: {} ({})",
                         JOURNAL_MODE_PRAGMA,
                         journal.lastError().text());
        }
    }
    if (*version < SCHEMA_VERSION) {
        spdlog::info("UserStore: migrating from user_version {} to {}", *version, SCHEMA_VERSION);
        return migrate();
    }
    return std::nullopt;
}

UserStore::~UserStore()
{
    m_buyouts = nullptr;
    m_characters = nullptr;
    m_stashes = nullptr;

    // Close the database.
    if (m_db.isValid()) {
        m_db.close();
    }

    // Grab the connection name.
    const QString connection = m_db.connectionName();

    // Clear member variables.
    m_db = QSqlDatabase();

    // Remove the database connection.
    if (QSqlDatabase::contains(connection)) {
        QSqlDatabase::removeDatabase(connection);
    }
}

namespace {

    // True when the table exists and its primary key is exactly (id), which
    // is what the repos' ON CONFLICT(id) upserts require. Databases created
    // by v0.16.0-alpha.2 through alpha.6 have composite primary keys instead
    // — (realm, league, id) on stashes, (realm, id) on characters — which
    // SQLite rejects at prepare time with "ON CONFLICT clause does not match
    // any PRIMARY KEY or UNIQUE constraint".
    bool primaryKeyIsId(QSqlDatabase &db, const QString &table)
    {
        QSqlQuery q(db);
        if (!q.exec("PRAGMA table_info(" + table + ")")) {
            spdlog::error("UserStore: error reading table_info for {}: {}",
                          table,
                          q.lastError().text());
            return false;
        }
        QStringList pk_columns;
        while (q.next()) {
            if (q.value("pk").toInt() > 0) {
                pk_columns.append(q.value("name").toString());
            }
        }
        return (pk_columns.size() == 1) && (pk_columns.front() == "id");
    }

} // namespace

std::optional<int> UserStore::userVersion()
{
    QSqlQuery q(m_db);
    if (!q.exec("PRAGMA user_version") || !q.next()) {
        spdlog::error("UserStore: error getting user_version: {}", q.lastError().text());
        return std::nullopt;
    }
    return q.value(0).toInt();
}

std::optional<UserStoreError::Kind> UserStore::migrate()
{
    using Kind = UserStoreError::Kind;
    QSqlQuery q(m_db);

    // Acquire a write lock so only one migrator proceeds.
    if (!q.exec("BEGIN IMMEDIATE")) {
        spdlog::error("UserStore: migration could not acquire a write lock: {}",
                      q.lastError().text());
        return Kind::MigrationFailed;
    }

    // Another connection might have migrated while we waited.
    const std::optional<int> read_version = userVersion();
    if (!read_version) {
        m_db.rollback();
        return Kind::Unreadable;
    }
    const int version = *read_version;
    if (version > SCHEMA_VERSION) {
        spdlog::error("UserStore: a newer build migrated to {} while waiting for the lock", version);
        m_db.rollback();
        return Kind::NewerVersion;
    }
    if (version == SCHEMA_VERSION) {
        spdlog::debug("UserStore: migration occured while waiting for the lock");
        if (!m_db.commit()) {
            spdlog::error("UserStore: error ending the migration: {}", m_db.lastError().text());
            return Kind::MigrationFailed;
        }
        return std::nullopt;
    }

    // Two distinct cases, and they must not be mixed.
    //
    // Version 0 is a database with no schema of ours at all (a fresh file, or
    // one predating the repos). It is built directly at the current schema,
    // because the CREATE statements always carry every column — so it must
    // NOT then replay the ladder below, which would try to add columns the
    // CREATE just made (ALTER ADD COLUMN fails on a duplicate).
    //
    // Anything else is an existing database that must replay every step it
    // missed. Those steps test `version < N` rather than `version == N - 1`
    // so they compose: a database several versions behind runs all of them,
    // in order.
    if (version < 1) {
        if (!m_characters->resetRepo()) {
            m_db.rollback();
            return Kind::MigrationFailed;
        }

        if (!m_stashes->resetRepo()) {
            m_db.rollback();
            return Kind::MigrationFailed;
        }

        if (!m_buyouts->resetRepo()) {
            m_db.rollback();
            return Kind::MigrationFailed;
        }

    } else {
        // 1 -> 2: add the payload version column. Existing rows get NULL,
        // which never equals json::PAYLOAD_VERSION, so their cached json is
        // treated as unfetched and refetched on the next refresh. That is the
        // intended outcome here: 3.29 turned implicitMods/explicitMods into
        // objects, so every blob written before this version is unreadable
        // anyway. No bulk UPDATE is needed, and no future payload bump will
        // need a migration at all — bumping the constant is enough to strand
        // stale rows.
        if (version < 2) {
            constexpr std::array statements{
                "ALTER TABLE stashes ADD COLUMN json_version INTEGER",
                "ALTER TABLE characters ADD COLUMN json_version INTEGER",
            };
            for (const auto &sql : statements) {
                if (!q.exec(sql)) {
                    ds::logQueryError("UserStore::migrate", q);
                    m_db.rollback();
                    return Kind::MigrationFailed;
                }
            }
        }

        // 2 -> 3: repair databases created by v0.16.0-alpha.2 through
        // alpha.6. Those alphas built stashes and characters with composite
        // primary keys and stamped user_version 1 before alpha.7 switched to
        // id-only keys and ON CONFLICT(id) upserts without bumping the schema
        // version, so every later release rejected their upserts at prepare
        // time. They also predate BuyoutRepo, so its tables may be missing
        // entirely. The rebuild is conditional on the actual key shape:
        // stashes and characters are refetchable caches, but a healthy
        // database must not lose its rows to someone else's repair (the tab
        // and character lists drive the UI until the next refresh). Buyout
        // tables get CREATE IF NOT EXISTS only — they hold user-authored
        // data, so no path here may drop them.
        if (version < 3) {
            if (!primaryKeyIsId(m_db, "stashes")) {
                spdlog::info("UserStore: rebuilding stashes (pre-alpha.7 primary key)");
                if (!m_stashes->resetRepo()) {
                    m_db.rollback();
                    return Kind::MigrationFailed;
                }
            }
            if (!primaryKeyIsId(m_db, "characters")) {
                spdlog::info("UserStore: rebuilding characters (pre-alpha.7 primary key)");
                if (!m_characters->resetRepo()) {
                    m_db.rollback();
                    return Kind::MigrationFailed;
                }
            }
            if (!m_buyouts->ensureSchema()) {
                m_db.rollback();
                return Kind::MigrationFailed;
            }
        }
    }

    // Update the user_version.
    if (!q.exec(QString("PRAGMA user_version=%1").arg(SCHEMA_VERSION))) {
        spdlog::error("UserStore: error setting user_version: {}", q.lastError().text());
        m_db.rollback();
        return Kind::MigrationFailed;
    }

    // Commit the transaction.
    if (!m_db.commit()) {
        spdlog::error("UserStore: error committing migration: {}", m_db.lastError().text());
        return Kind::MigrationFailed;
    }

    spdlog::info("UserStore: migrated from version {} to {}", version, SCHEMA_VERSION);
    return std::nullopt;
}
