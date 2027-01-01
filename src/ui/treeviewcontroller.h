// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QItemSelectionModel>
#include <QObject>
#include <QString>

#include <functional>
#include <optional>
#include <set>
#include <utility>
#include <vector>

#include "currentrow.h"
#include "fetchsourcekey.h"
#include "item.h"
#include "locationinventory.h"
#include "search.h"

class QEvent;
class QModelIndex;
class QTreeView;

class ItemLocation;

// How the item tree keeps its place (#298): expansion, scroll, what is
// current and the selection, across a search's deltas, resets and switches.
// It works on one QTreeView and the Search it shows, and keeps each
// search's place in that search's SearchViewState.
//
// It tells its owner what is current (currentRowChanged), when the
// selection is the user's to act on (selectionSettled), and when the view's
// current row moved for a selection (viewCurrentChanged).
//
// It also holds the rows still under a mouse press (#639): what a price
// change asks of them is asked here, and waits while a press is open
// (sortAfterPriceChange, holdPriceReconciliation).
class TreeViewController : public QObject
{
    Q_OBJECT
public:
    explicit TreeViewController(QTreeView &view, QObject *parent = nullptr);

    // The search the tree shows. Until one is shown, and after the shown
    // one is forgotten, there is none, and every command below does
    // nothing.
    Search *search() const { return m_search; }
    // What is current in the tree.
    const CurrentRow &currentRow() const;
    // Whether a refresh holds the selection intent's window open (M3 D3):
    // opened by the first delta, closed by endRefresh.
    bool refreshOpen() const { return m_refresh_open; }

    // Leaves the shown search: its expansion, scroll and current row are
    // kept in its view state.
    void leaveSearch();
    // Shows `incoming`, whose saved current row becomes current. `activate`
    // makes it ready to be shown (and resets its model through resetModel);
    // the details pane is then drawn at once.
    void showSearch(Search &incoming, const std::function<void()> &activate);
    // The shown search is being destroyed, and its selection model with it;
    // nothing is shown until the next showSearch.
    void forgetSearch() { m_search = nullptr; }

    // Gives the view the shown search's model, if it does not show it, with
    // the model's sort indicator: the reset of a search switch.
    void showModel();

    // Every reset of the shown search's model goes through this: a
    // refilter, a search switch and a view-mode switch (M3 D6). Expansion,
    // scroll and the current row's selection are captured, `reset` runs,
    // and then expansion is restored, the current row is made current and
    // selected again, scroll is restored and the selection settled.
    // `lost_anchor` says what happens when the scroll position's top row
    // is not found after the reset.
    enum class LostScrollAnchor {
        // The scroll bar's old value (M3 D6): a refilter.
        RestoreRawScrollValue,
        // The old value, then the current row, if it was on screen, brought
        // back on screen: a view-mode switch, whose anchor never resolves.
        BringCurrentRowIntoView,
    };
    void resetModel(LostScrollAnchor lost_anchor, const std::function<void()> &reset);

    // What the owner does once rows have moved and inserted buckets are
    // expanded, before the selection settles: `model_changed` says whether
    // any model operation ran.
    using RowsApplied = std::function<void(bool model_changed)>;
    // A delta, applied to the shown search as row operations (M3 D3/D4):
    // opens the intent's window, keeps the selection of the bucket it
    // touches, expands what it inserted, and settles the selection. A delta
    // the search did not process changes nothing here.
    Search::DeltaApplication applyTabDelta(const ItemLocation &location,
                                           const Items &items,
                                           const RowsApplied &applied);
    Search::DeltaApplication applyChildReconciliation(const ItemLocation &parent,
                                                      const std::vector<FetchSourceKey> &expected,
                                                      const RowsApplied &applied);
    // The row reconciliation against the published items: the final
    // snapshot, and a price change with a price-dependent filter (#268).
    Search::SnapshotReconciliation reconcileFinalSnapshot(const Items &published,
                                                          const RowsApplied &applied);
    // Closes the intent's window: the final snapshot (after its reconciliation)
    // or the terminal event. A lapsed item, which the refresh did not show
    // again, is forgotten, so that no later refresh selects it.
    void endRefresh();

    // Every bucket header, and never an item row (folder-tree D9).
    void expandAll();
    void collapseAll();

    // Whether a mouse press is open on the tree's rows (#639): from a
    // button going down on them until the view has handled the release of
    // the last one, or until the tree can no longer count on being given
    // that release (endPress). While one is open, a price change moves no
    // row.
    bool pressOpen() const { return m_press != Press::None; }
    // What a price change asks of the shown search's rows. Each is done at
    // once, or, while a press is open, when it has ended (#639); the price
    // itself is shown at once, in the row where it is.
    //
    // The order (M3 D1 rule 4): `bucket_rows` are the materialized buckets
    // whose order the change invalidated (Search::invalidateBuyoutOrder).
    void sortAfterPriceChange(const std::vector<int> &bucket_rows);
    // The reconciliation with a price-dependent filter (#268), which is the
    // owner's to do: it asks here before it does it. False: it may do it
    // now. True: a press is open and the reconciliation waits, and
    // priceReconciliationDue() says when to ask again.
    bool holdPriceReconciliation();

    // Reads the mouse presses on the view's rows, and what ends one, ahead
    // of the view. It takes no event from the view.
    bool eventFilter(QObject *watched, QEvent *event) override;

signals:
    // What is current changed, or must be drawn again as `draw` says.
    void currentRowChanged(const CurrentRow &row, CurrentRowDraw draw);
    // The selection is the user's to act on: a selection made in the view,
    // or the end of settling it after rows moved. Never while rows move.
    void selectionSettled();
    // The view's current row moved for a selection (not a row operation).
    void viewCurrentChanged();
    // Expansion was restored after a reset.
    void expansionRestored();
    // The press that held back a price change's reconciliation has ended
    // (holdPriceReconciliation).
    void priceReconciliationDue();

private:
    // What the tree view's current-row and selection signals mean (#298).
    // Entered for a span by a QScopedValueRollback, which restores the
    // phase it interrupted.
    enum class TreePhase {
        // They are the user's, or a reselection made for the user: the
        // current row follows them (onCurrentItemChanged), and the price
        // editor is shown the selection.
        Idle,
        // The window is moving rows (a delta, the final snapshot, a model
        // reset, or clearing the view's current index when the current row
        // lapses). Qt moves the current index off removed rows and empties
        // the selection on a reset; those are not selections, and both
        // slots ignore them, so they cannot overwrite the intent or reach
        // the price editor.
        MovingRows,
        // The current row and the selection are settled after rows moved
        // (settleSelection), after a reset (resetModel's reselection), or
        // while a search is shown (showSearch): the current row follows the
        // view as in Idle, since a re-adoption or a reselection is made
        // current through the view, and the price editor is shown the
        // result once, at the end, so a refresh that ends on the same rows
        // leaves a price being typed alone.
        Settling,
    };

    // The mouse press on the tree's rows (#639). While a button is down the
    // view selects by position on every mouse move, however small
    // (QAbstractItemView::mouseMoveEvent; tst_qtassumptions), and reads the
    // rows by position again when it handles the release. So the rows a
    // price change would move stay where the user saw them when pressing,
    // and the press itself is what often changes a price: selecting another
    // row saves the price being typed. A refresh is not held: its deltas
    // and its final snapshot are applied when they arrive, as before.
    //
    // Changed only by openPress, endPress and finishPress.
    enum class Press {
        // No press is open: a price change moves the rows at once.
        None,
        // A button is down on the rows.
        Down,
        // The press is over (endPress), and the view may still be handling
        // the event that ended it: the rows are held until the event loop
        // next turns, or until the next press, whichever comes first.
        Ending,
    };
    // What a price change has asked of the rows while a press was open, to
    // be done when the press has ended (finishPress). Nothing waits while
    // no press is open.
    struct PriceWork
    {
        // The sort of the materialized buckets whose order is invalid.
        bool sort{false};
        // The owner's reconciliation (priceReconciliationDue).
        bool reconcile{false};
    };
    // A button went down on the rows.
    void openPress();
    // The press is over: the last button came up on the rows, or the tree
    // can no longer count on being given that release, because a context
    // menu was asked for there (its popup takes the mouse), or the view lost
    // the focus, its window was deactivated, or it was hidden. What waits
    // is done by finishPress, queued, and not here: the view has not handled
    // the event yet, and rows are not moved from inside whatever a focus
    // change or a hide is part of.
    void endPress();
    // Lets the rows go, and does what waited: the sort, then the
    // reconciliation. The sort is of the materialized buckets of the shown
    // search whose order is still invalid, in the scope they have
    // (ItemsModel::sortInvalidBuckets): a delta or a reset that came first
    // has sorted its own.
    void finishPress();

    // One delta's view of the selection (M3 D3 as amended, #282). The current
    // item follows the intent (Row). Every other selected row stays selected
    // across a refresh while its item stays in its tab; an item that leaves its
    // tab loses its selection. Nothing is kept for those rows from one delta to
    // the next.
    struct SelectionCapture
    {
        // The bucket the delta touches, walked to restore the selection;
        // nullopt (the final snapshot) for every bucket.
        std::optional<LocationInventory::Key> bucket;
        // Each selected item in that bucket, by stable id and the tab it
        // came from.
        std::set<std::pair<QString, LocationInventory::Key>> items;
        // Whether the current row was selected.
        bool current_selected{false};
        // The selected tab and folder headers, by stable key: kept only for
        // a reset (a search shown again after refiltering, #298), which
        // empties the selection. Row operations leave header rows where
        // they are.
        std::set<LocationInventory::Key> headers;
    };
    SelectionCapture captureSelection(std::optional<LocationInventory::Key> bucket) const;
    // The same, from a selection model of the shown search's model that the
    // view may not be using yet.
    SelectionCapture captureSelectionOf(const QItemSelectionModel &selection,
                                        std::optional<LocationInventory::Key> bucket) const;
    // The selected header rows, by stable key.
    std::set<LocationInventory::Key> captureSelectedHeaders(
        const QItemSelectionModel &selection) const;
    // A search being shown again (showSearch): what its selection model held
    // as it was left, read in full only if its model is reset as it is
    // shown, and whether it was.
    struct SearchSwitch
    {
        SelectionCapture kept;
        bool reset{false};
    };
    // The search's own selection model, made when it is first shown.
    QItemSelectionModel &selectionModelOf(Search &search);
    // The bucket a delta for `location` touches: its tab's in By-Tab, the
    // flat bucket in By-Item.
    LocationInventory::Key touchedBucket(const ItemLocation &location) const;
    // Selects again, by one walk of the captured bucket, the captured
    // items it still holds from the same tab.
    void restoreSelection(const SelectionCapture &capture);
    // What follows a delta's row operations: view-side default-expansion of an
    // inserted bucket, the owner's part, and the selection-intent pass.
    void finishRows(bool model_changed,
                    const std::vector<int> &inserted_bucket_rows,
                    const SelectionCapture &capture,
                    const RowsApplied &applied);
    // Reconciles the current row with the stable-id intent after row
    // operations: a removed current row lapses but keeps the intent; a visible
    // item with the intent's id re-adopts the current row
    // (Search::visibleItemById). It never clears or replaces the rest of the selection,
    // and selects the row only if it was selected (as `capture` records for a
    // delta) (#282).
    void reconcileSelectionIntent(const SelectionCapture *capture = nullptr);
    // Leaves the view no current index, as the window's own move.
    void clearViewCurrentIndex();
    // Settles the current row (reconcileSelectionIntent) and, after a
    // delta, the final snapshot or a search shown again, the selection
    // (restoreSelection), then shows the price editor the result once. The
    // only caller of both.
    void settleSelection(const SelectionCapture *capture);
    // Records whether the current row is selected, while it is present.
    void noteCurrentRowSelection();
    // What is current in the tree: the shown search's own (its view state),
    // including the selection intent (M3 D3): the lapsed item's stable id, held
    // independently of row existence. During an active refresh (first delta to
    // the terminal outcome) a removal keeps it and a later insertion re-adopts
    // it; every refreshFinished outcome closes the window. A user selection
    // overwrites it at any time. Changed only by setCurrentRow, and recorded by
    // noteCurrentRowSelection.
    CurrentRow &row();
    // The one place what is current changes (#298). The details pane draws
    // the result as `draw` says; with none, what it shows does not change (a
    // selection recorded, a lapsed intent closed), or a search switch draws
    // it once its reset has settled.
    void setCurrentRow(CurrentRow next, std::optional<CurrentRowDraw> draw);
    // The current row has left the results. Every such change goes through
    // this: while a refresh is open an item is remembered by its id (the
    // intent); outside a refresh nothing is current (#529).
    void lapseCurrentRow();
    // Makes `index` the current row, applying `flags` to the selection,
    // without the view expanding its collapsed ancestors: a reselection
    // made for the user never undoes the user's collapse (folder-tree D9).
    void selectWithoutExpanding(const QModelIndex &index, QItemSelectionModel::SelectionFlags flags);
    // The shown item with `item`'s id in `item`'s own tab, or null.
    std::shared_ptr<Item> occurrenceInItsTab(const Item &item) const;
    // Makes the current row current again after a reset, applying `flags`
    // to the selection.
    void reselectCurrentItem(QItemSelectionModel::SelectionFlags flags);
    void reselectCurrentBucket(const ItemLocation &location,
                               QItemSelectionModel::SelectionFlags flags);
    // Whether the tree's current row is laid out inside the viewport.
    bool currentRowOnScreen() const;
    // The view's current-row and selection signals.
    void onCurrentItemChanged(const QModelIndex &current, const QModelIndex &previous);
    void onSelectionChanged();
    // The selection is the user's, unless rows are moving or settling.
    void showSelection();
    // Connects the two slots to the view's selection model, after the view
    // was given a model and with it a new selection model.
    void connectSelectionModel();

    // The view-side tail for buckets a delta or the snapshot inserted:
    // folders by the user-collapsed set, tabs by the default-expanded rule.
    void expandInsertedBuckets(const std::vector<int> &bucket_rows);
    void saveViewExpansion(Search &search);
    void restoreViewExpansion(Search &search);
    // Scroll preservation (M3 D6): a top-row anchor (bucket stable key + item
    // stable id) with the raw scrollbar value as the fallback when the anchored
    // row no longer exists after the reset. Restoring returns whether the
    // anchor was found.
    void saveViewScroll(Search &search);
    bool restoreViewScroll(Search &search);
    // The view's expanded/collapsed signals (folder-tree D9): the
    // materialization hooks for bucket headers, and the user-collapsed
    // folder set of the current search.
    void onTreeExpansionChanged(const QModelIndex &index, bool expanded);
    // Whether the view shows the search's model: false only in the middle
    // of a search switch (F41).
    bool viewShowsSearch() const;

    QTreeView &m_view;
    // The view's viewport, which is given the mouse events of the rows
    // (eventFilter). Kept to be compared with, and never used: the window
    // destroys the view before this, the filter is still called while it
    // does, and the view can by then no longer be asked for its viewport.
    const QObject *const m_viewport;
    Search *m_search{nullptr};
    // The selection intent's window: opened by the first delta, closed by the
    // final snapshot or the terminal event, whichever comes first. The current
    // row is a LapsedItem only while it is open.
    bool m_refresh_open{false};
    TreePhase m_phase{TreePhase::Idle};
    Press m_press{Press::None};
    PriceWork m_waiting;
    // Set while showSearch shows a search, for the reset it causes.
    SearchSwitch *m_switch{nullptr};
    // The two slots' connections to the view's selection model, which the
    // view replaces when it is given another search's model.
    QMetaObject::Connection m_current_item_conn;
    QMetaObject::Connection m_selection_conn;
};
