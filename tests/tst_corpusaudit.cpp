// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

// The audit of a directory of replies (#560, corpusaudit.h), on replies that
// are in the repository: the scenes, each as the game sent it or with one
// thing changed that makes the audit say something. What the audit says of
// the sample is compared with the golden files, in tst_golden.
//
// The game data is that of tests/fixtures/repoe, which names few base items
// and few mods: enough for an item with a category beside one without, and
// for a line with a mod name beside one without.

#include <QTest>

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QVariant>

#include <functional>
#include <memory>

#include "corpusaudit.h"
#include "gamedata.h"
#include "testfixtures.h"
#include "testsuite.h"

namespace {

    QByteArray repoe(const QString &name)
    {
        QFile file(QFINDTESTDATA("fixtures/repoe/" + name));
        if (!file.open(QIODevice::ReadOnly)) {
            qFatal("cannot read the game data fixture %s", qPrintable(name));
        }
        return file.readAll();
    }

    // The names a reply file has in a directory the export wrote: the kind,
    // the league and the tab's type for a stash, and a number.
    QString stashFile(int number)
    {
        return QString("stash-%1-%2.json").arg("Standard-PremiumStash").arg(number);
    }

    QString characterFile(int number)
    {
        return QString("character-%1.json").arg(number);
    }

    QJsonObject scene(const QString &name)
    {
        return QJsonDocument::fromJson(readScene(name)).object();
    }

    QByteArray written(const QJsonValue &reply)
    {
        return QJsonDocument(reply.toObject()).toJson();
    }

    // Where in a reply: keys and places in lists, from the top.
    using Place = QList<QVariant>;

    // `reply` with `key` set to `value` in the object at `place`.
    QJsonValue with(const QJsonValue &reply,
                    Place place,
                    const QString &key,
                    const QJsonValue &value)
    {
        if (place.isEmpty()) {
            QJsonObject object = reply.toObject();
            object.insert(key, value);
            return object;
        }
        const QVariant step = place.takeFirst();
        if (step.typeId() == QMetaType::Int) {
            QJsonArray list = reply.toArray();
            list[step.toInt()] = with(list[step.toInt()], place, key, value);
            return list;
        }
        QJsonObject object = reply.toObject();
        object[step.toString()] = with(object[step.toString()], place, key, value);
        return object;
    }

    // A line under a count, as the report writes it: how many, what, and the
    // example.
    QString line(int count, const QString &what, const QString &file, const QString &id = {})
    {
        return QString("  %1  %2  [%3]")
            .arg(count, 7)
            .arg(what, id.isEmpty() ? file : file + " " + id);
    }

    // The lines under the count that begins `heading`.
    QStringList under(const QStringList &part, const QString &heading)
    {
        QStringList found;
        bool below = false;
        for (const QString &text : part) {
            if (!text.startsWith("  ")) {
                below = text.startsWith(heading);
            } else if (below) {
                found << text;
            }
        }
        return found;
    }

    // The scene of two items: a body armour with a gem socketed in it, then a
    // jewel. With the game data of this suite the jewel alone has a base
    // item.
    struct TwoItems
    {
        QJsonObject reply = scene("stash-two-items.json");
        QString armour = reply["items"][0]["id"].toString();
        QString gem = reply["items"][0]["socketedItems"][0]["id"].toString();
        QString jewel = reply["items"][1]["id"].toString();
    };

} // namespace

class CorpusAuditTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();

    // Part 1.
    void aKeyTheTypesDoNotNameIsReportedWithItsPathAndItsItem();
    void theStrictReadGoesOnAndAKeyIsCountedByItsReplies();
    void aKeyUnderEachIdOfADictionaryIsOneKey();
    void aKeyLeftOutOnPurposeAndAKeyInsideCarriedJsonAreNotReported();
    void aReplyTheReaderRefusesIsNamedAndNotRead();

    // Part 2.
    void anItemWithoutACategoryIsReportedByItsFrameAndItsBaseType();
    void baseTypesThatDifferInANumberAreOneCause();
    void aLineThatReachesNoModNameIsReportedWithItsNumbersOut();

    // Part 3.
    void aLoggedLineIsReportedWithoutTheNameAndTheNote();
    void aNameIsTakenOutAsTheApplicationSaysItToo();
    void aNoteOfSeveralLinesIsTakenOutWhole();
    void whatANoteTakesOutDoesNotHideTheRestOfATabsName();

    // The whole.
    void aDirectoryIsReportedInThreeParts();
    void theScenesAddUpAndCarryNoKey();
    void theReportHoldsNoNameNoteOrTabName();

    void withoutTakesOutAPartOfTheSecretToo();
    void withoutWholeTakesOutTheWholeOnly();

private:
    std::shared_ptr<const GameData> m_game_data;
};

void CorpusAuditTest::initTestCase()
{
    m_game_data = GameData::Build({
        .item_classes = repoe("item_classes.min.json"),
        .base_items = repoe("base_items.json"),
        .stat_translations = {repoe("stat_translations.json")},
        .mods = repoe("mods.json"),
    });
    QCOMPARE(m_game_data->errors(), QStringList());
}

// A key no type names, in an item, in an item socketed in another, in a
// property of an item, in the tab's metadata and at the top of the reply:
// each is a line of its own, with the path of its key, and with the item
// that holds it where one does. The value under the key is not looked at.
void CorpusAuditTest::aKeyTheTypesDoNotNameIsReportedWithItsPathAndItsItem()
{
    const TwoItems two;
    QJsonValue reply = two.reply;
    QVERIFY(!reply["items"][0]["properties"].toArray().isEmpty());
    reply = with(reply, {"items", 1}, "notInTheModel", 1);
    reply = with(reply, {"items", 0, "socketedItems", 0}, "notInTheModel", true);
    reply = with(reply, {"items", 0, "properties", 0}, "alsoNot", "text");
    reply = with(reply, {"metadata"}, "notInTheModel", QJsonObject{{"inside", 1}});
    reply = with(reply, {}, "notInTheModel", QJsonArray{1, QJsonObject{{"inside", 2}}});

    corpus::Audit audit;
    audit.read(emptyGameData(), stashFile(1), written(reply));
    const QStringList expected{
        "replies: 1",
        "replies the application's reader refuses: 0",
        "keys the wire types do not name: 5, in 1 replies; each with the number of replies that "
        "carry it",
        line(1, "items[].notInTheModel", stashFile(1), two.jewel),
        line(1, "items[].properties[].alsoNot", stashFile(1), two.armour),
        line(1, "items[].socketedItems[].notInTheModel", stashFile(1), two.gem),
        line(1, "metadata.notInTheModel", stashFile(1)),
        line(1, "notInTheModel", stashFile(1)),
    };
    QCOMPARE(audit.strictRead().join('\n'), expected.join('\n'));
}

// The read does not end at the first key: a reply that carries one key in
// both its items and a second key beside it shows both. A key is counted
// once for a reply, however many of its items carry it, and its example is
// the first item of the first reply.
void CorpusAuditTest::theStrictReadGoesOnAndAKeyIsCountedByItsReplies()
{
    const TwoItems two;
    QJsonValue first = two.reply;
    first = with(first, {"items", 0}, "notInTheModel", 1);
    first = with(first, {"items", 0}, "otherKeyNotInTheModel", 1);
    first = with(first, {"items", 1}, "notInTheModel", 1);
    const QJsonValue second = with(two.reply, {"items", 1}, "notInTheModel", 1);

    corpus::Audit audit;
    audit.read(emptyGameData(), stashFile(1), written(first));
    audit.read(emptyGameData(), stashFile(2), written(second));
    audit.read(emptyGameData(), stashFile(3), written(two.reply));
    const QStringList expected{
        "replies: 3",
        "replies the application's reader refuses: 0",
        "keys the wire types do not name: 2, in 2 replies; each with the number of replies that "
        "carry it",
        line(2, "items[].notInTheModel", stashFile(1), two.armour),
        line(1, "items[].otherKeyNotInTheModel", stashFile(1), two.armour),
    };
    QCOMPARE(audit.strictRead().join('\n'), expected.join('\n'));
}

// A character's passives describe each jewel under the place of its socket,
// a number. A key in two of them is one key.
void CorpusAuditTest::aKeyUnderEachIdOfADictionaryIsOneKey()
{
    QJsonValue reply = scene("character-guardian.json");
    const QStringList sockets = reply["passives"]["jewel_data"].toObject().keys();
    QVERIFY(sockets.size() >= 2);
    for (const QString &socket : sockets.first(2)) {
        reply = with(reply, {"passives", "jewel_data", socket}, "notInTheModel", 1);
    }

    corpus::Audit audit;
    audit.read(emptyGameData(), characterFile(1), written(reply));
    QCOMPARE(under(audit.strictRead(), "keys the wire types do not name").join('\n'),
             line(1, "passives.jewel_data.#.notInTheModel", characterFile(1)));
}

// A key the types name as skipped (#422) is not one they do not name, and
// neither is a key inside a value the types carry as it came (a tab's
// layout).
void CorpusAuditTest::aKeyLeftOutOnPurposeAndAKeyInsideCarriedJsonAreNotReported()
{
    QJsonValue reply = TwoItems().reply;
    reply = with(reply, {"items", 0}, "foreseeing", true);
    reply = with(reply, {"metadata"}, "layout", QJsonObject{{"notInTheModel", 1}});

    corpus::Audit audit;
    audit.read(emptyGameData(), stashFile(1), written(reply));
    // The reply is read: one the reader refuses shows no key either.
    const QStringList expected{
        "replies: 1",
        "replies the application's reader refuses: 0",
        "keys the wire types do not name: 0, in 0 replies; each with the number of replies that "
        "carry it",
    };
    QCOMPARE(audit.strictRead().join('\n'), expected.join('\n'));
    QCOMPARE(audit.census().first(), QString("items, with those socketed in others: 3"));
}

// A reply the application's reader refuses, here one whose items are a
// number, is named. Nothing of it is counted.
void CorpusAuditTest::aReplyTheReaderRefusesIsNamedAndNotRead()
{
    const QJsonValue reply = with(TwoItems().reply, {}, "items", 5);

    corpus::Audit audit;
    audit.read(emptyGameData(), stashFile(1), written(reply));
    const QStringList expected{
        "replies: 1",
        "replies the application's reader refuses: 1",
        "  [" + stashFile(1) + "]",
        "keys the wire types do not name: 0, in 0 replies; each with the number of replies that "
        "carry it",
    };
    QCOMPARE(audit.strictRead().join('\n'), expected.join('\n'));
    QCOMPARE(audit.census().first(), QString("items, with those socketed in others: 0"));
}

// The armour and the gem in it have no base item in this suite's game data,
// and so no category; the jewel has one. Each of the two is a line, with its
// frame type, its base type as the reply sent it, and its own id.
void CorpusAuditTest::anItemWithoutACategoryIsReportedByItsFrameAndItsBaseType()
{
    const TwoItems two;
    corpus::Audit audit;
    audit.read(*m_game_data, stashFile(1), written(two.reply));
    const QStringList census = audit.census();
    QVERIFY2(census.contains("items without a category: 2"), qPrintable(census.join('\n')));
    const QStringList expected{
        line(1, "frame type 2, base type Loricated Ringmail", stashFile(1), two.armour),
        line(1, "frame type 4, base type Iron Will Support", stashFile(1), two.gem),
    };
    QCOMPARE(under(census, "items without a category").join('\n'), expected.join('\n'));
}

// Two blighted maps of two tiers are one cause: with no game data neither
// has a category, and their base types differ in a number alone.
void CorpusAuditTest::baseTypesThatDifferInANumberAreOneCause()
{
    const QJsonObject reply = scene("stash-blighted-maps.json");
    QCOMPARE(reply["items"][0]["baseType"].toString(), QString("Blighted Map (Tier 1)"));
    QCOMPARE(reply["items"][1]["baseType"].toString(), QString("Blighted Map (Tier 11)"));

    corpus::Audit audit;
    audit.read(emptyGameData(), stashFile(1), written(reply));
    QCOMPARE(under(audit.census(), "items without a category").join('\n'),
             line(2,
                  "frame type 0, base type Blighted Map (Tier #)",
                  stashFile(1),
                  reply["items"][0]["id"].toString()));
}

// The gem's two lines describe the gem and reach no mod name: each is a
// line, its number written "#", with the gem's id and not the id of the
// armour the gem sits in.
void CorpusAuditTest::aLineThatReachesNoModNameIsReportedWithItsNumbersOut()
{
    const TwoItems two;
    corpus::Audit audit;
    audit.read(*m_game_data, stashFile(1), written(two.reply));
    const QStringList census = audit.census();
    QVERIFY2(census.contains("mod lines that reach no mod name: 2, 2 of them different"),
             qPrintable(census.join('\n')));
    const QStringList expected{
        line(1,
             "Strength's Damage bonus applies to all Spell Damage as well for Supported Skills",
             stashFile(1),
             two.gem),
        line(1, "Supported Skills deal #% increased Spell Damage", stashFile(1), two.gem),
    };
    QCOMPARE(under(census, "mod lines that reach no mod name").join('\n'), expected.join('\n'));
}

// What the application logs of an item quotes the item: its name where a
// mod line is flagged in a way the code does not expect, and its note where
// the note is written as a price and is none (#568). The report has the
// message without either, and the item's id.
void CorpusAuditTest::aLoggedLineIsReportedWithoutTheNameAndTheNote()
{
    const TwoItems two;
    QJsonValue reply = two.reply;
    reply = with(reply,
                 {"items", 0, "explicitMods", 0},
                 "flags",
                 QJsonObject{{"fractured", true}, {"mutated", true}});
    reply = with(reply, {"items", 1}, "note", "~c/o 5 chaos");
    const QString mod = reply["items"][0]["explicitMods"][0]["description"].toString();
    QVERIFY(!mod.isEmpty());

    corpus::Audit audit;
    audit.read(*m_game_data, stashFile(1), written(reply));
    const QStringList expected{
        "lines logged: 2, 2 of them different",
        line(1,
             "[error] The game's price text '<note>' is not read as a price: the trade site "
             "ignores '<note>' (current offer)",
             stashFile(1),
             two.jewel),
        line(1,
             "[warning] Modifier on <name> is explicit fractured+mutated: " + mod,
             stashFile(1),
             two.armour),
    };
    QCOMPARE(audit.logged().join('\n'), expected.join('\n'));
}

// The game can put markup before a name, and the application keeps and says
// the name without it: of an item without an id (#655) it says the name and
// the type. The report holds the name in neither form.
void CorpusAuditTest::aNameIsTakenOutAsTheApplicationSaysItToo()
{
    const TwoItems two;
    const QString name = two.reply["items"][0]["name"].toString();
    const QString type = two.reply["items"][0]["typeLine"].toString();
    QVERIFY(!name.isEmpty() && !type.isEmpty());
    QJsonValue reply = two.reply;
    reply = with(reply, {"items", 0}, "name", "<<set:MS>><<set:M>><<set:S>>" + name);
    reply = with(reply, {"items", 0}, "id", QJsonValue(QJsonValue::Undefined));
    QVERIFY(!reply["items"][0].toObject().contains("id"));

    corpus::Audit audit;
    audit.read(*m_game_data, stashFile(1), written(reply));
    const QStringList logged = audit.logged();
    QCOMPARE(logged.size(), 2);
    QCOMPARE(logged.first(), QString("lines logged: 1, 1 of them different"));
    const QString said = "[error] <name> " + type + " in ";
    QVERIFY2(logged.last().contains(said), qPrintable(logged.last()));
    QVERIFY2(logged.last().endsWith("[" + stashFile(1) + " an item without an id]"),
             qPrintable(logged.last()));
    QVERIFY2(!audit.report().join('\n').contains(name), qPrintable(logged.last()));
}

// A logged line is written on one line, its line breaks as "\n", and a note
// is looked for in it as it stands there: the parts of a note between its
// line breaks go with it, however short they are.
void CorpusAuditTest::aNoteOfSeveralLinesIsTakenOutWhole()
{
    const TwoItems two;
    const QJsonValue reply = with(two.reply, {"items", 1}, "note", "~c/o\n1\nzq");

    corpus::Audit audit;
    audit.read(*m_game_data, stashFile(1), written(reply));
    const QStringList expected{
        "lines logged: 1, 1 of them different",
        line(1,
             "[error] The game's price text '<note>' is not read as a price: the trade site "
             "ignores '<note>' (current offer)",
             stashFile(1),
             two.jewel),
    };
    QCOMPARE(audit.logged().join('\n'), expected.join('\n'));
}

// A note and the name of its tab that begin alike, both written as a price.
// The note takes the beginning of the tab's name out of a line that says
// the name, and what is left of the name is three characters, too few to be
// looked for. Each is looked for in the line as it was logged, so the rest
// of the name goes as well.
void CorpusAuditTest::whatANoteTakesOutDoesNotHideTheRestOfATabsName()
{
    const TwoItems two;
    const QString type = two.reply["items"][0]["typeLine"].toString();
    QJsonValue reply = with(two.reply, {}, "name", "~price 1 div");
    reply = with(reply, {"items", 0}, "note", "~price 1 chaos");
    reply = with(reply, {"items", 0}, "id", QJsonValue(QJsonValue::Undefined));

    corpus::Audit audit;
    audit.read(*m_game_data, stashFile(1), written(reply));
    const QStringList logged = audit.logged();
    QCOMPARE(logged.size(), 2);
    const QString said = "[error] <name> " + type + " in #";
    QVERIFY2(logged.last().contains(said), qPrintable(logged.last()));
    QVERIFY2(logged.last().contains(", \"<note><tab>\" has no id"), qPrintable(logged.last()));
    QVERIFY2(!logged.last().contains("div"), qPrintable(logged.last()));
}

// A directory as the export writes one, with one reply that holds a key no
// type names, an item without a category and a line that reaches no mod
// name: the report has its three parts in order, and each of the three is
// in it with the reply's file and the item's id.
void CorpusAuditTest::aDirectoryIsReportedInThreeParts()
{
    const TwoItems two;
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto write = [&dir](const QString &name, const QByteArray &json) {
        QFile file(QDir(dir.path()).filePath(name));
        return file.open(QIODevice::WriteOnly) && (file.write(json) == json.size());
    };
    QVERIFY(write(stashFile(1), written(with(two.reply, {"items", 1}, "notInTheModel", 1))));
    QVERIFY(write(characterFile(1), readScene("character-wickerman.json")));
    QVERIFY(write("not-a-reply.json", "{}"));

    const QStringList report = corpus::auditOf(*m_game_data, QDir(dir.path()))->report();
    const QStringList headings = report.filter(QRegularExpression("^[0-9]\\. "));
    QCOMPARE(headings,
             (QStringList{
                 "1. Strict read",
                 "2. Census",
                 "3. Logged at warning or above while the items were built and written out",
             }));
    QCOMPARE(report.first(), headings.first());
    QCOMPARE(report.at(1), QString("replies: 2"));
    for (const QString &expected : {
             line(1, "items[].notInTheModel", stashFile(1), two.jewel),
             line(1, "frame type 4, base type Iron Will Support", stashFile(1), two.gem),
             line(1, "Supported Skills deal #% increased Spell Damage", stashFile(1), two.gem),
             QString("lines logged: 0, 0 of them different"),
         }) {
        QVERIFY2(report.contains(expected), qPrintable(expected + "\n" + report.join('\n')));
    }
    // Each part is the lines the audit gives for it, and nothing else.
    const auto audit = corpus::auditOf(*m_game_data, QDir(dir.path()));
    QCOMPARE(report.size(),
             3 + audit->strictRead().size() + audit->census().size() + audit->logged().size() + 2);
}

// Over every scene as it is: no key is reported, which is what tst_payloads
// says of them, and under each count of the census the lines add up to the
// count.
void CorpusAuditTest::theScenesAddUpAndCarryNoKey()
{
    const QDir scenes(QFINDTESTDATA("fixtures/scenes"));
    const auto audit = corpus::auditOf(*m_game_data, scenes);
    const QStringList files = scenes.entryList({"stash-*.json", "character-*.json"}, QDir::Files);
    QVERIFY(files.size() >= 10);
    const QStringList expected{
        QString("replies: %1").arg(files.size()),
        "replies the application's reader refuses: 0",
        "keys the wire types do not name: 0, in 0 replies; each with the number of replies that "
        "carry it",
    };
    QCOMPARE(audit->strictRead().join('\n'), expected.join('\n'));

    const QStringList census = audit->census();
    static const QRegularExpression count(": ([0-9]+)");
    int listed = 0;
    for (const QString &heading : census) {
        const QStringList lines = under(census, heading);
        if (heading.startsWith("  ") || lines.isEmpty()) {
            continue;
        }
        int sum = 0;
        for (const QString &text : lines) {
            sum += text.trimmed().section(' ', 0, 0).toInt();
        }
        QCOMPARE(QString("%1 under '%2'").arg(sum).arg(heading),
                 QString("%1 under '%2'").arg(count.match(heading).captured(1), heading));
        ++listed;
    }
    // Without a category, without a mod name, under their own text, and
    // properties that are not a number: the scenes show all four.
    QCOMPARE(listed, 4);
}

// No line of the report holds the name of a tab, an item's own name or a
// note. The scenes are read as they are, two of them tabs named as a price,
// beside the reply whose logged lines quote a name and a note.
void CorpusAuditTest::theReportHoldsNoNameNoteOrTabName()
{
    const TwoItems two;
    QJsonValue logging = two.reply;
    logging = with(logging,
                   {"items", 0, "explicitMods", 0},
                   "flags",
                   QJsonObject{{"fractured", true}, {"mutated", true}});
    logging = with(logging, {"items", 1}, "note", "~c/o 5 chaos");
    QList<QJsonObject> replies{logging.toObject()};
    const QDir scenes(QFINDTESTDATA("fixtures/scenes"));
    for (const QString &name : scenes.entryList({"stash-*.json"}, QDir::Files)) {
        replies << scene(name);
    }

    corpus::Audit audit;
    QStringList secrets;
    const std::function<void(const QJsonArray &)> add_items = [&](const QJsonArray &items) {
        for (const QJsonValue &item : items) {
            secrets << item["name"].toString() << item["note"].toString();
            add_items(item["socketedItems"].toArray());
        }
    };
    for (qsizetype i = 0; i < replies.size(); ++i) {
        audit.read(*m_game_data, stashFile(static_cast<int>(i) + 1), written(replies[i]));
        secrets << replies[i]["name"].toString();
        add_items(replies[i]["items"].toArray());
    }
    secrets.removeAll(QString());
    secrets.removeDuplicates();
    QVERIFY(secrets.contains("~c/o 5 chaos"));
    QVERIFY(secrets.contains(two.reply["name"].toString()));
    QVERIFY(secrets.contains(two.reply["items"][0]["name"].toString()));
    QVERIFY(secrets.size() > 20);

    // A name of fewer than four characters, such as the tab "1" of a scene,
    // cannot be looked for in the whole report: corpus::without says what
    // becomes of one in a logged line.
    const QStringList report = audit.report();
    QCOMPARE(report.filter("lines logged: 2").size(), 1);
    for (const QString &secret : secrets) {
        if (secret.size() < 4) {
            continue;
        }
        const QStringList holding = report.filter(secret);
        QVERIFY2(holding.isEmpty(), qPrintable(secret + "\n" + holding.join('\n')));
    }
}

void CorpusAuditTest::withoutTakesOutAPartOfTheSecretToo()
{
    const QString note = "keep ~b/o 5 chaos for now";
    // The part a message quotes, and the whole.
    QCOMPARE(corpus::without("The game's price text '~b/o 5 chaos' is not read", note, "<note>"),
             QString("The game's price text '<note>' is not read"));
    QCOMPARE(corpus::without("said: keep ~b/o 5 chaos for now.", note, "<note>"),
             QString("said: <note>."));
    // Fewer than four characters in a row are no part of it; four that the
    // text happens to share with it go too, here "s for ".
    QCOMPARE(corpus::without("chats", note, "<note>"), QString("chats"));
    QCOMPARE(corpus::without("it stays for a while", note, "<note>"),
             QString("it stay<note>a while"));
    // A run can begin inside another and end after it: of a note with a
    // price in quotes and a second price, a message quotes the second. The
    // run from the quote before it ends at the "1"; the run from the "~"
    // reaches the end, and both go.
    QCOMPARE(corpus::without("The game's price text '~c/o 1 ax' is not read",
                             "Selling '~c/o 1' ~c/o 1 ax",
                             "<note>"),
             QString("The game's price text<note>' is not read"));
    // A short secret goes where it stands alone, and only there.
    QCOMPARE(corpus::without("Cannot say: C, 4 and 14", "C", "<tab>"),
             QString("Cannot say: <tab>, 4 and 14"));
    QCOMPARE(corpus::without("Cannot say: C, 4 and 14", "4", "<tab>"),
             QString("Cannot say: C, <tab> and 14"));
    QCOMPARE(corpus::without("nothing to take", QString(), "<tab>"), QString("nothing to take"));
}

void CorpusAuditTest::withoutWholeTakesOutTheWholeOnly()
{
    QCOMPARE(corpus::withoutWhole("Modifier on Lightning Coil is odd: +10% to Lightning Resistance",
                                  "Lightning Coil",
                                  "<name>"),
             QString("Modifier on <name> is odd: +10% to Lightning Resistance"));
    QCOMPARE(corpus::withoutWhole("Voices, and Voices again; not Voicesx", "Voices", "<name>"),
             QString("<name>, and <name> again; not Voicesx"));
    QCOMPARE(corpus::withoutWhole("nothing to take", QString(), "<name>"),
             QString("nothing to take"));
}

ACQ_TEST_GUILESS_MAIN(CorpusAuditTest)
#include "tst_corpusaudit.moc"
