// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "shopupdate.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <algorithm>
#include <map>
#include <tuple>

#include "itemlocation.h"

namespace {

    // The version of the stored form. A value of another version is not read:
    // it is treated as no post recorded, and said so.
    constexpr int kStoredVersion = 1;

    // "1 item", "3 items".
    QString Count(qsizetype n, const char *singular, const char *plural)
    {
        return QString("%1 %2").arg(n).arg(n == 1 ? singular : plural);
    }

    QString Items(qsizetype n)
    {
        return Count(n, "item", "items");
    }

    QString Trigger(ShopUpdate::Trigger trigger)
    {
        return trigger == ShopUpdate::Trigger::Automatic ? "automatic" : "by hand";
    }

    // Ordered by location, then name, then id: what one tab lost reads as
    // one run.
    bool ByLocation(const PostedItem &a, const PostedItem &b)
    {
        return std::tie(a.location, a.name, a.id) < std::tie(b.location, b.name, b.id);
    }

    // A reason as one sentence: a refusal's reason is a phrase, a failure's
    // the message the user is shown, which may run over lines.
    QString Sentence(const QString &reason)
    {
        QString text = reason.simplified();
        if (!text.isEmpty() && !text.endsWith('.') && !text.endsWith('"')) {
            text += '.';
        }
        return text;
    }

    bool ById(const PostedItem &a, const PostedItem &b)
    {
        return std::tie(a.id, a.location, a.price, a.name)
               < std::tie(b.id, b.location, b.price, b.name);
    }

    // One item per id: mid-refresh an id can be published twice (an item
    // moved, M2 D6), and both copies are posted; the comparison takes the
    // first by ById's order.
    std::map<QString, const PostedItem *> ByIdOnce(const ShopPost &post)
    {
        std::map<QString, const PostedItem *> items;
        for (const auto &item : post.items) {
            items.try_emplace(item.id, &item);
        }
        return items;
    }

    QString Line(const char *what, const PostedItem &item)
    {
        return QString("%1 \"%2\", %3, %4").arg(what, item.name, item.price, item.location);
    }

} // namespace

QString PostedLocation(const ItemLocation &location)
{
    switch (location.type()) {
    case ItemLocationType::STASH:
        return QString("tab \"%1\"").arg(location.tab_label());
    case ItemLocationType::CHARACTER:
        return QString("character \"%1\"").arg(location.character());
    }
    return location.GetHeader();
}

ShopPost PostOfRenderedShop(const RenderedShop &rendered, qsizetype threads, qint64 posted_at)
{
    ShopPost post;
    post.posted_at = posted_at;
    for (const auto &[item, page] : rendered.listed) {
        if (page < threads) {
            post.items.push_back(
                {item.id, item.pretty_name, item.buyout.AsText(), PostedLocation(item.location)});
        }
    }
    std::sort(post.items.begin(), post.items.end(), ById);
    return post;
}

// {"version":1,"posted_at":<seconds>,"tabs":[{"location":<name>,
// "items":[[<id>,<name>,<price>],...]},...]}: each location is written
// once, so the weight of a post is mostly its items' ids.
QString WriteShopPost(const ShopPost &post)
{
    std::map<QString, QJsonArray> by_location;
    for (const auto &item : post.items) {
        by_location[item.location].append(QJsonArray{item.id, item.name, item.price});
    }
    QJsonArray tabs;
    for (const auto &[location, items] : by_location) {
        tabs.append(QJsonObject{{"location", location}, {"items", items}});
    }
    const QJsonObject stored{{"version", kStoredVersion},
                             {"posted_at", post.posted_at},
                             {"tabs", tabs}};
    return QString::fromUtf8(QJsonDocument(stored).toJson(QJsonDocument::Compact));
}

RememberedShopPost ReadShopPost(const QString &stored)
{
    if (stored.isEmpty()) {
        return NoShopPost{};
    }
    const QJsonDocument document = QJsonDocument::fromJson(stored.toUtf8());
    const QJsonObject object = document.object();
    if (!document.isObject() || (object.value("version").toInt() != kStoredVersion)
        || !object.value("posted_at").isDouble() || !object.value("tabs").isArray()) {
        return UnreadableShopPost{};
    }
    ShopPost post;
    post.posted_at = object.value("posted_at").toInteger();
    for (const QJsonValue &tab : object.value("tabs").toArray()) {
        const QJsonValue location = tab.toObject().value("location");
        const QJsonValue items = tab.toObject().value("items");
        if (!location.isString() || !items.isArray()) {
            return UnreadableShopPost{};
        }
        for (const QJsonValue &value : items.toArray()) {
            const QJsonArray item = value.toArray();
            if ((item.size() != 3) || !item.at(0).isString() || item.at(0).toString().isEmpty()
                || !item.at(1).isString() || !item.at(2).isString()) {
                return UnreadableShopPost{};
            }
            post.items.push_back({item.at(0).toString(),
                                  item.at(1).toString(),
                                  item.at(2).toString(),
                                  location.toString()});
        }
    }
    std::sort(post.items.begin(), post.items.end(), ById);
    return post;
}

ShopPostChanges CompareShopPosts(const ShopPost &previous, const ShopPost &current)
{
    const auto before = ByIdOnce(previous);
    const auto after = ByIdOnce(current);
    ShopPostChanges changes;
    for (const auto &[id, item] : after) {
        const auto was = before.find(id);
        if (was == before.end()) {
            changes.added.push_back(*item);
        } else if (was->second->price != item->price) {
            changes.repriced.push_back({*was->second, *item});
        }
    }
    for (const auto &[id, item] : before) {
        if (!after.contains(id)) {
            changes.removed.push_back(*item);
        }
    }
    std::sort(changes.added.begin(), changes.added.end(), ByLocation);
    std::sort(changes.removed.begin(), changes.removed.end(), ByLocation);
    std::sort(changes.repriced.begin(),
              changes.repriced.end(),
              [](const RepricedItem &a, const RepricedItem &b) {
                  return ByLocation(a.after, b.after);
              });
    return changes;
}

EarlierPost DescribeEarlierPost(const RememberedShopPost &remembered)
{
    if (std::holds_alternative<UnreadableShopPost>(remembered)) {
        return {EarlierPost::Kind::Unreadable, 0, 0};
    }
    if (const auto *post = std::get_if<ShopPost>(&remembered)) {
        return {EarlierPost::Kind::Known, post->posted_at, qsizetype(post->items.size())};
    }
    return {};
}

QString ShopUpdateSummary(const ShopUpdate &update)
{
    const QString head = "Shop update (" + Trigger(update.trigger) + ")";
    QString line;
    switch (update.outcome) {
    case ShopUpdate::Outcome::Refused:
        return head + " refused: " + Sentence(update.reason) + " Nothing was posted.";
    case ShopUpdate::Outcome::Failed: {
        const QString threads = update.threads == 0
                                    ? QString("No thread was updated")
                                    : QString("%1 of %2 was updated")
                                          .arg(update.threads)
                                          .arg(Count(update.threads_total, "thread", "threads"));
        return head + " failed: " + Sentence(update.reason) + " " + threads
               + "; the last post recorded stays as it was.";
    }
    case ShopUpdate::Outcome::Unchanged:
        line = head + ": nothing posted, the shop is unchanged since the last post ("
               + Items(update.listed) + ").";
        break;
    case ShopUpdate::Outcome::Posted:
        line = head + ": " + Items(update.listed) + " posted to "
               + Count(update.threads, "thread", "threads") + "; ";
        switch (update.earlier.kind) {
        case EarlierPost::Kind::None:
            line += "no earlier post recorded to compare with.";
            break;
        case EarlierPost::Kind::Unreadable:
            line += "the record of the earlier post could not be read, so there is nothing to "
                    "compare with.";
            break;
        case EarlierPost::Kind::Known:
            line += QString("%1 added, %2 removed, %3 repriced since the last post (%4).")
                        .arg(update.changes.added.size())
                        .arg(update.changes.removed.size())
                        .arg(update.changes.repriced.size())
                        .arg(Items(update.earlier.items));
            break;
        }
        break;
    }
    if (update.left_out_unlinked > 0) {
        line += QString(" %1 left out because their tab is not in pathofexile.com's list of "
                        "your tabs.")
                    .arg(Count(update.left_out_unlinked, "item was", "items were"));
    }
    if (update.left_out_no_thread > 0) {
        line += QString(" %1 left out because the shop needs more threads.")
                    .arg(Count(update.left_out_no_thread, "item was", "items were"));
    }
    return line;
}

QStringList ShopUpdateChangeLines(const ShopUpdate &update)
{
    QStringList lines;
    for (const auto &item : update.changes.added) {
        lines << Line("added", item);
    }
    for (const auto &item : update.changes.removed) {
        lines << Line("removed", item);
    }
    for (const auto &[before, after] : update.changes.repriced) {
        lines << QString("repriced \"%1\", %2 to %3, %4")
                     .arg(after.name, before.price, after.price, after.location);
    }
    return lines;
}

QString PostedItemLine(const PostedItem &item)
{
    return Line("posted", item);
}
