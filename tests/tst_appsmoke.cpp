// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

// What runs on the real Application (appfixture.h, #377) and is not a
// scenario file (tests/scenarios/README.md), one test per process. The
// release smoke list (RELEASE.md, "The smoke list") was written here first;
// its steps, and the scenarios that came after them, are files in
// tests/scenarios now. What is left is what a file cannot say: a hook on the
// thread that loads the items, a login no user can make, a store another
// realm's session wrote, the live_capture tool's own code, and an entry of
// the menus as the window never leaves one. And what was written here since
// and is not a file yet: settings.ini read and written as it is, and an item
// moved in the game (#653).

#include <QTest>

#include <QCheckBox>
#include <QComboBox>
#include <QDebug>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QInputDialog>
#include <QMenu>
#include <QSemaphore>
#include <QSignalSpy>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QTabBar>
#include <QTabWidget>
#include <QThread>

#include <algorithm>
#include <atomic>
#include <chrono>

#include <spdlog/sinks/dist_sink.h>
#include <spdlog/spdlog.h>

#include "appfixture.h"
#include "control/controlclient.h"
#include "control/controlservice.h"
#include "control/controltools.h"
#include "datastore/characterrepo.h"
#include "datastore/globalstore.h"
#include "datastore/searchrepo.h"
#include "itemsfromwire.h"
#include "liverecord.h"
#include "poe2capture.h"
#include "refreshworker.h"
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
    // Not smoke steps: settings.ini as a user has it, byte for byte.
    void settingsFileIsReadAndWrittenAsItIs();
    void firstStartUsesTheDefaultSettings();
    // Of the live_capture tool (#640): what a live run asks of the realm `poe2`, the
    // characters and nothing else, and what it leaves of the replies.
    void poe2CaptureAsksForTheCharactersAndNothingElse();
    void poe2CaptureAsksNothingAfterARefusal();
    void poe2CaptureAsksForNoCharacterOfAListThatLeavesOneUnnamed();
    void poe2CaptureIsNotCompleteWithoutEveryReplyOnRecord();
    // Not smoke steps (#653): an item moved in the game is shown, and
    // posted, once, where it went, when only that tab is refreshed, and it
    // is shown once at the next start.
    void movedItemIsShownOnceWhereItWent();
    void movedItemIsPostedOnceWhereItWent();
    void movedItemIsShownOnceAtTheNextStart();
    // Of the local control's tool `refresh` (#930), what a scenario file
    // cannot say: the refresh runs when the tool answers, and none runs
    // where the worker refuses.
    void theControlsRefreshRunsWhenItAnswers();
    void theControlsRefreshSaysThatNoneRunsWhereTheWorkerRefuses();
    // Of `wait` in the local control's tool `status` (#985), what a scenario
    // file cannot say, since a line of one is answered before the next is
    // read: an answer is held, until Acquisition is idle or the time is up,
    // other calls are answered meanwhile, and what waits is dropped when the
    // control is switched off.
    void theControlsStatusWaitsUntilTheRefreshHasEnded();
    void theControlsStatusWaitsUntilTheStoredItemsAreLoaded();
    void theControlDropsWhatWaitsWhenItIsSwitchedOff();
    // Of the local control's tool `items` (#930, #985), what a scenario file
    // cannot say: an id that names an item held in two places is answered in
    // both.
    void theControlAnswersAnItemHeldInTwoPlacesInBoth();
    // And a stack's size as a number (#995): the scene a file is served
    // holds no stack.
    void theControlSaysAStacksSizeAsANumber();
    void theControlSaysWhereOnACharacterAnItemIs_data();
    void theControlSaysWhereOnACharacterAnItemIs();
    // Of the local control's tool `places` (#985), what a scenario file
    // cannot reach: the scene a file is served holds no map tab.
    void theControlSaysTheOldestReplyAMapTabsItemsCameFrom_data();
    void theControlSaysTheOldestReplyAMapTabsItemsCameFrom();
    // Of the local control's tools that change the search tabs (#985), what
    // a scenario file cannot say: they are refused while the user has a
    // dialog or a menu of the window open.
    void theControlLeavesTheSearchTabsWhileADialogOrAMenuIsOpen();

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

    // A call of a tool of the local control, made when this is built, and
    // its answer once it has one: a call that waits (`wait`, #985) is
    // answered on a later turn of the event loop, and every other before the
    // call returns.
    class ControlCall
    {
    public:
        ControlCall(ControlService &control, const QString &tool, const QJsonObject &arguments)
        {
            const std::vector<mcp::Tool> tools = controlToolList();
            const auto listed = std::ranges::find(tools, tool, &mcp::Tool::name);
            if (listed == tools.end()) {
                qFatal("ControlCall: there is no tool %s", qPrintable(tool));
            }
            control.call(*listed, arguments, [kept = m_answer](const mcp::Called &called) {
                *kept = called;
            });
        }

        bool answered() const { return m_answer->has_value(); }
        // What the tool answered: a failure that says so where it has not.
        mcp::Called answer() const
        {
            return m_answer->value_or(mcp::text("(the call is not answered)", true));
        }
        // The same as the JSON object it is, for a tool that answers one.
        QJsonObject said() const
        {
            return QJsonDocument::fromJson(controlText(answer()).toUtf8()).object();
        }

    private:
        std::shared_ptr<std::optional<mcp::Called>> m_answer
            = std::make_shared<std::optional<mcp::Called>>();
    };

    // What a tool of the local control answers, where it answers before its
    // call returns.
    mcp::Called answerOf(ControlService &control,
                         const mcp::Tool &tool,
                         const QJsonObject &arguments)
    {
        return ControlCall(control, tool.name, arguments).answer();
    }

    // The item named `name` of a tab's reply, as the game sent it.
    QJsonObject itemNamed(const AppFixture::Tab &tab, const QString &name)
    {
        const QJsonArray items = QJsonDocument::fromJson(tab.reply).object().value("items").toArray();
        for (const QJsonValue &item : items) {
            if (item.toObject().value("name").toString() == name) {
                return item.toObject();
            }
        }
        qFatal("itemNamed: tab %s has no item named %s", qPrintable(tab.name), qPrintable(name));
    }

    // The reply for a tab with the item named `name` taken out of it.
    QByteArray without(const AppFixture::Tab &tab, const QString &name)
    {
        QJsonObject stash = QJsonDocument::fromJson(tab.reply).object();
        QJsonArray kept;
        for (const QJsonValue &item : stash.value("items").toArray()) {
            if (item.toObject().value("name").toString() != name) {
                kept.append(item);
            }
        }
        if (kept.size() + 1 != stash.value("items").toArray().size()) {
            qFatal("without: tab %s has no item named %s", qPrintable(tab.name), qPrintable(name));
        }
        stash.insert("items", kept);
        return QJsonDocument(stash).toJson(QJsonDocument::Compact);
    }

    // The reply for a tab once `item` has been put into it, at x and y.
    QByteArray with(const AppFixture::Tab &tab, QJsonObject item, int x, int y)
    {
        item.insert("x", x);
        item.insert("y", y);
        QJsonObject stash = QJsonDocument::fromJson(tab.reply).object();
        QJsonArray items = stash.value("items").toArray();
        items.append(item);
        stash.insert("items", items);
        return QJsonDocument(stash).toJson(QJsonDocument::Compact);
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

    QCOMPARE(writeLiveRecord(fixture.window(), fixture.tree(), QDir(out.path())), QString());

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
        const QString problem = writeLiveRecord(fixture.window(),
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
        &RefreshWorker::statusUpdate,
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
    emit fixture.access().login().loginRequested(
        makeTestIdentity(AppFixture::kAccount, "poe3", AppFixture::kLeague));
    QVERIFY(!fixture.access().hasSession());
    const auto labels = fixture.access().login().findChildren<QLabel *>();
    QVERIFY(std::ranges::any_of(labels, [](const QLabel *label) {
        return label->text().contains("does not know the realm 'poe3'");
    }));
}

// The window is told the login's state when it is built, not only when the
// state changes afterwards: a session started with nobody signed in says so
// from its first moment. The login window emits loginRequested for a login
// in force and for no other (F77; LoginDialog::loginWithOAuth), and the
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

    // Name and Price: the two columns the smoke list is about.
    QStringList shown(const AppFixture &fixture)
    {
        return viewTranscript(fixture.tree(), 2);
    }

    // Not a real session id: the shape of one, 32 hexadecimal digits.
    constexpr const char *kTestSessionId = "00112233445566778899aabbccddeeff";

    // What a shop scenario must end without: a request the script did not
    // answer, or a dialog other than the ones it expected.
    QString surprisesBeyond(const AppFixture &fixture, qsizetype expected_dialogs)
    {
        QStringList found;
        for (const QString &url : fixture.network->unanswered()) {
            found << "unanswered request: " + url;
        }
        for (const QString &dialog : fixture.dialogs.mid(expected_dialogs)) {
            found << "dialog: " + dialog;
        }
        return found.join('\n');
    }

    // Runs SQL on the user store before the application opens it.
    void alterStore(const AppFixture &fixture, const QStringList &statements)
    {
        const QString connection = "appsmoke-alter";
        {
            QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", connection);
            db.setDatabaseName(QDir(fixture.dir.filePath("data"))
                                   .filePath(QString("userstore-%1.db").arg(AppFixture::kAccount)));
            if (!db.open()) {
                qFatal("alterStore: cannot open the user store");
            }
            QSqlQuery query(db);
            for (const QString &statement : statements) {
                if (!query.exec(statement)) {
                    qFatal("alterStore: %s failed: %s",
                           qPrintable(statement),
                           qPrintable(query.lastError().text()));
                }
            }
            db.close();
        }
        QSqlDatabase::removeDatabase(connection);
    }

    // The model's own account of what it was told: one line for each run of
    // rows removed or inserted, under which header, and one for a reset.
    class ModelRecord : public QObject
    {
    public:
        explicit ModelRecord(const QAbstractItemModel &model)
        {
            connect(&model, &QAbstractItemModel::modelReset, this, [this] { lines << "reset"; });
            connect(&model,
                    &QAbstractItemModel::rowsRemoved,
                    this,
                    [this](const QModelIndex &parent, int first, int last) {
                        lines << QString("%1 removed from %2")
                                     .arg(last - first + 1)
                                     .arg(parent.data().toString());
                    });
            connect(&model,
                    &QAbstractItemModel::rowsInserted,
                    this,
                    [this](const QModelIndex &parent, int first, int last) {
                        lines << QString("%1 inserted in %2")
                                     .arg(last - first + 1)
                                     .arg(parent.data().toString());
                    });
        }
        QStringList lines;
    };

    // From now on the API serves the scene as it is once the jewel of the
    // first tab has been moved to a free place in the second, at 0, 0.
    void moveTheJewelToTheSecondTab(AppFixture &fixture)
    {
        const QJsonObject jewel = itemNamed(fixture.tabs[0], "Hollow Vision");
        fixture.serveStash(fixture.tabs[0].id, without(fixture.tabs[0], "Hollow Vision"));
        fixture.serveStash(fixture.tabs[1].id, with(fixture.tabs[1], jewel, 0, 0));
    }

} // namespace

// #653, on the application. The jewel of the first tab has been moved in the
// game to the second, and the second alone is refreshed. The tree shows it
// once, under the second tab, whose name prices it. The first tab's rows are
// replaced by row operations, before the second's, and the model is never
// reset.
void AppSmokeTest::movedItemIsShownOnceWhereItWent()
{
    AppFixture fixture;
    QVERIFY(fixture.logInAndLoad());
    ScreenshotOnFailure screenshot{fixture.window()};
    fixture.tree().expandAll();
    fixture.select("~price 2 chaos");
    QCOMPARE(shown(fixture),
             QStringList({
                 "  [-] #16, \"KB/CF Champ\"",
                 "        Viper Suit Loricated Ringmail",
                 "        Iron Will Support",
                 "        Hollow Vision Hypnotic Eye Jewel",
                 "*>[-] #22, \"~price 2 chaos\" [price 2 chaos]",
                 "        Sol Buckle Chain Belt | price 2 chaos",
                 "        Hypnotic Finger Moonstone Ring | price 2 chaos",
                 "        Grim Arbiter Searching Eye Jewel | price 2 chaos",
                 "  [-] #24, \"Market\"",
                 "        Dragon Crown Close Helmet | price 3 chaos",
             }));

    moveTheJewelToTheSecondTab(fixture);
    ModelRecord told(*fixture.tree().model());
    const auto outcome = fixture.refresh([&] { fixture.menuAction("Refresh Selected").trigger(); });
    QVERIFY(AppFixture::isClean(outcome));
    saveTestScreenshot(fixture.window(), "refreshed");
    // The selected tab is the only one fetched.
    QCOMPARE(fixture.apiGets().join(' '),
             QString("/stash/Hardcore /stash/Hardcore/%1").arg(fixture.tabs[1].id));

    // One line for the jewel, under the second tab.
    QCOMPARE(shown(fixture),
             QStringList({
                 "  [-] #16, \"KB/CF Champ\"",
                 "        Viper Suit Loricated Ringmail",
                 "        Iron Will Support",
                 "*>[-] #22, \"~price 2 chaos\" [price 2 chaos]",
                 "        Sol Buckle Chain Belt | price 2 chaos",
                 "        Hypnotic Finger Moonstone Ring | price 2 chaos",
                 "        Hollow Vision Hypnotic Eye Jewel | price 2 chaos",
                 "        Grim Arbiter Searching Eye Jewel | price 2 chaos",
                 "  [-] #24, \"Market\"",
                 "        Dragon Crown Close Helmet | price 3 chaos",
             }));
    // The tab it left was told first, by row operations: a source's rows
    // leave and what it still holds comes back (M3 D3).
    QCOMPARE(told.lines,
             QStringList({
                 "3 removed from #16, \"KB/CF Champ\"",
                 "2 inserted in #16, \"KB/CF Champ\"",
                 "3 removed from #22, \"~price 2 chaos\" [price 2 chaos]",
                 "4 inserted in #22, \"~price 2 chaos\" [price 2 chaos]",
             }));
    QCOMPARE(surprises(fixture), QString());
}

// #653, at the next start. An earlier session refreshed the second tab alone
// after the jewel had gone to it. The stored replies stay as the game sent
// them (F62): the second tab's holds the jewel, and so does the first's,
// fetched before it. The tree shows the jewel once, under the tab whose reply
// was fetched later.
void AppSmokeTest::movedItemIsShownOnceAtTheNextStart()
{
    AppFixture fixture([](AppFixture &f) {
        const QByteArray reply = with(f.tabs[1], itemNamed(f.tabs[0], "Hollow Vision"), 0, 0);
        {
            const auto store = openTestUserStore(QDir(f.dir.filePath("data")), AppFixture::kAccount);
            const auto stash = json::readStash(reply);
            if (!stash
                || !store->stashes().saveStash(*stash,
                                               reply,
                                               AppFixture::kRealm,
                                               AppFixture::kLeague)) {
                qFatal("movedItemIsShownOnceAtTheNextStart: cannot store the second tab's reply");
            }
        }
        // When each reply was fetched, as the store writes a time.
        const QString fetched = "UPDATE stashes SET json_fetched_at = '%1' WHERE id = '%2'";
        alterStore(f,
                   {fetched.arg("2026-12-12T09:00:00.000+01:00", f.tabs[0].id),
                    fetched.arg("2026-12-12T21:30:00.250+01:00", f.tabs[1].id),
                    fetched.arg("2026-12-12T09:00:00.000+01:00", f.tabs[2].id)});
    });
    QVERIFY(fixture.logInAndLoad());
    ScreenshotOnFailure screenshot{fixture.window()};
    fixture.tree().expandAll();
    QCOMPARE(shown(fixture),
             QStringList({
                 "  [-] #16, \"KB/CF Champ\"",
                 "        Viper Suit Loricated Ringmail",
                 "        Iron Will Support",
                 "  [-] #22, \"~price 2 chaos\" [price 2 chaos]",
                 "        Sol Buckle Chain Belt | price 2 chaos",
                 "        Hypnotic Finger Moonstone Ring | price 2 chaos",
                 "        Hollow Vision Hypnotic Eye Jewel | price 2 chaos",
                 "        Grim Arbiter Searching Eye Jewel | price 2 chaos",
                 "  [-] #24, \"Market\"",
                 "        Dragon Crown Close Helmet | price 3 chaos",
             }));
    QCOMPARE(surprises(fixture), QString());
}

// #653, in the shop. The same move and the same refresh; then the user types
// a price for the jewel, which is its price whatever the tab's name says, and
// updates the shop. The post links it once, where it is, and has no link to
// the place it left.
void AppSmokeTest::movedItemIsPostedOnceWhereItWent()
{
    AppFixture fixture;
    QVERIFY(fixture.logInAndLoad());
    ScreenshotOnFailure screenshot{fixture.window()};
    fixture.tree().expandAll();
    fixture.serveForum();
    QVERIFY(fixture.answerMenuDialog("Forum shop thread...", AppFixture::kForumThread));
    QVERIFY(fixture.answerMenuDialog("Update shop POESESSID", kTestSessionId));

    moveTheJewelToTheSecondTab(fixture);
    fixture.select("~price 2 chaos");
    const auto outcome = fixture.refresh([&] { fixture.menuAction("Refresh Selected").trigger(); });
    QVERIFY(AppFixture::isClean(outcome));
    QCOMPARE(fixture.apiGets().join(' '),
             QString("/stash/Hardcore /stash/Hardcore/%1").arg(fixture.tabs[1].id));

    fixture.select("Hollow Vision");
    fixture.typePrice("7");
    fixture.menuAction("Update forum shop(s)").trigger();
    QVERIFY2(QTest::qWaitFor([&] { return fixture.statusText().contains("Shop threads updated"); },
                             15000),
             qPrintable(fixture.statusText() + '\n' + fixture.websiteRequests().join('\n')));
    QCOMPARE(fixture.forumPosts().size(), 1);

    // The website lists the second tab as number 21, and the first, which
    // the jewel left at 4, 6, as number 15.
    const QString content = AppFixture::formField(fixture.forumPosts().last(), "content");
    const QStringList links = content.split("[linkItem ", Qt::SkipEmptyParts).mid(1);
    QCOMPARE(links.size(), 1);
    QCOMPARE(content,
             QString(R"([spoiler][spoiler=" ~b/o 7 chaos"])"
                     R"([linkItem location="Stash22" league="Hardcore" x="0" y="0" realm="pc"])"
                     R"([/spoiler][/spoiler])"));
    QCOMPARE(surprisesBeyond(fixture, 0), QString());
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

namespace {

    QString settingsFile(const AppFixture &fixture)
    {
        return fixture.dir.filePath("settings.ini");
    }

    // What settings.ini holds once every change is on disk: its one section,
    // with the keys in alphabetical order. On Windows Qt keeps them in the order
    // they were first written, and ends each line with "\r\n".
    QString savedSettings(const AppFixture &fixture)
    {
        fixture.settings().sync();
        QFile file(settingsFile(fixture));
        if (!file.open(QIODevice::ReadOnly)) {
            qFatal("savedSettings: cannot read settings.ini");
        }
        QStringList lines = QString::fromUtf8(file.readAll()).replace("\r\n", "\n").split('\n');
        // The section's name stays first, and the end of the last line last.
        if (lines.size() > 2) {
            std::sort(lines.begin() + 1, lines.end() - 1);
        }
        return lines.join('\n');
    }

    // The named boxes of the login dialog and the named entries of the
    // window's menus that are ticked, in the order asked for.
    template<typename Checkable>
    QStringList ticked(const QWidget &parent, const QStringList &names)
    {
        QStringList found;
        for (const QString &name : names) {
            const auto *checkable = parent.findChild<Checkable *>(name);
            if (!checkable) {
                qFatal("ticked: there is no %s", qPrintable(name));
            }
            if (checkable->isChecked()) {
                found << name;
            }
        }
        return found;
    }

    const QStringList kLoginBoxes{"advancedCheckBox",
                                  "rememberMeCheckBox",
                                  "reportCrashesCheckBox",
                                  "proxyCheckBox"};
    const QStringList kMenuTicks{"actionGetMapStashes",
                                 "actionGetUniqueStashes",
                                 "actionSetAutomaticTabRefresh",
                                 "actionSetAutomaticallyShopUpdate",
                                 "actionSetDarkTheme",
                                 "actionSetLightTheme",
                                 "actionSetDefaultTheme",
                                 "actionLoggingWARN",
                                 "actionLoggingINFO"};

    // The boxes of the currency dialog, by their labels.
    QCheckBox &currencyBox(const AppFixture &fixture, const QString &label)
    {
        for (QCheckBox *box : fixture.window().findChildren<QCheckBox *>()) {
            if (box->text() == label) {
                return *box;
            }
        }
        qFatal("currencyBox: there is no box %s", qPrintable(label));
    }

} // namespace

// A settings.ini an earlier start left is read to its values, not to the
// defaults; and once the settings are changed from the window the file has
// the same keys, written the same way. Not in it: `version` and
// `show_exalt`, which only earlier versions wrote, and
// `poe2_characters_not_before`, a time (tst_applogin). In it but not changed:
// what the login dialog's options and the update notice write.
void AppSmokeTest::settingsFileIsReadAndWrittenAsItIs()
{
    AppFixture fixture([](AppFixture &before) {
        QFile file(settingsFile(before));
        if (!file.open(QIODevice::WriteOnly)
            || (file.write("[General]\n"
                           "account=PreviousAccount#1111\n"
                           "autoupdate=true\n"
                           "autoupdate_interval=45\n"
                           "get_map_stashes=true\n"
                           "get_unique_stashes=true\n"
                           "league=Hardcore\n"
                           "league_poe2=Early Access\n"
                           "log_level=warning\n"
                           "login_tab=oauthTab\n"
                           "network_capture_enabled=true\n"
                           "realm=pc\n"
                           "remember_user=false\n"
                           "report_crashes=false\n"
                           "session_id=0123456789abcdef0123456789abcdef\n"
                           "shop_autoupdate=true\n"
                           "show_advanced_login_options=true\n"
                           "show_chaos=true\n"
                           "show_divine=true\n"
                           "skip_prerelease=98.0.0\n"
                           "skip_release=98.0.0\n"
                           "theme=dark\n"
                           "tooltip_tab=1\n"
                           "use_system_proxy=false\n")
                < 0)) {
            qFatal("cannot write settings.ini");
        }
    });
    const QWidget &login = fixture.access().login();
    QCOMPARE(ticked<QCheckBox>(login, kLoginBoxes), QStringList({"advancedCheckBox"}));
    QCOMPARE(login.findChild<QComboBox *>("themeComboBox")->currentText(), QString("dark"));

    QVERIFY(fixture.logInAndLoad());
    ScreenshotOnFailure screenshot{fixture.window()};
    MainWindow &window = fixture.window();
    QCOMPARE(ticked<QAction>(window, kMenuTicks),
             QStringList({"actionGetMapStashes",
                          "actionGetUniqueStashes",
                          "actionSetAutomaticTabRefresh",
                          "actionSetAutomaticallyShopUpdate",
                          "actionSetDarkTheme",
                          "actionLoggingINFO"}));
    // The level in force is not the stored one, as after --log-level: the menu
    // shows the one in force, and the stored one stays (#908).
    QVERIFY(savedSettings(fixture).contains("\nlog_level=warning\n"));
    auto *tooltip_tabs = window.findChild<QTabWidget *>("itemInfoTypeTabs");
    QVERIFY(tooltip_tabs);
    QCOMPARE(tooltip_tabs->currentIndex(), 1);
    QCOMPARE(QDir(fixture.dir.path()).entryList({"network-capture-*.jsonl"}).size(), 1);
    fixture.menuAction("List currency...").trigger();
    QVERIFY(currencyBox(fixture, "show chaos ratio").isChecked());
    QVERIFY(currencyBox(fixture, "show divine ratio").isChecked());

    for (const char *action : {"actionGetMapStashes",
                               "actionGetUniqueStashes",
                               "actionSetAutomaticTabRefresh",
                               "actionSetAutomaticallyShopUpdate",
                               "actionSetLightTheme"}) {
        window.findChild<QAction *>(action)->trigger();
    }
    fixture.menuAction("ERROR").trigger();
    tooltip_tabs->setCurrentIndex(2);
    currencyBox(fixture, "show chaos ratio").setChecked(false);
    currencyBox(fixture, "show divine ratio").setChecked(false);
    fixture.access().itemsManager().setAutoUpdateInterval(12);
    emit window.setSessionId("fedcba9876543210fedcba9876543210");

    QCOMPARE(savedSettings(fixture),
             QString("[General]\n"
                     "account=ExampleAccount#0000\n"
                     "autoupdate=false\n"
                     "autoupdate_interval=12\n"
                     "get_map_stashes=false\n"
                     "get_unique_stashes=false\n"
                     "league=Hardcore\n"
                     "league_poe2=Early Access\n"
                     "log_level=error\n"
                     "login_tab=oauthTab\n"
                     "network_capture_enabled=true\n"
                     "realm=pc\n"
                     "remember_user=false\n"
                     "report_crashes=false\n"
                     "session_id=fedcba9876543210fedcba9876543210\n"
                     "shop_autoupdate=false\n"
                     "show_advanced_login_options=true\n"
                     "show_chaos=false\n"
                     "show_divine=false\n"
                     "skip_prerelease=98.0.0\n"
                     "skip_release=98.0.0\n"
                     "theme=light\n"
                     "tooltip_tab=2\n"
                     "use_system_proxy=false\n"));
    QCOMPARE(surprises(fixture), QString());
}

// With no setting saved, each is at its default, and the file then holds
// what a first start and a first login write.
void AppSmokeTest::firstStartUsesTheDefaultSettings()
{
    AppFixture fixture([](AppFixture &before) { before.settings().clear(); });
    const QWidget &login = fixture.access().login();
    QCOMPARE(ticked<QCheckBox>(login, kLoginBoxes),
             QStringList({"rememberMeCheckBox", "reportCrashesCheckBox"}));
    QCOMPARE(login.findChild<QComboBox *>("themeComboBox")->currentText(), QString("default"));
    QCOMPARE(login.findChild<QComboBox *>("realmComboBox")->currentText(), QString("pc"));
    QCOMPARE(savedSettings(fixture),
             QString("[General]\n"
                     "login_tab=oauthTab\n"
                     "realm=pc\n"
                     "theme=default\n"));

    QVERIFY(fixture.logInAndLoad());
    ScreenshotOnFailure screenshot{fixture.window()};
    QCOMPARE(ticked<QAction>(fixture.window(), kMenuTicks),
             QStringList({"actionSetDefaultTheme", "actionLoggingINFO"}));
    QCOMPARE(fixture.window().findChild<QTabWidget *>("itemInfoTypeTabs")->currentIndex(), 0);
    QVERIFY(QDir(fixture.dir.path()).entryList({"network-capture-*.jsonl"}).isEmpty());
    QCOMPARE(savedSettings(fixture),
             QString("[General]\n"
                     "account=ExampleAccount#0000\n"
                     "league=Hardcore\n"
                     "login_tab=oauthTab\n"
                     "realm=pc\n"
                     "show_chaos=true\n"
                     "show_divine=true\n"
                     "theme=default\n"));
    QCOMPARE(surprises(fixture), QString());
}

// The local control's tool `refresh` (src/control, #930), where no scenario
// file reaches. A file looks at a settled application, so it cannot tell a
// refresh the tool has started from one it has left to be started. The tool
// asks whether a refresh runs and calls the window in one turn, and queues
// nothing: nothing can start another refresh in between, which the window
// would refuse in a box in front of the user, and what the answer says of
// the refresh is read once it has started. That holds for each function of
// the window the tool calls: for places selected by a key, for every place
// and for the lists alone.
void AppSmokeTest::theControlsRefreshRunsWhenItAnswers()
{
    AppFixture fixture;
    QVERIFY(fixture.logInAndLoad());
    ScreenshotOnFailure screenshot{fixture.window()};
    ControlService &control = fixture.access().control();
    const std::vector<mcp::Tool> tools = controlToolList();
    const auto refresh = std::ranges::find(tools, QString("refresh"), &mcp::Tool::name);
    QVERIFY(refresh != tools.end());

    for (const QJsonObject &arguments : {
             QJsonObject{{"places", QJsonObject{{"checked", true}}}},
             QJsonObject{{"places", QJsonObject{}}},
             QJsonObject{{"lists_only", true}},
         }) {
        // What the answer says of the refresh is what the worker says then.
        bool answered_running = false;
        bool running = false;
        const auto outcome = fixture.refresh([&] {
            const mcp::Called called = answerOf(control, *refresh, arguments);
            answered_running = !called.failed
                               && QJsonDocument::fromJson(controlText(called).toUtf8())
                                      .object()
                                      .value("refresh_running")
                                      .toBool();
            running = fixture.access().itemsWorker().isRefreshing();
        });
        const QByteArray asked = QJsonDocument(arguments).toJson(QJsonDocument::Compact);
        QVERIFY2(answered_running, asked.constData());
        QVERIFY2(running, asked.constData());
        QVERIFY2(AppFixture::isClean(outcome), asked.constData());
    }
    QCOMPARE(surprises(fixture), QString());
}

// The local control's tool `refresh` (src/control, #930), where no scenario
// file reaches: places are selected, and no refresh is started. The worker
// refuses a selection of which its own list holds no tab, on the status bar
// and with no end of a refresh to wait for. Its list and the places
// published differ after a refresh that took a tab deleted in the game out
// of the worker's list and then failed: the place stays published until the
// next snapshot (M2 D3). No word of a scenario fails a refresh once its list
// has arrived, so a place the worker does not list is handed to the items
// manager here, as the reply of a tab of another id, without items.
void AppSmokeTest::theControlsRefreshSaysThatNoneRunsWhereTheWorkerRefuses()
{
    AppFixture fixture;
    QVERIFY(fixture.logInAndLoad());
    ScreenshotOnFailure screenshot{fixture.window()};
    ControlService &control = fixture.access().control();
    const std::vector<mcp::Tool> tools = controlToolList();
    const auto refresh = std::ranges::find(tools, QString("refresh"), &mcp::Tool::name);
    QVERIFY(refresh != tools.end());

    const QString unlisted_id = "0000000000";
    const SceneTab unlisted = readSceneTab("stash-priced-by-name.json",
                                           emptyGameData(),
                                           unlisted_id,
                                           "Deleted in the game");
    fixture.access().itemsManager().onTabRefreshed(unlisted.location, {});
    fixture.settle();

    const QSignalSpy finished(&fixture.access().itemsManager(), &ItemsManager::refreshFinished);
    const mcp::Called called = answerOf(control,
                                        *refresh,
                                        {{"places", QJsonObject{{"id", unlisted_id}}}});
    QVERIFY2(!called.failed, qPrintable(controlText(called)));
    QVERIFY(!fixture.access().itemsWorker().isRefreshing());
    QCOMPARE(
        controlText(called).split('\n'),
        QStringList({
            R"({)",
            R"(    "left_out": 0,)",
            R"(    "matched": 1,)",
            R"(    "matched_nothing": {},)",
            R"(    "places": [)",
            R"(        {"checked":true,"colour":"638000","id":"0000000000","index":21,"items":0,"kind":"stash","locked":false,"name":"Deleted in the game","public":false,"type":"PremiumStash"})",
            R"(    ],)",
            R"(    "refresh_running": false,)",
            R"(    "then": "no refresh runs: status says why")",
            R"(})",
        }));
    fixture.settle();
    QCOMPARE(finished.count(), 0);
    QCOMPARE(fixture.window().statusLine(),
             QString("Ready: Nothing refreshed: the selected tabs are no longer listed"));
    QCOMPARE(surprises(fixture), QString());
}

// `wait` in the local control's tool `status` (src/control, #985): the
// answer is held until Acquisition is idle, which is when the stored items
// are loaded and no refresh runs, or until the seconds asked for have passed,
// whichever is first; and it is `status`'s own, read when it is given. A
// refresh whose reply is kept back runs for as long as the test likes.
void AppSmokeTest::theControlsStatusWaitsUntilTheRefreshHasEnded()
{
    AppFixture fixture;
    QVERIFY(fixture.logInAndLoad());
    ScreenshotOnFailure screenshot{fixture.window()};
    ControlService &control = fixture.access().control();

    // Idle: the answer comes before the call returns, however long the wait.
    const ControlCall idle(control, "status", {{"wait", 25}});
    QVERIFY(idle.answered());
    QCOMPARE(idle.said().value("refresh_running"), QJsonValue(false));
    QVERIFY(!idle.said().contains("last_refresh_ended"));
    QCOMPARE(control.waiting(), 0);

    fixture.holdStash(fixture.tabs[2]);
    const ControlCall refresh(control,
                              "refresh",
                              {{"places", QJsonObject{{"id", fixture.tabs[2].id}}}});
    QCOMPARE(refresh.said().value("refresh_running"), QJsonValue(true));
    fixture.settle();
    QVERIFY(fixture.access().itemsWorker().isRefreshing());

    // A refresh runs: the answer is held, and a call without `wait`, or
    // with 0, is answered all the same, as every other tool is.
    const ControlCall waits(control, "status", {{"wait", 20}});
    fixture.settle();
    QVERIFY(!waits.answered());
    QCOMPARE(control.waiting(), 1);
    QCOMPARE(ControlCall(control, "status", {}).said().value("refresh_running"), QJsonValue(true));
    QCOMPARE(ControlCall(control, "status", {{"wait", 0}}).said().value("refresh_running"),
             QJsonValue(true));
    QVERIFY(!ControlCall(control, "places", {{"limit", 0}}).answer().failed);

    // The time is up first: the answer comes then, and says the refresh
    // still runs. The call that waits longer goes on waiting.
    QElapsedTimer taken;
    taken.start();
    const ControlCall shortly(control, "status", {{"wait", 1}});
    fixture.settle();
    QVERIFY(!shortly.answered());
    QCOMPARE(control.waiting(), 2);
    QTRY_VERIFY_WITH_TIMEOUT(shortly.answered(), 10s);
    QVERIFY2(taken.elapsed() >= 900, qPrintable(QString::number(taken.elapsed())));
    QCOMPARE(shortly.said().value("refresh_running"), QJsonValue(true));
    QCOMPARE(shortly.said().value("last_refresh"), QJsonValue("none"));
    QVERIFY(!waits.answered());
    QCOMPARE(control.waiting(), 1);

    // The refresh ends: the answer comes, and says how and when it ended.
    QVERIFY(fixture.network->release() > 0);
    QVERIFY(fixture.waitFor([&] { return waits.answered(); }));
    QVERIFY(!waits.answer().failed);
    QCOMPARE(waits.said().value("refresh_running"), QJsonValue(false));
    QCOMPARE(waits.said().value("items_loaded"), QJsonValue(true));
    QCOMPARE(waits.said().value("last_refresh"), QJsonValue("clean"));
    QVERIFY(waits.said().contains("last_refresh_ended"));
    QCOMPARE(waits.said().value("status"), QJsonValue("Ready: Received 1 stash tabs"));
    QCOMPARE(control.waiting(), 0);
    QVERIFY(!fixture.access().itemsWorker().isRefreshing());
    QCOMPARE(surprises(fixture), QString());
}

// `wait` in the local control's tool `status` (src/control, #985), right
// after a start: Acquisition is not idle until it has loaded the items it
// stored, which waits for the game data. A call that waits is answered when
// they are loaded, so a caller need not ask again until `items_loaded` is
// true.
void AppSmokeTest::theControlsStatusWaitsUntilTheStoredItemsAreLoaded()
{
    const QString game_data_version = "https://repoe-fork.github.io/version.txt";
    AppFixture fixture([&](AppFixture &f) {
        f.network->answer(game_data_version, {.body = "3.29.3.6", .hold = true});
    });
    fixture.logIn();
    fixture.settle();
    ScreenshotOnFailure screenshot{fixture.window()};
    ControlService &control = fixture.access().control();
    QVERIFY(!fixture.access().itemsWorker().isInitialized());

    QCOMPARE(ControlCall(control, "status", {}).said().value("items_loaded"), QJsonValue(false));
    const ControlCall waits(control, "status", {{"wait", 20}});
    fixture.settle();
    QVERIFY(!waits.answered());
    QCOMPARE(control.waiting(), 1);

    fixture.network->answer(game_data_version, {.body = "3.29.3.6"});
    QVERIFY(fixture.network->release(game_data_version) > 0);
    QVERIFY(fixture.waitFor([&] { return waits.answered(); }));
    QCOMPARE(waits.said().value("items_loaded"), QJsonValue(true));
    QCOMPARE(waits.said().value("refresh_running"), QJsonValue(false));
    QCOMPARE(waits.said().value("status"), QJsonValue("Ready: Parsed 7 items from 3 tabs"));
    QCOMPARE(control.waiting(), 0);
    QCOMPARE(surprises(fixture), QString());
}

// What waits for its answer (`wait`, #985) is dropped when the user switches
// the control off: the connection closes with no answer on it, the client
// says so as of any connection that closed, and the control keeps nothing of
// the call. The refresh ends as it would, and answers nobody.
void AppSmokeTest::theControlDropsWhatWaitsWhenItIsSwitchedOff()
{
    AppFixture fixture([](AppFixture &f) { f.settings().setValue("local_control", true); });
    QVERIFY(fixture.logInAndLoad());
    ScreenshotOnFailure screenshot{fixture.window()};
    ControlService &control = fixture.access().control();
    const QDir dir(fixture.dir.path());

    fixture.holdStash(fixture.tabs[2]);
    QVERIFY(!ControlCall(control, "refresh", {{"places", QJsonObject{{"id", fixture.tabs[2].id}}}})
                 .answer()
                 .failed);
    fixture.settle();
    QVERIFY(fixture.access().itemsWorker().isRefreshing());

    // A thread stands for the client's process: it blocks on its socket
    // while this thread's event loop answers, or does not.
    ControlAnswer answer;
    const std::unique_ptr<QThread> caller(QThread::create(
        [&] { answer = callControl(dir, "status", {{"wait", 20}}, std::chrono::seconds(25)); }));
    caller->start();
    const bool held = QTest::qWaitFor([&] { return control.waiting() == 1; }, 20000);
    fixture.menuAction("Allow local control").trigger();
    const int still_waiting = int(control.waiting());
    const bool finished = QTest::qWaitFor([&] { return caller->isFinished(); }, 30000);
    caller->wait();
    QVERIFY(held);
    QVERIFY(finished);
    QCOMPARE(still_waiting, 0);
    QCOMPARE(answer.outcome, ControlOutcome::Unanswered);
    QCOMPARE(controlText(answer.called),
             "Acquisition closed the connection before it answered `status`.");

    // Nothing of the call is left for the end of the refresh to answer.
    QVERIFY(fixture.network->release() > 0);
    QVERIFY(fixture.waitFor([&] { return !fixture.access().itemsWorker().isRefreshing(); }));
    fixture.settle();
    QCOMPARE(control.waiting(), 0);
    QCOMPARE(surprises(fixture), QString());
}

ACQ_TEST_GUI_SCENARIO_MAIN(AppSmokeTest)
// The local control's tool `places` (src/control, #985), where no scenario
// file reaches: a scene a file is served holds no map tab. A row's `fetched`
// says how old the place's items are. The items shown under a map tab or a
// unique tab are not of its own reply: each of its children is fetched by an
// id of its own (RefreshWorker::processTab), and stored with a time of its
// own. A refresh takes the tab's reply and leaves a child's as it was where
// the child's request fails, or where the setting says not to fetch the
// children. So `fetched` is the oldest of the replies the place's items came
// from, its own included: here an earlier session stored the tab's reply in
// the evening and its child's, which holds the one map, in the morning. Where
// one of those replies has no time, the age of the items is not known, and
// the row says none.
void AppSmokeTest::theControlSaysTheOldestReplyAMapTabsItemsCameFrom_data()
{
    QTest::addColumn<QString>("childs_time"); // as SQL
    QTest::addColumn<QString>("said");        // of the row, where `fetched` is

    QTest::newRow("the child's reply is the older")
        << "'2026-12-12T09:00:00.000+01:00'" << R"("fetched":"2026-12-12T08:00:00Z",)";
    QTest::newRow("the child's reply has no time") << "NULL" << "";
}

void AppSmokeTest::theControlSaysTheOldestReplyAMapTabsItemsCameFrom()
{
    QFETCH(QString, childs_time);
    QFETCH(QString, said);

    const auto map_tab = json::readStash(readScene("stash-map-parent.json"));
    const auto map_child = json::readStash(readScene("stash-map-child.json"));
    QVERIFY(map_tab && map_child);
    QVERIFY(map_child->parent == map_tab->id);

    AppFixture fixture([&](AppFixture &f) {
        {
            const auto store = openTestUserStore(QDir(f.dir.filePath("data")), AppFixture::kAccount);
            StashRepo &stashes = store->stashes();
            if (!stashes.saveStashList({*map_tab}, AppFixture::kRealm, AppFixture::kLeague)
                || !stashes.saveStash(*map_tab,
                                      readScene("stash-map-parent.json"),
                                      AppFixture::kRealm,
                                      AppFixture::kLeague)
                || !stashes.saveStash(*map_child,
                                      readScene("stash-map-child.json"),
                                      AppFixture::kRealm,
                                      AppFixture::kLeague)) {
                qFatal("theControlSaysTheOldestReplyAMapTabsItemsCameFrom: cannot store the map "
                       "tab's replies");
            }
        }
        // When each reply was fetched, as the store writes a time.
        const QString fetched = "UPDATE stashes SET json_fetched_at = %1 WHERE id = '%2'";
        alterStore(f,
                   {fetched.arg("'2026-12-12T21:30:00.250+01:00'", map_tab->id),
                    fetched.arg(childs_time, map_child->id)});
    });
    // The fixture's three tabs, and the map tab.
    fixture.logIn();
    QVERIFY(QTest::qWaitFor([&] { return fixture.tree().model()->rowCount() == 4; }, 10000));
    ScreenshotOnFailure screenshot{fixture.window()};
    ControlService &control = fixture.access().control();
    const std::vector<mcp::Tool> tools = controlToolList();
    const auto places = std::ranges::find(tools, QString("places"), &mcp::Tool::name);
    QVERIFY(places != tools.end());

    const mcp::Called called = answerOf(control,
                                        *places,
                                        {{"places", QJsonObject{{"id", map_tab->id}}}});
    QVERIFY2(!called.failed, qPrintable(controlText(called)));
    QCOMPARE(
        controlText(called).split('\n'),
        QStringList({
            R"({)",
            R"(    "left_out": 0,)",
            R"(    "matched": 1,)",
            R"(    "matched_nothing": {},)",
            R"(    "places": [)",
            QString(
                R"(        {"checked":true,"colour":"638000",%1"id":"8600326411","index":11,"items":1,"kind":"stash","locked":false,"name":"Maps","public":false,"type":"MapStash"})")
                .arg(said),
            R"(    ])",
            R"(})",
        }));
    QCOMPARE(surprises(fixture), QString());
}

// The local control's tool `items` asked for an `id` (src/control, #930, #985,
// #995), where no scenario file reaches. The published items hold one id in two places
// only once the tab the item left was deleted in the game and no refresh has
// completed since (M2 D6, "What is left"): a refresh a file can run takes the
// item from the place it left (#653). So the second copy is handed to the
// items manager here, as a reply for the third tab that holds the second
// tab's items. This was the test of the tool `show`, which answered an id.
void AppSmokeTest::theControlAnswersAnItemHeldInTwoPlacesInBoth()
{
    AppFixture fixture;
    QVERIFY(fixture.logInAndLoad());
    ScreenshotOnFailure screenshot{fixture.window()};
    ControlService &control = fixture.access().control();
    const std::vector<mcp::Tool> tools = controlToolList();
    const auto items = std::ranges::find(tools, QString("items"), &mcp::Tool::name);
    QVERIFY(items != tools.end());

    const SceneTab again = readSceneTab("stash-priced-by-name.json",
                                        emptyGameData(),
                                        fixture.tabs[2].id,
                                        fixture.tabs[2].name);
    const auto belt = std::ranges::find_if(again.items, [](const auto &item) {
        return item->prettyName().startsWith("Sol Buckle");
    });
    QVERIFY(belt != again.items.end());
    fixture.access().itemsManager().onTabRefreshed(again.location, again.items);
    fixture.settle();

    const mcp::Called answered = answerOf(control,
                                          *items,
                                          {{"items", QJsonObject{{"id", (*belt)->id()}}},
                                           {"detail", "full"}});
    QVERIFY2(!answered.failed, qPrintable(controlText(answered)));
    // Each copy is a row, with the price in force where it lies: the second
    // tab's name is a price, and the third's is none, so that row says no
    // `price_from`.
    QMap<QString, QString> price_from;
    const QJsonObject answer = QJsonDocument::fromJson(controlText(answered).toUtf8()).object();
    QCOMPARE(answer.value("matched").toInt(), 2);
    QCOMPARE(answer.value("matched_nothing"), QJsonValue(QJsonObject()));
    for (const QJsonValue row : answer.value("items").toArray()) {
        QCOMPARE(row["id"].toString(), (*belt)->id());
        QVERIFY(row["text"].toString().contains("Sol Buckle"));
        price_from.insert(row["place"].toString(), row["price_from"].toString("no such key"));
    }
    QCOMPARE(price_from,
             (QMap<QString, QString>{{fixture.tabs[1].name, "tab name"},
                                     {fixture.tabs[2].name, "no such key"}}));
}

// The local control's tool `items` says how many a stack holds as a number
// (#995). The game writes a stack with the size it can have, `44144/5000`,
// which is the cell of the window's column; a row says the first number, so
// that `stack_size` is asked by its bounds as any number is. The size the
// stack can have stays in the item's `text`. The stacks are those of a scene,
// served as the third tab's reply.
void AppSmokeTest::theControlSaysAStacksSizeAsANumber()
{
    AppFixture fixture;
    QVERIFY(fixture.logInAndLoad());
    ScreenshotOnFailure screenshot{fixture.window()};
    ControlService &control = fixture.access().control();
    const std::vector<mcp::Tool> tools = controlToolList();
    const auto items = std::ranges::find(tools, QString("items"), &mcp::Tool::name);
    QVERIFY(items != tools.end());

    // A stack of 44144 Perandus Coins, written `44144/5000`, and one of 6673
    // Cartographer's Chisels, written `6673/20`.
    const SceneTab stacks = readSceneTab("stash-legacy-perandus-coin.json",
                                         emptyGameData(),
                                         fixture.tabs[2].id,
                                         fixture.tabs[2].name);
    fixture.access().itemsManager().onTabRefreshed(stacks.location, stacks.items);
    fixture.settle();

    const auto asked = [&](const QJsonObject &bounds) {
        const mcp::Called answered = answerOf(control,
                                              *items,
                                              {{"items", QJsonObject{{"stack_size", bounds}}},
                                               {"detail", "full"}});
        QStringList said;
        if (answered.failed) {
            return QStringList{controlText(answered)};
        }
        const QJsonObject answer = QJsonDocument::fromJson(controlText(answered).toUtf8()).object();
        for (const QJsonValue row : answer.value("items").toArray()) {
            const QJsonValue size = row["stack_size"];
            const QString text = row["text"].toString();
            const qsizetype line = text.indexOf("Stack Size: ");
            said << QString("%1: %2, with the text `%3`")
                        .arg(row["name"].toString(),
                             size.isDouble() ? QString::number(size.toDouble())
                                             : "the text " + size.toString(),
                             (line < 0) ? text : text.mid(line).section('\n', 0, 0));
        }
        return said;
    };
    QCOMPARE(asked({{"min", 10000}}),
             QStringList{"Perandus Coin: 44144, with the text `Stack Size: 44144/5000`"});
    QCOMPARE(asked({{"max", 9999}}),
             QStringList{"Cartographer's Chisel: 6673, with the text `Stack Size: 6673/20`"});
    QCOMPARE(asked({{"min", 1}}).size(), 2);
}

// The local control's tool `items` says where on its character an item is that
// is neither worn nor carried, in a field of its own, and its name without the
// mark the window draws after it (#1002). The skill gems of Path of Exile 2 are
// in local-control-items-lists-a-characters-items.scenario.
void AppSmokeTest::theControlSaysWhereOnACharacterAnItemIs_data()
{
    QTest::addColumn<QString>("scene");
    QTest::addColumn<QString>("container");
    QTest::addColumn<int>("held");
    QTest::addColumn<QString>("name");
    QTest::newRow("guardian") << "character-guardian.json" << "guardian" << 5
                              << "Leer Cast Festival Mask";
    QTest::newRow("wickerman") << "character-wickerman.json" << "wickerman" << 2
                               << "Flaming Furnace";
}

void AppSmokeTest::theControlSaysWhereOnACharacterAnItemIs()
{
    QFETCH(QString, scene);
    QFETCH(QString, container);
    QFETCH(int, held);
    QFETCH(QString, name);
    AppFixture fixture;
    QVERIFY(fixture.logInAndLoad());
    ScreenshotOnFailure screenshot{fixture.window()};
    ControlService &control = fixture.access().control();
    const std::vector<mcp::Tool> tools = controlToolList();
    const auto tool = std::ranges::find(tools, QString("items"), &mcp::Tool::name);
    QVERIFY(tool != tools.end());

    const auto character = json::readCharacter(readScene(scene));
    QVERIFY(character);
    const ItemLocation location(*character);
    Items items;
    appendWireItems(emptyGameData(), *character, location, items);
    fixture.access().itemsManager().onTabRefreshed(location, items);
    fixture.settle();

    const mcp::Called answered = answerOf(control,
                                          *tool,
                                          {{"items", QJsonObject{{"container", container}}}});
    QVERIFY2(!answered.failed, qPrintable(controlText(answered)));
    const QJsonObject answer = QJsonDocument::fromJson(controlText(answered).toUtf8()).object();
    QCOMPARE(answer.value("matched").toInt(), held);
    QStringList names;
    for (const QJsonValue row : answer.value("items").toArray()) {
        QCOMPARE(row["container"].toString(), container);
        QCOMPARE(row["place"].toString(), character->name);
        names << row["name"].toString();
    }
    QVERIFY2(names.contains(name), qPrintable(names.join(", ")));
}

// The local control's tools that change the window's search tabs,
// `open_search` and `close_search` (src/control, #985), where no scenario
// file reaches. A file looks at a settled application, so it cannot call a
// tool while a dialog or a menu of the window is open. Both wait in an event
// loop of their own, which goes on answering the control. Rename Tab's
// dialog and the menu of a search tab hold their tab by its place among the
// tabs meanwhile: with a tab closed under them they would rename or delete
// another. So while the application has a modal dialog or a popup open, the
// two tools are refused in a sentence that names it, and the tabs stay as
// they were: what the user then answers lands on the tab it was asked of.
void AppSmokeTest::theControlLeavesTheSearchTabsWhileADialogOrAMenuIsOpen()
{
    AppFixture fixture;
    QVERIFY(fixture.logInAndLoad());
    ScreenshotOnFailure screenshot{fixture.window()};
    ControlService &control = fixture.access().control();
    const std::vector<mcp::Tool> tools = controlToolList();
    const auto open_search = std::ranges::find(tools, QString("open_search"), &mcp::Tool::name);
    const auto close_search = std::ranges::find(tools, QString("close_search"), &mcp::Tool::name);
    const auto items = std::ranges::find(tools, QString("items"), &mcp::Tool::name);
    QVERIFY((open_search != tools.end()) && (close_search != tools.end()) && (items != tools.end()));
    QTabBar *bar = nullptr;
    for (auto *found : fixture.window().findChildren<QTabBar *>()) {
        if (found->tabText(found->count() - 1) == "+") {
            bar = found;
        }
    }
    QVERIFY(bar);
    const auto tabs = [&] {
        QStringList texts;
        for (int tab = 0; tab < bar->count(); ++tab) {
            texts << QString((tab == bar->currentIndex()) ? "> " : "  ") + bar->tabText(tab);
        }
        return texts;
    };
    const QJsonObject everything{{"search", QJsonObject()}};
    const QJsonObject rings{{"name", "Rings"}, {"search", QJsonObject()}};
    const QJsonObject helmets{{"name", "Helmets"}, {"search", QJsonObject()}};
    const QJsonObject first{{"name", "Search 1"}};
    const QJsonObject mine{{"name", "Mine"}};
    QVERIFY(!answerOf(control, *open_search, rings).failed);
    fixture.settle();
    QCOMPARE(tabs(), (QStringList{"  Search 1 [7]", "> Rings [7]", "  +"}));

    // What the tools answer while `opens` has something of the window open,
    // `close_search` for the tab `closing` names, and the tabs after them.
    // `answers` is then the user's, with what is open: it ends `opens`.
    QStringList said;
    const auto call_while_open = [&](const std::function<void()> &opens,
                                     const QJsonObject &closing,
                                     const std::function<void()> &answers) {
        said.clear();
        QTimer::singleShot(0, &fixture.window(), [&] {
            const mcp::Called closed = answerOf(control, *close_search, closing);
            const mcp::Called made = answerOf(control, *open_search, helmets);
            const mcp::Called replaced = answerOf(control, *open_search, rings);
            // A tool that looks changes no tab, and answers as ever.
            const mcp::Called looked = answerOf(control, *items, everything);
            said = QStringList{controlText(closed),
                               controlText(made),
                               controlText(replaced),
                               looked.failed ? controlText(looked) : QString("items answers")}
                   + tabs();
            answers();
        });
        opens();
    };

    // Rename Tab of the first tab, which waits for a name in a dialog.
    call_while_open([&] { fixture.window().onRenameTabClicked(0); },
                    first,
                    [] {
                        if (auto *dialog = qobject_cast<QInputDialog *>(
                                QApplication::activeModalWidget())) {
                            dialog->setTextValue("Mine");
                            dialog->accept();
                        }
                    });
    const QString dialog_open
        = "Acquisition has the dialog `Rename Tab` open, which is the user's to answer or close: "
          "`%1` changes the window's search tabs, so it does nothing meanwhile, and nothing was "
          "changed. Call it again once the user has closed it";
    QCOMPARE(said,
             (QStringList{dialog_open.arg("close_search"),
                          dialog_open.arg("open_search"),
                          dialog_open.arg("open_search"),
                          "items answers",
                          "  Search 1 [7]",
                          "> Rings [7]",
                          "  +"}));
    QCOMPARE(tabs(), (QStringList{"  Mine [7]", "> Rings [7]", "  +"}));

    // The menu of the second tab, as a right-click on the tab opens it, and
    // its Delete Tab.
    call_while_open(
        [&] { QTest::mouseClick(bar, Qt::RightButton, Qt::NoModifier, bar->tabRect(1).center()); },
        mine,
        [] {
            // By the application's list of windows: a menu that the rule
            // does not see must not be left waiting either. The menu is
            // found first: Delete Tab can end a window of the list.
            QMenu *menu = nullptr;
            for (QWidget *window : QApplication::topLevelWidgets()) {
                if (auto *found = qobject_cast<QMenu *>(window); found && found->isVisible()) {
                    menu = found;
                }
            }
            if (!menu) {
                return;
            }
            for (QAction *action : menu->actions()) {
                if (action->text() == "Delete Tab") {
                    action->trigger();
                }
            }
            menu->close();
        });
    const QString menu_open = QString(dialog_open).replace("the dialog `Rename Tab`", "a menu");
    QCOMPARE(said,
             (QStringList{menu_open.arg("close_search"),
                          menu_open.arg("open_search"),
                          menu_open.arg("open_search"),
                          "items answers",
                          "  Mine [7]",
                          "> Rings [7]",
                          "  +"}));
    QCOMPARE(tabs(), (QStringList{"> Mine [7]", "  +"}));

    // With nothing open the tools do what they are asked.
    QVERIFY(!answerOf(control, *open_search, helmets).failed);
    QVERIFY(!answerOf(control, *close_search, mine).failed);
    fixture.settle();
    QCOMPARE(tabs(), (QStringList{"> Helmets [7]", "  +"}));
    QCOMPARE(surprises(fixture), QString());
}

#include "tst_appsmoke.moc"
