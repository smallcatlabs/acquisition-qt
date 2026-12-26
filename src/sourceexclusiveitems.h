// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz
// Decisions: M2

#pragma once

#include <QDateTime>
#include <QString>

#include <map>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "fetchsourcekey.h"
#include "item.h"
#include "itemlocation.h"
#include "sourcekeyeditems.h"

// The worker's items: the source-keyed store, and the rule that an item is in
// one fetch source (D6 as amended, #653). An item moved in the game is still
// in the last reply of the source it left until that source is fetched again,
// which a refresh of part of the account may never do. So the store keeps an
// index from item id to the source holding it, and every way the items change
// goes through here, where the index changes with them:
//
//   ReplaceSource   a reply's items replace their source, and an item
//                   among them that another source still holds leaves that
//                   source, in one step: the reply that arrived later says
//                   where it is.
//   ResetTo         the start, from the stored replies: of two holding one
//                   item, the one fetched later keeps it.
//   EraseSourcesIf  a source that is gone lets go of its items.
//
// An item without an id is in no index and is never taken from anywhere
// (#655): the same nothing in two sources is not one item.
class SourceExclusiveItems
{
public:
    // When the stored reply of a source was fetched, for the sources whose
    // row in the store says. A time that is not valid counts as none.
    using FetchTimes = std::map<FetchSourceKey, QDateTime>;

    // What ResetTo left out.
    struct LeftOut
    {
        // Copies of an item that another stored reply, fetched later, holds.
        size_t items{0};
        // Of those, the copies no time decided: both replies fetched at the
        // same time, or neither saying when.
        size_t undecided{0};
    };

    // The start. An item two sources hold is kept in the one whose reply was
    // fetched later, and a reply that does not say when it was fetched is
    // the earlier. Where that decides nothing, the source whose key orders
    // first keeps it, so that every start chooses alike. The items kept stay
    // in the order given.
    LeftOut ResetTo(Items items, const FetchTimes &fetched_at);

    // A source that lost items to a reply: its key, and the location its
    // items carried, taken before the last of them may have left.
    struct Loser
    {
        FetchSourceKey source;
        ItemLocation location;
    };

    // What an accepted reply did to the items.
    struct Replacement
    {
        // How many items the reply's source held before.
        size_t replaced{0};
        // The sources that lost items to the reply, in the order of their
        // keys.
        std::vector<Loser> losers;
    };

    // An accepted reply: `items` replace everything `source` held, and each
    // of them that another source still holds leaves that source. It is one
    // step. Everything that can fail is done before anything is changed, so
    // a reply moves all of its items or none, and the items and the index
    // change together. Nothing runs between the changes: whoever publishes
    // them, a delta for each source that lost and then the reply's own, does
    // it afterwards, from what this returns.
    //
    // O(what the source held + items + what each source that loses holds);
    // a reply that takes nothing touches no other source.
    Replacement ReplaceSource(const FetchSourceKey &source, const Items &items);

    // SourceKeyedItems::EraseSourcesIf: the sources erased let go of their
    // items.
    template<typename Pred>
    size_t EraseSourcesIf(Pred pred)
    {
        return m_items.EraseSourcesIf(
            [this, &pred](const FetchSourceKey &source, const ItemLocation &location) {
                if (!pred(source, location)) {
                    return false;
                }
                Forget(source);
                return true;
            });
    }

    // What a source holds now. Empty for a source that holds nothing.
    Items SourceItems(const FetchSourceKey &source) const;

    // The source holding the item `id`; null for an item nothing holds, and
    // for the empty id.
    const FetchSourceKey *SourceOf(const QString &id) const;

    // How many ids the index holds, and how many buckets it keeps them in:
    // the second changes only when the whole index is laid out again.
    size_t IndexSize() const { return m_source_of.size(); }
    size_t IndexBuckets() const { return m_source_of.bucket_count(); }

    // As SourceKeyedItems: whole-collection reads, at snapshot boundaries.
    const Items &Flat() const { return m_items.Flat(); }
    template<typename Comp>
    void SortFlat(Comp comp)
    {
        m_items.SortFlat(comp);
    }
    const std::map<FetchSourceKey, Items> &buckets() const { return m_items.buckets(); }
    size_t size() const { return m_items.size(); }

    const SourceKeyedItems &store() const { return m_items; }

private:
    // Which of `items` sources other than `source` hold, by the source
    // holding them.
    using Held = std::map<FetchSourceKey, std::unordered_set<QString>>;
    Held HeldByOthers(const FetchSourceKey &source, const Items &items) const;
    // Removes from the index what `source` holds.
    void Forget(const FetchSourceKey &source);

    SourceKeyedItems m_items;
    // Item id to the source holding it. Non-empty ids only; an id is here
    // exactly while a source holds an item with it.
    std::unordered_map<QString, FetchSourceKey> m_source_of;
};
