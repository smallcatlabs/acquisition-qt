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
// So are the Path of Exile 1 scenes, with an excerpt of their own in
// tests/fixtures/scenes-repoe and tests/fixtures/scenes-golden, and the items
// of tests/fixtures/items, each a file of one item, with the game data of
// tests/fixtures/repoe and tests/fixtures/items-golden.
// tests/fixtures/items/README.md says how a fix adds its item there.
//
// A golden file says that something changed, not that something is wrong. So
// every reply is also asked the rules of corpusrules.h, and what breaks one
// must be what tests/fixtures/golden-known-violations.txt lists: a violation
// that is not there fails, and so does a line there that holds again.
// ACQ_UPDATE_GOLDEN does not write that file.

#include <QTest>

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>

#include <algorithm>
#include <array>
#include <clocale>
#include <functional>
#include <iterator>
#include <map>
#include <optional>
#include <string>

#include <spdlog/spdlog.h>

#include "corpusaudit.h"
#include "corpusdump.h"
#include "corpusrules.h"
#include "filters/filterspec.h"
#include "search.h"
#include "testfixtures.h"
#include "testsuite.h"
#include "transcriptchanges.h"
#include "util/json_writers.h"

namespace {

    QDir payloadDir()
    {
        return QDir(QFINDTESTDATA("fixtures/payloads"));
    }

    QDir fixtureDir(const char *name)
    {
        return QDir(payloadDir().filePath(QString("../") + name));
    }

    // The real replies of one game in one directory, the game data they are
    // read with and the golden files of what they become.
    struct Sample
    {
        poe::Game game;
        const char *replies;
        const char *game_data;
        const char *golden;
        // Each file is one item as the stash API sends one, not a reply: it
        // is read in a tab of its own (tests/fixtures/items/README.md).
        bool items = false;

        QStringList files() const
        {
            const QDir dir = fixtureDir(replies);
            return items ? dir.entryList({"*.json"}, QDir::Files, QDir::Name)
                         : corpus::payloadFiles(dir, game);
        }

        // What a row, and a line of the known violations, calls a file.
        QString nameOf(const QString &file) const { return QString(replies) + "/" + file; }

        // The reply in a file.
        QByteArray reply(const QString &file) const
        {
            const QByteArray json = corpus::readFile(fixtureDir(replies).filePath(file));
            return items
                       ? R"({"id":"0000000000","name":"One item","type":"PremiumStash","index":0,)"
                         R"("metadata":{"colour":"7c5436"},"items":[)"
                             + json + "]}"
                       : json;
        }
    };

    constexpr Sample kPoe1{poe::Game::PathOfExile1, "payloads", "payloads-repoe", "payloads-golden"};
    constexpr Sample kScenes{poe::Game::PathOfExile1, "scenes", "scenes-repoe", "scenes-golden"};
    constexpr Sample kItems{poe::Game::PathOfExile1, "items", "repoe", "items-golden", true};
    constexpr Sample kPoe2{poe::Game::PathOfExile2, "scenes", "poe2-repoe", "poe2-golden"};
    constexpr std::array kSamples{kPoe1, kScenes, kItems, kPoe2};

    const char *const kKnownViolations = "golden-known-violations.txt";

    // The lines of the known violations: "<file> | <item> | <rule> | <what>".
    // A line that begins with # is a comment.
    QStringList knownViolations()
    {
        QStringList lines;
        for (const QByteArray &line :
             corpus::readFile(payloadDir().filePath(QString("../") + kKnownViolations)).split('\n')) {
            const QString text = QString::fromUtf8(line).trimmed();
            if (!text.isEmpty() && !text.startsWith('#')) {
                lines << text;
            }
        }
        return lines;
    }

    // A locale whose decimal point is a comma, for the C library's numbers,
    // until the end of the scope. The pull-request workflow generates
    // de_DE.UTF-8 (.github/workflows/tests.yml).
    class CommaLocale
    {
    public:
        CommaLocale()
        {
            for (const char *candidate : {"de_DE.UTF-8",
                                          "de_DE.utf8",
                                          "fr_FR.UTF-8",
                                          "fr_FR.utf8",
                                          "de-DE",
                                          "German_Germany.1252"}) {
                if (std::setlocale(LC_NUMERIC, candidate) != nullptr) {
                    m_set = (std::localeconv()->decimal_point[0] == ',');
                    break;
                }
            }
        }
        ~CommaLocale() { std::setlocale(LC_NUMERIC, m_saved.c_str()); }
        CommaLocale(const CommaLocale &) = delete;
        CommaLocale &operator=(const CommaLocale &) = delete;

        bool isSet() const { return m_set; }

    private:
        const std::string m_saved = std::setlocale(LC_NUMERIC, nullptr);
        bool m_set{false};
    };

    // The first line that differs, as a rule's violation says it; empty when
    // the two are the same.
    QString firstChange(const QStringList &before, const QStringList &after)
    {
        return (before == after) ? QString() : viewTranscriptChanges(before, after, {}).value(0);
    }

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
    void censusIsWhatItWas_data() { everySample(); }
    void censusIsWhatItWas();
    void everyGoldenFileHasItsPayload_data() { everySample(); }
    void everyGoldenFileHasItsPayload();
    void everyFilterReadsSomethingOfSomeItem();
    void everyKnownViolationIsOfAReplyAtHand();
    // #644.
    void everyModOfAPoe2ItemHasAModName();
    // #560: the audit, run on the sample, against what is pinned above.
    void theAuditSaysOfTheSampleWhatTheGoldenFilesSay();

    // The comparisons above are only worth something if they can fail.
    void aChangedLineIsReported();
    void aMissingGoldenFileIsReported();
    void theGameDataReachesTheItems();
    void everyRuleOfAnItemCanFail();
    void theRuleOfASharedKeyCanFail();

    // #390.
    void aNameWithSeveralClassesGetsTheSameOneWhateverElseIsLoaded();

    // #560: what the application logs for a reply is in the reply's dump.
    void aLineLoggedWhileAnItemIsBuiltIsUnderThatItem();
    void everyItemSaysWhatIsLoggedAboutItEveryTimeTheReplyIsRead();
    void aLineLoggedWhileAnItemIsWrittenOutIsUnderThatItem();
    void aLineLoggedWhileTheShopIsRenderedIsUnderTheShop();
    void aLineBelowWarningIsNotInTheDump();

private:
    static void everySample()
    {
        QTest::addColumn<size_t>("sample");
        for (size_t at = 0; at < kSamples.size(); ++at) {
            QTest::newRow(kSamples[at].golden) << at;
        }
    }

    // The game data of one directory and the application's filters over it.
    struct Loaded
    {
        std::shared_ptr<const GameData> game_data;
        std::optional<FilterCatalog> filters;
    };

    static QDir gameDataDir(const Sample &sample)
    {
        // ACQ_GOLDEN_GAMEDATA names a directory of the whole game data to
        // run the sample on in place of its excerpt (the README in
        // payloads-repoe says when).
        const QString whole = qEnvironmentVariable("ACQ_GOLDEN_GAMEDATA");
        return (whole.isEmpty() || (QString(sample.game_data) != kPoe1.game_data))
                   ? fixtureDir(sample.game_data)
                   : QDir(whole);
    }

    Loaded load(const Sample &sample) const
    {
        Loaded loaded;
        loaded.game_data = corpus::loadGameData(gameDataDir(sample), sample.game);
        loaded.filters.emplace(BuildFilterCatalog(*m_buyouts->manager, *loaded.game_data));
        return loaded;
    }

    const Loaded &loadedOf(const Sample &sample) const { return m_loaded.at(sample.game_data); }

    const GameData &gameDataOf(const Sample &sample) const { return *loadedOf(sample).game_data; }

    // What the application makes of a reply of `sample`, with `loaded`.
    static corpus::Reply read(const Sample &sample,
                              const QString &file,
                              const QByteArray &json,
                              const Loaded &loaded)
    {
        if (sample.items) {
            // A stash's reply, whatever the file is called.
            return corpus::readReply(*loaded.game_data,
                                     json::readStash(json).value(),
                                     corpus::dumpShop,
                                     &*loaded.filters);
        }
        return corpus::readReply(*loaded.game_data, file, json, &*loaded.filters);
    }

    corpus::Reply replyOf(const QString &file, const Sample &sample = kPoe1) const
    {
        return read(sample, file, sample.reply(file), loadedOf(sample));
    }

    std::vector<corpus::Violation> violationsOf(const Sample &sample,
                                                const QString &file,
                                                const corpus::Reply &reply) const;

    // A manager that knows no price, for the filter that reads one: an item
    // is priced by its own note or not at all.
    std::optional<BuyoutManagerFixture> m_buyouts;
    // By the name of the game data's directory.
    std::map<QString, Loaded> m_loaded;
    // The same, built under a locale whose decimal point is a comma; empty
    // where no such locale is installed.
    std::map<QString, Loaded> m_loaded_comma;
};

void GoldenTest::initTestCase()
{
    QVERIFY(payloadDir().exists());
    QVERIFY2(gameDataDir(kPoe1).exists("base_items.min.json"),
             qPrintable(gameDataDir(kPoe1).absolutePath()));
    m_buyouts.emplace();
    for (const Sample &sample : kSamples) {
        QVERIFY2(!sample.files().isEmpty(), sample.replies);
        if (!m_loaded.contains(sample.game_data)) {
            m_loaded.emplace(sample.game_data, load(sample));
        }
    }
    {
        // What reads a number through the C library must not follow the
        // process's locale (#132): the game data and every reply are read
        // again under one whose decimal point is a comma, and become the
        // same text (the rule "locale" of violationsOf).
        const CommaLocale comma;
        if (comma.isSet()) {
            for (const Sample &sample : kSamples) {
                if (!m_loaded_comma.contains(sample.game_data)) {
                    m_loaded_comma.emplace(sample.game_data, load(sample));
                }
            }
        } else if (qEnvironmentVariableIsSet("ACQ_REQUIRE_COMMA_LOCALE")) {
            // The pull-request workflow generates de_DE.UTF-8 and sets this
            // variable; there a missing locale is a broken step.
            QFAIL("ACQ_REQUIRE_COMMA_LOCALE is set but no comma-decimal locale is installed");
        } else {
            qWarning("No comma-decimal locale (de_DE or fr_FR) is installed on this machine: the "
                     "rule 'locale' is not asked");
        }
    }
    if (updating()) {
        qWarning("ACQ_UPDATE_GOLDEN is set: the golden files are being rewritten, not checked");
    }
}

void GoldenTest::payloadBecomesWhatItDid_data()
{
    QTest::addColumn<QString>("file");
    QTest::addColumn<size_t>("sample");
    for (size_t at = 0; at < kSamples.size(); ++at) {
        for (const QString &name : kSamples[at].files()) {
            QTest::newRow(qPrintable(kSamples[at].nameOf(name))) << name << at;
        }
    }
}

// What breaks a rule in one reply: the rules of each item (corpusrules.h),
// and two of the reply as a whole:
//
//   rewritten   read, written out and read again, a reply becomes the same
//               text: the wire types lose nothing the application uses.
//   locale      read under a locale whose decimal point is a comma, with
//               game data built under it, a reply becomes the same text
//               (#132).
std::vector<corpus::Violation> GoldenTest::violationsOf(const Sample &sample,
                                                        const QString &file,
                                                        const corpus::Reply &reply) const
{
    std::vector<corpus::Violation> found = corpus::itemViolations(reply);
    // What a row and a filter say under one key, with the columns of a
    // search on the filters the reply was read with.
    const Search search(*m_buyouts->manager, "Rules", *loadedOf(sample).filters);
    std::ranges::move(corpus::sharedKeyViolations(reply, search), std::back_inserter(found));
    const auto same = [&found, &reply](const char *rule, const corpus::Reply &again) {
        const QString change = firstChange(reply.dump, again.dump);
        if (!change.isEmpty()) {
            found.push_back({"-", rule, change});
        }
    };

    const QByteArray json = sample.reply(file);
    QByteArray written;
    if (!sample.items && corpus::isCharacter(file)) {
        written = json::writeCharacter(json::readCharacter(json).value());
    } else {
        written = json::writeStash(json::readStash(json).value());
    }
    same("rewritten", read(sample, file, written, loadedOf(sample)));

    if (!m_loaded_comma.empty()) {
        const CommaLocale comma;
        same("locale", read(sample, file, json, m_loaded_comma.at(sample.game_data)));
    }
    return found;
}

void GoldenTest::payloadBecomesWhatItDid()
{
    QFETCH(QString, file);
    QFETCH(size_t, sample);
    const Sample &from = kSamples[sample];
    const corpus::Reply reply = replyOf(file, from);
    QStringList wrong;
    if (const QString mismatch = goldenMismatch(goldenName(file), reply.dump, from);
        !mismatch.isEmpty()) {
        wrong << mismatch;
    }

    // The rules, whatever the golden file says.
    const QString prefix = from.nameOf(file) + " | ";
    QStringList found;
    for (const corpus::Violation &violation : violationsOf(from, file, reply)) {
        found << prefix + violation.line();
    }
    QStringList known;
    for (const QString &line : knownViolations()) {
        // Where the rule "locale" is not asked, a line of it says nothing.
        if (line.startsWith(prefix) && !(m_loaded_comma.empty() && line.contains(" | locale | "))) {
            known << line;
        }
    }
    QStringList unknown;
    for (const QString &line : found) {
        if (!known.contains(line)) {
            unknown << "  " + line;
        }
    }
    QStringList holds;
    for (const QString &line : known) {
        if (!found.contains(line)) {
            holds << "  " + line;
        }
    }
    if (!unknown.isEmpty()) {
        wrong << QString("breaks a rule of tests/corpusrules.h, and tests/fixtures/%1 does not "
                         "list it. A rule is not what a golden file is: this is wrong, not only "
                         "changed. Fix it, or list it there by hand for whoever will:\n")
                         .arg(kKnownViolations)
                     + unknown.join('\n');
    }
    if (!holds.isEmpty()) {
        wrong << QString("is listed in tests/fixtures/%1 and breaks no rule now: take the line "
                         "out:\n")
                         .arg(kKnownViolations)
                     + holds.join('\n');
    }
    QVERIFY2(wrong.isEmpty(), qPrintable(wrong.join('\n')));
}

void GoldenTest::censusIsWhatItWas()
{
    QFETCH(size_t, sample);
    const Sample &from = kSamples[sample];
    corpus::Census census;
    for (const QString &name : from.files()) {
        census.add(gameDataOf(from), replyOf(name, from).items);
    }
    const QString mismatch = goldenMismatch("census.txt", census.lines(), from);
    QVERIFY2(mismatch.isEmpty(), qPrintable(mismatch));
}

void GoldenTest::everyGoldenFileHasItsPayload()
{
    QFETCH(size_t, sample);
    const Sample &from = kSamples[sample];
    QStringList expected{"census.txt"};
    for (const QString &name : from.files()) {
        expected << goldenName(name);
    }
    expected.sort();
    QDir golden = fixtureDir(from.golden);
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

// A golden file says what a filter reads of an item that has it, so a filter
// that reads nothing of any item is checked by none of them, and the files
// would not say so. Every filter reads something of an item of some sample:
// a number that is not zero, a text, a choice, or that its flag holds. The
// Mods filter is not asked: it reads the mod table, which each item prints.
void GoldenTest::everyFilterReadsSomethingOfSomeItem()
{
    QSet<QString> read;
    for (const Sample &sample : kSamples) {
        for (const QString &file : sample.files()) {
            bool filters = false;
            for (const QString &line : readGolden(goldenName(file), sample)) {
                if (!line.startsWith("  ")) {
                    filters = (line == "filters:");
                } else if (filters && line.startsWith("  yes: ")) {
                    for (const QString &id : line.mid(7).split(", ")) {
                        read.insert(id);
                    }
                } else if (filters && !line.startsWith("  0: ")) {
                    // "id = what it reads" or "id: the choices that find
                    // it". A text filter prints its line for every item:
                    // one that reads an empty text has read nothing.
                    static const QRegularExpression reads(R"(^  (\S+)(?: =|:) \S)");
                    const auto match = reads.match(line);
                    if (match.hasMatch()) {
                        read.insert(match.captured(1));
                    }
                }
            }
        }
    }
    const Loaded loaded = load(kItems);
    for (const FilterSpec &spec : *loaded.filters) {
        if (!std::holds_alternative<ModsPayload>(spec.payload)) {
            QVERIFY2(read.contains(spec.id),
                     qPrintable(spec.id
                                + " reads nothing of any item: add an item that has it "
                                  "(tests/fixtures/items/README.md)"));
        }
    }
}

// A line of the known violations names a reply that is compared above, which
// asks it; a line of any other file would be asked by nothing, and stay.
void GoldenTest::everyKnownViolationIsOfAReplyAtHand()
{
    QStringList names;
    for (const Sample &sample : kSamples) {
        for (const QString &file : sample.files()) {
            names << sample.nameOf(file);
        }
    }
    QStringList astray;
    const QStringList known = knownViolations();
    for (const QString &line : known) {
        if (!names.contains(line.section(" | ", 0, 0)) || (line.count(" | ") < 3)
            || (known.count(line) > 1)) {
            astray << line;
        }
    }
    QVERIFY2(astray.isEmpty(), qPrintable(astray.join('\n')));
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
        corpus::Census().add(gameDataOf(kPoe2), items, listed);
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
    const auto audit = corpus::auditOf(gameDataOf(kPoe1), payloadDir());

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

// The rules are only worth something if they can fail. The scene's one item,
// a belt, is changed so that it breaks each rule of an item: read with no
// game data it has no category; its name is given a placeholder and both
// kinds of markup; its note asks a currency that is none, which the
// application reads as no price and says nowhere; it is put in a gem's
// frame; it is given a requirement no filter reads; and its first explicit
// mod is flagged fractured and mutated, which the application logs. Then it
// is read with game data that files its base type under the maps, and has no
// tier; and last with a Category list made from no game data, which offers
// no "Maps" to find it by.
void GoldenTest::everyRuleOfAnItemCanFail()
{
    QJsonObject stash = QJsonDocument::fromJson(readScene("stash-one-belt.json")).object();
    QJsonObject belt = stash.value("items").toArray().first().toObject();
    QCOMPARE(belt.value("baseType").toString(), QString("Cord Belt"));
    const auto rulesBroken = [this, &stash, &belt](const GameData &game_data,
                                                   const GameData &listed) {
        stash.insert("items", QJsonArray{belt});
        const auto wire = json::readStash(QJsonDocument(stash).toJson());
        const FilterCatalog filters = BuildFilterCatalog(*m_buyouts->manager, listed);
        const corpus::Reply reply = corpus::readReply(game_data,
                                                      wire.value(),
                                                      corpus::dumpShop,
                                                      &filters);
        QStringList rules;
        for (const corpus::Violation &violation : corpus::itemViolations(reply)) {
            rules << violation.rule;
        }
        return rules.join(' ');
    };
    QCOMPARE(rulesBroken(emptyGameData(), emptyGameData()), QString("category"));

    belt.insert("name", "A {0} of <unique>{names} and [Markup|markup]");
    belt.insert("note", "~b/o 5 of nothing");
    belt.insert("frameType", 4);
    QJsonArray requirements = belt.value("requirements").toArray();
    QJsonObject wisdom = requirements.first().toObject();
    wisdom.insert("name", "Wisdom");
    requirements.append(wisdom);
    belt.insert("requirements", requirements);
    QJsonArray mods = belt.value("explicitMods").toArray();
    QJsonObject first = mods.first().toObject();
    first.insert("flags", QJsonObject{{"fractured", true}, {"mutated", true}});
    mods.replace(0, first);
    belt.insert("explicitMods", mods);
    QCOMPARE(rulesBroken(emptyGameData(), emptyGameData()),
             QString("category placeholder markup note gem requirement logged"));

    const QJsonObject all = QJsonDocument::fromJson(
                                corpus::readFile(fixtureDir("repoe").filePath("base_items.json")))
                                .object();
    QJsonObject map = all.value("Metadata/Items/Maps/MapKeyTier16").toObject();
    QCOMPARE(map.value("name").toString(), QString("Map (Tier 16)"));
    map.insert("name", "Cord Belt");
    const auto game_data = GameData::Build({
        .item_classes = corpus::readFile(fixtureDir("repoe").filePath("item_classes.min.json")),
        .base_items = QJsonDocument(QJsonObject{{"Metadata/Items/Maps/MapKeyTier16", map}})
                          .toJson(QJsonDocument::Compact),
    });
    QCOMPARE(rulesBroken(*game_data, *game_data),
             QString("placeholder markup note map-tier gem requirement logged"));
    QCOMPARE(rulesBroken(*game_data, emptyGameData()),
             QString("placeholder markup note category-list map-tier gem requirement logged"));
}

// The rule `shared-key` asks a filter what a row says under the filter's key
// (#998). The application's own filters break it for no item of the belt's
// reply. Filters that have a column's key and read something else do: a
// range that reads another number, a flag that says the opposite, and one
// that says the same of every item.
void GoldenTest::theRuleOfASharedKeyCanFail()
{
    const auto wire = json::readStash(readScene("stash-one-belt.json"));
    QVERIFY(wire.has_value());
    const auto broken = [this, &wire](const FilterCatalog &filters) {
        const corpus::Reply reply = corpus::readReply(emptyGameData(),
                                                      wire.value(),
                                                      corpus::dumpShop,
                                                      &filters);
        const Search search(*m_buyouts->manager, "Rules", filters);
        QStringList what;
        for (const corpus::Violation &violation : corpus::sharedKeyViolations(reply, search)) {
            what << violation.rule + ": " + violation.what;
        }
        return what;
    };
    QCOMPARE(broken(BuildFilterCatalog(*m_buyouts->manager, emptyGameData())), QStringList());

    const auto range = [](const char *key, std::function<double(const Item &)> value) {
        return FilterSpec{QString("wrong.") + key,
                          key,
                          key,
                          FilterGroup::Misc,
                          RefreshMode::Immediate,
                          MinMaxPayload{std::move(value),
                                        [](const Item &) { return true; },
                                        std::nullopt}};
    };
    const auto flag = [](const char *key, std::function<bool(const Item &)> predicate) {
        return FilterSpec{QString("wrong.") + key,
                          key,
                          key,
                          FilterGroup::Misc,
                          RefreshMode::Immediate,
                          BoolPayload{std::move(predicate)}};
    };
    const FilterCatalog wrong({
        range("item_level", [](const Item &item) { return item.ilvl() + 1; }),
        flag("corrupted", [](const Item &item) { return !item.corrupted(); }),
        flag("price", [](const Item &) { return true; }),
        // Right: the rule says nothing of it.
        flag("crafted", [](const Item &item) { return item.crafted(); }),
    });
    QCOMPARE(broken(wrong),
             QStringList({
                 "shared-key: price: the row says nothing, and the filter wrong.price asked "
                 "false does not find the item",
                 "shared-key: corrupted: the row says nothing, and the filter wrong.corrupted "
                 "asked false does not find the item",
                 "shared-key: item_level: the row says 78, and the filter wrong.item_level "
                 "asked {\"min\": 77.99922, \"max\": 78.00078} does not find the item",
             }));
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
