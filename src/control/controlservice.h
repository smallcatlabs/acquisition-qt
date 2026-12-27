// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QObject>
#include <QString>

#include "refreshoutcome.h"
#include "util/mcpprotocol.h"

class ItemsManager;
class MainWindow;
class RefreshWorker;
class SessionIdentity;

// What the tools of the control do (controltools.h, which has the rules
// every tool keeps; #930), in the session they are called on. A tool that
// looks reads the session through const access; one that acts goes through
// the window.
class ControlService : public QObject
{
    Q_OBJECT
public:
    ControlService(const SessionIdentity &identity,
                   const ItemsManager &items_manager,
                   const RefreshWorker &items_worker,
                   const MainWindow &main_window,
                   QObject *parent = nullptr);

    // Does the tool, which is one of ControlTools().
    mcp::Called call(const mcp::Tool &tool, const QJsonObject &arguments);

private:
    mcp::Called status() const;

    const SessionIdentity &m_identity;
    const RefreshWorker &m_items_worker;
    const MainWindow &m_main_window;
    // How the last refresh of this run ended: `none` before any did.
    QString m_last_refresh{"none"};
};
