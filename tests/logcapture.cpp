// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "logcapture.h"

#include <atomic>
#include <utility>

#include <spdlog/logger.h>
#include <spdlog/sinks/callback_sink.h>
#include <spdlog/spdlog.h>

namespace {

    // A name no other capture of this process has.
    std::string nextLoggerName()
    {
        static std::atomic<unsigned> made{0};
        return "log-capture-" + std::to_string(++made);
    }

} // namespace

QString LogCapture::Line::withLevel() const
{
    const auto name = spdlog::level::to_string_view(level);
    return QString("[%1] %2").arg(QString::fromUtf8(name.data(), qsizetype(name.size())), text);
}

LogCapture::LogCapture(spdlog::level::level_enum floor, Observer observer)
    : m_name(nextLoggerName())
    , m_observer(std::move(observer))
    , m_previous(spdlog::default_logger())
{
    auto sink = std::make_shared<spdlog::sinks::callback_sink_mt>(
        [this](const spdlog::details::log_msg &message) {
            add({message.level,
                 QString::fromUtf8(message.payload.data(), qsizetype(message.payload.size()))});
        });
    auto logger = std::make_shared<spdlog::logger>(m_name, std::move(sink));
    logger->set_level(floor);
    spdlog::set_default_logger(std::move(logger));
}

LogCapture::~LogCapture()
{
    // In this order: dropping the name of the default logger would leave
    // spdlog with no default logger.
    spdlog::set_default_logger(std::move(m_previous));
    spdlog::drop(m_name);
}

std::vector<LogCapture::Line> LogCapture::lines() const
{
    const std::scoped_lock lock(m_mutex);
    return m_lines;
}

std::vector<LogCapture::Line> LogCapture::take()
{
    const std::scoped_lock lock(m_mutex);
    std::vector<Line> taken(m_lines.begin() + static_cast<std::ptrdiff_t>(m_taken), m_lines.end());
    m_taken = m_lines.size();
    return taken;
}

QStringList LogCapture::withLevels(const std::vector<Line> &lines)
{
    QStringList out;
    for (const Line &line : lines) {
        out << line.withLevel();
    }
    return out;
}

void LogCapture::add(Line line)
{
    {
        const std::scoped_lock lock(m_mutex);
        m_lines.push_back(line);
    }
    // Outside the lock, so that an observer can read the capture.
    if (m_observer) {
        m_observer(line);
    }
}
