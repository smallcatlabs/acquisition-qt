// SPDX-License-Identifier: GPL-3.0-or-later

#include "testfixtures.h"

#include <string>

#include <QCoreApplication>
#include <QEvent>
#include <QFile>
#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSqlError>
#include <QSqlQuery>
#include <QSqlRecord>
#include <QTemporaryDir>
#include <QTest>
#include <QUuid>

#include "datastore/userstore.h"
#include "gamedata.h"
#include "itemsfromwire.h"
#include "strictread.h"
#include "util/json_glaze.h"
#include "util/json_readers.h"
#include "util/json_writers.h"
#include "util/oauthtoken.h"

namespace {

    // Counts the events delivered in the application's thread.
    class DeliveredEvents : public QObject
    {
    public:
        bool eventFilter(QObject *, QEvent *) override
        {
            ++count;
            return false;
        }
        int count{0};
    };

} // namespace

void settleEvents()
{
    // What the event dispatcher returns cannot be the test: where Qt runs on
    // its own Unix dispatcher (macOS here), a turn that only delivered posted
    // events returns false, with what those posted still waiting.
    DeliveredEvents delivered;
    QCoreApplication::instance()->installEventFilter(&delivered);
    for (int turn = 0; turn < 10000; ++turn) {
        delivered.count = 0;
        QCoreApplication::processEvents();
        // As QTest::qWait does: nothing else delivers these to a test, which
        // runs outside any event loop.
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        if (delivered.count == 0) {
            return;
        }
    }
    qFatal("settleEvents: the event loop is still busy after 10000 turns");
}

// A session identity for a test; every field must be non-empty.
SessionIdentity makeTestIdentity(const QString &account, const QString &realm, const QString &league)
{
    auto identity = SessionIdentity::make(account, realm, league);
    if (!identity) {
        qFatal("makeTestIdentity: every field of a session identity must be set");
    }
    return *identity;
}

std::unique_ptr<UserStore> openTestUserStore(const QDir &dir, const SessionIdentity &scope)
{
    auto store = UserStore::open(dir, scope);
    if (!store) {
        qFatal("openTestUserStore: %s", qPrintable(store.error().message()));
    }
    return std::move(*store);
}

std::unique_ptr<UserStore> openTestUserStore(const QDir &dir, const QString &account)
{
    return openTestUserStore(dir, makeTestIdentity(account, "pc", "Standard"));
}

TestSqliteFile::TestSqliteFile(const QString &path)
    : m_connection("test-file-" + QUuid::createUuid().toString(QUuid::WithoutBraces))
    , m_db(QSqlDatabase::addDatabase("QSQLITE", m_connection))
{
    m_db.setDatabaseName(path);
    if (!m_db.open()) {
        return;
    }
    QSqlQuery q(m_db);
    if (!q.exec("PRAGMA synchronous=OFF")) {
        qWarning("TestSqliteFile: %s", qPrintable(q.lastError().text()));
    }
}

TestSqliteFile::~TestSqliteFile()
{
    m_db.close();
    m_db = QSqlDatabase();
    QSqlDatabase::removeDatabase(m_connection);
}

QString TestSqliteFile::error() const
{
    return m_db.lastError().text();
}

bool TestSqliteFile::run(const QStringList &statements)
{
    if (!isOpen()) {
        qWarning("TestSqliteFile: cannot open %s: %s",
                 qPrintable(m_db.databaseName()),
                 qPrintable(error()));
        return false;
    }
    QSqlQuery q(m_db);
    for (const QString &sql : statements) {
        if (!q.exec(sql)) {
            qWarning("TestSqliteFile: %s: %s", qPrintable(sql), qPrintable(q.lastError().text()));
            return false;
        }
    }
    return true;
}

QStringList TestSqliteFile::rows(const QString &sql)
{
    if (!isOpen()) {
        return {"(cannot open: " + error() + ")"};
    }
    QStringList lines;
    QSqlQuery q(m_db);
    if (q.exec(sql)) {
        while (q.next()) {
            QStringList values;
            for (int i = 0; i < q.record().count(); ++i) {
                values << q.value(i).toString();
            }
            lines << values.join('|');
        }
    }
    if (q.lastError().isValid()) {
        lines << "(error: " + q.lastError().text() + ")";
    }
    return lines;
}

std::optional<QVariant> TestSqliteFile::value(const QString &sql)
{
    if (!isOpen()) {
        return std::nullopt;
    }
    QSqlQuery q(m_db);
    if (!q.exec(sql) || !q.next()) {
        return std::nullopt;
    }
    return q.value(0);
}

QStringList TestSqliteFile::dump()
{
    if (!isOpen()) {
        return {"(cannot open: " + error() + ")"};
    }
    QStringList lines;
    QSqlQuery q(m_db);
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
    return lines;
}

QStringList dumpSqliteContent(const QString &path)
{
    return TestSqliteFile(path).dump();
}

QStringList querySqliteFile(const QString &path, const QString &sql)
{
    return TestSqliteFile(path).rows(sql);
}

QStringList dumpStoredSettings(const QString &path, const SessionIdentity &scope)
{
    const QString where = QString(" WHERE realm = '%1' AND league = '%2'")
                              .arg(scope.realm(), scope.league());
    TestSqliteFile file(path);
    return file.rows("SELECT key || '=' || quote(value) FROM league_settings" + where
                     + " ORDER BY key")
           + file.rows("SELECT 'currency=' || quote(value) FROM currency_history" + where
                       + " ORDER BY timestamp");
}

bool runOnSqliteFile(const QString &path, const QStringList &statements)
{
    return TestSqliteFile(path).run(statements);
}

bool writeOldLeagueFile(const QString &path,
                        std::initializer_list<std::pair<QString, QString>> settings)
{
    QStringList statements{"CREATE TABLE data(key TEXT PRIMARY KEY, value BLOB)",
                           "CREATE TABLE currency(timestamp INTEGER PRIMARY KEY, value TEXT)"};
    for (const auto &[key, value] : settings) {
        statements << QString("INSERT INTO data VALUES ('%1', '%2')").arg(key, value);
    }
    return runOnSqliteFile(path, statements);
}

TestLeagueKeys::TestLeagueKeys(const QString &store_path, const SessionIdentity &scope)
    : m_file(store_path)
    , m_realm(scope.realm())
    , m_league(scope.league())
{
    // A connection is a user of the store's log from its first read on.
    m_file.value("SELECT COUNT(*) FROM league_settings");
}

bool TestLeagueKeys::set(const QString &key, const QString &value)
{
    QSqlQuery q(m_file.db());
    q.prepare("INSERT OR REPLACE INTO league_settings (realm, league, key, value) "
              "VALUES (?, ?, ?, ?)");
    q.addBindValue(m_realm);
    q.addBindValue(m_league);
    q.addBindValue(key);
    q.addBindValue(value);
    if (!q.exec()) {
        qWarning("TestLeagueKeys: %s", qPrintable(q.lastError().text()));
        return false;
    }
    return true;
}

QString TestLeagueKeys::get(const QString &key, const QString &default_value)
{
    QSqlQuery q(m_file.db());
    q.prepare("SELECT value FROM league_settings "
              "WHERE realm = ? AND league = ? AND key = ?");
    q.addBindValue(m_realm);
    q.addBindValue(m_league);
    q.addBindValue(key);
    if (q.exec() && q.next()) {
        return QString(q.value(0).toByteArray());
    }
    return default_value;
}

OpenedLeagueSettings::OpenedLeagueSettings(std::unique_ptr<UserStore> store)
    : m_store(std::move(store))
{}

OpenedLeagueSettings::~OpenedLeagueSettings() = default;

OpenedLeagueSettings::OpenedLeagueSettings(OpenedLeagueSettings &&) noexcept = default;

LeagueSettings *OpenedLeagueSettings::get() const
{
    return &m_store->league();
}

namespace {

    // The bytes of a user store as a session of `scope`'s realm and league
    // leaves it: made once for each in a test program, by opening a store
    // in a new directory as the application does and closing it. The
    // account is in the file's name alone.
    const QByteArray &storeAnEarlierSessionLeft(const SessionIdentity &scope)
    {
        static QHash<QString, QByteArray> stores;
        QByteArray &bytes = stores[scope.realm() + '\n' + scope.league()];
        if (bytes.isEmpty()) {
            const QTemporaryDir dir;
            if (!dir.isValid()) {
                qFatal("storeAnEarlierSessionLeft: no temporary directory: %s",
                       qPrintable(dir.errorString()));
            }
            openTestUserStore(QDir(dir.path()), scope).reset();
            QFile store(QDir(dir.path()).filePath("userstore-" + scope.account() + ".db"));
            if (!store.open(QIODevice::ReadOnly)) {
                qFatal("storeAnEarlierSessionLeft: cannot read %s", qPrintable(store.fileName()));
            }
            bytes = store.readAll();
        }
        return bytes;
    }

} // namespace

// The fixture's store is one an earlier session left, not a new one. SQLite
// syncs a new store to disk seven times on Linux before a test has done
// anything with it: three to make the file one with a write-ahead log, two
// at the first write to the log, two to write the log back when the store
// is closed. A store that exists and is only read costs none. The sync is
// what the tests on files wait for on Windows, where on the runner's system
// disk one takes 7 ms, and longer while other tests wait for theirs. What
// opening a new store does is tst_userstoremigration's to test.
BuyoutManagerFixture::BuyoutManagerFixture()
    : connectionName("buyout-test-" + QUuid::createUuid().toString(QUuid::WithoutBraces))
{
    // Without a directory of its own the store's path would be one in the
    // working directory, and the write below would empty a file there.
    if (!tempDir.isValid()) {
        qFatal("BuyoutManagerFixture: no temporary directory: %s",
               qPrintable(tempDir.errorString()));
    }
    {
        const QByteArray &bytes = storeAnEarlierSessionLeft(identity);
        QFile store(settingsPath());
        if (!store.open(QIODevice::WriteOnly) || (store.write(bytes) != bytes.size())) {
            qFatal("BuyoutManagerFixture: cannot write %s", qPrintable(store.fileName()));
        }
    }
    settingsStore = openTestUserStore(QDir(tempDir.path()), identity);
    leagueSettings = &settingsStore->league();
    data = std::make_unique<TestLeagueKeys>(settingsPath(), identity);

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
    return QDir(tempDir.path()).filePath("userstore-" + identity.account() + ".db");
}

OpenedLeagueSettings BuyoutManagerFixture::openSettings() const
{
    return OpenedLeagueSettings(openTestUserStore(QDir(tempDir.path()), identity));
}

BuyoutManagerFixture::~BuyoutManagerFixture()
{
    manager.reset();
    repo.reset();
    db->close();
    db.reset();
    QSqlDatabase::removeDatabase(connectionName);
    settingsStore.reset();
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
    poe::Item item{};
    if (const auto refused = strictread::refusal(std::string(json), item)) {
        qFatal("makeTestWireItem: could not parse the test item json: %s", refused->message.c_str());
    }
    return item;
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

std::vector<QString> textsOf(const ItemMods &lines)
{
    return {lines.begin(), lines.end()};
}

std::vector<std::vector<QString>> textsOf(const std::array<ItemMods, kModSectionCount> &sections)
{
    std::vector<std::vector<QString>> texts;
    for (const ItemMods &lines : sections) {
        texts.push_back(textsOf(lines));
    }
    return texts;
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

PostablePrice makePostablePrice(const Buyout &price)
{
    return EffectivePrice{.buyout = price, .source = PriceSource::ManualItem}.postable().value();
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
    appendWireItems(game_data, *character, ItemLocation(*character), items);
    std::erase_if(items, [&type_line](const auto &item) { return item->typeLine() != type_line; });
    if (items.size() != 1) {
        qFatal("readSceneItem: %s has %zu items '%s'",
               qPrintable(file),
               items.size(),
               qPrintable(type_line));
    }
    return items.front();
}
