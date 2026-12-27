// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "control/controlservice.h"

#include <QAction>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStringList>
#include <QVariant>

#include <algorithm>
#include <cmath>
#include <expected>
#include <iterator>
#include <map>
#include <memory>
#include <variant>

#include "bucket.h"
#include "buyoutmanager.h"
#include "column.h"
#include "control/controltools.h"
#include "control/placeselector.h"
#include "item.h"
#include "itemsmanager.h"
#include "locationinventory.h"
#include "poe/realm.h"
#include "refreshworker.h"
#include "search.h"
#include "sessionidentity.h"
#include "shop.h"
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

    // An item as a row of an answer: its id, the place it is shown under,
    // and what each column of the window's item list says of it, under the
    // column's heading. The columns are the search's, which are the window's
    // (Search::columns), so a column added there is a key here and nothing
    // describes an item a second time. A column that says nothing of the
    // item is left out.
    QJsonObject ItemRow(const Search &search, const Item &item, const ItemLocation &place)
    {
        QJsonObject row{{"id", item.id()}, {"place", PlaceName(place)}, {"place_id", place.id()}};
        QString heading;
        for (const auto &column : search.columns()) {
            // A column without a heading goes on from the one before it:
            // the second and third of an item's elemental damages.
            if (const QString name = column->name(); !name.isEmpty()) {
                heading = name;
            }
            const QVariant said = column->value(item);
            if (said.toString().isEmpty()) {
                continue;
            }
            const auto before = row.constFind(heading);
            row.insert(heading,
                       (before == row.constEnd())
                           ? QJsonValue::fromVariant(said)
                           : QJsonValue(before->toString() + ", " + said.toString()));
        }
        return row;
    }

} // namespace

ControlService::ControlService(const SessionIdentity &identity,
                               const ItemsManager &items_manager,
                               const BuyoutManager &buyout_manager,
                               const RefreshWorker &items_worker,
                               const Shop &shop,
                               MainWindow &main_window,
                               QObject *parent)
    : QObject(parent)
    , m_identity(identity)
    , m_items_manager(items_manager)
    , m_buyout_manager(buyout_manager)
    , m_items_worker(items_worker)
    , m_shop(shop)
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
    case ControlToolId::Menu:
        return menu(arguments);
    case ControlToolId::Items:
        return items(arguments);
    }
    return mcp::Text(QString("the tool `%1` is not done").arg(tool.name), true);
}

mcp::Called ControlService::status() const
{
    QJsonObject answer{{"account", m_identity.account()},
                       {"realm", m_identity.realm()},
                       {"league", m_identity.league()},
                       {"status", m_main_window.StatusLine()},
                       {"refresh_running", m_items_worker.isRefreshing()},
                       {"last_refresh", m_last_refresh}};
    // Whether a refresh that ends clean posts the forum shop
    // (Shop::OnRefreshFinished), also one a tool starts. A session whose
    // realm serves no stashes has no shop to post (#643), whatever the
    // setting says, which every session shares.
    if (poe::RealmServes(m_identity.realm(), poe::RealmService::Stashes)) {
        answer.insert("automatic_shop_update", m_shop.auto_update());
    }
    return Json(answer);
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

QAction *ControlService::servedAction(const QString &name) const
{
    return ControlMenuActions().contains(name) ? m_main_window.findChild<QAction *>(name) : nullptr;
}

mcp::Called ControlService::menu(const QJsonObject &arguments)
{
    const QJsonValue given = arguments.value(kActionArgument);
    if (!IsGiven(given)) {
        QJsonArray rows;
        for (const QString &name : ControlMenuActions()) {
            if (const QAction *action = servedAction(name)) {
                QJsonObject row{{"name", name},
                                {"text", action->text()},
                                {"enabled", action->isEnabled()}};
                if (action->isCheckable()) {
                    row.insert("checked", action->isChecked());
                }
                rows.append(row);
            }
        }
        return Json({{"actions", rows}});
    }

    // What is no text is no name, and is said as it was written.
    const QString name = given.isString() ? given.toString() : Compact(given);
    QAction *action = servedAction(name);
    if (!action) {
        return mcp::Text(QString("menu serves no action `%1`: it serves `%2`")
                             .arg(name, ControlMenuActions().join("`, `")),
                         true);
    }
    if (!action->isEnabled()) {
        return mcp::Text(QString("`%1` (%2) is not enabled in the window now, so it was not "
                                 "triggered")
                             .arg(name, action->text()),
                         true);
    }
    // Queued, so that the answer goes out before anything the action opens:
    // an action that asks or says something opens its dialog in front of the
    // user and returns when the user has answered, and this tool has no way
    // to answer it.
    QMetaObject::invokeMethod(action, &QAction::trigger, Qt::QueuedConnection);
    return Json(
        {{"triggered", name}, {"text", action->text()}, {"then", "status says what follows"}});
}

mcp::Called ControlService::items(const QJsonObject &arguments) const
{
    const auto selected = selectPlaces(arguments);
    if (!selected) {
        return mcp::Text(selected.error(), true);
    }
    const auto limit = Limit(arguments, 100);
    if (!limit) {
        return mcp::Text(limit.error(), true);
    }

    // A search of the control's own over the published items, built for
    // this call and dropped after it: it is no search tab of the window,
    // which neither shows nor stores it (MainWindow::MakeSearch), and no
    // refresh reaches it. No filter of it is set, so every place has its
    // bucket, with the items the window shows under that place.
    const std::unique_ptr<Search> search = m_main_window.MakeSearch();
    search->FilterItems(m_items_manager.items());

    qint64 matched = 0;
    QJsonArray rows;
    for (const ItemLocation &place : selected->places) {
        const int bucket = search->rowForKey(LocationInventory::KeyFor(place));
        if (bucket < 0) {
            continue;
        }
        const Items &held = search->bucket(bucket).items();
        matched += qint64(held.size());
        for (const auto &item : held) {
            if (rows.size() == *limit) {
                break;
            }
            rows.append(ItemRow(*search, *item, place));
        }
    }
    return Json({{"matched", matched},
                 {"matched_nothing", selected->matched_nothing},
                 {"left_out", matched - rows.size()},
                 {"items", rows}});
}
