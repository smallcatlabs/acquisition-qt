// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2025 Tom Holz

#include "datastore/userstore.h"

#include <QFileInfo>
#include <QSqlDriver>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>

#include "datastore/buyoutrepo.h"
#include "datastore/characterrepo.h"
#include "datastore/datastore_utils.h"
#include "datastore/leaguesettings.h"
#include "datastore/searchrepo.h"
#include "datastore/stashrepo.h"
#include "sessionidentity.h"
#include "util/spdlog_qt.h" // IWYU pragma: keep

// Shape of the tables. Bump when the DDL changes and add a ladder step in
// migrate(); everyShippedStoreOpensToTheFreshShape (tst_userstoremigration)
// fails when a DDL change has no step. This is separate from
// json::PAYLOAD_VERSION, which versions the json stored inside them: a
// payload change needs no schema bump, and this one is compared with '<'
// (migrations replay forward) where the payload version is compared with
// '!=' (a downgrade must not misparse newer blobs).
static constexpr int SCHEMA_VERSION = 6;

constexpr unsigned int QSQLITE_BUSY_TIMEOUT{5000};

// Settings of the connection alone: none of them is written to the file.
constexpr std::array CONNECTION_PRAGMAS{
    "PRAGMA busy_timeout=5000",
    "PRAGMA temp_store=MEMORY",
    "PRAGMA synchronous=NORMAL",
    "PRAGMA foreign_keys=OFF",
};

// Written into the file's header, so set only once the file is this build's:
// after the version is judged, and before the write check, which then finds
// a WAL that cannot be written (#295).
constexpr const char *JOURNAL_MODE_PRAGMA = "PRAGMA journal_mode=WAL";

namespace {

    void applyConnectionPragmas(QSqlDatabase &db)
    {
        QSqlQuery q(db);
        for (const auto &pragma : CONNECTION_PRAGMAS) {
            if (!q.exec(pragma)) {
                spdlog::warn("UserStore: pragma failed: {} ({})", pragma, q.lastError().text());
            }
        }
    }

} // namespace

QString UserStoreError::message() const
{
    switch (kind) {
    case Kind::NewerVersion:
        return QString("The data for this account was written by a newer version of "
                       "Acquisition, which this version cannot use. Please run that version "
                       "or a later one. The file is:\n%1")
            .arg(QDir::toNativeSeparators(path));
    case Kind::Unreadable:
        return QString("The data for this account could not be opened or read; the log says "
                       "why. The file is:\n%1")
            .arg(QDir::toNativeSeparators(path));
    case Kind::MigrationFailed:
        return QString("The data for this account could not be updated for this version of "
                       "Acquisition; the log says why. The file is:\n%1")
            .arg(QDir::toNativeSeparators(path));
    case Kind::NotWritable:
        return QString("The data for this account cannot be changed: Acquisition needs "
                       "permission to write the file and the folder it is in. The file is:\n%1")
            .arg(QDir::toNativeSeparators(path));
    case Kind::OldSettingsUnreadable:
        return QString("The settings of this account for this league (the forum shop, the "
                       "Refresh Checked tabs and the currency) could not be opened or read; the "
                       "log says why. The file is:\n%1")
            .arg(QDir::toNativeSeparators(path));
    }
    return {};
}

std::expected<std::unique_ptr<UserStore>, UserStoreError> UserStore::open(
    const QDir &dir, const SessionIdentity &scope)
{
    const QString &username = scope.account();
    const QString filename = dir.absoluteFilePath("userstore-" + username + ".db");
    std::unique_ptr<UserStore> store(new UserStore(dir, scope));
    if (!QDir().mkpath(dir.absolutePath())) {
        spdlog::error("UserStore: unable to create directory: {}", dir.absolutePath());
        return std::unexpected(UserStoreError{UserStoreError::Kind::Unreadable, filename});
    }
    if (const auto failed = store->openDatabase(filename)) {
        spdlog::error("UserStore: the store for '{}' cannot be used", username);
        const bool old_settings = (*failed == UserStoreError::Kind::OldSettingsUnreadable);
        return std::unexpected(
            UserStoreError{*failed, old_settings ? store->m_league->oldFile() : filename});
    }
    return store;
}

UserStore::UserStore(const QDir &dir, const SessionIdentity &scope)
{
    const QString uuid = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const QString connection = "UserStore:" + scope.account() + ":" + uuid;
    m_db = QSqlDatabase::addDatabase("QSQLITE", connection);

    m_characters = std::make_unique<CharacterRepo>(m_db);
    m_stashes = std::make_unique<StashRepo>(m_db);
    m_buyouts = std::make_unique<BuyoutRepo>(m_db);
    m_searches = std::make_unique<SearchRepo>(m_db);
    m_league.reset(new LeagueSettings(m_db, dir, scope));
}

// The order is what keeps a refused store free of anything of this build's
// (#295): a newer store is refused before anything is done to it; an older
// or current one gets at most the WAL journal mode, which any version of
// Acquisition sets on it, before the last check that can refuse it; the
// commit of the migration and of the league's settings comes after every
// check. A store that cannot be written is found here, not by the first
// price that fails to save. SQLite's own housekeeping on a file opened for
// writing (replaying a hot journal, checkpointing a WAL file on close) is
// let happen: it changes bytes, never what the file holds.
std::optional<UserStoreError::Kind> UserStore::openDatabase(const QString &filename)
{
    using Kind = UserStoreError::Kind;
    if (!m_db.isValid()) {
        spdlog::error("UserStore: database is not valid: {}", m_db.lastError().text());
        return Kind::Unreadable;
    }

    // 1. Open, by the file's own path, for reading and writing. A file that
    //    does not exist is created; nothing is written to it yet.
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
        return ds::isWriteRestriction(m_db.lastError(), filename) ? Kind::NotWritable
                                                                  : Kind::Unreadable;
    }

    // 2. Settings of this connection alone.
    applyConnectionPragmas(m_db);

    // 3. Judge the version.
    QSqlError version_error;
    const std::optional<int> version = userVersion(&version_error);
    if (!version) {
        // Not readable is not "fresh": treating it as version 0 would rebuild
        // the cache tables of a database we cannot see into. A WAL file whose
        // folder cannot be written cannot be read either.
        return ds::isWriteRestriction(version_error, filename) ? Kind::NotWritable
                                                               : Kind::Unreadable;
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

    // 4. WAL, the journal mode every version of Acquisition has set on its
    //    store, written into the file. Set before the write check, which is
    //    what finds a WAL that cannot be written: SQLite reports WAL as set
    //    even when its -shm cannot be made or opened, and then refuses every
    //    write. Not set, it is a warning: in its rollback journal mode the
    //    store is as correct, only slower.
    {
        QSqlQuery q(m_db);
        if (!q.exec(JOURNAL_MODE_PRAGMA) || !q.next()) {
            spdlog::warn("UserStore: could not set the journal mode: {}", q.lastError().text());
        } else if (q.value(0).toString().compare("wal", Qt::CaseInsensitive) != 0) {
            spdlog::warn("UserStore: the journal mode stayed {}", q.value(0).toString());
        }
    }

    // 5. The store can be written, in the journal mode it is now in. SQLite
    //    opens a file it cannot write read-only without saying so, and even
    //    gives such a file a write lock; only a write is refused. So a write
    //    is made, of the version the store already has, and rolled back.
    //    Nothing of this build's has been committed yet.
    {
        QSqlQuery q(m_db);
        const bool written = q.exec("BEGIN IMMEDIATE") && ds::writeBackUserVersion(q);
        const QSqlError error = q.lastError();
        QSqlQuery end(m_db);
        if (!end.exec("ROLLBACK") && written) {
            spdlog::error("UserStore: could not end the write check: {}", end.lastError().text());
            return Kind::Unreadable;
        }
        if (!written) {
            spdlog::error("UserStore: the store cannot be written: {}", error.text());
            return ds::isWriteRestriction(error, filename) ? Kind::NotWritable : Kind::Unreadable;
        }
    }

    // 6. What the session's league copies from the file of an earlier
    //    version is read, before the transaction: SQLite attaches no file
    //    inside one. A file that cannot be read refuses the open here, with
    //    nothing changed in it or in the store.
    const std::optional<bool> copies = m_league->copiesOldFile();
    if (!copies) {
        return Kind::Unreadable;
    }
    if (*copies && !m_league->stageOldFile()) {
        return Kind::OldSettingsUnreadable;
    }

    // 7. Migrate an older store and set up the league, in one transaction
    //    that rolls back whole. Its commit is the last point at which the
    //    open refuses.
    const auto failed = migrateAndSetUpLeague();
    m_league->dropStaged();
    return failed;
}

UserStore::~UserStore()
{
    m_league = nullptr;
    m_searches = nullptr;
    m_buyouts = nullptr;
    m_characters = nullptr;
    m_stashes = nullptr;
    ds::removeConnection(m_db);
}

std::expected<std::unique_ptr<UserStoreReader>, UserStoreError> UserStoreReader::open(
    const QDir &dir, const QString &username)
{
    const QString filename = dir.absoluteFilePath("userstore-" + username + ".db");
    const UserStoreError unreadable{UserStoreError::Kind::Unreadable, filename};
    std::unique_ptr<UserStoreReader> reader(new UserStoreReader(username));
    QSqlDatabase &db = reader->m_db;
    // Read-only by SQLite's own flag: the connection cannot write, and it
    // takes no write lock, so it reads past a writer in WAL mode.
    db.setDatabaseName(filename);
    db.setConnectOptions(
        QString("QSQLITE_OPEN_READONLY;QSQLITE_BUSY_TIMEOUT=%1").arg(QSQLITE_BUSY_TIMEOUT));
    if (!QFileInfo::exists(filename) || !db.open()) {
        spdlog::error("UserStoreReader: error opening '{}': {}", filename, db.lastError().text());
        return std::unexpected(unreadable);
    }
    applyConnectionPragmas(db);
    // The session's open migrated the store; any other version means the
    // file is not the store the session opened.
    QSqlQuery q(db);
    if (!q.exec("PRAGMA user_version") || !q.next()) {
        spdlog::error("UserStoreReader: error reading user_version: {}", q.lastError().text());
        return std::unexpected(unreadable);
    }
    if (const int version = q.value(0).toInt(); version != SCHEMA_VERSION) {
        spdlog::error("UserStoreReader: user_version is {}, not this build's {}",
                      version,
                      SCHEMA_VERSION);
        return std::unexpected(unreadable);
    }
    return reader;
}

UserStoreReader::UserStoreReader(const QString &username)
{
    const QString uuid = QUuid::createUuid().toString(QUuid::WithoutBraces);
    m_db = QSqlDatabase::addDatabase("QSQLITE", "UserStoreReader:" + username + ":" + uuid);
    m_stashes = std::make_unique<StashRepo>(m_db);
    m_characters = std::make_unique<CharacterRepo>(m_db);
}

UserStoreReader::~UserStoreReader()
{
    m_characters = nullptr;
    m_stashes = nullptr;
    ds::removeConnection(m_db);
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

    // Whether `table` has a column of that name. False too where the table
    // cannot be asked, which the statement that follows then says.
    bool hasColumn(QSqlDatabase &db, const QString &table, const QString &column)
    {
        QSqlQuery q(db);
        if (!q.exec("PRAGMA table_info(" + table + ")")) {
            spdlog::error("UserStore: error reading table_info for {}: {}",
                          table,
                          q.lastError().text());
            return false;
        }
        while (q.next()) {
            if (q.value("name").toString() == column) {
                return true;
            }
        }
        return false;
    }

} // namespace

std::optional<int> UserStore::userVersion(QSqlError *error)
{
    QSqlQuery q(m_db);
    if (!q.exec("PRAGMA user_version") || !q.next()) {
        spdlog::error("UserStore: error getting user_version: {}", q.lastError().text());
        if (error) {
            *error = q.lastError();
        }
        return std::nullopt;
    }
    return q.value(0).toInt();
}

std::optional<UserStoreError::Kind> UserStore::migrateAndSetUpLeague()
{
    using Kind = UserStoreError::Kind;
    QSqlQuery q(m_db);

    // Acquire a write lock so only one migrator proceeds.
    if (!q.exec("BEGIN IMMEDIATE")) {
        spdlog::error("UserStore: migration could not acquire a write lock: {}",
                      q.lastError().text());
        return ds::isWriteRestriction(q.lastError(), m_db.databaseName()) ? Kind::NotWritable
                                                                          : Kind::MigrationFailed;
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
    if (version < SCHEMA_VERSION) {
        spdlog::info("UserStore: migrating from user_version {} to {}", version, SCHEMA_VERSION);
        if (!migrate(version)) {
            m_db.rollback();
            return Kind::MigrationFailed;
        }
    }

    // The league's settings, copied if the store has not set the league up,
    // and read: a store is given only with them loaded.
    if (!m_league->setUp()) {
        m_db.rollback();
        return Kind::MigrationFailed;
    }

    if (!m_db.commit()) {
        spdlog::error("UserStore: error committing the open: {}", m_db.lastError().text());
        return Kind::MigrationFailed;
    }
    return std::nullopt;
}

bool UserStore::migrate(int version)
{
    QSqlQuery q(m_db);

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
            return false;
        }

        if (!m_stashes->resetRepo()) {
            return false;
        }

        if (!m_buyouts->ensureSchema()) {
            return false;
        }

        if (!LeagueSettings::ensureSchema(m_db)) {
            return false;
        }

        if (!m_searches->ensureSchema()) {
            return false;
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
                    return false;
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
                    return false;
                }
            }
            if (!primaryKeyIsId(m_db, "characters")) {
                spdlog::info("UserStore: rebuilding characters (pre-alpha.7 primary key)");
                if (!m_characters->resetRepo()) {
                    return false;
                }
            }
            if (!m_buyouts->ensureSchema()) {
                return false;
            }
        }

        // 3 -> 4 (#536): the tables the per-league settings move to, and
        // the one deletion any step makes (ruled on #292). An older build
        // stored the prices it read from a note or a tab's name, sourced
        // 'game'. Nothing has read such a row since #293 or can write one,
        // so they go. Only those: a row marked inherited stays, and so does
        // every price the user set.
        if (version < 4) {
            if (!LeagueSettings::ensureSchema(m_db)) {
                return false;
            }
            constexpr std::array statements{
                "DELETE FROM item_buyouts WHERE source = 'game'",
                "DELETE FROM location_buyouts WHERE source = 'game'",
            };
            for (const auto &sql : statements) {
                if (!q.exec(sql)) {
                    ds::logQueryError("UserStore::migrate", q);
                    return false;
                }
            }
        }

        // 4 -> 5: the table the search tabs are kept in.
        if (version < 5) {
            if (!m_searches->ensureSchema()) {
                return false;
            }
        }

        // 5 -> 6 (#985): what the character list says of a character
        // besides its name, in columns of its row, in the order the CREATE
        // has them. No row is touched: the columns are NULL until the list
        // is stored again (CharacterRepo::getCharacterList). A table that
        // the step to 3 rebuilt, above, was made with them, all six, and
        // adding one a second time fails.
        if ((version < 6) && !hasColumn(m_db, "characters", "class")) {
            constexpr std::array statements{
                "ALTER TABLE characters ADD COLUMN class TEXT",
                "ALTER TABLE characters ADD COLUMN level INTEGER",
                "ALTER TABLE characters ADD COLUMN current INTEGER CHECK (current IN (0,1))",
                "ALTER TABLE characters ADD COLUMN ruthless INTEGER CHECK (ruthless IN (0,1))",
                "ALTER TABLE characters ADD COLUMN expired INTEGER CHECK (expired IN (0,1))",
                "ALTER TABLE characters ADD COLUMN deleted INTEGER CHECK (deleted IN (0,1))",
            };
            for (const auto &sql : statements) {
                if (!q.exec(sql)) {
                    ds::logQueryError("UserStore::migrate", q);
                    return false;
                }
            }
        }
    }

    // Update the user_version.
    if (!q.exec(QString("PRAGMA user_version=%1").arg(SCHEMA_VERSION))) {
        spdlog::error("UserStore: error setting user_version: {}", q.lastError().text());
        return false;
    }
    return true;
}
