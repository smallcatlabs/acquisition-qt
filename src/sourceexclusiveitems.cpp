// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz
// Decisions: M2

#include "sourceexclusiveitems.h"

#include <algorithm>
#include <iterator>
#include <memory>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace {

    using FetchTimes = SourceExclusiveItems::FetchTimes;

    // When the stored reply of `source` was fetched; not valid when nothing
    // says.
    QDateTime FetchedAt(const FetchTimes &fetched_at, const FetchSourceKey &source)
    {
        const auto it = fetched_at.find(source);
        return (it != fetched_at.end()) ? it->second : QDateTime();
    }

    // True when no time says which of two stored replies was fetched later.
    bool Undecided(const QDateTime &a, const QDateTime &b)
    {
        return (!a.isValid() && !b.isValid()) || (a.isValid() && b.isValid() && (a == b));
    }

    // True when `a`, and not `b`, keeps an item both hold at the start. It
    // orders the sources: by having a time, then by the time, then by key.
    bool Keeps(const FetchSourceKey &a, const FetchSourceKey &b, const FetchTimes &fetched_at)
    {
        const QDateTime a_at = FetchedAt(fetched_at, a);
        const QDateTime b_at = FetchedAt(fetched_at, b);
        if (Undecided(a_at, b_at)) {
            return a < b;
        }
        // Times are compared as moments: the store writes each with its own
        // offset from UTC, so the later text is not always the later time.
        return a_at.isValid() && (!b_at.isValid() || (a_at > b_at));
    }

} // namespace

SourceExclusiveItems::LeftOut SourceExclusiveItems::ResetTo(Items items,
                                                            const FetchTimes &fetched_at)
{
    // Who keeps each item. Keeps() orders the sources, so the source an id
    // ends with does not depend on the order the items came in.
    m_source_of.clear();
    m_source_of.reserve(items.size());
    bool contested = false;
    for (const auto &item : items) {
        const QString id = item->id();
        if (id.isEmpty()) {
            continue;
        }
        FetchSourceKey source = FetchSourceKey::ForLocation(item->location());
        const auto [entry, added] = m_source_of.try_emplace(id, source);
        if (added || (entry->second == source)) {
            continue;
        }
        contested = true;
        if (Keeps(source, entry->second, fetched_at)) {
            entry->second = std::move(source);
        }
    }

    // The copies in the other sources are left out; what is kept stays in
    // the order given.
    LeftOut left_out;
    if (contested) {
        std::erase_if(items, [&](const std::shared_ptr<Item> &item) {
            const auto entry = m_source_of.find(item->id());
            if (entry == m_source_of.end()) {
                return false;
            }
            const FetchSourceKey source = FetchSourceKey::ForLocation(item->location());
            const FetchSourceKey &keeper = entry->second;
            if (keeper == source) {
                return false;
            }
            ++left_out.items;
            if (Undecided(FetchedAt(fetched_at, source), FetchedAt(fetched_at, keeper))) {
                ++left_out.undecided;
            }
            return true;
        });
    }
    m_items.ResetTo(std::move(items));
    return left_out;
}

SourceExclusiveItems::Held SourceExclusiveItems::HeldByOthers(const FetchSourceKey &source,
                                                              const Items &items) const
{
    Held held;
    for (const auto &item : items) {
        const QString id = item->id();
        if (id.isEmpty()) {
            continue;
        }
        const auto entry = m_source_of.find(id);
        if ((entry != m_source_of.end()) && !(entry->second == source)) {
            held[entry->second].insert(id);
        }
    }
    return held;
}

// The items and the index change together or not at all. A handler that
// throws ends its update and the worker goes on (the catch-all of its fetch
// tasks), so a change cut short for want of memory would leave an item in no
// source, or an index that names the wrong one, until a source is fetched
// again. So this does first everything that allocates, and then changes both
// with steps that cannot fail. One step can: the plain store's insert of a
// source it does not hold yet. That one is made first, when nothing has
// changed, and it changes nothing when it fails. Its replace of a source it
// holds allocates nothing.
SourceExclusiveItems::Replacement SourceExclusiveItems::ReplaceSource(const FetchSourceKey &source,
                                                                      const Items &items)
{
    // What can fail. For each source that loses items, what it was and what
    // it keeps: every item of it but the ones taken, the same objects in the
    // same order.
    Replacement done;
    std::vector<Items> kept;
    const Held held = HeldByOthers(source, items);
    done.losers.reserve(held.size());
    kept.reserve(held.size());
    for (const auto &[loser, ids] : held) {
        const auto bucket = m_items.buckets().find(loser);
        if (bucket == m_items.buckets().end()) {
            // The index named a source that holds nothing: there is nothing
            // to take and nobody to tell.
            continue;
        }
        Items rest;
        rest.reserve(bucket->second.size());
        std::copy_if(bucket->second.begin(),
                     bucket->second.end(),
                     std::back_inserter(rest),
                     [&ids](const std::shared_ptr<Item> &item) {
                         return !ids.contains(item->id());
                     });
        done.losers.push_back(Loser{loser, bucket->second.front()->location()});
        kept.push_back(std::move(rest));
    }
    // The copy of the items, the ids the source lets go of, the entries of
    // the arrivals, and the room for them.
    Items arrivals = items;
    std::vector<QString> let_go;
    const auto own = m_items.buckets().find(source);
    if (own != m_items.buckets().end()) {
        let_go.reserve(own->second.size());
        for (const auto &item : own->second) {
            let_go.push_back(item->id());
        }
    }
    std::unordered_map<QString, FetchSourceKey> entries;
    entries.reserve(items.size());
    for (const auto &item : items) {
        const QString id = item->id();
        if (!id.isEmpty()) {
            entries.insert_or_assign(id, source);
        }
    }
    // Room is made only when the index has none left for them, and then for
    // twice what it holds: asked outright, a table with more room than that
    // is laid out again, smaller, which is a pass over the whole account at
    // every reply.
    const size_t needed = m_source_of.size() + entries.size();
    if (static_cast<double>(needed)
        > static_cast<double>(m_source_of.bucket_count()) * m_source_of.max_load_factor()) {
        m_source_of.reserve(std::max(needed, 2 * m_source_of.size()));
    }

    // The change. The arrivals are the source's own, and each source that
    // loses items keeps the rest.
    done.replaced = m_items.ReplaceSource(source, std::move(arrivals));
    for (size_t i = 0; i < done.losers.size(); ++i) {
        m_items.ReplaceSource(done.losers[i].source, std::move(kept[i]));
    }
    // The source lets go of what it held. The entries move over as they are,
    // into the room made for them. One whose id the index still holds stays
    // behind: an item taken from another source, which the index names until
    // here.
    for (const QString &id : let_go) {
        const auto entry = m_source_of.find(id);
        if ((entry != m_source_of.end()) && (entry->second == source)) {
            m_source_of.erase(entry);
        }
    }
    m_source_of.merge(entries);
    for (const auto &left : entries) {
        m_source_of.find(left.first)->second = source;
    }
    return done;
}

Items SourceExclusiveItems::SourceItems(const FetchSourceKey &source) const
{
    const auto bucket = m_items.buckets().find(source);
    return (bucket != m_items.buckets().end()) ? bucket->second : Items{};
}

const FetchSourceKey *SourceExclusiveItems::SourceOf(const QString &id) const
{
    const auto entry = m_source_of.find(id);
    return (entry != m_source_of.end()) ? &entry->second : nullptr;
}

void SourceExclusiveItems::Forget(const FetchSourceKey &source)
{
    const auto bucket = m_items.buckets().find(source);
    if (bucket == m_items.buckets().end()) {
        return;
    }
    for (const auto &item : bucket->second) {
        const auto entry = m_source_of.find(item->id());
        if ((entry != m_source_of.end()) && (entry->second == source)) {
            m_source_of.erase(entry);
        }
    }
}
