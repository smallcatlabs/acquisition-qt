// SPDX-License-Identifier: GPL-3.0-or-later

#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QSqlRecord>
#include <QTest>
#include <QUuid>

#include <memory>
#include <optional>
#include <vector>

#include "datastore/characterrepo.h"
#include "datastore/datastore_utils.h"
#include "datastore/stashrepo.h"
#include "logcapture.h"
#include "poe/types/character.h"
#include "poe/types/stashtab.h"
#include "testfixtures.h"
#include "testsuite.h"
#include "util/json_readers.h"

// Repo-level pins for the F53 list reconciliation: rows the server no
// longer lists are deleted so deleted tabs and characters cannot resurrect
// from the cache at the next startup. Map/Unique children survive list
// reconciliation (they never appear in any list) and are reconciled
// against their parent's replies instead; folder children ride the
// flattened top-level list. Scoping: league for stashes, realm-wide for
// characters (the character list endpoint spans leagues).
//
// Also home to the F62 storage pin: json_data holds the bytes the save was
// handed, verbatim — never a re-serialization of the typed payload.
//
// And to the #295 read pins: a single-row read has three outcomes (failed,
// nothing cached, the value), and a list read that fails is not an empty
// list.
//
// And each value of a saved list is in the column of its name.

class ReconcileTest : public QObject
{
    Q_OBJECT

private slots:
    void stashRowsAbsentFromFreshListAreDeleted();
    void folderChildrenFollowTheFlattenedList();
    void specialChildrenSurviveListReconcile();
    void deletedSpecialParentCascades();
    void emptyStashListDeletesLeagueRows();
    void parentReplyReconcilesChildRows();
    void emptyChildListDeletesAllChildren();
    void characterRowsAbsentFromFreshListAreDeleted();
    void emptyCharacterListDeletesRealmRows();
    void savedStashListFillsEachColumn();
    void savedCharacterListFillsEachColumn();
    void aStoredCharacterListSaysWhatTheListSaid();
    void savedStashBytesAreStoredVerbatim();
    void savedCharacterBytesAreStoredVerbatim();
    void stashReadGivesTheCachedStash();
    void stashReadOfNothingCachedIsNullopt();
    void cachedStashThisVersionCannotReadIsNamedInAWarning();
    void stashReadsThatFailSaySo();
    void characterReadGivesTheCachedCharacter();
    void characterReadOfNothingCachedIsNullopt();
    void cachedCharacterThisVersionCannotReadIsNamedInAWarning();
    void characterReadsThatFailSaySo();
};

namespace {

    constexpr const char *kRealm = "pc";
    constexpr const char *kLeague = "Reconcile League";

    struct RepoFixture
    {
        RepoFixture()
            : connectionName("reconcile-test-" + QUuid::createUuid().toString(QUuid::WithoutBraces))
        {
            db.emplace(QSqlDatabase::addDatabase("QSQLITE", connectionName));
            db->setDatabaseName(":memory:");
            if (!db->open()) {
                qFatal("Failed to open test QSQLITE database: %s",
                       qPrintable(db->lastError().text()));
            }
            stashes = std::make_unique<StashRepo>(*db);
            characters = std::make_unique<CharacterRepo>(*db);
            if (!stashes->ensureSchema() || !characters->ensureSchema()) {
                qFatal("Failed to create test schema");
            }
        }

        ~RepoFixture()
        {
            characters.reset();
            stashes.reset();
            db->close();
            db.reset();
            QSqlDatabase::removeDatabase(connectionName);
        }

        QString connectionName;
        std::optional<QSqlDatabase> db;
        std::unique_ptr<StashRepo> stashes;
        std::unique_ptr<CharacterRepo> characters;
    };

    // `reply` with the explicit mods of its items as the game sent them
    // before 3.29: each its text alone, which the reader refuses. (It takes
    // veiled mods in both of their shapes, #969, so those no longer serve.)
    QByteArray withModsAsTexts(const QByteArray &reply, const QString &list)
    {
        QJsonObject object = QJsonDocument::fromJson(reply).object();
        QJsonArray items = object[list].toArray();
        int changed = 0;
        for (QJsonValueRef value : items) {
            QJsonObject item = value.toObject();
            if (!item.contains("explicitMods")) {
                continue;
            }
            QJsonArray texts;
            for (const QJsonValue &mod : item["explicitMods"].toArray()) {
                texts.append(mod["description"]);
            }
            item["explicitMods"] = texts;
            value = item;
            ++changed;
        }
        if (changed == 0) {
            qFatal("withModsAsTexts: no item of the reply has explicit mods");
        }
        object[list] = items;
        return QJsonDocument(object).toJson(QJsonDocument::Compact);
    }

    // The warnings alone: the JSON reader logs an error of its own, with the
    // place it stopped at.
    QStringList warningsOf(const LogCapture &log)
    {
        return LogCapture::withLevels(log.lines()).filter("[warning]");
    }

    poe::StashTab makeTab(const QString &id,
                          const QString &type = "PremiumStash",
                          const std::optional<QString> &parent = {})
    {
        poe::StashTab tab;
        tab.id = id;
        tab.name = "Tab " + id;
        tab.type = type;
        tab.parent = parent;
        return tab;
    }

    poe::Character makeCharacter(const QString &id,
                                 const QString &name,
                                 const QString &realm = kRealm,
                                 const QString &league = kLeague)
    {
        poe::Character character;
        character.id = id;
        character.name = name;
        character.realm = realm;
        character.class_ = "Witch";
        character.league = league;
        character.level = 1;
        character.experience = 0;
        return character;
    }

    QStringList stashIds(StashRepo &repo, const QString &league = kLeague)
    {
        QStringList ids;
        // Bound first: the vector lives inside the returned std::expected,
        // which a range-for over a member of the temporary would let die
        // before the loop without C++23's lifetime extension (P2718).
        const auto stashes = repo.getStashList(kRealm, league);
        for (const auto &stash : stashes.value()) {
            ids.append(stash.id);
        }
        ids.sort();
        return ids;
    }

    QStringList characterIds(CharacterRepo &repo, const QString &realm = kRealm)
    {
        QStringList ids;
        const auto characters = repo.getCharacterList(realm);
        for (const auto &character : characters.value()) {
            ids.append(character.id);
        }
        ids.sort();
        return ids;
    }

    // The rows of `table` in the order of their ids, each the values of
    // `columns` as text, and its listed_at apart.
    struct ListedRows
    {
        QStringList rows;
        std::vector<QDateTime> listed_at;
    };

    ListedRows listedRows(QSqlDatabase &db, const QString &table, const QString &columns)
    {
        ListedRows result;
        QSqlQuery q(db);
        if (!q.exec(QString("SELECT listed_at, %1 FROM %2 ORDER BY id").arg(columns, table))) {
            qFatal("Failed to read %s: %s", qPrintable(table), qPrintable(q.lastError().text()));
        }
        while (q.next()) {
            result.listed_at.push_back(ds::readTimestamp(q.value(0)));
            QStringList values;
            for (int i = 1; i < q.record().count(); ++i) {
                values.append(q.isNull(i) ? "NULL" : q.value(i).toString());
            }
            result.rows.append(values.join("|"));
        }
        return result;
    }

} // namespace

void ReconcileTest::stashRowsAbsentFromFreshListAreDeleted()
{
    RepoFixture f;
    QVERIFY(f.stashes->saveStashList({makeTab("tab-a"), makeTab("tab-b")}, kRealm, kLeague));

    QVERIFY(f.stashes->reconcileStashList({makeTab("tab-a")}, kRealm, kLeague));

    QCOMPARE(stashIds(*f.stashes), QStringList({"tab-a"}));
}

// Folder children arrive inline in the top-level list, so the flattening
// keeps a listed child and drops one the server no longer lists.
void ReconcileTest::folderChildrenFollowTheFlattenedList()
{
    RepoFixture f;
    QVERIFY(f.stashes->saveStashList({makeTab("folder-1", "Folder"),
                                      makeTab("child-old", "PremiumStash", QString("folder-1")),
                                      makeTab("child-new", "PremiumStash", QString("folder-1"))},
                                     kRealm,
                                     kLeague));

    poe::StashTab folder = makeTab("folder-1", "Folder");
    folder.children = {makeTab("child-new", "PremiumStash", QString("folder-1"))};
    QVERIFY(f.stashes->reconcileStashList({folder}, kRealm, kLeague));

    QCOMPARE(stashIds(*f.stashes), QStringList({"child-new", "folder-1"}));
}

// Map/Unique children never appear in any stash list; while their parent
// survives, list reconciliation must leave them alone.
void ReconcileTest::specialChildrenSurviveListReconcile()
{
    RepoFixture f;
    QVERIFY(f.stashes->saveStashList({makeTab("mapstash-1", "MapStash")}, kRealm, kLeague));
    QVERIFY(saveStashFixture(*f.stashes,
                             makeTab("mapchild-1", "MapStash", QString("mapstash-1")),
                             kRealm,
                             kLeague));

    QVERIFY(f.stashes->reconcileStashList({makeTab("mapstash-1", "MapStash")}, kRealm, kLeague));

    QCOMPARE(stashIds(*f.stashes), QStringList({"mapchild-1", "mapstash-1"}));
}

// When the special parent itself disappears from the list, its child rows
// lose their protection and are deleted with it.
void ReconcileTest::deletedSpecialParentCascades()
{
    RepoFixture f;
    QVERIFY(f.stashes->saveStashList({makeTab("mapstash-1", "MapStash"), makeTab("tab-a")},
                                     kRealm,
                                     kLeague));
    QVERIFY(saveStashFixture(*f.stashes,
                             makeTab("mapchild-1", "MapStash", QString("mapstash-1")),
                             kRealm,
                             kLeague));

    QVERIFY(f.stashes->reconcileStashList({makeTab("tab-a")}, kRealm, kLeague));

    QCOMPARE(stashIds(*f.stashes), QStringList({"tab-a"}));
}

// "Everything was deleted" must be expressible, and reconciliation must
// not leak across leagues.
void ReconcileTest::emptyStashListDeletesLeagueRows()
{
    RepoFixture f;
    QVERIFY(f.stashes->saveStashList({makeTab("tab-a"), makeTab("tab-b")}, kRealm, kLeague));
    QVERIFY(f.stashes->saveStashList({makeTab("tab-other")}, kRealm, "Other League"));

    QVERIFY(f.stashes->reconcileStashList({}, kRealm, kLeague));

    QCOMPARE(stashIds(*f.stashes), QStringList());
    QCOMPARE(stashIds(*f.stashes, "Other League"), QStringList({"tab-other"}));
}

void ReconcileTest::parentReplyReconcilesChildRows()
{
    RepoFixture f;
    QVERIFY(f.stashes->saveStashList({makeTab("mapstash-1", "MapStash"),
                                      makeTab("mapstash-2", "MapStash")},
                                     kRealm,
                                     kLeague));
    QVERIFY(saveStashFixture(*f.stashes,
                             makeTab("child-a1", "MapStash", QString("mapstash-1")),
                             kRealm,
                             kLeague));
    QVERIFY(saveStashFixture(*f.stashes,
                             makeTab("child-a2", "MapStash", QString("mapstash-1")),
                             kRealm,
                             kLeague));
    QVERIFY(saveStashFixture(*f.stashes,
                             makeTab("child-b1", "MapStash", QString("mapstash-2")),
                             kRealm,
                             kLeague));

    QVERIFY(f.stashes->reconcileStashChildren("mapstash-1", {"child-a1"}, kRealm, kLeague));

    QCOMPARE(stashIds(*f.stashes),
             QStringList({"child-a1", "child-b1", "mapstash-1", "mapstash-2"}));
}

// An empty list is a parent whose reply lists no children: every cached child
// row of it goes (F53).
void ReconcileTest::emptyChildListDeletesAllChildren()
{
    RepoFixture f;
    QVERIFY(f.stashes->saveStashList({makeTab("mapstash-1", "MapStash")}, kRealm, kLeague));
    QVERIFY(saveStashFixture(*f.stashes,
                             makeTab("child-a1", "MapStash", QString("mapstash-1")),
                             kRealm,
                             kLeague));

    QVERIFY(f.stashes->reconcileStashChildren("mapstash-1", {}, kRealm, kLeague));

    QCOMPARE(stashIds(*f.stashes), QStringList({"mapstash-1"}));
}

void ReconcileTest::characterRowsAbsentFromFreshListAreDeleted()
{
    RepoFixture f;
    QVERIFY(f.characters->saveCharacterList(
        {makeCharacter("charid0001", "CharOne"), makeCharacter("charid0002", "CharTwo")}));
    QVERIFY(f.characters->saveCharacterList({makeCharacter("charid0003", "OtherRealm", "sony")}));

    QVERIFY(f.characters->reconcileCharacterList({makeCharacter("charid0001", "CharOne")}, kRealm));

    QCOMPARE(characterIds(*f.characters), QStringList({"charid0001"}));
    QCOMPARE(characterIds(*f.characters, "sony"), QStringList({"charid0003"}));
}

void ReconcileTest::emptyCharacterListDeletesRealmRows()
{
    RepoFixture f;
    QVERIFY(f.characters->saveCharacterList({makeCharacter("charid0001", "CharOne")}));

    QVERIFY(f.characters->reconcileCharacterList({}, kRealm));

    QCOMPARE(characterIds(*f.characters), QStringList());
}

void ReconcileTest::savedStashListFillsEachColumn()
{
    RepoFixture f;
    poe::StashTab full = makeTab("tab-a", "PremiumStash", "parent-1");
    full.folder = "folder-1";
    full.index = 7;
    full.metadata.public_ = true;
    full.metadata.folder = false;
    full.metadata.colour = "638000";
    const QDateTime before = ds::timestamp();
    QVERIFY(f.stashes->saveStashList({full, makeTab("tab-b")}, kRealm, kLeague));

    const auto saved = listedRows(*f.db,
                                  "stashes",
                                  "id, realm, league, parent, folder, name, type, stash_index,"
                                  " meta_public, meta_folder, meta_colour");
    QCOMPARE(saved.rows,
             QStringList({"tab-a|pc|Reconcile League|parent-1|folder-1|Tab tab-a|PremiumStash|7"
                          "|1|0|638000",
                          "tab-b|pc|Reconcile League|NULL|NULL|Tab tab-b|PremiumStash|NULL"
                          "|0|0|NULL"}));
    QVERIFY(saved.listed_at[0] >= before);
    QCOMPARE(saved.listed_at[1], saved.listed_at[0]);
}

void ReconcileTest::savedCharacterListFillsEachColumn()
{
    RepoFixture f;
    poe::Character no_league = makeCharacter("charid0002", "CharTwo");
    no_league.league.reset();
    no_league.class_ = "Necromancer";
    no_league.level = 94;
    no_league.current = true;
    no_league.expired = true;
    poe::Character gone = makeCharacter("charid0003", "CharThree");
    gone.ruthless = true;
    gone.deleted = true;
    const QDateTime before = ds::timestamp();
    QVERIFY(
        f.characters->saveCharacterList({makeCharacter("charid0001", "CharOne"), no_league, gone}));

    const auto saved = listedRows(*f.db,
                                  "characters",
                                  "id, name, realm, league, class, level, current, ruthless,"
                                  " expired, deleted");
    QCOMPARE(saved.rows,
             QStringList({"charid0001|CharOne|pc|Reconcile League|Witch|1|0|0|0|0",
                          "charid0002|CharTwo|pc|NULL|Necromancer|94|1|0|1|0",
                          "charid0003|CharThree|pc|Reconcile League|Witch|1|0|1|0|1"}));
    QVERIFY(saved.listed_at[0] >= before);
    QCOMPARE(saved.listed_at[1], saved.listed_at[0]);
}

// #985: a character list that was stored is read back saying what the list
// said of each character: its class as the game names it, its level, and
// each of the four flags, which the game sends only where it is true. The
// list is the one a Path of Exile 2 account was sent, with one of its
// characters flagged as the game flags a character that is gone: `ruthless`,
// `expired` and `deleted`, which no captured reply has.
void ReconcileTest::aStoredCharacterListSaysWhatTheListSaid()
{
    QJsonObject reply = QJsonDocument::fromJson(readScene("poe2-characters-two-leagues.json"))
                            .object();
    QJsonArray entries = reply["characters"].toArray();
    // Only the flags are not as they were sent: one character gets the three
    // the reply has of none.
    QJsonObject gone = entries[4].toObject();
    gone["ruthless"] = true;
    gone["expired"] = true;
    gone["deleted"] = true;
    entries[4] = gone;
    reply["characters"] = entries;
    const auto listed = json::readCharacterListWrapper(
        QJsonDocument(reply).toJson(QJsonDocument::Compact));
    QVERIFY(listed.has_value());
    QCOMPARE(listed->characters.size(), size_t(8));

    RepoFixture f;
    QVERIFY(f.characters->saveCharacterList(listed->characters));
    const auto stored = f.characters->getCharacterList("poe2");
    QVERIFY2(stored.has_value(), qPrintable(stored.error_or(QString())));

    const auto said = [](const std::vector<poe::Character> &characters) {
        QStringList lines;
        for (const poe::Character &character : characters) {
            lines << QString("%1: %2, level %3%4%5%6%7")
                         .arg(character.name, character.class_)
                         .arg(character.level)
                         .arg(character.current ? ", current" : "",
                              character.ruthless ? ", ruthless" : "",
                              character.expired ? ", expired" : "",
                              character.deleted ? ", deleted" : "");
        }
        lines.sort();
        return lines;
    };
    QCOMPARE(said(*stored), said(listed->characters));
    // And the list says something of each kind.
    const QStringList lines = said(*stored);
    QVERIFY2(lines.contains("ExampleCharacter4: Warrior, level 19, current"),
             qPrintable(lines.join('\n')));
    QVERIFY2(lines.contains("ExampleCharacter6: Ranger, level 5"), qPrintable(lines.join('\n')));
    QVERIFY2(lines.contains("ExampleCharacter5: Witch3, level 26, ruthless, expired, deleted"),
             qPrintable(lines.join('\n')));
}

// The F62 pins: what the save was handed is what the row holds, byte for
// byte — unmodeled fields and all. The repos never re-serialize.
void ReconcileTest::savedStashBytesAreStoredVerbatim()
{
    RepoFixture f;
    const poe::StashTab tab = makeTab("tab-a");
    const QByteArray bytes
        = R"({"id":"tab-a","name":"Tab tab-a","type":"PremiumStash","unmodeledField":42})";
    QVERIFY(f.stashes->saveStash(tab, bytes, kRealm, kLeague));

    QSqlQuery q(*f.db);
    QVERIFY(q.exec("SELECT json_data FROM stashes WHERE id = 'tab-a'"));
    QVERIFY(q.next());
    QCOMPARE(q.value(0).toByteArray(), bytes);
}

void ReconcileTest::savedCharacterBytesAreStoredVerbatim()
{
    RepoFixture f;
    const poe::Character character = makeCharacter("charid0001", "CharOne");
    QVERIFY(f.characters->saveCharacterList({character}));

    const QByteArray bytes
        = R"({"id":"charid0001","name":"CharOne","realm":"pc","unmodeledField":true})";
    QVERIFY(f.characters->saveCharacter(character, bytes));

    QSqlQuery q(*f.db);
    QVERIFY(q.exec("SELECT json_data FROM characters WHERE id = 'charid0001'"));
    QVERIFY(q.next());
    QCOMPARE(q.value(0).toByteArray(), bytes);
}

void ReconcileTest::stashReadGivesTheCachedStash()
{
    RepoFixture f;
    const QByteArray bytes = readScene("stash-two-items.json");
    const auto stash = json::readStash(bytes);
    QVERIFY(stash && stash->items && !stash->items->empty());
    QVERIFY(f.stashes->saveStashList({*stash}, kRealm, kLeague));
    QVERIFY(f.stashes->saveStash(*stash, bytes, kRealm, kLeague));

    const auto read = f.stashes->getStash(stash->id, kRealm, kLeague);
    QVERIFY(read.has_value());
    QVERIFY(read->has_value());
    QCOMPARE((*read)->id, stash->id);
    QCOMPARE((*read)->name, stash->name);
    QCOMPARE((*read)->items->size(), stash->items->size());
}

// Nothing cached is a read that worked: no row, a listed row whose contents
// were never fetched, and a blob that does not parse, which is refetched
// like a blob of another payload version.
void ReconcileTest::stashReadOfNothingCachedIsNullopt()
{
    RepoFixture f;
    QVERIFY(
        f.stashes->saveStashList({makeTab("tab-listed"), makeTab("tab-garbled")}, kRealm, kLeague));
    QVERIFY(saveStashFixture(*f.stashes, makeTab("tab-garbled"), kRealm, kLeague));
    QSqlQuery q(*f.db);
    QVERIFY(q.exec("UPDATE stashes SET json_data = '{\"id\": ' WHERE id = 'tab-garbled'"));

    for (const QString id : {"tab-absent", "tab-listed", "tab-garbled"}) {
        const auto read = f.stashes->getStash(id, kRealm, kLeague);
        QVERIFY2(read.has_value(), qPrintable(id));
        QVERIFY2(!read->has_value(), qPrintable(id));
    }
}

// A cached reply this version cannot read loads nothing at start, so the log
// names the tab to refresh. A row that was never fetched is the ordinary
// case and says nothing.
void ReconcileTest::cachedStashThisVersionCannotReadIsNamedInAWarning()
{
    RepoFixture f;
    const auto tab = json::readStash(readScene("stash-veiled-suffix.json"));
    QVERIFY(tab);
    QVERIFY(f.stashes->saveStashList({*tab, makeTab("tab-other-version"), makeTab("tab-listed")},
                                     kRealm,
                                     kLeague));
    // As the game sends it now, it reads.
    QVERIFY(f.stashes->saveStash(*tab, readScene("stash-veiled-suffix.json"), kRealm, kLeague));
    QVERIFY(f.stashes->getStash(tab->id, kRealm, kLeague).value().has_value());
    // Its explicit mods as the game sent them before 3.29.
    QVERIFY(f.stashes->saveStash(*tab,
                                 withModsAsTexts(readScene("stash-veiled-suffix.json"), "items"),
                                 kRealm,
                                 kLeague));
    QVERIFY(saveStashFixture(*f.stashes, makeTab("tab-other-version"), kRealm, kLeague));
    QSqlQuery q(*f.db);
    QVERIFY(q.exec("UPDATE stashes SET json_version = json_version + 1"
                   " WHERE id = 'tab-other-version'"));

    const auto warnings = [&](const QString &id) {
        const LogCapture log(spdlog::level::warn);
        const auto read = f.stashes->getStash(id, kRealm, kLeague);
        return (read && !*read) ? warningsOf(log) : QStringList{"the read gave a stash or failed"};
    };
    const QString said("[warning] The cached items of stash tab '%1' (Reconcile League) cannot be "
                       "read by this version and were not loaded; refresh the tab to load them "
                       "again (id='%2')");
    QCOMPARE(warnings(tab->id), QStringList{said.arg(tab->name, tab->id)});
    QCOMPARE(warnings("tab-other-version"),
             QStringList{said.arg("Tab tab-other-version", "tab-other-version")});
    QCOMPARE(warnings("tab-listed"), QStringList{});
}

void ReconcileTest::stashReadsThatFailSaySo()
{
    RepoFixture f;
    QVERIFY(f.stashes->saveStashList({makeTab("tab-a")}, kRealm, kLeague));
    QVERIFY(saveStashFixture(*f.stashes, makeTab("tab-a"), kRealm, kLeague));
    QSqlQuery q(*f.db);
    QVERIFY(q.exec("DROP TABLE stashes"));

    const auto stash = f.stashes->getStash("tab-a", kRealm, kLeague);
    QVERIFY(!stash.has_value());
    QVERIFY2(stash.error().contains("stashes"), qPrintable(stash.error()));
    const auto list = f.stashes->getStashList(kRealm, kLeague);
    QVERIFY(!list.has_value());
    QVERIFY(!list.error().isEmpty());
}

void ReconcileTest::characterReadGivesTheCachedCharacter()
{
    RepoFixture f;
    const QByteArray bytes = readScene("character-wickerman.json");
    const auto character = json::readCharacter(bytes);
    QVERIFY(character && character->equipment && !character->equipment->empty());
    QVERIFY(f.characters->saveCharacterList({*character}));
    QVERIFY(f.characters->saveCharacter(*character, bytes));

    const auto read = f.characters->getCharacter(character->id);
    QVERIFY(read.has_value());
    QVERIFY(read->has_value());
    QCOMPARE((*read)->id, character->id);
    QCOMPARE((*read)->equipment->size(), character->equipment->size());
}

void ReconcileTest::characterReadOfNothingCachedIsNullopt()
{
    RepoFixture f;
    QVERIFY(f.characters->saveCharacterList(
        {makeCharacter("charid0001", "Listed"), makeCharacter("charid0002", "Garbled")}));
    QVERIFY(saveCharacterFixture(*f.characters, makeCharacter("charid0002", "Garbled")));
    QSqlQuery q(*f.db);
    QVERIFY(q.exec("UPDATE characters SET json_data = '{\"id\": ' WHERE id = 'charid0002'"));

    for (const QString id : {"charid0000", "charid0001", "charid0002"}) {
        const auto read = f.characters->getCharacter(id);
        QVERIFY2(read.has_value(), qPrintable(id));
        QVERIFY2(!read->has_value(), qPrintable(id));
    }
}

void ReconcileTest::cachedCharacterThisVersionCannotReadIsNamedInAWarning()
{
    RepoFixture f;
    const QByteArray reply = readScene("character-wickerman.json");
    const auto character = json::readCharacter(reply);
    QVERIFY(character);
    QVERIFY(f.characters->saveCharacterList({*character,
                                             makeCharacter("charid0001", "Listed"),
                                             makeCharacter("charid0003", "OtherVersion")}));

    // It reads as the game sends it now, so it is the explicit mods alone,
    // as the game sent them before 3.29, that are refused below.
    QVERIFY(f.characters->saveCharacter(*character, reply));
    QVERIFY(f.characters->getCharacter(character->id).value().has_value());
    QVERIFY(f.characters->saveCharacter(*character, withModsAsTexts(reply, "equipment")));
    QVERIFY(saveCharacterFixture(*f.characters, makeCharacter("charid0003", "OtherVersion")));
    QSqlQuery q(*f.db);
    QVERIFY(q.exec("UPDATE characters SET json_version = json_version + 1"
                   " WHERE id = 'charid0003'"));

    const auto warnings = [&](const QString &id) {
        const LogCapture log(spdlog::level::warn);
        const auto read = f.characters->getCharacter(id);
        return (read && !*read) ? warningsOf(log)
                                : QStringList{"the read gave a character or failed"};
    };
    const QString said("[warning] The cached items of character '%1' cannot be read by this "
                       "version and were not loaded; refresh the character to load them again "
                       "(id='%2')");
    QCOMPARE(warnings(character->id), QStringList{said.arg(character->name, character->id)});
    QCOMPARE(warnings("charid0003"), QStringList{said.arg("OtherVersion", "charid0003")});
    QCOMPARE(warnings("charid0001"), QStringList{});
}

void ReconcileTest::characterReadsThatFailSaySo()
{
    RepoFixture f;
    QVERIFY(f.characters->saveCharacterList({makeCharacter("charid0001", "CharOne")}));
    QSqlQuery q(*f.db);
    QVERIFY(q.exec("DROP TABLE characters"));

    const auto character = f.characters->getCharacter("charid0001");
    QVERIFY(!character.has_value());
    QVERIFY2(character.error().contains("characters"), qPrintable(character.error()));
    const auto list = f.characters->getCharacterList(kRealm);
    QVERIFY(!list.has_value());
    QVERIFY(!list.error().isEmpty());
}

ACQ_TEST_GUILESS_MAIN(ReconcileTest)

#include "tst_reconcile.moc"
