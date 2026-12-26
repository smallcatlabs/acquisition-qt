// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2014 Ilya Zhuravlev
// Decisions: M3

#include "search.h"

#include <memory>
#include <type_traits>
#include <unordered_map>
#include <utility>

#include "bucket.h"
#include "buyoutmanager.h"
#include "column.h"
#include "filters/filtermatchers.h"
#include "filters/filterspec.h"
#include "items_model.h"
#include "modelprobes.h"
#include "util/fatalerror.h"
#include "util/spdlog_qt.h" // IWYU pragma: keep

Search::Search(BuyoutManager &bo_manager,
               const QString &caption,
               const FilterCatalog &catalog,
               const LocationInventory *location_inventory)
    : m_bo_manager(bo_manager)
    , m_location_inventory(location_inventory)
    , m_filter_catalog(catalog)
    , m_model(bo_manager, *this)
    , m_caption(caption)
    , m_filtered(false)
    , m_current_mode(ViewMode::ByTab)
    , m_refresh_reason(RefreshReason::Unknown)
{
    using move_only = std::unique_ptr<Column>;
    move_only init[] = {std::make_unique<NameColumn>(),
                        std::make_unique<PriceColumn>(bo_manager),
                        std::make_unique<DateColumn>(bo_manager),
                        std::make_unique<PropertyColumn>("Q", "Quality"),
                        std::make_unique<PropertyColumn>("Stack", "Stack Size"),
                        std::make_unique<CorruptedColumn>(),
                        std::make_unique<CraftedColumn>(),
                        std::make_unique<EnchantedColumn>(),
                        std::make_unique<InfluencedColumn>(),
                        std::make_unique<PropertyColumn>("PD", "Physical Damage"),
                        std::make_unique<ElementalDamageColumn>(0),
                        std::make_unique<ElementalDamageColumn>(1),
                        std::make_unique<ElementalDamageColumn>(2),
                        std::make_unique<ChaosDamageColumn>(),
                        std::make_unique<PropertyColumn>("APS", "Attacks per Second"),
                        std::make_unique<DPSColumn>(),
                        std::make_unique<pDPSColumn>(),
                        std::make_unique<eDPSColumn>(),
                        std::make_unique<cDPSColumn>(),
                        std::make_unique<PropertyColumn>("Crit", "Critical Strike Chance"),
                        std::make_unique<PropertyColumn>("Ar", "Armour"),
                        std::make_unique<PropertyColumn>("Ev", "Evasion Rating"),
                        std::make_unique<PropertyColumn>("ES", "Energy Shield"),
                        std::make_unique<PropertyColumn>("B", "Chance to Block"),
                        std::make_unique<PropertyColumn>("Lvl", "Level"),
                        std::make_unique<ItemlevelColumn>()};
    m_columns = std::vector<move_only>(std::make_move_iterator(std::begin(init)),
                                       std::make_move_iterator(std::end(init)));

    m_filter_states.reserve(static_cast<size_t>(m_filter_catalog.size()));
    for (qsizetype index = 0; index < m_filter_catalog.size(); ++index) {
        const auto &spec = m_filter_catalog[index];
        FilterState state = MakeDefaultState(spec);
        const bool matchingState = std::visit(
            [&state](const auto &payload) {
                using Payload = std::decay_t<decltype(payload)>;
                if constexpr (std::is_same_v<Payload, TextPayload>) {
                    return std::holds_alternative<TextState>(state);
                } else if constexpr (std::is_same_v<Payload, ComboPayload>) {
                    return std::holds_alternative<ComboState>(state);
                } else if constexpr (std::is_same_v<Payload, MinMaxPayload>) {
                    return std::holds_alternative<MinMaxState>(state);
                } else if constexpr (std::is_same_v<Payload, SocketsPayload>) {
                    return std::holds_alternative<SocketsState>(state);
                } else if constexpr (std::is_same_v<Payload, BoolPayload>) {
                    return std::holds_alternative<BoolState>(state);
                } else {
                    return std::holds_alternative<ModsState>(state);
                }
            },
            spec.payload);
        Q_ASSERT(matchingState);
        m_filter_states.emplace_back(std::move(state));
    }
    Q_ASSERT(m_filter_states.size() == static_cast<size_t>(m_filter_catalog.size()));
}

Search::~Search() = default;

const FilterState &Search::filterStateAt(qsizetype index) const
{
    return m_filter_states.at(static_cast<size_t>(index));
}

void Search::setFilterState(qsizetype index, FilterState state)
{
    auto &current = m_filter_states.at(static_cast<size_t>(index));
    Q_ASSERT(current.index() == state.index());
    if (current == state) {
        return;
    }
    current = std::move(state);
    m_states_dirty = true;
}

void Search::setGroupsOff(std::set<FilterGroup> groups)
{
    if (m_groups_off == groups) {
        return;
    }
    m_groups_off = std::move(groups);
    m_states_dirty = true;
}

bool Search::TakesPart(qsizetype index) const
{
    return !m_groups_off.contains(m_filter_catalog[index].group) && IsActive(filterStateAt(index));
}

const std::vector<Bucket> &Search::buckets() const
{
    return (m_current_mode == ViewMode::ByItem) ? m_bucket_by_item : m_bucket_by_tab;
}

std::vector<Bucket> &Search::active_buckets()
{
    return (m_current_mode == ViewMode::ByItem) ? m_bucket_by_item : m_bucket_by_tab;
}

bool Search::has_bucket(int row) const
{
    return (row >= 0) && (row < static_cast<int>(buckets().size()));
}

const Bucket &Search::bucket(int row) const
{
    const auto &bucket_list = buckets();
    const int bucket_count = static_cast<int>(bucket_list.size());
    if ((row < 0) || (row >= bucket_count)) {
        const int mode = static_cast<std::underlying_type_t<Search::ViewMode>>(m_current_mode);
        const QString message
            = QString("Bucket row out of bounds: %1 bucket size: %2 mode: %3. Program will abort.")
                  .arg(QString::number(row), QString::number(bucket_count), QString::number(mode));
        FatalError(message);
    }
    return bucket_list[row];
}

QModelIndex Search::index(const std::shared_ptr<Item> &item) const
{
    if (!item) {
        // Return an invalid index because there is no current item.
        return QModelIndex();
    }
    // The item's bucket: the flat bucket in By-Item, the bucket with the
    // item's stable display key in By-Tab (M2 D6 — never mutable header
    // text or position), found through the row lookup (#272).
    const int row = bucketRowFor(*item);
    if (row >= 0) {
        const QModelIndex parent = m_model.BucketIndex(row);
        const auto &items = buckets()[static_cast<size_t>(row)].items();
        auto &probes = ModelProbes::instance();
        for (size_t n = 0; n < items.size(); ++n) {
            if (probes.enabled) {
                ++probes.index_lookup_steps;
            }
            if (items[n] == item) {
                return m_model.index(static_cast<int>(n), 0, parent);
            }
        }
    }
    // If we get here, that means the previously selected item is no
    // longer part of the current view.
    return QModelIndex();
}

void Search::Sort(int column, Qt::SortOrder order)
{
    const int column_count = static_cast<int>(m_columns.size());
    if ((column < 0) || (column >= column_count)) {
        return;
    }
    // D2: only visible order is paid for. The flat By-Item bucket is
    // always materialized (rule 6); a By-Tab bucket is materialized while
    // expanded. A materialized bucket whose flag is valid skips entirely;
    // collapsed buckets are left as the invalidation events flagged them.
    auto &col = *m_columns[column];
    const bool by_item = (m_current_mode == ViewMode::ByItem);
    for (auto &bucket : active_buckets()) {
        if ((by_item || bucket.expanded()) && !bucket.sorted()) {
            bucket.Sort(col, order);
        }
    }
}

std::vector<int> Search::InvalidMaterializedRows() const
{
    // The condition Sort has.
    std::vector<int> rows;
    const bool by_item = (m_current_mode == ViewMode::ByItem);
    const auto &bucket_list = buckets();
    for (size_t row = 0; row < bucket_list.size(); ++row) {
        const Bucket &bucket = bucket_list[row];
        if ((by_item || bucket.expanded()) && !bucket.sorted()) {
            rows.push_back(static_cast<int>(row));
        }
    }
    return rows;
}

void Search::SortBucket(int row, int column, Qt::SortOrder order)
{
    const int column_count = static_cast<int>(m_columns.size());
    auto &bucket_list = active_buckets();
    if ((column < 0) || (column >= column_count) || (row < 0)
        || (row >= static_cast<int>(bucket_list.size()))) {
        return;
    }
    bucket_list[static_cast<size_t>(row)].Sort(*m_columns[column], order);
}

void Search::MarkBucketExpanded(int row)
{
    auto &bucket_list = active_buckets();
    if ((row >= 0) && (row < static_cast<int>(bucket_list.size()))) {
        bucket_list[static_cast<size_t>(row)].SetExpanded(true);
    }
}

void Search::MarkBucketCollapsed(int row)
{
    auto &bucket_list = active_buckets();
    if ((row >= 0) && (row < static_cast<int>(bucket_list.size()))) {
        Bucket &bucket = bucket_list[static_cast<size_t>(row)];
        bucket.SetExpanded(false);
        // Collapse is a view event, not a model event (D2 rule 3): the
        // keys evict, the sorted order and flag persist.
        bucket.EvictKeys();
    }
}

void Search::EvictResidentKeys()
{
    for (auto &bucket : m_bucket_by_tab) {
        bucket.EvictKeys();
    }
    for (auto &bucket : m_bucket_by_item) {
        bucket.EvictKeys();
    }
}

void Search::HydrateFlatBucketKeys()
{
    if ((m_current_mode != ViewMode::ByItem) || m_bucket_by_item.empty()) {
        return;
    }
    const int column = m_model.GetSortColumn();
    if ((column < 0) || (column >= static_cast<int>(m_columns.size()))) {
        return;
    }
    m_bucket_by_item.front().EnsureResidentKeys(*m_columns[column]);
}

void Search::InvalidateAllOrder()
{
    for (auto &bucket : m_bucket_by_tab) {
        bucket.InvalidateOrder();
    }
    for (auto &bucket : m_bucket_by_item) {
        bucket.InvalidateOrder();
    }
}

std::vector<int> Search::InvalidateBuyoutOrder(const BuyoutChangeSet &changes, int column)
{
    std::vector<int> resort_rows;
    const int column_count = static_cast<int>(m_columns.size());
    if ((column < 0) || (column >= column_count)) {
        return resort_rows;
    }
    const Column &col = *m_columns[column];

    // Resolve the affected buckets through the visible-id index so the
    // scoped pricing pass stays O(delta + affected bucket); an id the
    // index cannot fully represent (duplicated across buckets, or the
    // empty id) forces the every-bucket path, the same fallback shape as
    // the rule-5 repaint. A changed tab price is a change to the price of
    // every item that shows it (BuyoutManager::Effective falls back to the
    // tab's), so a changed tab's items are affected too. They are found
    // through the By-Tab buckets while those are maintained. By-Item
    // deltas maintain only the flat bucket and leave the By-Tab buckets
    // stale (S5), missing the items that arrived since; the changed tab's
    // items are then found in the flat bucket, the one bucket By-Item
    // shows, which the rebuild below walks anyway.
    bool every_bucket = changes.everything;
    std::set<LocationInventory::Key> affected_tabs;
    std::set<QString> ids = changes.item_ids;
    if (!every_bucket && !changes.tab_ids.empty()) {
        if (m_tab_buckets_stale) {
            for (const Bucket &bucket : m_bucket_by_item) {
                for (const auto &item : bucket.items()) {
                    if (changes.tab_ids.contains(item->location().id())) {
                        affected_tabs.insert(LocationInventory::KeyFor(item->location()));
                        ids.insert(item->id());
                    }
                }
            }
        } else {
            for (const Bucket &bucket : m_bucket_by_tab) {
                if (changes.tab_ids.contains(bucket.location().id())) {
                    affected_tabs.insert(LocationInventory::KeyFor(bucket.location()));
                    for (const auto &item : bucket.items()) {
                        ids.insert(item->id());
                    }
                }
            }
        }
    }
    if (!every_bucket) {
        for (const QString &id : changes.item_ids) {
            if (visibleIdUnindexed(id)) {
                every_bucket = true;
                affected_tabs.clear();
                break;
            }
            if (const auto item = visibleItemById(id)) {
                affected_tabs.insert(LocationInventory::KeyFor(item->location()));
            }
        }
    }

    // Both view modes' buckets are covered: the inactive mode's flags
    // must not claim validity a later mode switch would trust. Only the
    // active mode's materialized affected buckets are returned — they are
    // the ones the batch reorders now.
    const bool by_item = (m_current_mode == ViewMode::ByItem);
    for (size_t row = 0; row < m_bucket_by_tab.size(); ++row) {
        Bucket &bucket = m_bucket_by_tab[row];
        const bool affected = every_bucket
                              || affected_tabs.contains(
                                  LocationInventory::KeyFor(bucket.location()));
        if (affected) {
            bucket.RebuildKeyEntries(col, ids, every_bucket);
            bucket.InvalidateOrder();
            if (!by_item && bucket.expanded()) {
                resort_rows.push_back(static_cast<int>(row));
            }
        }
    }
    const bool flat_affected = every_bucket || !affected_tabs.empty();
    for (auto &bucket : m_bucket_by_item) {
        if (flat_affected) {
            bucket.RebuildKeyEntries(col, ids, every_bucket);
            bucket.InvalidateOrder();
            if (by_item) {
                resort_rows.push_back(0);
            }
        }
    }
    return resort_rows;
}

void Search::FilterItems(const Items &items)
{
    spdlog::debug("FilterItems: reason({})", m_refresh_reason);

    // If we're just changing tabs we don't need to update anything, unless a
    // filter state changed since we last filtered. That happens when a form
    // edit writes through to this search and the debounced refresh lands on a
    // different one: the buckets and caption would otherwise stay stale.
    // The gate also tests items-dirty (see itemsDirty()): the flag forces a
    // refilter on next activation.
    if ((m_refresh_reason == RefreshReason::TabChanged) && !m_states_dirty && !m_items_dirty) {
        return;
    }

    if (auto &probes = ModelProbes::instance(); probes.enabled) {
        ++probes.refilters;
    }

    m_model.beginUpdate();

    // Create a temporary vector of only the filters that are
    // active, so we don't have to check every filter against
    // every item.
    std::vector<qsizetype> active_filters;
    active_filters.reserve(m_filter_states.size());
    for (qsizetype index = 0; index < static_cast<qsizetype>(m_filter_states.size()); ++index) {
        if (TakesPart(index)) {
            active_filters.push_back(index);
        }
    }
    active_filters.shrink_to_fit();

    // Reset everything before starting to filter items. The visible
    // indexes are rebuilt from scratch below — the whole-collection
    // rebuild the index-rebuild probe counts (post-M3, deltas maintain
    // them incrementally and only this path increments it).
    if (auto &probes = ModelProbes::instance(); probes.enabled) {
        ++probes.index_rebuilds;
    }
    // "Filtered" means ANY filter is active (the spec's July 31, 2026
    // post-freeze amendment at D2 rule 5), not the old "at least one
    // item was rejected" snapshot: the membership decisions hanging off
    // this flag (hidden empty buckets, default expansion) must be stable
    // across deltas, and the snapshot could be flipped by one delta — a
    // whole-view change no bucket-scoped operation can express. This
    // definition flips only at filter edits, which are full refilters by
    // construction (D6).
    m_filtered = !active_filters.empty();
    m_visible.Clear();

    // A single bucket with null location is used to view all items at once.
    m_bucket_by_item.clear();
    m_bucket_by_item.emplace_back(ItemLocation());

    // Try to minimize the number of times we have to loop over each item,
    // because some players have hundreds of thousands or millions of items.
    for (const auto &item : items) {
        // Start by assuming there is a match and run through every
        // filter until we find that one that will filter out the
        // current item.
        bool matches = true;
        for (const qsizetype index : active_filters) {
            const auto &state = m_filter_states.at(static_cast<size_t>(index));
            if (!MatchesFilter(*item, m_filter_catalog[index], state)) {
                // Now that we know this item will be filtered out,
                // we don't need to check any more filters.
                matches = false;
                break;
            }
        }
        if (matches) {
            // This item passed through all the filters: add it to the
            // "By Item" bucket.
            m_bucket_by_item.front().AddItem(item);

            // Record the stable identity for R6-3 reselection and the
            // count; the shared helper keeps refilter and delta
            // bookkeeping identical (S4).
            m_visible.Insert(item);
        }
    }

    // The "By Tab" buckets, in tree order (folder-tree D3) by their
    // rendered locations — the grouping map is keyed for identity, not
    // display order.
    InstallTabBuckets(GroupByTab(m_bucket_by_item.front().items()));
    // Fresh buckets get fresh identities (S4): the reset invalidates every
    // persistent index, so serial continuity across a refilter would buy
    // nothing.
    m_bucket_by_item.front().SetSerial(m_next_bucket_serial++);
    RebuildRowLookups();
    m_flat_bucket_stale = false;
    m_tab_buckets_stale = false;

    // A filtered By-Tab search is default-expanded (D2 rule 5): mark the
    // fresh buckets materialized now, so the post-refilter sort pass
    // establishes every visible bucket's order eagerly in one pass and the
    // restore's expansion signals find valid flags. Unfiltered fresh
    // buckets start collapsed; RestoreViewExpansion's expand signals sort
    // exactly the restored ones.
    // A folder bucket holds no items and is never materialized
    // (folder-tree D9).
    if ((m_current_mode == ViewMode::ByTab) && m_filtered) {
        for (auto &bucket : m_bucket_by_tab) {
            if (!bucket.location().IsFolder()) {
                bucket.SetExpanded(true);
            }
        }
    }

    // Let the model know that current sort order has been invalidated
    m_model.SetSorted(false);
    m_model.endUpdate();

    m_states_dirty = false;
    m_items_dirty = false; // a successful refilter clears its own flag
}

Items Search::items() const
{
    // Read from whichever side is maintained: the delta path keeps the
    // active mode's buckets (S4/S5), so the flat bucket is stale after
    // By-Tab deltas and the tab buckets after By-Item ones; a refilter
    // freshens both. Only the mode switch and tests read this, so no
    // delta pays an O(collection) pass for it.
    if (!m_flat_bucket_stale) {
        return m_bucket_by_item.empty() ? Items{} : m_bucket_by_item.front().items();
    }
    Items items;
    for (const auto &bucket : m_bucket_by_tab) {
        items.insert(items.end(), bucket.items().begin(), bucket.items().end());
    }
    return items;
}

template<typename Predicate>
bool Search::RemoveBucketRows(int bucket_row, Predicate &&predicate)
{
    // The By-Tab display bucket the delta resolved. By-Item removals never
    // come here: they go through Bucket::ReplaceSourceRows.
    Bucket &bucket = active_buckets()[static_cast<size_t>(bucket_row)];
    const auto &bucket_items = bucket.items();
    // Contiguous runs, removed back-to-front so earlier runs' rows stay
    // valid — O(runs) model operations (D3).
    struct Run
    {
        int first;
        int last;
    };
    std::vector<Run> runs;
    for (int row = 0; row < static_cast<int>(bucket_items.size()); ++row) {
        if (predicate(*bucket_items[static_cast<size_t>(row)])) {
            if (!runs.empty() && (runs.back().last == row - 1)) {
                runs.back().last = row;
            } else {
                runs.push_back({row, row});
            }
        }
    }
    for (auto run = runs.rbegin(); run != runs.rend(); ++run) {
        m_model.BeginRemoveItemRows(bucket_row, run->first, run->last);
        for (int row = run->first; row <= run->last; ++row) {
            m_visible.Remove(bucket_items[static_cast<size_t>(row)]);
        }
        bucket.RemoveRows(run->first, run->last - run->first + 1);
        m_model.EndRemoveItemRows();
    }
    return !runs.empty();
}

Search::DeltaApplication Search::ApplyTabDelta(const ItemLocation &location, const Items &items)
{
    const FetchSourceKey source = FetchSourceKey::ForLocation(location);
    const auto delta_key = LocationInventory::KeyFor(location);
    const ItemLocation &canonical = canonicalLocation(location);

    // Filter the arrivals once. O(delta).
    Items accepted;
    accepted.reserve(items.size());
    for (const auto &item : items) {
        if (MatchesActiveFilters(*item)) {
            accepted.push_back(item);
        }
    }

    if (m_current_mode == ViewMode::ByItem) {
        // D4 (S5): the flat bucket's per-delta contract. The flat view
        // renders no per-tab metadata; the anchor lands when the By-Tab
        // side rebuilds at the next mode switch.
        return ApplyFlatDelta(source, accepted);
    }

    DeltaApplication result;
    const std::uint64_t ops_before = m_structural_ops;
    std::vector<std::uint64_t> inserted;
    const auto finish = [&]() {
        if (m_structural_ops != ops_before) {
            result.model_changed = true;
        }
        result.inserted_bucket_rows = InsertedRows(inserted);
        result.processed = true;
        return result;
    };

    int bucket_row = FindBucketRow(delta_key);
    if ((bucket_row >= 0)
        && (m_bucket_by_tab[static_cast<size_t>(bucket_row)].location().IsFolder()
            != canonical.IsFolder())) {
        // A kind change (folder <-> tab, unobserved) is a different row
        // kind (folder-tree D5): the old bucket leaves and the delta inserts
        // it anew.
        if (RemoveTabBucket(bucket_row, true)) {
            m_flat_bucket_stale = true;
            result.content_changed = true;
        }
        bucket_row = -1;
    }
    if (bucket_row < 0) {
        // No bucket owns this stable key. One appears when arrivals pass
        // the filters, or metadata-only in an unfiltered search (R1-4's
        // new-empty-tab clause), or — for a folder in a filtered search —
        // when members it would hold are present (folder-tree D2 folder presence); a
        // filtered search with nothing visible has adjudicated "no visible
        // change".
        const bool wanted = !accepted.empty() || !m_filtered
                            || (canonical.IsFolder() && HasPresentMembers(canonical.id()));
        if (!wanted) {
            return finish();
        }
        inserted = InsertTabBucket(canonical, accepted);
        if (!accepted.empty() && !canonical.IsFolder()) {
            m_flat_bucket_stale = true;
            result.content_changed = true;
        }
        return finish();
    }

    // Metadata half first (R1-4): the anchor renders now, item
    // intersection notwithstanding; the content ops below then target the
    // bucket's settled row.
    bucket_row = ApplyBucketMetadata(bucket_row, canonical, &result.model_changed, &inserted);

    // Content half: a source-scoped replace (R1-1) — remove exactly the
    // rows fetched from this delta's source, then insert the arrivals. A
    // folder holds no item rows (folder-tree D2; the worker discards its items, folder-tree D12).
    if (!isFolderBucket(bucket_row)) {
        const bool removed = RemoveBucketRows(bucket_row, [&source](const Item &item) {
            return FetchSourceKey::ForLocation(item.location()) == source;
        });
        if (!accepted.empty()) {
            InsertArrivals(bucket_row, accepted);
        }

        if (removed || !accepted.empty()) {
            m_flat_bucket_stale = true;
            result.content_changed = true;
            result.model_changed = true;
        }
    }

    // A filtered search hides empty buckets (S4 review round 1): a bucket
    // this delta emptied leaves the view, converging to the
    // freshly-refiltered state — and so does a folder it was the last
    // present member of (folder-tree D7). Unfiltered searches keep the empty row
    // (emptyDeltaEmptiesBucketWithoutRemovingIt). The one emptiness
    // predicate keeps a folder with members (folder-tree D7).
    if (m_filtered && IsEmptyForFilter(bucket_row)) {
        RemoveTabBucket(bucket_row, true);
        return finish();
    }

    // Defensive: a visible bucket must never keep stale order past a
    // delta (staleOrderNeverSurvivesDelta). The merge path preserved
    // sortedness; the append path only runs on collapsed buckets — this
    // covers the expanded-but-invalid corner.
    Bucket &bucket = m_bucket_by_tab[static_cast<size_t>(bucket_row)];
    if (result.content_changed && bucket.expanded() && !bucket.sorted()) {
        m_model.ResortBucket(bucket_row);
    }

    return finish();
}

Search::DeltaApplication Search::ApplyFlatDelta(const FetchSourceKey &source, const Items &accepted)
{
    DeltaApplication result;
    if (m_bucket_by_item.empty()) {
        return result; // no flat bucket to apply to — fail-safe dirty (R1-7)
    }

    // D4 rule 2 under the A′ remedy (S5 review round 1): erase the
    // source's rows and merge the accepted arrivals in ONE O(n + d)
    // rebuild, notified as the same contiguous-run removeRows/insertRows
    // batches — never a per-run vector splice against the
    // collection-sized item and key vectors.
    Bucket &flat = m_bucket_by_item.front();
    const int column = m_model.GetSortColumn();
    const bool sortable = (column >= 0) && (column < static_cast<int>(m_columns.size()));
    const Column *merge_column = (sortable && flat.sorted()) ? m_columns[column].get() : nullptr;
    const Items removed_items = flat.ReplaceSourceRows(
        [&source](const Item &item) {
            return FetchSourceKey::ForLocation(item.location()) == source;
        },
        accepted,
        merge_column,
        m_model.GetSortOrder(),
        [this](int first, int last) { m_model.BeginRemoveItemRows(0, first, last); },
        [this] { m_model.EndRemoveItemRows(); },
        [this](int first, int last) { m_model.BeginInsertItemRows(0, first, last); },
        [this] { m_model.EndInsertItemRows(); });
    for (const auto &item : removed_items) {
        m_visible.Remove(item);
    }
    for (const auto &item : accepted) {
        m_visible.Insert(item);
    }

    if (!removed_items.empty() || !accepted.empty()) {
        result.content_changed = true;
        result.model_changed = true;
    }
    // Every delta can carry a fresh location anchor or discover a tab the
    // flat view cannot render; the By-Tab side is marked stale
    // unconditionally and the next mode switch rebuilds it from the flat
    // collection against the canonical inventory (fresh metadata by
    // construction).
    m_tab_buckets_stale = true;

    // Defensive: the flat bucket is always visible and must never keep
    // stale order past a delta (D4 rule 1, staleOrderNeverSurvivesDelta).
    // The merge path preserved sortedness; this covers the invalid corner
    // the append fallback would leave.
    if (result.content_changed && !flat.sorted()) {
        m_model.ResortBucket(0);
    }

    result.processed = true;
    return result;
}

Search::DeltaApplication Search::ApplyChildReconciliation(
    const ItemLocation &parent, const std::vector<FetchSourceKey> &expected)
{
    DeltaApplication result;
    const auto parent_key = LocationInventory::KeyFor(parent);
    if (m_current_mode == ViewMode::ByItem) {
        // D4/D3 (S5): the erase becomes row removals scoped to the
        // parent's rows WITHIN the flat bucket — items under the parent's
        // stable key whose fetch source is outside the expected set; other
        // tabs' rows are untouched even though they share the bucket.
        if (m_bucket_by_item.empty()) {
            return result; // fail-safe dirty (R1-7)
        }
        const std::set<FetchSourceKey> allowed(expected.begin(), expected.end());
        // Removal-only A′ replace: order and resident keys survive (the
        // compaction keeps them aligned), and the erase never splices
        // per run.
        const Items removed_items = m_bucket_by_item.front().ReplaceSourceRows(
            [&parent_key, &allowed](const Item &item) {
                if (LocationInventory::KeyFor(item.location()) != parent_key) {
                    return false;
                }
                return !allowed.contains(FetchSourceKey::ForLocation(item.location()));
            },
            Items{},
            nullptr,
            m_model.GetSortOrder(),
            [this](int first, int last) { m_model.BeginRemoveItemRows(0, first, last); },
            [this] { m_model.EndRemoveItemRows(); },
            [this](int first, int last) { m_model.BeginInsertItemRows(0, first, last); },
            [this] { m_model.EndInsertItemRows(); });
        for (const auto &item : removed_items) {
            m_visible.Remove(item);
        }
        if (!removed_items.empty()) {
            result.content_changed = true;
            result.model_changed = true;
        }
        m_tab_buckets_stale = true; // the aggregate carries a fresh anchor too
        result.processed = true;
        return result;
    }

    int bucket_row = FindBucketRow(parent_key);
    const ItemLocation &canonical = canonicalLocation(parent);
    if ((bucket_row >= 0)
        && (m_bucket_by_tab[static_cast<size_t>(bucket_row)].location().IsFolder()
            != canonical.IsFolder())) {
        // A kind change (folder <-> tab) is a different row kind
        // (folder-tree D5): the bucket leaves; a later delta or the snapshot
        // inserts it anew.
        if (RemoveTabBucket(bucket_row, true)) {
            m_flat_bucket_stale = true;
            result.content_changed = true;
        }
        result.model_changed = true;
        bucket_row = -1;
    }
    if (bucket_row < 0) {
        result.processed = true; // nothing visible under the parent
        return result;
    }
    std::vector<std::uint64_t> inserted;
    bucket_row = ApplyBucketMetadata(bucket_row, canonical, &result.model_changed, &inserted);
    result.inserted_bucket_rows = InsertedRows(inserted);
    if (isFolderBucket(bucket_row)) {
        result.processed = true; // a folder holds no item rows (folder-tree D2)
        return result;
    }

    // The erase becomes row removals scoped to the parent's bucket (D3):
    // already source-predicate-shaped — keys outside the expected set.
    const std::set<FetchSourceKey> allowed(expected.begin(), expected.end());
    const bool removed = RemoveBucketRows(bucket_row, [&allowed](const Item &item) {
        return !allowed.contains(FetchSourceKey::ForLocation(item.location()));
    });
    if (removed) {
        m_flat_bucket_stale = true;
        result.content_changed = true;
        result.model_changed = true;
        // Same filtered-empty convergence as the content delta (S4
        // review round 1), through the one emptiness predicate (folder-tree D7).
        if (m_filtered && IsEmptyForFilter(bucket_row)) {
            RemoveTabBucket(bucket_row, true);
            result.inserted_bucket_rows = InsertedRows(inserted);
        }
    }
    result.processed = true;
    return result;
}

Search::SnapshotReconciliation Search::ReconcileFinalSnapshot(const Items &published)
{
    SnapshotReconciliation result;
    if (auto &probes = ModelProbes::instance(); probes.enabled) {
        ++probes.final_reconciliations;
    }

    // The one accepted O(collection) pass per refresh (R1-2): decide
    // target membership for every published item. Deltas already filtered
    // their arrivals with the same states, so for a clean search the
    // accepted set reproduces the visible result and the diffs below find
    // only the snapshot-only mutations — deleted tabs, new listings, the
    // rebased metadata (M2 D6). One reserved pointer→state table carries
    // the whole diff (S6 review round 1): kAccepted marks target
    // membership, kRetained is set for rows the removal pass kept, and
    // "missing" falls out as accepted-but-never-retained — no second
    // collection-sized set, no per-bucket set churn.
    constexpr std::uint8_t kAccepted = 1;
    constexpr std::uint8_t kRetained = 2;
    std::unordered_map<const Item *, std::uint8_t> state;
    state.reserve(published.size());
    Items accepted;
    const bool by_item = (m_current_mode == ViewMode::ByItem);
    for (const auto &item : published) {
        if (!MatchesActiveFilters(*item)) {
            continue;
        }
        state.emplace(item.get(), kAccepted);
        if (!by_item) {
            accepted.push_back(item);
        }
    }

    if (by_item) {
        if (m_bucket_by_item.empty()) {
            // No flat bucket to reconcile against (a never-populated
            // search) — the fail-safe direction keeps the flag dirty and
            // activation refilters (R1-7).
            return result;
        }
        // D4's flat-bucket grain: one A′ replace — erase the rows the
        // snapshot no longer publishes (or no longer accepts), merge the
        // accepted items the bucket does not hold. A clean search's rows
        // are the published objects, so both sides are empty and no model
        // operation runs.
        Bucket &flat = m_bucket_by_item.front();
        for (const auto &item : flat.items()) {
            const auto it = state.find(item.get());
            if (it != state.end()) {
                it->second |= kRetained;
            }
        }
        Items missing;
        for (const auto &item : published) {
            const auto it = state.find(item.get());
            if ((it != state.end()) && (it->second == kAccepted)) {
                missing.push_back(item);
            }
        }
        const int column = m_model.GetSortColumn();
        const bool sortable = (column >= 0) && (column < static_cast<int>(m_columns.size()));
        const Column *merge_column = (sortable && flat.sorted()) ? m_columns[column].get()
                                                                 : nullptr;
        const auto gone = [&state](const Item &item) { return !state.contains(&item); };
        const Items removed_items = flat.ReplaceSourceRows(
            gone,
            missing,
            merge_column,
            m_model.GetSortOrder(),
            [this](int first, int last) { m_model.BeginRemoveItemRows(0, first, last); },
            [this] { m_model.EndRemoveItemRows(); },
            [this](int first, int last) { m_model.BeginInsertItemRows(0, first, last); },
            [this] { m_model.EndInsertItemRows(); });
        for (const auto &item : removed_items) {
            m_visible.Remove(item);
        }
        for (const auto &item : missing) {
            m_visible.Insert(item);
        }
        if (!removed_items.empty() || !missing.empty()) {
            result.content_changed = true;
            result.model_changed = true;
        }
        // The snapshot rebased every anchor and settled the tab list; the
        // By-Tab side rebuilds against the canonical inventory at the
        // next mode switch (S5).
        m_tab_buckets_stale = true;
        // Defensive: the flat bucket must never keep stale order past the
        // reconciliation (staleOrderNeverSurvivesDelta's corner).
        if (result.content_changed && !flat.sorted()) {
            m_model.ResortBucket(0);
        }
        m_items_dirty = false; // authoritative (R1-7)
        return result;
    }

    // Target display buckets, by the one grouping rule FilterItems uses:
    // keys with accepted items, every listed tab for an unfiltered search
    // (filtered searches still hide empty buckets), and the folders
    // present members need (folder-tree D2).
    const std::uint64_t ops_before = m_structural_ops;
    const std::map<LocationInventory::Key, Bucket> target = GroupByTab(accepted);

    // A surviving bucket keeps its key and its kind (folder or tab,
    // folder-tree D5); a kind change is a deletion plus a new listing.
    const auto survives = [&target](const Bucket &bucket) {
        const auto it = target.find(LocationInventory::KeyFor(bucket.location()));
        return (it != target.end())
               && (it->second.location().IsFolder() == bucket.location().IsFolder());
    };

    // Deleted tab buckets leave first — rows and bucket as one removal (the
    // subtree goes with the row), indexes unwound per item. Deleted folders
    // wait until membership has settled (folder-tree D7).
    for (int row = static_cast<int>(m_bucket_by_tab.size()) - 1; row >= 0; --row) {
        const Bucket &bucket = m_bucket_by_tab[static_cast<size_t>(row)];
        if (survives(bucket) || bucket.location().IsFolder()) {
            continue;
        }
        // Item rows leave with the bucket; an empty deleted bucket is a
        // model-only change (S6 review round 1 — it must not mark the flat
        // bucket stale).
        if (RemoveTabBucket(row, false)) {
            result.content_changed = true;
        }
    }

    // Metadata refreshed against the rebased locations: identity is the
    // stable key, so only rendered attributes change here; positions
    // settle below.
    for (size_t row = 0; row < m_bucket_by_tab.size(); ++row) {
        Bucket &bucket = m_bucket_by_tab[row];
        if (!survives(bucket)) {
            continue;
        }
        const ItemLocation &canonical = target.at(LocationInventory::KeyFor(bucket.location()))
                                            .location();
        const bool rendered_changed = !bucket.location().RendersSameAs(canonical);
        bucket.SetLocation(canonical);
        if (rendered_changed) {
            m_model.EmitBucketMetadataChanged(static_cast<int>(row));
            result.model_changed = true;
        }
    }

    // Deleted folders leave now — each moves its members to the top level
    // first (folder-tree D7: never a folder with members), whatever their metadata.
    std::vector<std::uint64_t> deleted_folders;
    for (const auto &bucket : m_bucket_by_tab) {
        if (!survives(bucket)) {
            deleted_folders.push_back(bucket.serial());
        }
    }
    for (const std::uint64_t serial : deleted_folders) {
        RemoveTabBucket(rowForSerial(serial), false);
    }

    // Membership and order settled via move ops. bucketDisplayLess is a
    // TOTAL order (stable-id tiebreak) and nesting is one function, so "no
    // move needed" is exactly the in-order check — the clean snapshot pays
    // one pass over the tabs (S6 review round 1: the unguarded selection
    // pass was O(tabs²) on every clean snapshot, against the 2000+-tab
    // driving use case). The settle survives as the rare displaced-path
    // mechanism only.
    if (!TabTreeInOrder()) {
        SettleTabTree();
    }

    // Newly listed buckets, at their tree positions (the vector is in tree
    // order after the pass above, so each insertion's sibling walk is
    // exact; a member's absent folder is inserted first, a folder adopts
    // its present members). Rows shift as later insertions land, so track
    // serials and resolve them to final rows at the end.
    std::vector<std::uint64_t> inserted_serials;
    for (const auto &[key, bucket] : target) {
        if (FindBucketRow(key) >= 0) {
            continue;
        }
        const ItemLocation &canonical = bucket.location();
        const Items &bucket_items = bucket.items();
        const auto inserted = InsertTabBucket(canonical, bucket_items);
        inserted_serials.insert(inserted_serials.end(), inserted.begin(), inserted.end());
        result.model_changed = true;
        if (!bucket_items.empty() && !canonical.IsFolder()) {
            result.content_changed = true;
        }
    }

    // The row-level diff, by item identity against the published objects
    // (the worker publishes the Item objects the deltas delivered, so a
    // clean search's surviving buckets diff to nothing; content a skipped
    // delta left stale is replaced here — which is what licenses the
    // dirty-flag clear below). The removal predicate is per stable key,
    // not merely global membership (S6 review round 1): a row is retained
    // only when its item is accepted AND belongs under this bucket's key,
    // so an object parked in the wrong bucket (reachable through
    // ApplyTabDelta, whose insertions target the delta anchor) is removed
    // here and re-inserted under its own key — never duplicated. That
    // guarantee is also what makes the kRetained mark sound: retained ⇒
    // in exactly its own key's bucket.
    for (int row = 0; row < static_cast<int>(m_bucket_by_tab.size()); ++row) {
        if (isFolderBucket(row)) {
            continue; // a folder holds no item rows (folder-tree D2)
        }
        const ItemLocation &bucket_location = m_bucket_by_tab[static_cast<size_t>(row)].location();
        bool bucket_changed = RemoveBucketRows(row, [&state, &bucket_location](const Item &item) {
            if (!state.contains(&item)) {
                return true;
            }
            const ItemLocation &location = item.location();
            return (location.type() != bucket_location.type())
                   || (location.id() != bucket_location.id());
        });
        const auto it = target.find(
            LocationInventory::KeyFor(m_bucket_by_tab[static_cast<size_t>(row)].location()));
        if (it != target.end()) {
            const Bucket &bucket = m_bucket_by_tab[static_cast<size_t>(row)];
            for (const auto &item : bucket.items()) {
                const auto entry = state.find(item.get());
                if (entry != state.end()) {
                    entry->second |= kRetained;
                }
            }
            Items missing;
            for (const auto &item : it->second.items()) {
                if (state.at(item.get()) == kAccepted) {
                    missing.push_back(item);
                }
            }
            if (!missing.empty()) {
                InsertArrivals(row, missing);
                bucket_changed = true;
            }
        }
        if (bucket_changed) {
            result.content_changed = true;
            result.model_changed = true;
            // Defensive, like the delta path: a visible bucket never keeps
            // stale order past the reconciliation.
            const Bucket &bucket = m_bucket_by_tab[static_cast<size_t>(row)];
            if (bucket.expanded() && !bucket.sorted()) {
                m_model.ResortBucket(row);
            }
        }
    }

    if (result.content_changed) {
        m_flat_bucket_stale = true;
    }
    m_items_dirty = false; // authoritative (R1-7)

    if (m_structural_ops != ops_before) {
        result.model_changed = true;
    }
    result.inserted_bucket_rows = InsertedRows(inserted_serials);
    return result;
}

bool Search::UsesBuyoutDependentFilter() const
{
    for (const qsizetype index : m_filter_catalog.buyoutDependentIndices()) {
        if (TakesPart(index)) {
            return true;
        }
    }
    return false;
}

bool Search::MatchesActiveFilters(const Item &item) const
{
    for (qsizetype index = 0; index < static_cast<qsizetype>(m_filter_states.size()); ++index) {
        if (TakesPart(index)
            && !MatchesFilter(item, m_filter_catalog[index], filterStateAt(index))) {
            return false;
        }
    }
    return true;
}

const ItemLocation &Search::canonicalLocation(const ItemLocation &embedded) const
{
    return m_location_inventory ? m_location_inventory->Canonical(embedded) : embedded;
}

void Search::RenameCaption(const QString &newName)
{
    m_caption = newName;
}

QString Search::GetCaption() const
{
    // Until it has filtered once it has no count to show.
    if (m_bucket_by_item.empty()) {
        return m_caption;
    }
    return QString("%1 [%2]").arg(m_caption).arg(m_visible.itemCount());
}

ItemLocation Search::GetTabLocation(const QModelIndex &index) const
{
    if (!index.isValid()) {
        return ItemLocation();
    }
    const ItemsModel::RowRef ref = m_model.Locate(index);
    if (ref.isItem()) {
        // If index represents an item, get location from item as view may be on 'item' view
        // where bucket location doesn't match items location
        const Bucket &b = bucket(ref.bucket_row);
        if (b.has_item(ref.item_row)) {
            return b.item(ref.item_row)->location();
        } else {
            spdlog::warn("GetTabLocation(): parent bucket {} does not have {} items",
                         ref.bucket_row,
                         ref.item_row);
        }
    } else if (ref.isBucket()) {
        // Otherwise index represents a tab already, get location from there
        return bucket(ref.bucket_row).location();
    } else {
        spdlog::warn("GetTabLocation(): index (row {}) resolves to no bucket", index.row());
    }
    return ItemLocation();
}

void Search::SetViewMode(ViewMode mode)
{
    if (mode == m_current_mode) {
        return;
    }
    m_model.beginUpdate();
    // Leaving a mode dematerializes its buckets: keys evict, orders and
    // flags persist (D1/R2-3 — a view event, like collapse).
    for (auto &bucket : active_buckets()) {
        bucket.EvictKeys();
    }
    m_current_mode = mode;
    // An items-dirty search skips the rebuilds and sort: its whole
    // collection is stale (application was skipped — the R1-7 fail-safe
    // direction), so working from it would present un-applied state. The
    // caller's mode-switch refilter (D6 boundary, MainWindow)
    // re-establishes everything from fresh state immediately after.
    if (!m_items_dirty) {
        if (mode == ViewMode::ByItem) {
            // A flat bucket gone stale (By-Tab deltas maintained the tab
            // buckets) rebuilds here from the maintained collection — the
            // mode switch is one of D6's honest full-rebuild boundaries.
            if (m_flat_bucket_stale && !m_bucket_by_item.empty()) {
                Bucket &flat = m_bucket_by_item.front();
                Bucket rebuilt{ItemLocation()};
                rebuilt.SetSerial(flat.serial());
                rebuilt.AddItems(items());
                flat = std::move(rebuilt);
                m_flat_bucket_stale = false;
            }
            // The flat bucket is always materialized (D2 rule 6):
            // establish its order now if invalid — the reset leaves
            // nothing else to sort it before it paints.
            const int column = m_model.GetSortColumn();
            if (!m_bucket_by_item.empty() && !m_bucket_by_item.front().sorted() && (column >= 0)
                && (column < static_cast<int>(m_columns.size()))) {
                m_bucket_by_item.front().Sort(*m_columns[column], m_model.GetSortOrder());
            }
            // D4 rule 1 / R3-1 carve-out (S5): keys resident whenever the
            // search is active. The sort above hydrated; a valid flag
            // skipped it, leaving sorted-but-keyless — hydrate now.
            HydrateFlatBucketKeys();
        } else if (m_tab_buckets_stale) {
            // By-Item deltas maintained the flat bucket only (S5): the
            // By-Tab side rebuilds from the maintained collection —
            // membership is unchanged, so this is D6's honest rebuild
            // minus the filter loop. Arriving buckets start collapsed
            // with invalid flags; the caller's expansion restore sorts
            // exactly the buckets it expands (D2 rule 2).
            RebuildTabBucketsFromFlat();
        }
    }
    RebuildRowLookups();
    // Arriving By-Tab buckets start collapsed after the reset; expansion
    // restore sorts the ones whose flags are invalid (D2 rule 2).
    m_model.SetSorted(true);
    m_model.endUpdate();
}

void Search::RebuildTabBucketsFromFlat()
{
    // The same grouping FilterItems performs, minus the filter loop:
    // membership is exactly the flat bucket's contents, rendered against
    // the canonical inventory — so metadata deltas that arrived while
    // By-Item was active land here.
    static const Items no_items;
    InstallTabBuckets(
        GroupByTab(m_bucket_by_item.empty() ? no_items : m_bucket_by_item.front().items()));
    m_tab_buckets_stale = false;
}
