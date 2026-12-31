// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2014 Ilya Zhuravlev
// Decisions: M3

#include "bucket.h"

#include <algorithm>
#include <numeric>
#include <ranges>

#include "locationinventory.h"
#include "modelprobes.h"
#include "util/fatalerror.h"

Bucket::Bucket(const ItemLocation &location)
    : m_location(location)
{}

void Bucket::AddItem(const std::shared_ptr<Item> &item)
{
    m_items.push_back(item);
}

void Bucket::AddItems(const Items &items)
{
    m_items.reserve(m_items.size() + items.size());
    for (const auto &item : items) {
        m_items.push_back(item);
    }
}

// While ReplaceSourceRows emits its notification stream, the bucket's row
// queries answer through this window instead of a physically spliced vector.
// Two phases:
//
// - Removal phase, runs notified back-to-front: with runs
//   [low_removed, removal_count) logically removed, rows below the
//   lowest removed run are identity into the OLD vector; rows at or
//   above it are retained rows — mapped through the "all runs removed"
//   piecewise offsets, entered at t = row - removed_before[low_removed].
// - Insertion phase, runs notified front-to-back: with runs
//   [0, inserted_upto) logically inserted, rows below the next pending
//   run's final position are identity into the FINAL vector; rows at or
//   above it are retained rows still awaiting their shift — mapped by
//   adding the pending runs' lengths, entered at
//   t = row - inserted_before[inserted_upto].
//
// All arrays are precomputed once; a query is one branch plus at most
// one binary search over the run boundaries.
struct Bucket::ReplaceWindow
{
    struct Run
    {
        int first;
        int len;
    };

    const Items *old_items{nullptr};
    const Items *final_items{nullptr};
    int old_count{0};
    int retained_count{0};

    // Removal runs, ascending in old coordinates. removed_before[j] is
    // the total length of runs before run j (one extra trailing entry =
    // total removed); retained_at[j] = first - removed_before[j] is the
    // run's position in retained coordinates (strictly increasing).
    std::vector<Run> removals;
    std::vector<int> removed_before;
    std::vector<int> retained_at;

    // Insertion runs, ascending in final coordinates. inserted_before
    // and retained_insert_at are the symmetric arrays.
    std::vector<Run> insertions;
    std::vector<int> inserted_before;
    std::vector<int> retained_insert_at;

    bool inserting{false};
    int low_removed{0};   // removal phase: runs [low_removed, k) are out
    int inserted_upto{0}; // insertion phase: runs [0, inserted_upto) are in

    int size() const
    {
        if (!inserting) {
            const int total = removed_before[removals.size()];
            return old_count - (total - removed_before[low_removed]);
        }
        return retained_count + inserted_before[inserted_upto];
    }

    const std::shared_ptr<Item> &at(int row) const
    {
        if (!inserting) {
            const int k = static_cast<int>(removals.size());
            if ((low_removed == k) || (row < removals[low_removed].first)) {
                return (*old_items)[row];
            }
            const int t = row - removed_before[low_removed];
            // Largest run j (>= low_removed) with retained_at[j] <= t.
            const auto begin = retained_at.begin() + low_removed;
            const auto it = std::upper_bound(begin, retained_at.end(), t);
            const auto j = static_cast<size_t>(std::distance(retained_at.begin(), it)) - 1;
            return (*old_items)[t + removed_before[j + 1]];
        }
        const int l = static_cast<int>(insertions.size());
        if ((inserted_upto == l) || (row < insertions[inserted_upto].first)) {
            return (*final_items)[row];
        }
        const int t = row - inserted_before[inserted_upto];
        // Largest pending run m (>= inserted_upto) with
        // retained_insert_at[m] <= t.
        const auto begin = retained_insert_at.begin() + inserted_upto;
        const auto it = std::upper_bound(begin, retained_insert_at.end(), t);
        const auto m = static_cast<size_t>(std::distance(retained_insert_at.begin(), it)) - 1;
        return (*final_items)[t + inserted_before[m + 1]];
    }
};

int Bucket::size() const
{
    if (m_replace_window) {
        return m_replace_window->size();
    }
    return static_cast<int>(m_items.size());
}

bool Bucket::has_item(int row) const
{
    return (row >= 0) && (row < size());
}

const std::shared_ptr<Item> &Bucket::item(int row) const
{
    const int item_count = size();
    if ((row < 0) || (row >= item_count)) {
        const QString message
            = QString("Bucket item row out of bounds: %1 item count: %2. Program will abort")
                  .arg(QString::number(row), QString::number(item_count));
        FatalError(message);
    }
    if (m_replace_window) {
        return m_replace_window->at(row);
    }
    return m_items[row];
}

void Bucket::Sort(const Column &column, Qt::SortOrder order)
{
    auto &probes = ModelProbes::instance();
    if (probes.enabled) {
        ++probes.bucket_sorts;
        ++probes.bucket_sorts_by_location[LocationInventory::KeyFor(m_location)];
    }

    column.sort(m_items, order);
    m_sorted = true;
}

void Bucket::RemoveRows(int first, int count)
{
    if ((first < 0) || (count <= 0) || (first + count > static_cast<int>(m_items.size()))) {
        FatalError(QString("Bucket::RemoveRows out of bounds: first %1 count %2 size %3")
                       .arg(QString::number(first),
                            QString::number(count),
                            QString::number(m_items.size())));
    }
    m_items.erase(m_items.begin() + first, m_items.begin() + first + count);
}

void Bucket::InsertRows(int first, const Items &items)
{
    if ((first < 0) || (first > static_cast<int>(m_items.size()))) {
        FatalError(QString("Bucket::InsertRows out of bounds: first %1 size %2")
                       .arg(QString::number(first), QString::number(m_items.size())));
    }
    m_items.insert(m_items.begin() + first, items.begin(), items.end());
}

Items Bucket::ReplaceSourceRows(const std::function<bool(const Item &)> &predicate,
                                const Items &arrivals,
                                const Column *column,
                                Qt::SortOrder order,
                                const std::function<void(int, int)> &begin_remove,
                                const std::function<void()> &end_remove,
                                const std::function<void(int, int)> &begin_insert,
                                const std::function<void()> &end_insert)
{
    auto &probes = ModelProbes::instance();
    const int old_count = static_cast<int>(m_items.size());

    ReplaceWindow win;
    win.old_items = &m_items;
    win.old_count = old_count;

    // 1. One scan finds the removal runs and the removed items.
    Items removed;
    for (int n = 0; n < old_count; ++n) {
        if (predicate(*m_items[n])) {
            removed.push_back(m_items[n]);
            if (!win.removals.empty()
                && (win.removals.back().first + win.removals.back().len == n)) {
                ++win.removals.back().len;
            } else {
                win.removals.push_back({n, 1});
            }
        }
    }
    const int removed_count = static_cast<int>(removed.size());
    const int retained_count = old_count - removed_count;
    win.retained_count = retained_count;
    win.removed_before.reserve(win.removals.size() + 1);
    win.retained_at.reserve(win.removals.size());
    int removed_so_far = 0;
    for (const auto &run : win.removals) {
        win.removed_before.push_back(removed_so_far);
        win.retained_at.push_back(run.first - removed_so_far);
        removed_so_far += run.len;
    }
    win.removed_before.push_back(removed_so_far);

    if (removed.empty() && arrivals.empty()) {
        return removed; // no visible change; nothing to notify or rebuild
    }

    // Retained coordinate -> old coordinate. Every caller below walks t
    // monotonically, so a run cursor makes this amortized O(1).
    size_t next_removal = 0;
    int removal_offset = 0;
    const auto retained_to_old = [&win, &next_removal, &removal_offset](int t) {
        while ((next_removal < win.removals.size()) && (win.retained_at[next_removal] <= t)) {
            removal_offset += win.removals[next_removal].len;
            ++next_removal;
        }
        return t + removal_offset;
    };

    // 2. Sort the arrivals and find their insertion runs against the retained
    //    order, or one appended run when there is no merge column.
    const bool merge = (column != nullptr) && !arrivals.empty();
    Items sorted_arrivals;
    if (merge) {
        if (probes.enabled) {
            // The merge is this bucket's order-refresh event
            // (staleOrderNeverSurvivesDelta).
            ++probes.bucket_sorts;
            ++probes.bucket_sorts_by_location[LocationInventory::KeyFor(m_location)];
        }
        sorted_arrivals = arrivals;
        column->sort(sorted_arrivals, order);

        // With every run out, the window answers the retained rows.
        win.low_removed = 0;
        int position = 0;
        for (int arrival = 0; arrival < static_cast<int>(sorted_arrivals.size()); ++arrival) {
            const auto rows = std::views::iota(position, retained_count);
            const auto place = std::ranges::partition_point(rows, [&](int row) {
                return !column->before(*sorted_arrivals[arrival], *win.at(row), order);
            });
            position += static_cast<int>(place - rows.begin());
            const int first = position + arrival;
            if (!win.insertions.empty()
                && (win.insertions.back().first + win.insertions.back().len == first)) {
                ++win.insertions.back().len;
            } else {
                win.insertions.push_back({first, 1});
            }
        }
    } else if (!arrivals.empty()) {
        win.insertions.push_back({retained_count, static_cast<int>(arrivals.size())});
    }
    win.inserted_before.reserve(win.insertions.size() + 1);
    win.retained_insert_at.reserve(win.insertions.size());
    int inserted_total = 0;
    for (const auto &run : win.insertions) {
        win.inserted_before.push_back(inserted_total);
        win.retained_insert_at.push_back(run.first - inserted_total);
        inserted_total += run.len;
    }
    win.inserted_before.push_back(inserted_total);

    // 3. Removal notifications, back-to-front in current coordinates —
    //    the old vector stays intact and answers the queries.
    m_replace_window = &win;
    win.inserting = false;
    win.low_removed = static_cast<int>(win.removals.size());
    for (int j = static_cast<int>(win.removals.size()) - 1; j >= 0; --j) {
        const auto &run = win.removals[j];
        begin_remove(run.first, run.first + run.len - 1);
        win.low_removed = j;
        end_remove();
    }

    // 4. Materialize the final order. Removal-only replacements compact
    //    the item vector in place; anything with arrivals builds the
    //    final vector by MOVING the retained rows out of the old one —
    //    the removal phase was the old order's last consumer, and moves
    //    keep the rebuild free of collection-scale refcount traffic.
    Items final_items;
    if (win.insertions.empty()) {
        int dest = 0;
        for (int t = 0; t < retained_count; ++t, ++dest) {
            const int src = retained_to_old(t);
            if (src != dest) {
                m_items[dest] = std::move(m_items[src]);
            }
        }
        m_items.resize(retained_count);
        m_replace_window = nullptr;
        return removed;
    }
    final_items.reserve(static_cast<size_t>(retained_count) + arrivals.size());
    {
        const int final_count = retained_count + inserted_total;
        size_t next_run = 0;
        size_t arrival_src = 0;
        int t = 0;
        while (static_cast<int>(final_items.size()) < final_count) {
            if ((next_run < win.insertions.size())
                && (static_cast<int>(final_items.size()) == win.insertions[next_run].first)) {
                const int len = win.insertions[next_run].len;
                for (int n = 0; n < len; ++n, ++arrival_src) {
                    final_items.push_back(merge ? sorted_arrivals[arrival_src]
                                                : arrivals[arrival_src]);
                }
                ++next_run;
            } else {
                final_items.push_back(std::move(m_items[retained_to_old(t)]));
                ++t;
            }
        }
    }
    win.final_items = &final_items;

    // 5. Insertion notifications, forward — a pending run's current
    //    insertion point equals its final start, because every earlier
    //    run is already in; the final vector answers the queries.
    win.inserting = true;
    win.inserted_upto = 0;
    for (size_t i = 0; i < win.insertions.size(); ++i) {
        const auto &run = win.insertions[i];
        begin_insert(run.first, run.first + run.len - 1);
        win.inserted_upto = static_cast<int>(i) + 1;
        end_insert();
    }
    m_replace_window = nullptr;

    // 6. Commit.
    m_items = std::move(final_items);
    if (!arrivals.empty() && !merge) {
        // Appended arrival-ordered: the order defers to the next sort (D2).
        InvalidateOrder();
    }
    return removed;
}
