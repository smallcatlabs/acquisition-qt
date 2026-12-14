// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz
// Decisions: M3

#include "ui/treeviewcontroller.h"

#include <QEvent>
#include <QHeaderView>
#include <QModelIndex>
#include <QMouseEvent>
#include <QScopedValueRollback>
#include <QScrollBar>
#include <QTreeView>

#include <set>
#include <utility>

#include <spdlog/spdlog.h>

#include "itemlocation.h"
#include "items_model.h"
#include "locationinventory.h"
#include "modelprobes.h"
#include "search.h"

TreeViewController::TreeViewController(QTreeView &view, QObject *parent)
    : QObject(parent)
    , m_view(view)
    , m_viewport(view.viewport())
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
    // The press on the rows (#639): mouse events go to the viewport, focus
    // and visibility to the view.
    m_view.viewport()->installEventFilter(this);
    m_view.installEventFilter(this);
}

bool TreeViewController::eventFilter(QObject *watched, QEvent *event)
{
    // Nothing is asked of the view here: this is also called with the
    // events of a view that is being destroyed (m_viewport).
    if (watched == m_viewport) {
        switch (event->type()) {
        case QEvent::MouseButtonPress:
        case QEvent::MouseButtonDblClick:
            OpenPress();
            break;
        case QEvent::MouseButtonRelease:
            // With two buttons down, the press lasts until the second is up.
            if (static_cast<QMouseEvent *>(event)->buttons() == Qt::NoButton) {
                EndPress();
            }
            break;
        case QEvent::ContextMenu:
            EndPress();
            break;
        default:
            break;
        }
    } else if (watched == &m_view) {
        switch (event->type()) {
        case QEvent::FocusOut:
        case QEvent::WindowDeactivate:
        case QEvent::Hide:
            EndPress();
            break;
        default:
            break;
        }
    }
    return QObject::eventFilter(watched, event);
}

void TreeViewController::OpenPress()
{
    // An earlier press that is over has had its release handled by the view
    // by now: it does not hold the rows into this one.
    FinishPress();
    m_press = Press::Down;
}

void TreeViewController::EndPress()
{
    if (m_press != Press::Down) {
        return;
    }
    m_press = Press::Ending;
    QMetaObject::invokeMethod(this, &TreeViewController::FinishPress, Qt::QueuedConnection);
}

void TreeViewController::FinishPress()
{
    if (m_press != Press::Ending) {
        return; // no press is over: a queued call that a new press overtook
    }
    // The rows are let go before anything that waited is done: what is done
    // can change a price in turn (a selection that settles on other rows
    // saves the price being typed), and that is then followed at once.
    const PriceWork waited = std::exchange(m_waiting, PriceWork{});
    m_press = Press::None;
    if (waited.sort && m_search) {
        // One pass over the materialized buckets still marked. A delta or a
        // reset that came first has sorted them, and this then moves no row.
        m_search->model().Resort();
    }
    if (waited.reconcile) {
        emit priceReconciliationDue();
    }
}

void TreeViewController::SortAfterPriceChange(const std::vector<int> &bucket_rows)
{
    if (!m_search || bucket_rows.empty()) {
        return; // no search is shown, or no visible order changed
    }
    ItemsModel &model = m_search->model();
    if (pressOpen()) {
        // The buckets keep their rows where they are, with the mark that
        // their order is invalid, and the model is not sorted: as a
        // background search waits for its activation (M3 D2), and whatever
        // sorts first finds them, FinishPress or a delta or a reset.
        m_waiting.sort = true;
        model.SetSorted(false);
        return;
    }
    // The layout operation matches the affected scope (S3 review round 1):
    // one bucket, and the whole dance scopes to it; several, and one
    // view-wide pass beats per-bucket signal storms.
    if (bucket_rows.size() == 1) {
        model.ResortBucket(bucket_rows.front());
    } else {
        model.Resort();
    }
}

bool TreeViewController::HoldPriceReconciliation()
{
    if (!pressOpen()) {
        return false;
    }
    m_waiting.reconcile = true;
    return true;
}

QItemSelectionModel &TreeViewController::SelectionModelOf(Search &search)
{
    auto &selection = search.viewState().selection;
    if (!selection) {
        selection = std::make_unique<QItemSelectionModel>(&search.model());
    }
    return *selection;
}

CurrentRow &TreeViewController::Row()
{
    return m_search->viewState().current_row;
}

const CurrentRow &TreeViewController::currentRow() const
{
    static const CurrentRow nothing = NothingCurrent{};
    return m_search ? m_search->viewState().current_row : nothing;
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
    if (!m_search) {
        return; // no search is shown
    }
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
    if (!m_search) {
        return; // no search is shown
    }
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
    // user-collapsed set, maintained from the view's signals (folder-tree D9).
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

void TreeViewController::SettleSelection(const SelectionCapture *capture)
{
    // The price editor is shown the selection once, after the current row
    // and the selection are both settled — not the lapse, the re-adoption
    // or the restore on the way — so a refresh that ends on the same rows
    // leaves a price being typed alone. Every selection change emitted in
    // between waits for it.
    {
        const QScopedValueRollback settling(m_phase, TreePhase::Settling);
        ReconcileSelectionIntent(capture);
        if (capture) {
            RestoreSelection(*capture);
        }
    }
    ShowSelection();
}

LocationInventory::Key TreeViewController::TouchedBucket(const ItemLocation &location) const
{
    return LocationInventory::KeyFor(
        (m_search->GetViewMode() == Search::ViewMode::ByItem) ? ItemLocation() : location);
}

TreeViewController::SelectionCapture TreeViewController::CaptureSelection(
    std::optional<LocationInventory::Key> bucket) const
{
    if (!ViewShowsSearch()) {
        SelectionCapture capture;
        capture.bucket = bucket;
        return capture;
    }
    return CaptureSelectionOf(*m_view.selectionModel(), bucket);
}

TreeViewController::SelectionCapture TreeViewController::CaptureSelectionOf(
    const QItemSelectionModel &selection, std::optional<LocationInventory::Key> bucket) const
{
    SelectionCapture capture;
    capture.bucket = bucket;
    const ItemsModel &model = m_search->model();
    capture.current_selected = selection.isSelected(selection.currentIndex());
    QModelIndex only_parent;
    if (bucket) {
        const int bucket_row = m_search->rowForKey(*bucket);
        if (bucket_row < 0) {
            return capture; // the bucket is not shown, so nothing in it is selected
        }
        only_parent = model.BucketIndex(bucket_row);
    }
    // The selected rows of the delta's bucket, from the selection's ranges.
    // Rows selected in other buckets are not read; the ranges themselves
    // are scanned once, as any QItemSelectionModel query does.
    auto &probes = ModelProbes::instance();
    for (const QItemSelectionRange &range : selection.selection()) {
        if (bucket && (range.parent() != only_parent)) {
            continue;
        }
        const ItemsModel::RowRef ref = model.Locate(range.parent());
        if (!ref.isBucket()) {
            continue; // header rows
        }
        const Bucket &parent = m_search->bucket(ref.bucket_row);
        for (int row = range.top(); row <= range.bottom(); ++row) {
            if (probes.enabled) {
                ++probes.selection_restore_steps;
            }
            if (parent.has_item(row) && !parent.item(row)->id().isEmpty()) {
                const Item &item = *parent.item(row);
                capture.items.emplace(item.id(), LocationInventory::KeyFor(item.location()));
            }
        }
    }
    return capture;
}

std::set<LocationInventory::Key> TreeViewController::CaptureSelectedHeaders(
    const QItemSelectionModel &selection) const
{
    // Header rows are at the top level, or under a folder; the ranges under
    // a tab hold items only and are not read.
    std::set<LocationInventory::Key> headers;
    const ItemsModel &model = m_search->model();
    for (const QItemSelectionRange &range : selection.selection()) {
        const ItemsModel::RowRef parent = model.Locate(range.parent());
        if (parent.isBucket() && !m_search->isFolderBucket(parent.bucket_row)) {
            continue;
        }
        for (int row = range.top(); row <= range.bottom(); ++row) {
            const ItemsModel::RowRef ref = model.Locate(model.index(row, 0, range.parent()));
            if (ref.isBucket()) {
                headers.insert(
                    LocationInventory::KeyFor(m_search->bucket(ref.bucket_row).location()));
            }
        }
    }
    return headers;
}

void TreeViewController::RestoreSelection(const SelectionCapture &capture)
{
    if ((capture.items.empty() && capture.headers.empty()) || !ViewShowsSearch()) {
        return;
    }
    std::vector<int> bucket_rows;
    if (capture.bucket) {
        if (const int row = m_search->rowForKey(*capture.bucket); row >= 0) {
            bucket_rows.push_back(row);
        }
    } else {
        for (int row = 0; row < static_cast<int>(m_search->buckets().size()); ++row) {
            bucket_rows.push_back(row);
        }
    }
    // One walk of the delta's bucket. An item that left its tab is not
    // selected again, wherever it went.
    const ItemsModel &model = m_search->model();
    QItemSelectionModel &selection = *m_view.selectionModel();
    QItemSelection rows;
    auto &probes = ModelProbes::instance();
    if (capture.items.empty()) {
        bucket_rows.clear();
    }
    for (const int bucket_row : bucket_rows) {
        const QModelIndex parent = model.BucketIndex(bucket_row);
        const Items &items = m_search->bucket(bucket_row).items();
        for (size_t row = 0; row < items.size(); ++row) {
            if (probes.enabled) {
                ++probes.selection_restore_steps;
            }
            const Item &item = *items[row];
            if (capture.items.count({item.id(), LocationInventory::KeyFor(item.location())}) == 0) {
                continue;
            }
            const QModelIndex index = model.index(static_cast<int>(row), 0, parent);
            if (!selection.isSelected(index)) {
                rows.select(index, index);
            }
        }
    }
    // The headers kept by their stable key (a search shown again after a
    // reset, #298): those still shown are selected again.
    for (const LocationInventory::Key &key : capture.headers) {
        if (const int bucket_row = m_search->rowForKey(key); bucket_row >= 0) {
            const QModelIndex index = model.BucketIndex(bucket_row);
            if (!selection.isSelected(index)) {
                rows.select(index, index);
            }
        }
    }
    if (!rows.isEmpty()) {
        selection.select(rows, QItemSelectionModel::Select | QItemSelectionModel::Rows);
    }
}

void TreeViewController::SelectWithoutExpanding(const QModelIndex &index,
                                                QItemSelectionModel::SelectionFlags flags)
{
    // Making a row current has the view scroll to it, and QTreeView's
    // scrollTo first expands every collapsed ancestor of the row. A
    // reselection the refresh makes on the user's behalf must not undo a
    // collapse the user made (folder-tree D9: a collapsed folder stays
    // collapsed; the same holds for a collapsed tab) — an expanded signal
    // here would also drop the folder from the user-collapsed set. The
    // view only expands while its items are expandable, so that is switched
    // off for the one call: a row hidden under a collapsed ancestor becomes
    // current and selected where it is, and a visible row is scrolled to as
    // before.
    const bool expandable = m_view.itemsExpandable();
    m_view.setItemsExpandable(false);
    m_view.selectionModel()->setCurrentIndex(index, flags);
    m_view.setItemsExpandable(expandable);
}

void TreeViewController::NoteCurrentRowSelection()
{
    // Called before every pass that can remove the current row (a delta,
    // the final snapshot, a refilter): while the row is present, the flag
    // follows its selection, so once the row lapses the flag describes it
    // at that moment and nothing older.
    //
    // The same item stays current and nothing is drawn, so the record is
    // made in place, not by setting the row again.
    auto *current = std::get_if<CurrentItem>(&Row());
    if (current && ViewShowsSearch()) {
        const QItemSelectionModel &selection = *m_view.selectionModel();
        current->selected = selection.isSelected(selection.currentIndex());
    }
}

void TreeViewController::SetCurrentRow(CurrentRow next, std::optional<CurrentRowDraw> draw)
{
    Row() = std::move(next);
    if (draw) {
        emit currentRowChanged(Row(), *draw);
    }
}

void TreeViewController::LapseCurrentRow()
{
    // The intent belongs to a refresh (R1-3): while one is open, an item
    // is remembered by its id, to be made current again where a delta
    // shows it. Outside a refresh a row that leaves is forgotten at once,
    // so nothing waits for the next refresh to select it (#529).
    SetCurrentRow(m_refresh_open ? Lapse(Row()) : NothingCurrent{}, CurrentRowDraw::WhenSettled);
}

void TreeViewController::ClearViewCurrentIndex()
{
    // Not a selection: the slots ignore it.
    const QScopedValueRollback moving(m_phase, TreePhase::MovingRows);
    m_view.selectionModel()->setCurrentIndex(QModelIndex(), QItemSelectionModel::NoUpdate);
}

void TreeViewController::ReconcileSelectionIntent(const SelectionCapture *capture)
{
    // Only ever settling (SettleSelection): the price editor is shown the
    // result afterwards, so nothing here shows it.
    if (!m_search) {
        return;
    }
    if (const auto *current = std::get_if<CurrentItem>(&Row())) {
        const QModelIndex index = m_search->index(current->item);
        if (index.isValid()) {
            // The row survived (possibly moved). Qt's selection model can
            // drop a child row's visual selection through a top-level
            // move even though its persistent index stays valid —
            // re-assert the selection at the surviving index, when the
            // row was selected before the delta (the user may have
            // deselected the current row).
            if (!m_view.selectionModel()->isSelected(index)
                && (!capture || capture->current_selected)) {
                SelectWithoutExpanding(index,
                                       QItemSelectionModel::Select | QItemSelectionModel::Rows);
            }
            // The details pane's location line renders canonical
            // metadata (S4 review round 1): a metadata delta can rename
            // the selected item's tab without replacing the item, and
            // the reset-reselect cycle that used to refresh the pane is
            // gone from the delta path.
            emit currentRowChanged(Row(), CurrentRowDraw::LocationLine);
        } else {
            // The selected row left. Mid-refresh the intent stays alive
            // and the visual selection lapses (R1-3); outside a refresh
            // nothing is current (#529). The view may have moved current
            // to a neighbor when the row was removed — clear that under
            // the guard so it cannot overwrite the intent. The other
            // selected rows keep their selection (#282).
            ClearViewCurrentIndex();
            LapseCurrentRow();
        }
    }
    if (const auto *bucket = std::get_if<CurrentBucket>(&Row())) {
        // A selected bucket header follows its stable key (S4 review
        // round 1): a metadata delta renames/moves/recolors it in place,
        // so the stored location and the details pane refresh here — the
        // reset-reselect cycle used to do this implicitly. A bucket the
        // filtered-empty convergence removed is no longer current.
        const auto key = LocationInventory::KeyFor(bucket->location);
        const int bucket_row = m_search->rowForKey(key);
        if (bucket_row >= 0) {
            const ItemLocation &fresh = m_search->bucket(bucket_row).location();
            const bool rendered_changed = !fresh.RendersSameAs(bucket->location);
            if (rendered_changed) {
                SetCurrentRow(CurrentBucket{fresh}, CurrentRowDraw::WhenSettled);
            }
        } else {
            ClearViewCurrentIndex();
            SetCurrentRow(NothingCurrent{}, CurrentRowDraw::WhenSettled);
        }
    }
    // An item is lapsed only while a refresh is open (LapseCurrentRow,
    // EndRefresh).
    if (const auto *lapsed = std::get_if<LapsedItem>(&Row())) {
        // Re-adoption through the global identity index: any delta
        // inserting an item with the intent's id — any bucket — restores
        // the current row via the normal selection path. It leaves the
        // rest of the selection alone (#282), and selects the row only if
        // it was selected when it left.
        //
        // The row is made current through the view, and the view's
        // currentChanged makes it current here (OnCurrentItemChanged), as a
        // click would: the intent's id becomes the item's again by the same
        // transition as the user's, and the pane draws it once settled.
        // `lapsed` does not outlive that call.
        const bool was_selected = lapsed->was_selected;
        if (const auto adopted = m_search->visibleItemById(lapsed->id)) {
            const QModelIndex index = m_search->index(adopted);
            if (index.isValid()) {
                SelectWithoutExpanding(index,
                                       was_selected ? (QItemSelectionModel::Select
                                                       | QItemSelectionModel::Rows)
                                                    : QItemSelectionModel::NoUpdate);
            }
        }
    }
}

void TreeViewController::EndRefresh()
{
    m_refresh_open = false;
    // The intent's window is closed (R2-1), and a lapsed item is forgotten
    // with it. While the window was open, every pass that could show the
    // item again made it current, so one still lapsed is not shown; and
    // whatever shows it after this is not this refresh's to select. The
    // pane shows nothing for either state, so it is not drawn.
    if (m_search && std::holds_alternative<LapsedItem>(Row())) {
        SetCurrentRow(NothingCurrent{}, std::nullopt);
    }
}

void TreeViewController::ResetModel(LostScrollAnchor lost_anchor, const std::function<void()> &reset)
{
    if (!m_search) {
        return; // no search is shown
    }
    bool current_on_screen = false;
    {
        // The view's signals are ignored until expansion is restored: the
        // empty selection a reset leaves is not the user's, and is not
        // shown to the price editor; it is shown the restored one (#298).
        const QScopedValueRollback moving(m_phase, TreePhase::MovingRows);

        // Capture expansion and scroll immediately before every reset (M2
        // R6-3) — including the refresh paths that used to restore without
        // saving, which replayed stale state on every throttled tick.
        // Capture only when the view is actually showing this search's
        // model: during a tab switch it still shows the outgoing search,
        // whose state LeaveSearch already saved.
        if (ViewShowsSearch()) {
            SaveViewExpansion(*m_search);
            SaveViewScroll(*m_search);
            current_on_screen = CurrentRowOnScreen();
        }
        NoteCurrentRowSelection();

        reset();

        RestoreViewExpansion(*m_search);
        emit expansionRestored();
    }

    {
        // The reselection goes through the view as the user's selection
        // does, so that the current row follows it and the intent is the
        // item's id again by the same transition as a click. The price
        // editor is not told on the way: it is shown the selection once,
        // when it has settled (SettleSelection, #298).
        const QScopedValueRollback settling(m_phase, TreePhase::Settling);
        // A search shown again keeps its own selection model (#298): unless
        // its model was reset, it still holds the current row and the
        // selection, and nothing is made current; if it was, the current row
        // follows its item and is selected only if it was.
        const QItemSelectionModel::SelectionFlags reselect = QItemSelectionModel::Select
                                                             | QItemSelectionModel::Rows;
        if (!m_switch) {
            ReselectCurrentItem(reselect);
        } else if (m_switch->reset) {
            ReselectCurrentItem(m_switch->kept.current_selected ? reselect
                                                                : QItemSelectionModel::NoUpdate);
        }
        if (!RestoreViewScroll(*m_search)
            && (lost_anchor == LostScrollAnchor::BringCurrentRowIntoView) && current_on_screen
            && !CurrentRowOnScreen()) {
            // The top row the scroll position was kept by is gone — always so
            // across a view-mode switch, whose rows share no bucket — and the
            // scroll bar's old value has moved the row the user is on off
            // screen: it is brought back, without opening what holds it. A
            // refilter keeps the raw value (M2 R6-3, M3 D6).
            const bool expandable = m_view.itemsExpandable();
            m_view.setItemsExpandable(false);
            m_view.scrollTo(m_view.selectionModel()->currentIndex());
            m_view.setItemsExpandable(expandable);
        }

        // The intent pass runs on refilter paths too (S4 review round 1): an
        // id that reappeared only in a refilter's fresh result re-adopts
        // here — the contract covers the delta path and the refilter alike.
        // A search shown again whose model was reset selects again the rows
        // it kept that are still shown in their tab, as after a refresh
        // (#298).
        SettleSelection(m_switch ? &m_switch->kept : nullptr);
    }
    // The price editor is shown what is selected now, once.
    ShowSelection();
}

bool TreeViewController::CurrentRowOnScreen() const
{
    // By where the row is top to bottom: scrolled sideways, its current
    // cell can be off an edge while the row is in view. A row under a
    // collapsed parent has no rectangle.
    const QModelIndex current = m_view.selectionModel()->currentIndex();
    const QRect row = m_view.visualRect(current);
    return current.isValid() && row.isValid() && (row.bottom() >= 0)
           && (row.top() < m_view.viewport()->height());
}

void TreeViewController::OnCurrentItemChanged(const QModelIndex &current,
                                              const QModelIndex &previous)
{
    Q_UNUSED(previous);
    spdlog::trace("TreeViewController::OnCurrentItemChange() entered");
    // Row operations make the view shuffle its current index (removing
    // the current row moves current to a neighbor); those shifts are not
    // selections and must not overwrite the intent (R1-3) — the
    // application's own reconcile pass settles selection afterward.
    if ((m_phase == TreePhase::MovingRows) || !m_search) {
        return;
    }
    emit viewCurrentChanged();

    if (!current.isValid()) {
        return;
    }

    const ItemsModel::RowRef ref = m_search->model().Locate(current);
    if (!ref.isBucket()) {
        // Clicked on an item. The warning branches drop the stored item or
        // bucket, so the panel clears rather than rendering stale state
        // (F44); a refresh's intent is kept, as a lapse keeps it.
        const int bucket_row = ref.bucket_row;
        if (ref.isItem()) {
            const Bucket &bucket = m_search->bucket(bucket_row);
            const int item_row = ref.item_row;
            if (bucket.has_item(item_row)) {
                // A selection wins at any time (R1-3): the intent follows
                // the selected item's stable id. What was recorded of the
                // selection stays until the next pass records it again.
                SetCurrentRow(CurrentItem{bucket.item(item_row), RecordedSelection(Row())},
                              CurrentRowDraw::WhenSettled);
            } else {
                spdlog::warn("OnCurrentItemChanged(): parent bucket {} does not have {} rows",
                             bucket_row,
                             item_row);
                LapseCurrentRow();
            }
        } else {
            spdlog::warn("OnCurrentItemChanged(): parent bucket {} does not exist", bucket_row);
            LapseCurrentRow();
        }
    } else {
        // Clicked on a bucket
        SetCurrentRow(CurrentBucket{m_search->bucket(ref.bucket_row).location()},
                      CurrentRowDraw::WhenSettled);
    }
    ShowSelection();
}

std::shared_ptr<Item> TreeViewController::OccurrenceInItsTab(const Item &item) const
{
    if (item.id().isEmpty()) {
        return nullptr;
    }
    const int bucket_row = m_search->rowForKey(TouchedBucket(item.location()));
    if (bucket_row < 0) {
        return nullptr;
    }
    const auto tab = LocationInventory::KeyFor(item.location());
    for (const auto &candidate : m_search->bucket(bucket_row).items()) {
        if ((candidate->id() == item.id())
            && (LocationInventory::KeyFor(candidate->location()) == tab)) {
            return candidate;
        }
    }
    return nullptr;
}

void TreeViewController::ReselectCurrentItem(QItemSelectionModel::SelectionFlags flags)
{
    ++ModelProbes::instance().reselects;
    spdlog::trace("TreeViewController::ReselectCurrentItem() entered");

    // A bucket (stash tab header row) can be the current selection too (F43).
    if (const auto *bucket = std::get_if<CurrentBucket>(&Row())) {
        // A copy: reselecting it changes what is current.
        const ItemLocation location = bucket->location;
        ReselectCurrentBucket(location, flags);
        return;
    }
    const auto *current = std::get_if<CurrentItem>(&Row());
    if (!current) {
        spdlog::trace("TreeViewController::ReselectCurrentItem() nothing was selected");
        return;
    }

    // Global stable-identity reselection (M2 R6-3): the refilter replaced
    // this item's object if its tab streamed a delta, and may have filed it
    // under another tab if it moved mid-refresh. Adopt the current object
    // for the selection AND the details panel — the old pointer is exactly
    // what a streamed replacement invalidates. Items without a server id
    // fall back to pointer identity below.
    std::shared_ptr<Item> item = current->item;
    // A search shown again after refiltering (#298): during a refresh two
    // tabs can hold the same id (an item moved, its old tab not refreshed
    // yet). The occurrence in the item's own tab is preferred, as the
    // selection restored after it is kept by (id, tab), so that the two
    // are one row; the id is looked up across tabs only if it has left.
    std::shared_ptr<Item> adopted = m_switch ? OccurrenceInItsTab(*item) : nullptr;
    if (!adopted) {
        adopted = m_search->visibleItemById(item->id());
    }
    if (adopted) {
        if (adopted != item) {
            item = adopted;
            // Re-render the details panel from the replacement object, the
            // same deferred path a user selection takes.
            SetCurrentRow(CurrentItem{item, current->selected}, CurrentRowDraw::WhenSettled);
        }
    }

    // Look for the new index of the currently selected item.
    const QModelIndex index = m_search->index(item);

    if (!index.isValid()) {
        // The previously selected item is no longer in search results.
        spdlog::trace(
            "TreeViewController::ReselectCurrentItem() the previously selected item is gone");
        LapseCurrentRow();
    } else {
        // Reselect the item in the updated layout: the current row again,
        // selected as `flags` says (#298), where it is.
        //
        // The order matters. The replacement object is made current above,
        // before the view is touched; the view's currentChanged then makes
        // the same object current again through OnCurrentItemChanged, as a
        // click would, which is what keeps the intent the item's id. The
        // pane, asked to draw the object it was just given, draws it once
        // (resetKeepingTheCurrentItemDoesNotDrawItAgain).
        spdlog::trace("TreeViewController::ReselectCurrentItem() reselecting the previous item");
        SelectWithoutExpanding(index, flags);
    }
}

void TreeViewController::ReselectCurrentBucket(const ItemLocation &location,
                                               QItemSelectionModel::SelectionFlags flags)
{
    const auto &buckets = m_search->buckets();
    for (size_t row = 0; row < buckets.size(); ++row) {
        if (buckets[row].location() == location) {
            spdlog::trace(
                "TreeViewController::ReselectCurrentBucket() reselecting the previous bucket");
            const QModelIndex index = m_search->model().BucketIndex(static_cast<int>(row));
            SelectWithoutExpanding(index, flags);
            return;
        }
    }
    // The previously selected bucket is no longer in the search results.
    spdlog::trace(
        "TreeViewController::ReselectCurrentBucket() the previously selected bucket is gone");
    SetCurrentRow(NothingCurrent{}, CurrentRowDraw::WhenSettled);
}

void TreeViewController::OnSelectionChanged()
{
    // Row operations shuffle the selection mid-delta; the reconcile pass
    // settles it and shows it afterwards.
    ShowSelection();
}

void TreeViewController::ConnectSelectionModel()
{
    disconnect(m_current_item_conn);
    disconnect(m_selection_conn);
    // This updates the item information when current item changes.
    m_current_item_conn = connect(m_view.selectionModel(),
                                  &QItemSelectionModel::currentChanged,
                                  this,
                                  &TreeViewController::OnCurrentItemChanged);
    // The price editor shows the selected rows; a selection can change
    // without the current row changing (a ctrl-click on it).
    m_selection_conn = connect(m_view.selectionModel(),
                               &QItemSelectionModel::selectionChanged,
                               this,
                               &TreeViewController::OnSelectionChanged);
}

void TreeViewController::LeaveSearch()
{
    if (!m_search) {
        return; // no search is shown
    }
    SaveViewExpansion(*m_search);
    // Scroll is captured here too (R6-3): this is the last moment the
    // view still shows the outgoing search's model. When the dirty
    // search is reactivated, ResetModel's capture gate correctly skips it
    // (the view shows the other search), so THIS save is what its restore
    // replays.
    SaveViewScroll(*m_search);
    // The search keeps its current row and its selection, in its own
    // selection model (#298). An intent belongs to the refresh window of
    // the shown search (R1-3) and is not kept.
    if (std::holds_alternative<LapsedItem>(Row())) {
        Row() = NothingCurrent{};
    }
    // Its selection model no longer drives the details pane or the price
    // editor.
    disconnect(m_current_item_conn);
    disconnect(m_selection_conn);
    // R2-4: residency is scoped to the active search. Deactivation
    // evicts every key vector; orders and flags persist, so a clean
    // search reactivates without a refilter and rehydrates lazily.
    m_search->EvictResidentKeys();
}

void TreeViewController::ShowSearch(Search &incoming, const std::function<void()> &activate)
{
    // What is current is the incoming search's own, and so are its
    // current index and selection, in its selection model (#298). It is
    // drawn once the reset below has settled.
    m_search = &incoming;
    const QItemSelectionModel &selection = SelectionModelOf(incoming);
    SearchSwitch shown;
    shown.kept.current_selected = selection.isSelected(selection.currentIndex());
    // Recorded as NoteCurrentRowSelection records it, for a lapse.
    if (auto *current = std::get_if<CurrentItem>(&Row())) {
        current->selected = shown.kept.current_selected;
    }
    // A search that changed in the background refilters when it is shown
    // (R1-7), which resets its model and empties its selection. Its model
    // is as the user left it until then (a background search applies no
    // delta), so the selection is read just before the reset, and only
    // then.
    const auto capture = connect(&incoming.model(),
                                 &QAbstractItemModel::modelAboutToBeReset,
                                 this,
                                 [this, &selection, &shown] {
                                     if (!shown.reset) {
                                         const bool current_selected = shown.kept.current_selected;
                                         shown.kept = CaptureSelectionOf(selection, std::nullopt);
                                         shown.kept.headers = CaptureSelectedHeaders(selection);
                                         shown.kept.current_selected = current_selected;
                                         shown.reset = true;
                                     }
                                 });
    {
        // Showing the search, its reset, reselection and settling are one
        // span: the price editor is shown the selection once, at its end.
        const QScopedValueRollback settling(m_phase, TreePhase::Settling);
        m_switch = &shown;
        activate();
        m_switch = nullptr;
    }
    disconnect(capture);
    ShowSelection();
    // A current item is drawn now rather than after the pane's delay
    // (superseding any deferred draw a reselection started), and with
    // nothing current the outgoing search's item is cleared.
    emit currentRowChanged(Row(), CurrentRowDraw::Now);
}

void TreeViewController::ShowModel()
{
    if (!m_search) {
        return; // no search is shown
    }
    ItemsModel &model = m_search->model();
    m_view.setSortingEnabled(false);
    if (!ViewShowsSearch()) {
        // setModel() makes the view a selection model of its own, which it
        // never deletes (QAbstractItemView docs). The search's own replaces
        // it at once, and it is deleted; the outgoing search's stays with
        // that search.
        m_view.setModel(&model);
        QItemSelectionModel *made = m_view.selectionModel();
        // The view scrolls to the selection model's current row when given
        // it, and scrolling expands the tabs and folders that hold the row:
        // switched off for the call, so a row under a collapsed tab or
        // folder comes back where it is (folder-tree D9).
        const bool expandable = m_view.itemsExpandable();
        m_view.setItemsExpandable(false);
        m_view.setSelectionModel(&SelectionModelOf(*m_search));
        m_view.setItemsExpandable(expandable);
        if (made && (made != m_view.selectionModel())) {
            delete made;
        }
    }
    ConnectSelectionModel();
    m_view.header()->setSortIndicator(model.GetSortColumn(), model.GetSortOrder());
    m_view.setSortingEnabled(true);
}

Search::DeltaApplication TreeViewController::ApplyTabDelta(const ItemLocation &location,
                                                           const Items &items,
                                                           const RowsApplied &applied)
{
    if (!m_search) {
        return {}; // no search is shown
    }
    // The first delta opens the selection-intent window (R1-3).
    m_refresh_open = true;
    NoteCurrentRowSelection();
    const SelectionCapture capture = CaptureSelection(TouchedBucket(location));
    // The active search applies the delta now: bucket-scoped row
    // operations in By-Tab (D3), the flat sorted merge in By-Item (D4,
    // S5 — the M2 D9 throttled fallback is gone).
    const auto result = [&] {
        const QScopedValueRollback moving(m_phase, TreePhase::MovingRows);
        return m_search->ApplyTabDelta(location, items);
    }();
    if (result.processed) {
        FinishRows(result.model_changed, result.inserted_bucket_rows, capture, applied);
    }
    return result;
}

Search::DeltaApplication TreeViewController::ApplyChildReconciliation(
    const ItemLocation &parent,
    const std::vector<FetchSourceKey> &expected,
    const RowsApplied &applied)
{
    if (!m_search) {
        return {}; // no search is shown
    }
    m_refresh_open = true; // the intent window covers every delta form
    NoteCurrentRowSelection();
    const SelectionCapture capture = CaptureSelection(TouchedBucket(parent));
    const auto result = [&] {
        const QScopedValueRollback moving(m_phase, TreePhase::MovingRows);
        return m_search->ApplyChildReconciliation(parent, expected);
    }();
    if (result.processed) {
        FinishRows(result.model_changed, result.inserted_bucket_rows, capture, applied);
    }
    return result;
}

Search::SnapshotReconciliation TreeViewController::ReconcileFinalSnapshot(const Items &published,
                                                                          const RowsApplied &applied)
{
    if (!m_search) {
        return {}; // no search is shown
    }
    NoteCurrentRowSelection();
    const SelectionCapture capture = CaptureSelection(std::nullopt);
    const auto result = [&] {
        const QScopedValueRollback moving(m_phase, TreePhase::MovingRows);
        return m_search->ReconcileFinalSnapshot(published);
    }();
    // Buckets the reconciliation inserted expand by the same rules as a
    // delta's inserted buckets.
    FinishRows(result.model_changed, result.inserted_bucket_rows, capture, applied);
    return result;
}

void TreeViewController::FinishRows(bool model_changed,
                                    const std::vector<int> &inserted_bucket_rows,
                                    const SelectionCapture &capture,
                                    const RowsApplied &applied)
{
    ExpandInsertedBuckets(inserted_bucket_rows);
    applied(model_changed);
    SettleSelection(&capture);
}

void TreeViewController::ShowSelection()
{
    // The editor is shown the selected rows when the selection is the
    // user's: rows that are moving are not shown to it, and settling shows
    // it the result at its end.
    if (m_phase == TreePhase::Idle) {
        emit selectionSettled();
    }
}
