// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2014 Ilya Zhuravlev
// Decisions: M2

#include "itemsmanager.h"

#include <optional>
#include <set>

#include "appsettings.h"
#include "buyoutmanager.h"
#include "item.h"
#include "util/spdlog_qt.h" // IWYU pragma: keep

ItemsManager::ItemsManager(AppSettings &settings, BuyoutManager &buyout_manager)
    : m_settings(settings)
    , m_buyout_manager(buyout_manager)
{
    m_auto_update_timer.setSingleShot(false);
    m_auto_update_timer.setInterval(autoUpdateInterval() * 60 * 1000);
    connect(&m_auto_update_timer, &QTimer::timeout, this, &ItemsManager::onAutoRefreshTimer);

    if (m_settings.autoupdate.get()) {
        m_auto_update_timer.start();
    }
}

void connectRefreshRequests(ItemsManager &manager,
                            RefreshWorker &worker,
                            std::function<bool()> may_refresh_automatically)
{
    QObject::connect(&manager, &ItemsManager::updateSignal, &worker, &RefreshWorker::update);
    QObject::connect(&manager,
                     &ItemsManager::autoUpdateSignal,
                     &worker,
                     [&worker, may = std::move(may_refresh_automatically)] {
                         if (!may()) {
                             spdlog::info("ItemsManager: skipping an automatic refresh: the "
                                          "login is not active");
                             return;
                         }
                         worker.autoUpdate();
                     });
}

void ItemsManager::onStatusUpdate(ProgramState state, const QString &status)
{
    emit statusUpdate(state, status);
}

void ItemsManager::recomputeRefreshLocks()
{
    // An item without its own price shows its tab's when it is read
    // (BuyoutManager::Effective, #293), so no price is written here. The locks
    // are handed over whole.
    std::set<QString> locked;
    // A tab whose own price requires a refresh is locked from the tab list,
    // so a priced tab with no loaded items (empty, or not fetched yet) is
    // refreshed too (#148). Remove-only tabs are locked like any other: their
    // items can be posted (#148). Folders are skipped: they hold no items and
    // cannot be priced (folder-tree D11).
    for (const auto &tab : m_buyout_manager.getStashTabLocations()) {
        if (!tab.isFolder() && m_buyout_manager.effectiveTab(tab).buyout.requiresRefresh()) {
            locked.insert(tab.id());
        }
    }
    for (const auto &item : m_items.flat()) {
        if (priceRequiresRefresh(*item)) {
            locked.insert(item->location().id());
        }
    }
    m_buyout_manager.setRefreshLocks(std::move(locked));
}

bool ItemsManager::priceRequiresRefresh(const Item &item) const
{
    // An item marked "Do not index" (#663) needs no refresh for that, but
    // only a refresh shows that the mark is gone and its price applies again.
    return m_buyout_manager.effective(item).buyout.requiresRefresh()
           || m_buyout_manager.noteWithholds(item)
           || m_buyout_manager.effectiveTab(item.location()).buyout.requiresRefresh();
}

void ItemsManager::onItemsRefreshed(const Items &items,
                                    const std::vector<ItemLocation> &tabs,
                                    bool initial_refresh)
{
    m_items.resetTo(items);

    spdlog::debug("There are {} items and {} tabs after the refresh.", m_items.size(), tabs.size());
    // Debug-only diagnostic, gated so release users never pay a
    // whole-collection scan for a log they cannot see (F46). The scan never
    // runs on the delta path either way.
    if (spdlog::should_log(spdlog::level::debug)) {
        int n = 0;
        for (const auto &item : items) {
            if (item->category().isEmpty()) {
                spdlog::trace("Unable to categorize {}", item->prettyName());
                ++n;
            }
        }
        if (n > 0) {
            spdlog::debug("There are {} uncategorized items.", n);
        }
    }

    // Snapshot boundary: the published tab list is authoritative for the
    // canonical inventory — deletions and ordering take effect here (D6).
    m_location_inventory.resetTo(tabs);

    {
        // The snapshot's pricing sequence is one batch (M3 D1): nothing
        // observes UI state between these steps, so they produce a single
        // model update. The game's prices are never stored (#293): the tab
        // list's names are read here, the notes with their items, and the
        // refresh locks are recomputed.
        const BuyoutBatch snapshot_batch(m_buyout_manager);
        // A price set on a tab in Acquisition never leaves memory here
        // (#295): a snapshot's tab list is not a list of the account's tabs.
        // The start-up cache seed holds what the cache held (none, when the
        // load failed), and a refresh that fetched one list keeps the other
        // type's tabs as cached. A tab that is gone has no items, so its
        // price reaches nothing.
        m_buyout_manager.setStashTabLocations(tabs);
        recomputeRefreshLocks();
    }

    emit itemsRefreshed(initial_refresh);
}

void ItemsManager::onTabRefreshed(const ItemLocation &location, const Items &items)
{
    // The published copy stays the pre-update snapshot plus applied
    // replacements (D6): everything previously published for this fetch
    // source is dropped and the delta takes its place — one bucket swap in
    // the source-keyed store, O(replaced + delta) (D3). An
    // empty delta empties the fetch source and nothing else; tab deletion
    // stays snapshot-boundary.
    m_items.replaceSource(FetchSourceKey::forLocation(location), items);

    // Every delta's location anchor feeds the canonical inventory, empty
    // deltas included (D6).
    m_location_inventory.ingest(location);

    applyScopedPricing(items);

    emit tabRefreshed(location, items);
}

void ItemsManager::onChildrenReconciled(const ItemLocation &parent,
                                        const std::vector<FetchSourceKey> &expected)
{
    // Run the worker's own reconcile predicate against OUR baseline (D3): the
    // expected set is authoritative, so ghosts that only the published copy
    // still holds (after a failed update) are erased too. A walk of the bucket
    // index with set lookup: the erased items are the only ones touched.
    const std::set<FetchSourceKey> expected_keys(expected.begin(), expected.end());
    m_items.eraseSourcesIf([&](const FetchSourceKey &key, const ItemLocation &loc) {
        return (key.type == ItemLocationType::STASH) && (loc.id() == parent.id())
               && !expected_keys.contains(key);
    });

    m_location_inventory.ingest(parent);

    emit childrenReconciled(parent, expected);
}

void ItemsManager::applyScopedPricing(const Items &delta_items)
{
    // Scoped per-delta pricing (D7), restricted to steps that are safe on BOTH
    // update outcomes: an update can end without a final pass.
    // A note's price comes with its item (#293), and the delta's rows are
    // rebuilt from the new items; what is left is to lock their tabs.
    // Monotone refresh-lock additions only — replacing the whole set stays
    // exclusive to the final pass. Fail-safe in the right direction: after
    // a failed update the worst case is one redundant tab in the next
    // checked refresh, never a priced tab dropped from it.
    std::set<QString> locked;
    for (const auto &item : delta_items) {
        if (priceRequiresRefresh(*item)) {
            locked.insert(item->location().id());
        }
    }
    m_buyout_manager.addRefreshLocks(locked);
}

void ItemsManager::update(TabSelection type, const std::vector<ItemLocation> &locations)
{
    emit updateSignal(type, locations);
}

void ItemsManager::setAutoUpdate(bool update)
{
    m_settings.autoupdate.set(update);
    if (update) {
        spdlog::trace("ItemsManager::SetAutoUpdate() starting automatic updates");
        m_auto_update_timer.start();
    } else {
        spdlog::trace("ItemsManager::SetAutoUpdate() stopping automatic updates");
        m_auto_update_timer.stop();
    }
}

int ItemsManager::autoUpdateInterval() const
{
    const int minutes = m_settings.autoupdateInterval.get();
    return (minutes >= 1) ? minutes : m_settings.autoupdateInterval.fallback();
}

void ItemsManager::setAutoUpdateInterval(int minutes)
{
    spdlog::trace("ItemsManager::SetAutoUpdateInterval() setting interval to {} minutes", minutes);
    m_settings.autoupdateInterval.set(minutes);
    m_auto_update_timer.setInterval(minutes * 60 * 1000);
}

void ItemsManager::onAutoRefreshTimer()
{
    emit autoUpdateSignal();
}
