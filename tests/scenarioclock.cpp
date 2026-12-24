// SPDX-License-Identifier: GPL-3.0-or-later

#include "scenarioclock.h"

#include <QTimer>

#include <algorithm>
#include <utility>

using namespace std::chrono_literals;

ScenarioClock::ScenarioClock()
{
    m_real.start();
}

std::chrono::milliseconds ScenarioClock::Now() const
{
    return std::chrono::milliseconds(m_real.elapsed()) + m_skipped;
}

void ScenarioClock::CallAt(std::chrono::milliseconds when,
                           QObject *context,
                           std::function<void()> callback)
{
    const quint64 id = m_next_id++;
    m_waiting.push_back({when, id, context != nullptr, context, std::move(callback)});
    // Precise, as TimerScheduler's are: a coarse timer may fire early.
    QTimer::singleShot(std::max(when - Now(), 0ms), Qt::PreciseTimer, &m_timers, [this, id] {
        call(id);
    });
}

bool ScenarioClock::skipToNext()
{
    const auto next = std::ranges::min_element(m_waiting, {}, [](const Waiting &waiting) {
        return std::pair(waiting.when, waiting.id);
    });
    if (next == m_waiting.end()) {
        return false;
    }
    m_skipped += std::max(next->when - Now(), 0ms);
    call(next->id);
    return true;
}

void ScenarioClock::call(quint64 id)
{
    const auto found = std::ranges::find(m_waiting, id, &Waiting::id);
    if (found == m_waiting.end()) {
        return;
    }
    const Waiting waiting = std::move(*found);
    m_waiting.erase(found);
    // As a timer's: dropped when what it was for is gone.
    if (!waiting.has_context || waiting.context) {
        waiting.callback();
    }
}
