// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2014 Ilya Zhuravlev
// Decisions: folder-tree

#include "search.h"

#include <algorithm>
#include <cstdint>
#include <memory>
#include <unordered_map>
#include <utility>

#include "bucket.h"
#include "buyoutmanager.h"
#include "column.h"
#include "items_model.h"
#include "modelprobes.h"

namespace {

    // The By-Tab display order: rendered location order with the stable id
    // breaking positional ties, so two tabs colliding on one position
    // mid-refresh keep a deterministic order. Shared by the refilter's
    // bucket sort and the delta path's insertion/reposition (S4) — one
    // definition of display order.
    bool bucketDisplayLess(const Bucket &a, const Bucket &b)
    {
        const ItemLocation &la = a.location();
        const ItemLocation &lb = b.location();
        if (la < lb) {
            return true;
        }
        if (lb < la) {
            return false;
        }
        return la.id() < lb.id();
    }

} // namespace

int Search::rowForSerial(std::uint64_t serial) const
{
    const auto it = m_row_by_serial.find(serial);
    return (it != m_row_by_serial.end()) ? it->second : -1;
}

int Search::rowForKey(const LocationInventory::Key &key) const
{
    if (m_current_mode == ViewMode::ByItem) {
        return (!m_bucket_by_item.empty()
                && (LocationInventory::KeyFor(m_bucket_by_item.front().location()) == key))
                   ? 0
                   : -1;
    }
    return FindBucketRow(key);
}

int Search::bucketRowFor(const Item &item) const
{
    if (m_current_mode == ViewMode::ByItem) {
        return m_bucket_by_item.empty() ? -1 : 0;
    }
    return FindBucketRow(LocationInventory::KeyFor(item.location()));
}

void Search::RebuildRowLookups()
{
    // Serial map: the ACTIVE mode's rows (the model's child-index
    // identity). Key map: the By-Tab display buckets (the delta path's
    // stable-key lookup) — always By-Tab, because only the By-Tab delta
    // path looks a key up. Structural ops pay O(tabs) here by nature of row
    // positions.
    m_row_by_serial.clear();
    const auto &bucket_list = buckets();
    for (size_t row = 0; row < bucket_list.size(); ++row) {
        m_row_by_serial[bucket_list[row].serial()] = static_cast<int>(row);
    }
    // The row mapping (folder-tree D4), derived from each bucket's recorded
    // parent over the depth-first vector: a nested bucket's parent is a
    // folder bucket earlier in the vector, and a folder's nested buckets
    // are the contiguous run right after it. O(tabs), like the maps above.
    const int bucket_count = static_cast<int>(bucket_list.size());
    m_top_level_rows.clear();
    m_parent_rows.assign(static_cast<size_t>(bucket_count), -1);
    m_rows_in_parent.assign(static_cast<size_t>(bucket_count), 0);
    m_child_counts.assign(static_cast<size_t>(bucket_count), 0);
    for (int row = 0; row < bucket_count; ++row) {
        const std::uint64_t parent_serial = bucket_list[static_cast<size_t>(row)].parentSerial();
        const int parent = (parent_serial != 0) ? rowForSerial(parent_serial) : -1;
        if (parent < 0) {
            Q_ASSERT(parent_serial == 0);
            m_rows_in_parent[static_cast<size_t>(row)] = static_cast<int>(m_top_level_rows.size());
            m_top_level_rows.push_back(row);
        } else {
            int &children = m_child_counts[static_cast<size_t>(parent)];
            Q_ASSERT(parent + 1 + children == row);
            m_parent_rows[static_cast<size_t>(row)] = parent;
            m_rows_in_parent[static_cast<size_t>(row)] = children++;
        }
    }
    m_row_by_key.clear();
    for (size_t row = 0; row < m_bucket_by_tab.size(); ++row) {
        m_row_by_key[LocationInventory::KeyFor(m_bucket_by_tab[row].location())] = static_cast<int>(
            row);
    }
}

int Search::childBucketRow(int parent_bucket_row, int row) const
{
    if ((row < 0) || (row >= childBucketCount(parent_bucket_row))) {
        return -1;
    }
    if (parent_bucket_row < 0) {
        return m_top_level_rows[static_cast<size_t>(row)];
    }
    return parent_bucket_row + 1 + row;
}

int Search::childBucketCount(int parent_bucket_row) const
{
    if (parent_bucket_row < 0) {
        return static_cast<int>(m_top_level_rows.size());
    }
    if (parent_bucket_row >= static_cast<int>(m_child_counts.size())) {
        return 0;
    }
    return m_child_counts[static_cast<size_t>(parent_bucket_row)];
}

bool Search::isFolderBucket(int bucket_row) const
{
    return (m_current_mode == ViewMode::ByTab) && (bucket_row >= 0)
           && (bucket_row < static_cast<int>(m_bucket_by_tab.size()))
           && m_bucket_by_tab[static_cast<size_t>(bucket_row)].location().IsFolder();
}

int Search::parentBucketRow(int bucket_row) const
{
    if ((bucket_row < 0) || (bucket_row >= static_cast<int>(m_parent_rows.size()))) {
        return -1;
    }
    return m_parent_rows[static_cast<size_t>(bucket_row)];
}

int Search::rowInParent(int bucket_row) const
{
    if ((bucket_row < 0) || (bucket_row >= static_cast<int>(m_rows_in_parent.size()))) {
        return -1;
    }
    return m_rows_in_parent[static_cast<size_t>(bucket_row)];
}

int Search::FindBucketRow(const LocationInventory::Key &key) const
{
    const auto it = m_row_by_key.find(key);
    return (it != m_row_by_key.end()) ? it->second : -1;
}

int Search::NestingParentRow(const ItemLocation &location) const
{
    // Depth is fixed at one level (D2): a folder is always top-level, and a
    // tab nests exactly when its folder id names a folder bucket present in
    // the vector.
    if ((location.type() != ItemLocationType::STASH) || location.IsFolder()
        || location.folder_id().isEmpty()) {
        return -1;
    }
    const int row = FindBucketRow({ItemLocationType::STASH, location.folder_id()});
    if ((row < 0) || !m_bucket_by_tab[static_cast<size_t>(row)].location().IsFolder()) {
        return -1;
    }
    return row;
}

std::optional<ItemLocation> Search::KnownFolderLocation(const QString &folder_id) const
{
    if (folder_id.isEmpty()) {
        return std::nullopt;
    }
    const LocationInventory::Key key{ItemLocationType::STASH, folder_id};
    if (m_location_inventory) {
        const auto &entries = m_location_inventory->entries();
        const auto it = entries.find(key);
        if (it != entries.end()) {
            return it->second.IsFolder() ? std::optional<ItemLocation>(it->second) : std::nullopt;
        }
    }
    for (const auto &location : m_bo_manager.GetStashTabLocations()) {
        if (LocationInventory::KeyFor(location) == key) {
            const ItemLocation &canonical = canonicalLocation(location);
            return canonical.IsFolder() ? std::optional<ItemLocation>(canonical) : std::nullopt;
        }
    }
    return std::nullopt;
}

std::map<LocationInventory::Key, Bucket> Search::GroupByTab(const Items &accepted) const
{
    // Keyed by the STABLE display identity (M2 D6/R5-1): ItemLocation
    // orders stash locations by position, so keying on the location itself
    // can split a moved tab into old- and new-position buckets, file fresh
    // items under a stale header, or merge two different tabs whose
    // positions collide mid-refresh. Each bucket renders the canonical
    // location of the first item seen for its key.
    std::map<LocationInventory::Key, Bucket> grouped;
    for (const auto &item : accepted) {
        const ItemLocation &location = item->location();
        auto it = grouped.find(LocationInventory::KeyFor(location));
        if (it == grouped.end()) {
            it = grouped
                     .emplace(LocationInventory::KeyFor(location),
                              Bucket(canonicalLocation(location)))
                     .first;
        }
        it->second.AddItem(item);
    }

    // An unfiltered search also shows the empty tabs: the published tab
    // list, resolved through the canonical inventory, and the tabs known
    // only to the inventory (discovered mid-refresh by an empty delta,
    // R6-1) until the final snapshot publishes them. A filtered search
    // hides empty tabs.
    if (!m_filtered) {
        for (const auto &location : m_bo_manager.GetStashTabLocations()) {
            grouped.try_emplace(LocationInventory::KeyFor(location), canonicalLocation(location));
        }
        if (m_location_inventory) {
            for (const auto &[key, location] : m_location_inventory->entries()) {
                grouped.try_emplace(key, location);
            }
        }
    }

    // Folder presence (folder-tree D2): a known folder is present while
    // one of its members is — in an unfiltered search every known folder
    // already is, like any listed tab.
    std::set<QString> folder_ids;
    for (const auto &[key, bucket] : grouped) {
        const ItemLocation &location = bucket.location();
        if ((location.type() == ItemLocationType::STASH) && !location.IsFolder()
            && !location.folder_id().isEmpty()) {
            folder_ids.insert(location.folder_id());
        }
    }
    for (const QString &folder_id : folder_ids) {
        const LocationInventory::Key key{ItemLocationType::STASH, folder_id};
        if (grouped.count(key) > 0) {
            continue;
        }
        if (const auto folder = KnownFolderLocation(folder_id)) {
            grouped.emplace(key, Bucket(*folder));
        }
    }
    return grouped;
}

void Search::InstallTabBuckets(std::map<LocationInventory::Key, Bucket> grouped)
{
    m_bucket_by_tab.clear();
    m_bucket_by_tab.reserve(grouped.size());
    for (auto &[key, bucket] : grouped) {
        bucket.SetSerial(m_next_bucket_serial++);
        m_bucket_by_tab.emplace_back(std::move(bucket));
    }
    ArrangeTabTree();
}

void Search::ArrangeTabTree()
{
    // NestingParentRow reads the key map, so build it over the fresh,
    // still unordered vector first.
    m_row_by_key.clear();
    for (size_t row = 0; row < m_bucket_by_tab.size(); ++row) {
        m_row_by_key[LocationInventory::KeyFor(m_bucket_by_tab[row].location())] = static_cast<int>(
            row);
    }
    std::vector<int> top_level;
    std::unordered_map<std::uint64_t, std::vector<int>> nested;
    for (size_t row = 0; row < m_bucket_by_tab.size(); ++row) {
        const int parent = NestingParentRow(m_bucket_by_tab[row].location());
        if (parent < 0) {
            top_level.push_back(static_cast<int>(row));
        } else {
            nested[m_bucket_by_tab[static_cast<size_t>(parent)].serial()].push_back(
                static_cast<int>(row));
        }
    }
    const auto less = [this](int lhs, int rhs) {
        return bucketDisplayLess(m_bucket_by_tab[static_cast<size_t>(lhs)],
                                 m_bucket_by_tab[static_cast<size_t>(rhs)]);
    };
    std::sort(top_level.begin(), top_level.end(), less);
    std::vector<Bucket> arranged;
    arranged.reserve(m_bucket_by_tab.size());
    for (const int row : top_level) {
        Bucket &bucket = m_bucket_by_tab[static_cast<size_t>(row)];
        const std::uint64_t serial = bucket.serial();
        bucket.SetParentSerial(0);
        arranged.push_back(std::move(bucket));
        const auto it = nested.find(serial);
        if (it == nested.end()) {
            continue;
        }
        std::sort(it->second.begin(), it->second.end(), less);
        for (const int child : it->second) {
            Bucket &member = m_bucket_by_tab[static_cast<size_t>(child)];
            member.SetParentSerial(serial);
            arranged.push_back(std::move(member));
        }
    }
    m_bucket_by_tab = std::move(arranged);
}

int Search::SiblingPosition(int parent_row, const Bucket &bucket, int skip_row) const
{
    int position = 0;
    const int count = childBucketCount(parent_row);
    for (int n = 0; n < count; ++n) {
        const int sibling = childBucketRow(parent_row, n);
        if ((sibling != skip_row)
            && bucketDisplayLess(m_bucket_by_tab[static_cast<size_t>(sibling)], bucket)) {
            ++position;
        }
    }
    return position;
}

int Search::InsertBucketUnder(Bucket bucket, int parent_row)
{
    const int position = SiblingPosition(parent_row, bucket, -1);
    int vector_row = 0;
    if (parent_row < 0) {
        vector_row = (position < static_cast<int>(m_top_level_rows.size()))
                         ? m_top_level_rows[static_cast<size_t>(position)]
                         : static_cast<int>(m_bucket_by_tab.size());
    } else {
        vector_row = parent_row + 1 + position;
    }
    bucket.SetParentSerial(
        (parent_row >= 0) ? m_bucket_by_tab[static_cast<size_t>(parent_row)].serial() : 0);
    ++m_structural_ops;
    m_model.BeginInsertBucketRow(parent_row, position);
    m_bucket_by_tab.insert(m_bucket_by_tab.begin() + vector_row, std::move(bucket));
    RebuildRowLookups();
    m_model.EndInsertBucketRow();
    return vector_row;
}

void Search::RemoveBucketAt(int bucket_row)
{
    Q_ASSERT(childBucketCount(bucket_row) == 0);
    ++m_structural_ops;
    m_model.BeginRemoveBucketRow(parentBucketRow(bucket_row), rowInParent(bucket_row));
    m_bucket_by_tab.erase(m_bucket_by_tab.begin() + bucket_row);
    RebuildRowLookups();
    m_model.EndRemoveBucketRow();
}

int Search::MoveBucketTo(int bucket_row, int parent_row, int position)
{
    const int from_parent = parentBucketRow(bucket_row);
    const int from = rowInParent(bucket_row);
    if ((from_parent == parent_row) && (from == position)) {
        return bucket_row;
    }
    // The run that moves: the bucket and, for a folder, its nested buckets
    // (a folder moves with its members — D7; it is never nested itself).
    const int run = 1 + childBucketCount(bucket_row);
    Q_ASSERT((run == 1) || (parent_row < 0));

    // The destination vector row before extraction: in front of the
    // sibling the bucket will precede, else right after the destination's
    // last child.
    int target_row = -1;
    int seen = 0;
    const int count = childBucketCount(parent_row);
    for (int n = 0; (n < count) && (target_row < 0); ++n) {
        const int sibling = childBucketRow(parent_row, n);
        if (sibling == bucket_row) {
            continue;
        }
        if (seen == position) {
            target_row = sibling;
        }
        ++seen;
    }
    if (target_row < 0) {
        target_row = (parent_row < 0) ? static_cast<int>(m_bucket_by_tab.size())
                                      : (parent_row + 1 + childBucketCount(parent_row));
    }
    const std::uint64_t parent_serial
        = (parent_row >= 0) ? m_bucket_by_tab[static_cast<size_t>(parent_row)].serial() : 0;

    if (!m_model.BeginMoveBucketRow(from_parent, from, parent_row, position)) {
        return bucket_row;
    }
    ++m_structural_ops;
    std::vector<Bucket> moving;
    moving.reserve(static_cast<size_t>(run));
    const auto first = m_bucket_by_tab.begin() + bucket_row;
    std::move(first, first + run, std::back_inserter(moving));
    m_bucket_by_tab.erase(first, first + run);
    if (target_row > bucket_row) {
        target_row -= run;
    }
    moving.front().SetParentSerial(parent_serial);
    m_bucket_by_tab.insert(m_bucket_by_tab.begin() + target_row,
                           std::make_move_iterator(moving.begin()),
                           std::make_move_iterator(moving.end()));
    RebuildRowLookups();
    m_model.EndMoveBucketRow();
    return target_row;
}

int Search::MoveBucketUnder(int bucket_row, int parent_row)
{
    return MoveBucketTo(bucket_row,
                        parent_row,
                        SiblingPosition(parent_row,
                                        m_bucket_by_tab[static_cast<size_t>(bucket_row)],
                                        bucket_row));
}

void Search::AdoptMembers(int folder_row)
{
    const std::uint64_t folder_serial = m_bucket_by_tab[static_cast<size_t>(folder_row)].serial();
    std::vector<std::uint64_t> members;
    const int count = childBucketCount(-1);
    for (int n = 0; n < count; ++n) {
        const int row = childBucketRow(-1, n);
        if ((row != folder_row)
            && (NestingParentRow(m_bucket_by_tab[static_cast<size_t>(row)].location())
                == folder_row)) {
            members.push_back(m_bucket_by_tab[static_cast<size_t>(row)].serial());
        }
    }
    for (const std::uint64_t serial : members) {
        MoveBucketUnder(rowForSerial(serial), rowForSerial(folder_serial));
    }
}

int Search::EnsureFolderPresent(const QString &folder_id, std::vector<std::uint64_t> *inserted)
{
    if (folder_id.isEmpty()) {
        return -1;
    }
    const int row = FindBucketRow({ItemLocationType::STASH, folder_id});
    if (row >= 0) {
        return m_bucket_by_tab[static_cast<size_t>(row)].location().IsFolder() ? row : -1;
    }
    const auto location = KnownFolderLocation(folder_id);
    if (!location) {
        return -1; // unknown: its members stay top-level (D2)
    }
    Bucket folder(*location);
    folder.SetSerial(m_next_bucket_serial++);
    const std::uint64_t serial = folder.serial();
    InsertBucketUnder(std::move(folder), -1);
    if (inserted) {
        inserted->push_back(serial);
    }
    AdoptMembers(rowForSerial(serial));
    return rowForSerial(serial);
}

std::vector<std::uint64_t> Search::InsertTabBucket(const ItemLocation &canonical,
                                                   const Items &accepted)
{
    std::vector<std::uint64_t> inserted;
    const bool folder = canonical.IsFolder();
    if (!folder) {
        EnsureFolderPresent(canonical.folder_id(), &inserted);
    }
    Bucket bucket(canonical);
    bucket.SetSerial(m_next_bucket_serial++);
    const std::uint64_t serial = bucket.serial();
    // A folder holds no items (D2; the worker discards any, D12).
    if (!folder) {
        bucket.AddItems(accepted);
    }
    InsertBucketUnder(std::move(bucket), NestingParentRow(canonical));
    inserted.push_back(serial);
    if (folder) {
        AdoptMembers(rowForSerial(serial));
    } else {
        for (const auto &item : accepted) {
            m_visible.Insert(item);
        }
    }
    return inserted;
}

bool Search::RemoveTabBucket(int bucket_row, bool cascade)
{
    const std::uint64_t serial = m_bucket_by_tab[static_cast<size_t>(bucket_row)].serial();
    // A folder never leaves with members under it (D7): they move to the
    // top level first.
    std::vector<std::uint64_t> members;
    for (int n = 0; n < childBucketCount(bucket_row); ++n) {
        members.push_back(
            m_bucket_by_tab[static_cast<size_t>(childBucketRow(bucket_row, n))].serial());
    }
    for (const std::uint64_t member : members) {
        MoveBucketUnder(rowForSerial(member), -1);
    }
    bucket_row = rowForSerial(serial);

    const int parent_row = parentBucketRow(bucket_row);
    const std::uint64_t parent_serial
        = (parent_row >= 0) ? m_bucket_by_tab[static_cast<size_t>(parent_row)].serial() : 0;
    const Bucket &bucket = m_bucket_by_tab[static_cast<size_t>(bucket_row)];
    const bool had_items = !bucket.items().empty();
    for (const auto &item : bucket.items()) {
        m_visible.Remove(item);
    }
    RemoveBucketAt(bucket_row);

    // D7: in a filtered search, removing a folder's last present member
    // removes the folder bucket.
    if (cascade && m_filtered && (parent_serial != 0)) {
        const int folder_row = rowForSerial(parent_serial);
        if ((folder_row >= 0) && IsEmptyForFilter(folder_row)) {
            RemoveTabBucket(folder_row, false);
        }
    }
    return had_items;
}

bool Search::IsEmptyForFilter(int bucket_row) const
{
    if (isFolderBucket(bucket_row)) {
        return childBucketCount(bucket_row) == 0;
    }
    return m_bucket_by_tab[static_cast<size_t>(bucket_row)].items().empty();
}

bool Search::HasPresentMembers(const QString &folder_id) const
{
    for (const auto &bucket : m_bucket_by_tab) {
        const ItemLocation &location = bucket.location();
        if (!location.IsFolder() && (location.folder_id() == folder_id)) {
            return true;
        }
    }
    return false;
}

bool Search::BucketInPlace(int bucket_row) const
{
    const Bucket &bucket = m_bucket_by_tab[static_cast<size_t>(bucket_row)];
    const int parent_row = parentBucketRow(bucket_row);
    if (parent_row != NestingParentRow(bucket.location())) {
        return false;
    }
    const int position = rowInParent(bucket_row);
    const int previous = childBucketRow(parent_row, position - 1);
    const int next = childBucketRow(parent_row, position + 1);
    return ((previous < 0)
            || !bucketDisplayLess(bucket, m_bucket_by_tab[static_cast<size_t>(previous)]))
           && ((next < 0) || !bucketDisplayLess(m_bucket_by_tab[static_cast<size_t>(next)], bucket));
}

bool Search::TabTreeInOrder() const
{
    const int bucket_count = static_cast<int>(m_bucket_by_tab.size());
    for (int row = 0; row < bucket_count; ++row) {
        if (!BucketInPlace(row)) {
            return false;
        }
    }
    return true;
}

void Search::SortSiblings(int parent_row)
{
    // A selection pass of moves: rare (the clean snapshot never gets here),
    // and each move is one row operation.
    const int count = childBucketCount(parent_row);
    for (int position = 0; position < count; ++position) {
        int best = position;
        for (int n = position + 1; n < count; ++n) {
            if (bucketDisplayLess(
                    m_bucket_by_tab[static_cast<size_t>(childBucketRow(parent_row, n))],
                    m_bucket_by_tab[static_cast<size_t>(childBucketRow(parent_row, best))])) {
                best = n;
            }
        }
        if (best != position) {
            MoveBucketTo(childBucketRow(parent_row, best), parent_row, position);
        }
    }
}

void Search::SettleTabTree()
{
    // Membership first — every bucket under its nesting parent — then each
    // sibling list into order.
    std::vector<std::uint64_t> misplaced;
    for (size_t row = 0; row < m_bucket_by_tab.size(); ++row) {
        if (parentBucketRow(static_cast<int>(row))
            != NestingParentRow(m_bucket_by_tab[row].location())) {
            misplaced.push_back(m_bucket_by_tab[row].serial());
        }
    }
    for (const std::uint64_t serial : misplaced) {
        const int row = rowForSerial(serial);
        MoveBucketUnder(row, NestingParentRow(m_bucket_by_tab[static_cast<size_t>(row)].location()));
    }
    SortSiblings(-1);
    std::vector<std::uint64_t> folders;
    for (const auto &bucket : m_bucket_by_tab) {
        if (bucket.location().IsFolder()) {
            folders.push_back(bucket.serial());
        }
    }
    for (const std::uint64_t serial : folders) {
        SortSiblings(rowForSerial(serial));
    }
}

std::vector<int> Search::InsertedRows(const std::vector<std::uint64_t> &serials) const
{
    std::vector<int> rows;
    for (const std::uint64_t serial : serials) {
        const int row = rowForSerial(serial);
        if (row >= 0) {
            rows.push_back(row);
        }
    }
    std::sort(rows.begin(), rows.end());
    return rows;
}

int Search::ApplyBucketMetadata(int bucket_row,
                                const ItemLocation &canonical,
                                bool *model_changed,
                                std::vector<std::uint64_t> *inserted)
{
    Bucket &bucket = m_bucket_by_tab[static_cast<size_t>(bucket_row)];
    const ItemLocation old_location = bucket.location();
    const bool rendered_changed = !old_location.RendersSameAs(canonical);
    const std::uint64_t serial = bucket.serial();
    Q_ASSERT(old_location.IsFolder() == canonical.IsFolder()); // callers handle a kind change
    bucket.SetLocation(canonical);
    if (m_current_mode != ViewMode::ByTab) {
        return bucket_row;
    }
    const std::uint64_t ops_before = m_structural_ops;

    // The presence rule for the folder entered (D7): a filtered search may
    // need it inserted first.
    if (!canonical.IsFolder() && (canonical.folder_id() != old_location.folder_id())) {
        EnsureFolderPresent(canonical.folder_id(), inserted);
    }

    // Reposition (D3/D7/D8): within the parent when only the index changed,
    // across parents when the folder id did; a folder carries its run. The
    // neighbour check keeps the common no-move delta O(1); only a real
    // move pays the sibling walk and the O(tabs) lookup rebuild.
    bucket_row = rowForSerial(serial);
    const int old_parent = parentBucketRow(bucket_row);
    const std::uint64_t old_parent_serial
        = (old_parent >= 0) ? m_bucket_by_tab[static_cast<size_t>(old_parent)].serial() : 0;
    if (!BucketInPlace(bucket_row)) {
        bucket_row = MoveBucketUnder(bucket_row, NestingParentRow(canonical));
    }

    // ...and for the folder left: a filtered search drops it when this was
    // its last present member.
    if (m_filtered && (old_parent_serial != 0)) {
        const int folder_row = rowForSerial(old_parent_serial);
        if ((folder_row >= 0) && (folder_row != parentBucketRow(bucket_row))
            && IsEmptyForFilter(folder_row)) {
            RemoveTabBucket(folder_row, false);
            bucket_row = rowForSerial(serial);
        }
    }

    if (model_changed && (m_structural_ops != ops_before)) {
        *model_changed = true;
    }
    if (rendered_changed) {
        m_model.EmitBucketMetadataChanged(bucket_row);
        if (model_changed) {
            *model_changed = true;
        }
    }
    return bucket_row;
}

void Search::InsertArrivals(int bucket_row, const Items &accepted)
{
    Bucket &bucket = active_buckets()[static_cast<size_t>(bucket_row)];
    const int column = m_model.GetSortColumn();
    const bool sortable = (column >= 0) && (column < static_cast<int>(m_columns.size()));
    // Materialized: an expanded By-Tab bucket, or the By-Item flat bucket
    // by definition (M3 D1/D2 rule 6).
    const bool materialized = (m_current_mode == ViewMode::ByItem) || bucket.expanded();

    if (materialized && bucket.sorted() && sortable) {
        // R2-2: the visible-bucket sorted merge (the same single merge
        // pass M3 D4 rule 2 states for the flat bucket). Sorting the
        // arrivals alone cannot establish the bucket's global order when
        // sibling sources' rows interleave under the sort; merging them
        // into the retained rows' order does.
        const Column &col = *m_columns[column];
        bucket.EnsureResidentKeys(col); // key-consuming op hydrates first (R3-1)
        const Qt::SortOrder order = m_model.GetSortOrder();
        auto &probes = ModelProbes::instance();
        const auto less = [&probes, order](const ItemSortKey &lhs, const ItemSortKey &rhs) {
            if (probes.enabled) {
                ++probes.keyed_compares;
            }
            return (order == Qt::AscendingOrder) ? (lhs < rhs) : (rhs < lhs);
        };
        if (probes.enabled) {
            // The merge is this bucket's order-refresh event: fresh keyed
            // order as part of application (staleOrderNeverSurvivesDelta).
            ++probes.bucket_sorts;
            ++probes.bucket_sorts_by_location[LocationInventory::KeyFor(bucket.location())];
        }

        std::vector<std::pair<ItemSortKey, std::shared_ptr<Item>>> arrivals;
        arrivals.reserve(accepted.size());
        for (const auto &item : accepted) {
            arrivals.emplace_back(col.key(*item), item);
        }
        std::sort(arrivals.begin(), arrivals.end(), [&less](const auto &lhs, const auto &rhs) {
            return less(lhs.first, rhs.first);
        });

        // Insertion positions against the retained order, computed before
        // any insertion mutates the key vector; nondecreasing because the
        // arrivals are sorted.
        const auto &retained = bucket.residentKeys();
        std::vector<int> positions;
        positions.reserve(arrivals.size());
        for (const auto &arrival : arrivals) {
            positions.push_back(static_cast<int>(
                std::upper_bound(retained.begin(), retained.end(), arrival.first, less)
                - retained.begin()));
        }

        int offset = 0;
        size_t start = 0;
        while (start < arrivals.size()) {
            size_t end = start + 1;
            while ((end < arrivals.size()) && (positions[end] == positions[start])) {
                ++end;
            }
            Items run_items;
            std::vector<ItemSortKey> run_keys;
            run_items.reserve(end - start);
            run_keys.reserve(end - start);
            for (size_t n = start; n < end; ++n) {
                run_keys.push_back(std::move(arrivals[n].first));
                run_items.push_back(std::move(arrivals[n].second));
            }
            const int first = positions[start] + offset;
            const int last = first + static_cast<int>(end - start) - 1;
            m_model.BeginInsertItemRows(bucket_row, first, last);
            bucket.InsertRows(first, run_items, &run_keys);
            m_model.EndInsertItemRows();
            for (const auto &item : run_items) {
                m_visible.Insert(item);
            }
            offset += static_cast<int>(end - start);
            start = end;
        }
    } else {
        // Collapsed (or unsortable): arrival-ordered append; the order
        // defers to expansion (M3 D2, collapsedInvalidBucketResortsOnReexpand).
        const int first = static_cast<int>(bucket.items().size());
        const int last = first + static_cast<int>(accepted.size()) - 1;
        m_model.BeginInsertItemRows(bucket_row, first, last);
        bucket.InsertRows(first, accepted, nullptr);
        m_model.EndInsertItemRows();
        for (const auto &item : accepted) {
            m_visible.Insert(item);
        }
        bucket.InvalidateOrder();
    }
}
