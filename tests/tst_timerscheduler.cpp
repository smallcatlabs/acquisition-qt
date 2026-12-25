// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include <QTest>

#include <QCoroTask>

#include <optional>
#include <stop_token>

#include "ratelimit/scheduler.h"
#include "ratelimit/stopsleep.h"
#include "scenarioclock.h"
#include "testsuite.h"

// Smoke tests for TimerScheduler, the production Scheduler adapter. This is
// real-timer code, so these tests live apart from the primitive suites
// (tst_stopsleep, tst_gate), which run purely on the injected fake clock and
// never sleep. Everything here is condition-driven — no timing bounds, which
// a real timer does not keep exactly.
//
// The clock of the application scenarios (scenarioclock.h) runs on a real
// timer as well, and its one test is here: what a skip must leave as it was.

class TimerSchedulerTest : public QObject
{
    Q_OBJECT

private slots:
    void destroyedContextDropsCallback();
    void liveContextFires();
    void nullContextFires();
    void sleepComposesWithProductionScheduler();
    void scenarioClockKeepsTheOrderOfItsTimesAfterASkip();
};

namespace {

    using namespace std::chrono_literals;

    struct Probe
    {
        bool done = false;
        std::optional<RateLimit::SleepResult> result;
    };

    QCoro::Task<> Run(Probe &probe,
                      RateLimit::Scheduler &scheduler,
                      std::chrono::milliseconds deadline,
                      std::stop_token token)
    {
        probe.result = co_await RateLimit::SleepUntil(scheduler, deadline, token);
        probe.done = true;
    }

} // namespace

void TimerSchedulerTest::destroyedContextDropsCallback()
{
    RateLimit::TimerScheduler scheduler;
    bool fired = false;
    {
        QObject context;
        scheduler.CallAt(scheduler.Now() + 5ms, &context, [&] { fired = true; });
    }
    QTest::qWait(30);
    QVERIFY(!fired);
}

void TimerSchedulerTest::liveContextFires()
{
    RateLimit::TimerScheduler scheduler;
    bool fired = false;
    QObject context;
    scheduler.CallAt(scheduler.Now() + 5ms, &context, [&] { fired = true; });
    QTRY_VERIFY(fired);
}

void TimerSchedulerTest::nullContextFires()
{
    // A null context is the self-guarding-callback contract (the sleep
    // primitive's shared state).
    RateLimit::TimerScheduler scheduler;
    bool fired = false;
    scheduler.CallAt(scheduler.Now(), nullptr, [&] { fired = true; });
    QTRY_VERIFY(fired);
}

void TimerSchedulerTest::sleepComposesWithProductionScheduler()
{
    RateLimit::TimerScheduler scheduler;
    std::stop_source stop;
    Probe probe;
    auto task = Run(probe, scheduler, scheduler.Now() + 10ms, stop.get_token());
    QTRY_VERIFY(probe.done);
    QCOMPARE(*probe.result, RateLimit::SleepResult::Deadline);
}

// A skip moves the scenarios' clock to the earliest time waited for. What
// waits for a later time is then nearer by what was skipped, in real time
// too: it is called before anything asked for after the skip with a later
// time, and a scenario that goes on in real time does not wait for it as long
// as it would have without the skip.
void TimerSchedulerTest::scenarioClockKeepsTheOrderOfItsTimesAfterASkip()
{
    ScenarioClock clock;
    QStringList called;
    const std::chrono::milliseconds start = clock.Now();
    clock.CallAt(start + 60s, nullptr, [&] { called << "first"; });
    clock.CallAt(start + 60s + 20ms, nullptr, [&] { called << "second"; });

    QVERIFY(clock.skipToNext());
    QCOMPARE(called, QStringList{"first"});
    QVERIFY(clock.Now() - start >= 60s);

    // Asked for after the skip, for a time after the second's.
    clock.CallAt(clock.Now() + 40ms, nullptr, [&] { called << "third"; });
    // In real time from here: the second is 20 ms away, not a minute.
    QTRY_COMPARE_WITH_TIMEOUT(called.size(), 3, 5000);
    QCOMPARE(called, (QStringList{"first", "second", "third"}));
    QVERIFY(!clock.skipToNext());
}

ACQ_TEST_GUILESS_MAIN(TimerSchedulerTest)

#include "tst_timerscheduler.moc"
