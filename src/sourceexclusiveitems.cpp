// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz
// Decisions: M2

#include "sourceexclusiveitems.h"

#include <algorithm>
#include <iterator>
#include <memory>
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

std::optional<SourceExclusiveItems::Loser> SourceExclusiveItems::TakeFromAnother(
    const FetchSourceKey &source, const Items &items)
{
    for (;;) {
        // The first other source found holding one of the items, and every
        // one of them it holds.
        std::optional<FetchSourceKey> loser;
        std::unordered_set<QString> ids;
        for (const auto &item : items) {
            const QString id = item->id();
            if (id.isEmpty()) {
                continue;
            }
            const auto entry = m_source_of.find(id);
            if ((entry == m_source_of.end()) || (entry->second == source)) {
                continue;
            }
            if (!loser) {
                loser = entry->second;
            }
            if (entry->second == *loser) {
                ids.insert(id);
            }
        }
        if (!loser) {
            return std::nullopt;
        }

        // They are in no source until the reply's replacement.
        for (const QString &id : ids) {
            m_source_of.erase(id);
        }
        const auto bucket = m_items.buckets().find(*loser);
        if (bucket == m_items.buckets().end()) {
            // The index named a source that holds nothing: there is nothing
            // to take and nobody to tell. Look again.
            continue;
        }
        // The source keeps the rest: every item of it but the ones taken,
        // the same objects in the same order.
        Loser lost{*loser, bucket->second.front()->location()};
        Items rest;
        rest.reserve(bucket->second.size());
        std::copy_if(bucket->second.begin(),
                     bucket->second.end(),
                     std::back_inserter(rest),
                     [&ids](const std::shared_ptr<Item> &item) {
                         return !ids.contains(item->id());
                     });
        m_items.ReplaceSource(lost.source, std::move(rest));
        return lost;
    }
}

size_t SourceExclusiveItems::Replace(const FetchSourceKey &source, const Items &items)
{
    // The source lets go of what it held, and the arrivals are its own.
    Forget(source);
    for (const auto &item : items) {
        const QString id = item->id();
        if (!id.isEmpty()) {
            m_source_of.insert_or_assign(id, source);
        }
    }
    return m_items.ReplaceSource(source, items);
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
