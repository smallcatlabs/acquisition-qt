// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2025 Tom Holz

#include "util/logging.h"

#include <QtLogging>

#include <memory>
#include <mutex>
#include <utility>

#include <sentry.h>
#include <spdlog/sinks/callback_sink.h>
#include <spdlog/sinks/dist_sink.h>
#include <spdlog/sinks/rotating_file_sink.h>

#if defined(_WIN32) && !defined(SPDLOG_WCHAR_FILENAMES)
#error "spdlog must be built with SPDLOG_WCHAR_FILENAMES on Windows (#288)"
#endif

#ifdef _WIN32
#include <spdlog/sinks/msvc_sink.h>
#else
#include <spdlog/sinks/stdout_color_sinks.h>
#endif

#include "util/spdlog_qt.h" // IWYU pragma: keep

constexpr int MAX_FILES = 20;

constexpr int MAX_LOG_SIZE = 10 * 1024 * 1024; // 10MB

#ifdef Q_OS_WIN
// Visual Studio debug output on Windows
using DEBUG_SINK = spdlog::sinks::msvc_sink_mt;
#else
// Debug console output sink for macOS/Linux)
using DEBUG_SINK = spdlog::sinks::stdout_color_sink_mt;
#endif

namespace {

    // The handler that was there before ours: Qt's own, which prints to the
    // console, or Qt Test's.
    QtMessageHandler next_handler = nullptr;

    // The logger for Qt's messages. It is kept here, as spdlog::get() takes the
    // registry's lock: the periodic flush holds that while it waits for the log
    // panel's, and a warning raised under the panel's would wait for it in turn.
    std::mutex qt_logger_mutex;
    std::shared_ptr<spdlog::logger> qt_logger;

    std::shared_ptr<spdlog::logger> qtLogger()
    {
        const std::lock_guard lock(qt_logger_mutex);
        return qt_logger;
    }

    void setQtLogger(std::shared_ptr<spdlog::logger> logger)
    {
        const std::lock_guard lock(qt_logger_mutex);
        qt_logger = std::move(logger);
    }

    // Writes Qt's warnings and errors to the log file, then hands every message
    // on. Qt aborts after a fatal one, when this returns.
    void logQtMessage(QtMsgType type, const QMessageLogContext &context, const QString &message)
    {
        const auto level = (type == QtWarningMsg)    ? spdlog::level::warn
                           : (type == QtCriticalMsg) ? spdlog::level::err
                           : (type == QtFatalMsg)    ? spdlog::level::critical
                                                     : spdlog::level::off;
        const auto logger = qtLogger();
        if (logger && level != spdlog::level::off) {
            // Cut at a '?': when no browser opens, Qt prints the address of
            // the login page, and its query holds the login's state.
            logger->log(level, "Qt: {}: {}", context.category, message.section('?', 0, 0));
        }
        next_handler(type, context, message);
    }

} // namespace

void logging::init(const QString &filename)
{
    // Create a debug sink for the c
    auto debug_sink = std::make_shared<DEBUG_SINK>();
    debug_sink->set_level(spdlog::level::trace);

    // Create a file sink for the log file. On Windows spdlog opens it, and
    // renames it on rotation, by a wide path; a narrow one would be read in
    // the ANSI code page, not as UTF-8 (#288).
#ifdef Q_OS_WIN
    const spdlog::filename_t path = filename.toStdWString();
#else
    const spdlog::filename_t path = filename.toStdString();
#endif
    auto file_sink = std::make_shared<spdlog::sinks::rotating_file_sink_mt>(path,
                                                                            MAX_LOG_SIZE,
                                                                            MAX_FILES);
    file_sink->set_level(spdlog::level::trace);

    /* TBD:
    // Create a sink for sentry (but only capture errors)
    auto sentry_sink = std::make_shared<spdlog::sinks::callback_sink_mt>(
        [](const spdlog::details::log_msg &msg) {
            // Make absolutely sure we are only logging errors and fatal errors,
            // since there seems to be no way to filter sentry logs, e.g. to only
            // report the X latest log messages.
            if (msg.level >= spdlog::level::err) {
                std::string payload{msg.payload.data(), msg.payload.size()};
                sentry_log_error(payload.c_str());
            }
        });
    sentry_sink->set_level(spdlog::level::err);
    */

    // Create a permanent hub for sinks that come and go with UI objects
    // (LogPanel). The logger's own sink vector is not synchronized, so it
    // must never be mutated while other threads may be logging; the dist
    // sink's add_sink/remove_sink share the delivery mutex, which makes
    // attach and detach safe at any time (F42).
    auto ui_sink_hub = std::make_shared<spdlog::sinks::dist_sink_mt>();
    ui_sink_hub->set_level(spdlog::level::warn); // raise if a sub-sink needs lower

    // Create sinks vector
    std::vector<spdlog::sink_ptr> sinks = {
        debug_sink,
        file_sink,
        ui_sink_hub,
        // sentry_sink,
    };

    // Create logger with both sinks
    auto logger = std::make_shared<spdlog::logger>("main", sinks.begin(), sinks.end());

    spdlog::set_default_logger(logger);

    // Qt's messages have a logger of their own, for the file alone. The log
    // panel writes to a widget while its sink is locked; a warning Qt raised
    // there would come back to that sink and wait for itself. It is registered
    // so that the level and the flushing set for the log hold for it too.
    const auto for_qt = std::make_shared<spdlog::logger>("qt", file_sink);
    spdlog::register_or_replace(for_qt);
    setQtLogger(for_qt);

    spdlog::set_pattern("[%Y-%m-%d %H:%M:%S.%e] [%l] %v");

    // Another thread may send a message as soon as ours is installed, so the
    // previous handler is known before that.
    next_handler = qInstallMessageHandler(nullptr);
    qInstallMessageHandler(logQtMessage);
}

void logging::shutdown()
{
    qInstallMessageHandler(next_handler);
    setQtLogger(nullptr);
    spdlog::shutdown();
}

spdlog::level::level_enum logging::parseLevel(const QString &name,
                                              spdlog::level::level_enum fallback)
{
    const QString key = name.trimmed();
    for (const auto &[level, offered] : LEVELS) {
        if (key.compare(QLatin1StringView(offered), Qt::CaseInsensitive) == 0) {
            return level;
        }
    }
    // spdlog's own names are read as before: the stored setting holds them.
    // Its from_str() is case-sensitive and gives 'off' for a name it does not
    // know; "off" itself is a name of LEVELS.
    const auto level = spdlog::level::from_str(key.toLower().toStdString());
    if (level != spdlog::level::off) {
        return level;
    }
    spdlog::warn("Unknown logging level '{}'; using {}",
                 name,
                 spdlog::level::to_string_view(fallback));
    return fallback;
}
