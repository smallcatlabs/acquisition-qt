// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QString>
#include <QStringList>

#include <chrono>
#include <optional>

#include "util/mcpprotocol.h"

class QDir;
class QJsonObject;

// The client's end of the control (controltools.h, #930): where the running
// application listens, how a tool of it is called, and the two modes of the
// `acquisition` executable that do so, `control` and `mcp`.

// The name of the local socket of the Acquisition that holds `data_dir`.
// One process holds a data directory (LockDataDirectory), so the directory
// names the application, and both ends know it whatever their environment
// says of temporary files.
//
// Where a local socket is a file (Unix) it is `control/socket` in the data
// directory. The rule: the socket lies in a directory the control makes
// itself and lets nobody but its owner into (ControlServer does both before
// it listens, or does not listen). A socket file's own permissions keep
// nobody out on every system: Qt says of QLocalServer::SocketOption that
// macOS and others "do not honor file permissions for Unix domain sockets",
// and a directory's permissions hold on all of them. The directory holds
// nothing but the socket, so a socket left there by a process that is gone
// can be removed without touching anything of somebody's.
//
// On Windows, where it is a pipe, the name is made from the directory's
// path, and the pipe's own access option keeps other users out.
QString controlSocketName(const QDir &data_dir);

// What a caller is told when nothing listens for `data_dir`, in one sentence.
QString controlNotListening(const QDir &data_dir);

// What a tool answered, as text: its texts, one after the other.
QString controlText(const mcp::Called &called);

// How a call ended: one of these, and what `control` exits with is read from
// it (ControlEndingOf).
enum class ControlOutcome {
    // Nothing listens for the data directory: nothing was asked of anybody.
    NotListening,
    // Acquisition took the call and did not answer it, in time or because
    // the connection closed: whether it was done is not known.
    Unanswered,
    // Acquisition answered: what the tool says, or that it could not.
    Answered,
};

struct ControlAnswer
{
    // What the tool answered, or, marked as failed, the sentence that says
    // why there is no answer.
    mcp::Called called;
    ControlOutcome outcome = ControlOutcome::NotListening;
};

// Calls `tool` of the Acquisition that holds `data_dir` and waits for its
// answer, at most `timeout`. Blocks: for a process that is not the
// application itself.
ControlAnswer callControl(const QDir &data_dir,
                          const QString &tool,
                          const QJsonObject &arguments,
                          std::chrono::milliseconds timeout = std::chrono::seconds(30));

// The modes: the first argument of the command line says which.
//
//   acquisition control [<tool> [<arguments>]] [--data-dir <directory>]
//   acquisition mcp [--data-dir <directory>]
//
// `control` calls one tool and prints what it answers; with no tool it prints
// the help, from the table of the tools. `mcp` is a Model Context Protocol
// server on standard input and output: it lists the tools itself, since a
// client lists them once, when it starts the server, and Acquisition may be
// started later; only a call goes to the running application, each on a
// connection of its own and, since a tool may keep its answer for a while
// (`wait`), on a thread of its own: the answers are written as they come, in
// whichever order, and the answers still owed when the input ends are waited
// for. Both answer the tool `help` themselves
// (ControlHelpAnswer): it is the table in full, and needs no application.
// Its one topic that is not of the table, the filters a search can ask, goes
// to the application as a call does.
enum class ControlMode { Control, Mcp };
std::optional<ControlMode> controlModeOf(int argc, char *argv[]);

// The help of `control`, for the system it runs on. Its example of a call
// with arguments is quoted as that system's shells take it, which is what
// `windows_shells` says: a test asks for both.
QString controlHelp();
QString controlHelp(bool windows_shells);

// What `control` exits with.
constexpr int kControlAnswered = 0;     // the tool answered
constexpr int kControlToolFailed = 1;   // the tool answered that it could not
constexpr int kControlUsage = 2;        // the command line names no such tool, or is not understood
constexpr int kControlNotListening = 3; // nothing listens for the data directory
// Acquisition took the call and did not answer it: no answer in time, or the
// connection closed. A status of its own (#967): a script may try again
// where a tool refused nothing, and may not take the thing for undone.
constexpr int kControlUnanswered = 4;

// How `control` ends for an answer: its exit status, and where its text is
// printed. Standard output holds what a tool said and nothing else; a
// sentence about a call that no tool answered goes to standard error.
struct ControlEnding
{
    int status = kControlAnswered;
    bool on_standard_output = true;
};
ControlEnding controlEndingOf(const ControlAnswer &answer);

// Runs a mode and returns the exit status. `arguments` are the command
// line's after the mode; `default_data_dir` is the application's own.
int runControlMode(ControlMode mode, const QStringList &arguments, const QString &default_data_dir);
