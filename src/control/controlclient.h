// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QString>

#include <chrono>

#include "util/mcpprotocol.h"

class QDir;
class QJsonObject;

// The client's end of the control (controltools.h, #930): where the running
// application listens, and how a tool of it is called.

// The name of the local socket of the Acquisition that holds `data_dir`.
// One process holds a data directory (LockDataDirectory), so the directory
// names the application. Where a local socket is a file it lies in the
// directory itself, which both ends know whatever their environment says of
// temporary files; on Windows, where it is a pipe, the name is made from the
// directory's path.
QString ControlSocketName(const QDir &data_dir);

// What a caller is told when nothing listens for `data_dir`, in one sentence.
QString ControlNotListening(const QDir &data_dir);

// What a tool answered, as text: its texts, one after the other.
QString ControlText(const mcp::Called &called);

struct ControlAnswer
{
    // What the tool answered, or why there is no answer.
    mcp::Called called;
    // False when nothing listens for the data directory: `called` is then
    // ControlNotListening, marked as failed.
    bool reached = false;
};

// Calls `tool` of the Acquisition that holds `data_dir` and waits for its
// answer, at most `timeout`. Blocks: for a process that is not the
// application itself.
ControlAnswer CallControl(const QDir &data_dir,
                          const QString &tool,
                          const QJsonObject &arguments,
                          std::chrono::milliseconds timeout = std::chrono::seconds(30));
