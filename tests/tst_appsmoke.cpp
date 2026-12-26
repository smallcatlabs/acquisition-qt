// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

// The release smoke list (RELEASE.md, "The smoke list") as scenario tests
// (#377), on the real Application (appfixture.h). One scenario per process.
// The steps are cited here by the list's numbers; step 1, logging in, is
// tst_applogin's.

#include <QTest>

#include <QAction>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDebug>
#include <QDirIterator>
#include <QNetworkCookie>
#include <QNetworkCookieJar>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSemaphore>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QStatusBar>
#include <QTabBar>
#include <QTabWidget>
#include <QTreeWidget>
#include <QUrlQuery>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <mutex>

#include <spdlog/sinks/callback_sink.h>
#include <spdlog/sinks/dist_sink.h>
#include <spdlog/spdlog.h>

#include "appfixture.h"
#include "datastore/characterrepo.h"
#include "datastore/globalstore.h"
#include "datastore/leaguesettings.h"
#include "datastore/searchrepo.h"
#include "liverecord.h"
#include "logcapture.h"
#include "poe2capture.h"
#include "refreshworker.h"
#include "shop.h"
#include "shopupdate.h"
#include "testsuite.h"
#include "util/databackup.h"
#include "util/programstate.h"
#include "version_defines.h"
#include "viewtranscript.h"
#include "workertestaccess.h"

using namespace std::chrono_literals;

class AppSmokeTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void cleanupTestCase();

    // Step 2: start with cached items; the window is usable while they load.
    void startsWithCachedItems();
    void aLiveRunsRecordIsWhatTheWindowShows();
    // The window is shown before the game data has arrived (#386).
    void categoryFilterWorksOnceTheGameDataIsIn();
    // The session's items are built from its own game's data (#644).
    void aPathOfExile2SessionHasItsOwnGameData();
    void savedGameDataNeedsNoAnswerFromItsServer();
    void newGameDataIsSaidInTheStatusBar();
    void anUnknownRealmIsRefused();
    // Step 3: a refresh keeps selection, the current row and collapsed tabs.
    void refreshCheckedKeepsTheView();
    void refreshSelectedKeepsTheView();
    // Step 4: the price editor saves on Enter, not per keystroke.
    void typedPriceIsSavedOnEnter();
    // Steps 5 and 6: a price set in the game is the one in force, and the
    // user's own price returns when it goes.
    void notePriceOverridesAndGivesWay();
    void tabNamePriceOverridesAndGivesWay();
    // Step 7: the Priced filter follows the prices.
    void pricedFilterFollowsPrices();
    // Step 8: number fields take a decimal comma and refuse a percent sign.
    void numberFieldsTakeACommaAndRefuseAPercent();
    // The search tabs of the last session, and the store after this one.
    void searchTabsComeBackAtTheNextStart();
    // Step 9: the forum shop, against the captured forum pages. Whether the
    // real forum accepts the post stays a check by hand.
    void manualShopUpdatePostsTheUsersPrices();
    void automaticShopUpdateWaitsForACleanRefresh();
    // Not smoke steps (#521): a shop posted from part of the account's
    // items is posted as before, and the update says what it dropped,
    // against the last post of an earlier session. When the cache could not
    // be read, and when it holds nothing usable for one tab.
    void shopUpdateSaysWhatAnUnreadableCacheDropped();
    void shopUpdateSaysWhatAnUnloadedTabDropped();
    // Shop > Update history...: this session's updates, newest first, and
    // the last post from before it.
    void shopUpdateHistoryListsTheSessionsUpdates();
    // Not smoke steps (#292): a start that backed up the data of an
    // earlier version says in the window's status bar how much space the
    // backups use, and one that made no backup says nothing.
    void backupOfAnEarlierVersionIsSaidInTheStatusBar();
    void startWithoutABackupSaysNothingOfBackups();
    // Not smoke steps: settings.ini as a user has it, byte for byte.
    void settingsFileIsReadAndWrittenAsItIs();
    void firstStartUsesTheDefaultSettings();
    // Not smoke steps (#643): what the window offers follows what the
    // session's realm serves.
    void aSessionWithStashesOffersTheShopAndPrices();
    void aSessionWithoutStashesOffersCharactersOnly();
    // Not smoke steps (#640): what a live run asks of the realm `poe2`, the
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

private:
    std::shared_ptr<spdlog::logger> m_main_logger;
    std::shared_ptr<spdlog::sinks::dist_sink_mt> m_sink_hub;
};

namespace {

    // Name and Price: the two columns the smoke list is about.
    QStringList shown(const AppFixture &fixture)
    {
        return viewTranscript(fixture.tree(), 2);
    }

    // What the tree shows now against `before`, one changed line per line,
    // as one text: a failure then prints every line that differs.
    QString changed(const QStringList &before, const AppFixture &fixture)
    {
        return viewTranscriptChanges(before, shown(fixture), {}).join('\n');
    }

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

    // What the tree shows, as one text.
    QString text(const AppFixture &fixture)
    {
        return shown(fixture).join('\n');
    }

    // The line of the row named `name`, without its marks and indentation.
    QString line(const AppFixture &fixture, const QString &name)
    {
        for (const QString &row : shown(fixture)) {
            if (row.contains(name)) {
                return row.mid(2).trimmed();
            }
        }
        return "(no row named " + name + ")";
    }

    // The reply for a tab with `note` set on the item named `name`, as the
    // game sets it when the item is priced there.
    QByteArray withNote(const AppFixture::Tab &tab, const QString &name, const QString &note)
    {
        QJsonObject stash = QJsonDocument::fromJson(tab.reply).object();
        QJsonArray items = stash.value("items").toArray();
        bool found = false;
        for (qsizetype i = 0; i < items.size(); ++i) {
            QJsonObject item = items.at(i).toObject();
            if (item.value("name").toString() == name) {
                item.insert("note", note);
                items.replace(i, item);
                found = true;
            }
        }
        if (!found) {
            qFatal("withNote: tab %s has no item named %s", qPrintable(tab.name), qPrintable(name));
        }
        stash.insert("items", items);
        return QJsonDocument(stash).toJson(QJsonDocument::Compact);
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

void AppSmokeTest::startsWithCachedItems()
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
        &RefreshWorker::StatusUpdate,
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

    fixture.tree().expandAll();
    fixture.select("KB/CF Champ");
    saveTestScreenshot(fixture.window(), "loaded");
    // The tabs and items of the last run, a socketed gem as its own row; the
    // tab priced by its name prices its items, and a note prices its item.
    QCOMPARE(shown(fixture),
             QStringList({
                 "*>[-] #16, \"KB/CF Champ\"",
                 "        Viper Suit Loricated Ringmail",
                 "        Iron Will Support",
                 "        Hollow Vision Hypnotic Eye Jewel",
                 "  [-] #22, \"~price 2 chaos\" [price 2 chaos]",
                 "        Sol Buckle Chain Belt | price 2 chaos",
                 "        Hypnotic Finger Moonstone Ring | price 2 chaos",
                 "        Grim Arbiter Searching Eye Jewel | price 2 chaos",
                 "  [-] #24, \"Market\"",
                 "        Dragon Crown Close Helmet | price 3 chaos",
             }));

    // Starting from the cache asks the API for nothing, not even a probe: no
    // refresh was started, so there is none whose requests could still be on
    // their way. (The first request of a session waits for no other: its
    // probe leaves from the event loop at once.)
    settleEvents();
    QVERIFY(!WorkerTestAccess(fixture.access().itemsWorker()).isUpdating());
    QCOMPARE(fixture.apiRequests().join(' '), QString());
    QCOMPARE(surprises(fixture), QString());
}

void AppSmokeTest::categoryFilterWorksOnceTheGameDataIsIn()
{
    AppFixture fixture;
    fixture.logIn();
    ScreenshotOnFailure screenshot{fixture.window()};
    // The game data is asked for at the login, so the window is built
    // without it.
    QVERIFY(!fixture.access().gameDataLoaded());
    QVERIFY(QTest::qWaitFor([&] { return fixture.access().gameDataLoaded(); }, 10000));
    QTRY_COMPARE(fixture.tree().model()->rowCount(), 3);

    // The list offers every item class: "<any>", the trade site's 19 sets of
    // classes (#779), the game data's 90 class names and the application's
    // own, Captured Beasts.
    QComboBox &category = fixture.categoryBox();
    QCOMPARE(category.count(), 111);
    QCOMPARE(category.currentText(), QString("<any>"));

    // And a choice from it filters.
    const int abyss_jewels = category.findText("Abyss Jewels");
    QVERIFY(abyss_jewels > 0);
    category.setCurrentIndex(abyss_jewels);
    QTRY_COMPARE(text(fixture),
                 QString("  [-] #16, \"KB/CF Champ\"\n"
                         "        Hollow Vision Hypnotic Eye Jewel"));

    QCOMPARE(surprises(fixture), QString());
}

void AppSmokeTest::aPathOfExile2SessionHasItsOwnGameData()
{
    AppFixture fixture([](AppFixture &f) {
        const QByteArray reply = readScene("poe2-character-granted-skill.json");
        const auto character = json::readCharacter(reply);
        QVERIFY(character.has_value());
        const auto store = openTestUserStore(QDir(f.dir.filePath("data")), AppFixture::kAccount);
        QVERIFY(store->characters().saveCharacterList({*character}));
        QVERIFY(store->characters().saveCharacter(*character, reply));
    });

    // Nothing is loaded before a login has settled the realm.
    settleEvents();
    QCOMPARE(fixture.network->requested(QNetworkAccessManager::GetOperation, "repoe-fork"),
             QStringList());

    emit fixture.access().login().LoginRequested(
        makeTestIdentity(AppFixture::kAccount, AppFixture::kPoe2Realm, AppFixture::kPoe2League));
    ScreenshotOnFailure screenshot{fixture.window()};
    QTRY_COMPARE(fixture.tree().model()->rowCount(), 1);
    const QStringList asked = fixture.network->requested(QNetworkAccessManager::GetOperation,
                                                         "repoe-fork");
    QCOMPARE(asked.size(), 5);
    QCOMPARE(asked.filter("https://repoe-fork.github.io/poe2/").size(), 5);

    // The categories offered are that data's, and a choice finds the item.
    QComboBox &category = fixture.categoryBox();
    // "<any>", Any Accessory and Any Flask (#779), and Captured Beasts too.
    QCOMPARE(category.count(), 6);
    const int mana_flasks = category.findText("Mana Flasks");
    QVERIFY(mana_flasks > 0);
    category.setCurrentIndex(mana_flasks);
    QTRY_COMPARE(shown(fixture).filter("Flask").size(), 1);
    QVERIFY2(text(fixture).contains("Lesser Mana Flask"), qPrintable(text(fixture)));
}

namespace {

    // The game data the fixture serves, as an earlier start saved it.
    void saveGameData(const AppFixture &fixture, const QByteArray &version)
    {
        const QDir data_dir(fixture.dir.path());
        QVERIFY(data_dir.mkpath("repoe/stat_translations"));
        const auto save = [&](const QString &name, const QByteArray &bytes) {
            QFile file(data_dir.filePath("repoe/" + name));
            QVERIFY(file.open(QIODevice::WriteOnly) && (file.write(bytes) == bytes.size()));
        };
        save("version.txt", version);
        save("item_classes.min.json", AppFixture::readFixture("repoe/item_classes.min.json"));
        save("base_items.min.json", AppFixture::readFixture("repoe/base_items.json"));
        save("mods.min.json", AppFixture::readFixture("repoe/mods.json"));
        save("stat_translations.min.json", AppFixture::readFixture("repoe/stat_translations.json"));
        save("stat_translations/necropolis.min.json", "[]");
    }

} // namespace

// The files an earlier start saved are enough: the items are shown while the
// server they came from has not answered.
void AppSmokeTest::savedGameDataNeedsNoAnswerFromItsServer()
{
    AppFixture fixture([](AppFixture &f) {
        saveGameData(f, "3.29.3.6");
        f.network->answer("https://repoe-fork.github.io/version.txt",
                          {.body = "3.29.3.6", .hold = true});
    });
    QVERIFY(fixture.logInAndLoad());
    ScreenshotOnFailure screenshot{fixture.window()};
    QCOMPARE(fixture.categoryBox().count(), 111);
    QCOMPARE(fixture.network->release(), 1); // still waiting for its answer

    // Nothing newer: nothing to restart for.
    settleEvents();
    QVERIFY(!fixture.window().findChild<QLabel *>("gameDataLabel")->isVisible());
    QCOMPARE(surprises(fixture), QString());
}

// Newer game data that arrives while a refresh runs is for the next start.
// The status bar says so until then, beside what it says of the refresh.
void AppSmokeTest::newGameDataIsSaidInTheStatusBar()
{
    AppFixture fixture([](AppFixture &f) {
        saveGameData(f, "3.29.3.5");
        f.network->answer("https://repoe-fork.github.io/version.txt",
                          {.body = "3.29.3.6", .hold = true});
    });
    QVERIFY(fixture.logInAndLoad());
    ScreenshotOnFailure screenshot{fixture.window()};
    auto *notice = fixture.window().findChild<QLabel *>("gameDataLabel");
    QVERIFY(notice);
    QVERIFY(!notice->isVisible());

    QAction *refresh_all = fixture.window().findChild<QAction *>("actionRefreshAllTabs");
    QVERIFY(refresh_all);
    bool said_during_the_refresh = false;
    const auto watch = connect(&fixture.access().itemsManager(),
                               &ItemsManager::StatusUpdate,
                               notice,
                               [&](ProgramState state) {
                                   said_during_the_refresh |= (state == ProgramState::Busy)
                                                              && notice->isVisible();
                               });
    QVERIFY(AppFixture::isClean(fixture.refresh([&] {
        refresh_all->trigger();
        fixture.network->release();
    })));
    disconnect(watch);
    QVERIFY(said_during_the_refresh);
    QVERIFY(notice->isVisible());
    QCOMPARE(notice->text(), QString("New game data: restart to use it"));
    QVERIFY2(fixture.statusText().contains("Ready"), qPrintable(fixture.statusText()));
    saveTestScreenshot(fixture.window(), "notice");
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

void AppSmokeTest::refreshCheckedKeepsTheView()
{
    AppFixture fixture;
    QVERIFY(fixture.logInAndLoad());
    ScreenshotOnFailure screenshot{fixture.window()};

    // One tab open with an item selected; the other two stay collapsed.
    fixture.tree().expand(fixture.row("~price 2 chaos"));
    fixture.select("Hypnotic Finger");
    const QStringList before = shown(fixture);
    QCOMPARE(before,
             QStringList({
                 "  [+] #16, \"KB/CF Champ\"",
                 "  [-] #22, \"~price 2 chaos\" [price 2 chaos]",
                 "        Sol Buckle Chain Belt | price 2 chaos",
                 "*>      Hypnotic Finger Moonstone Ring | price 2 chaos",
                 "        Grim Arbiter Searching Eye Jewel | price 2 chaos",
                 "  [+] #24, \"Market\"",
             }));

    // Since the last run an item has left the open tab.
    fixture.serveStash(fixture.tabs[1].id, without(fixture.tabs[1], "Sol Buckle"));
    auto *refresh_checked = fixture.window().findChild<QAction *>("actionRefreshCheckedTabs");
    QVERIFY(refresh_checked);
    const auto outcome = fixture.refresh([&] { refresh_checked->trigger(); });
    QVERIFY(AppFixture::isClean(outcome));
    saveTestScreenshot(fixture.window(), "refreshed");

    // Every tab is checked, so every tab was fetched. (No character is
    // known, and a checked refresh does not go looking for one.)
    QCOMPARE(fixture.apiGets().join(' '),
             QString("/stash/Hardcore /stash/Hardcore/%1 /stash/Hardcore/%2 /stash/Hardcore/%3")
                 .arg(fixture.tabs[0].id, fixture.tabs[1].id, fixture.tabs[2].id));
    // The item is gone and nothing else changed: the selection, the current
    // row and the collapsed tabs are as they were.
    QCOMPARE(changed(before, fixture), QString("-         Sol Buckle Chain Belt | price 2 chaos"));
    QCOMPARE(surprises(fixture), QString());
}

void AppSmokeTest::refreshSelectedKeepsTheView()
{
    AppFixture fixture;
    QVERIFY(fixture.logInAndLoad());
    ScreenshotOnFailure screenshot{fixture.window()};

    // Two tabs open, the first one's header selected.
    fixture.tree().expand(fixture.row("KB/CF Champ"));
    fixture.tree().expand(fixture.row("Market"));
    fixture.select("KB/CF Champ");
    const QStringList before = shown(fixture);

    // Since the last run an item has left the selected tab.
    fixture.serveStash(fixture.tabs[0].id, without(fixture.tabs[0], "Hollow Vision"));
    // "Refresh Selected" in the tree's context menu.
    const auto outcome = fixture.refresh([&] { fixture.menuAction("Refresh Selected").trigger(); });
    QVERIFY(AppFixture::isClean(outcome));
    saveTestScreenshot(fixture.window(), "refreshed");

    // Only the selected tab was fetched.
    QCOMPARE(fixture.apiGets().join(' '),
             QString("/stash/Hardcore /stash/Hardcore/%1").arg(fixture.tabs[0].id));
    QCOMPARE(changed(before, fixture), QString("-         Hollow Vision Hypnotic Eye Jewel"));
    QCOMPARE(surprises(fixture), QString());
}

void AppSmokeTest::typedPriceIsSavedOnEnter()
{
    AppFixture fixture;
    QVERIFY(fixture.logInAndLoad());
    ScreenshotOnFailure screenshot{fixture.window()};
    fixture.tree().expandAll();
    const QString viper = fixture.itemId(0, "Viper Suit");

    // Typing alone saves nothing.
    fixture.select("Viper Suit");
    QLineEdit &box = fixture.priceBox();
    QVERIFY(box.isEnabled());
    QTest::keyClicks(&box, "7");
    QCOMPARE(line(fixture, "Viper Suit"), QString("Viper Suit Loricated Ringmail"));
    QCOMPARE(AppFixture::priceText(fixture.storedItemPrices(), viper), QString("(none)"));

    // Enter saves it: the row shows it and it is in the store on disk.
    QTest::keyClick(&box, Qt::Key_Return);
    QCOMPARE(line(fixture, "Viper Suit"), QString("Viper Suit Loricated Ringmail | b/o 7 chaos"));
    QCOMPARE(AppFixture::priceText(fixture.storedItemPrices(), viper), QString("b/o 7 chaos"));

    // Text that is not a price changes nothing, and the status line says so.
    fixture.typePrice("abc");
    QVERIFY2(fixture.statusText().contains("not a price"), qPrintable(fixture.statusText()));
    QCOMPARE(AppFixture::priceText(fixture.storedItemPrices(), viper), QString("b/o 7 chaos"));

    // An item priced in the game is locked.
    fixture.select("Dragon Crown");
    QVERIFY(!fixture.priceBox().isEnabled());

    // A tab's price is one row in the store, not one for each of its items.
    fixture.select("KB/CF Champ");
    fixture.typePrice("3");
    saveTestScreenshot(fixture.window(), "tab-priced");
    QCOMPARE(text(fixture),
             QString("*>[-] #16, \"KB/CF Champ\" [b/o 3 chaos]\n"
                     "        Viper Suit Loricated Ringmail | b/o 7 chaos\n"
                     "        Iron Will Support | b/o 3 chaos\n"
                     "        Hollow Vision Hypnotic Eye Jewel | b/o 3 chaos\n"
                     "  [-] #22, \"~price 2 chaos\" [price 2 chaos]\n"
                     "        Sol Buckle Chain Belt | price 2 chaos\n"
                     "        Hypnotic Finger Moonstone Ring | price 2 chaos\n"
                     "        Grim Arbiter Searching Eye Jewel | price 2 chaos\n"
                     "  [-] #24, \"Market\"\n"
                     "        Dragon Crown Close Helmet | price 3 chaos"));
    QCOMPARE(fixture.storedTabPrices().size(), size_t(1));
    QCOMPARE(fixture.storedItemPrices().size(), size_t(1));
    QCOMPARE(surprises(fixture), QString());
}

void AppSmokeTest::notePriceOverridesAndGivesWay()
{
    AppFixture fixture;
    QVERIFY(fixture.logInAndLoad());
    ScreenshotOnFailure screenshot{fixture.window()};
    fixture.tree().expandAll();
    const QString viper = fixture.itemId(0, "Viper Suit");
    fixture.select("Viper Suit");
    fixture.typePrice("7");
    QCOMPARE(line(fixture, "Viper Suit"), QString("Viper Suit Loricated Ringmail | b/o 7 chaos"));
    const auto refresh_selected = [&] { fixture.menuAction("Refresh Selected").trigger(); };

    // The item is priced in the game, in a currency that is not one of the
    // original nineteen: the note's price is the one in force.
    fixture.serveStash(fixture.tabs[0].id,
                       withNote(fixture.tabs[0], "Viper Suit", "~b/o 5 jewellers"));
    QVERIFY(AppFixture::isClean(fixture.refresh(refresh_selected)));
    saveTestScreenshot(fixture.window(), "noted");
    QCOMPARE(line(fixture, "Viper Suit"),
             QString("Viper Suit Loricated Ringmail | b/o 5 jewellers"));

    // The note goes: the user's own price is back, and was never dropped.
    fixture.serveStash(fixture.tabs[0].id, fixture.tabs[0].reply);
    QVERIFY(AppFixture::isClean(fixture.refresh(refresh_selected)));
    QCOMPARE(line(fixture, "Viper Suit"), QString("Viper Suit Loricated Ringmail | b/o 7 chaos"));
    QCOMPARE(AppFixture::priceText(fixture.storedItemPrices(), viper), QString("b/o 7 chaos"));
    QCOMPARE(surprises(fixture), QString());
}

void AppSmokeTest::tabNamePriceOverridesAndGivesWay()
{
    AppFixture fixture;
    QVERIFY(fixture.logInAndLoad());
    ScreenshotOnFailure screenshot{fixture.window()};
    fixture.tree().expandAll();
    auto *refresh_checked = fixture.window().findChild<QAction *>("actionRefreshCheckedTabs");
    QVERIFY(refresh_checked);
    const auto refresh = [&] { refresh_checked->trigger(); };

    // The user prices a tab; its items take that price.
    fixture.select("KB/CF Champ");
    fixture.typePrice("3");
    QCOMPARE(line(fixture, "#16"), QString("[-] #16, \"KB/CF Champ\" [b/o 3 chaos]"));
    QCOMPARE(line(fixture, "Hollow Vision"),
             QString("Hollow Vision Hypnotic Eye Jewel | b/o 3 chaos"));

    // The tab is renamed in the game to a name that is a price: that price
    // is the one in force.
    fixture.renameTab(0, "~price 9 chaos");
    QVERIFY(AppFixture::isClean(fixture.refresh(refresh)));
    saveTestScreenshot(fixture.window(), "priced-by-name");
    QCOMPARE(line(fixture, "#16"), QString("[-] #16, \"~price 9 chaos\" [price 9 chaos]"));
    QCOMPARE(line(fixture, "Hollow Vision"),
             QString("Hollow Vision Hypnotic Eye Jewel | price 9 chaos"));

    // Renamed back, the user's price for the tab returns; it was never
    // dropped from the store.
    fixture.renameTab(0, "KB/CF Champ");
    QVERIFY(AppFixture::isClean(fixture.refresh(refresh)));
    QCOMPARE(line(fixture, "#16"), QString("[-] #16, \"KB/CF Champ\" [b/o 3 chaos]"));
    QCOMPARE(line(fixture, "Hollow Vision"),
             QString("Hollow Vision Hypnotic Eye Jewel | b/o 3 chaos"));
    QCOMPARE(AppFixture::priceText(fixture.storedTabPrices(), fixture.tabs[0].id),
             QString("b/o 3 chaos"));
    QCOMPARE(surprises(fixture), QString());
}

void AppSmokeTest::pricedFilterFollowsPrices()
{
    AppFixture fixture;
    QVERIFY(fixture.logInAndLoad());
    ScreenshotOnFailure screenshot{fixture.window()};
    fixture.tree().expandAll();
    fixture.select("Viper Suit");
    fixture.typePrice("7");
    fixture.select("Hollow Vision");
    fixture.typePrice("8");

    // Only what has a price is shown.
    fixture.openGroup("Miscellaneous");
    fixture.pickPriced("Yes");
    fixture.tree().expandAll();
    fixture.tree().collapse(fixture.row("Market"));
    fixture.select("Hollow Vision");
    QCOMPARE(text(fixture),
             QString("  [-] #16, \"KB/CF Champ\"\n"
                     "        Viper Suit Loricated Ringmail | b/o 7 chaos\n"
                     "*>      Hollow Vision Hypnotic Eye Jewel | b/o 8 chaos\n"
                     "  [-] #22, \"~price 2 chaos\" [price 2 chaos]\n"
                     "        Sol Buckle Chain Belt | price 2 chaos\n"
                     "        Hypnotic Finger Moonstone Ring | price 2 chaos\n"
                     "        Grim Arbiter Searching Eye Jewel | price 2 chaos\n"
                     "  [+] #24, \"Market\""));

    // Its price cleared, the row leaves.
    fixture.priceBox(Buyout::BUYOUT_TYPE_INHERIT);
    QTRY_COMPARE(line(fixture, "Hollow Vision"), QString("(no row named Hollow Vision)"));

    // The tab priced, its other items join; the header stays selected and
    // the collapsed tab stays collapsed.
    fixture.select("KB/CF Champ");
    fixture.typePrice("3");
    saveTestScreenshot(fixture.window(), "tab-priced");
    QTRY_COMPARE(text(fixture),
                 QString("*>[-] #16, \"KB/CF Champ\" [b/o 3 chaos]\n"
                         "        Viper Suit Loricated Ringmail | b/o 7 chaos\n"
                         "        Iron Will Support | b/o 3 chaos\n"
                         "        Hollow Vision Hypnotic Eye Jewel | b/o 3 chaos\n"
                         "  [-] #22, \"~price 2 chaos\" [price 2 chaos]\n"
                         "        Sol Buckle Chain Belt | price 2 chaos\n"
                         "        Hypnotic Finger Moonstone Ring | price 2 chaos\n"
                         "        Grim Arbiter Searching Eye Jewel | price 2 chaos\n"
                         "  [+] #24, \"Market\""));
    QCOMPARE(surprises(fixture), QString());
}

void AppSmokeTest::numberFieldsTakeACommaAndRefuseAPercent()
{
    AppFixture fixture;
    QVERIFY(fixture.logInAndLoad());
    ScreenshotOnFailure screenshot{fixture.window()};
    // Every row, with every tab opened; without the selection marks, which
    // this scenario is not about.
    const auto rows = [&fixture] {
        fixture.tree().expandAll();
        QStringList lines;
        for (const QString &row : shown(fixture)) {
            lines << row.mid(2);
        }
        return lines.join('\n');
    };
    const QString everything = rows();
    fixture.openGroup("Miscellaneous");
    QLineEdit *minimum = fixture.numberBoxes("Item Level").first();
    const auto marked = [](const QLineEdit *box) {
        return !box->toolTip().isEmpty() && !box->styleSheet().isEmpty();
    };

    // A decimal comma is a number: only the items at or above it are shown.
    // (Item levels are whole, so this shows the comma is taken, not what the
    // fraction is worth; tst_filters pins the value.)
    QTest::keyClicks(minimum, "75,5");
    QTRY_COMPARE(rows(),
                 QString("[-] #22, \"~price 2 chaos\" [price 2 chaos]\n"
                         "      Sol Buckle Chain Belt | price 2 chaos\n"
                         "      Hypnotic Finger Moonstone Ring | price 2 chaos"));
    QVERIFY(!marked(minimum));

    // A percent sign is not: the box is marked and nothing is filtered out.
    minimum->selectAll();
    QTest::keyClicks(minimum, "5%");
    saveTestScreenshot(fixture.window(), "percent");
    QTRY_VERIFY(marked(minimum));
    QTRY_COMPARE(rows(), everything);
    QCOMPARE(surprises(fixture), QString());
}

namespace {

    // Not a real session id: the shape of one, 32 hexadecimal digits.
    constexpr const char *kTestSessionId = "00112233445566778899aabbccddeeff";

    // The scrubbed security token in tests/fixtures/forum/edit-thread.html.
    constexpr const char *kEditPageHash
        = "0123456789abcdef0123456789abcdef-fedcba9876543210fedcba9876543210";

    // The shop with the scene's Viper Suit at b/o 7 chaos and nothing else:
    // the website lists the item's tab as number 15, and it lies at 5, 2.
    // The shape is T22's: the price spoiler and the page spoiler are both
    // closed, and the title has one space between its words (#359).
    constexpr const char *kShopWithViperSuit
        = R"([spoiler][spoiler=" ~b/o 7 chaos"])"
          R"([linkItem location="Stash16" league="Hardcore" x="5" y="2" realm="pc"])"
          R"([/spoiler][/spoiler])";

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

    // The session id the network would send to the website.
    QString sessionCookie(const AppFixture &fixture)
    {
        const QUrl forum(AppFixture::forumEditUrl());
        for (const QNetworkCookie &cookie : fixture.network->cookieJar()->cookiesForUrl(forum)) {
            if (cookie.name() == "POESESSID") {
                return QString::fromUtf8(cookie.value());
            }
        }
        return "(no POESESSID cookie)";
    }

} // namespace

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

void AppSmokeTest::manualShopUpdatePostsTheUsersPrices()
{
    AppFixture fixture;
    QVERIFY(fixture.logInAndLoad());
    ScreenshotOnFailure screenshot{fixture.window()};
    fixture.tree().expandAll();
    fixture.serveForum();

    // One price of the user's own, beside a tab priced by its name and an
    // item priced by a note: four items the game priced. The gem sits in
    // the Viper Suit and has no price.
    fixture.select("Viper Suit");
    fixture.typePrice("7");
    QCOMPARE(text(fixture),
             QString("  [-] #16, \"KB/CF Champ\"\n"
                     "*>      Viper Suit Loricated Ringmail | b/o 7 chaos\n"
                     "        Iron Will Support\n"
                     "        Hollow Vision Hypnotic Eye Jewel\n"
                     "  [-] #22, \"~price 2 chaos\" [price 2 chaos]\n"
                     "        Sol Buckle Chain Belt | price 2 chaos\n"
                     "        Hypnotic Finger Moonstone Ring | price 2 chaos\n"
                     "        Grim Arbiter Searching Eye Jewel | price 2 chaos\n"
                     "  [-] #24, \"Market\"\n"
                     "        Dragon Crown Close Helmet | price 3 chaos"));

    // With no thread and no session id set, an update says what is missing
    // and asks the website for nothing.
    QAction &update = fixture.menuAction("Update forum shop(s)");
    update.trigger();
    QTRY_COMPARE(fixture.dialogs.size(), 1);
    QVERIFY2(fixture.dialogs.last().contains("No forum threads have been set"),
             qPrintable(fixture.dialogs.last()));

    QVERIFY(fixture.answerMenuDialog("Forum shop thread...", AppFixture::kForumThread));
    QCOMPARE(fixture.window().findChild<QAction *>("actionSetShopThreads")->text(),
             QString("Forum shop thread... [3445874]"));
    update.trigger();
    QTRY_COMPARE(fixture.dialogs.size(), 2);
    QVERIFY2(fixture.dialogs.last().contains("POESESSID has not been set"),
             qPrintable(fixture.dialogs.last()));
    QCOMPARE(fixture.websiteRequests(), QStringList());

    QCOMPARE(sessionCookie(fixture), QString("(no POESESSID cookie)"));
    QVERIFY(fixture.answerMenuDialog("Update shop POESESSID", kTestSessionId));
    QCOMPARE(sessionCookie(fixture), QString(kTestSessionId));

    // The update: the website's list of tabs, the thread's edit page, and
    // half a second later the post.
    update.trigger();
    QVERIFY2(fixture.waitFor([&] { return fixture.statusText().contains("Shop threads updated"); },
                             15s),
             qPrintable(fixture.statusText() + '\n' + fixture.websiteRequests().join('\n')));
    QCOMPARE(fixture.websiteRequests(),
             QStringList({
                 "HEAD /character-window/get-stash-items",
                 "GET /character-window/get-stash-items",
                 "GET /forum/edit-thread/3445874",
                 "POST /forum/edit-thread/3445874",
             }));

    // The list of tabs is asked for by account, realm and league.
    const QString index_url
        = fixture.network->requested(QNetworkAccessManager::GetOperation, "get-stash-items").first();
    QCOMPARE(QUrlQuery(QUrl(index_url)).queryItemValue("accountName", QUrl::FullyDecoded),
             QString(AppFixture::kAccount));
    QCOMPARE(QUrlQuery(QUrl(index_url)).queryItemValue("realm"), QString(AppFixture::kRealm));
    QCOMPARE(QUrlQuery(QUrl(index_url)).queryItemValue("league"), QString(AppFixture::kLeague));

    // The form: the title and the security token of the edit page, and the
    // shop. Nothing in it is left unencoded.
    QCOMPARE(fixture.forumPosts().size(), 1);
    const QByteArray form = fixture.forumPosts().first();
    QCOMPARE(AppFixture::formField(form, "title"), QString("GERWARIC's Standard Shop"));
    QCOMPARE(AppFixture::formField(form, "hash"), QString(kEditPageHash));
    QCOMPARE(AppFixture::formField(form, "notify_owner"), QString("0"));
    QCOMPARE(AppFixture::formField(form, "post_submit"), QString("Submit"));
    for (const char unencoded : {'[', ']', '"', ' ', '+', '\''}) {
        QVERIFY2(!form.contains(unencoded), form.constData());
    }
    QVERIFY2(form.contains("content=%5Bspoiler%5D"), form.constData());

    // The shop lists the item the user priced and none the game priced.
    const QString content = AppFixture::formField(form, "content");
    QCOMPARE(content, QString(kShopWithViperSuit));

    // "Copy shop data to clipboard" reads the list of tabs again and gives
    // the same text, posting nothing (#278).
    QApplication::clipboard()->clear();
    fixture.menuAction("Copy shop data to clipboard").trigger();
    QVERIFY2(fixture.waitFor([] { return !QApplication::clipboard()->text().isEmpty(); }, 15s),
             qPrintable(fixture.statusText() + '\n' + fixture.websiteRequests().join('\n')));
    QCOMPARE(QApplication::clipboard()->text(), content);
    QCOMPARE(fixture.websiteRequests().last(), QString("GET /character-window/get-stash-items"));
    QCOMPARE(fixture.forumPosts().size(), 1);
    QVERIFY2(fixture.statusText().contains("Shop copied to the clipboard: 1 page"),
             qPrintable(fixture.statusText()));

    QCOMPARE(surprisesBeyond(fixture, 2), QString());
}

void AppSmokeTest::automaticShopUpdateWaitsForACleanRefresh()
{
    AppFixture fixture;
    QVERIFY(fixture.logInAndLoad());
    ScreenshotOnFailure screenshot{fixture.window()};
    fixture.tree().expandAll();
    fixture.serveForum();
    QVERIFY(fixture.answerMenuDialog("Forum shop thread...", AppFixture::kForumThread));
    QVERIFY(fixture.answerMenuDialog("Update shop POESESSID", kTestSessionId));
    fixture.select("Viper Suit");
    fixture.typePrice("7");

    // Turning automatic updates on posts nothing by itself.
    QAction &automatic = fixture.menuAction("Automatically update shop");
    QVERIFY(!automatic.isChecked());
    automatic.trigger();
    QVERIFY(automatic.isChecked());
    QVERIFY(fixture.access().shop().auto_update());

    auto *refresh_checked = fixture.window().findChild<QAction *>("actionRefreshCheckedTabs");
    QVERIFY(refresh_checked);

    // A refresh in which one tab's reply could not be read completes with
    // that tab skipped, and the shop is not posted: an automatic update
    // would ask the website for its list of tabs at once.
    fixture.serveStash(fixture.tabs[1].id, "\"not a stash\"");
    const auto with_a_skip = fixture.refresh([&] { refresh_checked->trigger(); });
    QVERIFY(with_a_skip.has_value());
    const auto *completed = std::get_if<CompletedRefresh>(&*with_a_skip);
    QVERIFY(completed);
    QCOMPARE(completed->skipped.size(), size_t(1));
    fixture.settle();
    QCOMPARE(fixture.websiteRequests(), QStringList());

    // A clean refresh: the shop is posted, with the user's price in it.
    fixture.serveStash(fixture.tabs[1].id, fixture.tabs[1].reply);
    const auto clean = fixture.refresh([&] { refresh_checked->trigger(); });
    QVERIFY(AppFixture::isClean(clean));
    QVERIFY2(fixture.waitFor([&] { return fixture.statusText().contains("Shop threads updated"); },
                             15s),
             qPrintable(fixture.statusText() + '\n' + fixture.websiteRequests().join('\n')));
    QCOMPARE(fixture.forumPosts().size(), 1);
    QCOMPARE(AppFixture::formField(fixture.forumPosts().first(), "content"),
             QString(kShopWithViperSuit));

    // Another clean refresh with nothing changed: the website's list of
    // tabs is read again to see that, and nothing is posted.
    const qsizetype asked_before = fixture.websiteRequests().size();
    const auto unchanged = fixture.refresh([&] { refresh_checked->trigger(); });
    QVERIFY(AppFixture::isClean(unchanged));
    QVERIFY(fixture.waitFor([&] { return fixture.websiteRequests().size() > asked_before; }, 15s));
    fixture.settle();
    QCOMPARE(fixture.websiteRequests().mid(asked_before),
             QStringList({"GET /character-window/get-stash-items"}));
    QCOMPARE(fixture.forumPosts().size(), 1);

    QCOMPARE(surprisesBeyond(fixture, 0), QString());
}

namespace {

    // The log as the application writes it, every level, through a logger
    // of the test's that shares the main logger's sink hub (F42: no
    // logger's sinks are touched), made the default for as long as it
    // lives. Built before the fixture, so that it outlives it.
    class LogLines
    {
    public:
        explicit LogLines(const std::shared_ptr<spdlog::sinks::dist_sink_mt> &hub)
            : m_previous(spdlog::default_logger())
        {
            auto capture = std::make_shared<spdlog::sinks::callback_sink_mt>(
                [this](const spdlog::details::log_msg &message) {
                    const std::scoped_lock lock(m_mutex);
                    m_lines << QString("[%1] %2")
                                   .arg(QString::fromUtf8(
                                            spdlog::level::to_string_view(message.level).data()),
                                        QString::fromUtf8(message.payload.data(),
                                                          qsizetype(message.payload.size())));
                });
            const std::vector<spdlog::sink_ptr> sinks{capture, hub};
            auto logger = std::make_shared<spdlog::logger>("appsmoke-log",
                                                           sinks.begin(),
                                                           sinks.end());
            logger->set_level(spdlog::level::trace);
            spdlog::set_default_logger(std::move(logger));
        }
        ~LogLines() { spdlog::set_default_logger(std::move(m_previous)); }
        LogLines(const LogLines &) = delete;
        LogLines &operator=(const LogLines &) = delete;

        // The lines logged since the last call that start with one of
        // `prefixes`, in order.
        QStringList take(const QStringList &prefixes)
        {
            const std::scoped_lock lock(m_mutex);
            QStringList found;
            for (; m_seen < m_lines.size(); ++m_seen) {
                for (const QString &prefix : prefixes) {
                    if (m_lines[m_seen].startsWith(prefix)) {
                        found << m_lines[m_seen];
                        break;
                    }
                }
            }
            return found;
        }
        QString all()
        {
            const std::scoped_lock lock(m_mutex);
            return m_lines.join('\n');
        }

    private:
        std::mutex m_mutex;
        QStringList m_lines;
        qsizetype m_seen{0};
        std::shared_ptr<spdlog::logger> m_previous;
    };

    // What the shop logged about its updates since the last call: the info
    // line of each and its changes; the posted items, at trace, counted.
    QStringList shopLog(LogLines &log)
    {
        QStringList lines = log.take(
            {"[info] Shop update", "[debug] Shop update:", "[trace] Shop update: posted"});
        const qsizetype posted = lines.filter("[trace] Shop update: posted").size();
        lines.removeIf([](const QString &line) { return line.startsWith("[trace]"); });
        if (posted > 0) {
            lines << QString("(%1 posted at trace)").arg(posted);
        }
        return lines;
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

    // The earlier session's post, at 2026-11-27 12:00 UTC.
    constexpr qint64 kEarlierPostTime = 1795780800;

    // What an earlier session left (#521): the user priced the Viper Suit,
    // in the first tab, and posted a shop listing it, which is remembered as
    // that session wrote it; automatic updates are on; and only the last
    // tab is checked for refresh.
    void seedAnEarlierShop(AppFixture &fixture)
    {
        const QDir data_dir(fixture.dir.filePath("data"));
        const QString viper = fixture.itemId(0, "Viper Suit");
        const auto store = openTestUserStore(data_dir, AppFixture::identity());
        if (store->buyouts().saveItemBuyout(makeChaosBuyout(7),
                                            viper,
                                            fixture.tabs[0].id,
                                            ItemLocationType::STASH,
                                            true)
            != BuyoutSaveResult::Saved) {
            qFatal("seedAnEarlierShop: cannot save the price");
        }
        const ShopPost earlier{kEarlierPostTime,
                               {{viper,
                                 "Viper Suit Loricated Ringmail",
                                 "b/o 7 chaos",
                                 R"(tab "KB/CF Champ")"}}};
        LeagueSettings &settings = store->league();
        if (!settings.setShopThreads(AppFixture::kForumThread)
            || !settings.setShopPost("the hash of the shop an earlier session posted",
                                     WriteShopPost(earlier))
            || !settings.setRefreshChecked(
                QString(R"({"%1":false,"%2":false})").arg(fixture.tabs[0].id, fixture.tabs[1].id))) {
            qFatal("seedAnEarlierShop: cannot save the league settings");
        }
        QSettings ini(fixture.dir.filePath("settings.ini"), QSettings::IniFormat);
        ini.setValue("session_id", kTestSessionId);
        ini.setValue("shop_autoupdate", true);
    }

    // Waits for the shop's `count`th update of the session.
    bool waitForUpdates(AppFixture &fixture, size_t count)
    {
        return fixture.waitFor([&] { return fixture.access().shop().updates().size() >= count; },
                               15s);
    }

    // What the Viper Suit's removal and return are logged as.
    const QString kViperRemoved = R"([debug] Shop update: removed "Viper Suit Loricated )"
                                  R"(Ringmail", b/o 7 chaos, tab "KB/CF Champ")";
    const QString kViperAdded = R"([debug] Shop update: added "Viper Suit Loricated )"
                                R"(Ringmail", b/o 7 chaos, tab "KB/CF Champ")";

} // namespace

// #521, as the issue found it: the cache could not be read, and fetching the
// tab list is a clean completed refresh holding no items, so the automatic
// update posts the shop without the earlier session's listing. It still
// does; the update now says so.
void AppSmokeTest::shopUpdateSaysWhatAnUnreadableCacheDropped()
{
    LogLines log(m_sink_hub);
    AppFixture fixture([](AppFixture &f) {
        seedAnEarlierShop(f);
        // The store opens, but a read of the first tab's row fails, so the
        // start-up cache is Unreadable: no tabs and no items (#518).
        alterStore(f,
                   {"ALTER TABLE stashes RENAME TO stashes_stored",
                    QString(
                        "CREATE VIEW stashes AS SELECT id, realm, league, parent, folder, name,"
                        " type, stash_index, meta_public, meta_folder, meta_colour, listed_at,"
                        " json_fetched_at, CASE WHEN id = '%1' THEN abs(-9223372036854775807 - 1)"
                        " ELSE json_data END AS json_data, json_version FROM stashes_stored")
                        .arg(f.tabs[0].id)});
    });
    fixture.logIn();
    ScreenshotOnFailure screenshot{fixture.window()};
    QVERIFY(QTest::qWaitFor(
        [&] { return fixture.statusText().contains("Could not read the cached items"); }, 10000));
    fixture.serveForum();
    const Shop &shop = fixture.access().shop();
    QCOMPARE(shop.earlierSessionPost().kind, EarlierPost::Kind::Known);
    QCOMPARE(shop.earlierSessionPost().posted_at, kEarlierPostTime);
    QCOMPARE(shop.earlierSessionPost().items, 1);

    // The tab list: the thread is rewritten with no item in it, as before.
    QVERIFY(AppFixture::isClean(
        fixture.refresh([&] { fixture.menuAction("Fetch tabs list").trigger(); })));
    QVERIFY(waitForUpdates(fixture, 1));
    QCOMPARE(fixture.forumPosts().size(), 1);
    QCOMPARE(AppFixture::formField(fixture.forumPosts().last(), "content"), QString("Empty"));
    QCOMPARE(shopLog(log),
             (QStringList{"[info] Shop update (automatic): 0 items posted to 1 thread; 0 added, 1 "
                          "removed, 0 repriced since the last post (1 item).",
                          kViperRemoved}));

    // The checked tab, and the tab its name prices: the shop is the one just
    // posted, so nothing is posted, and that is said too.
    QVERIFY(AppFixture::isClean(
        fixture.refresh([&] { fixture.menuAction("Refresh checked tabs").trigger(); })));
    QVERIFY(waitForUpdates(fixture, 2));
    QCOMPARE(shopLog(log),
             QStringList{"[info] Shop update (automatic): nothing posted, the shop is unchanged "
                         "since the last post (0 items)."});

    // Every tab: the listing is back, and the update says so.
    QVERIFY(AppFixture::isClean(
        fixture.refresh([&] { fixture.menuAction("Refresh all tabs").trigger(); })));
    QVERIFY(waitForUpdates(fixture, 3));
    QCOMPARE(fixture.forumPosts().size(), 2);
    QCOMPARE(AppFixture::formField(fixture.forumPosts().last(), "content"),
             QString(kShopWithViperSuit));
    QCOMPARE(shopLog(log),
             (QStringList{"[info] Shop update (automatic): 1 item posted to 1 thread; 1 added, 0 "
                          "removed, 0 repriced since the last post (0 items).",
                          kViperAdded,
                          "(1 posted at trace)"}));
    const QString logged = log.all();
    QVERIFY2(!logged.contains(kTestSessionId), qPrintable(logged));
    QCOMPARE(surprisesBeyond(fixture, 0), QString());
}

// #521: the cache lists the first tab, but its stored reply is of another
// payload version, so it loads no items until it is fetched again. A refresh
// of the checked tabs, which do not include it, is clean, and the automatic
// update posts the shop without its listing, as before; the update says so.
void AppSmokeTest::shopUpdateSaysWhatAnUnloadedTabDropped()
{
    LogLines log(m_sink_hub);
    AppFixture fixture([](AppFixture &f) {
        seedAnEarlierShop(f);
        alterStore(f,
                   {QString("UPDATE stashes SET json_version = 0 WHERE id = '%1'")
                        .arg(f.tabs[0].id)});
    });
    fixture.logIn();
    ScreenshotOnFailure screenshot{fixture.window()};
    QVERIFY(
        QTest::qWaitFor([&] { return fixture.statusText().contains("Parsed 4 items from 3 tabs"); },
                        10000));
    fixture.serveForum();

    QVERIFY(AppFixture::isClean(
        fixture.refresh([&] { fixture.menuAction("Refresh checked tabs").trigger(); })));
    QVERIFY(waitForUpdates(fixture, 1));
    QCOMPARE(fixture.forumPosts().size(), 1);
    QCOMPARE(AppFixture::formField(fixture.forumPosts().last(), "content"), QString("Empty"));
    const ShopUpdate &update = fixture.access().shop().updates().front();
    QCOMPARE(update.outcome, ShopUpdate::Outcome::Posted);
    QCOMPARE(update.trigger, ShopUpdate::Trigger::Automatic);
    QCOMPARE(update.changes.removed.size(), size_t(1));
    QCOMPARE(shopLog(log),
             (QStringList{"[info] Shop update (automatic): 0 items posted to 1 thread; 0 added, 1 "
                          "removed, 0 repriced since the last post (1 item).",
                          kViperRemoved}));

    QVERIFY(AppFixture::isClean(
        fixture.refresh([&] { fixture.menuAction("Refresh all tabs").trigger(); })));
    QVERIFY(waitForUpdates(fixture, 2));
    QCOMPARE(AppFixture::formField(fixture.forumPosts().last(), "content"),
             QString(kShopWithViperSuit));
    QCOMPARE(shopLog(log),
             (QStringList{"[info] Shop update (automatic): 1 item posted to 1 thread; 1 added, 0 "
                          "removed, 0 repriced since the last post (0 items).",
                          kViperAdded,
                          "(1 posted at trace)"}));
    QCOMPARE(surprisesBeyond(fixture, 0), QString());
}

namespace {

    // The update history window's rows, without the time, as one text, and
    // its detail for the selected row.
    QString historyRows(const QTreeWidget &rows)
    {
        QStringList lines;
        for (int i = 0; i < rows.topLevelItemCount(); ++i) {
            QStringList cells;
            for (int column = 1; column < rows.columnCount(); ++column) {
                cells << rows.topLevelItem(i)->text(column);
            }
            lines << cells.join(" | ");
        }
        return lines.join('\n');
    }

} // namespace

void AppSmokeTest::shopUpdateHistoryListsTheSessionsUpdates()
{
    AppFixture fixture([](AppFixture &f) { seedAnEarlierShop(f); });
    QVERIFY(fixture.logInAndLoad());
    ScreenshotOnFailure screenshot{fixture.window()};
    fixture.serveForum();
    fixture.tree().expandAll();

    // Two updates by hand: the shop as the earlier session posted it, then
    // with the Viper Suit repriced.
    QAction &update = fixture.menuAction("Update forum shop(s)");
    update.trigger();
    QVERIFY(waitForUpdates(fixture, 1));
    fixture.select("Viper Suit");
    fixture.typePrice("9");
    update.trigger();
    QVERIFY(waitForUpdates(fixture, 2));

    fixture.menuAction("Update history...").trigger();
    auto *window = fixture.window().findChild<QDialog *>("shopUpdateHistory");
    QVERIFY(window);
    QVERIFY(window->isVisible());
    auto *rows = window->findChild<QTreeWidget *>("shopUpdateRows");
    auto *detail = window->findChild<QPlainTextEdit *>("shopUpdateDetail");
    QVERIFY(rows && detail);
    QCOMPARE(QStringList({rows->headerItem()->text(0),
                          rows->headerItem()->text(1),
                          rows->headerItem()->text(2),
                          rows->headerItem()->text(3),
                          rows->headerItem()->text(4),
                          rows->headerItem()->text(5),
                          rows->headerItem()->text(6)}),
             QStringList({"Time", "Started", "Outcome", "Items", "Added", "Removed", "Repriced"}));
    QCOMPARE(historyRows(*rows),
             QString("by hand | posted to 1 thread | 1 | 0 | 0 | 1\n"
                     "by hand | posted to 1 thread | 1 | 0 | 0 | 0\n"
                     "before this session | last post | 1 |  |  | "));
    // The earlier post is shown at the time it was posted.
    QCOMPARE(rows->topLevelItem(2)->text(0),
             QDateTime::fromSecsSinceEpoch(kEarlierPostTime).toString("yyyy-MM-dd HH:mm:ss"));
    saveTestScreenshot(*window, "history");

    // The newest is selected, and its detail is its changes.
    QCOMPARE(detail->toPlainText(),
             QString("Shop update (by hand): 1 item posted to 1 thread; 0 added, 0 removed, 1 "
                     "repriced since the last post (1 item).\n\n"
                     R"(repriced "Viper Suit Loricated Ringmail", b/o 7 chaos to b/o 9 chaos, )"
                     R"(tab "KB/CF Champ")"));
    rows->setCurrentItem(rows->topLevelItem(2));
    QCOMPARE(detail->toPlainText(),
             QDateTime::fromSecsSinceEpoch(kEarlierPostTime)
                     .toString("yyyy-MM-dd HH:mm:ss")
                     .prepend("The last post before this session listed 1 item, at ")
                 + ".");

    // An update while it is open is added at the top, and the rows already
    // listed are left as they are, the selection with them.
    const QTreeWidgetItem *newest = rows->topLevelItem(0);
    fixture.settings().setValue("session_id", "");
    update.trigger();
    QVERIFY(waitForUpdates(fixture, 3));
    QTRY_COMPARE(rows->topLevelItemCount(), 4);
    QCOMPARE(rows->topLevelItem(0)->text(2), QString("refused"));
    QCOMPARE(rows->topLevelItem(1), newest);
    QCOMPARE(rows->currentItem(), rows->topLevelItem(3));
    rows->setCurrentItem(rows->topLevelItem(0));
    QCOMPARE(detail->toPlainText(),
             QString("Shop update (by hand) refused: no POESESSID is set. Nothing was posted."));
    window->close();
    QCOMPARE(surprisesBeyond(fixture, 1), QString());
}

namespace {

    // Records `version` as the one that last used the fixture's data. Only
    // before the application is built.
    void recordVersion(const AppFixture &fixture, const QString &version)
    {
        GlobalStore(QDir(fixture.dir.filePath("data"))).setVersion(version);
    }

    QPushButton *backupNotice(const AppFixture &fixture)
    {
        return fixture.window().statusBar()->findChild<QPushButton *>("backupNotice");
    }

} // namespace

// Started on the data of an earlier version, the application backs the
// data up into the backups folder before anyone logs in. The log says once
// how much space the backups use, and the window the login opens has the
// same line in its status bar. (What a click on it does is in tst_shell:
// here it would open a real file manager.)
void AppSmokeTest::backupOfAnEarlierVersionIsSaidInTheStatusBar()
{
    const LogCapture log(spdlog::level::info);
    AppFixture fixture([](AppFixture &f) { recordVersion(f, "0.18.10"); });
    const QDir dir(fixture.dir.path());
    QVERIFY(dir.exists("backups/data-backup-0.18.10"));
    const QString line = "Backups use " + BackupsSizeText(BackupsSize(dir));
    QCOMPARE(LogCapture::withLevels(log.lines()).filter("Backups use").size(), 1);

    QVERIFY(fixture.logInAndLoad());
    ScreenshotOnFailure screenshot{fixture.window()};
    QPushButton *notice = backupNotice(fixture);
    QVERIFY(notice);
    QVERIFY(notice->isVisible());
    QCOMPARE(notice->text(), line);
    saveTestScreenshot(fixture.window(), "notice");
    QCOMPARE(LogCapture::withLevels(log.lines()).filter("Backups use").size(), 1);
    QCOMPARE(surprises(fixture), QString());
}

// Started by the version that last used the data, the application makes
// no backup, and neither the log nor the window says anything of backups.
void AppSmokeTest::startWithoutABackupSaysNothingOfBackups()
{
    const LogCapture log(spdlog::level::info);
    AppFixture fixture([](AppFixture &f) { recordVersion(f, APP_VERSION_STRING); });
    QVERIFY(fixture.logInAndLoad());
    ScreenshotOnFailure screenshot{fixture.window()};
    QVERIFY(!QDir(fixture.dir.path()).exists("backups"));
    QPushButton *notice = backupNotice(fixture);
    QVERIFY(notice);
    QVERIFY(!notice->isVisible());
    QCOMPARE(LogCapture::withLevels(log.lines()).filter("Backups use"), QStringList());
    QCOMPARE(surprises(fixture), QString());
}

namespace {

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

namespace {

    const QString kCharactersOnly = "Path of Exile 2: characters only";

} // namespace

void AppSmokeTest::aSessionWithStashesOffersTheShopAndPrices()
{
    AppFixture fixture;
    QVERIFY(fixture.logInAndLoad());

    QVERIFY(fixture.menuTitles().contains("Shop"));
    QVERIFY(fixture.menuTitles().contains("Currency"));
    const QStringList tabs = fixture.menuEntries("Tabs");
    QVERIFY(tabs.contains("Get map stashes") && tabs.contains("Get unique stashes"));
    QVERIFY(fixture.priceBox().isVisible());
    QVERIFY2(!fixture.statusText().contains(kCharactersOnly), qPrintable(fixture.statusText()));
    QCOMPARE(surprises(fixture), QString());
}

// #643: a session of `poe2`, whose realm serves characters and no stashes,
// started with automatic shop updates on, a setting all sessions share. The
// window offers no shop, currency or price, and says why; a refresh asks for
// characters and nothing else, and ends with no word of the forum shop. Six
// of the listed characters are in the league and three of those are scenes,
// so the refresh of their items is of these three, selected.
void AppSmokeTest::aSessionWithoutStashesOffersCharactersOnly()
{
    AppFixture fixture(
        [](AppFixture &before) {
            QSettings(before.dir.filePath("settings.ini"), QSettings::IniFormat)
                .setValue("shop_autoupdate", true);
        },
        AppFixture::Scene::Poe2Characters);
    QVERIFY(fixture.logInAndLoad());
    ScreenshotOnFailure screenshot{fixture.window()};
    QVERIFY(fixture.access().shop().auto_update());

    QCOMPARE(fixture.menuTitles(), QStringList({"Tabs", "Settings", "Help"}));
    QCOMPARE(fixture.menuEntries("Tabs"),
             QStringList({"Fetch tabs list",
                          "Refresh checked tabs",
                          "Refresh all tabs",
                          "Auto refresh checked tabs",
                          "Auto refresh interval..."}));
    QVERIFY(!fixture.priceBox().isVisible());
    QVERIFY2(fixture.statusText().contains(kCharactersOnly), qPrintable(fixture.statusText()));

    auto *fetch_list = fixture.window().findChild<QAction *>("actionFetchTabsList");
    QVERIFY(fetch_list);
    QVERIFY(AppFixture::isClean(fixture.refresh([&] { fetch_list->trigger(); })));
    QCOMPARE(fixture.apiRequests(), QStringList({"HEAD /character/poe2", "GET /character/poe2"}));

    const QStringList names{"ExampleCharacter1", "ExampleCharacter7", "ExampleCharacter8"};
    fixture.select(names.first());
    for (const QString &name : names) {
        fixture.tree().selectionModel()->select(fixture.row(name),
                                                QItemSelectionModel::Select
                                                    | QItemSelectionModel::Rows);
    }
    const qsizetype listed = fixture.apiGets().size();
    QAction &refresh_selected = fixture.menuAction("Refresh Selected");
    QVERIFY(AppFixture::isClean(fixture.refresh([&] { refresh_selected.trigger(); })));
    QStringList fetched = fixture.apiGets().mid(listed);
    fetched.sort();
    QCOMPARE(fetched,
             QStringList({"/character/poe2",
                          "/character/poe2/ExampleCharacter1",
                          "/character/poe2/ExampleCharacter7",
                          "/character/poe2/ExampleCharacter8"}));

    // Each character's items are in its row, and an item that is selected
    // brings no price box back.
    const std::vector<std::pair<QString, QString>> worn{{"ExampleCharacter1", "Lesser Life Flask"},
                                                        {"ExampleCharacter7",
                                                         "Splintered Tower Shield"},
                                                        {"ExampleCharacter8",
                                                         "Blight Star Rattling Sceptre"}};
    for (const auto &[character, item] : worn) {
        const QModelIndex header = fixture.row(character);
        QStringList items;
        for (int i = 0; i < fixture.tree().model()->rowCount(header); ++i) {
            items << fixture.tree().model()->index(i, 0, header).data().toString();
        }
        QVERIFY2(items.contains(item), qPrintable(character + ": " + items.join(", ")));
    }
    fixture.select("Splintered Tower Shield");
    fixture.settle();
    saveTestScreenshot(fixture.window(), "refreshed");
    QVERIFY(!fixture.priceBox().isVisible());
    QCOMPARE(fixture.websiteRequests(), QStringList());
    QCOMPARE(fixture.access().shop().updates().size(), size_t(0));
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
                                 "actionSetDefaultTheme"};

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
                          "actionSetDarkTheme"}));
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
    fixture.access().itemsManager().SetAutoUpdateInterval(12);
    emit window.SetSessionId("fedcba9876543210fedcba9876543210");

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
    QCOMPARE(ticked<QAction>(fixture.window(), kMenuTicks), QStringList({"actionSetDefaultTheme"}));
    QCOMPARE(fixture.window().findChild<QTabWidget *>("itemInfoTypeTabs")->currentIndex(), 0);
    QVERIFY(QDir(fixture.dir.path()).entryList({"network-capture-*.jsonl"}).isEmpty());
    QCOMPARE(savedSettings(fixture),
             QString("[General]\n"
                     "account=ExampleAccount#0000\n"
                     "league=Hardcore\n"
                     "log_level=info\n"
                     "login_tab=oauthTab\n"
                     "realm=pc\n"
                     "show_chaos=true\n"
                     "show_divine=true\n"
                     "theme=default\n"));
    QCOMPARE(surprises(fixture), QString());
}

ACQ_TEST_GUI_SCENARIO_MAIN(AppSmokeTest)
#include "tst_appsmoke.moc"
