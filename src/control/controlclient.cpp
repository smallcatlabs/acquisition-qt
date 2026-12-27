// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "control/controlclient.h"

#include <QCryptographicHash>
#include <QDeadlineTimer>
#include <QDir>
#include <QJsonObject>
#include <QLocalSocket>

QString ControlSocketName(const QDir &data_dir)
{
    // The same directory by any way of writing it; one that is not there
    // yet has no canonical path.
    QString path = data_dir.canonicalPath();
    if (path.isEmpty()) {
        path = QDir::cleanPath(data_dir.absolutePath());
    }
#ifdef Q_OS_WIN
    const QByteArray hash = QCryptographicHash::hash(path.toLower().toUtf8(),
                                                     QCryptographicHash::Sha256);
    return "acquisition-control-" + QString::fromLatin1(hash.toHex().left(32));
#else
    return path + "/control.sock";
#endif
}

QString ControlNotListening(const QDir &data_dir)
{
    return QString("Nothing answers for the data directory %1: Acquisition is not running on it, "
                   "nobody is logged in to it, or its menu entry Settings > Allow local control "
                   "is switched off.")
        .arg(QDir::toNativeSeparators(data_dir.absolutePath()));
}

QString ControlText(const mcp::Called &called)
{
    QStringList texts;
    for (const QJsonValue &part : called.content) {
        if (part.toObject().value("type").toString() == "text") {
            texts << part.toObject().value("text").toString();
        }
    }
    return texts.join('\n');
}

ControlAnswer CallControl(const QDir &data_dir,
                          const QString &tool,
                          const QJsonObject &arguments,
                          std::chrono::milliseconds timeout)
{
    QLocalSocket socket;
    socket.connectToServer(ControlSocketName(data_dir));
    if (!socket.waitForConnected(2000)) {
        return {mcp::Text(ControlNotListening(data_dir), true), false};
    }
    socket.write(mcp::Line(mcp::CallRequest(tool, arguments)));
    const QDeadlineTimer deadline(timeout);
    while (!socket.canReadLine()) {
        if (!socket.waitForReadyRead(int(deadline.remainingTime()))) {
            const QString why = (socket.state() == QLocalSocket::ConnectedState)
                                    ? QString("Acquisition did not answer `%1` within %2 seconds.")
                                          .arg(tool)
                                          .arg(timeout.count() / 1000)
                                    : QString("Acquisition closed the connection before it "
                                              "answered `%1`.")
                                          .arg(tool);
            return {mcp::Text(why, true), true};
        }
    }
    const auto answer = mcp::ReadCallAnswer(socket.readLine());
    if (!answer) {
        return {mcp::Text("Acquisition refused the call: " + answer.error(), true), true};
    }
    return {*answer, true};
}
