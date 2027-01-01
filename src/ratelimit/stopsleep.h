// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz
// Decisions: network-redesign

#pragma once

#include <QCoroTask>

#include <chrono>
#include <stop_token>

namespace RateLimit {

    class Scheduler;

    enum class SleepResult { Deadline, Stopped };

    // The stop-interruptible sleep (D2): QCoro's sleeps take no stop token, so
    // the pump's pacing and retry sleeps use this primitive instead.
    //
    // Contract:
    //  - One wait takes exactly one token, the entry's.
    //  - Completes SleepResult::Deadline when the scheduler reaches the
    //    deadline, or SleepResult::Stopped when the token is stopped —
    //    whichever settles first wins; the loser is a no-op.
    //  - Wake-on-stop is a queued resume: request_stop() returns before the
    //    waiter resumes. std::stop_callback runs synchronously inside
    //    request_stop(), so the callback only completes a QPromise; the
    //    QCoro QFuture awaiter delivers the resumption through the event
    //    loop (QFutureWatcher), never on the requesting stack.
    //  - A wait on an already-stopped token returns Stopped without
    //    suspending.
    QCoro::Task<SleepResult> sleepUntil(Scheduler &scheduler,
                                        std::chrono::milliseconds deadline,
                                        std::stop_token token);

} // namespace RateLimit
