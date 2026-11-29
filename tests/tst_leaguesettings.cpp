// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include <QTest>

#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QScopeGuard>
#include <QString>
#include <QStringList>
#include <QTemporaryDir>

#include "datastore/leaguesettings.h"
#include "datastore/sqlitedatastore.h"
#include "testfixtures.h"
#include "testsuite.h"

class LeagueSettingsTest : public QObject
{
    Q_OBJECT

private slots:
    // #295: the settings exist only read.
    void newLeagueStartsEmpty();
    void fileOfTheCurrentReleaseIsRead();
    void fileWithoutTheTableIsANewLeague();
    void unreadableFileIsRefusedAsItIs();
    void folderThatCannotBeWrittenIsRefused();
    void oldFileIsReadAndRenamed();
    void unreadableOldFileIsRefusedAsItIs();
    void fileThatCannotBeWrittenIsRefusedAsItIs();
    void unreadableHistoryIsRefusedAsItIs();
    void refusedSetupLeavesTheOldFileAsItWas();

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

    const SessionIdentity kScope = makeTestIdentity("Someone#1234", "pc", "Standard");

    QString settingsPath(const QTemporaryDir &dir)
    {
        return QDir(dir.path())
            .filePath(SqliteDataStore::MakeFilename(kScope.account(), kScope.league()));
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

    std::unique_ptr<LeagueSettings> openSettings(const QTemporaryDir &dir)
    {
        auto settings = LeagueSettings::open(QDir(dir.path()), kScope);
        if (!settings) {
            qWarning("openSettings: %s", qPrintable(settings.error().message()));
            return nullptr;
        }
        return std::move(*settings);
    }

    // Every write of `key` fails while the trigger is in the file.
    QString blockKey(const QString &key)
    {
        return QString("CREATE TRIGGER block_%1 BEFORE INSERT ON data WHEN NEW.key = '%1' "
                       "BEGIN SELECT RAISE(FAIL, 'test: write blocked'); END")
            .arg(key);
    }

} // namespace

// A league never played here: every setting is empty, and the file is made
// with the tables, and the schema, an earlier version gives it.
void LeagueSettingsTest::newLeagueStartsEmpty()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QVERIFY(!QFileInfo::exists(settingsPath(dir)));

    const auto settings = openSettings(dir);
    QVERIFY(settings);
    QCOMPARE(allValues(*settings), QStringList(9, QString()));
    QVERIFY(QFileInfo::exists(settingsPath(dir)));

    QTemporaryDir before;
    QVERIFY(before.isValid());
    const QString made_before = before.filePath("made-before");
    {
        SqliteDataStore store(made_before);
    }
    QCOMPARE(dumpSqliteContent(settingsPath(dir)), dumpSqliteContent(made_before));
}

// A file the current release wrote is read as it wrote it, and so is its
// history.
void LeagueSettingsTest::fileOfTheCurrentReleaseIsRead()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QStringList values{"123;456",
                             "Shop ñ: [items]",
                             "hash",
                             R"({"stash":false})",
                             R"([{"currency":"alt"}])",
                             R"([{"currency":"exa"}])",
                             "0;5;7",
                             "3;0;1",
                             R"({"version":1})"};
    {
        TestDataStore store(settingsPath(dir));
        const QStringList keys{"shop",
                               "shop_template",
                               "shop_hash",
                               "refresh_checked_state",
                               "currency_items_divine",
                               "currency_items",
                               "currency_base",
                               "currency_last_value",
                               "shop_last_post"};
        for (qsizetype i = 0; i < keys.size(); ++i) {
            QVERIFY(store.Set(keys[i], values[i]));
        }
    }
    QVERIFY(runOnSqliteFile(settingsPath(dir),
                            {"INSERT INTO currency (timestamp, value) VALUES (20, '2;0')",
                             "INSERT INTO currency (timestamp, value) VALUES (10, '1;0')"}));
    const QStringList content = dumpSqliteContent(settingsPath(dir));

    const auto settings = openSettings(dir);
    QVERIFY(settings);
    QCOMPARE(allValues(*settings), values);
    const auto history = settings->currencyHistory();
    QVERIFY(history);
    QCOMPARE(history->size(), size_t(2));
    QCOMPARE(history->at(0).timestamp, 10);
    QCOMPARE(history->at(0).value, QString("1;0"));
    QCOMPARE(history->at(1).timestamp, 20);
    QCOMPARE(history->at(1).value, QString("2;0"));
    QCOMPARE(dumpSqliteContent(settingsPath(dir)), content);
}

// A file without the key-value table holds no setting, as an earlier version
// finds it: the table is made, empty.
void LeagueSettingsTest::fileWithoutTheTableIsANewLeague()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QVERIFY(runOnSqliteFile(settingsPath(dir), {"CREATE TABLE other(x)"}));

    const auto settings = openSettings(dir);
    QVERIFY(settings);
    QCOMPARE(allValues(*settings), QStringList(9, QString()));
    QVERIFY(settings->setShopTemplate("[items]"));
    QCOMPARE(dumpStoredSettings(settingsPath(dir)), QStringList{"shop_template='[items]'"});
}

// A file that is not a database is refused with what the user is told, and
// keeps every byte.
void LeagueSettingsTest::unreadableFileIsRefusedAsItIs()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QVERIFY(writeBytes(settingsPath(dir), QByteArray(4096, 'x')));

    const auto settings = LeagueSettings::open(QDir(dir.path()), kScope);
    QVERIFY(!settings);
    QCOMPARE(settings.error().kind, LeagueSettingsError::Kind::Unreadable);
    QCOMPARE(settings.error().path, settingsPath(dir));
    QCOMPARE(settings.error().message(),
             "The settings of this account for this league (the forum shop, the Refresh Checked "
             "tabs and the currency) could not be opened or read; the log says why. The file "
             "is:\n"
                 + QDir::toNativeSeparators(settingsPath(dir)));
    QCOMPARE(fileBytes(settingsPath(dir)), QByteArray(4096, 'x'));
}

// A new league in a folder that cannot be written is refused: none of its
// settings could be saved.
void LeagueSettingsTest::folderThatCannotBeWrittenIsRefused()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QVERIFY(QFile::setPermissions(dir.path(), QFile::ReadOwner | QFile::ExeOwner));
    const auto restore = qScopeGuard([&dir] {
        QFile::setPermissions(dir.path(), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    });
    if (QFileInfo(dir.path()).isWritable()) {
        QSKIP("the permissions cannot be enforced here (running as root?)");
    }

    const auto settings = LeagueSettings::open(QDir(dir.path()), kScope);
    QVERIFY(!settings);
    QCOMPARE(settings.error().kind, LeagueSettingsError::Kind::NotWritable);
    QCOMPARE(settings.error().path, settingsPath(dir));
    QVERIFY(!QFileInfo::exists(settingsPath(dir)));
}

// A file from before account discriminators is read, then renamed to the
// name with the discriminator, as earlier versions do.
void LeagueSettingsTest::oldFileIsReadAndRenamed()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString old_path = settingsPath(dir).chopped(5);
    {
        TestDataStore store(old_path);
        QVERIFY(store.Set("shop", "123"));
    }
    QVERIFY(!QFileInfo::exists(settingsPath(dir)));

    const auto settings = openSettings(dir);
    QVERIFY(settings);
    QCOMPARE(settings->shopThreads(), QString("123"));
    QVERIFY(!QFileInfo::exists(old_path));
    QCOMPARE(dumpStoredSettings(settingsPath(dir)), QStringList{"shop='123'"});
}

// An old file that cannot be read is refused under its own name, which it
// keeps, with every byte.
void LeagueSettingsTest::unreadableOldFileIsRefusedAsItIs()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString old_path = settingsPath(dir).chopped(5);
    QVERIFY(writeBytes(old_path, QByteArray(4096, 'x')));

    const auto settings = LeagueSettings::open(QDir(dir.path()), kScope);
    QVERIFY(!settings);
    QCOMPARE(settings.error().kind, LeagueSettingsError::Kind::Unreadable);
    QCOMPARE(settings.error().path, old_path);
    QCOMPARE(fileBytes(old_path), QByteArray(4096, 'x'));
    QVERIFY(!QFileInfo::exists(settingsPath(dir)));
}

// A file that cannot be written is refused at the open, not found by the
// first setting that fails to save, and keeps its content.
void LeagueSettingsTest::fileThatCannotBeWrittenIsRefusedAsItIs()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    {
        TestDataStore store(settingsPath(dir));
        QVERIFY(store.Set("shop", "123"));
    }
    QVERIFY(QFile::setPermissions(settingsPath(dir), QFile::ReadOwner));
    {
        QFile probe(settingsPath(dir));
        if (probe.open(QIODevice::ReadWrite | QIODevice::Append)) {
            QSKIP("the permissions cannot be enforced here (running as root?)");
        }
    }
    const QStringList content = dumpSqliteContent(settingsPath(dir));

    const auto settings = LeagueSettings::open(QDir(dir.path()), kScope);
    QVERIFY(!settings);
    QCOMPARE(settings.error().kind, LeagueSettingsError::Kind::NotWritable);
    QCOMPARE(settings.error().path, settingsPath(dir));
    QCOMPARE(settings.error().message(),
             "The settings of this account for this league cannot be changed: Acquisition needs "
             "permission to write the file and the folder it is in. The file is:\n"
                 + QDir::toNativeSeparators(settingsPath(dir)));
    QCOMPARE(dumpSqliteContent(settingsPath(dir)), content);
}

// The history is read at the open as far as its shape: a history that
// cannot be read is refused then, not found by every later snapshot.
void LeagueSettingsTest::unreadableHistoryIsRefusedAsItIs()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QVERIFY(runOnSqliteFile(settingsPath(dir),
                            {"CREATE TABLE data(key TEXT PRIMARY KEY, value BLOB)",
                             "CREATE TABLE currency(timestamp INTEGER PRIMARY KEY)"}));
    const QStringList content = dumpSqliteContent(settingsPath(dir));

    const auto settings = LeagueSettings::open(QDir(dir.path()), kScope);
    QVERIFY(!settings);
    QCOMPARE(settings.error().kind, LeagueSettingsError::Kind::Unreadable);
    QCOMPARE(settings.error().path, settingsPath(dir));
    QCOMPARE(dumpSqliteContent(settingsPath(dir)), content);
}

// A file from before account discriminators whose tables cannot be made (an
// index holds the history table's name) is refused under its own name, with
// nothing made in it: the tables are made together or not at all, and the
// file is renamed only once they are.
void LeagueSettingsTest::refusedSetupLeavesTheOldFileAsItWas()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString old_path = settingsPath(dir).chopped(5);
    QVERIFY(
        runOnSqliteFile(old_path, {"CREATE TABLE other(x)", "CREATE INDEX currency ON other(x)"}));
    const QStringList content = dumpSqliteContent(old_path);

    const auto settings = LeagueSettings::open(QDir(dir.path()), kScope);
    QVERIFY(!settings);
    QCOMPARE(settings.error().path, old_path);
    QVERIFY(!QFileInfo::exists(settingsPath(dir)));
    QCOMPARE(dumpSqliteContent(old_path), content);
}

// Each write stores what the release before LeagueSettings stored for it,
// under the same key: strings as text, an empty hash or old list as '', the
// history entry as its value. A new value is the one in force at once.
void LeagueSettingsTest::writesAreStoredAsBefore()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto settings = openSettings(dir);
    QVERIFY(settings);
    QVERIFY(runOnSqliteFile(settingsPath(dir),
                            {"INSERT INTO data (key, value) VALUES ('shop_hash', 'old-hash')",
                             "INSERT INTO data (key, value) VALUES ('currency_base', '0;5')"}));

    QVERIFY(settings->setShopHash("posted-hash"));
    QVERIFY(settings->setShopThreads("123;456"));
    QVERIFY(settings->setShopTemplate("Shop ñ: [items]"));
    QVERIFY(settings->setRefreshChecked(R"({"stash":false})"));
    QVERIFY(settings->setCurrencyItemsFromBase("[1]"));
    QVERIFY(settings->setCurrencyItems("[2]"));
    QVERIFY(settings->setCurrencyLastValue("0;0"));
    QVERIFY(settings->addCurrencyUpdate(CurrencyUpdate{.timestamp = 5, .value = "1;2"}));
    QVERIFY(settings->setShopPost("post-hash", R"({"version":1})"));

    QCOMPARE(dumpStoredSettings(settingsPath(dir)),
             (QStringList{"currency_base=''",
                          "currency_items_divine='[2]'",
                          "currency_last_value='1;2'",
                          "refresh_checked_state='{\"stash\":false}'",
                          "shop='123;456'",
                          "shop_hash='post-hash'",
                          "shop_last_post='{\"version\":1}'",
                          "shop_template='Shop ñ: [items]'",
                          "currency='1;2'"}));
    QCOMPARE(allValues(*settings),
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
    QVERIFY(settings->setShopThreads(QStringList().join(";")));
    QVERIFY(dumpStoredSettings(settingsPath(dir)).contains("shop=NULL"));
}

// A write that fails changes nothing: neither the file nor the value in
// force.
void LeagueSettingsTest::failedWriteChangesNothing()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto settings = openSettings(dir);
    QVERIFY(settings);
    QVERIFY(settings->setShopTemplate("Before: [items]"));
    QVERIFY(runOnSqliteFile(settingsPath(dir), {blockKey("shop_template")}));

    QVERIFY(!settings->setShopTemplate("After: [items]"));
    QCOMPARE(settings->shopTemplate(), QString("Before: [items]"));
    QCOMPARE(dumpStoredSettings(settingsPath(dir)), QStringList{"shop_template='Before: [items]'"});
}

// New threads with the hash of what was posted to the old ones would skip
// posting to them: both are stored, or neither.
void LeagueSettingsTest::threadsAndHashAreOneWrite()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto settings = openSettings(dir);
    QVERIFY(settings);
    QVERIFY(settings->setShopThreads("123"));
    QVERIFY(settings->setShopHash("posted-hash"));
    QVERIFY(runOnSqliteFile(settingsPath(dir), {blockKey("shop_hash")}));

    QVERIFY(!settings->setShopThreads("999"));
    QCOMPARE(settings->shopThreads(), QString("123"));
    QCOMPARE(settings->shopHash(), QString("posted-hash"));
    QCOMPARE(dumpStoredSettings(settingsPath(dir)),
             (QStringList{"shop='123'", "shop_hash='posted-hash'"}));
}

// What the last post listed and its hash describe one post: both are stored,
// or neither, and a failed write leaves the post in force as it was (#521).
void LeagueSettingsTest::postAndHashAreOneWrite()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto settings = openSettings(dir);
    QVERIFY(settings);
    QVERIFY(settings->setShopPost("first-hash", "first post"));
    QCOMPARE(settings->shopHash(), QString("first-hash"));
    QCOMPARE(settings->shopLastPost(), QString("first post"));
    const QStringList stored = dumpStoredSettings(settingsPath(dir));
    QCOMPARE(stored, (QStringList{"shop_hash='first-hash'", "shop_last_post='first post'"}));

    for (const char *key : {"shop_last_post", "shop_hash"}) {
        QVERIFY(runOnSqliteFile(settingsPath(dir), {blockKey(key)}));
        QVERIFY(!settings->setShopPost("second-hash", "second post"));
        QCOMPARE(settings->shopHash(), QString("first-hash"));
        QCOMPARE(settings->shopLastPost(), QString("first post"));
        QCOMPARE(dumpStoredSettings(settingsPath(dir)), stored);
        QVERIFY(runOnSqliteFile(settingsPath(dir), {QString("DROP TRIGGER block_%1").arg(key)}));
    }

    // Read back by a later session as written.
    QVERIFY(settings->setShopPost("third-hash", "third post"));
    const auto reopened = openSettings(dir);
    QVERIFY(reopened);
    QCOMPARE(reopened->shopHash(), QString("third-hash"));
    QCOMPARE(reopened->shopLastPost(), QString("third post"));
}

// The converted list and the emptied old one are stored together, so the old
// list is converted once, and not lost.
void LeagueSettingsTest::currencyFromTheOldListIsOneWrite()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    {
        TestDataStore store(settingsPath(dir));
        QVERIFY(store.Set("currency_base", "0;5"));
    }
    const auto settings = openSettings(dir);
    QVERIFY(settings);
    QVERIFY(runOnSqliteFile(settingsPath(dir), {blockKey("currency_base")}));

    QVERIFY(!settings->setCurrencyItemsFromBase("[1]"));
    QCOMPARE(settings->currencyItems(), QString());
    QCOMPARE(settings->currencyBase(), QString("0;5"));
    QCOMPARE(dumpStoredSettings(settingsPath(dir)), QStringList{"currency_base='0;5'"});
}

// A history entry and the last value are stored together (#285): an entry
// without its last value is recorded again by the next update, and a last
// value without its entry is never recorded.
void LeagueSettingsTest::currencyUpdateIsOneWrite()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto settings = openSettings(dir);
    QVERIFY(settings);
    QVERIFY(settings->addCurrencyUpdate(CurrencyUpdate{.timestamp = 1, .value = "1;0"}));
    const QStringList stored = dumpStoredSettings(settingsPath(dir));
    QCOMPARE(stored, (QStringList{"currency_last_value='1;0'", "currency='1;0'"}));

    QVERIFY(runOnSqliteFile(settingsPath(dir), {blockKey("currency_last_value")}));
    QVERIFY(!settings->addCurrencyUpdate(CurrencyUpdate{.timestamp = 2, .value = "2;0"}));
    QCOMPARE(settings->currencyLastValue(), QString("1;0"));
    QCOMPARE(dumpStoredSettings(settingsPath(dir)), stored);

    QVERIFY(runOnSqliteFile(settingsPath(dir),
                            {"DROP TRIGGER block_currency_last_value",
                             "CREATE TRIGGER block_currency BEFORE INSERT ON currency "
                             "BEGIN SELECT RAISE(FAIL, 'test: write blocked'); END"}));
    QVERIFY(!settings->addCurrencyUpdate(CurrencyUpdate{.timestamp = 3, .value = "3;0"}));
    QCOMPARE(settings->currencyLastValue(), QString("1;0"));
    QCOMPARE(dumpStoredSettings(settingsPath(dir)), stored);
}

// A history that cannot be read is not an empty one.
void LeagueSettingsTest::unreadableHistoryIsAnError()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto settings = openSettings(dir);
    QVERIFY(settings);
    QVERIFY(runOnSqliteFile(settingsPath(dir), {"ALTER TABLE currency RENAME TO currency_hidden"}));

    const auto history = settings->currencyHistory();
    QVERIFY(!history);
    QVERIFY2(history.error().contains("currency"), qPrintable(history.error()));
}

ACQ_TEST_GUILESS_MAIN(LeagueSettingsTest)

#include "tst_leaguesettings.moc"
