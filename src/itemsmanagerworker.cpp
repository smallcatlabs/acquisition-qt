// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2014 Ilya Zhuravlev
// Decisions: network-redesign

#include "itemsmanagerworker.h"

#include <QCoroFuture>

#include <QScopeGuard>
#include <QSettings>

#include <algorithm>
#include <unordered_map>
#include <utility>

#include "buyoutmanager.h"
#include "gamedata.h"
#include "itemlocation.h"
#include "itemsfromwire.h"
#include "poe/poeapiclient.h"
#include "poe/realm.h"
#include "poe/types/character.h"
#include "poe/types/item.h"
#include "poe/types/stashtab.h"
#include "util/json_readers.h"
#include "util/spdlog_qt.h" // IWYU pragma: keep
#include "util/util.h"

namespace {

    // The Internal FetchError a per-fetch task's catch-all synthesizes from an
    // exceptional future (R5-1): it routes an unexpected throw through the same
    // failure branch a value-level failure takes, so the update aborts cleanly
    // instead of wedging on a completion that never counts.
    RateLimit::FetchError MakeInternalError(const QString &message)
    {
        RateLimit::FetchError error;
        error.kind = RateLimit::FetchError::Kind::Internal;
        error.message = message;
        return error;
    }

    // Folder-tree D12: a tab listed under a folder's `children` should name
    // that folder as its own `folder`. A mismatch is logged, as an API-change
    // tripwire; no fallback is applied.
    void WarnMisfiledFolderChildren(const poe::StashTab &folder)
    {
        if ((folder.type != "Folder") || !folder.children) {
            return;
        }
        for (const auto &child : *folder.children) {
            if (!child.folder) {
                spdlog::warn("Folder '{}' ({}) lists tab '{}' ({}) whose folder id is missing",
                             folder.name,
                             folder.id,
                             child.name,
                             child.id);
            } else if (*child.folder != folder.id) {
                spdlog::warn("Folder '{}' ({}) lists tab '{}' ({}) whose folder id names "
                             "another folder ({})",
                             folder.name,
                             folder.id,
                             child.name,
                             child.id,
                             *child.folder);
            }
        }
    }

} // namespace

ItemsManagerWorker::ItemsManagerWorker(QSettings &settings,
                                       const SessionIdentity &identity,
                                       BuyoutManager &buyout_manager,
                                       PoeApiClient &api,
                                       QObject *parent)
    : QObject(parent)
    , m_settings(settings)
    , m_buyout_manager(buyout_manager)
    , m_api(api)
    , m_identity(identity)
    , m_type(TabSelection::Checked)
    , m_update_all(false)
    , m_need_stash_list(false)
    , m_need_character_list(false)
    , m_has_stash_list(false)
    , m_has_character_list(false)
    , m_update_tab_contents(true)
{
    spdlog::trace("ItemsManagerWorker::ItemsManagerWorker() entered");
    spdlog::trace("ItemsManagerWorker: league = {}", m_identity.league());
    spdlog::trace("ItemsManagerWorker: account = {}", m_identity.account());
}

ItemsManagerWorker::~ItemsManagerWorker() = default;

// The single post-await identity gate (IR2/W-IDENTITY), and the one place a
// reply handler runs. Every per-fetch coroutine routes its handler through
// this ONE helper after its last co_await, the wait for its reply's turn, so
// there is one gate to get right — not four independent copies — and the
// W-IDENTITY mutation proof (bypassing the token check here) regression-covers
// all four fetch kinds at once. The update token is the update's identity,
// stopped when the update is over, however it ended: a fetch that resumes
// afterwards, or whose turn comes afterwards, carries that stopped token, so
// its result is discarded rather than applied to whatever update is now
// active.
//
// A reply is handled alone (D6). A handler counts its reply as received,
// emits, and only then counts and launches what the reply discovered. A reply
// handled in the middle of that found the counts in agreement and completed
// the update with the children unlaunched (F27), or failed and ended the
// update under the handler. There are two ways a reply arrives there: in a
// slot of one of those signals that runs the event loop, and as the reply,
// ready at once, of a fetch the handler itself launched. Either way it waits
// (ReplyTurn), so no handler runs inside another.
//
// The completion check is made here and by no handler, when the handler has
// returned: the counts mean what they say between handlers.
template<typename Handler>
void ItemsManagerWorker::ProcessIfLive(const std::stop_token &token, Handler &&handler)
{
    if (token.stop_requested()) {
        return;
    }
    {
        Q_ASSERT(!m_handling_reply);
        m_handling_reply = true;
        const auto returned = qScopeGuard([this]() noexcept { m_handling_reply = false; });
        std::forward<Handler>(handler)();
    }
    CheckUpdateFinished();
}

void ItemsManagerWorker::ReplyTurn::await_suspend(std::coroutine_handle<> fetch) noexcept
{
    m_fetch = fetch;
    if (m_worker.m_latest_waiting) {
        m_worker.m_latest_waiting->m_behind = this;
    } else {
        m_worker.m_longest_waiting = this;
    }
    m_worker.m_latest_waiting = this;
}

void ItemsManagerWorker::HandleRepliesThatWaited()
{
    if (m_giving_turns) {
        return;
    }
    m_giving_turns = true;
    const auto given = qScopeGuard([this]() noexcept { m_giving_turns = false; });
    // Never under a handler: a reply waits because one is running. A fetch
    // whose update is over does not wait, and so comes here under whatever
    // handler is running when its reply is discarded. The fetch whose handler
    // that is comes here when it has returned.
    while (m_longest_waiting && !m_handling_reply) {
        // Off the list before it is resumed: the fetch resumes into its own
        // frame, where this ReplyTurn lives, and is finished when resume()
        // returns. It has no await after this one.
        const std::coroutine_handle<> fetch = m_longest_waiting->fetch();
        m_longest_waiting = m_longest_waiting->behind();
        if (!m_longest_waiting) {
            m_latest_waiting = nullptr;
        }
        fetch.resume();
    }
}

void ItemsManagerWorker::UpdateRequest(TabSelection type, const std::vector<ItemLocation> &locations)
{
    spdlog::trace("ItemsManagerWorker::UpdateRequest() entered");
    m_updateRequest = true;
    m_type = type;
    m_locations = locations;
}

void ItemsManagerWorker::Seed(std::shared_ptr<const GameData> game_data, CachedItems cached)
{
    if (m_state != WorkerState::Initializing) {
        spdlog::error("ItemsManagerWorker: ignoring a second cache load");
        return;
    }
    Q_ASSERT(game_data);
    m_game_data = std::move(game_data);
    m_tabs = std::move(cached.tabs);
    // The stored replies are as the game sent them (F62), so the reply of a
    // source an item has left still holds it. The worker starts with the
    // item once, in the source whose reply was fetched later (M2 D6 as
    // amended, #653).
    const auto left_out = m_items.ResetTo(std::move(cached.items), cached.fetched_at);
    if (left_out.items > 0) {
        spdlog::info("ItemsManagerWorker: left out {} stored items that another stored reply "
                     "also holds; each is kept where the reply fetched later has it",
                     left_out.items);
    }
    if (left_out.undecided > 0) {
        spdlog::warn("ItemsManagerWorker: for {} of them the two stored replies do not say "
                     "which was fetched later; each is kept in the first of its two sources "
                     "until either is refreshed",
                     left_out.undecided);
    }
    m_tab_id_index = std::move(cached.tab_id_index);
    m_state = WorkerState::Idle;
    emit StatusUpdate(ProgramState::Ready,
                      (cached.status == CachedItems::Status::Complete)
                          ? QString("Parsed %1 items from %2 tabs")
                                .arg(QString::number(m_items.size()), QString::number(m_tabs.size()))
                          : QString("Could not read the cached items; see the log"));
    // let ItemManager know that the retrieval of cached items/tabs has been completed (calls ItemsManager::OnItemsRefreshed method)
    spdlog::trace("ItemsManagerWorker::Seed() emitting ItemsRefreshed signal");
    emit ItemsRefreshed(m_items.Flat(), m_tabs, true);

    if (m_updateRequest) {
        spdlog::trace("ItemsManagerWorker::Seed() triggering requested update");
        m_updateRequest = false;
        Update(m_type, m_locations);
    }
}

void ItemsManagerWorker::AutoUpdate()
{
    if (!isInitialized() || isUpdating() || isDeliveringTerminal()) {
        spdlog::debug("ItemsManagerWorker: skipping an automatic refresh because the worker is "
                      "busy");
        return;
    }
    Update(TabSelection::Checked);
}

void ItemsManagerWorker::Update(TabSelection type, const std::vector<ItemLocation> &locations)
{
    if (!isInitialized()) {
        // tell ItemsManagerWorker to run an Update() after it's finished updating mods
        UpdateRequest(type, locations);
        spdlog::debug("Update deferred until item mods parsing is complete");
        emit NotifyUser(
            "This items worker is still initializing, but an update request has been queued.");
        return;
    }

    if (isUpdating() || isDeliveringTerminal()) {
        // The DeliveringTerminal case (M2 D4/R4-4): the update is over and
        // its last signals are going out. Accepting an update there could
        // nest update N+1's signals — including its own terminal — inside
        // N's fan-out. Refused exactly as if an update were active; an
        // observer that chains a restart must queue it to the next loop turn.
        spdlog::warn("ItemsManagerWorker: update called while updating");
        emit NotifyUser("An update is already in progress.");
        return;
    }
    // Idle, so no reply is being handled and none waits: a handler runs only
    // for an update that is active, and ends one only by delivering the
    // terminal event of its own reply's failure, after which it emits
    // nothing more. A call from a slot of a handler's signal, or from an
    // event loop such a slot runs, was refused above.
    Q_ASSERT(!isHandlingReply());

    spdlog::debug("ItemsManagerWorker: updating {} tabs", type);
    if (spdlog::should_log(spdlog::level::trace)) {
        QStringList character_names;
        QStringList stash_names;
        for (const auto &location : locations) {
            switch (location.type()) {
            case ItemLocationType::CHARACTER:
                character_names.append(location.character());
                break;
            case ItemLocationType::STASH:
                stash_names.append(location.tab_label());
                break;
            }
        }
        spdlog::trace("ItemsManagerWorker: characters = {}", character_names.join(", "));
        spdlog::trace("ItemsManagerWorker: stashes = {}", stash_names.join(", "));
    }
    // Build the content selection. Nothing is culled here: tab entries are
    // reconciled against the fresh lists as they arrive, and each tab's
    // items are replaced atomically when its reply arrives, so a failed
    // update never leaves anything missing (F28).
    m_update_all = (type == TabSelection::All) || (type == TabSelection::TabsOnly);
    m_tabs_to_update.clear();
    switch (type) {
    case TabSelection::All:
        spdlog::debug("ItemsManagerWorker: updating all tabs and items.");
        break;
    case TabSelection::TabsOnly:
        spdlog::debug("ItemsManagerWorker: updating stash and character lists.");
        break;
    case TabSelection::Checked:
        // Use the buyout manager to determine which tabs are checked.
        // Folder-tree A2 (R9, folder-tree D10): a folder id is never read from the
        // stored flags; a Folder tab joins the selection — and keeps being
        // fetched — when at least one of its member tabs is in it.
        spdlog::trace("ItemsManagerWorker: updating checked tabs.");
        for (auto const &tab : m_tabs) {
            if (tab.IsValid() && !tab.IsFolder() && m_buyout_manager.GetRefreshChecked(tab)) {
                m_tabs_to_update.emplace(tab.id());
                if (!tab.folder_id().isEmpty()) {
                    m_tabs_to_update.emplace(tab.folder_id());
                }
            }
        }
        break;
    case TabSelection::Selected:
        // Use the function argument to determine which tabs were selected.
        spdlog::trace("ItemsManagerWorker::Update() updating selected tabs");
        for (auto const &tab : locations) {
            if (tab.IsValid()) {
                m_tabs_to_update.emplace(tab.id());
            }
        }
        break;
    }

    // Fetch a list only if the selection needs it: always for full updates,
    // otherwise only for the location types present in the selection.
    if (m_update_all) {
        m_need_stash_list = true;
        m_need_character_list = true;
    } else {
        spdlog::debug("Updating {} tabs.", m_tabs_to_update.size());
        m_need_stash_list = false;
        m_need_character_list = false;
        for (auto const &tab : m_tabs) {
            if (m_tabs_to_update.count(tab.id()) == 0) {
                continue;
            }
            switch (tab.type()) {
            case ItemLocationType::STASH:
                m_need_stash_list = true;
                break;
            case ItemLocationType::CHARACTER:
                m_need_character_list = true;
                break;
            }
        }
    }

    // A realm is asked only for what it is known to serve (#642): where it
    // serves no stashes the stash list is not asked for, and so no stash is,
    // since a stash is asked for only when the list names it.
    if (!poe::RealmServes(m_identity.realm(), poe::RealmService::Stashes)) {
        m_need_stash_list = false;
    }

    // An update that would fetch nothing is refused before it starts
    // (#358): no list is needed only when the selection names no listed
    // tab — every tab unchecked, or a selected tab the lists no longer
    // carry. Accepting it would run straight to a clean completed refresh,
    // which an automatic shop submission waits for. Refused like any other
    // update (M2 D4: no terminal event); the user is told on the status line,
    // for the timer as for the menu.
    if (!m_need_stash_list && !m_need_character_list) {
        // With no tab list at all (a first run, or a cache that did not
        // load), nothing can be checked or listed yet.
        const QString why = m_tabs.empty() ? "no tabs are known yet; refresh all tabs first"
                            : (type == TabSelection::Checked)
                                ? "no tab is checked for refresh"
                                : "the selected tabs are no longer listed";
        spdlog::info("ItemsManagerWorker: not refreshing: {}", why);
        emit StatusUpdate(ProgramState::Ready, "Nothing refreshed: " + why);
        return;
    }

    m_state = WorkerState::Updating;
    // A fresh stop_source per update (network-redesign D2): every facade call
    // below takes this update's token, which is stopped when the update is
    // over, however it ends (DeliverTerminal), and at once by its first
    // failure. The source of the update before, stopped the same way, is
    // dropped here, so the new update's calls carry a distinct, unstopped
    // token — which is what makes the token the update's sole identity under
    // the post-await check (W-IDENTITY).
    m_stop_source = std::stop_source{};
    m_update_tab_contents = (type != TabSelection::TabsOnly);

    // The terminal vocabulary resets at each accepted update (M2 D4): the
    // first-error slot and the deterministic skip list belong to this
    // update alone.
    m_first_error = RateLimit::FetchError{};
    m_first_error_set = false;
    m_skipped_sources.clear();

    // Reset the completion counters here, once per update: this is their only
    // reset. Each lane's LaunchContent() accumulates into them (never resets),
    // so a fresh update must not inherit a previous one's totals.
    m_stashes_needed = 0;
    m_stashes_received = 0;
    m_characters_needed = 0;
    m_characters_received = 0;

    m_has_stash_list = false;
    m_has_character_list = false;

    // Every per-update counter and selection flag above is initialized before
    // the root orchestration launches its first fetch: a ready/fail-fast future
    // can run its continuation synchronously during launch (S1-6/IR2), so nothing
    // it touches may still be uninitialized. Run the root orchestration last.
    RunUpdate();
}

void ItemsManagerWorker::RebaseItemLocations(ItemLocationType type)
{
    // After a list reconciliation m_tabs carries fresh metadata, but
    // surviving items still embed the ItemLocation they were parsed with.
    // Rebase them so a renamed or moved tab is fresh everywhere the UI
    // reads a location (search buckets, headers, forum codes), not just in
    // the tab list. Runs at the snapshot boundary only (FinishUpdate), so
    // walking every bucket's items is permitted; rebasing never touches the
    // key fields (type, id, fetch_id), so the bucket structure stays valid.
    std::unordered_map<QString, const ItemLocation *> fresh_tabs;
    for (const auto &tab : m_tabs) {
        if (tab.type() == type) {
            fresh_tabs.emplace(tab.id(), &tab);
        }
    }
    for (const auto &[key, bucket] : m_items.buckets()) {
        if (key.type != type) {
            continue;
        }
        const auto it = fresh_tabs.find(bucket.front()->location().id());
        if (it != fresh_tabs.end()) {
            for (const auto &item : bucket) {
                item->RebaseLocation(*it->second);
            }
        }
    }
}

void ItemsManagerWorker::RunUpdate()
{
    // The root orchestration (D6, rev. 10): it launches the update's required
    // list(s) without awaiting one another and returns; the per-fetch tasks
    // self-drive from there and the completion that reconciles the counters
    // finalizes the update. This is an ordinary synchronous method, not a
    // coroutine: it never co_awaits (the fan-out is counter-driven, not a linear
    // await), so there is no asynchronous lifetime for an owned task handle to
    // manage — only the per-fetch tasks suspend and are owned in m_fetch_tasks.
    //
    // The whole body is wrapped in a catch-all (R5-1): a throw in orchestration
    // itself aborts and finalizes the update rather than unwinding into the
    // caller (ItemsManager / the UI). A plain function's try/catch does this
    // exactly as a coroutine's would, since nothing here suspends. The
    // AbortUpdate() in the catch blocks is outside the try: a throw out of it
    // reaches the caller (see the note on slots above the per-fetch tasks).
    try {
        spdlog::trace("ItemsManagerWorker: starting the update");
        // Root orchestration fault site (test-only; no-op in production).
        FireFaultHook();
        // Launch every required list without awaiting one another (D6): with
        // ordinary pending futures both are concurrently outstanding, resolving
        // F56's one-lane serialization. Each submission is made unconditionally
        // even if the first ran a ready/fail-fast handler inline that already
        // stopped the token — the second list simply carries that stopped token
        // and completes through the ordinary cancellation path. Every per-update
        // counter was initialized in Update() before this launch (IR2/S1-6).
        if (m_need_stash_list) {
            SubmitStashListRequest();
        }
        if (m_need_character_list) {
            SubmitCharacterListRequest();
        }
        CheckUpdateFinished();
    } catch (const std::exception &e) {
        spdlog::error("ItemsManagerWorker: the update orchestration threw: {}", e.what());
        RecordFirstError(
            MakeInternalError(QString("the update orchestration threw: %1").arg(e.what())));
        AbortUpdate();
    } catch (...) {
        spdlog::error("ItemsManagerWorker: the update orchestration threw an unknown exception");
        RecordFirstError(MakeInternalError("the update orchestration threw an unknown exception"));
        AbortUpdate();
    }
}

void ItemsManagerWorker::AbortUpdate()
{
    // The single, idempotent terminal transition for a failed update. Every
    // failure — a list error, a content error, an exceptional future, a throw in
    // orchestration or a handler — routes here. It is deliberately INDEPENDENT of
    // the completion counters: the first terminal failure returns the worker to
    // idle immediately (D6), abandoning in-flight siblings as stopped stragglers
    // that resolve Canceled later. It must never rewrite the counters to force
    // CheckUpdateFinished()'s success-equality — doing so drove `needed` backward
    // below `received` and made the reported progress non-monotonic (P-STATUS).
    // Success uses the counter equality in CheckUpdateFinished(); failure uses
    // this direct path, so the two never contend.
    if (m_state != WorkerState::Updating) {
        // Already terminal: a later straggler or a second failure must not emit a
        // second Ready/failure transition (P-FAILURE) or reset a live update.
        return;
    }
    // Every failure path routes an error through RecordFirstError before
    // reaching here; the fallback keeps the status line and the terminal
    // event total even if a new path ever forgets (a bug, surfaced as
    // Internal).
    const RateLimit::FetchError error = m_first_error_set
                                            ? m_first_error
                                            : MakeInternalError(
                                                  "the update failed without a recorded error");
    spdlog::debug("Update failed.");

    // The failed update's last signals (M2 D4), each exactly once: the status
    // line that names the error, then the typed terminal event. The delivery
    // takes the worker out of Updating before either, so the already-terminal
    // guard above keeps later stragglers and second failures out. It stops
    // the update's token first, which is what cancels the in-flight siblings
    // of a failure that came here without StopUpdateForFailure (a throw).
    DeliverTerminal(RefreshOutcome{FailedRefresh{error}});
}

void ItemsManagerWorker::DeliverTerminal(const RefreshOutcome &outcome)
{
    // The update is over before its last signals go out (M2 D4): no observer
    // of them sees a worker that is still Updating, and an Update() or
    // AutoUpdate() made from a slot of them is refused, so that update N+1's
    // signals cannot nest inside N's (R4-4).
    m_state = WorkerState::DeliveringTerminal;
    // Over for its fetches as well (network-redesign D6): the update's token
    // is stopped here, however the update ended, so the post-await gate
    // (ProcessIfLive) discards any fetch of it that resumes from now on. This
    // is the one place an update ends, so none ends with its token live. A
    // failed update's first failure has usually stopped the token already
    // (StopUpdateForFailure); stopping it again does nothing.
    m_stop_source.request_stop();
    // Idle again when those signals end, however they end. A slot must not
    // throw (Qt does not define what follows), but one that does cannot leave
    // the worker here, refusing every later update. What its throw cut short
    // is not sent again.
    const auto idle_again = qScopeGuard([this]() noexcept { m_state = WorkerState::Idle; });
    // Terminal delivery fault site (test-only; no-op in production). It comes
    // before both emits, so a throw here stands for a throw out of either.
    FireFaultHook();
    if (const auto *failed = std::get_if<FailedRefresh>(&outcome)) {
        // The status line names the update's first terminal error (#259). It
        // is also the user-visible notice network-redesign D4 asks for when
        // an endpoint's setup fails, since that failure arrives here as this
        // error.
        emit StatusUpdate(ProgramState::Ready,
                          "Update failed: " + RateLimit::DescribeForUser(failed->error));
    }
    emit RefreshFinished(outcome);
}

void ItemsManagerWorker::StopUpdateForFailure(const RateLimit::FetchError &error)
{
    // The error is recorded BEFORE the throwable test fault hook (M2 D4): the
    // stopped-but-still-active window the catch-alls must recognize already
    // carries the update's first terminal error.
    RecordFirstError(error);
    m_stop_source.request_stop();
    FireFaultHook();
}

void ItemsManagerWorker::RecordFirstError(const RateLimit::FetchError &error)
{
    if (!m_first_error_set) {
        m_first_error = error;
        m_first_error_set = true;
    }
}

void ItemsManagerWorker::FireFaultHook()
{
    if (m_fault_hook) {
        // One-shot: consume before invoking so a re-entrant path cannot fire it
        // again, and so it never fires on the recovery update.
        auto hook = std::move(m_fault_hook);
        m_fault_hook = nullptr;
        hook();
    }
}

void ItemsManagerWorker::SubmitStashListRequest()
{
    spdlog::trace("ItemsManagerWorker: requesting the stash list");
    m_fetch_tasks.push_back(FetchStashList(m_stop_source.get_token()));
}

void ItemsManagerWorker::SubmitCharacterListRequest()
{
    spdlog::trace("ItemsManagerWorker: requesting the character list");
    m_fetch_tasks.push_back(FetchCharacterList(m_stop_source.get_token()));
}

// Each per-fetch task wraps its ENTIRE body in a catch-all (R5-1): a throw
// from the facade future, from the OnX handler or from a nested launch must
// not escape into the unawaited task, where it would vanish silently (S1-8)
// and wedge the update on a completion that never counts. There are two
// layers:
//   * the inner try converts an exceptional facade future into an ordinary
//     Internal failure value, so it flows through the handler's failure branch.
//     Building that value allocates nothing: its message is a literal's own
//     data (QStringLiteral) and the rest of it is empty. It is built where the
//     exception is caught, which can be under another reply's handler, or in a
//     fetch whose update is over, and a throw from there would reach the
//     catch-all and end whatever update is active;
//   * the outer try contains anything the handler (or a launch it triggers)
//     throws, and calls AbortUpdate() to end the update.
// A slot is outside this promise. Qt does not define an exception that leaves
// a slot called through a signal, so a slot connected to the worker's signals
// must not throw. One that does, and unwinds into the handler, is caught like
// any other throw; but AbortUpdate() emits as well, and a throw out of the
// AbortUpdate() in the catch block leaves the task, its sweep unscheduled.
// What holds whatever a slot does is the worker's state: an update's last
// signals go out in DeliverTerminal, and when they end, however they end, the
// worker is Idle and takes the next update. A terminal event that a throw cut
// short is not sent again.
// The post-await identity gate is centralized in ProcessIfLive (see above): each
// of the four fetch coroutines routes its handler through that one helper right
// after its last co_await, so there is a single gate to protect rather than four
// copies, and one W-IDENTITY mutation regression-covers them all. A future can
// resolve an instant before request_stop(), and its consumer must not touch
// state that now belongs to a later update; the token IS the update's identity.
// Each coroutine awaits twice: the facade future, and then its reply's turn
// (ReplyTurn), which suspends it only while another reply is being handled,
// and never when its own update is over. The gate comes after both. Nothing
// of the reply is looked at in between, so a failure waits its turn like any
// reply, and stops the update when it is handled.
// Every exit through the catch-all schedules the sweep, so no completed handle
// leaks, and then gives the replies that waited their turn
// (HandleRepliesThatWaited): after the catch-all, so that an update this
// fetch's handler ended by throwing is over before the next reply is taken.
// Nothing a fetch does between its resumption and its reply's turn can throw
// (the inner try, above). So its catch-all's AbortUpdate() is reached only
// from its own reply's turn: never under another reply's handler, and never
// in a fetch whose update is over.
QCoro::Task<> ItemsManagerWorker::FetchStashList(std::stop_token token)
{
    try {
        Result<poe::StashListWrapper> result;
        try {
            // Move the payload out (S1-7): the worker is the single consumer.
            auto future = m_api.listStashes(m_identity.realm(), m_identity.league(), token);
            result = co_await qCoro(future).takeResult();
        } catch (...) {
            result = std::unexpected(
                MakeInternalError(QStringLiteral("the stash list fetch threw")));
        }
        co_await ReplyTurn{*this, token};
        ProcessIfLive(token, [&] { OnStashListReceived(result); });
    } catch (...) {
        spdlog::error("ItemsManagerWorker: a stash list continuation threw; aborting the update");
        // A handler that reached this catch ran because the token was live at the
        // post-await gate, so it belongs to the active update — even if its own
        // failure branch stopped the token before throwing. Abort it. A resumed
        // straggler is gated out above and never enters the handler, so it never
        // reaches here; and AbortUpdate() guards on WorkerState and is idempotent,
        // so an already-terminal update is left untouched. RecordFirstError is
        // first-wins, so a handler that already recorded its own error (the
        // fault-hook window) keeps it (M2 D4).
        RecordFirstError(MakeInternalError("a stash list continuation threw"));
        AbortUpdate();
    }
    ScheduleSweep();
    HandleRepliesThatWaited();
}

QCoro::Task<> ItemsManagerWorker::FetchCharacterList(std::stop_token token)
{
    try {
        Result<poe::CharacterListWrapper> result;
        try {
            auto future = m_api.listCharacters(m_identity.realm(), token);
            result = co_await qCoro(future).takeResult();
        } catch (...) {
            result = std::unexpected(
                MakeInternalError(QStringLiteral("the character list fetch threw")));
        }
        co_await ReplyTurn{*this, token};
        ProcessIfLive(token, [&] { OnCharacterListReceived(result); });
    } catch (...) {
        spdlog::error(
            "ItemsManagerWorker: a character list continuation threw; aborting the update");
        RecordFirstError(MakeInternalError("a character list continuation threw"));
        AbortUpdate();
    }
    ScheduleSweep();
    HandleRepliesThatWaited();
}

QCoro::Task<> ItemsManagerWorker::FetchStash(ItemLocation location,
                                             QString stash_id,
                                             QString substash_id,
                                             std::stop_token token)
{
    try {
        Result<poe::StashPayload> result;
        try {
            auto future = m_api.getStash(m_identity.realm(),
                                         m_identity.league(),
                                         stash_id,
                                         substash_id,
                                         token);
            result = co_await qCoro(future).takeResult();
        } catch (...) {
            result = std::unexpected(MakeInternalError(QStringLiteral("the stash fetch threw")));
        }
        co_await ReplyTurn{*this, token};
        ProcessIfLive(token, [&] { OnStashReceived(result, location); });
    } catch (...) {
        spdlog::error("ItemsManagerWorker: a stash continuation threw; aborting the update");
        RecordFirstError(MakeInternalError("a stash continuation threw"));
        AbortUpdate();
    }
    ScheduleSweep();
    HandleRepliesThatWaited();
}

QCoro::Task<> ItemsManagerWorker::FetchCharacter(ItemLocation location,
                                                 QString name,
                                                 std::stop_token token)
{
    try {
        Result<poe::CharacterPayload> result;
        try {
            auto future = m_api.getCharacter(m_identity.realm(), name, token);
            result = co_await qCoro(future).takeResult();
        } catch (...) {
            result = std::unexpected(
                MakeInternalError(QStringLiteral("the character fetch threw")));
        }
        co_await ReplyTurn{*this, token};
        ProcessIfLive(token, [&] { OnCharacterReceived(result, location); });
    } catch (...) {
        spdlog::error("ItemsManagerWorker: a character continuation threw; aborting the update");
        RecordFirstError(MakeInternalError("a character continuation threw"));
        AbortUpdate();
    }
    ScheduleSweep();
    HandleRepliesThatWaited();
}

void ItemsManagerWorker::ProcessTab(const poe::StashTab &tab, std::vector<ItemsRequest> &batch)
{
    // The modern API documents stash ids as 10 hexadecimal digits; longer
    // ids were a legacy-API artifact. Warn if one ever shows up.
    if (tab.id.size() > 10) {
        spdlog::warn("Stash tab unique id is longer than 10 characters: {}", tab.name);
    }

    ItemLocation location(tab, m_identity.realm());

    // Guard against duplicates within one list (and re-processed children).
    if (m_tab_id_index.count(location.id()) > 0) {
        return;
    }

    // Add this tab with fresh metadata (name, colour, position).
    m_tabs.push_back(location);
    m_tab_id_index.insert(location.id());

    // Fetch this tab's contents only if it is part of the update selection.
    // A newly discovered tab (not in the selection) is added to the tab list
    // above but left unfetched: a partial refresh touches only what it was
    // asked to, so new tabs wait for a full refresh or an explicit selection
    // rather than turning a partial refresh into a full one (F55, revised).
    const bool selected = m_update_all || (m_tabs_to_update.count(location.id()) > 0);
    if (m_update_tab_contents && selected) {
        batch.push_back(ItemsRequest{StashFetch{location.id(), {}}, location});
    }

    // Process any children.
    WarnMisfiledFolderChildren(tab);
    if (tab.children) {
        // These children need to be added to the database, since they weren't included
        // in the original list.
        emit stashListReceived(*tab.children, m_identity.realm(), m_identity.league());
        for (const auto &child : *tab.children) {
            ProcessTab(child, batch);
        }
    }
}

void ItemsManagerWorker::OnStashListReceived(const Result<poe::StashListWrapper> &result)
{
    spdlog::trace("ItemsManagerWorker::OnStashListReceived() entered");

    if (!result) {
        spdlog::warn("Aborting update because there was an error fetching the stash list ({}): {}",
                     RateLimit::ToString(result.error().kind),
                     result.error().message);
        // First-failure terminal (D2/D6): stop the token so any sibling launched
        // concurrently — the character list or its content — resolves Canceled,
        // then take the direct terminal path. AbortUpdate() returns the worker to
        // idle immediately without touching the progress counters, so a six-tab
        // batch reporting 0/6 does not lurch to 1/1 (P-STATUS).
        StopUpdateForFailure(result.error());
        AbortUpdate();
        return;
    }

    const auto &stashes = result->stashes;

    emit stashListReceived(stashes, m_identity.realm(), m_identity.league());
    // Only a fresh top-level list may drive datastore deletion — never the
    // partial stashListReceived re-emits ProcessTab makes for folder
    // children (F53).
    emit stashListReplaced(stashes, m_identity.realm(), m_identity.league());

    spdlog::debug("Received stash list, there are {} stash tabs", stashes.size());

    // The fresh list is authoritative for stash tabs: rebuild the stash
    // entries of m_tabs from it (fresh metadata, server-deleted tabs
    // dropped), keeping character entries untouched.
    std::vector<ItemLocation> kept_tabs;
    kept_tabs.reserve(m_tabs.size());
    for (auto const &tab : m_tabs) {
        if (tab.type() != ItemLocationType::STASH) {
            kept_tabs.push_back(tab);
        }
    }
    m_tabs = std::move(kept_tabs);
    m_tab_id_index.clear();
    for (auto const &tab : m_tabs) {
        m_tab_id_index.insert(tab.id());
    }

    // Accumulate this list's whole content batch (D6): ProcessTab appends each
    // selected tab — and, recursively, its folder children — in source
    // traversal order.
    std::vector<ItemsRequest> batch;
    for (const auto &tab : stashes) {
        // This will process tabs recursively.
        ProcessTab(tab, batch);
    }
    spdlog::debug("Requesting {} out of {} stash tabs", batch.size(), stashes.size());

    // Drop items belonging to stash tabs the server no longer lists. A
    // bucket's representative location stands for all its items (a child
    // bucket's stable id is its display parent's), so a deleted parent
    // takes its children's buckets with it — the same predicate the old
    // per-item pass applied.
    const size_t dropped = m_items.EraseSourcesIf([this](const FetchSourceKey &key,
                                                         const ItemLocation &location) {
        return (key.type == ItemLocationType::STASH) && (m_tab_id_index.count(location.id()) == 0);
    });
    if (dropped > 0) {
        spdlog::debug("ItemsManagerWorker: dropped {} items from deleted stash tabs", dropped);
    }

    m_has_stash_list = true;

    // Launch this list's complete stash content batch now (D6): it is never
    // held behind the character list, which RunUpdate already requested and
    // whose own content launches from its handler. ProcessTab accumulated the
    // batch above in source traversal order; LaunchContent launches it all at
    // once.
    LaunchContent(std::move(batch));
}

void ItemsManagerWorker::OnCharacterListReceived(const Result<poe::CharacterListWrapper> &result)
{
    spdlog::trace("ItemsManagerWorker::OnCharacterListReceived() entered");

    if (!result) {
        spdlog::warn("Aborting update because there was an error fetching the character list "
                     "({}): {}",
                     RateLimit::ToString(result.error().kind),
                     result.error().message);
        // First-failure terminal (D2/D6): stop the token so the concurrently
        // launched stash list or its content resolves Canceled, then take the
        // direct terminal path — see the stash-list branch above.
        StopUpdateForFailure(result.error());
        AbortUpdate();
        return;
    }

    const auto &characters = result->characters;

    emit characterListReceived(characters, m_identity.realm());
    // The fresh list is authoritative for the datastore too (F53).
    emit characterListReplaced(characters, m_identity.realm());

    // The fresh list is authoritative for characters: rebuild the character
    // entries of m_tabs from it, keeping stash entries untouched. This also
    // fixes the old skip-check, which compared character *names* against an
    // index keyed by character *ids* and so never matched (F48): a partial
    // update used to re-add and re-fetch every character in the league.
    std::vector<ItemLocation> kept_tabs;
    kept_tabs.reserve(m_tabs.size());
    for (auto const &tab : m_tabs) {
        if (tab.type() != ItemLocationType::CHARACTER) {
            kept_tabs.push_back(tab);
        }
    }
    m_tabs = std::move(kept_tabs);
    m_tab_id_index.clear();
    for (auto const &tab : m_tabs) {
        m_tab_id_index.insert(tab.id());
    }

    std::vector<ItemsRequest> batch;

    for (auto &character : characters) {
        const QString name = character.name;
        const QString realm = character.realm;
        const QString league = character.league.value_or("");
        if (realm != m_identity.realm()) {
            spdlog::trace("Skipping {} because this character is not in realm {}",
                          name,
                          m_identity.realm());
            continue;
        }
        if (league != m_identity.league()) {
            spdlog::trace("Skipping {} because this character is not in league {}",
                          name,
                          m_identity.league());
            continue;
        }
        ItemLocation location(character, m_identity.realm());
        if (m_tab_id_index.count(location.id()) > 0) {
            spdlog::trace("Skipping {} because it appears twice in the character list.", name);
            continue;
        }
        m_tabs.push_back(location);
        m_tab_id_index.insert(location.id());

        // Fetch this character's items only if it is part of the update
        // selection (same rule as ProcessTab): a newly discovered character
        // waits for a full refresh or an explicit selection (F55, revised).
        const bool selected = m_update_all || (m_tabs_to_update.count(location.id()) > 0);
        if (m_update_tab_contents && selected) {
            batch.push_back(ItemsRequest{CharacterFetch{name}, location});
        }
    }
    spdlog::debug("There are {} characters to update in '{}'", batch.size(), m_identity.league());

    // Drop items belonging to characters the server no longer lists.
    const size_t dropped = m_items.EraseSourcesIf(
        [this](const FetchSourceKey &key, const ItemLocation &location) {
            return (key.type == ItemLocationType::CHARACTER)
                   && (m_tab_id_index.count(location.id()) == 0);
        });
    if (dropped > 0) {
        spdlog::debug("ItemsManagerWorker: dropped {} items from deleted characters", dropped);
    }

    m_has_character_list = true;

    // Launch this list's complete character content batch now (D6): it is
    // independent of the stash lane, so it is never held behind the stash list.
    LaunchContent(std::move(batch));
}

void ItemsManagerWorker::PersistReply(const poe::StashPayload &reply)
{
    // The bytes ride along untouched (F62): the facade parsed this stash
    // from exactly this substring of the reply, and the datastore stores it.
    emit stashReceived(reply.stash, reply.bytes, m_identity.realm(), m_identity.league());
}

void ItemsManagerWorker::PersistReply(const poe::CharacterPayload &reply)
{
    // As for a stash: the character's bytes, untouched (F62).
    emit characterReceived(reply.character, reply.bytes, m_identity.realm());
}

template<typename Payload>
void ItemsManagerWorker::ApplyAcceptedReply(const Payload &reply,
                                            const ItemLocation &location,
                                            const Items &items)
{
    // Persistence lane (F62, M2 D3): the reply is accepted, so it is saved,
    // before it replaces anything.
    PersistReply(reply);

    // An item of the reply that another source still holds leaves that
    // source (M2 D6 as amended, #653): the item was moved in the game, and
    // this reply, which arrived later, says where it is. The store does that
    // and the atomic replace of whatever this request fetched last time in
    // one step: for a normal tab or a character that is its items, for a
    // child of a special tab it is just that child's share of the parent
    // location's items. Bucket swaps in the source-keyed store, O(replaced +
    // delta + what each source that loses an item holds), never a pass over
    // the collection (M2 D3, post-M2-M2).
    const SourceExclusiveItems::Replacement replacement
        = m_items.ReplaceSource(FetchSourceKey::ForLocation(location), items);
    spdlog::debug("ItemsManagerWorker: replacing {} items fetched by '{}'",
                  replacement.replaced,
                  location.fetch_id());

    // Presentation lane (M2 D3), after the replace. Each source that lost
    // items gets a delta of its own first, the items it still holds, and the
    // reply's source comes last: whoever applies the deltas in order holds
    // the item in one source at most, and rows leave and arrive with no
    // snapshot in between. No other reply is handled between these signals
    // (network-redesign D6: a reply is handled alone), and the worker's items
    // already are what the last of them will have said. A slot that throws
    // ends the update with the deltas after it unsent: the published copy is
    // behind the worker until the next final snapshot.
    for (const auto &loser : replacement.losers) {
        spdlog::debug("ItemsManagerWorker: '{}' lost items to another source's reply",
                      loser.source.fetch_id);
        emit TabRefreshed(AnchorOf(loser), m_items.SourceItems(loser.source));
        // Fault site (test-only; no-op in production): a slot of that delta
        // that throws.
        FireFaultHook();
    }
    // The exact replacement just applied for this fetch source, sharing its
    // shared_ptrs. The handler counts the reply as received once this
    // returns, so the delta comes before the counter increment.
    emit TabRefreshed(location, items);
}

ItemLocation ItemsManagerWorker::AnchorOf(const SourceExclusiveItems::Loser &loser) const
{
    // The source was not fetched, but its tab may be listed afresh by this
    // update: a delta carries the tab as the worker knows it now, as the
    // delta of a fetched source does. The items of a child of a map or
    // unique tab are under their parent's tab, and keyed by the child.
    for (const auto &tab : m_tabs) {
        if ((tab.type() == loser.source.type) && (tab.id() == loser.location.id())) {
            ItemLocation anchor = tab;
            anchor.setFetchId(loser.source.fetch_id);
            return anchor;
        }
    }
    return loser.location;
}

void ItemsManagerWorker::FireItemBuildFaultHook()
{
    if (m_item_build_fault_hook) {
        // One-shot, as FireFaultHook is: consumed before it is invoked.
        std::exchange(m_item_build_fault_hook, nullptr)();
    }
}

void ItemsManagerWorker::OnStashReceived(const Result<poe::StashPayload> &result,
                                         const ItemLocation &location)
{
    spdlog::trace("ItemsManagerWorker::OnStashReceived() entered");

    // Every failure arrives as one typed FetchError — including a 200 whose
    // reply lacked its stash sub-object, which the facade classifies as
    // Parse (F62, M2 D5): a successful payload always holds a stash.
    if (!result) {
        // M2 D5: a Parse failure on a content fetch is deterministic — retrying
        // is futile, and one bad tab must not abort an hours-long update
        // (the 3.29 flags:[] incident class). Skip and continue: record the
        // skipped source, count the fetch as received so the counter join
        // still reconciles (P-STATUS), emit NO delta — the atomic replace
        // never ran, so this source's previous items survive, in memory and
        // datastore. Everything else stays first-failure terminal.
        if (result.error().kind == RateLimit::FetchError::Kind::Parse) {
            spdlog::warn("Skipping stash '{}' because its payload failed to parse: {}",
                         location.GetHeader(),
                         result.error().message);
            m_skipped_sources.push_back(
                SkippedSource{FetchSourceKey::ForLocation(location), result.error()});
            ++m_stashes_received;
            SendStatusUpdate();
            return;
        }
        spdlog::warn("Aborting update because there was an error fetching the stash ({}): {}",
                     RateLimit::ToString(result.error().kind),
                     result.error().message);
        // First-failure terminal (D2/D6): stop the token and take the direct
        // terminal path. The progress counters are left untouched — this failed
        // fetch is not counted as received, and the batch's `needed` total is not
        // snapped down, so reported progress stays monotonic (P-STATUS).
        StopUpdateForFailure(result.error());
        AbortUpdate();
        return;
    }

    const auto &stash = result->stash;

    // Build the reply's items. Until they exist the reply is not accepted
    // and nothing of it has taken effect (ApplyAcceptedReply): a throw from
    // here ends the update through the fetch task's catch-all with this
    // reply neither saved nor applied.
    Items delta;
    if (DiscardFolderItems(stash)) {
        // Folder-tree D12: none of a folder's items is kept. Its reply is
        // accepted all the same, so it is persisted whole, and its empty
        // delta still carries the folder's metadata anchor (folder-tree R9
        // keeps it fetched).
    } else if (stash.items) {
        const auto &items = *stash.items;
        if (items.size() > 0) {
            AppendWireItems(*m_game_data, stash, location, delta);
        } else {
            spdlog::debug("Stash 'items' does not contain any items: {}", location.GetHeader());
        }
    } else {
        spdlog::debug("Stash does not have an 'items' array: {}", location.GetHeader());
    }
    // Item-build fault site (test-only; no-op in production): the build
    // failing at its very end, the last point at which it can fail. Nothing
    // of the reply may be saved or applied above this line.
    FireItemBuildFaultHook();

    // Accepted: the reply is persisted, replaces what this request fetched
    // last time, and its delta goes out, in that order.
    ApplyAcceptedReply(*result, location, delta);

    ++m_stashes_received;
    SendStatusUpdate();

    bool get_children{false};

    if (stash.type == "MapStash") {
        get_children = m_settings.value("get_map_stashes", false).toBool();
    } else if (stash.type == "UniqueStash") {
        get_children = m_settings.value("get_unique_stashes", false).toBool();
    } else if (stash.type == "Folder") {
        get_children = true;
    }

    std::vector<ItemsRequest> batch;
    WarnMisfiledFolderChildren(stash);
    if (get_children && stash.children) {
        spdlog::debug("ItemsManagerWorker: getting children ({}) of {} '{}' ({})",
                      stash.children->size(),
                      stash.type,
                      stash.name,
                      stash.id);
        for (const auto &child : *stash.children) {
            // F49 tripwire: a child that is already a known tab may also
            // have been queued from the stash list, in which case this
            // request fetches it a second time (during a partial refresh a
            // known-but-unselected child is never queued from the list, so
            // this can be its only fetch). Warn (visible in the Event Log)
            // so a live account with folder tabs can confirm or refute the
            // finding.
            if (m_tab_id_index.count(child.id) > 0) {
                spdlog::warn("F49: child '{}' ({}) of {} '{}' is already a known tab; "
                             "its contents may be fetched twice this update",
                             child.name,
                             child.id,
                             stash.type,
                             stash.name);
            }
            // The child's items display under the parent's location, but
            // they are fetched (and atomically replaced) by the child's id.
            // Accumulate the whole child batch first; LaunchContent below counts
            // it into m_stashes_needed before launching any of it, so a ready
            // child future cannot complete against a half-tallied count.
            //
            // Folder-tree amendment (S1): a Folder's reply-discovered child
            // (defensive — unobserved live, F49) displays under its own tab,
            // as the folder's listed children and the cached rows of the
            // same children do, so no item ever displays under a folder.
            ItemLocation child_location = location;
            if (stash.type == "Folder") {
                child_location = ItemLocation(child, m_identity.realm());
            }
            child_location.setFetchId(child.id);
            batch.push_back(ItemsRequest{StashFetch{stash.id, child.id}, child_location});
        }
    }

    // The parent's reply is authoritative for its children: drop cached
    // items that display under this tab but were fetched from a child it
    // no longer lists. Their fetch ids are never re-fetched, so nothing else
    // would ever replace or remove them, not even a full refresh. The
    // settings decide which children are fetched, above, and never which are
    // kept (#741). A reply without `children` lists none, as one captured from
    // a map tab does.
    if (location.fetch_id() == location.id()) {
        std::vector<FetchSourceKey> expected{{location.type(), location.id()}};
        QStringList child_ids;
        if (stash.children) {
            for (const auto &child : *stash.children) {
                expected.push_back({ItemLocationType::STASH, child.id});
                child_ids.append(child.id);
            }
        }
        // Mirror the reconcile into the datastore, but only for Map/Unique
        // parents — their child rows exist solely under parent replies
        // (F53). Folder children are governed by the top-level list, and a
        // folder's own reply carries no children in the live API (F49), so
        // keying off a folder reply would wipe its legitimate child rows.
        if ((stash.type == "MapStash") || (stash.type == "UniqueStash")) {
            emit stashChildrenReplaced(location.id(),
                                       child_ids,
                                       m_identity.realm(),
                                       m_identity.league());
        }
        const std::set<FetchSourceKey> expected_keys(expected.begin(), expected.end());
        const size_t dropped = m_items.EraseSourcesIf(
            [&](const FetchSourceKey &key, const ItemLocation &item_location) {
                return (key.type == ItemLocationType::STASH)
                       && (item_location.id() == location.id()) && (expected_keys.count(key) == 0);
            });
        if (dropped > 0) {
            spdlog::debug("ItemsManagerWorker: dropped {} ghost child items from {}",
                          dropped,
                          location.GetHeader());
        }
        // Presentation-lane aggregate reconciliation (M2 D3, R5-2/R6-2):
        // emitted for every top-level parent reply — the same condition as
        // the ghost erase above, deliberately wider than the Map/Unique-only
        // condition gating the persistence-lane stashChildrenReplaced emit.
        // The expected set is authoritative, so consumers reconcile their own
        // baseline even where it diverged from worker memory.
        emit ChildrenReconciled(location, expected);
    }

    // Launch the child batch (D6): reply-discovered Map/Unique children go out
    // as one complete batch. An empty batch (a normal tab, or a parent whose
    // children are disabled) makes this a no-op.
    LaunchContent(std::move(batch));
}

void ItemsManagerWorker::OnCharacterReceived(const Result<poe::CharacterPayload> &result,
                                             const ItemLocation &location)
{
    spdlog::trace("ItemsManagerWorker::OnCharacterReceived() entered");

    // As with stashes, a reply without its character sub-object is a facade
    // Parse error (F62, M2 D5), so one typed check covers every failure.
    if (!result) {
        // M2 D5 skip-and-continue for deterministic Parse failures, exactly as
        // in OnStashReceived: no delta, previous items survive, the counter
        // join still reconciles.
        if (result.error().kind == RateLimit::FetchError::Kind::Parse) {
            spdlog::warn("Skipping character '{}' because its payload failed to parse: {}",
                         location.GetHeader(),
                         result.error().message);
            m_skipped_sources.push_back(
                SkippedSource{FetchSourceKey::ForLocation(location), result.error()});
            ++m_characters_received;
            SendStatusUpdate();
            return;
        }
        spdlog::warn("Aborting update because there was an error fetching the character "
                     "({}): {}",
                     RateLimit::ToString(result.error().kind),
                     result.error().message);
        // First-failure terminal (D2/D6): stop the token and take the direct
        // terminal path, leaving the progress counters untouched (P-STATUS).
        StopUpdateForFailure(result.error());
        AbortUpdate();
        return;
    }

    const auto &character = result->character;

    // Build the reply's items, as in OnStashReceived: the reply is not
    // accepted until they exist.
    Items delta;
    AppendWireItems(*m_game_data, character, location, delta);
    // Item-build fault site (test-only; no-op in production), as in
    // OnStashReceived: the build failing at its very end.
    FireItemBuildFaultHook();

    // Accepted: the reply is persisted, replaces this character's items, and
    // its delta goes out, in that order. A character reply discovers no
    // children, so there is no ChildrenReconciled here.
    ApplyAcceptedReply(*result, location, delta);

    ++m_characters_received;
    SendStatusUpdate();

    // No follow-up launch (D6): a character reply discovers no children, and its
    // whole content batch went out at once when the character list arrived.
}

void ItemsManagerWorker::LaunchContent(std::vector<ItemsRequest> batch)
{
    // The whole batch goes out at once (D6, F56): no worker-side pacing, no
    // one-at-a-time submission. Only a reply's handler calls this, for an
    // update that is active, and no other reply is handled until that
    // handler has returned: a fetch launched here that is ready at once, or
    // fails fast, waits its turn like any reply (ReplyTurn). So nothing is
    // handled in the launch loop below, and the batch is submitted whole,
    // with the update's live token.
    if (batch.empty()) {
        // A TabsOnly update (no content) or a lane with nothing to fetch.
        return;
    }

    // The entire batch's needed counters are tallied before the first launch,
    // so that the progress line names the whole batch. These accumulate
    // across the update's lanes — the stash list, the character list, and
    // each parent reply's child batch each add their own and never reset a
    // sibling lane's progress (D6).
    for (const auto &request : batch) {
        switch (request.location.type()) {
        case ItemLocationType::STASH:
            ++m_stashes_needed;
            break;
        case ItemLocationType::CHARACTER:
            ++m_characters_needed;
            break;
        }
    }
    SendStatusUpdate();
    spdlog::debug("Launching a batch of {} item requests.", batch.size());

    const std::stop_token token = m_stop_source.get_token();

    // Each entry names the resource, not how to fetch it; launch an owned
    // per-fetch task per entry, in the batch's source traversal order (D6's
    // per-lane FIFO). Every handle lives in m_fetch_tasks — no fire-and-forget.
    for (const auto &request : batch) {
        const ItemLocation location = request.location;
        std::visit(
            [&](const auto &what) {
                using What = std::decay_t<decltype(what)>;
                if constexpr (std::is_same_v<What, StashFetch>) {
                    m_fetch_tasks.push_back(
                        FetchStash(location, what.stash_id, what.substash_id, token));
                } else {
                    m_fetch_tasks.push_back(FetchCharacter(location, what.name, token));
                }
            },
            request.what);
    }
}

void ItemsManagerWorker::ScheduleSweep()
{
    // Coalesce: many completions in one event-loop turn queue a single sweep.
    if (m_sweep_scheduled) {
        return;
    }
    m_sweep_scheduled = true;
    if (m_sweep_observer) {
        ++m_sweep_observer->scheduled;
    }
    // Queued, so the sweep runs on a later turn — outside the completing
    // coroutine whose final_suspend has not yet released its own handle
    // (D6/R5-1): finalization must never destroy the frame it is running in.
    QMetaObject::invokeMethod(this, [this]() { SweepTasks(); }, Qt::QueuedConnection);
}

void ItemsManagerWorker::SweepTasks()
{
    m_sweep_scheduled = false;
    int destroyed = 0;
    // Destroy completed handles only. isReady() is true for a finished (or
    // empty) coroutine; a suspended straggler is not ready and survives —
    // destroying its handle would detach the frame, not stop it (S1-1/S1-4),
    // and it would still resume later.
    //
    // isReady() may only be asked of a suspended coroutine. That holds
    // because the sweep runs from the event loop and no slot of a handler's
    // signal runs an event loop of its own. One that did could bring the
    // sweep here while its fetch is still running, which is undefined (#699).
    std::erase_if(m_fetch_tasks, [&destroyed](const QCoro::Task<> &task) {
        if (task.isReady()) {
            ++destroyed;
            return true;
        }
        return false;
    });
    if (m_sweep_observer) {
        ++m_sweep_observer->executed;
        m_sweep_observer->destroyed += destroyed;
        m_sweep_observer->live_after = m_fetch_tasks.size();
    }
}

void ItemsManagerWorker::SendStatusUpdate()
{
    spdlog::trace("ItemsManagerWorker::SendStatusUpdate() entered");

    // Progress is an active update's: only a reply's handler reports it, and
    // an update does not end under a handler that has more to report.
    QString message;
    if ((m_stashes_needed > 0) && (m_characters_needed > 0)) {
        message = QString("Receieved %1/%2 stash tabs and %3/%4 character locations")
                      .arg(QString::number(m_stashes_received),
                           QString::number(m_stashes_needed),
                           QString::number(m_characters_received),
                           QString::number(m_characters_needed));
    } else if (m_stashes_needed > 0) {
        message = QString("Received %1/%2 stash tabs")
                      .arg(QString::number(m_stashes_received), QString::number(m_stashes_needed));
    } else if (m_characters_needed > 0) {
        message = QString("Received %1/%2 character locations")
                      .arg(QString::number(m_characters_received),
                           QString::number(m_characters_needed));
    } else if (!m_update_tab_contents) {
        message = "Received tab lists";
    } else {
        message = "Received nothing; needed nothing.";
    }
    emit StatusUpdate(ProgramState::Busy, message);
}

void ItemsManagerWorker::CheckUpdateFinished()
{
    // The SUCCESS terminal only. A failed update never reaches its counter
    // equality — the first failure routes through AbortUpdate() and sets Idle
    // directly (D6) — so by the time this runs while still Updating, no failure
    // has occurred. It is called after every reply handler returns
    // (ProcessIfLive), which covers every completion that could reconcile the
    // counters; when they line up with both required lists received, the
    // update succeeded.
    if (m_state != WorkerState::Updating) {
        return;
    }

    // Never under a handler, which counts its reply before it counts the
    // children the reply lists (F27): the counts mean what they say between
    // handlers, and a reply is handled alone.
    Q_ASSERT(!isHandlingReply());

    const bool lists_received = (!m_need_stash_list || m_has_stash_list)
                                && (!m_need_character_list || m_has_character_list);
    const bool items_received = (m_stashes_received == m_stashes_needed)
                                && (m_characters_received == m_characters_needed);
    if (!lists_received || !items_received) {
        return;
    }

    spdlog::trace("ItemsManagerWorker::CheckUpdateFinished() finishing update");
    FinishUpdate();
}

void ItemsManagerWorker::FinishUpdate()
{
    spdlog::trace("ItemsManagerWorker::FinishUpdate() entered");

    // It's possible that we receive character vs stash tabs out of order, or users
    // move items around in a tab and we get them in a different order. For
    // consistency we want to present the tab data in a deterministic way to the rest
    // of the application.  Especially so we don't try to update shop when nothing actually
    // changed.  So sort m_items here before emitting and then generate
    // item list as strings.

    QString message;
    if ((m_stashes_received > 0) && (m_characters_received > 0)) {
        message = QString("Received %1 stash tabs and %2 character locations")
                      .arg(QString::number(m_stashes_received),
                           QString::number(m_characters_received));
    } else if (m_stashes_received > 0) {
        message = QString("Received %1 stash tabs").arg(QString::number(m_stashes_received));
    } else if (m_characters_received > 0) {
        message = QString("Received %1 character locations")
                      .arg(QString::number(m_characters_received));
    } else if (!m_update_tab_contents) {
        message = "Received tab lists";
    } else {
        message = "Received nothing";
    }
    // Skips are user-visible (M2 D5/R1-1): a completed-with-skips refresh must
    // never be indistinguishable from a clean one. Each skipped source was
    // already named in the log at warn level when it was skipped.
    if (!m_skipped_sources.empty()) {
        message += QString(", %1 skipped").arg(QString::number(m_skipped_sources.size()));
    }

    emit StatusUpdate(ProgramState::Ready, message);

    // Rebase surviving items' locations onto the fresh tab metadata only
    // now that the update has succeeded: the emitted Items share Item
    // objects with ItemsManager and the UI, so rebasing any earlier would
    // mutate the already-published snapshot mid-update — and a terminal
    // failure would leave it mutated, with no emit to rebuild the search
    // buckets around the new metadata.
    RebaseItemLocations(ItemLocationType::STASH);
    RebaseItemLocations(ItemLocationType::CHARACTER);

    // Sort tabs.
    std::sort(begin(m_tabs), end(m_tabs));

    // Sort items (the snapshot's deterministic presentation order; the flat
    // view is rebuilt here if any delta dirtied it).
    m_items.SortFlat(
        [](const std::shared_ptr<Item> &a, const std::shared_ptr<Item> &b) { return *a < *b; });

    // Let everyone know the update is done.
    spdlog::trace("ItemsManagerWorker::FinishUpdate() emitting ItemsRefreshed");
    emit ItemsRefreshed(m_items.Flat(), m_tabs, false);
    spdlog::debug("Update finished.");

    // The typed terminal event (M2 D4), pinned ordering: the final
    // ItemsRefreshed, then the worker leaves Updating, then RefreshFinished.
    DeliverTerminal(RefreshOutcome{CompletedRefresh{m_skipped_sources}});
}
