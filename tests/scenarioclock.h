// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QElapsedTimer>
#include <QObject>
#include <QPointer>
#include <QTimer>

#include <chrono>
#include <functional>
#include <vector>

#include "ratelimit/scheduler.h"

// The clock of the application in a scenario (appfixture.h): real time, plus
// what the scenario has skipped.
//
// Left alone it is RateLimit::TimerScheduler: what the application asks to be
// called at a time is called then, from the event loop. A scenario that would
// only sit through such a wait calls skipToNext(): the clock jumps to the
// earliest time anything waits for, and what waits for it is called at once.
// One timer runs, for the earliest time waited for, and a skip sets it again:
// what was a second behind the one skipped to is still a second behind it.
// So the order in which things are called is the order of their times, in a
// scenario that skips, one that waits in real time, and one that does both.
//
// The clock never runs behind real time and never goes back. The rate
// limiter works out how long to wait from the time of day and then waits
// that long on this clock (ratelimitmanager.cpp): after a skip the time of
// day is behind the clock, so the limiter waits longer than it needs to,
// never shorter. A scripted server that counts requests in a period counts
// on this clock (Now()), which is the one the application waits on.
class ScenarioClock : public RateLimit::Scheduler
{
public:
    ScenarioClock();

    std::chrono::milliseconds Now() const override;
    void CallAt(std::chrono::milliseconds when,
                QObject *context,
                std::function<void()> callback) override;

    // Moves the clock to the earliest time anything waits for, and calls what
    // waits for it. False, with nothing done, when nothing waits. Called by
    // the scenario, between turns of the event loop: never from a callback.
    bool skipToNext();

private:
    struct Waiting
    {
        std::chrono::milliseconds when;
        quint64 id;
        bool has_context;
        QPointer<QObject> context;
        std::function<void()> callback;
    };

    // The one waiting for the earliest time, the first asked for where two
    // wait for the same; the end when nothing waits.
    std::vector<Waiting>::iterator earliest();
    // Takes that one out and calls it.
    void callEarliest();
    // Sets the timer for the earliest time waited for now.
    void arm();

    QElapsedTimer m_real;
    std::chrono::milliseconds m_skipped{0};
    quint64 m_next_id{0};
    std::vector<Waiting> m_waiting;
    QTimer m_timer;
};
