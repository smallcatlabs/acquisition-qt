// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QString>
#include <QStringList>

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <spdlog/common.h>

namespace spdlog {
    class logger;
}

// What the application logs while one of these lives, at `floor` and above.
//
// It puts a logger of its own in the place of spdlog's default logger and
// puts the previous one back when it goes, so the previous logger receives
// nothing in between. No logger's sinks are touched (F42). spdlog registers a
// default logger under its name and keeps it registered after another takes
// its place, so each capture names its logger differently and takes it out of
// the registry when it goes: one capture can live inside another, and none
// is left behind.
//
// Whoever asks spdlog for the default logger while a capture lives holds a
// share of the capture's logger, and that logger can outlive the capture. Its
// sink only observes what the capture holds: a line logged through such a
// logger after the capture has gone is dropped, without a word, and no
// observer is called. The capture it was sent to is over, and the logger that
// is the default one again was never the one it was sent to.
//
// Make and end one only while no other thread is logging: spdlog hands the
// default logger to a caller as a plain pointer. Lines other threads log
// while it lives are captured.
class LogCapture
{
public:
    struct Line
    {
        spdlog::level::level_enum level;
        QString text;

        // "[warning] the text", with the level as spdlog names it.
        QString withLevel() const;
    };

    // Called with each line as it is logged, on the thread that logs it and
    // before the log call returns, so it can note what the caller had done
    // by then. It must not log.
    using Observer = std::function<void(const Line &)>;

    explicit LogCapture(spdlog::level::level_enum floor = spdlog::level::trace,
                        Observer observer = {});
    ~LogCapture();
    LogCapture(const LogCapture &) = delete;
    LogCapture &operator=(const LogCapture &) = delete;

    // Every line captured so far, in the order logged.
    std::vector<Line> lines() const;

    // The lines captured since the last take(), or since the capture began.
    std::vector<Line> take();

    // Each of `lines` as withLevel() gives it.
    static QStringList withLevels(const std::vector<Line> &lines);

private:
    // The lines and the observer. The capture owns them; its logger's sink
    // holds them weakly.
    struct State;

    const std::string m_name;
    const std::shared_ptr<State> m_state;
    std::shared_ptr<spdlog::logger> m_previous;
};
