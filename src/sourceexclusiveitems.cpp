// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz
// Decisions: M2

#include "sourceexclusiveitems.h"

#include <algorithm>
#include <iterator>
#include <unordered_set>
#include <utility>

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

SourceExclusiveItems::Replaced SourceExclusiveItems::ReplaceSource(const FetchSourceKey &source,
                                                                   const Items &items)
{
    // The source lets go of what it held.
    Forget(source);

    // The arrivals are this source's. One that another source still holds is
    // taken from it.
    std::map<FetchSourceKey, std::unordered_set<QString>> taken;
    for (const auto &item : items) {
        const QString id = item->id();
        if (id.isEmpty()) {
            continue;
        }
        const auto [entry, added] = m_source_of.try_emplace(id, source);
        if (!added && (entry->second != source)) {
            taken[entry->second].insert(id);
            entry->second = source;
        }
    }

    Replaced result;
    result.replaced = m_items.ReplaceSource(source, items);

    // Each source that lost items keeps the rest: every item of it but the
    // ones taken, the same objects in the same order.
    for (const auto &lost : taken) {
        const FetchSourceKey &loser = lost.first;
        const std::unordered_set<QString> &ids = lost.second;
        const auto bucket = m_items.buckets().find(loser);
        if (bucket == m_items.buckets().end()) {
            continue;
        }
        result.losers.push_back(Loser{loser, bucket->second.front()->location()});
        Items rest;
        rest.reserve(bucket->second.size());
        std::copy_if(bucket->second.begin(),
                     bucket->second.end(),
                     std::back_inserter(rest),
                     [&ids](const std::shared_ptr<Item> &item) {
                         return !ids.contains(item->id());
                     });
        m_items.ReplaceSource(loser, std::move(rest));
    }
    return result;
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
