// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2014 Ilya Zhuravlev
// Decisions: M3

#pragma once

#include <QObject>
#include <QString>

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <unordered_map>
#include <utility>
#include <vector>

#include "bucket.h"
#include "column.h"
#include "fetchsourcekey.h"
#include "filters/filterspec.h"
#include "filters/filterstate.h"
#include "filters/itemmatcher.h"
#include "item.h"
#include "items_model.h"
#include "locationinventory.h"
#include "searchviewstate.h"
#include "visibleindex.h"

class BuyoutManager;
class ItemsModel;
class QModelIndex;
struct BuyoutChangeSet;

class Search
{
    Q_GADGET
public:
    enum class ViewMode : int { ByTab = 0, ByItem = 1 };
    Q_ENUM(ViewMode)

    enum class RefreshReason { Unknown, ItemsChanged, SearchFormChanged, TabCreated, TabChanged };
    Q_ENUM(RefreshReason)

    // The inventory resolves bucket metadata to the freshest location seen
    // per stable display key (M2 D6); null (tests without a pipeline) keeps
    // each item's embedded location and the published tab list alone.
    Search(BuyoutManager &bo,
           const QString &caption,
           const FilterCatalog &catalog,
           const LocationInventory *location_inventory = nullptr);
    ~Search();
    void FilterItems(const Items &items);
    const QString &caption() const { return m_caption; }
    // The visible filtered collection, read from the side the delta path
    // maintains: the flat bucket while it is fresh, else the tab buckets in
    // tree order.
    Items items() const;
    const std::vector<std::unique_ptr<Column>> &columns() const { return m_columns; }
    // Null when there is no such column: Qt asks for -1 to mean "no column".
    const Column *columnAt(int column) const
    {
        return ((column >= 0) && (column < static_cast<int>(m_columns.size())))
                   ? m_columns[column].get()
                   : nullptr;
    }
    ItemsModel &model() { return m_model; }
    // How the tree showing this search was left (#297): read and written
    // only by the tree's controller, never here.
    SearchViewState &viewState() { return m_view_state; }

    // Global stable-identity lookup over the visible filtered result:
    // index-backed, so reselection never scans the model and survives an item
    // moving to another tab mid-refresh (D6). Returns null for unknown or empty
    // ids.
    std::shared_ptr<Item> visibleItemById(const QString &id) const
    {
        return m_visible.itemById(id);
    }

    // True when the id index cannot represent every visible occurrence of this
    // id: a duplicated id (the index keeps the first occurrence only, because
    // reselection wants exactly one item) or the empty id shared by id-less
    // items. The buyout repaint falls back to scanning every bucket for such
    // ids.
    bool visibleIdUnindexed(const QString &id) const { return m_visible.unindexed(id); }
    bool defaultExpanded() const { return m_filtered || (m_current_mode == ViewMode::ByItem); }
    const std::vector<Bucket> &buckets() const;
    void RenameCaption(const QString &newName);
    QString GetCaption() const;
    ItemLocation GetTabLocation(const QModelIndex &index) const;
    void SetViewMode(ViewMode mode);
    ViewMode GetViewMode() const { return m_current_mode; }
    bool has_bucket(int row) const;
    const Bucket &bucket(int row) const;
    QModelIndex index(const std::shared_ptr<Item> &item) const;
    void SetRefreshReason(RefreshReason reason) { m_refresh_reason = reason; }

    // Sorts the materialized buckets whose flags are invalid (D2): the
    // By-Item flat bucket always, expanded By-Tab buckets by their marks.
    // Collapsed buckets are untouched — the invalidation events cleared
    // their flags, and their sort defers to expansion.
    void Sort(int column, Qt::SortOrder order);
    // The rows of the buckets Sort would sort: the materialized buckets
    // whose flags are invalid (D2). None while a sort would do nothing.
    std::vector<int> InvalidMaterializedRows() const;

    // Sort-on-expand's per-bucket entry (D2 rule 2), called under the
    // model's layout-change protocol by ItemsModel.
    void SortBucket(int row, int column, Qt::SortOrder order);

    // The view's materialization marks (D1/D2), driven by the tree's
    // expand/collapse signals through ItemsModel. Collapse evicts the
    // bucket's keys; its order and flag persist (D2 rule 3).
    void MarkBucketExpanded(int row);
    void MarkBucketCollapsed(int row);

    // Evicts every resident key vector, both view modes (D1 rule 2). Orders and
    // flags persist. Runs on deactivation and on a sort-column switch.
    void EvictResidentKeys();

    // Makes the keys of a By-Item search's flat bucket resident when the search
    // is activated, so no delta ever meets a flat bucket without keys (D4 rule
    // 1). Called after activation has decided dirtiness: a dirty search
    // refilters instead, and its sort supplies the keys. No-op in By-Tab mode
    // and when keys are already resident.
    void HydrateFlatBucketKeys();

    // D1 rules 2-3: clears every bucket's sorted flag, both view modes —
    // any (column, order) change invalidates every order at once.
    void InvalidateAllOrder();

    // The buyout key effect (D1 rule 4): rebuilds the affected items' entries
    // in whichever key vectors are resident and clears the affected buckets'
    // sorted flags, both view modes, so the batch's re-sort never runs on stale
    // resident keys. Returns the active-mode rows of the affected MATERIALIZED
    // buckets, exactly the set the batch must reorder; an empty return means
    // the batch needs no layout operation at all (collapsed buckets defer to
    // expansion). `column` is the active sort column.
    std::vector<int> InvalidateBuyoutOrder(const BuyoutChangeSet &changes, int column);

    const FilterCatalog &catalog() const { return m_filter_catalog; }
    qsizetype filterStateCount() const { return static_cast<qsizetype>(m_filter_states.size()); }
    const FilterState &filterStateAt(qsizetype index) const;
    // Every filter's state, in the catalogue's order.
    const std::vector<FilterState> &filterStates() const { return m_filter_states; }

    // The only way to change a filter state. Marks the search dirty when the
    // new state differs, so a state changed while this search is in the
    // background still forces a refilter when it is next shown.
    void setFilterState(qsizetype index, FilterState state);

    // The groups of filters that are switched off (#784): their states are
    // kept, and none of them takes part in the search. Changing the set marks
    // the search dirty as setFilterState does.
    const std::set<FilterGroup> &groupsOff() const { return m_groups_off; }
    void setGroupsOff(std::set<FilterGroup> groups);

    // All that the search asks, at once: a state for each filter, in the
    // catalogue's order, and the groups switched off. This is how a search
    // comes to ask what a link of the trade site asks (TradeSearch,
    // tradelink.h), or what another search does.
    void setFilters(const std::vector<FilterState> &states, std::set<FilterGroup> groups_off);

    // Items-dirty: the items under this search changed and its rows were
    // not brought up to date. Set for a background search by every delta
    // and the final snapshot, for the active search by a delta it could not
    // apply (D3), and for any search with a price-dependent filter
    // active by a price change (#268). Cleared by this search's successful
    // refilter and by ReconcileFinalSnapshot, which is authoritative.
    // Consumed by the same refilter-on-next-activation gate as
    // m_states_dirty.
    bool itemsDirty() const { return m_items_dirty; }
    void setItemsDirty(bool dirty) { m_items_dirty = dirty; }
    // Whether a filter whose decision follows the prices is active here
    // (#268): one state check per such filter.
    bool UsesBuyoutDependentFilter() const;

    // The active-filter membership test: the refilter's, a final snapshot's,
    // and the one the delta path applies to every arrival (D3). The first
    // match after the filters changed makes the matcher, and it stays while
    // they do not, so that a delta reads only the mod lines it brought.
    bool MatchesActiveFilters(const Item &item);
    // Drops the matcher, and with it what it holds for each mod line of the
    // session. Runs where the search stops being the shown one, which is the
    // only one that is matched; the next match makes another, and that one
    // match reads every mod line there is, once for each row of the Mods
    // filter: also where it is the match of a delta, after the search was
    // left and shown again without a refilter. A row whose mod no item had
    // pays once more, a place for every line, when a first line of it comes.
    // Both are by the distinct lines of the session, not by its items.
    void ReleaseMatcher() { m_matcher.reset(); }
    // Whether the filter is in force: it is active and its group is not
    // switched off. Every question of what filters this search asks this one.
    bool TakesPart(qsizetype index) const;

    // What applying one delta did (D3).
    //   processed        the search is up to date: the delta was applied, or
    //                    changes nothing visible here. False when it was
    //                    skipped; the caller then marks the search dirty.
    //   content_changed  item rows were removed or inserted: what is derived
    //                    from the rows is stale.
    //   model_changed    any model operation ran, a metadata repaint or an empty
    //                    bucket's included: the view has work to do, such as
    //                    resizing the columns.
    struct DeltaApplication
    {
        bool processed{false};
        bool content_changed{false};
        bool model_changed{false};
        // Buckets inserted by this delta (new tab, or first filter-passing
        // items for a hidden one — and the folder such a bucket needed,
        // folder-tree D7), as final bucket rows, ascending; the caller
        // default-expands them in the view when the search is
        // default-expanded.
        std::vector<int> inserted_bucket_rows;
    };

    // Applies a TabRefreshed delta. By-Tab, bucket-scoped operations (D3):
    // metadata first, so a rename, move or color shows whether or not any item
    // passes the filters; then a source-scoped row replacement within the
    // display bucket, with arrivals merged into the retained sorted order when
    // the bucket is visible and appended arrival-ordered when collapsed.
    // By-Item, on the flat bucket (D4): erase the source's rows as contiguous
    // removeRows runs, then merge the filter-accepted arrivals into the
    // resident sorted order; the By-Tab side is marked stale and rebuilds at
    // the next mode switch. Visible indexes are maintained incrementally in
    // both.
    DeltaApplication ApplyTabDelta(const ItemLocation &location, const Items &items);

    // The result of the final snapshot's reconciliation. The change flags mean
    // what DeltaApplication's do. A new empty tab or a deleted empty bucket
    // sets model_changed only: it must not mark the flat bucket stale.
    struct SnapshotReconciliation
    {
        bool content_changed{false};
        bool model_changed{false};
        // Buckets the reconciliation inserted (final display rows,
        // ascending); the caller default-expands them in the view when the
        // search is default-expanded, like a delta's inserted bucket.
        std::vector<int> inserted_bucket_rows;
    };

    // The authoritative row reconciliation on `ItemsRefreshed` (D3), also run
    // after a price change under a price-dependent filter (#268): one pass
    // diffing this search's model against the post-snapshot published state per
    // stable key — buckets and rows for deleted tabs removed, newly listed tabs
    // inserted at their display positions (unfiltered searches; filtered ones
    // still hide empty buckets), metadata refreshed against the rebased
    // locations, bucket order corrected via move ops. Row operations only,
    // never a reset; O(collection) once per refresh is accepted. The pass is
    // authoritative at the row grain (the diff is by item identity, and the
    // worker publishes the same Item objects the deltas delivered), so any
    // content a skipped delta left stale is replaced here and the items-dirty
    // flag clears. In By-Item mode the diff runs against the flat bucket and
    // the By-Tab side is marked stale for the next mode switch.
    SnapshotReconciliation ReconcileFinalSnapshot(const Items &published);

    // Applies a ChildrenReconciled aggregate as row removals (D3):
    // visible items under the parent's stable key whose fetch source is
    // outside the expected set leave via contiguous removeRows batches —
    // scoped to the parent's bucket in By-Tab, to the parent's rows
    // within the flat bucket in By-Item.
    DeltaApplication ApplyChildReconciliation(const ItemLocation &parent,
                                              const std::vector<FetchSourceKey> &expected);

    // The model's child-index identity: child indexes carry the
    // bucket's stable serial, so top-level insert/remove/move operations
    // never invalidate a child's parent mapping. -1 for unknown serials.
    int rowForSerial(std::uint64_t serial) const;

    // The row mapping behind ItemsModel's two conversions (folder-tree
    // D4). A "bucket row" indexes the active mode's bucket vector and is
    // the bucket handle throughout Search, ItemsModel and
    // TreeViewController; the model row of a bucket header is its row
    // within its parent (the root, or a folder bucket). Rebuilt with the
    // other row lookups, so each answers the model's current structure at
    // every notification boundary. -1 for out-of-range arguments.
    //
    // The bucket row of the `row`-th child of `parent_bucket_row` (-1:
    // the root).
    int childBucketRow(int parent_bucket_row, int row) const;
    // The number of bucket headers under `parent_bucket_row` (-1: the
    // root).
    int childBucketCount(int parent_bucket_row) const;
    // The bucket row of a bucket's parent header; -1 at the top level.
    int parentBucketRow(int bucket_row) const;
    // A bucket header's model row within its parent.
    int rowInParent(int bucket_row) const;
    // True for a By-Tab bucket whose location is a Folder-type stash
    // (folder-tree Terms): its children are bucket headers, never items.
    bool isFolderBucket(int bucket_row) const;

    // The active-mode bucket row for a stable display key, -1 when
    // absent: O(log tabs) through the delta path's
    // key map in By-Tab; the By-Item flat bucket answers only for its
    // own null-location key. Keeps per-delta consumers (the selected-
    // bucket reconcile) off O(tabs) scans.
    int rowForKey(const LocationInventory::Key &key) const;

    // The active-mode bucket row that holds a visible item: its tab's
    // bucket by stable key in By-Tab, the flat bucket in By-Item. -1 when
    // no such bucket is present.
    int bucketRowFor(const Item &item) const;

private:
    std::vector<Bucket> &active_buckets();
    const ItemLocation &canonicalLocation(const ItemLocation &embedded) const;

    void RebuildRowLookups();
    void RebuildKeyLookup();
    int FindBucketRow(const LocationInventory::Key &key) const;

    // Folder-tree structure (folder-tree D2, D3, D7, D8), By-Tab only. The By-Tab
    // vector is kept in depth-first tree order: each folder bucket is
    // followed by its nested buckets, and siblings at either level are in
    // bucketDisplayLess order — which is folder-tree D3's lexicographic order on
    // (group anchor, header before members, self). Each bucket records the
    // folder it is currently rendered under (Bucket::parentSerial), and
    // the row lookups derive the model's structure from that, so a
    // primitive's single row notification and its vector change agree at
    // every notification boundary.
    //
    // The one function deciding nesting (folder-tree D2/D3), used by both the
    // ordering and the row mapping: the bucket row of the present folder
    // bucket a bucket with `location` belongs under, -1 for the top level.
    int NestingParentRow(const ItemLocation &location) const;
    // A folder's location when the canonical inventory or the published
    // tab list knows it as a Folder-type stash (folder-tree D2 folder presence).
    std::optional<ItemLocation> KnownFolderLocation(const QString &folder_id) const;
    // The one By-Tab grouping rule (M2 D6, D2 rule 5, folder-tree
    // D2), shared by the refilter, the mode switch and the final
    // snapshot's reconciliation: `accepted` grouped by stable display key
    // under each key's canonical location; every listed tab, empty or
    // not, when the search is unfiltered; and each known folder a present
    // member names.
    std::map<LocationInventory::Key, Bucket> GroupByTab(const Items &accepted) const;
    // Makes `grouped` the By-Tab vector (refilter and mode-switch
    // rebuilds): each bucket gets a fresh serial, then ArrangeTabTree.
    void InstallTabBuckets(std::map<LocationInventory::Key, Bucket> grouped);
    // Sorts a freshly built By-Tab vector into tree order and records each
    // bucket's parent.
    void ArrangeTabTree();
    // A bucket's position among `parent_row`'s children by
    // bucketDisplayLess, not counting `skip_row`.
    int SiblingPosition(int parent_row, const Bucket &bucket, int skip_row) const;
    // Primitives: one model row operation each; return the bucket's final
    // bucket row. A folder moves with its nested run; a folder is removed
    // only with no nested buckets.
    int InsertBucketUnder(Bucket bucket, int parent_row);
    void RemoveBucketAt(int bucket_row);
    int MoveBucketTo(int bucket_row, int parent_row, int position);
    int MoveBucketUnder(int bucket_row, int parent_row);
    // folder-tree D7 Insert: a bucket at its tree position — its known but absent
    // folder inserted first; a folder adopting its present top-level
    // members. Returns the serials of every bucket inserted.
    std::vector<std::uint64_t> InsertTabBucket(const ItemLocation &canonical, const Items &accepted);
    // The present folder bucket's row for `folder_id`, inserting it (and
    // adopting its members) when absent but known; -1 when unknown.
    int EnsureFolderPresent(const QString &folder_id, std::vector<std::uint64_t> *inserted);
    void AdoptMembers(int folder_row);
    // folder-tree D7 Remove: unwinds the visible indexes for the bucket's items and
    // removes its row — a folder's members first moved to the top level.
    // With `cascade`, a filtered search also drops the folder the bucket
    // left when it has no present members left. Returns true when item
    // rows left with the bucket.
    bool RemoveTabBucket(int bucket_row, bool cascade);
    // folder-tree D7 Emptiness, the one predicate every "filtered searches hide empty
    // buckets" site goes through: no items for a tab bucket, no present
    // members for a folder bucket.
    bool IsEmptyForFilter(int bucket_row) const;
    // True when a non-folder bucket naming `folder_id` is present.
    bool HasPresentMembers(const QString &folder_id) const;
    // Final-snapshot settling (folder-tree D7): true when every bucket sits under its
    // nesting parent in sibling order; SettleTabTree restores that with
    // move operations.
    bool TabTreeInOrder() const;
    // True when a bucket sits under its nesting parent and between its
    // neighbouring siblings in order — O(1) plus one key lookup.
    bool BucketInPlace(int bucket_row) const;
    void SettleTabTree();
    void SortSiblings(int parent_row);
    // A delta's inserted serials as final bucket rows, ascending.
    std::vector<int> InsertedRows(const std::vector<std::uint64_t> &serials) const;

    // Renders a delta's fresh location anchor on an existing bucket:
    // dataChanged for header text/color, a move when its tree position
    // changes — within its parent, or across parents when its folder id
    // changed (folder-tree D7/D8), applying the presence rule to the folder entered
    // and the folder left. Returns the bucket's (possibly moved) row; when
    // `model_changed` is given, ORs in whether any model operation ran;
    // a folder the move needed is recorded in `inserted`.
    int ApplyBucketMetadata(int bucket_row,
                            const ItemLocation &canonical,
                            bool *model_changed = nullptr,
                            std::vector<std::uint64_t> *inserted = nullptr);
    // Removes the bucket rows matching `predicate` as contiguous
    // removeRows runs, unwinding the visible indexes per removed item.
    // Returns true when anything was removed.
    template<typename Predicate>
    bool RemoveBucketRows(int bucket_row, Predicate &&predicate);
    // Inserts filter-accepted arrivals into a By-Tab bucket: sorted merge
    // into a materialized sorted bucket (D3), arrival-ordered append
    // otherwise. By-Item arrivals never come here: they go through
    // Bucket::ReplaceSourceRows (ApplyFlatDelta).
    void InsertArrivals(int bucket_row, const Items &accepted);
    // The flat bucket's content application (D4): source-scoped erase, then the
    // sorted merge of the accepted arrivals; visible indexes and staleness
    // marks maintained. The arrivals were already filtered.
    DeltaApplication ApplyFlatDelta(const FetchSourceKey &source, const Items &accepted);
    // Rebuilds the By-Tab display buckets from the maintained flat collection
    // when leaving By-Item mode: By-Item deltas mark the By-Tab side stale
    // instead of maintaining two structures per delta.
    void RebuildTabBucketsFromFlat();

    BuyoutManager &m_bo_manager;
    const LocationInventory *m_location_inventory{nullptr};

    // Catalog and filter states are index-aligned. MainWindow owns the catalog
    // and outlives every Search.
    const FilterCatalog &m_filter_catalog;
    std::vector<FilterState> m_filter_states;
    std::set<FilterGroup> m_groups_off;
    // Made of the filters above and pointing into their states, so whatever
    // changes them drops it first (MatchesActiveFilters).
    std::optional<ItemMatcher> m_matcher;

    // True when a filter state changed since the last time this search
    // actually filtered. A tab change alone does not need a refilter; a tab
    // change after a state change does.
    bool m_states_dirty{false};

    // Items-dirty (see itemsDirty()).
    bool m_items_dirty{false};

    // The visible result by stable item id and the visible item count,
    // rebuilt by every refilter and maintained per delta.
    VisibleIndex m_visible;

    std::vector<std::unique_ptr<Column>> m_columns;

    ItemsModel m_model;
    std::vector<Bucket> m_bucket_by_tab;
    std::vector<Bucket> m_bucket_by_item;

    // Child-index identity: the active mode's bucket row per stable bucket
    // serial, rebuilt on refilter/mode switch and maintained by the structural
    // delta operations. The stable-key map is its By-Tab sibling, giving the
    // delta path O(log tabs) bucket lookup; both are remapped together.
    // Structural ops (bucket insert/remove/move) inherently pay O(tabs) to
    // remap row positions — accepted: they are rare (metadata reposition, tab
    // discovery, filtered-empty drop), and any row-position scheme pays the
    // same.
    std::unordered_map<std::uint64_t, int> m_row_by_serial;
    std::map<LocationInventory::Key, int> m_row_by_key;
    // The active mode's row mapping (folder-tree D4, rebuilt with the maps
    // above): the bucket rows of the top-level headers in model order, and
    // per bucket row its parent's bucket row (-1 at the top level) and its
    // model row within that parent.
    std::vector<int> m_top_level_rows;
    std::vector<int> m_parent_rows;
    std::vector<int> m_rows_in_parent;
    // Per bucket row, the number of buckets nested under it (folders).
    std::vector<int> m_child_counts;
    // Counts structural row operations (insert/remove/move of a bucket
    // header), so composite operations report model_changed exactly.
    std::uint64_t m_structural_ops{0};
    std::uint64_t m_next_bucket_serial{1};

    // Staleness marks: the delta path maintains the ACTIVE mode's buckets and
    // the indexes; the inactive mode's buckets rebuild at the next mode switch.
    // At most one of the two marks is set: each mode's application stales the
    // other side, and a refilter clears both.
    bool m_flat_bucket_stale{false};
    bool m_tab_buckets_stale{false};

    QString m_caption;
    // True when any filter is active (D2 rule 5; see the FilterItems comment):
    // stable across deltas, flips only at filter edits. Drives hidden empty
    // buckets and default expansion.
    bool m_filtered;
    SearchViewState m_view_state;
    ViewMode m_current_mode;
    RefreshReason m_refresh_reason;
};
