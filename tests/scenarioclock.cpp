// SPDX-License-Identifier: GPL-3.0-or-later

#include "scenarioclock.h"

#include <algorithm>
#include <utility>

using namespace std::chrono_literals;

ScenarioClock::ScenarioClock()
{
    m_real.start();
    m_timer.setSingleShot(true);
    // Precise, as TimerScheduler's are: a coarse timer may fire early.
    m_timer.setTimerType(Qt::PreciseTimer);
    QObject::connect(&m_timer, &QTimer::timeout, &m_timer, [this] {
        // One for each turn of the event loop, as with a timer each.
        const auto next = earliest();
        if ((next != m_waiting.end()) && (next->when <= Now())) {
            callEarliest();
        }
        arm();
    });
}

std::chrono::milliseconds ScenarioClock::Now() const
{
    return std::chrono::milliseconds(m_real.elapsed()) + m_skipped;
}

void ScenarioClock::CallAt(std::chrono::milliseconds when,
                           QObject *context,
                           std::function<void()> callback)
{
    m_waiting.push_back({when, m_next_id++, context != nullptr, context, std::move(callback)});
    arm();
}

bool ScenarioClock::skipToNext()
{
    const auto next = earliest();
    if (next == m_waiting.end()) {
        return false;
    }
    m_skipped += std::max(next->when - Now(), 0ms);
    callEarliest();
    // The clock moved: the others are nearer than their timer was set for.
    arm();
    return true;
}

std::vector<ScenarioClock::Waiting>::iterator ScenarioClock::earliest()
{
    return std::ranges::min_element(m_waiting, {}, [](const Waiting &waiting) {
        return std::pair(waiting.when, waiting.id);
    });
}

void ScenarioClock::callEarliest()
{
    const auto next = earliest();
    const Waiting waiting = std::move(*next);
    m_waiting.erase(next);
    // As a timer's: dropped when what it was for is gone.
    if (!waiting.has_context || waiting.context) {
        waiting.callback();
    }
}

void ScenarioClock::arm()
{
    const auto next = earliest();
    if (next == m_waiting.end()) {
        m_timer.stop();
    } else {
        m_timer.start(std::max(next->when - Now(), 0ms));
    }
}
