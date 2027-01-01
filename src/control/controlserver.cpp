// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "control/controlserver.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLocalSocket>
#include <QPointer>

#include <spdlog/spdlog.h>

#include "appsettings.h"
#include "control/controlclient.h"
#include "control/controltools.h"
#include "util/spdlog_qt.h" // IWYU pragma: keep

namespace {

    // No message of a client is as long as this; one that is, is not read.
    constexpr qint64 kLongestLine = 1024 * 1024;

} // namespace

ControlServer::ControlServer(AppSettings &settings,
                             const QDir &data_dir,
                             mcp::Protocol::Call call,
                             QObject *parent)
    : QObject(parent)
    , m_settings(settings)
    , m_name(controlSocketName(data_dir))
    , m_protocol(controlServerInfo(),
                 controlToolList(),
                 [this, call = std::move(call)](const mcp::Tool &tool,
                                                const QJsonObject &arguments,
                                                mcp::Protocol::Answer answer) {
                     m_last_tool = tool.name;
                     emit changed();
                     call(tool, arguments, std::move(answer));
                 })
{
    m_server.setSocketOptions(QLocalServer::UserAccessOption);
    connect(&m_server, &QLocalServer::newConnection, this, &ControlServer::accept);
    // Left on: switched on as the menu entry switches it on, so the setting
    // is written in one place.
    if (m_settings.localControl.get()) {
        setAllowed(true);
    }
}

ControlServer::~ControlServer() = default;

void ControlServer::setAllowed(bool allowed)
{
    if (allowed && !m_server.isListening()) {
        listen();
    } else if (!allowed) {
        m_problem.clear();
        // Whoever is connected is answered no more.
        for (QLocalSocket *socket : findChildren<QLocalSocket *>()) {
            socket->abort();
        }
        if (m_server.isListening()) {
            m_server.close();
            spdlog::info("Control: no longer listening");
        }
    }
    // The setting is what took effect, at the start as at the menu entry: a
    // control that does not listen is off in the settings, so the entry and
    // the setting never disagree, and no later login listens where the user
    // has not seen the control on.
    m_settings.localControl.set(m_server.isListening());
    emit changed();
}

void ControlServer::listen()
{
    m_problem.clear();
#ifndef Q_OS_WIN
    // The socket's directory is the control's own, and its owner's alone
    // (controlSocketName has the rule and its reason).
    const QString directory = QFileInfo(m_name).absolutePath();
    if (!QDir().mkpath(directory)) {
        m_problem = QString("cannot make the directory %1").arg(directory);
    } else if (!QFile::setPermissions(directory,
                                      QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner)) {
        m_problem = QString("cannot keep the directory %1 to its owner").arg(directory);
    }
#endif
    if (m_problem.isEmpty()) {
        QLocalServer::removeServer(m_name);
        if (!m_server.listen(m_name)) {
            m_problem = m_server.errorString();
#ifndef Q_OS_WIN
            // Qt says "Name error" of a path the system does not take, most
            // often one too long for a socket's address.
            m_problem += QString("; the socket's path is %1 bytes long, and the system allows "
                                 "about 100")
                             .arg(m_name.toLocal8Bit().size());
#endif
        }
    }
    if (m_problem.isEmpty()) {
        spdlog::info("Control: listening on {}", m_name);
    } else {
        spdlog::error("Control: cannot listen on {}: {}", m_name, m_problem);
    }
}

void ControlServer::accept()
{
    while (QLocalSocket *socket = m_server.nextPendingConnection()) {
        socket->setParent(this);
        connect(socket, &QLocalSocket::readyRead, this, [this, socket] { read(*socket); });
        connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
    }
}

void ControlServer::read(QLocalSocket &socket)
{
    while (socket.canReadLine()) {
        const QByteArray line = socket.readLine().trimmed();
        if (line.isEmpty()) {
            continue;
        }
        // A call may answer later (mcp::Protocol::Call), while this and
        // every other connection are read and answered. Its client may have
        // left by then, or the control been switched off: the answer is
        // then nobody's, and is dropped.
        m_protocol.message(line, [client = QPointer(&socket)](const QJsonObject &answer) {
            if (client && (client->state() == QLocalSocket::ConnectedState)) {
                client->write(mcp::line(answer));
            }
        });
    }
    if (socket.bytesAvailable() > kLongestLine) {
        spdlog::warn("Control: a client sent a line that does not end; it is disconnected");
        socket.abort();
    }
}
