// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QDateTime>
#include <QDir>
#include <QString>

#include <functional>
#include <map>
#include <memory>
#include <set>
#include <stop_token>
#include <thread>
#include <vector>

#include "fetchsourcekey.h"
#include "item.h"
#include "itemlocation.h"
#include "sessionidentity.h"

class GameData;
class ItemsManagerWorker;

namespace poe {
    struct StashTab;
}

// What the start-up cache load found (#294): the cached tabs and their items,
// as the worker starts from them.
struct CachedItems
{
    enum class Status {
        Complete,   // every cached tab and its items
        Unreadable, // the store could not be opened or read; nothing else is set
        Stopped,    // the load was stopped; nothing else is set
    };
    // Anything but Complete carries no tabs or items, so a load that did not
    // finish can never pass for one that did.
    Status status{Status::Unreadable};
    std::vector<ItemLocation> tabs{};
    // The items of every stored reply, as the game sent them (F62). An item
    // moved in the game is in two of them until the source it left is
    // fetched again; the worker starts with it once (M2 D6 as amended,
    // #653).
    Items items{};
    std::set<QString> tab_id_index{};
    // When the stored reply of each source the items came from was fetched,
    // where the store says: what the worker decides by.
    std::map<FetchSourceKey, QDateTime> fetched_at{};
};

// Called with a progress line for each cached tab as it is loaded.
using CacheLoadProgress = std::function<void(const QString &status)>;

// Load the session's cached tabs and items from the user store in `data_dir`,
// building the items from `game_data`. Opens its own connection to the
// store, so it may run on any thread. When `stop` is requested it returns
// early, with status Stopped and nothing else. When that connection cannot be
// opened, or any read fails, of the lists or of one tab, it returns
// Unreadable and nothing else (#295): a load missing some tabs is not handed
// on as if it were the cache.
CachedItems LoadCachedItems(const GameData &game_data,
                            const QDir &data_dir,
                            const SessionIdentity &identity,
                            std::stop_token stop,
                            const CacheLoadProgress &progress = {});

// Run LoadCachedItems on a thread of its own and hand the result, with the
// game data, to `worker` (ItemsManagerWorker::Seed) on the worker's thread.
// The thread holds its own reference to the game data, which is immutable,
// so nothing the items are built from can change under the load. The returned
// thread is the load's owner: destroying it stops the load and joins it, so
// it must be destroyed before `worker`, and before logging is torn down
// (F29).
//
// The session's own user store is opened (and migrated) first, on the main
// thread, before the session exists (#295), so the load never opens a store
// that would still need migrating.
std::jthread StartCacheLoad(ItemsManagerWorker &worker,
                            std::shared_ptr<const GameData> game_data,
                            const QDir &data_dir,
                            const SessionIdentity &identity);

// Folder-tree D12 (R8, A4): a Folder-type stash holds tabs, never items.
// Returns true, with one warning naming the count, when `stash` is a folder
// carrying items, which the caller must then discard; used by the cache load
// and the live refresh alike, so the two cannot disagree.
bool DiscardFolderItems(const poe::StashTab &stash);
