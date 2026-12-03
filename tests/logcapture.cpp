// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "logcapture.h"

#include <atomic>
#include <cstddef>
#include <mutex>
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

struct LogCapture::State
{
    explicit State(Observer line_observer)
        : observer(std::move(line_observer))
    {}

    void add(Line line)
    {
        {
            const std::scoped_lock lock(mutex);
            lines.push_back(line);
        }
        // Outside the lock, so that an observer can read the capture.
        if (observer) {
            observer(line);
        }
    }

    const Observer observer;
    std::mutex mutex;
    std::vector<Line> lines;
    std::size_t taken{0};
};

QString LogCapture::Line::withLevel() const
{
    const auto name = spdlog::level::to_string_view(level);
    return QString("[%1] %2").arg(QString::fromUtf8(name.data(), qsizetype(name.size())), text);
}

LogCapture::LogCapture(spdlog::level::level_enum floor, Observer observer)
    : m_name(nextLoggerName())
    , m_state(std::make_shared<State>(std::move(observer)))
    , m_previous(spdlog::default_logger())
{
    // The sink does not own the state: the logger can outlive the capture in
    // the hands of a caller that kept it, and what it is given then is
    // dropped.
    auto sink = std::make_shared<spdlog::sinks::callback_sink_mt>(
        [observed = std::weak_ptr<State>(m_state)](const spdlog::details::log_msg &message) {
            if (const std::shared_ptr<State> state = observed.lock()) {
                state->add(
                    {message.level,
                     QString::fromUtf8(message.payload.data(), qsizetype(message.payload.size()))});
            }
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
    const std::scoped_lock lock(m_state->mutex);
    return m_state->lines;
}

std::vector<LogCapture::Line> LogCapture::take()
{
    const std::scoped_lock lock(m_state->mutex);
    std::vector<Line> taken(m_state->lines.begin() + static_cast<std::ptrdiff_t>(m_state->taken),
                            m_state->lines.end());
    m_state->taken = m_state->lines.size();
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
