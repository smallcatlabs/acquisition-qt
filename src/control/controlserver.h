// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QLocalServer>
#include <QObject>
#include <QString>

#include "util/mcpprotocol.h"

class QDir;
class QLocalSocket;

class AppSettings;

// The application's end of the control (controltools.h, #930): the local
// socket a session listens on while the user allows it, on which a client
// calls the tools, a message a line (util/mcpprotocol.h). A call has a
// connection of its own (CallControl), and a tool may answer later: every
// other connection is read and answered meanwhile.
//
// It listens or it does not, and the setting says which: on at the start if
// the setting was left on, and switched by setAllowed(), which the window's
// menu entry calls. Only the user who runs Acquisition may connect. One
// process holds a data directory (LockDataDirectory), so a socket found
// there when listening starts was left by a process that is gone, and is
// removed. Where it cannot listen (its directory cannot be made or kept to
// its owner, or the path is too long for a socket's address) it logs why,
// problem() says why, and it is off in the settings too, at the start as at
// the menu entry: the setting is never on where the control does not listen.
class ControlServer : public QObject
{
    Q_OBJECT
public:
    // `call` does a tool (ControlService::call). An answer it gives after
    // its client has left, or after the control was switched off, is dropped.
    ControlServer(AppSettings &settings,
                  const QDir &data_dir,
                  mcp::Protocol::Call call,
                  QObject *parent = nullptr);
    ~ControlServer() override;

    // The user allows the control, or no longer does. What is kept in the
    // settings is what took effect: off, where it could not listen.
    void setAllowed(bool allowed);

    bool isListening() const { return m_server.isListening(); }
    // The tool called last; empty before any call.
    const QString &lastTool() const { return m_last_tool; }
    // Why it does not listen though the user allows it; empty otherwise.
    const QString &problem() const { return m_problem; }

signals:
    // It listens now, or no longer does, or a tool was called.
    void changed();

private:
    void listen();
    void accept();
    void read(QLocalSocket &socket);

    AppSettings &m_settings;
    const QString m_name;
    mcp::Protocol m_protocol;
    QLocalServer m_server;
    QString m_last_tool;
    QString m_problem;
};
