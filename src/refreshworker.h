// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2014 Ilya Zhuravlev
// Decisions: M2

#pragma once

#include <QCoroTask>

#include <QObject>
#include <QString>
#include <QStringList>

#include <concepts>
#include <coroutine>
#include <expected>
#include <functional>
#include <memory>
#include <set>
#include <stop_token>
#include <type_traits>
#include <variant>
#include <vector>

#include "cacheload.h"
#include "fetchsourcekey.h"
#include "item.h"
#include "poe/types/character.h"
#include "poe/types/stashtab.h"
#include "ratelimit/fetcherror.h"
#include "refreshoutcome.h"
#include "sessionidentity.h"
#include "sourceexclusiveitems.h"
#include "util/programstate.h"

class AppSettings;
class BuyoutManager;
class GameData;
class ItemLocation;
class PoeApiClient;

// What a content fetch asks the API for. The worker names the resource; the
// facade builds the request, and the worker holds no request or reply
// (network-redesign D7; the worker_network_boundary test).
struct StashFetch
{
    QString stash_id;
    QString substash_id;
};

struct CharacterFetch
{
    QString name;
};

// One entry in a content batch: what to fetch and where its items belong. A
// batch is a plain local vector built inside the handler that discovered it
// (the stash list, the character list, or a parent reply's children) and
// launched all at once by LaunchContent — there is no persistent worker queue
// (F56).
struct ItemsRequest
{
    std::variant<StashFetch, CharacterFetch> what;
    ItemLocation location;
};

// Read-only observation of the deferred task sweep. Injected by the worker
// suite; null in production. The worker only ever writes to it: it observes the
// sweeps and never drives them.
struct WorkerSweepObserver
{
    int scheduled = 0;     // ScheduleSweep() actually queued a sweep (coalesced)
    int executed = 0;      // SweepTasks() ran
    int destroyed = 0;     // ready handles erased, summed across every sweep
    size_t live_after = 0; // per-fetch handles still held after the last sweep
};

// Runs the refreshes, one at a time: chooses what an update reads, fetches it
// through the API facade, and publishes each tab and character as it arrives.
// It runs on the main thread; its waits are coroutines, not a thread.
class RefreshWorker : public QObject
{
    Q_OBJECT
public:
    // What an update reads; TabsOnly is the tab lists without their items.
    enum class TabSelection { All, Checked, Selected, TabsOnly };
    Q_ENUM(TabSelection)

    // `identity` is who the session runs as, decided at login (#299). The
    // settings are read only for the per-reply child-fetching choices.
    explicit RefreshWorker(AppSettings &settings,
                           const SessionIdentity &identity,
                           BuyoutManager &buyout_manager,
                           PoeApiClient &api,
                           QObject *parent = nullptr);
    ~RefreshWorker() override;

    void updateRequest(TabSelection type, const std::vector<ItemLocation> &locations);

    // The single test-only seam into the worker. Only forward-declared here and
    // DEFINED in a test-only header (tests/workertestaccess.h), so production
    // code cannot reach it, and the worker's public API carries no *ForTest /
    // Set* methods.
    friend class WorkerTestAccess;

    // The proof that a reply may take effect (F28): its update is live and
    // its turn has come. ProcessIfLive makes one for the time its handler
    // runs, and nothing else can. Whatever acts on a reply takes it, so code
    // that has not passed that check cannot call any of it, and cannot
    // persist a reply (F62). It says the check was passed, not that the check
    // asks the right token: the tests hold that. The name is public so that
    // a signature can say it.
    class LiveReply;

    // Start from the cached tabs and items (#294): the worker leaves
    // Initializing, publishes them as the initial snapshot, and runs a
    // refresh the user asked for while it was loading. Called once, on the
    // main thread (StartCacheLoad posts it there). Every item the worker
    // builds from then on is built from `game_data` (#296).
    void seed(std::shared_ptr<const GameData> game_data, CachedItems cached);

    // An update is under way, its last signals (RefreshFinished) included,
    // so Update() would refuse another. For the local control (#930): its
    // `status` says so, and its `refresh` asks before it calls the window.
    // Nothing of the refresh decides by it.
    bool isRefreshing() const { return isUpdating() || isDeliveringTerminal(); }

    // The worker has left Initializing: what was stored is published (Seed).
    // For the local control too (#930): its `status` says so, because until
    // then it has no place and no item to answer.
    bool isInitialized() const { return m_state != WorkerState::Initializing; }

signals:
    void itemsRefreshed(const Items &items,
                        const std::vector<ItemLocation> &tabs,
                        bool initial_refresh);
    void statusUpdate(ProgramState state, const QString &status);
    // Why a refresh the user asked for (Update) was refused or queued.
    // Never emitted for the timer's AutoUpdate (#279).
    void notifyUser(const QString &message);

    // Presentation-lane delta signals (items-pipeline M2, D3). Both carry
    // pipeline-native payloads only — never wire bytes or poe::* objects,
    // which belong to the persistence lane below (D1); the lanes never share
    // payload types.
    //
    // TabRefreshed: the complete replacement for one fetch source — the exact
    // Item objects just parsed and appended, sharing their shared_ptrs.
    // Consumers apply it strictly by FetchSourceKey
    // {location.type(), location.fetch_id()}, never by location equality
    // (which deliberately ignores fetch_id). An empty items means an emptied
    // fetch source, never a deletion — tab deletion stays snapshot-boundary
    // (D6). Emitted immediately after the atomic replace and before the
    // counter increment, so every delta precedes its update's terminal event.
    //
    // A reply that brings an item another source still holds takes it from
    // that source (D6 as amended, #653). That source was not fetched, and it
    // gets a delta all the same, before the reply's own: what it holds
    // without the item, the same Item objects as before. So a delta says
    // what a source holds now, not that the source was fetched.
    void tabRefreshed(const ItemLocation &location, const Items &items);
    // ChildrenReconciled: one aggregate child reconciliation per top-level
    // stash reply (fetch_id == id — the same condition as the worker's own
    // ghost erase, NOT the Map/Unique-only condition that gates the
    // persistence-lane stashChildrenReplaced). `expected` is authoritative:
    // the reply's own fetch source plus every child it lists, whether or not
    // the settings have it fetched (#741).
    // Consumers erase items under the parent's stable id whose key is not in
    // the set, against their OWN baseline, which can differ from the worker's
    // memory after a failed update (D3).
    void childrenReconciled(const ItemLocation &parent, const std::vector<FetchSourceKey> &expected);

    // An update was accepted: once for each, before anything of it is
    // fetched, and so before its RefreshFinished, which is its pair. A
    // refused Update() emits neither. The worker is Updating, so an Update()
    // made from a slot of it is refused. The window turns off what starts a
    // refresh between the two.
    void refreshStarted();

    // The typed terminal event (M2 D4): exactly once per accepted Update(),
    // from a worker that is no longer updating — FinishUpdate sends
    // CompletedRefresh after the final ItemsRefreshed; the first AbortUpdate
    // sends FailedRefresh with the update's first terminal error. Update()
    // during this fan-out is refused: an observer that chains a restart queues
    // it.
    void refreshFinished(const RefreshOutcome &outcome);

    void characterListReceived(const std::vector<poe::Character> &characters, const QString &realm);
    // The per-fetch persistence signals carry the reply's exact wire bytes
    // alongside the parsed payload (F62). The worker never interprets the
    // bytes — it couriers one opaque blob per reply from the facade to the
    // datastore, which persists the bytes rather than a lossy
    // re-serialization of the parsed struct. Only an accepted reply is
    // persisted: ApplyAcceptedReply, which says what accepted means, is the
    // one place these two are emitted from.
    void characterReceived(const poe::Character &character,
                           const QByteArray &bytes,
                           const QString &realm);
    void stashListReceived(const std::vector<poe::StashTab> &stashes,
                           const QString &realm,
                           const QString &league);
    void stashReceived(const poe::StashTab &stash,
                       const QByteArray &bytes,
                       const QString &realm,
                       const QString &league);

    // Authoritative-list signals (F53): emitted only for a fresh top-level
    // list (never for ProcessTab's folder-children re-emits of
    // stashListReceived, which are partial and must not drive deletion) so
    // the datastore can drop rows the server no longer lists.
    void stashListReplaced(const std::vector<poe::StashTab> &stashes,
                           const QString &realm,
                           const QString &league);
    void characterListReplaced(const std::vector<poe::Character> &characters, const QString &realm);
    // Emitted when a parent stash reply arrives (F53): the reply is
    // authoritative for the parent's children, so the datastore can drop
    // child rows it no longer lists. child_ids names every child the reply
    // lists, whether or not the settings have it fetched (#741).
    void stashChildrenReplaced(const QString &parent_id,
                               const QStringList &child_ids,
                               const QString &realm,
                               const QString &league);

public:
    void update(TabSelection type, const std::vector<ItemLocation> &tab_names = {});
    // The auto-refresh timer's entry: refresh the checked tabs if the worker
    // is idle; otherwise do nothing. It never queues and never notifies, so a
    // tick during an update or the cache load cannot open a dialog or replace
    // a refresh the user queued (#279).
    void autoUpdate();

private:
    // Every handler takes one already-classified result: the transport check,
    // the status check and the parse are made below the facade, so a failure of
    // any kind arrives as the same unexpected value.
    template<typename T>
    using Result = std::expected<T, RateLimit::FetchError>;

    // The one way a reply reaches its handler: a handler takes a LiveReply,
    // and only this makes one. Every
    // per-fetch coroutine calls it when its reply's turn has come (ReplyTurn),
    // with the token its fetch was launched with and the handler for its
    // reply. It does three things, so that no handler has to:
    //
    //   - A reply whose update is over is discarded: the token is the
    //     update's identity, stopped when the update ends, however it ended.
    //   - While the handler runs, the worker knows it (isHandlingReply), and
    //     a reply that arrives then waits (ReplyTurn): a reply is handled
    //     alone (network-redesign D6).
    //   - When the handler has returned, the completion check runs
    //     (CheckUpdateFinished). A handler counts its reply before it counts
    //     what the reply discovered, so the counts mean what they say only
    //     between handlers (F27), and that is when the check is made.
    //
    // The handler runs on the completing stack, still inside the coroutine's
    // catch-all, and so does the completion that follows it: a throw from
    // either flows to the per-fetch terminal abort.
    template<typename Handler>
    void processIfLive(const std::stop_token &token, Handler &&handler);

    // A fetch's wait for its reply's turn (network-redesign D6): the
    // awaitable every per-fetch coroutine awaits between its reply and
    // ProcessIfLive. While no reply is being handled it does not suspend,
    // and a fetch whose update is over never does: its reply is discarded
    // as it arrives, whatever is being handled then. Otherwise the fetch is
    // suspended behind the fetches already waiting, and
    // HandleRepliesThatWaited resumes it when its turn has come. Nothing of
    // the reply is looked at until then, not whether it is a value or a
    // failure. The token is the update's and not the reply's: it is asked
    // here, after the fetch's own await, and again by ProcessIfLive after
    // the wait, during which the update can end (F28).
    //
    // The object lives in the fetch's frame for as long as the fetch waits,
    // so the fetches that wait are a list through these objects: waiting
    // allocates nothing and cannot fail.
    class ReplyTurn
    {
    public:
        ReplyTurn(RefreshWorker &worker, const std::stop_token &token)
            : m_worker(worker)
            , m_token(token)
        {}
        Q_DISABLE_COPY_MOVE(ReplyTurn)

        bool await_ready() const noexcept
        {
            return m_token.stop_requested() || !m_worker.isHandlingReply();
        }
        void await_suspend(std::coroutine_handle<> fetch) noexcept;
        void await_resume() const noexcept {}

        // The fetch that waits, and the one that arrived next after it.
        std::coroutine_handle<> fetch() const { return m_fetch; }
        ReplyTurn *behind() const { return m_behind; }

    private:
        RefreshWorker &m_worker;
        const std::stop_token &m_token;
        std::coroutine_handle<> m_fetch;
        ReplyTurn *m_behind{nullptr};
    };

    // Gives the replies that waited their turn, the one that has waited
    // longest first, until none waits. Every per-fetch coroutine calls it as
    // its last act, after its catch-all: by then its own reply is handled or
    // discarded, and an update its handler's throw ended is over. Each reply
    // is taken as a fetch that resumes now: handled if its update is live,
    // discarded if not, and what arrives while it is handled goes behind
    // those already waiting. It gives no turn while a reply is being
    // handled, which is when a fetch whose update is over comes here.
    void handleRepliesThatWaited();

    void onStashListReceived(const LiveReply &live, const Result<poe::StashListWrapper> &result);
    void onStashReceived(const LiveReply &live,
                         const Result<poe::StashPayload> &result,
                         const ItemLocation &location);
    void onCharacterListReceived(const LiveReply &live,
                                 const Result<poe::CharacterListWrapper> &result);
    void onCharacterReceived(const LiveReply &live,
                             const Result<poe::CharacterPayload> &result,
                             const ItemLocation &location);
    // The one way a content reply takes effect, and what "accepted" means
    // (F62). A reply is accepted when the update it belongs to is still live
    // (the post-await gate, ProcessIfLive), it arrived as a value and not an
    // error, and its items have been built. The three are its arguments:
    // `live` is the gate's, and a reply cannot be persisted before its items
    // exist, because this call cannot be written without them. Then, in this
    // order,
    // the reply is persisted (PersistReply), it replaces its fetch source
    // atomically, and the presentation delta goes out (TabRefreshed): the
    // persistence lane before the replace and the presentation lane after it
    // (M2 D3). What the handler built is what the worker keeps of the reply,
    // which for a folder is nothing (folder-tree D12); the reply is persisted
    // whole either way.
    //
    // This is also where an item is taken from a source it has left (D6 as
    // amended, #653): one of `items` that another source still holds leaves
    // that source in the same step as the replace, and that source's delta
    // goes out before the reply's own. Nothing else takes an item from a
    // source, so a reply that is not accepted moves nothing: one discarded
    // at the gate, an error, or one whose items could not be built.
    template<typename Payload>
    void applyAcceptedReply(const LiveReply &live,
                            const Payload &reply,
                            const ItemLocation &location,
                            const Items &items);
    // The location a delta carries for a source that lost items to another
    // source's reply: the tab as the worker lists it now, keyed for the
    // source.
    ItemLocation anchorOf(const SourceExclusiveItems::Loser &loser) const;
    // The persistence signal of a content reply: stashReceived or
    // characterReceived, with the reply's bytes untouched. Only
    // ApplyAcceptedReply calls these.
    void persistReply(const LiveReply &live, const poe::StashPayload &reply);
    void persistReply(const LiveReply &live, const poe::CharacterPayload &reply);

    // What the worker is doing. One field says all of it:
    //
    //   Initializing       -> Idle                Seed
    //   Idle               -> Updating            Update(), when it is accepted
    //   Updating           -> DeliveringTerminal  DeliverTerminal, as it starts
    //   DeliveringTerminal -> Idle                DeliverTerminal, as it ends
    //
    // An update starts only from Idle. No reply is being handled then, and
    // none waits (m_handling_reply).
    //
    // DeliveringTerminal covers an update's last signals (M2 D4): a failed
    // update's "Update failed" status, and RefreshFinished. The update is over, so the worker is not Updating, and
    // AbortUpdate and CheckUpdateFinished find it already terminal; but an
    // Update() or AutoUpdate() an observer makes from a slot of those signals
    // is refused.
    enum class WorkerState { Initializing, Idle, Updating, DeliveringTerminal };

    bool isUpdating() const { return m_state == WorkerState::Updating; }
    bool isDeliveringTerminal() const { return m_state == WorkerState::DeliveringTerminal; }
    // A reply's handler is running (ProcessIfLive), slots of its signals
    // included. No other reply is handled then (ReplyTurn).
    bool isHandlingReply() const { return m_handling_reply; }
    void rebaseItemLocations(ItemLocationType type);
    void submitStashListRequest();
    void submitCharacterListRequest();
    // Launch a whole content batch at once (network-redesign D6, F56): no worker-side pacing, no
    // one-at-a-time submission. The batch is a local vector the caller built —
    // one policy lane's worth of fetches (a list's content, or a parent reply's
    // discovered children) in source traversal order. The whole batch's needed
    // counters are tallied before its first launch. Only a reply's handler
    // calls this (`live`), so a fetch of the batch that is ready at once, or
    // fails fast, is handled when that handler has returned (ReplyTurn), and
    // not inside the launch loop.
    void launchContent(const LiveReply &live, std::vector<ItemsRequest> batch);

    // Launches the update's required list(s) and returns; it awaits nothing, so
    // it is an ordinary method and not a coroutine (network-redesign D6). From
    // there each list handler launches its own complete content batch
    // (character content is never held behind the stash list), and the update
    // completes when the counters agree. The whole body is in a catch-all, so a
    // throw here aborts the update and does not reach the caller. The
    // m_need_*_list and m_has_*_list flags tell a required list that was empty
    // from one that has not arrived yet, which the counters cannot.
    void runUpdate();

    // The fetches (network-redesign D6). Each awaits one reply, then the
    // reply's turn (ReplyTurn), and hands it to its handler through
    // ProcessIfLive, which discards the reply of an update that is over.
    //
    // Nothing awaits these tasks, so an exception that escaped one would be
    // lost and the update would never end. A fetch that throws becomes an
    // Internal failure for its handler, and a handler that throws aborts the
    // update. Every handle is kept in m_fetch_tasks.
    //
    // One coroutine serves every kind of reply. `ask` makes the facade call
    // with the fetch's token, and `handle` is the reply's handler, called as
    // handle(live, result). Both are copied into the frame and outlive the
    // function that launched the fetch, so they capture by value: a
    // reference would dangle, and no compiler refuses it.
    template<typename Reply, typename Ask, typename Handle>
    QCoro::Task<> fetchReply(std::stop_token token, Ask ask, Handle handle);

    // The one place a fetch is launched. The update's token is taken here,
    // for the facade call and the gate alike (network-redesign D2), and the
    // task is kept in m_fetch_tasks (network-redesign D6).
    template<typename Reply, typename Ask, typename Handle>
    void launchFetch(Ask ask, Handle handle);

    // The single, idempotent terminal transition for a failed update: every
    // failure — a list/content error, an exceptional future, or a throw in
    // orchestration or a handler — routes here. Through DeliverTerminal it
    // stops the update's token, shows the first error on the status line, and
    // returns the worker to Idle immediately, abandoning in-flight siblings as
    // stopped stragglers. It is deliberately INDEPENDENT of the completion
    // counters: success reconciles them in CheckUpdateFinished(), and a failure
    // never rewrites them, because that would move the reported progress
    // backward.
    void abortUpdate();

    // Send the update's last signals (M2 D4), for FinishUpdate and for the
    // first AbortUpdate: a failed update's "Update failed" status, then
    // RefreshFinished. This is the one place the worker enters
    // DeliveringTerminal and the one place it leaves it: a scope guard returns
    // it to Idle when those signals end, however they end, so a slot that
    // throws cannot leave the worker refusing every later update. A terminal
    // event that a throw cut short is not sent again. It is also where the
    // update's token is stopped (network-redesign D6), before those signals:
    // every update ends here, so none ends with its token live.
    void deliverTerminal(const RefreshOutcome &outcome);

    // First-failure stop for the value-level failure branches: record the
    // update's first terminal error (D4 — BEFORE the throwable test fault
    // hook, so the stopped-but-still-active window already carries it),
    // stop the update token, then fire the hook (a no-op in production) at
    // the point after stopping the token but before the handler finishes
    // its failure bookkeeping and its direct AbortUpdate() — the window in
    // which the update is stopped but still active, which the catch-alls
    // must still recognize as theirs to abort.
    void stopUpdateForFailure(const RateLimit::FetchError &error);

    // Store the update's first terminal error; later failures and settling
    // stragglers never overwrite it (D4). The catch-alls use this directly
    // with an Internal-kind error.
    void recordFirstError(const RateLimit::FetchError &error);

    // Invoke the test fault hook once if armed (test-only; may throw — that is
    // the point). See SetFaultHook.
    void fireFaultHook();

    // Invoke the item-build fault hook once if armed (test-only; may throw).
    // It stands for a build that fails at its very end: OnStashReceived and
    // OnCharacterReceived call it once the reply's items exist, immediately
    // before ApplyAcceptedReply. That is the last point at which the build
    // can fail, so a test that arms it fails if anything earlier in the
    // handler, before, inside or after the build, has saved the reply.
    void fireItemBuildFaultHook();

    // Queue a deferred, coalesced reclaim of completed per-fetch handles. Runs
    // outside any completing coroutine (network-redesign D6): the completion
    // that finalizes the update must not destroy the frame it is running in.
    // Only ready (finished) handles are destroyed: destroying a suspended
    // straggler's handle would detach it, not stop it.
    void scheduleSweep();
    void sweepTasks();

    void sendStatusUpdate();
    // Completes the update if nothing more of it is owed: every required
    // list is in, and every fetch launched has been counted back. No handler
    // calls it: ProcessIfLive does, when a handler has returned, and
    // RunUpdate once the lists are launched. So it is never made while a
    // reply is being handled.
    void checkUpdateFinished();
    void finishUpdate();

    void processTab(const poe::StashTab &tab, std::vector<ItemsRequest> &batch);

    AppSettings &m_settings;
    BuyoutManager &m_buyout_manager;
    PoeApiClient &m_api;

    const SessionIdentity m_identity;

    // The game data the refresh builds items from (#296), given by Seed:
    // null exactly while the worker is Initializing, and an update cannot
    // start before then.
    std::shared_ptr<const GameData> m_game_data;

    std::vector<ItemLocation> m_tabs;

    // Source-keyed item storage (D3): the per-reply replace and the
    // reconcile/list erases are bucket operations, never O(all-items) passes.
    // Whole-collection reads (ItemsRefreshed emits, rebasing, the finish sort)
    // go through Flat()/buckets() at snapshot boundaries only. The store holds
    // an item in one source (D6 as amended, #653): it owns the index from item
    // id to source, and nothing changes the items but through it.
    SourceExclusiveItems m_items;

    size_t m_stashes_needed{0};
    size_t m_stashes_received{0};

    size_t m_characters_needed{0};
    size_t m_characters_received{0};

    std::set<QString> m_tab_id_index;

    WorkerState m_state{WorkerState::Initializing};

    // Reply handling: a reply is handled alone (network-redesign D6). One
    // flag says whether a handler is running, and only ProcessIfLive changes
    // it:
    //
    //   not handling -> handling      a fetch resumes, or has its turn, with
    //                                 its update live: its handler runs
    //   not handling -> not handling  the same with its update over: the
    //                                 reply is discarded
    //   handling     -> handling      another fetch resumes: with its
    //                                 update live it waits (ReplyTurn), and
    //                                 with its update over its reply is
    //                                 discarded
    //   handling     -> not handling  the handler returns or throws; the
    //                                 completion check is made, or the
    //                                 throw's abort, and then the replies
    //                                 that waited have their turn
    //                                 (HandleRepliesThatWaited)
    //
    // An update ends while its reply is being handled in one way only: that
    // reply is its first failure, and the handler delivers the terminal
    // event as its last act. So a handler runs under an update that is
    // Updating, or DeliveringTerminal for its own failure, never Idle: what
    // is refused or left undone for those states needs no question about
    // reply handling (Update, CheckUpdateFinished, SendStatusUpdate,
    // LaunchContent).
    bool m_handling_reply{false};

    // The fetches whose replies wait their turn, from the one that has
    // waited longest to the one that arrived last (ReplyTurn). Replies wait
    // only while one is being handled, and all of them have had their turn
    // before the fetch that was being handled returns to the event loop: so
    // none waits when the event loop has stopped, which is when the worker
    // is destroyed.
    ReplyTurn *m_longest_waiting{nullptr};
    ReplyTurn *m_latest_waiting{nullptr};

    // HandleRepliesThatWaited is giving the replies that waited their turn.
    // A fetch it resumes calls it again as its own last act, and that call
    // returns at once: the turns are one loop, however many replies wait,
    // and not a call inside a call for each.
    bool m_giving_turns{false};

    bool m_updateRequest{false};
    TabSelection m_type;
    std::vector<ItemLocation> m_locations;

    // The update's first terminal error (D4), reset at the next accepted
    // update; AbortUpdate emits it in FailedRefresh. The flag distinguishes
    // "no error recorded" without an optional's overhead in the hot path.
    RateLimit::FetchError m_first_error;
    bool m_first_error_set{false};

    // Deterministic per-source skips (D5), recorded by OnStashReceived and
    // OnCharacterReceived; FinishUpdate emits them in CompletedRefresh.
    // Reset at the next accepted update.
    std::vector<SkippedSource> m_skipped_sources;

    // The current update's content selection: refresh everything
    // (All/TabsOnly), or only the tabs/characters whose ids are listed. A
    // partial refresh fetches strictly its selection; a newly discovered
    // tab is listed but not fetched until a full refresh or a selection
    // reaches it (F55, revised).
    bool m_update_all;
    std::set<QString> m_tabs_to_update;

    bool m_need_stash_list;
    bool m_need_character_list;

    bool m_has_stash_list;
    bool m_has_character_list;

    bool m_update_tab_contents;

    // One stop_source per update (network-redesign D2): every facade call in
    // the update takes its token, which is the update's identity
    // (ProcessIfLive). The token is stopped when the update is over, however it
    // ended: DeliverTerminal stops it for every update, and a first failure
    // stops it sooner, at once (StopUpdateForFailure). Reset to a fresh source
    // at the start of each Update(), so the next update's calls carry a
    // distinct, unstopped token.
    std::stop_source m_stop_source;

    // Read-only sweep observation; null in production.
    WorkerSweepObserver *m_sweep_observer{nullptr};

    // Test-only one-shot fault injection; null in production.
    std::function<void()> m_fault_hook;

    // Test-only one-shot fault at the very end of the build of a content
    // reply's items (FireItemBuildFaultHook); null in production. It is armed
    // apart from m_fault_hook, which fires at the next site reached: every
    // content reply that arrives as a value passes this point, so a test
    // that arms m_fault_hook for a later site would lose it here.
    std::function<void()> m_item_build_fault_hook;

    // Set while a deferred sweep is already queued, so many completions in one
    // turn coalesce into a single SweepTasks() run.
    bool m_sweep_scheduled{false};

    // Owned per-fetch coroutine handles (network-redesign D6), each held until
    // the deferred sweep after it completes. Declared LAST so they destruct
    // FIRST: at worker destruction a suspended frame is detached, and it must
    // be released before any member its frame could still observe.
    std::vector<QCoro::Task<>> m_fetch_tasks;
};

// Not copied and not moved: the one object is a local of ProcessIfLive, and a
// handler has a reference to it. Two things stay conventions: a pointer to it
// carried out of the handler, and worker state touched after an await through
// a function that asks for no LiveReply.
class RefreshWorker::LiveReply
{
public:
    LiveReply(const LiveReply &) = delete;
    LiveReply &operator=(const LiveReply &) = delete;

private:
    LiveReply() = default;
    template<typename Handler>
    friend void RefreshWorker::processIfLive(const std::stop_token &token, Handler &&handler);
};

// A function that takes a LiveReply cannot be a coroutine (F28): it would
// keep the reference across an await, when the check it stands for is over.
// Its promise type is a type with no definition, whose name is the message.
struct NoCoroutineTakesALiveReply;

template<typename Returned, typename... Args>
    requires(std::same_as<std::remove_cvref_t<Args>, RefreshWorker::LiveReply> || ...)
struct std::coroutine_traits<Returned, Args...>
{
    using promise_type = NoCoroutineTakesALiveReply;
};

using TabSelection = RefreshWorker::TabSelection;
