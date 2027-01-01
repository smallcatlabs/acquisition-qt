// SPDX-License-Identifier: GPL-3.0-or-later
// Decisions: M2

#include <QTest>

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QEventLoop>
#include <QSettings>
#include <QSqlDatabase>
#include <QSqlQuery>

#include <algorithm>
#include <atomic>
#include <memory>
#include <set>
#include <sstream>
#include <stdexcept>
#include <stop_token>
#include <thread>
#include <utility>

#include <spdlog/sinks/ostream_sink.h>
#include <spdlog/spdlog.h>

#include "appsettings.h"
#include "cacheload.h"
#include "datastore/characterrepo.h"
#include "datastore/stashrepo.h"
#include "datastore/userstore.h"
#include "fakeapiclient.h"
#include "fakenetworkmanager.h"
#include "fakescheduler.h"
#include "gamedata.h"
#include "itemsmanager.h"
#include "poe/poeapiclient.h"
#include "ratelimit/gate.h"
#include "ratelimit/ratelimiter.h"
#include "refreshworker.h"
#include "testfixtures.h"
#include "testsuite.h"
#include "util/json_readers.h"
#include "util/networkmanager.h"
#include "workertestaccess.h"

// Offline update-cycle tests for RefreshWorker, driven through a fake
// typed API facade. They pin what cannot be produced reliably by hand against
// the live API: a failed update loses nothing, the next one starts clean, and a
// straggler from a failed update touches nothing of the next (F28); and no
// character is fetched twice (F48). The labels beside the slots (W-*, P-*) are
// the pins named in docs/design/network-redesign-phase5-verification.md.
//
// The worker's request building and endpoint labels are not pinned here;
// they belong to the facade and are pinned in tst_poeapiclient. What these
// tests pin is what the worker asked for, in domain terms.

// NOTE: this class must be declared before the JSON helpers below: moc's
// lexer treats the // in a raw string literal (the icon URL) as a comment
// and loses any Q_OBJECT class that follows.
class WorkerUpdateTest : public QObject
{
    Q_OBJECT

private slots:
    void failedUpdateKeepsItemsIntact();
    void failedUpdateDoesNotLeakIntoTheNext();
    void partialUpdateDoesNotDuplicateCharacters();
    // #418: a character whose only items are its guardian's or Wickerman's.
    void containerOnlyCharacterKeepsItsItemsAcrossACharacterList_data();
    void containerOnlyCharacterKeepsItsItemsAcrossACharacterList();
    void refreshSelectedOnAGuardianItemFetchesTheCharacter();
    void renamedTabMetadataRefreshesWithoutFetch();
    void vanishedMapChildItemsAreRemovedOnParentRefresh();
    void failedUpdateDoesNotRebasePublishedLocations();
    void partialRefreshSkipsNeverFetchedTabs();
    void partialRefreshFetchesChildrenOfSelectedMapParent();
    void savedSubTabsStayWhenTheirOptionIsOff_data();
    void savedSubTabsStayWhenTheirOptionIsOff();
    void subTabGoneFromTheGameIsRemovedWhateverTheOption_data();
    void subTabGoneFromTheGameIsRemovedWhateverTheOption();
    void datastoreFollowsServerDeletions();
    void datastoreFollowsCharacterDeletions();

    // Direct FakePoeApiClient harness pins: the stopped-straggler settlement
    // and cross-update-overlap identity rules the fake enforces, pinned against
    // the fake in isolation. The worker-level behavior that relies on them is
    // pinned separately; these keep the harness contract honest on its own.
    void fakeSettlesStoppedStragglersCanceledExactlyOnce();
    void fakeTreatsCrossUpdateIdentityOverlapAsLive();

    // Task lifecycle, update identity, and the deferred sweep.
    void everyCallInAnUpdateSharesOneTokenAndTheNextUpdateGetsAFreshOne(); // W-TOKEN
    void readyFirstListRunsInlineWithoutCorruptingCounters();              // W-INIT (success)
    void readyFirstListErrorAbortsLeavingTheSecondListAStraggler();        // W-INIT (error)
    void exceptionalFetchIsCaughtAndAbortsTheUpdate();                     // W-THROW
    void handlerExceptionAbortsToIdleInsteadOfWedging();                   // W-THROW (handler)
    void rootOrchestrationExceptionAbortsToIdle();                         // W-THROW (root)
    void completionsScheduleADeferredSweepThatReclaimsFinishedHandles();   // W-SWEEP

    // Staged batching (F56): both lists and each lane's whole content batch go
    // out without worker-side serialization, folder and Map children batch
    // correctly, source order is preserved per lane, and a stopped sibling
    // resumes safely.
    void stagedBatchesRunConcurrentlyPreservingLaneOrder();            // W-F56-*
    void stoppedSiblingResumesCanceledAndMutatesNothing();             // W-ER1
    void listFailureWithSiblingContentInFlightTerminatesCleanly();     // W-ER1 (list lane)
    void readyContentBatchWaitsForTheHandlerThatLaunchedIt();          // W-INIT (content)
    void readyContentErrorStillLaunchesTheRestOfTheBatch();            // W-INIT (content error)
    void readyChildWaitsForItsParentsHandler();                        // W-INIT (child)
    void readyChildErrorStillLaunchesTheRestAndParentStaysRetryable(); // W-INIT (child error)
    void failureKeepsProgressMonotonicWithOneTerminalTransition();     // P-STATUS / P-FAILURE
    void tabsOnlyRequestsBothListsButNoContent();                      // P-SELECTION (TabsOnly)

    // The update token is the sole identity: a successful straggler from a
    // failed update must not touch a subsequent active update's state. Every
    // fetch coroutine asks the post-await gate (ProcessIfLive) itself, and
    // names the token it asks with, so each has its own pin: one that asked
    // with the active update's token would pass the others (the mutants
    // REF10 to REF13).
    void oldSuccessfulStragglerDoesNotCorruptASubsequentUpdate();          // W-IDENTITY (stash)
    void oldSuccessfulCharacterStragglerDoesNotCorruptASubsequentUpdate(); // W-IDENTITY (character)
    void oldSuccessfulStashListStragglerDoesNotCorruptASubsequentUpdate(); // W-IDENTITY (stash list)
    void oldSuccessfulCharacterListStragglerDoesNotCorruptASubsequentUpdate(); // W-IDENTITY (character list)
    // #693: a reply is handled alone. One that arrives while another is being
    // handled waits for it.
    void replyThatArrivesWhileAnotherIsBeingHandledWaitsForIt();
    void replyThatWaitedCannotCompleteTheUpdateBeforeTheChildrenAreCounted(); // F27
    void updateCompletesOnceAfterTheReplyThatWaited();
    void repliesThatWaitedAreHandledInTheOrderTheyArrived();
    void failureThatArrivesWhileAReplyIsBeingHandledWaitsItsTurn_data();
    void failureThatArrivesWhileAReplyIsBeingHandledWaitsItsTurn();
    void replyWhoseTurnComesAfterItsUpdateFailedIsDiscarded();
    void replyOfAnUpdateThatIsOverDoesNotWait();
    void replyThatWaitedAndCannotBeBuiltEndsTheUpdateAndTheRestAreDiscarded();
    void updateAskedForWhileRepliesWaitIsRefused();

    // The active update refuses a concurrent one, a failed/stopped list emits
    // no authoritative-list signals, and reply-discovered children are accepted
    // on Folder and Unique parents (the generic path accepts them on all three
    // parent types, F49/F53).
    void updateDuringActiveUpdateRefusesWithoutDisturbingIt();   // P-REFUSE
    void failedOrStoppedListEmitsNoListSignals();                // P-LIST-SIGNALS (neg)
    void folderReplyChildrenAreFetchedButNotReconciled();        // Folder reply children
    void uniqueReplyChildrenAreFetchedAndReconciled();           // Unique reply children
    void appliedReplySurvivesLaterFailureInMemoryAndDatastore(); // P-APPLIED
    // #573 (F62): only an accepted reply is persisted, and it is persisted
    // before its delta goes out.
    void stashReplyWhoseItemsCannotBeBuiltIsNotPersisted();
    void characterReplyWhoseItemsCannotBeBuiltIsNotPersisted();
    void acceptedReplyIsPersistedBeforeItsDelta();
    void folderReplyIsPersistedThoughItsItemsAreNotKept();

    // The presentation-lane delta contract (D3), both halves: the worker's
    // emits and the published-copy application.
    void deltaMatchesAppliedReplacement();
    void parentReplyReconcilesChildrenAgainstExpectedSet();

    // The published-state contract (D6), scoped per-delta pricing (D7), and the
    // documented D2 transient.
    void publishedStateIsSnapshotPlusAppliedDeltas();
    void emptyDeltaEmptiesFetchSourceOnly();
    void reconcileErasesGhostsAcrossFailedUpdates();
    void scopedPricingConvergesToFinalPass();
    void scopedPricingIsFailSafeAcrossFailedUpdate();
    void parentBucketMayMixChildGenerationsMidRefresh();

    // The typed terminal event (D4).
    void terminalEventExactlyOncePerUpdate();
    void deltasNeverFollowTerminalEvent();
    void terminalFanOutRefusesReentrantUpdate();
    void failedUpdateLastSignalsRefuseReentrantUpdate();
    // #575: a throw out of the terminal delivery leaves the worker Idle.
    void throwOutOfCompletedDeliveryLeavesTheWorkerIdle();
    void throwOutOfFailedDeliveryLeavesTheWorkerIdle();

    // The skip policy (D5): Parse failures on content fetches skip and
    // continue; everything else stays terminal.
    void parseFailureSkipsTabAndUpdateCompletes();
    void missingStashWrapperSkipsTab();
    void missingCharacterWrapperSkipsTab();

    // Folder-tree D12: worker guards for folders.
    void folderItemsAreDiscardedWithWarning();
    void misfiledFolderChildWarns();
    void folderReplyChildDisplaysUnderItsOwnTab();
    // Folder-tree D10: the checked selection's folder rule.
    void checkedSelectionIncludesFoldersOfCheckedMembers();

    // #260: the cache load and a live refresh build the same items.
    void cacheLoadAndLiveRefreshBuildTheSameItems();

    // #299: the worker fetches as the session's identity.
    void updateUsesTheSessionIdentity();

    // #294: how the start-up cache load seeds the worker.
    void seedRefusesASecondLoad();
    void stoppedLoadSeedsNothing();

    // #259: a failed update's status line names what went wrong, through the
    // real facade and hub.
    void failedUpdateStatusNamesTheError();
    void timedOutRequestSaysTheServerDidNotAnswer();
    void rateLimitedSetupDoesNotClaimNoRetryTime();

    // #279: the auto-refresh timer never notifies and never queues.
    void timerTickDuringUpdateIsDroppedQuietly();
    void timerTickWhileInitializingKeepsTheUsersQueuedRequest();
    void timerTickWhenIdleRefreshesCheckedTabs();
    void timerTickWithoutAnActiveLoginIsDropped();

    // #358: an update that would fetch nothing is refused before it starts.
    void refreshCheckedWithNothingCheckedIsRefused();
    void refreshSelectedOfAnUnlistedTabIsRefused();
    void refreshWithNoTabsKnownSaysToRefreshAll();
    void uncheckedPricedTabIsStillRefreshed();
    // #295: a cache seed that did not load drops no manual tab price.
    void unloadedSeedKeepsManualTabPrices_data();
    void unloadedSeedKeepsManualTabPrices();
    void refreshOfOneListKeepsManualPricesOfTheOther();

    // #653: an item id is published under one fetch source. A reply that
    // brings an item another source still holds takes it from that source.
    void movedItemIsPublishedOnceUnderTheTabItWentTo();
    void sourceThatLosesAnItemGetsItsOwnDelta();
    void itemMovesFromATabToACharacterAndBack();
    void itemsLeavingTwoTabsInOneReplyLeaveBoth();
    void itemLeavingAMapChildGetsItsDeltaUnderTheMapTab();
    void movedItemIsNeverPublishedTwiceWhenBothItsTabsAreFetched_data();
    void movedItemIsNeverPublishedTwiceWhenBothItsTabsAreFetched();
    void itemInTwoRepliesOfOneUpdateIsWhereTheLaterReplyHasIt_data();
    void itemInTwoRepliesOfOneUpdateIsWhereTheLaterReplyHasIt();
    void failedUpdateKeepsTheMoveItsAcceptedReplyMade();
    void itemInTwoStoredRepliesStartsWhereTheLaterOneHasIt_data();
    void itemInTwoStoredRepliesStartsWhereTheLaterOneHasIt();
    void replyThatIsNotAcceptedMovesNothing_data();
    void replyThatIsNotAcceptedMovesNothing();
    void itemWithoutAnIdStaysInBothSources();
    void itemOfADeletedTabIsPublishedTwiceUntilTheSnapshot();
    void replyThatArrivesInsideTheDeltaOfATabThatLostAnItemIsHandledAfterTheReplyUnderWay_data();
    void replyThatArrivesInsideTheDeltaOfATabThatLostAnItemIsHandledAfterTheReplyUnderWay();
    void failureAfterTheDeltaOfATabThatLostAnItemLeavesTheWorkersItemsWhole();
    void itemGoneFromItsTabIsForgottenByTheIndex();
    void replyDoesNotLayTheWholeIndexOutAgain();
};

namespace {

    constexpr const char *kRealm = "pc";
    constexpr const char *kLeague = "Worker Update League";

    QString itemJson(const QString &id)
    {
        return QString(R"({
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
            .arg(id);
    }

    QString itemJsonWithNote(const QString &id, const QString &note)
    {
        return QString(R"({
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
            "note": "%2",
            "x": 0,
            "y": 0
        })")
            .arg(id, note);
    }

    QByteArray stashJsonWithItems(const QString &id,
                                  const QString &name,
                                  unsigned index,
                                  const QString &items_json)
    {
        return QString(R"({"id":"%1","name":"%2","type":"PremiumStash","index":%3,"items":[%4]})")
            .arg(id, name, QString::number(index), items_json)
            .toUtf8();
    }

    QString joinItems(const QStringList &item_ids)
    {
        QStringList parts;
        for (const auto &id : item_ids) {
            parts.append(itemJson(id));
        }
        return parts.join(",");
    }

    QByteArray stashJson(const QString &id,
                         const QString &name,
                         unsigned index,
                         const std::optional<QStringList> &item_ids = {},
                         const QString &type = "PremiumStash",
                         const QString &parent = {},
                         const QList<QByteArray> &children = {})
    {
        QString json = QString(R"({"id":"%1","name":"%2","type":"%3","index":%4)")
                           .arg(id, name, type, QString::number(index));
        if (!parent.isEmpty()) {
            json += QString(R"(,"parent":"%1")").arg(parent);
        }
        if (item_ids) {
            json += QString(R"(,"items":[%1])").arg(joinItems(*item_ids));
        }
        if (!children.isEmpty()) {
            QByteArrayList list(children.cbegin(), children.cend());
            json += R"(,"children":[)" + list.join(",") + "]";
        }
        json += "}";
        return json.toUtf8();
    }

    // The JSON helpers stay because the datastore seeding path needs them.
    // The network side does not: the worker suite drives a typed facade
    // fake, so responses are domain objects, not bytes. These turn one into
    // the other so a test can express both sides the same way.
    poe::StashTab stashOf(const QByteArray &json)
    {
        const auto stash = json::readStash(json);
        if (!stash) {
            qFatal("test bug: stashOf() could not read the stash json");
        }
        return *stash;
    }

    std::vector<poe::StashTab> stashList(const QList<QByteArray> &stashes)
    {
        std::vector<poe::StashTab> list;
        for (const auto &stash : stashes) {
            list.push_back(stashOf(stash));
        }
        return list;
    }

    QByteArray characterJson(const QString &id,
                             const QString &name,
                             const std::optional<QStringList> &item_ids = {})
    {
        QString json
            = QString(
                  R"({"id":"%1","name":"%2","realm":"%3","class":"Witch","league":"%4","level":1,"experience":0)")
                  .arg(id, name, kRealm, kLeague);
        if (item_ids) {
            json += QString(R"(,"equipment":[%1])").arg(joinItems(*item_ids));
        }
        json += "}";
        return json.toUtf8();
    }

    // A real reply's guardian (character-guardian.json) or Wickerman (character-wickerman.json)
    // on a character of this test's league with no items of its own.
    poe::Character containerOnlyCharacter(const QString &id,
                                          const QString &name,
                                          const QString &file_name = "character-guardian.json")
    {
        auto character = json::readCharacter(readScene(file_name));
        if (!character
            || ((!character->guardian || character->guardian->empty())
                && (!character->wickerman || character->wickerman->empty()))) {
            qFatal("test bug: %s has neither a guardian nor a Wickerman", qPrintable(file_name));
        }
        character->id = id;
        character->name = name;
        character->realm = kRealm;
        character->league = kLeague;
        character->equipment.reset();
        character->inventory.reset();
        character->rucksack.reset();
        character->jewels.reset();
        return *character;
    }

    // A real reply's stash tab (a scene), twice: as the stash list names it,
    // without its items, and as the reply to its own fetch.
    struct SceneStash
    {
        poe::StashTab listed;
        poe::StashTab content;
    };
    SceneStash sceneStash(const QString &file_name)
    {
        const auto stash = json::readStash(readScene(file_name));
        if (!stash || !stash->items || stash->items->empty()) {
            qFatal("test bug: %s is not a stash with items", qPrintable(file_name));
        }
        SceneStash scene{*stash, *stash};
        scene.listed.items.reset();
        return scene;
    }

    // A real reply's character (a scene) as a character list names it: the
    // seven fields of a list's entry and none of its items, in this test's
    // league, since the worker fetches only the characters of its league.
    poe::Character listedSceneCharacter(const QString &file_name)
    {
        const auto character = json::readCharacter(readScene(file_name));
        if (!character) {
            qFatal("test bug: %s is not a character", qPrintable(file_name));
        }
        poe::Character listed;
        listed.id = character->id;
        listed.name = character->name;
        listed.realm = character->realm;
        listed.class_ = character->class_;
        listed.league = kLeague;
        listed.level = character->level;
        listed.experience = character->experience;
        return listed;
    }

    poe::Character characterOf(const QByteArray &json)
    {
        const auto character = json::readCharacter(json);
        if (!character) {
            qFatal("test bug: characterOf() could not read the character json");
        }
        return *character;
    }

    std::vector<poe::Character> characterList(const QList<QByteArray> &characters)
    {
        std::vector<poe::Character> list;
        for (const auto &character : characters) {
            list.push_back(characterOf(character));
        }
        return list;
    }

    // Captures what the default logger writes at warn and above while in
    // scope (folder-tree D12's warnings), then restores the previous
    // default logger. Tests only: production sinks go through the main
    // logger's hub (F42) and are never touched here.
    class ScopedLogCapture
    {
    public:
        ScopedLogCapture()
            : m_previous(spdlog::default_logger())
        {
            auto sink = std::make_shared<spdlog::sinks::ostream_sink_mt>(m_stream);
            sink->set_pattern("%v");
            auto logger = std::make_shared<spdlog::logger>("worker-update-capture", sink);
            logger->set_level(spdlog::level::warn);
            spdlog::set_default_logger(logger);
        }
        ~ScopedLogCapture() { spdlog::set_default_logger(m_previous); }
        ScopedLogCapture(const ScopedLogCapture &) = delete;
        ScopedLogCapture &operator=(const ScopedLogCapture &) = delete;

        // The captured lines containing every one of `needles`.
        QStringList lines(const QStringList &needles) const
        {
            QStringList matched;
            const auto all = QString::fromStdString(m_stream.str()).split('\n', Qt::SkipEmptyParts);
            for (const QString &line : all) {
                bool hit = true;
                for (const QString &needle : needles) {
                    hit = hit && line.contains(needle);
                }
                if (hit) {
                    matched.append(line);
                }
            }
            return matched;
        }

    private:
        std::ostringstream m_stream;
        std::shared_ptr<spdlog::logger> m_previous;
    };

    QStringList sortedItemIds(const Items &items)
    {
        QStringList ids;
        for (const auto &item : items) {
            ids.append(item->id());
        }
        ids.sort();
        return ids;
    }

    // A global event filter that flags any event delivered while it is
    // installed. Installed on the application object, it observes events for
    // every object — including QEvent::DeferredDelete deliveries, whose effect
    // QEventLoop::processEvents() cannot report. The drain uses it to declare
    // quiescence only when a full pass delivered nothing through EITHER the
    // processEvents phase or the deferred-delete flush.
    struct EventActivityFilter : QObject
    {
        bool active = false;
        bool eventFilter(QObject *, QEvent *) override
        {
            active = true;
            return false; // observe only; never consume
        }
    };

    // A worker wired to a fake typed facade, with the last ItemsRefreshed
    // emission captured for inspection.
    //
    // The facade's continuations are context-bound, so a delivery lands on a
    // later event-loop pass rather than inside the call. Each deliver* helper
    // names the call by domain identity (never a submission index), settles
    // it, then drains, so every assertion after it still sees the worker's
    // settled state — and if the drain were ever insufficient, the call-count
    // assertion that follows fails loudly rather than silently passing.
    struct WorkerFixture
    {
        explicit WorkerFixture(const QString &account)
            : settings(bm.tempDir.filePath("settings.ini"), QSettings::IniFormat)
            , appSettings(QDir(bm.tempDir.path()))
            , account_name(account)
            , unused_limiter(network)
            , api(unused_limiter)
        {
            settings.setValue("account", account);
            settings.setValue("realm", kRealm);
            settings.setValue("league", kLeague);
            settings.sync();
        }

        // An ordinary worker fixture must leave no fake call pending and no
        // worker resumption queued. Every update here runs to a terminal state
        // — a refresh emit or a failure — so once the fixture goes out of
        // scope, draining to quiescence must reach idle and leave nothing
        // awaiting a result. Draining first is essential: a fake call is
        // settled before its consumer resumes, so a bare pendingCount() could
        // read zero with a resumption still queued. The check runs while `f` is
        // still a live local inside the test method, so a leak is attributed to
        // that test.
        ~WorkerFixture()
        {
            QVERIFY(drainUntilIdle());
            QCOMPARE(api.pendingCount(), size_t(0));
            // Once every fake call has settled and the deferred sweep has
            // drained, no per-fetch handle remains. A stopped straggler's
            // handle intentionally OUTLIVES its update — an aborted update goes
            // idle immediately, leaving the sibling suspended — but the test
            // settles it Canceled before teardown, at which point its consumer
            // resumes and the sweep reclaims it. A non-zero count here means a
            // handle leaked or a straggler was never settled.
            if (worker) {
                QCOMPARE(access().outstandingFetchTasks(), size_t(0));
            }
        }

        // The single test seam into the worker: every
        // observation/injection goes through one friend accessor, not standing
        // *ForTest / Set* methods on the worker's production API.
        WorkerTestAccess access() const { return WorkerTestAccess(*worker); }

        // Call after seeding the datastore: the cache load reads it the way
        // the application starts it.
        void start()
        {
            const SessionIdentity identity = makeTestIdentity(account_name, kRealm, kLeague);
            worker = std::make_unique<RefreshWorker>(appSettings, identity, *bm.manager, api);
            access().setSweepObserver(&sweep);
            QObject::connect(worker.get(),
                             &RefreshWorker::ItemsRefreshed,
                             worker.get(),
                             [this](const Items &items,
                                    const std::vector<ItemLocation> &tabs,
                                    bool initial) {
                                 last_items = items;
                                 last_tabs = tabs;
                                 last_initial = initial;
                                 ++refresh_count;
                             });
            // Capture every StatusUpdate with the counter snapshot live at its
            // emission, so a test can pin monotonic progress and the single
            // terminal Ready/failure transition.
            QObject::connect(worker.get(),
                             &RefreshWorker::StatusUpdate,
                             worker.get(),
                             [this](ProgramState state, const QString &message) {
                                 status_updates.push_back(
                                     {state, message, access().progressCounters()});
                             });
            QObject::connect(worker.get(),
                             &RefreshWorker::NotifyUser,
                             worker.get(),
                             [this](const QString &message) { notify_messages.append(message); });
            QObject::connect(worker.get(),
                             &RefreshWorker::stashListReceived,
                             worker.get(),
                             [this](const std::vector<poe::StashTab> &,
                                    const QString &,
                                    const QString &) { ++stash_list_received; });
            QObject::connect(worker.get(),
                             &RefreshWorker::stashListReplaced,
                             worker.get(),
                             [this](const std::vector<poe::StashTab> &,
                                    const QString &,
                                    const QString &) { ++stash_list_replaced; });
            QObject::connect(worker.get(),
                             &RefreshWorker::characterListReceived,
                             worker.get(),
                             [this](const std::vector<poe::Character> &, const QString &) {
                                 ++character_list_received;
                             });
            QObject::connect(worker.get(),
                             &RefreshWorker::characterListReplaced,
                             worker.get(),
                             [this](const std::vector<poe::Character> &, const QString &) {
                                 ++character_list_replaced;
                             });
            QObject::connect(worker.get(),
                             &RefreshWorker::stashChildrenReplaced,
                             worker.get(),
                             [this](const QString &parent_id,
                                    const QStringList &,
                                    const QString &,
                                    const QString &) {
                                 stash_children_replaced_parents.append(parent_id);
                             });
            // Presentation-lane delta capture (M2 D3): each record snapshots
            // the progress counters and refresh count live at emission, so a
            // test can pin "after the replace, before the counter increment,
            // before the terminal emit" without racing the handler. A shared
            // sequence number orders the two signals against each other.
            QObject::connect(worker.get(),
                             &RefreshWorker::TabRefreshed,
                             worker.get(),
                             [this](const ItemLocation &location, const Items &items) {
                                 deltas.push_back({location,
                                                   items,
                                                   refresh_count,
                                                   access().progressCounters(),
                                                   signal_seq++});
                             });
            QObject::connect(worker.get(),
                             &RefreshWorker::ChildrenReconciled,
                             worker.get(),
                             [this](const ItemLocation &parent,
                                    const std::vector<FetchSourceKey> &expected) {
                                 reconciles.push_back({parent, expected, signal_seq++});
                             });
            // The typed terminal event (M2 D4), recorded in the same signal
            // sequence as the deltas so ordering pins are direct.
            QObject::connect(worker.get(),
                             &RefreshWorker::RefreshFinished,
                             worker.get(),
                             [this](const RefreshOutcome &outcome) {
                                 terminals.push_back({outcome, refresh_count, signal_seq++});
                             });
            cache_load = StartCacheLoad(*worker,
                                        std::make_shared<const GameData>(),
                                        QDir(dataDir()),
                                        identity);
        }

        // Attach an ItemsManager wired the way Application does: the final
        // snapshot always, and — unless a test wants the final-pass-only
        // baseline for comparison — the presentation-lane deltas too. Call
        // right after start(), before the initial cached load emits, so the
        // manager sees every emission of the run.
        void attachManager(bool connect_deltas = true)
        {
            manager = std::make_unique<ItemsManager>(appSettings, *bm.manager);
            QObject::connect(worker.get(),
                             &RefreshWorker::ItemsRefreshed,
                             manager.get(),
                             &ItemsManager::OnItemsRefreshed);
            if (connect_deltas) {
                QObject::connect(worker.get(),
                                 &RefreshWorker::TabRefreshed,
                                 manager.get(),
                                 &ItemsManager::OnTabRefreshed);
                QObject::connect(worker.get(),
                                 &RefreshWorker::ChildrenReconciled,
                                 manager.get(),
                                 &ItemsManager::OnChildrenReconciled);
            }
            QObject::connect(manager.get(),
                             &ItemsManager::TabRefreshed,
                             manager.get(),
                             [this](const ItemLocation &, const Items &) {
                                 ++manager_delta_reemits;
                             });
            QObject::connect(manager.get(),
                             &ItemsManager::ChildrenReconciled,
                             manager.get(),
                             [this](const ItemLocation &, const std::vector<FetchSourceKey> &) {
                                 ++manager_reconcile_reemits;
                             });
        }

        // Route the manager's refresh requests to the worker with the same
        // function Application uses, the timer's only while `login_active`.
        // Call after attachManager().
        void connectRefreshRequests()
        {
            ConnectRefreshRequests(*manager, *worker, [this] { return login_active; });
        }
        bool login_active = true;

        QString dataDir() const { return bm.tempDir.filePath("data"); }

        // --- what the worker asked for ------------------------------------

        // A submission count (no over-fetching, no premature next request),
        // not a request identity: individual calls are addressed below by what
        // the worker asked for.
        size_t callCount() const { return api.callCount(); }

        // Identity assertions: does the worker have a call of this shape still
        // outstanding? Each folds in the kind and every distinguishing field,
        // so `hasPendingStash("stashaaaa1")` also asserts it is a top-level
        // GetStash (empty substash) for that id.
        bool hasPendingStashList() const { return api.hasPendingStashList(kRealm, kLeague); }
        bool hasPendingCharacterList() const { return api.hasPendingCharacterList(kRealm); }
        bool hasPendingStash(const QString &stash_id, const QString &substash_id = {}) const
        {
            return api.hasPendingStash(stash_id, substash_id);
        }
        bool hasPendingCharacter(const QString &name) const
        {
            return api.hasPendingCharacter(name);
        }

        // --- delivery, addressed by domain identity -----------------------

        void deliverStashList(std::vector<poe::StashTab> stashes)
        {
            api.resolveStashList(api.pendingStashList(kRealm, kLeague), std::move(stashes));
            QVERIFY(drainUntilIdle());
        }

        void deliverCharacterList(std::vector<poe::Character> characters)
        {
            api.resolveCharacterList(api.pendingCharacterList(kRealm), std::move(characters));
            QVERIFY(drainUntilIdle());
        }

        void deliverStash(const QString &stash_id, poe::StashTab stash)
        {
            api.resolveStash(api.pendingStash(stash_id), std::move(stash));
            QVERIFY(drainUntilIdle());
        }

        // A child fetch: same parent stash id, a non-empty substash id.
        void deliverChild(const QString &stash_id, const QString &substash_id, poe::StashTab stash)
        {
            api.resolveStash(api.pendingStash(stash_id, substash_id), std::move(stash));
            QVERIFY(drainUntilIdle());
        }

        void deliverCharacter(const QString &name, poe::Character character)
        {
            api.resolveCharacter(api.pendingCharacter(name), std::move(character));
            QVERIFY(drainUntilIdle());
        }

        // Settle every in-flight sibling a first-failure abort left behind,
        // then drain. A terminal failure returns the worker to idle immediately
        // (network-redesign D6), leaving any concurrently launched request
        // outstanding with the stopped shared token. Production settles those
        // through the limiter's cancellation/transfer timeout; here the test
        // settles them deterministically Canceled. Their consumers resume, see
        // the stopped token, mutate nothing, and their handles are swept, so an
        // ordinary fixture reaches zero pending at teardown. Returns how many
        // stragglers were settled so a test can pin it. A clean single-fetch
        // failure leaves none and this is a no-op.
        size_t settleStragglers()
        {
            const size_t settled = api.settleStoppedStragglers();
            if (!drainUntilIdle()) {
                qFatal("settleStragglers: the worker never reached quiescence");
            }
            return settled;
        }

        // Resolve an old update's stopped straggler with SUCCESS: a successful
        // old reply resumes while a subsequent update is active. The deliver*
        // helpers address only deliverable calls and so exclude stragglers;
        // this targets the stopped slot by identity, then drains so the
        // consumer resumes and (under correct behavior) discards the reply on
        // the stopped token.
        void resolveStragglerStash(const QString &stash_id, poe::StashTab stash)
        {
            api.resolveStash(api.stoppedStash(stash_id), std::move(stash));
            QVERIFY(drainUntilIdle());
        }

        // Refresh one Map or Unique tab, up to its own reply: the stash list
        // names it without its children, as the live list does.
        void refreshParent(const poe::StashTab &parent, TabSelection selection)
        {
            poe::StashTab listed = parent;
            listed.items.reset();
            listed.children.reset();
            if (selection == TabSelection::Checked) {
                bm.manager->SetRefreshChecked(ItemLocation(listed), true);
            }
            worker->Update(selection, {ItemLocation(listed)});
            deliverStashList({listed});
            if (selection == TabSelection::All) {
                deliverCharacterList({});
            }
            deliverStash(parent.id, parent);
        }

        // Fail an outstanding stash fetch. The kind is immaterial to every pin
        // here — the worker treats each non-Canceled failure the same way — so
        // these read as "this fetch died" rather than naming a transport error.
        void failStash(const QString &stash_id,
                       const QString &substash_id = {},
                       RateLimit::FetchError::Kind kind = RateLimit::FetchError::Kind::Network)
        {
            api.reject(api.pendingStash(stash_id, substash_id), kind);
            QVERIFY(drainUntilIdle());
        }

        // Fail an outstanding top-level list fetch (the stash or character
        // list), for the scenarios where a list dies while the OTHER lane's
        // content is already in flight.
        void failStashList(RateLimit::FetchError::Kind kind = RateLimit::FetchError::Kind::Network)
        {
            api.reject(api.pendingStashList(kRealm, kLeague), kind);
            QVERIFY(drainUntilIdle());
        }

        // Settle an outstanding fetch with an EXCEPTIONAL future: the worker's
        // co_await rethrows, exercising the per-fetch catch-all.
        void throwStash(const QString &stash_id, const QString &substash_id = {})
        {
            api.throwAt(api.pendingStash(stash_id, substash_id));
            QVERIFY(drainUntilIdle());
        }

        void throwCharacter(const QString &name)
        {
            api.throwAt(api.pendingCharacter(name));
            QVERIFY(drainUntilIdle());
        }

        // Pump queued coroutine resumptions and any deferred deletions until the
        // event loop is quiescent — a full pass that delivers nothing — or the
        // bound trips. Condition-driven on the loop emptying (not a fixed pass
        // count): it neither under-drains a multi-hop resumption nor assumes the
        // chain settles on the first turn, and it flushes deleteLater() work
        // posted outside a running loop, which processEvents alone does not.
        //
        // Quiescence is judged by a global event filter, not by
        // processEvents()'s return value: a deferred delete flushed by
        // sendPostedEvents() may run a destructor that schedules more work, and
        // processEvents() cannot report that. So each pass runs both phases with
        // the filter armed and only counts as empty when the filter saw no event
        // at all — otherwise another pass runs.
        //
        // This is what makes zero-pending meaningful at teardown: a fake call is
        // marked settled before its consumer's queued .then/co_await resumes, so
        // pendingCount() can read zero with a resumption still queued. Draining
        // to quiescence first closes that window. Returns false if the loop
        // never settled — a runaway resumption the caller surfaces via QVERIFY.
        [[nodiscard]] static bool drainUntilIdle()
        {
            constexpr int kMaxPasses = 1000;
            EventActivityFilter filter;
            QCoreApplication::instance()->installEventFilter(&filter);
            bool idle = false;
            for (int pass = 0; pass < kMaxPasses; ++pass) {
                filter.active = false;
                QEventLoop loop;
                loop.processEvents(QEventLoop::AllEvents);
                QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
                if (!filter.active) {
                    idle = true;
                    break;
                }
            }
            QCoreApplication::instance()->removeEventFilter(&filter);
            return idle;
        }

        BuyoutManagerFixture bm;
        QSettings settings;
        AppSettings appSettings;
        QString account_name;
        NetworkManager network;
        // Never called: FakePoeApiClient overrides every method. It exists
        // only to satisfy the facade's base constructor.
        RateLimiter unused_limiter;
        FakePoeApiClient api;
        // Declared before `worker` so it outlives it: the worker holds a raw
        // pointer to it and writes sweep counts through it.
        WorkerSweepObserver sweep;
        std::unique_ptr<RefreshWorker> worker;
        // The cache load that seeds `worker`; declared after it so it is
        // stopped and joined before the worker goes.
        std::jthread cache_load;

        Items last_items;
        std::vector<ItemLocation> last_tabs;
        bool last_initial{false};
        int refresh_count{0};

        // Presentation-lane delta records (M2 D3), one per emit, in order.
        struct DeltaRecord
        {
            ItemLocation location;
            Items items;
            int refresh_count_at_emit;
            WorkerTestAccess::ProgressForTest counters_at_emit;
            int seq;
        };
        struct ReconcileRecord
        {
            ItemLocation parent;
            std::vector<FetchSourceKey> expected;
            int seq;
        };
        std::vector<DeltaRecord> deltas;
        std::vector<ReconcileRecord> reconciles;
        // Terminal events (M2 D4), in the shared signal sequence.
        struct TerminalRecord
        {
            RefreshOutcome outcome;
            int refresh_count_at_emit;
            int seq;
        };
        std::vector<TerminalRecord> terminals;
        int signal_seq{0};

        // The optional published-copy consumer and its light re-emit counts.
        // Declared after `worker` so it is destroyed first.
        std::unique_ptr<ItemsManager> manager;
        int manager_delta_reemits{0};
        int manager_reconcile_reemits{0};

        // Every NotifyUser message, in order — used to pin that a refused update
        // notifies the user.
        QStringList notify_messages;

        // Authoritative-list signal counts: a failed or stopped list must emit
        // neither the *-received signal nor the F53 *-replaced reconciliation.
        // stash_children_replaced_parents records one parent id per
        // stashChildrenReplaced emit (Map/Unique reply reconciliation, F53).
        int stash_list_received{0};
        int stash_list_replaced{0};
        int character_list_received{0};
        int character_list_replaced{0};
        QStringList stash_children_replaced_parents;

        // Every StatusUpdate the worker emitted, with the counter snapshot live
        // when it fired. Progress messages report received/needed; the terminal
        // is a single Ready transition (success or failure).
        struct StatusRecord
        {
            ProgramState state;
            QString message;
            WorkerTestAccess::ProgressForTest counters;
        };
        std::vector<StatusRecord> status_updates;

        // How many Ready transitions have been emitted since `from` — used to pin
        // that an update produces exactly one terminal Ready.
        int readyTransitionsSince(size_t from) const
        {
            int n = 0;
            for (size_t i = from; i < status_updates.size(); ++i) {
                if (status_updates[i].state == ProgramState::Ready) {
                    ++n;
                }
            }
            return n;
        }
    };

    // Wire the worker's persistence signals to a store the way
    // Application does, including the F53 reconciliation connections.
    void connectPersistence(RefreshWorker *worker, UserStore &store)
    {
        auto stashes = &store.stashes();
        auto characters = &store.characters();
        QObject::connect(worker,
                         &RefreshWorker::stashListReceived,
                         stashes,
                         &StashRepo::saveStashList);
        QObject::connect(worker, &RefreshWorker::stashReceived, stashes, &StashRepo::saveStash);
        QObject::connect(worker,
                         &RefreshWorker::characterListReceived,
                         characters,
                         &CharacterRepo::saveCharacterList);
        QObject::connect(worker,
                         &RefreshWorker::characterReceived,
                         characters,
                         &CharacterRepo::saveCharacter);
        QObject::connect(worker,
                         &RefreshWorker::stashListReplaced,
                         stashes,
                         &StashRepo::reconcileStashList);
        QObject::connect(worker,
                         &RefreshWorker::characterListReplaced,
                         characters,
                         &CharacterRepo::reconcileCharacterList);
        QObject::connect(worker,
                         &RefreshWorker::stashChildrenReplaced,
                         stashes,
                         &StashRepo::reconcileStashChildren);
    }

    // Save a Map or Unique tab as its own fetch answered, with sub-tabs fetched
    // under it, as an earlier refresh leaves them.
    void seedSubTabs(UserStore &store,
                     const poe::StashTab &parent,
                     const std::vector<poe::StashTab> &sub_tabs)
    {
        QVERIFY(saveStashFixture(store.stashes(), parent, kRealm, kLeague));
        for (const auto &sub_tab : sub_tabs) {
            QVERIFY(saveStashFixture(store.stashes(), sub_tab, kRealm, kLeague));
        }
    }

    QStringList storedStashIds(UserStore &store)
    {
        QStringList ids;
        const auto stashes = store.stashes().getStashList(kRealm, kLeague);
        for (const auto &stash : stashes.value()) {
            ids.append(stash.id);
        }
        ids.sort();
        return ids;
    }

} // namespace

// A terminal failure mid-update must lose nothing: items already replaced
// stay replaced, items whose fetch never landed stay cached (F28).
void WorkerUpdateTest::failedUpdateKeepsItemsIntact()
{
    WorkerFixture f("worker-update-account-1");

    const auto tab_a = json::readStash(stashJson("stashaaaa1", "Tab A", 0, QStringList{"a1", "a2"}));
    const auto tab_b = json::readStash(stashJson("stashbbbb1", "Tab B", 1, QStringList{"b1"}));
    QVERIFY(tab_a && tab_b);
    {
        const auto store = openTestUserStore(QDir(f.dataDir()), "worker-update-account-1");
        QVERIFY(store->stashes().saveStashList({*tab_a, *tab_b}, kRealm, kLeague));
        QVERIFY(saveStashFixture(store->stashes(), *tab_a, kRealm, kLeague));
        QVERIFY(saveStashFixture(store->stashes(), *tab_b, kRealm, kLeague));
    }

    f.start();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);
    QVERIFY(f.last_initial);
    QCOMPARE(f.last_items.size(), size_t(3));

    const std::vector<poe::StashTab> fresh_list = stashList(
        {stashJson("stashaaaa1", "Tab A", 0), stashJson("stashbbbb1", "Tab B", 1)});

    // A full update launches both lists at once (network-redesign D6): neither is held behind
    // the other.
    f.worker->Update(TabSelection::All);
    QCOMPARE(f.callCount(), size_t(2));
    QVERIFY(f.hasPendingStashList());
    QVERIFY(f.hasPendingCharacterList());

    // The stash list's whole content batch — both tabs — goes out at once, not
    // one request at a time.
    f.deliverStashList(fresh_list);
    QCOMPARE(f.callCount(), size_t(4));
    QVERIFY(f.hasPendingStash("stashaaaa1"));
    QVERIFY(f.hasPendingStash("stashbbbb1"));
    f.deliverCharacterList({});
    QCOMPARE(f.callCount(), size_t(4)); // the empty character list adds no content

    // Tab A lands with a new set of items...
    f.deliverStash("stashaaaa1",
                   stashOf(stashJson("stashaaaa1",
                                     "Tab A",
                                     0,
                                     QStringList{"a1-new", "a2-new", "a3-new"})));

    // ...then tab B's fetch dies. It was the only sibling still in flight, so
    // the update terminates with nothing left stranded and no emit.
    QVERIFY(f.hasPendingStash("stashbbbb1"));
    f.failStash("stashbbbb1");
    QCOMPARE(f.refresh_count, 1);

    // A follow-up update of tab A alone succeeds and shows that the failed
    // update lost nothing: tab B's cached item is still present.
    f.worker->Update(TabSelection::Selected, {ItemLocation(*tab_a)});
    QCOMPARE(f.callCount(), size_t(5));
    f.deliverStashList(fresh_list);

    QCOMPARE(f.callCount(), size_t(6));
    QVERIFY(f.hasPendingStash("stashaaaa1"));
    f.deliverStash("stashaaaa1",
                   stashOf(stashJson("stashaaaa1",
                                     "Tab A",
                                     0,
                                     QStringList{"a1-new", "a2-new", "a3-new"})));

    QCOMPARE(f.refresh_count, 2);
    QCOMPARE(sortedItemIds(f.last_items), QStringList({"a1-new", "a2-new", "a3-new", "b1"}));
}

// A terminal failure ends the update losing nothing, and the next update
// starts from a clean slate and succeeds — no failure or in-flight work
// carries across the boundary (F28).
//
// This single-tab scenario cannot produce a stale reply: each fetch settles
// exactly once, and the update has no sibling in flight when it aborts. The
// cross-update straggler is pinned by
// stoppedSiblingResumesCanceledAndMutatesNothing and
// oldSuccessfulStragglerDoesNotCorruptASubsequentUpdate.
void WorkerUpdateTest::failedUpdateDoesNotLeakIntoTheNext()
{
    WorkerFixture f("worker-update-account-2");

    const auto tab_a = json::readStash(stashJson("stashaaaa1", "Tab A", 0, QStringList{"a1"}));
    QVERIFY(tab_a);
    {
        const auto store = openTestUserStore(QDir(f.dataDir()), "worker-update-account-2");
        QVERIFY(store->stashes().saveStashList({*tab_a}, kRealm, kLeague));
        QVERIFY(saveStashFixture(store->stashes(), *tab_a, kRealm, kLeague));
    }

    f.start();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);
    QCOMPARE(f.last_items.size(), size_t(1));

    const ItemLocation loc_a(*tab_a);
    const std::vector<poe::StashTab> fresh_list = stashList({stashJson("stashaaaa1", "Tab A", 0)});

    // Update 1: the item fetch for tab A fails, terminating the update.
    f.worker->Update(TabSelection::Selected, {loc_a});
    QCOMPARE(f.callCount(), size_t(1));
    f.deliverStashList(fresh_list);
    QCOMPARE(f.callCount(), size_t(2));
    QVERIFY(f.hasPendingStash("stashaaaa1"));
    f.failStash("stashaaaa1");
    QCOMPARE(f.refresh_count, 1);

    // Nothing from update 1 is left in flight, and the failure did not
    // disturb the cached items.
    QCOMPARE(f.callCount(), size_t(2));
    QCOMPARE(sortedItemIds(f.last_items), QStringList({"a1"}));

    // Update 2 starts clean: update 1's failure must not carry over and abort
    // update 2.
    f.worker->Update(TabSelection::Selected, {loc_a});
    QCOMPARE(f.callCount(), size_t(3));
    f.deliverStashList(fresh_list);
    QCOMPARE(f.callCount(), size_t(4));
    f.deliverStash("stashaaaa1",
                   stashOf(stashJson("stashaaaa1", "Tab A", 0, QStringList{"a1-after"})));

    QCOMPARE(f.refresh_count, 2);
    QCOMPARE(sortedItemIds(f.last_items), QStringList({"a1-after"}));
}

// A partial update that includes a character must fetch only the selected
// characters and keep exactly one tab entry per character. The old
// skip-check compared names against an id-keyed index and never matched,
// so every character in the league was re-added and re-fetched (F48).
void WorkerUpdateTest::partialUpdateDoesNotDuplicateCharacters()
{
    WorkerFixture f("worker-update-account-3");

    const auto char_1 = json::readCharacter(
        characterJson("charid0001", "CharOne", QStringList{"c1-item"}));
    const auto char_2 = json::readCharacter(
        characterJson("charid0002", "CharTwo", QStringList{"c2-item"}));
    QVERIFY(char_1 && char_2);
    {
        const auto store = openTestUserStore(QDir(f.dataDir()), "worker-update-account-3");
        QVERIFY(store->characters().saveCharacterList({*char_1, *char_2}));
        QVERIFY(saveCharacterFixture(store->characters(), *char_1));
        QVERIFY(saveCharacterFixture(store->characters(), *char_2));
    }

    f.start();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);
    QCOMPARE(f.last_tabs.size(), size_t(2));
    QCOMPARE(f.last_items.size(), size_t(2));

    // Refresh only CharOne. The fresh list mentions both characters, with
    // CharTwo renamed in-game (same id, new name).
    f.worker->Update(TabSelection::Selected, {ItemLocation(*char_1)});
    QCOMPARE(f.callCount(), size_t(1));
    QVERIFY(f.hasPendingCharacterList());
    f.deliverCharacterList(characterList(
        {characterJson("charid0001", "CharOne"), characterJson("charid0002", "CharTwoRenamed")}));

    // Only the selected character is fetched.
    QCOMPARE(f.callCount(), size_t(2));
    QVERIFY(f.hasPendingCharacter("CharOne"));
    f.deliverCharacter("CharOne",
                       characterOf(
                           characterJson("charid0001", "CharOne", QStringList{"c1-item-new"})));

    QCOMPARE(f.refresh_count, 2);

    // Exactly one tab entry per character, and CharTwo's cached item intact.
    QCOMPARE(f.last_tabs.size(), size_t(2));
    QStringList tab_ids;
    for (const auto &tab : f.last_tabs) {
        tab_ids.append(tab.id());
    }
    tab_ids.sort();
    QCOMPARE(tab_ids, QStringList({"charid0001", "charid0002"}));
    QCOMPARE(sortedItemIds(f.last_items), QStringList({"c1-item-new", "c2-item"}));

    // The unfetched character's surviving item carries the fresh name —
    // forum codes and sort order read the item's embedded location.
    const auto item_c2 = std::find_if(f.last_items.cbegin(),
                                      f.last_items.cend(),
                                      [](const std::shared_ptr<Item> &item) {
                                          return item->id() == "c2-item";
                                      });
    QVERIFY(item_c2 != f.last_items.cend());
    QCOMPARE((*item_c2)->location().character(), QString("CharTwoRenamed"));
}

// #418: a character whose only items are its guardian's, or its
// Wickerman's, keeps them from the cache load across a character list that
// names it, when it is not in the selection.
void WorkerUpdateTest::containerOnlyCharacterKeepsItsItemsAcrossACharacterList_data()
{
    QTest::addColumn<QString>("file");
    QTest::newRow("guardian") << "character-guardian.json";
    QTest::newRow("wickerman") << "character-wickerman.json";
}

void WorkerUpdateTest::containerOnlyCharacterKeepsItsItemsAcrossACharacterList()
{
    QFETCH(QString, file);
    WorkerFixture f("worker-update-account-418a");

    const auto char_1 = json::readCharacter(
        characterJson("charid0001", "CharOne", QStringList{"c1-item"}));
    QVERIFY(char_1);
    const poe::Character char_2 = containerOnlyCharacter("charid0002", "CharTwo", file);
    const size_t guardian_items = (char_2.guardian ? char_2.guardian->size() : 0)
                                  + (char_2.wickerman ? char_2.wickerman->size() : 0);
    {
        const auto store = openTestUserStore(QDir(f.dataDir()), "worker-update-account-418a");
        QVERIFY(store->characters().saveCharacterList({*char_1, char_2}));
        QVERIFY(saveCharacterFixture(store->characters(), *char_1));
        QVERIFY(saveCharacterFixture(store->characters(), char_2));
    }

    f.start();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);
    QCOMPARE(f.last_items.size(), 1 + guardian_items);

    f.worker->Update(TabSelection::Selected, {ItemLocation(*char_1)});
    QVERIFY(f.hasPendingCharacterList());
    f.deliverCharacterList(characterList(
        {characterJson("charid0001", "CharOne"), characterJson("charid0002", "CharTwo")}));
    QVERIFY(f.hasPendingCharacter("CharOne"));
    f.deliverCharacter("CharOne",
                       characterOf(characterJson("charid0001", "CharOne", QStringList{"c1-item"})));

    QCOMPARE(f.refresh_count, 2);
    QCOMPARE(f.last_items.size(), 1 + guardian_items);
}

// #418: Refresh Selected on a guardian's item refreshes its character, and
// the reply replaces the guardian's items with the rest.
void WorkerUpdateTest::refreshSelectedOnAGuardianItemFetchesTheCharacter()
{
    WorkerFixture f("worker-update-account-418b");

    const poe::Character character = containerOnlyCharacter("charid0002", "CharTwo");
    const size_t guardian_items = character.guardian->size();
    {
        const auto store = openTestUserStore(QDir(f.dataDir()), "worker-update-account-418b");
        QVERIFY(store->characters().saveCharacterList({character}));
        QVERIFY(saveCharacterFixture(store->characters(), character));
    }

    f.start();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);
    QCOMPARE(f.last_items.size(), guardian_items);
    const ItemLocation selected = f.last_items.front()->location();
    QVERIFY(!selected.CanBeListed());

    f.worker->Update(TabSelection::Selected, {selected});
    QVERIFY(f.hasPendingCharacterList());
    f.deliverCharacterList(characterList({characterJson("charid0002", "CharTwo")}));
    QVERIFY(f.hasPendingCharacter("CharTwo"));
    poe::Character fresh = character;
    fresh.guardian->pop_back();
    f.deliverCharacter("CharTwo", fresh);
    QCOMPARE(f.refresh_count, 2);
    QCOMPARE(f.last_items.size(), guardian_items - 1);
}

// Tab-list reconciliation gives every listed tab fresh metadata, even tabs
// outside the update selection: a tab renamed or moved in-game updates its
// label and position on any partial refresh, with no extra fetch (the M1
// behavior change that absorbed the F15 sketch), and its cached items are
// kept. The surviving items' embedded locations are rebased too — search
// buckets are built from item locations, so a stale embedded copy would
// show the old name (and a moved tab would bucket twice, once per index).
void WorkerUpdateTest::renamedTabMetadataRefreshesWithoutFetch()
{
    WorkerFixture f("worker-update-account-4");

    const auto tab_a = json::readStash(stashJson("stashaaaa1", "Old Name", 0, QStringList{"a1"}));
    const auto tab_b = json::readStash(stashJson("stashbbbb1", "Tab B", 1, QStringList{"b1"}));
    QVERIFY(tab_a && tab_b);
    {
        const auto store = openTestUserStore(QDir(f.dataDir()), "worker-update-account-4");
        QVERIFY(store->stashes().saveStashList({*tab_a, *tab_b}, kRealm, kLeague));
        QVERIFY(saveStashFixture(store->stashes(), *tab_a, kRealm, kLeague));
        QVERIFY(saveStashFixture(store->stashes(), *tab_b, kRealm, kLeague));
    }

    f.start();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);
    QCOMPARE(f.last_items.size(), size_t(2));

    // Refresh only tab B; the fresh list shows tab A renamed and moved
    // in-game (index 0 -> 2).
    f.worker->Update(TabSelection::Selected, {ItemLocation(*tab_b)});
    QCOMPARE(f.callCount(), size_t(1));
    f.deliverStashList(
        stashList({stashJson("stashbbbb1", "Tab B", 1), stashJson("stashaaaa1", "New Name", 2)}));

    // Only tab B is fetched; the rename costs no extra request.
    QCOMPARE(f.callCount(), size_t(2));
    QVERIFY(f.hasPendingStash("stashbbbb1"));
    f.deliverStash("stashbbbb1",
                   stashOf(stashJson("stashbbbb1", "Tab B", 1, QStringList{"b1-new"})));

    QCOMPARE(f.refresh_count, 2);

    // Tab A carries the new label and position, and its cached item survived.
    const auto renamed = std::find_if(f.last_tabs.cbegin(),
                                      f.last_tabs.cend(),
                                      [](const ItemLocation &tab) {
                                          return tab.id() == "stashaaaa1";
                                      });
    QVERIFY(renamed != f.last_tabs.cend());
    QCOMPARE(renamed->tab_label(), QString("New Name"));
    QCOMPARE(renamed->tab_index(), 2);
    QCOMPARE(sortedItemIds(f.last_items), QStringList({"a1", "b1-new"}));

    // The surviving item's embedded location was rebased to match.
    const auto item_a = std::find_if(f.last_items.cbegin(),
                                     f.last_items.cend(),
                                     [](const std::shared_ptr<Item> &item) {
                                         return item->id() == "a1";
                                     });
    QVERIFY(item_a != f.last_items.cend());
    QCOMPARE((*item_a)->location().tab_label(), QString("New Name"));
    QCOMPARE((*item_a)->location().tab_index(), 2);
}

// A parent's reply is authoritative for its children: cached items fetched
// from a Map/Unique child the parent no longer lists must be removed when
// the parent is refreshed. Without this reconciliation they would survive
// every refresh, even a full one — the per-reply replacement only erases
// fetch ids it is about to re-fetch, and the tab-list cleanup keys on the
// display id, which for child items is the (still-listed) parent.
void WorkerUpdateTest::vanishedMapChildItemsAreRemovedOnParentRefresh()
{
    WorkerFixture f("worker-update-account-5");
    f.settings.setValue("get_map_stashes", true);

    // Cached state: a MapStash whose child holds one item. Child stashes
    // are cached under their own ids with a parent reference, and are not
    // part of the stash list (matching the live API).
    const auto parent_tab = json::readStash(
        stashJson("mapstash01", "Maps", 0, QStringList{"p1"}, "MapStash"));
    const auto child_tab = json::readStash(
        stashJson("mapchild01", "Tier 1", 0, QStringList{"m1"}, "MapStash", "mapstash01"));
    QVERIFY(parent_tab && child_tab);
    {
        const auto store = openTestUserStore(QDir(f.dataDir()), "worker-update-account-5");
        QVERIFY(store->stashes().saveStashList({*parent_tab}, kRealm, kLeague));
        QVERIFY(saveStashFixture(store->stashes(), *parent_tab, kRealm, kLeague));
        QVERIFY(saveStashFixture(store->stashes(), *child_tab, kRealm, kLeague));
    }

    f.start();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);
    QCOMPARE(sortedItemIds(f.last_items), QStringList({"m1", "p1"}));
    QCOMPARE(f.last_tabs.size(), size_t(1));

    // Refresh the map stash. Its reply lists a different child: the old
    // child's cached item must go, the new child's contents arrive.
    f.worker->Update(TabSelection::Selected, {ItemLocation(*parent_tab)});
    QCOMPARE(f.callCount(), size_t(1));
    f.deliverStashList(stashList({stashJson("mapstash01", "Maps", 0, {}, "MapStash")}));

    QCOMPARE(f.callCount(), size_t(2));
    QVERIFY(f.hasPendingStash("mapstash01"));
    f.deliverStash(
        "mapstash01",
        stashOf(stashJson("mapstash01",
                          "Maps",
                          0,
                          QStringList{"p1-new"},
                          "MapStash",
                          {},
                          {stashJson("mapchild02", "Tier 2", 0, {}, "MapStash", "mapstash01")})));

    // The new child is fetched by its own id...
    QCOMPARE(f.callCount(), size_t(3));
    QVERIFY(f.hasPendingStash("mapstash01", "mapchild02"));
    f.deliverChild(
        "mapstash01",
        "mapchild02",
        stashOf(stashJson("mapchild02", "Tier 2", 0, QStringList{"m2"}, "MapStash", "mapstash01")));

    QCOMPARE(f.refresh_count, 2);
    QCOMPARE(sortedItemIds(f.last_items), QStringList({"m2", "p1-new"}));

    // ...and its items display under the parent tab.
    const auto item_m2 = std::find_if(f.last_items.cbegin(),
                                      f.last_items.cend(),
                                      [](const std::shared_ptr<Item> &item) {
                                          return item->id() == "m2";
                                      });
    QVERIFY(item_m2 != f.last_items.cend());
    QCOMPARE((*item_m2)->location().id(), QString("mapstash01"));
    QCOMPARE((*item_m2)->location().fetch_id(), QString("mapchild02"));
}

// The emitted Items share Item objects with ItemsManager and the UI, so
// rebasing surviving item locations may only happen when an update
// finishes successfully (in FinishUpdate, just before the emit). Rebasing
// at list receipt would mutate the already-published snapshot mid-update —
// and a terminal failure would leave it mutated indefinitely, with no emit
// to rebuild the search buckets around the new metadata.
void WorkerUpdateTest::failedUpdateDoesNotRebasePublishedLocations()
{
    WorkerFixture f("worker-update-account-6");

    const auto tab_a = json::readStash(
        stashJson("stashaaaa1", "Old Name", 0, QStringList{"a1", "a2"}));
    const auto tab_b = json::readStash(stashJson("stashbbbb1", "Tab B", 1, QStringList{"b1"}));
    QVERIFY(tab_a && tab_b);
    {
        const auto store = openTestUserStore(QDir(f.dataDir()), "worker-update-account-6");
        QVERIFY(store->stashes().saveStashList({*tab_a, *tab_b}, kRealm, kLeague));
        QVERIFY(saveStashFixture(store->stashes(), *tab_a, kRealm, kLeague));
        QVERIFY(saveStashFixture(store->stashes(), *tab_b, kRealm, kLeague));
    }

    f.start();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);

    // Hold the published item the way ItemsManager and the UI do: a
    // shared_ptr into the emitted snapshot.
    std::shared_ptr<Item> item_a;
    std::shared_ptr<Item> item_a2;
    for (const auto &item : f.last_items) {
        if (item->id() == "a1") {
            item_a = item;
        } else if (item->id() == "a2") {
            item_a2 = item;
        }
    }
    QVERIFY(item_a && item_a2);
    // The two are at one place, and a copy of where they are is kept (#1003).
    QVERIFY(item_a->location().sharesPlaceWith(item_a2->location()));
    const ItemLocation captured = item_a->location();

    const std::vector<poe::StashTab> fresh_list = stashList(
        {stashJson("stashaaaa1", "New Name", 0), stashJson("stashbbbb1", "Tab B", 1)});

    // Refresh only tab B; the fresh list renames tab A, then tab B's fetch
    // dies, terminating the update without an emit.
    f.worker->Update(TabSelection::Selected, {ItemLocation(*tab_b)});
    QCOMPARE(f.callCount(), size_t(1));
    f.deliverStashList(fresh_list);
    QCOMPARE(f.callCount(), size_t(2));
    QVERIFY(f.hasPendingStash("stashbbbb1"));
    f.failStash("stashbbbb1");
    QCOMPARE(f.refresh_count, 1);

    // The published snapshot is untouched by the failed update.
    QCOMPARE(item_a->location().tab_label(), QString("Old Name"));

    // A subsequent successful update applies the rename to the same shared
    // object the UI holds.
    f.worker->Update(TabSelection::Selected, {ItemLocation(*tab_b)});
    QCOMPARE(f.callCount(), size_t(3));
    f.deliverStashList(fresh_list);
    QCOMPARE(f.callCount(), size_t(4));
    f.deliverStash("stashbbbb1",
                   stashOf(stashJson("stashbbbb1", "Tab B", 1, QStringList{"b1-new"})));
    QCOMPARE(f.refresh_count, 2);
    QCOMPARE(item_a->location().tab_label(), QString("New Name"));
    QCOMPARE(item_a2->location().tab_label(), QString("New Name"));
    QVERIFY(item_a->location().sharesPlaceWith(item_a2->location()));
    QCOMPARE(captured.tab_label(), QString("Old Name"));
}

// A partial refresh fetches only the tabs it was asked to. A tab that was
// listed but whose contents were never fetched is left untouched by a
// selection that excludes it, so a partial refresh never balloons into a
// full one (F55, revised). A full refresh still fetches it.
void WorkerUpdateTest::partialRefreshSkipsNeverFetchedTabs()
{
    WorkerFixture f("worker-update-account-7");

    const auto tab_a = json::readStash(stashJson("stashaaaa1", "Tab A", 0, QStringList{"a1"}));
    const auto tab_n = json::readStash(stashJson("stashnnnn1", "New Tab", 1));
    QVERIFY(tab_a && tab_n);
    {
        const auto store = openTestUserStore(QDir(f.dataDir()), "worker-update-account-7");
        QVERIFY(store->stashes().saveStashList({*tab_a, *tab_n}, kRealm, kLeague));
        QVERIFY(saveStashFixture(store->stashes(), *tab_a, kRealm, kLeague));
        // tab N: listed, never fetched.
    }

    f.start();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);
    QCOMPARE(f.last_tabs.size(), size_t(2));
    QCOMPARE(f.last_items.size(), size_t(1));

    const std::vector<poe::StashTab> stash_list = stashList(
        {stashJson("stashaaaa1", "Tab A", 0), stashJson("stashnnnn1", "New Tab", 1)});

    // Refresh only tab A: tab N is left alone even though its contents were
    // never fetched — a partial refresh touches only its selection.
    f.worker->Update(TabSelection::Selected, {ItemLocation(*tab_a)});
    QCOMPARE(f.callCount(), size_t(1));
    f.deliverStashList(stash_list);
    // Only tab A is fetched; the never-fetched tab N is not pulled in.
    QCOMPARE(f.callCount(), size_t(2));
    QVERIFY(f.hasPendingStash("stashaaaa1"));
    QVERIFY(!f.hasPendingStash("stashnnnn1"));
    f.deliverStash("stashaaaa1", stashOf(stashJson("stashaaaa1", "Tab A", 0, QStringList{"a1"})));
    QCOMPARE(f.refresh_count, 2);
    // Tab N is still empty.
    QCOMPARE(sortedItemIds(f.last_items), QStringList({"a1"}));

    // A full refresh does fetch the never-fetched tab.
    f.worker->Update(TabSelection::All);
    QCOMPARE(f.callCount(), size_t(4)); // + stash list + character list
    QVERIFY(f.hasPendingStashList());
    f.deliverStashList(stash_list);
    QCOMPARE(f.callCount(), size_t(6)); // both tabs launch
    QVERIFY(f.hasPendingStash("stashaaaa1"));
    QVERIFY(f.hasPendingStash("stashnnnn1"));
    f.deliverCharacterList({});
    f.deliverStash("stashaaaa1", stashOf(stashJson("stashaaaa1", "Tab A", 0, QStringList{"a1"})));
    f.deliverStash("stashnnnn1", stashOf(stashJson("stashnnnn1", "New Tab", 1, QStringList{"n1"})));
    QCOMPARE(f.refresh_count, 3);
    QCOMPARE(sortedItemIds(f.last_items), QStringList({"a1", "n1"}));
}

// Selecting a Map/Unique parent in a partial refresh fetches the parent and
// its reply-discovered children, while a known, unselected tab is left alone.
// Children are never top-level list entries, so they ride the parent's fetch
// decision — a partial refresh that reaches a special stash still reaches its
// children (F55, revised).
void WorkerUpdateTest::partialRefreshFetchesChildrenOfSelectedMapParent()
{
    WorkerFixture f("worker-update-account-8");
    f.settings.setValue("get_map_stashes", true);

    const auto tab_a = json::readStash(stashJson("stashaaaa1", "Tab A", 0, QStringList{"a1"}));
    const auto map_parent = json::readStash(
        stashJson("mapstash01", "Maps", 1, QStringList{"p1"}, "MapStash"));
    QVERIFY(tab_a && map_parent);
    {
        const auto store = openTestUserStore(QDir(f.dataDir()), "worker-update-account-8");
        QVERIFY(store->stashes().saveStashList({*tab_a, *map_parent}, kRealm, kLeague));
        QVERIFY(saveStashFixture(store->stashes(), *tab_a, kRealm, kLeague));
        QVERIFY(saveStashFixture(store->stashes(), *map_parent, kRealm, kLeague));
    }

    f.start();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);

    const std::vector<poe::StashTab> stash_list = stashList(
        {stashJson("stashaaaa1", "Tab A", 0), stashJson("mapstash01", "Maps", 1, {}, "MapStash")});
    const poe::StashTab map_parent_body = stashOf(
        stashJson("mapstash01",
                  "Maps",
                  1,
                  QStringList{"p1"},
                  "MapStash",
                  {},
                  {stashJson("mapchild01", "Tier 1", 0, {}, "MapStash", "mapstash01")}));

    // Select only the Map parent.
    f.worker->Update(TabSelection::Selected, {ItemLocation(*map_parent)});
    QCOMPARE(f.callCount(), size_t(1));
    f.deliverStashList(stash_list);
    // Only the selected Map parent is fetched; the known, unselected tab A is not.
    QCOMPARE(f.callCount(), size_t(2));
    QVERIFY(f.hasPendingStash("mapstash01"));
    QVERIFY(!f.hasPendingStash("stashaaaa1"));
    // The parent's reply discovers its child, which is fetched even though the
    // child was never in the selection — it rides the parent's fetch.
    f.deliverStash("mapstash01", map_parent_body);
    QCOMPARE(f.callCount(), size_t(3));
    QVERIFY(f.hasPendingStash("mapstash01", "mapchild01"));
    f.deliverChild(
        "mapstash01",
        "mapchild01",
        stashOf(stashJson("mapchild01", "Tier 1", 0, QStringList{"m1"}, "MapStash", "mapstash01")));

    QCOMPARE(f.refresh_count, 2);
    QCOMPARE(sortedItemIds(f.last_items), QStringList({"a1", "m1", "p1"}));
}

// #741: *Get map stashes* and *Get unique stashes* decide what a refresh
// fetches, never what it removes. With the option off, the saved sub-tabs that
// the parent's reply names stay: in the worker, in the published copy, in the
// store, and so after a restart. They follow their parent's new name.
void WorkerUpdateTest::savedSubTabsStayWhenTheirOptionIsOff_data()
{
    QTest::addColumn<QString>("parent_scene");
    QTest::addColumn<QString>("child_scene");
    QTest::addColumn<TabSelection>("selection");

    const QString map_parent = "stash-map-parent.json";
    const QString map_child = "stash-map-child.json";
    const QString unique_parent = "stash-unique-parent.json";
    const QString unique_child = "stash-unique-child.json";
    QTest::newRow("map, selected") << map_parent << map_child << TabSelection::Selected;
    QTest::newRow("map, checked") << map_parent << map_child << TabSelection::Checked;
    QTest::newRow("map, all") << map_parent << map_child << TabSelection::All;
    QTest::newRow("unique, selected") << unique_parent << unique_child << TabSelection::Selected;
    QTest::newRow("unique, all") << unique_parent << unique_child << TabSelection::All;
}

void WorkerUpdateTest::savedSubTabsStayWhenTheirOptionIsOff()
{
    QFETCH(QString, parent_scene);
    QFETCH(QString, child_scene);
    QFETCH(TabSelection, selection);

    const QString account = "saved-sub-tabs-stay";
    WorkerFixture f(account);
    const poe::StashTab parent = stashOf(readScene(parent_scene));
    const poe::StashTab child = stashOf(readScene(child_scene));
    const QStringList child_items{*child.items->front().id};
    const auto store = openTestUserStore(QDir(f.dataDir()), account);
    seedSubTabs(*store, parent, {child});

    f.start();
    f.attachManager();
    connectPersistence(f.worker.get(), *store);
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);
    QCOMPARE(sortedItemIds(f.last_items), child_items);

    // The tab was renamed in the game, and the reply names its children.
    poe::StashTab renamed = parent;
    renamed.name = "Renamed";
    f.refreshParent(renamed, selection);

    QVERIFY(!f.hasPendingStash(parent.id, child.id));
    QCOMPARE(f.refresh_count, 2);
    QCOMPARE(sortedItemIds(f.last_items), child_items);
    QCOMPARE(f.last_items.front()->location().tab_label(), QString("Renamed"));
    QCOMPARE(f.last_items.front()->location().fetch_id(), child.id);
    QCOMPARE(sortedItemIds(f.manager->items()), child_items);

    QStringList stored{parent.id, child.id};
    stored.sort();
    QCOMPARE(storedStashIds(*store), stored);

    const CachedItems restarted = LoadCachedItems(emptyGameData(),
                                                  QDir(f.dataDir()),
                                                  makeTestIdentity(account, kRealm, kLeague),
                                                  {});
    QCOMPARE(sortedItemIds(restarted.items), child_items);
    QCOMPARE(restarted.items.front()->location().tab_label(), QString("Renamed"));
    QCOMPARE(restarted.items.front()->location().fetch_id(), child.id);
}

// A sub-tab the parent's reply no longer names is gone from the game, and is
// removed everywhere, whether or not sub-tabs are fetched. A reply without
// `children` names none, as one with an empty list does: the game leaves the
// field out of a map tab's own reply that lists no sub-tab.
void WorkerUpdateTest::subTabGoneFromTheGameIsRemovedWhateverTheOption_data()
{
    QTest::addColumn<bool>("get_children");
    QTest::addColumn<QString>("children");

    for (const bool on : {false, true}) {
        const char *option = on ? "on" : "off";
        QTest::addRow("option %s, one is gone", option) << on << "one gone";
        QTest::addRow("option %s, an empty list", option) << on << "empty";
        QTest::addRow("option %s, no list", option) << on << "absent";
    }
}

void WorkerUpdateTest::subTabGoneFromTheGameIsRemovedWhateverTheOption()
{
    QFETCH(bool, get_children);
    QFETCH(QString, children);

    const QString account = "sub-tab-gone";
    WorkerFixture f(account);
    f.settings.setValue("get_map_stashes", get_children);

    // Two saved sub-tabs: the scene's, and one under another id its parent
    // lists.
    poe::StashTab parent = stashOf(readScene("stash-map-parent.json"));
    const poe::StashTab gone = stashOf(readScene("stash-map-child.json"));
    poe::StashTab kept = gone;
    kept.id = parent.children->front().id;
    kept.items->front().id = "kept-item";
    QVERIFY(kept.id != gone.id);
    const auto store = openTestUserStore(QDir(f.dataDir()), account);
    seedSubTabs(*store, parent, {gone, kept});

    f.start();
    f.attachManager();
    connectPersistence(f.worker.get(), *store);
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);
    QCOMPARE(f.last_items.size(), size_t(2));

    QStringList items;
    QStringList stored{parent.id};
    if (children == "one gone") {
        parent.children = std::vector<poe::StashTab>{parent.children->front()};
        items = QStringList{"kept-item"};
        stored.append(kept.id);
    } else if (children == "empty") {
        parent.children->clear();
    } else {
        parent.children.reset();
    }
    stored.sort();

    f.refreshParent(parent, TabSelection::All);
    if (get_children && !items.isEmpty()) {
        f.deliverChild(parent.id, kept.id, kept);
    }

    QCOMPARE(f.refresh_count, 2);
    QCOMPARE(sortedItemIds(f.last_items), items);
    QCOMPARE(sortedItemIds(f.manager->items()), items);
    QCOMPARE(storedStashIds(*store), stored);
    const CachedItems restarted = LoadCachedItems(emptyGameData(),
                                                  QDir(f.dataDir()),
                                                  makeTestIdentity(account, kRealm, kLeague),
                                                  {});
    QCOMPARE(sortedItemIds(restarted.items), items);
}

// End-to-end F53: with the persistence wiring in place, a fresh top-level
// list deletes the rows of server-deleted tabs (a surviving Map child row
// is untouched — it is never in any list), and a Map parent's reply
// replaces its child rows.
void WorkerUpdateTest::datastoreFollowsServerDeletions()
{
    WorkerFixture f("worker-update-account-9");
    f.settings.setValue("get_map_stashes", true);

    const auto tab_a = json::readStash(stashJson("stashaaaa1", "Tab A", 0, QStringList{"a1"}));
    const auto tab_b = json::readStash(stashJson("stashbbbb1", "Tab B", 1, QStringList{"b1"}));
    const auto map_parent = json::readStash(
        stashJson("mapstash01", "Maps", 2, QStringList{"p1"}, "MapStash"));
    const auto map_child = json::readStash(
        stashJson("mapchild01", "Tier 1", 0, QStringList{"m1"}, "MapStash", "mapstash01"));
    QVERIFY(tab_a && tab_b && map_parent && map_child);
    {
        const auto store = openTestUserStore(QDir(f.dataDir()), "worker-update-account-9");
        QVERIFY(store->stashes().saveStashList({*tab_a, *tab_b, *map_parent}, kRealm, kLeague));
        QVERIFY(saveStashFixture(store->stashes(), *tab_a, kRealm, kLeague));
        QVERIFY(saveStashFixture(store->stashes(), *tab_b, kRealm, kLeague));
        QVERIFY(saveStashFixture(store->stashes(), *map_parent, kRealm, kLeague));
        QVERIFY(saveStashFixture(store->stashes(), *map_child, kRealm, kLeague));
    }

    f.start();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);
    QCOMPARE(sortedItemIds(f.last_items), QStringList({"a1", "b1", "m1", "p1"}));

    const auto store = openTestUserStore(QDir(f.dataDir()), "worker-update-account-9");
    connectPersistence(f.worker.get(), *store);

    // Server-side, Tab B was deleted; the fresh list omits it.
    f.worker->Update(TabSelection::All);
    QCOMPARE(f.callCount(), size_t(2)); // both lists
    f.deliverStashList(stashList(
        {stashJson("stashaaaa1", "Tab A", 0), stashJson("mapstash01", "Maps", 1, {}, "MapStash")}));

    // Tab A and the Map parent launch as one stash content batch; the character
    // list is still outstanding.
    QCOMPARE(f.callCount(), size_t(4));
    QVERIFY(f.hasPendingStash("stashaaaa1"));
    QVERIFY(f.hasPendingStash("mapstash01"));
    // Tab B's row is gone at list receipt; the Map child row survives.
    QCOMPARE(storedStashIds(*store), QStringList({"mapchild01", "mapstash01", "stashaaaa1"}));

    f.deliverCharacterList({});
    QCOMPARE(f.callCount(), size_t(4)); // the empty character list adds no content
    f.deliverStash("stashaaaa1", stashOf(stashJson("stashaaaa1", "Tab A", 0, QStringList{"a1"})));

    // The Map parent's reply lists a different child: the old child row is
    // replaced in the datastore and the new child launches.
    f.deliverStash(
        "mapstash01",
        stashOf(stashJson("mapstash01",
                          "Maps",
                          1,
                          QStringList{"p1"},
                          "MapStash",
                          {},
                          {stashJson("mapchild02", "Tier 2", 0, {}, "MapStash", "mapstash01")})));
    QCOMPARE(storedStashIds(*store), QStringList({"mapstash01", "stashaaaa1"}));

    QCOMPARE(f.callCount(), size_t(5));
    QVERIFY(f.hasPendingStash("mapstash01", "mapchild02"));
    f.deliverChild(
        "mapstash01",
        "mapchild02",
        stashOf(stashJson("mapchild02", "Tier 2", 0, QStringList{"m2"}, "MapStash", "mapstash01")));

    QCOMPARE(f.refresh_count, 2);
    QCOMPARE(storedStashIds(*store), QStringList({"mapchild02", "mapstash01", "stashaaaa1"}));
    QCOMPARE(sortedItemIds(f.last_items), QStringList({"a1", "m2", "p1"}));
}

// End-to-end F53 for characters: a fresh character list deletes the rows
// of server-deleted characters.
void WorkerUpdateTest::datastoreFollowsCharacterDeletions()
{
    WorkerFixture f("worker-update-account-10");

    const auto char_1 = json::readCharacter(
        characterJson("charid0001", "CharOne", QStringList{"c1-item"}));
    const auto char_2 = json::readCharacter(
        characterJson("charid0002", "CharTwo", QStringList{"c2-item"}));
    QVERIFY(char_1 && char_2);
    {
        const auto store = openTestUserStore(QDir(f.dataDir()), "worker-update-account-10");
        QVERIFY(store->characters().saveCharacterList({*char_1, *char_2}));
        QVERIFY(saveCharacterFixture(store->characters(), *char_1));
        QVERIFY(saveCharacterFixture(store->characters(), *char_2));
    }

    f.start();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);
    QCOMPARE(f.last_items.size(), size_t(2));

    const auto store = openTestUserStore(QDir(f.dataDir()), "worker-update-account-10");
    connectPersistence(f.worker.get(), *store);

    // Server-side, CharTwo was deleted; the fresh list omits it.
    f.worker->Update(TabSelection::Selected, {ItemLocation(*char_1)});
    QCOMPARE(f.callCount(), size_t(1));
    f.deliverCharacterList(characterList({characterJson("charid0001", "CharOne")}));

    QStringList ids;
    const auto characters = store->characters().getCharacterList(kRealm);
    QVERIFY(characters.has_value());
    for (const auto &character : *characters) {
        ids.append(character.id);
    }
    QCOMPARE(ids, QStringList({"charid0001"}));

    QCOMPARE(f.callCount(), size_t(2));
    QVERIFY(f.hasPendingCharacter("CharOne"));
    f.deliverCharacter("CharOne",
                       characterOf(characterJson("charid0001", "CharOne", QStringList{"c1-item"})));

    QCOMPARE(f.refresh_count, 2);
    QCOMPARE(sortedItemIds(f.last_items), QStringList({"c1-item"}));
}

// The straggler-settle path: stopped calls are settled Canceled in bulk,
// exactly once, while live calls are untouched and remain deliverable. The
// finders exclude stopped stragglers, so an active update never delivers to
// one. Driven directly against the fake to pin these harness semantics in
// isolation.
void WorkerUpdateTest::fakeSettlesStoppedStragglersCanceledExactlyOnce()
{
    NetworkManager network;
    RateLimiter limiter(network);
    FakePoeApiClient api(limiter);

    std::stop_source dead_a;
    std::stop_source dead_bob;
    std::stop_source live;
    dead_a.request_stop();
    dead_bob.request_stop();

    // Two stopped stragglers from an aborted update and one live call from the
    // next. The returned futures are retained so the settlement outcome — not
    // just the counts — is pinned.
    auto fa = api.getStash(kRealm, kLeague, "A", {}, dead_a.get_token());
    auto fbob = api.getCharacter(kRealm, "Bob", dead_bob.get_token());
    auto fc = api.getStash(kRealm, kLeague, "C", {}, live.get_token());

    QCOMPARE(api.callCount(), size_t(3));
    QCOMPARE(api.pendingCount(), size_t(3));
    QCOMPARE(api.stoppedStragglerCount(), size_t(2));

    // Only the live call is deliverable; the stopped stragglers are not.
    QVERIFY(api.hasPendingStash("C"));
    QVERIFY(!api.hasPendingStash("A"));
    QVERIFY(!api.hasPendingCharacter("Bob"));

    // Nothing is settled yet — every future is still outstanding.
    QVERIFY(!fa.isFinished());
    QVERIFY(!fbob.isFinished());
    QVERIFY(!fc.isFinished());

    // Settling the stragglers Canceled leaves only the live call pending.
    QCOMPARE(api.settleStoppedStragglers(), size_t(2));
    QCOMPARE(api.pendingCount(), size_t(1));
    QCOMPARE(api.stoppedStragglerCount(), size_t(0));

    // Each straggler finished with exactly one Canceled result — the outcome,
    // not merely a count. A Network settlement here would fail the test.
    QVERIFY(fa.isFinished());
    QCOMPARE(fa.resultCount(), 1);
    QVERIFY(!fa.result().has_value());
    QCOMPARE(fa.result().error().kind, RateLimit::FetchError::Kind::Canceled);
    QVERIFY(fbob.isFinished());
    QCOMPARE(fbob.resultCount(), 1);
    QVERIFY(!fbob.result().has_value());
    QCOMPARE(fbob.result().error().kind, RateLimit::FetchError::Kind::Canceled);

    // The live call was untouched by the sweep and is still outstanding.
    QVERIFY(!fc.isFinished());

    // A second sweep finds nothing to settle — no double-settle qFatal.
    QCOMPARE(api.settleStoppedStragglers(), size_t(0));

    // The live call is still deliverable and settles to a value on demand.
    QVERIFY(api.hasPendingStash("C"));
    api.resolveStash(api.pendingStash("C"), stashOf(stashJson("C", "Tab C", 0, QStringList{"c1"})));
    QCOMPARE(api.pendingCount(), size_t(0));
    QVERIFY(fc.isFinished());
    QCOMPARE(fc.resultCount(), 1);
    QVERIFY(fc.result().has_value());
}

// A stopped old-update straggler and a live new-update call may share a domain
// identity — a legitimate cross-update overlap that must NOT trip the F49
// duplicate tripwire. The finder resolves to the single live call; the
// straggler settles Canceled independently.
void WorkerUpdateTest::fakeTreatsCrossUpdateIdentityOverlapAsLive()
{
    NetworkManager network;
    RateLimiter limiter(network);
    FakePoeApiClient api(limiter);

    std::stop_source dead;
    std::stop_source live;
    dead.request_stop();

    // Both fetch stash "X": the first is an aborted update's straggler, the
    // second the new update's live request. Futures retained to pin outcomes.
    auto f_straggler = api.getStash(kRealm, kLeague, "X", {}, dead.get_token());
    auto f_live = api.getStash(kRealm, kLeague, "X", {}, live.get_token());
    QCOMPARE(api.pendingCount(), size_t(2));

    // Exactly one *deliverable* "X" exists, so the finder does not qFatal as an
    // F49 duplicate — it selects the live call, and the straggler stays put.
    QVERIFY(api.hasPendingStash("X"));
    api.resolveStash(api.pendingStash("X"), stashOf(stashJson("X", "Tab X", 0, QStringList{"x1"})));

    // The live call — and only it — finished with a value; the straggler is
    // still outstanding, not collateral of the delivery.
    QVERIFY(f_live.isFinished());
    QVERIFY(f_live.result().has_value());
    QVERIFY(!f_straggler.isFinished());

    // The straggler is still owed a settlement; the sweep clears it Canceled.
    QCOMPARE(api.pendingCount(), size_t(1));
    QCOMPARE(api.stoppedStragglerCount(), size_t(1));
    QCOMPARE(api.settleStoppedStragglers(), size_t(1));
    QCOMPARE(api.pendingCount(), size_t(0));
    QVERIFY(f_straggler.isFinished());
    QCOMPARE(f_straggler.resultCount(), 1);
    QVERIFY(!f_straggler.result().has_value());
    QCOMPARE(f_straggler.result().error().kind, RateLimit::FetchError::Kind::Canceled);
}

// Every list/content call in one update carries the same non-default
// stop_token; the token is stopped when the update is over, by a terminal
// failure and by a clean finish alike (#573); the next update carries a
// distinct, unstopped one. This is what makes the token the update's identity.
// Character-content and reply-discovered child calls sharing the same token are
// pinned in stagedBatchesRunConcurrentlyPreservingLaneOrder, where all four
// call kinds are concurrently in flight under one token.
void WorkerUpdateTest::everyCallInAnUpdateSharesOneTokenAndTheNextUpdateGetsAFreshOne()
{
    WorkerFixture f("wtoken");
    f.start();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);

    const auto s1 = stashJson("stok1", "Tab S1", 0);

    f.worker->Update(TabSelection::All);
    // Both lists are issued up front under one update token that can be stopped
    // (non-default) and has not been stopped yet. Addressed by identity.
    QCOMPARE(f.callCount(), size_t(2));
    const std::stop_token token = f.api.tokenForStashList(kRealm, kLeague);
    QVERIFY(token.stop_possible());
    QVERIFY(!token.stop_requested());
    QVERIFY(f.api.tokenForCharacterList(kRealm) == token); // the character list shares it

    f.deliverStashList(stashList({s1}));
    QCOMPARE(f.callCount(), size_t(3)); // + content fetch for stok1
    // The content fetch shares the same update token — the same object identity,
    // not merely an equal value.
    QVERIFY(f.api.tokenForStash("stok1") == token);
    f.deliverCharacterList({});
    QCOMPARE(f.callCount(), size_t(3)); // the empty character list adds no content

    // A terminal failure stops that shared token (first-failure stop).
    QVERIFY(f.hasPendingStash("stok1"));
    f.failStash("stok1");
    QVERIFY(token.stop_requested());
    QCOMPARE(f.refresh_count, 1);

    // The next update gets a fresh source: its token can still be stopped, has
    // not been, and is a different token from the stopped one — and both its
    // lists share that new token.
    f.worker->Update(TabSelection::All);
    QCOMPARE(f.callCount(), size_t(5));
    const std::stop_token token2 = f.api.tokenForStashList(kRealm, kLeague);
    QVERIFY(token2.stop_possible());
    QVERIFY(!token2.stop_requested());
    QVERIFY(token2 != token);
    QVERIFY(f.api.tokenForCharacterList(kRealm) == token2);

    // The second update runs to a clean finish, and that stops its token too:
    // the update is over, however it ended.
    f.deliverStashList(stashList({s1}));
    f.deliverCharacterList({});
    QVERIFY(!token2.stop_requested());
    f.deliverStash("stok1", stashOf(stashJson("stok1", "Tab S1", 0, QStringList{"i1"})));
    QCOMPARE(f.refresh_count, 2);
    QVERIFY(token2.stop_requested());
}

// A first list whose future is already finished runs its continuation INLINE
// during the launch loop. It must not finalize early or corrupt the counters
// that were initialized before the launch — the update proceeds and completes
// normally.
void WorkerUpdateTest::readyFirstListRunsInlineWithoutCorruptingCounters()
{
    WorkerFixture f("winit-ok");
    f.start();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);

    // Arm the stash list to come back already-finished with one tab.
    f.api.preresolveStashList(stashList({stashJson("sready1", "Tab R1", 0)}));

    f.worker->Update(TabSelection::All);
    // The ready stash list ran inline during launch: it processed its tab and
    // launched that tab's content batch immediately (network-redesign D6, not held behind the
    // character list), then RunUpdate issued the character list. The needed
    // counter was initialized before that inline content launch, so nothing
    // finalized early or corrupted the run.
    QCOMPARE(f.callCount(), size_t(3)); // stash list + sready1 content + character list
    QVERIFY(f.hasPendingCharacterList());
    QVERIFY(f.hasPendingStash("sready1"));
    QCOMPARE(f.refresh_count, 1);

    f.deliverCharacterList({});
    f.deliverStash("sready1", stashOf(stashJson("sready1", "Tab R1", 0, QStringList{"r1"})));

    // The inline-ready first list did not corrupt the run: exactly one fresh
    // refresh with the expected item.
    QCOMPARE(f.refresh_count, 2);
    QCOMPARE(sortedItemIds(f.last_items), QStringList({"r1"}));
}

// A first list whose future is already finished with a FAILURE runs inline
// during launch and aborts the update cleanly — no early emit. The character
// list is still issued (network-redesign D6: every required list is launched
// even when an earlier ready failure has already stopped the token), so it
// comes back a stopped straggler that settles Canceled and mutates nothing.
void WorkerUpdateTest::readyFirstListErrorAbortsLeavingTheSecondListAStraggler()
{
    WorkerFixture f("winit-err");
    f.start();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);

    f.api.prerejectStashList(RateLimit::FetchError::Kind::Network);

    f.worker->Update(TabSelection::All);
    // Both lists were launched. The stash list failed inline and stopped the
    // shared token before the update went idle; the character list still went
    // out and now carries that stopped token — a straggler, not deliverable. No
    // content, no emit.
    QCOMPARE(f.callCount(), size_t(2));
    QVERIFY(!f.hasPendingCharacterList());
    QCOMPARE(f.api.stoppedStragglerCount(), size_t(1));
    QCOMPARE(f.refresh_count, 1);

    // Settling the straggler Canceled mutates nothing and leaves no emit; the
    // worker is already idle.
    QCOMPARE(f.settleStragglers(), size_t(1));
    QCOMPARE(f.refresh_count, 1);
    QCOMPARE(f.api.pendingCount(), size_t(0));

    // The worker returned to idle: a fresh update is accepted and completes,
    // proving the inline failure did not wedge anything.
    const auto s1 = stashJson("sready1", "Tab R1", 0);
    f.worker->Update(TabSelection::All);
    f.deliverStashList(stashList({s1}));
    f.deliverCharacterList({});
    f.deliverStash("sready1", stashOf(stashJson("sready1", "Tab R1", 0, QStringList{"r1"})));
    QCOMPARE(f.refresh_count, 2);
}

// An exceptional facade future, which the facade's value-only boundary forbids,
// is caught by the per-fetch task's root catch-all, which turns it into an
// ordinary failure: the first-failure stop fires and the update aborts to idle
// through the direct terminal path instead of wedging.
void WorkerUpdateTest::exceptionalFetchIsCaughtAndAbortsTheUpdate()
{
    WorkerFixture f("wthrow");
    f.start();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);

    const auto s1 = stashJson("sthrow1", "Tab T1", 0);

    f.worker->Update(TabSelection::All);
    f.deliverStashList(stashList({s1}));
    f.deliverCharacterList({});
    QCOMPARE(f.callCount(), size_t(3));
    QVERIFY(f.hasPendingStash("sthrow1"));
    const std::stop_token token = f.api.tokenForStash("sthrow1"); // captured while pending

    // The content fetch's future rethrows at co_await.
    f.throwStash("sthrow1");

    // No new refresh (the update aborted), and the shared token was stopped by
    // the first-failure path the catch-all fed into.
    QCOMPARE(f.refresh_count, 1);
    QVERIFY(token.stop_requested());

    // The failed fetch is NOT counted as received: failure takes the direct
    // terminal abort and leaves the counters untouched. The one tab was needed
    // but never received.
    QCOMPARE(f.access().progressCounters().stashes_needed, size_t(1));
    QCOMPARE(f.access().progressCounters().stashes_received, size_t(0));

    // Not wedged: the worker is idle again and a fresh update completes.
    f.worker->Update(TabSelection::All);
    f.deliverStashList(stashList({s1}));
    f.deliverCharacterList({});
    f.deliverStash("sthrow1", stashOf(stashJson("sthrow1", "Tab T1", 0, QStringList{"t1"})));
    QCOMPARE(f.refresh_count, 2);
}

// An exception from inside a fetch continuation is contained by the per-fetch
// task's WHOLE-body catch-all, which takes the direct terminal AbortUpdate()
// path. The fault fires from a failure handler AFTER it has already stopped the
// update token but BEFORE it reaches its own AbortUpdate() — so the catch-all
// must NOT gate on the token: a token-guarded catch would misread this
// still-active update as already cancelled, skip the abort, and wedge. Two
// things make the unconditional abort safe: AbortUpdate() is idempotent and
// WorkerState-guarded, and a genuinely stale straggler never reaches the
// handler at all (the post-await token gate discards it before the try body
// runs), so the only throw that can reach this catch belongs to the active
// update. Uses the injected fault hook — never Qt's undefined slot-throwing
// behavior.
void WorkerUpdateTest::handlerExceptionAbortsToIdleInsteadOfWedging()
{
    WorkerFixture f("whandlerthrow");
    f.start();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);

    const auto s1 = stashJson("shthrow1", "Tab H1", 0);

    // Drive to the content stage with the hook unarmed (so RunUpdate does not
    // consume it), then arm it: the content failure's handler stops the token
    // and hits the fault site before setting its completion flags.
    f.worker->Update(TabSelection::All);
    f.deliverStashList(stashList({s1}));
    f.deliverCharacterList({});
    QVERIFY(f.hasPendingStash("shthrow1"));

    f.access().setFaultHook([] { throw std::runtime_error("failure handler exploded"); });
    f.failStash("shthrow1");

    // Contained and forced terminal: no refresh, no leaked handle, no wedge.
    QCOMPARE(f.refresh_count, 1);
    QCOMPARE(f.access().outstandingFetchTasks(), size_t(0));
    // The fault fired at the handler's site, not in the terminal delivery: the
    // abort from the catch-all delivered the update's terminal event.
    QCOMPARE(f.terminals.size(), size_t(1));

    // Recovery reaches Idle: a fresh update is accepted and completes.
    f.worker->Update(TabSelection::All);
    f.deliverStashList(stashList({s1}));
    f.deliverCharacterList({});
    f.deliverStash("shthrow1", stashOf(stashJson("shthrow1", "Tab H1", 0, QStringList{"h1"})));
    QCOMPARE(f.refresh_count, 2);
}

// The root orchestration's own body has a catch-all distinct from the per-fetch
// tasks'. A throw in orchestration itself — before any list is launched — is
// contained there and drives the same terminal AbortUpdate(), rather than
// escaping into the caller (ItemsManager / the UI). Recovery proves the worker
// reached Idle.
void WorkerUpdateTest::rootOrchestrationExceptionAbortsToIdle()
{
    WorkerFixture f("wrootthrow");
    f.start();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);

    // Armed before Update(): RunUpdate() hits the root fault site at the top of
    // its body, before launching any list.
    f.access().setFaultHook([] { throw std::runtime_error("orchestration exploded"); });
    f.worker->Update(TabSelection::All);

    // Aborted before any request was issued, and it did not escape or wedge.
    QCOMPARE(f.callCount(), size_t(0));
    QCOMPARE(f.refresh_count, 1);
    QCOMPARE(f.access().outstandingFetchTasks(), size_t(0));
    // The fault fired at the root site, not in the terminal delivery: the
    // abort from the catch-all delivered the update's terminal event.
    QCOMPARE(f.terminals.size(), size_t(1));

    // Recovery reaches Idle.
    const auto s1 = stashJson("srthrow1", "Tab R1", 0);
    f.worker->Update(TabSelection::All);
    f.deliverStashList(stashList({s1}));
    f.deliverCharacterList({});
    f.deliverStash("srthrow1", stashOf(stashJson("srthrow1", "Tab R1", 0, QStringList{"r1"})));
    QCOMPARE(f.refresh_count, 2);
}

// Each per-fetch completion schedules a deferred sweep that runs on a later
// event-loop turn (via a queued invocation — outside the completing coroutine)
// and destroys only finished handles. Across a full update every launched
// per-fetch handle is reclaimed and none is left live.
void WorkerUpdateTest::completionsScheduleADeferredSweepThatReclaimsFinishedHandles()
{
    WorkerFixture f("wsweep");
    f.start();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);

    // The observer starts clean: the initial parse launches no fetches.
    QCOMPARE(f.sweep.scheduled, 0);
    QCOMPARE(f.sweep.executed, 0);

    const auto s1 = stashJson("ssweep1", "Tab W1", 0);

    f.worker->Update(TabSelection::All);

    // The stash-list completion launches its content batch and schedules one
    // deferred sweep. That sweep destroys the finished stash-list handle but
    // PRESERVES the two suspended handles it left in flight — the still-pending
    // character list and the just-launched content fetch. Only ready handles
    // are reclaimed; destroying a suspended one would detach, not stop, it.
    f.deliverStashList(stashList({s1}));
    QCOMPARE(f.sweep.executed, 1);
    QCOMPARE(f.sweep.destroyed, 1);
    QCOMPARE(f.sweep.live_after, size_t(2)); // character list + content, both suspended
    QCOMPARE(f.access().outstandingFetchTasks(), size_t(2));

    // The character-list completion schedules another sweep (a later completion
    // always schedules its own), which reclaims the character-list handle and
    // leaves the suspended content handle live.
    f.deliverCharacterList({});
    QCOMPARE(f.sweep.executed, 2);
    QCOMPARE(f.sweep.destroyed, 2);
    QCOMPARE(f.sweep.live_after, size_t(1));

    // The final content completion sweeps the last handle; nothing is left live.
    f.deliverStash("ssweep1", stashOf(stashJson("ssweep1", "Tab W1", 0, QStringList{"w1"})));
    QCOMPARE(f.refresh_count, 2);
    QCOMPARE(f.sweep.scheduled, 3);
    QCOMPARE(f.sweep.executed, 3);
    QCOMPARE(f.sweep.destroyed, 3);
    QCOMPARE(f.sweep.live_after, size_t(0));
    QCOMPARE(f.access().outstandingFetchTasks(), size_t(0));
}

// The worker submits both lists and each lane's complete content batch without
// one-at-a-time serialization (F56). One scenario covers both lists up front;
// each list's whole content batch, with character work in flight while stash
// work is outstanding; folder children joining the list batch and
// reply-discovered Map children launching as one batch; and source traversal
// order within every lane — stash, character, AND the reply-discovered child
// lane — shown by deliberately non-sorted identities, with no global lane order
// asserted. It also pins that every list, content, and child call in the update
// shares the one update token. A serial worker would leave only one content
// fetch in flight at a time, so the simultaneous-pending and lane-order
// assertions below could not all hold.
void WorkerUpdateTest::stagedBatchesRunConcurrentlyPreservingLaneOrder()
{
    WorkerFixture f("wf56");
    f.settings.setValue("get_map_stashes", true);
    f.start();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);

    // A stash list in deliberately non-sorted order: s_zzz1 (sorts LAST) is
    // listed first, a folder with two nested children sits in the middle, and a
    // Map stash is last. A serial or sorted worker would not launch these in
    // this order.
    const std::vector<poe::StashTab> stashes = stashList(
        {stashJson("s_zzz1", "Zzz Tab", 5),
         stashJson("s_aaa1", "Aaa Tab", 2),
         stashJson("fold01",
                   "My Folder",
                   0,
                   {},
                   "Folder",
                   {},
                   {stashJson("fchild1", "Child One", 0, {}, "PremiumStash", "fold01"),
                    stashJson("fchild2", "Child Two", 1, {}, "PremiumStash", "fold01")}),
         stashJson("map01", "Maps", 9, {}, "MapStash")});
    const std::vector<poe::Character> characters = characterList(
        {characterJson("zedid00001", "Zed"), characterJson("annid00001", "Ann")});

    // A full update issues both lists at once.
    f.worker->Update(TabSelection::All);
    QCOMPARE(f.callCount(), size_t(2));
    QVERIFY(f.hasPendingStashList());
    QVERIFY(f.hasPendingCharacterList());

    // Capture the update token while both lists are pending; every list,
    // content, and child call in this update must share it.
    const std::stop_token token = f.api.tokenForStashList(kRealm, kLeague);
    QVERIFY(token.stop_possible());
    QVERIFY(!token.stop_requested());
    QVERIFY(f.api.tokenForCharacterList(kRealm) == token);

    // The stash list's whole content batch goes out at once: the two plain tabs,
    // the folder, its two recursively discovered children (which join this list
    // batch), and the Map parent — six fetches, none held behind another.
    f.deliverStashList(stashes);
    QCOMPARE(f.callCount(), size_t(8));
    QVERIFY(f.hasPendingStash("s_zzz1"));
    QVERIFY(f.hasPendingStash("s_aaa1"));
    QVERIFY(f.hasPendingStash("fold01"));
    QVERIFY(f.hasPendingStash("fchild1"));
    QVERIFY(f.hasPendingStash("fchild2"));
    QVERIFY(f.hasPendingStash("map01"));

    // Within the stash lane the launch order is the list's source traversal
    // order (folder children immediately after their folder), NOT the ids'
    // sorted order — s_zzz1 sorts last but launched first. Addressed by the
    // lane's own submission order, never a global call index.
    QCOMPARE(f.api.stashFetchOrder(),
             QStringList({"s_zzz1", "s_aaa1", "fold01", "fchild1", "fchild2", "map01"}));

    // Every stash content fetch carries the same update token the lists did —
    // same object identity, not merely an equal value.
    QVERIFY(f.api.tokenForStash("s_zzz1") == token);
    QVERIFY(f.api.tokenForStash("fchild1") == token);

    // The character list's content batch launches from its own handler — while
    // every stash fetch above is still outstanding. This is the cross-lane
    // concurrency F56 is about: character work is not queued behind stash work.
    f.deliverCharacterList(characters);
    QCOMPARE(f.callCount(), size_t(10));
    QVERIFY(f.hasPendingCharacter("Zed"));
    QVERIFY(f.hasPendingCharacter("Ann"));
    QVERIFY(f.hasPendingStash("s_zzz1")); // stash lane still outstanding meanwhile
    QVERIFY(f.hasPendingStash("map01"));
    // Character lane keeps its own source order (Zed before Ann, though Ann sorts
    // first). No order is asserted BETWEEN the lanes.
    QCOMPARE(f.api.characterFetchOrder(), QStringList({"Zed", "Ann"}));

    // The character content batch carries the same update token, proving it is
    // not just the stash lane that shares identity.
    QVERIFY(f.api.tokenForCharacter("Zed") == token);
    QVERIFY(f.api.tokenForCharacter("Ann") == token);

    // Deliver the whole population in a deliberately scrambled order — arbitrary
    // completion order is supported.
    f.deliverStash("s_aaa1", stashOf(stashJson("s_aaa1", "Aaa Tab", 2, QStringList{"a1"})));
    f.deliverCharacter("Ann", characterOf(characterJson("annid00001", "Ann", QStringList{"ann1"})));
    f.deliverStash("fchild2", stashOf(stashJson("fchild2", "Child Two", 1, QStringList{"fc2"})));

    // The Map parent's reply discovers two children in deliberately non-sorted
    // source order (mc2 before mc1); they launch as one complete child batch,
    // not one at a time.
    f.deliverStash("map01",
                   stashOf(stashJson("map01",
                                     "Maps",
                                     9,
                                     QStringList{"mp1"},
                                     "MapStash",
                                     {},
                                     {stashJson("mc2", "Tier 2", 1, {}, "MapStash", "map01"),
                                      stashJson("mc1", "Tier 1", 0, {}, "MapStash", "map01")})));
    QCOMPARE(f.callCount(), size_t(12));
    QVERIFY(f.hasPendingStash("map01", "mc1"));
    QVERIFY(f.hasPendingStash("map01", "mc2"));

    // The reply-discovered child batch keeps its source traversal order,
    // addressed by parent/substash identity. Non-sorted on purpose — a sorted
    // or serialized launch would flip it to {mc1, mc2} here.
    QCOMPARE(f.api.substashFetchOrder("map01"), QStringList({"mc2", "mc1"}));

    // The reply-discovered children share the one update token too, so every
    // list, content, AND child call in this update has one identity.
    QVERIFY(f.api.tokenForStash("map01", "mc1") == token);
    QVERIFY(f.api.tokenForStash("map01", "mc2") == token);

    f.deliverStash("s_zzz1", stashOf(stashJson("s_zzz1", "Zzz Tab", 5, QStringList{"z1"})));
    f.deliverStash("fold01", stashOf(stashJson("fold01", "My Folder", 0, {}, "Folder")));
    f.deliverCharacter("Zed", characterOf(characterJson("zedid00001", "Zed", QStringList{"zed1"})));
    f.deliverStash("fchild1", stashOf(stashJson("fchild1", "Child One", 0, QStringList{"fc1"})));
    f.deliverChild("map01",
                   "mc2",
                   stashOf(stashJson("mc2", "Tier 2", 1, QStringList{"m2"}, "MapStash", "map01")));
    // Still one child outstanding: the update has not finished.
    QCOMPARE(f.refresh_count, 1);
    f.deliverChild("map01",
                   "mc1",
                   stashOf(stashJson("mc1", "Tier 1", 0, QStringList{"m1"}, "MapStash", "map01")));

    QCOMPARE(f.refresh_count, 2);
    QCOMPARE(sortedItemIds(f.last_items),
             QStringList({"a1", "ann1", "fc1", "fc2", "m1", "m2", "mp1", "z1", "zed1"}));
}

// Two worker fetches are in flight under one shared token; one fails
// terminally, which stops the token and returns the worker to idle immediately,
// leaving the sibling as a straggler. When the sibling settles Canceled its
// consumer resumes, sees the stopped token, and returns without running the
// handler — it mutates no state, emits nothing, causes no second terminal
// transition, and adds no failure that could corrupt the next update.
void WorkerUpdateTest::stoppedSiblingResumesCanceledAndMutatesNothing()
{
    WorkerFixture f("wer1");

    const auto tab_a = json::readStash(stashJson("stashaaaa1", "Tab A", 0, QStringList{"a1"}));
    const auto tab_b = json::readStash(stashJson("stashbbbb1", "Tab B", 1, QStringList{"b1"}));
    QVERIFY(tab_a && tab_b);
    {
        const auto store = openTestUserStore(QDir(f.dataDir()), "wer1");
        QVERIFY(store->stashes().saveStashList({*tab_a, *tab_b}, kRealm, kLeague));
        QVERIFY(saveStashFixture(store->stashes(), *tab_a, kRealm, kLeague));
        QVERIFY(saveStashFixture(store->stashes(), *tab_b, kRealm, kLeague));
    }

    f.start();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);
    QCOMPARE(sortedItemIds(f.last_items), QStringList({"a1", "b1"}));

    const std::vector<poe::StashTab> fresh = stashList(
        {stashJson("stashaaaa1", "Tab A", 0), stashJson("stashbbbb1", "Tab B", 1)});

    f.worker->Update(TabSelection::All);
    QCOMPARE(f.callCount(), size_t(2));
    f.deliverStashList(fresh);
    // Both tab contents are in flight at once under the same update token.
    QCOMPARE(f.callCount(), size_t(4));
    QVERIFY(f.hasPendingStash("stashaaaa1"));
    QVERIFY(f.hasPendingStash("stashbbbb1"));
    f.deliverCharacterList({});
    const std::stop_token token = f.api.tokenForStash("stashaaaa1");
    QVERIFY(token.stop_possible());
    QVERIFY(f.api.tokenForStash("stashbbbb1") == token); // the sibling shares the token

    // Tab A's fetch fails: first-failure stops the shared token and the update
    // goes idle at once, leaving tab B's fetch in flight as a straggler.
    f.failStash("stashaaaa1");
    QVERIFY(token.stop_requested());
    QCOMPARE(f.refresh_count, 1);
    QCOMPARE(f.api.stoppedStragglerCount(), size_t(1));

    const QStringList before = sortedItemIds(f.last_items);

    // The sibling settles Canceled and resumes: no emit, no state change, no
    // second terminal transition.
    QCOMPARE(f.settleStragglers(), size_t(1));
    QCOMPARE(f.refresh_count, 1);
    QCOMPARE(sortedItemIds(f.last_items), before);

    // The straggler carried no failure or corruption into the next update, which
    // completes cleanly.
    f.worker->Update(TabSelection::All);
    f.deliverStashList(fresh);
    f.deliverCharacterList({});
    f.deliverStash("stashaaaa1",
                   stashOf(stashJson("stashaaaa1", "Tab A", 0, QStringList{"a1-new"})));
    f.deliverStash("stashbbbb1",
                   stashOf(stashJson("stashbbbb1", "Tab B", 1, QStringList{"b1-new"})));
    QCOMPARE(f.refresh_count, 2);
    QCOMPARE(sortedItemIds(f.last_items), QStringList({"a1-new", "b1-new"}));
}

// The character list succeeds and launches its content while the stash list is
// still outstanding; then the stash list fails. First-failure must terminate
// the update immediately (network-redesign D6): the list-failure branch takes
// the direct terminal AbortUpdate() path, which returns the worker to Idle at
// once regardless of the completion counters, abandoning the in-flight
// character content as a stopped straggler. Waiting for CheckUpdateFinished's
// success-equality instead would hang here, because the abandoned character
// content is never received. The worker is not wedged: it accepts and completes
// a fresh update afterward.
void WorkerUpdateTest::listFailureWithSiblingContentInFlightTerminatesCleanly()
{
    WorkerFixture f("wer1-list");

    const auto char_1 = json::readCharacter(
        characterJson("charid0001", "CharOne", QStringList{"c1"}));
    QVERIFY(char_1);
    {
        const auto store = openTestUserStore(QDir(f.dataDir()), "wer1-list");
        QVERIFY(store->characters().saveCharacterList({*char_1}));
        QVERIFY(saveCharacterFixture(store->characters(), *char_1));
    }

    f.start();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);

    f.worker->Update(TabSelection::All);
    QCOMPARE(f.callCount(), size_t(2));
    // The character list arrives first and launches its content while the stash
    // list is still in flight.
    f.deliverCharacterList(characterList({characterJson("charid0001", "CharOne")}));
    QCOMPARE(f.callCount(), size_t(3));
    QVERIFY(f.hasPendingCharacter("CharOne"));
    QVERIFY(f.hasPendingStashList());

    // Now the stash list fails. The update must return to idle at once, leaving
    // the character content as a stopped straggler — not wedge on it.
    f.failStashList();
    QCOMPARE(f.refresh_count, 1);
    QCOMPARE(f.api.stoppedStragglerCount(), size_t(1)); // the character content
    QCOMPARE(f.settleStragglers(), size_t(1));

    // Not wedged: a fresh update is accepted and completes.
    f.worker->Update(TabSelection::All);
    QCOMPARE(f.callCount(), size_t(5)); // + both lists of the recovery update
    f.deliverStashList({});
    f.deliverCharacterList(characterList({characterJson("charid0001", "CharOne")}));
    f.deliverCharacter("CharOne",
                       characterOf(characterJson("charid0001", "CharOne", QStringList{"c1-new"})));
    QCOMPARE(f.refresh_count, 2);
    QCOMPARE(sortedItemIds(f.last_items), QStringList({"c1-new"}));
}

// Both content fetches of a stash batch come back already-finished, while the
// stash list's handler is launching them. A reply is handled alone
// (network-redesign D6, #693), so they wait for that handler: the whole batch
// is out, and counted as needed, before the first of them is handled, and the
// first cannot finalize the update on its own — only after BOTH are handled
// does it finish, with both tabs' items. The character list is delivered first
// so both lists are already done when the ready batch launches, which is
// exactly the ordering under which a reply handled during the launch, against a
// count still being tallied, would finalize early after only one tab.
void WorkerUpdateTest::readyContentBatchWaitsForTheHandlerThatLaunchedIt()
{
    WorkerFixture f("winit-content");
    f.start();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);

    f.api.preresolveStash(stashOf(stashJson("sc_a", "Tab A", 0, QStringList{"a1"})));
    f.api.preresolveStash(stashOf(stashJson("sc_b", "Tab B", 1, QStringList{"b1"})));

    // How many fetches the update had launched when each tab's delta went out.
    QList<size_t> calls_at_delta;
    QObject::connect(f.worker.get(),
                     &RefreshWorker::TabRefreshed,
                     f.worker.get(),
                     [&](const ItemLocation &, const Items &) {
                         calls_at_delta.append(f.callCount());
                     });

    f.worker->Update(TabSelection::All);
    QCOMPARE(f.callCount(), size_t(2));
    f.deliverCharacterList({}); // both lists done before the ready batch launches
    f.deliverStashList(stashList({stashJson("sc_a", "Tab A", 0), stashJson("sc_b", "Tab B", 1)}));

    // A ready reply waits for the handler that launched its fetch, so the
    // whole batch is out before the first of it is handled.
    QCOMPARE(calls_at_delta, QList<size_t>({4, 4}));

    // Both ready replies were handled before the stash list's delivery
    // returned; the update finished exactly once, with both.
    QCOMPARE(f.refresh_count, 2);
    QCOMPARE(sortedItemIds(f.last_items), QStringList({"a1", "b1"}));
}

// The first fetch of a stash batch comes back already-failed, while the stash
// list's handler is launching the batch. The failure waits for that handler
// like any reply (network-redesign D6, #693), so the whole batch is launched,
// for an update that has not failed: the second fetch goes out with a live
// token. Then the failure is handled: it stops the token and returns the worker
// to idle, and the second fetch is a straggler.
void WorkerUpdateTest::readyContentErrorStillLaunchesTheRestOfTheBatch()
{
    WorkerFixture f("winit-content-err");
    f.start();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);

    f.api.prerejectStash(RateLimit::FetchError::Kind::Network);

    // How many fetches the update had launched when its terminal event went out.
    size_t calls_at_terminal = 0;
    QObject::connect(f.worker.get(),
                     &RefreshWorker::RefreshFinished,
                     f.worker.get(),
                     [&](const RefreshOutcome &) { calls_at_terminal = f.callCount(); });

    f.worker->Update(TabSelection::All);
    f.deliverCharacterList({});
    f.deliverStashList(stashList({stashJson("sc_a", "Tab A", 0), stashJson("sc_b", "Tab B", 1)}));

    // The ready failure waits for the handler that launched its fetch, so
    // the whole batch is out before it ends the update.
    QCOMPARE(calls_at_terminal, size_t(4));

    // Both content fetches were issued: sc_a is settled (ready-error), sc_b
    // is a stopped straggler.
    QCOMPARE(f.callCount(), size_t(4));
    QCOMPARE(f.refresh_count, 1);
    QVERIFY(!f.hasPendingStash("sc_a"));
    QCOMPARE(f.api.stoppedStragglerCount(), size_t(1));

    QCOMPARE(f.settleStragglers(), size_t(1));
    QCOMPARE(f.refresh_count, 1);
    QCOMPARE(f.api.pendingCount(), size_t(0));

    // Recovery: the ready failure did not wedge the worker.
    f.worker->Update(TabSelection::All);
    f.deliverStashList(stashList({stashJson("sc_a", "Tab A", 0), stashJson("sc_b", "Tab B", 1)}));
    f.deliverCharacterList({});
    f.deliverStash("sc_a", stashOf(stashJson("sc_a", "Tab A", 0, QStringList{"a1"})));
    f.deliverStash("sc_b", stashOf(stashJson("sc_b", "Tab B", 1, QStringList{"b1"})));
    QCOMPARE(f.refresh_count, 2);
}

// A Map parent's reply discovers two children and one of them comes back
// already-finished, while the parent's handler is launching them. It waits for
// that handler (network-redesign D6, #693): both children are out and tallied
// into the completion total before it is handled, so it does not finalize the
// update early — the update finishes only after the second child arrives, with
// both children's items.
void WorkerUpdateTest::readyChildWaitsForItsParentsHandler()
{
    WorkerFixture f("winit-child");
    f.settings.setValue("get_map_stashes", true);

    const auto tab_a = json::readStash(stashJson("stashaaaa1", "Tab A", 0, QStringList{"a1"}));
    QVERIFY(tab_a);
    {
        const auto store = openTestUserStore(QDir(f.dataDir()), "winit-child");
        QVERIFY(store->stashes().saveStashList({*tab_a}, kRealm, kLeague));
        QVERIFY(saveStashFixture(store->stashes(), *tab_a, kRealm, kLeague));
    }

    f.start();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);

    f.worker->Update(TabSelection::All);
    f.deliverStashList(stashList(
        {stashJson("stashaaaa1", "Tab A", 0), stashJson("map01", "Maps", 1, {}, "MapStash")}));
    f.deliverCharacterList({});
    f.deliverStash("stashaaaa1", stashOf(stashJson("stashaaaa1", "Tab A", 0, QStringList{"a1"})));

    // How many fetches the update had launched when the ready child's delta
    // went out.
    size_t calls_at_child_delta = 0;
    QObject::connect(f.worker.get(),
                     &RefreshWorker::TabRefreshed,
                     f.worker.get(),
                     [&](const ItemLocation &location, const Items &) {
                         if (location.fetch_id() == "mc1") {
                             calls_at_child_delta = f.callCount();
                         }
                     });
    const size_t calls_before = f.callCount();

    // Arm the first child to come back already-finished, then deliver the parent:
    // its reply launches the [mc1, mc2] child batch, and mc1 is handled when
    // the parent's handler has returned.
    f.api.preresolveStash(
        stashOf(stashJson("mc1", "Tier 1", 0, QStringList{"m1"}, "MapStash", "map01")));
    f.deliverStash("map01",
                   stashOf(stashJson("map01",
                                     "Maps",
                                     1,
                                     QStringList{"mp1"},
                                     "MapStash",
                                     {},
                                     {stashJson("mc1", "Tier 1", 0, {}, "MapStash", "map01"),
                                      stashJson("mc2", "Tier 2", 1, {}, "MapStash", "map01")})));

    // The ready child waits for its parent's handler, so both children are
    // out before it is handled.
    QCOMPARE(calls_at_child_delta, calls_before + 2);

    // mc1 has been handled, but the update is NOT finished: mc2 is still
    // outstanding.
    QCOMPARE(f.refresh_count, 1);
    QVERIFY(!f.hasPendingStash("map01", "mc1")); // ready, settled at once
    QVERIFY(f.hasPendingStash("map01", "mc2"));

    f.deliverChild("map01",
                   "mc2",
                   stashOf(stashJson("mc2", "Tier 2", 1, QStringList{"m2"}, "MapStash", "map01")));

    // Only now does the update finish, with the parent's and both children's items.
    QCOMPARE(f.refresh_count, 2);
    QCOMPARE(sortedItemIds(f.last_items), QStringList({"a1", "m1", "m2", "mp1"}));
}

// The FIRST Map child comes back already-failed during the child batch launch.
// Like the content-batch error case, the failure waits for the handler that is
// launching the batch, so the whole child stage is launched — the second child
// goes out with a live token, and is a straggler once the failure is handled —
// and the parent must stay retryable (its child cycle never completed), with
// exactly one failure transition.
void WorkerUpdateTest::readyChildErrorStillLaunchesTheRestAndParentStaysRetryable()
{
    WorkerFixture f("winit-child-err");
    f.settings.setValue("get_map_stashes", true);

    const auto tab_a = json::readStash(stashJson("stashaaaa1", "Tab A", 0, QStringList{"a1"}));
    QVERIFY(tab_a);
    {
        const auto store = openTestUserStore(QDir(f.dataDir()), "winit-child-err");
        QVERIFY(store->stashes().saveStashList({*tab_a}, kRealm, kLeague));
        QVERIFY(saveStashFixture(store->stashes(), *tab_a, kRealm, kLeague));
    }

    f.start();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);

    const std::vector<poe::StashTab> stash_list = stashList(
        {stashJson("stashaaaa1", "Tab A", 0), stashJson("map01", "Maps", 1, {}, "MapStash")});
    const poe::StashTab parent_body = stashOf(
        stashJson("map01",
                  "Maps",
                  1,
                  QStringList{"mp1"},
                  "MapStash",
                  {},
                  {stashJson("mc1", "Tier 1", 0, {}, "MapStash", "map01"),
                   stashJson("mc2", "Tier 2", 1, {}, "MapStash", "map01")}));

    f.worker->Update(TabSelection::All);
    f.deliverStashList(stash_list);
    f.deliverCharacterList({});
    f.deliverStash("stashaaaa1", stashOf(stashJson("stashaaaa1", "Tab A", 0, QStringList{"a1"})));

    // How many fetches the update had launched when its terminal event went out.
    size_t calls_at_terminal = 0;
    QObject::connect(f.worker.get(),
                     &RefreshWorker::RefreshFinished,
                     f.worker.get(),
                     [&](const RefreshOutcome &) { calls_at_terminal = f.callCount(); });
    const size_t calls_before = f.callCount();

    const size_t mark = f.status_updates.size();
    // Arm the first child to fail already-finished, then deliver the parent: its
    // reply launches the [mc1, mc2] child batch, and mc1's failure is handled
    // when the parent's handler has returned.
    f.api.prerejectStash(RateLimit::FetchError::Kind::Network);
    f.deliverStash("map01", parent_body);

    // The ready failure waits for its parent's handler, so both children are
    // out before it ends the update.
    QCOMPARE(calls_at_terminal, calls_before + 2);

    // The whole child stage launched: mc1 is settled (ready-error), mc2 is a
    // straggler of the update the failure ended. One failure transition.
    QVERIFY(!f.hasPendingStash("map01", "mc1"));
    QCOMPARE(f.api.stoppedStragglerCount(), size_t(1)); // mc2
    QCOMPARE(f.refresh_count, 1);
    QCOMPARE(f.readyTransitionsSince(mark), 1);
    QCOMPARE(f.settleStragglers(), size_t(1));

    // The parent's child cycle failed. Refetch it by including it in the
    // selection (a partial refresh reaches only its selection, F55): both
    // children now succeed.
    const auto map_parent = json::readStash(stashJson("map01", "Maps", 1, {}, "MapStash"));
    QVERIFY(map_parent);
    f.worker->Update(TabSelection::Selected, {ItemLocation(*tab_a), ItemLocation(*map_parent)});
    f.deliverStashList(stash_list);
    QVERIFY(f.hasPendingStash("stashaaaa1"));
    QVERIFY(f.hasPendingStash("map01"));
    f.deliverStash("stashaaaa1", stashOf(stashJson("stashaaaa1", "Tab A", 0, QStringList{"a1"})));
    f.deliverStash("map01", parent_body);
    QVERIFY(f.hasPendingStash("map01", "mc1"));
    QVERIFY(f.hasPendingStash("map01", "mc2"));
    f.deliverChild("map01",
                   "mc1",
                   stashOf(stashJson("mc1", "Tier 1", 0, QStringList{"m1"}, "MapStash", "map01")));
    f.deliverChild("map01",
                   "mc2",
                   stashOf(stashJson("mc2", "Tier 2", 1, QStringList{"m2"}, "MapStash", "map01")));
    QCOMPARE(f.refresh_count, 2);
    QCOMPARE(sortedItemIds(f.last_items), QStringList({"a1", "m1", "m2", "mp1"}));
}

// A mid-batch failure must not run progress backward. With a three-tab content
// batch (needed=3) reporting 0/3 then 1/3, the first failure takes the direct
// terminal path — it does NOT count the failed fetch as received or snap
// `needed` down to fake CheckUpdateFinished's success equality — so the
// reported counters stay monotonic, and the failed update emits exactly one
// terminal Ready transition.
void WorkerUpdateTest::failureKeepsProgressMonotonicWithOneTerminalTransition()
{
    WorkerFixture f("wmono");

    const auto tab_a = json::readStash(stashJson("stashaaaa1", "Tab A", 0, QStringList{"a1"}));
    const auto tab_b = json::readStash(stashJson("stashbbbb1", "Tab B", 1, QStringList{"b1"}));
    const auto tab_c = json::readStash(stashJson("stashcccc1", "Tab C", 2, QStringList{"c1"}));
    QVERIFY(tab_a && tab_b && tab_c);
    {
        const auto store = openTestUserStore(QDir(f.dataDir()), "wmono");
        QVERIFY(store->stashes().saveStashList({*tab_a, *tab_b, *tab_c}, kRealm, kLeague));
        QVERIFY(saveStashFixture(store->stashes(), *tab_a, kRealm, kLeague));
        QVERIFY(saveStashFixture(store->stashes(), *tab_b, kRealm, kLeague));
        QVERIFY(saveStashFixture(store->stashes(), *tab_c, kRealm, kLeague));
    }

    f.start();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);

    const std::vector<poe::StashTab> fresh = stashList({stashJson("stashaaaa1", "Tab A", 0),
                                                        stashJson("stashbbbb1", "Tab B", 1),
                                                        stashJson("stashcccc1", "Tab C", 2)});

    const size_t mark = f.status_updates.size();
    f.worker->Update(TabSelection::All);
    f.deliverStashList(fresh); // needed = 3, the whole batch launches
    f.deliverCharacterList({});
    f.deliverStash("stashaaaa1", stashOf(stashJson("stashaaaa1", "Tab A", 0, QStringList{"a1"})));
    // Tab B fails while tab C is still in flight — the first failure with the
    // batch total (3) far above the received count (1).
    f.failStash("stashbbbb1");

    // Progress never ran backward across the update's status updates: neither
    // received nor needed decreased, and needed never dropped below received.
    size_t prev_received = 0;
    size_t prev_needed = 0;
    for (size_t i = mark; i < f.status_updates.size(); ++i) {
        const auto &c = f.status_updates[i].counters;
        QVERIFY(c.stashes_received >= prev_received);
        QVERIFY(c.stashes_needed >= prev_needed);
        QVERIFY(c.stashes_needed >= c.stashes_received);
        prev_received = c.stashes_received;
        prev_needed = c.stashes_needed;
    }
    // The batch total was reported at least once and never shrank to fake equality.
    QVERIFY(prev_needed >= 3);
    // Exactly one terminal Ready transition for the failed update.
    QCOMPARE(f.readyTransitionsSince(mark), 1);
    QCOMPARE(f.refresh_count, 1);

    // Tab C was still in flight when B failed; settle it Canceled.
    QCOMPARE(f.settleStragglers(), size_t(1));
}

// A TabsOnly update requests BOTH lists (like All) but fetches no tab or
// character content — the lists refresh metadata only. Each list handler's
// content batch is empty, and the update finishes on the two list receipts
// alone.
void WorkerUpdateTest::tabsOnlyRequestsBothListsButNoContent()
{
    WorkerFixture f("tabsonly");

    const auto tab_a = json::readStash(stashJson("stashaaaa1", "Old Name", 0, QStringList{"a1"}));
    const auto char_1 = json::readCharacter(
        characterJson("charid0001", "CharOne", QStringList{"c1"}));
    QVERIFY(tab_a && char_1);
    {
        const auto store = openTestUserStore(QDir(f.dataDir()), "tabsonly");
        QVERIFY(store->stashes().saveStashList({*tab_a}, kRealm, kLeague));
        QVERIFY(saveStashFixture(store->stashes(), *tab_a, kRealm, kLeague));
        QVERIFY(store->characters().saveCharacterList({*char_1}));
        QVERIFY(saveCharacterFixture(store->characters(), *char_1));
    }

    f.start();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);

    f.worker->Update(TabSelection::TabsOnly);
    // Both lists are requested, exactly as a full update.
    QCOMPARE(f.callCount(), size_t(2));
    QVERIFY(f.hasPendingStashList());
    QVERIFY(f.hasPendingCharacterList());

    // Each list refreshes metadata (tab A renamed) but launches no content.
    f.deliverStashList(stashList({stashJson("stashaaaa1", "New Name", 0)}));
    f.deliverCharacterList(characterList({characterJson("charid0001", "CharOne")}));

    // No content fetch was ever issued, and the update finished on the lists
    // alone with the fresh metadata applied.
    QCOMPARE(f.callCount(), size_t(2));
    QCOMPARE(f.refresh_count, 2);
    const auto renamed = std::find_if(f.last_tabs.cbegin(),
                                      f.last_tabs.cend(),
                                      [](const ItemLocation &tab) {
                                          return tab.id() == "stashaaaa1";
                                      });
    QVERIFY(renamed != f.last_tabs.cend());
    QCOMPARE(renamed->tab_label(), QString("New Name"));
    // The cached items survived untouched (no content refetch).
    QCOMPARE(sortedItemIds(f.last_items), QStringList({"a1", "c1"}));
}

// The update token is the update's SOLE identity. A failed update stops its
// token and goes idle immediately, leaving an in-flight sibling as a straggler
// that still owes a settlement. If that straggler later settles SUCCESSFULLY
// while a SUBSEQUENT update is active, its consumer must discard the reply on
// the stopped token and touch nothing belonging to the new update.
//
// The observable is constructed so the old success WOULD corrupt the new update
// if it were processed: the new update fetches the same tab, needs exactly that
// one content fetch, and the straggler carries a different item set. Without
// the post-await gate in ProcessIfLive the straggler would finalize the new
// update early with the stale item. Every fetch coroutine routes through that
// one helper, but each names the token it asks it with: this stash variant
// covers the stash coroutine's call, and the variants below the other three.
void WorkerUpdateTest::oldSuccessfulStragglerDoesNotCorruptASubsequentUpdate()
{
    WorkerFixture f("widentity");

    const auto tab_a = json::readStash(stashJson("stashaaaa1", "Tab A", 0, QStringList{"a-old"}));
    const auto tab_b = json::readStash(stashJson("stashbbbb1", "Tab B", 1, QStringList{"b-old"}));
    QVERIFY(tab_a && tab_b);
    {
        const auto store = openTestUserStore(QDir(f.dataDir()), "widentity");
        QVERIFY(store->stashes().saveStashList({*tab_a, *tab_b}, kRealm, kLeague));
        QVERIFY(saveStashFixture(store->stashes(), *tab_a, kRealm, kLeague));
        QVERIFY(saveStashFixture(store->stashes(), *tab_b, kRealm, kLeague));
    }

    f.start();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);
    QCOMPARE(sortedItemIds(f.last_items), QStringList({"a-old", "b-old"}));

    const std::vector<poe::StashTab> fresh = stashList(
        {stashJson("stashaaaa1", "Tab A", 0), stashJson("stashbbbb1", "Tab B", 1)});

    // Update 1 (All): both tab contents go in flight under token1; then tab B
    // fails. First-failure stops token1 and the worker goes idle at once, leaving
    // tab A's fetch as a stopped straggler that still owes a settlement.
    f.worker->Update(TabSelection::All);
    f.deliverStashList(fresh);
    f.deliverCharacterList({});
    QVERIFY(f.hasPendingStash("stashaaaa1"));
    QVERIFY(f.hasPendingStash("stashbbbb1"));
    const std::stop_token token1 = f.api.tokenForStash("stashaaaa1");
    f.failStash("stashbbbb1");
    QVERIFY(token1.stop_requested());
    QCOMPARE(f.refresh_count, 1);
    QCOMPARE(f.api.stoppedStragglerCount(), size_t(1)); // tab A's fetch

    // Update 2 (Selected tab A): a fresh, unstopped token2. Only tab A is
    // fetched — tab B is a known tab and unselected, so nothing needs its
    // content. The stash list carries both tabs; its content batch is just A.
    f.worker->Update(TabSelection::Selected, {ItemLocation(*tab_a)});
    f.deliverStashList(fresh);
    QVERIFY(f.hasPendingStash("stashaaaa1")); // the NEW A fetch (token2), deliverable
    const std::stop_token token2 = f.api.tokenForStash("stashaaaa1");
    QVERIFY(token2 != token1);
    QVERIFY(!token2.stop_requested());
    // Two GetStash calls for A now coexist: the stopped straggler (token1) and
    // the new deliverable call (token2). The identity finder settles them apart.
    QCOMPARE(f.api.stoppedStragglerCount(), size_t(1));
    QCOMPARE(f.access().progressCounters().stashes_needed, size_t(1));

    // The OLD straggler resolves SUCCESSFULLY, carrying a stale item set. On the
    // stopped token1 its consumer discards the reply: no emit, no counter
    // movement, no premature finish of the active update 2.
    f.resolveStragglerStash("stashaaaa1",
                            stashOf(stashJson("stashaaaa1", "Tab A", 0, QStringList{"a-STALE"})));
    QCOMPARE(f.refresh_count, 1);
    QCOMPARE(f.access().progressCounters().stashes_received, size_t(0));
    QCOMPARE(f.api.stoppedStragglerCount(), size_t(0)); // the straggler is now settled

    // Update 2 then finishes on its OWN reply (token2), with tab A's fresh item
    // and tab B's untouched cache. The stale item the straggler carried is
    // nowhere in the result.
    f.deliverStash("stashaaaa1", stashOf(stashJson("stashaaaa1", "Tab A", 0, QStringList{"a-new"})));
    QCOMPARE(f.refresh_count, 2);
    QCOMPARE(sortedItemIds(f.last_items), QStringList({"a-new", "b-old"}));
}

// The same proof as the stash variant above, but the straggler is a character
// content fetch (FetchCharacter), which confirms that the character coroutine
// gates before touching state too. The stoppedCharacter() fake finder settles
// the old character straggler with SUCCESS by identity.
void WorkerUpdateTest::oldSuccessfulCharacterStragglerDoesNotCorruptASubsequentUpdate()
{
    WorkerFixture f("widentity-char");

    const auto char_1 = json::readCharacter(
        characterJson("charid0001", "CharOne", QStringList{"c1-old"}));
    const auto char_2 = json::readCharacter(
        characterJson("charid0002", "CharTwo", QStringList{"c2-old"}));
    QVERIFY(char_1 && char_2);
    {
        const auto store = openTestUserStore(QDir(f.dataDir()), "widentity-char");
        QVERIFY(store->characters().saveCharacterList({*char_1, *char_2}));
        QVERIFY(saveCharacterFixture(store->characters(), *char_1));
        QVERIFY(saveCharacterFixture(store->characters(), *char_2));
    }

    f.start();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);
    QCOMPARE(sortedItemIds(f.last_items), QStringList({"c1-old", "c2-old"}));

    const std::vector<poe::Character> fresh = characterList(
        {characterJson("charid0001", "CharOne"), characterJson("charid0002", "CharTwo")});

    // Update 1 (All): both character contents go in flight under token1; then
    // CharTwo fails. First-failure stops token1 and the worker goes idle at once,
    // leaving CharOne's fetch a stopped straggler.
    f.worker->Update(TabSelection::All);
    f.deliverStashList({});
    f.deliverCharacterList(fresh);
    QVERIFY(f.hasPendingCharacter("CharOne"));
    QVERIFY(f.hasPendingCharacter("CharTwo"));
    const std::stop_token token1 = f.api.tokenForCharacter("CharOne");
    f.api.reject(f.api.pendingCharacter("CharTwo"), RateLimit::FetchError::Kind::Network);
    QVERIFY(WorkerFixture::drainUntilIdle());
    QVERIFY(token1.stop_requested());
    QCOMPARE(f.refresh_count, 1);
    QCOMPARE(f.api.stoppedStragglerCount(), size_t(1)); // CharOne's fetch

    // Update 2 (Selected CharOne): a fresh, unstopped token2. Only CharOne is
    // fetched — CharTwo is a known character and unselected.
    f.worker->Update(TabSelection::Selected, {ItemLocation(*char_1)});
    f.deliverCharacterList(fresh);
    QVERIFY(f.hasPendingCharacter("CharOne")); // the NEW fetch (token2), deliverable
    const std::stop_token token2 = f.api.tokenForCharacter("CharOne");
    QVERIFY(token2 != token1);
    QVERIFY(!token2.stop_requested());
    QCOMPARE(f.api.stoppedStragglerCount(), size_t(1));
    QCOMPARE(f.access().progressCounters().characters_needed, size_t(1));

    // The OLD character straggler resolves SUCCESSFULLY with a stale item set. On
    // the stopped token1 its consumer discards the reply: no emit, no counter
    // movement, no premature finish of update 2.
    f.api.resolveCharacter(f.api.stoppedCharacter("CharOne"),
                           characterOf(
                               characterJson("charid0001", "CharOne", QStringList{"c1-STALE"})));
    QVERIFY(WorkerFixture::drainUntilIdle());
    QCOMPARE(f.refresh_count, 1);
    QCOMPARE(f.access().progressCounters().characters_received, size_t(0));
    QCOMPARE(f.api.stoppedStragglerCount(), size_t(0));

    // Update 2 finishes on its OWN reply (token2), with CharOne's fresh item and
    // CharTwo's untouched cache. The stale item is nowhere in the result.
    f.deliverCharacter("CharOne",
                       characterOf(characterJson("charid0001", "CharOne", QStringList{"c1-new"})));
    QCOMPARE(f.refresh_count, 2);
    QCOMPARE(sortedItemIds(f.last_items), QStringList({"c1-new", "c2-old"}));
}

// The same proof for a list fetch (FetchStashList). A list is a straggler
// when the other list fails first: the character list's failure ends the
// update with the stash list still in flight. That list then comes back with
// a value while the next update waits for its own. Taken as that update's
// list it would be saved over the stored one, and its tab fetched and counted
// in an update whose own list does not name it.
void WorkerUpdateTest::oldSuccessfulStashListStragglerDoesNotCorruptASubsequentUpdate()
{
    WorkerFixture f("widentity-stash-list");
    f.start();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);

    const SceneStash belt = sceneStash("stash-one-belt.json");
    const SceneStash helmet = sceneStash("stash-one-helmet.json");

    // Update 1 (All): both lists are in flight under token1 when the character
    // list fails. First-failure stops token1 and the worker goes idle at once,
    // leaving the stash list a stopped straggler.
    f.worker->Update(TabSelection::All);
    const std::stop_token token1 = f.api.tokenForStashList(kRealm, kLeague);
    f.api.reject(f.api.pendingCharacterList(kRealm), RateLimit::FetchError::Kind::Network);
    QVERIFY(WorkerFixture::drainUntilIdle());
    QVERIFY(token1.stop_requested());
    QCOMPARE(f.refresh_count, 1);
    QCOMPARE(f.api.stoppedStragglerCount(), size_t(1)); // the stash list

    // Update 2 (All): its own two lists, under a fresh, unstopped token2. Two
    // ListStashes calls now coexist: the stopped straggler and the new one.
    f.worker->Update(TabSelection::All);
    const std::stop_token token2 = f.api.tokenForStashList(kRealm, kLeague);
    QVERIFY(token2 != token1);
    QVERIFY(!token2.stop_requested());
    QCOMPARE(f.callCount(), size_t(4));

    // The OLD list resolves SUCCESSFULLY, naming a tab. On the stopped token1
    // its consumer discards the reply: no list is saved, its tab is neither
    // fetched nor counted, and update 2 still waits for its own list.
    f.api.resolveStashList(f.api.stoppedStashList(kRealm, kLeague), {belt.listed});
    QVERIFY(WorkerFixture::drainUntilIdle());
    QCOMPARE(f.stash_list_received, 0);
    QCOMPARE(f.stash_list_replaced, 0);
    QCOMPARE(f.callCount(), size_t(4));
    QCOMPARE(f.access().progressCounters().stashes_needed, size_t(0));
    QVERIFY(f.hasPendingStashList());
    QCOMPARE(f.api.stoppedStragglerCount(), size_t(0)); // the straggler is now settled

    // Update 2 then finishes on its OWN list (token2) and the one tab that
    // list names. The tab of the stale list is nowhere in the result.
    f.deliverStashList({helmet.listed});
    f.deliverCharacterList({});
    f.deliverStash(helmet.content.id, helmet.content);
    QCOMPARE(f.refresh_count, 2);
    QCOMPARE(f.stash_list_replaced, 1);
    QCOMPARE(f.last_tabs.size(), size_t(1));
    QCOMPARE(f.last_tabs.front().id(), helmet.content.id);
}

// And for the character list (FetchCharacterList): the stash list's failure
// ends the update with the character list still in flight, and that list
// comes back with a value in the next update. Taken as that update's list it
// would be saved over the stored one, and its character fetched and counted.
void WorkerUpdateTest::oldSuccessfulCharacterListStragglerDoesNotCorruptASubsequentUpdate()
{
    WorkerFixture f("widentity-char-list");
    f.start();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);

    const poe::Character listed = listedSceneCharacter("character-guardian.json");
    QCOMPARE(listed.realm, QString(kRealm));

    // Update 1 (All): both lists are in flight under token1 when the stash
    // list fails, leaving the character list a stopped straggler.
    f.worker->Update(TabSelection::All);
    const std::stop_token token1 = f.api.tokenForCharacterList(kRealm);
    f.failStashList();
    QVERIFY(token1.stop_requested());
    QCOMPARE(f.refresh_count, 1);
    QCOMPARE(f.api.stoppedStragglerCount(), size_t(1)); // the character list

    // Update 2 (All): its own two lists, under a fresh, unstopped token2.
    f.worker->Update(TabSelection::All);
    const std::stop_token token2 = f.api.tokenForCharacterList(kRealm);
    QVERIFY(token2 != token1);
    QVERIFY(!token2.stop_requested());
    QCOMPARE(f.callCount(), size_t(4));

    // The OLD list resolves SUCCESSFULLY, naming a character of this league.
    // On the stopped token1 its consumer discards the reply: no list is
    // saved, its character is neither fetched nor counted, and update 2 still
    // waits for its own list.
    f.api.resolveCharacterList(f.api.stoppedCharacterList(kRealm), {listed});
    QVERIFY(WorkerFixture::drainUntilIdle());
    QCOMPARE(f.character_list_received, 0);
    QCOMPARE(f.character_list_replaced, 0);
    QCOMPARE(f.callCount(), size_t(4));
    QCOMPARE(f.access().progressCounters().characters_needed, size_t(0));
    QVERIFY(f.hasPendingCharacterList());
    QCOMPARE(f.api.stoppedStragglerCount(), size_t(0)); // the straggler is now settled

    // Update 2 then finishes on its OWN lists (token2), which name nothing.
    // The character of the stale list is nowhere in the result.
    f.deliverStashList({});
    f.deliverCharacterList({});
    QCOMPARE(f.refresh_count, 2);
    QCOMPARE(f.character_list_replaced, 1);
    QVERIFY(f.last_tabs.empty());
}

namespace {

    // What a slot that opens a dialog would do to the worker: the event loop
    // runs inside it, and the update's other replies arrive there. This runs
    // it until `arrived` says they have, and a few turns more for whatever
    // that set going. No slot of the application does it; these tests stage
    // it.
    template<typename Arrived>
    void runEventLoopInSlot(Arrived arrived)
    {
        for (int pass = 0; pass < 100 && !arrived(); ++pass) {
            QCoreApplication::processEvents();
        }
        for (int pass = 0; pass < 10; ++pass) {
            QCoreApplication::processEvents();
        }
    }

    // A map tab as the stash list names it: without its items and children.
    poe::StashTab listedWithoutChildren(poe::StashTab stash)
    {
        stash.items.reset();
        stash.children.reset();
        return stash;
    }

} // namespace

// A reply is handled alone (#693, network-redesign D6): one that arrives
// while another is being handled waits for it.
//
// A handler emits signals as it goes. A slot of one of them that runs the
// event loop, as one that opens a dialog would, lets the update's other
// replies arrive there. Here a plain tab's reply arrives inside a slot of a
// map tab's delta: before the map tab's reply is counted, and before its
// three children are counted and launched. Nothing of the plain tab's reply
// happens there: it is not saved, sends no delta, is not counted and reports
// no progress. It is handled when the map tab's handler has returned, which
// by then has counted its own reply and launched the children.
void WorkerUpdateTest::replyThatArrivesWhileAnotherIsBeingHandledWaitsForIt()
{
    WorkerFixture f("reply-waits");
    f.settings.setValue("get_map_stashes", true);
    f.start();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);

    const auto parent = json::readStash(readScene("stash-map-parent.json"));
    const auto child = json::readStash(readScene("stash-map-child.json"));
    QVERIFY(parent && parent->children && child && child->parent && child->items);
    QCOMPARE(parent->children->size(), size_t(3));
    QCOMPARE(*child->parent, parent->id);
    QVERIFY(child->items->front().id);
    const QString child_item = *child->items->front().id;
    const SceneStash belt = sceneStash("stash-one-belt.json");
    QVERIFY(belt.content.items->front().id);
    const QString belt_item = *belt.content.items->front().id;

    // What is saved, by tab, in the order it is saved.
    QStringList saved;
    QObject::connect(f.worker.get(),
                     &RefreshWorker::stashReceived,
                     f.worker.get(),
                     [&](const poe::StashTab &stash,
                         const QByteArray &,
                         const QString &,
                         const QString &) { saved.append(stash.id); });

    f.worker->Update(TabSelection::All);
    f.deliverCharacterList({});
    f.deliverStashList({listedWithoutChildren(*parent), belt.listed});
    QVERIFY(f.hasPendingStash(parent->id));
    QVERIFY(f.hasPendingStash(belt.content.id));
    const size_t calls_before = f.callCount();
    const size_t statuses_before = f.status_updates.size();

    // How many fetches the update had launched when the plain tab's delta
    // went out.
    size_t calls_at_belt_delta = 0;
    QObject::connect(f.worker.get(),
                     &RefreshWorker::TabRefreshed,
                     f.worker.get(),
                     [&](const ItemLocation &location, const Items &) {
                         if (location.id() == belt.content.id) {
                             calls_at_belt_delta = f.callCount();
                         }
                     });

    // The slot that runs the event loop, once, inside the map tab's delta:
    // the plain tab's reply arrives there.
    struct
    {
        size_t waiting{0};
        size_t deltas{0};
        size_t statuses{0};
        size_t received{0};
        size_t calls{0};
        QStringList saved;
    } in_slot;
    QMetaObject::Connection once;
    once = QObject::connect(f.worker.get(),
                            &RefreshWorker::TabRefreshed,
                            f.worker.get(),
                            [&](const ItemLocation &, const Items &) {
                                QObject::disconnect(once);
                                f.api.resolveStash(f.api.pendingStash(belt.content.id),
                                                   belt.content);
                                runEventLoopInSlot([&] { return f.access().repliesWaiting() == 1; });
                                in_slot.waiting = f.access().repliesWaiting();
                                in_slot.deltas = f.deltas.size();
                                in_slot.statuses = f.status_updates.size();
                                in_slot.received = f.access().progressCounters().stashes_received;
                                in_slot.calls = f.callCount();
                                in_slot.saved = saved;
                            });
    f.deliverStash(parent->id, *parent);
    const size_t calls_after_parent = f.callCount();

    // The children come back: one with its item, and the two there is no
    // scene of as replies that could not be read, which are skipped and
    // counted (M2 D5).
    for (const auto &listed_child : *parent->children) {
        if (listed_child.id == child->id) {
            f.deliverChild(parent->id, child->id, *child);
        } else {
            f.failStash(parent->id, listed_child.id, RateLimit::FetchError::Kind::Parse);
        }
    }

    // Inside the slot the plain tab's reply had arrived, and it waited.
    // There was the map tab's save and its delta, and nothing of the plain
    // tab's.
    QCOMPARE(in_slot.waiting, size_t(1));
    QCOMPARE(in_slot.saved, QStringList{parent->id});
    QCOMPARE(in_slot.deltas, size_t(1));
    QCOMPARE(in_slot.received, size_t(0));
    QCOMPARE(in_slot.statuses, statuses_before);
    QCOMPARE(in_slot.calls, calls_before);

    // It was handled when the map tab's handler had returned: after the last
    // of that handler's signals, with the map tab counted and its three
    // children counted and launched.
    QCOMPARE(f.deltas.size(), size_t(3));
    QCOMPARE(f.reconciles.size(), size_t(2));
    QCOMPARE(f.deltas[0].location.id(), parent->id);
    QCOMPARE(f.reconciles[0].parent.id(), parent->id);
    QCOMPARE(f.deltas[1].location.id(), belt.content.id);
    QVERIFY(f.reconciles[0].seq < f.deltas[1].seq);
    QCOMPARE(f.deltas[1].counters_at_emit.stashes_received, size_t(1));
    QCOMPARE(f.deltas[1].counters_at_emit.stashes_needed, size_t(5));
    QCOMPARE(calls_at_belt_delta, calls_before + 3);
    QCOMPARE(calls_after_parent, calls_before + 3);
    QCOMPARE(saved, QStringList({parent->id, belt.content.id, child->id}));
    QCOMPARE(f.access().repliesWaiting(), size_t(0));

    // The update completed once, when the children were back, with the
    // items of both.
    QCOMPARE(f.terminals.size(), size_t(1));
    const auto *completed = std::get_if<CompletedRefresh>(&f.terminals[0].outcome);
    QVERIFY(completed);
    QCOMPARE(completed->skipped.size(), size_t(2));
    QCOMPARE(f.refresh_count, 2);
    QStringList expected_items{belt_item, child_item};
    expected_items.sort();
    QCOMPARE(sortedItemIds(f.last_items), expected_items);
}

// F27's scenario, with a reply that waits (#693; #598 before it).
//
// A map tab's reply is counted as received before the children it lists are
// counted as needed. The character list, the update's last other reply,
// arrives inside a slot of ChildrenReconciled, between the two: for that
// moment every other reply is in and the counts agree. It waits. The map
// tab's handler counts and launches the three children and returns, and only
// then is the list handled: the check made after it finds the children owed,
// and the update stays open until they are back.
void WorkerUpdateTest::replyThatWaitedCannotCompleteTheUpdateBeforeTheChildrenAreCounted()
{
    WorkerFixture f("reply-waits-f27");
    f.settings.setValue("get_map_stashes", true);
    f.start();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);

    const auto parent = json::readStash(readScene("stash-map-parent.json"));
    const auto child = json::readStash(readScene("stash-map-child.json"));
    QVERIFY(parent && parent->children && child && child->parent && child->items);
    QCOMPARE(parent->children->size(), size_t(3));
    QCOMPARE(*child->parent, parent->id);
    QVERIFY(child->items->front().id);
    const QString child_item = *child->items->front().id;

    f.worker->Update(TabSelection::All);
    f.deliverStashList({listedWithoutChildren(*parent)});
    QVERIFY(f.hasPendingStash(parent->id));
    QVERIFY(f.hasPendingCharacterList());
    const size_t calls_before = f.callCount();
    const int lists_before = f.character_list_received;

    // The counts and the fetches launched when the character list was
    // handled.
    std::optional<WorkerTestAccess::ProgressForTest> counters_at_list;
    size_t calls_at_list = 0;
    QObject::connect(f.worker.get(),
                     &RefreshWorker::characterListReceived,
                     f.worker.get(),
                     [&](const std::vector<poe::Character> &, const QString &) {
                         counters_at_list = f.access().progressCounters();
                         calls_at_list = f.callCount();
                     });

    struct
    {
        size_t waiting{0};
        int lists{0};
        size_t terminals{0};
        bool updating{false};
    } in_slot;
    QMetaObject::Connection once;
    once = QObject::connect(f.worker.get(),
                            &RefreshWorker::ChildrenReconciled,
                            f.worker.get(),
                            [&](const ItemLocation &, const std::vector<FetchSourceKey> &) {
                                QObject::disconnect(once);
                                f.api.resolveCharacterList(f.api.pendingCharacterList(kRealm), {});
                                runEventLoopInSlot([&] { return f.access().repliesWaiting() == 1; });
                                in_slot.waiting = f.access().repliesWaiting();
                                in_slot.lists = f.character_list_received - lists_before;
                                in_slot.terminals = f.terminals.size();
                                in_slot.updating = f.access().isUpdating();
                            });
    f.deliverStash(parent->id, *parent);
    const int lists_after_parent = f.character_list_received - lists_before;
    const size_t terminals_after_parent = f.terminals.size();
    const bool updating_after_parent = f.access().isUpdating();
    // The three children are fetches of this update: live, not stragglers
    // of one that is over.
    QCOMPARE(f.api.stoppedStragglerCount(), size_t(0));
    for (const auto &listed_child : *parent->children) {
        QVERIFY2(f.hasPendingStash(parent->id, listed_child.id), qPrintable(listed_child.id));
    }

    for (const auto &listed_child : *parent->children) {
        QVERIFY(f.terminals.empty());
        if (listed_child.id == child->id) {
            f.deliverChild(parent->id, child->id, *child);
        } else {
            f.failStash(parent->id, listed_child.id, RateLimit::FetchError::Kind::Parse);
        }
    }

    // The list arrived inside the slot and waited there.
    QCOMPARE(in_slot.waiting, size_t(1));
    QCOMPARE(in_slot.lists, 0);
    QCOMPARE(in_slot.terminals, size_t(0));
    QVERIFY(in_slot.updating);

    // It was handled when the map tab's handler had returned, the three
    // children counted and launched by then. So the counts did not agree,
    // and the update stayed open.
    QCOMPARE(lists_after_parent, 1);
    QVERIFY(counters_at_list.has_value());
    QCOMPARE(counters_at_list->stashes_received, size_t(1));
    QCOMPARE(counters_at_list->stashes_needed, size_t(4));
    QCOMPARE(calls_at_list, calls_before + 3);
    QCOMPARE(terminals_after_parent, size_t(0));
    QVERIFY(updating_after_parent);

    // It completed once, when the children were back.
    QCOMPARE(f.terminals.size(), size_t(1));
    const auto *completed = std::get_if<CompletedRefresh>(&f.terminals[0].outcome);
    QVERIFY(completed);
    QCOMPARE(completed->skipped.size(), size_t(2));
    QCOMPARE(f.refresh_count, 2);
    QCOMPARE(sortedItemIds(f.last_items), QStringList({child_item}));
    QCOMPARE(f.status_updates.back().state, ProgramState::Ready);
}

// The update completes once, after the reply that waited (#693).
//
// A plain tab's reply is being handled, and the character list, the only
// other reply owed, arrives inside a slot of the tab's delta, before the tab
// is counted. It waits, and the update is open inside the slot. The tab's
// handler returns with the list still owed; the list is handled next, and
// the check made after it completes the update, once.
void WorkerUpdateTest::updateCompletesOnceAfterTheReplyThatWaited()
{
    WorkerFixture f("reply-waits-completes");
    f.start();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);

    const SceneStash belt = sceneStash("stash-one-belt.json");
    QVERIFY(belt.content.items->front().id);
    const QString belt_item = *belt.content.items->front().id;

    f.worker->Update(TabSelection::All);
    f.deliverStashList({belt.listed});
    QVERIFY(f.hasPendingStash(belt.content.id));
    QVERIFY(f.hasPendingCharacterList());
    const int lists_before = f.character_list_received;

    // What had been counted, and sent, when the character list was handled.
    std::optional<WorkerTestAccess::ProgressForTest> counters_at_list;
    size_t reconciles_at_list = 0;
    size_t terminals_at_list = 0;
    QObject::connect(f.worker.get(),
                     &RefreshWorker::characterListReceived,
                     f.worker.get(),
                     [&](const std::vector<poe::Character> &, const QString &) {
                         counters_at_list = f.access().progressCounters();
                         reconciles_at_list = f.reconciles.size();
                         terminals_at_list = f.terminals.size();
                     });

    struct
    {
        size_t waiting{0};
        int lists{0};
        size_t terminals{0};
        bool updating{false};
    } in_slot;
    QMetaObject::Connection once;
    once = QObject::connect(f.worker.get(),
                            &RefreshWorker::TabRefreshed,
                            f.worker.get(),
                            [&](const ItemLocation &, const Items &) {
                                QObject::disconnect(once);
                                f.api.resolveCharacterList(f.api.pendingCharacterList(kRealm), {});
                                runEventLoopInSlot([&] { return f.access().repliesWaiting() == 1; });
                                in_slot.waiting = f.access().repliesWaiting();
                                in_slot.lists = f.character_list_received - lists_before;
                                in_slot.terminals = f.terminals.size();
                                in_slot.updating = f.access().isUpdating();
                            });
    const size_t statuses_before = f.status_updates.size();
    f.deliverStash(belt.content.id, belt.content);

    QCOMPARE(in_slot.waiting, size_t(1));
    QCOMPARE(in_slot.lists, 0);
    QCOMPARE(in_slot.terminals, size_t(0));
    QVERIFY(in_slot.updating);

    // The list was handled after the tab's handler: the tab was counted and
    // its last signal sent, and the update had not ended.
    QVERIFY(counters_at_list.has_value());
    QCOMPARE(counters_at_list->stashes_received, size_t(1));
    QCOMPARE(reconciles_at_list, size_t(1));
    QCOMPARE(terminals_at_list, size_t(0));

    // Then it completed: one terminal event, one Ready line, the tab's item.
    QCOMPARE(f.terminals.size(), size_t(1));
    QVERIFY(std::holds_alternative<CompletedRefresh>(f.terminals[0].outcome));
    QCOMPARE(f.refresh_count, 2);
    QCOMPARE(f.readyTransitionsSince(statuses_before), 1);
    QCOMPARE(sortedItemIds(f.last_items), QStringList({belt_item}));
    QVERIFY(!f.access().isUpdating());
    QCOMPARE(f.access().repliesWaiting(), size_t(0));
}

// Replies that waited are handled in the order they arrived (#693), not the
// order they were launched in, and a reply that arrives while one of them is
// being handled goes behind those already waiting.
//
// Four tabs are launched in the order of the stash list. While the first is
// being handled the fourth arrives, then the second, then the third. When
// the fourth's turn has come, the character list arrives inside a slot of
// its delta: the second and third are ahead of it.
void WorkerUpdateTest::repliesThatWaitedAreHandledInTheOrderTheyArrived()
{
    WorkerFixture f("reply-waits-order");
    f.start();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);

    const SceneStash first = sceneStash("stash-one-belt.json");
    const SceneStash second = sceneStash("stash-one-helmet.json");
    const SceneStash third = sceneStash("stash-two-items.json");
    const SceneStash fourth = sceneStash("stash-priced-by-name.json");

    // What was handled, in order: a tab by its delta, the character list by
    // the first signal of its handler.
    QStringList handled;
    QObject::connect(f.worker.get(),
                     &RefreshWorker::TabRefreshed,
                     f.worker.get(),
                     [&](const ItemLocation &location, const Items &) {
                         handled.append(location.id());
                     });
    QObject::connect(f.worker.get(),
                     &RefreshWorker::characterListReceived,
                     f.worker.get(),
                     [&](const std::vector<poe::Character> &, const QString &) {
                         handled.append("the character list");
                     });

    f.worker->Update(TabSelection::All);
    f.deliverStashList({first.listed, second.listed, third.listed, fourth.listed});
    QCOMPARE(f.api.stashFetchOrder(),
             QStringList(
                 {first.content.id, second.content.id, third.content.id, fourth.content.id}));
    QVERIFY(f.hasPendingCharacterList());

    // Inside the first tab's delta: the fourth, the second and the third
    // arrive, in that order.
    size_t waiting_behind_the_first = 0;
    QStringList handled_behind_the_first;
    // Inside the fourth tab's delta, when its turn has come: the character
    // list arrives.
    size_t waiting_behind_the_fourth = 0;
    bool list_delivered = false;
    QMetaObject::Connection once;
    once = QObject::connect(f.worker.get(),
                            &RefreshWorker::TabRefreshed,
                            f.worker.get(),
                            [&](const ItemLocation &, const Items &) {
                                QObject::disconnect(once);
                                size_t arrived = 0;
                                for (const SceneStash *next : {&fourth, &second, &third}) {
                                    f.api.resolveStash(f.api.pendingStash(next->content.id),
                                                       next->content);
                                    ++arrived;
                                    runEventLoopInSlot(
                                        [&] { return f.access().repliesWaiting() == arrived; });
                                }
                                waiting_behind_the_first = f.access().repliesWaiting();
                                handled_behind_the_first = handled;
                            });
    QObject::connect(f.worker.get(),
                     &RefreshWorker::TabRefreshed,
                     f.worker.get(),
                     [&](const ItemLocation &location, const Items &) {
                         if ((location.id() != fourth.content.id) || list_delivered) {
                             return;
                         }
                         list_delivered = true;
                         f.api.resolveCharacterList(f.api.pendingCharacterList(kRealm), {});
                         runEventLoopInSlot([&] { return f.access().repliesWaiting() == 3; });
                         waiting_behind_the_fourth = f.access().repliesWaiting();
                     });
    f.deliverStash(first.content.id, first.content);

    QCOMPARE(waiting_behind_the_first, size_t(3));
    QCOMPARE(handled_behind_the_first, QStringList{first.content.id});
    // The second and the third, and behind them the character list.
    QCOMPARE(waiting_behind_the_fourth, size_t(3));
    QCOMPARE(handled,
             QStringList({first.content.id,
                          fourth.content.id,
                          second.content.id,
                          third.content.id,
                          "the character list"}));

    // All five were handled before the first tab's delivery returned, and
    // the update completed once.
    QCOMPARE(f.access().repliesWaiting(), size_t(0));
    QCOMPARE(f.terminals.size(), size_t(1));
    QVERIFY(std::holds_alternative<CompletedRefresh>(f.terminals[0].outcome));
    QCOMPARE(f.refresh_count, 2);
    QCOMPARE(f.deltas.size(), size_t(4));
}

// A failure that arrives while a reply is being handled waits its turn like
// any other reply (#693). It is not looked at until then: the update's token
// is live and the update active inside the slot, and an Update() or an
// AutoUpdate() made there is refused because the update is active.
//
// The handler under way is not disturbed. It counts its reply, sends its
// signals, and counts and launches the three children, for an update that
// has not failed. Then the failure is handled: the token is stopped, which
// makes stragglers of the children, and the terminal event goes out, after
// every signal of the handler that was under way and never among them.
//
// The character list fails inside a slot of a signal a map tab's handler
// emits: TabRefreshed, before the reply is counted and its progress
// reported, or ChildrenReconciled, before its children are launched.
//
// A fetch whose future is exceptional is a failure like any other here. It
// is made one where the exception is caught, which is inside the slot, and
// nothing there may end the update: it waits, and is handled as an Internal
// failure when its turn comes.
void WorkerUpdateTest::failureThatArrivesWhileAReplyIsBeingHandledWaitsItsTurn_data()
{
    QTest::addColumn<bool>("before_the_count");
    QTest::addColumn<bool>("fetch_threw");
    QTest::newRow("in a slot of TabRefreshed, before the reply is counted") << true << false;
    QTest::newRow("in a slot of ChildrenReconciled, before the children are launched")
        << false << false;
    QTest::newRow("a fetch that threw, in a slot of TabRefreshed") << true << true;
}

void WorkerUpdateTest::failureThatArrivesWhileAReplyIsBeingHandledWaitsItsTurn()
{
    QFETCH(bool, before_the_count);
    QFETCH(bool, fetch_threw);
    WorkerFixture f("failure-waits");
    f.settings.setValue("get_map_stashes", true);
    f.start();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);

    const auto parent = json::readStash(readScene("stash-map-parent.json"));
    QVERIFY(parent && parent->children);
    QCOMPARE(parent->children->size(), size_t(3));
    const poe::StashTab listed = listedWithoutChildren(*parent);

    f.worker->Update(TabSelection::All);
    f.deliverStashList({listed});
    QVERIFY(f.hasPendingStash(parent->id));
    QVERIFY(f.hasPendingCharacterList());
    const std::stop_token token = f.api.tokenForStash(parent->id);

    struct
    {
        size_t waiting{0};
        size_t terminals{0};
        bool updating{false};
        bool token_live{false};
        QStringList notices;
        size_t calls_made{0};
    } in_slot;
    QMetaObject::Connection once;
    const auto slot = [&] {
        QObject::disconnect(once);
        if (fetch_threw) {
            f.api.throwAt(f.api.pendingCharacterList(kRealm));
        } else {
            f.api.reject(f.api.pendingCharacterList(kRealm), RateLimit::FetchError::Kind::Network);
        }
        runEventLoopInSlot([&] { return f.access().repliesWaiting() == 1; });
        in_slot.waiting = f.access().repliesWaiting();
        in_slot.terminals = f.terminals.size();
        in_slot.updating = f.access().isUpdating();
        in_slot.token_live = !token.stop_requested();
        const size_t calls = f.callCount();
        const qsizetype notices = f.notify_messages.size();
        f.worker->Update(TabSelection::TabsOnly);
        f.worker->AutoUpdate();
        runEventLoopInSlot([] { return true; });
        in_slot.notices = f.notify_messages.mid(notices);
        in_slot.calls_made = f.callCount() - calls;
    };
    if (before_the_count) {
        once = QObject::connect(f.worker.get(), &RefreshWorker::TabRefreshed, f.worker.get(), slot);
    } else {
        once = QObject::connect(f.worker.get(),
                                &RefreshWorker::ChildrenReconciled,
                                f.worker.get(),
                                slot);
    }
    const size_t calls_before = f.callCount();
    f.deliverStash(parent->id, *parent);
    const size_t calls_after = f.callCount();
    const size_t terminals_after = f.terminals.size();
    const size_t statuses_after = f.status_updates.size();
    const bool updating_after = f.access().isUpdating();
    const size_t stragglers = f.api.stoppedStragglerCount();
    const size_t settled = f.settleStragglers();

    // The next update, the tab lists only, started when all of that is over.
    f.worker->Update(TabSelection::TabsOnly);
    const bool next_accepted = f.access().isUpdating();
    f.deliverStashList({listed});
    f.deliverCharacterList({});

    // The failure arrived inside the slot and waited there: the update was
    // active, its token live, and no terminal event had gone out. Both
    // attempts to start an update were refused, Update() with its notice
    // and AutoUpdate() silently, and no call was made.
    QCOMPARE(in_slot.waiting, size_t(1));
    QCOMPARE(in_slot.terminals, size_t(0));
    QVERIFY(in_slot.updating);
    QVERIFY(in_slot.token_live);
    QCOMPARE(in_slot.notices, QStringList{"An update is already in progress."});
    QCOMPARE(in_slot.calls_made, size_t(0));

    // The handler under way finished for an update that had not failed: its
    // three children were counted and launched.
    QCOMPARE(calls_after, calls_before + 3);

    // Then the failure had its turn. It stopped the token, which left the
    // children stragglers, and ended the update: one terminal event, after
    // the handler's delta and its reconciliation.
    QCOMPARE(terminals_after, size_t(1));
    const auto *failed = std::get_if<FailedRefresh>(&f.terminals[0].outcome);
    QVERIFY(failed);
    QCOMPARE(failed->error.kind,
             fetch_threw ? RateLimit::FetchError::Kind::Internal
                         : RateLimit::FetchError::Kind::Network);
    QVERIFY(!updating_after);
    QVERIFY(token.stop_requested());
    QCOMPARE(stragglers, size_t(3));
    QCOMPARE(settled, size_t(3));
    QCOMPARE(f.deltas.size(), size_t(1));
    QCOMPARE(f.reconciles.size(), size_t(1));
    QVERIFY(f.deltas[0].seq < f.terminals[0].seq);
    QVERIFY(f.reconciles[0].seq < f.terminals[0].seq);

    // "Update failed" is the update's last status line, and the line before
    // it is the progress of the children's launch.
    QVERIFY(statuses_after >= 2);
    QCOMPARE(f.status_updates[statuses_after - 1].state, ProgramState::Ready);
    QVERIFY2(f.status_updates[statuses_after - 1].message.startsWith("Update failed"),
             qPrintable(f.status_updates[statuses_after - 1].message));
    QCOMPARE(f.status_updates[statuses_after - 2].state, ProgramState::Busy);
    QCOMPARE(f.status_updates[statuses_after - 2].message, QString("Received 1/4 stash tabs"));

    // The next update was accepted and completed on its own two lists.
    QVERIFY(next_accepted);
    QCOMPARE(f.terminals.size(), size_t(2));
    QVERIFY(std::holds_alternative<CompletedRefresh>(f.terminals[1].outcome));
}

// A reply whose turn comes after its update was stopped is discarded (#693;
// F28: the token is checked after the wait, as after any await).
//
// While a tab's reply is being handled, the character list fails, and then
// another tab's reply arrives. Both wait, and the update is live when the
// second arrives: the failure has not been looked at. The failure's turn
// comes first and ends the update. The tab's turn comes after it, with the
// token stopped: nothing of that reply is saved, applied, counted or sent.
void WorkerUpdateTest::replyWhoseTurnComesAfterItsUpdateFailedIsDiscarded()
{
    WorkerFixture f("reply-waits-discarded");
    f.start();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);

    const SceneStash belt = sceneStash("stash-one-belt.json");
    const SceneStash helmet = sceneStash("stash-one-helmet.json");

    QStringList saved;
    QObject::connect(f.worker.get(),
                     &RefreshWorker::stashReceived,
                     f.worker.get(),
                     [&](const poe::StashTab &stash,
                         const QByteArray &,
                         const QString &,
                         const QString &) { saved.append(stash.id); });

    f.worker->Update(TabSelection::All);
    f.deliverStashList({belt.listed, helmet.listed});
    QVERIFY(f.hasPendingStash(belt.content.id));
    QVERIFY(f.hasPendingCharacterList());
    const std::stop_token token = f.api.tokenForStash(helmet.content.id);
    // By its place among the calls: once the update has failed, the call is
    // a straggler, which no delivery by name reaches.
    const size_t helmet_call = f.api.pendingStash(helmet.content.id);

    struct
    {
        size_t waiting{0};
        size_t terminals{0};
        bool live_when_the_tab_arrived{false};
    } in_slot;
    QMetaObject::Connection once;
    once = QObject::connect(f.worker.get(),
                            &RefreshWorker::TabRefreshed,
                            f.worker.get(),
                            [&](const ItemLocation &, const Items &) {
                                QObject::disconnect(once);
                                f.api.reject(f.api.pendingCharacterList(kRealm),
                                             RateLimit::FetchError::Kind::Network);
                                runEventLoopInSlot([&] { return f.access().repliesWaiting() == 1; });
                                in_slot.live_when_the_tab_arrived = !token.stop_requested();
                                f.api.resolveStash(helmet_call, helmet.content);
                                runEventLoopInSlot([&] { return f.access().repliesWaiting() == 2; });
                                in_slot.waiting = f.access().repliesWaiting();
                                in_slot.terminals = f.terminals.size();
                            });
    f.deliverStash(belt.content.id, belt.content);

    // Both waited, and the second arrived as a reply of a live update.
    QCOMPARE(in_slot.waiting, size_t(2));
    QVERIFY(in_slot.live_when_the_tab_arrived);
    QCOMPARE(in_slot.terminals, size_t(0));

    // The failure's turn ended the update.
    QCOMPARE(f.terminals.size(), size_t(1));
    QVERIFY(std::holds_alternative<FailedRefresh>(f.terminals[0].outcome));
    QVERIFY(token.stop_requested());
    QVERIFY(!f.access().isUpdating());

    // The second tab's turn came after that, and nothing of its reply took
    // effect. Its fetch is over all the same: nothing waits and no call is
    // pending.
    QCOMPARE(f.deltas.size(), size_t(1));
    QCOMPARE(f.deltas[0].location.id(), belt.content.id);
    QCOMPARE(saved, QStringList{belt.content.id});
    QCOMPARE(f.access().progressCounters().stashes_received, size_t(1));
    QCOMPARE(f.access().repliesWaiting(), size_t(0));
    QCOMPARE(f.api.pendingCount(), size_t(0));
    QCOMPARE(f.refresh_count, 1);
}

// A reply of an update that is over does not wait (#693; F28: the token is
// checked after each await, the fetch's own as well as the wait for a turn).
// It is discarded as it arrives, whatever is being handled then, and its
// fetch finishes: it is not kept, with its reply, behind a handler it has
// nothing to do with. A reply of the active update that waits is not given
// its turn by that, under the handler it waits for.
//
// An update fails with one fetch outstanding. In the next update, while a
// reply is being handled, a reply of that update arrives and waits, and then
// the fetch the first update left comes back with a reply.
void WorkerUpdateTest::replyOfAnUpdateThatIsOverDoesNotWait()
{
    WorkerFixture f("reply-over-does-not-wait");
    f.start();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);

    const SceneStash belt = sceneStash("stash-one-belt.json");
    const SceneStash helmet = sceneStash("stash-one-helmet.json");

    QStringList saved;
    QObject::connect(f.worker.get(),
                     &RefreshWorker::stashReceived,
                     f.worker.get(),
                     [&](const poe::StashTab &stash,
                         const QByteArray &,
                         const QString &,
                         const QString &) { saved.append(stash.id); });

    // The first update fails on one tab and leaves the other's fetch
    // outstanding, its token stopped.
    f.worker->Update(TabSelection::All);
    f.deliverCharacterList({});
    f.deliverStashList({belt.listed, helmet.listed});
    const size_t left_outstanding = f.api.pendingStash(belt.content.id);
    const std::stop_token over = f.api.tokenForStash(belt.content.id);
    f.failStash(helmet.content.id);
    QCOMPARE(f.terminals.size(), size_t(1));
    QVERIFY(over.stop_requested());
    QCOMPARE(f.api.stoppedStragglerCount(), size_t(1));

    // The next update fetches both tabs again.
    f.worker->Update(TabSelection::All);
    f.deliverCharacterList({});
    f.deliverStashList({belt.listed, helmet.listed});
    QVERIFY(f.hasPendingStash(belt.content.id));
    QVERIFY(f.hasPendingStash(helmet.content.id));

    struct
    {
        size_t waiting_before{0};
        size_t tasks_before{0};
        size_t waiting{0};
        size_t tasks{0};
        size_t deltas{0};
    } in_slot;
    QMetaObject::Connection once;
    once = QObject::connect(f.worker.get(),
                            &RefreshWorker::TabRefreshed,
                            f.worker.get(),
                            [&](const ItemLocation &, const Items &) {
                                QObject::disconnect(once);
                                // A reply of this update arrives and waits.
                                f.api.resolveStash(f.api.pendingStash(belt.content.id),
                                                   belt.content);
                                runEventLoopInSlot([&] { return f.access().repliesWaiting() == 1; });
                                in_slot.waiting_before = f.access().repliesWaiting();
                                in_slot.tasks_before = f.access().outstandingFetchTasks();
                                // Then the fetch the first update left comes back. It has
                                // arrived when its task is finished and swept, or when it
                                // waits.
                                f.api.resolveStash(left_outstanding, belt.content);
                                runEventLoopInSlot([&] {
                                    return (f.access().outstandingFetchTasks()
                                            < in_slot.tasks_before)
                                           || (f.access().repliesWaiting() > 1);
                                });
                                in_slot.waiting = f.access().repliesWaiting();
                                in_slot.tasks = f.access().outstandingFetchTasks();
                                in_slot.deltas = f.deltas.size();
                            });
    f.deliverStash(helmet.content.id, helmet.content);

    // The reply of the update that is over did not wait: its fetch was
    // finished inside the slot. The reply that waited was still waiting
    // there, and nothing of it had happened.
    QCOMPARE(in_slot.waiting_before, size_t(1));
    QCOMPARE(in_slot.waiting, size_t(1));
    QCOMPARE(in_slot.tasks, in_slot.tasks_before - 1);
    QCOMPARE(in_slot.deltas, size_t(1));

    // The update completed on its own two replies, each saved once.
    QCOMPARE(f.access().repliesWaiting(), size_t(0));
    QCOMPARE(f.api.pendingCount(), size_t(0));
    QCOMPARE(f.terminals.size(), size_t(2));
    QVERIFY(std::holds_alternative<CompletedRefresh>(f.terminals[1].outcome));
    QCOMPARE(saved, QStringList({helmet.content.id, belt.content.id}));
    QCOMPARE(f.deltas.size(), size_t(2));
}

// A reply that waited and then cannot be handled ends the update like any
// other, and the replies behind it still get their turn (#693).
//
// Two tabs' replies arrive while a third is being handled. The items of the
// first of them cannot be built, so when its turn comes its handler throws,
// and the fetch's catch-all ends the update. The second's turn comes after
// that: it is discarded, and its fetch finishes. No fetch is left waiting.
void WorkerUpdateTest::replyThatWaitedAndCannotBeBuiltEndsTheUpdateAndTheRestAreDiscarded()
{
    WorkerFixture f("reply-waits-throws");
    f.start();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);

    const SceneStash belt = sceneStash("stash-one-belt.json");
    const SceneStash helmet = sceneStash("stash-one-helmet.json");
    const SceneStash two = sceneStash("stash-two-items.json");

    QStringList saved;
    QObject::connect(f.worker.get(),
                     &RefreshWorker::stashReceived,
                     f.worker.get(),
                     [&](const poe::StashTab &stash,
                         const QByteArray &,
                         const QString &,
                         const QString &) { saved.append(stash.id); });

    f.worker->Update(TabSelection::All);
    f.deliverCharacterList({});
    f.deliverStashList({belt.listed, helmet.listed, two.listed});
    const size_t helmet_call = f.api.pendingStash(helmet.content.id);
    const size_t two_call = f.api.pendingStash(two.content.id);

    struct
    {
        size_t waiting{0};
        size_t terminals{0};
    } in_slot;
    QMetaObject::Connection once;
    once = QObject::connect(f.worker.get(),
                            &RefreshWorker::TabRefreshed,
                            f.worker.get(),
                            [&](const ItemLocation &, const Items &) {
                                QObject::disconnect(once);
                                // The reply under way has its items already; the next reply
                                // whose items are built is the first of the two that arrive.
                                f.access().setItemBuildFaultHook([] {
                                    throw std::runtime_error("the items could not be built");
                                });
                                f.api.resolveStash(helmet_call, helmet.content);
                                runEventLoopInSlot([&] { return f.access().repliesWaiting() == 1; });
                                f.api.resolveStash(two_call, two.content);
                                runEventLoopInSlot([&] { return f.access().repliesWaiting() == 2; });
                                in_slot.waiting = f.access().repliesWaiting();
                                in_slot.terminals = f.terminals.size();
                            });
    f.deliverStash(belt.content.id, belt.content);
    const size_t terminals_after = f.terminals.size();
    const size_t tasks_after = f.access().outstandingFetchTasks();

    // The next update is accepted and completes.
    f.worker->Update(TabSelection::TabsOnly);
    f.deliverStashList({belt.listed, helmet.listed, two.listed});
    f.deliverCharacterList({});

    QCOMPARE(in_slot.waiting, size_t(2));
    QCOMPARE(in_slot.terminals, size_t(0));

    // The first to wait ended the update when its turn came, and nothing of
    // it was saved or applied (F62).
    QCOMPARE(terminals_after, size_t(1));
    const auto *failed = std::get_if<FailedRefresh>(&f.terminals[0].outcome);
    QVERIFY(failed);
    QCOMPARE(failed->error.kind, RateLimit::FetchError::Kind::Internal);
    // The second had its turn after that and was discarded. Every fetch has
    // finished and been swept: none is left waiting.
    QCOMPARE(f.deltas.size(), size_t(1));
    QCOMPARE(saved, QStringList{belt.content.id});
    QCOMPARE(tasks_after, size_t(0));
    QCOMPARE(f.access().repliesWaiting(), size_t(0));

    QCOMPARE(f.terminals.size(), size_t(2));
    QVERIFY(std::holds_alternative<CompletedRefresh>(f.terminals[1].outcome));
}

// An update asked for while replies wait is refused (#693). Replies wait
// only while another is being handled, and then the update they belong to
// is active: Update() is refused with its notice and AutoUpdate() silently,
// as from any slot during an update. The reply that waited is not lost to
// it.
void WorkerUpdateTest::updateAskedForWhileRepliesWaitIsRefused()
{
    WorkerFixture f("reply-waits-update");
    f.start();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);

    const SceneStash belt = sceneStash("stash-one-belt.json");
    const SceneStash helmet = sceneStash("stash-one-helmet.json");
    QVERIFY(belt.content.items->front().id && helmet.content.items->front().id);
    const QString belt_item = *belt.content.items->front().id;
    const QString helmet_item = *helmet.content.items->front().id;

    f.worker->Update(TabSelection::All);
    f.deliverCharacterList({});
    f.deliverStashList({belt.listed, helmet.listed});
    const std::stop_token token = f.api.tokenForStash(helmet.content.id);

    struct
    {
        size_t waiting{0};
        size_t waiting_after_the_attempts{0};
        size_t deltas{0};
        bool token_live{false};
        QStringList notices;
        size_t calls_made{0};
    } in_slot;
    QMetaObject::Connection once;
    once = QObject::connect(f.worker.get(),
                            &RefreshWorker::TabRefreshed,
                            f.worker.get(),
                            [&](const ItemLocation &, const Items &) {
                                QObject::disconnect(once);
                                f.api.resolveStash(f.api.pendingStash(helmet.content.id),
                                                   helmet.content);
                                runEventLoopInSlot([&] { return f.access().repliesWaiting() == 1; });
                                in_slot.waiting = f.access().repliesWaiting();
                                const size_t calls = f.callCount();
                                const qsizetype notices = f.notify_messages.size();
                                f.worker->Update(TabSelection::All);
                                f.worker->AutoUpdate();
                                runEventLoopInSlot([] { return true; });
                                in_slot.notices = f.notify_messages.mid(notices);
                                in_slot.calls_made = f.callCount() - calls;
                                in_slot.waiting_after_the_attempts = f.access().repliesWaiting();
                                in_slot.deltas = f.deltas.size();
                                in_slot.token_live = !token.stop_requested();
                            });
    f.deliverStash(belt.content.id, belt.content);

    QCOMPARE(in_slot.waiting, size_t(1));
    QCOMPARE(in_slot.notices, QStringList{"An update is already in progress."});
    QCOMPARE(in_slot.calls_made, size_t(0));
    QCOMPARE(in_slot.waiting_after_the_attempts, size_t(1));
    QCOMPARE(in_slot.deltas, size_t(1));
    QVERIFY(in_slot.token_live);

    // The reply that waited was handled in its turn, and the update
    // completed once with both tabs.
    QCOMPARE(f.deltas.size(), size_t(2));
    QCOMPARE(f.deltas[1].location.id(), helmet.content.id);
    QCOMPARE(f.terminals.size(), size_t(1));
    QVERIFY(std::holds_alternative<CompletedRefresh>(f.terminals[0].outcome));
    QCOMPARE(f.refresh_count, 2);
    const QStringList items = sortedItemIds(f.last_items);
    QVERIFY(items.contains(belt_item));
    QVERIFY(items.contains(helmet_item));
}

// An Update() issued while an initialized update is already active is refused —
// it notifies the user, submits nothing, and neither stops, replaces, nor
// queues behind the running update. (Deferral while the worker is still
// initializing is a separate branch, exercised elsewhere.)
void WorkerUpdateTest::updateDuringActiveUpdateRefusesWithoutDisturbingIt()
{
    WorkerFixture f("prefuse");

    const auto tab_a = json::readStash(stashJson("stashaaaa1", "Tab A", 0, QStringList{"a-old"}));
    QVERIFY(tab_a);
    {
        const auto store = openTestUserStore(QDir(f.dataDir()), "prefuse");
        QVERIFY(store->stashes().saveStashList({*tab_a}, kRealm, kLeague));
        QVERIFY(saveStashFixture(store->stashes(), *tab_a, kRealm, kLeague));
    }

    f.start();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);

    const std::vector<poe::StashTab> fresh = stashList({stashJson("stashaaaa1", "Tab A", 0)});

    // Update 1 goes active with tab A's content in flight under a live token.
    f.worker->Update(TabSelection::All);
    f.deliverStashList(fresh);
    f.deliverCharacterList({});
    QVERIFY(f.hasPendingStash("stashaaaa1"));
    const std::stop_token token = f.api.tokenForStash("stashaaaa1");
    const size_t calls_before = f.callCount();
    const int notifies_before = int(f.notify_messages.size());

    // A second Update() while the first is active is refused: notify, submit
    // nothing, do not stop or replace the active token/update.
    f.worker->Update(TabSelection::All);
    QVERIFY(WorkerFixture::drainUntilIdle());
    QCOMPARE(f.notify_messages.size(), notifies_before + 1);
    QVERIFY(f.notify_messages.last().contains("in progress"));
    QCOMPARE(f.callCount(), calls_before); // nothing submitted
    QVERIFY(!token.stop_requested());      // active token untouched
    QCOMPARE(f.refresh_count, 1);          // refusal did not finalize anything

    // The original update completes normally on its own token — the refusal left
    // it entirely intact. The token is stopped only now, by the update's own
    // finish (#573).
    f.deliverStash("stashaaaa1", stashOf(stashJson("stashaaaa1", "Tab A", 0, QStringList{"a-new"})));
    QCOMPARE(f.refresh_count, 2);
    QVERIFY(token.stop_requested());
    QCOMPARE(sortedItemIds(f.last_items), QStringList({"a-new"}));
}

// The authoritative-list signals (list-received and the F53 *-replaced
// reconciliation) fire only for a successful fresh list processed while its
// update is active. A list that FAILS emits neither; and a list left STOPPED by
// a first-failure abort emits neither when its straggler resumes, because the
// post-await token gate discards it before the handler runs.
void WorkerUpdateTest::failedOrStoppedListEmitsNoListSignals()
{
    WorkerFixture f("plistsignals-neg");
    f.start();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);

    // Update All launches both lists under one shared token.
    f.worker->Update(TabSelection::All);
    QCOMPARE(f.callCount(), size_t(2));
    QVERIFY(f.hasPendingStashList());
    QVERIFY(f.hasPendingCharacterList());

    const int sr = f.stash_list_received;
    const int srr = f.stash_list_replaced;
    const int cr = f.character_list_received;
    const int crr = f.character_list_replaced;

    // The stash list FAILS: its handler returns before emitting either the
    // received signal or the stashListReplaced reconciliation. First-failure
    // stops the shared token, leaving the character list a stopped straggler.
    f.failStashList();
    QCOMPARE(f.stash_list_received, sr);
    QCOMPARE(f.stash_list_replaced, srr);
    QCOMPARE(f.api.stoppedStragglerCount(), size_t(1)); // the character list

    // The STOPPED character list resumes: gated out on the stopped token, its
    // handler never runs, so no character-list signal fires either.
    QCOMPARE(f.settleStragglers(), size_t(1));
    QCOMPARE(f.character_list_received, cr);
    QCOMPARE(f.character_list_replaced, crr);
    QCOMPARE(f.refresh_count, 1); // a failed update emits no refresh
}

// Reply-discovered children on a FOLDER parent. A live Folder reply carries no
// children — folder children arrive in the top-level list (F49) — so this
// exercises the worker's DEFENSIVE reply-child path, not a shape the live API
// produces. A Folder reply drives no F53 child reconciliation
// (stashChildrenReplaced is emitted only for Map/Unique parents; folder child
// rows follow the top list).
void WorkerUpdateTest::folderReplyChildrenAreFetchedButNotReconciled()
{
    WorkerFixture f("folder-reply-children");
    f.start();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);

    // Update All. The stash list carries a single Folder tab (no list children);
    // the folder's reply then defensively carries a child.
    f.worker->Update(TabSelection::All);
    f.deliverCharacterList({});
    f.deliverStashList(stashList({stashJson("folder0001", "Folder", 0, {}, "Folder")}));
    QVERIFY(f.hasPendingStash("folder0001"));

    const int reconciled_before = int(f.stash_children_replaced_parents.size());

    f.deliverStash("folder0001",
                   stashOf(stashJson(
                       "folder0001",
                       "Folder",
                       0,
                       {},
                       "Folder",
                       {},
                       {stashJson("folderchild1", "Sub", 0, {}, "PremiumStash", "folder0001")})));

    // The reply-discovered child is fetched as its own batch by its own id...
    QVERIFY(f.hasPendingStash("folder0001", "folderchild1"));
    // ...but a Folder reply drives NO child reconciliation.
    QCOMPARE(int(f.stash_children_replaced_parents.size()), reconciled_before);

    f.deliverChild("folder0001",
                   "folderchild1",
                   stashOf(stashJson("folderchild1",
                                     "Sub",
                                     0,
                                     QStringList{"fc1"},
                                     "PremiumStash",
                                     "folder0001")));
    QCOMPARE(f.refresh_count, 2);
    QVERIFY(sortedItemIds(f.last_items).contains("fc1"));
}

// Reply-discovered children on a UNIQUE parent. Like the Map reply-child path,
// a Unique reply's children (with get_unique_stashes enabled) launch as one
// complete batch, and the Unique reply IS authoritative for its children, so it
// drives one F53 stashChildrenReplaced reconciliation.
void WorkerUpdateTest::uniqueReplyChildrenAreFetchedAndReconciled()
{
    WorkerFixture f("unique-reply-children");
    f.settings.setValue("get_unique_stashes", true);
    f.settings.sync();
    f.start();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);

    f.worker->Update(TabSelection::All);
    f.deliverCharacterList({});
    f.deliverStashList(stashList({stashJson("unique0001", "Uniques", 0, {}, "UniqueStash")}));
    QVERIFY(f.hasPendingStash("unique0001"));

    const int reconciled_before = int(f.stash_children_replaced_parents.size());

    f.deliverStash(
        "unique0001",
        stashOf(stashJson("unique0001",
                          "Uniques",
                          0,
                          {},
                          "UniqueStash",
                          {},
                          {stashJson("uniquechild1", "Set", 0, {}, "UniqueStash", "unique0001")})));

    // The Unique reply's child launches as its own batch...
    QVERIFY(f.hasPendingStash("unique0001", "uniquechild1"));
    // ...and a Unique reply drives exactly one child reconciliation for the
    // parent (F53).
    QCOMPARE(int(f.stash_children_replaced_parents.size()), reconciled_before + 1);
    QCOMPARE(f.stash_children_replaced_parents.last(), QString("unique0001"));

    f.deliverChild("unique0001",
                   "uniquechild1",
                   stashOf(stashJson(
                       "uniquechild1", "Set", 0, QStringList{"uc1"}, "UniqueStash", "unique0001")));
    QCOMPARE(f.refresh_count, 2);
    QVERIFY(sortedItemIds(f.last_items).contains("uc1"));
}

// A reply processed and atomically applied before a later terminal failure
// remains applied in BOTH memory and datastore. failedUpdateKeepsItemsIntact
// cannot show this: it refetches tab A in its recovery update, so clearing A on
// abort would still pass, and it never connects persistence. The two halves the
// contract requires:
//   * memory — after A is applied and B fails, a TabsOnly update publishes the
//     in-memory items WITHOUT refetching A, and A's applied item is still there;
//   * datastore — A's reply persisted through the connected stashReceived slot
//     before the failure, and the abort does not roll it back.
void WorkerUpdateTest::appliedReplySurvivesLaterFailureInMemoryAndDatastore()
{
    WorkerFixture f("papplied");

    const auto tab_a = json::readStash(stashJson("stashaaaa1", "Tab A", 0, QStringList{"a-old"}));
    const auto tab_b = json::readStash(stashJson("stashbbbb1", "Tab B", 1, QStringList{"b-old"}));
    QVERIFY(tab_a && tab_b);
    {
        const auto store = openTestUserStore(QDir(f.dataDir()), "papplied");
        QVERIFY(store->stashes().saveStashList({*tab_a, *tab_b}, kRealm, kLeague));
        QVERIFY(saveStashFixture(store->stashes(), *tab_a, kRealm, kLeague));
        QVERIFY(saveStashFixture(store->stashes(), *tab_b, kRealm, kLeague));
    }

    f.start();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);
    QCOMPARE(sortedItemIds(f.last_items), QStringList({"a-old", "b-old"}));

    // Persist replies the way Application does, so the datastore half is real.
    const auto store = openTestUserStore(QDir(f.dataDir()), "papplied");
    connectPersistence(f.worker.get(), *store);

    const std::vector<poe::StashTab> fresh = stashList(
        {stashJson("stashaaaa1", "Tab A", 0), stashJson("stashbbbb1", "Tab B", 1)});

    // Update 1 (All): both tab contents go in flight. Tab A lands and is applied
    // — to memory and, through the connected stashReceived slot, to the
    // datastore. Then tab B fails, terminating the update with no emit.
    f.worker->Update(TabSelection::All);
    f.deliverStashList(fresh);
    f.deliverCharacterList({});
    f.deliverStash("stashaaaa1",
                   stashOf(stashJson("stashaaaa1", "Tab A", 0, QStringList{"a-applied"})));
    QVERIFY(f.hasPendingStash("stashbbbb1"));
    f.failStash("stashbbbb1");
    QCOMPARE(f.refresh_count, 1); // the failed update emits nothing

    // Datastore half: A's applied reply persisted before the failure and the
    // abort did not roll it back.
    auto storedItemIds = [&](const QString &id) {
        const auto stored = store->stashes().getStash(id, kRealm, kLeague).value();
        QStringList ids;
        if (stored && stored->items) {
            for (const auto &item : *stored->items) {
                if (item.id) {
                    ids.append(*item.id);
                }
            }
        }
        ids.sort();
        return ids;
    };
    QCOMPARE(storedItemIds("stashaaaa1"), QStringList({"a-applied"}));

    // Memory half: publish the in-memory snapshot WITHOUT refetching A. A TabsOnly
    // update fetches both lists but no content, so no getStash for A is issued —
    // if the abort had cleared A's applied items, they would be absent from the
    // emit.
    const size_t calls_before = f.callCount();
    f.worker->Update(TabSelection::TabsOnly);
    f.deliverStashList(fresh);
    f.deliverCharacterList({});
    QCOMPARE(f.callCount(), calls_before + 2); // only the two lists — no content refetch
    QCOMPARE(f.refresh_count, 2);
    QCOMPARE(sortedItemIds(f.last_items), QStringList({"a-applied", "b-old"}));
}

namespace {

    // The ids of the items in one array of a reply, sorted.
    QStringList wireItemIds(const std::optional<std::vector<poe::Item>> &items)
    {
        QStringList ids;
        if (items) {
            for (const auto &item : *items) {
                if (item.id) {
                    ids.append(*item.id);
                }
            }
        }
        ids.sort();
        return ids;
    }

    // The ids of the items the store holds for a stash tab, sorted; none when
    // it holds no contents for the tab.
    QStringList storedStashItemIds(UserStore &store, const QString &id)
    {
        const auto stored = store.stashes().getStash(id, kRealm, kLeague).value();
        return stored ? wireItemIds(stored->items) : QStringList();
    }

    // The same for the inventory of a character.
    QStringList storedInventoryItemIds(UserStore &store, const QString &id)
    {
        const auto stored = store.characters().getCharacter(id).value();
        return stored ? wireItemIds(stored->inventory) : QStringList();
    }

    // A real reply's character (a scene), as a character of this test's
    // league with items in its inventory.
    poe::Character inventoryCharacter(const QString &file_name)
    {
        auto character = json::readCharacter(readScene(file_name));
        if (!character || !character->inventory || character->inventory->empty()) {
            qFatal("test bug: %s is not a character with an inventory", qPrintable(file_name));
        }
        character->realm = kRealm;
        character->league = kLeague;
        return *character;
    }

    // A tab and a character as their lists name them: without their items.
    poe::StashTab asListed(poe::StashTab stash)
    {
        stash.items.reset();
        return stash;
    }

    poe::Character asListed(poe::Character character)
    {
        character.equipment.reset();
        character.inventory.reset();
        character.rucksack.reset();
        character.jewels.reset();
        character.guardian.reset();
        character.wickerman.reset();
        character.passives.reset();
        return character;
    }

} // namespace

// #573 (F62): a reply is persisted only once the worker has accepted it, and
// it is not accepted until its items are built. Here the build of a stash
// reply's items fails at its very end: the item-build fault hook throws once
// the items exist, since no real reply makes the build throw. A save made
// anywhere in the handler before the reply is accepted would therefore show.
// The update ends as it does for any throw in a handler, with a FailedRefresh
// of kind Internal (M2 D4), and nothing of the reply took effect: there is no
// delta, and the tab is what an earlier refresh left of it, in the store and
// in memory. The next update's reply is accepted, and then it is saved.
void WorkerUpdateTest::stashReplyWhoseItemsCannotBeBuiltIsNotPersisted()
{
    WorkerFixture f("f62-stash-build");

    // A real reply with two items, and the same tab as an earlier refresh
    // found it, holding the first of them only.
    const auto reply = json::readStash(readScene("stash-two-items.json"));
    QVERIFY(reply && reply->items && (reply->items->size() == 2));
    const QString id = reply->id;
    poe::StashTab earlier = *reply;
    earlier.items->pop_back();
    const QStringList earlier_ids = wireItemIds(earlier.items);
    const QStringList reply_ids = wireItemIds(reply->items);
    QCOMPARE(earlier_ids.size(), 1);
    QCOMPARE(reply_ids.size(), 2);
    {
        const auto store = openTestUserStore(QDir(f.dataDir()), "f62-stash-build");
        QVERIFY(store->stashes().saveStashList({asListed(*reply)}, kRealm, kLeague));
        QVERIFY(saveStashFixture(store->stashes(), earlier, kRealm, kLeague));
    }

    f.start();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);
    const QStringList earlier_in_memory = sortedItemIds(f.last_items);
    QVERIFY(earlier_in_memory.contains(earlier_ids[0]));

    // Persist replies the way Application does.
    const auto store = openTestUserStore(QDir(f.dataDir()), "f62-stash-build");
    connectPersistence(f.worker.get(), *store);

    // The tab's fetch is the update's only content fetch. Its reply arrives
    // as a value, and the build of its items throws at its end.
    f.worker->Update(TabSelection::All);
    f.deliverStashList({asListed(*reply)});
    f.deliverCharacterList({});
    QVERIFY(f.hasPendingStash(id));
    f.access().setItemBuildFaultHook([] { throw std::runtime_error("the item build exploded"); });
    f.deliverStash(id, *reply);

    // The update failed, as a throw in a handler fails it.
    QCOMPARE(f.refresh_count, 1);
    QCOMPARE(f.terminals.size(), size_t(1));
    QVERIFY(std::holds_alternative<FailedRefresh>(f.terminals[0].outcome));
    QCOMPARE(std::get<FailedRefresh>(f.terminals[0].outcome).error.kind,
             RateLimit::FetchError::Kind::Internal);
    QCOMPARE(f.access().outstandingFetchTasks(), size_t(0));

    // The reply was not accepted. It has no delta, and the store holds
    // nothing of it: the tab's row is the one the earlier refresh saved.
    QCOMPARE(f.deltas.size(), size_t(0));
    QCOMPARE(storedStashItemIds(*store, id), earlier_ids);

    // Nor does memory hold anything of it: a TabsOnly update publishes the
    // worker's items without fetching the tab again.
    f.worker->Update(TabSelection::TabsOnly);
    f.deliverStashList({asListed(*reply)});
    f.deliverCharacterList({});
    QCOMPARE(f.refresh_count, 2);
    QCOMPARE(sortedItemIds(f.last_items), earlier_in_memory);

    // The fault is spent. The same reply's items are built in the next
    // update, so it is accepted: saved, applied and presented.
    f.worker->Update(TabSelection::All);
    f.deliverStashList({asListed(*reply)});
    f.deliverCharacterList({});
    f.deliverStash(id, *reply);
    QCOMPARE(f.refresh_count, 3);
    QCOMPARE(storedStashItemIds(*store, id), reply_ids);
    QCOMPARE(f.deltas.size(), size_t(1));
    for (const QString &item_id : reply_ids) {
        QVERIFY(sortedItemIds(f.last_items).contains(item_id));
    }
}

// #573 (F62): the character lane's twin of the test above. An earlier refresh
// found the character with one item in its inventory; the reply whose build
// throws has more, and none of them reaches the store or memory.
void WorkerUpdateTest::characterReplyWhoseItemsCannotBeBuiltIsNotPersisted()
{
    WorkerFixture f("f62-character-build");

    const poe::Character reply = inventoryCharacter("character-wickerman.json");
    const QString id = reply.id;
    const QString name = reply.name;
    poe::Character earlier = reply;
    earlier.inventory->resize(1);
    const QStringList earlier_ids = wireItemIds(earlier.inventory);
    const QStringList reply_ids = wireItemIds(reply.inventory);
    QCOMPARE(earlier_ids.size(), 1);
    QVERIFY(reply_ids.size() > 1);
    {
        const auto store = openTestUserStore(QDir(f.dataDir()), "f62-character-build");
        QVERIFY(store->characters().saveCharacterList({asListed(reply)}));
        QVERIFY(saveCharacterFixture(store->characters(), earlier));
    }

    f.start();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);
    const QStringList earlier_in_memory = sortedItemIds(f.last_items);
    QVERIFY(earlier_in_memory.contains(earlier_ids[0]));

    const auto store = openTestUserStore(QDir(f.dataDir()), "f62-character-build");
    connectPersistence(f.worker.get(), *store);

    f.worker->Update(TabSelection::All);
    f.deliverStashList({});
    f.deliverCharacterList({asListed(reply)});
    QVERIFY(f.hasPendingCharacter(name));
    f.access().setItemBuildFaultHook([] { throw std::runtime_error("the item build exploded"); });
    f.deliverCharacter(name, reply);

    QCOMPARE(f.refresh_count, 1);
    QCOMPARE(f.terminals.size(), size_t(1));
    QVERIFY(std::holds_alternative<FailedRefresh>(f.terminals[0].outcome));
    QCOMPARE(std::get<FailedRefresh>(f.terminals[0].outcome).error.kind,
             RateLimit::FetchError::Kind::Internal);
    QCOMPARE(f.access().outstandingFetchTasks(), size_t(0));

    // Not accepted: no delta, and the stored character is the earlier one.
    QCOMPARE(f.deltas.size(), size_t(0));
    QCOMPARE(storedInventoryItemIds(*store, id), earlier_ids);

    // Memory, published without fetching the character again.
    f.worker->Update(TabSelection::TabsOnly);
    f.deliverStashList({});
    f.deliverCharacterList({asListed(reply)});
    QCOMPARE(f.refresh_count, 2);
    QCOMPARE(sortedItemIds(f.last_items), earlier_in_memory);

    // The next update's reply is accepted: saved, applied and presented.
    f.worker->Update(TabSelection::All);
    f.deliverStashList({});
    f.deliverCharacterList({asListed(reply)});
    f.deliverCharacter(name, reply);
    QCOMPARE(f.refresh_count, 3);
    QCOMPARE(storedInventoryItemIds(*store, id), reply_ids);
    QCOMPARE(f.deltas.size(), size_t(1));
    for (const QString &item_id : reply_ids) {
        QVERIFY(sortedItemIds(f.last_items).contains(item_id));
    }
}

// #573 (F62) and the two lanes of M2 D3: an accepted reply is persisted
// before its delta goes out. The store is read from a slot of TabRefreshed,
// for a stash and for a character, and already holds the reply the delta
// belongs to.
void WorkerUpdateTest::acceptedReplyIsPersistedBeforeItsDelta()
{
    WorkerFixture f("f62-order");

    const auto stash = json::readStash(readScene("stash-two-items.json"));
    QVERIFY(stash && stash->items && !stash->items->empty());
    const poe::Character character = inventoryCharacter("character-wickerman.json");

    // The store exists, empty, before the worker starts, as the session's
    // does; it is opened again once the cache load has read it.
    openTestUserStore(QDir(f.dataDir()), "f62-order");
    f.start();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);
    const auto store = openTestUserStore(QDir(f.dataDir()), "f62-order");
    connectPersistence(f.worker.get(), *store);

    // What the store holds of a source at the moment its delta arrives.
    QList<QStringList> stored_at_delta;
    QObject::connect(f.worker.get(),
                     &RefreshWorker::TabRefreshed,
                     f.worker.get(),
                     [&](const ItemLocation &location, const Items &) {
                         stored_at_delta.append((location.type() == ItemLocationType::STASH)
                                                    ? storedStashItemIds(*store, location.id())
                                                    : storedInventoryItemIds(*store, location.id()));
                     });

    f.worker->Update(TabSelection::All);
    f.deliverStashList({asListed(*stash)});
    f.deliverCharacterList({asListed(character)});
    f.deliverStash(stash->id, *stash);
    f.deliverCharacter(character.name, character);
    QCOMPARE(f.refresh_count, 2);

    QCOMPARE(stored_at_delta.size(), 2);
    QCOMPARE(stored_at_delta[0], wireItemIds(stash->items));
    QCOMPARE(stored_at_delta[1], wireItemIds(character.inventory));
}

// #573 (F62) beside folder-tree D12: a folder's reply is accepted like any
// other, so it is persisted, whole. What the worker keeps of an accepted
// reply's items is another matter, and of a folder's it keeps none.
void WorkerUpdateTest::folderReplyIsPersistedThoughItsItemsAreNotKept()
{
    WorkerFixture f("f62-folder");

    // A real folder. The game is not known to send one that carries items
    // (F49), so to reach the guard this one is given the items of a real tab.
    auto folder = json::readStash(readScene("stash-folder.json"));
    const auto tab = json::readStash(readScene("stash-two-items.json"));
    QVERIFY(folder && (folder->type == "Folder") && !folder->items);
    QVERIFY(tab && tab->items && !tab->items->empty());
    folder->items = tab->items;

    // An empty store before the worker starts, opened again after the load.
    openTestUserStore(QDir(f.dataDir()), "f62-folder");
    f.start();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);
    const auto store = openTestUserStore(QDir(f.dataDir()), "f62-folder");
    connectPersistence(f.worker.get(), *store);

    f.worker->Update(TabSelection::All);
    f.deliverStashList({asListed(*folder)});
    f.deliverCharacterList({});
    QVERIFY(f.hasPendingStash(folder->id));
    f.deliverStash(folder->id, *folder);
    QCOMPARE(f.refresh_count, 2);

    // Persisted whole: the stored reply still carries the items.
    QCOMPARE(storedStashItemIds(*store, folder->id), wireItemIds(tab->items));

    // None of them kept: the folder's delta is empty, and so is memory.
    QCOMPARE(f.deltas.size(), size_t(1));
    QCOMPARE(f.deltas[0].location.id(), folder->id);
    QVERIFY(f.deltas[0].items.empty());
    QVERIFY(f.last_items.empty());
}

// D3, the worker's half: every accepted content reply emits exactly one
// primary TabRefreshed whose key is the reply's FetchSourceKey and whose items
// are exactly the applied replacement, sharing the worker's shared_ptrs —
// after the atomic replace, before the counter increment, and before the
// terminal emit. A top-level stash reply is followed by exactly one
// ChildrenReconciled, in that order; character replies emit none. The cached
// initial load stays one snapshot with no deltas, and an empty reply still
// emits its (empty) delta — an emptied fetch source, never a deletion.
void WorkerUpdateTest::deltaMatchesAppliedReplacement()
{
    WorkerFixture f("delta-replacement");

    const auto tab_a = json::readStash(stashJson("stashaaaa1", "Tab A", 0, QStringList{"a-old"}));
    const auto tab_b = json::readStash(stashJson("stashbbbb1", "Tab B", 1, QStringList{"b-old"}));
    QVERIFY(tab_a && tab_b);
    {
        const auto store = openTestUserStore(QDir(f.dataDir()), "delta-replacement");
        QVERIFY(store->stashes().saveStashList({*tab_a, *tab_b}, kRealm, kLeague));
        QVERIFY(saveStashFixture(store->stashes(), *tab_a, kRealm, kLeague));
        QVERIFY(saveStashFixture(store->stashes(), *tab_b, kRealm, kLeague));
        QVERIFY(store->characters().saveCharacterList(
            characterList({characterJson("charaaaa01", "TestChar")})));
        QVERIFY(saveCharacterFixture(store->characters(),
                                     characterOf(characterJson("charaaaa01",
                                                               "TestChar",
                                                               QStringList{"c-old"}))));
    }

    f.start();
    f.attachManager();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);
    // The cached initial load is one snapshot emit, never deltas (D3).
    QCOMPARE(f.deltas.size(), size_t(0));
    QCOMPARE(f.reconciles.size(), size_t(0));
    QCOMPARE(sortedItemIds(f.manager->items()), QStringList({"a-old", "b-old", "c-old"}));

    f.worker->Update(TabSelection::All);
    f.deliverStashList(
        stashList({stashJson("stashaaaa1", "Tab A", 0), stashJson("stashbbbb1", "Tab B", 1)}));
    f.deliverCharacterList(characterList({characterJson("charaaaa01", "TestChar")}));
    QCOMPARE(f.deltas.size(), size_t(0)); // list replies produce no deltas

    // Stash reply: the delta is the applied replacement, keyed by the reply's
    // fetch source.
    f.deliverStash("stashaaaa1",
                   stashOf(stashJson("stashaaaa1", "Tab A", 0, QStringList{"a1", "a2"})));
    QCOMPARE(f.deltas.size(), size_t(1));
    {
        const auto &delta = f.deltas.back();
        QCOMPARE(delta.location.type(), ItemLocationType::STASH);
        QCOMPARE(delta.location.fetch_id(), QString("stashaaaa1"));
        QCOMPARE(sortedItemIds(delta.items), QStringList({"a1", "a2"}));
        // Before the counter increment (D3's emit point)...
        QCOMPARE(delta.counters_at_emit.stashes_received, size_t(0));
        // ...and before any terminal emit.
        QCOMPARE(delta.refresh_count_at_emit, 1);
    }
    // Every top-level stash reply is followed by exactly one aggregate
    // reconciliation carrying the authoritative expected set — for a plain
    // tab, just its own fetch source. The persistence-lane
    // stashChildrenReplaced stays Map/Unique-only: the lanes share an emit
    // site but not a condition.
    QCOMPARE(f.reconciles.size(), size_t(1));
    {
        const auto &reconcile = f.reconciles.back();
        QCOMPARE(reconcile.parent.id(), QString("stashaaaa1"));
        const std::vector<FetchSourceKey> expected{{ItemLocationType::STASH, "stashaaaa1"}};
        QVERIFY(reconcile.expected == expected);
        QVERIFY(reconcile.seq > f.deltas.back().seq); // primary delta first
    }
    QCOMPARE(f.stash_children_replaced_parents.size(), qsizetype(0));
    // Published copy: the snapshot with A's replacement applied.
    QCOMPARE(sortedItemIds(f.manager->items()), QStringList({"a1", "a2", "b-old", "c-old"}));
    QCOMPARE(f.manager_delta_reemits, 1);
    QCOMPARE(f.manager_reconcile_reemits, 1);

    // An empty reply still emits its delta: an emptied fetch source.
    f.deliverStash("stashbbbb1", stashOf(stashJson("stashbbbb1", "Tab B", 1, QStringList{})));
    QCOMPARE(f.deltas.size(), size_t(2));
    QCOMPARE(f.deltas.back().location.fetch_id(), QString("stashbbbb1"));
    QVERIFY(f.deltas.back().items.empty());
    QCOMPARE(sortedItemIds(f.manager->items()), QStringList({"a1", "a2", "c-old"}));

    // Character reply: symmetric delta, no reconciliation.
    f.deliverCharacter("TestChar",
                       characterOf(characterJson("charaaaa01", "TestChar", QStringList{"c1"})));
    QCOMPARE(f.deltas.size(), size_t(3));
    {
        const auto &delta = f.deltas.back();
        QCOMPARE(delta.location.type(), ItemLocationType::CHARACTER);
        QCOMPARE(delta.location.fetch_id(), QString("charaaaa01"));
        QCOMPARE(sortedItemIds(delta.items), QStringList({"c1"}));
        QCOMPARE(delta.counters_at_emit.characters_received, size_t(0));
        QCOMPARE(delta.refresh_count_at_emit, 1);
    }
    QCOMPARE(f.reconciles.size(), size_t(2)); // tab B's; characters add none
    QCOMPARE(sortedItemIds(f.manager->items()), QStringList({"a1", "a2", "c1"}));

    // The update completes after all deltas, and the delta shared the very
    // shared_ptrs the final snapshot publishes.
    QCOMPARE(f.refresh_count, 2);
    const auto &stash_delta = f.deltas.front();
    for (const auto &delta_item : stash_delta.items) {
        const auto published = std::find(f.last_items.cbegin(), f.last_items.cend(), delta_item);
        QVERIFY(published != f.last_items.cend()); // pointer identity, not equality
    }
    // The final snapshot leaves the published copy identical to the
    // streamed state (D6 convergence).
    QCOMPARE(sortedItemIds(f.manager->items()), sortedItemIds(f.last_items));
    QCOMPARE(f.manager_delta_reemits, 3);
    QCOMPARE(f.manager_reconcile_reemits, 2);
}

// A top-level parent reply that stops listing a child yields one
// ChildrenReconciled whose expected set is the parent's own fetch source plus
// its currently listed children (D3) — the same condition as the worker's own
// ghost erase (fetch_id == id), not the narrower Map/Unique persistence
// condition. Child replies (fetch_id != id) reconcile nothing. The published
// parent bucket loses exactly the items whose keys fall outside the expected
// set, in one erase pass.
void WorkerUpdateTest::parentReplyReconcilesChildrenAgainstExpectedSet()
{
    WorkerFixture f("delta-reconcile");
    f.settings.setValue("get_map_stashes", true);

    const auto parent_tab = json::readStash(
        stashJson("mapstash01", "Maps", 0, QStringList{"p1"}, "MapStash"));
    const auto child_tab = json::readStash(
        stashJson("mapchild01", "Tier 1", 0, QStringList{"m1"}, "MapStash", "mapstash01"));
    QVERIFY(parent_tab && child_tab);
    {
        const auto store = openTestUserStore(QDir(f.dataDir()), "delta-reconcile");
        QVERIFY(store->stashes().saveStashList({*parent_tab}, kRealm, kLeague));
        QVERIFY(saveStashFixture(store->stashes(), *parent_tab, kRealm, kLeague));
        QVERIFY(saveStashFixture(store->stashes(), *child_tab, kRealm, kLeague));
    }

    f.start();
    f.attachManager();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);
    QCOMPARE(sortedItemIds(f.last_items), QStringList({"m1", "p1"}));

    // The parent's reply drops mapchild01 and lists mapchild02 instead.
    f.worker->Update(TabSelection::Selected, {ItemLocation(*parent_tab)});
    f.deliverStashList(stashList({stashJson("mapstash01", "Maps", 0, {}, "MapStash")}));
    f.deliverStash(
        "mapstash01",
        stashOf(stashJson("mapstash01",
                          "Maps",
                          0,
                          QStringList{"p1-new"},
                          "MapStash",
                          {},
                          {stashJson("mapchild02", "Tier 2", 0, {}, "MapStash", "mapstash01")})));

    // The primary delta first, then exactly one reconciliation whose
    // expected set is the parent plus its listed children.
    QCOMPARE(f.deltas.size(), size_t(1));
    QCOMPARE(f.deltas.back().location.fetch_id(), QString("mapstash01"));
    QCOMPARE(sortedItemIds(f.deltas.back().items), QStringList({"p1-new"}));
    QCOMPARE(f.reconciles.size(), size_t(1));
    {
        const auto &reconcile = f.reconciles.back();
        QCOMPARE(reconcile.parent.id(), QString("mapstash01"));
        const std::vector<FetchSourceKey> expected{{ItemLocationType::STASH, "mapstash01"},
                                                   {ItemLocationType::STASH, "mapchild02"}};
        QVERIFY(reconcile.expected == expected);
        QVERIFY(reconcile.seq > f.deltas.back().seq);
    }
    // Published copy: the primary delta replaced p1, and the
    // reconciliation erased the vanished child's m1 — exactly the keys
    // outside the expected set, nothing else.
    QCOMPARE(sortedItemIds(f.manager->items()), QStringList({"p1-new"}));

    // A child reply emits its own delta but no reconciliation: its fetch id
    // is not the display id, so it is not a top-level parent reply.
    f.deliverChild(
        "mapstash01",
        "mapchild02",
        stashOf(stashJson("mapchild02", "Tier 2", 0, QStringList{"m2"}, "MapStash", "mapstash01")));
    QCOMPARE(f.deltas.size(), size_t(2));
    QCOMPARE(f.deltas.back().location.id(), QString("mapstash01"));
    QCOMPARE(f.deltas.back().location.fetch_id(), QString("mapchild02"));
    QCOMPARE(f.reconciles.size(), size_t(1));

    // The worker's own erase ran against the same expected set: the vanished
    // child's item is gone from the final snapshot, and the published copy
    // converges to it.
    QCOMPARE(f.refresh_count, 2);
    QCOMPARE(sortedItemIds(f.last_items), QStringList({"m2", "p1-new"}));
    QCOMPARE(sortedItemIds(f.manager->items()), QStringList({"m2", "p1-new"}));
}

// D6: at any point mid-update, ItemsManager::items() equals the
// pre-update snapshot with applied replacements substituted, and after a
// mid-update failure it stays there — the published-copy extension of
// appliedReplySurvivesLaterFailureInMemoryAndDatastore.
void WorkerUpdateTest::publishedStateIsSnapshotPlusAppliedDeltas()
{
    WorkerFixture f("published-state");

    const auto tab_a = json::readStash(stashJson("stashaaaa1", "Tab A", 0, QStringList{"a-old"}));
    const auto tab_b = json::readStash(stashJson("stashbbbb1", "Tab B", 1, QStringList{"b-old"}));
    QVERIFY(tab_a && tab_b);
    {
        const auto store = openTestUserStore(QDir(f.dataDir()), "published-state");
        QVERIFY(store->stashes().saveStashList({*tab_a, *tab_b}, kRealm, kLeague));
        QVERIFY(saveStashFixture(store->stashes(), *tab_a, kRealm, kLeague));
        QVERIFY(saveStashFixture(store->stashes(), *tab_b, kRealm, kLeague));
    }

    f.start();
    f.attachManager();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);
    QCOMPARE(sortedItemIds(f.manager->items()), QStringList({"a-old", "b-old"}));

    const std::vector<poe::StashTab> fresh = stashList(
        {stashJson("stashaaaa1", "Tab A", 0), stashJson("stashbbbb1", "Tab B", 1)});

    f.worker->Update(TabSelection::All);
    f.deliverStashList(fresh);
    f.deliverCharacterList({});
    // Lists produce no deltas: the published copy is still the snapshot.
    QCOMPARE(sortedItemIds(f.manager->items()), QStringList({"a-old", "b-old"}));

    // A's replacement applies; B is untouched.
    f.deliverStash("stashaaaa1", stashOf(stashJson("stashaaaa1", "Tab A", 0, QStringList{"a-new"})));
    QCOMPARE(sortedItemIds(f.manager->items()), QStringList({"a-new", "b-old"}));

    // A mid-update terminal failure leaves the published copy exactly where
    // the applied deltas put it — no rollback, no final snapshot.
    QVERIFY(f.hasPendingStash("stashbbbb1"));
    f.failStash("stashbbbb1");
    QCOMPARE(f.refresh_count, 1);
    QCOMPARE(sortedItemIds(f.manager->items()), QStringList({"a-new", "b-old"}));
}

// D3/D6: an empty replacement empties that fetch source in the published copy
// and removes nothing else; no tab disappears from the published tab list
// mid-refresh (tab deletion is snapshot-boundary).
void WorkerUpdateTest::emptyDeltaEmptiesFetchSourceOnly()
{
    WorkerFixture f("empty-delta");

    const auto tab_a = json::readStash(stashJson("stashaaaa1", "Tab A", 0, QStringList{"a1", "a2"}));
    const auto tab_b = json::readStash(stashJson("stashbbbb1", "Tab B", 1, QStringList{"b1"}));
    QVERIFY(tab_a && tab_b);
    {
        const auto store = openTestUserStore(QDir(f.dataDir()), "empty-delta");
        QVERIFY(store->stashes().saveStashList({*tab_a, *tab_b}, kRealm, kLeague));
        QVERIFY(saveStashFixture(store->stashes(), *tab_a, kRealm, kLeague));
        QVERIFY(saveStashFixture(store->stashes(), *tab_b, kRealm, kLeague));
    }

    f.start();
    f.attachManager();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);
    QCOMPARE(sortedItemIds(f.manager->items()), QStringList({"a1", "a2", "b1"}));
    QCOMPARE(f.bm.manager->GetStashTabLocations().size(), size_t(2));

    f.worker->Update(TabSelection::All);
    f.deliverStashList(
        stashList({stashJson("stashaaaa1", "Tab A", 0), stashJson("stashbbbb1", "Tab B", 1)}));
    f.deliverCharacterList({});

    // A's emptied replacement removes exactly A's items...
    f.deliverStash("stashaaaa1", stashOf(stashJson("stashaaaa1", "Tab A", 0, QStringList{})));
    QCOMPARE(sortedItemIds(f.manager->items()), QStringList({"b1"}));
    // ...and the published tab list still holds both tabs mid-refresh.
    QCOMPARE(f.bm.manager->GetStashTabLocations().size(), size_t(2));

    f.deliverStash("stashbbbb1", stashOf(stashJson("stashbbbb1", "Tab B", 1, QStringList{"b1"})));
    QCOMPARE(f.refresh_count, 2);
    QCOMPARE(sortedItemIds(f.manager->items()), QStringList({"b1"}));
    QCOMPARE(f.bm.manager->GetStashTabLocations().size(), size_t(2));
}

// D3: the expected set reconciles the PUBLISHED baseline, not worker memory.
// Update N's list deletes parent P (worker memory and datastore drop P and its
// child's items at list arrival), then N fails, so the published copy keeps
// both. When N+1 lists P again and P's reply no longer lists the child,
// applying N+1's ChildrenReconciled erases the child's published items even
// though the worker had nothing left to erase.
void WorkerUpdateTest::reconcileErasesGhostsAcrossFailedUpdates()
{
    WorkerFixture f("reconcile-ghosts");
    f.settings.setValue("get_map_stashes", true);

    const auto parent_tab = json::readStash(
        stashJson("mapstash01", "Maps", 0, QStringList{"p1"}, "MapStash"));
    const auto child_tab = json::readStash(
        stashJson("mapchild01", "Tier 1", 0, QStringList{"m1"}, "MapStash", "mapstash01"));
    const auto tab_b = json::readStash(stashJson("stashbbbb1", "Tab B", 1, QStringList{"b1"}));
    QVERIFY(parent_tab && child_tab && tab_b);
    {
        const auto store = openTestUserStore(QDir(f.dataDir()), "reconcile-ghosts");
        QVERIFY(store->stashes().saveStashList({*parent_tab, *tab_b}, kRealm, kLeague));
        QVERIFY(saveStashFixture(store->stashes(), *parent_tab, kRealm, kLeague));
        QVERIFY(saveStashFixture(store->stashes(), *child_tab, kRealm, kLeague));
        QVERIFY(saveStashFixture(store->stashes(), *tab_b, kRealm, kLeague));
    }

    f.start();
    f.attachManager();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);
    QCOMPARE(sortedItemIds(f.manager->items()), QStringList({"b1", "m1", "p1"}));

    // Update N: the fresh list no longer holds P — worker memory drops P's
    // and the child's items at list arrival — and then B's fetch dies, so
    // nothing reaches the published copy.
    f.worker->Update(TabSelection::All);
    f.deliverStashList(stashList({stashJson("stashbbbb1", "Tab B", 1)}));
    f.deliverCharacterList({});
    QVERIFY(f.hasPendingStash("stashbbbb1"));
    f.failStash("stashbbbb1");
    QCOMPARE(f.refresh_count, 1);
    QCOMPARE(sortedItemIds(f.manager->items()), QStringList({"b1", "m1", "p1"}));

    // Update N+1: P is listed again, and its reply lists no children. The
    // reconciliation's expected set is {P}, and applying it to the published
    // baseline erases the child ghost m1 the worker itself no longer held.
    f.worker->Update(TabSelection::All);
    f.deliverStashList(stashList(
        {stashJson("mapstash01", "Maps", 0, {}, "MapStash"), stashJson("stashbbbb1", "Tab B", 1)}));
    f.deliverCharacterList({});
    f.deliverStash("mapstash01",
                   stashOf(stashJson("mapstash01", "Maps", 0, QStringList{"p1-new"}, "MapStash")));
    QCOMPARE(sortedItemIds(f.manager->items()), QStringList({"b1", "p1-new"}));

    f.deliverStash("stashbbbb1", stashOf(stashJson("stashbbbb1", "Tab B", 1, QStringList{"b1"})));
    QCOMPARE(f.refresh_count, 2);
    QCOMPARE(sortedItemIds(f.manager->items()), QStringList({"b1", "p1-new"}));
}

// D7: scoped per-delta pricing followed by the final pass yields
// BuyoutManager state identical to the final pass alone (modulo last_update,
// which Buyout::operator== ignores). Two identical fixtures run the same
// scripted update — one streaming with scoped pricing, one final-pass-only —
// and every item buyout, tab buyout, and refresh lock must agree.
void WorkerUpdateTest::scopedPricingConvergesToFinalPass()
{
    const auto runScenario = [](WorkerFixture &f, const QString &account, bool connect_deltas) {
        const auto tab_a = json::readStash(
            stashJson("stashaaaa1", "Tab A", 0, QStringList{"a-plain"}));
        const auto tab_b = json::readStash(stashJson("stashbbbb1", "Tab B", 1, QStringList{"b1"}));
        QVERIFY(tab_a && tab_b);
        {
            const auto store = openTestUserStore(QDir(f.dataDir()), account);
            QVERIFY(store->stashes().saveStashList({*tab_a, *tab_b}, kRealm, kLeague));
            QVERIFY(saveStashFixture(store->stashes(), *tab_a, kRealm, kLeague));
            QVERIFY(saveStashFixture(store->stashes(), *tab_b, kRealm, kLeague));
        }

        f.start();
        f.attachManager(connect_deltas);
        QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);

        // A manual tab buyout for A, set before the update, that streamed
        // items must inherit; the fresh list renames B to a price-bearing
        // label, which only the final pass may turn into a tab buyout.
        f.bm.manager->SetTab(ItemLocation(*tab_a), makeChaosBuyout(3));

        f.worker->Update(TabSelection::All);
        f.deliverStashList(stashList(
            {stashJson("stashaaaa1", "Tab A", 0), stashJson("stashbbbb1", "~b/o 2 chaos", 1)}));
        f.deliverCharacterList({});
        f.deliverStash("stashaaaa1",
                       stashOf(stashJsonWithItems("stashaaaa1",
                                                  "Tab A",
                                                  0,
                                                  itemJsonWithNote("a-note", "~b/o 5 chaos") + ","
                                                      + itemJson("a-plain"))));
        f.deliverStash("stashbbbb1",
                       stashOf(stashJson("stashbbbb1", "~b/o 2 chaos", 1, QStringList{"b1"})));
        QCOMPARE(f.refresh_count, 2);
    };

    WorkerFixture streamed("scoped-conv-streamed");
    runScenario(streamed, "scoped-conv-streamed", true);
    if (QTest::currentTestFailed()) {
        return;
    }
    WorkerFixture final_only("scoped-conv-final");
    runScenario(final_only, "scoped-conv-final", false);
    if (QTest::currentTestFailed()) {
        return;
    }

    // Identical published items...
    QCOMPARE(sortedItemIds(streamed.manager->items()), sortedItemIds(final_only.manager->items()));
    // ...identical item buyouts (operator== ignores last_update)...
    for (const auto &item : streamed.manager->items()) {
        const auto other = std::find_if(final_only.manager->items().cbegin(),
                                        final_only.manager->items().cend(),
                                        [&](const std::shared_ptr<Item> &candidate) {
                                            return candidate->id() == item->id();
                                        });
        QVERIFY(other != final_only.manager->items().cend());
        QVERIFY(streamed.bm.manager->Get(*item) == final_only.bm.manager->Get(**other));
    }
    // ...and identical tab buyouts and refresh locks per tab.
    for (const auto &loc : streamed.bm.manager->GetStashTabLocations()) {
        QVERIFY(streamed.bm.manager->GetTab(loc) == final_only.bm.manager->GetTab(loc));
        QCOMPARE(streamed.bm.manager->GetRefreshLocked(loc),
                 final_only.bm.manager->GetRefreshLocked(loc));
    }
}

// D7: after deltas followed by a terminal failure, every published item whose
// buyout requires a refresh has its tab refresh-locked, pre-existing locks
// survive (the scoped pass only adds locks, AddRefreshLocks), and the
// tab-buyout table equals its pre-update state — the rename-to-price label the
// update's list carried leaked nothing without a final pass.
void WorkerUpdateTest::scopedPricingIsFailSafeAcrossFailedUpdate()
{
    WorkerFixture f("scoped-failsafe");

    const auto tab_a = json::readStash(stashJson("stashaaaa1", "Tab A", 0, QStringList{"a-plain"}));
    const auto tab_b = json::readStash(stashJson("stashbbbb1", "Tab B", 1, QStringList{"b1"}));
    QVERIFY(tab_a && tab_b);
    {
        const auto store = openTestUserStore(QDir(f.dataDir()), "scoped-failsafe");
        QVERIFY(store->stashes().saveStashList({*tab_a, *tab_b}, kRealm, kLeague));
        QVERIFY(saveStashFixture(store->stashes(), *tab_a, kRealm, kLeague));
        QVERIFY(saveStashFixture(store->stashes(), *tab_b, kRealm, kLeague));
    }

    f.start();
    f.attachManager();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);

    const ItemLocation loc_a = ItemLocation(*tab_a);
    const ItemLocation loc_b = ItemLocation(*tab_b);
    const Buyout pre_tab_a = f.bm.manager->GetTab(loc_a);
    const Buyout pre_tab_b = f.bm.manager->GetTab(loc_b);
    // A pre-existing lock the scoped pass must not clear.
    f.bm.manager->AddRefreshLocks({loc_b.id()});

    // The update's fresh list renames A to a price-bearing label; A's delta
    // carries a note-priced item; then B dies, so no final pass ever runs.
    f.worker->Update(TabSelection::All);
    f.deliverStashList(stashList(
        {stashJson("stashaaaa1", "~b/o 9 chaos", 0), stashJson("stashbbbb1", "Tab B", 1)}));
    f.deliverCharacterList({});
    f.deliverStash("stashaaaa1",
                   stashOf(stashJsonWithItems("stashaaaa1",
                                              "~b/o 9 chaos",
                                              0,
                                              itemJsonWithNote("a-note", "~b/o 5 chaos"))));
    QVERIFY(f.hasPendingStash("stashbbbb1"));
    f.failStash("stashbbbb1");
    QCOMPARE(f.refresh_count, 1);

    // Every published item whose buyout requires a refresh has its tab locked
    // (D7).
    for (const auto &item : f.manager->items()) {
        if (f.bm.manager->Get(*item).RequiresRefresh() && !item->location().removeonly()) {
            QVERIFY(f.bm.manager->GetRefreshLocked(item->location()));
        }
    }
    // The note-priced delta item locked its tab in particular...
    QVERIFY(f.bm.manager->GetRefreshLocked(loc_a));
    // ...the pre-existing lock survived...
    QVERIFY(f.bm.manager->GetRefreshLocked(loc_b));
    // ...and the tab-buyout table is unchanged: no auto-tab leak from the
    // rename, no other tab-level mutation.
    QVERIFY(f.bm.manager->GetTab(loc_a) == pre_tab_a);
    QVERIFY(f.bm.manager->GetTab(loc_b) == pre_tab_b);
}

// D2: documented-behavior pin, not a bug tripwire — a Map parent's display tab
// may transiently mix child-data generations while its children stream in; each
// fetch source stays internally consistent.
void WorkerUpdateTest::parentBucketMayMixChildGenerationsMidRefresh()
{
    WorkerFixture f("parent-mix");
    f.settings.setValue("get_map_stashes", true);

    const auto parent_tab = json::readStash(
        stashJson("mapstash01", "Maps", 0, QStringList{"p1"}, "MapStash"));
    const auto child_1 = json::readStash(
        stashJson("mapchild01", "Tier 1", 0, QStringList{"m1"}, "MapStash", "mapstash01"));
    const auto child_2 = json::readStash(
        stashJson("mapchild02", "Tier 2", 0, QStringList{"m2"}, "MapStash", "mapstash01"));
    QVERIFY(parent_tab && child_1 && child_2);
    {
        const auto store = openTestUserStore(QDir(f.dataDir()), "parent-mix");
        QVERIFY(store->stashes().saveStashList({*parent_tab}, kRealm, kLeague));
        QVERIFY(saveStashFixture(store->stashes(), *parent_tab, kRealm, kLeague));
        QVERIFY(saveStashFixture(store->stashes(), *child_1, kRealm, kLeague));
        QVERIFY(saveStashFixture(store->stashes(), *child_2, kRealm, kLeague));
    }

    f.start();
    f.attachManager();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);
    QCOMPARE(sortedItemIds(f.manager->items()), QStringList({"m1", "m2", "p1"}));

    // The parent reply still lists both children; child 1's fresh contents
    // arrive, child 2's have not yet.
    f.worker->Update(TabSelection::Selected, {ItemLocation(*parent_tab)});
    f.deliverStashList(stashList({stashJson("mapstash01", "Maps", 0, {}, "MapStash")}));
    f.deliverStash(
        "mapstash01",
        stashOf(stashJson("mapstash01",
                          "Maps",
                          0,
                          QStringList{"p1-new"},
                          "MapStash",
                          {},
                          {stashJson("mapchild01", "Tier 1", 0, {}, "MapStash", "mapstash01"),
                           stashJson("mapchild02", "Tier 2", 0, {}, "MapStash", "mapstash01")})));
    f.deliverChild("mapstash01",
                   "mapchild01",
                   stashOf(stashJson("mapchild01",
                                     "Tier 1",
                                     0,
                                     QStringList{"m1-new"},
                                     "MapStash",
                                     "mapstash01")));

    // The published parent bucket now mixes generations: fresh parent items
    // and child 1, stale child 2 — all displaying under mapstash01.
    QCOMPARE(sortedItemIds(f.manager->items()), QStringList({"m1-new", "m2", "p1-new"}));
    for (const auto &item : f.manager->items()) {
        QCOMPARE(item->location().id(), QString("mapstash01"));
    }

    f.deliverChild("mapstash01",
                   "mapchild02",
                   stashOf(stashJson("mapchild02",
                                     "Tier 2",
                                     0,
                                     QStringList{"m2-new"},
                                     "MapStash",
                                     "mapstash01")));
    QCOMPARE(f.refresh_count, 2);
    QCOMPARE(sortedItemIds(f.manager->items()), QStringList({"m1-new", "m2-new", "p1-new"}));
}

// D4: RefreshFinished fires exactly once per accepted Update() —
// CompletedRefresh (empty skipped) after the final ItemsRefreshed on success,
// FailedRefresh with the FIRST terminal error on failure; a refused Update()
// emits nothing, and settling stragglers adds nothing. RefreshStarted comes
// once before it, for the same updates.
void WorkerUpdateTest::terminalEventExactlyOncePerUpdate()
{
    WorkerFixture f("d4-once");
    f.start();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);
    QCOMPARE(f.terminals.size(), size_t(0)); // the cached load is not an update
    // RefreshStarted is the terminal event's pair: once for each accepted
    // update, before its terminal event, and never for a refused one.
    int started = 0;
    QObject::connect(f.worker.get(), &RefreshWorker::RefreshStarted, f.worker.get(), [&started] {
        ++started;
    });

    // Update 1 succeeds.
    f.worker->Update(TabSelection::All);
    QCOMPARE(started, 1);
    QCOMPARE(f.terminals.size(), size_t(0));
    f.deliverStashList(stashList({stashJson("stashaaaa1", "Tab A", 0)}));
    f.deliverCharacterList({});
    f.deliverStash("stashaaaa1", stashOf(stashJson("stashaaaa1", "Tab A", 0, QStringList{"a1"})));
    QCOMPARE(f.refresh_count, 2);
    QCOMPARE(f.terminals.size(), size_t(1));
    const auto &completed = f.terminals[0];
    QVERIFY(std::holds_alternative<CompletedRefresh>(completed.outcome));
    QVERIFY(std::get<CompletedRefresh>(completed.outcome).skipped.empty());
    // Pinned ordering: final ItemsRefreshed precedes the terminal event.
    QCOMPARE(completed.refresh_count_at_emit, 2);
    QCOMPARE(started, 1);

    // Update 2 fails on its stash list; the sibling character list becomes a
    // stopped straggler whose settlement must not emit a second terminal.
    f.worker->Update(TabSelection::All);
    const size_t calls_during = f.callCount();
    QCOMPARE(started, 2);

    // A refused Update() (already updating) emits nothing.
    f.worker->Update(TabSelection::All);
    QVERIFY(WorkerFixture::drainUntilIdle());
    QCOMPARE(f.callCount(), calls_during);
    QCOMPARE(f.terminals.size(), size_t(1));
    QCOMPARE(started, 2);

    f.failStashList(RateLimit::FetchError::Kind::Http);
    QCOMPARE(f.terminals.size(), size_t(2));
    const auto &failed = f.terminals[1];
    QVERIFY(std::holds_alternative<FailedRefresh>(failed.outcome));
    // The FIRST terminal error is preserved, kind intact.
    QCOMPARE(std::get<FailedRefresh>(failed.outcome).error.kind, RateLimit::FetchError::Kind::Http);

    QCOMPARE(f.settleStragglers(), size_t(1));
    QCOMPARE(f.terminals.size(), size_t(2)); // stragglers add nothing
    QCOMPARE(started, 2);
}

// D4: the ordering guarantee IS the identity — every TabRefreshed and
// ChildrenReconciled of an update precedes its RefreshFinished, and nothing of
// that update follows it, even when a stopped straggler later resolves with
// SUCCESS.
void WorkerUpdateTest::deltasNeverFollowTerminalEvent()
{
    WorkerFixture f("d4-order");
    f.start();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);

    // Three tabs: A delivers (delta + reconcile), B fails (terminal), C is
    // abandoned in flight as the stopped straggler.
    f.worker->Update(TabSelection::All);
    f.deliverStashList(stashList({stashJson("stashaaaa1", "Tab A", 0),
                                  stashJson("stashbbbb1", "Tab B", 1),
                                  stashJson("stashcccc1", "Tab C", 2)}));
    f.deliverCharacterList({});
    f.deliverStash("stashaaaa1", stashOf(stashJson("stashaaaa1", "Tab A", 0, QStringList{"a1"})));
    QCOMPARE(f.deltas.size(), size_t(1));
    QCOMPARE(f.reconciles.size(), size_t(1));

    f.failStash("stashbbbb1");
    QCOMPARE(f.terminals.size(), size_t(1));
    const int terminal_seq = f.terminals[0].seq;

    // Everything the update emitted precedes its terminal event.
    for (const auto &delta : f.deltas) {
        QVERIFY(delta.seq < terminal_seq);
    }
    for (const auto &reconcile : f.reconciles) {
        QVERIFY(reconcile.seq < terminal_seq);
    }

    // The straggler resolves with SUCCESS: the post-await gate discards it,
    // so nothing of the failed update follows its terminal event.
    f.resolveStragglerStash("stashcccc1",
                            stashOf(stashJson("stashcccc1", "Tab C", 2, QStringList{"c1"})));
    QCOMPARE(f.deltas.size(), size_t(1));
    QCOMPARE(f.reconciles.size(), size_t(1));
    QCOMPARE(f.terminals.size(), size_t(1));
}

// D4: the update is over during the terminal fan-out, but an Update() arriving
// inside it is refused — otherwise a fail-fast N+1 could nest its own signals
// inside N's fan-out — and the timer's AutoUpdate() is dropped. A restart
// queued to the next event-loop turn is accepted normally.
void WorkerUpdateTest::terminalFanOutRefusesReentrantUpdate()
{
    WorkerFixture f("d4-reentrant");
    f.start();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);

    // From inside the RefreshFinished fan-out, try to start the next update
    // synchronously and record what happened.
    bool updating_inside = true;
    size_t calls_inside = 0;
    int notifies_inside = 0;
    size_t calls_after_tick = 0;
    int notifies_after_tick = 0;
    QObject::connect(f.worker.get(),
                     &RefreshWorker::RefreshFinished,
                     f.worker.get(),
                     [&](const RefreshOutcome &) {
                         updating_inside = f.access().isUpdating();
                         f.worker->Update(TabSelection::All);
                         calls_inside = f.callCount();
                         notifies_inside = int(f.notify_messages.size());
                         // The timer's entry, from the same place.
                         f.worker->AutoUpdate();
                         calls_after_tick = f.callCount();
                         notifies_after_tick = int(f.notify_messages.size());
                     });

    f.worker->Update(TabSelection::All);
    f.deliverStashList(stashList({stashJson("stashaaaa1", "Tab A", 0)}));
    f.deliverCharacterList({});
    const size_t calls_before_terminal = f.callCount();
    f.deliverStash("stashaaaa1", stashOf(stashJson("stashaaaa1", "Tab A", 0, QStringList{"a1"})));

    // The update was over for the fan-out: its slot saw a worker that was no
    // longer updating. The refusal below does not show this, because a worker
    // that is updating refuses in the same words.
    QVERIFY2(!updating_inside, "RefreshFinished saw a worker still updating");

    // The reentrant Update() was refused: nothing submitted, the user
    // notified, and no nested terminal event was delivered.
    QCOMPARE(calls_inside, calls_before_terminal);
    QVERIFY(notifies_inside > 0);
    QVERIFY(f.notify_messages.last().contains("in progress"));
    QCOMPARE(f.terminals.size(), size_t(1));
    QVERIFY(std::holds_alternative<CompletedRefresh>(f.terminals[0].outcome));

    // The timer's tick was dropped there too, and quietly (#279): nothing
    // submitted and no second notice.
    QCOMPARE(calls_after_tick, calls_before_terminal);
    QCOMPARE(notifies_after_tick, notifies_inside);

    // A restart queued to the next event-loop turn finds a genuinely idle
    // worker and is accepted normally.
    QVERIFY(WorkerFixture::drainUntilIdle());
    const size_t calls_after = f.callCount();
    f.worker->Update(TabSelection::All);
    QVERIFY(WorkerFixture::drainUntilIdle());
    QVERIFY(f.callCount() > calls_after);
    QVERIFY(f.hasPendingStashList());

    // Leave the fixture quiescent: fail the accepted update's list and
    // settle its sibling.
    f.failStashList();
    f.settleStragglers();
}

// M2 D4, the failed update: its last signals are the "Update failed" status
// and then RefreshFinished, and the update is over for both. An Update() from
// a slot of either is refused as one inside a completed update's fan-out is,
// and the timer's AutoUpdate() is dropped.
void WorkerUpdateTest::failedUpdateLastSignalsRefuseReentrantUpdate()
{
    WorkerFixture f("d4-failed-reentrant");
    f.start();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);

    const SceneStash tab = sceneStash("stash-two-items.json");
    const QString id = tab.content.id;

    // What an Update() and then an AutoUpdate() did, made from inside a slot.
    struct Attempt
    {
        QStringList notices_from_update;
        QStringList notices_from_tick;
        size_t calls_submitted{0};
    };
    const auto tryToRestart = [&f] {
        Attempt attempt;
        const size_t calls = f.callCount();
        const auto notices = f.notify_messages.size();
        f.worker->Update(TabSelection::All);
        attempt.notices_from_update = f.notify_messages.mid(notices);
        const auto notices_after_update = f.notify_messages.size();
        f.worker->AutoUpdate();
        attempt.notices_from_tick = f.notify_messages.mid(notices_after_update);
        attempt.calls_submitted = f.callCount() - calls;
        return attempt;
    };

    std::optional<Attempt> in_status;
    size_t terminals_at_status = 0;
    bool updating_at_status = true;
    QObject::connect(f.worker.get(),
                     &RefreshWorker::StatusUpdate,
                     f.worker.get(),
                     [&](ProgramState, const QString &message) {
                         if (message.startsWith("Update failed")) {
                             terminals_at_status = f.terminals.size();
                             updating_at_status = f.access().isUpdating();
                             in_status = tryToRestart();
                         }
                     });
    std::optional<Attempt> in_terminal;
    QString last_status_at_terminal;
    bool updating_at_terminal = true;
    QObject::connect(f.worker.get(),
                     &RefreshWorker::RefreshFinished,
                     f.worker.get(),
                     [&](const RefreshOutcome &) {
                         last_status_at_terminal = f.status_updates.back().message;
                         updating_at_terminal = f.access().isUpdating();
                         in_terminal = tryToRestart();
                     });

    f.worker->Update(TabSelection::All);
    f.deliverStashList({tab.listed});
    f.deliverCharacterList({});
    const size_t statuses_before = f.status_updates.size();
    f.failStash(id);

    // The status line came first, once, and then the one terminal event.
    QVERIFY(in_status.has_value());
    QVERIFY(in_terminal.has_value());
    QCOMPARE(terminals_at_status, size_t(0));
    QVERIFY(last_status_at_terminal.startsWith("Update failed"));
    QCOMPARE(f.readyTransitionsSince(statuses_before), 1);
    QCOMPARE(f.terminals.size(), size_t(1));
    QVERIFY(std::holds_alternative<FailedRefresh>(f.terminals[0].outcome));

    // The update was over for both: neither slot saw a worker that was still
    // updating. The refusals below do not show this, because a worker that is
    // updating refuses in the same words.
    QVERIFY2(!updating_at_status, "the \"Update failed\" status saw a worker still updating");
    QVERIFY2(!updating_at_terminal, "RefreshFinished saw a worker still updating");

    // From a slot of either, the Update() was refused with the notice an
    // active update gives, the tick was dropped quietly (#279), and nothing
    // was submitted.
    for (const Attempt &attempt : {*in_status, *in_terminal}) {
        QCOMPARE(attempt.notices_from_update, QStringList{"An update is already in progress."});
        QCOMPARE(attempt.notices_from_tick, QStringList{});
        QCOMPARE(attempt.calls_submitted, size_t(0));
    }

    // Once those signals have ended the worker is Idle and takes an update.
    const auto notices = f.notify_messages.size();
    f.worker->Update(TabSelection::All);
    QCOMPARE(f.notify_messages.size(), notices);
    QVERIFY(f.hasPendingStashList());

    // Leave the fixture quiescent: fail the accepted update's list and
    // settle its sibling.
    f.failStashList();
    f.settleStragglers();
}

// #575: the terminal delivery is a state the worker cannot be left in. The
// injected fault throws inside it, once the update's work is done and before
// the RefreshFinished emit, which is where a throw out of the fan-out
// surfaces. The per-fetch catch-all receives it with nothing left to abort,
// and the worker is Idle: the next Update() is accepted and completes. The
// fault hook stands in for a slot that throws, which Qt does not define.
void WorkerUpdateTest::throwOutOfCompletedDeliveryLeavesTheWorkerIdle()
{
    WorkerFixture f("d4-throw-completed");
    f.start();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);

    const SceneStash tab = sceneStash("stash-two-items.json");
    const QString id = tab.content.id;

    // Drive to the last reply with the hook unarmed, so that RunUpdate's site
    // does not consume it, then arm it. The reply completes the update, and
    // the next fault site reached is the delivery FinishUpdate asks for.
    f.worker->Update(TabSelection::All);
    f.deliverStashList({tab.listed});
    f.deliverCharacterList({});
    QVERIFY(f.hasPendingStash(id));
    const std::stop_token token = f.api.tokenForStash(id);
    bool fired = false;
    f.access().setFaultHook([&fired] {
        fired = true;
        throw std::runtime_error("terminal delivery exploded");
    });
    const size_t statuses_before = f.status_updates.size();
    f.deliverStash(id, tab.content);

    // The fault fired in the delivery of a completed update: its status line
    // and the final ItemsRefreshed are out, the terminal event is not, and
    // the catch-all's AbortUpdate ran no abort after it.
    QVERIFY(fired);
    QCOMPARE(f.refresh_count, 2);
    QCOMPARE(f.terminals.size(), size_t(0));
    QCOMPARE(f.readyTransitionsSince(statuses_before), 1);
    QVERIFY(f.status_updates.back().message.startsWith("Received"));
    QCOMPARE(f.access().outstandingFetchTasks(), size_t(0));
    // The update is over for its fetches too (#573): the delivery stopped its
    // token before the throw, so no way out of it leaves the token live.
    QVERIFY(token.stop_requested());

    // The next update is accepted, not refused as already in progress, and
    // runs to its own terminal event.
    f.worker->Update(TabSelection::All);
    QCOMPARE(f.notify_messages.join("; "), QString());
    QVERIFY(f.hasPendingStashList());
    f.deliverStashList({tab.listed});
    f.deliverCharacterList({});
    f.deliverStash(id, tab.content);
    QCOMPARE(f.refresh_count, 3);
    QCOMPARE(f.terminals.size(), size_t(1));
    QVERIFY(std::holds_alternative<CompletedRefresh>(f.terminals[0].outcome));
}

// #575, the failed update. Here the fault throws at every site it reaches, as
// a slot that throws does at every emit. The delivery AbortUpdate asks for
// has its site first, before the "Update failed" status and the terminal
// event, so the throw there stands for a throw out of either. The worker is
// Idle afterwards: the AbortUpdate of the catch-all finds the update already
// terminal and reaches no site, and the next Update() is accepted.
void WorkerUpdateTest::throwOutOfFailedDeliveryLeavesTheWorkerIdle()
{
    WorkerFixture f("d4-throw-failed");
    f.start();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);

    const SceneStash tab = sceneStash("stash-two-items.json");
    const QString id = tab.content.id;

    f.worker->Update(TabSelection::All);
    f.deliverStashList({tab.listed});
    f.deliverCharacterList({});
    QVERIFY(f.hasPendingStash(id));

    // The hook is one-shot, and a failing reply reaches the failure handler's
    // site (StopUpdateForFailure) before the delivery. The first firing
    // passes that site and arms a throw that arms itself again each time.
    int thrown = 0;
    std::function<void()> throw_at_every_site = [&] {
        ++thrown;
        f.access().setFaultHook(throw_at_every_site);
        throw std::runtime_error("the update's last signals exploded");
    };
    f.access().setFaultHook([&] { f.access().setFaultHook(throw_at_every_site); });
    const size_t statuses_before = f.status_updates.size();
    f.failStash(id);
    f.access().setFaultHook({});

    // The next update is accepted, not refused as already in progress.
    f.worker->Update(TabSelection::All);
    QCOMPARE(f.notify_messages.join("; "), QString());
    QVERIFY(f.hasPendingStashList());

    // One throw, and no second abort. It came before the failed update's
    // last signals: neither its status line nor its terminal event went out,
    // and what a throw cut short is not sent again.
    QCOMPARE(thrown, 1);
    QCOMPARE(f.readyTransitionsSince(statuses_before), 0);
    QCOMPARE(f.refresh_count, 1);
    QCOMPARE(f.terminals.size(), size_t(0));

    // The accepted update runs to its own terminal event.
    f.deliverStashList({tab.listed});
    f.deliverCharacterList({});
    f.deliverStash(id, tab.content);
    QCOMPARE(f.refresh_count, 2);
    QCOMPARE(f.terminals.size(), size_t(1));
    QVERIFY(std::holds_alternative<CompletedRefresh>(f.terminals[0].outcome));
}

// D5: a Parse failure on a content fetch is deterministic — skip and continue.
// The update completes, the terminal event reports CompletedRefresh with the
// skipped source, the skipped tab's previous items survive (no delta ran), the
// final status names the skip count, and a Parse failure on a LIST fetch stays
// terminal.
void WorkerUpdateTest::parseFailureSkipsTabAndUpdateCompletes()
{
    WorkerFixture f("d5-skip");

    const auto tab_a = json::readStash(stashJson("stashaaaa1", "Tab A", 0, QStringList{"a-old"}));
    const auto tab_b = json::readStash(stashJson("stashbbbb1", "Tab B", 1, QStringList{"b-old"}));
    QVERIFY(tab_a && tab_b);
    {
        const auto store = openTestUserStore(QDir(f.dataDir()), "d5-skip");
        QVERIFY(store->stashes().saveStashList({*tab_a, *tab_b}, kRealm, kLeague));
        QVERIFY(saveStashFixture(store->stashes(), *tab_a, kRealm, kLeague));
        QVERIFY(saveStashFixture(store->stashes(), *tab_b, kRealm, kLeague));
    }

    f.start();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);

    f.worker->Update(TabSelection::All);
    f.deliverStashList(
        stashList({stashJson("stashaaaa1", "Tab A", 0), stashJson("stashbbbb1", "Tab B", 1)}));
    f.deliverCharacterList({});
    f.deliverStash("stashaaaa1", stashOf(stashJson("stashaaaa1", "Tab A", 0, QStringList{"a-new"})));

    // Tab B's payload fails the facade parse: skipped, not terminal.
    f.failStash("stashbbbb1", {}, RateLimit::FetchError::Kind::Parse);

    // The update COMPLETED: final snapshot published, clean terminal shape
    // with the skipped source named.
    QCOMPARE(f.refresh_count, 2);
    QCOMPARE(f.terminals.size(), size_t(1));
    QVERIFY(std::holds_alternative<CompletedRefresh>(f.terminals[0].outcome));
    const auto &skipped = std::get<CompletedRefresh>(f.terminals[0].outcome).skipped;
    QCOMPARE(skipped.size(), size_t(1));
    QCOMPARE(skipped[0].source.type, ItemLocationType::STASH);
    QCOMPARE(skipped[0].source.fetch_id, QString("stashbbbb1"));
    QCOMPARE(skipped[0].error.kind, RateLimit::FetchError::Kind::Parse);

    // No delta ran for tab B, so its previous items survive alongside A's
    // replacement (M1 non-destructive semantics).
    QCOMPARE(f.deltas.size(), size_t(1));
    QCOMPARE(sortedItemIds(f.last_items), QStringList({"a-new", "b-old"}));

    // Skips are user-visible in the final status (D5).
    QVERIFY(!f.status_updates.empty());
    QVERIFY(f.status_updates.back().message.contains("1 skipped"));

    // A LIST Parse failure stays terminal — the update cannot even define
    // its batches without lists.
    f.worker->Update(TabSelection::All);
    f.failStashList(RateLimit::FetchError::Kind::Parse);
    QCOMPARE(f.terminals.size(), size_t(2));
    QVERIFY(std::holds_alternative<FailedRefresh>(f.terminals[1].outcome));
    QCOMPARE(std::get<FailedRefresh>(f.terminals[1].outcome).error.kind,
             RateLimit::FetchError::Kind::Parse);
    f.settleStragglers();
}

// D5: a 200 whose reply lacks its stash sub-object is classified Parse AT THE
// FACADE (F62) and takes the skip path, so from the worker's side this is
// exactly a Parse-classified content failure.
void WorkerUpdateTest::missingStashWrapperSkipsTab()
{
    WorkerFixture f("d5-wrapper-stash");
    f.start();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);

    f.worker->Update(TabSelection::All);
    f.deliverStashList(stashList({stashJson("stashaaaa1", "Tab A", 0)}));
    f.deliverCharacterList({});
    f.failStash("stashaaaa1", {}, RateLimit::FetchError::Kind::Parse);

    QCOMPARE(f.refresh_count, 2); // completed, not aborted
    QCOMPARE(f.terminals.size(), size_t(1));
    QVERIFY(std::holds_alternative<CompletedRefresh>(f.terminals[0].outcome));
    const auto &skipped = std::get<CompletedRefresh>(f.terminals[0].outcome).skipped;
    QCOMPARE(skipped.size(), size_t(1));
    QCOMPARE(skipped[0].source.fetch_id, QString("stashaaaa1"));
    QCOMPARE(f.deltas.size(), size_t(0)); // no delta for a skipped source
}

// The character-lane twin of the pin above.
void WorkerUpdateTest::missingCharacterWrapperSkipsTab()
{
    WorkerFixture f("d5-wrapper-char");
    f.start();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);

    f.worker->Update(TabSelection::All);
    f.deliverStashList({});
    f.deliverCharacterList(characterList({characterJson("charid0001", "CharOne")}));
    QVERIFY(f.hasPendingCharacter("CharOne"));
    f.api.reject(f.api.pendingCharacter("CharOne"), RateLimit::FetchError::Kind::Parse);
    QVERIFY(WorkerFixture::drainUntilIdle());

    QCOMPARE(f.refresh_count, 2); // completed, not aborted
    QCOMPARE(f.terminals.size(), size_t(1));
    QVERIFY(std::holds_alternative<CompletedRefresh>(f.terminals[0].outcome));
    const auto &skipped = std::get<CompletedRefresh>(f.terminals[0].outcome).skipped;
    QCOMPARE(skipped.size(), size_t(1));
    QCOMPARE(skipped[0].source.type, ItemLocationType::CHARACTER);
    QCOMPARE(skipped[0].source.fetch_id, QString("charid0001"));
    QCOMPARE(f.deltas.size(), size_t(0));
    QVERIFY(f.status_updates.back().message.contains("1 skipped"));
}

// Folder-tree D12 / R8 / A4: a Folder-type stash holds tabs, never items.
// Items one carries — in a cached row or a live reply — are discarded in the
// worker with one warning naming the tab and the count, so they never enter
// the item store and the two view modes cannot disagree about them. The
// folder itself is still requested (R9) and its empty delta still lands.
void WorkerUpdateTest::folderItemsAreDiscardedWithWarning()
{
    WorkerFixture f("folder-items-discarded");

    auto folder = json::readStash(
        stashJson("folder0001", "Loot Folder", 0, QStringList{"cached-f1", "cached-f2"}, "Folder"));
    auto member = json::readStash(stashJson("stashmmmm1", "Member", 1, QStringList{"m1"}));
    QVERIFY(folder && member);
    member->folder = "folder0001";
    {
        const auto store = openTestUserStore(QDir(f.dataDir()), "folder-items-discarded");
        QVERIFY(store->stashes().saveStashList({*folder, *member}, kRealm, kLeague));
        QVERIFY(saveStashFixture(store->stashes(), *folder, kRealm, kLeague));
        QVERIFY(saveStashFixture(store->stashes(), *member, kRealm, kLeague));
    }

    // Cached row.
    {
        ScopedLogCapture log;
        f.start();
        QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);
        QCOMPARE(sortedItemIds(f.last_items), QStringList({"m1"}));
        QCOMPARE(log.lines({"Loot Folder", "folder0001", "2 items"}).size(), 1);
    }

    // Live reply.
    ScopedLogCapture log;
    f.worker->Update(TabSelection::All);
    f.deliverCharacterList({});
    auto list = stashList({stashJson("folder0001", "Loot Folder", 0, {}, "Folder"),
                           stashJson("stashmmmm1", "Member", 1)});
    list[1].folder = "folder0001";
    f.deliverStashList(list);
    QVERIFY(f.hasPendingStash("folder0001"));
    QVERIFY(f.hasPendingStash("stashmmmm1"));
    f.deliverStash("folder0001",
                   stashOf(stashJson("folder0001",
                                     "Loot Folder",
                                     0,
                                     QStringList{"live-f1", "live-f2", "live-f3"},
                                     "Folder")));
    QCOMPARE(log.lines({"Loot Folder", "folder0001", "3 items"}).size(), 1);
    // The folder's delta still lands, empty.
    QVERIFY(!f.deltas.empty());
    QCOMPARE(f.deltas.back().location.id(), QString("folder0001"));
    QVERIFY(f.deltas.back().items.empty());

    f.deliverStash("stashmmmm1", stashOf(stashJson("stashmmmm1", "Member", 1, QStringList{"m2"})));
    QCOMPARE(f.refresh_count, 2);
    QCOMPARE(sortedItemIds(f.last_items), QStringList({"m2"}));
    // One warning per discarding tab, never one per item.
    QCOMPARE(log.lines({"folder0001"}).size(), 1);
}

// Folder-tree D12: a tab listed under a folder's `children` whose own
// `folder` is missing or names another folder is logged. No fallback: the
// tab is processed as listed.
void WorkerUpdateTest::misfiledFolderChildWarns()
{
    WorkerFixture f("misfiled-folder-child");
    f.start();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);

    auto good = stashOf(stashJson("stashgood1", "Good", 1));
    good.folder = "folder0001";
    auto missing = stashOf(stashJson("stashmiss1", "Missing", 2));
    auto other = stashOf(stashJson("stashothr1", "Other", 3));
    other.folder = "folder0002";
    auto folder = stashOf(stashJson("folder0001", "Folder One", 0, {}, "Folder"));
    folder.children = std::vector<poe::StashTab>{good, missing, other};

    ScopedLogCapture log;
    f.worker->Update(TabSelection::All);
    f.deliverCharacterList({});
    f.deliverStashList({folder});

    QCOMPARE(log.lines({"Folder One", "Missing", "stashmiss1"}).size(), 1);
    QCOMPARE(log.lines({"Folder One", "Other", "stashothr1", "folder0002"}).size(), 1);
    QCOMPARE(log.lines({"stashgood1"}).size(), 0);

    // No fallback: every listed child is still requested as listed.
    QVERIFY(f.hasPendingStash("stashgood1"));
    QVERIFY(f.hasPendingStash("stashmiss1"));
    QVERIFY(f.hasPendingStash("stashothr1"));
    f.deliverStash("folder0001", stashOf(stashJson("folder0001", "Folder One", 0, {}, "Folder")));
    f.deliverStash("stashgood1", stashOf(stashJson("stashgood1", "Good", 1)));
    f.deliverStash("stashmiss1", stashOf(stashJson("stashmiss1", "Missing", 2)));
    f.deliverStash("stashothr1", stashOf(stashJson("stashothr1", "Other", 3)));
    QCOMPARE(f.refresh_count, 2);
}

// The defensive reply-child path on a Folder parent (unobserved live — F49)
// files each child's items under the child's own tab, the way a folder's listed
// children and the cached rows of the same children already display. No item
// ever displays under a folder's location, so a folder bucket holds no items
// (folder-tree D2).
void WorkerUpdateTest::folderReplyChildDisplaysUnderItsOwnTab()
{
    WorkerFixture f("folder-reply-child-own-tab");
    f.start();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);

    f.worker->Update(TabSelection::All);
    f.deliverCharacterList({});
    f.deliverStashList(stashList({stashJson("folder0001", "Folder", 0, {}, "Folder")}));
    f.deliverStash("folder0001",
                   stashOf(stashJson(
                       "folder0001",
                       "Folder",
                       0,
                       {},
                       "Folder",
                       {},
                       {stashJson("folderchild1", "Sub", 0, {}, "PremiumStash", "folder0001")})));
    f.deliverChild("folder0001",
                   "folderchild1",
                   stashOf(stashJson("folderchild1",
                                     "Sub",
                                     0,
                                     QStringList{"fc1"},
                                     "PremiumStash",
                                     "folder0001")));
    QCOMPARE(f.refresh_count, 2);
    QCOMPARE(f.last_items.size(), size_t(1));
    const ItemLocation &location = f.last_items.front()->location();
    QCOMPARE(location.id(), QString("folderchild1"));
    QCOMPARE(location.fetch_id(), QString("folderchild1"));
    QVERIFY(!location.IsFolder());
    // The child's own tab is made here, of the session's realm (#641).
    QCOMPARE(location.realm(), QString(kRealm));
    QCOMPARE(f.deltas.back().location.id(), QString("folderchild1"));
}

// Folder-tree A2 / R9 / folder-tree D10: a Refresh Checked requests a Folder tab when
// at least one of its member tabs is in the checked selection — the
// folder is still fetched (R9) — and never because of a stored refresh
// flag on the folder id, which is neither read nor written.
void WorkerUpdateTest::checkedSelectionIncludesFoldersOfCheckedMembers()
{
    WorkerFixture f("checked-folder-selection");
    auto folder_f = json::readStash(stashJson("folderffff", "Folder F", 0, {}, "Folder"));
    auto member_a = json::readStash(stashJson("stashaaaa1", "Alpha", 1));
    auto folder_g = json::readStash(stashJson("foldergggg", "Folder G", 2, {}, "Folder"));
    auto member_c = json::readStash(stashJson("stashcccc1", "Gamma", 3));
    auto loose_d = json::readStash(stashJson("stashdddd1", "Delta", 4));
    QVERIFY(folder_f && member_a && folder_g && member_c && loose_d);
    member_a->folder = "folderffff";
    member_c->folder = "foldergggg";
    const std::vector<poe::StashTab> listed{*folder_f, *member_a, *folder_g, *member_c, *loose_d};
    {
        const auto store = openTestUserStore(QDir(f.dataDir()), "checked-folder-selection");
        QVERIFY(store->stashes().saveStashList(listed, kRealm, kLeague));
    }
    f.start();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);

    // F's member is checked though F's own stored flag says no; every
    // member of G is unchecked though G's own stored flag says yes.
    auto &buyouts = *f.bm.manager;
    buyouts.SetRefreshChecked(ItemLocation(*folder_f), false);
    buyouts.SetRefreshChecked(ItemLocation(*member_a), true);
    buyouts.SetRefreshChecked(ItemLocation(*folder_g), true);
    buyouts.SetRefreshChecked(ItemLocation(*member_c), false);
    buyouts.SetRefreshChecked(ItemLocation(*loose_d), false);

    f.worker->Update(TabSelection::Checked);
    f.deliverStashList(listed);
    QVERIFY(f.hasPendingStash("folderffff"));
    QVERIFY(f.hasPendingStash("stashaaaa1"));
    QVERIFY(!f.hasPendingStash("foldergggg"));
    QVERIFY(!f.hasPendingStash("stashcccc1"));
    QVERIFY(!f.hasPendingStash("stashdddd1"));
    f.deliverStash("folderffff", *folder_f);
    f.deliverStash("stashaaaa1", *member_a);
    QCOMPARE(f.refresh_count, 2);
    // Neither folder's stored flag was written.
    QVERIFY(!buyouts.GetRefreshChecked(ItemLocation(*folder_f)));
    QVERIFY(buyouts.GetRefreshChecked(ItemLocation(*folder_g)));
}

namespace {

    // A gem as the API nests it in an item's socketedItems: no x/y, a socket
    // index and colour, and gem properties in the game's own formats.
    QString socketedGemJson(const QString &id,
                            const QString &name,
                            bool support,
                            unsigned socket,
                            const QString &colour)
    {
        return QString(R"json({
            "verified": false,
            "w": 1,
            "h": 1,
            "icon": "https://web.poecdn.com/gen/image/gem.png",
            "support": %3,
            "id": "%1",
            "name": "",
            "typeLine": "%2",
            "baseType": "%2",
            "identified": true,
            "ilvl": 0,
            "properties": [
                {"name": "Level", "values": [["20 (Max)", 0]], "displayMode": 0, "type": 5},
                {"name": "Quality", "values": [["+20%", 1]], "displayMode": 0, "type": 6}
            ],
            "frameType": 4,
            "socket": %4,
            "colour": "%5"
        })json")
            .arg(id, name, support ? "true" : "false", QString::number(socket), colour);
    }

    // A two-socket item holding two gems.
    QString socketedItemJson(const QString &id,
                             const QString &base_type,
                             const QString &inventory_id,
                             unsigned x,
                             unsigned y,
                             const QString &gems_json)
    {
        return QString(R"({
            "verified": false,
            "w": 1,
            "h": 3,
            "icon": "https://web.poecdn.com/gen/image/weapon.png",
            "id": "%1",
            "name": "",
            "typeLine": "%2",
            "baseType": "%2",
            "identified": true,
            "ilvl": 75,
            "sockets": [
                {"group": 0, "attr": "I", "sColour": "B"},
                {"group": 0, "attr": "S", "sColour": "R"}
            ],
            "frameType": 0,
            "x": %4,
            "y": %5,
            "inventoryId": "%3",
            "socketedItems": [%6]
        })")
            .arg(id, base_type, inventory_id, QString::number(x), QString::number(y), gems_json);
    }

    // Each item's id with where it is placed, sorted: two runs that build the
    // same items in the same places give equal lists.
    QStringList itemPlacements(const Items &items)
    {
        QStringList placements;
        for (const auto &item : items) {
            const ItemLocation &location = item->location();
            const QRectF rect = location.GetRect();
            placements.append(QString("%1 | %2 | %3 | %4,%5 %6x%7 | socketed=%8")
                                  .arg(item->id(),
                                       location.GetHeader(),
                                       location.fetch_id(),
                                       QString::number(rect.x()),
                                       QString::number(rect.y()),
                                       QString::number(rect.width()),
                                       QString::number(rect.height()),
                                       location.socketed() ? "yes" : "no"));
        }
        placements.sort();
        return placements;
    }

} // namespace

// #260: the startup cache load and a live refresh turn the same stash and
// character payloads into the same items, socketed gems included, in the same
// places. Before the fix the cache load built only top-level items, so after
// a restart every gem was missing until its tab was fetched again.
void WorkerUpdateTest::cacheLoadAndLiveRefreshBuildTheSameItems()
{
    const QString account = "worker-update-account-socketed";
    WorkerFixture f(account);

    const QString stash_items
        = socketedItemJson("stash-sword",
                           "Jewelled Foil",
                           "Stash1",
                           3,
                           0,
                           socketedGemJson("stash-gem-1", "Fireball", false, 0, "I") + ","
                               + socketedGemJson("stash-gem-2",
                                                 "Added Fire Damage Support",
                                                 true,
                                                 1,
                                                 "S"))
          + "," + itemJson("stash-plain");
    const poe::StashTab stash = stashOf(stashJsonWithItems("stashaaaa1", "Gems", 0, stash_items));

    const QString equipment = socketedItemJson("char-sword",
                                               "Jewelled Foil",
                                               "Weapon",
                                               0,
                                               0,
                                               socketedGemJson("char-gem-1", "Arc", false, 0, "I")
                                                   + ","
                                                   + socketedGemJson("char-gem-2",
                                                                     "Faster Casting Support",
                                                                     true,
                                                                     1,
                                                                     "S"));
    const QByteArray character_json
        = QString(
              R"({"id":"charid0001","name":"Gemmer","realm":"%1","class":"Witch","league":"%2","level":90,"experience":0,"equipment":[%3],"inventory":[%4]})")
              .arg(kRealm, kLeague, equipment, itemJson("char-plain"))
              .toUtf8();
    const poe::Character character = characterOf(character_json);

    {
        const auto store = openTestUserStore(QDir(f.dataDir()), account);
        QVERIFY(store->stashes().saveStashList({stash}, kRealm, kLeague));
        QVERIFY(saveStashFixture(store->stashes(), stash, kRealm, kLeague));
        QVERIFY(store->characters().saveCharacterList({character}));
        QVERIFY(saveCharacterFixture(store->characters(), character));
    }

    // The cache load.
    f.start();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);
    QVERIFY(f.last_initial);
    const QStringList cached = itemPlacements(f.last_items);

    // A live refresh of the same payloads.
    f.worker->Update(TabSelection::All);
    f.deliverStashList(stashList({stashJson("stashaaaa1", "Gems", 0)}));
    f.deliverCharacterList(characterList({characterJson("charid0001", "Gemmer")}));
    f.deliverStash("stashaaaa1", stash);
    f.deliverCharacter("Gemmer", character);
    QCOMPARE(f.refresh_count, 2);
    QVERIFY(!f.last_initial);
    const QStringList live = itemPlacements(f.last_items);

    QCOMPARE(sortedItemIds(f.last_items),
             QStringList({"char-gem-1",
                          "char-gem-2",
                          "char-plain",
                          "char-sword",
                          "stash-gem-1",
                          "stash-gem-2",
                          "stash-plain",
                          "stash-sword"}));
    QCOMPARE(cached, live);
}

namespace {

    // The rate-limit headers a HEAD probe needs to establish a single-rule
    // policy (the shape tst_ratelimiter and tst_workerintegration use).
    QList<QNetworkReply::RawHeaderPair> failurePolicyHeaders(const QByteArray &state = "0:60:0")
    {
        return {
            {"X-Rate-Limit-Policy", "test-request-limit"},
            {"X-Rate-Limit-Rules", "Ip"},
            {"X-Rate-Limit-Ip", "10:60:60"},
            {"X-Rate-Limit-Ip-State", state},
            {"Date", httpDateNow()},
        };
    }

    // How the stash-list request of a Selected update fails: on the HEAD
    // probe that sets up its endpoint, or on the GET itself.
    struct FailureCase
    {
        const char *name;
        bool fail_head;
        QList<QNetworkReply::RawHeaderPair> headers;
        int status;
        QNetworkReply::NetworkError error;
        QByteArray body;
    };

    // Run one Selected update of a seeded stash tab through the real facade
    // and hub to its failure, and return the Ready status messages it
    // produced.
    QStringList readyMessagesForFailure(const FailureCase &failure)
    {
        using namespace std::chrono_literals;
        BuyoutManagerFixture bm;
        QSettings settings(bm.tempDir.filePath("settings.ini"), QSettings::IniFormat);
        settings.setValue("realm", kRealm);
        settings.setValue("league", kLeague);
        settings.setValue("account", "status-text");
        settings.sync();

        poe::StashTab stash;
        stash.id = "stash00001";
        stash.name = "Status Tab";
        stash.type = "PremiumStash";
        stash.index = 0;
        {
            const auto store = openTestUserStore(QDir(bm.tempDir.filePath("data")), "status-text");
            if (!store->stashes().saveStashList({stash}, kRealm, kLeague)
                || !saveStashFixture(store->stashes(), stash, kRealm, kLeague)) {
                qFatal("readyMessagesForFailure: could not seed the stash tab");
            }
        }

        FakeScheduler scheduler;
        FakeNetworkManager network;
        RateLimiter limiter(network, &scheduler);
        PoeApiClient api(limiter);
        const SessionIdentity identity = makeTestIdentity("status-text", kRealm, kLeague);
        AppSettings appSettings(QDir(bm.tempDir.path()));
        RefreshWorker worker(appSettings, identity, *bm.manager, api);

        int initial = 0;
        QStringList ready;
        QObject::connect(&worker,
                         &RefreshWorker::ItemsRefreshed,
                         &worker,
                         [&](const Items &, const std::vector<ItemLocation> &, bool first) {
                             initial += first ? 1 : 0;
                         });
        QObject::connect(&worker,
                         &RefreshWorker::StatusUpdate,
                         &worker,
                         [&](ProgramState state, const QString &message) {
                             if (state == ProgramState::Ready) {
                                 ready.append(message);
                             }
                         });
        const std::jthread cache_load = StartCacheLoad(worker,
                                                       std::make_shared<const GameData>(),
                                                       QDir(bm.tempDir.filePath("data")),
                                                       identity);
        if (!QTest::qWaitFor([&] { return initial == 1; }, 10000)) {
            qFatal("readyMessagesForFailure: the cache load never finished");
        }
        ready.clear();

        const auto settle = [&] {
            for (int i = 0; i < 10; ++i) {
                QCoreApplication::processEvents();
                QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
                scheduler.AdvanceBy(0ms);
            }
        };

        worker.Update(TabSelection::Selected, {ItemLocation(stash)});
        settle();
        if (failure.fail_head) {
            network.sent(0).reply->finish(failure.headers, failure.status, failure.error);
        } else {
            network.sent(0).reply->finish(failurePolicyHeaders(), 200);
            settle();
            // Past the pacing deadline and the gate's spacing floor: the GET
            // is sent.
            scheduler.AdvanceBy(100ms);
            settle();
            scheduler.AdvanceBy(RateLimit::Gate::MIN_SEND_SPACING);
            settle();
            if (network.count() != 2) {
                qFatal("readyMessagesForFailure: the list GET was not sent");
            }
            network.sent(1).reply->finish(failure.headers,
                                          failure.status,
                                          failure.error,
                                          failure.body);
        }
        settle();
        return ready;
    }

} // namespace

void WorkerUpdateTest::failedUpdateStatusNamesTheError()
{
    const QList<FailureCase> cases{
        {"expired login",
         false,
         failurePolicyHeaders("1:60:0"),
         401,
         QNetworkReply::AuthenticationRequiredError,
         {}},
        {"tab gone",
         false,
         failurePolicyHeaders("1:60:0"),
         404,
         QNetworkReply::ContentNotFoundError,
         {}},
        {"no network", false, {}, 0, QNetworkReply::ConnectionRefusedError, {}},
        {"rate limited",
         false,
         failurePolicyHeaders("1:60:0"),
         429,
         QNetworkReply::UnknownContentError,
         {}},
        {"unreadable list",
         false,
         failurePolicyHeaders("1:60:0"),
         200,
         QNetworkReply::NoError,
         "this is not json"},
        {"unusable setup headers", true, {}, 200, QNetworkReply::NoError, {}},
    };

    QStringList seen;
    for (const auto &failure : cases) {
        const QStringList ready = readyMessagesForFailure(failure);
        // One terminal Ready transition per failed update.
        QVERIFY2(ready.size() == 1, failure.name);
        const QString &message = ready.front();
        QVERIFY2(message.startsWith("Update failed: "), qPrintable(message));
        // Nothing from the request itself reaches the status line.
        QVERIFY2(!message.contains("://"), qPrintable(message));
        QVERIFY2(!message.contains("fake network error"), qPrintable(message));
        QVERIFY2(!seen.contains(message),
                 qPrintable(QString("'%1' repeats an earlier case: %2").arg(failure.name, message)));
        seen.append(message);
    }
    // An expired or revoked login is named as such; what to do about it is
    // the login's state to say (#500).
    QVERIFY2(seen.front().contains("rejected the login"), qPrintable(seen.front()));
}

// Every API request carries a transfer timeout; when it runs out Qt aborts
// the reply with OperationCanceledError. Acquisition never aborts an API
// reply itself (network-redesign D2), so that code means "no answer in
// time", not that anyone cancelled.
void WorkerUpdateTest::timedOutRequestSaysTheServerDidNotAnswer()
{
    for (const auto error : {QNetworkReply::OperationCanceledError, QNetworkReply::TimeoutError}) {
        const QStringList ready = readyMessagesForFailure({"timed out", false, {}, 0, error, {}});
        QCOMPARE(ready.size(), 1);
        QCOMPARE(ready.front(), QString("Update failed: the server did not answer in time"));
    }
}

// A setup HEAD answered 429 with an acceptable Retry-After but incomplete
// rate-limit headers fails the update as RateLimited, without the retry
// details a pump-side 429 carries. The text claims nothing it cannot know.
void WorkerUpdateTest::rateLimitedSetupDoesNotClaimNoRetryTime()
{
    const QStringList ready = readyMessagesForFailure(
        {"setup 429", true, {{"Retry-After", "120"}}, 429, QNetworkReply::UnknownContentError, {}});
    QCOMPARE(ready.size(), 1);
    QCOMPARE(ready.front(), QString("Update failed: rate limited by the server"));
}

// #279: a timer tick that finds an update running does nothing: no notice
// (a modal per tick would stack while the user is away), no request, and the
// running update is left alone.
void WorkerUpdateTest::timerTickDuringUpdateIsDroppedQuietly()
{
    WorkerFixture f("timer-busy");
    f.start();
    f.attachManager();
    f.connectRefreshRequests();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);

    f.worker->Update(TabSelection::All);
    f.deliverStashList(stashList({stashJson("stashaaaa1", "Tab A", 0)}));
    f.deliverCharacterList({});
    QVERIFY(f.hasPendingStash("stashaaaa1"));
    const std::stop_token token = f.api.tokenForStash("stashaaaa1");
    const size_t calls_before = f.callCount();
    const auto notifies_before = f.notify_messages.size();

    f.manager->OnAutoRefreshTimer();
    QVERIFY(WorkerFixture::drainUntilIdle());
    QCOMPARE(f.notify_messages.size(), notifies_before);
    QCOMPARE(f.callCount(), calls_before);
    QVERIFY(!token.stop_requested());

    f.deliverStash("stashaaaa1", stashOf(stashJson("stashaaaa1", "Tab A", 0, QStringList{"a1"})));
    QCOMPARE(f.refresh_count, 2);
    QCOMPARE(f.terminals.size(), size_t(1));
}

// #279: while the cache is still loading, a user's refresh is queued; a timer
// tick in that window is dropped and must not replace it.
void WorkerUpdateTest::timerTickWhileInitializingKeepsTheUsersQueuedRequest()
{
    WorkerFixture f("timer-init");
    f.start();
    f.attachManager();
    f.connectRefreshRequests();
    // The cache load completes on a later event-loop turn, so the worker is
    // still initializing here.
    QCOMPARE(f.refresh_count, 0);

    // The user's request takes the manager's path, as a menu action does.
    f.manager->Update(TabSelection::All);
    QCOMPARE(f.notify_messages.size(), 1); // the user is told it is queued
    f.manager->OnAutoRefreshTimer();
    QCOMPARE(f.notify_messages.size(), 1);

    // The queued run is the user's "All": both lists are requested.
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);
    QVERIFY(WorkerFixture::drainUntilIdle());
    QVERIFY(f.hasPendingStashList());
    QVERIFY(f.hasPendingCharacterList());

    f.deliverStashList({});
    f.deliverCharacterList({});
    QCOMPARE(f.refresh_count, 2);
    QCOMPARE(f.terminals.size(), size_t(1));
}

// The timer's own job: an idle worker refreshes the checked tabs.
void WorkerUpdateTest::timerTickWhenIdleRefreshesCheckedTabs()
{
    WorkerFixture f("timer-idle");
    const auto tab_a = json::readStash(stashJson("stashaaaa1", "Tab A", 0));
    QVERIFY(tab_a);
    {
        const auto store = openTestUserStore(QDir(f.dataDir()), "timer-idle");
        QVERIFY(store->stashes().saveStashList({*tab_a}, kRealm, kLeague));
    }
    f.start();
    f.attachManager();
    f.connectRefreshRequests();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);

    // A tab is checked unless it was unchecked.
    f.manager->OnAutoRefreshTimer();
    QVERIFY(WorkerFixture::drainUntilIdle());
    QVERIFY(f.hasPendingStashList());
    f.deliverStashList({*tab_a});
    f.deliverStash("stashaaaa1", *tab_a);
    QCOMPARE(f.terminals.size(), size_t(1));
    QVERIFY(std::holds_alternative<CompletedRefresh>(f.terminals[0].outcome));
    QVERIFY(f.notify_messages.isEmpty());
}

// #500: the timer's refresh goes out only while the login is Active. Any
// other state would have it refused, each refusal spending the API's
// patience (N27). The user's own refresh still goes.
void WorkerUpdateTest::timerTickWithoutAnActiveLoginIsDropped()
{
    WorkerFixture f("timer-login");
    const auto tab_a = json::readStash(stashJson("stashaaaa1", "Tab A", 0));
    QVERIFY(tab_a);
    {
        const auto store = openTestUserStore(QDir(f.dataDir()), "timer-login");
        QVERIFY(store->stashes().saveStashList({*tab_a}, kRealm, kLeague));
    }
    f.start();
    f.attachManager();
    f.connectRefreshRequests();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);

    f.login_active = false;
    f.manager->OnAutoRefreshTimer();
    QVERIFY(WorkerFixture::drainUntilIdle());
    QCOMPARE(f.callCount(), size_t(0));
    QVERIFY(f.notify_messages.isEmpty());

    f.manager->Update(TabSelection::Checked);
    QVERIFY(WorkerFixture::drainUntilIdle());
    QVERIFY(f.hasPendingStashList());
    f.deliverStashList({*tab_a});
    f.deliverStash("stashaaaa1", *tab_a);
    QCOMPARE(f.terminals.size(), size_t(1));
}

namespace {

    // What a refused update must leave: nothing requested, no snapshot, no
    // terminal event (D4) and no message box; one status line naming why.
    void verifyRefusedWithStatus(const WorkerFixture &f, size_t statuses_before, const QString &why)
    {
        QCOMPARE(f.callCount(), size_t(0));
        QCOMPARE(f.refresh_count, 1);
        QCOMPARE(f.terminals.size(), size_t(0));
        QVERIFY(f.notify_messages.isEmpty());
        QCOMPARE(f.status_updates.size(), statuses_before + 1);
        QCOMPARE(f.status_updates.back().state, ProgramState::Ready);
        QVERIFY2(f.status_updates.back().message.contains(why),
                 qPrintable(f.status_updates.back().message));
    }

} // namespace

// #358: with every tab unchecked, Refresh Checked would fetch nothing. It is
// refused before it starts, from the menu and from the timer alike: no
// terminal event, so no automatic shop submission (which waits for a clean
// CompletedRefresh, Shop::OnRefreshFinished). The user is told on the status
// line, not in a message box.
void WorkerUpdateTest::refreshCheckedWithNothingCheckedIsRefused()
{
    WorkerFixture f("refuse-unchecked");
    const auto tab_a = json::readStash(stashJson("stashaaaa1", "Tab A", 0));
    QVERIFY(tab_a);
    {
        const auto store = openTestUserStore(QDir(f.dataDir()), "refuse-unchecked");
        QVERIFY(store->stashes().saveStashList({*tab_a}, kRealm, kLeague));
    }
    f.start();
    f.attachManager();
    f.connectRefreshRequests();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);
    QVERIFY(WorkerFixture::drainUntilIdle());
    f.bm.manager->SetRefreshChecked(ItemLocation(*tab_a), false);

    // The menu's Refresh Checked.
    size_t statuses_before = f.status_updates.size();
    f.manager->Update(TabSelection::Checked);
    QVERIFY(WorkerFixture::drainUntilIdle());
    verifyRefusedWithStatus(f, statuses_before, "no tab is checked");

    // The auto-refresh timer.
    statuses_before = f.status_updates.size();
    f.manager->OnAutoRefreshTimer();
    QVERIFY(WorkerFixture::drainUntilIdle());
    verifyRefusedWithStatus(f, statuses_before, "no tab is checked");

    // The refusal left the worker idle: once a tab is checked, it refreshes.
    f.bm.manager->SetRefreshChecked(ItemLocation(*tab_a), true);
    f.manager->Update(TabSelection::Checked);
    QVERIFY(WorkerFixture::drainUntilIdle());
    f.deliverStashList({*tab_a});
    f.deliverStash("stashaaaa1", *tab_a);
    QCOMPARE(f.terminals.size(), size_t(1));
}

// #358: Refresh Selected with a tab the worker no longer lists (an item
// whose tab was deleted, say) would fetch nothing either, and is refused the
// same way.
void WorkerUpdateTest::refreshSelectedOfAnUnlistedTabIsRefused()
{
    WorkerFixture f("refuse-unlisted");
    const auto tab_a = json::readStash(stashJson("stashaaaa1", "Tab A", 0));
    const auto gone = json::readStash(stashJson("stashgone1", "Gone", 1));
    QVERIFY(tab_a && gone);
    {
        const auto store = openTestUserStore(QDir(f.dataDir()), "refuse-unlisted");
        QVERIFY(store->stashes().saveStashList({*tab_a}, kRealm, kLeague));
    }
    f.start();
    f.attachManager();
    f.connectRefreshRequests();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);
    QVERIFY(WorkerFixture::drainUntilIdle());

    const size_t statuses_before = f.status_updates.size();
    f.manager->Update(TabSelection::Selected, {ItemLocation(*gone)});
    QVERIFY(WorkerFixture::drainUntilIdle());
    verifyRefusedWithStatus(f, statuses_before, "no longer listed");

    // A listed tab beside it is still refreshed.
    f.manager->Update(TabSelection::Selected, {ItemLocation(*gone), ItemLocation(*tab_a)});
    QVERIFY(WorkerFixture::drainUntilIdle());
    f.deliverStashList({*tab_a});
    QCOMPARE(f.api.pendingCount(), size_t(1));
    QVERIFY(f.hasPendingStash("stashaaaa1"));
    f.deliverStash("stashaaaa1", *tab_a);
    QCOMPARE(f.terminals.size(), size_t(1));
}

// #299: the worker runs as the identity decided at login. A league in the
// settings that differs from it does not change what the worker asks for.
void WorkerUpdateTest::updateUsesTheSessionIdentity()
{
    WorkerFixture f("identity");
    f.settings.setValue("realm", "xbox");
    f.settings.setValue("league", "Not The Session League");
    f.start();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);

    f.worker->Update(TabSelection::All);
    QVERIFY(WorkerFixture::drainUntilIdle());
    QVERIFY(f.hasPendingStashList());     // kRealm, kLeague
    QVERIFY(f.hasPendingCharacterList()); // kRealm
    f.deliverStashList({});
    f.deliverCharacterList({});
    QCOMPARE(f.terminals.size(), size_t(1));
}

namespace {

    // A worker with no cache load of its own, its initial snapshots counted
    // and its Ready status lines kept.
    struct BareWorker
    {
        BareWorker()
            : settings(bm.tempDir.filePath("settings.ini"), QSettings::IniFormat)
            , appSettings(QDir(bm.tempDir.path()))
            , limiter(network)
            , api(limiter)
            , worker(appSettings, identity, *bm.manager, api)
        {
            QObject::connect(&worker,
                             &RefreshWorker::ItemsRefreshed,
                             &worker,
                             [this](const Items &, const std::vector<ItemLocation> &, bool first) {
                                 initial_refreshes += first ? 1 : 0;
                             });
            QObject::connect(&worker,
                             &RefreshWorker::StatusUpdate,
                             &worker,
                             [this](ProgramState state, const QString &message) {
                                 if (state == ProgramState::Ready) {
                                     ready.append(message);
                                 }
                             });
        }

        QString dataDir() const { return bm.tempDir.filePath("data"); }

        BuyoutManagerFixture bm;
        QSettings settings;
        AppSettings appSettings;
        const SessionIdentity identity = makeTestIdentity("bare-worker", kRealm, kLeague);
        NetworkManager network;
        RateLimiter limiter;
        FakePoeApiClient api;
        RefreshWorker worker;
        int initial_refreshes = 0;
        QStringList ready;
    };

} // namespace

// The worker starts from one cache load; a second is refused, and the
// first one's snapshot stands.
void WorkerUpdateTest::seedRefusesASecondLoad()
{
    BareWorker b;
    CachedItems first;
    first.status = CachedItems::Status::Complete;
    b.worker.Seed(std::make_shared<const GameData>(), first);
    QCOMPARE(b.initial_refreshes, 1);
    QCOMPARE(b.ready, QStringList{"Parsed 0 items from 0 tabs"});

    b.worker.Seed(std::make_shared<const GameData>(), CachedItems{});
    QCOMPARE(b.initial_refreshes, 1);
    QCOMPARE(b.ready.size(), 1);
}

// A load stopped while it runs (the session closing during start-up) hands
// nothing to the worker.
void WorkerUpdateTest::stoppedLoadSeedsNothing()
{
    BareWorker b;
    const auto tab = json::readStash(stashJson("stashaaaa1", "Tab A", 0, QStringList{"a1"}));
    QVERIFY(tab);
    {
        const auto store = openTestUserStore(QDir(b.dataDir()), b.identity.account());
        QVERIFY(store->stashes().saveStashList({*tab}, kRealm, kLeague));
        QVERIFY(saveStashFixture(store->stashes(), *tab, kRealm, kLeague));
    }

    // The load's first progress line, emitted on the load thread, stops it.
    std::jthread load;
    std::atomic<std::jthread *> owner{nullptr};
    std::atomic<int> progress{0};
    QObject::connect(
        &b.worker,
        &RefreshWorker::StatusUpdate,
        &b.worker,
        [&](ProgramState state, const QString &) {
            if (state == ProgramState::Initializing) {
                ++progress;
                while (owner.load() == nullptr) {
                    std::this_thread::yield();
                }
                owner.load()->request_stop();
            }
        },
        Qt::DirectConnection);
    load = StartCacheLoad(b.worker,
                          std::make_shared<const GameData>(),
                          QDir(b.dataDir()),
                          b.identity);
    owner.store(&load);
    load.join();
    for (int i = 0; i < 20; ++i) {
        QCoreApplication::processEvents();
    }

    QCOMPARE(progress.load(), 1);
    QCOMPARE(b.initial_refreshes, 0);
    QVERIFY(b.ready.isEmpty());
}

// #358: with no tab list at all (a first run, or a cache that did not
// load), a refresh of checked or selected tabs fetches nothing. The reason
// shown is that no tabs are known yet, not that none is checked.
void WorkerUpdateTest::refreshWithNoTabsKnownSaysToRefreshAll()
{
    WorkerFixture f("refuse-no-tabs");
    f.start();
    f.attachManager();
    f.connectRefreshRequests();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);
    QVERIFY(WorkerFixture::drainUntilIdle());
    const auto tab_a = json::readStash(stashJson("stashaaaa1", "Tab A", 0));
    QVERIFY(tab_a);

    size_t statuses_before = f.status_updates.size();
    f.manager->Update(TabSelection::Checked);
    QVERIFY(WorkerFixture::drainUntilIdle());
    verifyRefusedWithStatus(f, statuses_before, "refresh all tabs");

    statuses_before = f.status_updates.size();
    f.manager->Update(TabSelection::Selected, {ItemLocation(*tab_a)});
    QVERIFY(WorkerFixture::drainUntilIdle());
    verifyRefusedWithStatus(f, statuses_before, "refresh all tabs");
}

// #358: a tab priced by its name is refreshed whether or not it is
// checked (its refresh lock counts as checked), so Refresh Checked with every
// tab unchecked but one priced is accepted, not refused.
void WorkerUpdateTest::uncheckedPricedTabIsStillRefreshed()
{
    WorkerFixture f("priced-unchecked");
    const auto priced = json::readStash(stashJson("stashaaaa1", "~price 5 chaos", 0));
    const auto plain = json::readStash(stashJson("stashbbbb1", "Tab B", 1));
    QVERIFY(priced && plain);
    {
        const auto store = openTestUserStore(QDir(f.dataDir()), "priced-unchecked");
        QVERIFY(store->stashes().saveStashList({*priced, *plain}, kRealm, kLeague));
    }
    // Both unchecked before the tab's price is known: a locked tab's flag
    // cannot be written (#353).
    f.bm.manager->SetRefreshChecked(ItemLocation(*priced), false);
    f.bm.manager->SetRefreshChecked(ItemLocation(*plain), false);
    f.start();
    f.attachManager();
    f.connectRefreshRequests();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);
    QVERIFY(WorkerFixture::drainUntilIdle());
    QVERIFY(f.bm.manager->GetRefreshLocked(ItemLocation(*priced)));
    QVERIFY(!f.bm.manager->GetRefreshChecked(ItemLocation(*plain)));

    f.manager->Update(TabSelection::Checked);
    QVERIFY(WorkerFixture::drainUntilIdle());
    QVERIFY(f.hasPendingStashList());
    f.deliverStashList({*priced, *plain});
    QVERIFY(f.hasPendingStash("stashaaaa1"));
    QVERIFY(!f.hasPendingStash("stashbbbb1"));
    f.deliverStash("stashaaaa1", *priced);
    QCOMPARE(f.terminals.size(), size_t(1));
}

// #295: a cache seed that did not load publishes no tabs, and that is not a
// snapshot of the account. A price set on a tab in Acquisition must still be in
// force after the next refresh lists the tab again, on the tab and on what the
// shop would post.
void WorkerUpdateTest::unloadedSeedKeepsManualTabPrices_data()
{
    QTest::addColumn<QString>("statement");
    QTest::addColumn<QString>("ready");
    // The tab list cannot be read: the store opens, the list query fails.
    QTest::newRow("unreadable") << "DROP TABLE stashes"
                                << "Could not read the cached items; see the log";
    // The load's own connection to the store does not open (here: a newer
    // build wrote it since the session opened it).
    QTest::newRow("store does not open") << "PRAGMA user_version = 999"
                                         << "Could not read the cached items; see the log";
    // The load is Complete but the cache holds no tabs (a reset cache, as
    // the schema repair of F64 leaves it): no more a list of the account.
    QTest::newRow("empty cache") << "DELETE FROM stashes"
                                 << "Parsed 0 items from 0 tabs";
}

void WorkerUpdateTest::unloadedSeedKeepsManualTabPrices()
{
    QFETCH(QString, statement);
    QFETCH(QString, ready);

    const QString account = "unloaded-seed-tab-price";
    WorkerFixture f(account);
    const QByteArray tab_json = stashJson("stashaaaa1", "Tab A", 0, QStringList{"a1"});
    const ItemLocation tab(stashOf(tab_json));
    {
        const auto store = openTestUserStore(QDir(f.dataDir()), account);
        QVERIFY(store->stashes().saveStashList({stashOf(tab_json)}, kRealm, kLeague));
        QVERIFY(saveStashFixture(store->stashes(), stashOf(tab_json), kRealm, kLeague));
    }
    const QString connection = "unloaded-seed-break";
    {
        QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", connection);
        db.setDatabaseName(QDir(f.dataDir()).filePath("userstore-" + account + ".db"));
        QVERIFY(db.open());
        QSqlQuery q(db);
        QVERIFY(q.exec(statement));
        db.close();
    }
    QSqlDatabase::removeDatabase(connection);

    const Buyout price = makeChaosBuyout(7.0);
    QVERIFY(f.bm.manager->SetTab(tab, price));

    f.start();
    f.attachManager();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);
    QVERIFY(f.last_initial);
    QVERIFY(f.last_tabs.empty());
    QVERIFY(!f.status_updates.empty());
    QCOMPARE(f.status_updates.back().message, ready);

    f.worker->Update(TabSelection::All);
    f.deliverStashList({stashOf(tab_json)});
    f.deliverCharacterList({});
    f.deliverStash("stashaaaa1", stashOf(tab_json));
    QCOMPARE(f.refresh_count, 2);
    QCOMPARE(f.manager->items().size(), size_t(1));

    QCOMPARE(f.bm.manager->GetTab(tab), price);
    const EffectivePrice effective = f.bm.manager->EffectiveTab(tab);
    QCOMPARE(effective.source, PriceSource::ManualTab);
    const auto postable = f.bm.manager->PostablePrices(f.manager->items());
    QCOMPARE(postable.size(), size_t(1));
    QCOMPARE(postable.front().first->id(), QString("a1"));
    QVERIFY(postable.front().second.value == price.value);
}

// #295: a refresh that fetches only the character list ends in a snapshot whose
// stash tabs are still what the cache held. A stash tab the cache lacks keeps
// the price set on it, and has it when a later refresh lists the tab again.
void WorkerUpdateTest::refreshOfOneListKeepsManualPricesOfTheOther()
{
    const QString account = "one-list-tab-price";
    WorkerFixture f(account);
    const QByteArray character_json = characterJson("charid0001", "CharOne", QStringList{"c1"});
    const QByteArray stash_json = stashJson("stashaaaa1", "Tab A", 0, QStringList{"a1"});
    const ItemLocation stash_tab(stashOf(stash_json));
    {
        // The cache holds the character but not the stash tab.
        const auto store = openTestUserStore(QDir(f.dataDir()), account);
        QVERIFY(store->characters().saveCharacterList({characterOf(character_json)}));
        QVERIFY(saveCharacterFixture(store->characters(), characterOf(character_json)));
    }
    const Buyout price = makeChaosBuyout(7.0);
    QVERIFY(f.bm.manager->SetTab(stash_tab, price));

    f.start();
    f.attachManager();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);
    QCOMPARE(f.last_tabs.size(), size_t(1));

    // Refresh the character alone: only the character list is fetched.
    f.worker->Update(TabSelection::Selected, {ItemLocation(characterOf(character_json))});
    QVERIFY(f.hasPendingCharacterList());
    QVERIFY(!f.hasPendingStashList());
    f.deliverCharacterList({characterOf(character_json)});
    f.deliverCharacter("CharOne", characterOf(character_json));
    QCOMPARE(f.refresh_count, 2);
    QVERIFY(!f.last_initial);

    f.worker->Update(TabSelection::All);
    f.deliverStashList({stashOf(stash_json)});
    f.deliverCharacterList({characterOf(character_json)});
    f.deliverStash("stashaaaa1", stashOf(stash_json));
    f.deliverCharacter("CharOne", characterOf(character_json));
    QCOMPARE(f.refresh_count, 3);

    QCOMPARE(f.bm.manager->GetTab(stash_tab), price);
    QCOMPARE(f.bm.manager->EffectiveTab(stash_tab).source, PriceSource::ManualTab);
    bool posted = false;
    for (const auto &[item, buyout] : f.bm.manager->PostablePrices(f.manager->items())) {
        if (item->id() == "a1") {
            posted = (buyout.value == price.value);
        }
    }
    QVERIFY(posted);
}

namespace {

    // The item of a reply named `name`, as the game sent it.
    poe::Item wireItemNamed(const poe::StashTab &stash, const QString &name)
    {
        if (stash.items) {
            for (const poe::Item &item : *stash.items) {
                if (item.name == name) {
                    return item;
                }
            }
        }
        qFatal("test bug: stash %s has no item named %s", qPrintable(stash.id), qPrintable(name));
    }

    // #653's scene: two real tabs, and the jewel of the first, which is moved
    // in the game. `from` holds a body armour with a gem socketed in it, then
    // the jewel; `to` holds three other items.
    struct MovedItemScene
    {
        poe::StashTab from;
        poe::StashTab to;
        poe::Item jewel;
        QString jewel_id;
    };
    MovedItemScene movedItemScene()
    {
        const auto from = json::readStash(readScene("stash-two-items.json"));
        const auto to = json::readStash(readScene("stash-priced-by-name.json"));
        if (!from || !from->items || !to || !to->items) {
            qFatal("test bug: the scenes of a moved item are not stashes with items");
        }
        MovedItemScene scene{*from, *to, wireItemNamed(*from, "Hollow Vision"), {}};
        if (!scene.jewel.id || scene.jewel.id->isEmpty()) {
            qFatal("test bug: the jewel has no id");
        }
        scene.jewel_id = *scene.jewel.id;
        return scene;
    }

    // The reply of a tab once `item` has been put into it, at x and y: the
    // item as the game sent it from where it was, with the new position.
    poe::StashTab holding(poe::StashTab stash, poe::Item item, unsigned x, unsigned y)
    {
        item.x = x;
        item.y = y;
        if (!stash.items) {
            stash.items.emplace();
        }
        stash.items->push_back(std::move(item));
        return stash;
    }

    // The reply of a tab once the item `id` has left it.
    poe::StashTab lacking(poe::StashTab stash, const QString &id)
    {
        if (!stash.items
            || (std::erase_if(*stash.items,
                              [&id](const poe::Item &item) { return item.id && (*item.id == id); })
                != 1)) {
            qFatal("test bug: stash %s does not hold item %s once",
                   qPrintable(stash.id),
                   qPrintable(id));
        }
        return stash;
    }

    // Where the items hold `id`: the fetch id of the source of each copy,
    // sorted. One entry for an item that is held once.
    QStringList sourcesHolding(const Items &items, const QString &id)
    {
        QStringList sources;
        for (const auto &item : items) {
            if (item->id() == id) {
                sources.append(item->location().fetch_id());
            }
        }
        sources.sort();
        return sources;
    }

    // How many of the items were fetched from the source `fetch_id`.
    size_t heldBy(const Items &items, const QString &fetch_id)
    {
        return static_cast<size_t>(
            std::count_if(items.begin(), items.end(), [&fetch_id](const auto &item) {
                return item->location().fetch_id() == fetch_id;
            }));
    }

    // The tabs as an earlier refresh left them in the store: listed, each
    // with its reply.
    void storeTabs(const QString &data_dir,
                   const QString &account,
                   const std::vector<poe::StashTab> &tabs)
    {
        const auto store = openTestUserStore(QDir(data_dir), account);
        std::vector<poe::StashTab> listed;
        for (const poe::StashTab &tab : tabs) {
            // A child of a map tab is in no list; its row comes with its reply.
            if (!tab.parent) {
                listed.push_back(asListed(tab));
            }
        }
        if (!store->stashes().saveStashList(listed, kRealm, kLeague)) {
            qFatal("test bug: could not save the stash list");
        }
        for (const poe::StashTab &tab : tabs) {
            if (!saveStashFixture(store->stashes(), tab, kRealm, kLeague)) {
                qFatal("test bug: could not save stash %s", qPrintable(tab.id));
            }
        }
    }

    // Sets when the stored reply of a stash was fetched: a time as the store
    // writes one, or none for an empty `when`. For a store no session has
    // open.
    void setStashFetchedAt(const QString &data_dir,
                           const QString &account,
                           const QString &id,
                           const QString &when)
    {
        const QString path = QDir(data_dir).filePath("userstore-" + account + ".db");
        const QString value = when.isEmpty() ? QString("NULL") : "'" + when + "'";
        if (!runOnSqliteFile(path,
                             {QString("UPDATE stashes SET json_fetched_at = %1 WHERE id = '%2'")
                                  .arg(value, id)})) {
            qFatal("test bug: could not set when stash %s was fetched", qPrintable(id));
        }
    }

    FetchSourceKey stashSource(const QString &id)
    {
        return {ItemLocationType::STASH, id};
    }

    // What is wrong with the worker's index from item id to source; empty
    // when it names, for each item that has an id, the source holding it,
    // and holds no other id.
    QString indexFault(const WorkerTestAccess &access)
    {
        std::set<QString> ids;
        for (const auto &item : access.items()) {
            if (item->id().isEmpty()) {
                continue;
            }
            ids.insert(item->id());
            if (access.sourceOf(item->id()) != item->location().fetch_id()) {
                return QString("item %1 is held by '%2' and indexed under '%3'")
                    .arg(item->id(), item->location().fetch_id(), access.sourceOf(item->id()));
            }
        }
        if (access.indexedIds() != ids.size()) {
            return QString("%1 ids are indexed for %2 held").arg(access.indexedIds()).arg(ids.size());
        }
        return {};
    }

} // namespace

// #653, as the issue has it: an item moved between two stash tabs in the game
// is published once when only the tab it went to is refreshed. The worker
// starts from the first tab holding the jewel. The second tab alone is
// selected, and its reply holds the jewel; the first tab is not fetched, so
// nothing but that reply says the jewel has left it.
void WorkerUpdateTest::movedItemIsPublishedOnceUnderTheTabItWentTo()
{
    WorkerFixture f("moved-item-once");
    const MovedItemScene scene = movedItemScene();
    storeTabs(f.dataDir(), "moved-item-once", {scene.from, scene.to});

    f.start();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);
    QCOMPARE(sourcesHolding(f.last_items, scene.jewel_id), QStringList{scene.from.id});
    const size_t items_before = f.last_items.size();

    f.worker->Update(TabSelection::Selected, {ItemLocation(scene.to)});
    f.deliverStashList({asListed(scene.from), asListed(scene.to)});
    // The selected tab is the only one fetched.
    QCOMPARE(f.callCount(), size_t(2));
    QVERIFY(f.hasPendingStash(scene.to.id));
    f.deliverStash(scene.to.id, holding(scene.to, scene.jewel, 0, 0));
    QCOMPARE(f.refresh_count, 2);
    QVERIFY(!f.last_initial);

    // Once, under the tab it went to.
    QCOMPARE(sourcesHolding(f.last_items, scene.jewel_id), QStringList{scene.to.id});
    // Nothing else went with it: the armour and its gem are where they were.
    QCOMPARE(f.last_items.size(), items_before);
    QCOMPARE(heldBy(f.last_items, scene.from.id), size_t(2));
    QCOMPARE(f.access().sourceOf(scene.jewel_id), scene.to.id);
    QCOMPARE(indexFault(f.access()), QString());
}

// #653: the source that loses an item gets a delta of its own. It is what
// every delta is (D3): the source's complete replacement, here the items it
// still holds, the same objects as before, under the tab as the update's list
// names it. It goes out before the delta of the reply that took the item, so
// the published copy holds the item in one source at most at every delta, and
// both are row operations to the model: nothing waits for the final snapshot.
void WorkerUpdateTest::sourceThatLosesAnItemGetsItsOwnDelta()
{
    WorkerFixture f("moved-item-delta");
    const MovedItemScene scene = movedItemScene();
    storeTabs(f.dataDir(), "moved-item-delta", {scene.from, scene.to});

    f.start();
    f.attachManager();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);

    // What the first tab holds besides the jewel: the objects themselves.
    Items staying;
    for (const auto &item : f.last_items) {
        if ((item->location().fetch_id() == scene.from.id) && (item->id() != scene.jewel_id)) {
            staying.push_back(item);
        }
    }
    QCOMPARE(staying.size(), size_t(2));
    std::sort(staying.begin(), staying.end());

    // The sources the published copy holds the jewel in, at each delta the
    // manager passes on.
    QList<QStringList> published_at_delta;
    QObject::connect(f.manager.get(),
                     &ItemsManager::TabRefreshed,
                     f.manager.get(),
                     [&](const ItemLocation &, const Items &) {
                         published_at_delta.append(
                             sourcesHolding(f.manager->items(), scene.jewel_id));
                     });

    // The second tab alone is refreshed. The list renames the first.
    poe::StashTab renamed = asListed(scene.from);
    renamed.name = "Renamed In The Game";
    f.worker->Update(TabSelection::Selected, {ItemLocation(scene.to)});
    f.deliverStashList({renamed, asListed(scene.to)});
    f.deliverStash(scene.to.id, holding(scene.to, scene.jewel, 0, 0));
    QCOMPARE(f.refresh_count, 2);

    // Two deltas, both before the final snapshot: the tab the jewel left,
    // then the tab whose reply holds it.
    QCOMPARE(f.deltas.size(), size_t(2));
    const auto &left = f.deltas[0];
    const auto &went = f.deltas[1];
    QVERIFY(left.seq < went.seq);
    QCOMPARE(left.refresh_count_at_emit, 1);
    QCOMPARE(went.refresh_count_at_emit, 1);

    QVERIFY(FetchSourceKey::ForLocation(left.location) == stashSource(scene.from.id));
    QCOMPARE(left.location.id(), scene.from.id);
    QCOMPARE(left.location.tab_label(), QString("Renamed In The Game"));
    Items left_items = left.items;
    std::sort(left_items.begin(), left_items.end());
    QVERIFY(left_items == staying);

    QVERIFY(FetchSourceKey::ForLocation(went.location) == stashSource(scene.to.id));
    QCOMPARE(went.items.size(), size_t(4));
    QCOMPARE(sourcesHolding(went.items, scene.jewel_id), QStringList{scene.to.id});

    // The published copy followed both, and never held the jewel twice.
    QCOMPARE(f.manager_delta_reemits, 2);
    QCOMPARE(published_at_delta, (QList<QStringList>{{}, {scene.to.id}}));
    QCOMPARE(sourcesHolding(f.manager->items(), scene.jewel_id), QStringList{scene.to.id});
}

// #653: the sources are not only stash tabs. The jewel goes from a tab into a
// character's inventory, and the character alone is refreshed; then it goes
// back, and the tab alone is refreshed. Each time the reply that arrived says
// where it is, and the source it left gets its delta first.
void WorkerUpdateTest::itemMovesFromATabToACharacterAndBack()
{
    WorkerFixture f("moved-item-character");
    const MovedItemScene scene = movedItemScene();
    const poe::Character character = inventoryCharacter("character-guardian.json");
    storeTabs(f.dataDir(), "moved-item-character", {scene.from});
    {
        const auto store = openTestUserStore(QDir(f.dataDir()), "moved-item-character");
        QVERIFY(store->characters().saveCharacterList({asListed(character)}));
        QVERIFY(saveCharacterFixture(store->characters(), character));
    }

    f.start();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);
    QCOMPARE(sourcesHolding(f.last_items, scene.jewel_id), QStringList{scene.from.id});
    const size_t items_before = f.last_items.size();
    const FetchSourceKey character_source{ItemLocationType::CHARACTER, character.id};

    // Into the character's inventory.
    poe::Character carrying = character;
    poe::Item carried = scene.jewel;
    carried.inventoryId = QString("MainInventory");
    carried.x = 11;
    carried.y = 4;
    carrying.inventory->push_back(carried);
    f.worker->Update(TabSelection::Selected, {ItemLocation(character)});
    QVERIFY(!f.hasPendingStashList());
    f.deliverCharacterList({asListed(character)});
    QVERIFY(f.hasPendingCharacter(character.name));
    f.deliverCharacter(character.name, carrying);
    QCOMPARE(f.refresh_count, 2);
    QCOMPARE(sourcesHolding(f.last_items, scene.jewel_id), QStringList{character.id});
    QCOMPARE(f.last_items.size(), items_before);
    QCOMPARE(f.deltas.size(), size_t(2));
    QVERIFY(FetchSourceKey::ForLocation(f.deltas[0].location) == stashSource(scene.from.id));
    QCOMPARE(f.deltas[0].items.size(), size_t(2));
    QVERIFY(FetchSourceKey::ForLocation(f.deltas[1].location) == character_source);

    // And back into the tab, as the tab's own reply has it.
    f.worker->Update(TabSelection::Selected, {ItemLocation(scene.from)});
    QVERIFY(!f.hasPendingCharacterList());
    f.deliverStashList({asListed(scene.from)});
    f.deliverStash(scene.from.id, scene.from);
    QCOMPARE(f.refresh_count, 3);
    QCOMPARE(sourcesHolding(f.last_items, scene.jewel_id), QStringList{scene.from.id});
    QCOMPARE(f.last_items.size(), items_before);
    QCOMPARE(f.deltas.size(), size_t(4));
    QVERIFY(FetchSourceKey::ForLocation(f.deltas[2].location) == character_source);
    QCOMPARE(f.deltas[2].location.character(), character.name);
    QCOMPARE(sourcesHolding(f.deltas[2].items, scene.jewel_id), QStringList{});
    QVERIFY(FetchSourceKey::ForLocation(f.deltas[3].location) == stashSource(scene.from.id));
    QCOMPARE(indexFault(f.access()), QString());
}

// #653: one reply can take items from several sources, and all of a source's.
// The third tab's reply holds everything the first tab held, the armour with
// the gem still socketed in it and the jewel, and the belt of the second.
// Each of the two tabs gets its own delta before the third's: the first an
// empty one, which empties it and does not delete it (D3), and the gem left
// with the armour it sits in.
void WorkerUpdateTest::itemsLeavingTwoTabsInOneReplyLeaveBoth()
{
    WorkerFixture f("moved-items-two-tabs");
    const MovedItemScene scene = movedItemScene();
    const auto third = json::readStash(readScene("stash-priced-by-note.json"));
    QVERIFY(third && third->items);
    const poe::Item armour = wireItemNamed(scene.from, "Viper Suit");
    const poe::Item belt = wireItemNamed(scene.to, "Sol Buckle");
    QVERIFY(armour.id && armour.socketedItems && (armour.socketedItems->size() == 1));
    QVERIFY(armour.socketedItems->front().id && belt.id);
    const QString armour_id = *armour.id;
    const QString gem_id = *armour.socketedItems->front().id;
    const QString belt_id = *belt.id;
    storeTabs(f.dataDir(), "moved-items-two-tabs", {scene.from, scene.to, *third});

    f.start();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);
    QCOMPARE(heldBy(f.last_items, scene.from.id), size_t(3));
    QCOMPARE(heldBy(f.last_items, scene.to.id), size_t(3));
    const size_t items_before = f.last_items.size();

    f.worker->Update(TabSelection::Selected, {ItemLocation(*third)});
    f.deliverStashList({asListed(scene.from), asListed(scene.to), asListed(*third)});
    QCOMPARE(f.callCount(), size_t(2));
    f.deliverStash(third->id,
                   holding(holding(holding(*third, armour, 0, 0), scene.jewel, 3, 0), belt, 0, 4));
    QCOMPARE(f.refresh_count, 2);

    // Each is held once, by the third tab.
    for (const QString &id : {armour_id, gem_id, scene.jewel_id, belt_id}) {
        QCOMPARE(sourcesHolding(f.last_items, id), QStringList{third->id});
    }
    QCOMPARE(f.last_items.size(), items_before);
    QCOMPARE(heldBy(f.last_items, scene.from.id), size_t(0));
    QCOMPARE(heldBy(f.last_items, scene.to.id), size_t(2));

    // Three deltas: the two tabs that lost items, then the reply's own.
    QCOMPARE(f.deltas.size(), size_t(3));
    QVERIFY(FetchSourceKey::ForLocation(f.deltas[2].location) == stashSource(third->id));
    const auto deltaFor = [&f](const QString &id) -> const WorkerFixture::DeltaRecord * {
        for (size_t i = 0; i < 2; ++i) {
            if (FetchSourceKey::ForLocation(f.deltas[i].location) == stashSource(id)) {
                return &f.deltas[i];
            }
        }
        return nullptr;
    };
    const auto *emptied = deltaFor(scene.from.id);
    const auto *lessened = deltaFor(scene.to.id);
    QVERIFY(emptied && lessened);
    QVERIFY(emptied->items.empty());
    QCOMPARE(emptied->location.tab_label(), scene.from.name);
    QCOMPARE(lessened->items.size(), size_t(2));
    QCOMPARE(sourcesHolding(lessened->items, belt_id), QStringList{});

    // The emptied tab is still a tab.
    QCOMPARE(f.last_tabs.size(), size_t(3));
    QCOMPARE(indexFault(f.access()), QString());
}

// #653: a source need not be a tab of its own. A map leaves a child of the
// map tab for an ordinary tab, which alone is refreshed. The child is the
// source that loses it (D2), so the delta is the child's: under the map tab,
// where the child's items are shown, and keyed by the child.
void WorkerUpdateTest::itemLeavingAMapChildGetsItsDeltaUnderTheMapTab()
{
    WorkerFixture f("moved-item-map-child");
    const auto parent = json::readStash(readScene("stash-map-parent.json"));
    const auto child = json::readStash(readScene("stash-map-child.json"));
    const auto tab = json::readStash(readScene("stash-one-belt.json"));
    QVERIFY(parent && child && child->parent && child->items && tab && tab->items);
    QCOMPARE(*child->parent, parent->id);
    QCOMPARE(child->items->size(), size_t(1));
    const poe::Item map = child->items->front();
    QVERIFY(map.id);
    poe::StashTab listed_parent = asListed(*parent);
    listed_parent.children.reset();
    storeTabs(f.dataDir(), "moved-item-map-child", {listed_parent, *child, *tab});

    f.start();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);
    QCOMPARE(sourcesHolding(f.last_items, *map.id), QStringList{child->id});

    f.worker->Update(TabSelection::Selected, {ItemLocation(*tab)});
    f.deliverStashList({listed_parent, asListed(*tab)});
    QCOMPARE(f.callCount(), size_t(2));
    f.deliverStash(tab->id, holding(*tab, map, 0, 0));
    QCOMPARE(f.refresh_count, 2);
    QCOMPARE(sourcesHolding(f.last_items, *map.id), QStringList{tab->id});

    QCOMPARE(f.deltas.size(), size_t(2));
    QVERIFY(FetchSourceKey::ForLocation(f.deltas[0].location) == stashSource(child->id));
    QCOMPARE(f.deltas[0].location.id(), parent->id);
    QCOMPARE(f.deltas[0].location.tab_label(), parent->name);
    QVERIFY(f.deltas[0].items.empty());
    QVERIFY(FetchSourceKey::ForLocation(f.deltas[1].location) == stashSource(tab->id));
    // A reply of an ordinary tab reconciles no children of the map tab.
    QCOMPARE(f.reconciles.size(), size_t(1));
    QCOMPARE(f.reconciles[0].parent.id(), tab->id);
    QCOMPARE(indexFault(f.access()), QString());
}

void WorkerUpdateTest::movedItemIsNeverPublishedTwiceWhenBothItsTabsAreFetched_data()
{
    QTest::addColumn<bool>("left_answers_first");
    QTest::newRow("the tab it left answers first") << true;
    QTest::newRow("the tab it went to answers first") << false;
}

// #653: one update's selection holds both the tab an item left and the tab it
// went to. Their replies agree, the first without the jewel and the second
// with it, and arrive in either order. Whichever comes first, the published
// copy holds the jewel in one source at most at every delta: when the tab it
// went to answers first, that reply takes it from the tab it left, whose own
// reply then confirms it.
void WorkerUpdateTest::movedItemIsNeverPublishedTwiceWhenBothItsTabsAreFetched()
{
    QFETCH(bool, left_answers_first);

    WorkerFixture f("moved-item-both-fetched");
    const MovedItemScene scene = movedItemScene();
    storeTabs(f.dataDir(), "moved-item-both-fetched", {scene.from, scene.to});

    f.start();
    f.attachManager();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);

    QList<QStringList> published_at_delta;
    QObject::connect(f.manager.get(),
                     &ItemsManager::TabRefreshed,
                     f.manager.get(),
                     [&](const ItemLocation &, const Items &) {
                         published_at_delta.append(
                             sourcesHolding(f.manager->items(), scene.jewel_id));
                     });

    f.worker->Update(TabSelection::Selected, {ItemLocation(scene.from), ItemLocation(scene.to)});
    f.deliverStashList({asListed(scene.from), asListed(scene.to)});
    QVERIFY(f.hasPendingStash(scene.from.id));
    QVERIFY(f.hasPendingStash(scene.to.id));
    const poe::StashTab left = lacking(scene.from, scene.jewel_id);
    const poe::StashTab went = holding(scene.to, scene.jewel, 0, 0);
    if (left_answers_first) {
        f.deliverStash(scene.from.id, left);
        f.deliverStash(scene.to.id, went);
    } else {
        f.deliverStash(scene.to.id, went);
        f.deliverStash(scene.from.id, left);
    }
    QCOMPARE(f.refresh_count, 2);

    QVERIFY(!published_at_delta.isEmpty());
    for (const QStringList &sources : std::as_const(published_at_delta)) {
        QVERIFY2(sources.size() <= 1, qPrintable("published in " + sources.join(" and ")));
    }
    QCOMPARE(sourcesHolding(f.last_items, scene.jewel_id), QStringList{scene.to.id});
    QCOMPARE(sourcesHolding(f.manager->items(), scene.jewel_id), QStringList{scene.to.id});
}

void WorkerUpdateTest::itemInTwoRepliesOfOneUpdateIsWhereTheLaterReplyHasIt_data()
{
    QTest::addColumn<bool>("second_tab_answers_last");
    QTest::newRow("the second tab answers last") << true;
    QTest::newRow("the first tab answers last") << false;
}

// #653: two replies of one update hold the same item, as when it is moved in
// the game between the two fetches. Nothing in a reply says when the game
// read the tab, so the reply that arrived later says where the item is.
void WorkerUpdateTest::itemInTwoRepliesOfOneUpdateIsWhereTheLaterReplyHasIt()
{
    QFETCH(bool, second_tab_answers_last);

    WorkerFixture f("moved-item-both-hold");
    const MovedItemScene scene = movedItemScene();
    storeTabs(f.dataDir(), "moved-item-both-hold", {scene.from, scene.to});

    f.start();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);

    f.worker->Update(TabSelection::Selected, {ItemLocation(scene.from), ItemLocation(scene.to)});
    f.deliverStashList({asListed(scene.from), asListed(scene.to)});
    const poe::StashTab second_with_it = holding(scene.to, scene.jewel, 0, 0);
    if (second_tab_answers_last) {
        f.deliverStash(scene.from.id, scene.from);
        f.deliverStash(scene.to.id, second_with_it);
    } else {
        f.deliverStash(scene.to.id, second_with_it);
        f.deliverStash(scene.from.id, scene.from);
    }
    QCOMPARE(f.refresh_count, 2);

    QCOMPARE(sourcesHolding(f.last_items, scene.jewel_id),
             QStringList{second_tab_answers_last ? scene.to.id : scene.from.id});
    QCOMPARE(f.last_items.size(), size_t(6));
}

// #653 beside D4: nothing is rolled back. The reply of the tab the jewel went
// to is accepted, and then the fetch of the tab it left fails and the update
// with it. The jewel stays where the accepted reply has it, once: in the
// worker's memory, and in the published copy, which got both deltas and no
// final snapshot.
void WorkerUpdateTest::failedUpdateKeepsTheMoveItsAcceptedReplyMade()
{
    WorkerFixture f("moved-item-failed-update");
    const MovedItemScene scene = movedItemScene();
    storeTabs(f.dataDir(), "moved-item-failed-update", {scene.from, scene.to});

    f.start();
    f.attachManager();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);

    f.worker->Update(TabSelection::Selected, {ItemLocation(scene.from), ItemLocation(scene.to)});
    f.deliverStashList({asListed(scene.from), asListed(scene.to)});
    f.deliverStash(scene.to.id, holding(scene.to, scene.jewel, 0, 0));
    f.failStash(scene.from.id);
    QCOMPARE(f.refresh_count, 1);
    QCOMPARE(f.terminals.size(), size_t(1));
    QVERIFY(std::holds_alternative<FailedRefresh>(f.terminals[0].outcome));

    QCOMPARE(sourcesHolding(f.access().items(), scene.jewel_id), QStringList{scene.to.id});
    QCOMPARE(sourcesHolding(f.manager->items(), scene.jewel_id), QStringList{scene.to.id});
    QCOMPARE(f.access().items().size(), size_t(6));
    QCOMPARE(f.manager->items().size(), size_t(6));
    QCOMPARE(indexFault(f.access()), QString());
}

void WorkerUpdateTest::itemInTwoStoredRepliesStartsWhereTheLaterOneHasIt_data()
{
    // When each tab's stored reply was fetched, as the store writes a time;
    // empty for a row that has none.
    QTest::addColumn<QString>("first_fetched_at");
    QTest::addColumn<QString>("second_fetched_at");
    QTest::addColumn<bool>("second_keeps_it");

    const QString morning = "2026-12-12T09:00:00.000+01:00";
    const QString evening = "2026-12-12T21:30:00.250+01:00";
    QTest::newRow("the second was fetched later") << morning << evening << true;
    QTest::newRow("the first was fetched later") << evening << morning << false;
    // The second is forty minutes later, and the earlier of the two as
    // text: the times are compared, not their spelling.
    QTest::newRow("later, with the clocks put back between them")
        << "2026-10-25T02:30:00.000+02:00"
        << "2026-10-25T02:10:00.000+01:00" << true;
    // Nothing says which is later: the source whose key orders first keeps it.
    QTest::newRow("fetched at the same time") << morning << morning << false;
    QTest::newRow("neither says when") << QString() << QString() << false;
    // A reply that does not say when it was fetched is the earlier one.
    QTest::newRow("the first does not say when") << QString() << morning << true;
    QTest::newRow("the second does not say when") << morning << QString() << false;
}

// #653, at the start. Stored replies stay as the game sent them (F62), so the
// reply of the tab an item left still holds it after the tab it went to was
// refreshed. Both are in the store here, as an earlier session left them. The
// worker starts with the item once: under the tab whose reply was fetched
// later.
void WorkerUpdateTest::itemInTwoStoredRepliesStartsWhereTheLaterOneHasIt()
{
    QFETCH(QString, first_fetched_at);
    QFETCH(QString, second_fetched_at);
    QFETCH(bool, second_keeps_it);

    WorkerFixture f("moved-item-start");
    const MovedItemScene scene = movedItemScene();
    QVERIFY(stashSource(scene.from.id) < stashSource(scene.to.id));
    storeTabs(f.dataDir(), "moved-item-start", {scene.from, holding(scene.to, scene.jewel, 0, 0)});
    setStashFetchedAt(f.dataDir(), "moved-item-start", scene.from.id, first_fetched_at);
    setStashFetchedAt(f.dataDir(), "moved-item-start", scene.to.id, second_fetched_at);

    f.start();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);
    QVERIFY(f.last_initial);

    QCOMPARE(sourcesHolding(f.last_items, scene.jewel_id),
             QStringList{second_keeps_it ? scene.to.id : scene.from.id});
    // The other copy is all that was left out.
    QCOMPARE(f.last_items.size(), size_t(6));
    // The cached load publishes one snapshot and no delta (D3).
    QVERIFY(f.deltas.empty());
    QCOMPARE(indexFault(f.access()), QString());

    // Both stored replies still hold it (F62).
    const auto store = openTestUserStore(QDir(f.dataDir()), "moved-item-start");
    QVERIFY(storedStashItemIds(*store, scene.from.id).contains(scene.jewel_id));
    QVERIFY(storedStashItemIds(*store, scene.to.id).contains(scene.jewel_id));
}

void WorkerUpdateTest::replyThatIsNotAcceptedMovesNothing_data()
{
    QTest::addColumn<bool>("update_is_over");
    QTest::newRow("a reply of an update that is over") << true;
    QTest::newRow("a reply whose items cannot be built") << false;
}

// #653 beside F28 and F62: only an accepted reply takes an item from the
// source holding it. The reply of the tab the jewel went to arrives as a
// value both times. Once its update is over by then, ended by the failure of
// another fetch, and the reply is discarded at the gate. Once the build of its
// items fails. The jewel is where it was, in memory, in the index and in the
// published copy, and no delta went out.
void WorkerUpdateTest::replyThatIsNotAcceptedMovesNothing()
{
    QFETCH(bool, update_is_over);

    WorkerFixture f("moved-item-not-accepted");
    const MovedItemScene scene = movedItemScene();
    storeTabs(f.dataDir(), "moved-item-not-accepted", {scene.from, scene.to});

    f.start();
    f.attachManager();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);
    QCOMPARE(f.access().sourceOf(scene.jewel_id), scene.from.id);

    const poe::StashTab went = holding(scene.to, scene.jewel, 0, 0);
    if (update_is_over) {
        f.worker->Update(TabSelection::Selected, {ItemLocation(scene.from), ItemLocation(scene.to)});
        f.deliverStashList({asListed(scene.from), asListed(scene.to)});
        f.failStash(scene.from.id);
        QCOMPARE(f.api.stoppedStragglerCount(), size_t(1));
        f.resolveStragglerStash(scene.to.id, went);
    } else {
        f.worker->Update(TabSelection::Selected, {ItemLocation(scene.to)});
        f.deliverStashList({asListed(scene.from), asListed(scene.to)});
        f.access().setItemBuildFaultHook(
            [] { throw std::runtime_error("the item build exploded"); });
        f.deliverStash(scene.to.id, went);
    }
    QCOMPARE(f.refresh_count, 1);
    QCOMPARE(f.terminals.size(), size_t(1));
    QVERIFY(std::holds_alternative<FailedRefresh>(f.terminals[0].outcome));

    QVERIFY(f.deltas.empty());
    QCOMPARE(sourcesHolding(f.access().items(), scene.jewel_id), QStringList{scene.from.id});
    QCOMPARE(f.access().sourceOf(scene.jewel_id), scene.from.id);
    QCOMPARE(indexFault(f.access()), QString());
    QCOMPARE(sourcesHolding(f.manager->items(), scene.jewel_id), QStringList{scene.from.id});
    QCOMPARE(f.manager->items().size(), size_t(6));
}

// #653 beside #655: an item the game sends without an id is in no index and
// is never taken from a source. Two stored replies hold one each, and the
// worker starts with both. A reply that brings one again leaves the other
// source alone, whichever of the two tabs is fetched: one delta each time,
// for the tab that was fetched.
void WorkerUpdateTest::itemWithoutAnIdStaysInBothSources()
{
    WorkerFixture f("moved-item-no-id");
    const MovedItemScene scene = movedItemScene();
    poe::Item nameless = scene.jewel;
    nameless.id.reset();
    const poe::StashTab first = holding(lacking(scene.from, scene.jewel_id), nameless, 4, 6);
    const poe::StashTab second = holding(scene.to, nameless, 0, 0);
    storeTabs(f.dataDir(), "moved-item-no-id", {first, second});

    f.start();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);
    QCOMPARE(sourcesHolding(f.last_items, QString()), (QStringList{first.id, second.id}));
    QCOMPARE(f.last_items.size(), size_t(7));
    QCOMPARE(f.access().indexedIds(), size_t(5));
    QCOMPARE(f.access().sourceOf(QString()), QString());

    f.worker->Update(TabSelection::Selected, {ItemLocation(second)});
    f.deliverStashList({asListed(first), asListed(second)});
    f.deliverStash(second.id, second);
    QCOMPARE(f.refresh_count, 2);

    QCOMPARE(sourcesHolding(f.last_items, QString()), (QStringList{first.id, second.id}));
    QCOMPARE(f.last_items.size(), size_t(7));
    QCOMPARE(f.deltas.size(), size_t(1));
    QVERIFY(FetchSourceKey::ForLocation(f.deltas[0].location) == stashSource(second.id));
    QCOMPARE(f.access().sourceOf(QString()), QString());

    f.worker->Update(TabSelection::Selected, {ItemLocation(first)});
    f.deliverStashList({asListed(first), asListed(second)});
    f.deliverStash(first.id, first);
    QCOMPARE(f.refresh_count, 3);

    QCOMPARE(sourcesHolding(f.last_items, QString()), (QStringList{first.id, second.id}));
    QCOMPARE(f.last_items.size(), size_t(7));
    QCOMPARE(f.deltas.size(), size_t(2));
    QVERIFY(FetchSourceKey::ForLocation(f.deltas[1].location) == stashSource(first.id));
    QCOMPARE(f.access().sourceOf(QString()), QString());
    QCOMPARE(indexFault(f.access()), QString());
}

// What #653 leaves (M2 D6, "What is left"). The tab the jewel left has been
// deleted in the game. The list drops it from the worker's memory at once,
// and from the published copy only at the final snapshot (M2 D6), so the
// reply that brings the jewel finds nothing to take it from and no delta goes
// out for the deleted tab. Until the snapshot the published copy holds the
// jewel twice, which is why readers that go by id still expect two copies.
// The snapshot leaves it once.
void WorkerUpdateTest::itemOfADeletedTabIsPublishedTwiceUntilTheSnapshot()
{
    WorkerFixture f("moved-item-deleted-tab");
    const MovedItemScene scene = movedItemScene();
    storeTabs(f.dataDir(), "moved-item-deleted-tab", {scene.from, scene.to});

    f.start();
    f.attachManager();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);

    QList<QStringList> published_at_delta;
    QObject::connect(f.manager.get(),
                     &ItemsManager::TabRefreshed,
                     f.manager.get(),
                     [&](const ItemLocation &, const Items &) {
                         published_at_delta.append(
                             sourcesHolding(f.manager->items(), scene.jewel_id));
                     });

    f.worker->Update(TabSelection::Selected, {ItemLocation(scene.to)});
    f.deliverStashList({asListed(scene.to)});
    f.deliverStash(scene.to.id, holding(scene.to, scene.jewel, 0, 0));
    QCOMPARE(f.refresh_count, 2);

    QCOMPARE(f.deltas.size(), size_t(1));
    QVERIFY(FetchSourceKey::ForLocation(f.deltas[0].location) == stashSource(scene.to.id));
    QCOMPARE(published_at_delta, (QList<QStringList>{{scene.from.id, scene.to.id}}));

    QCOMPARE(sourcesHolding(f.last_items, scene.jewel_id), QStringList{scene.to.id});
    QCOMPARE(sourcesHolding(f.manager->items(), scene.jewel_id), QStringList{scene.to.id});
    QCOMPARE(f.last_items.size(), size_t(4));
    QCOMPARE(indexFault(f.access()), QString());
}

// #653 beside #693: a slot of a handler's signal can run the event loop, and
// the update's other replies arrive there. A reply is handled alone
// (network-redesign D6), so one that arrives inside a slot of the delta of a
// tab that lost an item waits, and is handled when the reply under way has
// sent its own delta. It meets nothing half told, and at every delta an item
// is published once, or is on its way and nowhere.
//
// In the game the jewel went from the first tab to the second. The second
// and third tabs are refreshed. The second's reply takes the jewel from the
// first, and the third's arrives inside a slot of the first tab's delta.
//
// In one row the belt has gone from the second tab to the third as well, and
// the third's reply brings it. By its turn the second's reply, which no
// longer holds the belt, has replaced its tab: there is nothing to take the
// belt from.
//
// In the other row both replies hold the jewel. The third's arrived later
// and is handled later, so it takes the jewel from the second tab: the later
// arrival has it (M2 D6), in memory and as published, as the next start will,
// where the third's reply is the one stored later.
void WorkerUpdateTest::
    replyThatArrivesInsideTheDeltaOfATabThatLostAnItemIsHandledAfterTheReplyUnderWay_data()
{
    QTest::addColumn<bool>("brings_the_same_item");
    QTest::newRow("it brings another item, which the tab under way no longer holds") << false;
    QTest::newRow("it brings the item the reply under way took") << true;
}

void WorkerUpdateTest::
    replyThatArrivesInsideTheDeltaOfATabThatLostAnItemIsHandledAfterTheReplyUnderWay()
{
    QFETCH(bool, brings_the_same_item);
    WorkerFixture f("moved-item-reply-waits");
    const MovedItemScene scene = movedItemScene();
    const auto third = json::readStash(readScene("stash-priced-by-note.json"));
    QVERIFY(third && third->items);
    const poe::Item belt = wireItemNamed(scene.to, "Sol Buckle");
    QVERIFY(belt.id);
    const QString belt_id = *belt.id;
    storeTabs(f.dataDir(), "moved-item-reply-waits", {scene.from, scene.to, *third});

    f.start();
    f.attachManager();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);

    // The sources the published copy holds each of the two in, at each delta
    // the manager passes on.
    QStringList published;
    QObject::connect(f.manager.get(),
                     &ItemsManager::TabRefreshed,
                     f.manager.get(),
                     [&](const ItemLocation &location, const Items &) {
                         published.append(
                             QString("%1: jewel in %2, belt in %3")
                                 .arg(location.fetch_id())
                                 .arg(sourcesHolding(f.manager->items(), scene.jewel_id).size())
                                 .arg(sourcesHolding(f.manager->items(), belt_id).size()));
                     });

    f.worker->Update(TabSelection::Selected, {ItemLocation(scene.to), ItemLocation(*third)});
    f.deliverStashList({asListed(scene.from), asListed(scene.to), asListed(*third)});
    QVERIFY(f.hasPendingStash(scene.to.id));
    QVERIFY(f.hasPendingStash(third->id));

    // The first delta the second tab's reply sends is the first tab's. The
    // third tab's reply arrives inside a slot of it, and waits there.
    struct
    {
        size_t waiting{0};
        size_t deltas{0};
        size_t received{0};
    } in_slot;
    QMetaObject::Connection once;
    once = QObject::connect(f.worker.get(),
                            &RefreshWorker::TabRefreshed,
                            f.worker.get(),
                            [&](const ItemLocation &location, const Items &) {
                                QObject::disconnect(once);
                                if (location.fetch_id() != scene.from.id) {
                                    return;
                                }
                                f.api.resolveStash(f.api.pendingStash(third->id),
                                                   holding(*third,
                                                           brings_the_same_item ? scene.jewel : belt,
                                                           0,
                                                           0));
                                runEventLoopInSlot([&] { return f.access().repliesWaiting() == 1; });
                                in_slot.waiting = f.access().repliesWaiting();
                                in_slot.deltas = f.deltas.size();
                                in_slot.received = f.access().progressCounters().stashes_received;
                            });
    f.deliverStash(scene.to.id,
                   brings_the_same_item ? holding(scene.to, scene.jewel, 0, 0)
                                        : holding(lacking(scene.to, belt_id), scene.jewel, 0, 0));
    QCOMPARE(in_slot.waiting, size_t(1));
    QCOMPARE(in_slot.deltas, size_t(1));
    QCOMPARE(in_slot.received, size_t(0));
    QCOMPARE(f.refresh_count, 2);

    // At every delta each is published once, or on its way and nowhere. The
    // second tab's own delta comes before anything of the third's reply.
    const QStringList expected = brings_the_same_item
                                     ? QStringList({
                                           scene.from.id + ": jewel in 0, belt in 1",
                                           scene.to.id + ": jewel in 1, belt in 1",
                                           scene.to.id + ": jewel in 0, belt in 1",
                                           third->id + ": jewel in 1, belt in 1",
                                       })
                                     : QStringList({
                                           scene.from.id + ": jewel in 0, belt in 1",
                                           scene.to.id + ": jewel in 1, belt in 0",
                                           third->id + ": jewel in 1, belt in 1",
                                       });
    QCOMPARE(published.join('\n'), expected.join('\n'));

    const QString jewel_tab = brings_the_same_item ? third->id : scene.to.id;
    const QString belt_tab = brings_the_same_item ? scene.to.id : third->id;
    QCOMPARE(sourcesHolding(f.last_items, scene.jewel_id), QStringList{jewel_tab});
    QCOMPARE(sourcesHolding(f.last_items, belt_id), QStringList{belt_tab});
    QCOMPARE(f.last_items.size(), size_t(7));
    QCOMPARE(sourcesHolding(f.manager->items(), scene.jewel_id), QStringList{jewel_tab});
    QCOMPARE(sourcesHolding(f.manager->items(), belt_id), QStringList{belt_tab});
    QCOMPARE(f.access().sourceOf(scene.jewel_id), jewel_tab);
    QCOMPARE(indexFault(f.access()), QString());
}

// #653 and D4: something fails between the delta of the tab that lost the
// jewel and the delta of the reply that took it, as a slot of the first that
// throws would; the fault hook stages it. The update ends there and the
// reply's own delta is not sent.
//
// The worker's items are whole all the same. The reply took the jewel and
// replaced its tab in one step (SourceExclusiveItems::ReplaceSource), before
// any delta went out: the jewel is in the second tab, once, and the index
// says so. The published copy is behind by the delta that was not sent, the
// jewel in neither tab, until the next update that completes publishes what
// the worker holds.
void WorkerUpdateTest::failureAfterTheDeltaOfATabThatLostAnItemLeavesTheWorkersItemsWhole()
{
    WorkerFixture f("moved-item-delta-fault");
    const MovedItemScene scene = movedItemScene();
    storeTabs(f.dataDir(), "moved-item-delta-fault", {scene.from, scene.to});

    f.start();
    f.attachManager();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);

    f.worker->Update(TabSelection::Selected, {ItemLocation(scene.to)});
    f.deliverStashList({asListed(scene.from), asListed(scene.to)});
    f.access().setFaultHook([] { throw std::runtime_error("a slot of the delta exploded"); });
    f.deliverStash(scene.to.id, holding(scene.to, scene.jewel, 0, 0));

    // The update failed after the first tab's delta, and before the second's.
    QCOMPARE(f.terminals.size(), size_t(1));
    QVERIFY(std::holds_alternative<FailedRefresh>(f.terminals[0].outcome));
    QCOMPARE(f.refresh_count, 1);
    QCOMPARE(f.deltas.size(), size_t(1));
    QVERIFY(FetchSourceKey::ForLocation(f.deltas[0].location) == stashSource(scene.from.id));

    // The worker holds the jewel where the accepted reply has it.
    QCOMPARE(sourcesHolding(f.access().items(), scene.jewel_id), QStringList{scene.to.id});
    QCOMPARE(f.access().sourceOf(scene.jewel_id), scene.to.id);
    QCOMPARE(f.access().items().size(), size_t(6));
    QCOMPARE(indexFault(f.access()), QString());
    // The published copy has it in neither tab.
    QCOMPARE(sourcesHolding(f.manager->items(), scene.jewel_id), QStringList());

    // The next update that completes publishes what the worker holds, though
    // it does not fetch the second tab.
    f.worker->Update(TabSelection::Selected, {ItemLocation(scene.from)});
    f.deliverStashList({asListed(scene.from), asListed(scene.to)});
    f.deliverStash(scene.from.id, lacking(scene.from, scene.jewel_id));
    QCOMPARE(f.refresh_count, 2);
    QCOMPARE(sourcesHolding(f.manager->items(), scene.jewel_id), QStringList{scene.to.id});
    QCOMPARE(f.manager->items().size(), size_t(6));
    QCOMPARE(indexFault(f.access()), QString());
}

// #653, the index's other half: an id leaves it when its source's reply no
// longer holds the item. The jewel is sold, and the first tab's reply comes
// without it: the index holds no id that no source holds. In a later update
// the jewel is back in the game, in the second tab. Nothing holds it, so the
// reply takes it from nowhere: one delta, the second tab's, and the first
// tab, which let it go long ago, is not told again.
void WorkerUpdateTest::itemGoneFromItsTabIsForgottenByTheIndex()
{
    WorkerFixture f("moved-item-forgotten");
    const MovedItemScene scene = movedItemScene();
    storeTabs(f.dataDir(), "moved-item-forgotten", {scene.from, scene.to});

    f.start();
    f.attachManager();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);
    QCOMPARE(f.access().sourceOf(scene.jewel_id), scene.from.id);
    const size_t indexed_before = f.access().indexedIds();

    f.worker->Update(TabSelection::Selected, {ItemLocation(scene.from)});
    f.deliverStashList({asListed(scene.from), asListed(scene.to)});
    f.deliverStash(scene.from.id, lacking(scene.from, scene.jewel_id));
    QCOMPARE(f.refresh_count, 2);
    QCOMPARE(sourcesHolding(f.last_items, scene.jewel_id), QStringList{});
    QCOMPARE(f.access().sourceOf(scene.jewel_id), QString());
    QCOMPARE(f.access().indexedIds(), indexed_before - 1);
    QCOMPARE(indexFault(f.access()), QString());

    const size_t deltas_before = f.deltas.size();
    f.worker->Update(TabSelection::Selected, {ItemLocation(scene.to)});
    f.deliverStashList({asListed(scene.from), asListed(scene.to)});
    f.deliverStash(scene.to.id, holding(scene.to, scene.jewel, 0, 0));
    QCOMPARE(f.refresh_count, 3);
    QCOMPARE(f.deltas.size(), deltas_before + 1);
    QVERIFY(FetchSourceKey::ForLocation(f.deltas.back().location) == stashSource(scene.to.id));
    QCOMPARE(sourcesHolding(f.last_items, scene.jewel_id), QStringList{scene.to.id});
    QCOMPARE(sourcesHolding(f.manager->items(), scene.jewel_id), QStringList{scene.to.id});
    QCOMPARE(f.access().indexedIds(), indexed_before);
    QCOMPARE(indexFault(f.access()), QString());
}

// #653 and D3's bound: a reply costs what it replaces and what it brings,
// never a pass over the collection. The index is one table for the whole
// account, and laying it out again is such a pass. A reply that changes
// nothing must not do it, whatever its size: here a tab of three items and
// one of five hundred are refreshed in turn, each reply what the tab already
// held. The store made room in the index for each reply's items before it
// changed anything, by asking for the room outright, and a table asked for
// less room than it has is laid out again, smaller.
void WorkerUpdateTest::replyDoesNotLayTheWholeIndexOutAgain()
{
    WorkerFixture f("index-not-laid-out-again");
    const MovedItemScene scene = movedItemScene();
    // The second tab with five hundred more items: the jewel under ids of
    // the game's shape.
    poe::StashTab large = scene.to;
    for (unsigned n = 0; n < 500; ++n) {
        poe::Item item = scene.jewel;
        item.id = QString::fromLatin1(
            QCryptographicHash::hash(QByteArray::number(n), QCryptographicHash::Sha256).toHex());
        large = holding(std::move(large), std::move(item), n % 24, n / 24);
    }
    storeTabs(f.dataDir(), "index-not-laid-out-again", {scene.from, large});

    f.start();
    QTRY_COMPARE_WITH_TIMEOUT(f.refresh_count, 1, 10000);
    QCOMPARE(f.access().indexedIds(), size_t(506));

    int refreshes = 1;
    const auto refresh = [&](const poe::StashTab &tab) {
        f.worker->Update(TabSelection::Selected, {ItemLocation(tab)});
        f.deliverStashList({asListed(scene.from), asListed(large)});
        f.deliverStash(tab.id, tab);
        QCOMPARE(f.refresh_count, ++refreshes);
    };

    // The first reply may find the index full, and make room once.
    refresh(large);
    const size_t buckets = f.access().indexBuckets();
    for (int round = 0; round < 3; ++round) {
        refresh(scene.from);
        QCOMPARE(f.access().indexBuckets(), buckets);
        refresh(large);
        QCOMPARE(f.access().indexBuckets(), buckets);
    }
    QCOMPARE(f.access().indexedIds(), size_t(506));
    QCOMPARE(indexFault(f.access()), QString());
}

ACQ_TEST_GUILESS_MAIN(WorkerUpdateTest)

#include "tst_workerupdate.moc"
