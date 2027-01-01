// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz
// Decisions: M2

#include <QSignalSpy>
#include <QTest>

#include <QApplication>
#include <QBuffer>
#include <QClipboard>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QPlainTextEdit>
#include <QSettings>
#include <QSqlError>
#include <QSqlQuery>
#include <QStandardPaths>
#include <QTreeWidget>
#include <QUrlQuery>

#include <algorithm>
#include <chrono>
#include <memory>
#include <sstream>

#include <spdlog/sinks/dist_sink.h>
#include <spdlog/sinks/ostream_sink.h>
#include <spdlog/spdlog.h>

#include "applybuyout.h"
#include "appsettings.h"
#include "column.h"
#include "datastore/userstore.h"
#include "fakenetwork.h"
#include "fakenetworkmanager.h"
#include "fakescheduler.h"
#include "itemsfromwire.h"
#include "itemsmanager.h"
#include "mainwindowfixture.h"
#include "poe/poeapiclient.h"
#include "shop.h"
#include "shoprender.h"
#include "shopupdate.h"
#include "testfixtures.h"
#include "testsuite.h"
#include "ui/shophistorydialog.h"
#include "util/json_readers.h"
#include "util/networkmanager.h"

using namespace std::chrono_literals;

// The pause between reading a forum edit page and posting it.
constexpr std::chrono::milliseconds kEditToPostPause = 500ms;

class ShopFixture
{
public:
    ShopFixture()
    {
        // Keep any QStandardPaths lookup in Qt's test sandbox.
        QStandardPaths::setTestModeEnabled(true);
        settings = std::make_unique<QSettings>(buyoutFixture.tempDir.filePath("settings.ini"),
                                               QSettings::IniFormat);
        appSettings = std::make_unique<AppSettings>(QDir(buyoutFixture.tempDir.path()));
        // Offline: the success path goes on to fetch the forum edit-thread
        // page, which against a real NetworkManager would be a live GET to
        // pathofexile.com from a unit test.
        networkManager = std::make_unique<FakeNetworkManager>();
        rateLimiter = std::make_unique<FakeRateLimiter>(*networkManager);
        api = std::make_unique<PoeApiClient>(*rateLimiter);
        itemsManager = std::make_unique<ItemsManager>(*appSettings, *buyoutFixture.manager);
        shop = makeShop();
    }

    // A fresh Shop over `league_settings`, by default the fixture's.
    std::unique_ptr<Shop> makeShop(LeagueSettings *league_settings = nullptr)
    {
        return std::make_unique<Shop>(*appSettings,
                                      identity,
                                      *networkManager,
                                      *api,
                                      scheduler,
                                      league_settings ? *league_settings
                                                      : *buyoutFixture.leagueSettings,
                                      *itemsManager,
                                      *buyoutFixture.manager);
    }

    BuyoutManagerFixture buyoutFixture;
    std::unique_ptr<QSettings> settings;
    std::unique_ptr<AppSettings> appSettings;
    // The identity armForSubmission's settings describe.
    const SessionIdentity identity = makeTestIdentity("someone", "pc", "Standard");
    std::unique_ptr<FakeNetworkManager> networkManager;
    std::unique_ptr<FakeRateLimiter> rateLimiter;
    std::unique_ptr<PoeApiClient> api;
    std::unique_ptr<ItemsManager> itemsManager;
    // The shop's clock: its pauses pass only when a test advances it.
    FakeScheduler scheduler;
    std::unique_ptr<Shop> shop;
};

class ShopTest : public QObject
{
    Q_OBJECT

private slots:
    void freshDatastoreHasNoThreads();
    void settingAndClearingThreads();
    void threadsRoundTripThroughDatastore();
    // #526: a thread listed twice is an error the user corrects.
    void repeatedThreadIsNotSet();
    void storedRepeatedThreadRefusesTheUpdate();
    void stashIndexFailureReleasesTheSubmitLock();
    void stashIndex403RejectsPoeSession();
    void stashIndexSuccessProceedsToShopSubmission();
    // #703: the index reply also carries the items of the first tab.
    void unreadableItemInTheStashIndexDoesNotStopTheShop();
    void copyIgnoresAnUnreadableItemInTheStashIndex();
    void truncatedStashIndexStopsTheShop();
    void editPage403RejectsPoeSession();
    void shopPost403RejectsPoeSession();
    void continuationDoesNotRunAfterShopDestruction();

    // #299: the shop posts as the session's identity, not as whatever the
    // settings hold.
    void stashIndexUsesTheSessionIdentity();

    // One active job (D8), and what its capture holds.
    void activeJobUnaffectedByLocalEdits();
    void shopSubmissionUsesCapturedSnapshot();
    void manualSubmissionRendersCapturedPublishedState();
    void guardianItemsAreNotInTheShop();

    // The automatic-submission gate on the typed terminal event (D8).
    void shopSubmitsOnlyOnCleanCompletion();

    // The latest-eligible multi-job machinery (D8) — one active job, one
    // waiting automatic capture, and the drop/drain transitions.
    void newestCleanSnapshotSubmitsAfterActive();
    void automaticSubmissionCoalescesLatestEligible();
    void failedSubmissionDoesNotDrainPendingAutomatic();
    void disablingAutoUpdateDropsWaitingCapture();
    void skippedRefreshDoesNotInvalidateWaitingCapture();
    void expireDropsWaitingCapture();

    // #253: pages beyond the configured threads.
    void morePagesThanThreadsWarnsWithoutReposting();
    void automaticShortfallWarnsOncePerSession();

    // #250: the shop refuses to post while the buyouts did not load.
    void unloadedBuyoutsBlockSubmission();
    void healthyEmptyStoreStillPostsEmpty();

    // #315: a forum reply never reaches the log beyond an error item's
    // text and the page's length.
    void forumErrorReplyIsNotLogged_data();
    void forumErrorReplyIsNotLogged();

    // #258: every form value reaches the forum as the user wrote it.
    void formValuesArePercentEncoded();
    void titleFromTheEditPageIsPostedDecoded();

    // #279: one admission gate. A manual request is always told why it
    // was refused; an automatic one hears each reason once per session.
    void automaticRefusalWarnsOncePerReason();
    void manualRequestWhileUpdatingTellsTheUser();
    // #485: a template without [items] posts no items. The user is told
    // when the template is set and when it is posted.
    void templateWithoutItemsWarnsWhenSet();
    void templateWithoutItemsWarnsWhenPosted();
    void rejectedSessionReportsAutoUpdateOff();
    // tst_mainwindow has no shop test to sit beside, so the menu check
    // lives here with the main-window fixture.
    void autoUpdateMenuFollowsTheSetting();

    // #630: the website's own reply, which names a tab by 64 characters and
    // leaves folders out of its numbers.
    void tabsAfterAFolderAreLinkedByTheWebsitesNumbers();

    // #300: the rendered pages, pinned exactly before the renderer moves
    // out of Shop.
    void renderOnePage();
    void renderTwoPagesAtThePostLimit();
    void renderGroupsMixedBuyouts();
    void renderWritesJewellersInFull();
    void renderWritesExaltedWithItsTag();
    void renderCharacterItem();
    void renderLeavesOutGameAndUnindexedItems();
    void renderShopNeverPostsAGamePrice();
    void renderShopIgnoresInputOrder();
    void captureNeverTakesANoteOrTabNamePrice();

    // #258: one failure exit, and a bounded conversation with the forum.
    void everyFailureEndsInAStatusAndANotice_data();
    void everyFailureEndsInAStatusAndANotice();
    void editPageTransportFailureDoesNotBlameTheThread();
    void postWaitsHalfASecondAfterTheEditPage();
    void rateLimitRetriesAreBounded();
    void rateLimitedPostRefetchesTheEditPage_data();
    void rateLimitedPostRefetchesTheEditPage();
    void pausesDieWithTheShop_data();
    void pausesDieWithTheShop();
    void longRateLimitFailsWithTheWait();
    void automaticFailureWarnsOncePerSession();

    // Review of #258: a rejected session is the status or the page's own
    // heading, never a phrase somewhere in the page's text.
    void phraseInPostTextIsNotARejectedSession_data();
    void phraseInPostTextIsNotARejectedSession();
    void loggedOutPageIsARejectedSession();
    void anotherAccountsThreadIsNotARejectedSession();
    void forumMessageIsShownInItsOwnWords_data();
    void forumMessageIsShownInItsOwnWords();
    void automaticFailuresWarnOncePerKind();
    void unrecognisedErrorShowsNoPageText();

    // #278: Copy renders on demand, without posting, and says what happened.
    void copyWithoutThreadsCopiesEveryPageJoined();
    void copyWithoutPoesessidCopiesNothingAndSaysWhy();
    void copyWithNothingPricedCopiesNothing();
    void copyIndexFailureCopiesNothingAndSaysWhy();
    void copyRejectedPoesessidIsTreatedAsForASubmission();
    void copyLeavesTheNextUpdateToPost();
    void copyAndSubmissionDoNotBlockEachOther();
    void copyCountsItemsLeftOut();
    void renderWritesNoEmptyPriceGroup();

    // #295: a failed read of the shop's settings is not an empty store.

    // #295: the shop's settings are written through LeagueSettings.
    void storedShopSettingsAreUnchanged();
    void failedSaveOfTheTemplateIsSaidAndNotKept();
    void failedSaveOfTheThreadsIsSaidAndNotKept();
    void threadsAndTheirHashAreSavedTogether();

    // #521: each update is recorded, compared with the last post, which is
    // remembered with its hash, and logged by level.
    void postIsRecordedAndRememberedWithItsHash();
    void rememberedPostIsComparedAfterARestart();
    void refusedAndFailedUpdatesLeaveTheRememberedPost();
    void failedWriteRemembersNeitherPostNorHash();
    void unchangedAutomaticUpdateIsRecorded();
    void unchangedShopIsRememberedWhenNoPostIs();
    void swapAtTheSameSlotIsNotAChange();
    void confirmedPostIsTheBaselineWhenItCannotBeSaved();
    void failedPostIsWordedByWhatWasConfirmed_data();
    void failedPostIsWordedByWhatWasConfirmed();
    void failedPostCountsTheThreadsConfirmed();
    void unconfirmedPostIsPostedAgain();
    void unconfirmedPostWarnsApartFromASiteError();
    void updateIsLoggedByLevel();
    // #521: an item left out of a post because its tab has no number is
    // counted, and the user is told.
    void itemsWithoutATabNumberAreCountedAndWarnedOnce();
    // #653: an item published in two tabs is held back, and said so.
    void itemInTwoTabsIsHeldBackAndSaidSo();
    void copyLeavesOutAnItemInTwoTabs();
    void heldBackWarningTellsTheTabsApart_data();
    void heldBackWarningTellsTheTabsApart();
    // #663: an item marked "Do not index" in the game is left out, and
    // counted when Acquisition has a price for it.
    void itemMarkedDoNotIndexIsLeftOutAndCounted();
};

namespace {

    // The thread the captured forum pages belong to (tests/fixtures/forum/):
    // the page a successful edit returns links to it.
    constexpr const char *kThread = "3445874";

    // A Shop ready to submit: threads set and a POESESSID present, the two
    // preconditions SubmitShopToForum checks before it indexes anything.
    void armForSubmission(ShopFixture &fixture)
    {
        fixture.shop->SetThread({kThread});
        fixture.settings->setValue("session_id", "fake-poesessid");
        fixture.settings->setValue("account", "someone");
        fixture.settings->setValue("realm", "pc");
        fixture.settings->setValue("league", "Standard");
    }

    void drainEvents()
    {
        for (int i = 0; i < 20; ++i) {
            QCoreApplication::processEvents();
            QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        }
    }

    // Publish one priced stash item the way a refresh does, and return the
    // published shared_ptr so a test can edit its buyout afterwards.
    std::shared_ptr<Item> publishPricedItem(ShopFixture &fixture, const char *id, double chaos)
    {
        auto item = std::make_shared<Item>(makeTestItem(id));
        const Items items{item};
        const std::vector<ItemLocation> tabs{item->location()};
        fixture.itemsManager->OnItemsRefreshed(items, tabs, false);
        fixture.buyoutFixture.manager->Set(*item, makeChaosBuyout(chaos));
        return item;
    }

    // The legacy stash index reply for makeTestStashLocation's tab. The uid
    // the shop keys on is the first 10 characters of the id.
    constexpr const char *kStashIndexJson = R"({"tabs":[{"n":"Test Tab","i":0,"id":"stash00001"}]})";

    // kStashIndexJson with the items of a real tab beside the tab list, one
    // of them in a shape the item reader refuses: its explicit mods as the
    // game sent them before 3.29, each its text alone.
    QByteArray stashIndexWithUnreadableItem()
    {
        QJsonObject stash = QJsonDocument::fromJson(readScene("stash-veiled-suffix.json")).object();
        QJsonArray items = stash["items"].toArray();
        QJsonObject item = items.first().toObject();
        item["explicitMods"] = QJsonArray{"+26 to Intelligence",
                                          "Adds 1 to 2 Physical Damage to Attacks",
                                          "Gain 25 Life per Enemy Killed"};
        items.replace(0, item);
        stash["items"] = items;
        if (json::readStash(QJsonDocument(stash).toJson())) {
            qFatal("tst_shop: the item meant to be unreadable was read");
        }
        QJsonObject index = QJsonDocument::fromJson(kStashIndexJson).object();
        index["items"] = items;
        return QJsonDocument(index).toJson(QJsonDocument::Compact);
    }

    // Pages the forum sent, captured by the maintainer and trimmed to their
    // content block (each file starts with a comment saying what was
    // trimmed and scrubbed): the edit-thread page a submission GETs, and
    // the thread view the forum answers a successful edit POST with.
    QByteArray forumPage(const QString &name)
    {
        QFile file(QFINDTESTDATA("fixtures/forum/" + name));
        if (!file.open(QIODevice::ReadOnly)) {
            qFatal("tst_shop: cannot open the forum fixture %s", qPrintable(name));
        }
        return file.readAll();
    }
    QByteArray editThreadPage()
    {
        return forumPage("edit-thread.html");
    }
    QByteArray afterEditPage()
    {
        return forumPage("after-edit-thread.html");
    }

    // The pages the maintainer captured on November 27, 2026 (#362), each a
    // browser snapshot (see the comment in each file). What the forum
    // answers an edit POST with when it does not save the post is the edit
    // form again, with its message in a list after the content box.
    const QByteArray kRateLimitMessage = "Rate limiting active. You must wait 30 seconds.";
    const QByteArray kItemNotFoundMessage
        = "Failed to find item. Did you specify the correct location and x y?";
    QByteArray rateLimitedPage()
    {
        return forumPage("post-rate-limited.html");
    }
    QByteArray itemNotFoundPage()
    {
        return forumPage("post-item-not-found.html");
    }
    // The captured rate-limit reply with another message in place of the
    // forum's: the one edit made to a capture, so that a test need not wait
    // the forum's 30 seconds, or can show a message the forum has not sent.
    QByteArray formReplyWith(const QByteArray &message)
    {
        QByteArray page = rateLimitedPage();
        if (!page.contains(kRateLimitMessage)) {
            qFatal("tst_shop: the rate-limit fixture does not hold its message");
        }
        page.replace(kRateLimitMessage, message);
        return page;
    }

    // The scrubbed hash value in edit-thread.html, and its title as the
    // page's value attribute carries it.
    constexpr const char *kEditPageHash
        = "0123456789abcdef0123456789abcdef-fedcba9876543210fedcba9876543210";
    constexpr const char *kEditPageTitleAttribute
        = "value=\"ExampleAccount&#x27;s&#x20;Standard&#x20;Shop\"";

    // The body of a forum POST as it is sent. QNetworkAccessManager::post(
    // request, QByteArray) wraps it in a QBuffer parented to the reply.
    QByteArray postedBody(const FakeNetworkManager::Sent &sent)
    {
        const auto *buffer = sent.reply ? sent.reply->findChild<QBuffer *>() : nullptr;
        return buffer ? buffer->data() : QByteArray();
    }

    // The form fields of a forum POST, decoded the way a server decodes
    // application/x-www-form-urlencoded (the WHATWG URL standard's form
    // parser): '+' is a space, then percent-decoding as UTF-8. Deliberately
    // not QUrlQuery, which keeps '+' as itself and so cannot see the encoder
    // sending one.
    QMap<QString, QString> postedForm(const FakeNetworkManager::Sent &sent)
    {
        QMap<QString, QString> fields;
        const QByteArray body = postedBody(sent);
        if (body.isEmpty()) {
            return fields;
        }
        const auto decode = [](QByteArray part) {
            part.replace('+', ' ');
            return QString::fromUtf8(QByteArray::fromPercentEncoding(part));
        };
        for (const QByteArray &pair : body.split('&')) {
            const qsizetype equals = pair.indexOf('=');
            if (equals < 0) {
                fields.insert(decode(pair), QString());
            } else {
                fields.insert(decode(pair.left(equals)), decode(pair.mid(equals + 1)));
            }
        }
        return fields;
    }

    // Walk the active job's forum flow to completion: finish the edit-page
    // GET at m_sent index `get_index`, let the pause before the POST pass,
    // and finish the POST cleanly. `posted`, when given, receives the
    // content the POST carried (read before its reply is released).
    void completeForumSubmission(ShopFixture &fixture, int get_index, QString *posted = nullptr)
    {
        QCOMPARE(fixture.networkManager->sent(get_index).op, QNetworkAccessManager::GetOperation);
        fixture.networkManager->sent(get_index).reply->finish({},
                                                              200,
                                                              QNetworkReply::NoError,
                                                              editThreadPage());
        fixture.scheduler.AdvanceBy(kEditToPostPause);
        QCOMPARE(fixture.networkManager->count(), get_index + 2);
        QCOMPARE(fixture.networkManager->sent(get_index + 1).op,
                 QNetworkAccessManager::PostOperation);
        if (posted) {
            *posted = postedForm(fixture.networkManager->sent(get_index + 1)).value("content");
        }
        fixture.networkManager->sent(get_index + 1)
            .reply->finish({}, 200, QNetworkReply::NoError, afterEditPage());
        drainEvents();
    }

    // What separates two pages on the clipboard (#278, "Joined").
    constexpr const char *kCopyPageSeparator = "\n\n-------- next page --------\n\n";

    // The pages a copy of the shop puts on the clipboard, the tab numbers
    // answered with `index_json` at the limiter's request `request`; none
    // when nothing was copied.
    QStringList copiedPages(ShopFixture &fixture, const char *index_json, size_t request)
    {
        QApplication::clipboard()->clear();
        fixture.shop->CopyToClipboard();
        fixture.rateLimiter->resolve(request, index_json);
        drainEvents();
        const QString text = QApplication::clipboard()->text();
        return text.isEmpty() ? QStringList() : text.split(kCopyPageSeparator);
    }

    // A Shop over a real per-account UserStore instead of the in-memory
    // buyout fixture, sharing the fixture's settings, network and datastore.
    struct StoreBackedShop
    {
        StoreBackedShop(ShopFixture &fixture, const QDir &dir)
            : store(openTestUserStore(dir, "TESTER#1234"))
            , buyouts(*fixture.buyoutFixture.leagueSettings, store->buyouts())
            , items(*fixture.appSettings, buyouts)
            , shop(*fixture.appSettings,
                   fixture.identity,
                   *fixture.networkManager,
                   *fixture.api,
                   fixture.scheduler,
                   *fixture.buyoutFixture.leagueSettings,
                   items,
                   buyouts)
        {}

        std::unique_ptr<UserStore> store;
        BuyoutManager buyouts;
        ItemsManager items;
        Shop shop;
    };

    // A store at the current schema version whose item_buyouts table is
    // gone: it opens and needs no migration, but every buyout read fails.
    void createStoreWithoutItemBuyouts(const QDir &dir)
    {
        openTestUserStore(dir, "TESTER#1234");
        const QString connection = "drop-" + QUuid::createUuid().toString(QUuid::WithoutBraces);
        {
            QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", connection);
            db.setDatabaseName(dir.absoluteFilePath("userstore-TESTER#1234.db"));
            QVERIFY(db.open());
            QSqlQuery q(db);
            QVERIFY(q.exec("DROP TABLE item_buyouts"));
            db.close();
        }
        QSqlDatabase::removeDatabase(connection);
    }

    void armStoreBackedShop(ShopFixture &fixture, StoreBackedShop &backed)
    {
        backed.shop.SetThread({kThread});
        fixture.settings->setValue("session_id", "fake-poesessid");
        fixture.settings->setValue("account", "someone");
        fixture.settings->setValue("realm", "pc");
        fixture.settings->setValue("league", "Standard");
    }

    // Swaps the default logger for one writing to a string, the way
    // tst_securitylogging does (F42: the default logger is replaced, its
    // sinks are never touched), and restores the previous one.
    class LogCapture
    {
    public:
        explicit LogCapture(spdlog::level::level_enum level = spdlog::level::trace)
            : m_previous(spdlog::default_logger())
        {
            auto sink = std::make_shared<spdlog::sinks::ostream_sink_mt>(m_output);
            auto logger = std::make_shared<spdlog::logger>("shop-log-capture", sink);
            logger->set_level(level);
            logger->set_pattern("%v");
            spdlog::set_default_logger(std::move(logger));
        }
        ~LogCapture() { spdlog::set_default_logger(std::move(m_previous)); }
        LogCapture(const LogCapture &) = delete;
        LogCapture &operator=(const LogCapture &) = delete;

        QString text() const
        {
            spdlog::default_logger()->flush();
            return QString::fromStdString(m_output.str());
        }

    private:
        std::ostringstream m_output;
        std::shared_ptr<spdlog::logger> m_previous;
    };

} // namespace

// F45: an empty "shop" key must load as no threads, not as one empty
// thread. Before the fix, QString("").split(";") produced {""}, so
// m_threads.empty() was never true and the no-threads warning in
// SubmitShopToForum was unreachable.
void ShopTest::freshDatastoreHasNoThreads()
{
    ShopFixture fixture;
    QVERIFY(fixture.shop->threads().isEmpty());
}

void ShopTest::settingAndClearingThreads()
{
    ShopFixture fixture;

    fixture.shop->SetThread({"123", "456"});
    QCOMPARE(fixture.shop->threads(), QStringList({"123", "456"}));

    fixture.shop->SetThread({});
    QVERIFY(fixture.shop->threads().isEmpty());
}

void ShopTest::threadsRoundTripThroughDatastore()
{
    ShopFixture fixture;

    fixture.shop->SetThread({"123", "456"});
    const auto saved = fixture.buyoutFixture.openSettings();
    const auto reloaded = fixture.makeShop(saved.get());
    QCOMPARE(reloaded->threads(), QStringList({"123", "456"}));

    fixture.shop->SetThread({});
    const auto saved_empty = fixture.buyoutFixture.openSettings();
    const auto cleared = fixture.makeShop(saved_empty.get());
    QVERIFY(cleared->threads().isEmpty());
}

void ShopTest::stashIndexFailureReleasesTheSubmitLock()
{
    // A classified failure must release the submit lock. Before the facade
    // this function open-coded a transport check, a status check, and a
    // parse check; now it branches once on a FetchError — and the pin that
    // matters is that the branch still resets m_submitting, or the shop
    // could never be submitted again without a restart.
    ShopFixture fixture;
    armForSubmission(fixture);

    fixture.shop->SubmitShopToForum();
    QCOMPARE(fixture.rateLimiter->futureCount(), size_t(1));
    QCOMPARE(fixture.rateLimiter->pendingFuture(0).endpoint,
             QString("https://www.pathofexile.com/character-window/get-stash-items"));

    fixture.rateLimiter->reject(0, RateLimit::FetchError::Kind::Http, "HTTP status 503");
    drainEvents();

    // The failure stops the update: nothing is sent to the forum.
    QCOMPARE(fixture.networkManager->count(), 0);

    // The lock is released: a second submission starts a new index request.
    fixture.shop->SubmitShopToForum();
    QCOMPARE(fixture.rateLimiter->futureCount(), size_t(2));
}

// #299: the session runs as the identity decided at login (account
// "someone", realm "pc", league "Standard" in the fixture). Settings that say
// otherwise do not change who the shop indexes and posts as.
void ShopTest::stashIndexUsesTheSessionIdentity()
{
    ShopFixture fixture;
    armForSubmission(fixture);
    fixture.settings->setValue("account", "somebody-else");
    fixture.settings->setValue("realm", "xbox");
    fixture.settings->setValue("league", "Not The Session League");

    fixture.shop->SubmitShopToForum();
    QCOMPARE(fixture.rateLimiter->futureCount(), size_t(1));
    const QUrlQuery query(fixture.rateLimiter->pendingFuture(0).request.url());
    QCOMPARE(query.queryItemValue("accountName"), QString("someone"));
    QCOMPARE(query.queryItemValue("realm"), QString("pc"));
    QCOMPARE(query.queryItemValue("league"), QString("Standard"));

    fixture.rateLimiter->reject(0, RateLimit::FetchError::Kind::Http, "HTTP status 503");
    drainEvents();
}

void ShopTest::stashIndex403RejectsPoeSession()
{
    ShopFixture fixture;
    armForSubmission(fixture);
    fixture.shop->SetAutoUpdate(true);
    QSignalSpy rejected(fixture.shop.get(), &Shop::PoeSessionRejected);
    QSignalSpy warnings(fixture.shop.get(), &Shop::UserWarning);

    fixture.shop->SubmitShopToForum();
    fixture.rateLimiter->reject(0, RateLimit::FetchError::Kind::Http, "HTTP status 403", 403);
    drainEvents();

    QCOMPARE(rejected.count(), 1);
    QCOMPARE(warnings.count(), 1);
    QVERIFY(!fixture.shop->auto_update());
    QCOMPARE(fixture.networkManager->count(), 0);
}

void ShopTest::stashIndexSuccessProceedsToShopSubmission()
{
    // The success path parses below the facade and carries on into the forum
    // submission, which goes through the NetworkManager rather than the
    // limiter. The forum GET is the pin that actually proves the continuation
    // RAN: the submission lock staying held would look identical if the
    // continuation had never executed at all.
    ShopFixture fixture;
    armForSubmission(fixture);

    fixture.shop->SubmitShopToForum(true);
    QCOMPARE(fixture.rateLimiter->futureCount(), size_t(1));
    QCOMPARE(fixture.networkManager->count(), 0);

    fixture.rateLimiter->resolve(0, readScene("website-stash-index.json"));
    drainEvents();

    // Exactly one forum request: the edit-thread page for the single
    // configured thread, fetched for its CSRF token.
    QCOMPARE(fixture.networkManager->count(), 1);
    QCOMPARE(fixture.networkManager->sent(0).op, QNetworkAccessManager::GetOperation);
    QCOMPARE(fixture.networkManager->sent(0).request.url().toString(),
             QString("https://www.pathofexile.com/forum/edit-thread/") + kThread);

    // And the lock is still held while that submission is in flight.
    fixture.shop->SubmitShopToForum(true);
    QCOMPARE(fixture.rateLimiter->futureCount(), size_t(1));
}

void ShopTest::unreadableItemInTheStashIndexDoesNotStopTheShop()
{
    ShopFixture fixture;
    armForSubmission(fixture);
    publishPricedItem(fixture, "item-a", 1);
    QSignalSpy warnings(fixture.shop.get(), &Shop::UserWarning);

    fixture.shop->SubmitShopToForum();
    fixture.rateLimiter->resolve(0, stashIndexWithUnreadableItem());
    drainEvents();
    QVERIFY2(warnings.isEmpty(), qPrintable(warnings.value(0).value(0).toString()));
    QCOMPARE(fixture.networkManager->count(), 1);
    QString posted;
    completeForumSubmission(fixture, 0, &posted);
    QVERIFY2(posted.contains("location=\"Stash1\""), qPrintable(posted));
}

void ShopTest::copyIgnoresAnUnreadableItemInTheStashIndex()
{
    ShopFixture fixture;
    armForSubmission(fixture);
    publishPricedItem(fixture, "item-a", 1);

    const QStringList pages = copiedPages(fixture, stashIndexWithUnreadableItem().constData(), 0);
    QCOMPARE(pages.size(), 1);
    QVERIFY2(pages.first().contains("location=\"Stash1\""), qPrintable(pages.first()));
}

// A reply cut off inside the part that is not read is still a broken reply.
void ShopTest::truncatedStashIndexStopsTheShop()
{
    ShopFixture fixture;
    armForSubmission(fixture);
    QSignalSpy warnings(fixture.shop.get(), &Shop::UserWarning);
    QByteArray reply(kStashIndexJson);
    reply.chop(1);
    reply += R"(,"items":[{"id":"cut)";

    fixture.shop->SubmitShopToForum(true);
    fixture.rateLimiter->resolve(0, reply);
    drainEvents();
    QCOMPARE(fixture.networkManager->count(), 0);
    QCOMPARE(warnings.count(), 1);
    QVERIFY2(warnings.first().first().toString().contains("could not read your stash tab list"),
             qPrintable(warnings.first().first().toString()));
}

void ShopTest::editPage403RejectsPoeSession()
{
    ShopFixture fixture;
    armForSubmission(fixture);
    fixture.shop->SetAutoUpdate(true);
    QSignalSpy rejected(fixture.shop.get(), &Shop::PoeSessionRejected);

    fixture.shop->SubmitShopToForum(true);
    fixture.rateLimiter->resolve(0, kStashIndexJson);
    drainEvents();
    QCOMPARE(fixture.networkManager->count(), 1);

    fixture.networkManager->sent(0).reply->finish({},
                                                  403,
                                                  QNetworkReply::ContentAccessDenied,
                                                  QByteArray("Content Denied"));
    drainEvents();

    QCOMPARE(rejected.count(), 1);
    QVERIFY(!fixture.shop->auto_update());
    QCOMPARE(fixture.networkManager->count(), 1);
}

void ShopTest::shopPost403RejectsPoeSession()
{
    ShopFixture fixture;
    armForSubmission(fixture);
    fixture.shop->SetAutoUpdate(true);
    QSignalSpy rejected(fixture.shop.get(), &Shop::PoeSessionRejected);

    fixture.shop->SubmitShopToForum(true);
    fixture.rateLimiter->resolve(0, kStashIndexJson);
    drainEvents();
    fixture.networkManager->sent(0).reply->finish({}, 200, QNetworkReply::NoError, editThreadPage());
    fixture.scheduler.AdvanceBy(kEditToPostPause);
    QCOMPARE(fixture.networkManager->count(), 2);

    fixture.networkManager->sent(1).reply->finish({},
                                                  403,
                                                  QNetworkReply::ContentAccessDenied,
                                                  QByteArray("Content Denied"));
    drainEvents();

    QCOMPARE(rejected.count(), 1);
    QVERIFY(!fixture.shop->auto_update());
}

void ShopTest::continuationDoesNotRunAfterShopDestruction()
{
    // The continuation is context-bound to the Shop. Destroying the Shop while
    // its index request is in flight must drop the continuation rather than run
    // a handler against freed memory. Completing the promise afterwards must be
    // safe and must reach nothing.
    ShopFixture fixture;
    armForSubmission(fixture);

    fixture.shop->SubmitShopToForum();
    QCOMPARE(fixture.rateLimiter->futureCount(), size_t(1));

    fixture.shop.reset();
    drainEvents();

    // Completing after destruction is safe, and the handler never runs —
    // proved directly: a continuation that ran would have gone on to fetch
    // the forum edit-thread page, so zero requests is the evidence. (No
    // crash alone would not distinguish "dropped" from "ran and happened
    // not to fault".)
    fixture.rateLimiter->resolve(0, readScene("website-stash-index.json"));
    drainEvents();
    QCOMPARE(fixture.networkManager->count(), 0);
    // The promise did settle, so the test cannot pass by never completing.
    QVERIFY(fixture.rateLimiter->pendingFuture(0).promise == nullptr);
}

// D8: the active job's capture is immutable — a buyout edit made while the job
// is in flight does not reach its rendered output; the edit follows in a later
// submission.
void ShopTest::activeJobUnaffectedByLocalEdits()
{
    ShopFixture fixture;
    armForSubmission(fixture);
    const auto item = publishPricedItem(fixture, "item-a", 1);

    // The job captures the 1-chaos buyout at request time.
    fixture.shop->SubmitShopToForum();

    // A local edit while the job is active: reprice and drop, the
    // MainWindow buyout-edit path.
    fixture.buyoutFixture.manager->Set(*item, makeChaosBuyout(2));
    fixture.shop->DropWaitingCapture();

    fixture.rateLimiter->resolve(0, kStashIndexJson);
    drainEvents();

    // The posted output is the captured state, not the edited state.
    QString posted;
    completeForumSubmission(fixture, 0, &posted);
    QVERIFY2(posted.contains(" 1 chaos"), qPrintable(posted));
    QVERIFY2(!posted.contains(" 2 chaos"), qPrintable(posted));
}

// D8: submission input is captured by value at request time. Submission for
// update N is requested, the stash-index future is held, N+1 streams a delta
// that empties the published state — and the generated shop still reflects N's
// captured input. (Value capture also makes the rebase hazard moot: no shared
// Item object is retained, so a later FinishUpdate rebasing locations in place
// cannot reach the capture.)
void ShopTest::shopSubmissionUsesCapturedSnapshot()
{
    ShopFixture fixture;
    armForSubmission(fixture);
    const auto item = publishPricedItem(fixture, "item-a", 1);

    // Request submission for N: the capture happens now, the index is held.
    fixture.shop->SubmitShopToForum();
    QCOMPARE(fixture.rateLimiter->futureCount(), size_t(1));

    // N+1 streams a delta emptying item-a's fetch source: the published
    // state no longer holds any postable item.
    fixture.itemsManager->OnTabRefreshed(item->location(), {});
    QVERIFY(fixture.itemsManager->items().empty());

    // The index arrives; the job renders its capture, not the published
    // state — the shop still holds the captured item.
    fixture.rateLimiter->resolve(0, kStashIndexJson);
    drainEvents();
    QString posted;
    completeForumSubmission(fixture, 0, &posted);
    QVERIFY2(posted.contains(" 1 chaos"), qPrintable(posted));
    QVERIFY2(posted.contains("linkItem"), qPrintable(posted));
}

// D8: a forced manual request during an item refresh renders its captured
// published state. Deltas deliberately do not advance any input revision, so a
// shortcut through earlier rendered text would post pre-delta text.
void ShopTest::manualSubmissionRendersCapturedPublishedState()
{
    ShopFixture fixture;
    armForSubmission(fixture);
    const auto item_a = publishPricedItem(fixture, "item-a", 1);

    fixture.shop->SubmitShopToForum();
    fixture.rateLimiter->resolve(0, kStashIndexJson);
    drainEvents();
    QString posted;
    completeForumSubmission(fixture, 0, &posted);
    QVERIFY2(posted.contains(" 1 chaos"), qPrintable(posted));

    // A streamed delta replaces the published item with a repriced one.
    auto item_b = std::make_shared<Item>(makeTestItem("item-b"));
    fixture.itemsManager->OnTabRefreshed(item_a->location(), {item_b});
    fixture.buyoutFixture.manager->Set(*item_b, makeChaosBuyout(2));

    // A forced manual submission renders its own capture of the current
    // published state.
    fixture.shop->SubmitShopToForum(true);
    QCOMPARE(fixture.rateLimiter->futureCount(), size_t(2));
    fixture.rateLimiter->resolve(1, kStashIndexJson);
    drainEvents();
    completeForumSubmission(fixture, 2, &posted);
    QVERIFY2(posted.contains(" 2 chaos"), qPrintable(posted));
    QVERIFY2(!posted.contains(" 1 chaos"), qPrintable(posted));
}

// #418: a character's row priced, its guardian's items with prices stored
// on them: the shop links the character's own items, and nothing of the
// guardian's. A guardian's item names the character's own slot at 0,0, so
// each such slot is linked only for the character's own items there. The
// reply is a real one (character-guardian.json), whose guardian names five slots
// the character's own equipment also fills.
void ShopTest::guardianItemsAreNotInTheShop()
{
    ShopFixture fixture;
    armForSubmission(fixture);
    BuyoutManager &manager = *fixture.buyoutFixture.manager;

    const auto character = json::readCharacter(readScene("character-guardian.json"));
    QVERIFY(character && character->guardian && !character->guardian->empty());
    const ItemLocation location(*character);

    const auto stash_item = std::make_shared<Item>(makeTestItem("item-a"));
    Items items{stash_item};
    AppendWireItems(emptyGameData(), *character, location, items);
    fixture.itemsManager->OnItemsRefreshed(items, {stash_item->location(), location}, false);
    QVERIFY(manager.Set(*stash_item, makeChaosBuyout(1)));
    QVERIFY(manager.SetTab(location, makeChaosBuyout(3)));
    int on_guardian = 0;
    for (const auto &item : items) {
        if (!item->location().CanBeListed()) {
            QVERIFY(manager.Set(*item, makeChaosBuyout(5)));
            ++on_guardian;
        }
    }
    QCOMPARE(on_guardian, int(character->guardian->size()));

    fixture.shop->SubmitShopToForum();
    fixture.rateLimiter->resolve(0, kStashIndexJson);
    drainEvents();
    QString pages;
    completeForumSubmission(fixture, 0, &pages);
    QVERIFY2(pages.contains(" 3 chaos"), qPrintable(pages));
    QVERIFY2(!pages.contains(" 5 chaos"), qPrintable(pages));
    for (const poe::Item &item : *character->guardian) {
        const QString slot = QString(R"(location="%1" character="%2" x="0" y="0")")
                                 .arg(*item.inventoryId, character->name);
        // The character's own item in that slot, and the gems socketed in
        // it, which link to the same slot.
        qsizetype own = 0;
        for (const auto &listed : items) {
            if (listed->location().CanBeListed()
                && listed->location().GetForumCode("pc", "league", 0).contains(slot)) {
                ++own;
            }
        }
        QVERIFY(own > 0);
        QVERIFY2(pages.count(slot) == own, qPrintable(slot));
    }
}

// D8: automatic submission fires only on a CLEAN completed refresh delivered
// through the typed terminal event. A failed refresh, a completed-with-skips
// refresh, or auto-update disabled all submit nothing; a clean completion with
// auto-update on starts the submission (observable as the legacy stash-index
// fetch).
void ShopTest::shopSubmitsOnlyOnCleanCompletion()
{
    ShopFixture fixture;
    armForSubmission(fixture);
    fixture.shop->SetAutoUpdate(true);

    // A failed refresh never auto-posts.
    RateLimit::FetchError network_error;
    network_error.kind = RateLimit::FetchError::Kind::Network;
    fixture.shop->OnRefreshFinished(RefreshOutcome{FailedRefresh{network_error}});
    drainEvents();
    QCOMPARE(fixture.rateLimiter->futureCount(), size_t(0));

    // A completed-with-skips refresh never auto-posts: the skipped tabs'
    // published contents are stale and must not reach the forum as fresh.
    RateLimit::FetchError parse_error;
    parse_error.kind = RateLimit::FetchError::Kind::Parse;
    CompletedRefresh with_skips;
    with_skips.skipped.push_back(
        SkippedSource{FetchSourceKey{ItemLocationType::STASH, "stash00001"}, parse_error});
    fixture.shop->OnRefreshFinished(RefreshOutcome{with_skips});
    drainEvents();
    QCOMPARE(fixture.rateLimiter->futureCount(), size_t(0));

    // Auto-update off: even a clean completion submits nothing.
    fixture.shop->SetAutoUpdate(false);
    fixture.shop->OnRefreshFinished(RefreshOutcome{CompletedRefresh{}});
    drainEvents();
    QCOMPARE(fixture.rateLimiter->futureCount(), size_t(0));

    // A clean completion with auto-update on submits: the stash-index
    // fetch goes out.
    fixture.shop->SetAutoUpdate(true);
    fixture.shop->OnRefreshFinished(RefreshOutcome{CompletedRefresh{}});
    drainEvents();
    QCOMPARE(fixture.rateLimiter->futureCount(), size_t(1));
    QCOMPARE(fixture.rateLimiter->pendingFuture(0).endpoint,
             QString("https://www.pathofexile.com/character-window/get-stash-items"));
}

// D8: a clean refresh completing while a job is active becomes the waiting
// eligible capture; the active job's SUCCESS drains it, and the drained
// submission posts the newer captured state.
void ShopTest::newestCleanSnapshotSubmitsAfterActive()
{
    ShopFixture fixture;
    armForSubmission(fixture);
    fixture.shop->SetAutoUpdate(true);
    const auto item = publishPricedItem(fixture, "item-a", 1);

    // Clean refresh 1: the automatic job goes active (index fetch out).
    fixture.shop->OnRefreshFinished(RefreshOutcome{CompletedRefresh{}});
    QCOMPARE(fixture.rateLimiter->futureCount(), size_t(1));

    // The published state changes; clean refresh 2 completes while the job
    // is active: captured NOW, held as the waiting capture — no second
    // index fetch yet.
    fixture.buyoutFixture.manager->Set(*item, makeChaosBuyout(2));
    fixture.shop->OnRefreshFinished(RefreshOutcome{CompletedRefresh{}});
    QCOMPARE(fixture.rateLimiter->futureCount(), size_t(1));

    // The active job runs to a successful completion on its own capture.
    fixture.rateLimiter->resolve(0, kStashIndexJson);
    drainEvents();
    QString posted;
    completeForumSubmission(fixture, 0, &posted);
    QVERIFY2(posted.contains(" 1 chaos"), qPrintable(posted));

    // Success drains the waiting capture: a second index fetch goes out,
    // and the drained job posts the NEWER captured state.
    QCOMPARE(fixture.rateLimiter->futureCount(), size_t(2));
    fixture.rateLimiter->resolve(1, kStashIndexJson);
    drainEvents();
    completeForumSubmission(fixture, 2, &posted);
    QVERIFY2(posted.contains(" 2 chaos"), qPrintable(posted));
    QCOMPARE(fixture.rateLimiter->futureCount(), size_t(2)); // nothing else waits
}

// D8: intermediate clean snapshots coalesce — the newest clean capture replaces
// the waiting one, and after the active job completes, exactly ONE drained
// submission posts the newest state.
void ShopTest::automaticSubmissionCoalescesLatestEligible()
{
    ShopFixture fixture;
    armForSubmission(fixture);
    fixture.shop->SetAutoUpdate(true);
    const auto item = publishPricedItem(fixture, "item-a", 1);

    fixture.shop->OnRefreshFinished(RefreshOutcome{CompletedRefresh{}});
    QCOMPARE(fixture.rateLimiter->futureCount(), size_t(1));

    // Two more clean refreshes while the job is active: the second replaces
    // the first as the single waiting capture.
    fixture.buyoutFixture.manager->Set(*item, makeChaosBuyout(2));
    fixture.shop->OnRefreshFinished(RefreshOutcome{CompletedRefresh{}});
    fixture.buyoutFixture.manager->Set(*item, makeChaosBuyout(3));
    fixture.shop->OnRefreshFinished(RefreshOutcome{CompletedRefresh{}});
    QCOMPARE(fixture.rateLimiter->futureCount(), size_t(1));

    fixture.rateLimiter->resolve(0, kStashIndexJson);
    drainEvents();
    completeForumSubmission(fixture, 0);

    // Exactly one drained job, rendering the NEWEST capture; the
    // intermediate clean snapshot is never posted.
    QCOMPARE(fixture.rateLimiter->futureCount(), size_t(2));
    fixture.rateLimiter->resolve(1, kStashIndexJson);
    drainEvents();
    QString posted;
    completeForumSubmission(fixture, 2, &posted);
    QVERIFY2(posted.contains(" 3 chaos"), qPrintable(posted));
    QVERIFY2(!posted.contains(" 2 chaos"), qPrintable(posted));
    QCOMPARE(fixture.rateLimiter->futureCount(), size_t(2));
}

// D8: a terminal submission failure drains nothing and discards the waiting
// capture — automatic convergence halts until the next clean refresh or a
// manual request, which recaptures fresh state.
void ShopTest::failedSubmissionDoesNotDrainPendingAutomatic()
{
    ShopFixture fixture;
    armForSubmission(fixture);
    fixture.shop->SetAutoUpdate(true);
    const auto item = publishPricedItem(fixture, "item-a", 1);

    fixture.shop->OnRefreshFinished(RefreshOutcome{CompletedRefresh{}});
    fixture.buyoutFixture.manager->Set(*item, makeChaosBuyout(2));
    fixture.shop->OnRefreshFinished(RefreshOutcome{CompletedRefresh{}});
    QCOMPARE(fixture.rateLimiter->futureCount(), size_t(1));

    // The active job fails at its index fetch: no drain, nothing sent to
    // the forum, the waiting capture discarded.
    fixture.rateLimiter->reject(0, RateLimit::FetchError::Kind::Http, "HTTP status 503");
    drainEvents();
    QCOMPARE(fixture.rateLimiter->futureCount(), size_t(1));
    QCOMPARE(fixture.networkManager->count(), 0);

    // A manual request afterwards starts fresh — it recaptures the latest
    // published state rather than draining a stale snapshot.
    fixture.shop->SubmitShopToForum();
    QCOMPARE(fixture.rateLimiter->futureCount(), size_t(2));
    fixture.rateLimiter->resolve(1, kStashIndexJson);
    drainEvents();
    QString posted;
    completeForumSubmission(fixture, 0, &posted);
    QVERIFY2(posted.contains(" 2 chaos"), qPrintable(posted));
}

// D8: disabling shop auto-update drops the waiting automatic capture; the
// active job finishes normally but no new automatic job may start after the
// user turned automation off.
void ShopTest::disablingAutoUpdateDropsWaitingCapture()
{
    ShopFixture fixture;
    armForSubmission(fixture);
    fixture.shop->SetAutoUpdate(true);
    const auto item = publishPricedItem(fixture, "item-a", 1);

    fixture.shop->OnRefreshFinished(RefreshOutcome{CompletedRefresh{}});
    fixture.buyoutFixture.manager->Set(*item, makeChaosBuyout(2));
    fixture.shop->OnRefreshFinished(RefreshOutcome{CompletedRefresh{}});
    QCOMPARE(fixture.rateLimiter->futureCount(), size_t(1));

    fixture.shop->SetAutoUpdate(false);

    fixture.rateLimiter->resolve(0, kStashIndexJson);
    drainEvents();
    completeForumSubmission(fixture, 0);
    QCOMPARE(fixture.rateLimiter->futureCount(), size_t(1)); // no drain
}

// D8: a completed-with-skips or failed refresh arriving before the waiting
// clean capture drains does not invalidate it — the gate's invariant is
// cleanliness, not recency.
void ShopTest::skippedRefreshDoesNotInvalidateWaitingCapture()
{
    ShopFixture fixture;
    armForSubmission(fixture);
    fixture.shop->SetAutoUpdate(true);
    const auto item = publishPricedItem(fixture, "item-a", 1);

    fixture.shop->OnRefreshFinished(RefreshOutcome{CompletedRefresh{}});
    fixture.buyoutFixture.manager->Set(*item, makeChaosBuyout(2));
    fixture.shop->OnRefreshFinished(RefreshOutcome{CompletedRefresh{}});
    QCOMPARE(fixture.rateLimiter->futureCount(), size_t(1));

    // A completed-with-skips refresh arrives, then a failed one. Neither
    // invalidates the waiting clean capture.
    RateLimit::FetchError parse_error;
    parse_error.kind = RateLimit::FetchError::Kind::Parse;
    CompletedRefresh with_skips;
    with_skips.skipped.push_back(
        SkippedSource{FetchSourceKey{ItemLocationType::STASH, "stash00001"}, parse_error});
    fixture.shop->OnRefreshFinished(RefreshOutcome{with_skips});
    RateLimit::FetchError network_error;
    network_error.kind = RateLimit::FetchError::Kind::Network;
    fixture.shop->OnRefreshFinished(RefreshOutcome{FailedRefresh{network_error}});
    QCOMPARE(fixture.rateLimiter->futureCount(), size_t(1));

    // The active job succeeds: the kept capture drains.
    fixture.rateLimiter->resolve(0, kStashIndexJson);
    drainEvents();
    completeForumSubmission(fixture, 0);
    QCOMPARE(fixture.rateLimiter->futureCount(), size_t(2));
    fixture.rateLimiter->resolve(1, kStashIndexJson);
    drainEvents();
    QString posted;
    completeForumSubmission(fixture, 2, &posted);
    QVERIFY2(posted.contains(" 2 chaos"), qPrintable(posted));
}

// D8: an output-affecting local edit (DropWaitingCapture) drops the waiting
// automatic capture; the active job's immutable capture is deliberately
// unaffected and posts as captured.
void ShopTest::expireDropsWaitingCapture()
{
    ShopFixture fixture;
    armForSubmission(fixture);
    fixture.shop->SetAutoUpdate(true);
    const auto item = publishPricedItem(fixture, "item-a", 1);

    fixture.shop->OnRefreshFinished(RefreshOutcome{CompletedRefresh{}});
    fixture.buyoutFixture.manager->Set(*item, makeChaosBuyout(2));
    fixture.shop->OnRefreshFinished(RefreshOutcome{CompletedRefresh{}});
    QCOMPARE(fixture.rateLimiter->futureCount(), size_t(1));

    // The user edits an output-affecting input: the waiting capture is
    // dropped — draining it after the edit would post pre-edit data.
    fixture.shop->DropWaitingCapture();

    // The active job is unaffected: it renders and posts its own capture.
    fixture.rateLimiter->resolve(0, kStashIndexJson);
    drainEvents();
    QString posted;
    completeForumSubmission(fixture, 0, &posted);
    QVERIFY2(posted.contains(" 1 chaos"), qPrintable(posted));
    QCOMPARE(fixture.rateLimiter->futureCount(), size_t(1)); // no drain
}

namespace {

    // Two priced items in one tab and one thread, with a template padded so
    // that the shop renders two pages.
    void armTwoPageShop(ShopFixture &fixture)
    {
        armForSubmission(fixture);
        QVERIFY(fixture.buyoutFixture.leagueSettings->setShopHash("previous-hash"));

        // Two priced items in one tab, and a template padded so that one item
        // fits a 50000-character post and two do not: two pages.
        const ItemLocation tab = makeTestStashLocation();
        const QByteArray json_a = R"({"verified": false, "w": 1, "h": 1,
            "icon": "https://web.poecdn.com/image/test.png", "id": "page-a", "name": "",
            "typeLine": "Iron Ring", "baseType": "Iron Ring", "identified": true, "ilvl": 1,
            "x": 0, "y": 0})";
        QByteArray json_b = json_a;
        json_b.replace("page-a", "page-b").replace(R"("x": 0)", R"("x": 1)");
        const auto item_a = std::make_shared<Item>(makeTestItem(json_a.constData(), tab));
        const auto item_b = std::make_shared<Item>(makeTestItem(json_b.constData(), tab));
        fixture.itemsManager->OnItemsRefreshed({item_a, item_b}, {tab}, false);
        fixture.buyoutFixture.manager->Set(*item_a, makeChaosBuyout(1));
        fixture.buyoutFixture.manager->Set(*item_b, makeChaosBuyout(1));

        const qsizetype item_length = tab.GetForumCode("pc", "Standard", 0).size();
        const qsizetype header_length = QStringLiteral(R"([spoiler=" ~b/o 1 chaos"])").size();
        const qsizetype overhead = 19 + QStringLiteral("[/spoiler]").size();
        const qsizetype padding = 50000 - overhead - header_length - item_length - item_length / 2
                                  - QStringLiteral("[items]").size();
        fixture.shop->SetShopTemplate("[items]" + QString(padding, 'x'));
    }

} // namespace

// #253: a shop that renders more pages than there are threads posts the
// pages that fit and tells the user how many more threads are needed. The
// hash is saved as usual, so unchanged pages are not posted again, and the
// warning is raised before the unchanged-hash exit so a standing shortfall
// is still reported.
void ShopTest::morePagesThanThreadsWarnsWithoutReposting()
{
    ShopFixture fixture;
    armTwoPageShop(fixture);

    const QStringList pages = copiedPages(fixture, kStashIndexJson, 0);
    QCOMPARE(pages.size(), 2);

    QSignalSpy warnings(fixture.shop.get(), &Shop::UserWarning);
    fixture.shop->SubmitShopToForum();
    fixture.rateLimiter->resolve(1, kStashIndexJson);
    drainEvents();

    // The one thread receives page one. Read the POST body before its reply
    // finishes and is released.
    fixture.networkManager->sent(0).reply->finish({}, 200, QNetworkReply::NoError, editThreadPage());
    fixture.scheduler.AdvanceBy(kEditToPostPause);
    QCOMPARE(fixture.networkManager->count(), 2);
    QCOMPARE(fixture.networkManager->sent(1).request.url().toString(),
             QString("https://www.pathofexile.com/forum/edit-thread/") + kThread);
    QCOMPARE(postedForm(fixture.networkManager->sent(1)).value("content"), pages.first());
    fixture.networkManager->sent(1).reply->finish({}, 200, QNetworkReply::NoError, afterEditPage());
    drainEvents();

    // Nothing else was sent and the user was told. The hash is saved as for
    // any completed post, so unchanged pages are not posted again.
    QCOMPARE(fixture.networkManager->count(), 2);
    QCOMPARE(warnings.count(), 1);
    QVERIFY(warnings.first().first().toString().contains("1 more"));
    QVERIFY(fixture.buyoutFixture.data->Get("shop_hash") != QString("previous-hash"));

    // A second manual submission of the same shop posts nothing, but the
    // shortfall is still there, so the user is told again.
    fixture.shop->SubmitShopToForum();
    fixture.rateLimiter->resolve(2, kStashIndexJson);
    drainEvents();
    QCOMPARE(fixture.networkManager->count(), 2);
    QCOMPARE(warnings.count(), 2);
}

// #253: an automatic submission warns about a standing shortfall once per
// session, however many clean refreshes follow.
void ShopTest::automaticShortfallWarnsOncePerSession()
{
    ShopFixture fixture;
    armTwoPageShop(fixture);
    fixture.shop->SetAutoUpdate(true);

    QSignalSpy warnings(fixture.shop.get(), &Shop::UserWarning);
    fixture.shop->OnRefreshFinished(RefreshOutcome{CompletedRefresh{}});
    fixture.rateLimiter->resolve(0, kStashIndexJson);
    drainEvents();
    fixture.networkManager->sent(0).reply->finish({}, 200, QNetworkReply::NoError, editThreadPage());
    fixture.scheduler.AdvanceBy(kEditToPostPause);
    QCOMPARE(fixture.networkManager->count(), 2);
    fixture.networkManager->sent(1).reply->finish({}, 200, QNetworkReply::NoError, afterEditPage());
    drainEvents();
    QCOMPARE(warnings.count(), 1);

    // Later clean refreshes with the same shop post nothing and stay quiet.
    for (size_t i = 1; i < 3; ++i) {
        fixture.shop->OnRefreshFinished(RefreshOutcome{CompletedRefresh{}});
        drainEvents();
        fixture.rateLimiter->resolve(i, kStashIndexJson);
        drainEvents();
    }
    QCOMPARE(fixture.networkManager->count(), 2);
    QCOMPARE(warnings.count(), 1);
}

// #250: when the buyout store could not be read, the manager holds no
// prices, and a clean refresh with auto-update on would overwrite every
// forum thread with "Empty". Neither path may post; the user is told —
// once per session for the automatic path, every time for the manual one.
void ShopTest::unloadedBuyoutsBlockSubmission()
{
    ShopFixture fixture;
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    createStoreWithoutItemBuyouts(QDir(dir.path()));

    StoreBackedShop backed(fixture, QDir(dir.path()));
    QVERIFY(!backed.buyouts.BuyoutsLoaded());

    armStoreBackedShop(fixture, backed);
    backed.shop.SetAutoUpdate(true);
    QVERIFY(fixture.buyoutFixture.leagueSettings->setShopHash("previous-hash"));
    const auto item = std::make_shared<Item>(makeTestItem("item-250"));
    backed.items.OnItemsRefreshed({item}, {item->location()}, false);

    QSignalSpy warnings(&backed.shop, &Shop::UserWarning);
    for (int i = 0; i < 2; ++i) {
        backed.shop.OnRefreshFinished(RefreshOutcome{CompletedRefresh{}});
        drainEvents();
        if (fixture.rateLimiter->futureCount() > size_t(i)) {
            fixture.rateLimiter->resolve(i, kStashIndexJson);
            drainEvents();
        }
    }
    QCOMPARE(fixture.networkManager->count(), 0);
    QCOMPARE(fixture.rateLimiter->futureCount(), size_t(0));
    QCOMPARE(warnings.count(), 1);
    QVERIFY(warnings.first().first().toString().contains("not updated"));

    backed.shop.SubmitShopToForum(true);
    backed.shop.SubmitShopToForum(true);
    drainEvents();
    QCOMPARE(fixture.rateLimiter->futureCount(), size_t(0));
    QCOMPARE(fixture.networkManager->count(), 0);
    QCOMPARE(warnings.count(), 3);
    QCOMPARE(fixture.buyoutFixture.data->Get("shop_hash"), QString("previous-hash"));
}

// A healthy store with no prices is loaded, and an empty shop still posts
// "Empty": that is what the user asked for when they hold no priced items.
void ShopTest::healthyEmptyStoreStillPostsEmpty()
{
    ShopFixture fixture;
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    StoreBackedShop backed(fixture, QDir(dir.path()));
    QVERIFY(backed.buyouts.BuyoutsLoaded());

    armStoreBackedShop(fixture, backed);
    QSignalSpy warnings(&backed.shop, &Shop::UserWarning);
    backed.shop.SubmitShopToForum();
    QCOMPARE(fixture.rateLimiter->futureCount(), size_t(1));
    fixture.rateLimiter->resolve(0, kStashIndexJson);
    drainEvents();

    QCOMPARE(fixture.networkManager->count(), 1);
    fixture.networkManager->sent(0).reply->finish({}, 200, QNetworkReply::NoError, editThreadPage());
    fixture.scheduler.AdvanceBy(kEditToPostPause);
    QCOMPARE(fixture.networkManager->count(), 2);
    QCOMPARE(postedForm(fixture.networkManager->sent(1)).value("content"), QString("Empty"));
    QCOMPARE(warnings.count(), 0);
}

// A reply that is not saved is never logged, and neither is its form's
// security token. The first reply is the captured edit page, token and
// all, as a POST's answer; the second is the same with a message the shop
// has not seen, in the place the forum puts its messages.
void ShopTest::forumErrorReplyIsNotLogged_data()
{
    QTest::addColumn<QByteArray>("reply");

    QTest::newRow("the edit form again") << editThreadPage();

    QByteArray with_message = editThreadPage();
    const QByteArray textarea_end = "</textarea>";
    with_message.replace(textarea_end,
                         textarea_end + "<ul><li>Something the shop does not know.</li></ul>");
    QTest::newRow("the edit form with a message") << with_message;
}

void ShopTest::forumErrorReplyIsNotLogged()
{
    QFETCH(QByteArray, reply);

    ShopFixture fixture;
    armForSubmission(fixture);
    LogCapture log;

    fixture.shop->SubmitShopToForum(true);
    fixture.rateLimiter->resolve(0, kStashIndexJson);
    drainEvents();
    fixture.networkManager->sent(0).reply->finish({}, 200, QNetworkReply::NoError, editThreadPage());
    fixture.scheduler.AdvanceBy(kEditToPostPause);
    QCOMPARE(fixture.networkManager->count(), 2);
    fixture.networkManager->sent(1).reply->finish({}, 200, QNetworkReply::NoError, reply);
    drainEvents();

    const QString logged = log.text();
    QVERIFY(reply.contains(kEditPageHash));
    QVERIFY2(!logged.contains(kEditPageHash), qPrintable(logged));
    QVERIFY2(!logged.contains("<form"), qPrintable(logged));
}

// The forum decodes the POST body as a form: a '+' the encoder leaves
// alone arrives as a space, and a "%41" it leaves alone arrives as "A".
// The title comes from the edit page, HTML-escaped as the page carries it.
void ShopTest::formValuesArePercentEncoded()
{
    ShopFixture fixture;
    armForSubmission(fixture);
    publishPricedItem(fixture, "item-a", 1);
    fixture.shop->SetShopTemplate("é [items] ñ [items] +1 & 50% %41 é");

    fixture.shop->SubmitShopToForum(true);
    fixture.rateLimiter->resolve(0, kStashIndexJson);
    drainEvents();
    QByteArray edit_page = editThreadPage();
    QVERIFY(edit_page.contains(kEditPageTitleAttribute));
    edit_page.replace(kEditPageTitleAttribute,
                      "value=\"WTS&#x20;é&#x20;+1&#x20;gems&#x20;&amp;&#x20;50%&#x20;off\"");
    fixture.networkManager->sent(0).reply->finish({}, 200, QNetworkReply::NoError, edit_page);
    fixture.scheduler.AdvanceBy(kEditToPostPause);
    QCOMPARE(fixture.networkManager->count(), 2);

    const auto form = postedForm(fixture.networkManager->sent(1));
    QVERIFY(form.value("content").startsWith("é [spoiler][spoiler="));
    QVERIFY(form.value("content").contains("[/spoiler][/spoiler] ñ [spoiler][spoiler="));
    QVERIFY(form.value("content").endsWith("[/spoiler][/spoiler] +1 & 50% %41 é"));
    QCOMPARE(form.value("title"), QString("WTS é +1 gems & 50% off"));
    QCOMPARE(form.value("hash"), QString(kEditPageHash));
    QCOMPARE(form.value("notify_owner"), QString("0"));
    QCOMPARE(form.value("post_submit"), QString("Submit"));
    // The bytes themselves: the order of the fields, and a space as %20.
    const QByteArray body = postedBody(fixture.networkManager->sent(1));
    QVERIFY2(body.startsWith("title=WTS%20%C3%A9%20%2B1%20gems%20%26%2050%25%20off"
                             "&content=%C3%A9%20%5Bspoiler%5D%5Bspoiler%3D"),
             body.constData());
    QVERIFY2(body.endsWith("%5B%2Fspoiler%5D%5B%2Fspoiler%5D%20%2B1%20%26%2050%25%20%2541%20%C3%A9"
                           "&notify_owner=0&hash="
                           + QByteArray(kEditPageHash) + "&post_submit=Submit"),
             body.constData());
    // #359: every field posted is a control the captured edit page names.
    // The button is `post_submit`; the form has no control called `submit`.
    for (const QString &name : form.keys()) {
        const QByteArray control = "name=\"" + name.toUtf8() + "\"";
        QVERIFY2(editThreadPage().contains(control), control.constData());
    }
}

// Clean refreshes with automatic updates on and a precondition missing:
// each missing precondition is reported once, however many refreshes
// follow; a manual request is told every time.
void ShopTest::automaticRefusalWarnsOncePerReason()
{
    ShopFixture fixture;
    fixture.settings->setValue("session_id", "fake-poesessid");
    fixture.shop->SetAutoUpdate(true);
    QSignalSpy warnings(fixture.shop.get(), &Shop::UserWarning);

    // No threads.
    for (int i = 0; i < 2; ++i) {
        fixture.shop->OnRefreshFinished(RefreshOutcome{CompletedRefresh{}});
        drainEvents();
    }
    QCOMPARE(warnings.count(), 1);
    QVERIFY(warnings.last().first().toString().contains("No forum threads"));

    // Threads, but no POESESSID: a different reason, reported once.
    fixture.shop->SetThread({kThread});
    fixture.settings->remove("session_id");
    for (int i = 0; i < 2; ++i) {
        fixture.shop->OnRefreshFinished(RefreshOutcome{CompletedRefresh{}});
        drainEvents();
    }
    QCOMPARE(warnings.count(), 2);
    QVERIFY(warnings.last().first().toString().contains("POESESSID"));

    // The user asked: told again.
    fixture.shop->SubmitShopToForum(true);
    QCOMPARE(warnings.count(), 3);
    QCOMPARE(fixture.rateLimiter->futureCount(), size_t(0));
}

void ShopTest::manualRequestWhileUpdatingTellsTheUser()
{
    ShopFixture fixture;
    armForSubmission(fixture);
    QSignalSpy warnings(fixture.shop.get(), &Shop::UserWarning);

    fixture.shop->SubmitShopToForum(true);
    QCOMPARE(fixture.rateLimiter->futureCount(), size_t(1));
    QCOMPARE(warnings.count(), 0);

    // A second request while the first is still running is refused, and
    // the user hears why.
    fixture.shop->SubmitShopToForum(true);
    QCOMPARE(fixture.rateLimiter->futureCount(), size_t(1));
    QCOMPARE(warnings.count(), 1);
    QVERIFY(warnings.first().first().toString().contains("already"));
}

void ShopTest::templateWithoutItemsWarnsWhenSet()
{
    ShopFixture fixture;
    QSignalSpy warnings(fixture.shop.get(), &Shop::UserWarning);

    fixture.shop->SetShopTemplate("WTS, message me in game");
    QCOMPARE(warnings.count(), 1);
    QVERIFY(warnings.last().first().toString().contains("[items]"));
    // The template is the user's and is kept as typed.
    QCOMPARE(fixture.shop->shop_template(), QString("WTS, message me in game"));

    fixture.shop->SetShopTemplate("WTS [items] message me in game");
    QCOMPARE(warnings.count(), 1);
}

void ShopTest::templateWithoutItemsWarnsWhenPosted()
{
    ShopFixture fixture;
    armForSubmission(fixture);
    publishPricedItem(fixture, "item-a", 1);
    fixture.shop->SetShopTemplate("WTS, message me in game");
    QSignalSpy warnings(fixture.shop.get(), &Shop::UserWarning);

    // The user asks: told, and the post goes out as the template says.
    QString posted;
    fixture.shop->SubmitShopToForum(true);
    QCOMPARE(warnings.count(), 1);
    QVERIFY(warnings.last().first().toString().contains("[items]"));
    fixture.rateLimiter->resolve(0, kStashIndexJson);
    drainEvents();
    completeForumSubmission(fixture, 0, &posted);
    QCOMPARE(posted, QString("WTS, message me in game"));

    // Two automatic updates: told once.
    fixture.shop->SetAutoUpdate(true);
    for (int i = 0; i < 2; ++i) {
        fixture.shop->OnRefreshFinished(RefreshOutcome{CompletedRefresh{}});
        fixture.rateLimiter->resolve(1 + i, kStashIndexJson);
        drainEvents();
    }
    QCOMPARE(warnings.count(), 2);

    // The user asks again: told again.
    fixture.shop->SubmitShopToForum(true);
    QCOMPARE(warnings.count(), 3);
}

void ShopTest::rejectedSessionReportsAutoUpdateOff()
{
    ShopFixture fixture;
    armForSubmission(fixture);
    QSignalSpy changes(fixture.shop.get(), &Shop::AutoUpdateChanged);
    fixture.shop->SetAutoUpdate(true);
    QCOMPARE(changes.count(), 1);
    QCOMPARE(changes.last().first().toBool(), true);

    fixture.shop->SubmitShopToForum();
    fixture.rateLimiter->reject(0, RateLimit::FetchError::Kind::Http, "HTTP status 403", 403);
    drainEvents();

    QVERIFY(!fixture.shop->auto_update());
    QCOMPARE(changes.count(), 2);
    QCOMPARE(changes.last().first().toBool(), false);
}

// The window's own network stack is real, so nothing here may submit: the
// setting is changed directly, as the rejection path above changes it.
void ShopTest::autoUpdateMenuFollowsTheSetting()
{
    // MainWindow's log panel attaches through the "main" logger's sink hub
    // (F42), as in tst_mainwindow.
    auto hub = std::make_shared<spdlog::sinks::dist_sink_mt>();
    auto main_logger = std::make_shared<spdlog::logger>("main");
    main_logger->sinks().push_back(hub);
    spdlog::register_logger(main_logger);
    const auto drop_main = qScopeGuard([] { spdlog::drop("main"); });

    {
        MainWindowFixture fixture;
        auto *action = fixture.window->findChild<QAction *>("actionSetAutomaticallyShopUpdate");
        QVERIFY(action);
        QVERIFY(!action->isChecked());

        action->trigger();
        QVERIFY(action->isChecked());
        QVERIFY(fixture.shop->auto_update());

        fixture.shop->SetAutoUpdate(false);
        QVERIFY(!action->isChecked());

        fixture.shop->SetAutoUpdate(true);
        QVERIFY(action->isChecked());
    }
}

namespace {

    // The legacy stash index as the website sends it (T24: `n`, `i`, `id`):
    // the second tab is the fourth the website lists, so its items link as
    // Stash4. A third tab, "stash00003", is deliberately absent.
    constexpr const char *kGoldenIndexJson = R"({"tabs":[{"n":"Test Tab","i":0,"id":"stash00001"},)"
                                             R"({"n":"Second Tab","i":3,"id":"stash00002"}]})";

    // An item at (x, 0) in `loc`. A stash item's inventoryId is "Stash1"
    // whatever its tab (T13); a character item's is its slot.
    std::shared_ptr<Item> makeShopItem(const char *id,
                                       const ItemLocation &loc,
                                       int x,
                                       const char *inventory_id = "Stash1")
    {
        const QByteArray json = QString(R"({"verified": false, "w": 1, "h": 1,
            "icon": "https://web.poecdn.com/image/test.png", "id": "%1", "name": "",
            "typeLine": "Iron Ring", "baseType": "Iron Ring", "identified": true,
            "ilvl": 1, "x": %2, "y": 0, "inventoryId": "%3"})")
                                    .arg(id)
                                    .arg(x)
                                    .arg(inventory_id)
                                    .toUtf8();
        return std::make_shared<Item>(makeTestItem(json.constData(), loc));
    }

    Buyout makeBuyout(double value,
                      Buyout::BuyoutType type,
                      CurrencyType currency = CurrencyType::CURRENCY_CHAOS_ORB,
                      Buyout::BuyoutSource source = Buyout::BUYOUT_SOURCE_MANUAL)
    {
        Buyout buyout(value, type, currency, QDateTime::fromSecsSinceEpoch(1));
        buyout.source = source;
        return buyout;
    }

    // Publish the items with their buyouts, copy the shop, answer the
    // index, and return the pages copied.
    QStringList renderedPages(ShopFixture &fixture,
                              const std::vector<std::pair<std::shared_ptr<Item>, Buyout>> &priced,
                              const std::vector<ItemLocation> &tabs)
    {
        armForSubmission(fixture);
        Items items;
        for (const auto &[item, buyout] : priced) {
            items.push_back(item);
        }
        fixture.itemsManager->OnItemsRefreshed(items, tabs, false);
        for (const auto &[item, buyout] : priced) {
            fixture.buyoutFixture.manager->Set(*item, buyout);
        }
        return copiedPages(fixture, kGoldenIndexJson, 0);
    }

    // Every expected page below has T22's shape: each price spoiler is
    // closed, the last one too, and then the page spoiler, so a page ends
    // with two "[/spoiler]". A title has one space between its words (#359).
    QString stashLink(int stash_number, int x)
    {
        return QString(R"([linkItem location="Stash%1" league="Standard" x="%2" y="0" realm="pc"])")
            .arg(stash_number)
            .arg(x);
    }

} // namespace

// The API lists a folder and numbers it, the website does not (T24). So past
// the folder a link's number is the API's index, not the index plus one. The
// tab list is the website's; the folder's place is this test's, as the API's
// list of the same league was not captured.
void ShopTest::tabsAfterAFolderAreLinkedByTheWebsitesNumbers()
{
    const QByteArray scene = readScene("website-stash-index.json");
    const QJsonArray listed = QJsonDocument::fromJson(scene).object()["tabs"].toArray();
    // A tab as the API names it, by the first ten characters of its id.
    const auto apiTab = [&listed](int place, unsigned api_index) {
        const QJsonObject tab = listed[place].toObject();
        return makeTestStashLocation(tab["id"].toString().first(10), tab["n"].toString(), api_index);
    };
    poe::StashTab folder;
    folder.id = "f01de70001";
    folder.name = "Folder";
    folder.type = "Folder";
    folder.index = 1;
    const ItemLocation before = apiTab(0, 0);
    const ItemLocation after = apiTab(1, 2);
    const ItemLocation last = apiTab(47, 48);
    const Items items{makeShopItem("a", before, 0),
                      makeShopItem("b", after, 1),
                      makeShopItem("c", last, 2)};

    ShopFixture fixture;
    armForSubmission(fixture);
    fixture.itemsManager->OnItemsRefreshed(items,
                                           {before, ItemLocation(folder), after, last},
                                           false);
    for (const auto &item : items) {
        fixture.buyoutFixture.manager->Set(*item, makeChaosBuyout(1));
    }

    fixture.shop->SubmitShopToForum();
    fixture.rateLimiter->resolve(0, scene);
    drainEvents();
    QString posted;
    completeForumSubmission(fixture, 0, &posted);
    QCOMPARE(posted,
             R"([spoiler][spoiler=" ~b/o 1 chaos"])" + stashLink(1, 0) + stashLink(2, 1)
                 + stashLink(48, 2) + "[/spoiler][/spoiler]");
}

void ShopTest::renderOnePage()
{
    ShopFixture fixture;
    const ItemLocation tab = makeTestStashLocation();
    const QStringList pages = renderedPages(fixture,
                                            {{makeShopItem("one", tab, 0),
                                              makeBuyout(1, Buyout::BUYOUT_TYPE_BUYOUT)}},
                                            {tab});
    QCOMPARE(pages,
             QStringList{R"([spoiler][spoiler=" ~b/o 1 chaos"])" + stashLink(1, 0)
                         + "[/spoiler][/spoiler]"});
}

// T23: a post holds at most 50,000 characters. The template is padded so
// that one item fits a page and two do not.
void ShopTest::renderTwoPagesAtThePostLimit()
{
    ShopFixture fixture;
    armTwoPageShop(fixture);
    const QStringList pages = copiedPages(fixture, kStashIndexJson, 0);

    const QString padding = fixture.shop->shop_template().mid(QStringLiteral("[items]").size());
    const QString head = R"([spoiler][spoiler=" ~b/o 1 chaos"])";
    // Every page closes its price spoiler, the one cut at the limit and the
    // last one alike.
    const QStringList expected{head + stashLink(1, 0) + "[/spoiler][/spoiler]" + padding,
                               head + stashLink(1, 1) + "[/spoiler][/spoiler]" + padding};
    QCOMPARE(pages, expected);
    for (const QString &page : expected) {
        QVERIFY(page.size() <= 50000);
    }
}

// One spoiler per price, ordered by buyout type, then currency, then value;
// items with the same price share a spoiler. A no-price item sits under an
// empty title (T21).
void ShopTest::renderGroupsMixedBuyouts()
{
    ShopFixture fixture;
    const ItemLocation tab = makeTestStashLocation();
    const QStringList pages = renderedPages(
        fixture,
        {{makeShopItem("two-chaos", tab, 0), makeBuyout(2, Buyout::BUYOUT_TYPE_BUYOUT)},
         {makeShopItem("one-chaos", tab, 1), makeBuyout(1, Buyout::BUYOUT_TYPE_BUYOUT)},
         {makeShopItem("fixed", tab, 2), makeBuyout(1, Buyout::BUYOUT_TYPE_FIXED)},
         {makeShopItem("divine", tab, 3),
          makeBuyout(1.5, Buyout::BUYOUT_TYPE_BUYOUT, CurrencyType::CURRENCY_DIVINE_ORB)},
         {makeShopItem("no-price", tab, 4), makeBuyout(0, Buyout::BUYOUT_TYPE_NO_PRICE)},
         {makeShopItem("one-chaos-too", tab, 5), makeBuyout(1, Buyout::BUYOUT_TYPE_BUYOUT)},
         {makeShopItem("offer", tab, 6), makeBuyout(1, Buyout::BUYOUT_TYPE_CURRENT_OFFER)}},
        {tab});
    QCOMPARE(pages,
             QStringList{"[spoiler]"
                         R"([spoiler=" ~b/o 1 chaos"])"
                         + stashLink(1, 1) + stashLink(1, 5)
                         + "[/spoiler]"
                           R"([spoiler=" ~b/o 2 chaos"])"
                         + stashLink(1, 0)
                         + "[/spoiler]"
                           R"([spoiler=" ~b/o 1.5 divine"])"
                         + stashLink(1, 3)
                         + "[/spoiler]"
                           R"([spoiler=" ~price 1 chaos"])"
                         + stashLink(1, 2)
                         + "[/spoiler]"
                           R"([spoiler=" ~c/o 1 chaos"])"
                         + stashLink(1, 6)
                         + "[/spoiler]"
                           R"([spoiler=""])"
                         + stashLink(1, 4) + "[/spoiler][/spoiler]"});
}

// #426. A Jeweller's price is posted as `jewellers`, the word the game
// writes (T9), not as the key it is stored under.
void ShopTest::renderWritesJewellersInFull()
{
    ShopFixture fixture;
    const ItemLocation tab = makeTestStashLocation();
    const QStringList pages = renderedPages(fixture,
                                            {{makeShopItem("jewellers", tab, 0),
                                              makeBuyout(5,
                                                         Buyout::BUYOUT_TYPE_BUYOUT,
                                                         CurrencyType::CURRENCY_JEWELLERS_ORB)}},
                                            {tab});
    QCOMPARE(pages,
             QStringList{"[spoiler]"
                         R"([spoiler=" ~b/o 5 jewellers"])"
                         + stashLink(1, 0) + "[/spoiler][/spoiler]"});
}

// #664. A price in Exalted Orbs is posted as `exa`, its tag, as it always
// was. `exal` is a word a note is read by (T16), and is never written.
void ShopTest::renderWritesExaltedWithItsTag()
{
    ShopFixture fixture;
    const ItemLocation tab = makeTestStashLocation();
    const QStringList pages = renderedPages(fixture,
                                            {{makeShopItem("exalted", tab, 0),
                                              makeBuyout(5,
                                                         Buyout::BUYOUT_TYPE_BUYOUT,
                                                         CurrencyType::CURRENCY_EXALTED_ORB)}},
                                            {tab});
    QCOMPARE(pages,
             QStringList{"[spoiler]"
                         R"([spoiler=" ~b/o 5 exa"])"
                         + stashLink(1, 0) + "[/spoiler][/spoiler]"});
}

// A character item links by its slot and the character's name (T7, T8).
void ShopTest::renderCharacterItem()
{
    ShopFixture fixture;
    poe::Character character;
    character.id = "character-0001";
    character.name = "I_Exist";
    const ItemLocation inventory(character);
    const QStringList pages = renderedPages(fixture,
                                            {{makeShopItem("armour", inventory, 0, "BodyArmour"),
                                              makeBuyout(1, Buyout::BUYOUT_TYPE_BUYOUT)}},
                                            {inventory});
    QCOMPARE(pages,
             QStringList{R"([spoiler][spoiler=" ~b/o 1 chaos"])"
                         R"([linkItem location="BodyArmour" character="I_Exist" x="0" y="0" )"
                         R"(realm="pc"])"
                         "[/spoiler][/spoiler]"});
}

// A price read from the game is never posted (AGENTS.md, T15). An item in a
// tab the stash index does not list cannot be linked and is left out.
void ShopTest::renderLeavesOutGameAndUnindexedItems()
{
    ShopFixture fixture;
    const ItemLocation first = makeTestStashLocation("stash00001", "Test Tab", 0);
    const ItemLocation second = makeTestStashLocation("stash00002", "Second Tab", 4);
    const ItemLocation unlisted = makeTestStashLocation("stash00003", "Unlisted Tab", 5);
    const QStringList pages = renderedPages(fixture,
                                            {{makeShopItem("manual", first, 0),
                                              makeBuyout(1, Buyout::BUYOUT_TYPE_BUYOUT)},
                                             {makeShopItem("game", first, 1),
                                              makeBuyout(1,
                                                         Buyout::BUYOUT_TYPE_BUYOUT,
                                                         CurrencyType::CURRENCY_CHAOS_ORB,
                                                         Buyout::BUYOUT_SOURCE_GAME)},
                                             {makeShopItem("second-tab", second, 0),
                                              makeBuyout(1, Buyout::BUYOUT_TYPE_BUYOUT)},
                                             {makeShopItem("unlisted", unlisted, 0),
                                              makeBuyout(1, Buyout::BUYOUT_TYPE_BUYOUT)}},
                                            {first, second, unlisted});
    QCOMPARE(pages,
             QStringList{R"([spoiler][spoiler=" ~b/o 1 chaos"])" + stashLink(1, 0) + stashLink(4, 0)
                         + "[/spoiler][/spoiler]"});
}

// The real edit page writes the title with hex character references, the
// spaces included; the POST carries it back as plain text.
void ShopTest::titleFromTheEditPageIsPostedDecoded()
{
    ShopFixture fixture;
    armForSubmission(fixture);
    fixture.shop->SubmitShopToForum(true);
    fixture.rateLimiter->resolve(0, kStashIndexJson);
    drainEvents();
    QVERIFY(editThreadPage().contains(kEditPageTitleAttribute));
    fixture.networkManager->sent(0).reply->finish({}, 200, QNetworkReply::NoError, editThreadPage());
    fixture.scheduler.AdvanceBy(kEditToPostPause);
    QCOMPARE(fixture.networkManager->count(), 2);

    const auto form = postedForm(fixture.networkManager->sent(1));
    QCOMPARE(form.value("title"), QString("ExampleAccount's Standard Shop"));
    QCOMPARE(form.value("hash"), QString(kEditPageHash));
}

// #293 step 1 pin: what the shop captures for posting (the capture, not
// the rendered pages, which filter game prices again). A price in an
// item's note, and a price an item takes from its tab's name, are never
// captured; a price set in Acquisition, on the item or on its tab, is.
void ShopTest::captureNeverTakesANoteOrTabNamePrice()
{
    ShopFixture fixture;
    armForSubmission(fixture);
    const ItemLocation plain = makeTestStashLocation();
    const ItemLocation named = makeTestStashLocation("stash00002", "~price 3 divine", 1);
    const ItemLocation manual_tab = makeTestStashLocation("stash00003", "Manual Tab", 2);
    const QByteArray noted_json = R"({"verified": false, "w": 1, "h": 1,
        "icon": "https://web.poecdn.com/image/test.png", "id": "noted", "name": "",
        "typeLine": "Iron Ring", "baseType": "Iron Ring", "identified": true, "ilvl": 1,
        "note": "~b/o 5 divine", "x": 0, "y": 0, "inventoryId": "Stash1"})";
    const auto noted = std::make_shared<Item>(makeTestItem(noted_json.constData(), plain));
    const auto manual = makeShopItem("manual", plain, 1);
    const auto in_named = makeShopItem("in-named", named, 0);
    const auto own_in_named = makeShopItem("own-in-named", named, 1);
    const auto in_manual_tab = makeShopItem("in-manual-tab", manual_tab, 0);
    QVERIFY(fixture.buyoutFixture.manager->SetTab(manual_tab,
                                                  makeBuyout(4, Buyout::BUYOUT_TYPE_BUYOUT)));
    const Items items{noted, manual, in_named, own_in_named, in_manual_tab};
    fixture.itemsManager->OnItemsRefreshed(items, {plain, named, manual_tab}, false);
    QVERIFY(fixture.buyoutFixture.manager->Set(*manual, makeBuyout(1, Buyout::BUYOUT_TYPE_BUYOUT)));
    QVERIFY(fixture.buyoutFixture.manager->Set(*own_in_named,
                                               makeBuyout(2, Buyout::BUYOUT_TYPE_BUYOUT)));

    std::map<QString, double> captured;
    for (const auto &[item, buyout] :
         fixture.buyoutFixture.manager->PostablePrices(fixture.itemsManager->items())) {
        captured[item->id()] = buyout.value;
    }
    const std::map<QString, double> expected{{"manual", 1.0},
                                             {"own-in-named", 2.0},
                                             {"in-manual-tab", 4.0}};
    QCOMPARE(captured, expected);

    // And what reaches the forum.
    fixture.shop->SubmitShopToForum(true);
    fixture.rateLimiter->resolve(0, kGoldenIndexJson);
    drainEvents();
    QString pages;
    completeForumSubmission(fixture, 0, &pages);
    QVERIFY2(pages.contains(" 1 chaos"), qPrintable(pages));
    QVERIFY2(pages.contains(" 2 chaos"), qPrintable(pages));
    QVERIFY2(!pages.contains("divine"), qPrintable(pages));
}

// AGENTS.md: prices set in the game are never posted to the forum. The
// renderer filters by itself, so a caller that hands it a game-sourced
// price still cannot get it posted; an item whose tab the stash index does
// not list comes back as unlinked instead of vanishing.
void ShopTest::renderShopNeverPostsAGamePrice()
{
    const ItemLocation tab = makeTestStashLocation();
    const ItemLocation unlisted = makeTestStashLocation("stash00003", "Unlisted Tab", 5);
    const auto manual = makeShopItem("manual", tab, 0);
    const auto game = makeShopItem("game", tab, 1);
    const auto lost = makeShopItem("lost", unlisted, 0);

    ShopRenderInput input;
    input.shop_template = "[items]";
    input.realm = "pc";
    input.league = "Standard";
    input.tab_index = {{"stash00001", 0}};
    input.items = {{game->PrettyName(),
                    game->location(),
                    makeBuyout(5,
                               Buyout::BUYOUT_TYPE_FIXED,
                               CurrencyType::CURRENCY_DIVINE_ORB,
                               Buyout::BUYOUT_SOURCE_GAME),
                    game->id()},
                   {manual->PrettyName(),
                    manual->location(),
                    makeBuyout(1, Buyout::BUYOUT_TYPE_BUYOUT),
                    manual->id()},
                   {lost->PrettyName(),
                    lost->location(),
                    makeBuyout(1, Buyout::BUYOUT_TYPE_BUYOUT),
                    lost->id()}};

    const RenderedShop shop = RenderShop(input);
    QCOMPARE(shop.pages,
             QStringList{R"([spoiler][spoiler=" ~b/o 1 chaos"])" + stashLink(1, 0)
                         + "[/spoiler][/spoiler]"});
    QVERIFY(!shop.pages.join("").contains("divine"));
    QCOMPARE(shop.unlinked.size(), size_t(1));
    QCOMPARE(shop.unlinked.front().location.id(), QString("stash00003"));

    // A game price alone renders nothing at all.
    input.items.erase(input.items.begin() + 1, input.items.end());
    QVERIFY(RenderShop(input).pages.isEmpty());
}

// M2 D6: the published copy's order mid-refresh is unspecified and must
// never reach the forum post. Items sharing a price render in an order of
// their own, so the same items and prices captured in another order give
// the same pages and the same hash, and no needless post.
void ShopTest::renderShopIgnoresInputOrder()
{
    const ItemLocation tab = makeTestStashLocation();
    const ItemLocation other = makeTestStashLocation("stash00002", "Other Tab", 1);
    const Buyout one = makeBuyout(1, Buyout::BUYOUT_TYPE_BUYOUT);
    std::vector<ShopRenderItem> items;
    for (const auto &item : {makeShopItem("a", tab, 2),
                             makeShopItem("b", tab, 0),
                             makeShopItem("c", other, 1),
                             makeShopItem("d", tab, 1)}) {
        items.push_back({item->PrettyName(), item->location(), one, item->id()});
    }

    ShopRenderInput input;
    input.shop_template = "[items]";
    input.realm = "pc";
    input.league = "Standard";
    input.tab_index = {{"stash00001", 0}, {"stash00002", 1}};
    input.items = items;
    const RenderedShop forward = RenderShop(input);
    std::ranges::reverse(input.items);
    const RenderedShop reversed = RenderShop(input);

    QCOMPARE(reversed.pages, forward.pages);
    QCOMPARE(reversed.hash, forward.hash);
}

namespace {

    // Where in the conversation a failure arrives, and what arrives.
    enum class FailAt { StashIndex, StashIndexBody, EditPage, Post };

    // Run a manual submission up to `at` and answer it with the failure.
    void failSubmissionAt(ShopFixture &fixture,
                          FailAt at,
                          int status,
                          QNetworkReply::NetworkError error,
                          const QByteArray &body)
    {
        armForSubmission(fixture);
        fixture.shop->SubmitShopToForum(true);
        if (at == FailAt::StashIndex) {
            fixture.rateLimiter->reject(0, RateLimit::FetchError::Kind::Network, "network error");
            drainEvents();
            return;
        }
        fixture.rateLimiter->resolve(0,
                                     at == FailAt::StashIndexBody ? QByteArray("{}")
                                                                  : QByteArray(kStashIndexJson));
        drainEvents();
        if (at == FailAt::StashIndexBody) {
            return;
        }
        if (at == FailAt::EditPage) {
            fixture.networkManager->sent(0).reply->finish({}, status, error, body);
            drainEvents();
            return;
        }
        fixture.networkManager->sent(0).reply->finish({},
                                                      200,
                                                      QNetworkReply::NoError,
                                                      editThreadPage());
        fixture.scheduler.AdvanceBy(kEditToPostPause);
        QCOMPARE(fixture.networkManager->count(), 2);
        fixture.networkManager->sent(1).reply->finish({}, status, error, body);
        drainEvents();
    }

    QString lastStatus(const QSignalSpy &statuses)
    {
        return statuses.isEmpty() ? QString() : statuses.last().at(1).toString();
    }

} // namespace

Q_DECLARE_METATYPE(FailAt)

// Every way a submission can fail now ends in the one failure exit: the
// status line stops saying "Sending…", the user of a manual request is
// told why, and the job is released.
void ShopTest::everyFailureEndsInAStatusAndANotice_data()
{
    QTest::addColumn<FailAt>("at");
    QTest::addColumn<int>("status");
    QTest::addColumn<QNetworkReply::NetworkError>("error");
    QTest::addColumn<QByteArray>("body");

    const auto ok = QNetworkReply::NoError;
    QTest::newRow("stash index error") << FailAt::StashIndex << 0 << ok << QByteArray();
    QTest::newRow("stash index without tabs") << FailAt::StashIndexBody << 0 << ok << QByteArray();
    QTest::newRow("edit page timed out")
        << FailAt::EditPage << 0 << QNetworkReply::OperationCanceledError << QByteArray();
    QTest::newRow("edit page not found")
        << FailAt::EditPage << 404 << QNetworkReply::ContentNotFoundError
        << QByteArray("Not Found");
    QByteArray no_title = editThreadPage();
    no_title.replace("name=\"title\"", "name=\"subject\"");
    QTest::newRow("edit page without a title") << FailAt::EditPage << 200 << ok << no_title;
    QTest::newRow("post connection lost")
        << FailAt::Post << 0 << QNetworkReply::RemoteHostClosedError << QByteArray();
    QTest::newRow("post failed to find item") << FailAt::Post << 200 << ok << itemNotFoundPage();
    QTest::newRow("post unknown error")
        << FailAt::Post << 200 << ok << formReplyWith("Something the shop does not know.");
    QTest::newRow("post rate limit without a wait")
        << FailAt::Post << 200 << ok << formReplyWith("Rate limiting active.");
    QTest::newRow("edit page of another account's thread")
        << FailAt::EditPage << 200 << ok << forumPage("permission-denied.html");
    QTest::newRow("post answered with a notice page")
        << FailAt::Post << 200 << ok << forumPage("permission-denied.html");

    // Replies with no known error that are not this thread's page either:
    // nothing shows the post was saved.
    QTest::newRow("post answered with nothing") << FailAt::Post << 200 << ok << QByteArray();
    QByteArray other_thread = afterEditPage();
    other_thread.replace(kThread, "1111111");
    QTest::newRow("post answered with another thread") << FailAt::Post << 200 << ok << other_thread;
    QTest::newRow("post answered with the edit form again")
        << FailAt::Post << 200 << ok << editThreadPage();
}

void ShopTest::everyFailureEndsInAStatusAndANotice()
{
    QFETCH(FailAt, at);
    QFETCH(int, status);
    QFETCH(QNetworkReply::NetworkError, error);
    QFETCH(QByteArray, body);

    ShopFixture fixture;
    QSignalSpy statuses(fixture.shop.get(), &Shop::StatusUpdate);
    QSignalSpy warnings(fixture.shop.get(), &Shop::UserWarning);
    failSubmissionAt(fixture, at, status, error, body);

    QVERIFY2(!lastStatus(statuses).isEmpty(), "no status after the failure");
    QVERIFY2(!lastStatus(statuses).startsWith("Sending"), qPrintable(lastStatus(statuses)));
    QCOMPARE(warnings.count(), 1);
    // Nothing was posted, so the next update posts again.
    QCOMPARE(fixture.buyoutFixture.data->Get("shop_hash"), QString());

    // The job is released: a new request starts a new stash index fetch.
    const size_t before = fixture.rateLimiter->futureCount();
    fixture.shop->SubmitShopToForum(true);
    QCOMPARE(fixture.rateLimiter->futureCount(), before + 1);
}

// A timeout says nothing about the thread number: the notice must not send
// the user to check it.
void ShopTest::editPageTransportFailureDoesNotBlameTheThread()
{
    ShopFixture fixture;
    QSignalSpy statuses(fixture.shop.get(), &Shop::StatusUpdate);
    QSignalSpy warnings(fixture.shop.get(), &Shop::UserWarning);
    failSubmissionAt(fixture,
                     FailAt::EditPage,
                     0,
                     QNetworkReply::OperationCanceledError,
                     QByteArray());

    QCOMPARE(warnings.count(), 1);
    const QString notice = warnings.first().first().toString() + lastStatus(statuses);
    QVERIFY2(!notice.contains(kThread), qPrintable(notice));
    QVERIFY2(!notice.contains("thread number", Qt::CaseInsensitive), qPrintable(notice));
    QVERIFY2(!notice.contains("thread ID", Qt::CaseInsensitive), qPrintable(notice));

    // Nor does a server error: the site failed, not the thread number.
    ShopFixture server_error;
    QSignalSpy server_warnings(server_error.shop.get(), &Shop::UserWarning);
    failSubmissionAt(server_error,
                     FailAt::EditPage,
                     503,
                     QNetworkReply::ServiceUnavailableError,
                     QByteArray("Service Unavailable"));
    QCOMPARE(server_warnings.count(), 1);
    const QString server_notice = server_warnings.first().first().toString();
    QVERIFY2(!server_notice.contains("thread number", Qt::CaseInsensitive),
             qPrintable(server_notice));
    QVERIFY2(server_notice.contains("503"), qPrintable(server_notice));
}

// A POST sent too soon after its edit page comes back with an expired
// security token, so the shop waits half a second before posting.
void ShopTest::postWaitsHalfASecondAfterTheEditPage()
{
    ShopFixture fixture;
    armForSubmission(fixture);
    fixture.shop->SubmitShopToForum(true);
    fixture.rateLimiter->resolve(0, kStashIndexJson);
    drainEvents();
    fixture.networkManager->sent(0).reply->finish({}, 200, QNetworkReply::NoError, editThreadPage());
    drainEvents();

    fixture.scheduler.AdvanceBy(499ms);
    QCOMPARE(fixture.networkManager->count(), 1);
    fixture.scheduler.AdvanceBy(1ms);
    QCOMPARE(fixture.networkManager->count(), 2);
    QCOMPARE(fixture.networkManager->sent(1).op, QNetworkAccessManager::PostOperation);
}

// The forum limiting every POST: each retry waits as long as the forum
// says, fetches the edit page again, and after three attempts the job
// fails with the forum's last words. At most two requests per attempt.
void ShopTest::rateLimitRetriesAreBounded()
{
    ShopFixture fixture;
    QSignalSpy statuses(fixture.shop.get(), &Shop::StatusUpdate);
    QSignalSpy warnings(fixture.shop.get(), &Shop::UserWarning);
    armForSubmission(fixture);
    fixture.shop->SubmitShopToForum(true);
    fixture.rateLimiter->resolve(0, kStashIndexJson);
    drainEvents();

    const QByteArray limited = formReplyWith("Rate limiting active. You must wait 1 seconds.");
    // Answer whatever the shop sends, letting each of its pauses pass, until
    // it neither sends nor waits. The longest pause is a retry's: the
    // forum's second, plus one.
    for (int answered = 0; answered < 20;) {
        if (answered < fixture.networkManager->count()) {
            const auto &sent = fixture.networkManager->sent(answered);
            sent.reply->finish({},
                               200,
                               QNetworkReply::NoError,
                               sent.op == QNetworkAccessManager::GetOperation ? editThreadPage()
                                                                              : limited);
            drainEvents();
            ++answered;
        } else if (fixture.scheduler.PendingCount() > 0) {
            fixture.scheduler.AdvanceBy(2s);
        } else {
            break;
        }
    }

    QCOMPARE(fixture.networkManager->count(), 6);
    for (int i = 0; i < 6; ++i) {
        QCOMPARE(fixture.networkManager->sent(i).op,
                 i % 2 == 0 ? QNetworkAccessManager::GetOperation
                            : QNetworkAccessManager::PostOperation);
    }
    QVERIFY2(!lastStatus(statuses).startsWith("Sending"), qPrintable(lastStatus(statuses)));
    QCOMPARE(warnings.count(), 1);
    QVERIFY2(warnings.first().first().toString().contains("You must wait 1 seconds."),
             qPrintable(warnings.first().first().toString()));
}

// A short wait the forum asks for is honoured, then the post starts over
// from the edit page and goes through.
void ShopTest::rateLimitedPostRefetchesTheEditPage_data()
{
    QTest::addColumn<QByteArray>("message");
    QTest::newRow("seconds") << QByteArray("Rate limiting active. You must wait 1 seconds.");
    QTest::newRow("second") << QByteArray("Rate limiting active. You must wait 1 second.");
}

void ShopTest::rateLimitedPostRefetchesTheEditPage()
{
    QFETCH(QByteArray, message);
    ShopFixture fixture;
    QSignalSpy statuses(fixture.shop.get(), &Shop::StatusUpdate);
    armForSubmission(fixture);
    fixture.shop->SubmitShopToForum(true);
    fixture.rateLimiter->resolve(0, kStashIndexJson);
    drainEvents();
    fixture.networkManager->sent(0).reply->finish({}, 200, QNetworkReply::NoError, editThreadPage());
    fixture.scheduler.AdvanceBy(kEditToPostPause);
    QCOMPARE(fixture.networkManager->count(), 2);
    fixture.networkManager->sent(1).reply->finish({},
                                                  200,
                                                  QNetworkReply::NoError,
                                                  formReplyWith(message));
    drainEvents();
    // The forum's second, plus one: nothing is sent before it has passed.
    fixture.scheduler.AdvanceBy(1999ms);
    QCOMPARE(fixture.networkManager->count(), 2);
    fixture.scheduler.AdvanceBy(1ms);
    QCOMPARE(fixture.networkManager->count(), 3);
    QCOMPARE(fixture.networkManager->sent(2).op, QNetworkAccessManager::GetOperation);

    fixture.networkManager->sent(2).reply->finish({}, 200, QNetworkReply::NoError, editThreadPage());
    fixture.scheduler.AdvanceBy(kEditToPostPause);
    QCOMPARE(fixture.networkManager->count(), 4);
    fixture.networkManager->sent(3).reply->finish({}, 200, QNetworkReply::NoError, afterEditPage());
    drainEvents();
    QCOMPARE(lastStatus(statuses), QString("Shop threads updated"));
}

// A pause still pending when the shop is destroyed is dropped with it: the
// shop schedules each pause with itself as the context. Without that context
// the pause would run on the destroyed shop. That is a use after free, which
// a normal build may not notice, so this test fails reliably only under a
// sanitizer (`.github/workflows/sanitizers.yml` runs the whole suite).
void ShopTest::pausesDieWithTheShop_data()
{
    QTest::addColumn<bool>("rate_limited");
    QTest::newRow("before the post") << false;
    QTest::newRow("before a retry") << true;
}

void ShopTest::pausesDieWithTheShop()
{
    QFETCH(bool, rate_limited);
    ShopFixture fixture;
    armForSubmission(fixture);
    fixture.shop->SubmitShopToForum(true);
    fixture.rateLimiter->resolve(0, kStashIndexJson);
    drainEvents();
    fixture.networkManager->sent(0).reply->finish({}, 200, QNetworkReply::NoError, editThreadPage());
    drainEvents();
    if (rate_limited) {
        fixture.scheduler.AdvanceBy(kEditToPostPause);
        QCOMPARE(fixture.networkManager->count(), 2);
        fixture.networkManager->sent(1)
            .reply->finish({},
                           200,
                           QNetworkReply::NoError,
                           formReplyWith("Rate limiting active. You must wait 1 seconds."));
        drainEvents();
    }
    const int sent = fixture.networkManager->count();
    QCOMPARE(fixture.scheduler.PendingCount(), 1);

    fixture.shop.reset();
    drainEvents();
    fixture.scheduler.AdvanceBy(2s);
    QCOMPARE(fixture.scheduler.PendingCount(), 0);
    QCOMPARE(fixture.networkManager->count(), sent);
}

// A wait longer than a minute is not held inside the job: it fails, and the
// notice says how long to wait.
void ShopTest::longRateLimitFailsWithTheWait()
{
    ShopFixture fixture;
    QSignalSpy warnings(fixture.shop.get(), &Shop::UserWarning);
    failSubmissionAt(fixture,
                     FailAt::Post,
                     200,
                     QNetworkReply::NoError,
                     formReplyWith("Rate limiting active. You must wait 120 seconds."));

    QCOMPARE(warnings.count(), 1);
    QVERIFY2(warnings.first().first().toString().contains("120 seconds"),
             qPrintable(warnings.first().first().toString()));
    QCOMPARE(fixture.scheduler.PendingCount(), 0);
    QCOMPARE(fixture.networkManager->count(), 2);
}

// An automatic submission that fails tells the user once per session; the
// status line reports every failure.
void ShopTest::automaticFailureWarnsOncePerSession()
{
    ShopFixture fixture;
    armForSubmission(fixture);
    fixture.shop->SetAutoUpdate(true);
    QSignalSpy statuses(fixture.shop.get(), &Shop::StatusUpdate);
    QSignalSpy warnings(fixture.shop.get(), &Shop::UserWarning);

    for (size_t i = 0; i < 2; ++i) {
        fixture.shop->OnRefreshFinished(RefreshOutcome{CompletedRefresh{}});
        QCOMPARE(fixture.rateLimiter->futureCount(), i + 1);
        fixture.rateLimiter->reject(i, RateLimit::FetchError::Kind::Network, "network error");
        drainEvents();
    }
    QCOMPARE(warnings.count(), 1);
    QCOMPARE(statuses.count(), 2);
    QVERIFY(fixture.shop->auto_update());
}

void ShopTest::phraseInPostTextIsNotARejectedSession_data()
{
    QTest::addColumn<QByteArray>("phrase");
    QTest::addColumn<bool>("in_post_reply");
    for (const char *phrase : {"Login Required", "Permission Denied", "Content Denied"}) {
        QTest::addRow("%s in the edit page's textarea", phrase) << QByteArray(phrase) << false;
        QTest::addRow("%s in a post on the thread", phrase) << QByteArray(phrase) << true;
    }
}

// The edit page carries the user's own post in its textarea, and the page
// a successful edit returns shows everyone's posts in the thread. Either
// may contain the phrases a logged-out page uses; that is not a rejected
// session.
void ShopTest::phraseInPostTextIsNotARejectedSession()
{
    QFETCH(QByteArray, phrase);
    QFETCH(bool, in_post_reply);

    ShopFixture fixture;
    armForSubmission(fixture);
    fixture.shop->SetAutoUpdate(true);
    QSignalSpy rejected(fixture.shop.get(), &Shop::PoeSessionRejected);
    QSignalSpy statuses(fixture.shop.get(), &Shop::StatusUpdate);
    fixture.shop->SubmitShopToForum(true);
    fixture.rateLimiter->resolve(0, kStashIndexJson);
    drainEvents();

    QByteArray edit_page = editThreadPage();
    const QByteArray textarea_end = "</textarea>";
    QVERIFY(edit_page.contains(textarea_end));
    if (!in_post_reply) {
        edit_page.replace(textarea_end, " " + phrase + textarea_end);
    }
    fixture.networkManager->sent(0).reply->finish({}, 200, QNetworkReply::NoError, edit_page);
    fixture.scheduler.AdvanceBy(kEditToPostPause);
    QCOMPARE(fixture.networkManager->count(), 2);

    QByteArray after_edit = afterEditPage();
    const QByteArray post_body = "<div class=\"content\">";
    const qsizetype at = after_edit.lastIndexOf(post_body);
    QVERIFY(at > 0);
    if (in_post_reply) {
        after_edit.insert(at + post_body.size(), phrase);
    }
    fixture.networkManager->sent(1).reply->finish({}, 200, QNetworkReply::NoError, after_edit);
    drainEvents();

    QCOMPARE(rejected.count(), 0);
    QVERIFY(fixture.shop->auto_update());
    QCOMPARE(lastStatus(statuses), QString("Shop threads updated"));
}

// The page the forum answers a logged-out request for the edit page with
// (captured): the session is rejected.
void ShopTest::loggedOutPageIsARejectedSession()
{
    ShopFixture fixture;
    armForSubmission(fixture);
    fixture.shop->SetAutoUpdate(true);
    QSignalSpy rejected(fixture.shop.get(), &Shop::PoeSessionRejected);
    fixture.shop->SubmitShopToForum(true);
    fixture.rateLimiter->resolve(0, kStashIndexJson);
    drainEvents();

    fixture.networkManager->sent(0).reply->finish({},
                                                  200,
                                                  QNetworkReply::NoError,
                                                  forumPage("login-required.html"));
    drainEvents();

    QCOMPARE(rejected.count(), 1);
    QVERIFY(!fixture.shop->auto_update());
    QCOMPARE(fixture.networkManager->count(), 1);
}

// #362: the page the forum answers with for a thread another account
// started (captured), sent while logged in. The session is fine: it was
// taken for rejected, so a mistyped thread number cleared the POESESSID.
// The user is told what the forum said.
void ShopTest::anotherAccountsThreadIsNotARejectedSession()
{
    ShopFixture fixture;
    armForSubmission(fixture);
    fixture.shop->SetAutoUpdate(true);
    QSignalSpy rejected(fixture.shop.get(), &Shop::PoeSessionRejected);
    QSignalSpy warnings(fixture.shop.get(), &Shop::UserWarning);
    fixture.shop->SubmitShopToForum(true);
    fixture.rateLimiter->resolve(0, kStashIndexJson);
    drainEvents();

    fixture.networkManager->sent(0).reply->finish({},
                                                  200,
                                                  QNetworkReply::NoError,
                                                  forumPage("permission-denied.html"));
    drainEvents();

    QCOMPARE(rejected.count(), 0);
    QVERIFY(fixture.shop->auto_update());
    QCOMPARE(fixture.networkManager->count(), 1);
    QCOMPARE(warnings.count(), 1);
    const QString notice = warnings.first().first().toString();
    QVERIFY2(notice.contains("Permission Denied"), qPrintable(notice));
    QVERIFY2(notice.contains("You don't have permission to access this area."), qPrintable(notice));
    QVERIFY2(notice.contains(kThread), qPrintable(notice));
}

// #362: a post the forum does not save comes back as the edit form with the
// forum's message. Whatever it says is shown as the forum wrote it, and the
// post is not tried again unless the message gives a wait.
void ShopTest::forumMessageIsShownInItsOwnWords_data()
{
    QTest::addColumn<QByteArray>("reply");
    QTest::addColumn<QString>("message");
    QTest::newRow("item not found (captured)")
        << itemNotFoundPage() << QString::fromUtf8(kItemNotFoundMessage);
    QTest::newRow("a message the shop has never seen")
        << formReplyWith("Posting is closed for maintenance.")
        << QString("Posting is closed for maintenance.");
}

void ShopTest::forumMessageIsShownInItsOwnWords()
{
    QFETCH(QByteArray, reply);
    QFETCH(QString, message);

    ShopFixture fixture;
    QSignalSpy warnings(fixture.shop.get(), &Shop::UserWarning);
    failSubmissionAt(fixture, FailAt::Post, 200, QNetworkReply::NoError, reply);

    QCOMPARE(warnings.count(), 1);
    QVERIFY2(warnings.first().first().toString().contains(message),
             qPrintable(warnings.first().first().toString()));
    QCOMPARE(fixture.scheduler.PendingCount(), 0);
    QCOMPARE(fixture.networkManager->count(), 2);
}

// A manual request's notice never uses up an automatic one, and automatic
// failures are remembered per kind: a different failure still warns once.
void ShopTest::automaticFailuresWarnOncePerKind()
{
    ShopFixture fixture;
    armForSubmission(fixture);
    QSignalSpy warnings(fixture.shop.get(), &Shop::UserWarning);
    size_t requests = 0;

    // The user asks, and the stash index cannot be read: told.
    fixture.shop->SubmitShopToForum(true);
    fixture.rateLimiter->reject(requests++, RateLimit::FetchError::Kind::Network, "network error");
    drainEvents();
    QCOMPARE(warnings.count(), 1);

    // The same failure on two automatic submissions: told once.
    fixture.shop->SetAutoUpdate(true);
    for (int i = 0; i < 2; ++i) {
        fixture.shop->OnRefreshFinished(RefreshOutcome{CompletedRefresh{}});
        fixture.rateLimiter->reject(requests++,
                                    RateLimit::FetchError::Kind::Network,
                                    "network error");
        drainEvents();
    }
    QCOMPARE(warnings.count(), 2);

    // A different failure on two automatic submissions: told once more.
    for (int i = 0; i < 2; ++i) {
        fixture.shop->OnRefreshFinished(RefreshOutcome{CompletedRefresh{}});
        fixture.rateLimiter->resolve(requests++, kStashIndexJson);
        drainEvents();
        fixture.networkManager->sent(fixture.networkManager->count() - 1)
            .reply->finish({}, 0, QNetworkReply::OperationCanceledError, QByteArray());
        drainEvents();
    }
    QCOMPARE(warnings.count(), 3);
}

// The forum's message is read from the edit form only: a list elsewhere on
// the page (a real page has navigation and footer lists, and the post
// history shows the user's own posts) is never taken for one. The list
// after the form is inserted into the captured edit page.
void ShopTest::unrecognisedErrorShowsNoPageText()
{
    ShopFixture fixture;
    QSignalSpy statuses(fixture.shop.get(), &Shop::StatusUpdate);
    QSignalSpy warnings(fixture.shop.get(), &Shop::UserWarning);
    QByteArray reply = editThreadPage();
    const QByteArray form_end = "</form>";
    QVERIFY(reply.contains(form_end));
    reply.replace(form_end,
                  form_end + "\n<ul class=\"footerLinks\"><li>Unrelated footer link</li></ul>");
    failSubmissionAt(fixture, FailAt::Post, 200, QNetworkReply::NoError, reply);

    QCOMPARE(warnings.count(), 1);
    const QString notice = warnings.first().first().toString() + lastStatus(statuses);
    QVERIFY2(!notice.contains("Unrelated"), qPrintable(notice));
    QVERIFY2(notice.contains("gave no reason"), qPrintable(notice));
}

// #278: with a POESESSID and no threads, Copy fetches the tab numbers,
// renders the shop, and copies every page joined by a separator line. It
// posts nothing and leaves the posted shop's hash alone.
void ShopTest::copyWithoutThreadsCopiesEveryPageJoined()
{
    ShopFixture fixture;
    armTwoPageShop(fixture);
    fixture.shop->SetThread({});
    // Setting threads forgets the posted hash; this one stands for a shop
    // posted earlier.
    QVERIFY(fixture.buyoutFixture.leagueSettings->setShopHash("previous-hash"));
    QApplication::clipboard()->setText("before");
    QSignalSpy statuses(fixture.shop.get(), &Shop::StatusUpdate);
    QSignalSpy warnings(fixture.shop.get(), &Shop::UserWarning);

    fixture.shop->CopyToClipboard();
    QCOMPARE(fixture.rateLimiter->futureCount(), size_t(1));
    QCOMPARE(fixture.rateLimiter->pendingFuture(0).endpoint,
             QString("https://www.pathofexile.com/character-window/get-stash-items"));
    fixture.rateLimiter->resolve(0, kStashIndexJson);
    drainEvents();

    const QString copied = QApplication::clipboard()->text();
    QCOMPARE(warnings.count(), 0);
    QVERIFY2(lastStatus(statuses).contains("2 pages"), qPrintable(lastStatus(statuses)));
    QCOMPARE(fixture.networkManager->count(), 0);
    QCOMPARE(fixture.buyoutFixture.data->Get("shop_hash"), QString("previous-hash"));

    // Two pages, each what a submission posts to its thread.
    const QStringList pages = copied.split(kCopyPageSeparator);
    QCOMPARE(pages.size(), 2);
    const QString second_thread = "1234567";
    fixture.shop->SetThread({kThread, second_thread});
    fixture.shop->SubmitShopToForum();
    fixture.rateLimiter->resolve(1, kStashIndexJson);
    drainEvents();
    QString posted;
    completeForumSubmission(fixture, 0, &posted);
    QCOMPARE(posted, pages.at(0));
    // The second thread: the forum's reply to a post links to that thread.
    fixture.networkManager->sent(2).reply->finish({}, 200, QNetworkReply::NoError, editThreadPage());
    fixture.scheduler.AdvanceBy(kEditToPostPause);
    QCOMPARE(fixture.networkManager->count(), 4);
    QCOMPARE(fixture.networkManager->sent(3).request.url().toString(),
             QString("https://www.pathofexile.com/forum/edit-thread/") + second_thread);
    QCOMPARE(postedForm(fixture.networkManager->sent(3)).value("content"), pages.at(1));
    fixture.networkManager->sent(3).reply->finish({},
                                                  200,
                                                  QNetworkReply::NoError,
                                                  afterEditPage().replace(kThread,
                                                                          second_thread.toUtf8()));
    drainEvents();
    QCOMPARE(fixture.networkManager->count(), 4);
}

// #278: the tab numbers come only from the legacy request, which needs the
// POESESSID (N21). Without one nothing is copied, and the user is told.
void ShopTest::copyWithoutPoesessidCopiesNothingAndSaysWhy()
{
    ShopFixture fixture;
    armTwoPageShop(fixture);
    fixture.settings->remove("session_id");
    QApplication::clipboard()->setText("before");
    QSignalSpy warnings(fixture.shop.get(), &Shop::UserWarning);

    fixture.shop->CopyToClipboard();
    drainEvents();
    QCOMPARE(fixture.rateLimiter->futureCount(), size_t(0));
    QCOMPARE(QApplication::clipboard()->text(), QString("before"));
    QCOMPARE(warnings.count(), 1);
    QVERIFY(warnings.first().first().toString().contains("POESESSID"));
}

// #278: a shop with nothing priced has nothing to copy, and says so.
void ShopTest::copyWithNothingPricedCopiesNothing()
{
    ShopFixture fixture;
    armForSubmission(fixture);
    QApplication::clipboard()->setText("before");
    QSignalSpy statuses(fixture.shop.get(), &Shop::StatusUpdate);

    fixture.shop->CopyToClipboard();
    fixture.rateLimiter->resolve(0, kStashIndexJson);
    drainEvents();
    QCOMPARE(QApplication::clipboard()->text(), QString("before"));
    QVERIFY2(lastStatus(statuses).contains("nothing is priced"), qPrintable(lastStatus(statuses)));
}

// #278: when the tab numbers cannot be read, nothing is copied and the user
// is told why.
void ShopTest::copyIndexFailureCopiesNothingAndSaysWhy()
{
    ShopFixture fixture;
    armTwoPageShop(fixture);
    QApplication::clipboard()->setText("before");
    QSignalSpy warnings(fixture.shop.get(), &Shop::UserWarning);

    fixture.shop->CopyToClipboard();
    fixture.rateLimiter->reject(0, RateLimit::FetchError::Kind::Http, "HTTP status 503");
    drainEvents();
    QCOMPARE(QApplication::clipboard()->text(), QString("before"));
    QCOMPARE(warnings.count(), 1);
    QVERIFY(warnings.first().first().toString().contains("not copied"));
    QCOMPARE(fixture.networkManager->count(), 0);
}

// #278: a POESESSID the copy's request finds rejected is handled as a
// submission handles it: automatic updates off, the session cleared, the
// user told; nothing is copied.
void ShopTest::copyRejectedPoesessidIsTreatedAsForASubmission()
{
    ShopFixture fixture;
    armTwoPageShop(fixture);
    fixture.shop->SetAutoUpdate(true);
    QApplication::clipboard()->setText("before");
    QSignalSpy rejected(fixture.shop.get(), &Shop::PoeSessionRejected);
    QSignalSpy warnings(fixture.shop.get(), &Shop::UserWarning);
    LogCapture log;

    fixture.shop->CopyToClipboard();
    fixture.rateLimiter->reject(0, RateLimit::FetchError::Kind::Http, "HTTP status 403", 403);
    drainEvents();
    QCOMPARE(rejected.count(), 1);
    QCOMPARE(warnings.count(), 1);
    QVERIFY(!fixture.shop->auto_update());
    QCOMPARE(QApplication::clipboard()->text(), QString("before"));
    // Logged as a submission logs it, without the POESESSID itself.
    QVERIFY2(log.text().contains("rejecting POESESSID"), qPrintable(log.text()));
    QVERIFY2(!log.text().contains("fake-poesessid"), qPrintable(log.text()));
}

// #278 review: the copy leaves the posted shop's hash alone, so an update
// after it still posts the changed shop, with the text that was copied.
void ShopTest::copyLeavesTheNextUpdateToPost()
{
    ShopFixture fixture;
    armForSubmission(fixture);
    const auto item = publishPricedItem(fixture, "copy-then-post", 1);
    fixture.shop->SubmitShopToForum();
    fixture.rateLimiter->resolve(0, kStashIndexJson);
    drainEvents();
    completeForumSubmission(fixture, 0);
    const QString posted_hash = fixture.buyoutFixture.data->Get("shop_hash");
    QVERIFY(!posted_hash.isEmpty());

    // The price changes, and the shop is copied before it is posted again.
    fixture.buyoutFixture.manager->Set(*item, makeChaosBuyout(2));
    fixture.shop->CopyToClipboard();
    fixture.rateLimiter->resolve(1, kStashIndexJson);
    drainEvents();
    const QString copied = QApplication::clipboard()->text();
    QVERIFY2(copied.contains(" 2 chaos"), qPrintable(copied));
    QCOMPARE(fixture.buyoutFixture.data->Get("shop_hash"), posted_hash);
    QCOMPARE(fixture.networkManager->count(), 2);

    // The next update, not forced, posts what was copied.
    fixture.shop->SubmitShopToForum();
    fixture.rateLimiter->resolve(2, kStashIndexJson);
    drainEvents();
    QCOMPARE(fixture.networkManager->count(), 3);
    fixture.networkManager->sent(2).reply->finish({}, 200, QNetworkReply::NoError, editThreadPage());
    fixture.scheduler.AdvanceBy(kEditToPostPause);
    QCOMPARE(fixture.networkManager->count(), 4);
    QCOMPARE(postedForm(fixture.networkManager->sent(3)).value("content"), copied);
    fixture.networkManager->sent(3).reply->finish({}, 200, QNetworkReply::NoError, afterEditPage());
    drainEvents();
}

// #278 review: a copy and a submission each make their own request for the
// tab numbers; neither refuses, waits for or takes the other's.
void ShopTest::copyAndSubmissionDoNotBlockEachOther()
{
    ShopFixture fixture;
    armForSubmission(fixture);
    publishPricedItem(fixture, "copy-overlap", 1);
    QSignalSpy warnings(fixture.shop.get(), &Shop::UserWarning);

    // A copy while a submission waits for its tab numbers.
    fixture.shop->SubmitShopToForum();
    QApplication::clipboard()->setText("before");
    fixture.shop->CopyToClipboard();
    QCOMPARE(fixture.rateLimiter->futureCount(), size_t(2));
    fixture.rateLimiter->resolve(1, kStashIndexJson);
    drainEvents();
    const QString copied = QApplication::clipboard()->text();
    QVERIFY2(copied.contains(" 1 chaos"), qPrintable(copied));
    QCOMPARE(fixture.networkManager->count(), 0);

    // The submission goes on to the forum with its own reply.
    fixture.rateLimiter->resolve(0, kStashIndexJson);
    drainEvents();
    QCOMPARE(fixture.networkManager->count(), 1);

    // A submission while a copy waits: not refused as busy.
    QApplication::clipboard()->setText("before");
    fixture.shop->CopyToClipboard();
    completeForumSubmission(fixture, 0);
    fixture.shop->SubmitShopToForum(true);
    QCOMPARE(fixture.rateLimiter->futureCount(), size_t(4));
    fixture.rateLimiter->resolve(2, kStashIndexJson);
    drainEvents();
    QCOMPARE(QApplication::clipboard()->text(), copied);
    fixture.rateLimiter->resolve(3, kStashIndexJson);
    drainEvents();
    QCOMPARE(fixture.networkManager->count(), 3);
    completeForumSubmission(fixture, 2);
    QCOMPARE(warnings.count(), 0);
}

// #278 review: a priced item whose tab the website's list does not carry is
// left out of the copy, and the status line counts it.
void ShopTest::copyCountsItemsLeftOut()
{
    ShopFixture fixture;
    armForSubmission(fixture);
    const ItemLocation listed = makeTestStashLocation();
    const ItemLocation unlisted = makeTestStashLocation("stash-unlisted", "Unlisted", 1);
    const QByteArray json = R"({"verified": false, "w": 1, "h": 1,
        "icon": "https://web.poecdn.com/image/test.png", "id": "ID", "name": "",
        "typeLine": "Iron Ring", "baseType": "Iron Ring", "identified": true, "ilvl": 1,
        "x": 0, "y": 0})";
    QByteArray json_b = json;
    json_b.replace("\"ID\"", "\"left-out\"");
    QByteArray json_a = json;
    json_a.replace("\"ID\"", "\"linked\"");
    const auto linked = std::make_shared<Item>(makeTestItem(json_a.constData(), listed));
    const auto left_out = std::make_shared<Item>(makeTestItem(json_b.constData(), unlisted));
    fixture.itemsManager->OnItemsRefreshed({linked, left_out}, {listed, unlisted}, false);
    fixture.buyoutFixture.manager->Set(*linked, makeChaosBuyout(1));
    fixture.buyoutFixture.manager->Set(*left_out, makeChaosBuyout(2));
    QSignalSpy statuses(fixture.shop.get(), &Shop::StatusUpdate);

    fixture.shop->CopyToClipboard();
    fixture.rateLimiter->resolve(0, kStashIndexJson);
    drainEvents();
    const QString copied = QApplication::clipboard()->text();
    QVERIFY2(copied.contains(" 1 chaos"), qPrintable(copied));
    QVERIFY2(!copied.contains(" 2 chaos"), qPrintable(copied));
    QVERIFY2(lastStatus(statuses).contains("1 page; 1 item(s) left out"),
             qPrintable(lastStatus(statuses)));
}

// #278 review: a price whose every item is left out (its tab is not in the
// website's list) writes no spoiler for that price, in a post or a copy.
void ShopTest::renderWritesNoEmptyPriceGroup()
{
    ShopFixture fixture;
    const ItemLocation first = makeTestStashLocation("stash00001", "Test Tab", 0);
    const ItemLocation unlisted = makeTestStashLocation("stash00003", "Unlisted Tab", 5);
    const QStringList pages = renderedPages(fixture,
                                            {{makeShopItem("listed", first, 0),
                                              makeBuyout(1, Buyout::BUYOUT_TYPE_BUYOUT)},
                                             {makeShopItem("unlisted", unlisted, 0),
                                              makeBuyout(2, Buyout::BUYOUT_TYPE_BUYOUT)}},
                                            {first, unlisted});
    QCOMPARE(pages,
             QStringList{R"([spoiler][spoiler=" ~b/o 1 chaos"])" + stashLink(1, 0)
                         + "[/spoiler][/spoiler]"});

    // Nothing linkable at all: no page.
    ShopFixture alone;
    QCOMPARE(renderedPages(alone,
                           {{makeShopItem("unlisted", unlisted, 0),
                             makeBuyout(2, Buyout::BUYOUT_TYPE_BUYOUT)}},
                           {unlisted}),
             QStringList{});
}

// #295: what the shop stores for an edit is what the release before
// LeagueSettings stored, byte for byte: the threads ';'-joined (no threads
// a NULL) with the hash emptied, and the template as typed.
void ShopTest::storedShopSettingsAreUnchanged()
{
    ShopFixture fixture;
    fixture.shop->SetThread({"123", "456"});
    fixture.shop->SetShopTemplate("My shop: [items] ñ");
    QCOMPARE(dumpStoredSettings(fixture.buyoutFixture.settingsPath(),
                                fixture.buyoutFixture.identity),
             (QStringList{"shop='123;456'", "shop_hash=''", "shop_template='My shop: [items] ñ'"}));

    fixture.shop->SetThread({});
    QCOMPARE(dumpStoredSettings(fixture.buyoutFixture.settingsPath(),
                                fixture.buyoutFixture.identity),
             (QStringList{"shop=NULL", "shop_hash=''", "shop_template='My shop: [items] ñ'"}));
}

namespace {

    // Every write of a setting fails while it is in the file.
    const QString kBlockSettings = "CREATE TRIGGER block_settings BEFORE INSERT ON league_settings "
                                   "BEGIN SELECT RAISE(FAIL, 'test: write blocked'); END";

} // namespace

// #295: a template whose save failed was kept and used for the session, and
// lost at the next start without a word. The user is told, and the shop
// keeps the template that is stored.
void ShopTest::failedSaveOfTheTemplateIsSaidAndNotKept()
{
    ShopFixture fixture;
    fixture.shop->SetShopTemplate("Before: [items]");
    QSignalSpy warnings(fixture.shop.get(), &Shop::UserWarning);
    QVERIFY(runOnSqliteFile(fixture.buyoutFixture.settingsPath(), {kBlockSettings}));

    fixture.shop->SetShopTemplate("After: [items]");

    QCOMPARE(fixture.shop->shop_template(), QString("Before: [items]"));
    QCOMPARE(fixture.buyoutFixture.data->Get("shop_template"), QString("Before: [items]"));
    QCOMPARE(warnings.count(), 1);
    QVERIFY2(warnings.first().first().toString().contains("could not be saved"),
             qPrintable(warnings.first().first().toString()));
}

// #295: threads whose save failed were posted to for the session and lost at
// the next start. The user is told, and the shop keeps the stored threads.
void ShopTest::failedSaveOfTheThreadsIsSaidAndNotKept()
{
    ShopFixture fixture;
    fixture.shop->SetThread({"123"});
    QSignalSpy warnings(fixture.shop.get(), &Shop::UserWarning);
    QVERIFY(runOnSqliteFile(fixture.buyoutFixture.settingsPath(), {kBlockSettings}));

    fixture.shop->SetThread({"999"});

    QCOMPARE(fixture.shop->threads(), QStringList{"123"});
    QCOMPARE(fixture.buyoutFixture.data->Get("shop"), QString("123"));
    QCOMPARE(warnings.count(), 1);
    QVERIFY2(warnings.first().first().toString().contains("could not be saved"),
             qPrintable(warnings.first().first().toString()));
}

// #295: the threads and the reset of the posted hash were two writes. When
// only the first landed, the new threads kept the hash of what the old ones
// were sent, and an unchanged shop was never posted to them. Now both are
// saved or neither is.
void ShopTest::threadsAndTheirHashAreSavedTogether()
{
    ShopFixture fixture;
    fixture.shop->SetThread({"123"});
    QVERIFY(fixture.buyoutFixture.leagueSettings->setShopHash("previous-hash"));
    QVERIFY(runOnSqliteFile(fixture.buyoutFixture.settingsPath(),
                            {"CREATE TRIGGER block_hash BEFORE INSERT ON league_settings "
                             "WHEN NEW.key = 'shop_hash' "
                             "BEGIN SELECT RAISE(FAIL, 'test: write blocked'); END"}));

    fixture.shop->SetThread({"999"});

    QCOMPARE(fixture.buyoutFixture.data->Get("shop"), QString("123"));
    QCOMPARE(fixture.buyoutFixture.data->Get("shop_hash"), QString("previous-hash"));
    QCOMPARE(fixture.shop->threads(), QStringList{"123"});
}

namespace {

    // Publishes priced stash items the way a refresh does, all in the test
    // tab, replacing what was published.
    void publishPricedItems(ShopFixture &fixture,
                            const std::vector<std::pair<const char *, double>> &priced)
    {
        Items items;
        for (const auto &[id, chaos] : priced) {
            items.push_back(std::make_shared<Item>(makeTestItem(id)));
        }
        fixture.itemsManager->OnItemsRefreshed(items, {makeTestStashLocation()}, false);
        for (size_t i = 0; i < items.size(); ++i) {
            fixture.buyoutFixture.manager->Set(*items[i], makeChaosBuyout(priced[i].second));
        }
    }

    // One update by hand, through the stash index (limiter request
    // `request`) and the forum, posted.
    void postByHand(ShopFixture &fixture, size_t request)
    {
        const int sent = fixture.networkManager->count();
        fixture.shop->SubmitShopToForum(true);
        fixture.rateLimiter->resolve(request, kStashIndexJson);
        drainEvents();
        completeForumSubmission(fixture, sent);
    }

    // The items of the remembered last post, by id, or why there are none.
    QStringList rememberedIds(const LeagueSettings &settings)
    {
        const RememberedShopPost remembered = ReadShopPost(settings.shopLastPost());
        if (std::holds_alternative<NoShopPost>(remembered)) {
            return {"(none)"};
        }
        if (std::holds_alternative<UnreadableShopPost>(remembered)) {
            return {"(unreadable)"};
        }
        QStringList ids;
        for (const auto &item : std::get<ShopPost>(remembered).items) {
            ids << item.id + " " + item.price;
        }
        return ids;
    }

    // The logged lines that start with `prefix`, without their line ends
    // (spdlog ends a line with "\r\n" on Windows).
    QStringList logLines(const QString &text, const QString &prefix)
    {
        QStringList lines;
        for (QString line : text.split('\n')) {
            if (line.endsWith('\r')) {
                line.chop(1);
            }
            if (line.startsWith(prefix)) {
                lines << line;
            }
        }
        return lines;
    }

} // namespace

// The first post of an install is recorded with nothing to compare it with,
// and remembered with its hash; the next is compared with it.
void ShopTest::postIsRecordedAndRememberedWithItsHash()
{
    ShopFixture fixture;
    armForSubmission(fixture);
    publishPricedItems(fixture, {{"item-a", 7}, {"item-b", 3}});
    QSignalSpy recorded(fixture.shop.get(), &Shop::UpdateRecorded);
    QCOMPARE(fixture.shop->earlierSessionPost().kind, EarlierPost::Kind::None);

    postByHand(fixture, 0);
    QCOMPARE(recorded.count(), 1);
    QCOMPARE(fixture.shop->updates().size(), size_t(1));
    const ShopUpdate &first = fixture.shop->updates().back();
    QCOMPARE(first.outcome, ShopUpdate::Outcome::Posted);
    QCOMPARE(first.trigger, ShopUpdate::Trigger::ByHand);
    QCOMPARE(first.listed, 2);
    QCOMPARE(ShopUpdateSummary(first),
             QString("Shop update (by hand): 2 items posted to 1 thread; no earlier post recorded "
                     "to compare with."));
    const LeagueSettings &settings = *fixture.buyoutFixture.leagueSettings;
    QCOMPARE(rememberedIds(settings), (QStringList{"item-a b/o 7 chaos", "item-b b/o 3 chaos"}));
    QVERIFY(!settings.shopHash().isEmpty());
    const QString first_hash = settings.shopHash();

    // One item sold, one repriced, one new.
    publishPricedItems(fixture, {{"item-a", 9}, {"item-c", 1}});
    postByHand(fixture, 1);
    QCOMPARE(fixture.shop->updates().size(), size_t(2));
    const ShopUpdate &second = fixture.shop->updates().back();
    QCOMPARE(ShopUpdateSummary(second),
             QString("Shop update (by hand): 2 items posted to 1 thread; 1 added, 1 removed, 1 "
                     "repriced since the last post (2 items)."));
    const QStringList lines = ShopUpdateChangeLines(second);
    QCOMPARE(lines.size(), 3);
    QVERIFY2(lines[0].startsWith("added \"")
                 && lines[0].endsWith(R"(, b/o 1 chaos, tab "Test Tab")"),
             qPrintable(lines.join('\n')));
    QVERIFY2(lines[1].startsWith("removed \"")
                 && lines[1].endsWith(R"(, b/o 3 chaos, tab "Test Tab")"),
             qPrintable(lines.join('\n')));
    QVERIFY2(lines[2].endsWith(R"(, b/o 7 chaos to b/o 9 chaos, tab "Test Tab")"),
             qPrintable(lines.join('\n')));
    QCOMPARE(rememberedIds(settings), (QStringList{"item-a b/o 9 chaos", "item-c b/o 1 chaos"}));
    QVERIFY(settings.shopHash() != first_hash);
}

// The last post of an earlier session is the other side of this session's
// first update.
void ShopTest::rememberedPostIsComparedAfterARestart()
{
    ShopFixture fixture;
    armForSubmission(fixture);
    publishPricedItems(fixture, {{"item-a", 7}, {"item-b", 3}});
    postByHand(fixture, 0);

    const auto reopened = fixture.buyoutFixture.openSettings();
    fixture.shop = fixture.makeShop(reopened.get());
    QCOMPARE(fixture.shop->earlierSessionPost().kind, EarlierPost::Kind::Known);
    QCOMPARE(fixture.shop->earlierSessionPost().items, 2);
    QVERIFY(fixture.shop->updates().empty());

    publishPricedItems(fixture, {{"item-a", 7}});
    postByHand(fixture, 1);
    QCOMPARE(ShopUpdateSummary(fixture.shop->updates().back()),
             QString("Shop update (by hand): 1 item posted to 1 thread; 0 added, 1 removed, 0 "
                     "repriced since the last post (2 items)."));
}

// A refused or failed update is recorded with why, and the post remembered
// is the last one that reached every thread.
void ShopTest::refusedAndFailedUpdatesLeaveTheRememberedPost()
{
    ShopFixture fixture;
    armForSubmission(fixture);
    publishPricedItems(fixture, {{"item-a", 7}});
    postByHand(fixture, 0);
    const LeagueSettings &settings = *fixture.buyoutFixture.leagueSettings;
    const QStringList remembered = rememberedIds(settings);
    const QString hash = settings.shopHash();
    publishPricedItems(fixture, {{"item-b", 2}});

    // Refused: no POESESSID.
    fixture.settings->setValue("session_id", "");
    fixture.shop->SubmitShopToForum(true);
    drainEvents();
    QCOMPARE(fixture.shop->updates().back().outcome, ShopUpdate::Outcome::Refused);
    QCOMPARE(ShopUpdateSummary(fixture.shop->updates().back()),
             QString("Shop update (by hand) refused: no POESESSID is set. Nothing was posted."));

    // Failed: the stash index could not be read.
    fixture.settings->setValue("session_id", "fake-poesessid");
    fixture.shop->SubmitShopToForum(true);
    fixture.rateLimiter->reject(1, RateLimit::FetchError::Kind::Http, "HTTP status 503");
    drainEvents();
    QCOMPARE(fixture.shop->updates().back().outcome, ShopUpdate::Outcome::Failed);
    QVERIFY2(ShopUpdateSummary(fixture.shop->updates().back())
                 .startsWith("Shop update (by hand) failed: Acquisition could not read your "
                             "stash tab list from pathofexile.com"),
             qPrintable(ShopUpdateSummary(fixture.shop->updates().back())));

    // Failed: the forum did not take the post.
    const int sent = fixture.networkManager->count();
    fixture.shop->SubmitShopToForum(true);
    fixture.rateLimiter->resolve(2, kStashIndexJson);
    drainEvents();
    fixture.networkManager->sent(sent).reply->finish({},
                                                     200,
                                                     QNetworkReply::NoError,
                                                     editThreadPage());
    fixture.scheduler.AdvanceBy(kEditToPostPause);
    QCOMPARE(fixture.networkManager->count(), sent + 2);
    fixture.networkManager->sent(sent + 1).reply->finish({},
                                                         500,
                                                         QNetworkReply::InternalServerError,
                                                         {});
    drainEvents();
    QCOMPARE(fixture.shop->updates().back().outcome, ShopUpdate::Outcome::Failed);
    QCOMPARE(ShopUpdateSummary(fixture.shop->updates().back()),
             QString("Shop update (by hand) failed: pathofexile.com answered the post with an "
                     "error (HTTP 500). 0 of 1 thread was confirmed updated; the post to thread "
                     "3445874 may have been saved, so update the shop again later; "
                     "the last post recorded stays as it was."));
    QVERIFY(ShopUpdateChangeLines(fixture.shop->updates().back()).isEmpty());

    QCOMPARE(fixture.shop->updates().size(), size_t(4));
    QCOMPARE(rememberedIds(settings), remembered);
    QCOMPARE(settings.shopHash(), hash);
}

// A post whose record cannot be written leaves neither the record nor the
// hash: the next update posts again, compared with the post the forum
// confirmed.
void ShopTest::failedWriteRemembersNeitherPostNorHash()
{
    ShopFixture fixture;
    armForSubmission(fixture);
    publishPricedItems(fixture, {{"item-a", 7}});
    QVERIFY(runOnSqliteFile(fixture.buyoutFixture.settingsPath(),
                            {"CREATE TRIGGER block_post BEFORE INSERT ON league_settings "
                             "WHEN NEW.key = 'shop_last_post' "
                             "BEGIN SELECT RAISE(FAIL, 'test: write blocked'); END"}));

    postByHand(fixture, 0);
    QCOMPARE(fixture.shop->updates().back().outcome, ShopUpdate::Outcome::Posted);
    QCOMPARE(fixture.buyoutFixture.data->Get("shop_hash"), QString(""));
    QCOMPARE(fixture.buyoutFixture.data->Get("shop_last_post"), QString(""));
    QCOMPARE(fixture.buyoutFixture.leagueSettings->shopHash(), QString(""));

    // The session compares with the post the forum confirmed (#521 review).
    postByHand(fixture, 1);
    QCOMPARE(fixture.shop->updates().back().earlier.kind, EarlierPost::Kind::Known);
}

// An automatic update that finds the last post's shop posts nothing, and
// says so.
void ShopTest::unchangedAutomaticUpdateIsRecorded()
{
    ShopFixture fixture;
    armForSubmission(fixture);
    publishPricedItems(fixture, {{"item-a", 7}});
    postByHand(fixture, 0);
    fixture.shop->SetAutoUpdate(true);
    const int sent = fixture.networkManager->count();

    fixture.shop->OnRefreshFinished(RefreshOutcome{CompletedRefresh{}});
    fixture.rateLimiter->resolve(1, kStashIndexJson);
    drainEvents();
    QCOMPARE(fixture.networkManager->count(), sent);
    QCOMPARE(fixture.shop->updates().size(), size_t(2));
    QCOMPARE(fixture.shop->updates().back().outcome, ShopUpdate::Outcome::Unchanged);
    QCOMPARE(ShopUpdateSummary(fixture.shop->updates().back()),
             QString("Shop update (automatic): nothing posted, the shop is unchanged since the "
                     "last post (1 item)."));
}

// An install that posted before #521 has the hash and no items: an update
// that finds the threads hold its shop remembers it, so the next change is
// compared with something.
void ShopTest::unchangedShopIsRememberedWhenNoPostIs()
{
    ShopFixture fixture;
    armForSubmission(fixture);
    publishPricedItems(fixture, {{"item-a", 7}});
    postByHand(fixture, 0);
    QVERIFY(runOnSqliteFile(fixture.buyoutFixture.settingsPath(),
                            {"DELETE FROM league_settings WHERE key = 'shop_last_post'"}));
    const auto reopened = fixture.buyoutFixture.openSettings();
    fixture.shop = fixture.makeShop(reopened.get());
    QCOMPARE(fixture.shop->earlierSessionPost().kind, EarlierPost::Kind::None);
    fixture.shop->SetAutoUpdate(true);
    const int sent = fixture.networkManager->count();

    fixture.shop->OnRefreshFinished(RefreshOutcome{CompletedRefresh{}});
    fixture.rateLimiter->resolve(1, kStashIndexJson);
    drainEvents();
    QCOMPARE(fixture.networkManager->count(), sent);
    QCOMPARE(fixture.shop->updates().back().outcome, ShopUpdate::Outcome::Unchanged);
    QCOMPARE(ShopUpdateSummary(fixture.shop->updates().back()),
             QString("Shop update (automatic): nothing posted, the shop matches the hash of the "
                     "last post; no record of that post's items was kept, so the 1 item listed "
                     "now is taken as the last post, posted at a time that is not known."));
    QCOMPARE(rememberedIds(*reopened), QStringList{"item-a b/o 7 chaos"});

    // When the threads were last posted is not known (#521 review): the
    // remembered post has no time, and is said to have none.
    const RememberedShopPost remembered = ReadShopPost(reopened->shopLastPost());
    QCOMPARE(std::get<ShopPost>(remembered).posted_at, std::optional<qint64>());
    {
        const auto later = fixture.buyoutFixture.openSettings();
        const auto next_session = fixture.makeShop(later.get());
        QCOMPARE(next_session->earlierSessionPost().kind, EarlierPost::Kind::Known);
        QCOMPARE(next_session->earlierSessionPost().posted_at, std::optional<qint64>());
        ShopHistoryDialog history(*next_session);
        auto *rows = history.findChild<QTreeWidget *>("shopUpdateRows");
        auto *detail = history.findChild<QPlainTextEdit *>("shopUpdateDetail");
        QVERIFY(rows && detail);
        QCOMPARE(rows->topLevelItemCount(), 1);
        QCOMPARE(rows->topLevelItem(0)->text(0), QString("unknown"));
        QCOMPARE(detail->toPlainText(),
                 QString("The last post before this session listed 1 item; when it was posted "
                         "is not known."));
    }

    publishPricedItems(fixture, {});
    postByHand(fixture, 2);
    QCOMPARE(ShopUpdateSummary(fixture.shop->updates().back()),
             QString("Shop update (by hand): 0 items posted to 1 thread; 0 added, 1 removed, 0 "
                     "repriced since the last post (1 item; when it was posted is not known)."));
}

// One priced item takes another's place, at the same price: the post would
// be the same text, since a link names a slot, not an item (T7). Nothing is
// posted, no change is reported and nothing is written, at any check: the
// remembered post is what a confirmed post listed, and the forum resolved
// the slot when it saved it. The swap is reported when a post next goes out
// (#521 review).
void ShopTest::swapAtTheSameSlotIsNotAChange()
{
    ShopFixture fixture;
    armForSubmission(fixture);
    publishPricedItems(fixture, {{"item-a", 7}});
    postByHand(fixture, 0);
    const LeagueSettings &settings = *fixture.buyoutFixture.leagueSettings;
    const auto posted_at = std::get<ShopPost>(ReadShopPost(settings.shopLastPost())).posted_at;
    const QString hash = settings.shopHash();
    const QString stored = settings.shopLastPost();
    QVERIFY(posted_at.has_value());
    fixture.shop->SetAutoUpdate(true);
    const int sent = fixture.networkManager->count();

    publishPricedItems(fixture, {{"item-b", 7}});
    for (size_t check = 1; check <= 3; ++check) {
        fixture.shop->OnRefreshFinished(RefreshOutcome{CompletedRefresh{}});
        fixture.rateLimiter->resolve(check, kStashIndexJson);
        drainEvents();
        const ShopUpdate &update = fixture.shop->updates().back();
        QCOMPARE(update.outcome, ShopUpdate::Outcome::Unchanged);
        QCOMPARE(ShopUpdateChangeLines(update), QStringList());
    }
    QCOMPARE(fixture.networkManager->count(), sent);
    QCOMPARE(settings.shopLastPost(), stored);
    QCOMPARE(fixture.buyoutFixture.data->Get("shop_last_post"), stored);
    QCOMPARE(rememberedIds(settings), QStringList{"item-a b/o 7 chaos"});
    QCOMPARE(std::get<ShopPost>(ReadShopPost(settings.shopLastPost())).posted_at, posted_at);
    QCOMPARE(settings.shopHash(), hash);

    publishPricedItems(fixture, {{"item-b", 9}});
    fixture.shop->OnRefreshFinished(RefreshOutcome{CompletedRefresh{}});
    fixture.rateLimiter->resolve(4, kStashIndexJson);
    drainEvents();
    completeForumSubmission(fixture, sent);
    const ShopUpdate &changed = fixture.shop->updates().back();
    QCOMPARE(changed.outcome, ShopUpdate::Outcome::Posted);
    QCOMPARE(ShopUpdateSummary(changed),
             QString("Shop update (automatic): 1 item posted to 1 thread; 1 added, 1 removed, 0 "
                     "repriced since the last post (1 item)."));
}

// The forum confirmed a post that could not be saved as the last post (#521
// review). The session compares with what the forum confirmed, and the next
// update posts again, as a hash that could not be saved always made it.
void ShopTest::confirmedPostIsTheBaselineWhenItCannotBeSaved()
{
    ShopFixture fixture;
    armForSubmission(fixture);
    publishPricedItems(fixture, {{"item-a", 7}});
    postByHand(fixture, 0);
    const QString stored_hash = fixture.buyoutFixture.data->Get("shop_hash");
    fixture.shop->SetAutoUpdate(true);
    QVERIFY(runOnSqliteFile(fixture.buyoutFixture.settingsPath(),
                            {"CREATE TRIGGER block_post BEFORE INSERT ON league_settings "
                             "WHEN NEW.key = 'shop_last_post' "
                             "BEGIN SELECT RAISE(FAIL, 'test: write blocked'); END"}));
    size_t request = 1;
    const auto automatic = [&] {
        const int sent = fixture.networkManager->count();
        fixture.shop->OnRefreshFinished(RefreshOutcome{CompletedRefresh{}});
        fixture.rateLimiter->resolve(request++, kStashIndexJson);
        drainEvents();
        if (fixture.networkManager->count() > sent) {
            completeForumSubmission(fixture, sent);
        }
        return ShopUpdateSummary(fixture.shop->updates().back());
    };

    publishPricedItems(fixture, {{"item-a", 9}});
    QCOMPARE(automatic(),
             QString("Shop update (automatic): 1 item posted to 1 thread; 0 added, 0 removed, 1 "
                     "repriced since the last post (1 item). It could not be saved as the last "
                     "post, so the next update posts it again; until then, this session compares "
                     "with it."));
    QCOMPARE(fixture.buyoutFixture.data->Get("shop_hash"), stored_hash);

    // The same items: posted again, with nothing changed from the confirmed
    // post.
    QCOMPARE(automatic(),
             QString("Shop update (automatic): 1 item posted to 1 thread; 0 added, 0 removed, 0 "
                     "repriced since the last post (1 item). It could not be saved as the last "
                     "post, so the next update posts it again; until then, this session compares "
                     "with it."));

    // Back to the price the stored hash was made from: the forum holds the
    // newer post, so this goes out, as a change from it.
    publishPricedItems(fixture, {{"item-a", 7}});
    QCOMPARE(automatic(),
             QString("Shop update (automatic): 1 item posted to 1 thread; 0 added, 0 removed, 1 "
                     "repriced since the last post (1 item). It could not be saved as the last "
                     "post, so the next update posts it again; until then, this session compares "
                     "with it."));
    QCOMPARE(ShopUpdateChangeLines(fixture.shop->updates().back()).join('\n'),
             QString(R"(repriced "Test Item", b/o 9 chaos to b/o 7 chaos, tab "Test Tab")"));
}

// A failure is worded by what the forum confirmed (#521 review, #527): a POST
// whose answer did not come, or was a page that does not say, may have been
// saved. The record, the status bar and the warning all say so.
void ShopTest::failedPostIsWordedByWhatWasConfirmed_data()
{
    QTest::addColumn<int>("status");
    QTest::addColumn<int>("error");
    QTest::addColumn<QByteArray>("body");
    QTest::addColumn<QString>("expected");
    QTest::addColumn<QString>("notice");
    QTest::addColumn<QString>("warning");
    // The log line that says, in HTTP terms, what the answer to the POST
    // was; written only for a post that was not confirmed.
    QTest::addColumn<QString>("logged");
    const QString unknown = "0 of 1 thread was confirmed updated; the post to thread 3445874 "
                            "may have been saved, so update the shop again later; the last "
                            "post recorded stays as it was.";
    // What an unconfirmed post shows: the reason in the status bar, and a
    // warning that says what is known.
    const auto unconfirmed = [](const QString &reason) {
        return QStringList{"Forum shop update not confirmed: " + reason,
                           "Acquisition could not confirm that your forum shop was updated.\n\n"
                               + reason
                               + "\n\nThe post to thread 3445874 may have been saved. Please "
                                 "update the shop again later."};
    };
    const auto refused = [](const QString &reason) {
        return QStringList{"Forum shop not updated: " + reason,
                           "Your forum shop was not updated.\n\n" + reason};
    };
    const auto row = [](const char *name,
                        int status,
                        int error,
                        const QByteArray &body,
                        const QString &expected,
                        const QStringList &told,
                        const QString &logged = {}) {
        QTest::newRow(name) << status << error << body << expected << told[0] << told[1] << logged;
    };

    const QString no_answer = "The forum did not answer (fake network error).";
    row("no answer",
        0,
        int(QNetworkReply::OperationCanceledError),
        {},
        "Shop update (by hand) failed: " + no_answer + " " + unknown,
        unconfirmed(no_answer),
        "Shop: the POST to thread 3445874 was not confirmed: no HTTP answer (fake network "
        "error)");
    const QString unexpected = "The forum answered the post for thread 3445874 with a page "
                               "Acquisition did not expect.";
    row("unexpected page",
        200,
        int(QNetworkReply::NoError),
        "<html>something else</html>",
        "Shop update (by hand) failed: " + unexpected + " " + unknown,
        unconfirmed(unexpected),
        "Shop: the POST to thread 3445874 was not confirmed: HTTP 200");
    // The forum's notice, answering the POST rather than the edit page
    // before it, can only be told from the thread's own page by its words
    // (#362): it is shown in them, and left not confirmed. The next update
    // reads the edit page first, which says what is wrong.
    const QString notice = "The forum answered the post for thread 3445874 with a page "
                           "Acquisition did not expect. It said: \"Permission Denied: You don't "
                           "have permission to access this area.\"";
    row("notice page",
        200,
        int(QNetworkReply::NoError),
        forumPage("permission-denied.html"),
        "Shop update (by hand) failed: " + notice + " " + unknown,
        unconfirmed(notice),
        "Shop: the POST to thread 3445874 was not confirmed: HTTP 200, page \"Permission "
        "Denied\"");
    // An error status from the server side may come from a gateway that
    // passed the post on and never heard the answer: unless the forum's own
    // page says it was not saved, the post may have been.
    const QByteArray gateway = "<html><head><title>502 Bad Gateway</title></head><body><center>"
                               "<h1>502 Bad Gateway</h1></center><hr><center>cloudflare</center>"
                               "</body></html>";
    for (const int code : {500, 502, 504}) {
        const QString reason = QString("pathofexile.com answered the post with an error (HTTP %1).")
                                   .arg(code);
        const QByteArray name = QString("HTTP %1").arg(code).toUtf8();
        row(name.constData(),
            code,
            int(QNetworkReply::InternalServerError),
            code == 500 ? QByteArray() : gateway,
            "Shop update (by hand) failed: " + reason + " " + unknown,
            unconfirmed(reason),
            QString("Shop: the POST to thread 3445874 was not confirmed: HTTP %1 (fake network "
                    "error)")
                .arg(code));
    }
    // The forum's 200 began and the connection closed before the page did.
    const QString cut_off = "The forum's answer to the post was cut off (fake network error).";
    row("interrupted 200",
        200,
        int(QNetworkReply::RemoteHostClosedError),
        {},
        "Shop update (by hand) failed: " + cut_off + " " + unknown,
        unconfirmed(cut_off),
        "Shop: the POST to thread 3445874 was not confirmed: HTTP 200 (fake network error)");

    const QString not_saved = "No thread was updated; the last post recorded stays as it was.";
    const QString refused_500 = "The forum refused the post (HTTP 500).";
    row("HTTP 500 with the forum's page",
        500,
        int(QNetworkReply::InternalServerError),
        itemNotFoundPage(),
        "Shop update (by hand) failed: " + refused_500 + " " + not_saved,
        refused(refused_500));
    const QString refused_400 = "The forum refused the post (HTTP 400).";
    row("refused",
        400,
        int(QNetworkReply::ProtocolInvalidOperationError),
        {},
        "Shop update (by hand) failed: " + refused_400 + " " + not_saved,
        refused(refused_400));
    const QString said = QString("The forum did not save the post for thread 3445874. It said: "
                                 "\"%1\"")
                             .arg(QString::fromUtf8(kItemNotFoundMessage));
    row("not saved",
        200,
        int(QNetworkReply::NoError),
        itemNotFoundPage(),
        "Shop update (by hand) failed: " + said + " " + not_saved,
        refused(said));
    row("session rejected",
        403,
        int(QNetworkReply::ContentAccessDenied),
        {},
        "Shop update (by hand) failed: Path of Exile rejected the POESESSID (the forum rejected "
        "the POST). "
            + not_saved,
        {"Forum shop not updated: Path of Exile rejected the POESESSID",
         "Path of Exile rejected the saved POESESSID. Acquisition has cleared it and disabled "
         "automatic forum updates as a precaution.\n\nNormal stash and character updates are "
         "unaffected."});
}

void ShopTest::failedPostIsWordedByWhatWasConfirmed()
{
    QFETCH(int, status);
    QFETCH(int, error);
    QFETCH(QByteArray, body);
    QFETCH(QString, expected);
    QFETCH(QString, notice);
    QFETCH(QString, warning);
    QFETCH(QString, logged);
    LogCapture log;
    ShopFixture fixture;
    armForSubmission(fixture);
    publishPricedItems(fixture, {{"item-a", 7}});
    QSignalSpy statuses(fixture.shop.get(), &Shop::StatusUpdate);
    QSignalSpy warnings(fixture.shop.get(), &Shop::UserWarning);
    fixture.shop->SubmitShopToForum(true);
    fixture.rateLimiter->resolve(0, kStashIndexJson);
    drainEvents();
    fixture.networkManager->sent(0).reply->finish({}, 200, QNetworkReply::NoError, editThreadPage());
    fixture.scheduler.AdvanceBy(kEditToPostPause);
    QCOMPARE(fixture.networkManager->count(), 2);
    fixture.networkManager->sent(1).reply->finish({},
                                                  status,
                                                  QNetworkReply::NetworkError(error),
                                                  body);
    drainEvents();
    QCOMPARE(fixture.shop->updates().back().outcome, ShopUpdate::Outcome::Failed);
    QCOMPARE(ShopUpdateSummary(fixture.shop->updates().back()), expected);
    QVERIFY(!statuses.isEmpty());
    QCOMPARE(statuses.last().at(1).toString(), notice);
    QVERIFY(!warnings.isEmpty());
    QCOMPARE(warnings.last().first().toString(), warning);
    const QStringList posts = logLines(log.text(), "Shop: the POST to thread");
    QCOMPARE(posts, logged.isEmpty() ? QStringList{} : QStringList{logged});
}

// A post the forum did not confirm may be on the forum (#527): the next
// automatic update posts again even when the shop is back to the last
// confirmed post's, and the stored hash is left as it was.
void ShopTest::unconfirmedPostIsPostedAgain()
{
    ShopFixture fixture;
    armForSubmission(fixture);
    publishPricedItems(fixture, {{"item-a", 7}});
    postByHand(fixture, 0);
    const QString stored_hash = fixture.buyoutFixture.data->Get("shop_hash");
    fixture.shop->SetAutoUpdate(true);

    // 9 is posted, and the post answers 502: the forum may hold the 9.
    publishPricedItems(fixture, {{"item-a", 9}});
    fixture.shop->OnRefreshFinished(RefreshOutcome{CompletedRefresh{}});
    fixture.rateLimiter->resolve(1, kStashIndexJson);
    drainEvents();
    fixture.networkManager->sent(2).reply->finish({}, 200, QNetworkReply::NoError, editThreadPage());
    fixture.scheduler.AdvanceBy(kEditToPostPause);
    QCOMPARE(fixture.networkManager->count(), 4);
    fixture.networkManager->sent(3).reply->finish({}, 502, QNetworkReply::InternalServerError, {});
    drainEvents();
    QCOMPARE(fixture.shop->updates().back().unconfirmed_thread, QString(kThread));
    QCOMPARE(fixture.buyoutFixture.data->Get("shop_hash"), stored_hash);

    // Back to the confirmed post's price: posted, not skipped as unchanged.
    publishPricedItems(fixture, {{"item-a", 7}});
    fixture.shop->OnRefreshFinished(RefreshOutcome{CompletedRefresh{}});
    fixture.rateLimiter->resolve(2, kStashIndexJson);
    drainEvents();
    QCOMPARE(fixture.networkManager->count(), 5);
    completeForumSubmission(fixture, 4);
    QCOMPARE(fixture.shop->updates().back().outcome, ShopUpdate::Outcome::Posted);
    QCOMPARE(fixture.buyoutFixture.data->Get("shop_hash"), stored_hash);
}

// An automatic update tells of a post that may have been saved even when a
// site error before any post has used up its warning this session (#527).
void ShopTest::unconfirmedPostWarnsApartFromASiteError()
{
    ShopFixture fixture;
    armForSubmission(fixture);
    publishPricedItems(fixture, {{"item-a", 7}});
    fixture.shop->SetAutoUpdate(true);
    QSignalSpy warnings(fixture.shop.get(), &Shop::UserWarning);

    // The edit page answers 502: nothing was posted.
    fixture.shop->OnRefreshFinished(RefreshOutcome{CompletedRefresh{}});
    fixture.rateLimiter->resolve(0, kStashIndexJson);
    drainEvents();
    fixture.networkManager->sent(0).reply->finish({}, 502, QNetworkReply::InternalServerError, {});
    drainEvents();
    QCOMPARE(warnings.count(), 1);
    QVERIFY(warnings.last().first().toString().startsWith("Your forum shop was not updated."));

    // The post answers 502: it may have been saved.
    fixture.shop->OnRefreshFinished(RefreshOutcome{CompletedRefresh{}});
    fixture.rateLimiter->resolve(1, kStashIndexJson);
    drainEvents();
    fixture.networkManager->sent(1).reply->finish({}, 200, QNetworkReply::NoError, editThreadPage());
    fixture.scheduler.AdvanceBy(kEditToPostPause);
    QCOMPARE(fixture.networkManager->count(), 3);
    fixture.networkManager->sent(2).reply->finish({}, 502, QNetworkReply::InternalServerError, {});
    drainEvents();
    QCOMPARE(warnings.count(), 2);
    QVERIFY(warnings.last().first().toString().startsWith(
        "Acquisition could not confirm that your forum shop was updated."));
}

// Of two threads, the first confirmed and the second's post unanswered.
void ShopTest::failedPostCountsTheThreadsConfirmed()
{
    ShopFixture fixture;
    armForSubmission(fixture);
    fixture.shop->SetThread({kThread, "1234567"});
    publishPricedItems(fixture, {{"item-a", 7}});
    fixture.shop->SubmitShopToForum(true);
    fixture.rateLimiter->resolve(0, kStashIndexJson);
    drainEvents();
    completeForumSubmission(fixture, 0);
    fixture.networkManager->sent(2).reply->finish({}, 200, QNetworkReply::NoError, editThreadPage());
    fixture.scheduler.AdvanceBy(kEditToPostPause);
    QCOMPARE(fixture.networkManager->count(), 4);
    fixture.networkManager->sent(3).reply->finish({}, 0, QNetworkReply::TimeoutError, {});
    drainEvents();
    QVERIFY2(ShopUpdateSummary(fixture.shop->updates().back())
                 .endsWith("1 of 2 threads was confirmed updated; the post to thread 1234567 may "
                           "have been saved, so update the shop again later; the last post "
                           "recorded stays as it was."),
             qPrintable(ShopUpdateSummary(fixture.shop->updates().back())));
}

// #526: each thread is given a page, so a thread listed twice would be
// posted and then overwritten. The list is refused and the user told; the
// threads stay as they were.
void ShopTest::repeatedThreadIsNotSet()
{
    ShopFixture fixture;
    fixture.shop->SetThread({"123", "456"});
    QSignalSpy warnings(fixture.shop.get(), &Shop::UserWarning);

    fixture.shop->SetThread({"123", "456", "123"});

    QCOMPARE(fixture.shop->threads(), QStringList({"123", "456"}));
    QCOMPARE(fixture.buyoutFixture.leagueSettings->shopThreads(), QString("123;456"));
    QCOMPARE(warnings.count(), 1);
    QVERIFY2(warnings.at(0).at(0).toString().contains("123"),
             qPrintable(warnings.at(0).at(0).toString()));
}

// #526: a list stored with a repeated thread (by an earlier version) is
// not posted, by hand or automatically; the user is told why.
void ShopTest::storedRepeatedThreadRefusesTheUpdate()
{
    ShopFixture fixture;
    armForSubmission(fixture);
    QVERIFY(fixture.buyoutFixture.leagueSettings->setShopThreads(QString("%1;%1").arg(kThread)));
    fixture.shop = fixture.makeShop();
    publishPricedItems(fixture, {{"item-a", 7}});
    QSignalSpy warnings(fixture.shop.get(), &Shop::UserWarning);

    fixture.shop->SubmitShopToForum(true);
    drainEvents();

    QCOMPARE(fixture.rateLimiter->futureCount(), size_t(0));
    QCOMPARE(fixture.networkManager->count(), 0);
    QCOMPARE(warnings.count(), 1);
    QCOMPARE(ShopUpdateSummary(fixture.shop->updates().back()),
             QString("Shop update (by hand) refused: thread %1 is listed more than once. "
                     "Nothing was posted.")
                 .arg(kThread));
}

// A priced item whose tab pathofexile.com's list does not have cannot be
// linked, and was left out of an automatic post with only an error in the
// log. The update counts it, and the user is told, once per session for an
// automatic update and each time for one by hand.
void ShopTest::itemsWithoutATabNumberAreCountedAndWarnedOnce()
{
    ShopFixture fixture;
    armForSubmission(fixture);
    const auto listed = std::make_shared<Item>(makeTestItem("item-listed"));
    const auto unlisted = std::make_shared<Item>(
        Item(emptyGameData(),
             makeTestWireItemWithId("item-unlisted"),
             makeTestStashLocation("stash00002", "New Tab", 3)));
    fixture.itemsManager->OnItemsRefreshed({listed, unlisted},
                                           {listed->location(), unlisted->location()},
                                           false);
    fixture.buyoutFixture.manager->Set(*listed, makeChaosBuyout(1));
    fixture.buyoutFixture.manager->Set(*unlisted, makeChaosBuyout(2));
    fixture.shop->SetAutoUpdate(true);
    QSignalSpy warnings(fixture.shop.get(), &Shop::UserWarning);

    fixture.shop->OnRefreshFinished(RefreshOutcome{CompletedRefresh{}});
    fixture.rateLimiter->resolve(0, kStashIndexJson);
    drainEvents();
    completeForumSubmission(fixture, 0);
    const ShopUpdate &first = fixture.shop->updates().back();
    QCOMPARE(first.outcome, ShopUpdate::Outcome::Posted);
    QCOMPARE(first.listed, 1);
    QCOMPARE(first.left_out_unlinked, 1);
    QCOMPARE(ShopUpdateSummary(first),
             QString("Shop update (automatic): 1 item posted to 1 thread; no earlier post recorded "
                     "to compare with. 1 item was left out because their tab is not in "
                     "pathofexile.com's list of your tabs."));
    QCOMPARE(warnings.count(), 1);
    QVERIFY2(warnings.first().first().toString().contains("1 priced item(s)"),
             qPrintable(warnings.first().first().toString()));

    // The next automatic update leaves it out again, and does not say so
    // again; one by hand does.
    fixture.shop->OnRefreshFinished(RefreshOutcome{CompletedRefresh{}});
    fixture.rateLimiter->resolve(1, kStashIndexJson);
    drainEvents();
    QCOMPARE(fixture.shop->updates().back().outcome, ShopUpdate::Outcome::Unchanged);
    QCOMPARE(fixture.shop->updates().back().left_out_unlinked, 1);
    QCOMPARE(warnings.count(), 1);
    postByHand(fixture, 2);
    QCOMPARE(warnings.count(), 2);
}

namespace {

    // Publishes "moved" in the tab "Dump" and then, as a refresh of the
    // tab "Shelf" alone does, in that tab too; "staying" is in "Dump".
    // Both are priced, and kTwoTabsIndexJson numbers both tabs.
    ItemLocation dumpTab()
    {
        return makeTestStashLocation("stash-dump", "Dump", 0);
    }
    ItemLocation shelfTab()
    {
        return makeTestStashLocation("stash-shlf", "Shelf", 1);
    }
    constexpr const char *kTwoTabsIndexJson
        = R"({"tabs":[{"n":"Dump","i":0,"id":"stash-dump"},{"n":"Shelf","i":1,"id":"stash-shlf"}]})";

    std::shared_ptr<Item> itemIn(const char *id, const ItemLocation &tab)
    {
        return std::make_shared<Item>(Item(emptyGameData(), makeTestWireItemWithId(id), tab));
    }

    void publishMovedItem(ShopFixture &fixture)
    {
        const auto moved = itemIn("moved", dumpTab());
        const auto staying = itemIn("staying", dumpTab());
        fixture.itemsManager->OnItemsRefreshed({moved, staying}, {dumpTab(), shelfTab()}, false);
        fixture.buyoutFixture.manager->Set(*moved, makeChaosBuyout(7));
        fixture.buyoutFixture.manager->Set(*staying, makeChaosBuyout(3));
        fixture.itemsManager->OnTabRefreshed(shelfTab(), {itemIn("moved", shelfTab())});
    }

} // namespace

// The post lists neither copy. The log names the item and both tabs, since
// which one the item left is not known: when the shop is evaluated, not
// when a capture is taken; again for each update by hand; for automatic
// ones not again while it stays so.
void ShopTest::itemInTwoTabsIsHeldBackAndSaidSo()
{
    const QString prefix = "Shop: not listing ";
    const QString held_back = " 1 item was left out because it is in more than one tab; the log "
                              "names the tabs to refresh.";
    ShopFixture fixture;
    armForSubmission(fixture);
    fixture.shop->SetAutoUpdate(true);
    publishMovedItem(fixture);
    QSignalSpy warnings(fixture.shop.get(), &Shop::UserWarning);
    LogCapture log(spdlog::level::warn);

    fixture.shop->OnRefreshFinished(RefreshOutcome{CompletedRefresh{}});
    QCOMPARE(logLines(log.text(), prefix), QStringList());
    fixture.rateLimiter->resolve(0, kTwoTabsIndexJson);
    drainEvents();
    QString posted;
    completeForumSubmission(fixture, 0, &posted);
    QVERIFY2(posted.contains("3 chaos"), qPrintable(posted));
    QVERIFY2(!posted.contains("7 chaos"), qPrintable(posted));
    const QStringList lines = logLines(log.text(), prefix);
    QCOMPARE(lines.size(), 1);
    QVERIFY2(lines.first().contains(R"(tab #1, "Dump"; tab #2, "Shelf")"),
             qPrintable(lines.first()));
    QVERIFY2(lines.first().contains(fixture.itemsManager->items().front()->PrettyName()),
             qPrintable(lines.first()));
    QVERIFY2(ShopUpdateSummary(fixture.shop->updates().back()).endsWith(held_back),
             qPrintable(ShopUpdateSummary(fixture.shop->updates().back())));
    QCOMPARE(warnings.count(), 0);

    // Automatic again, nothing changed: counted, not logged a second time.
    fixture.shop->OnRefreshFinished(RefreshOutcome{CompletedRefresh{}});
    fixture.rateLimiter->resolve(1, kTwoTabsIndexJson);
    drainEvents();
    QCOMPARE(fixture.shop->updates().back().outcome, ShopUpdate::Outcome::Unchanged);
    QVERIFY(ShopUpdateSummary(fixture.shop->updates().back()).endsWith(held_back));
    QCOMPARE(logLines(log.text(), prefix).size(), 1);

    // By hand: said again.
    fixture.shop->SubmitShopToForum();
    fixture.rateLimiter->resolve(2, kTwoTabsIndexJson);
    drainEvents();
    QCOMPARE(logLines(log.text(), prefix).size(), 2);

    // The old tab is refreshed: the item is posted from its new place.
    fixture.itemsManager->OnTabRefreshed(dumpTab(), {itemIn("staying", dumpTab())});
    fixture.shop->OnRefreshFinished(RefreshOutcome{CompletedRefresh{}});
    fixture.rateLimiter->resolve(3, kTwoTabsIndexJson);
    drainEvents();
    completeForumSubmission(fixture, 2, &posted);
    QVERIFY2(posted.contains("7 chaos") && posted.contains("Stash2"), qPrintable(posted));
    QVERIFY(!ShopUpdateSummary(fixture.shop->updates().back()).contains("left out"));
    QCOMPARE(logLines(log.text(), prefix).size(), 2);
}

void ShopTest::copyLeavesOutAnItemInTwoTabs()
{
    ShopFixture fixture;
    armForSubmission(fixture);
    publishMovedItem(fixture);
    QSignalSpy statuses(fixture.shop.get(), &Shop::StatusUpdate);
    LogCapture log(spdlog::level::warn);

    const QString copied = copiedPages(fixture, kTwoTabsIndexJson, 0).join("");
    QVERIFY2(copied.contains("3 chaos"), qPrintable(copied));
    QVERIFY2(!copied.contains("7 chaos"), qPrintable(copied));
    QCOMPARE(lastStatus(statuses),
             QString("Shop copied to the clipboard: 1 page; 1 item(s) left out, they are in more "
                     "than one tab (the log names them)"));
    QCOMPARE(logLines(log.text(), "Shop: not listing ").size(), 1);
}

void ShopTest::heldBackWarningTellsTheTabsApart_data()
{
    QTest::addColumn<ItemLocation>("one");
    QTest::addColumn<ItemLocation>("other");
    QTest::addColumn<QString>("places");

    // The tabs' headers, as the item tree shows them.
    QTest::newRow("two tabs of one label")
        << makeTestStashLocation("stash-dump", "Dump", 0)
        << makeTestStashLocation("stash-shlf", "Dump", 4) << R"((tab #1, "Dump"; tab #5, "Dump"))";
    // Sub-tabs are shown, and refreshed, as the one tab they are in.
    ItemLocation first = makeTestStashLocation("stash-dump", "Maps", 2);
    ItemLocation second = first;
    first.setFetchId("sub-tab-1");
    second.setFetchId("sub-tab-2");
    QTest::newRow("two sub-tabs of one tab")
        << first << second << R"((2 places in tab #3, "Maps"))";
}

void ShopTest::heldBackWarningTellsTheTabsApart()
{
    QFETCH(const ItemLocation, one);
    QFETCH(const ItemLocation, other);
    QFETCH(const QString, places);
    ShopFixture fixture;
    armForSubmission(fixture);
    const auto item = itemIn("moved", one);
    fixture.itemsManager->OnItemsRefreshed({item, itemIn("moved", other)}, {one, other}, false);
    fixture.buyoutFixture.manager->Set(*item, makeChaosBuyout(7));
    LogCapture log(spdlog::level::warn);

    copiedPages(fixture, kTwoTabsIndexJson, 0);
    const QStringList lines = logLines(log.text(), "Shop: not listing ");
    QCOMPARE(lines.size(), 1);
    QVERIFY2(lines.first().contains(places), qPrintable(lines.first()));
}

void ShopTest::itemMarkedDoNotIndexIsLeftOutAndCounted()
{
    ShopFixture fixture;
    armForSubmission(fixture);
    const auto marked = [](const char *id) {
        poe::Item wire = makeTestWireItemWithId(id);
        wire.note = "~skip ";
        return std::make_shared<Item>(Item(emptyGameData(), wire, dumpTab()));
    };
    const auto priced = marked("marked-priced");
    const auto listed = itemIn("listed", dumpTab());
    fixture.itemsManager->OnItemsRefreshed({priced, marked("marked-unpriced"), listed},
                                           {dumpTab()},
                                           false);
    fixture.buyoutFixture.manager->Set(*priced, makeChaosBuyout(7));
    fixture.buyoutFixture.manager->Set(*listed, makeChaosBuyout(3));

    fixture.shop->SubmitShopToForum();
    fixture.rateLimiter->resolve(0, kTwoTabsIndexJson);
    drainEvents();
    QString posted;
    completeForumSubmission(fixture, 0, &posted);
    QVERIFY2(posted.contains("3 chaos"), qPrintable(posted));
    QVERIFY2(!posted.contains("7 chaos"), qPrintable(posted));
    const QString summary = ShopUpdateSummary(fixture.shop->updates().back());
    QVERIFY2(summary.endsWith(
                 " 1 priced item was left out because it is marked \"Do not index\" in "
                 "the game."),
             qPrintable(summary));

    // A copy whose every priced item is marked says why it is empty.
    QVERIFY(fixture.buyoutFixture.manager->Set(*listed, Buyout()));
    QSignalSpy statuses(fixture.shop.get(), &Shop::StatusUpdate);
    QCOMPARE(copiedPages(fixture, kTwoTabsIndexJson, 1), QStringList());
    QCOMPARE(lastStatus(statuses),
             QString("Shop not copied; 1 priced item(s) left out, marked \"Do not index\" in the "
                     "game"));
}

// Info: one line for each update and none for an item. Debug: one for each
// item added, removed or repriced. Trace: one for each item posted. No
// level logs the POESESSID.
void ShopTest::updateIsLoggedByLevel()
{
    for (const auto level : {spdlog::level::info, spdlog::level::debug, spdlog::level::trace}) {
        ShopFixture fixture;
        armForSubmission(fixture);
        LogCapture log(level);
        publishPricedItems(fixture, {{"item-a", 7}, {"item-b", 3}, {"item-c", 1}});
        postByHand(fixture, 0);
        publishPricedItems(fixture, {{"item-a", 9}, {"item-d", 4}});
        postByHand(fixture, 1);

        const QString text = log.text();
        const QString name = spdlog::level::to_string_view(level).data();
        QVERIFY2(!text.contains("fake-poesessid"), qPrintable(text));
        QCOMPARE(logLines(text, "Shop update (by hand):").size(), 2);
        const QStringList changes = logLines(text, "Shop update: added ")
                                    + logLines(text, "Shop update: removed ")
                                    + logLines(text, "Shop update: repriced ");
        const QStringList posted = logLines(text, "Shop update: posted ");
        QCOMPARE(changes.size(), level == spdlog::level::info ? 0 : 4);
        QCOMPARE(posted.size(), level == spdlog::level::trace ? 5 : 0);
        if (level != spdlog::level::info) {
            QVERIFY2(changes.filter(R"(, b/o 3 chaos, tab "Test Tab")").size() == 1,
                     qPrintable(name + '\n' + changes.join('\n')));
        }
    }
}

ACQ_TEST_MAIN(ShopTest)
#include "tst_shop.moc"
