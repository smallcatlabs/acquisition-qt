// SPDX-License-Identifier: GPL-3.0-or-later

#include "testfixtures.h"

#include <string_view>

#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSqlError>
#include <QSqlQuery>
#include <QSqlRecord>
#include <QTest>
#include <QUuid>

#include "datastore/userstore.h"
#include "gamedata.h"
#include "itemsfromwire.h"
#include "util/json_glaze.h"
#include "util/json_readers.h"
#include "util/json_writers.h"
#include "util/oauthtoken.h"

// A session identity for a test; every field must be non-empty.
SessionIdentity makeTestIdentity(const QString &account, const QString &realm, const QString &league)
{
    auto identity = SessionIdentity::Make(account, realm, league);
    if (!identity) {
        qFatal("makeTestIdentity: every field of a session identity must be set");
    }
    return *identity;
}

std::unique_ptr<UserStore> openTestUserStore(const QDir &dir, const QString &account)
{
    auto store = UserStore::open(dir, account);
    if (!store) {
        qFatal("openTestUserStore: %s", qPrintable(store.error().message()));
    }
    return std::move(*store);
}

QStringList dumpSqliteContent(const QString &path)
{
    const QString connection = "dump-" + QUuid::createUuid().toString(QUuid::WithoutBraces);
    QStringList lines;
    {
        QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", connection);
        db.setDatabaseName(path);
        if (!db.open()) {
            lines << "(cannot open: " + db.lastError().text() + ")";
        } else {
            QSqlQuery q(db);
            const auto scalar = [&q](const QString &sql) {
                return (q.exec(sql) && q.next()) ? q.value(0).toString()
                                                 : "(error: " + q.lastError().text() + ")";
            };
            lines << "journal_mode " + scalar("PRAGMA journal_mode");
            lines << "user_version " + scalar("PRAGMA user_version");
            QStringList tables;
            if (q.exec("SELECT type, name, tbl_name, sql FROM sqlite_master ORDER BY type, name")) {
                while (q.next()) {
                    lines << QString("schema %1 %2 %3: %4")
                                 .arg(q.value(0).toString(),
                                      q.value(1).toString(),
                                      q.value(2).toString(),
                                      q.value(3).toString());
                    if (q.value(0).toString() == "table") {
                        tables << q.value(1).toString();
                    }
                }
            } else {
                lines << "(schema error: " + q.lastError().text() + ")";
            }
            for (const QString &table : tables) {
                QStringList rows;
                if (q.exec("SELECT * FROM \"" + table + "\"")) {
                    while (q.next()) {
                        QStringList values;
                        for (int i = 0; i < q.record().count(); ++i) {
                            values << q.value(i).toString();
                        }
                        rows << "row " + table + ": " + values.join('|');
                    }
                } else {
                    rows << "(rows error in " + table + ": " + q.lastError().text() + ")";
                }
                rows.sort();
                lines << rows;
            }
            q.finish();
            db.close();
        }
    }
    QSqlDatabase::removeDatabase(connection);
    return lines;
}

QStringList dumpStoredSettings(const QString &path)
{
    const QString connection = "settings-" + QUuid::createUuid().toString(QUuid::WithoutBraces);
    QStringList lines;
    {
        QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", connection);
        db.setDatabaseName(path);
        if (!db.open()) {
            lines << "(cannot open: " + db.lastError().text() + ")";
        } else {
            QSqlQuery q(db);
            if (q.exec("SELECT key || '=' || quote(value) FROM data ORDER BY key")) {
                while (q.next()) {
                    lines << q.value(0).toString();
                }
            } else {
                lines << "(data error: " + q.lastError().text() + ")";
            }
            if (q.exec("SELECT 'currency=' || quote(value) FROM currency ORDER BY timestamp")) {
                while (q.next()) {
                    lines << q.value(0).toString();
                }
            } else {
                lines << "(currency error: " + q.lastError().text() + ")";
            }
            q.finish();
            db.close();
        }
    }
    QSqlDatabase::removeDatabase(connection);
    return lines;
}

bool runOnSqliteFile(const QString &path, const QStringList &statements)
{
    const QString connection = "run-" + QUuid::createUuid().toString(QUuid::WithoutBraces);
    bool ran = true;
    {
        QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", connection);
        db.setDatabaseName(path);
        if (!db.open()) {
            qWarning("runOnSqliteFile: cannot open %s: %s",
                     qPrintable(path),
                     qPrintable(db.lastError().text()));
            ran = false;
        } else {
            QSqlQuery q(db);
            for (const QString &sql : statements) {
                if (!q.exec(sql)) {
                    qWarning("runOnSqliteFile: %s: %s",
                             qPrintable(sql),
                             qPrintable(q.lastError().text()));
                    ran = false;
                    break;
                }
            }
            q.finish();
            db.close();
        }
    }
    QSqlDatabase::removeDatabase(connection);
    return ran;
}

BuyoutManagerFixture::BuyoutManagerFixture()
    : connectionName("buyout-test-" + QUuid::createUuid().toString(QUuid::WithoutBraces))
{
    data = std::make_unique<TestDataStore>(settingsPath());
    leagueSettings = openSettings();

    db.emplace(QSqlDatabase::addDatabase("QSQLITE", connectionName));
    db->setDatabaseName(":memory:");
    if (!db->open()) {
        qFatal("Failed to open test QSQLITE database: %s", qPrintable(db->lastError().text()));
    }

    repo = std::make_unique<BuyoutRepo>(*db);
    if (!repo->ensureSchema()) {
        qFatal("Failed to create test buyout schema");
    }

    manager = std::make_unique<BuyoutManager>(*leagueSettings, *repo);
}

QString BuyoutManagerFixture::settingsPath() const
{
    return QDir(tempDir.path())
        .filePath(SqliteDataStore::MakeFilename(identity.account(), identity.league()));
}

std::unique_ptr<LeagueSettings> BuyoutManagerFixture::openSettings() const
{
    auto settings = LeagueSettings::open(QDir(tempDir.path()), identity);
    if (!settings) {
        qFatal("BuyoutManagerFixture: %s", qPrintable(settings.error().message()));
    }
    return std::move(*settings);
}

BuyoutManagerFixture::~BuyoutManagerFixture()
{
    manager.reset();
    repo.reset();
    db->close();
    db.reset();
    QSqlDatabase::removeDatabase(connectionName);
    leagueSettings.reset();
    data.reset();
}

// The repos store the exact wire bytes a fetch received (F62). Tests seed
// them from typed fixtures instead, serializing the fixture where a real
// reply's bytes would flow — re-serialization is harmless in tests; it is
// the production cache that must be faithful.
bool saveStashFixture(StashRepo &repo,
                      const poe::StashTab &stash,
                      const QString &realm,
                      const QString &league)
{
    return repo.saveStash(stash, json::writeStash(stash), realm, league);
}

bool saveCharacterFixture(CharacterRepo &repo, const poe::Character &character)
{
    return repo.saveCharacter(character, json::writeCharacter(character));
}

ItemLocation makeTestStashLocation(const QString &id, const QString &name, unsigned index)
{
    poe::StashTab stash;
    stash.id = id;
    stash.name = name;
    stash.type = "PremiumStash";
    stash.index = index;
    return ItemLocation(stash);
}

poe::Item makeTestWireItem(const char *json)
{
    const std::string_view input(json);
    auto item = glz::read_json<poe::Item>(input);
    if (!item) {
        qFatal("makeTestWireItem: could not parse the test item json: %s",
               glz::format_error(item.error(), input).c_str());
    }
    return *item;
}

poe::Item makeTestWireItemWithId(const char *id)
{
    const QByteArray json = QString(R"({
        "verified": true,
        "w": 1,
        "h": 1,
        "icon": "https://web.poecdn.com/image/test.png",
        "id": "%1",
        "name": "",
        "typeLine": "Test Item",
        "baseType": "Test Item",
        "identified": true,
        "ilvl": 1,
        "x": 0,
        "y": 0
    })")
                                .arg(id)
                                .toUtf8();
    return makeTestWireItem(json.constData());
}

const GameData &emptyGameData()
{
    static const GameData empty;
    return empty;
}

Item makeTestItem(const char *json, const ItemLocation &loc)
{
    return makeTestItem(emptyGameData(), json, loc);
}

Item makeTestItem(const GameData &gameData, const char *json, const ItemLocation &loc)
{
    return Item(gameData, makeTestWireItem(json), loc);
}

Item makeTestItem(const char *id)
{
    return Item(emptyGameData(), makeTestWireItemWithId(id), makeTestStashLocation());
}

QString serializeTestToken(const OAuthToken &token)
{
    std::string serialized;
    if (glz::write_json(token, serialized)) {
        qFatal("serializeTestToken: cannot serialize the token");
    }
    return QString::fromStdString(serialized);
}

Buyout makeChaosBuyout(double value)
{
    return Buyout(value,
                  Buyout::BUYOUT_TYPE_BUYOUT,
                  Currency::CURRENCY_CHAOS_ORB,
                  QDateTime::fromSecsSinceEpoch(1));
}

PriceEdit makeChaosEdit(double value)
{
    return PriceEdit{.type = Buyout::BUYOUT_TYPE_BUYOUT,
                     .currency = Currency(Currency::CURRENCY_CHAOS_ORB),
                     .amount = value};
}

QByteArray readScene(const QString &name)
{
    QFile scene(QFINDTESTDATA("fixtures/scenes/" + name));
    if (!scene.open(QIODevice::ReadOnly)) {
        qFatal("readScene: cannot read %s", qPrintable(name));
    }
    return scene.readAll();
}

SceneTab readSceneTab(const QString &file,
                      const GameData &game_data,
                      const QString &id,
                      const QString &name)
{
    QByteArray reply = readScene(file);
    if (!id.isEmpty() || !name.isEmpty()) {
        QJsonObject stash = QJsonDocument::fromJson(reply).object();
        if (!id.isEmpty()) {
            stash.insert("id", id);
        }
        if (!name.isEmpty()) {
            stash.insert("name", name);
        }
        reply = QJsonDocument(stash).toJson(QJsonDocument::Compact);
    }
    const auto stash = json::readStash(reply);
    if (!stash) {
        qFatal("readSceneTab: %s does not read as a stash", qPrintable(file));
    }
    SceneTab tab{ItemLocation(*stash), {}, {}};
    if (stash->items) {
        tab.wire = *stash->items;
        for (const poe::Item &item : tab.wire) {
            tab.items.push_back(std::make_shared<Item>(game_data, item, tab.location));
        }
    }
    return tab;
}

std::shared_ptr<Item> readSceneItem(const QString &file,
                                    const QString &type_line,
                                    const GameData &game_data)
{
    const auto character = json::readCharacter(readScene(file));
    if (!character) {
        qFatal("readSceneItem: %s does not read as a character", qPrintable(file));
    }
    Items items;
    AppendWireItems(game_data, *character, ItemLocation(*character), items);
    std::erase_if(items, [&type_line](const auto &item) { return item->typeLine() != type_line; });
    if (items.size() != 1) {
        qFatal("readSceneItem: %s has %zu items '%s'",
               qPrintable(file),
               items.size(),
               qPrintable(type_line));
    }
    return items.front();
}
