// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QDateTime>
#include <QString>
#include <QStringList>

#include <optional>
#include <variant>
#include <vector>

#include "shoprender.h"

class ItemLocation;

// The record of the forum shop's updates (#521). The shop is posted from the
// items Acquisition holds; a tab that is not loaded contributes nothing to
// it. Nothing decides whether a post is complete: each update is recorded,
// compared with the last post, and the record is written to the log and
// shown in the update history, so that what a post dropped can be seen.

// One item as a post listed it.
struct PostedItem
{
    // Item::id(): the identity the buyouts and the renderer key items by.
    QString id;
    // Item::PrettyName().
    QString name;
    // The price as posted, Buyout::AsText(): "b/o 7 chaos".
    QString price;
    // Where the item lies, PostedLocation(): `tab "Sale 3"`.
    QString location;

    bool operator==(const PostedItem &) const = default;
};

// Where an item lies, as the record names it: `tab "Sale 3"` for a stash
// tab, `character "Name"` for a character.
QString PostedLocation(const ItemLocation &location);

// What a post listed: the items on the pages that were posted, ordered by
// id, and when. The last post is remembered across restarts in this form
// (LeagueSettings::shopLastPost).
struct ShopPost
{
    // Seconds since the epoch. Absent only for a post inferred, not seen to
    // be made: the threads held the shop whose hash was posted last, and
    // nothing of that post's items was remembered. A post seen to be made
    // always has its time.
    std::optional<qint64> posted_at;
    std::vector<PostedItem> items;

    bool operator==(const ShopPost &) const = default;
};

// The items a rendered shop lists on the pages posted to `threads` threads,
// at `posted_at`.
ShopPost PostOfRenderedShop(const RenderedShop &rendered,
                            qsizetype threads,
                            std::optional<qint64> posted_at);

// What is remembered of the last post: none was recorded (an install that has
// never posted, or one that posted before #521), the stored value could not
// be read (it is then treated as none, and said so), or the post.
struct NoShopPost
{};
struct UnreadableShopPost
{};
using RememberedShopPost = std::variant<NoShopPost, UnreadableShopPost, ShopPost>;

// The stored form: compact JSON that carries its own version, with the items
// grouped by location. A value this build cannot read, of another version
// among them, reads as UnreadableShopPost; an empty one as NoShopPost.
QString WriteShopPost(const ShopPost &post);
RememberedShopPost ReadShopPost(const QString &stored);

// What changed from one post to the next, by item id. An item that moved
// with its price is not a change to what the shop offers, and is not
// listed. Each list is ordered by location, then name, so that what one tab
// lost reads as one run.
struct RepricedItem
{
    PostedItem before;
    PostedItem after;
};
struct ShopPostChanges
{
    std::vector<PostedItem> added;
    std::vector<PostedItem> removed;
    std::vector<RepricedItem> repriced;
};
ShopPostChanges CompareShopPosts(const ShopPost &previous, const ShopPost &current);

// What an update compared itself with.
struct EarlierPost
{
    enum class Kind { None, Unreadable, Known };
    Kind kind{Kind::None};
    // When Known: when it was posted, if that is known, and how many items
    // it listed.
    std::optional<qint64> posted_at;
    qsizetype items{0};
};
EarlierPost DescribeEarlierPost(const RememberedShopPost &remembered);

// One shop update: an attempt to bring the forum threads in line with the
// priced items held, started automatically (after a clean completed refresh)
// or by hand.
struct ShopUpdate
{
    enum class Trigger { Automatic, ByHand };
    enum class Outcome {
        // Posted to every thread: it is now the last post.
        Posted,
        // The shop is the last post's (the same hash): nothing was posted.
        Unchanged,
        // Not started: why is in `reason`.
        Refused,
        // Started and stopped: why is in `reason`.
        Failed,
    };
    QDateTime time;
    Trigger trigger{Trigger::ByHand};
    Outcome outcome{Outcome::Posted};
    // Refused or Failed: why, as the user is told.
    QString reason;
    // Posted or Unchanged: the items the shop lists.
    qsizetype listed{0};
    // Posted: the threads posted to. Failed: the threads updated before it
    // stopped, of `threads_total`.
    qsizetype threads{0};
    qsizetype threads_total{0};
    // Failed: the thread whose post the forum's answer did not confirm or
    // refuse, so it may have been saved; empty when there is none.
    QString unconfirmed_thread;
    // Posted: the post could not be saved as the last post. This session
    // compares with it, and the next update posts it again.
    bool unsaved{false};
    // Posted or Unchanged: priced items not in the post because their tab
    // has no number in pathofexile.com's list of tabs, because they are in
    // two tabs (#653) or because the game marks them "Do not index" (#663),
    // and items on pages beyond the threads.
    qsizetype left_out_unlinked{0};
    qsizetype left_out_two_tabs{0};
    qsizetype left_out_do_not_index{0};
    qsizetype left_out_no_thread{0};
    // Posted or Unchanged: the last post before this one, and the changes
    // from it when it is known.
    EarlierPost earlier;
    ShopPostChanges changes;
};

// The update in one line, as the log writes it at info level.
QString ShopUpdateSummary(const ShopUpdate &update);
// One line for each item added, removed or repriced, as the log writes them
// at debug level after "Shop update: ".
QStringList ShopUpdateChangeLines(const ShopUpdate &update);
// One posted item, as the log writes it at trace level after "Shop update: ".
QString PostedItemLine(const PostedItem &item);
