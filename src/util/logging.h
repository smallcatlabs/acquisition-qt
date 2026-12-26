// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2025 Tom Holz

#pragma once

#include <QString>

#include <spdlog/spdlog.h>

#include <array>

namespace logging {

    // Opens the log and sends Qt's own warnings and errors to the file too.
    void init(const QString &filename);

    // Gives Qt's messages back to the handler init() found and shuts spdlog
    // down. Nothing may log after it (F29).
    void shutdown();

    struct LevelName
    {
        spdlog::level::level_enum level;
        const char *name;
    };

    // The levels the application offers, by the names it offers them under,
    // quietest first. The Logging menu and the login dialog list these, and
    // --log-level and the documentation name them.
    inline constexpr std::array<LevelName, 7> LEVELS{{{spdlog::level::off, "OFF"},
                                                      {spdlog::level::critical, "FATAL"},
                                                      {spdlog::level::err, "ERROR"},
                                                      {spdlog::level::warn, "WARN"},
                                                      {spdlog::level::info, "INFO"},
                                                      {spdlog::level::debug, "DEBUG"},
                                                      {spdlog::level::trace, "TRACE"}}};
    static_assert(LEVELS.size() == spdlog::level::n_levels, "every level is offered");

    // The level a name gives, ignoring case: a name of LEVELS, or a name
    // spdlog reads ("critical", "warning", "err"), which is what the stored
    // setting holds. Any other name gives the fallback, with a warning.
    spdlog::level::level_enum parseLevel(const QString &name, spdlog::level::level_enum fallback);
} // namespace logging
