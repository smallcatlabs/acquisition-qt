// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "shopupdate.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <algorithm>
#include <cmath>
#include <map>
#include <tuple>

#include "itemlocation.h"

namespace {

    // The version of the stored form. A value of another version is not read:
    // it is treated as no post recorded, and said so.
    constexpr int kStoredVersion = 1;

    // "1 item", "3 items".
    QString count(qsizetype n, const char *singular, const char *plural)
    {
        return QString("%1 %2").arg(n).arg(n == 1 ? singular : plural);
    }

    QString items(qsizetype n)
    {
        return count(n, "item", "items");
    }

    QString trigger(ShopUpdate::Trigger trigger)
    {
        return trigger == ShopUpdate::Trigger::Automatic ? "automatic" : "by hand";
    }

    // Ordered by location, then name, then id: what one tab lost reads as
    // one run.
    bool byLocation(const PostedItem &a, const PostedItem &b)
    {
        return std::tie(a.location, a.name, a.id) < std::tie(b.location, b.name, b.id);
    }

    // A reason as one sentence: a refusal's reason is a phrase, a failure's
    // the message the user is shown, which may run over lines.
    QString sentence(const QString &reason)
    {
        QString text = reason.simplified();
        if (!text.isEmpty() && !text.endsWith('.') && !text.endsWith('"')) {
            text += '.';
        }
        return text;
    }

    bool byId(const PostedItem &a, const PostedItem &b)
    {
        return std::tie(a.id, a.location, a.price, a.name)
               < std::tie(b.id, b.location, b.price, b.name);
    }

    // One item per id: a post made before #653 can list two copies of an
    // item that was moved; the comparison takes the first by byId's order.
    std::map<QString, const PostedItem *> byIdOnce(const ShopPost &post)
    {
        std::map<QString, const PostedItem *> items;
        for (const auto &item : post.items) {
            items.try_emplace(item.id, &item);
        }
        return items;
    }

    // A JSON number that is whole seconds within the range a double holds
    // exactly; nothing for anything else.
    std::optional<qint64> wholeSeconds(const QJsonValue &value)
    {
        constexpr double kExact = 9007199254740992.0; // 2^53
        const double seconds = value.toDouble(std::nan(""));
        if (!value.isDouble() || (std::trunc(seconds) != seconds) || (std::abs(seconds) > kExact)) {
            return std::nullopt;
        }
        return static_cast<qint64>(seconds);
    }

    // "the last post (212 items)", with a note when its time is not known.
    QString lastPost(qsizetype items, const EarlierPost &earlier)
    {
        const bool untimed = (earlier.kind == EarlierPost::Kind::Known) && !earlier.posted_at;
        return "the last post (" + ::items(items)
               + (untimed ? "; when it was posted is not known)" : ")");
    }

    // How far a failed update got, by what the forum confirmed.
    QString threadsConfirmed(const ShopUpdate &update)
    {
        const QString confirmed = QString("%1 of %2 %3 confirmed updated")
                                      .arg(update.threads)
                                      .arg(count(update.threads_total, "thread", "threads"))
                                      .arg((update.threads == 1) || (update.threads_total == 1)
                                               ? "was"
                                               : "were");
        if (!update.unconfirmed_thread.isEmpty()) {
            return confirmed
                   + QString("; the post to thread %1 may have been saved, so update the shop "
                             "again later")
                         .arg(update.unconfirmed_thread);
        }
        if (update.threads == 0) {
            return "No thread was updated";
        }
        const qsizetype others = update.threads_total - update.threads;
        return confirmed + (others == 1 ? " and the other was not" : " and the others were not");
    }

    QString line(const char *what, const PostedItem &item)
    {
        return QString("%1 \"%2\", %3, %4").arg(what, item.name, item.price, item.location);
    }

} // namespace

QString postedLocation(const ItemLocation &location)
{
    switch (location.type()) {
    case ItemLocationType::STASH:
        return QString("tab \"%1\"").arg(location.tabLabel());
    case ItemLocationType::CHARACTER:
        return QString("character \"%1\"").arg(location.character());
    }
    return location.getHeader();
}

ShopPost postOfRenderedShop(const RenderedShop &rendered,
                            qsizetype threads,
                            std::optional<qint64> posted_at)
{
    ShopPost post;
    post.posted_at = posted_at;
    for (const auto &[item, page] : rendered.listed) {
        if (page < threads) {
            post.items.push_back({item.id,
                                  item.pretty_name,
                                  item.price.buyout().asText(),
                                  postedLocation(item.location)});
        }
    }
    std::sort(post.items.begin(), post.items.end(), byId);
    return post;
}

// {"version":1,"posted_at":<seconds, when known>,"tabs":[{"location":<name>,
// "items":[[<id>,<name>,<price>],...]},...]}: each location is written
// once, so the weight of a post is mostly its items' ids.
QString writeShopPost(const ShopPost &post)
{
    std::map<QString, QJsonArray> by_location;
    for (const auto &item : post.items) {
        by_location[item.location].append(QJsonArray{item.id, item.name, item.price});
    }
    QJsonArray tabs;
    for (const auto &[location, items] : by_location) {
        tabs.append(QJsonObject{{"location", location}, {"items", items}});
    }
    QJsonObject stored{{"version", kStoredVersion}, {"tabs", tabs}};
    // A post whose time is not known has none: no date stands in for it.
    if (post.posted_at) {
        stored.insert("posted_at", *post.posted_at);
    }
    return QString::fromUtf8(QJsonDocument(stored).toJson(QJsonDocument::Compact));
}

RememberedShopPost readShopPost(const QString &stored)
{
    if (stored.isEmpty()) {
        return NoShopPost{};
    }
    const QJsonDocument document = QJsonDocument::fromJson(stored.toUtf8());
    const QJsonObject object = document.object();
    if (!document.isObject() || (object.value("version").toInt() != kStoredVersion)
        || !object.value("tabs").isArray()) {
        return UnreadableShopPost{};
    }
    ShopPost post;
    // Absent, the time is not known; present, it is whole seconds, or the
    // value is not one this build wrote.
    if (object.contains("posted_at")) {
        const auto seconds = wholeSeconds(object.value("posted_at"));
        if (!seconds) {
            return UnreadableShopPost{};
        }
        post.posted_at = *seconds;
    }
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
    std::sort(post.items.begin(), post.items.end(), byId);
    return post;
}

ShopPostChanges compareShopPosts(const ShopPost &previous, const ShopPost &current)
{
    const auto before = byIdOnce(previous);
    const auto after = byIdOnce(current);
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
    std::sort(changes.added.begin(), changes.added.end(), byLocation);
    std::sort(changes.removed.begin(), changes.removed.end(), byLocation);
    std::sort(changes.repriced.begin(),
              changes.repriced.end(),
              [](const RepricedItem &a, const RepricedItem &b) {
                  return byLocation(a.after, b.after);
              });
    return changes;
}

EarlierPost describeEarlierPost(const RememberedShopPost &remembered)
{
    if (std::holds_alternative<UnreadableShopPost>(remembered)) {
        return {EarlierPost::Kind::Unreadable, 0, 0};
    }
    if (const auto *post = std::get_if<ShopPost>(&remembered)) {
        return {EarlierPost::Kind::Known, post->posted_at, qsizetype(post->items.size())};
    }
    return {};
}

QString shopUpdateSummary(const ShopUpdate &update)
{
    const QString head = "Shop update (" + trigger(update.trigger) + ")";
    QString line;
    switch (update.outcome) {
    case ShopUpdate::Outcome::Refused:
        return head + " refused: " + sentence(update.reason) + " Nothing was posted.";
    case ShopUpdate::Outcome::Failed:
        return head + " failed: " + sentence(update.reason) + " " + threadsConfirmed(update)
               + "; the last post recorded stays as it was.";
    case ShopUpdate::Outcome::Unchanged:
        if (update.earlier.kind == EarlierPost::Kind::Known) {
            line = head + ": nothing posted, the shop is unchanged since "
                   + lastPost(update.listed, update.earlier) + ".";
            break;
        }
        // The threads hold the shop whose hash was posted last, and nothing
        // of that post's items is remembered: the items now are taken as
        // it, with no time.
        line = head + ": nothing posted, the shop matches the hash of the last post; "
               + (update.earlier.kind == EarlierPost::Kind::Unreadable
                      ? "the record of that post's items could not be read"
                      : "no record of that post's items was kept")
               + QString(", so the %1 listed now %2 taken as the last post, posted at a time "
                         "that is not known.")
                     .arg(items(update.listed))
                     .arg(update.listed == 1 ? "is" : "are");
        break;
    case ShopUpdate::Outcome::Posted:
        line = head + ": " + items(update.listed) + " posted to "
               + count(update.threads, "thread", "threads") + "; ";
        switch (update.earlier.kind) {
        case EarlierPost::Kind::None:
            line += "no earlier post recorded to compare with.";
            break;
        case EarlierPost::Kind::Unreadable:
            line += "the record of the earlier post could not be read, so there is nothing to "
                    "compare with.";
            break;
        case EarlierPost::Kind::Known:
            line += QString("%1 added, %2 removed, %3 repriced since %4.")
                        .arg(update.changes.added.size())
                        .arg(update.changes.removed.size())
                        .arg(update.changes.repriced.size())
                        .arg(lastPost(update.earlier.items, update.earlier));
            break;
        }
        if (update.unsaved) {
            line += " It could not be saved as the last post, so the next update posts it again; "
                    "until then, this session compares with it.";
        }
        break;
    }
    if (update.left_out_unlinked > 0) {
        line += QString(" %1 left out because their tab is not in pathofexile.com's list of "
                        "your tabs.")
                    .arg(count(update.left_out_unlinked, "item was", "items were"));
    }
    if (update.left_out_two_tabs > 0) {
        line += QString(" %1 in more than one tab; the log names the tabs to refresh.")
                    .arg(count(update.left_out_two_tabs,
                               "item was left out because it is",
                               "items were left out because they are"));
    }
    if (update.left_out_do_not_index > 0) {
        line += QString(" %1 marked \"Do not index\" in the game.")
                    .arg(count(update.left_out_do_not_index,
                               "priced item was left out because it is",
                               "priced items were left out because they are"));
    }
    if (update.left_out_no_thread > 0) {
        line += QString(" %1 left out because the shop needs more threads.")
                    .arg(count(update.left_out_no_thread, "item was", "items were"));
    }
    return line;
}

QStringList shopUpdateChangeLines(const ShopUpdate &update)
{
    QStringList lines;
    for (const auto &item : update.changes.added) {
        lines << line("added", item);
    }
    for (const auto &item : update.changes.removed) {
        lines << line("removed", item);
    }
    for (const auto &[before, after] : update.changes.repriced) {
        lines << QString("repriced \"%1\", %2 to %3, %4")
                     .arg(after.name, before.price, after.price, after.location);
    }
    return lines;
}

QString postedItemLine(const PostedItem &item)
{
    return line("posted", item);
}
