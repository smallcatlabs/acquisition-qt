// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz
// Decisions: network-redesign

#include <QTest>

#include <QCoroTask>

#include <stop_token>
#include <vector>

#include "fakescheduler.h"
#include "ratelimit/gate.h"
#include "testsuite.h"

// Standalone tests for the gate (network-redesign spec, D5 and "Testing
// plan" item 4): in-flight cap, HEAD exclusivity with writer preference,
// ordinary-waiter FIFO, the spacing floor, the permit span, and
// stop-interruptible waits. The injected FakeScheduler makes every timing
// assertion exact: the tests never sleep and no coarse-timer slack applies.

// moc-lexer note (see tst_workerupdate.cpp): declare the Q_OBJECT class
// before any helpers containing string literals with '//' in them.
class GateTest : public QObject
{
    Q_OBJECT

private slots:
    void capBoundsInFlightPermits();
    void spacingFloorIsExactAndResumeIsQueued();
    void spacingIsMeasuredFromDispatchNotGrant();
    void ordinaryWaitersGrantInFifoOrder();
    void contendingLanesAlternateWithoutStarvation();
    void headIsExclusiveWithWriterPreference();
    void headsSerializeFifoAmongThemselves();
    void stoppedWaiterYieldsNoPermitAndFreesTheQueue();
    void stoppedHeadReleasesTheWriterPreference();
    void preStoppedAcquireNeverEnqueues();
    void destroyedPermitReleasesItsSlot();
    void releaseWithoutDispatchChargesNoSpacing();
};

namespace {

    using namespace std::chrono_literals;

    constexpr auto SPACING = RateLimit::Gate::MIN_SEND_SPACING;

    struct Taker
    {
        bool done = false;
        RateLimit::Gate::Permit permit;
    };

    // Takers model the pump: acquire, then stamp the dispatch at the "send
    // site" (the moment after resume, same event-loop iteration). A stopped
    // wait yields an invalid permit, which markDispatched ignores.
    QCoro::Task<> take(Taker &taker,
                       RateLimit::Gate &gate,
                       std::vector<int> *order = nullptr,
                       int id = -1,
                       std::stop_token token = {})
    {
        taker.permit = co_await gate.acquire(std::move(token));
        taker.permit.markDispatched();
        if (order) {
            order->push_back(id);
        }
        taker.done = true;
    }

    QCoro::Task<> takeHead(Taker &taker,
                           RateLimit::Gate &gate,
                           std::vector<int> *order = nullptr,
                           int id = -1,
                           std::stop_token token = {})
    {
        taker.permit = co_await gate.acquireHead(std::move(token));
        taker.permit.markDispatched();
        if (order) {
            order->push_back(id);
        }
        taker.done = true;
    }

    // A pump-shaped lane: acquire, "send", release, repeat. Used to pin the
    // alternation property (two contending pumps alternate; neither
    // starves).
    QCoro::Task<> lane(std::vector<int> &order, int id, RateLimit::Gate &gate, int rounds)
    {
        for (int i = 0; i < rounds; ++i) {
            auto permit = co_await gate.acquire(std::stop_token{});
            permit.markDispatched();
            order.push_back(id);
            permit.release();
        }
    }

    // Deliver queued coroutine resumptions (the QFutureWatcher hop). A fixed
    // pass count keeps this deterministic — no wall-clock dependence.
    void drainEvents()
    {
        for (int i = 0; i < 20; ++i) {
            QCoreApplication::processEvents();
        }
    }

} // namespace

void GateTest::capBoundsInFlightPermits()
{
    FakeScheduler scheduler;
    RateLimit::Gate gate(scheduler);

    Taker a;
    Taker b;
    Taker c;
    auto ta = take(a, gate);
    auto tb = take(b, gate);
    auto tc = take(c, gate);

    // First grant is immediate; the second waits out the spacing floor.
    drainEvents();
    QVERIFY(a.done && a.permit.valid());
    QVERIFY(!b.done);

    scheduler.advanceBy(SPACING);
    drainEvents();
    QVERIFY(b.done && b.permit.valid());

    // The third waiter is blocked by the cap, not by time: however far the
    // clock advances, no third permit exists while two are held.
    scheduler.advanceBy(10 * SPACING);
    drainEvents();
    QVERIFY(!c.done);

    // Releasing one slot grants it (spacing long since satisfied).
    a.permit.release();
    drainEvents();
    QVERIFY(c.done && c.permit.valid());
}

void GateTest::spacingFloorIsExactAndResumeIsQueued()
{
    FakeScheduler scheduler;
    RateLimit::Gate gate(scheduler);

    Taker a;
    auto ta = take(a, gate);
    drainEvents();
    QVERIFY(a.done);
    a.permit.release();

    // The slot is free; only the spacing floor holds B back now.
    Taker b;
    auto tb = take(b, gate);
    drainEvents();
    QVERIFY(!b.done);

    scheduler.advanceBy(SPACING - 1ms);
    drainEvents();
    QVERIFY(!b.done);

    // The grant lands exactly at the floor — and the resume is queued: the
    // scheduler callback has settled the promise, but the waiter has not
    // run until the event loop delivers it.
    scheduler.advanceBy(1ms);
    QVERIFY(!b.done);
    drainEvents();
    QVERIFY(b.done && b.permit.valid());
}

void GateTest::spacingIsMeasuredFromDispatchNotGrant()
{
    // A grant settles a promise, but the winner dispatches only after its
    // queued resume, which a busy main thread can delay. The floor must space
    // actual sends, so the next grant is decided 250 ms after the previous
    // winner's RESUME (its dispatch stamp), not 250 ms after its grant. Here
    // the fake clock advances 750 ms between A's grant and A's resume — the
    // undelivered-resume window a blocked event loop would produce.
    FakeScheduler scheduler;
    RateLimit::Gate gate(scheduler);

    // A blocker takes the immediate synchronous grant so A suspends.
    Taker blocker;
    auto tblocker = take(blocker, gate);
    QVERIFY(blocker.done);
    blocker.permit.release();

    Taker a;
    Taker b;
    auto ta = take(a, gate);
    auto tb = take(b, gate);
    drainEvents();
    QVERIFY(!a.done && !b.done);

    // A is granted at t=250 — but its resume is deliberately NOT
    // delivered yet (no drain): the grant is outstanding and unstamped.
    scheduler.advanceBy(SPACING);
    QVERIFY(!a.done);

    // Time passes far beyond grant-time spacing. B must not be granted:
    // there is no dispatch stamp to space it from, and granting it now
    // could produce two back-to-back sends once the loop unblocks.
    scheduler.advanceBy(3 * SPACING);
    QVERIFY(!b.done);

    // The loop unblocks: A resumes and stamps its dispatch at t=1000.
    drainEvents();
    QVERIFY(a.done && a.permit.valid());
    QVERIFY(!b.done);

    // B's grant lands exactly one spacing interval after A's DISPATCH
    // (t=1250), not after A's grant (t=250, long past).
    scheduler.advanceBy(SPACING - 1ms);
    drainEvents();
    QVERIFY(!b.done);
    scheduler.advanceBy(1ms);
    drainEvents();
    QVERIFY(b.done && b.permit.valid());
}

void GateTest::ordinaryWaitersGrantInFifoOrder()
{
    FakeScheduler scheduler;
    RateLimit::Gate gate(scheduler);
    std::vector<int> order;

    Taker a;
    Taker b;
    Taker c;
    Taker d;
    Taker e;
    auto ta = take(a, gate, &order, 1);
    auto tb = take(b, gate, &order, 2);
    auto tc = take(c, gate, &order, 3);
    auto td = take(d, gate, &order, 4);
    auto te = take(e, gate, &order, 5);

    drainEvents();
    scheduler.advanceBy(SPACING);
    drainEvents();
    QCOMPARE(order, (std::vector<int>{1, 2}));

    // Whichever permit is released, the next grant goes to the queue head —
    // release order must not reorder waiters.
    b.permit.release();
    scheduler.advanceBy(SPACING);
    drainEvents();
    a.permit.release();
    scheduler.advanceBy(SPACING);
    drainEvents();
    c.permit.release();
    scheduler.advanceBy(SPACING);
    drainEvents();
    QCOMPARE(order, (std::vector<int>{1, 2, 3, 4, 5}));
}

void GateTest::contendingLanesAlternateWithoutStarvation()
{
    // Why grants are FIFO (D5): two hot lanes that re-acquire the moment they
    // release must alternate — without arrival-order grants, one lane could
    // beat the other at every release (lane starvation in miniature).
    FakeScheduler scheduler;
    RateLimit::Gate gate(scheduler);
    std::vector<int> order;

    // A blocker takes the immediate grant so both lanes are queued — in
    // order 1, 2 — before the first contended grant is decided.
    Taker blocker;
    auto tblocker = take(blocker, gate);
    QVERIFY(blocker.done);

    auto lane1 = lane(order, 1, gate, 3);
    auto lane2 = lane(order, 2, gate, 3);
    blocker.permit.release();

    for (int i = 0; i < 12 && order.size() < 6; ++i) {
        drainEvents();
        scheduler.advanceBy(SPACING);
        drainEvents();
    }
    QCOMPARE(order, (std::vector<int>{1, 2, 1, 2, 1, 2}));
}

void GateTest::headIsExclusiveWithWriterPreference()
{
    FakeScheduler scheduler;
    RateLimit::Gate gate(scheduler);
    std::vector<int> order;

    // Fill the gate with ordinary traffic.
    Taker a;
    Taker b;
    auto ta = take(a, gate, &order, 1);
    auto tb = take(b, gate, &order, 2);
    drainEvents();
    scheduler.advanceBy(SPACING);
    drainEvents();
    QVERIFY(a.done && b.done);

    // A HEAD arrives, then an ordinary waiter behind it.
    Taker head;
    Taker c;
    auto th = takeHead(head, gate, &order, 100);
    auto tc = take(c, gate, &order, 3);

    // Exclusivity: the HEAD waits while anything is in flight.
    scheduler.advanceBy(10 * SPACING);
    drainEvents();
    QVERIFY(!head.done);
    QVERIFY(!c.done);

    // Writer preference: freeing one slot grants nothing — not to the
    // ordinary waiter (a waiting HEAD blocks new ordinary permits), and
    // not to the HEAD (one permit is still out).
    a.permit.release();
    scheduler.advanceBy(10 * SPACING);
    drainEvents();
    QVERIFY(!head.done);
    QVERIFY(!c.done);

    // The gate empties: the HEAD takes it exclusively.
    b.permit.release();
    drainEvents();
    QVERIFY(head.done && head.permit.valid());
    QVERIFY(!c.done);

    // While the HEAD holds the gate, no ordinary permit exists.
    scheduler.advanceBy(10 * SPACING);
    drainEvents();
    QVERIFY(!c.done);

    head.permit.release();
    drainEvents();
    QVERIFY(c.done && c.permit.valid());
    QCOMPARE(order, (std::vector<int>{1, 2, 100, 3}));
}

void GateTest::headsSerializeFifoAmongThemselves()
{
    FakeScheduler scheduler;
    RateLimit::Gate gate(scheduler);
    std::vector<int> order;

    Taker h1;
    Taker h2;
    auto t1 = takeHead(h1, gate, &order, 1);
    auto t2 = takeHead(h2, gate, &order, 2);

    drainEvents();
    QVERIFY(h1.done && h1.permit.valid());
    QVERIFY(!h2.done);

    // Exclusive among themselves too, and the spacing floor applies to
    // HEAD grants like any other send.
    h1.permit.release();
    drainEvents();
    QVERIFY(!h2.done);
    scheduler.advanceBy(SPACING);
    drainEvents();
    QVERIFY(h2.done && h2.permit.valid());
    QCOMPARE(order, (std::vector<int>{1, 2}));
}

void GateTest::stoppedWaiterYieldsNoPermitAndFreesTheQueue()
{
    FakeScheduler scheduler;
    RateLimit::Gate gate(scheduler);

    Taker a;
    Taker b;
    auto ta = take(a, gate);
    auto tb = take(b, gate);
    drainEvents();
    scheduler.advanceBy(SPACING);
    drainEvents();
    QVERIFY(a.done && b.done);

    std::stop_source stop;
    Taker c;
    Taker d;
    auto tc = take(c, gate, nullptr, -1, stop.get_token());
    auto td = take(d, gate);
    drainEvents();
    QVERIFY(!c.done && !d.done);

    // The queued resume contract: request_stop() returns before the
    // stopped waiter resumes.
    stop.request_stop();
    QVERIFY(!c.done);
    drainEvents();
    QVERIFY(c.done);
    QVERIFY(!c.permit.valid());

    // The stopped waiter consumed nothing: the next release grants D.
    a.permit.release();
    scheduler.advanceBy(SPACING);
    drainEvents();
    QVERIFY(d.done && d.permit.valid());
}

void GateTest::stoppedHeadReleasesTheWriterPreference()
{
    FakeScheduler scheduler;
    RateLimit::Gate gate(scheduler);

    // One permit out: a HEAD waits for exclusivity, an ordinary waiter is
    // parked behind the writer preference.
    Taker a;
    auto ta = take(a, gate);
    drainEvents();
    QVERIFY(a.done);

    std::stop_source stop;
    Taker head;
    Taker c;
    auto th = takeHead(head, gate, nullptr, -1, stop.get_token());
    auto tc = take(c, gate);
    scheduler.advanceBy(10 * SPACING);
    drainEvents();
    QVERIFY(!head.done && !c.done);

    // Stopping the HEAD lifts the preference. The pruning pass is deferred
    // through the scheduler, so it lands on the next advance.
    stop.request_stop();
    drainEvents();
    QVERIFY(head.done);
    QVERIFY(!head.permit.valid());
    scheduler.advanceBy(0ms);
    drainEvents();
    QVERIFY(c.done && c.permit.valid());
}

void GateTest::preStoppedAcquireNeverEnqueues()
{
    FakeScheduler scheduler;
    RateLimit::Gate gate(scheduler);

    std::stop_source stop;
    stop.request_stop();

    // Completes synchronously with no permit, no queue entry, and nothing
    // scheduled (the D2 checkpoint shape).
    Taker a;
    auto ta = take(a, gate, nullptr, -1, stop.get_token());
    QVERIFY(a.done);
    QVERIFY(!a.permit.valid());
    QCOMPARE(scheduler.pendingCount(), 0);

    // The gate is untouched: a later acquire grants normally.
    Taker b;
    auto tb = take(b, gate);
    drainEvents();
    QVERIFY(b.done && b.permit.valid());
}

void GateTest::destroyedPermitReleasesItsSlot()
{
    FakeScheduler scheduler;
    RateLimit::Gate gate(scheduler);

    // The pump releases its permit at reply-finish (D5); the destructor is the
    // backstop that makes leaking a slot unconstructible.
    Taker b;
    {
        Taker a1;
        Taker a2;
        auto t1 = take(a1, gate);
        auto t2 = take(a2, gate);
        drainEvents();
        scheduler.advanceBy(SPACING);
        drainEvents();
        QVERIFY(a1.done && a2.done);

        auto tb = take(b, gate);
        scheduler.advanceBy(10 * SPACING);
        drainEvents();
        QVERIFY(!b.done);
        // a1 and a2 (and their permits) are destroyed here; tb's handle dies
        // too, detaching the frame, which still resumes when its grant is
        // delivered.
    }
    drainEvents();
    QVERIFY(b.done && b.permit.valid());
}

void GateTest::releaseWithoutDispatchChargesNoSpacing()
{
    FakeScheduler scheduler;
    RateLimit::Gate gate(scheduler);

    // A dispatches normally at t=0: the floor now runs from t=0.
    Taker a;
    auto ta = take(a, gate);
    drainEvents();
    QVERIFY(a.done && a.permit.valid());
    a.permit.release();

    // B acquires but releases without ever dispatching, as a pump does whose
    // entry was stopped after it acquired. While B is granted-but-unstamped, no
    // further grant is decided — then its no-send release un-defers grants
    // without charging a spacing interval.
    scheduler.advanceBy(SPACING);
    Taker b;
    auto tb = [](Taker &taker, RateLimit::Gate &g) -> QCoro::Task<> {
        taker.permit = co_await g.acquire(std::stop_token{});
        taker.done = true;
    }(b, gate);
    drainEvents();
    QVERIFY(b.done && b.permit.valid());

    Taker c;
    auto tc = take(c, gate);
    scheduler.advanceBy(10 * SPACING);
    drainEvents();
    QVERIFY(!c.done); // deferred behind B's outstanding, unstamped grant

    // C is granted the moment B releases: the only spacing charged is from
    // A's dispatch at t=0, long past. If B's no-send release charged an
    // interval, C would wait another SPACING from here.
    b.permit.release();
    drainEvents();
    QVERIFY(c.done && c.permit.valid());
}

ACQ_TEST_GUILESS_MAIN(GateTest)

#include "tst_gate.moc"
