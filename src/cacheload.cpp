// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "cacheload.h"

#include <QMetaObject>
#include <QThread>

#include <utility>

#include "datastore/characterrepo.h"
#include "datastore/stashrepo.h"
#include "datastore/userstore.h"
#include "itemsfromwire.h"
#include "itemsmanagerworker.h"
#include "poe/types/character.h"
#include "poe/types/stashtab.h"
#include "util/programstate.h"
#include "util/spdlog_qt.h" // IWYU pragma: keep

namespace {

    // The children of a unique or map stash are not tabs of their own: their
    // items display under the parent.
    bool IsSpecialChild(const poe::StashTab &stash)
    {
        return stash.parent && ((stash.type == "UniqueStash") || (stash.type == "MapStash"));
    }

} // namespace

bool DiscardFolderItems(const poe::StashTab &stash)
{
    if ((stash.type != "Folder") || !stash.items || stash.items->empty()) {
        return false;
    }
    spdlog::warn("Discarding {} items carried by folder '{}' ({}): folders hold tabs, "
                 "not items",
                 stash.items->size(),
                 stash.name,
                 stash.id);
    return true;
}

CachedItems LoadCachedItems(const GameData &game_data,
                            const QDir &data_dir,
                            const SessionIdentity &identity,
                            std::stop_token stop,
                            const CacheLoadProgress &progress)
{
    spdlog::trace("LoadCachedItems() entered");
    const auto report = [&progress](const QString &status) {
        if (progress) {
            progress(status);
        }
    };

    // Manual-testing aid: delay each cached tab so that mid-load GUI actions
    // (quit, refresh-while-initializing) can be exercised by hand. Unset or
    // zero in normal use.
    const int delay_ms = qEnvironmentVariableIntValue("ACQ_PARSE_DELAY_MS");
    if (delay_ms > 0) {
        spdlog::warn("ACQ_PARSE_DELAY_MS is set: delaying {}ms per cached tab", delay_ms);
    }

    if (stop.stop_requested()) {
        return CachedItems{.status = CachedItems::Status::Stopped};
    }

    // A connection of our own: a database connection belongs to the thread
    // that opened it. Only read here, though that is not enforced.
    UserStore userstore{data_dir, identity.account()};
    CachedItems result;
    if (!userstore.isUsable()) {
        spdlog::error("LoadCachedItems: the user store could not be opened; no cached items");
        return result;
    }
    result.status = CachedItems::Status::Complete;

    const QString &realm = identity.realm();
    const QString &league = identity.league();
    // A failed read is not an empty cache (#295).
    const auto unreadable = [](const QString &error) {
        spdlog::error("LoadCachedItems: could not read the cached items: {}", error);
        return CachedItems{.status = CachedItems::Status::Unreadable};
    };
    const auto stash_list = userstore.stashes().getStashList(realm, league);
    if (!stash_list) {
        return unreadable(stash_list.error());
    }
    const auto character_list = userstore.characters().getCharacterList(realm, league);
    if (!character_list) {
        return unreadable(character_list.error());
    }
    const auto &stashes = *stash_list;
    const auto &characters = *character_list;

    result.tabs.reserve(stashes.size() + characters.size());
    for (const auto &stash : stashes) {
        if (!IsSpecialChild(stash)) {
            result.tabs.push_back(ItemLocation(stash));
        }
    }
    for (const auto &character : characters) {
        result.tabs.push_back(ItemLocation(character));
    }
    result.tabs.shrink_to_fit();
    for (const auto &tab : result.tabs) {
        result.tab_id_index.emplace(tab.id());
    }

    for (size_t i = 0; i < stashes.size(); ++i) {
        if (stop.stop_requested()) {
            return CachedItems{.status = CachedItems::Status::Stopped};
        }
        if (delay_ms > 0) {
            QThread::msleep(delay_ms);
        }
        const auto read = userstore.stashes().getStash(stashes[i].id, realm, league);
        if (!read) {
            return unreadable(read.error());
        }
        const auto &stash = *read;
        if (!stash) {
            // The row was listed but nothing usable is cached for it (never
            // fetched, another payload version, or a blob that does not
            // parse): there is nothing to load until it is refetched.
            continue;
        }
        report(
            QString("Parsing items from stash %1/%2: %3 '%4'")
                .arg(QString::number(i), QString::number(stashes.size()), stash->id, stash->name));
        ItemLocation location;
        if (!IsSpecialChild(*stash)) {
            location = ItemLocation{*stash};
        } else {
            // A special child's items display under its parent's location.
            for (const auto &tab : result.tabs) {
                if (tab.id() == stash->parent) {
                    location = tab;
                    break;
                }
            }
            if (!location.IsValid()) {
                spdlog::error("LoadCachedItems: could not find stash parent");
                continue;
            }
            // The items display under the parent, but they were fetched from
            // (and are keyed for replacement by) this child stash.
            location.setFetchId(stash->id);
        }
        if (!stash->items || DiscardFolderItems(*stash)) {
            continue;
        }
        spdlog::debug("LoadCachedItems: loading {} items from stash # {}: {} ({})",
                      stash->items->size(),
                      stash->index.value_or(-1),
                      stash->id,
                      stash->name);
        result.items.reserve(result.items.size() + stash->items->size());
        AppendWireItems(game_data, *stash, location, result.items);
    }

    for (size_t i = 0; i < characters.size(); ++i) {
        if (stop.stop_requested()) {
            return CachedItems{.status = CachedItems::Status::Stopped};
        }
        if (delay_ms > 0) {
            QThread::msleep(delay_ms);
        }
        const QString &name = characters[i].name;
        const auto read = userstore.characters().getCharacter(name, realm);
        if (!read) {
            return unreadable(read.error());
        }
        const auto &character = *read;
        if (!character) {
            // Listed, but nothing usable is cached: nothing to load.
            continue;
        }
        report(QString("Parsing items from character %1/%2: %3")
                   .arg(QString::number(i), QString::number(characters.size()), name));
        AppendWireItems(game_data,
                        *character,
                        ItemLocation(*character),
                        result.items,
                        [&](const char *container, size_t count) {
                            result.items.reserve(result.items.size() + count);
                            spdlog::debug("LoadCachedItems: loading {} items from character {} "
                                          "{} ({})",
                                          count,
                                          container,
                                          character->id,
                                          character->name);
                        });
    }
    return result;
}

std::jthread StartCacheLoad(ItemsManagerWorker &worker,
                            std::shared_ptr<const GameData> game_data,
                            const QDir &data_dir,
                            const SessionIdentity &identity,
                            bool store_usable)
{
    if (!store_usable) {
        spdlog::error("StartCacheLoad: the user store is not usable; no cached items are loaded");
        QMetaObject::invokeMethod(
            &worker,
            [&worker, game_data = std::move(game_data)]() mutable {
                worker.Seed(std::move(game_data), CachedItems{});
            },
            Qt::QueuedConnection);
        return {};
    }
    return std::jthread([&worker, game_data = std::move(game_data), data_dir, identity](
                            std::stop_token stop) mutable {
        // Progress lines go out as the worker's own status signal; its
        // receivers live on the main thread, so they arrive queued.
        CachedItems result
            = LoadCachedItems(*game_data, data_dir, identity, stop, [&worker](const QString &s) {
                  emit worker.StatusUpdate(ProgramState::Initializing, s);
              });
        if (stop.stop_requested()) {
            return;
        }
        QMetaObject::invokeMethod(
            &worker,
            [&worker, game_data = std::move(game_data), result = std::move(result)]() mutable {
                worker.Seed(std::move(game_data), std::move(result));
            },
            Qt::QueuedConnection);
    });
}
