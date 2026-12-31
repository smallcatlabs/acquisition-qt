// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2014 Ilya Zhuravlev
// Decisions: M3

#pragma once

#include <cstdint>
#include <functional>
#include <vector>

#include "column.h"
#include "item.h"
#include "itemlocation.h"

// A bucket holds set of filtered items.
// Items are "bucketed" by their location: stash tab / character.
class Bucket
{
public:
    Bucket() = default;
    explicit Bucket(const ItemLocation &location);

    // Non-copyable
    Bucket(const Bucket &) = delete;
    Bucket &operator=(const Bucket &) = delete;

    // Moveable
    Bucket(Bucket &&) = default;
    Bucket &operator=(Bucket &&) = default;

    void AddItem(const std::shared_ptr<Item> &item);
    void AddItems(const Items &items);
    // The raw item vector. NOT valid inside a ReplaceSourceRows
    // notification window — model-facing consumers go through size() /
    // has_item() / item(), which answer through the replace translation
    // while one is active.
    const Items &items() const { return m_items; }
    int size() const;
    bool has_item(int row) const;
    const std::shared_ptr<Item> &item(int row) const;
    const ItemLocation &location() const { return m_location; }

    // Metadata refresh (D3): a delta's location anchor supersedes
    // the bucket's rendered metadata; identity (the stable (type, id) key)
    // never changes through this.
    void SetLocation(const ItemLocation &location) { m_location = location; }

    // The stable bucket identity the model's child indexes carry:
    // assigned by Search when the bucket enters a bucket vector, unique
    // within the search for the model's lifetime, and independent of the
    // bucket's display row — so top-level insert/remove/move operations
    // never invalidate a child index's parent mapping.
    std::uint64_t serial() const { return m_serial; }
    void SetSerial(std::uint64_t serial) { m_serial = serial; }

    // The serial of the folder bucket this bucket is currently rendered
    // under (folder-tree D2/D4), 0 at the top level. The model's current
    // structure, maintained by Search's structural operations — not the
    // target nesting, which Search derives from folder membership.
    std::uint64_t parentSerial() const { return m_parent_serial; }
    void SetParentSerial(std::uint64_t serial) { m_parent_serial = serial; }

    // Row-level content operations for the delta path (D3). Per-call vector
    // splices: fine for By-Tab buckets (capped at 576 rows), never for the
    // flat bucket — that is ReplaceSourceRows.
    void RemoveRows(int first, int count);
    void InsertRows(int first, const Items &items);

    // The flat bucket's replace (D4 rule 2): removes every row matching
    // `predicate` and inserts `arrivals` — merged into the sorted order when
    // `column` is non-null, appended arrival-ordered with order invalidated
    // when null. The items are rebuilt in ONE O(n + d) pass, while the
    // callbacks are driven with the contiguous-run removeRows/insertRows
    // batches of a run-by-run splice; between each begin/end pair the bucket
    // answers size()/item() through a row translation over the outgoing and
    // final vectors, so the model is consistent at every notification boundary.
    // Removals notify back-to-front and insertions forward, both in current
    // logical coordinates. Returns the removed items for the caller's index
    // maintenance.
    Items ReplaceSourceRows(const std::function<bool(const Item &)> &predicate,
                            const Items &arrivals,
                            const Column *column,
                            Qt::SortOrder order,
                            const std::function<void(int, int)> &begin_remove,
                            const std::function<void()> &end_remove,
                            const std::function<void(int, int)> &begin_insert,
                            const std::function<void()> &end_insert);

    // Sorts unconditionally by this column (Column::sort) and sets the sorted
    // flag. The D2 skip-when-valid lives in the callers (Search, ItemsModel),
    // which own flag validity against the model's current (column, order).
    void Sort(const Column &column, Qt::SortOrder order);

    // D2's per-bucket sorted-validity flag.
    bool sorted() const { return m_sorted; }
    void InvalidateOrder() { m_sorted = false; }

    // The live materialization mark (D1: a materialized bucket is an
    // expanded By-Tab bucket; the By-Item flat bucket is materialized by
    // definition and never consults this). Maintained by the view's
    // expand/collapse signals and by FilterItems for default-expanded
    // searches.
    bool expanded() const { return m_expanded; }
    void SetExpanded(bool expanded) { m_expanded = expanded; }

private:
    // Active ReplaceSourceRows notification window (null otherwise):
    // size()/has_item()/item() answer through it. Defined in bucket.cpp;
    // points at a stack object alive for the call's duration.
    struct ReplaceWindow;

    Items m_items;
    ItemLocation m_location;
    const ReplaceWindow *m_replace_window{nullptr};
    std::uint64_t m_serial{0};
    std::uint64_t m_parent_serial{0};
    bool m_sorted{false};
    bool m_expanded{false};
};
