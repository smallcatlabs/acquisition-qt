// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "control/controlservice.h"

#include <QJsonDocument>
#include <QJsonObject>

#include <variant>

#include "control/controltools.h"
#include "itemsmanager.h"
#include "refreshworker.h"
#include "sessionidentity.h"
#include "ui/mainwindow.h"

namespace {

    // An answer that is one JSON object, a key a line.
    mcp::Called Json(const QJsonObject &object)
    {
        return mcp::Text(
            QString::fromUtf8(QJsonDocument(object).toJson(QJsonDocument::Indented)).trimmed());
    }

    QString Ended(const RefreshOutcome &outcome)
    {
        if (const auto *completed = std::get_if<CompletedRefresh>(&outcome)) {
            return completed->skipped.empty()
                       ? QString("clean")
                       : QString("completed, %1 skipped").arg(completed->skipped.size());
        }
        return "failed";
    }

} // namespace

ControlService::ControlService(const SessionIdentity &identity,
                               const ItemsManager &items_manager,
                               const RefreshWorker &items_worker,
                               const MainWindow &main_window,
                               QObject *parent)
    : QObject(parent)
    , m_identity(identity)
    , m_items_worker(items_worker)
    , m_main_window(main_window)
{
    connect(&items_manager,
            &ItemsManager::RefreshFinished,
            this,
            [this](const RefreshOutcome &outcome) { m_last_refresh = Ended(outcome); });
}

mcp::Called ControlService::call(const mcp::Tool &tool, const QJsonObject &)
{
    const ControlTool *known = FindControlTool(tool.name);
    if (!known) {
        return mcp::Text(QString("there is no tool `%1`").arg(tool.name), true);
    }
    // No default: a tool of the table that is not done here does not compile.
    switch (known->id) {
    case ControlToolId::Status:
        return status();
    }
    return mcp::Text(QString("the tool `%1` is not done").arg(tool.name), true);
}

mcp::Called ControlService::status() const
{
    return Json({{"account", m_identity.account()},
                 {"realm", m_identity.realm()},
                 {"league", m_identity.league()},
                 {"status", m_main_window.StatusLine()},
                 {"refresh_running", m_items_worker.isRefreshing()},
                 {"last_refresh", m_last_refresh}});
}
