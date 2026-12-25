// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

// What runs on the real Application (appfixture.h, #377) and is not a
// scenario file (tests/scenarios/README.md), one test per process. The
// release smoke list (RELEASE.md, "The smoke list") was written here first;
// its steps, and the scenarios that came after them, are files in
// tests/scenarios now. What is left is what a file cannot say: a hook on the
// thread that loads the items, a login no user can make, a store another
// realm's session wrote, and the live_capture tool's own code.

#include <QTest>

#include <QDebug>
#include <QDirIterator>
#include <QSemaphore>
#include <QTabBar>

#include <algorithm>
#include <atomic>
#include <chrono>

#include <spdlog/sinks/dist_sink.h>
#include <spdlog/spdlog.h>

#include "appfixture.h"
#include "datastore/characterrepo.h"
#include "datastore/datastore.h"
#include "datastore/searchrepo.h"
#include "itemsmanagerworker.h"
#include "liverecord.h"
#include "poe2capture.h"
#include "testsuite.h"
#include "util/programstate.h"

using namespace std::chrono_literals;

class AppSmokeTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void cleanupTestCase();

    // Of step 2, what a scenario file cannot say: the window is usable
    // while the cached items load (#610).
    void windowAnswersWhileTheCachedItemsLoad();
    void aLiveRunsRecordIsWhatTheWindowShows();
    // No path of a user's leads here: the login window offers the realms
    // the application knows.
    void anUnknownRealmIsRefused();
    // Nor here: the login window starts a session for a login in force and
    // for no other.
    void aSessionStartedLoggedOutSaysSo();
    // The search tabs of the last session, and the store after this one.
    void searchTabsComeBackAtTheNextStart();
    // Of the live_capture tool (#640): what a live run asks of the realm `poe2`, the
    // characters and nothing else, and what it leaves of the replies.
    void poe2CaptureAsksForTheCharactersAndNothingElse();
    void poe2CaptureAsksNothingAfterARefusal();
    void poe2CaptureAsksForNoCharacterOfAListThatLeavesOneUnnamed();
    void poe2CaptureIsNotCompleteWithoutEveryReplyOnRecord();

private:
    std::shared_ptr<spdlog::logger> m_main_logger;
    std::shared_ptr<spdlog::sinks::dist_sink_mt> m_sink_hub;
};

namespace {

    // What a scenario must end without: a request the script did not
    // answer, or a dialog box. Empty when there was neither.
    QString surprises(const AppFixture &fixture)
    {
        QStringList found;
        for (const QString &url : fixture.network->unanswered()) {
            found << "unanswered request: " + url;
        }
        for (const QString &dialog : fixture.dialogs) {
            found << "dialog: " + dialog;
        }
        return found.join('\n');
    }

} // namespace

void AppSmokeTest::initTestCase()
{
    // The log panel attaches its sink through the hub logging::init installs
    // on the main logger (F42), so the test's logger needs one too.
    m_main_logger = std::make_shared<spdlog::logger>("main");
    m_sink_hub = std::make_shared<spdlog::sinks::dist_sink_mt>();
    m_main_logger->sinks().push_back(m_sink_hub);
    spdlog::register_logger(m_main_logger);
}

void AppSmokeTest::cleanupTestCase()
{
    spdlog::drop("main");
}

// Not a smoke step: what live_capture writes down after a live refresh
// (liverecord.h), made here from the scripted window.
void AppSmokeTest::aLiveRunsRecordIsWhatTheWindowShows()
{
    AppFixture fixture;
    fixture.logIn();
    ScreenshotOnFailure screenshot{fixture.window()};
    QTRY_COMPARE(fixture.tree().model()->rowCount(), 3);
    // Whatever is open when the run ends, the record opens every tab.
    fixture.tree().collapseAll();
    QTemporaryDir out;
    QVERIFY(out.isValid());

    QCOMPARE(WriteLiveRecord(fixture.window(), fixture.tree(), QDir(out.path())), QString());

    QFile transcript(QDir(out.path()).filePath("transcript.txt"));
    QVERIFY(transcript.open(QIODevice::ReadOnly));
    const QString text = QString::fromUtf8(transcript.readAll());
    QVERIFY(text.endsWith('\n'));
    const QStringList lines = text.chopped(1).split('\n');
    QCOMPARE(lines, viewTranscript(fixture.tree()));
    QCOMPARE(lines.filter("[-] ").size(), 3);
    QVERIFY2(lines.filter("Viper Suit Loricated Ringmail").size() == 1, qPrintable(text));

    const QImage picture(QDir(out.path()).filePath("window.png"));
    QVERIFY(!picture.isNull());
    QCOMPARE(picture.size(), fixture.window().grab().size());

    // A record that cannot be written is said, not passed over: here the
    // transcript's name is taken by a directory, then the picture's.
    for (const char *taken : {"transcript.txt", "window.png"}) {
        QTemporaryDir blocked;
        QVERIFY(blocked.isValid());
        QVERIFY(QDir(blocked.path()).mkdir(taken));
        const QString problem = WriteLiveRecord(fixture.window(),
                                                fixture.tree(),
                                                QDir(blocked.path()));
        QVERIFY2(problem.contains(taken), qPrintable(problem));
    }
}

// The rest of step 2 is tests/scenarios/regular/starts-with-cached-items.
// This part needs a hook on the thread that loads the items, which no line
// of a scenario file is.
void AppSmokeTest::windowAnswersWhileTheCachedItemsLoad()
{
    // Declared before the fixture, whose end joins the load that uses them.
    QObject on_main_thread;
    QSemaphore answer;
    std::atomic<int> answers = 0;
    std::atomic<bool> held = false;

    AppFixture fixture;
    fixture.logIn();
    ScreenshotOnFailure screenshot{fixture.window()};
    QVERIFY(fixture.window().isVisible());
    QVERIFY(fixture.window().isEnabled());

    // Usable while the items load: at each cached tab the load waits, on its
    // own thread, until the main thread has run an event posted there. A main
    // thread the load holds never runs it; one that is only slow runs it late
    // and passes, which a limit on its pauses could not tell apart (#610).
    // The 30 s only end the wait for a held one.
    // The load starts once the game data is in, which takes turns of the
    // event loop, so nothing is missed by connecting after the login. A load
    // run inside the login would give no answers.
    connect(
        &fixture.access().itemsWorker(),
        &ItemsManagerWorker::StatusUpdate,
        &on_main_thread,
        [&](ProgramState state, const QString &) {
            if (state != ProgramState::Initializing || held) {
                return;
            }
            QMetaObject::invokeMethod(
                &on_main_thread, [&answer] { answer.release(); }, Qt::QueuedConnection);
            if (answer.tryAcquire(1, 30s)) {
                ++answers;
            } else {
                held = true;
            }
        },
        Qt::DirectConnection);
    QTRY_COMPARE_WITH_TIMEOUT(fixture.tree().model()->rowCount(), 3, 120s);
    QVERIFY2(!held, "the main thread ran no event while the cached items loaded");
    QCOMPARE(answers.load(), 3);
    QCOMPARE(surprises(fixture), QString());
}

// A realm no game is known for starts no session: there would be no data to
// build its items from.
void AppSmokeTest::anUnknownRealmIsRefused()
{
    AppFixture fixture;
    emit fixture.access().login().LoginRequested(
        makeTestIdentity(AppFixture::kAccount, "poe3", AppFixture::kLeague));
    QVERIFY(!fixture.access().hasSession());
    const auto labels = fixture.access().login().findChildren<QLabel *>();
    QVERIFY(std::ranges::any_of(labels, [](const QLabel *label) {
        return label->text().contains("does not know the realm 'poe3'");
    }));
}

// The window is told the login's state when it is built, not only when the
// state changes afterwards: a session started with nobody signed in says so
// from its first moment. The login window emits LoginRequested for a login
// in force and for no other (F77; LoginDialog::LoginWithOAuth), and the
// scenario files' `login` is refused without one, so only the signal itself
// starts such a session. Every scenario file's session was this one until
// the fixture started signed in, and their status bars were all that held
// the application to this hand-over.
void AppSmokeTest::aSessionStartedLoggedOutSaysSo()
{
    AppFixture fixture([](AppFixture &f) { f.noStoredLogin(); });
    QCOMPARE(fixture.access().oauth().state(), OAuthManager::LoginState::None);
    QVERIFY(fixture.logInAndLoad());
    ScreenshotOnFailure screenshot{fixture.window()};
    const auto *note = fixture.window().findChild<QLabel *>("loginStateLabel");
    QVERIFY(note);
    QCOMPARE(note->text(), QString("Logged out: restart Acquisition to log in again"));
    QVERIFY(note->isVisible());
    QCOMPARE(surprises(fixture), QString());
}

namespace {

    // The searches the user store holds for `realm`.
    QStringList storedSearches(const AppFixture &fixture, const QString &realm)
    {
        return openTestUserStore(QDir(fixture.dir.filePath("data")), AppFixture::identity())
            ->searches()
            .load(realm)
            .value();
    }

} // namespace

// The data directory as the last session left it, with two search tabs of the
// session's realm and one of another. The two are the tabs, and the first is
// shown and filtered by its Type, whenever the game data comes. One is closed
// and one changed, the user quits, and the store has what the next start
// shows; the other realm's is as it was.
void AppSmokeTest::searchTabsComeBackAtTheNextStart()
{
    const QString rings
        = R"({"version":1,"name":"Rings","view":"by_tab","off":["armour"],"filters":{)"
          R"("acquisition.stats":{"groups":[{"type":"and","rows":[)"
          R"({"mod":"implicit +# to maximum Life","min":1,"enabled":false}],"enabled":true}]},)"
          R"("armour_filters.ar":{"min":1000},)"
          R"("type_filters.category":{"value":"no such type"}}})";
    const QString all = R"({"version":1,"name":"All","view":"by_item","off":[],"filters":{}})";
    const QString other = R"({"version":1,"name":"PoE 2","view":"by_tab","off":[],"filters":{}})";
    AppFixture fixture([&](AppFixture &f) {
        const auto store = openTestUserStore(QDir(f.dir.filePath("data")), AppFixture::identity());
        if (!store->searches().save(AppFixture::kRealm, {rings, all})
            || !store->searches().save(AppFixture::kPoe2Realm, {other})) {
            qFatal("searchTabsComeBackAtTheNextStart: could not store the searches");
        }
    });
    fixture.logIn();
    ScreenshotOnFailure screenshot{fixture.window()};
    QTabBar *tabs = nullptr;
    for (auto *bar : fixture.window().findChildren<QTabBar *>()) {
        if (bar->tabText(bar->count() - 1) == "+") {
            tabs = bar;
        }
    }
    QVERIFY(tabs);
    QCOMPARE(tabs->count(), 3);
    QCOMPARE(tabs->currentIndex(), 0);
    QCOMPARE(fixture.categoryBox().currentText(), QString("no such type"));

    // The second is filtered when it is opened, over the cached items.
    tabs->setCurrentIndex(1);
    QVERIFY(QTest::qWaitFor([&] { return tabs->tabText(1) != "All [0]"; }, 10000));
    const int items = fixture.tree().model()->rowCount(fixture.tree().model()->index(0, 0));
    QVERIFY(items > 0);
    QCOMPARE(tabs->tabText(1), QString("All [%1]").arg(items));
    tabs->setCurrentIndex(0);
    QCOMPARE(tabs->tabText(0), QString("Rings [0]"));
    QCOMPARE(storedSearches(fixture, AppFixture::kRealm), (QStringList{rings, all}));

    QTest::mouseClick(tabs, Qt::MiddleButton, Qt::NoModifier, tabs->tabRect(1).center());
    fixture.categoryBox().setEditText("rings");
    QTimer::singleShot(0, [] {
        if (auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
            box->button(QMessageBox::Yes)->click();
        }
    });
    QVERIFY(fixture.window().close());
    QCOMPARE(storedSearches(fixture, AppFixture::kRealm),
             QStringList{QString(rings).replace("no such type", "rings")});
    QCOMPARE(storedSearches(fixture, AppFixture::kPoe2Realm), QStringList{other});
    QCOMPARE(surprises(fixture), QString());
}

namespace {

    // The Path of Exile 2 character routes as a scenario serves them. No
    // Path of Exile 2 reply is in the repository yet: the capture tested
    // here is how the first are got (#640). So the characters are the two
    // character scenes, Path of Exile 1's, which the capture does not look
    // into; the list names them with the fields a list entry carries, in
    // the realm `poe2` and the first of them the current one (N42); and the
    // policies have the names seen on these routes (N41), with the fixture's
    // one roomy rule.
    struct Poe2Routes
    {
        static constexpr const char *kList = "https://api.pathofexile.com/character/poe2";

        QByteArray list;
        QStringList names;
        QStringList ids;
        std::vector<QByteArray> replies; // one for each name, in the list's order

        Poe2Routes()
        {
            QJsonArray entries;
            for (const char *scene : {"character-guardian.json", "character-wickerman.json"}) {
                const QByteArray character = readScene(scene);
                const QJsonObject read = QJsonDocument::fromJson(character).object();
                QJsonObject entry;
                for (const char *key : {"id", "name", "class", "league", "level", "experience"}) {
                    entry.insert(key, read.value(key));
                }
                entry.insert("realm", "poe2");
                if (entries.isEmpty()) {
                    entry.insert("current", true);
                }
                entries.append(entry);
                names << read.value("name").toString();
                ids << read.value("id").toString();
                replies.push_back("{\"character\":" + character + "}");
            }
            list = QJsonDocument(QJsonObject{{"characters", entries}}).toJson(QJsonDocument::Compact);
        }

        QString characterUrl(qsizetype index) const
        {
            return QString(kList) + "/" + names.at(index);
        }

        static ScriptedNetwork::Answer answer(const QByteArray &policy, const QByteArray &body)
        {
            return {.body = body,
                    .headers = {
                        {"X-Rate-Limit-Policy", policy},
                        {"X-Rate-Limit-Rules", "Account"},
                        {"X-Rate-Limit-Account", "30:10:60"},
                        {"X-Rate-Limit-Account-State", "1:10:0"},
                        {"Date", httpDateNow()},
                    }};
        }

        // Serves the list and every character from now on.
        void serve(ScriptedNetwork &network) const
        {
            network.answer([routes = *this](QNetworkAccessManager::Operation, const QUrl &asked)
                               -> std::optional<ScriptedNetwork::Answer> {
                if (asked.toString() == kList) {
                    return answer("character-list-request-limit-poe2", routes.list);
                }
                for (qsizetype i = 0; i < routes.names.size(); ++i) {
                    if (asked.toString() == routes.characterUrl(i)) {
                        return answer("character-request-limit-poe2", routes.replies.at(size_t(i)));
                    }
                }
                return std::nullopt;
            });
        }
    };

    // Every request made so far with `poe2` anywhere in its URL, as
    // "GET https://...", in order.
    QStringList poe2Requests(const AppFixture &fixture)
    {
        QStringList found;
        for (const ScriptedNetwork::Request &request : fixture.network->requests()) {
            if (request.url.toString().contains("poe2", Qt::CaseInsensitive)) {
                // The capture only reads: anything but a probe or a GET
                // shows as what it is.
                const char *verb = (request.op == QNetworkAccessManager::HeadOperation)  ? "HEAD "
                                   : (request.op == QNetworkAccessManager::GetOperation) ? "GET "
                                                                                         : "OTHER ";
                found << verb + request.url.toString();
            }
        }
        return found;
    }

    QByteArray fileBytes(const QString &path)
    {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) {
            return "(cannot read " + path.toUtf8() + ")";
        }
        return file.readAll();
    }

    // The files under `dir`, at any depth, that hold `bytes`.
    QStringList filesHolding(const QString &dir, const QByteArray &bytes)
    {
        QStringList found;
        QDirIterator files(dir, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
        while (files.hasNext()) {
            const QString path = files.next();
            if (fileBytes(path).contains(bytes)) {
                found << path;
            }
        }
        return found;
    }

    // Runs the capture on the fixture's session to its end. Empty when it
    // did not end in time; otherwise whether it said every reply arrived.
    std::optional<bool> capturePoe2(AppFixture &fixture, const QDir &out)
    {
        std::optional<bool> ended;
        Poe2CharacterCapture capture(fixture.access().rateLimiter(), out, [&ended](bool complete) {
            ended = complete;
        });
        capture.start();
        (void) fixture.waitFor([&ended] { return ended.has_value(); }, 30s);
        return ended;
    }

} // namespace

// A live run's Path of Exile 2 capture (poe2capture.h) asks for the list of
// that realm's characters and for each character it names, and for nothing
// else: nobody has seen another route answer for `poe2` (#642). It leaves
// each reply as it arrived, one the application's reader refuses too, and
// stores none of them anywhere else.
void AppSmokeTest::poe2CaptureAsksForTheCharactersAndNothingElse()
{
    Poe2Routes routes;
    // The second character's reply is one the reader refuses: its level is
    // a text.
    QByteArray &refused = routes.replies.at(1);
    const QByteArray before = refused;
    refused.replace("\"level\": 84,", "\"level\": \"eighty-four\",");
    QVERIFY(refused != before);
    QVERIFY(json::readCharacterPayload(before).has_value());
    QVERIFY(!json::readCharacterPayload(refused).has_value());

    // Before the fixture, so that it goes after the application, whose
    // limiter holds the record of the exchanges open.
    QTemporaryDir out;
    QVERIFY(out.isValid());
    const QDir dir(out.path());
    AppFixture fixture([&routes](AppFixture &f) { routes.serve(*f.network); });
    QVERIFY(fixture.logInAndLoad());
    ScreenshotOnFailure screenshot{fixture.window()};

    const std::optional<bool> complete = capturePoe2(fixture, dir);
    QVERIFY2(complete.has_value(), "the capture did not end");
    QVERIFY(*complete);

    // The list and the first character are each probed once, as any
    // endpoint is; the second character is the same endpoint.
    const QStringList asked{
        QString("HEAD ") + Poe2Routes::kList,
        QString("GET ") + Poe2Routes::kList,
        "HEAD " + routes.characterUrl(0),
        "GET " + routes.characterUrl(0),
        "GET " + routes.characterUrl(1),
    };
    QCOMPARE(poe2Requests(fixture), asked);
    // And the session asked for no stash or character of its own realm.
    QCOMPARE(fixture.apiRequests().size(), asked.size());

    const QStringList files{
        Poe2CharacterCapture::characterFile(1),
        Poe2CharacterCapture::characterFile(2),
        Poe2CharacterCapture::kListFile,
        Poe2CharacterCapture::kExchangesFile,
        Poe2CharacterCapture::kSummaryFile,
    };
    QCOMPARE(dir.entryList(QDir::Files | QDir::Hidden, QDir::Name), files);
    QCOMPARE(fileBytes(dir.filePath(Poe2CharacterCapture::kListFile)), routes.list);
    QCOMPARE(fileBytes(dir.filePath(files.at(0))), routes.replies.at(0));
    QCOMPARE(fileBytes(dir.filePath(files.at(1))), refused);

    // The summary says which reply the reader refused and names nobody.
    const QString summary = QString::fromUtf8(
        fileBytes(dir.filePath(Poe2CharacterCapture::kSummaryFile)));
    QVERIFY(summary.endsWith('\n'));
    const QStringList lines = summary.chopped(1).split('\n');
    QCOMPARE(lines.size(), 3);
    QVERIFY2(lines.at(0).contains("reader takes it; it has 2 entries"), qPrintable(summary));
    QVERIFY2(lines.at(1).contains("reader takes it"), qPrintable(summary));
    QVERIFY2(lines.at(2).contains("reader REFUSES it"), qPrintable(summary));
    for (const QString &name : routes.names) {
        QVERIFY2(!summary.contains(name), qPrintable(summary));
    }

    // The limiter's record: each exchange with its rate-limit headers.
    const QList<QByteArray> exchanges
        = fileBytes(dir.filePath(Poe2CharacterCapture::kExchangesFile)).trimmed().split('\n');
    QCOMPARE(exchanges.size(), asked.size());
    QStringList recorded;
    for (const QByteArray &line : exchanges) {
        const QJsonObject exchange = QJsonDocument::fromJson(line).object();
        const QJsonObject headers = exchange.value("headers").toObject();
        QVERIFY2(headers.value("x-rate-limit-policy").toString().endsWith("-poe2"),
                 line.constData());
        QCOMPARE(headers.value("x-rate-limit-account").toString(), QString("30:10:60"));
        recorded << QString(exchange.value("kind").toString() == "head" ? "HEAD " : "GET ")
                        + exchange.value("url").toString();
    }
    QCOMPARE(recorded, asked);

    // No reply was stored in the data directory: no file there holds a
    // character's id, which only the replies carry.
    for (const QString &id : routes.ids) {
        QCOMPARE(filesHolding(fixture.dir.path(), id.toUtf8()), QStringList());
        QVERIFY(!filesHolding(dir.path(), id.toUtf8()).isEmpty());
    }
    QCOMPARE(surprises(fixture), QString());
}

// A request the API refuses ends the capture: what came before is kept, the
// summary says which request it was, and nothing is asked after it.
void AppSmokeTest::poe2CaptureAsksNothingAfterARefusal()
{
    const Poe2Routes routes;
    QTemporaryDir out;
    QVERIFY(out.isValid());
    const QDir dir(out.path());
    AppFixture fixture([&routes](AppFixture &f) {
        routes.serve(*f.network);
        // The first character is refused, probe and all.
        f.network->answer(routes.characterUrl(0),
                          {.status = 403, .error = QNetworkReply::ContentAccessDenied});
    });
    QVERIFY(fixture.logInAndLoad());
    ScreenshotOnFailure screenshot{fixture.window()};

    const std::optional<bool> complete = capturePoe2(fixture, dir);
    QVERIFY2(complete.has_value(), "the capture did not end");
    QVERIFY(!*complete);

    const QStringList asked{
        QString("HEAD ") + Poe2Routes::kList,
        QString("GET ") + Poe2Routes::kList,
        "HEAD " + routes.characterUrl(0),
    };
    QCOMPARE(poe2Requests(fixture), asked);
    QCOMPARE(fixture.apiRequests().size(), asked.size());

    QCOMPARE(fileBytes(dir.filePath(Poe2CharacterCapture::kListFile)), routes.list);
    QVERIFY(!dir.exists(Poe2CharacterCapture::characterFile(1)));
    QVERIFY(!dir.exists(Poe2CharacterCapture::characterFile(2)));
    const QString summary = QString::fromUtf8(
        fileBytes(dir.filePath(Poe2CharacterCapture::kSummaryFile)));
    const QStringList lines = summary.chopped(1).split('\n');
    QCOMPARE(lines.size(), 2);
    QCOMPARE(lines.at(1), QString("character 1: FAILED (Http, HTTP status 403)"));
    QVERIFY2(!summary.contains(routes.names.at(0)), qPrintable(summary));

    // A directory that holds a capture is not written to again: a second
    // run would be mixed with the first. It is refused before anything is
    // asked, and what the first left stays as it was.
    const QByteArray exchanges = fileBytes(dir.filePath(Poe2CharacterCapture::kExchangesFile));
    const std::optional<bool> again = capturePoe2(fixture, dir);
    QVERIFY2(again.has_value(), "the second capture did not end");
    QVERIFY(!*again);
    QCOMPARE(poe2Requests(fixture), asked);
    QCOMPARE(QString::fromUtf8(fileBytes(dir.filePath(Poe2CharacterCapture::kSummaryFile))),
             summary);
    QCOMPARE(fileBytes(dir.filePath(Poe2CharacterCapture::kExchangesFile)), exchanges);
    QCOMPARE(fixture.dialogs, QStringList());
}

// A list with an entry that names no character is kept, and no character
// is asked for: the numbered replies would no longer follow the list.
void AppSmokeTest::poe2CaptureAsksForNoCharacterOfAListThatLeavesOneUnnamed()
{
    Poe2Routes routes;
    QJsonObject list = QJsonDocument::fromJson(routes.list).object();
    QJsonArray entries = list.value("characters").toArray();
    QJsonObject unnamed = entries.at(1).toObject();
    unnamed.remove("name");
    entries.replace(1, unnamed);
    list.insert("characters", entries);
    routes.list = QJsonDocument(list).toJson(QJsonDocument::Compact);

    QTemporaryDir out;
    QVERIFY(out.isValid());
    const QDir dir(out.path());
    AppFixture fixture([&routes](AppFixture &f) { routes.serve(*f.network); });
    QVERIFY(fixture.logInAndLoad());
    ScreenshotOnFailure screenshot{fixture.window()};

    const std::optional<bool> complete = capturePoe2(fixture, dir);
    QVERIFY2(complete.has_value(), "the capture did not end");
    QVERIFY(!*complete);

    const QStringList asked{
        QString("HEAD ") + Poe2Routes::kList,
        QString("GET ") + Poe2Routes::kList,
    };
    QCOMPARE(poe2Requests(fixture), asked);
    QCOMPARE(fileBytes(dir.filePath(Poe2CharacterCapture::kListFile)), routes.list);
    const QString summary = QString::fromUtf8(
        fileBytes(dir.filePath(Poe2CharacterCapture::kSummaryFile)));
    QVERIFY2(summary.contains("FAILED (1 of its 2 entries names no character)"),
             qPrintable(summary));
    QCOMPARE(surprises(fixture), QString());
}

// The limiter's record cannot say that it stopped being written, so the
// capture counts it at the end: here the record is emptied while the last
// character is asked for, and the capture, with every reply in its file,
// is not complete.
void AppSmokeTest::poe2CaptureIsNotCompleteWithoutEveryReplyOnRecord()
{
    const Poe2Routes routes;
    QTemporaryDir out;
    QVERIFY(out.isValid());
    const QDir dir(out.path());
    const QString record = dir.filePath(Poe2CharacterCapture::kExchangesFile);
    AppFixture fixture([&routes, record](AppFixture &f) {
        routes.serve(*f.network);
        f.network->answer([last = routes.characterUrl(1),
                           record](QNetworkAccessManager::Operation,
                                   const QUrl &asked) -> std::optional<ScriptedNetwork::Answer> {
            if (asked.toString() == last) {
                QFile::resize(record, 0);
            }
            return std::nullopt; // answered by the rule before this one
        });
    });
    QVERIFY(fixture.logInAndLoad());
    ScreenshotOnFailure screenshot{fixture.window()};

    const std::optional<bool> complete = capturePoe2(fixture, dir);
    QVERIFY2(complete.has_value(), "the capture did not end");
    QVERIFY(!*complete);

    QCOMPARE(fileBytes(dir.filePath(Poe2CharacterCapture::characterFile(2))), routes.replies.at(1));
    const QString summary = QString::fromUtf8(
        fileBytes(dir.filePath(Poe2CharacterCapture::kSummaryFile)));
    const QStringList lines = summary.chopped(1).split('\n');
    QCOMPARE(lines.size(), 4);
    QVERIFY2(lines.at(3).startsWith("FAILED: poe2-exchanges.jsonl holds ")
                 && lines.at(3).endsWith(" of the 3 replies"),
             qPrintable(summary));
    QCOMPARE(surprises(fixture), QString());
}

ACQ_TEST_GUI_SCENARIO_MAIN(AppSmokeTest)
#include "tst_appsmoke.moc"
