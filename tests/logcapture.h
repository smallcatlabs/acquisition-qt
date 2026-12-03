// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QString>
#include <QStringList>

#include <cstddef>
#include <functional>
#include <memory>
#include <mutex>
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
    void add(Line line);

    const std::string m_name;
    const Observer m_observer;
    std::shared_ptr<spdlog::logger> m_previous;
    mutable std::mutex m_mutex;
    std::vector<Line> m_lines;
    std::size_t m_taken{0};
};
