// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "ui/treeviewcontroller.h"

#include <QModelIndex>
#include <QScrollBar>
#include <QTreeView>

#include <set>

#include "items_model.h"
#include "locationinventory.h"
#include "modelprobes.h"
#include "search.h"

TreeViewController::TreeViewController(QTreeView &view, QObject *parent)
    : QObject(parent)
    , m_view(view)
{
    // The D2 materialization hooks (M3 S3): expanding a bucket sorts it
    // first if its flag is invalid (keys built then resident — D1);
    // collapsing evicts its keys while order and flag persist. Programmatic
    // expansion (RestoreViewExpansion, expandToDepth) emits the same
    // signals, so restored expansions sort exactly the restored buckets.
    //
    // The same signals maintain the search's set of user-collapsed folders
    // (folder-tree D9): programmatic expansion follows the set, so only a
    // user's collapse or expand changes it.
    connect(&m_view, &QTreeView::expanded, this, [this](const QModelIndex &index) {
        OnTreeExpansionChanged(index, true);
    });
    connect(&m_view, &QTreeView::collapsed, this, [this](const QModelIndex &index) {
        OnTreeExpansionChanged(index, false);
    });
}

bool TreeViewController::ViewShowsSearch() const
{
    return m_search && (m_view.model() == &m_search->model());
}

void TreeViewController::OnTreeExpansionChanged(const QModelIndex &index, bool expanded)
{
    auto *model = qobject_cast<ItemsModel *>(m_view.model());
    if (!model) {
        return;
    }
    const ItemsModel::RowRef ref = model->Locate(index);
    if (!ref.isBucket()) {
        return;
    }
    if (ViewShowsSearch() && m_search->isFolderBucket(ref.bucket_row)) {
        m_search->viewState().setFolderCollapsed(LocationInventory::KeyFor(
                                                     m_search->bucket(ref.bucket_row).location()),
                                                 !expanded);
    }
    if (expanded) {
        model->OnBucketExpanded(ref.bucket_row);
    } else {
        model->OnBucketCollapsed(ref.bucket_row);
    }
}

void TreeViewController::ExpandInsertedBuckets(const std::vector<int> &bucket_rows)
{
    // A folder inserted into any search expands unless its user collapsed
    // it (folder-tree D9); a tab bucket inserted into a default-expanded
    // search expands now (today's rule) — the expand signal materializes
    // and sorts it (D2 rule 2).
    const ItemsModel &model = m_search->model();
    for (const int row : bucket_rows) {
        if (m_search->isFolderBucket(row)) {
            if (!m_search->viewState().folderCollapsed(
                    LocationInventory::KeyFor(m_search->bucket(row).location()))) {
                m_view.expand(model.BucketIndex(row));
            }
        } else if (m_search->defaultExpanded()) {
            m_view.expand(model.BucketIndex(row));
        }
    }
}

void TreeViewController::ExpandAll()
{
    // Every bucket header — folders, top-level and nested tabs, characters
    // (folder-tree D9) — and never an item row: expandToDepth(1) would
    // store expansion state for the items of every top-level tab.
    //
    // One pass for the top level, as before folders: expandToDepth(0) lays
    // out every top-level header at once, where expanding them one at a
    // time measured about three times slower on a 2,000-tab account. The
    // nested tab headers follow one by one. expandToDepth() first drops
    // every deeper expansion, so a nested tab that was already expanded is
    // collapsed and expanded again here; its order and sorted flag persist
    // through that (M3 D2 rule 3), so nothing re-sorts.
    //
    // The expanded() signals emitted during this operation coalesce into a
    // single deferred column resize. Folders leave the user-collapsed set.
    ItemsModel &model = m_search->model();
    const int bucket_count = static_cast<int>(m_search->buckets().size());
    if (m_search->GetViewMode() == Search::ViewMode::ByTab) {
        // Every tab is about to be materialized, so mark them all and
        // establish their order in one pass first (as FilterItems does for
        // a default-expanded search): the expansions below then find valid
        // flags and sort nothing. Left to sort-on-expand, each nested tab's
        // sort would leave the view a pending relayout that the next
        // visible expansion performs — a full relayout per nested tab.
        bool unsorted = false;
        for (int bucket_row = 0; bucket_row < bucket_count; ++bucket_row) {
            if (!m_search->isFolderBucket(bucket_row)) {
                m_search->MarkBucketExpanded(bucket_row);
                unsorted = unsorted || !m_search->bucket(bucket_row).sorted();
            }
        }
        if (unsorted) {
            model.Resort();
        }
    }
    m_view.expandToDepth(0);
    for (int bucket_row = 0; bucket_row < bucket_count; ++bucket_row) {
        if (m_search->isFolderBucket(bucket_row)) {
            m_search->viewState().setFolderCollapsed(LocationInventory::KeyFor(
                                                         m_search->bucket(bucket_row).location()),
                                                     false);
        } else if (m_search->parentBucketRow(bucket_row) >= 0) {
            m_view.expand(model.BucketIndex(bucket_row));
        }
    }
}

void TreeViewController::CollapseAll()
{
    // There is no depth-based collapse method, so manuall looping
    // over rows can be much faster than collapseAll() under some
    // conditions, possibly beecause those funcitons check every
    // element in the tree, which in our case will include all items.
    //
    // The collapsed() signals emitted during the loop coalesce into a
    // single deferred column resize.
    //
    // Every bucket header, folders included (folder-tree D9), in reverse
    // tree order so a nested tab is collapsed while its folder still shows
    // it. collapse() emits nothing for a header it cannot see, so the
    // materialization mark and the user-collapsed folder set are synced
    // explicitly (both idempotent).
    ItemsModel &model = m_search->model();
    const int bucket_count = static_cast<int>(m_search->buckets().size());
    for (int bucket_row = bucket_count - 1; bucket_row >= 0; --bucket_row) {
        m_view.collapse(model.BucketIndex(bucket_row));
        if (m_search->isFolderBucket(bucket_row)) {
            m_search->viewState().setFolderCollapsed(LocationInventory::KeyFor(
                                                         m_search->bucket(bucket_row).location()),
                                                     true);
        } else {
            model.OnBucketCollapsed(bucket_row);
        }
    }
}

void TreeViewController::SaveViewExpansion(Search &search)
{
    ++ModelProbes::instance().expansion_captures;
    // Expansion is keyed by the stable (type, id) display key (M2 R6-3):
    // header text mutates when a delta renames a tab, which would orphan a
    // header-keyed save exactly when a restore (D6 user refilter, mode
    // switch) needs it.
    // Folders are not saved here: their state is the search's
    // user-collapsed set, maintained from the view's signals (D9).
    //
    // A default-expanded view (a filter is active, or By Item) is not read:
    // the keys saved from the unfiltered By Tab view are kept through it, so
    // that view comes back as the user left it (#387). What the user opens
    // or closes in a default-expanded view is therefore not carried over.
    if (search.defaultExpanded()) {
        return;
    }
    std::set<LocationInventory::Key> expanded;
    const int bucket_count = static_cast<int>(search.buckets().size());
    for (int bucket_row = 0; bucket_row < bucket_count; ++bucket_row) {
        const QModelIndex index = search.model().BucketIndex(bucket_row);
        if (index.isValid() && !search.isFolderBucket(bucket_row) && m_view.isExpanded(index)) {
            expanded.emplace(LocationInventory::KeyFor(search.bucket(bucket_row).location()));
        }
    }
    search.viewState().expanded_keys = std::move(expanded);
}

void TreeViewController::RestoreViewExpansion(Search &search)
{
    ++ModelProbes::instance().expansion_restores;
    // Folders follow the user-collapsed set (folder-tree D9, R3); tab
    // buckets keep today's rule (A3) — every one expanded in a
    // default-expanded search, the saved keys otherwise. Bucket headers
    // only: nothing stores expansion state for item rows.
    const bool default_expanded = search.defaultExpanded();
    const auto &keys = search.viewState().expanded_keys;
    const int bucket_count = static_cast<int>(search.buckets().size());
    if (default_expanded) {
        // One pass for the top level, as before folders: expandToDepth(0)
        // lays out every top-level header at once (depth 0 — never an item
        // row). Its expanded signals would clear the user-collapsed folder
        // set, so the set is kept aside and restored, then folders in it
        // collapse and nested tabs expand below.
        const auto collapsed = search.viewState().collapsed_folder_keys;
        m_view.expandToDepth(0);
        search.viewState().collapsed_folder_keys = collapsed;
        for (int bucket_row = 0; bucket_row < bucket_count; ++bucket_row) {
            const QModelIndex index = search.model().BucketIndex(bucket_row);
            if (search.isFolderBucket(bucket_row)) {
                if (search.viewState().folderCollapsed(
                        LocationInventory::KeyFor(search.bucket(bucket_row).location()))) {
                    m_view.collapse(index);
                }
            } else if (search.parentBucketRow(bucket_row) >= 0) {
                m_view.expand(index);
            }
        }
        return;
    }
    for (int bucket_row = 0; bucket_row < bucket_count; ++bucket_row) {
        const QModelIndex index = search.model().BucketIndex(bucket_row);
        const auto key = LocationInventory::KeyFor(search.bucket(bucket_row).location());
        if (search.isFolderBucket(bucket_row)) {
            if (search.viewState().folderCollapsed(key)) {
                m_view.collapse(index);
            } else {
                m_view.expand(index);
            }
            continue;
        }
        if (keys.count(key) > 0) {
            m_view.expand(index);
        } else {
            m_view.collapse(index);
            // collapse() emits no signal for an already-collapsed row —
            // the usual state after a reset — so sync the materialization
            // mark explicitly (idempotent; evicts any stale keys).
            search.model().OnBucketCollapsed(bucket_row);
        }
    }
}

void TreeViewController::SaveViewScroll(Search &search)
{
    ++ModelProbes::instance().scroll_captures;
    SearchViewState::ScrollAnchor anchor;
    anchor.scrollbar_value = m_view.verticalScrollBar()->value();
    const QModelIndex top = m_view.indexAt(QPoint(0, 0));
    const ItemsModel::RowRef ref = search.model().Locate(top);
    if (ref.isItem()) {
        // The top row is an item: anchor on its bucket key and stable
        // item id so the same item returns to the top after the reset.
        const Bucket &bucket = search.bucket(ref.bucket_row);
        anchor.bucket_key = LocationInventory::KeyFor(bucket.location());
        if (bucket.has_item(ref.item_row)) {
            anchor.item_id = bucket.item(ref.item_row)->id();
        }
    } else if (ref.isBucket()) {
        // The top row is a bucket header; an empty item_id records that.
        anchor.bucket_key = LocationInventory::KeyFor(search.bucket(ref.bucket_row).location());
    }
    search.viewState().scroll_anchor = std::move(anchor);
}

bool TreeViewController::RestoreViewScroll(Search &search)
{
    ++ModelProbes::instance().scroll_restores;
    const SearchViewState::ScrollAnchor &anchor = search.viewState().scroll_anchor;
    if (anchor.bucket_key) {
        const auto &buckets = search.buckets();
        for (size_t row = 0; row < buckets.size(); ++row) {
            const Bucket &bucket = buckets[row];
            if (LocationInventory::KeyFor(bucket.location()) != *anchor.bucket_key) {
                continue;
            }
            const QModelIndex bucket_index = search.model().BucketIndex(static_cast<int>(row));
            if (anchor.item_id.isEmpty()) {
                // The anchor was the bucket header itself.
                m_view.scrollTo(bucket_index, QAbstractItemView::PositionAtTop);
                return true;
            }
            const auto &items = bucket.items();
            for (size_t n = 0; n < items.size(); ++n) {
                if (items[n]->id() == anchor.item_id) {
                    m_view.scrollTo(search.model().index(static_cast<int>(n), 0, bucket_index),
                                    QAbstractItemView::PositionAtTop);
                    return true;
                }
            }
            // The anchored item was removed: fall through to the raw value —
            // never scroll the anchor's bucket header to the top (R6-3
            // post-freeze amendment).
            break;
        }
    }
    m_view.verticalScrollBar()->setValue(anchor.scrollbar_value);
    return false;
}
