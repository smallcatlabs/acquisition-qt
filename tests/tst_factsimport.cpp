// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

// The import from a facts file (src/datastore/factsimporter.*), against a
// facts file the Rust implementation's own ingest wrote from the payload
// fixtures (tests/fixtures/facts-store, made by make_facts_store.py). The
// oracle is the payload: what the import leaves in the cache is compared
// with the reply it started as, and the differences allowed are named here.

#include <QtTest/QtTest>

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QUuid>

#include <cmath>
#include <memory>

#include "datastore/characterrepo.h"
#include "datastore/datastore_utils.h"
#include "datastore/factsimporter.h"
#include "datastore/stashrepo.h"
#include "datastore/userstore.h"
#include "poe/types/character.h"
#include "poe/types/stashtab.h"
#include "testfixtures.h"
#include "testsuite.h"
#include "util/json_readers.h"
#include "util/json_writers.h"

namespace {

    const QStringList kCharacterLists{"equipment",
                                      "inventory",
                                      "rucksack",
                                      "jewels",
                                      "guardian",
                                      "wickerman",
                                      "skills"};

    QDir factsDir()
    {
        return QDir(QFINDTESTDATA("fixtures/facts-store"));
    }

    QByteArray readAll(const QString &path)
    {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) {
            qFatal("could not read %s", qPrintable(path));
        }
        return file.readAll();
    }

    QJsonObject manifest()
    {
        return QJsonDocument::fromJson(readAll(factsDir().filePath("manifest.json"))).object();
    }

    QByteArray payload(const QString &file)
    {
        return readAll(QDir(QFINDTESTDATA("fixtures/payloads")).filePath(file));
    }

    // One statement, or one query's first column, on a SQLite file.
    QVariant sql(const QString &file, const QString &statement, const QVariantList &binds = {})
    {
        const QString name = "facts-test:" + QUuid::createUuid().toString(QUuid::WithoutBraces);
        QVariant result;
        {
            QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", name);
            db.setDatabaseName(file);
            if (!db.open()) {
                qFatal("could not open %s: %s", qPrintable(file), qPrintable(db.lastError().text()));
            }
            QSqlQuery q(db);
            if (!q.prepare(statement)) {
                qFatal("%s: %s", qPrintable(statement), qPrintable(q.lastError().text()));
            }
            for (const QVariant &bind : binds) {
                q.addBindValue(bind);
            }
            if (!q.exec()) {
                qFatal("%s: %s", qPrintable(statement), qPrintable(q.lastError().text()));
            }
            if (q.next()) {
                result = q.value(0);
            }
        }
        QSqlDatabase::removeDatabase(name);
        return result;
    }

    // A temporary data directory with a user store for the fixture's account
    // and one league, and a copy of the facts file to import from.
    struct Scene
    {
        explicit Scene(const QString &league_name)
            : league(league_name)
            , account(manifest()["account"].toString())
            , realm(manifest()["realm"].toString())
            , facts(dir.filePath("facts.db"))
            , store(std::make_unique<UserStore>(QDir(dir.filePath("data")), account))
            , importer(store->stashes(),
                       store->characters(),
                       makeTestIdentity(account, realm, league))
        {
            if (!dir.isValid() || !store->isUsable()
                || !QFile::copy(factsDir().filePath(manifest()["store"].toString()), facts)) {
                qFatal("could not set the scene");
            }
            QFile::setPermissions(facts, QFile::ReadOwner | QFile::WriteOwner);
        }

        QString userStoreFile() const { return dir.filePath("data/userstore-" + account + ".db"); }

        // A column of the cache's row for a tab or character.
        QVariant cached(const QString &table, const QString &column, const QString &id) const
        {
            return sql(userStoreFile(),
                       QString("SELECT %1 FROM %2 WHERE id = ?").arg(column, table),
                       {id});
        }

        QTemporaryDir dir;
        QString league;
        QString account;
        QString realm;
        QString facts;
        std::unique_ptr<UserStore> store;
        FactsImporter importer;
    };

    QJsonArray payloadsOf(const QString &league)
    {
        QJsonArray out;
        for (const auto &entry : manifest()["payloads"].toArray()) {
            if (entry.toObject()["league"].toString() == league) {
                out.append(entry);
            }
        }
        return out;
    }

    int countItems(const QJsonArray &items)
    {
        int n = 0;
        for (const auto &item : items) {
            n += 1 + countItems(item.toObject()["socketedItems"].toArray());
        }
        return n;
    }

    int countItems(const QJsonObject &reply)
    {
        int n = countItems(reply["items"].toArray());
        for (const QString &list : kCharacterLists) {
            n += countItems(reply[list].toArray());
        }
        return n;
    }

    // ---- the differences an import is allowed (factsimporter.h) ----

    // 1. An empty `socketedItems` is absent.
    QJsonObject withoutEmptySocketedItems(QJsonObject item)
    {
        if (item.contains("socketedItems")) {
            QJsonArray socketed;
            for (const auto &gem : item["socketedItems"].toArray()) {
                socketed.append(withoutEmptySocketedItems(gem.toObject()));
            }
            if (socketed.isEmpty()) {
                item.remove("socketedItems");
            } else {
                item["socketedItems"] = socketed;
            }
        }
        return item;
    }

    // 2. The items of a list are in id order. Socketed items are not a list
    //    the facts file reorders: they come back in socket order, which is
    //    the order the payloads have them in.
    QJsonArray inIdOrder(const QJsonArray &items)
    {
        std::vector<QJsonObject> sorted;
        for (const auto &item : items) {
            sorted.push_back(withoutEmptySocketedItems(item.toObject()));
        }
        std::sort(sorted.begin(), sorted.end(), [](const QJsonObject &a, const QJsonObject &b) {
            return a["id"].toString() < b["id"].toString();
        });
        QJsonArray out;
        for (const auto &item : sorted) {
            out.append(item);
        }
        return out;
    }

    // What an import of `reply` is expected to leave, float digits aside.
    QJsonObject expected(QJsonObject reply, bool stash)
    {
        if (stash) {
            // 3. A stash without `items` has an empty `items`.
            reply["items"] = inIdOrder(reply["items"].toArray());
        } else {
            for (const QString &list : kCharacterLists) {
                if (reply.contains(list)) {
                    reply[list] = inIdOrder(reply[list].toArray());
                }
            }
        }
        return reply;
    }

    // 4. A float can differ in its last digit. Every other difference is
    //    written to `faults`; a float off in its last digit is written to
    //    `floats`, by the path it sits at.
    void compare(const QJsonValue &want,
                 const QJsonValue &got,
                 const QString &path,
                 QStringList &faults,
                 QStringList &floats)
    {
        if (want.type() != got.type()) {
            faults.append(path + ": the type differs");
        } else if (want.isObject()) {
            const QJsonObject a = want.toObject();
            const QJsonObject b = got.toObject();
            for (const QString &key : a.keys()) {
                if (!b.contains(key)) {
                    faults.append(path + "/" + key + ": lost");
                } else {
                    compare(a[key], b[key], path + "/" + key, faults, floats);
                }
            }
            for (const QString &key : b.keys()) {
                if (!a.contains(key)) {
                    faults.append(path + "/" + key + ": gained");
                }
            }
        } else if (want.isArray()) {
            const QJsonArray a = want.toArray();
            const QJsonArray b = got.toArray();
            if (a.size() != b.size()) {
                faults.append(
                    QString("%1: %2 entries became %3").arg(path).arg(a.size()).arg(b.size()));
                return;
            }
            for (qsizetype i = 0; i < a.size(); ++i) {
                compare(a[i], b[i], QString("%1[%2]").arg(path).arg(i), faults, floats);
            }
        } else if (want.isDouble() && (want.toDouble() != got.toDouble())) {
            const double a = want.toDouble();
            const double b = got.toDouble();
            if (std::abs(a - b) <= 4e-16 * std::max(std::abs(a), std::abs(b))) {
                floats.append(path);
            } else {
                faults.append(
                    QString("%1: %2 became %3").arg(path).arg(a, 0, 'g', 17).arg(b, 0, 'g', 17));
            }
        } else if (want != got) {
            faults.append(path + ": the value differs");
        }
    }

    // The first live top-level item of a tab in the facts file.
    QString anItemOf(const QString &facts, const QString &tab)
    {
        return sql(facts,
                   "SELECT id FROM items WHERE location_id = ? AND socketed_in IS NULL"
                   " AND removed_at IS NULL ORDER BY id",
                   {tab})
            .toString();
    }

} // namespace

class FactsImportTest : public QObject
{
    Q_OBJECT

private slots:
    void theFixtureIsAtTheSchemaTheImporterReads();
    void everyPayloadComesBack_data();
    void everyPayloadComesBack();
    void theSurveyCountsWhatTheImportBrings();
    void theFactsFileIsOnlyRead();
    void aTabListedButNeverFetchedIsListed();
    void theFetchTimeIsTheFactsFiles();
    void aFileAtAnotherSchemaIsRefused_data();
    void aFileAtAnotherSchemaIsRefused();
    void aFileOfAnotherAccountIsRefused();
    void aFileThatIsNotAFactsFileIsRefused();
    void aTabAnItemHasLeftIsRefused();
    void aTabSeenByTwoRepliesIsRefused();
    void aSocketedItemWithoutItsHostRefusesTheTab();
    void aCharacterAnItemHasLeftIsRefused();
    void aRetiredTabAndItsSubstashesAreNotImported();
    void aRetiredCharacterIsNotImported();
    void aLaterFetchHereIsKept();
    void anEarlierFetchHereIsReplaced();
    void aSecondImportChangesNothing();
};

void FactsImportTest::theFixtureIsAtTheSchemaTheImporterReads()
{
    // The fixture is regenerated, not migrated, when the Rust store's schema
    // moves: a stale one would leave the importer tested against a file no
    // current store writes.
    QCOMPARE(manifest()["schema"].toInt(), FactsImporter::FACT_SCHEMA_VERSION);
}

void FactsImportTest::everyPayloadComesBack_data()
{
    QTest::addColumn<QString>("league");
    QStringList leagues;
    for (const auto &entry : manifest()["payloads"].toArray()) {
        const QString league = entry.toObject()["league"].toString();
        if (!leagues.contains(league)) {
            leagues.append(league);
            QTest::newRow(qPrintable(league)) << league;
        }
    }
    QVERIFY(leagues.size() >= 4);
}

void FactsImportTest::everyPayloadComesBack()
{
    QFETCH(QString, league);
    Scene scene(league);

    const auto report = scene.importer.apply(scene.facts);
    QVERIFY2(report.success, qPrintable(report.error));
    QVERIFY2(report.refused.isEmpty(), qPrintable(report.refused.join("\n")));
    QCOMPARE(report.kept, 0);

    int stashes = 0;
    int characters = 0;
    int items = 0;
    QStringList float_paths;
    for (const auto &value : payloadsOf(league)) {
        const QJsonObject entry = value.toObject();
        const QString file = entry["file"].toString();
        const QString id = entry["id"].toString();
        const bool stash = (entry["kind"].toString() == "stash");
        const QJsonObject reply = QJsonDocument::fromJson(payload(file)).object();
        QVERIFY2(!reply.isEmpty(), qPrintable(file));
        (stash ? stashes : characters) += 1;
        items += countItems(reply);

        const QString table = stash ? "stashes" : "characters";
        const QByteArray cached = scene.cached(table, "json_data", id).toByteArray();
        QVERIFY2(!cached.isEmpty(), qPrintable(file + ": nothing was imported"));
        QCOMPARE(scene.cached(table, "json_version", id).toInt(), json::PAYLOAD_VERSION);

        QStringList faults;
        QStringList floats;
        compare(expected(reply, stash), QJsonDocument::fromJson(cached).object(), "", faults, floats);
        QVERIFY2(faults.isEmpty(), qPrintable(file + "\n" + faults.join("\n")));
        float_paths += floats;

        // And the cache's own reader gives it back.
        if (stash) {
            const auto read = scene.store->stashes().getStash(id, scene.realm, league);
            QVERIFY2(read.has_value(), qPrintable(file));
            QCOMPARE(read->id, id);
            QCOMPARE(read->items.value_or(std::vector<poe::Item>{}).size(),
                     size_t(reply["items"].toArray().size()));
        } else {
            const auto read = scene.store->characters().getCharacter(entry["name"].toString(),
                                                                     scene.realm);
            QVERIFY2(read.has_value(), qPrintable(file));
            QCOMPARE(read->id, id);
        }
    }
    QCOMPARE(report.stashes, stashes);
    QCOMPARE(report.characters, characters);
    QCOMPARE(report.items, items);

    // The floats the facts file's writer moved are a tab's layout hints,
    // which nothing here reads as numbers; none sits on an item.
    for (const QString &path : float_paths) {
        QVERIFY2(path.startsWith("/metadata/layout"), qPrintable(path));
    }
}

void FactsImportTest::theSurveyCountsWhatTheImportBrings()
{
    Scene scene("Covens");
    const auto survey = scene.importer.survey(scene.facts);
    QVERIFY2(survey.readable, qPrintable(survey.error));
    const auto report = scene.importer.apply(scene.facts);
    QVERIFY(report.success);
    QVERIFY(report.stashes > 0);
    QCOMPARE(survey.stashes, report.stashes);
    QCOMPARE(survey.characters, report.characters);
    QCOMPARE(survey.items, report.items);
    QVERIFY(survey.oldest_fetch.isValid());
    QVERIFY(survey.oldest_fetch <= survey.newest_fetch);
    QVERIFY(!survey.summary().isEmpty());
    QVERIFY(!report.summary().isEmpty());
}

void FactsImportTest::theFactsFileIsOnlyRead()
{
    Scene scene("Standard");
    const QByteArray before = QCryptographicHash::hash(readAll(scene.facts),
                                                       QCryptographicHash::Sha256);
    QVERIFY(scene.importer.survey(scene.facts).readable);
    QVERIFY(scene.importer.apply(scene.facts).success);
    QCOMPARE(QCryptographicHash::hash(readAll(scene.facts), QCryptographicHash::Sha256), before);
}

void FactsImportTest::aTabListedButNeverFetchedIsListed()
{
    // The fixture lists four Standard tabs inside folders and fetches none
    // of the folders.
    Scene scene("Standard");
    const auto report = scene.importer.apply(scene.facts);
    QVERIFY(report.success);

    int folders = 0;
    int in_folders = 0;
    const auto listed = scene.store->stashes().getStashList(scene.realm, scene.league);
    for (const auto &stash : listed) {
        if (stash.type == "Folder") {
            ++folders;
            QVERIFY(scene.cached("stashes", "json_data", stash.id).isNull());
            QVERIFY(!scene.store->stashes().getStash(stash.id, scene.realm, scene.league));
        }
        if (stash.folder) {
            ++in_folders;
        }
    }
    QCOMPARE(folders, 4);
    QCOMPARE(in_folders, 4);
    // Every tab and character the file lists was new to this store.
    const auto characters = scene.store->characters().getCharacterList(scene.realm, scene.league);
    QVERIFY(!characters.empty());
    QCOMPARE(report.listed, int(listed.size() + characters.size()));
}

void FactsImportTest::theFetchTimeIsTheFactsFiles()
{
    Scene scene("Hardcore");
    QVERIFY(scene.importer.apply(scene.facts).success);
    for (const auto &value : payloadsOf("Hardcore")) {
        const QString id = value.toObject()["id"].toString();
        const qint64 fetched = sql(scene.facts, "SELECT fetched_at FROM tabs WHERE id = ?", {id})
                                   .toLongLong();
        QVERIFY(fetched > 0);
        const QDateTime cached = ds::readTimestamp(scene.cached("stashes", "json_fetched_at", id));
        QVERIFY2(cached.isValid(), qPrintable(id));
        QCOMPARE(cached.toSecsSinceEpoch(), fetched);
    }
}

void FactsImportTest::aFileAtAnotherSchemaIsRefused_data()
{
    QTest::addColumn<int>("version");
    QTest::newRow("older") << FactsImporter::FACT_SCHEMA_VERSION - 1;
    QTest::newRow("newer") << FactsImporter::FACT_SCHEMA_VERSION + 1;
}

void FactsImportTest::aFileAtAnotherSchemaIsRefused()
{
    QFETCH(int, version);
    Scene scene("Covens");
    sql(scene.facts, QString("PRAGMA user_version = %1").arg(version));

    const auto survey = scene.importer.survey(scene.facts);
    QVERIFY(!survey.readable);
    QVERIFY2(survey.error.contains(QString::number(version)), qPrintable(survey.error));
    const auto report = scene.importer.apply(scene.facts);
    QVERIFY(!report.success);
    QVERIFY2(report.error.contains(QString::number(version)), qPrintable(report.error));
    QVERIFY(scene.store->stashes().getStashList(scene.realm, scene.league).empty());
}

void FactsImportTest::aFileOfAnotherAccountIsRefused()
{
    Scene scene("Covens");
    sql(scene.facts, "UPDATE account SET name = 'SomeoneElse#0002'");

    QVERIFY(!scene.importer.survey(scene.facts).readable);
    const auto report = scene.importer.apply(scene.facts);
    QVERIFY(!report.success);
    QVERIFY2(report.error.contains("SomeoneElse#0002"), qPrintable(report.error));
    QVERIFY(scene.store->stashes().getStashList(scene.realm, scene.league).empty());
}

void FactsImportTest::aFileThatIsNotAFactsFileIsRefused()
{
    Scene scene("Covens");
    const QString missing = scene.dir.filePath("no-such-file.db");
    QVERIFY(!scene.importer.apply(missing).success);
    QVERIFY2(!QFile::exists(missing), "a file that was not there was created");

    const QString other = scene.dir.filePath("other.db");
    sql(other, "CREATE TABLE unrelated (id INTEGER)");
    sql(other, QString("PRAGMA user_version = %1").arg(FactsImporter::FACT_SCHEMA_VERSION));
    const auto report = scene.importer.apply(other);
    QVERIFY(!report.success);
    QVERIFY(!report.error.isEmpty());
}

void FactsImportTest::aTabAnItemHasLeftIsRefused()
{
    // The facts file retires an item's row when a later reply shows the
    // item somewhere else, or gone: the tab's row then records more items
    // than there are rows, and what the tab holds now is not known.
    Scene scene("Hardcore");
    const QJsonArray payloads = payloadsOf("Hardcore");
    const QString tab = "stash-Hardcore-PremiumStash-3.json";
    QString id;
    for (const auto &value : payloads) {
        if (value.toObject()["file"].toString() == tab) {
            id = value.toObject()["id"].toString();
        }
    }
    QVERIFY(!id.isEmpty());
    const QString item = anItemOf(scene.facts, id);
    QVERIFY(!item.isEmpty());
    sql(scene.facts, "UPDATE items SET removed_at = 1790001000 WHERE id = ?", {item});

    const auto report = scene.importer.apply(scene.facts);
    QVERIFY(report.success);
    QCOMPARE(report.refused.size(), 1);
    QVERIFY2(report.refused.first().contains(id), qPrintable(report.refused.first()));
    QCOMPARE(report.stashes, int(payloads.size()) - 1);
    // Listed, so a refresh can fetch it, and holding nothing.
    QVERIFY(!scene.cached("stashes", "name", id).isNull());
    QVERIFY(scene.cached("stashes", "json_data", id).isNull());
}

void FactsImportTest::aTabSeenByTwoRepliesIsRefused()
{
    Scene scene("Standard");
    // A tab with at least two top-level items.
    const QString id = sql(scene.facts,
                           "SELECT location_id FROM items WHERE league = 'Standard'"
                           " AND location_kind = 'stash' AND socketed_in IS NULL"
                           " GROUP BY location_id HAVING count(*) > 1 ORDER BY location_id")
                           .toString();
    QVERIFY(!id.isEmpty());
    sql(scene.facts,
        "UPDATE items SET seen_response = seen_response + 1000 WHERE id = ?",
        {anItemOf(scene.facts, id)});

    const auto report = scene.importer.apply(scene.facts);
    QVERIFY(report.success);
    QCOMPARE(report.refused.size(), 1);
    QVERIFY2(report.refused.first().contains(id), qPrintable(report.refused.first()));
    QVERIFY(scene.cached("stashes", "json_data", id).isNull());
}

void FactsImportTest::aSocketedItemWithoutItsHostRefusesTheTab()
{
    Scene scene("Standard");
    const QString gem = sql(scene.facts,
                            "SELECT id FROM items WHERE league = 'Standard'"
                            " AND location_kind = 'stash' AND socketed_in IS NOT NULL ORDER BY id")
                            .toString();
    QVERIFY(!gem.isEmpty());
    const QString id = sql(scene.facts, "SELECT location_id FROM items WHERE id = ?", {gem})
                           .toString();
    sql(scene.facts, "UPDATE items SET socketed_in = 'no-such-item' WHERE id = ?", {gem});

    const auto report = scene.importer.apply(scene.facts);
    QVERIFY(report.success);
    QCOMPARE(report.refused.size(), 1);
    QVERIFY2(report.refused.first().contains(id), qPrintable(report.refused.first()));
    QVERIFY(scene.cached("stashes", "json_data", id).isNull());
}

void FactsImportTest::aCharacterAnItemHasLeftIsRefused()
{
    Scene scene("Covens");
    const QString id = sql(scene.facts, "SELECT id FROM characters WHERE league = 'Covens'")
                           .toString();
    QVERIFY(!id.isEmpty());
    sql(scene.facts,
        "UPDATE items SET removed_at = 1790001000 WHERE id = (SELECT id FROM items WHERE"
        " location_kind = 'character' AND location_id = ? AND socketed_in IS NULL ORDER BY id"
        " LIMIT 1)",
        {id});

    const auto report = scene.importer.apply(scene.facts);
    QVERIFY(report.success);
    QCOMPARE(report.refused.size(), 1);
    QVERIFY2(report.refused.first().contains(id), qPrintable(report.refused.first()));
    QCOMPARE(report.characters, 0);
    QVERIFY(scene.cached("characters", "json_data", id).isNull());
}

void FactsImportTest::aRetiredTabAndItsSubstashesAreNotImported()
{
    // A list that no longer names a tab retires its row and its items; its
    // substashes keep their own rows unmarked and go with it.
    Scene scene("Covens");
    const QString parent
        = sql(scene.facts,
              "SELECT parent FROM tabs WHERE league = 'Covens' AND type = 'MapStash'"
              " AND parent IS NOT NULL AND fetched_at IS NOT NULL")
              .toString();
    QVERIFY(!parent.isEmpty());
    const int substashes = sql(scene.facts,
                               "SELECT count(*) FROM tabs WHERE league = 'Covens' AND parent = ?"
                               " AND fetched_at IS NOT NULL",
                               {parent})
                               .toInt();
    QVERIFY(substashes > 0);
    sql(scene.facts, "UPDATE tabs SET removed_at = 1790001000 WHERE id = ?", {parent});
    sql(scene.facts,
        "UPDATE items SET removed_at = 1790001000 WHERE location_id = ? OR location_id IN"
        " (SELECT id FROM tabs WHERE parent = ?)",
        {parent, parent});

    const auto report = scene.importer.apply(scene.facts);
    QVERIFY(report.success);
    QVERIFY2(report.refused.isEmpty(), qPrintable(report.refused.join("\n")));
    int stashes = 0;
    for (const auto &value : payloadsOf("Covens")) {
        stashes += (value.toObject()["kind"].toString() == "stash") ? 1 : 0;
    }
    QCOMPARE(report.stashes, stashes - 1 - substashes);
    for (const auto &stash : scene.store->stashes().getStashList(scene.realm, scene.league)) {
        QVERIFY2(stash.id != parent, "the retired tab was listed");
        QVERIFY2(stash.parent.value_or("") != parent, "a retired tab's substash was listed");
    }
}

void FactsImportTest::aRetiredCharacterIsNotImported()
{
    // A character list that no longer names a character retires its row
    // and its items: the character was deleted.
    Scene scene("Covens");
    const QString id = sql(scene.facts, "SELECT id FROM characters WHERE league = 'Covens'")
                           .toString();
    QVERIFY(!id.isEmpty());
    sql(scene.facts, "UPDATE characters SET removed_at = 1790001000 WHERE id = ?", {id});
    sql(scene.facts,
        "UPDATE items SET removed_at = 1790001000 WHERE location_kind = 'character'"
        " AND location_id = ?",
        {id});

    QCOMPARE(scene.importer.survey(scene.facts).characters, 0);
    const auto report = scene.importer.apply(scene.facts);
    QVERIFY(report.success);
    QVERIFY2(report.refused.isEmpty(), qPrintable(report.refused.join("\n")));
    QCOMPARE(report.characters, 0);
    QVERIFY(report.stashes > 0);
    QVERIFY(scene.store->characters().getCharacterList(scene.realm, scene.league).empty());
}

void FactsImportTest::aLaterFetchHereIsKept()
{
    Scene scene("Hardcore");
    const QString id = payloadsOf("Hardcore").first().toObject()["id"].toString();
    poe::StashTab mine;
    mine.id = id;
    mine.name = "Fetched here, later";
    mine.type = "PremiumStash";
    const QByteArray bytes = json::writeStash(mine);
    // saveStash records now, which is after the fixture's replies.
    QVERIFY(scene.store->stashes().saveStash(mine, bytes, scene.realm, scene.league));

    const auto report = scene.importer.apply(scene.facts);
    QVERIFY(report.success);
    QCOMPARE(report.kept, 1);
    QCOMPARE(report.stashes, int(payloadsOf("Hardcore").size()) - 1);
    QCOMPARE(scene.cached("stashes", "json_data", id).toByteArray(), bytes);
    QCOMPARE(scene.cached("stashes", "name", id).toString(), mine.name);
}

void FactsImportTest::anEarlierFetchHereIsReplaced()
{
    Scene scene("Hardcore");
    const QString id = payloadsOf("Hardcore").first().toObject()["id"].toString();
    poe::StashTab mine;
    mine.id = id;
    mine.name = "Fetched here, earlier";
    mine.type = "PremiumStash";
    const qint64 theirs = sql(scene.facts, "SELECT fetched_at FROM tabs WHERE id = ?", {id})
                              .toLongLong();
    QVERIFY(scene.store->stashes().saveStashAt(mine,
                                               json::writeStash(mine),
                                               scene.realm,
                                               scene.league,
                                               ds::timestampAt(theirs - 1)));

    const auto report = scene.importer.apply(scene.facts);
    QVERIFY(report.success);
    QCOMPARE(report.kept, 0);
    QCOMPARE(report.stashes, int(payloadsOf("Hardcore").size()));
    QVERIFY(scene.cached("stashes", "name", id).toString() != mine.name);
}

void FactsImportTest::aSecondImportChangesNothing()
{
    // What the first import brought was fetched no later than itself.
    Scene scene("Covens");
    const auto first = scene.importer.apply(scene.facts);
    QVERIFY(first.success);
    QVERIFY(first.stashes > 0);
    const auto second = scene.importer.apply(scene.facts);
    QVERIFY(second.success);
    QCOMPARE(second.stashes, 0);
    QCOMPARE(second.characters, 0);
    QCOMPARE(second.listed, 0);
    QCOMPARE(second.kept, first.stashes + first.characters);
}

ACQ_TEST_GUILESS_MAIN(FactsImportTest)
#include "tst_factsimport.moc"
