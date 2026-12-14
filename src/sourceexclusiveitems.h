// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz
// Decisions: M2

#pragma once

#include <QDateTime>
#include <QString>

#include <map>
#include <optional>
#include <unordered_map>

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
//   ReplaceSource   a reply's items replace their source. First an item
//                   among them that another source still holds is taken
//                   from that source: the reply that arrived later says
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

    // An accepted reply: `items` replace everything `source` held. Before
    // that, each of them that another source still holds is taken from that
    // source, a source at a time, and `told` is called with the source that
    // lost: once for each, when the items hold what they will hold without
    // what it lost, and before anything else is changed. The replacement
    // comes last, after `told` has returned for every one. So whoever
    // publishes each change as it is told has said everything the items
    // hold, at every moment something else can run.
    //
    // `told` may come back into this store: the worker's signal can have
    // another reply handled inside one of its slots (#598). Nothing is held
    // across the call, and what the reply still has to take is looked for
    // again after it. That includes one of `items` a reply handled inside
    // has brought to its own source: this reply takes it back, since it
    // installs last, though it arrived first (D6, "Each change is told
    // before the next is made", says what that leaves).
    //
    // Returns how many items the source held before. O(what the source held
    // + items), and for each source that loses, what it holds and the items
    // once more, because of what `told` may have changed; a reply that takes
    // nothing touches no other source.
    template<typename Told>
    size_t ReplaceSource(const FetchSourceKey &source, const Items &items, Told told)
    {
        while (const auto loser = TakeFromAnother(source, items)) {
            told(*loser);
        }
        return Replace(source, items);
    }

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

    // How many ids the index holds.
    size_t IndexSize() const { return m_source_of.size(); }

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
    // Takes from one source other than `source` every one of `items` it
    // holds, and says which source that was; null when no other source
    // holds any of them.
    std::optional<Loser> TakeFromAnother(const FetchSourceKey &source, const Items &items);
    // `items` replace what `source` held. No other source holds any of
    // them: TakeFromAnother has just said so.
    size_t Replace(const FetchSourceKey &source, const Items &items);
    // Removes from the index what `source` holds.
    void Forget(const FetchSourceKey &source);

    SourceKeyedItems m_items;
    // Item id to the source holding it. Non-empty ids only; an id is here
    // exactly while a source holds an item with it.
    std::unordered_map<QString, FetchSourceKey> m_source_of;
};
