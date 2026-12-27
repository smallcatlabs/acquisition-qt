// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "control/controlservice.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStringList>

#include <algorithm>
#include <cmath>
#include <expected>
#include <iterator>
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

    // A value as JSON without a space or a line break.
    QString Compact(const QJsonValue &value)
    {
        const QByteArray listed = QJsonDocument(QJsonArray{value}).toJson(QJsonDocument::Compact);
        return QString::fromUtf8(listed.sliced(1, listed.size() - 2));
    }

    // An answer that is one JSON object, as every tool writes it: a key a
    // line, and where a key holds a list, a line for each thing listed, so
    // that a row of an answer with rows is one line.
    mcp::Called Json(const QJsonObject &object)
    {
        QStringList lines{"{"};
        for (auto key = object.begin(); key != object.end(); ++key) {
            const QString end = (std::next(key) == object.end()) ? "" : ",";
            const QString name = QString("    %1: ").arg(Compact(key.key()));
            const QJsonArray listed = key.value().toArray();
            if (listed.isEmpty()) {
                lines << name + Compact(key.value()) + end;
                continue;
            }
            lines << name + "[";
            for (qsizetype i = 0; i < listed.size(); ++i) {
                lines << "        " + Compact(listed.at(i)) + ((i + 1 < listed.size()) ? "," : "");
            }
            lines << "    ]" + end;
        }
        lines << "}";
        return mcp::Text(lines.join('\n'));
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
        if (!IsGiven(given)) {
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

    // An item is of the place it is shown under. The items are counted in
    // one pass over the published collection, as a snapshot's consumer may
    // (ItemsManager::items), and only where a row will say a count.
    std::map<LocationInventory::Key, int> held;
    if (*limit > 0 && !selected->places.empty()) {
        for (const auto &item : m_items_manager.items()) {
            ++held[LocationInventory::KeyFor(item->location())];
        }
    }

    const LocationInventory &inventory = m_items_manager.locationInventory();
    QJsonArray rows;
    for (const ItemLocation &place : selected->places) {
        if (rows.size() == *limit) {
            break;
        }
        QJsonObject row{{"id", place.id()},
                        {"name", PlaceName(place)},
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
