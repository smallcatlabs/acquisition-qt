// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstddef>
#include <functional>
#include <utility>

#include "itemsmanagerworker.h"

// The one test-only seam into ItemsManagerWorker (network-redesign phase 5,
// verification §2): a friend accessor that bundles every observation and
// injection the worker suite needs — the injected read-only sweep observer and
// one-shot fault hook, and read-only snapshots of the outstanding task handles,
// the progress counters and whether the worker is updating — instead of
// standing *ForTest / Set* methods on the production API.
//
// The worker header only forward-declares this as a friend; it is DEFINED here,
// in a test-only header, so production code cannot reach the worker's private
// state through it. Included by the worker suite (and, later, the phase-5
// integration runner). The worker in turn has no test-only public API.
class WorkerTestAccess
{
public:
    // A snapshot of the completion counters, read on each StatusUpdate to pin
    // that reported progress is monotonic (P-STATUS). Lives here, not on the
    // worker, so the production type carries no test data structs.
    struct ProgressForTest
    {
        size_t stashes_received;
        size_t stashes_needed;
        size_t characters_received;
        size_t characters_needed;
    };

    explicit WorkerTestAccess(ItemsManagerWorker &worker)
        : m_worker(worker)
    {}

    // Inject a read-only sweep observer (W-SWEEP). The worker writes counts as it
    // schedules/runs sweeps; null in production leaves behavior unchanged.
    void setSweepObserver(WorkerSweepObserver *observer) { m_worker.m_sweep_observer = observer; }

    // Arm a one-shot fault hook (verification §3, W-THROW). It fires once at the
    // next fault site reached: the root orchestration body (RunUpdate); a
    // failure handler right after it stops the token, before it finishes its
    // failure bookkeeping; after the delta of a source that lost an item to
    // a reply, before the next delta of that reply (ApplyAcceptedReply); or
    // the terminal delivery (DeliverTerminal), after the worker enters
    // DeliveringTerminal and before the update's last signals, a failed
    // update's status and then RefreshFinished. So a test can prove that
    // each catch-all contains a throw and drives a terminal AbortUpdate(),
    // and that a throw out of those last signals leaves the worker Idle
    // (#575), without relying on Qt's undefined slot-throwing behavior.
    // Null in production.
    void setFaultHook(std::function<void()> hook) { m_worker.m_fault_hook = std::move(hook); }

    // Arm a one-shot fault at the very end of a content handler's build of a
    // reply's items (#573): the next stash or character reply that arrives as
    // a value throws once its items exist, immediately before the worker
    // accepts it (ApplyAcceptedReply). That is the last point at which the
    // build can fail, so a test can prove that a reply whose items cannot be
    // built is not persisted, wherever in the handler a save might sit:
    // before the build, inside it or after it. It is a hook of its own and not
    // one more site of setFaultHook's: every content reply that arrives as a
    // value passes this point, so a test that arms setFaultHook for a later
    // site would lose its hook here. Null in production.
    void setItemBuildFaultHook(std::function<void()> hook)
    {
        m_worker.m_item_build_fault_hook = std::move(hook);
    }

    // How many per-fetch task handles the worker still holds. This reaches zero
    // only after every awaited future — including any stopped old-update
    // straggler — has settled and the deferred sweep has drained, not merely when
    // an update reaches its terminal state. Ordinary fixtures assert zero at
    // teardown (verification §2).
    size_t outstandingFetchTasks() const { return m_worker.m_fetch_tasks.size(); }

    // Whether the worker is in an update that is not over. Asked from a slot
    // of an update's last signals, this tells Updating from
    // DeliveringTerminal (M2 D4), which an Update() or AutoUpdate() made from
    // the same slot cannot: both states refuse it the same way.
    bool isUpdating() const { return m_worker.isUpdating(); }

    // How many replies have arrived and wait for the handler under way to
    // return (#693). A test that delivers a reply from a slot of a handler's
    // signal asks this there, to tell a reply that waits from one that has
    // not arrived.
    size_t repliesWaiting() const
    {
        size_t waiting = 0;
        for (const auto *turn = m_worker.m_longest_waiting; turn; turn = turn->behind()) {
            ++waiting;
        }
        return waiting;
    }

    ProgressForTest progressCounters() const
    {
        return {m_worker.m_stashes_received,
                m_worker.m_stashes_needed,
                m_worker.m_characters_received,
                m_worker.m_characters_needed};
    }

    // Read-only views of the worker's item collection, for the M2-M2
    // harness's component attribution (it mirrors the store outside its
    // timed regions and measures the production bucket ops on the mirror).
    const Items &items() const { return m_worker.m_items.Flat(); }
    const SourceKeyedItems &store() const { return m_worker.m_items.store(); }
    // The worker's index from item id to the source holding it (M2 D6 as
    // amended, #653): the fetch id of the source holding `id`, empty when
    // none does, and how many ids the index holds.
    QString sourceOf(const QString &id) const
    {
        const FetchSourceKey *source = m_worker.m_items.SourceOf(id);
        return source ? source->fetch_id : QString();
    }
    size_t indexedIds() const { return m_worker.m_items.IndexSize(); }
    // Changes only when the whole index is laid out again.
    size_t indexBuckets() const { return m_worker.m_items.IndexBuckets(); }

private:
    ItemsManagerWorker &m_worker;
};
