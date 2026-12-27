// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "control/controlservice.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <algorithm>
#include <cmath>
#include <expected>
#include <map>
#include <variant>

#include "buyoutmanager.h"
#include "control/controltools.h"
#include "control/placeselector.h"
#include "itemsmanager.h"
#include "locationinventory.h"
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

    // How many rows a tool answers at most: its argument `limit`, or
    // `unless_given`.
    std::expected<qsizetype, QString> Limit(const QJsonObject &arguments, qsizetype unless_given)
    {
        const QJsonValue given = arguments.value(kLimitArgument);
        if (given.isUndefined()) {
            return unless_given;
        }
        const double limit = given.toDouble(-1);
        if ((limit < 0) || (limit != std::floor(limit))) {
            return std::unexpected(
                QString("`%1` is not a whole number of 0 or more").arg(kLimitArgument));
        }
        return qsizetype(std::min(limit, 1e9));
    }

} // namespace

ControlService::ControlService(const SessionIdentity &identity,
                               const ItemsManager &items_manager,
                               const BuyoutManager &buyout_manager,
                               const RefreshWorker &items_worker,
                               const MainWindow &main_window,
                               QObject *parent)
    : QObject(parent)
    , m_identity(identity)
    , m_items_manager(items_manager)
    , m_buyout_manager(buyout_manager)
    , m_items_worker(items_worker)
    , m_main_window(main_window)
{
    connect(&items_manager,
            &ItemsManager::RefreshFinished,
            this,
            [this](const RefreshOutcome &outcome) { m_last_refresh = Ended(outcome); });
}

mcp::Called ControlService::call(const mcp::Tool &tool, const QJsonObject &arguments)
{
    const ControlTool *known = FindControlTool(tool.name);
    if (!known) {
        return mcp::Text(QString("there is no tool `%1`").arg(tool.name), true);
    }
    // No default: a tool of the table that is not done here does not compile.
    switch (known->id) {
    case ControlToolId::Status:
        return status();
    case ControlToolId::Tabs:
        return tabs(arguments);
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

std::expected<PlaceSelection, QString> ControlService::selectPlaces(const QJsonObject &arguments) const
{
    return SelectPlaces(arguments.value(PlacesArgument().name),
                        m_items_manager.locationInventory(),
                        [this](const ItemLocation &place) {
                            return m_buyout_manager.GetRefreshChecked(place);
                        });
}

mcp::Called ControlService::tabs(const QJsonObject &arguments) const
{
    const auto selected = selectPlaces(arguments);
    if (!selected) {
        return mcp::Text(selected.error(), true);
    }
    const auto limit = Limit(arguments, 100);
    if (!limit) {
        return mcp::Text(limit.error(), true);
    }

    // An item is of the place it is shown under.
    std::map<LocationInventory::Key, int> held;
    for (const auto &item : m_items_manager.items()) {
        ++held[LocationInventory::KeyFor(item->location())];
    }

    const LocationInventory &inventory = m_items_manager.locationInventory();
    QJsonArray rows;
    for (const ItemLocation &place : selected->places) {
        if (rows.size() == *limit) {
            break;
        }
        QJsonObject row{{"name", PlaceName(place)},
                        {"type", PlaceType(place)},
                        {"checked", m_buyout_manager.GetRefreshChecked(place)},
                        {"locked", m_buyout_manager.GetRefreshLocked(place)},
                        {"items", held[LocationInventory::KeyFor(place)]}};
        if (const ItemLocation *folder = PlaceFolder(place, inventory)) {
            row.insert("folder", PlaceName(*folder));
        }
        rows.append(row);
    }
    return Json({{"matched", qint64(selected->places.size())},
                 {"matched_nothing", selected->matched_nothing},
                 {"left_out", qint64(selected->places.size()) - rows.size()},
                 {"places", rows}});
}
