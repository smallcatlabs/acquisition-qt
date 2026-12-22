// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <memory>
#include <optional>

#include <QDir>
#include <QSqlDatabase>
#include <QTemporaryDir>

#include "applybuyout.h"
#include "buyoutmanager.h"
#include "datastore/buyoutrepo.h"
#include "datastore/characterrepo.h"
#include "datastore/leaguesettings.h"
#include "datastore/sqlitedatastore.h"
#include "datastore/stashrepo.h"
#include "item.h"
#include "poe/types/character.h"
#include "poe/types/item.h"
#include "poe/types/stashtab.h"
#include "sessionidentity.h"
#include "util/json_writers.h"

class GameData;
struct OAuthToken;
class UserStore;

// The fixtures every suite shares. They are compiled once, into the test
// support library (testfixtures.cpp, acq_testsupport_core); this header
// declares them and includes no JSON library (#476).

// A session identity for a test; every field must be non-empty.
SessionIdentity makeTestIdentity(const QString &account,
                                 const QString &realm,
                                 const QString &league);

// The user store in `dir` for `account`, opened as the application opens it.
// A store that does not open stops the test program (qFatal) with the
// reason: a test that means to see a store refused calls UserStore::open.
std::unique_ptr<UserStore> openTestUserStore(const QDir &dir, const QString &account);

// What an SQLite file holds, as text, read through a connection of its own:
// its journal mode, user_version, schema (sqlite_master) and every row of
// every table, in a stable order. Two files hold the same content exactly
// when their dumps are equal, whatever SQLite's housekeeping did to the
// bytes. A file that cannot be read gives one line saying so.
QStringList dumpSqliteContent(const QString &path);

// What a per-league settings file stores, as SQL literals (quote()), so a
// NULL, an empty text and a blob are told apart: one line per key,
// "key=value", in key order, then one line per history entry,
// "currency=value", oldest first (its timestamp, the clock's, left out).
QStringList dumpStoredSettings(const QString &path);

// Runs `statements` on the SQLite file at `path`, in order, through a
// connection of its own that is closed before it returns: a trigger that
// makes a write fail, a table hidden so a read fails. False, with a
// warning, at the first that fails.
bool runOnSqliteFile(const QString &path, const QStringList &statements);

// A store whose keys a test reads and writes by name, to set up what the
// application finds and to check what it saved: a global file, or a
// per-league settings file as the release before LeagueSettings wrote it.
// The application itself reaches a key only through DataStore::ReplaceOnly
// or LeagueSettings (#458, #295).
class TestDataStore : public SqliteDataStore
{
public:
    using DataStore::Get;
    using DataStore::Set;
    using SqliteDataStore::SqliteDataStore;
    bool Set(const QString &key, const QString &value) { return Write(key, value); }
    QString Get(const QString &key, const QString &default_value = "")
    {
        const ReadResult value = Read(key);
        return (value && value->has_value()) ? **value : default_value;
    }
};

// A manager over an in-memory buyout store, with the league settings of
// `identity` in a temporary directory: `leagueSettings`, which the
// application's types are given, and `data`, a test's own reads and writes of
// the same file by key.
class BuyoutManagerFixture
{
public:
    BuyoutManagerFixture();
    ~BuyoutManagerFixture();

    // The per-league settings file.
    QString settingsPath() const;
    // The settings opened again, as the next session reads them; a failed
    // open stops the test program (qFatal).
    std::unique_ptr<LeagueSettings> openSettings() const;

    const SessionIdentity identity = makeTestIdentity("someone", "pc", "Standard");
    QTemporaryDir tempDir;
    QString connectionName;
    std::unique_ptr<TestDataStore> data;
    std::unique_ptr<LeagueSettings> leagueSettings;
    std::optional<QSqlDatabase> db;
    std::unique_ptr<BuyoutRepo> repo;
    std::unique_ptr<BuyoutManager> manager;
};

// The repos store the exact wire bytes a fetch received (F62). Tests seed
// them from typed fixtures instead, serializing the fixture where a real
// reply's bytes would flow — re-serialization is harmless in tests; it is
// the production cache that must be faithful.
bool saveStashFixture(StashRepo &repo,
                      const poe::StashTab &stash,
                      const QString &realm,
                      const QString &league);

bool saveCharacterFixture(CharacterRepo &repo, const poe::Character &character);

ItemLocation makeTestStashLocation(const QString &id = "stash00001",
                                   const QString &name = "Test Tab",
                                   unsigned index = 0);

// The wire item read from the JSON of one item, as the API sends it; a JSON
// the reader refuses ends the test run.
poe::Item makeTestWireItem(const char *json);

// A one-cell wire item with this id.
poe::Item makeTestWireItemWithId(const char *id);

// No game data: no categories, no mod names. What the item helpers below
// build from unless a test passes its own (GameData::Build).
const GameData &emptyGameData();

// The bytes of a scene: a real reply that tests assert on, from
// tests/fixtures/scenes, whose README.md says what each one holds. A test
// that needs a particular reply gets it here. The files of the sample in
// tests/fixtures/payloads are added, refreshed and retired, so no test
// names one of them (the payloads_boundary test).
QByteArray readScene(const QString &name);

// One stash scene: its tab, its items as the
// reply sent them, and those items built against `game_data` in the tab.
// `id` and `name`, when given, replace the reply's own.
struct SceneTab
{
    ItemLocation location;
    std::vector<poe::Item> wire;
    Items items;
};
SceneTab readSceneTab(const QString &file,
                      const GameData &game_data,
                      const QString &id = {},
                      const QString &name = {});

// The one item of a character scene with this type line, built against
// `game_data` as a refresh builds it. A scene with none of it, or several,
// ends the test run.
std::shared_ptr<Item> readSceneItem(const QString &file,
                                    const QString &type_line,
                                    const GameData &game_data = emptyGameData());

// An item built from the JSON of one item, as the API sends it.
Item makeTestItem(const char *json, const ItemLocation &loc);
Item makeTestItem(const GameData &gameData, const char *json, const ItemLocation &loc);

// A one-cell item with this id, in makeTestStashLocation().
Item makeTestItem(const char *id);

// A token as the global store holds it under "oauth_token".
QString serializeTestToken(const OAuthToken &token);

Buyout makeChaosBuyout(double value);
// A whole price entered in the price editor: a buyout of `value` chaos.
PriceEdit makeChaosEdit(double value);
