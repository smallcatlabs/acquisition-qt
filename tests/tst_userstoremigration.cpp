// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QSqlRecord>
#include <QTemporaryDir>
#include <QTest>
#include <QUuid>

#include <expected>
#include <optional>

#include "datastore/buyoutrepo.h"
#include "datastore/characterrepo.h"
#include "datastore/leaguesettings.h"
#include "datastore/stashrepo.h"
#include "datastore/userstore.h"
#include "poe/types/character.h"
#include "poe/types/stashtab.h"
#include "testfixtures.h"
#include "testsuite.h"
#include "util/json_writers.h"

// Pins for the schema migration ladder: the 1 -> 2 step that introduced
// stashes.json_version / characters.json_version (and the payload-version
// check the column exists to serve), and the 2 -> 3 step that repairs
// databases created by v0.16.0-alpha.2 through alpha.6, whose composite
// primary keys break the ON CONFLICT(id) upserts and which predate the
// buyout tables.
//
// The two versions are deliberately independent: SCHEMA_VERSION describes the
// table shape and replays forward ('<'), json::PAYLOAD_VERSION describes the
// json inside json_data and is compared for equality so a blob written by a
// newer Acquisition is refetched after a downgrade rather than misparsed.

namespace {

    constexpr const char *kRealm = "pc";
    constexpr const char *kLeague = "Standard";
    constexpr const char *kAccount = "TESTER#1234";

    // The session the store is opened for.
    const SessionIdentity kScope = makeTestIdentity(kAccount, kRealm, kLeague);

    // The schema version this build stamps, and the one a newer build would.
    constexpr int kSchemaVersion = 6;
    constexpr int kNewerVersion = kSchemaVersion + 1;

    QString dbPath(const QTemporaryDir &dir)
    {
        return QDir(dir.path()).absoluteFilePath(QString("userstore-%1.db").arg(kAccount));
    }

    // The file an earlier version kept the settings of kScope's league in:
    // the MD5 of "TESTER|Standard", and the account's discriminator.
    QString oldFilePath(const QTemporaryDir &dir)
    {
        return dir.filePath("541ef101f05fab74343d8433b03cf1e3-1234");
    }

    // The schema exactly as version 1 shipped it: no json_version column.
    void createVersion1Database(const QTemporaryDir &dir)
    {
        TestSqliteFile file(dbPath(dir));
        QVERIFY2(file.isOpen(), qPrintable(file.error()));

        QSqlQuery q(file.db());
        QVERIFY(q.exec("CREATE TABLE stashes ("
                       " id TEXT PRIMARY KEY, realm TEXT NOT NULL, league TEXT NOT NULL,"
                       " parent TEXT, folder TEXT, name TEXT NOT NULL, type TEXT NOT NULL,"
                       " stash_index INTEGER,"
                       " meta_public INTEGER NOT NULL CHECK (meta_public IN (0,1)),"
                       " meta_folder INTEGER NOT NULL CHECK (meta_folder IN (0,1)),"
                       " meta_colour TEXT, listed_at TEXT,"
                       " json_fetched_at TEXT, json_data TEXT)"));
        QVERIFY(q.exec("CREATE TABLE characters ("
                       " id TEXT PRIMARY KEY, name TEXT NOT NULL, realm TEXT NOT NULL,"
                       " league TEXT, listed_at TEXT NOT NULL,"
                       " json_fetched_at TEXT, json_data TEXT)"));

        // A tab and a character with cached json, as a pre-3.29 install
        // would have them: readable bytes, but written by payload v1.
        QVERIFY(q.exec("INSERT INTO stashes (id, realm, league, name, type, meta_public,"
                       " meta_folder, json_fetched_at, json_data)"
                       " VALUES ('tab-a', 'pc', 'Standard', 'Tab A', 'PremiumStash', 0, 0,"
                       " '2026-01-01', '{\"id\":\"tab-a\",\"name\":\"Tab A\","
                       "\"type\":\"PremiumStash\"}')"));
        QVERIFY(q.exec("INSERT INTO characters (id, name, realm, league, listed_at,"
                       " json_fetched_at, json_data)"
                       " VALUES ('char-a', 'Alice', 'pc', 'Standard', '2026-01-01',"
                       " '2026-01-01', '{\"id\":\"char-a\",\"name\":\"Alice\","
                       "\"realm\":\"pc\"}')"));

        QVERIFY(q.exec("PRAGMA user_version=1"));
    }

    // The schema exactly as v0.16.0-alpha.2 through alpha.6 shipped it:
    // composite primary keys that ON CONFLICT(id) cannot target, and no
    // buyout tables at all. Those alphas stamped user_version 1, so the 1 -> 2
    // step alone would leave the database broken while claiming it is current.
    void createCompositeKeyDatabase(const QTemporaryDir &dir)
    {
        TestSqliteFile file(dbPath(dir));
        QVERIFY2(file.isOpen(), qPrintable(file.error()));

        QSqlQuery q(file.db());
        QVERIFY(q.exec("CREATE TABLE stashes ("
                       " realm TEXT NOT NULL, league TEXT NOT NULL, id TEXT NOT NULL,"
                       " parent TEXT, folder TEXT, name TEXT NOT NULL, type TEXT NOT NULL,"
                       " stash_index INTEGER,"
                       " meta_public INTEGER NOT NULL DEFAULT 0 CHECK (meta_public IN (0,1)),"
                       " meta_folder INTEGER NOT NULL DEFAULT 0 CHECK (meta_folder IN (0,1)),"
                       " meta_colour TEXT, listed_at TEXT,"
                       " json_fetched_at TEXT, json_data TEXT,"
                       " PRIMARY KEY (realm, league, id))"));
        QVERIFY(q.exec("CREATE TABLE characters ("
                       " realm TEXT NOT NULL, id TEXT NOT NULL, name TEXT NOT NULL,"
                       " league TEXT, listed_at TEXT NOT NULL,"
                       " json_fetched_at TEXT, json_data TEXT,"
                       " PRIMARY KEY (realm, id))"));

        QVERIFY(q.exec("PRAGMA user_version=1"));
    }

    // What a test asks of a store's file, through one connection of its own
    // (TestSqliteFile): a test that asks several things in a row makes the
    // connection once, and closes it, by its scope, before the store is
    // opened again.
    bool hasTable(TestSqliteFile &file, const QString &table)
    {
        return file.value("SELECT 1 FROM sqlite_master WHERE type='table' AND name='" + table + "'")
            .has_value();
    }

    int readUserVersion(TestSqliteFile &file)
    {
        const auto version = file.value("PRAGMA user_version");
        return version ? version->toInt() : -1;
    }

    bool hasColumn(TestSqliteFile &file, const QString &table, const QString &column)
    {
        return file
            .value(
                QString("SELECT 1 FROM pragma_table_info('%1') WHERE name='%2'").arg(table, column))
            .has_value();
    }

    // Row count is what proves the migration ALTERed rather than dropped:
    // buyouts and tab metadata must survive a payload invalidation.
    int rowCount(TestSqliteFile &file, const QString &table)
    {
        const auto count = file.value("SELECT COUNT(*) FROM " + table);
        return count ? count->toInt() : -1;
    }

    // The same of a store's file, through a connection made for the call.
    bool hasTable(const QTemporaryDir &dir, const QString &table)
    {
        TestSqliteFile file(dbPath(dir));
        return hasTable(file, table);
    }

    int readUserVersion(const QTemporaryDir &dir)
    {
        TestSqliteFile file(dbPath(dir));
        return readUserVersion(file);
    }

    int rowCount(const QTemporaryDir &dir, const QString &table)
    {
        TestSqliteFile file(dbPath(dir));
        return rowCount(file, table);
    }

    poe::StashTab makeTab(const QString &id)
    {
        poe::StashTab tab;
        tab.id = id;
        tab.name = "Tab " + id;
        tab.type = "PremiumStash";
        return tab;
    }

} // namespace

class UserStoreMigrationTest : public QObject
{
    Q_OBJECT

private slots:
    void migratesVersion1ToCurrent();
    void staleRowsKeepMetadataButYieldNoJson();
    void freshDatabaseGetsTheColumnWithoutAnAlter();
    void savedRowsRoundTripAtTheCurrentPayloadVersion();
    void aRowFromANewerPayloadVersionIsNotRead();
    void compositeKeyDatabaseIsRebuilt();
    void aDefinitionIsComparedButForItsSpacing();
    void everyShippedStoreOpensToTheFreshShape_data();
    void everyShippedStoreOpensToTheFreshShape();
    void everyShippedStoreKeepsItsPrices_data();
    void everyShippedStoreKeepsItsPrices();
    void aStoreOfSchema5KeepsItsListsAndSaysNothingMoreOfACharacter();
    void interruptedStepToSchema4StartsOver_data();
    void interruptedStepToSchema4StartsOver();
    void refusedCopyLeavesTheStoreAtItsVersion_data();
    void refusedCopyLeavesTheStoreAtItsVersion();

    // #250/#257/#295: a store opens, or says why it cannot be used.
    void healthyStoreOpens();
    void newerSchemaIsRefusedAndNotMigrated();
    void newerSchemaReceivesNoPriceWrites();
    void notADatabaseIsRefusedAsUnreadable();
    void failedMigrationIsRefusedAndRolledBack();
    void refusedStoreKeepsItsContent_data();
    void refusedStoreKeepsItsContent();
    void unfinishedNewerLogKeepsItsContent();
    void hotJournalOfACurrentStoreIsRecovered();
    void unwritableStoreIsRefused_data();
    void unwritableStoreIsRefused();
    void storeOpensAgainByItsPath();
    void blockedWalIsRefusedBeforeMigrating_data();
    void blockedWalIsRefusedBeforeMigrating();
    void folderAtTheStoresNameIsUnreadable();
    void readerOnlyReads();
    void readerRefusesAStoreTheSessionDidNotOpen();
};

void UserStoreMigrationTest::migratesVersion1ToCurrent()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    createVersion1Database(dir);
    QCOMPARE(readUserVersion(dir), 1);

    {
        openTestUserStore(QDir(dir.path()), kAccount);
    }

    TestSqliteFile file(dbPath(dir));
    QCOMPARE(readUserVersion(file), kSchemaVersion);
    QVERIFY(hasColumn(file, "stashes", "json_version"));
    QVERIFY(hasColumn(file, "characters", "json_version"));

    // A healthy database must ALTER, not reset: dropping the tables here
    // would take the tab and character metadata with it. The 2 -> 3 repair
    // step only rebuilds tables whose primary key is actually wrong.
    QCOMPARE(rowCount(file, "stashes"), 1);
    QCOMPARE(rowCount(file, "characters"), 1);

    // The repair step also fills in the buyout tables, which version-1
    // databases from the earliest alphas never had.
    QVERIFY(hasTable(file, "item_buyouts"));
    QVERIFY(hasTable(file, "location_buyouts"));
}

void UserStoreMigrationTest::staleRowsKeepMetadataButYieldNoJson()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    createVersion1Database(dir);

    const auto store = openTestUserStore(QDir(dir.path()), kAccount);

    // json_version is NULL on a migrated row, which never equals the current
    // payload version, so the cached json is treated as never fetched.
    QVERIFY(!store->stashes().getStash("tab-a", kRealm, kLeague).value().has_value());
    QVERIFY(!store->characters().getCharacter("char-a").value().has_value());

    // The scalar columns are untouched, so the tab and character still show
    // up in the lists that drive the UI - they are empty, not missing.
    const auto stashes = store->stashes().getStashList(kRealm, kLeague).value();
    QCOMPARE(stashes.size(), size_t(1));
    QCOMPARE(stashes[0].id, QString("tab-a"));
    QCOMPARE(stashes[0].name, QString("Tab A"));

    const auto characters = store->characters().getCharacterList(kRealm, kLeague).value();
    QCOMPARE(characters.size(), size_t(1));
    QCOMPARE(characters[0].name, QString("Alice"));
}

void UserStoreMigrationTest::freshDatabaseGetsTheColumnWithoutAnAlter()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    {
        openTestUserStore(QDir(dir.path()), kAccount);
    }

    TestSqliteFile file(dbPath(dir));
    QCOMPARE(readUserVersion(file), kSchemaVersion);
    QVERIFY(hasColumn(file, "stashes", "json_version"));
    QVERIFY(hasColumn(file, "characters", "json_version"));
}

void UserStoreMigrationTest::savedRowsRoundTripAtTheCurrentPayloadVersion()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    const auto store = openTestUserStore(QDir(dir.path()), kAccount);
    QVERIFY(saveStashFixture(store->stashes(), makeTab("tab-b"), kRealm, kLeague));

    const auto stash = store->stashes().getStash("tab-b", kRealm, kLeague).value();
    QVERIFY(stash.has_value());
    QCOMPARE(stash->name, QString("Tab tab-b"));

    poe::Character character;
    character.id = "char-b";
    character.name = "Bob";
    character.realm = kRealm;
    character.league = kLeague;
    QVERIFY(store->characters().saveCharacterList({character}));
    QVERIFY(saveCharacterFixture(store->characters(), character));

    const auto reloaded = store->characters().getCharacter("char-b").value();
    QVERIFY(reloaded.has_value());
    QCOMPARE(reloaded->name, QString("Bob"));
}

void UserStoreMigrationTest::aRowFromANewerPayloadVersionIsNotRead()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    {
        const auto store = openTestUserStore(QDir(dir.path()), kAccount);
        QVERIFY(saveStashFixture(store->stashes(), makeTab("tab-c"), kRealm, kLeague));
        QVERIFY(store->stashes().getStash("tab-c", kRealm, kLeague).value().has_value());
    }

    // Simulate a downgrade: the row on disk was written by a build whose
    // payload version is higher than ours. '<' would read it and misparse it;
    // '!=' refetches instead.
    QVERIFY(runOnSqliteFile(dbPath(dir),
                            {QString("UPDATE stashes SET json_version = %1")
                                 .arg(json::PAYLOAD_VERSION + 1)}));

    const auto store = openTestUserStore(QDir(dir.path()), kAccount);
    QVERIFY(!store->stashes().getStash("tab-c", kRealm, kLeague).value().has_value());
}

void UserStoreMigrationTest::compositeKeyDatabaseIsRebuilt()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    createCompositeKeyDatabase(dir);
    QCOMPARE(readUserVersion(dir), 1);

    const auto store = openTestUserStore(QDir(dir.path()), kAccount);
    TestSqliteFile file(dbPath(dir));
    QCOMPARE(readUserVersion(file), kSchemaVersion);

    // The rebuilt tables must accept the ON CONFLICT(id) upserts, which the
    // composite-key schema rejected at prepare time. Saving the same id twice
    // exercises the conflict path itself, not just the insert.
    QVERIFY(saveStashFixture(store->stashes(), makeTab("tab-a"), kRealm, kLeague));
    QVERIFY(saveStashFixture(store->stashes(), makeTab("tab-a"), kRealm, kLeague));
    QCOMPARE(rowCount(file, "stashes"), 1);

    poe::Character character;
    character.id = "char-a";
    character.name = "Alice";
    character.realm = kRealm;
    character.league = kLeague;
    QVERIFY(store->characters().saveCharacterList({character}));
    QVERIFY(store->characters().saveCharacterList({character}));
    QCOMPARE(rowCount(file, "characters"), 1);

    // These alphas predate BuyoutRepo entirely.
    QVERIFY(hasTable(file, "item_buyouts"));
    QVERIFY(hasTable(file, "location_buyouts"));
}

void UserStoreMigrationTest::healthyStoreOpens()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    QVERIFY(UserStore::open(QDir(dir.path()), kScope).has_value());
    QVERIFY(UserStore::open(QDir(dir.path()), kScope).has_value());
}

namespace {

    // Stamps the database with SCHEMA_VERSION + 1, as a newer build leaves
    // it.
    void stampNewerVersion(const QTemporaryDir &dir)
    {
        QVERIFY(
            runOnSqliteFile(dbPath(dir), {QString("PRAGMA user_version=%1").arg(kNewerVersion)}));
    }

} // namespace

// #257: a database written by a newer build is not this build's to migrate
// or use. It is refused as such (#295), and its shape is left exactly as
// found: no buyout tables created, no columns added, no version stamped.
void UserStoreMigrationTest::newerSchemaIsRefusedAndNotMigrated()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    createVersion1Database(dir);
    stampNewerVersion(dir);

    const auto store = UserStore::open(QDir(dir.path()), kScope);
    QVERIFY(!store);
    QCOMPARE(store.error().kind, UserStoreError::Kind::NewerVersion);
    QCOMPARE(store.error().path, dbPath(dir));
    QVERIFY2(store.error().message().contains("newer version of Acquisition"),
             qPrintable(store.error().message()));
    QVERIFY2(store.error().message().contains(QDir::toNativeSeparators(dbPath(dir))),
             qPrintable(store.error().message()));

    TestSqliteFile file(dbPath(dir));
    QCOMPARE(readUserVersion(file), kNewerVersion);
    QVERIFY(!hasTable(file, "item_buyouts"));
    QVERIFY(!hasTable(file, "location_buyouts"));
    QVERIFY(!hasColumn(file, "stashes", "json_version"));
    QCOMPARE(rowCount(file, "stashes"), 1);
    QCOMPARE(rowCount(file, "characters"), 1);
}

// #257: no price is written into a database a newer build owns. Since #295
// that holds by construction: no store, so no BuyoutManager, is made on it.
// The seed has buyout tables, so a write that was attempted would succeed
// and leave a row behind.
void UserStoreMigrationTest::newerSchemaReceivesNoPriceWrites()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    openTestUserStore(QDir(dir.path()), kAccount);
    stampNewerVersion(dir);

    const auto store = UserStore::open(QDir(dir.path()), kScope);
    QVERIFY(!store);
    QCOMPARE(store.error().kind, UserStoreError::Kind::NewerVersion);

    TestSqliteFile file(dbPath(dir));
    QCOMPARE(readUserVersion(file), kNewerVersion);
    QCOMPARE(rowCount(file, "item_buyouts"), 0);
    QCOMPARE(rowCount(file, "location_buyouts"), 0);
}

// A file that is not a database cannot be read: refused as Unreadable, with
// its path, and left as it was.
void UserStoreMigrationTest::notADatabaseIsRefusedAsUnreadable()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QByteArray garbage(4096, 'x');
    {
        QFile file(dbPath(dir));
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write(garbage), garbage.size());
    }

    const auto store = UserStore::open(QDir(dir.path()), kScope);
    QVERIFY(!store);
    QCOMPARE(store.error().kind, UserStoreError::Kind::Unreadable);
    QCOMPARE(store.error().path, dbPath(dir));
    QVERIFY2(store.error().message().contains("could not be opened or read"),
             qPrintable(store.error().message()));
    QVERIFY2(store.error().message().contains(QDir::toNativeSeparators(dbPath(dir))),
             qPrintable(store.error().message()));

    QFile file(dbPath(dir));
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), garbage);
}

namespace {

    // Runs `statements` on the store through a connection of the test's own.
    void runOnStore(const QTemporaryDir &dir, const QStringList &statements)
    {
        QVERIFY(runOnSqliteFile(dbPath(dir), statements));
    }

    // A version-1 database whose 1 -> 2 step cannot run: it already has the
    // column that step adds, so the ALTER fails.
    void createUnmigratableDatabase(const QTemporaryDir &dir)
    {
        createVersion1Database(dir);
        runOnStore(dir, {"ALTER TABLE stashes ADD COLUMN json_version INTEGER"});
    }

} // namespace

// A migration step that fails rolls back and the store is refused as
// MigrationFailed, with nothing of this build's in it: its version, schema
// and rows are as they were. (Its journal mode may be WAL: see
// refusedStoreKeepsItsContent.)
void UserStoreMigrationTest::failedMigrationIsRefusedAndRolledBack()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    createUnmigratableDatabase(dir);
    const QStringList before = dumpSqliteContent(dbPath(dir));

    const auto store = UserStore::open(QDir(dir.path()), kScope);
    QVERIFY(!store);
    QCOMPARE(store.error().kind, UserStoreError::Kind::MigrationFailed);
    QCOMPARE(store.error().path, dbPath(dir));
    QVERIFY2(store.error().message().contains("could not be updated"),
             qPrintable(store.error().message()));

    TestSqliteFile file(dbPath(dir));
    QCOMPARE(file.dump().mid(1), before.mid(1));
    QCOMPARE(readUserVersion(file), 1);
    QVERIFY(!hasColumn(file, "characters", "json_version"));
    QVERIFY(!hasTable(file, "item_buyouts"));
}

// #295: this build puts nothing of its own into a store it refuses: its
// user_version, schema and every row are as they were, in whichever journal
// mode it was left. A newer store is not touched at all, its journal mode
// included. An older or current store may be left in WAL mode, which the
// open sets before its write check so that a WAL which cannot be written is
// refused (every version of Acquisition has switched its store to WAL on
// open): its journal mode is compared for the NewerVersion rows only.
// (SQLite's own housekeeping, such as checkpointing a WAL file when the
// connection closes, may rewrite bytes without changing what the file
// holds.)
void UserStoreMigrationTest::refusedStoreKeepsItsContent_data()
{
    QTest::addColumn<QString>("journal");
    QTest::addColumn<bool>("newer");
    for (const char *journal : {"DELETE", "WAL", "TRUNCATE"}) {
        QTest::addRow("newer, %s", journal) << QString(journal) << true;
        QTest::addRow("migration fails, %s", journal) << QString(journal) << false;
    }
}

void UserStoreMigrationTest::refusedStoreKeepsItsContent()
{
    QFETCH(QString, journal);
    QFETCH(bool, newer);

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    if (newer) {
        openTestUserStore(QDir(dir.path()), kAccount);
        runOnStore(dir,
                   {"PRAGMA journal_mode=" + journal,
                    "CREATE TABLE newer_build_table (x INTEGER)",
                    "INSERT INTO newer_build_table VALUES (42)",
                    QString("PRAGMA user_version=%1").arg(kNewerVersion)});
    } else {
        createUnmigratableDatabase(dir);
        runOnStore(dir, {"PRAGMA journal_mode=" + journal});
    }
    const QStringList before = dumpSqliteContent(dbPath(dir));

    const auto store = UserStore::open(QDir(dir.path()), kScope);
    QVERIFY(!store);
    QCOMPARE(store.error().kind,
             newer ? UserStoreError::Kind::NewerVersion : UserStoreError::Kind::MigrationFailed);

    const QStringList after = dumpSqliteContent(dbPath(dir));
    if (newer) {
        QCOMPARE(after, before);
    } else {
        QCOMPARE(after.mid(1), before.mid(1));
    }
}

// #295: a newer build that stopped with transactions still in its WAL file
// left content that is its own. Refusing the store loses none of it: read
// afterwards, the store holds what a copy of the same files holds.
void UserStoreMigrationTest::unfinishedNewerLogKeepsItsContent()
{
    QTemporaryDir source;
    QVERIFY(source.isValid());
    openTestUserStore(QDir(source.path()), kAccount);
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QTemporaryDir copy;
    QVERIFY(copy.isValid());
    const QString connection = "unfinished-" + QUuid::createUuid().toString(QUuid::WithoutBraces);
    {
        // A connection that stays open while its files are copied, as a
        // build that was killed leaves them: the main file, and a WAL file
        // holding committed transactions not yet checkpointed.
        QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", connection);
        db.setDatabaseName(dbPath(source));
        QVERIFY(db.open());
        QSqlQuery q(db);
        QVERIFY(q.exec("PRAGMA journal_mode=WAL"));
        QVERIFY(q.exec("PRAGMA wal_autocheckpoint=0"));
        QVERIFY(q.exec(QString("PRAGMA user_version=%1").arg(kNewerVersion)));
        QVERIFY(q.exec("CREATE TABLE newer_build_table (x INTEGER)"));
        QVERIFY(q.exec("INSERT INTO newer_build_table VALUES (42)"));
        for (const QTemporaryDir *target : {&dir, &copy}) {
            QVERIFY(QFile::copy(dbPath(source), dbPath(*target)));
            QVERIFY(QFile::copy(dbPath(source) + "-wal", dbPath(*target) + "-wal"));
        }
        db.close();
    }
    QSqlDatabase::removeDatabase(connection);
    const QStringList expected = dumpSqliteContent(dbPath(copy));
    QVERIFY(expected.contains("row newer_build_table: 42"));
    QVERIFY(expected.contains(QString("user_version %1").arg(kNewerVersion)));

    const auto store = UserStore::open(QDir(dir.path()), kScope);
    QVERIFY(!store);
    QCOMPARE(store.error().kind, UserStoreError::Kind::NewerVersion);

    QCOMPARE(dumpSqliteContent(dbPath(dir)), expected);
}

// A current store left in DELETE mode by a build that stopped mid-write
// has a hot journal: its main file holds pages of a transaction that never
// committed. Opening the store lets SQLite roll it back, as any program
// that opens the file for writing does, and the store is used.
void UserStoreMigrationTest::hotJournalOfACurrentStoreIsRecovered()
{
    QTemporaryDir source;
    QVERIFY(source.isValid());
    openTestUserStore(QDir(source.path()), kAccount);
    runOnStore(source,
               {"PRAGMA journal_mode=DELETE",
                "CREATE TABLE filler (x BLOB)",
                "INSERT INTO filler VALUES (randomblob(100))"});
    const QStringList committed = dumpSqliteContent(dbPath(source));

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString connection = "hot-" + QUuid::createUuid().toString(QUuid::WithoutBraces);
    {
        // A transaction big enough, with a cache small enough, that its
        // pages spill into the main file before it commits; the files are
        // copied then, as a build that was killed leaves them.
        QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", connection);
        db.setDatabaseName(dbPath(source));
        QVERIFY(db.open());
        QSqlQuery q(db);
        QVERIFY(q.exec("PRAGMA cache_size=2"));
        QVERIFY(q.exec("BEGIN"));
        for (int i = 0; i < 200; ++i) {
            QVERIFY(q.exec("INSERT INTO filler VALUES (randomblob(2000))"));
        }
        QVERIFY(QFileInfo::exists(dbPath(source) + "-journal"));
        QVERIFY(QFile::copy(dbPath(source), dbPath(dir)));
        QVERIFY(QFile::copy(dbPath(source) + "-journal", dbPath(dir) + "-journal"));
        QVERIFY(q.exec("ROLLBACK"));
        q.finish();
        db.close();
    }
    QSqlDatabase::removeDatabase(connection);
    // The copied main file is not the committed one: rows of the
    // transaction reached it.
    QVERIFY(QFileInfo(dbPath(dir)).size() > QFileInfo(dbPath(source)).size());

    {
        const auto store = UserStore::open(QDir(dir.path()), kScope);
        QVERIFY2(store, store ? "" : qPrintable(store.error().message()));
    }
    QVERIFY(!QFileInfo::exists(dbPath(dir) + "-journal"));
    QStringList recovered = dumpSqliteContent(dbPath(dir));
    // Opened, the store is in WAL mode; what it holds is the committed
    // content.
    QCOMPARE(recovered.takeFirst(), QString("journal_mode wal"));
    QCOMPARE(recovered, committed.mid(1));
}

// A store that cannot be written is refused at the login, with its own
// message: the user must give Acquisition permission to change it, which
// the log cannot do for them. Found by asking SQLite for a write lock, not
// by the first price that fails to save.
void UserStoreMigrationTest::unwritableStoreIsRefused_data()
{
    QTest::addColumn<QString>("journal");
    QTest::addColumn<bool>("read_only_file");
    QTest::addColumn<bool>("older");
    QTest::newRow("read-only file, WAL") << "WAL" << true << false;
    QTest::newRow("read-only file, DELETE") << "DELETE" << true << false;
    QTest::newRow("read-only folder, WAL") << "WAL" << false << false;
    QTest::newRow("read-only folder, DELETE") << "DELETE" << false << false;
    // An older store is found unwritable before its migration is tried: the
    // user is told to fix permissions, not that the upgrade failed.
    QTest::newRow("read-only file, version 1, DELETE") << "DELETE" << true << true;
    QTest::newRow("read-only folder, version 1, DELETE") << "DELETE" << false << true;
}

void UserStoreMigrationTest::unwritableStoreIsRefused()
{
    QFETCH(QString, journal);
    QFETCH(bool, read_only_file);
    QFETCH(bool, older);

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    if (older) {
        createVersion1Database(dir);
    } else {
        openTestUserStore(QDir(dir.path()), kAccount);
    }
    runOnStore(dir, {"PRAGMA journal_mode=" + journal});
    const QStringList before = dumpSqliteContent(dbPath(dir));

    const QString locked = read_only_file ? dbPath(dir) : dir.path();
    const QFile::Permissions permissions = QFile::permissions(locked);
    const QFile::Permissions read_only = read_only_file ? QFile::ReadOwner | QFile::ReadUser
                                                        : QFile::ReadOwner | QFile::ExeOwner
                                                              | QFile::ReadUser | QFile::ExeUser;
    QVERIFY(QFile::setPermissions(locked, read_only));
    const auto restore = qScopeGuard([&] { QFile::setPermissions(locked, permissions); });
    // Root, and some file systems, write whatever the permissions say.
    {
        QFile probe(read_only_file ? dbPath(dir) : QDir(dir.path()).filePath("probe"));
        if (probe.open(QIODevice::ReadWrite | QIODevice::Append)) {
            probe.close();
            if (!read_only_file) {
                probe.remove();
            }
            QSKIP("the permissions cannot be enforced here (running as root?)");
        }
    }

    const auto store = UserStore::open(QDir(dir.path()), kScope);
    QVERIFY(!store);
    QCOMPARE(int(store.error().kind), int(UserStoreError::Kind::NotWritable));
    QCOMPARE(store.error().path, dbPath(dir));
    QVERIFY2(store.error().message().contains("cannot be changed"),
             qPrintable(store.error().message()));

    QFile::setPermissions(locked, permissions);
    QCOMPARE(dumpSqliteContent(dbPath(dir)), before);
}

// WAL needs a -shm file beside the store. When it cannot be made (a folder
// holds the name) or opened (a symbolic link: SQLite does not follow one),
// SQLite still switches the file to WAL and then refuses every write. The
// open switches to WAL before its write check, so that check finds it, and
// the store is refused before anything of this build's is committed: an
// older store is not migrated, and its version, schema and rows are as they
// were. A folder in the way is a write restriction; a link is not one the
// user can fix with permissions, and is Unreadable.
void UserStoreMigrationTest::blockedWalIsRefusedBeforeMigrating_data()
{
    QTest::addColumn<bool>("link");
    QTest::addColumn<int>("kind");
    // What SQLite says of a folder in the -shm's way differs: a read-only
    // database where the file is mapped (POSIX), a file it cannot open on
    // Windows, where nothing restricts writing. Either way it is refused.
#ifdef Q_OS_WIN
    const UserStoreError::Kind blocked_by_folder = UserStoreError::Kind::Unreadable;
#else
    const UserStoreError::Kind blocked_by_folder = UserStoreError::Kind::NotWritable;
#endif
    QTest::newRow("folder at -shm") << false << int(blocked_by_folder);
    QTest::newRow("link at -shm") << true << int(UserStoreError::Kind::Unreadable);
}

void UserStoreMigrationTest::blockedWalIsRefusedBeforeMigrating()
{
    QFETCH(bool, link);
    QFETCH(int, kind);

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    createVersion1Database(dir);
    const QString shm = dbPath(dir) + "-shm";
    if (link) {
#ifdef Q_OS_WIN
        // QFile::link makes a shortcut file there, not a link SQLite meets
        // at the name it opens.
        QSKIP("a symbolic link at the name is a POSIX case");
#endif
        const QString target = QDir(dir.path()).filePath("shm-target");
        {
            QFile file(target);
            QVERIFY(file.open(QIODevice::WriteOnly));
        }
        if (!QFile::link(target, shm)) {
            QSKIP("symbolic links cannot be made here");
        }
    } else {
        QVERIFY(QDir().mkdir(shm));
    }
    const QStringList before = dumpSqliteContent(dbPath(dir));

    const auto store = UserStore::open(QDir(dir.path()), kScope);
    QVERIFY2(!store, "the store was accepted");
    QCOMPARE(int(store.error().kind), kind);

    // The store is left in WAL mode, so until what is in the -shm's way is
    // gone no SQLite program can write it (with a link, nor read it); then
    // it holds what it held.
    if (link) {
        QVERIFY(QFile::remove(shm));
    } else {
        QVERIFY(QDir().rmdir(shm));
    }
    QCOMPARE(readUserVersion(dir), 1);
    QCOMPARE(dumpSqliteContent(dbPath(dir)).mid(1), before.mid(1));
}

// A folder where the store's file should be gives SQLite's cannot-open with
// every permission granted: it is no write restriction, and the user is not
// told to fix permissions they have.
void UserStoreMigrationTest::folderAtTheStoresNameIsUnreadable()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QVERIFY(QDir().mkdir(dbPath(dir)));

    const auto store = UserStore::open(QDir(dir.path()), kScope);
    QVERIFY(!store);
    QCOMPARE(int(store.error().kind), int(UserStoreError::Kind::Unreadable));
    QVERIFY(QFileInfo(dbPath(dir)).isDir());
}

// The cache load's connection reads what the session wrote, and its writes
// are refused by SQLite: "the load only reads" is enforced.
void UserStoreMigrationTest::readerOnlyReads()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto session = openTestUserStore(QDir(dir.path()), kAccount);
    QVERIFY(saveStashFixture(session->stashes(), makeTab("tab-read"), kRealm, kLeague));
    const QStringList before = dumpSqliteContent(dbPath(dir));

    const auto reader = UserStoreReader::open(QDir(dir.path()), kAccount);
    QVERIFY(reader);
    QVERIFY((*reader)->stashes().getStash("tab-read", kRealm, kLeague).value().has_value());
    QVERIFY(!saveStashFixture((*reader)->stashes(), makeTab("tab-written"), kRealm, kLeague));
    QVERIFY(!(*reader)->stashes().getStash("tab-written", kRealm, kLeague).value().has_value());
    QCOMPARE(dumpSqliteContent(dbPath(dir)), before);
}

// A reader never migrates or creates: a store at another version, or none,
// is Unreadable, and is left as it was.
void UserStoreMigrationTest::readerRefusesAStoreTheSessionDidNotOpen()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto missing = UserStoreReader::open(QDir(dir.path()), kAccount);
    QVERIFY(!missing);
    QCOMPARE(missing.error().kind, UserStoreError::Kind::Unreadable);
    QVERIFY(!QFileInfo::exists(dbPath(dir)));

    createVersion1Database(dir);
    const QStringList before = dumpSqliteContent(dbPath(dir));
    const auto older = UserStoreReader::open(QDir(dir.path()), kAccount);
    QVERIFY(!older);
    QCOMPARE(older.error().kind, UserStoreError::Kind::Unreadable);
    QCOMPARE(dumpSqliteContent(dbPath(dir)), before);
}

// A store is opened by its path as the file system names it, the same way
// each time: the second login opens the store the first one created, with
// the '#' an account name carries.
void UserStoreMigrationTest::storeOpensAgainByItsPath()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QVERIFY(!QFileInfo::exists(dbPath(dir)));
    {
        const auto first = UserStore::open(QDir(dir.path()), kScope);
        QVERIFY2(first, first ? "" : qPrintable(first.error().message()));
        QVERIFY(saveStashFixture((*first)->stashes(), makeTab("tab-again"), kRealm, kLeague));
    }
    QVERIFY(QFileInfo::exists(dbPath(dir)));
    const auto second = UserStore::open(QDir(dir.path()), kScope);
    QVERIFY2(second, second ? "" : qPrintable(second.error().message()));
    QVERIFY((*second)->stashes().getStash("tab-again", kRealm, kLeague).value().has_value());
    QCOMPARE(readUserVersion(dir), kSchemaVersion);
    QCOMPARE(dumpSqliteContent(dbPath(dir)).first(), QString("journal_mode wal"));
}

namespace {

    // The tables of every store a released build left, frozen as the text
    // that build ran: not produced by the repos, or the test below would
    // compare this build with itself. Each comes from `git show <tag>:<file>`.
    //
    // When everyShippedStoreOpensToTheFreshShape fails, a table's DDL changed
    // and stores already stamped with SCHEMA_VERSION will not get the change.
    // Add a step to UserStore::migrate that makes it, bump SCHEMA_VERSION, and
    // append the new tables here as a new entry with a row of their own.
    // Never edit an entry: each is what users' files hold. The step must
    // leave the text a fresh CREATE has: an ALTER TABLE ADD COLUMN does when
    // the CREATE has the new column last; any other change rebuilds the table
    // (never a buyout table: their rows are the user's). A step that adds a
    // column adds it only where the table lacks it, as the step to 6 does
    // with hasColumn: an earlier step that makes the table through its repo
    // (resetRepo, ensureSchema) makes it with the column already, and adding
    // it a second time fails with "duplicate column name".

    // v0.16.0-alpha.1, src/datastore/userstore.cpp; stamped user_version 1.
    const QStringList kAlpha1Tables{
        R"(CREATE TABLE IF NOT EXISTS characters (
    id              TEXT NOT NULL,
    name            TEXT NOT NULL,
    realm           TEXT NOT NULL,
    league          TEXT,
    listed_at       INTEGER NOT NULL,
    json_fetched_at INTEGER,
    json_data       TEXT,
    PRIMARY KEY (realm, id)
))",
        R"(CREATE TABLE IF NOT EXISTS stashes (
    realm           TEXT NOT NULL,
    league          TEXT NOT NULL,
    id              TEXT NOT NULL,
    parent          TEXT,
    folder          TEXT,
    name            TEXT NOT NULL,
    type            TEXT NOT NULL,
    stash_index     INTEGER,
    meta_public     INTEGER NOT NULL DEFAULT 0 CHECK (meta_public IN (0,1)),
    meta_folder     INTEGER NOT NULL DEFAULT 0 CHECK (meta_folder IN (0,1)),
    meta_colour     TEXT,
    listed_at       INTEGER NOT NULL,
    json_fetched_at INTEGER,
    json_data       TEXT,
    PRIMARY KEY (realm, league, id)
))",
        R"(CREATE INDEX IF NOT EXISTS idx_stashes_realm_league_parent
ON stashes(realm, league, parent))",
        R"(CREATE INDEX IF NOT EXISTS idx_stashes_realm_league_folder
ON stashes(realm, league, folder))",
    };

    // v0.16.0-alpha.2 through alpha.5, src/datastore/characterrepo.cpp and
    // stashrepo.cpp; stamped user_version 1. (alpha.6 created nothing: the
    // CHECK of its `buyouts` table named a column that does not exist, so its
    // migration rolled back and left a new file at version 0.)
    const QStringList kAlpha2Tables{
        R"(CREATE TABLE IF NOT EXISTS characters (
    id              TEXT NOT NULL,
    name            TEXT NOT NULL,
    realm           TEXT NOT NULL,
    league          TEXT,
    listed_at       TEXT NOT NULL,
    json_fetched_at TEXT,
    json_data       TEXT,
    PRIMARY KEY (realm, id)
))",
        R"(CREATE TABLE IF NOT EXISTS stashes (
    realm           TEXT NOT NULL,
    league          TEXT NOT NULL,
    id              TEXT NOT NULL,
    parent          TEXT,
    folder          TEXT,
    name            TEXT NOT NULL,
    type            TEXT NOT NULL,
    stash_index     INTEGER,
    meta_public     INTEGER NOT NULL DEFAULT 0 CHECK (meta_public IN (0,1)),
    meta_folder     INTEGER NOT NULL DEFAULT 0 CHECK (meta_folder IN (0,1)),
    meta_colour     TEXT,
    listed_at       TEXT,
    json_fetched_at TEXT,
    json_data       TEXT,
    PRIMARY KEY (realm, league, id)
))",
        R"(CREATE INDEX IF NOT EXISTS idx_stashes_realm_league_parent
ON stashes(realm, league, parent))",
        R"(CREATE INDEX IF NOT EXISTS idx_stashes_realm_league_folder
ON stashes(realm, league, folder))",
    };

    // v0.16.0-alpha.7 through v0.17.1, src/datastore/characterrepo.cpp,
    // stashrepo.cpp and buyoutrepo.cpp; stamped user_version 1.
    const QStringList kAlpha7Tables{
        R"(CREATE TABLE IF NOT EXISTS characters (
    id              TEXT PRIMARY KEY,
    name            TEXT NOT NULL,
    realm           TEXT NOT NULL,
    league          TEXT,
    listed_at       TEXT NOT NULL,
    json_fetched_at TEXT,
    json_data       TEXT
))",
        R"(CREATE TABLE IF NOT EXISTS stashes (
    id              TEXT PRIMARY KEY,
    realm           TEXT NOT NULL,
    league          TEXT NOT NULL,
    parent          TEXT,
    folder          TEXT,
    name            TEXT NOT NULL,
    type            TEXT NOT NULL,
    stash_index     INTEGER,
    meta_public     INTEGER NOT NULL CHECK (meta_public IN (0,1)),
    meta_folder     INTEGER NOT NULL CHECK (meta_folder IN (0,1)),
    meta_colour     TEXT,
    listed_at       TEXT,
    json_fetched_at TEXT,
    json_data       TEXT
))",
        R"(CREATE INDEX IF NOT EXISTS idx_stashes_realm_league_parent
ON stashes(realm, league, parent))",
        R"(CREATE INDEX IF NOT EXISTS idx_stashes_realm_league_folder
ON stashes(realm, league, folder))",
        R"(CREATE TABLE IF NOT EXISTS item_buyouts (
    item_id         TEXT PRIMARY KEY,
    location_id     TEXT NOT NULL,
    location_type   TEXT NOT NULL CHECK (location_type IN ('character', 'stash')),
    currency        TEXT NOT NULL,
    inherited       INTEGER NOT NULL CHECK (inherited IN (0,1)),
    last_update     INTEGER NOT NULL,
    source          TEXT NOT NULL,
    type            TEXT NOT NULL,
    value           REAL NOT NULL
))",
        R"(CREATE TABLE IF NOT EXISTS location_buyouts (
    location_id     TEXT PRIMARY KEY,
    location_type   TEXT NOT NULL CHECK (location_type IN ('character', 'stash')),
    currency        TEXT NOT NULL,
    inherited       INTEGER NOT NULL CHECK (inherited IN (0,1)),
    last_update     INTEGER NOT NULL,
    source          TEXT NOT NULL,
    type            TEXT NOT NULL,
    value           REAL NOT NULL
))",
    };

    // v0.18.0-alpha.1's 1 -> 2 step, src/datastore/userstore.cpp, run on
    // every version-1 store, whatever its primary keys.
    const QStringList kVersion2Step{
        "ALTER TABLE stashes ADD COLUMN json_version INTEGER",
        "ALTER TABLE characters ADD COLUMN json_version INTEGER",
    };

    // v0.18.0-alpha.1 (stamped user_version 2) through v0.18.12 (stamped 3
    // since v0.18.0-alpha.2, whose 2 -> 3 step changed no DDL),
    // src/datastore/characterrepo.cpp, stashrepo.cpp and buyoutrepo.cpp.
    const QStringList kVersion2Tables{
        R"(CREATE TABLE IF NOT EXISTS characters (
    id              TEXT PRIMARY KEY,
    name            TEXT NOT NULL,
    realm           TEXT NOT NULL,
    league          TEXT,
    listed_at       TEXT NOT NULL,
    json_fetched_at TEXT,
    json_data       TEXT,
    json_version    INTEGER
))",
        R"(CREATE TABLE IF NOT EXISTS stashes (
    id              TEXT PRIMARY KEY,
    realm           TEXT NOT NULL,
    league          TEXT NOT NULL,
    parent          TEXT,
    folder          TEXT,
    name            TEXT NOT NULL,
    type            TEXT NOT NULL,
    stash_index     INTEGER,
    meta_public     INTEGER NOT NULL CHECK (meta_public IN (0,1)),
    meta_folder     INTEGER NOT NULL CHECK (meta_folder IN (0,1)),
    meta_colour     TEXT,
    listed_at       TEXT,
    json_fetched_at TEXT,
    json_data       TEXT,
    json_version    INTEGER
))",
        R"(CREATE INDEX IF NOT EXISTS idx_stashes_realm_league_parent
ON stashes(realm, league, parent))",
        R"(CREATE INDEX IF NOT EXISTS idx_stashes_realm_league_folder
ON stashes(realm, league, folder))",
        R"(CREATE TABLE IF NOT EXISTS item_buyouts (
    item_id         TEXT PRIMARY KEY,
    location_id     TEXT NOT NULL,
    location_type   TEXT NOT NULL CHECK (location_type IN ('character', 'stash')),
    currency        TEXT NOT NULL,
    inherited       INTEGER NOT NULL CHECK (inherited IN (0,1)),
    last_update     INTEGER NOT NULL,
    source          TEXT NOT NULL,
    type            TEXT NOT NULL,
    value           REAL NOT NULL
))",
        R"(CREATE TABLE IF NOT EXISTS location_buyouts (
    location_id     TEXT PRIMARY KEY,
    location_type   TEXT NOT NULL CHECK (location_type IN ('character', 'stash')),
    currency        TEXT NOT NULL,
    inherited       INTEGER NOT NULL CHECK (inherited IN (0,1)),
    last_update     INTEGER NOT NULL,
    source          TEXT NOT NULL,
    type            TEXT NOT NULL,
    value           REAL NOT NULL
))",
    };

    // Schema 4 (#536), stamped user_version 4: the tables of version 3, and
    // src/datastore/leaguesettings.cpp, which keeps the settings of each
    // league that earlier versions kept in a file of its own.
    const QStringList kVersion4Tables = kVersion2Tables
                                        + QStringList{
                                            R"(CREATE TABLE IF NOT EXISTS leagues (
    realm   TEXT NOT NULL,
    league  TEXT NOT NULL,
    PRIMARY KEY (realm, league)
))",
                                            R"(CREATE TABLE IF NOT EXISTS league_settings (
    realm   TEXT NOT NULL,
    league  TEXT NOT NULL,
    key     TEXT NOT NULL,
    value   BLOB,
    PRIMARY KEY (realm, league, key)
))",
                                            R"(CREATE TABLE IF NOT EXISTS currency_history (
    realm       TEXT NOT NULL,
    league      TEXT NOT NULL,
    timestamp   INTEGER NOT NULL,
    value       TEXT,
    PRIMARY KEY (realm, league, timestamp)
))",
                                        };

    // Schema 5, stamped user_version 5: the tables of version 4, and
    // src/datastore/searchrepo.cpp, which keeps the search tabs.
    const QStringList kVersion5Tables = kVersion4Tables
                                        + QStringList{
                                            R"(CREATE TABLE IF NOT EXISTS searches (
    realm       TEXT NOT NULL,
    position    INTEGER NOT NULL,
    search      TEXT NOT NULL,
    PRIMARY KEY (realm, position)
))",
                                        };

    // Schema 6 (#985), stamped user_version 6: the tables of version 5, and
    // of them `characters` as src/datastore/characterrepo.cpp makes it since:
    // with what the character list says of a character besides its name.
    // `characters` is the first table of version 2's list.
    const QStringList kVersion6Tables = QStringList{
                                            R"(CREATE TABLE IF NOT EXISTS characters (
    id              TEXT PRIMARY KEY,
    name            TEXT NOT NULL,
    realm           TEXT NOT NULL,
    league          TEXT,
    listed_at       TEXT NOT NULL,
    json_fetched_at TEXT,
    json_data       TEXT,
    json_version    INTEGER,
    class           TEXT,
    level           INTEGER,
    current         INTEGER CHECK (current IN (0,1)),
    ruthless        INTEGER CHECK (ruthless IN (0,1)),
    expired         INTEGER CHECK (expired IN (0,1)),
    deleted         INTEGER CHECK (deleted IN (0,1))
))",
                                        }
                                        + kVersion5Tables.mid(1);

    // A definition as SQLite keeps it, with only the whitespace between its
    // tokens made uniform: one space, and none beside a comma or a
    // parenthesis. A value between single quotes is kept as written. A
    // quoted identifier is not: no table of ours has a name that needs one.
    QString definition(const QString &sql)
    {
        // A quoted value; or a comma or a parenthesis with the whitespace
        // around it; or other whitespace.
        static const QRegularExpression token(R"(('(?:[^']|'')*')|\s*([(),])\s*|\s+)");
        QString text;
        qsizetype from = 0;
        for (auto found = token.globalMatch(sql); found.hasNext();) {
            const QRegularExpressionMatch match = found.next();
            text += QStringView(sql).sliced(from, match.capturedStart() - from);
            text += match.hasCaptured(1)   ? match.captured(1)
                    : match.hasCaptured(2) ? match.captured(2)
                                           : QString(" ");
            from = match.capturedEnd();
        }
        text += QStringView(sql).sliced(from);
        return text.trimmed();
    }

    // A store's shape: what SQLite keeps of every table and index of ours,
    // its whole definition as text in sqlite_schema, so CHECKs, defaults,
    // keys, column order and partial indexes are all in it. SQLite stores a
    // CREATE from the table's name on as written, and ALTER TABLE ADD COLUMN
    // splices ", <definition>" in before its closing parenthesis, which is
    // then a fresh CREATE's text when that has the column last. Any query
    // that fails is a failure, never a shape.
    std::expected<QStringList, QString> storeShape(const QString &path)
    {
        std::expected<QStringList, QString> shape;
        const QString connection = "shape-" + QUuid::createUuid().toString(QUuid::WithoutBraces);
        {
            QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", connection);
            db.setDatabaseName(path);
            if (!db.open()) {
                shape = std::unexpected("cannot open " + path + ": " + db.lastError().text());
            } else {
                // The query lives inside the open connection.
                QSqlQuery q(db);
                if (!q.exec("SELECT type, name, tbl_name, sql FROM sqlite_schema"
                            " WHERE name NOT GLOB 'sqlite_*'")) {
                    shape = std::unexpected(q.lastError().text());
                } else {
                    while (q.next()) {
                        shape->append(QString("%1 %2 on %3: %4")
                                          .arg(q.value(0).toString(),
                                               q.value(1).toString(),
                                               q.value(2).toString(),
                                               definition(q.value(3).toString())));
                    }
                    if (q.lastError().isValid()) {
                        shape = std::unexpected(q.lastError().text());
                    } else {
                        shape->sort();
                    }
                }
            }
            db.close();
        }
        QSqlDatabase::removeDatabase(connection);
        return shape;
    }

} // namespace

// What the shape comparison lets differ, and what it does not. The first
// pair is one column list as a CREATE writes it and as SQLite leaves it after
// ALTER TABLE ADD COLUMN.
void UserStoreMigrationTest::aDefinitionIsComparedButForItsSpacing()
{
    QCOMPARE(definition("CREATE TABLE t (\n    a  TEXT,\n    b  INTEGER\n)"),
             definition("CREATE TABLE t (\n    a  TEXT\n, b INTEGER)"));
    QCOMPARE(definition("x TEXT CHECK (x IN ('a', 'b'))"), QString("x TEXT CHECK(x IN('a','b'))"));
    // A quoted value is not spacing, and neither is a column's place.
    QVERIFY(definition("x TEXT DEFAULT 'a, b'") != definition("x TEXT DEFAULT 'a,b'"));
    QVERIFY(definition("x TEXT DEFAULT 'it''s  so'") != definition("x TEXT DEFAULT 'it''s so'"));
    QVERIFY(definition("t(a TEXT,b INTEGER)") != definition("t(b INTEGER,a TEXT)"));
}

// #573: every store a released build could have left has, once opened, the
// shape of a store this build creates. That is what "a change to a table's
// DDL bumps SCHEMA_VERSION" is for: CREATE TABLE IF NOT EXISTS keeps whatever
// shape a table already has, so a DDL change with no migration step reaches
// new files only, and an existing store's statements fail on the old shape
// (F64). The stores are each release's own tables at the version it stamped,
// and, as v0.18.0-alpha.1 left them, each version-1 store after that
// release's 1 -> 2 step. A later release's step on any of them leaves the
// fresh shape, which is what this test holds.
void UserStoreMigrationTest::everyShippedStoreOpensToTheFreshShape_data()
{
    QTest::addColumn<QStringList>("statements");
    QTest::addColumn<int>("version");
    const auto version1 = [](const char *release, const QStringList &tables) {
        QTest::addRow("%s", release) << tables << 1;
        QTest::addRow("%s, then v0.18.0-alpha.1", release) << tables + kVersion2Step << 2;
    };
    version1("v0.16.0-alpha.1", kAlpha1Tables);
    version1("v0.16.0-alpha.2 to alpha.5", kAlpha2Tables);
    version1("v0.16.0-alpha.7 to v0.17.1", kAlpha7Tables);
    QTest::newRow("v0.18.0-alpha.1") << kVersion2Tables << 2;
    QTest::newRow("v0.18.0-alpha.2 to v0.18.12") << kVersion2Tables << 3;
    QTest::newRow("v0.19.0") << kVersion4Tables << 4;
    QTest::newRow("schema 5") << kVersion5Tables << 5;
    QTest::newRow("schema 6 to today") << kVersion6Tables << 6;
}

void UserStoreMigrationTest::everyShippedStoreOpensToTheFreshShape()
{
    QFETCH(QStringList, statements);
    QFETCH(int, version);

    QTemporaryDir fresh_dir;
    QVERIFY(fresh_dir.isValid());
    openTestUserStore(QDir(fresh_dir.path()), kAccount);
    const auto fresh = storeShape(dbPath(fresh_dir));
    QVERIFY2(fresh, fresh ? "" : qPrintable(fresh.error()));
    QVERIFY(!fresh->isEmpty());

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    runOnStore(dir, statements + QStringList{QString("PRAGMA user_version=%1").arg(version)});
    {
        const auto store = UserStore::open(QDir(dir.path()), kScope);
        QVERIFY2(store, store ? "" : qPrintable(store.error().message()));
    }
    const auto opened = storeShape(dbPath(dir));
    QVERIFY2(opened, opened ? "" : qPrintable(opened.error()));

    QStringList differences;
    for (const QString &line : *fresh) {
        if (!opened->contains(line)) {
            differences << "only in a fresh store:  " + line;
        }
    }
    for (const QString &line : *opened) {
        if (!fresh->contains(line)) {
            differences << "only in the opened one: " + line;
        }
    }
    QVERIFY2(differences.isEmpty(),
             qPrintable("the store, opened, differs from a fresh one:\n    "
                        + differences.join("\n    ")));
}

// "Buyout tables are never dropped or rebuilt", held by the data: a price in
// each buyout table of a store a release left is read back as it was written
// once the store is opened, whatever steps the open runs. The rows are as
// the application writes them (last_update is the text Qt binds a QDateTime
// as). What must survive is every column a price was written in, and not the
// row's layout: a later step may add a column.
//
// The one deletion any step makes (#292, #536): the 3 -> 4 step removes the
// rows an earlier build read from a note or a tab's name and stored with the
// source 'game', which no read has used since #293. Every other row stays,
// the copies of a tab's price marked inherited among them. A store already
// at schema 4 or later does not take that step, and nothing writes such a row into one.
void UserStoreMigrationTest::everyShippedStoreKeepsItsPrices_data()
{
    everyShippedStoreOpensToTheFreshShape_data();
}

void UserStoreMigrationTest::everyShippedStoreKeepsItsPrices()
{
    QFETCH(QStringList, statements);
    QFETCH(int, version);

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    runOnStore(dir, statements + QStringList{QString("PRAGMA user_version=%1").arg(version)});
    if (!hasTable(dir, "item_buyouts")) {
        QSKIP("this release made no buyout tables");
    }
    runOnStore(dir,
               {"INSERT INTO item_buyouts (item_id, location_id, location_type, currency,"
                " inherited, last_update, source, type, value) VALUES ('item-a', 'tab-a',"
                " 'stash', 'chaos', 0, '2026-07-01T12:00:00.000', 'manual', 'b/o', 5.0)",
                "INSERT INTO location_buyouts (location_id, location_type, currency, inherited,"
                " last_update, source, type, value) VALUES ('tab-a', 'stash', 'divine', 0,"
                " '2026-07-01T12:00:00.000', 'manual', 'price', 2.0)",
                // A tab's price as an older build copied it onto an item.
                "INSERT INTO item_buyouts (item_id, location_id, location_type, currency,"
                " inherited, last_update, source, type, value) VALUES ('item-b', 'tab-a',"
                " 'stash', 'divine', 1, '2026-07-01T12:00:00.000', 'manual', 'price', 2.0)",
                "INSERT INTO location_buyouts (location_id, location_type, currency, inherited,"
                " last_update, source, type, value) VALUES ('tab-b', 'stash', 'divine', 1,"
                " '2026-07-01T12:00:00.000', 'manual', 'price', 2.0)",
                // Prices set in the game, as an older build stored them.
                "INSERT INTO item_buyouts (item_id, location_id, location_type, currency,"
                " inherited, last_update, source, type, value) VALUES ('item-c', 'tab-a',"
                " 'stash', 'chaos', 0, '2026-07-01T12:00:00.000', 'game', 'b/o', 7.0)",
                "INSERT INTO item_buyouts (item_id, location_id, location_type, currency,"
                " inherited, last_update, source, type, value) VALUES ('item-d', 'tab-c',"
                " 'stash', 'chaos', 1, '2026-07-01T12:00:00.000', 'game', 'b/o', 9.0)",
                "INSERT INTO location_buyouts (location_id, location_type, currency, inherited,"
                " last_update, source, type, value) VALUES ('tab-c', 'stash', 'chaos', 0,"
                " '2026-07-01T12:00:00.000', 'game', 'b/o', 9.0)"});
    // The seeded rows by the columns they were seeded in, so that a column
    // a later step adds is none of them. Empty when a query fails.
    const auto seeded = [&dir] {
        QStringList rows;
        const QString connection = "prices-" + QUuid::createUuid().toString(QUuid::WithoutBraces);
        {
            QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", connection);
            db.setDatabaseName(dbPath(dir));
            if (db.open()) {
                for (const char *sql :
                     {"SELECT 'item', item_id, location_id, location_type, currency, inherited,"
                      " last_update, source, type, value FROM item_buyouts",
                      "SELECT 'location', location_id, location_type, currency, inherited,"
                      " last_update, source, type, value FROM location_buyouts"}) {
                    QSqlQuery q(db);
                    if (!q.exec(sql)) {
                        rows.clear();
                        break;
                    }
                    while (q.next()) {
                        QStringList fields;
                        for (int i = 0; i < q.record().count(); ++i) {
                            fields << q.value(i).toString();
                        }
                        rows << fields.join(" | ");
                    }
                }
                db.close();
            }
        }
        QSqlDatabase::removeDatabase(connection);
        return rows;
    };
    const QStringList before = seeded();
    QCOMPARE(before.size(), 7);
    QStringList expected = before;
    if (version < 4) {
        expected.removeIf([](const QString &row) { return row.contains(" | game | "); });
        QCOMPARE(expected.size(), 4);
    }

    const auto store = UserStore::open(QDir(dir.path()), kScope);
    QVERIFY2(store, store ? "" : qPrintable(store.error().message()));
    QCOMPARE(seeded(), expected);

    // And the repository reads them as the user's prices.
    const QDateTime written(QDate(2026, 7, 1), QTime(12, 0));
    const auto items = (*store)->buyouts().loadItemBuyouts();
    QVERIFY(items);
    QCOMPARE(items->size(), size_t(1));
    QVERIFY(items->contains("item-a"));
    const Buyout &item = items->at("item-a");
    QCOMPARE(item.value, 5.0);
    QCOMPARE(item.currency, Currency::CURRENCY_CHAOS_ORB);
    QCOMPARE(item.type, Buyout::BUYOUT_TYPE_BUYOUT);
    QCOMPARE(item.source, Buyout::BUYOUT_SOURCE_MANUAL);
    QCOMPARE(item.inherited, false);
    QCOMPARE(item.last_update, written);

    const auto locations = (*store)->buyouts().loadLocationBuyouts();
    QVERIFY(locations);
    QCOMPARE(locations->size(), size_t(1));
    QVERIFY(locations->contains("tab-a"));
    const Buyout &tab = locations->at("tab-a");
    QCOMPARE(tab.value, 2.0);
    QCOMPARE(tab.currency, Currency::CURRENCY_DIVINE_ORB);
    QCOMPARE(tab.type, Buyout::BUYOUT_TYPE_FIXED);
    QCOMPARE(tab.source, Buyout::BUYOUT_SOURCE_MANUAL);
    QCOMPARE(tab.inherited, false);
    QCOMPARE(tab.last_update, written);
}

// #985: the step to schema 6 adds, to the rows of `characters`, what the
// character list says of a character besides its name: its class, its level
// and four flags. It adds columns and touches no row: a store of schema 5
// keeps its tabs and characters, each with its stored reply, and a character
// it holds says nothing in the new columns until the list is fetched again.
// Then it says what the list said, and still has its reply.
void UserStoreMigrationTest::aStoreOfSchema5KeepsItsListsAndSaysNothingMoreOfACharacter()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    // The tab and the character are ones the game sent (the scenes
    // `stash-priced-by-note.json` and `character-guardian.json`). The reply
    // stored of each is a stand-in that nothing reads: the test is of the
    // bytes being kept.
    const QString tab_id = "11ecbfa123";
    const QString character_id = "7721635a97e27f4834b70cbd54fd6d0c0e058a46be8096dc86161acbb0e2738b";
    runOnStore(dir,
               kVersion5Tables
                   + QStringList{
                       QString(
                           "INSERT INTO stashes (id, realm, league, name, type, stash_index,"
                           " meta_public, meta_folder, meta_colour, listed_at, json_fetched_at,"
                           " json_data, json_version)"
                           " VALUES ('%1', 'pc', 'Standard', 'Market', 'PremiumStash', 23, 1, 0,"
                           " '638000', '2026-12-01T10:00:00.000Z', '2026-12-01T10:00:01.000Z',"
                           " '{\"id\":\"%1\"}', 7)")
                           .arg(tab_id),
                       QString("INSERT INTO characters (id, name, realm, league, listed_at,"
                               " json_fetched_at, json_data, json_version)"
                               " VALUES ('%1', 'ExampleCharacter2', 'pc', 'Standard',"
                               " '2026-12-01T10:00:00.000Z', '2026-12-01T10:00:02.000Z',"
                               " '{\"id\":\"%1\"}', 7)")
                           .arg(character_id),
                       "PRAGMA user_version=5",
                   });
    const char *kept = "SELECT id || '|' || name || '|' || realm || '|' || league || '|' ||"
                       " listed_at || '|' || json_fetched_at || '|' || json_data || '|' ||"
                       " json_version FROM %1";
    const auto row = [&dir, kept](const char *table) {
        TestSqliteFile file(dbPath(dir));
        return file.value(QString(kept).arg(table)).value_or(QVariant()).toString();
    };
    const QString tab_before = row("stashes");
    const QString character_before = row("characters");
    QCOMPARE(character_before,
             QString("%1|ExampleCharacter2|pc|Standard|2026-12-01T10:00:00.000Z"
                     "|2026-12-01T10:00:02.000Z|{\"id\":\"%1\"}|7")
                 .arg(character_id));

    const auto store = openTestUserStore(QDir(dir.path()), kAccount);
    {
        TestSqliteFile file(dbPath(dir));
        QCOMPARE(readUserVersion(file), 6);
        QCOMPARE(rowCount(file, "stashes"), 1);
        QCOMPARE(rowCount(file, "characters"), 1);
        // The row says nothing in any of the new columns.
        const auto silent = file.value(
            "SELECT COUNT(*) FROM characters WHERE class IS NULL AND level IS NULL"
            " AND current IS NULL AND ruthless IS NULL AND expired IS NULL AND deleted IS NULL");
        QCOMPARE(silent.value_or(QVariant()).toInt(), 1);
    }
    QCOMPARE(row("stashes"), tab_before);
    QCOMPARE(row("characters"), character_before);

    // The lists that drive the window still hold both, and of the character
    // no class: nothing was listed of it but its name.
    const auto stashes = store->stashes().getStashList(kRealm, kLeague).value();
    QCOMPARE(stashes.size(), size_t(1));
    QCOMPARE(stashes[0].name, QString("Market"));
    QCOMPARE(stashes[0].metadata.public_, std::optional<bool>(true));
    QCOMPARE(stashes[0].metadata.colour, std::optional<QString>("638000"));
    auto characters = store->characters().getCharacterList(kRealm, kLeague).value();
    QCOMPARE(characters.size(), size_t(1));
    QCOMPARE(characters[0].name, QString("ExampleCharacter2"));
    QCOMPARE(characters[0].class_, QString());

    // The list fetched again: what it says of the character, and that it is
    // the current one.
    poe::Character listed;
    listed.id = character_id;
    listed.name = "ExampleCharacter2";
    listed.realm = "pc";
    listed.class_ = "Necromancer";
    listed.league = "Standard";
    listed.level = 94;
    listed.experience = 2718163158u;
    listed.current = true;
    QVERIFY(store->characters().saveCharacterList({listed}));
    characters = store->characters().getCharacterList(kRealm, kLeague).value();
    QCOMPARE(characters.size(), size_t(1));
    QCOMPARE(characters[0].class_, QString("Necromancer"));
    QCOMPARE(characters[0].level, 94u);
    QCOMPARE(characters[0].current, true);
    QCOMPARE(characters[0].deleted, false);
    TestSqliteFile file(dbPath(dir));
    const auto reply = file.value(
        "SELECT json_fetched_at || '|' || json_data || '|' || json_version FROM characters");
    QCOMPARE(reply.value_or(QVariant()).toString(),
             QString("2026-12-01T10:00:02.000Z|{\"id\":\"%1\"}|7").arg(character_id));
}

// #536: the step to schema 4, the deletion of the game-set prices and the
// copy of the league's settings are one transaction. Stopped at any of them,
// the store is refused and is as version 0.18.12 left it, game-set prices
// included, and the file that version kept the settings in keeps every byte.
// The next open starts over and does all of it.
void UserStoreMigrationTest::interruptedStepToSchema4StartsOver_data()
{
    QTest::addColumn<QString>("obstacle");
    QTest::addColumn<QString>("removal");
    QTest::newRow("the game-set prices cannot be deleted")
        << "CREATE TRIGGER obstacle BEFORE DELETE ON location_buyouts "
           "BEGIN SELECT RAISE(ABORT, 'test: delete blocked'); END"
        << "DROP TRIGGER obstacle";
    // The last write of the transaction: everything before it was done.
    QTest::newRow("the league cannot be recorded")
        << "CREATE VIEW leagues AS SELECT 'no' AS realm, 'league' AS league" << "DROP VIEW leagues";
}

void UserStoreMigrationTest::interruptedStepToSchema4StartsOver()
{
    QFETCH(QString, obstacle);
    QFETCH(QString, removal);

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    runOnStore(
        dir,
        kVersion2Tables
            + QStringList{"PRAGMA user_version=3",
                          "INSERT INTO item_buyouts (item_id, location_id, location_type, currency,"
                          " inherited, last_update, source, type, value) VALUES ('item-a', 'tab-a',"
                          " 'stash', 'chaos', 0, '2026-07-01T12:00:00.000', 'manual', 'b/o', 5.0)",
                          "INSERT INTO item_buyouts (item_id, location_id, location_type, currency,"
                          " inherited, last_update, source, type, value) VALUES ('item-c', 'tab-a',"
                          " 'stash', 'chaos', 0, '2026-07-01T12:00:00.000', 'game', 'b/o', 7.0)",
                          "INSERT INTO location_buyouts (location_id, location_type, currency,"
                          " inherited, last_update, source, type, value) VALUES ('tab-c', 'stash',"
                          " 'chaos', 0, '2026-07-01T12:00:00.000', 'game', 'b/o', 9.0)",
                          obstacle});
    const QString old_file = oldFilePath(dir);
    QVERIFY(writeOldLeagueFile(old_file, {{"shop", "123;456"}, {"shop_template", "Mine: [items]"}}));
    QFile file(old_file);
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QByteArray old_bytes = file.readAll();
    file.close();
    const QStringList before = dumpSqliteContent(dbPath(dir));
    QVERIFY(before.contains("user_version 3"));

    {
        const auto store = UserStore::open(QDir(dir.path()), kScope);
        QVERIFY(!store);
        QCOMPARE(store.error().kind, UserStoreError::Kind::MigrationFailed);
        QCOMPARE(store.error().path, dbPath(dir));
    }
    // But for the journal mode, which the open sets before it migrates.
    QCOMPARE(dumpSqliteContent(dbPath(dir)).mid(1), before.mid(1));
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), old_bytes);
    file.close();

    runOnStore(dir, {removal});
    {
        const auto store = UserStore::open(QDir(dir.path()), kScope);
        QVERIFY2(store, store ? "" : qPrintable(store.error().message()));
        QCOMPARE((*store)->league().shopThreads(), QString("123;456"));
        QCOMPARE((*store)->league().shopTemplate(), QString("Mine: [items]"));
    }
    QCOMPARE(readUserVersion(dir), kSchemaVersion);
    QCOMPARE(querySqliteFile(dbPath(dir), "SELECT item_id, source FROM item_buyouts"),
             QStringList{"item-a|manual"});
    QCOMPARE(rowCount(dir, "location_buyouts"), 0);
    QCOMPARE(dumpStoredSettings(dbPath(dir), kScope),
             (QStringList{"shop='123;456'", "shop_template='Mine: [items]'"}));
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), old_bytes);
}

// #536: a league whose old file cannot be read is refused before the
// transaction, so the refusal itself never takes the store to schema 4. A
// store of version 0.18.12 stays one that version opens. A store that
// another league took to schema 4 stays there, and versions 0.18.10 to
// 0.18.12 refuse it: the guide's advice differs for the two
// (getting-started.md).
void UserStoreMigrationTest::refusedCopyLeavesTheStoreAtItsVersion_data()
{
    QTest::addColumn<bool>("another_league_copied");
    QTest::addColumn<int>("version");
    QTest::newRow("the first league of the account") << false << 3;
    QTest::newRow("after another league was copied") << true << kSchemaVersion;
}

void UserStoreMigrationTest::refusedCopyLeavesTheStoreAtItsVersion()
{
    QFETCH(bool, another_league_copied);
    QFETCH(int, version);

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    runOnStore(
        dir,
        kVersion2Tables
            + QStringList{"PRAGMA user_version=3",
                          "INSERT INTO item_buyouts (item_id, location_id, location_type, currency,"
                          " inherited, last_update, source, type, value) VALUES ('item-c', 'tab-a',"
                          " 'stash', 'chaos', 0, '2026-07-01T12:00:00.000', 'game', 'b/o', 7.0)"});
    if (another_league_copied) {
        const auto other = UserStore::open(QDir(dir.path()),
                                           makeTestIdentity(kAccount, kRealm, "Hardcore"));
        QVERIFY2(other, other ? "" : qPrintable(other.error().message()));
    }
    const QString old_file = oldFilePath(dir);
    {
        QFile file(old_file);
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write(QByteArray(4096, 'x')), 4096);
    }
    const QStringList before = dumpSqliteContent(dbPath(dir));

    const auto store = UserStore::open(QDir(dir.path()), kScope);
    QVERIFY(!store);
    QCOMPARE(store.error().kind, UserStoreError::Kind::OldSettingsUnreadable);
    QCOMPARE(store.error().path, old_file);
    TestSqliteFile left(dbPath(dir));
    QCOMPARE(readUserVersion(left), version);
    // But for the journal mode, which the open sets before it migrates.
    QCOMPARE(left.dump().mid(1), before.mid(1));
    QCOMPARE(rowCount(left, "item_buyouts"), another_league_copied ? 0 : 1);
}

ACQ_TEST_MAIN(UserStoreMigrationTest)
#include "tst_userstoremigration.moc"
