// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include <QTest>

#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QScopeGuard>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QString>
#include <QStringList>
#include <QTemporaryDir>
#include <QUuid>

#include <filesystem>
#include <system_error>

#include "datastore/leaguesettings.h"
#include "datastore/sqlitedatastore.h"
#include "datastore/userstore.h"
#include "testfixtures.h"
#include "testsuite.h"

class LeagueSettingsTest : public QObject
{
    Q_OBJECT

private slots:
    // #536: the settings are in the user store, by realm and league.
    void newLeagueStartsEmptyAndMakesNoFile();
    void leaguesOfTwoRealmsShareNothing();

    // #536: the copy from the file of an earlier version.
    void oldFileIsCopiedByteForByte();
    void onlyTheNamedKeysAndTheHistoryAreCopied();
    void oldFileIsCopiedOnce();
    void secondOpenChangesNothing();
    void eachOldRealmCopiesTheFile();
    void otherRealmsStartEmpty_data();
    void otherRealmsStartEmpty();
    void fileFromBeforeDiscriminatorsIsCopiedWhereItIs();
    void fileWithTheDiscriminatorComesFirst();
    void fileWithoutTheTablesIsANewLeague_data();
    void fileWithoutTheTablesIsANewLeague();
    void fileWithAHotJournalIsCopied();
    void fileThatCannotBeWrittenIsCopied();
    void unreadableOldFileRefusesUntilItCanBeRead_data();
    void unreadableOldFileRefusesUntilItCanBeRead();
    void damagedHistoryRefusesWhatAnEarlierVersionStillRead();
    void linkWithoutItsTargetRefusesUntilItHasOne();
    void failedCopyChangesNothingAndIsDoneAgain_data();
    void failedCopyChangesNothingAndIsDoneAgain();

    // #295: what is written, and what a failed write leaves.
    void writesAreStoredAsBefore();
    void failedWriteChangesNothing();
    void threadsAndHashAreOneWrite();
    // #521: what the last post listed is stored with its hash.
    void postAndHashAreOneWrite();
    void currencyFromTheOldListIsOneWrite();
    void currencyUpdateIsOneWrite();
    void unreadableHistoryIsAnError();
};

namespace {

    constexpr const char *kAccount = "Someone#1234";
    const SessionIdentity kScope = makeTestIdentity(kAccount, "pc", "Standard");

    // The nine keys, in the order of allValues().
    const QStringList kKeys{"shop",
                            "shop_template",
                            "shop_hash",
                            "refresh_checked_state",
                            "currency_items_divine",
                            "currency_items",
                            "currency_base",
                            "currency_last_value",
                            "shop_last_post"};

    QString storePath(const QTemporaryDir &dir)
    {
        return QDir(dir.path()).filePath(QString("userstore-%1.db").arg(kAccount));
    }

    // The file an earlier version kept the settings of kScope's league in.
    QString oldPath(const QTemporaryDir &dir)
    {
        return QDir(dir.path())
            .filePath(SqliteDataStore::MakeFilename(kScope.account(), kScope.league()));
    }

    // Its name from before account discriminators.
    QString olderPath(const QTemporaryDir &dir)
    {
        return QDir(dir.path()).filePath(SqliteDataStore::MakeFilename("Someone", kScope.league()));
    }

    // Every setting, in one list, so a test compares them all at once.
    QStringList allValues(const LeagueSettings &settings)
    {
        return {settings.shopThreads(),
                settings.shopTemplate(),
                settings.shopHash(),
                settings.refreshChecked(),
                settings.currencyItems(),
                settings.exaltedCurrencyItems(),
                settings.currencyBase(),
                settings.currencyLastValue(),
                settings.shopLastPost()};
    }

    QByteArray fileBytes(const QString &path)
    {
        QFile file(path);
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray("(cannot read)");
    }

    bool writeBytes(const QString &path, const QByteArray &bytes)
    {
        QFile file(path);
        return file.open(QIODevice::WriteOnly | QIODevice::Truncate)
               && (file.write(bytes) == bytes.size());
    }

    // The store, opened for `scope` as a login opens it; nothing when it is
    // refused, with the reason as a warning.
    std::unique_ptr<UserStore> openStore(const QTemporaryDir &dir,
                                         const SessionIdentity &scope = kScope)
    {
        auto store = UserStore::open(QDir(dir.path()), scope);
        if (!store) {
            qWarning("openStore: %s", qPrintable(store.error().message()));
            return nullptr;
        }
        return std::move(*store);
    }

    // Every write of `key` fails while the trigger is in the store.
    QString blockKey(const QString &key)
    {
        return QString("CREATE TRIGGER block_%1 BEFORE INSERT ON league_settings "
                       "WHEN NEW.key = '%1' "
                       "BEGIN SELECT RAISE(FAIL, 'test: write blocked'); END")
            .arg(key);
    }

    // A file as an earlier version left it: the nine settings, a history,
    // and what its legacy store kept beside them.
    bool writeOldFile(const QString &path)
    {
        return runOnSqliteFile(
            path,
            {"CREATE TABLE data(key TEXT PRIMARY KEY, value BLOB)",
             "CREATE TABLE currency(timestamp INTEGER PRIMARY KEY, value TEXT)",
             "CREATE TABLE tabs(type INT PRIMARY KEY, value BLOB)",
             "CREATE TABLE items(loc TEXT PRIMARY KEY, value BLOB)",
             "INSERT INTO data VALUES ('shop', '123;456')",
             "INSERT INTO data VALUES ('shop_template', 'Shop ñ: [items]')",
             "INSERT INTO data VALUES ('shop_hash', 'hash')",
             R"(INSERT INTO data VALUES ('refresh_checked_state', '{"stash":false}'))",
             R"(INSERT INTO data VALUES ('currency_items_divine', '[{"currency":"alt"}]'))",
             R"(INSERT INTO data VALUES ('currency_items', '[{"currency":"exa"}]'))",
             "INSERT INTO data VALUES ('currency_base', '0;5;7')",
             "INSERT INTO data VALUES ('currency_last_value', '3;0;1')",
             R"(INSERT INTO data VALUES ('shop_last_post', '{"version":1}'))",
             R"(INSERT INTO data VALUES ('buyouts', '{"item-a":{"value":5}}'))",
             R"(INSERT INTO data VALUES ('tab_buyouts', '{"tab-a":{"value":2}}'))",
             "INSERT INTO data VALUES ('db_version', '4')",
             "INSERT INTO data VALUES ('version', '0.18.12')",
             "INSERT INTO tabs VALUES (0, '[]')",
             "INSERT INTO items VALUES ('stash:1', '[]')",
             "INSERT INTO currency VALUES (20, '2;0')",
             "INSERT INTO currency VALUES (10, '1;0')"});
    }

    // What writeOldFile's settings read as, in the order of allValues().
    const QStringList kOldValues{"123;456",
                                 "Shop ñ: [items]",
                                 "hash",
                                 R"({"stash":false})",
                                 R"([{"currency":"alt"}])",
                                 R"([{"currency":"exa"}])",
                                 "0;5;7",
                                 "3;0;1",
                                 R"({"version":1})"};

    // The settings and the history as they are stored, by storage class and
    // bytes: in a file of an earlier version, and in the store for a realm
    // and league.
    QStringList oldBytes(const QString &path)
    {
        return querySqliteFile(path,
                               "SELECT key, typeof(value), hex(value) FROM data WHERE key IN ('"
                                   + kKeys.join("', '") + "') ORDER BY key")
               + querySqliteFile(path,
                                 "SELECT timestamp, typeof(value), hex(value) FROM currency "
                                 "ORDER BY timestamp");
    }
    QStringList storedBytes(const QTemporaryDir &dir, const SessionIdentity &scope = kScope)
    {
        const QString where = QString(" WHERE realm = '%1' AND league = '%2'")
                                  .arg(scope.realm(), scope.league());
        return querySqliteFile(storePath(dir),
                               "SELECT key, typeof(value), hex(value) FROM league_settings" + where
                                   + " ORDER BY key")
               + querySqliteFile(storePath(dir),
                                 "SELECT timestamp, typeof(value), hex(value) FROM "
                                 "currency_history"
                                     + where + " ORDER BY timestamp");
    }

    // A file of an earlier version whose history has a page that cannot be
    // read: the last page of the file, which holds rows of the history and
    // nothing of its shape, is overwritten.
    bool writeFileWithADamagedHistory(const QString &path)
    {
        QStringList rows;
        for (int i = 0; i < 40; ++i) {
            rows << QString("INSERT INTO currency VALUES (%1, '%2')")
                        .arg(100 + i)
                        .arg(QString(500, 'x'));
        }
        if (!writeOldFile(path) || !runOnSqliteFile(path, rows)) {
            return false;
        }
        QFile file(path);
        if (!file.open(QIODevice::ReadWrite)) {
            return false;
        }
        const QByteArray header = file.read(18);
        const qint64 page = (quint8(header.at(16)) << 8) | quint8(header.at(17));
        return (page >= 512) && (file.size() >= 8 * page) && file.seek(file.size() - page)
               && (file.write(QByteArray(page, '\xff')) == page);
    }

    // What version 0.18.12 read of a file at login (LeagueSettings::readAll
    // at that tag): its tables, the shape of the history, and each setting
    // by its key. A statement that fails leaves a line that says so.
    QStringList readAsVersion0_18_12Did(const QString &path)
    {
        QStringList read
            = querySqliteFile(path,
                              "SELECT name FROM sqlite_master WHERE name IN ('data', 'currency') "
                              "ORDER BY name")
              + querySqliteFile(path, "SELECT timestamp, value FROM currency LIMIT 0");
        for (const QString &key : kKeys) {
            read += querySqliteFile(path,
                                    QString("SELECT value FROM data WHERE key = '%1'").arg(key));
        }
        return read;
    }

    QStringList setUpLeagues(const QTemporaryDir &dir)
    {
        return querySqliteFile(storePath(dir),
                               "SELECT realm, league FROM leagues ORDER BY realm, league");
    }

    // The files of the folder, a store's own left out: the per-league files.
    QStringList otherFiles(const QTemporaryDir &dir)
    {
        QStringList names;
        for (const QString &name : QDir(dir.path()).entryList(QDir::Files | QDir::Hidden)) {
            if (!name.startsWith("userstore-")) {
                names << name;
            }
        }
        return names;
    }

} // namespace

// A league never played here has no setting, and gets a row saying the store
// has set it up. No per-league file is made for it, under either name.
void LeagueSettingsTest::newLeagueStartsEmptyAndMakesNoFile()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    const auto store = openStore(dir);
    QVERIFY(store);
    QCOMPARE(allValues(store->league()), QStringList(9, QString()));
    const auto history = store->league().currencyHistory();
    QVERIFY(history);
    QVERIFY(history->empty());
    QCOMPARE(setUpLeagues(dir), QStringList{"pc|Standard"});
    QCOMPARE(storedBytes(dir), QStringList());
    QCOMPARE(otherFiles(dir), QStringList());
}

// What #536 is for: Standard of Path of Exile 2 and Standard of Path of
// Exile 1 are two leagues to the store. Neither reads or overwrites the
// other's shop, Refresh Checked boxes or currency history.
void LeagueSettingsTest::leaguesOfTwoRealmsShareNothing()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const SessionIdentity poe2 = makeTestIdentity(kAccount, "poe2", "Standard");
    {
        const auto store = openStore(dir);
        QVERIFY(store);
        LeagueSettings &pc = store->league();
        QVERIFY(pc.setShopThreads("111"));
        QVERIFY(pc.setShopTemplate("pc: [items]"));
        QVERIFY(pc.setShopPost("pc-hash", "pc post"));
        QVERIFY(pc.setRefreshChecked(R"({"pc-tab":false})"));
        QVERIFY(pc.setCurrencyItems("[1]"));
        QVERIFY(pc.addCurrencyUpdate(CurrencyUpdate{.timestamp = 5, .value = "1;0"}));
    }
    const QStringList pc_stored = storedBytes(dir);
    QCOMPARE(pc_stored.size(), 8);
    {
        const auto store = openStore(dir, poe2);
        QVERIFY(store);
        LeagueSettings &two = store->league();
        QCOMPARE(allValues(two), QStringList(9, QString()));
        QVERIFY(two.currencyHistory().value().empty());
        QVERIFY(two.setShopThreads("222"));
        QVERIFY(two.setShopTemplate("poe2: [items]"));
        QVERIFY(two.setShopPost("poe2-hash", "poe2 post"));
        QVERIFY(two.setRefreshChecked(R"({"poe2-tab":false})"));
        QVERIFY(two.setCurrencyItems("[2]"));
        // The same second as the other realm's entry.
        QVERIFY(two.addCurrencyUpdate(CurrencyUpdate{.timestamp = 5, .value = "2;0"}));
    }
    QCOMPARE(storedBytes(dir), pc_stored);
    QCOMPARE(storedBytes(dir, poe2).size(), 8);

    const auto store = openStore(dir);
    QVERIFY(store);
    QCOMPARE(allValues(store->league()),
             (QStringList{"111",
                          "pc: [items]",
                          "pc-hash",
                          R"({"pc-tab":false})",
                          "[1]",
                          "",
                          "",
                          "1;0",
                          "pc post"}));
    const auto history = store->league().currencyHistory();
    QVERIFY(history);
    QCOMPARE(history->size(), size_t(1));
    QCOMPARE(history->at(0).value, QString("1;0"));
}

// Each of the nine settings and each entry of the history is in the store
// as the file has it: the same storage class and the same bytes, whatever
// an earlier version wrote (a text, a blob that is no text, a NULL, an empty
// blob, a number). The file keeps every byte, and nothing is left beside it.
void LeagueSettingsTest::oldFileIsCopiedByteForByte()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QVERIFY(
        runOnSqliteFile(oldPath(dir),
                        {"CREATE TABLE data(key TEXT PRIMARY KEY, value BLOB)",
                         "CREATE TABLE currency(timestamp INTEGER PRIMARY KEY, value TEXT)",
                         "INSERT INTO data VALUES ('shop', NULL)",
                         "INSERT INTO data VALUES ('shop_template', 'Shop ñ: [items]')",
                         "INSERT INTO data VALUES ('shop_hash', x'')",
                         "INSERT INTO data VALUES ('refresh_checked_state', x'7b7dfffe00')",
                         "INSERT INTO data VALUES ('currency_items_divine', '')",
                         "INSERT INTO data VALUES ('currency_items', 42)",
                         "INSERT INTO data VALUES ('currency_base', 1.5)",
                         // A text that is not UTF-8.
                         "INSERT INTO data VALUES ('currency_last_value', CAST(x'c328' AS TEXT))",
                         "INSERT INTO data VALUES ('shop_last_post', x'7b7d')",
                         "INSERT INTO currency VALUES (10, '1;0')",
                         "INSERT INTO currency VALUES (20, NULL)",
                         "INSERT INTO currency VALUES (30, x'00ff')",
                         "INSERT INTO currency VALUES (-5, '')"}));
    const QStringList old_bytes = oldBytes(oldPath(dir));
    QCOMPARE(old_bytes.size(), 13);
    QVERIFY2(old_bytes.contains("refresh_checked_state|blob|7B7DFFFE00"),
             qPrintable(old_bytes.join('\n')));
    const QByteArray file = fileBytes(oldPath(dir));

    const auto store = openStore(dir);
    QVERIFY(store);
    QCOMPARE(storedBytes(dir), old_bytes);
    QCOMPARE(fileBytes(oldPath(dir)), file);
    QCOMPARE(otherFiles(dir), QStringList{QFileInfo(oldPath(dir)).fileName()});

    // Read as earlier versions read them.
    const LeagueSettings &settings = store->league();
    QCOMPARE(settings.shopThreads(), QString());
    QCOMPARE(settings.shopTemplate(), QString("Shop ñ: [items]"));
    QCOMPARE(settings.shopHash(), QString());
    QCOMPARE(settings.currencyItems(), QString());
    QCOMPARE(settings.exaltedCurrencyItems(), QString("42"));
    QCOMPARE(settings.shopLastPost(), QString("{}"));
    const auto history = store->league().currencyHistory();
    QVERIFY(history);
    QCOMPARE(history->size(), size_t(4));
    QCOMPARE(history->at(0).timestamp, -5);
    QCOMPARE(history->at(1).timestamp, 10);
    QCOMPARE(history->at(1).value, QString("1;0"));
}

// The copy takes the nine settings and the history, and nothing else the
// file holds: the legacy store's prices and versions in the same table, and
// its tabs and items, stay where they are for the buyout importer.
void LeagueSettingsTest::onlyTheNamedKeysAndTheHistoryAreCopied()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QVERIFY(writeOldFile(oldPath(dir)));
    const QStringList content = dumpSqliteContent(oldPath(dir));
    QVERIFY2(content.contains(R"(row data: buyouts|{"item-a":{"value":5}})"),
             qPrintable(content.join('\n')));
    const QByteArray file = fileBytes(oldPath(dir));

    const auto store = openStore(dir);
    QVERIFY(store);
    QCOMPARE(allValues(store->league()), kOldValues);
    QCOMPARE(querySqliteFile(storePath(dir),
                             "SELECT realm, league, key FROM league_settings ORDER BY key"),
             (QStringList{"pc|Standard|currency_base",
                          "pc|Standard|currency_items",
                          "pc|Standard|currency_items_divine",
                          "pc|Standard|currency_last_value",
                          "pc|Standard|refresh_checked_state",
                          "pc|Standard|shop",
                          "pc|Standard|shop_hash",
                          "pc|Standard|shop_last_post",
                          "pc|Standard|shop_template"}));
    QCOMPARE(storedBytes(dir), oldBytes(oldPath(dir)));
    QCOMPARE(querySqliteFile(storePath(dir),
                             "SELECT realm, league, timestamp, value FROM currency_history "
                             "ORDER BY timestamp"),
             (QStringList{"pc|Standard|10|1;0", "pc|Standard|20|2;0"}));
    // No table of the file came with them.
    QCOMPARE(querySqliteFile(storePath(dir),
                             "SELECT name FROM sqlite_master WHERE name IN ('data', 'currency', "
                             "'tabs', 'items')"),
             QStringList());

    QCOMPARE(fileBytes(oldPath(dir)), file);
    QCOMPARE(dumpSqliteContent(oldPath(dir)), content);
}

// A league is copied once. From then on the store's values are the ones in
// force: the file, whatever becomes of it, is not read for them again.
void LeagueSettingsTest::oldFileIsCopiedOnce()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QVERIFY(writeOldFile(oldPath(dir)));
    {
        const auto store = openStore(dir);
        QVERIFY(store);
        QVERIFY(store->league().setShopThreads("999"));
        QVERIFY(store->league().addCurrencyUpdate(CurrencyUpdate{.timestamp = 30, .value = "3;0"}));
    }
    QVERIFY(runOnSqliteFile(oldPath(dir),
                            {"UPDATE data SET value = 'changed later' WHERE key = 'shop_template'",
                             "INSERT INTO currency VALUES (40, '4;0')"}));
    {
        const auto store = openStore(dir);
        QVERIFY(store);
        QCOMPARE(store->league().shopThreads(), QString("999"));
        QCOMPARE(store->league().shopTemplate(), QString("Shop ñ: [items]"));
        QCOMPARE(store->league().currencyHistory().value().size(), size_t(3));
    }
    // Not even opened: a file that could no longer be read refuses nothing.
    QVERIFY(writeBytes(oldPath(dir), QByteArray(4096, 'x')));
    const auto store = openStore(dir);
    QVERIFY(store);
    QCOMPARE(store->league().shopThreads(), QString("999"));
    QCOMPARE(fileBytes(oldPath(dir)), QByteArray(4096, 'x'));
}

// A second open of a store that is up to date, for a league it has set up,
// changes nothing in the store or in the file.
void LeagueSettingsTest::secondOpenChangesNothing()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QVERIFY(writeOldFile(oldPath(dir)));
    QVERIFY(openStore(dir));
    const QStringList stored = dumpSqliteContent(storePath(dir));
    const QByteArray file = fileBytes(oldPath(dir));

    QVERIFY(openStore(dir));
    QCOMPARE(dumpSqliteContent(storePath(dir)), stored);
    QCOMPARE(fileBytes(oldPath(dir)), file);
}

// The file's name has no realm in it, so each realm an earlier version could
// log into copies it at its first session, the forum shop's threads
// included (ruled on #536). A realm first opened later gets the settings as
// the earlier version left them, not as another realm has them now.
void LeagueSettingsTest::eachOldRealmCopiesTheFile()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QVERIFY(writeOldFile(oldPath(dir)));
    const QStringList old_bytes = oldBytes(oldPath(dir));
    const QByteArray file = fileBytes(oldPath(dir));
    {
        const auto pc = openStore(dir);
        QVERIFY(pc);
        QVERIFY(pc->league().setShopThreads("999"));
        QVERIFY(pc->league().setShopTemplate("pc now: [items]"));
    }
    const QStringList pc_stored = storedBytes(dir);

    for (const char *realm : {"sony", "xbox"}) {
        const SessionIdentity scope = makeTestIdentity(kAccount, realm, "Standard");
        const auto store = openStore(dir, scope);
        QVERIFY(store);
        QCOMPARE(allValues(store->league()), kOldValues);
        QCOMPARE(storedBytes(dir, scope), old_bytes);
    }
    QCOMPARE(storedBytes(dir), pc_stored);
    QCOMPARE(setUpLeagues(dir), (QStringList{"pc|Standard", "sony|Standard", "xbox|Standard"}));
    QCOMPARE(fileBytes(oldPath(dir)), file);
}

// Only `pc`, `sony` and `xbox` copy: the realms an earlier version could log
// into. Any other realm starts empty with the file there, and is not refused
// for a file it does not read.
void LeagueSettingsTest::otherRealmsStartEmpty_data()
{
    QTest::addColumn<QString>("realm");
    QTest::addColumn<bool>("readable");
    QTest::newRow("poe2") << "poe2" << true;
    QTest::newRow("poe2, a file that cannot be read") << "poe2" << false;
    QTest::newRow("a realm nobody knows") << "pc2" << true;
}

void LeagueSettingsTest::otherRealmsStartEmpty()
{
    QFETCH(QString, realm);
    QFETCH(bool, readable);

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QVERIFY(readable ? writeOldFile(oldPath(dir)) : writeBytes(oldPath(dir), QByteArray(4096, 'x')));
    const QByteArray file = fileBytes(oldPath(dir));
    const SessionIdentity scope = makeTestIdentity(kAccount, realm, "Standard");

    const auto store = openStore(dir, scope);
    QVERIFY(store);
    QCOMPARE(allValues(store->league()), QStringList(9, QString()));
    QVERIFY(store->league().currencyHistory().value().empty());
    QCOMPARE(storedBytes(dir, scope), QStringList());
    QCOMPARE(setUpLeagues(dir), QStringList{realm + "|Standard"});
    QCOMPARE(fileBytes(oldPath(dir)), file);
}

// A file from before account discriminators is copied when there is none
// under the name with the discriminator. It is not renamed, as earlier
// versions renamed it, and no file is made under the other name.
void LeagueSettingsTest::fileFromBeforeDiscriminatorsIsCopiedWhereItIs()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QVERIFY(writeOldFile(olderPath(dir)));
    const QByteArray file = fileBytes(olderPath(dir));

    const auto store = openStore(dir);
    QVERIFY(store);
    QCOMPARE(allValues(store->league()), kOldValues);
    QCOMPARE(storedBytes(dir), oldBytes(olderPath(dir)));
    QCOMPARE(otherFiles(dir), QStringList{QFileInfo(olderPath(dir)).fileName()});
    QCOMPARE(fileBytes(olderPath(dir)), file);
}

// With a file under each name, the one with the discriminator is the one an
// earlier version used, and the one copied.
void LeagueSettingsTest::fileWithTheDiscriminatorComesFirst()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QVERIFY(writeOldFile(oldPath(dir)));
    {
        TestDataStore older(olderPath(dir));
        QVERIFY(older.Set("shop", "from before discriminators"));
    }
    const QByteArray older = fileBytes(olderPath(dir));

    const auto store = openStore(dir);
    QVERIFY(store);
    QCOMPARE(allValues(store->league()), kOldValues);
    QCOMPARE(fileBytes(olderPath(dir)), older);
}

// A file without the key-value table holds no setting, and one without the
// history table no history, as an earlier version finds it. The league is
// set up with what there is, and the file gets no table.
void LeagueSettingsTest::fileWithoutTheTablesIsANewLeague_data()
{
    QTest::addColumn<QStringList>("statements");
    QTest::addColumn<QStringList>("stored");
    QTest::newRow("an empty file") << QStringList{} << QStringList{};
    QTest::newRow("neither table") << QStringList{"CREATE TABLE other(x)"} << QStringList{};
    QTest::newRow("no history table")
        << QStringList{"CREATE TABLE data(key TEXT PRIMARY KEY, value BLOB)",
                       "INSERT INTO data VALUES ('shop', '123')"}
        << QStringList{"shop|text|313233"};
    QTest::newRow("no key-value table")
        << QStringList{"CREATE TABLE currency(timestamp INTEGER PRIMARY KEY, value TEXT)",
                       "INSERT INTO currency VALUES (10, '1;0')"}
        << QStringList{"10|text|313B30"};
}

void LeagueSettingsTest::fileWithoutTheTablesIsANewLeague()
{
    QFETCH(QStringList, statements);
    QFETCH(QStringList, stored);

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QVERIFY(statements.isEmpty() ? writeBytes(oldPath(dir), QByteArray())
                                 : runOnSqliteFile(oldPath(dir), statements));
    const QByteArray file = fileBytes(oldPath(dir));

    const auto store = openStore(dir);
    QVERIFY(store);
    QCOMPARE(storedBytes(dir), stored);
    QCOMPARE(setUpLeagues(dir), QStringList{"pc|Standard"});
    QCOMPARE(fileBytes(oldPath(dir)), file);
}

// An earlier version that died while writing left its file with a journal
// beside it, which SQLite rolls back when the file is next opened for
// writing. The file is opened so (ruled on #536), and what is copied is what
// that version had committed.
void LeagueSettingsTest::fileWithAHotJournalIsCopied()
{
    QTemporaryDir source;
    QVERIFY(source.isValid());
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QVERIFY(writeOldFile(oldPath(source)));
    QVERIFY(runOnSqliteFile(oldPath(source), {"CREATE TABLE filler(x)"}));
    const QStringList committed = oldBytes(oldPath(source));
    const QString connection = "hot-" + QUuid::createUuid().toString(QUuid::WithoutBraces);
    {
        // A transaction big enough, with a cache small enough, that its
        // pages spill into the main file before it commits; the files are
        // copied then, as a version that was killed leaves them.
        QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", connection);
        db.setDatabaseName(oldPath(source));
        QVERIFY(db.open());
        QSqlQuery q(db);
        QVERIFY(q.exec("PRAGMA cache_size=2"));
        QVERIFY(q.exec("BEGIN"));
        QVERIFY(q.exec("UPDATE data SET value = 'written by the version that died'"));
        QVERIFY(q.exec("DELETE FROM currency"));
        for (int i = 0; i < 200; ++i) {
            QVERIFY(q.exec("INSERT INTO filler VALUES (randomblob(2000))"));
        }
        QVERIFY(QFileInfo::exists(oldPath(source) + "-journal"));
        QVERIFY(QFile::copy(oldPath(source), oldPath(dir)));
        QVERIFY(QFile::copy(oldPath(source) + "-journal", oldPath(dir) + "-journal"));
        QVERIFY(q.exec("ROLLBACK"));
        q.finish();
        db.close();
    }
    QSqlDatabase::removeDatabase(connection);
    // The copied main file is not the committed one: pages of the
    // transaction reached it. A connection that may only read cannot roll
    // them back, and reads nothing of such a file.
    QVERIFY(QFileInfo(oldPath(dir)).size() > QFileInfo(oldPath(source)).size());
    {
        QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", connection);
        db.setDatabaseName(oldPath(dir));
        db.setConnectOptions("QSQLITE_OPEN_READONLY");
        QVERIFY(db.open());
        QSqlQuery q(db);
        QVERIFY(!q.exec("SELECT value FROM data WHERE key = 'shop'"));
        q.finish();
        db.close();
    }
    QSqlDatabase::removeDatabase(connection);
    QVERIFY(QFileInfo::exists(oldPath(dir) + "-journal"));

    const auto store = openStore(dir);
    QVERIFY(store);
    QCOMPARE(allValues(store->league()), kOldValues);
    QCOMPARE(storedBytes(dir), committed);
    QVERIFY(!QFileInfo::exists(oldPath(dir) + "-journal"));
    QCOMPARE(oldBytes(oldPath(dir)), committed);
}

// The file is only read, so one that cannot be written is copied all the
// same.
void LeagueSettingsTest::fileThatCannotBeWrittenIsCopied()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QVERIFY(writeOldFile(oldPath(dir)));
    QVERIFY(QFile::setPermissions(oldPath(dir), QFile::ReadOwner));
    const auto restore = qScopeGuard(
        [&dir] { QFile::setPermissions(oldPath(dir), QFile::ReadOwner | QFile::WriteOwner); });
    const QByteArray file = fileBytes(oldPath(dir));

    const auto store = openStore(dir);
    QVERIFY(store);
    QCOMPARE(allValues(store->league()), kOldValues);
    QCOMPARE(fileBytes(oldPath(dir)), file);
}

// A file that cannot be read is not taken for an empty one: the open is
// refused, with an error that names that file and not the store, and both
// are left as they were. Nothing is remembered of it: the next open asks
// the file again, and copies it once it can be read.
void LeagueSettingsTest::unreadableOldFileRefusesUntilItCanBeRead_data()
{
    QTest::addColumn<bool>("older_name");
    QTest::addColumn<bool>("existing_store");
    QTest::addColumn<QString>("fault");
    for (const char *fault : {"not a database",
                              "a history without its column",
                              "a history with a damaged page",
                              "a folder"}) {
        QTest::addRow("%s", fault) << false << false << QString(fault);
    }
    QTest::newRow("not a database, under the name from before discriminators")
        << true << false << "not a database";
    QTest::newRow("not a database, beside a store in use") << false << true << "not a database";
}

void LeagueSettingsTest::unreadableOldFileRefusesUntilItCanBeRead()
{
    QFETCH(bool, older_name);
    QFETCH(bool, existing_store);
    QFETCH(QString, fault);

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = older_name ? olderPath(dir) : oldPath(dir);
    const SessionIdentity other_league = makeTestIdentity(kAccount, "pc", "Hardcore");
    if (existing_store) {
        const auto store = openStore(dir, other_league);
        QVERIFY(store);
        QVERIFY(store->league().setShopThreads("777"));
    }
    if (fault == "not a database") {
        QVERIFY(writeBytes(path, QByteArray(4096, 'x')));
    } else if (fault == "a folder") {
        QVERIFY(QDir().mkpath(path));
    } else if (fault == "a history with a damaged page") {
        QVERIFY(writeFileWithADamagedHistory(path));
    } else {
        QVERIFY(runOnSqliteFile(path,
                                {"CREATE TABLE data(key TEXT PRIMARY KEY, value BLOB)",
                                 "INSERT INTO data VALUES ('shop', '123')",
                                 "CREATE TABLE currency(timestamp INTEGER PRIMARY KEY)"}));
    }
    const QByteArray file = fileBytes(path);
    const QStringList stored = existing_store ? dumpSqliteContent(storePath(dir)) : QStringList();

    for (int attempt = 0; attempt < 2; ++attempt) {
        const auto refused = UserStore::open(QDir(dir.path()), kScope);
        QVERIFY(!refused);
        QCOMPARE(refused.error().kind, UserStoreError::Kind::OldSettingsUnreadable);
        QCOMPARE(refused.error().path, path);
        QCOMPARE(refused.error().message(),
                 "The settings of this account for this league (the forum shop, the Refresh "
                 "Checked tabs and the currency) could not be opened or read; the log says why. "
                 "The file is:\n"
                     + QDir::toNativeSeparators(path));
        QCOMPARE(fileBytes(path), file);
        if (existing_store) {
            QCOMPARE(dumpSqliteContent(storePath(dir)), stored);
        } else {
            // The store this open made holds nothing: no table, no version.
            const QStringList made = dumpSqliteContent(storePath(dir));
            QCOMPARE(made.mid(1), QStringList{"user_version 0"});
        }
    }

    // The file as it should have been: the next open copies it.
    if (fault == "a folder") {
        QVERIFY(QDir().rmdir(path));
    } else {
        QVERIFY(QFile::remove(path));
    }
    QVERIFY(writeOldFile(path));
    const auto store = openStore(dir);
    QVERIFY(store);
    QCOMPARE(allValues(store->league()), kOldValues);
    QCOMPARE(storedBytes(dir), oldBytes(path));
    if (existing_store) {
        QCOMPARE(storedBytes(dir, other_league),
                 (QStringList{"shop|text|373737", "shop_hash|text|"}));
    }
}

// Version 0.18.12 read only the shape of the history at login, so it opened
// a file whose history has a damaged page, with its threads and template.
// The copy takes every row of the history and is refused. The guide sends
// the user to that version for what it still reads (getting-started.md).
void LeagueSettingsTest::damagedHistoryRefusesWhatAnEarlierVersionStillRead()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QVERIFY(writeFileWithADamagedHistory(oldPath(dir)));
    const QByteArray file = fileBytes(oldPath(dir));

    QCOMPARE(readAsVersion0_18_12Did(oldPath(dir)), QStringList({"currency", "data"}) + kOldValues);
    const QStringList history = querySqliteFile(oldPath(dir),
                                                "SELECT timestamp, value FROM currency");
    QVERIFY2(history.last().startsWith("(error: "), qPrintable(history.last()));

    const auto refused = UserStore::open(QDir(dir.path()), kScope);
    QVERIFY(!refused);
    QCOMPARE(refused.error().kind, UserStoreError::Kind::OldSettingsUnreadable);
    QCOMPARE(refused.error().path, oldPath(dir));
    QCOMPARE(fileBytes(oldPath(dir)), file);
    QCOMPARE(readAsVersion0_18_12Did(oldPath(dir)), QStringList({"currency", "data"}) + kOldValues);
}

// A link whose target is missing is a file that cannot be read, not a
// league without a file: the open is refused, and makes no file where the
// link points. With its target there, the league is copied.
void LeagueSettingsTest::linkWithoutItsTargetRefusesUntilItHasOne()
{
    QTemporaryDir dir;
    QTemporaryDir elsewhere;
    QVERIFY(dir.isValid() && elsewhere.isValid());
    const QString target = QDir(elsewhere.path()).filePath("settings");
    std::error_code failed;
    std::filesystem::create_symlink(std::filesystem::path(target.toStdU16String()),
                                    std::filesystem::path(oldPath(dir).toStdU16String()),
                                    failed);
    if (failed) {
        QSKIP("no symbolic link can be made here");
    }
    QVERIFY(QFileInfo(oldPath(dir)).isSymbolicLink());

    for (int attempt = 0; attempt < 2; ++attempt) {
        const auto refused = UserStore::open(QDir(dir.path()), kScope);
        QVERIFY(!refused);
        QCOMPARE(refused.error().kind, UserStoreError::Kind::OldSettingsUnreadable);
        QCOMPARE(refused.error().path, oldPath(dir));
        QVERIFY(QFileInfo(oldPath(dir)).isSymbolicLink());
        QCOMPARE(QDir(elsewhere.path()).entryList(QDir::AllEntries | QDir::NoDotAndDotDot),
                 QStringList());
        QCOMPARE(dumpSqliteContent(storePath(dir)).mid(1), QStringList{"user_version 0"});
    }

    QVERIFY(writeOldFile(target));
    const auto store = openStore(dir);
    QVERIFY(store);
    QCOMPARE(allValues(store->league()), kOldValues);
    QCOMPARE(setUpLeagues(dir), QStringList{"pc|Standard"});
}

// The copy is one transaction with the league's row: when any part of it
// fails, the open is refused, the store holds nothing of the league, and
// the file is as it was. The next open does the whole copy.
void LeagueSettingsTest::failedCopyChangesNothingAndIsDoneAgain_data()
{
    QTest::addColumn<QString>("table");
    QTest::newRow("a setting cannot be stored") << "league_settings";
    QTest::newRow("the history cannot be stored") << "currency_history";
    QTest::newRow("the league cannot be recorded") << "leagues";
}

void LeagueSettingsTest::failedCopyChangesNothingAndIsDoneAgain()
{
    QFETCH(QString, table);

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const SessionIdentity other_league = makeTestIdentity(kAccount, "pc", "Hardcore");
    {
        const auto store = openStore(dir, other_league);
        QVERIFY(store);
        QVERIFY(store->league().setShopThreads("777"));
    }
    QVERIFY(writeOldFile(oldPath(dir)));
    const QByteArray file = fileBytes(oldPath(dir));
    QVERIFY(runOnSqliteFile(storePath(dir),
                            {QString("CREATE TRIGGER block_copy BEFORE INSERT ON %1 "
                                     "WHEN NEW.league = 'Standard' "
                                     "BEGIN SELECT RAISE(ABORT, 'test: write blocked'); END")
                                 .arg(table)}));
    const QStringList stored = dumpSqliteContent(storePath(dir));

    const auto refused = UserStore::open(QDir(dir.path()), kScope);
    QVERIFY(!refused);
    QCOMPARE(refused.error().kind, UserStoreError::Kind::MigrationFailed);
    QCOMPARE(refused.error().path, storePath(dir));
    QCOMPARE(dumpSqliteContent(storePath(dir)), stored);
    QCOMPARE(fileBytes(oldPath(dir)), file);

    QVERIFY(runOnSqliteFile(storePath(dir), {"DROP TRIGGER block_copy"}));
    const auto store = openStore(dir);
    QVERIFY(store);
    QCOMPARE(allValues(store->league()), kOldValues);
    QCOMPARE(storedBytes(dir), oldBytes(oldPath(dir)));
    QCOMPARE(setUpLeagues(dir), (QStringList{"pc|Hardcore", "pc|Standard"}));
    QCOMPARE(fileBytes(oldPath(dir)), file);
}

// Each write stores what the release before LeagueSettings stored for it,
// under the same key: strings as text, an empty hash or old list as '', the
// history entry as its value. A new value is the one in force at once.
void LeagueSettingsTest::writesAreStoredAsBefore()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    {
        TestDataStore old(oldPath(dir));
        QVERIFY(old.Set("shop_hash", "old-hash"));
        QVERIFY(old.Set("currency_base", "0;5"));
    }
    const auto store = openStore(dir);
    QVERIFY(store);
    LeagueSettings &settings = store->league();

    QVERIFY(settings.setShopHash("posted-hash"));
    QVERIFY(settings.setShopThreads("123;456"));
    QVERIFY(settings.setShopTemplate("Shop ñ: [items]"));
    QVERIFY(settings.setRefreshChecked(R"({"stash":false})"));
    QVERIFY(settings.setCurrencyItemsFromBase("[1]"));
    QVERIFY(settings.setCurrencyItems("[2]"));
    QVERIFY(settings.setCurrencyLastValue("0;0"));
    QVERIFY(settings.addCurrencyUpdate(CurrencyUpdate{.timestamp = 5, .value = "1;2"}));
    QVERIFY(settings.setShopPost("post-hash", R"({"version":1})"));

    QCOMPARE(dumpStoredSettings(storePath(dir), kScope),
             (QStringList{"currency_base=''",
                          "currency_items_divine='[2]'",
                          "currency_last_value='1;2'",
                          "refresh_checked_state='{\"stash\":false}'",
                          "shop='123;456'",
                          "shop_hash='post-hash'",
                          "shop_last_post='{\"version\":1}'",
                          "shop_template='Shop ñ: [items]'",
                          "currency='1;2'"}));
    QCOMPARE(allValues(settings),
             (QStringList{"123;456",
                          "Shop ñ: [items]",
                          "post-hash",
                          R"({"stash":false})",
                          "[2]",
                          "",
                          "",
                          "1;2",
                          R"({"version":1})"}));
    // No threads are stored as the release before stored them: a NULL.
    QVERIFY(settings.setShopThreads(QStringList().join(";")));
    QVERIFY(dumpStoredSettings(storePath(dir), kScope).contains("shop=NULL"));
}

// A write that fails changes nothing: neither the store nor the value in
// force.
void LeagueSettingsTest::failedWriteChangesNothing()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto store = openStore(dir);
    QVERIFY(store);
    LeagueSettings &settings = store->league();
    QVERIFY(settings.setShopTemplate("Before: [items]"));
    QVERIFY(runOnSqliteFile(storePath(dir), {blockKey("shop_template")}));

    QVERIFY(!settings.setShopTemplate("After: [items]"));
    QCOMPARE(settings.shopTemplate(), QString("Before: [items]"));
    QCOMPARE(dumpStoredSettings(storePath(dir), kScope),
             QStringList{"shop_template='Before: [items]'"});
}

// New threads with the hash of what was posted to the old ones would skip
// posting to them: both are stored, or neither.
void LeagueSettingsTest::threadsAndHashAreOneWrite()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto store = openStore(dir);
    QVERIFY(store);
    LeagueSettings &settings = store->league();
    QVERIFY(settings.setShopThreads("123"));
    QVERIFY(settings.setShopHash("posted-hash"));
    QVERIFY(runOnSqliteFile(storePath(dir), {blockKey("shop_hash")}));

    QVERIFY(!settings.setShopThreads("999"));
    QCOMPARE(settings.shopThreads(), QString("123"));
    QCOMPARE(settings.shopHash(), QString("posted-hash"));
    QCOMPARE(dumpStoredSettings(storePath(dir), kScope),
             (QStringList{"shop='123'", "shop_hash='posted-hash'"}));
}

// What the last post listed and its hash describe one post: both are stored,
// or neither, and a failed write leaves the post in force as it was (#521).
void LeagueSettingsTest::postAndHashAreOneWrite()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto store = openStore(dir);
    QVERIFY(store);
    LeagueSettings &settings = store->league();
    QVERIFY(settings.setShopPost("first-hash", "first post"));
    QCOMPARE(settings.shopHash(), QString("first-hash"));
    QCOMPARE(settings.shopLastPost(), QString("first post"));
    const QStringList stored = dumpStoredSettings(storePath(dir), kScope);
    QCOMPARE(stored, (QStringList{"shop_hash='first-hash'", "shop_last_post='first post'"}));

    for (const char *key : {"shop_last_post", "shop_hash"}) {
        QVERIFY(runOnSqliteFile(storePath(dir), {blockKey(key)}));
        QVERIFY(!settings.setShopPost("second-hash", "second post"));
        QCOMPARE(settings.shopHash(), QString("first-hash"));
        QCOMPARE(settings.shopLastPost(), QString("first post"));
        QCOMPARE(dumpStoredSettings(storePath(dir), kScope), stored);
        QVERIFY(runOnSqliteFile(storePath(dir), {QString("DROP TRIGGER block_%1").arg(key)}));
    }

    // Read back by a later session as written.
    QVERIFY(settings.setShopPost("third-hash", "third post"));
    const auto reopened = openStore(dir);
    QVERIFY(reopened);
    QCOMPARE(reopened->league().shopHash(), QString("third-hash"));
    QCOMPARE(reopened->league().shopLastPost(), QString("third post"));
}

// The converted list and the emptied old one are stored together, so the old
// list is converted once, and not lost.
void LeagueSettingsTest::currencyFromTheOldListIsOneWrite()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    {
        TestDataStore old(oldPath(dir));
        QVERIFY(old.Set("currency_base", "0;5"));
    }
    const auto store = openStore(dir);
    QVERIFY(store);
    LeagueSettings &settings = store->league();
    QVERIFY(runOnSqliteFile(storePath(dir), {blockKey("currency_base")}));

    QVERIFY(!settings.setCurrencyItemsFromBase("[1]"));
    QCOMPARE(settings.currencyItems(), QString());
    QCOMPARE(settings.currencyBase(), QString("0;5"));
    QCOMPARE(dumpStoredSettings(storePath(dir), kScope), QStringList{"currency_base='0;5'"});
}

// A history entry and the last value are stored together (#285): an entry
// without its last value is recorded again by the next update, and a last
// value without its entry is never recorded.
void LeagueSettingsTest::currencyUpdateIsOneWrite()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto store = openStore(dir);
    QVERIFY(store);
    LeagueSettings &settings = store->league();
    QVERIFY(settings.addCurrencyUpdate(CurrencyUpdate{.timestamp = 1, .value = "1;0"}));
    const QStringList stored = dumpStoredSettings(storePath(dir), kScope);
    QCOMPARE(stored, (QStringList{"currency_last_value='1;0'", "currency='1;0'"}));

    QVERIFY(runOnSqliteFile(storePath(dir), {blockKey("currency_last_value")}));
    QVERIFY(!settings.addCurrencyUpdate(CurrencyUpdate{.timestamp = 2, .value = "2;0"}));
    QCOMPARE(settings.currencyLastValue(), QString("1;0"));
    QCOMPARE(dumpStoredSettings(storePath(dir), kScope), stored);

    QVERIFY(runOnSqliteFile(storePath(dir),
                            {"DROP TRIGGER block_currency_last_value",
                             "CREATE TRIGGER block_currency BEFORE INSERT ON currency_history "
                             "BEGIN SELECT RAISE(FAIL, 'test: write blocked'); END"}));
    QVERIFY(!settings.addCurrencyUpdate(CurrencyUpdate{.timestamp = 3, .value = "3;0"}));
    QCOMPARE(settings.currencyLastValue(), QString("1;0"));
    QCOMPARE(dumpStoredSettings(storePath(dir), kScope), stored);
}

// A history that cannot be read is not an empty one.
void LeagueSettingsTest::unreadableHistoryIsAnError()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto store = openStore(dir);
    QVERIFY(store);
    QVERIFY(runOnSqliteFile(storePath(dir),
                            {"ALTER TABLE currency_history RENAME TO currency_hidden"}));

    const auto history = store->league().currencyHistory();
    QVERIFY(!history);
    QVERIFY2(history.error().contains("currency_history"), qPrintable(history.error()));
}

ACQ_TEST_GUILESS_MAIN(LeagueSettingsTest)

#include "tst_leaguesettings.moc"
