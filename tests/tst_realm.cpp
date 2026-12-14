// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include <QTest>

#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QTemporaryDir>

#include <algorithm>
#include <memory>
#include <optional>
#include <variant>
#include <vector>

#include "cacheload.h"
#include "datastore/characterrepo.h"
#include "datastore/stashrepo.h"
#include "datastore/userstore.h"
#include "fakenetwork.h"
#include "gamedata.h"
#include "itemsmanagerworker.h"
#include "poe/poeapiclient.h"
#include "poe/realm.h"
#include "poe/types/character.h"
#include "poe/types/stashtab.h"
#include "refreshoutcome.h"
#include "testfixtures.h"
#include "testsuite.h"
#include "util/json_readers.h"
#include "util/networkmanager.h"

// The realm is the coordinate (ruled in #492): the game is derived from it by
// one function, and a location carries the realm it was read under (#641).
//
// The replies are scenes, which are Path of Exile 1 replies of the realm
// `pc`: no item in them has a `realm` of its own (N43), so the realm a
// location carries here can only be the one its session asked under.
class RealmTest : public QObject
{
    Q_OBJECT

private slots:
    void gameOfARealm_data();
    void gameOfARealm();
    void unknownRealmHasNoGame_data();
    void unknownRealmHasNoGame();

    void refreshMakesLocationsOfTheSessionsRealm_data();
    void refreshMakesLocationsOfTheSessionsRealm();
    void startUpLoadMakesLocationsOfTheSessionsRealm_data();
    void startUpLoadMakesLocationsOfTheSessionsRealm();
};

namespace {

    // The league of the character scene.
    constexpr const char *kLeague = "Standard";

    constexpr const char *kTab = "stash-two-items.json";
    constexpr const char *kMapTab = "stash-map-parent.json";
    constexpr const char *kMapChild = "stash-map-child.json";
    constexpr const char *kCharacter = "character-guardian.json";

    QJsonObject objectOf(const QByteArray &json)
    {
        return QJsonDocument::fromJson(json).object();
    }

    QByteArray bytesOf(const QJsonObject &object)
    {
        return QJsonDocument(object).toJson(QJsonDocument::Compact);
    }

    // The character scene as a session of `realm` is sent it. The scene is a
    // character of `pc` and is read as it is for that realm. For another, its
    // `realm` says the other: the list of a realm names characters of that
    // realm only (N42), and the refresh takes no other.
    QByteArray characterOf(const QString &realm)
    {
        const QByteArray scene = readScene(kCharacter);
        QJsonObject character = objectOf(scene);
        if (character.value("realm").toString() == realm) {
            return scene;
        }
        character.insert("realm", realm);
        return bytesOf(character);
    }

    // What the stash list says of a tab: the tab without its items, and
    // without the children its own reply names (the list names a folder's
    // only, and no scene here is a folder).
    QByteArray stashListOf(const QStringList &scenes)
    {
        QJsonArray stashes;
        for (const QString &scene : scenes) {
            QJsonObject stash = objectOf(readScene(scene));
            stash.remove("items");
            stash.remove("children");
            stashes.append(stash);
        }
        return bytesOf({{"stashes", stashes}});
    }

    // The map tab's reply, naming of its children the one there is a scene
    // of: the refresh asks for every child a reply names.
    QByteArray mapTabNamingOnly(const QString &child_id)
    {
        QJsonObject stash = objectOf(readScene(kMapTab));
        QJsonArray named;
        for (const QJsonValue &child : stash.value("children").toArray()) {
            if (child.toObject().value("id").toString() == child_id) {
                named.append(child);
            }
        }
        stash.insert("children", named);
        return bytesOf(stash);
    }

    // What the character list says of a character: the keys N42 found on
    // every entry, but `current`.
    QByteArray characterListOf(const QByteArray &character)
    {
        const QJsonObject body = objectOf(character);
        const QStringList keys{"id", "name", "realm", "class", "league", "level", "experience"};
        QJsonObject entry;
        for (const QString &key : keys) {
            entry.insert(key, body.value(key));
        }
        return bytesOf({{"characters", QJsonArray{entry}}});
    }

    // A reply with `body` under `key`, the body's bytes untouched.
    QByteArray replyHolding(const char *key, const QByteArray &body)
    {
        return QByteArray("{\"") + key + "\":" + body + "}";
    }

    // The real worker and the real facade over a limiter that sends nothing:
    // it keeps each request it is handed until the test answers it.
    struct RefreshRig
    {
        explicit RefreshRig(const QString &realm)
            : identity(makeTestIdentity("realm-test", realm, kLeague))
            , settings(buyouts.tempDir.filePath("settings.ini"), QSettings::IniFormat)
            , worker(settings, identity, *buyouts.manager, api)
        {
            QObject::connect(&worker,
                             &ItemsManagerWorker::ItemsRefreshed,
                             &worker,
                             [this](const Items &refreshed,
                                    const std::vector<ItemLocation> &listed,
                                    bool) {
                                 items = refreshed;
                                 tabs = listed;
                             });
            QObject::connect(&worker,
                             &ItemsManagerWorker::TabRefreshed,
                             &worker,
                             [this](const ItemLocation &location, const Items &) {
                                 deltas.push_back(location);
                             });
            QObject::connect(&worker,
                             &ItemsManagerWorker::RefreshFinished,
                             &worker,
                             [this](const RefreshOutcome &outcome) { outcomes.push_back(outcome); });
            // The children of a map tab are asked for only if the user says so.
            settings.setValue("get_map_stashes", true);
            // A session with nothing stored.
            worker.Seed(std::make_shared<const GameData>(),
                        CachedItems{.status = CachedItems::Status::Complete});
        }

        ~RefreshRig()
        {
            // A request a failed test left waiting is ended here, and what
            // the worker queued for a later turn of the loop runs, while the
            // worker is there: nothing of it may resume after the worker.
            for (int pass = 0; pass < 20; ++pass) {
                for (size_t i = 0; i < limiter.futureCount(); ++i) {
                    if (limiter.pendingFuture(i).promise) {
                        limiter.reject(i, RateLimit::FetchError::Kind::Canceled);
                    }
                }
                QCoreApplication::processEvents();
                QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
            }
        }

        // Every request the limiter was handed, answered or not: its endpoint
        // label and its address.
        QStringList asked() const
        {
            QStringList requests;
            for (size_t i = 0; i < limiter.futureCount(); ++i) {
                const auto &pending = limiter.pendingFuture(i);
                requests.append(pending.endpoint + " " + pending.request.url().toString());
            }
            return requests;
        }

        // The request waiting for its reply whose address ends in `ending`.
        std::optional<size_t> waiting(const QString &ending) const
        {
            for (size_t i = 0; i < limiter.futureCount(); ++i) {
                const auto &pending = limiter.pendingFuture(i);
                if (pending.promise && pending.request.url().path().endsWith(ending)) {
                    return i;
                }
            }
            return std::nullopt;
        }

        // Answers the request whose address ends in `ending`, once the
        // worker has made it. False if it never did.
        bool answer(const QString &ending, const QByteArray &reply)
        {
            if (!QTest::qWaitFor([&] { return waiting(ending).has_value(); })) {
                return false;
            }
            limiter.resolve(*waiting(ending), reply);
            return true;
        }

        BuyoutManagerFixture buyouts;
        const SessionIdentity identity;
        QSettings settings;
        NetworkManager network;
        FakeRateLimiter limiter{network};
        PoeApiClient api{limiter};
        ItemsManagerWorker worker;

        Items items;
        std::vector<ItemLocation> tabs;
        std::vector<ItemLocation> deltas;
        std::vector<RefreshOutcome> outcomes;
    };

    // The realms of `locations`, each once.
    QStringList realmsOf(const std::vector<ItemLocation> &locations)
    {
        QStringList realms;
        for (const ItemLocation &location : locations) {
            if (!realms.contains(location.realm())) {
                realms.append(location.realm());
            }
        }
        return realms;
    }

    std::vector<ItemLocation> locationsOf(const Items &items)
    {
        std::vector<ItemLocation> locations;
        for (const auto &item : items) {
            locations.push_back(item->location());
        }
        return locations;
    }

    template<typename Predicate>
    bool anyItem(const Items &items, Predicate predicate)
    {
        return std::any_of(items.begin(), items.end(), [&](const std::shared_ptr<Item> &item) {
            return predicate(item->location());
        });
    }

    QString nameOf(std::optional<poe::Game> game)
    {
        if (!game) {
            return "none";
        }
        switch (*game) {
        case poe::Game::PathOfExile1:
            return "Path of Exile 1";
        case poe::Game::PathOfExile2:
            return "Path of Exile 2";
        }
        return "a game this test does not know";
    }

    // Two of the realms a session can have today. The scenes are replies of
    // the first as they are, and of the second with the character's `realm`
    // saying so (characterOf).
    void sessionRealms()
    {
        QTest::addColumn<QString>("realm");
        QTest::newRow("pc") << "pc";
        QTest::newRow("xbox") << "xbox";
    }

} // namespace

void RealmTest::gameOfARealm_data()
{
    QTest::addColumn<QString>("realm");
    QTest::addColumn<QString>("game");

    QTest::newRow("pc") << "pc" << "Path of Exile 1";
    QTest::newRow("sony") << "sony" << "Path of Exile 1";
    QTest::newRow("xbox") << "xbox" << "Path of Exile 1";
    QTest::newRow("poe2") << "poe2" << "Path of Exile 2";
}

void RealmTest::gameOfARealm()
{
    QFETCH(QString, realm);
    QFETCH(QString, game);

    QCOMPARE(nameOf(poe::GameOfRealm(realm)), game);
}

// A realm the table does not name is of neither game: not Path of Exile 1
// because that is what most realms are, and not Path of Exile 2 because its
// name looks like it.
void RealmTest::unknownRealmHasNoGame_data()
{
    QTest::addColumn<QString>("realm");

    QTest::newRow("empty") << "";
    QTest::newRow("another case") << "PC";
    QTest::newRow("another case of poe2") << "PoE2";
    QTest::newRow("a name of the same kind") << "poe3";
    QTest::newRow("a console by another name") << "playstation";
    QTest::newRow("a known realm and more") << "poe2-xbox";
    QTest::newRow("a known realm with a space") << "pc ";
}

void RealmTest::unknownRealmHasNoGame()
{
    QFETCH(QString, realm);

    QCOMPARE(nameOf(poe::GameOfRealm(realm)), QString("none"));
}

void RealmTest::refreshMakesLocationsOfTheSessionsRealm_data()
{
    sessionRealms();
}

// Every location a refresh makes is of the session's realm: the tabs it
// lists, the location each reply's delta carries, and the location of each
// item, whether its tab's own, its tab's parent's (a child of a map tab) or a
// character's, the ones socketed in another and a guardian's included.
void RealmTest::refreshMakesLocationsOfTheSessionsRealm()
{
    QFETCH(QString, realm);

    RefreshRig rig(realm);
    const QByteArray character = characterOf(realm);
    const QString name = objectOf(character).value("name").toString();
    const QString tab_id = objectOf(readScene(kTab)).value("id").toString();
    const QString map_tab_id = objectOf(readScene(kMapTab)).value("id").toString();
    const QString map_child_id = objectOf(readScene(kMapChild)).value("id").toString();

    rig.worker.Update(TabSelection::All);
    QVERIFY(rig.answer("/" + QString(kLeague), stashListOf({kTab, kMapTab})));
    QVERIFY(rig.answer("/character" + QString(realm == "pc" ? "" : "/" + realm),
                       characterListOf(character)));
    QVERIFY(rig.answer("/" + tab_id, replyHolding("stash", readScene(kTab))));
    QVERIFY(rig.answer("/" + map_tab_id, replyHolding("stash", mapTabNamingOnly(map_child_id))));
    QVERIFY(rig.answer("/" + map_tab_id + "/" + map_child_id,
                       replyHolding("stash", readScene(kMapChild))));
    QVERIFY(rig.answer("/" + name, replyHolding("character", character)));
    QTRY_COMPARE(rig.outcomes.size(), size_t(1));
    QVERIFY(std::holds_alternative<CompletedRefresh>(rig.outcomes.front()));
    QCOMPARE(rig.asked().size(), qsizetype(6));

    // Two stash tabs and one character, with their items, and a delta for
    // each of the four replies that are a tab's, a child's or a character's.
    QCOMPARE(rig.tabs.size(), size_t(3));
    QCOMPARE(rig.deltas.size(), size_t(4));
    const auto tab_item = [&](const ItemLocation &location) { return location.id() == tab_id; };
    const auto map_child_item = [&](const ItemLocation &location) {
        return (location.id() == map_tab_id) && (location.fetch_id() == map_child_id);
    };
    const auto socketed_item = [](const ItemLocation &location) { return location.socketed(); };
    const auto guardian_item = [&](const ItemLocation &location) {
        return (location.character() == name)
               && (location.container() == ItemLocation::Container::Guardian);
    };
    QVERIFY(anyItem(rig.items, tab_item));
    QVERIFY(anyItem(rig.items, map_child_item));
    QVERIFY(anyItem(rig.items, socketed_item));
    QVERIFY(anyItem(rig.items, guardian_item));

    QCOMPARE(realmsOf(rig.tabs), QStringList{realm});
    QCOMPARE(realmsOf(rig.deltas), QStringList{realm});
    QCOMPARE(realmsOf(locationsOf(rig.items)), QStringList{realm});
}

void RealmTest::startUpLoadMakesLocationsOfTheSessionsRealm_data()
{
    sessionRealms();
}

// Every location the start-up load makes of the stored replies is of the
// session's realm too: the tabs, and the location of each item, whether its
// tab's own, its tab's parent's (a child of a map tab) or a character's.
void RealmTest::startUpLoadMakesLocationsOfTheSessionsRealm()
{
    QFETCH(QString, realm);

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QDir data_dir(dir.filePath("data"));
    const SessionIdentity identity = makeTestIdentity("realm-test", realm, kLeague);

    const QByteArray character_bytes = characterOf(realm);
    const auto tab = json::readStash(readScene(kTab));
    const auto map_tab = json::readStash(readScene(kMapTab));
    const auto map_child = json::readStash(readScene(kMapChild));
    const auto character = json::readCharacter(character_bytes);
    QVERIFY(tab && map_tab && map_child && character);
    QVERIFY(map_child->parent == map_tab->id);
    {
        // The store as a refresh of this session leaves it: the two lists,
        // and each reply as it arrived, one of them a map tab's child's.
        const auto store = openTestUserStore(data_dir, identity.account());
        StashRepo &stashes = store->stashes();
        QVERIFY(stashes.saveStashList({*tab, *map_tab}, realm, kLeague));
        QVERIFY(stashes.saveStash(*tab, readScene(kTab), realm, kLeague));
        QVERIFY(stashes.saveStash(*map_tab, readScene(kMapTab), realm, kLeague));
        QVERIFY(stashes.saveStash(*map_child, readScene(kMapChild), realm, kLeague));
        QVERIFY(store->characters().saveCharacterList({*character}));
        QVERIFY(store->characters().saveCharacter(*character, character_bytes));
    }

    const CachedItems loaded = LoadCachedItems(emptyGameData(), data_dir, identity, {});
    QCOMPARE(loaded.status, CachedItems::Status::Complete);

    // Two stash tabs and one character, with their items.
    QCOMPARE(loaded.tabs.size(), size_t(3));
    const auto map_child_item = [&](const ItemLocation &location) {
        return (location.id() == map_tab->id) && (location.fetch_id() == map_child->id);
    };
    const auto socketed_item = [](const ItemLocation &location) { return location.socketed(); };
    const auto guardian_item = [&](const ItemLocation &location) {
        return (location.character() == character->name)
               && (location.container() == ItemLocation::Container::Guardian);
    };
    QVERIFY(anyItem(loaded.items, map_child_item));
    QVERIFY(anyItem(loaded.items, socketed_item));
    QVERIFY(anyItem(loaded.items, guardian_item));

    QCOMPARE(realmsOf(loaded.tabs), QStringList{realm});
    QCOMPARE(realmsOf(locationsOf(loaded.items)), QStringList{realm});
}

ACQ_TEST_GUILESS_MAIN(RealmTest)

#include "tst_realm.moc"
