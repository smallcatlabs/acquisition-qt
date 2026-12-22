// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

// Golden tests over the real replies in tests/fixtures/payloads (#246). Each
// reply is turned into items by the application's own walk, and what the
// items become (their fields, mod table, tooltip, Path of Building text and
// forum shop, and what the application logged at warning or above for each)
// is written out as text by corpusdump.h and compared with the file of the
// same name in tests/fixtures/payloads-golden.
//
// A failure prints the lines that differ. If the change is intended, run
//   ACQ_UPDATE_GOLDEN=1 acq_tests tst_golden
// which rewrites the files, and review the difference like any other.
//
// The game data is the excerpt in tests/fixtures/payloads-repoe, cut by
// corpus_gamedata, which also shows that the excerpt gives the same result
// as the whole game data. A change to how mod lines are matched can make an
// item use an entry the excerpt lacks; see that directory's README.
//
// The Path of Exile 2 characters of tests/fixtures/scenes are read the same
// way (#644), with the excerpt of that game's data in
// tests/fixtures/poe2-repoe, and compared with tests/fixtures/poe2-golden.

#include <QTest>

#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>

#include <spdlog/spdlog.h>

#include "corpusaudit.h"
#include "corpusdump.h"
#include "testfixtures.h"
#include "testsuite.h"
#include "transcriptchanges.h"

namespace {

    QDir payloadDir()
    {
        return QDir(QFINDTESTDATA("fixtures/payloads"));
    }

    QDir fixtureDir(const char *name)
    {
        return QDir(payloadDir().filePath(QString("../") + name));
    }

    // The real replies of one game, the game data they are read with and the
    // golden files of what they become.
    struct Sample
    {
        poe::Game game;
        const char *replies;
        const char *game_data;
        const char *golden;

        QStringList files() const { return corpus::payloadFiles(fixtureDir(replies), game); }
    };

    constexpr Sample kPoe1{poe::Game::PathOfExile1, "payloads", "payloads-repoe", "payloads-golden"};
    constexpr Sample kPoe2{poe::Game::PathOfExile2, "scenes", "poe2-repoe", "poe2-golden"};

    bool updating()
    {
        return !qEnvironmentVariableIsEmpty("ACQ_UPDATE_GOLDEN");
    }

    // The lines of a golden file; an empty list if there is none.
    QStringList readGolden(const QString &name, const Sample &sample = kPoe1)
    {
        QFile file(fixtureDir(sample.golden).filePath(name));
        if (!file.open(QIODevice::ReadOnly)) {
            return {};
        }
        QStringList lines = QString::fromUtf8(file.readAll()).split('\n');
        for (QString &line : lines) {
            if (line.endsWith('\r')) {
                line.chop(1); // a checkout that converted the line ends
            }
        }
        if (!lines.isEmpty() && lines.last().isEmpty()) {
            lines.removeLast();
        }
        return lines;
    }

    void writeGolden(const QString &name, const QStringList &lines, const Sample &sample)
    {
        const QDir dir = fixtureDir(sample.golden);
        QDir().mkpath(dir.absolutePath());
        QFile file(dir.filePath(name));
        if (!file.open(QIODevice::WriteOnly)) {
            qFatal("cannot write %s", qPrintable(file.fileName()));
        }
        file.write((lines.join('\n') + '\n').toUtf8());
    }

    // Empty when `actual` is what the golden file `name` holds; otherwise
    // what to tell the reader. In update mode the file is rewritten instead.
    QString goldenMismatch(const QString &name,
                           const QStringList &actual,
                           const Sample &sample = kPoe1)
    {
        if (updating()) {
            writeGolden(name, actual, sample);
            return {};
        }
        const QStringList expected = readGolden(name, sample);
        if (expected == actual) {
            return {};
        }
        if (expected.isEmpty()) {
            return QString("there is no golden file %1; ACQ_UPDATE_GOLDEN=1 writes it").arg(name);
        }
        QStringList changes = viewTranscriptChanges(expected, actual, {});
        const qsizetype count = changes.size();
        if (count > 40) {
            changes = changes.first(40);
            changes << QString("... and %1 more lines").arg(count - 40);
        }
        return QString("%1 differs from the golden file (- golden, + now). If the change is "
                       "intended, ACQ_UPDATE_GOLDEN=1 rewrites the files:\n")
                   .arg(name)
               + changes.join('\n');
    }

    QString goldenName(const QString &payload)
    {
        return QFileInfo(payload).completeBaseName() + ".txt";
    }

    // A stash scene (tests/fixtures/scenes), read as the application reads a
    // reply. The tests below change one value of it where no reply at hand
    // makes the application log.
    poe::StashTab sceneStash(const QString &name)
    {
        const auto stash = json::readStash(readScene(name));
        if (!stash) {
            qFatal("cannot parse the scene %s", qPrintable(name));
        }
        return *stash;
    }

    // The parts of a reply's dump: its first lines, each item's, and the
    // forum shop's. An empty line stands between two parts and nowhere else.
    QList<QStringList> partsOf(const QStringList &dump)
    {
        QList<QStringList> parts{QStringList()};
        for (const QString &line : dump) {
            if (line.isEmpty()) {
                parts.append(QStringList());
            } else {
                parts.last() << line;
            }
        }
        return parts;
    }

    // The lines of a dump that say what was logged: each heading and the
    // indented lines under it.
    QStringList loggedIn(const QStringList &lines)
    {
        QStringList logged;
        bool under_a_heading = false;
        for (const QString &line : lines) {
            under_a_heading = line.startsWith("logged while ")
                              || (under_a_heading && line.startsWith("  "));
            if (under_a_heading) {
                logged << line;
            }
        }
        return logged;
    }

} // namespace

class GoldenTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();

    void payloadBecomesWhatItDid_data();
    void payloadBecomesWhatItDid();
    void censusIsWhatItWas_data() { bothGames(); }
    void censusIsWhatItWas();
    void everyGoldenFileHasItsPayload_data() { bothGames(); }
    void everyGoldenFileHasItsPayload();
    // #644.
    void everyModOfAPoe2ItemHasAModName();
    // #560: the audit, run on the sample, against what is pinned above.
    void theAuditSaysOfTheSampleWhatTheGoldenFilesSay();

    // The comparisons above are only worth something if they can fail.
    void aChangedLineIsReported();
    void aMissingGoldenFileIsReported();
    void theGameDataReachesTheItems();

    // #390.
    void aNameWithSeveralClassesGetsTheSameOneWhateverElseIsLoaded();

    // #560: what the application logs for a reply is in the reply's dump.
    void aLineLoggedWhileAnItemIsBuiltIsUnderThatItem();
    void everyItemSaysWhatIsLoggedAboutItEveryTimeTheReplyIsRead();
    void aLineLoggedWhileAnItemIsWrittenOutIsUnderThatItem();
    void aLineLoggedWhileTheShopIsRenderedIsUnderTheShop();
    void aLineBelowWarningIsNotInTheDump();

private:
    static void bothGames()
    {
        QTest::addColumn<bool>("poe2");
        QTest::newRow("Path of Exile 1") << false;
        QTest::newRow("Path of Exile 2") << true;
    }

    const GameData &gameDataOf(const Sample &sample) const
    {
        return (sample.game == poe::Game::PathOfExile2) ? *m_poe2_game_data : *m_game_data;
    }

    corpus::Reply replyOf(const QString &file, const Sample &sample = kPoe1) const
    {
        return corpus::readReply(gameDataOf(sample),
                                 file,
                                 corpus::readFile(fixtureDir(sample.replies).filePath(file)));
    }

    std::shared_ptr<const GameData> m_game_data;
    std::shared_ptr<const GameData> m_poe2_game_data;
};

void GoldenTest::initTestCase()
{
    QVERIFY(payloadDir().exists());
    // ACQ_GOLDEN_GAMEDATA names a directory of the whole game data to run
    // on in place of the excerpt (the README in payloads-repoe says when).
    const QString whole = qEnvironmentVariable("ACQ_GOLDEN_GAMEDATA");
    const QDir game_data = whole.isEmpty() ? fixtureDir("payloads-repoe") : QDir(whole);
    QVERIFY2(game_data.exists("base_items.min.json"), qPrintable(game_data.absolutePath()));
    m_game_data = corpus::loadGameData(game_data);
    m_poe2_game_data = corpus::loadGameData(fixtureDir(kPoe2.game_data), kPoe2.game);
    QVERIFY(!kPoe2.files().isEmpty());
    if (updating()) {
        qWarning("ACQ_UPDATE_GOLDEN is set: the golden files are being rewritten, not checked");
    }
}

void GoldenTest::payloadBecomesWhatItDid_data()
{
    QTest::addColumn<QString>("file");
    QTest::addColumn<bool>("poe2");
    for (const Sample &sample : {kPoe1, kPoe2}) {
        for (const QString &name : sample.files()) {
            QTest::newRow(qPrintable(name)) << name << (sample.game == poe::Game::PathOfExile2);
        }
    }
}

void GoldenTest::payloadBecomesWhatItDid()
{
    QFETCH(QString, file);
    QFETCH(bool, poe2);
    const Sample &sample = poe2 ? kPoe2 : kPoe1;
    const QString mismatch = goldenMismatch(goldenName(file), replyOf(file, sample).dump, sample);
    QVERIFY2(mismatch.isEmpty(), qPrintable(mismatch));
}

void GoldenTest::censusIsWhatItWas()
{
    QFETCH(bool, poe2);
    const Sample &sample = poe2 ? kPoe2 : kPoe1;
    corpus::Census census;
    for (const QString &name : sample.files()) {
        census.add(gameDataOf(sample), replyOf(name, sample).items);
    }
    const QString mismatch = goldenMismatch("census.txt", census.lines(), sample);
    QVERIFY2(mismatch.isEmpty(), qPrintable(mismatch));
}

void GoldenTest::everyGoldenFileHasItsPayload()
{
    QFETCH(bool, poe2);
    const Sample &sample = poe2 ? kPoe2 : kPoe1;
    QStringList expected{"census.txt"};
    for (const QString &name : sample.files()) {
        expected << goldenName(name);
    }
    expected.sort();
    QDir golden = fixtureDir(sample.golden);
    if (updating()) {
        // The sample has gained or lost files: the golden files of those it
        // has were written above, and those of files it no longer has go.
        for (const QString &name : golden.entryList({"*.txt"}, QDir::Files)) {
            if (!expected.contains(name)) {
                QVERIFY2(golden.remove(name), qPrintable(name));
            }
        }
    }
    QStringList found = golden.entryList({"*.txt"}, QDir::Files);
    found.sort();
    QCOMPARE(found, expected);
}

// Every mod line of the Path of Exile 2 characters is found by a mod name of
// that game's data. Said here too, because ACQ_UPDATE_GOLDEN would accept a
// census that says otherwise. Two kinds are not, by design: a rune's own
// description, which is dropped as any currency's lines are
// (Item::unnamed_lines), and a "Bonded:" line, which stays under its own
// text (#645).
void GoldenTest::everyModOfAPoe2ItemHasAModName()
{
    QStringList unnamed;
    int items_seen = 0;
    for (const QString &name : kPoe2.files()) {
        const Items items = replyOf(name, kPoe2).items;
        items_seen += static_cast<int>(items.size());
        const auto listed = [&](corpus::Census::Listed what, size_t at, const QString &text) {
            if (what == corpus::Census::Listed::TextProperty) {
                return;
            }
            if (items[at]->unnamed_lines() != UnnamedLine::Dropped && !text.startsWith("Bonded:")) {
                unnamed << items[at]->PrettyName() + ": " + text;
            }
        };
        corpus::Census().add(*m_poe2_game_data, items, listed);
    }
    QVERIFY(items_seen > 40);
    QVERIFY2(unnamed.isEmpty(), qPrintable(unnamed.join('\n')));
}

// The audit (corpusaudit.h) reads the sample as corpus_audit reads a store's
// replies. What it says of the sample is not written down a second time: its
// census is census.txt's counts, each of the lists under them adds up to its
// count, its logged lines are as many as the golden files hold, and it finds
// no key the wire types do not name, as tst_payloads finds none.
void GoldenTest::theAuditSaysOfTheSampleWhatTheGoldenFilesSay()
{
    const QStringList files = corpus::payloadFiles(payloadDir());
    const auto audit = corpus::auditOf(*m_game_data, payloadDir());

    const QStringList strict{
        QString("replies: %1").arg(files.size()),
        "replies the application's reader refuses: 0",
        "keys the wire types do not name: 0, in 0 replies; each with the number of replies that "
        "carry it",
    };
    QCOMPARE(audit->strictRead().join('\n'), strict.join('\n'));

    // A count is a line that does not begin with two spaces; what a count
    // lists follows it, and does.
    static const QRegularExpression first_number(": ([0-9]+)");
    const auto counts = [](const QStringList &lines) {
        QStringList found;
        for (const QString &line : lines) {
            if (!line.startsWith("  ")) {
                found << line;
            }
        }
        return found;
    };
    // The numbers the lines listed under each count begin with, added up; -1
    // for a count that lists nothing.
    const auto listed = [](const QStringList &lines) {
        QList<int> sums;
        for (const QString &line : lines) {
            if (!line.startsWith("  ")) {
                sums << -1;
            } else if (!sums.isEmpty()) {
                const int count = line.trimmed().section(' ', 0, 0).toInt();
                sums.last() = std::max(sums.last(), 0) + count;
            }
        }
        return sums;
    };
    const QStringList golden = readGolden("census.txt");
    const QStringList census = audit->census();
    QCOMPARE(counts(census).join('\n'), counts(golden).join('\n'));
    const QStringList headings = counts(census);
    const QList<int> sums = listed(census);
    const QList<int> golden_lists = listed(golden);
    QCOMPARE(sums.size(), headings.size());
    for (qsizetype i = 0; i < headings.size(); ++i) {
        const int count = first_number.match(headings[i]).captured(1).toInt();
        // A count the census lists something under is one the audit says
        // the causes of, all of them.
        const bool lists = (golden_lists.value(i, -1) >= 0);
        QVERIFY2(sums[i] == (lists ? count : -1),
                 qPrintable(QString("%1 listed under '%2'").arg(sums[i]).arg(headings[i])));
    }

    qsizetype logged = 0;
    for (const QString &name : files) {
        for (const QString &line : loggedIn(readGolden(goldenName(name)))) {
            logged += line.startsWith("logged while ") ? 0 : 1;
        }
    }
    const QStringList said = audit->logged();
    QVERIFY2(said.first().startsWith(QString("lines logged: %1, ").arg(logged)),
             qPrintable(said.first()));
    QCOMPARE(listed(said).value(0), (logged > 0) ? static_cast<int>(logged) : -1);
}

void GoldenTest::aChangedLineIsReported()
{
    if (updating()) {
        QSKIP("the golden files are being rewritten");
    }
    const QString file = corpus::payloadFiles(payloadDir()).first();
    QStringList dump = replyOf(file).dump;
    QVERIFY(goldenMismatch(goldenName(file), dump).isEmpty());

    const qsizetype line = dump.indexOf(QRegularExpression("^frame type .*"));
    QVERIFY(line >= 0);
    const QString before = dump[line];
    dump[line] += " and something new";
    const QString mismatch = goldenMismatch(goldenName(file), dump);
    QVERIFY2(mismatch.contains("- " + before), qPrintable(mismatch));
    QVERIFY2(mismatch.contains("+ " + before + " and something new"), qPrintable(mismatch));
}

void GoldenTest::aMissingGoldenFileIsReported()
{
    if (updating()) {
        QSKIP("the golden files are being rewritten");
    }
    const QString mismatch = goldenMismatch("no-such-payload.txt", {"a line"});
    QVERIFY2(mismatch.contains("there is no golden file"), qPrintable(mismatch));
}

void GoldenTest::theGameDataReachesTheItems()
{
    // Golden files written without game data would hold items with no
    // category and empty mod tables, and would still compare equal.
    int categorised = 0;
    int with_mods = 0;
    int items_seen = 0;
    for (const QString &name : corpus::payloadFiles(payloadDir())) {
        for (const auto &item : replyOf(name).items) {
            ++items_seen;
            categorised += item->category().isEmpty() ? 0 : 1;
            with_mods += item->mod_table().empty() ? 0 : 1;
        }
    }
    QVERIFY(items_seen > 100);
    QVERIFY2(categorised * 10 > items_seen * 9,
             qPrintable(QString("%1 of %2 items have a category").arg(categorised).arg(items_seen)));
    QVERIFY2(with_mods * 3 > items_seen,
             qPrintable(QString("%1 of %2 items have a mod table").arg(with_mods).arg(items_seen)));
}

// The game data gives some names entries of several item classes. Which one
// an item of that name gets, where its frame does not choose (#562), must
// not depend on what else is loaded, or on the order the entries are written
// in: it is the entry whose key comes last. The three names have a file of
// their own (tests/fixtures/repoe), so that the test does not depend on which
// items the sample holds; items of these names say which class is meant in
// other ways (the resonators carry a stack size, the invitation a quest
// item's frame). The entries they are loaded beside are those of the same
// directory and then the excerpt's, however many it has.
void GoldenTest::aNameWithSeveralClassesGetsTheSameOneWhateverElseIsLoaded()
{
    const QDir game_data = fixtureDir("payloads-repoe");
    const std::map<QString, QString> expected{
        {"Polaric Invitation", "quest items"},
        {"Potent Chaotic Resonator", "delve stackable socketable currency"},
        {"Powerful Alchemical Resonator", "delve stackable socketable currency"},
    };

    // Base item entries as written, with whether each is of one of the
    // names. An entry is taken once: the two files share some.
    QSet<QString> taken;
    const auto entries_of = [&expected, &taken](const QString &file, bool named) {
        const QJsonObject all = QJsonDocument::fromJson(corpus::readFile(file)).object();
        QStringList found;
        for (auto entry = all.begin(); entry != all.end(); ++entry) {
            const QJsonObject value = entry.value().toObject();
            if (expected.contains(value.value("name").toString()) == named
                && !taken.contains(entry.key())) {
                taken.insert(entry.key());
                found << '"' + entry.key()
                             + "\":" + QJsonDocument(value).toJson(QJsonDocument::Compact);
            }
        }
        return found;
    };
    const QStringList theirs = entries_of(fixtureDir("repoe").filePath(
                                              "base_items_several_classes.json"),
                                          true);
    const QStringList fixed = entries_of(fixtureDir("repoe").filePath("base_items.json"), false);
    const QStringList others = fixed + entries_of(game_data.filePath("base_items.min.json"), false);
    QCOMPARE(theirs.size(), 6); // two entries for each name
    QVERIFY(fixed.size() >= 12);

    // Beside more and more of the other entries, and written in either
    // order: a table that yields its entries in another order each time.
    QStringList seen;
    for (const qsizetype beside : {0, 1, 2, 3, 5, 8, 13, 21, 34, 55, 89, 144}) {
        if (beside > others.size()) {
            break;
        }
        for (const bool reversed : {false, true}) {
            QStringList entries = theirs + others.first(beside);
            if (reversed) {
                std::reverse(entries.begin(), entries.end());
            }
            const auto data = GameData::Build({
                .item_classes = corpus::readFile(game_data.filePath("item_classes.min.json")),
                .base_items = ('{' + entries.join(',') + '}').toUtf8(),
            });
            for (const auto &[name, category] : expected) {
                if (data->ClassOf(name, std::nullopt, std::nullopt).category() != category) {
                    seen << QString("%1 is '%2' beside %3 other entries%4")
                                .arg(name,
                                     data->ClassOf(name, std::nullopt, std::nullopt).category())
                                .arg(beside)
                                .arg(reversed ? ", written in reverse" : "");
                }
            }
        }
    }
    QVERIFY2(seen.isEmpty(), qPrintable(seen.join('\n')));
}

// #560: the tests below read a scene with no game data, or with entries of
// tests/fixtures/repoe, so that none of them depends on the sample. No scene
// makes the application log at warning or above, so each test changes one
// value of the reply it read to one that does.

// A line the application logs while it builds an item is under that item in
// the dump, with its level. The scene holds a body armour with a gem
// socketed in it, then a jewel; the jewel is given a note the trade site
// ignores (#568), which the application says in the log as it reads the
// note.
void GoldenTest::aLineLoggedWhileAnItemIsBuiltIsUnderThatItem()
{
    poe::StashTab stash = sceneStash("stash-two-items.json");
    QCOMPARE(stash.items.value().size(), size_t{2});
    const QStringList without = corpus::readReply(emptyGameData(), stash).dump;
    QCOMPARE(loggedIn(without), QStringList());

    stash.items->at(1).note = "~c/o 5 chaos";
    const auto logger = spdlog::default_logger();
    const corpus::Reply reply = corpus::readReply(emptyGameData(), stash);
    QVERIFY(spdlog::default_logger() == logger);

    const QStringList logged{
        "logged while it was built:",
        "  [error] The game's price text '~c/o 5 chaos' is not read as a price: the trade site "
        "ignores '~c/o' (current offer)",
    };
    // The jewel is the third item: the gem socketed in the armour is built
    // before it.
    const QList<QStringList> parts = partsOf(reply.dump);
    QCOMPARE(parts.size(), 5);
    QCOMPARE(parts[3].first(), QString("=== Hollow Vision Hypnotic Eye Jewel"));
    QCOMPARE(parts[3].last(2), logged);
    QCOMPARE(loggedIn(reply.dump), logged);
    QCOMPARE(reply.logged.built, (std::vector<QStringList>{{}, {}, {logged.last().trimmed()}}));

    // Nothing else of the dump changed but the note's own lines.
    const QStringList changes = viewTranscriptChanges(without, reply.dump, {"~c/o 5 chaos"});
    QCOMPARE(changes, (QStringList{"+ logged while it was built:"}));
}

// An item says what is logged about it whether or not the process has said
// the same of another item: two items of one reply with the same anomaly
// both show it, and the reply read a second time becomes the same text. The
// scene's three items have no sockets; the first and the last are given a
// mod line that is both fractured and mutated, which the code assumes the
// game does not send.
void GoldenTest::everyItemSaysWhatIsLoggedAboutItEveryTimeTheReplyIsRead()
{
    poe::StashTab stash = sceneStash("stash-priced-by-name.json");
    QCOMPARE(stash.items.value().size(), size_t{3});
    for (const size_t at : {size_t{0}, size_t{2}}) {
        poe::ItemMod::Flags flags;
        flags.fractured = true;
        flags.mutated = true;
        stash.items->at(at).explicitMods.value().front().flags = flags;
    }
    const auto said = [&stash](size_t at) {
        const poe::Item &item = stash.items->at(at);
        return QStringList{
            "logged while it was built:",
            QString("  [warning] Modifier on %1 is explicit fractured+mutated: %2")
                .arg(item.name, item.explicitMods->front().description),
        };
    };

    const corpus::Reply reply = corpus::readReply(emptyGameData(), stash);
    const QList<QStringList> parts = partsOf(reply.dump);
    QCOMPARE(parts.size(), 5);
    QCOMPARE(loggedIn(parts[1]).join('\n'), said(0).join('\n'));
    QCOMPARE(loggedIn(parts[2]).join('\n'), QString());
    QCOMPARE(loggedIn(parts[3]).join('\n'), said(2).join('\n'));
    QCOMPARE(parts[1].last(2), said(0));
    QCOMPARE(parts[3].last(2), said(2));

    const corpus::Reply again = corpus::readReply(emptyGameData(), stash);
    const QStringList changes = viewTranscriptChanges(reply.dump, again.dump, {});
    QVERIFY2(changes.isEmpty(), qPrintable(changes.join('\n')));
}

// A line the application logs while an item is written out is under that
// item. Writing out an item Path of Building takes builds the game's text
// for it, which says in the log that it has no rarity for a gem's frame. The
// scene's helmet holds four gems; the second, a Frenzy, is given the name
// of #562, Energy Blade, and the game data names only the two swords of
// that name (the entries of tests/fixtures/repoe, the gem's left out), so
// the application takes the gem for a sword.
void GoldenTest::aLineLoggedWhileAnItemIsWrittenOutIsUnderThatItem()
{
    poe::StashTab stash = sceneStash("stash-one-helmet.json");
    poe::Item &gem = stash.items.value().front().socketedItems.value().at(1);
    QCOMPARE(gem.baseType, QString("Frenzy"));
    gem.baseType = gem.typeLine = "Energy Blade";

    const QJsonObject all = QJsonDocument::fromJson(
                                corpus::readFile(fixtureDir("repoe").filePath("base_items.json")))
                                .object();
    QJsonObject swords;
    for (auto entry = all.begin(); entry != all.end(); ++entry) {
        const QJsonObject value = entry.value().toObject();
        if (value.value("name").toString() == "Energy Blade"
            && value.value("item_class").toString() != "Active Skill Gem") {
            swords.insert(entry.key(), value);
        }
    }
    QCOMPARE(swords.size(), 2);
    const auto game_data = GameData::Build({
        .item_classes = corpus::readFile(fixtureDir("repoe").filePath("item_classes.min.json")),
        .base_items = QJsonDocument(swords).toJson(QJsonDocument::Compact),
    });

    const corpus::Reply reply = corpus::readReply(*game_data, stash);
    const QStringList logged{
        "logged while it was written out:",
        "  [error] Cannot build the game's text: unsupported frameType: 4",
    };
    // The helmet, then its gems: the Energy Blade is the third item.
    const QList<QStringList> parts = partsOf(reply.dump);
    QCOMPARE(parts.size(), 7);
    QCOMPARE(parts[3].first(), QString("=== Energy Blade"));
    QCOMPARE(parts[3].last(2), logged);
    QCOMPARE(loggedIn(reply.dump), logged);
    QCOMPARE(reply.logged.written,
             (std::vector<QStringList>{{}, {}, {logged.last().trimmed()}, {}, {}}));
}

// A line logged while the forum shop is rendered is under the shop. The
// shop's rendering has no log site that the shop written here reaches, so a
// shop that logs stands in for it.
void GoldenTest::aLineLoggedWhileTheShopIsRenderedIsUnderTheShop()
{
    const poe::StashTab stash = sceneStash("stash-two-items.json");
    const corpus::Reply reply = corpus::readReply(emptyGameData(), stash, [](const Items &items) {
        spdlog::warn("a shop of {} items", items.size());
        return QStringList{"=== a shop that logs"};
    });

    const QStringList logged{
        "logged while the shop was rendered:",
        "  [warning] a shop of 3 items",
    };
    QCOMPARE(partsOf(reply.dump).last(), QStringList{"=== a shop that logs"} + logged);
    QCOMPARE(loggedIn(reply.dump), logged);
    QCOMPARE(reply.logged.shop, (QStringList{logged.last().trimmed()}));
}

// What the application logs below warning is not in the dump. With no game
// data every item of the scene is logged at trace as having no base item;
// the tab is given no colour, which the application says at debug as it
// reads the tab.
void GoldenTest::aLineBelowWarningIsNotInTheDump()
{
    poe::StashTab stash = sceneStash("stash-two-items.json");
    stash.metadata.colour.reset();
    {
        const LogCapture everything;
        Items items;
        AppendWireItems(emptyGameData(), stash, ItemLocation(stash), items);
        const QStringList lines = LogCapture::withLevels(everything.lines());
        QCOMPARE(lines.filter("[debug] StashTab metadata does not have a colour").size(), 1);
        QCOMPARE(lines.filter("[trace] GameData::ClassOf: no base item is named").size(), 3);
        QCOMPARE(lines.size(), 4);
    }
    const corpus::Reply reply = corpus::readReply(emptyGameData(), stash);
    QCOMPARE(loggedIn(reply.dump).join('\n'), QString());
    QCOMPARE(reply.dump.filter("[trace]"), QStringList());
    QCOMPARE(reply.dump.filter("[debug]"), QStringList());
}

ACQ_TEST_GUILESS_MAIN(GoldenTest)
#include "tst_golden.moc"
