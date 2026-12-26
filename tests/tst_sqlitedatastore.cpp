// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include <QTest>

#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QString>
#include <QTemporaryDir>
#include <QUuid>

#include <string>

#include "datastore/sqlitedatastore.h"
#include "logcapture.h"
#include "testfixtures.h"
#include "testsuite.h"
#include "util/oauthtoken.h"

class SqliteDataStoreTest : public QObject
{
    Q_OBJECT

private slots:
    void openingDoesNotRebuildTheFile();
    void clearedTokenLeavesNoBytesInTheFile();
    void aNewFileHoldsTwoEmptyTables();
    void valuesAreStoredAsText();
    void aFileOfAnEarlierVersionIsRead();
    void aFailedWriteLogsNoToken();
    void aFileThatCannotBeUsedReadsAsEmpty_data();
    void aFileThatCannotBeUsedReadsAsEmpty();
};

namespace {

    // #458: no key of the global file is read or written by name, only the
    // ReplaceOnly ones; the settings that are written back as they were read
    // are LeagueSettings, which exist only read (#295). The test store opens
    // the names up, which shows the concept would see them.
    template<typename Store>
    concept ReachesKeysByName = requires(Store &store, const QString &key) { store.Set(key, key); }
                                || requires(Store &store, const QString &key) { store.Get(key); };
    static_assert(!ReachesKeysByName<DataStore>);
    static_assert(!ReachesKeysByName<SqliteDataStore>);
    static_assert(ReachesKeysByName<TestDataStore>);

    // PRAGMA freelist_count through a connection of the test's own.
    int freelistCount(const QString &filename)
    {
        const QString connection = "freelist-" + QUuid::createUuid().toString(QUuid::WithoutBraces);
        int count = -1;
        {
            QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", connection);
            db.setDatabaseName(filename);
            if (db.open()) {
                QSqlQuery q(db);
                if (q.exec("PRAGMA freelist_count") && q.next()) {
                    count = q.value(0).toInt();
                }
                db.close();
            }
        }
        QSqlDatabase::removeDatabase(connection);
        return count;
    }

} // namespace

// #292: opening a data file must not VACUUM it. A VACUUM rewrites the whole
// file, on the main thread at login. Its one observable effect is an empty
// freelist, so pages freed before the open must still be free after.
void SqliteDataStoreTest::openingDoesNotRebuildTheFile()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString filename = dir.filePath("data-file");

    {
        TestDataStore store(filename);
        store.Set("large", QString(256 * 1024, QChar('x')));
        store.Set("large", QString());
    }
    const int freed = freelistCount(filename);
    QVERIFY(freed > 0);

    {
        TestDataStore reopened(filename);
        QCOMPARE(reopened.Get("large", "missing"), QString());
    }
    QCOMPARE(freelistCount(filename), freed);
}

// The global file holds the OAuth token (oauth_token), serialized the way
// OAuthManager stores it; sign-out sets it to "". A cleared value must not
// survive in the file's free space, where anyone reading the file (or a
// version-change backup of it) could recover it.
void SqliteDataStoreTest::clearedTokenLeavesNoBytesInTheFile()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString filename = dir.filePath("data-file");

    OAuthToken token;
    token.access_token = Credential("access-7f3c9a1e5b2d40869e1a2b3c4d5e6f70");
    token.expires_in = 2592000;
    token.refresh_token = Credential("refresh-0a1b2c3d4e5f60718293a4b5c6d7e8f9");
    token.scope = "account:profile account:characters account:stashes account:leagues";
    token.username = "Tester#1234";
    token.sub = "8c2f1d9e-3b4a-4c5d-9e6f-7a8b9c0d1e2f";
    token.token_type = "bearer";
    const QString serialized = serializeTestToken(token);

    {
        TestDataStore store(filename);
        store.Set("oauth_token", serialized);
        store.Set("oauth_token", QString());
    }

    QFile file(filename);
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QByteArray bytes = file.readAll();
    QVERIFY(!bytes.contains(token.access_token.reveal().toLatin1()));
    QVERIFY(!bytes.contains(token.refresh_token.reveal().toLatin1()));
}

// What a new file is: its journal mode, version and tables. The unused
// `currency` table and the absence of a user_version are part of it.
void SqliteDataStoreTest::aNewFileHoldsTwoEmptyTables()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    // The folder is made too.
    const QString filename = dir.filePath("data/data-file");
    {
        const SqliteDataStore store(filename);
    }
    QCOMPARE(dumpSqliteContent(filename),
             (QStringList{
                 "journal_mode delete",
                 "user_version 0",
                 "schema index sqlite_autoindex_data_1 data: ",
                 "schema table currency currency: "
                 "CREATE TABLE currency(timestamp INTEGER PRIMARY KEY, value TEXT)",
                 "schema table data data: CREATE TABLE data(key TEXT PRIMARY KEY, value BLOB)",
             }));
}

// The keys, and the storage class and bytes of the values: text in UTF-8,
// and '' for a token that was cleared. Every version reads and writes these.
void SqliteDataStoreTest::valuesAreStoredAsText()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString filename = dir.filePath("data-file");
    const QString rows = "SELECT key, typeof(value), hex(value) FROM data ORDER BY key";
    const QString token = R"({"username":"Testeré#1234","refresh_token":"made-up"})";

    SqliteDataStore store(filename);
    store.Set(DataStore::ReplaceOnly::OAuthToken, token);
    store.Set(DataStore::ReplaceOnly::Version, "0.18.12");
    QCOMPARE(querySqliteFile(filename, rows),
             (QStringList{"oauth_token|text|" + token.toUtf8().toHex().toUpper(),
                          "version|text|302E31382E3132"}));
    QCOMPARE(store.Get(DataStore::ReplaceOnly::OAuthToken), token);

    store.Set(DataStore::ReplaceOnly::OAuthToken, "");
    QCOMPARE(querySqliteFile(filename, rows),
             (QStringList{"oauth_token|text|", "version|text|302E31382E3132"}));
    QCOMPARE(store.Get(DataStore::ReplaceOnly::OAuthToken), QString());
}

// The login and the version an earlier version left are read, whichever
// storage class they have, and opening the file changes nothing in it.
void SqliteDataStoreTest::aFileOfAnEarlierVersionIsRead()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString filename = dir.filePath("data-file");
    // v0.15.0, src/datastore/sqlitedatastore.cpp.
    QVERIFY(
        runOnSqliteFile(filename,
                        {"CREATE TABLE data(key TEXT PRIMARY KEY, value BLOB)",
                         "CREATE TABLE tabs(type INT PRIMARY KEY, value BLOB)",
                         "CREATE TABLE items(loc TEXT PRIMARY KEY, value BLOB)",
                         "CREATE TABLE currency(timestamp INTEGER PRIMARY KEY, value TEXT)",
                         R"(INSERT INTO data VALUES ('oauth_token', '{"refresh_token":"made-up"}'))",
                         "INSERT INTO data VALUES ('version', CAST('0.15.0' AS BLOB))"}));
    const QStringList content = dumpSqliteContent(filename);
    {
        SqliteDataStore store(filename);
        QCOMPARE(store.Get(DataStore::ReplaceOnly::OAuthToken),
                 QString(R"({"refresh_token":"made-up"})"));
        QCOMPARE(store.Get(DataStore::ReplaceOnly::Version), QString("0.15.0"));
    }
    QCOMPARE(dumpSqliteContent(filename), content);
}

// A token that could not be stored is said in the log by its key, never by
// its value; the one stored before stays.
void SqliteDataStoreTest::aFailedWriteLogsNoToken()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString filename = dir.filePath("data-file");
    SqliteDataStore store(filename);
    store.Set(DataStore::ReplaceOnly::OAuthToken, "before");
    QVERIFY(runOnSqliteFile(filename,
                            {"CREATE TRIGGER block BEFORE INSERT ON data "
                             "BEGIN SELECT RAISE(FAIL, 'test: write blocked'); END"}));

    const LogCapture log;
    store.Set(DataStore::ReplaceOnly::OAuthToken, "made-up-secret");
    const QString logged = LogCapture::withLevels(log.lines()).join('\n');
    QVERIFY2(logged.contains("[error]"), qPrintable(logged));
    QVERIFY2(logged.contains("oauth_token"), qPrintable(logged));
    QVERIFY2(logged.contains("test: write blocked"), qPrintable(logged));
    QVERIFY2(!logged.contains("made-up-secret"), qPrintable(logged));
    QCOMPARE(store.Get(DataStore::ReplaceOnly::OAuthToken), QString("before"));
}

void SqliteDataStoreTest::aFileThatCannotBeUsedReadsAsEmpty_data()
{
    QTest::addColumn<bool>("opens");
    QTest::newRow("not a database") << true;
    QTest::newRow("a folder") << false;
}

// The application starts without the file: nothing is read, nothing is
// stored, and the log says so.
void SqliteDataStoreTest::aFileThatCannotBeUsedReadsAsEmpty()
{
    QFETCH(const bool, opens);
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString filename = dir.filePath("data-file");
    if (opens) {
        QFile file(filename);
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write(QByteArray(4096, 'x')), 4096);
    } else {
        QVERIFY(QDir().mkpath(filename));
    }

    const LogCapture log(spdlog::level::err);
    SqliteDataStore store(filename);
    store.Set(DataStore::ReplaceOnly::OAuthToken, "made-up-secret");
    QCOMPARE(store.Get(DataStore::ReplaceOnly::OAuthToken), QString());
    QCOMPARE(store.Get(DataStore::ReplaceOnly::Version), QString());
    const QString logged = LogCapture::withLevels(log.lines()).join('\n');
    QVERIFY2(!logged.isEmpty(), "nothing was logged");
    QVERIFY2(!logged.contains("made-up-secret"), qPrintable(logged));
}

ACQ_TEST_GUILESS_MAIN(SqliteDataStoreTest)

#include "tst_sqlitedatastore.moc"
