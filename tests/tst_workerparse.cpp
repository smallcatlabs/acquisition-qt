// SPDX-License-Identifier: GPL-3.0-or-later

#include <QTest>

#include <QDir>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>

#include <stop_token>

#include "cacheload.h"
#include "datastore/characterrepo.h"
#include "datastore/stashrepo.h"
#include "datastore/userstore.h"
#include "poe/types/item.h"
#include "testfixtures.h"
#include "testsuite.h"

class WorkerParseTest : public QObject
{
    Q_OBJECT

private slots:
    void parsesCachedStashItems();
    void specialChildItemsKeyedByChildFetchId();
    void characterAlongsideSpecialChildLoads();
    void unusableStoreLoadsNothingAndSaysSo();
    void loadStoppedBeforeItStartsSaysSo();
    void loadStoppedPartWaySaysSo();
    void unreadableStashListIsNotComplete();
    void unreadableStashAmongSeveralIsNotComplete();
};

void WorkerParseTest::parsesCachedStashItems()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString account = "worker-parse-account";
    const QString realm = "pc";
    const QString league = "Worker Parse League";
    const QString dataDir = dir.filePath("data");

    poe::StashTab stash;
    stash.id = "stash00001";
    stash.name = "Parse Test";
    stash.type = "PremiumStash";
    stash.index = 0;
    stash.items = std::vector<poe::Item>{makeTestWireItemWithId("worker-parse-item")};

    {
        UserStore store(QDir(dataDir), account);
        QVERIFY(store.stashes().saveStashList({stash}, realm, league));
        QVERIFY(saveStashFixture(store.stashes(), stash, realm, league));
    }

    const CachedItems result = LoadCachedItems(emptyGameData(),
                                               QDir(dataDir),
                                               makeTestIdentity(account, realm, league),
                                               {});
    QCOMPARE(result.status, CachedItems::Status::Complete);

    QCOMPARE(result.tabs.size(), 1);
    QCOMPARE(result.tabs[0].id(), stash.id);
    QCOMPARE(result.tabs[0].tab_label(), stash.name);
    QVERIFY(result.tab_id_index.contains(stash.id));
    QCOMPARE(result.items.size(), 1);
    QCOMPARE(result.items[0]->id(), QString("worker-parse-item"));
    QCOMPARE(result.items[0]->location().id(), stash.id);
    // A normal tab's items are fetched by the tab itself (items-pipeline M1).
    QCOMPARE(result.items[0]->location().fetch_id(), stash.id);
}

// Items in children of MapStash/UniqueStash tabs display under the parent
// location but are fetched per child; the parse must key them by the child's
// id so the per-reply atomic replacement can target exactly one child
// (items-pipeline M1).
void WorkerParseTest::specialChildItemsKeyedByChildFetchId()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString account = "worker-parse-account-2";
    const QString realm = "pc";
    const QString league = "Worker Parse League";
    const QString dataDir = dir.filePath("data");

    poe::StashTab parent;
    parent.id = "parent0001";
    parent.name = "Maps";
    parent.type = "MapStash";
    parent.index = 0;

    poe::StashTab child;
    child.id = "child00001";
    child.name = "Tier 1";
    child.type = "MapStash";
    child.parent = parent.id;
    child.items = std::vector<poe::Item>{makeTestWireItemWithId("child-item")};

    {
        UserStore store(QDir(dataDir), account);
        QVERIFY(store.stashes().saveStashList({parent, child}, realm, league));
        QVERIFY(saveStashFixture(store.stashes(), child, realm, league));
    }

    const CachedItems result = LoadCachedItems(emptyGameData(),
                                               QDir(dataDir),
                                               makeTestIdentity(account, realm, league),
                                               {});
    QCOMPARE(result.status, CachedItems::Status::Complete);

    // Only the parent is a tab; the child is not.
    QCOMPARE(result.tabs.size(), 1);
    QCOMPARE(result.tabs[0].id(), parent.id);

    // The child's item displays under the parent but is keyed by the child.
    QCOMPARE(result.items.size(), 1);
    QCOMPARE(result.items[0]->id(), QString("child-item"));
    QCOMPARE(result.items[0]->location().id(), parent.id);
    QCOMPARE(result.items[0]->location().fetch_id(), child.id);
}

// #294: a character cached alongside a special stash's child loads as its own
// tab with its own items; the child row is not a tab and its items stay
// under the parent.
void WorkerParseTest::characterAlongsideSpecialChildLoads()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString account = "worker-parse-account-3";
    const QString realm = "pc";
    const QString league = "Worker Parse League";
    const QString dataDir = dir.filePath("data");

    poe::StashTab parent;
    parent.id = "parent0001";
    parent.name = "Uniques";
    parent.type = "UniqueStash";
    parent.index = 0;

    poe::StashTab child;
    child.id = "child00001";
    child.name = "Rings";
    child.type = "UniqueStash";
    child.parent = parent.id;
    child.items = std::vector<poe::Item>{makeTestWireItemWithId("child-item")};

    poe::Character character;
    character.id = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";
    character.name = "ParseTester";
    character.realm = realm;
    character.class_ = "Witch";
    character.league = league;
    character.level = 90;
    character.experience = 0;
    character.inventory = std::vector<poe::Item>{makeTestWireItemWithId("character-item")};

    {
        UserStore store(QDir(dataDir), account);
        QVERIFY(store.stashes().saveStashList({parent, child}, realm, league));
        QVERIFY(saveStashFixture(store.stashes(), child, realm, league));
        QVERIFY(store.characters().saveCharacterList({character}));
        QVERIFY(saveCharacterFixture(store.characters(), character));
    }

    const CachedItems result = LoadCachedItems(emptyGameData(),
                                               QDir(dataDir),
                                               makeTestIdentity(account, realm, league),
                                               {});
    QCOMPARE(result.status, CachedItems::Status::Complete);

    QCOMPARE(result.tabs.size(), 2);
    QCOMPARE(result.tabs[0].id(), parent.id);
    QCOMPARE(result.tabs[1].id(), character.id);
    QCOMPARE(result.tabs[1].type(), ItemLocationType::CHARACTER);
    QCOMPARE(result.tabs[1].character(), character.name);
    QVERIFY(result.tab_id_index.contains(parent.id));
    QVERIFY(result.tab_id_index.contains(character.id));
    QVERIFY(!result.tab_id_index.contains(child.id));

    QCOMPARE(result.items.size(), 2);
    QCOMPARE(result.items[0]->id(), QString("child-item"));
    QCOMPARE(result.items[0]->location().id(), parent.id);
    QCOMPARE(result.items[0]->location().fetch_id(), child.id);
    QCOMPARE(result.items[1]->id(), QString("character-item"));
    QCOMPARE(result.items[1]->location().type(), ItemLocationType::CHARACTER);
    QCOMPARE(result.items[1]->location().id(), character.id);
    QCOMPARE(result.items[1]->location().fetch_id(), character.id);
    QCOMPARE(result.items[1]->location().character(), character.name);
}

// A store the load cannot open (here: written by a newer build) gives an
// empty result marked so, and the load leaves the file as it was.
void WorkerParseTest::unusableStoreLoadsNothingAndSaysSo()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString account = "worker-parse-account-4";
    QDir data_dir(dir.filePath("data"));
    QVERIFY(data_dir.mkpath("."));
    const QString file = data_dir.filePath("userstore-" + account + ".db");
    {
        QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", "newer-store");
        db.setDatabaseName(file);
        QVERIFY(db.open());
        QSqlQuery q(db);
        QVERIFY(q.exec("PRAGMA user_version = 999"));
        db.close();
    }
    QSqlDatabase::removeDatabase("newer-store");

    const CachedItems result = LoadCachedItems(emptyGameData(),
                                               data_dir,
                                               makeTestIdentity(account, "pc", "Standard"),
                                               {});
    QCOMPARE(result.status, CachedItems::Status::StoreUnusable);
    QVERIFY(result.tabs.empty());
    QVERIFY(result.items.empty());

    {
        QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", "newer-store-check");
        db.setDatabaseName(file);
        QVERIFY(db.open());
        QSqlQuery q(db);
        QVERIFY(q.exec("PRAGMA user_version") && q.next());
        QCOMPARE(q.value(0).toInt(), 999);
        db.close();
    }
    QSqlDatabase::removeDatabase("newer-store-check");
}

namespace {

    // Two cached stash tabs with an item each, so a load reports progress
    // between them.
    SessionIdentity seedTwoStashTabs(const QString &dataDir)
    {
        const SessionIdentity identity = makeTestIdentity("worker-parse-stop", "pc", "Standard");
        poe::StashTab first;
        first.id = "stash00001";
        first.name = "First";
        first.type = "PremiumStash";
        first.index = 0;
        first.items = std::vector<poe::Item>{makeTestWireItemWithId("first-item")};
        poe::StashTab second = first;
        second.id = "stash00002";
        second.name = "Second";
        second.index = 1;
        second.items = std::vector<poe::Item>{makeTestWireItemWithId("second-item")};

        UserStore store(QDir(dataDir), identity.account());
        if (!store.stashes().saveStashList({first, second}, identity.realm(), identity.league())
            || !saveStashFixture(store.stashes(), first, identity.realm(), identity.league())
            || !saveStashFixture(store.stashes(), second, identity.realm(), identity.league())) {
            qFatal("seedTwoStashTabs: could not seed the store");
        }
        return identity;
    }

} // namespace

// A load stopped before it starts returns Stopped and nothing else.
void WorkerParseTest::loadStoppedBeforeItStartsSaysSo()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString dataDir = dir.filePath("data");
    const SessionIdentity identity = seedTwoStashTabs(dataDir);

    std::stop_source stop;
    stop.request_stop();
    const CachedItems result = LoadCachedItems(emptyGameData(),
                                               QDir(dataDir),
                                               identity,
                                               stop.get_token());
    QCOMPARE(result.status, CachedItems::Status::Stopped);
    QVERIFY(result.tabs.empty());
    QVERIFY(result.items.empty());
    QVERIFY(result.tab_id_index.empty());
}

// A load stopped part-way does not hand back the part it had: the result is
// Stopped and empty, never a Complete-looking partial.
void WorkerParseTest::loadStoppedPartWaySaysSo()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString dataDir = dir.filePath("data");
    const SessionIdentity identity = seedTwoStashTabs(dataDir);

    std::stop_source stop;
    int reports = 0;
    const CachedItems result = LoadCachedItems(emptyGameData(),
                                               QDir(dataDir),
                                               identity,
                                               stop.get_token(),
                                               [&](const QString &) {
                                                   ++reports;
                                                   stop.request_stop();
                                               });
    QCOMPARE(reports, 1); // stopped after the first tab, before the second
    QCOMPARE(result.status, CachedItems::Status::Stopped);
    QVERIFY(result.tabs.empty());
    QVERIFY(result.items.empty());
    QVERIFY(result.tab_id_index.empty());
}

namespace {

    // Runs `sql` on the user store file in `dataDir`, through a connection of
    // its own, so a test can break the store the way a load then finds it.
    void alterStore(const QString &dataDir, const QString &account, const QStringList &sql)
    {
        const QString connection = "worker-parse-alter";
        {
            QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", connection);
            db.setDatabaseName(QDir(dataDir).filePath("userstore-" + account + ".db"));
            if (!db.open()) {
                qFatal("alterStore: could not open the store");
            }
            QSqlQuery q(db);
            for (const QString &statement : sql) {
                if (!q.exec(statement)) {
                    qFatal("alterStore: %s failed", qPrintable(statement));
                }
            }
            db.close();
        }
        QSqlDatabase::removeDatabase(connection);
    }

} // namespace

// #295: a store that opens but whose tab list cannot be read is not an empty
// cache. The table is dropped after the store reached the current schema, so
// opening the store does not recreate it and the list query fails.
void WorkerParseTest::unreadableStashListIsNotComplete()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString dataDir = dir.filePath("data");
    const SessionIdentity identity = seedTwoStashTabs(dataDir);
    alterStore(dataDir, identity.account(), {"DROP TABLE stashes"});

    const CachedItems result = LoadCachedItems(emptyGameData(), QDir(dataDir), identity, {});
    QCOMPARE(result.status, CachedItems::Status::Unreadable);
    QVERIFY(result.tabs.empty());
    QVERIFY(result.items.empty());
    QVERIFY(result.tab_id_index.empty());
}

// #295: when the list reads but one listed tab's row cannot, the load is not
// Complete either, and it hands back nothing: a partial load must not pass
// for a complete one. The stashes table is put behind a view whose json_data
// raises an error for the second tab only (abs() of the smallest integer
// overflows), so the list and the first tab read and the second tab's read
// fails while its row is stepped.
void WorkerParseTest::unreadableStashAmongSeveralIsNotComplete()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString dataDir = dir.filePath("data");
    const SessionIdentity identity = seedTwoStashTabs(dataDir);
    alterStore(dataDir,
               identity.account(),
               {"ALTER TABLE stashes RENAME TO stashes_stored",
                "CREATE VIEW stashes AS SELECT id, realm, league, parent, folder, name, type,"
                " stash_index, meta_public, meta_folder, meta_colour, listed_at, json_fetched_at,"
                " CASE WHEN id = 'stash00002' THEN abs(-9223372036854775807 - 1)"
                " ELSE json_data END AS json_data, json_version FROM stashes_stored"});

    int reports = 0;
    const CachedItems result = LoadCachedItems(emptyGameData(),
                                               QDir(dataDir),
                                               identity,
                                               {},
                                               [&](const QString &) { ++reports; });
    QCOMPARE(reports, 1); // the first tab was read; the second was not
    QCOMPARE(result.status, CachedItems::Status::Unreadable);
    QVERIFY(result.tabs.empty());
    QVERIFY(result.items.empty());
    QVERIFY(result.tab_id_index.empty());
}

ACQ_TEST_GUILESS_MAIN(WorkerParseTest)

#include "tst_workerparse.moc"
