// SPDX-License-Identifier: GPL-3.0-or-later

#include <QTest>

#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>

#include <algorithm>
#include <stop_token>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "cacheload.h"
#include "control/placeselector.h"
#include "datastore/characterrepo.h"
#include "datastore/stashrepo.h"
#include "datastore/userstore.h"
#include "fetchsourcekey.h"
#include "itemlocation.h"
#include "locationinventory.h"
#include "poe/types/character.h"
#include "poe/types/item.h"
#include "poe/types/stashtab.h"
#include "testfixtures.h"
#include "testsuite.h"
#include "util/json_readers.h"

class WorkerParseTest : public QObject
{
    Q_OBJECT

private slots:
    void parsesCachedStashItems();
    void specialChildItemsKeyedByChildFetchId();
    void characterAlongsideSpecialChildLoads();
    void charactersOfOneNameLoadEachTheirOwnItems();
    void newerStoreLoadsNothingAndSaysSo();
    void loadStoppedBeforeItStartsSaysSo();
    void loadStoppedPartWaySaysSo();
    void unreadableStashListIsNotComplete();
    void unreadableTabAfterALoadedOneIsNotComplete();
    void loadReadsPastAnOpenWriteTransaction();
    void loadSaysWhenEachStoredReplyWasFetched();
    void aPlaceFromTheStoreSaysWhatThePlaceFromTheListSaid();
    void aStoredCharactersItemsAreAtThePlaceItsListEntryMade();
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
        const auto store = openTestUserStore(QDir(dataDir), account);
        QVERIFY(store->stashes().saveStashList({stash}, realm, league));
        QVERIFY(saveStashFixture(store->stashes(), stash, realm, league));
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
        const auto store = openTestUserStore(QDir(dataDir), account);
        QVERIFY(store->stashes().saveStashList({parent, child}, realm, league));
        QVERIFY(saveStashFixture(store->stashes(), child, realm, league));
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
        const auto store = openTestUserStore(QDir(dataDir), account);
        QVERIFY(store->stashes().saveStashList({parent, child}, realm, league));
        QVERIFY(saveStashFixture(store->stashes(), child, realm, league));
        QVERIFY(store->characters().saveCharacterList({character}));
        QVERIFY(saveCharacterFixture(store->characters(), character));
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

// #576: two rows can share a character's name and realm (a character deleted
// and its name reused, its row not yet reconciled away); the table's key is
// the id. Each listed character loads the items of its own row, and none is
// loaded twice.
void WorkerParseTest::charactersOfOneNameLoadEachTheirOwnItems()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString account = "worker-parse-account-576";
    const QString dataDir = dir.filePath("data");

    const QByteArray current = readScene("character-wickerman.json");
    const auto current_character = json::readCharacter(current);
    QVERIFY(current_character && current_character->league);
    // The other is a real reply too, under the current one's name and league.
    QJsonObject renamed = QJsonDocument::fromJson(readScene("character-guardian.json")).object();
    renamed.insert("name", current_character->name);
    renamed.insert("league", *current_character->league);
    const QByteArray deleted = QJsonDocument(renamed).toJson(QJsonDocument::Compact);
    const auto deleted_character = json::readCharacter(deleted);
    QVERIFY(deleted_character);
    QVERIFY(deleted_character->id != current_character->id);

    const QString &realm = current_character->realm;
    const QString &league = *current_character->league;
    {
        const auto store = openTestUserStore(QDir(dataDir), account);
        QVERIFY(store->characters().saveCharacterList({*deleted_character, *current_character}));
        QVERIFY(store->characters().saveCharacter(*deleted_character, deleted));
        QVERIFY(store->characters().saveCharacter(*current_character, current));
    }

    const CachedItems result = LoadCachedItems(emptyGameData(),
                                               QDir(dataDir),
                                               makeTestIdentity(account, realm, league),
                                               {});
    QCOMPARE(result.status, CachedItems::Status::Complete);
    QCOMPARE(result.tabs.size(), 2);

    std::unordered_map<QString, int> items_at;
    std::unordered_set<QString> item_ids;
    for (const auto &item : result.items) {
        ++items_at[item->location().id()];
        QVERIFY2(item_ids.insert(item->id()).second,
                 qPrintable("loaded twice: item " + item->id() + " at " + item->location().id()));
    }
    for (const auto &tab : result.tabs) {
        QVERIFY2(items_at[tab.id()] > 0, qPrintable("no items at " + tab.id()));
    }
}

// A store the load's own connection cannot open (here: written by a newer
// build since the session opened it) is a read that failed (#295): an empty
// result marked Unreadable, and the load leaves the file as it was.
void WorkerParseTest::newerStoreLoadsNothingAndSaysSo()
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
    QCOMPARE(result.status, CachedItems::Status::Unreadable);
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

        const auto store = openTestUserStore(QDir(dataDir), identity.account());
        if (!store->stashes().saveStashList({first, second}, identity.realm(), identity.league())
            || !saveStashFixture(store->stashes(), first, identity.realm(), identity.league())
            || !saveStashFixture(store->stashes(), second, identity.realm(), identity.league())) {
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

// #295: when the lists read but one listed tab's row cannot, the load is not
// Complete either, and it hands back nothing, not even the items it had
// already loaded: a partial load must not pass for a complete one. The
// loader reads every stash before any character, so a stash with an item
// is loaded first whatever order the rows come in, and then the
// character's read fails: the characters table is put behind a view whose
// json_data raises an error (abs() of the smallest integer overflows), which
// the list query, not selecting json_data, never evaluates.
void WorkerParseTest::unreadableTabAfterALoadedOneIsNotComplete()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString dataDir = dir.filePath("data");
    const SessionIdentity identity = makeTestIdentity("worker-parse-partial",
                                                      "pc",
                                                      "Worker Parse League");

    poe::StashTab stash;
    stash.id = "stash00001";
    stash.name = "Loaded";
    stash.type = "PremiumStash";
    stash.index = 0;
    stash.items = std::vector<poe::Item>{makeTestWireItemWithId("stash-item")};

    poe::Character character;
    character.id = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";
    character.name = "Unreadable";
    character.realm = identity.realm();
    character.class_ = "Witch";
    character.league = identity.league();
    character.level = 90;
    character.experience = 0;
    character.inventory = std::vector<poe::Item>{makeTestWireItemWithId("character-item")};

    {
        const auto store = openTestUserStore(QDir(dataDir), identity.account());
        QVERIFY(store->stashes().saveStashList({stash}, identity.realm(), identity.league()));
        QVERIFY(saveStashFixture(store->stashes(), stash, identity.realm(), identity.league()));
        QVERIFY(store->characters().saveCharacterList({character}));
        QVERIFY(saveCharacterFixture(store->characters(), character));
    }
    alterStore(dataDir,
               identity.account(),
               {"ALTER TABLE characters RENAME TO characters_stored",
                "CREATE VIEW characters AS SELECT id, name, realm, league, listed_at,"
                " json_fetched_at, abs(-9223372036854775807 - 1) AS json_data, json_version,"
                " class, level, current, ruthless, expired, deleted"
                " FROM characters_stored"});

    QStringList reports;
    const CachedItems result = LoadCachedItems(emptyGameData(),
                                               QDir(dataDir),
                                               identity,
                                               {},
                                               [&](const QString &line) { reports.append(line); });
    // The stash was loaded; the character was listed but not read.
    QCOMPARE(reports.size(), 1);
    QVERIFY2(reports.front().contains("stash"), qPrintable(reports.front()));
    QCOMPARE(result.status, CachedItems::Status::Unreadable);
    QVERIFY(result.tabs.empty());
    QVERIFY(result.items.empty());
    QVERIFY(result.tab_id_index.empty());
}

// #295: the cache load only reads. While the session's store holds a write
// transaction open (a price being saved, a refresh writing a tab), the load
// reads the committed snapshot at once: it takes no write lock, so it does
// not wait out the busy timeout behind the writer.
void WorkerParseTest::loadReadsPastAnOpenWriteTransaction()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString account = "worker-parse-account-writer";
    const QString realm = "pc";
    const QString league = "Worker Parse League";
    const QString dataDir = dir.filePath("data");

    poe::StashTab stash;
    stash.id = "stash00001";
    stash.name = "Committed Name";
    stash.type = "PremiumStash";
    stash.index = 0;
    stash.items = std::vector<poe::Item>{makeTestWireItemWithId("worker-parse-writer-item")};

    // The session's store, open for the whole test, as during a session.
    const auto session = openTestUserStore(QDir(dataDir), account);
    QVERIFY(session->stashes().saveStashList({stash}, realm, league));
    QVERIFY(saveStashFixture(session->stashes(), stash, realm, league));

    const QString connection = "worker-parse-writer";
    {
        QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", connection);
        db.setDatabaseName(QDir(dataDir).filePath("userstore-" + account + ".db"));
        QVERIFY(db.open());
        QSqlQuery q(db);
        QVERIFY(q.exec("BEGIN IMMEDIATE"));
        QVERIFY(q.exec("UPDATE stashes SET name = 'Uncommitted Name'"));

        QElapsedTimer timer;
        timer.start();
        const CachedItems result = LoadCachedItems(emptyGameData(),
                                                   QDir(dataDir),
                                                   makeTestIdentity(account, realm, league),
                                                   {});
        const qint64 waited = timer.elapsed();

        QVERIFY(q.exec("ROLLBACK"));
        q.finish();
        db.close();

        QVERIFY2(waited < 2000, qPrintable(QString::number(waited) + " ms"));
        QCOMPARE(result.status, CachedItems::Status::Complete);
        QCOMPARE(result.tabs.size(), size_t(1));
        QCOMPARE(result.tabs[0].tab_label(), QString("Committed Name"));
        QCOMPARE(result.items.size(), size_t(1));
    }
    QSqlDatabase::removeDatabase(connection);
}

// #653: the load says when each stored reply was fetched, by the source its
// items are keyed by, so that the worker can tell which of two replies
// holding one item is the later. The store writes the time as Qt's driver
// spells a QDateTime; this is the test that it reads back as that time. A
// source whose row has no time, or text that is not one, is left out, and
// its items load all the same.
void WorkerParseTest::loadSaysWhenEachStoredReplyWasFetched()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString account = "worker-parse-fetched-at";
    const QString realm = "pc";
    const QString league = "Standard";
    const QString dataDir = dir.filePath("data");

    const auto tab = json::readStash(readScene("stash-two-items.json"));
    const auto parent = json::readStash(readScene("stash-map-parent.json"));
    const auto child = json::readStash(readScene("stash-map-child.json"));
    auto character = json::readCharacter(readScene("character-guardian.json"));
    QVERIFY(tab && parent && child && child->parent && character);
    character->realm = realm;
    character->league = league;
    poe::StashTab listed_tab = *tab;
    listed_tab.items.reset();
    poe::StashTab listed_parent = *parent;
    listed_parent.items.reset();
    listed_parent.children.reset();

    // A second either side of the saves: the store keeps milliseconds.
    const QDateTime before = QDateTime::currentDateTime().addSecs(-1);
    {
        const auto store = openTestUserStore(QDir(dataDir), account);
        QVERIFY(store->stashes().saveStashList({listed_tab, listed_parent}, realm, league));
        QVERIFY(saveStashFixture(store->stashes(), *tab, realm, league));
        QVERIFY(saveStashFixture(store->stashes(), *child, realm, league));
        QVERIFY(store->characters().saveCharacterList({*character}));
        QVERIFY(saveCharacterFixture(store->characters(), *character));
    }
    const QDateTime after = QDateTime::currentDateTime().addSecs(1);

    const FetchSourceKey tab_source{ItemLocationType::STASH, tab->id};
    const FetchSourceKey child_source{ItemLocationType::STASH, child->id};
    const FetchSourceKey character_source{ItemLocationType::CHARACTER, character->id};
    const SessionIdentity identity = makeTestIdentity(account, realm, league);
    {
        const CachedItems result = LoadCachedItems(emptyGameData(), QDir(dataDir), identity, {});
        QCOMPARE(result.status, CachedItems::Status::Complete);
        // The tab, the child of the map tab and the character. The map tab
        // itself is listed and was never fetched.
        QCOMPARE(result.fetched_at.size(), size_t(3));
        for (const FetchSourceKey &source : {tab_source, child_source, character_source}) {
            const auto fetched = result.fetched_at.find(source);
            QVERIFY2(fetched != result.fetched_at.end(), qPrintable(source.fetch_id));
            QVERIFY(fetched->second.isValid());
            QVERIFY2((before <= fetched->second) && (fetched->second <= after),
                     qPrintable(fetched->second.toString(Qt::ISODateWithMs)));
        }
    }

    // A row that does not say when, and one whose text is not a time.
    const QString file = QDir(dataDir).filePath("userstore-" + account + ".db");
    QVERIFY(runOnSqliteFile(file,
                            {QString("UPDATE stashes SET json_fetched_at = NULL WHERE id = '%1'")
                                 .arg(tab->id),
                             QString("UPDATE stashes SET json_fetched_at = 'yesterday'"
                                     " WHERE id = '%1'")
                                 .arg(child->id)}));
    {
        const CachedItems result = LoadCachedItems(emptyGameData(), QDir(dataDir), identity, {});
        QCOMPARE(result.status, CachedItems::Status::Complete);
        QCOMPARE(result.fetched_at.size(), size_t(1));
        QVERIFY(result.fetched_at.contains(character_source));
        const auto held = [&result](const FetchSourceKey &source) {
            return std::count_if(result.items.begin(), result.items.end(), [&](const auto &item) {
                return FetchSourceKey::ForLocation(item->location()) == source;
            });
        };
        QVERIFY(held(tab_source) > 0);
        QVERIFY(held(child_source) > 0);
    }
}

namespace {

    // The rows the local control answers of `places`, one line each, by id:
    // what is said of each place, of which the lists' part is the place's
    // own. The rest, which a session knows, is the same for every place.
    QStringList rowsOf(const std::vector<ItemLocation> &places)
    {
        LocationInventory inventory;
        inventory.ResetTo(places);
        const PlaceFacts facts{.inventory = inventory,
                               .checked = [](const ItemLocation &) { return false; },
                               .locked = [](const ItemLocation &) { return false; },
                               .items = [](const ItemLocation &) { return 0; },
                               .fetched = [](const ItemLocation &) { return QDateTime(); }};
        QStringList rows;
        for (const ItemLocation &place : places) {
            rows << QString::fromUtf8(
                QJsonDocument(PlaceRow(place, facts)).toJson(QJsonDocument::Compact));
        }
        rows.sort();
        return rows;
    }

} // namespace

// #985: a place made at a start, from the stored list, says what the place
// made from the list's reply said: of a stash tab whether it is public and
// its colour as the game sent it, of a character its class, its level and
// the four flags. The lists are read as the refresh reads a reply, stored as
// it stores them, and loaded as a start loads them.
//
// The stash list is made of the replies of four tabs without their items,
// which is what a list holds of a tab; two of them have their `metadata`
// written here, for what no captured tab has: a colour of four digits, and
// none. The character list is the one a Path of Exile 2 account was sent,
// with flags put on two of its entries that no captured reply has there.
void WorkerParseTest::aPlaceFromTheStoreSaysWhatThePlaceFromTheListSaid()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString dataDir = dir.filePath("data");

    // The stash tabs, of a session of Path of Exile 1.
    {
        QJsonArray entries;
        for (const char *scene : {"stash-priced-by-name-public.json", "stash-two-items.json"}) {
            QJsonObject entry = QJsonDocument::fromJson(readScene(scene)).object();
            entry.remove("items");
            entries.append(entry);
        }
        // Two more tabs, of which only the `metadata` is not as it was sent:
        // an old tab's colour of four digits, and a tab with none.
        QJsonObject old_tab = QJsonDocument::fromJson(readScene("stash-one-belt.json")).object();
        old_tab.remove("items");
        old_tab["metadata"] = QJsonObject{{"colour", "ff00"}};
        entries.append(old_tab);
        QJsonObject plain = QJsonDocument::fromJson(readScene("stash-one-helmet.json")).object();
        plain.remove("items");
        plain["metadata"] = QJsonObject{};
        entries.append(plain);
        const auto listed = json::readStashListWrapper(
            QJsonDocument(QJsonObject{{"stashes", entries}}).toJson(QJsonDocument::Compact));
        QVERIFY(listed.has_value());
        QCOMPARE(listed->stashes.size(), size_t(4));

        const SessionIdentity identity = makeTestIdentity("worker-parse-places", "pc", "Standard");
        {
            const auto store = openTestUserStore(QDir(dataDir), identity);
            QVERIFY(store->stashes().saveStashList(listed->stashes,
                                                   identity.realm(),
                                                   identity.league()));
        }
        std::vector<ItemLocation> from_the_list;
        for (const poe::StashTab &stash : listed->stashes) {
            from_the_list.push_back(ItemLocation(stash, identity.realm()));
        }
        const CachedItems loaded = LoadCachedItems(emptyGameData(), QDir(dataDir), identity, {});
        QCOMPARE(loaded.status, CachedItems::Status::Complete);
        const QStringList rows = rowsOf(loaded.tabs);
        QCOMPARE(rows, rowsOf(from_the_list));
        // clang-format off
        QCOMPARE(rows, (QStringList{
            R"({"checked":false,"colour":"638000","id":"12f94873f1","index":22,"items":0,"kind":"stash","locked":false,"name":"~price 20 chaos","public":true,"type":"PremiumStash"})",
            R"({"checked":false,"colour":"638000","id":"334e2297b2","index":15,"items":0,"kind":"stash","locked":false,"name":"KB/CF Champ","public":false,"type":"PremiumStash"})",
            R"j({"checked":false,"colour":"ff00","id":"2778d557c8","index":25,"items":0,"kind":"stash","locked":false,"name":"Special Gear (Remove-only)","public":false,"type":"PremiumStash"})j",
            R"j({"checked":false,"id":"f5625b2bc9","index":26,"items":0,"kind":"stash","locked":false,"name":"3.28 KF Totems (Remove-only)","public":false,"type":"PremiumStash"})j",
        }));
        // clang-format on
    }

    // The characters, of a session of Path of Exile 2 in one of the list's
    // two leagues.
    {
        QJsonObject reply = QJsonDocument::fromJson(readScene("poe2-characters-two-leagues.json"))
                                .object();
        QJsonArray entries = reply["characters"].toArray();
        // Only the flags are not as they were sent. One character of this
        // league gets the three the reply has of none, as the game sends
        // them.
        QJsonObject gone = entries[5].toObject();
        gone["ruthless"] = true;
        gone["expired"] = true;
        gone["deleted"] = true;
        entries[5] = gone;
        // The one character the reply marks as current is of the other
        // league: the mark is put on one of this league likewise.
        QJsonObject current = entries[1].toObject();
        current["current"] = true;
        entries[1] = current;
        reply["characters"] = entries;
        const auto listed = json::readCharacterListWrapper(
            QJsonDocument(reply).toJson(QJsonDocument::Compact));
        QVERIFY(listed.has_value());

        const SessionIdentity identity = makeTestIdentity("worker-parse-places",
                                                          "poe2",
                                                          "Early Access");
        {
            const auto store = openTestUserStore(QDir(dataDir), identity);
            QVERIFY(store->characters().saveCharacterList(listed->characters));
        }
        std::vector<ItemLocation> from_the_list;
        for (const poe::Character &character : listed->characters) {
            if (character.league == identity.league()) {
                from_the_list.push_back(ItemLocation(character, identity.realm()));
            }
        }
        QCOMPARE(from_the_list.size(), size_t(6));
        const CachedItems loaded = LoadCachedItems(emptyGameData(), QDir(dataDir), identity, {});
        QCOMPARE(loaded.status, CachedItems::Status::Complete);
        const QStringList rows = rowsOf(loaded.tabs);
        QCOMPARE(rows, rowsOf(from_the_list));
        const auto row = [&rows](const QString &name) {
            const QStringList found = rows.filter(QString(R"("name":"%1")").arg(name));
            return (found.size() == 1) ? found.front() : found.join(" AND ");
        };
        // clang-format off
        QCOMPARE(row("ExampleCharacter2"),
                 R"({"checked":false,"class":"Witch","current":true,"deleted":false,"expired":false,"id":"146780d0d096e4c431f20ce957fe28df0ab72034f2143e9c92423155ea073232","items":0,"kind":"character","level":15,"locked":false,"name":"ExampleCharacter2","ruthless":false})");
        QCOMPARE(row("ExampleCharacter7"),
                 R"({"checked":false,"class":"Warrior","current":false,"deleted":false,"expired":false,"id":"ce28eacdc6b96208c22a868f3c6552a219ad91332db995e55dc83bc68974f896","items":0,"kind":"character","level":4,"locked":false,"name":"ExampleCharacter7","ruthless":false})");
        QCOMPARE(row("ExampleCharacter6"),
                 R"({"checked":false,"class":"Ranger","current":false,"deleted":true,"expired":true,"id":"6239f68bd4ad26722a5c06bf454018214386143d2d706fbacb3311d2733d692e","items":0,"kind":"character","level":5,"locked":false,"name":"ExampleCharacter6","ruthless":true})");
        // clang-format on
    }
}

// #985: at a start a character's items are at the place its list entry
// made, as they are in a refresh, where a character is fetched for the place
// the list gave it. So what the list says of the character, the flag the
// window marks it by among it, is said by its items' location as by its row,
// and is not read a second time from the character's own reply, which was
// fetched at another moment. The reply is a Path of Exile 2 character's, and
// its list entry is the one the list has for it, with `deleted` as the game
// sends it.
void WorkerParseTest::aStoredCharactersItemsAreAtThePlaceItsListEntryMade()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString dataDir = dir.filePath("data");
    const SessionIdentity identity = makeTestIdentity("worker-parse-listed", "poe2", "Early Access");

    const QByteArray reply = readScene("poe2-character-level-one.json");
    const auto character = json::readCharacter(reply);
    QVERIFY(character.has_value());
    QVERIFY(!character->deleted);
    QJsonArray entries;
    for (const QJsonValue listed :
         QJsonDocument::fromJson(readScene("poe2-characters-two-leagues.json"))["characters"]
             .toArray()) {
        QJsonObject entry = listed.toObject();
        if (entry["id"].toString() == character->id) {
            entry["deleted"] = true;
            entries.append(entry);
        }
    }
    QCOMPARE(entries.size(), 1);
    const auto list = json::readCharacterListWrapper(
        QJsonDocument(QJsonObject{{"characters", entries}}).toJson(QJsonDocument::Compact));
    QVERIFY(list.has_value());
    {
        const auto store = openTestUserStore(QDir(dataDir), identity);
        QVERIFY(store->characters().saveCharacterList(list->characters));
        QVERIFY(store->characters().saveCharacter(*character, reply));
    }

    const CachedItems loaded = LoadCachedItems(emptyGameData(), QDir(dataDir), identity, {});
    QCOMPARE(loaded.status, CachedItems::Status::Complete);
    QCOMPARE(loaded.tabs.size(), size_t(1));
    const QString header = character->name + " (deleted)";
    QCOMPARE(loaded.tabs[0].GetHeader(), header);
    QVERIFY(!loaded.items.empty());
    for (const auto &item : loaded.items) {
        QCOMPARE(item->location().GetHeader(), header);
        QCOMPARE(item->location().id(), character->id);
        QCOMPARE(item->location().fetch_id(), character->id);
    }
}

ACQ_TEST_GUILESS_MAIN(WorkerParseTest)

#include "tst_workerparse.moc"
