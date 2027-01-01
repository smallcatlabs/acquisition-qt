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
#include "poe/types/character.h"
#include "poe/types/stashtab.h"
#include "refreshworker.h"
#include "util/programstate.h"
#include "util/spdlog_qt.h" // IWYU pragma: keep

namespace {

    // The children of a unique or map stash are not tabs of their own: their
    // items display under the parent.
    bool isSpecialChild(const poe::StashTab &stash)
    {
        return stash.parent && ((stash.type == "UniqueStash") || (stash.type == "MapStash"));
    }

} // namespace

bool discardFolderItems(const poe::StashTab &stash)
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

CachedItems loadCachedItems(const GameData &game_data,
                            const QDir &data_dir,
                            const SessionIdentity &identity,
                            std::stop_token stop,
                            const CacheLoadProgress &progress)
{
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
    // that opened it. It is read-only (UserStoreReader).
    // A failed read is not an empty cache (#295).
    const auto unreadable = [](const QString &error) {
        spdlog::error("LoadCachedItems: could not read the cached items: {}", error);
        return CachedItems{.status = CachedItems::Status::Unreadable};
    };
    // The session opened the store before it began, so this second
    // connection failing is a read of that store failing.
    const auto opened = UserStoreReader::open(data_dir, identity.account());
    if (!opened) {
        return unreadable(opened.error().message());
    }
    UserStoreReader &userstore = **opened;
    CachedItems result{.status = CachedItems::Status::Complete};

    const QString &realm = identity.realm();
    const QString &league = identity.league();
    const auto stash_list = userstore.stashes().getStashList(realm, league);
    if (!stash_list) {
        return unreadable(stash_list.error());
    }
    const auto character_list = userstore.characters().getCharacterList(realm, league);
    if (!character_list) {
        return unreadable(character_list.error());
    }
    // When each stored reply was fetched: an item two of them hold is kept
    // where the later one has it (M2 D6 as amended, #653).
    const auto stash_times = userstore.stashes().getFetchTimes(realm, league);
    if (!stash_times) {
        return unreadable(stash_times.error());
    }
    const auto character_times = userstore.characters().getFetchTimes(realm);
    if (!character_times) {
        return unreadable(character_times.error());
    }
    const auto &stashes = *stash_list;
    const auto &characters = *character_list;

    result.tabs.reserve(stashes.size() + characters.size());
    for (const auto &stash : stashes) {
        if (!isSpecialChild(stash)) {
            result.tabs.push_back(ItemLocation(stash, realm));
        }
    }
    for (const auto &character : characters) {
        result.tabs.push_back(ItemLocation(character, realm));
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
        if (!isSpecialChild(*stash)) {
            location = ItemLocation{*stash, realm};
        } else {
            // A special child's items display under its parent's location.
            for (const auto &tab : result.tabs) {
                if (tab.id() == stash->parent) {
                    location = tab;
                    break;
                }
            }
            if (!location.isValid()) {
                spdlog::error("LoadCachedItems: could not find stash parent");
                continue;
            }
            // The items display under the parent, but they were fetched from
            // (and are keyed for replacement by) this child stash.
            location.setFetchId(stash->id);
        }
        if (!stash->items || discardFolderItems(*stash)) {
            continue;
        }
        spdlog::debug("LoadCachedItems: loading {} items from stash # {}: {} ({})",
                      stash->items->size(),
                      stash->index.value_or(-1),
                      stash->id,
                      stash->name);
        result.items.reserve(result.items.size() + stash->items->size());
        appendWireItems(game_data, *stash, location, result.items);
        if (const auto fetched = stash_times->find(stash->id); fetched != stash_times->end()) {
            result.fetched_at.emplace(FetchSourceKey::forLocation(location), fetched->second);
        }
    }

    for (size_t i = 0; i < characters.size(); ++i) {
        if (stop.stop_requested()) {
            return CachedItems{.status = CachedItems::Status::Stopped};
        }
        if (delay_ms > 0) {
            QThread::msleep(delay_ms);
        }
        const QString &name = characters[i].name;
        const auto read = userstore.characters().getCharacter(characters[i].id);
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
        // The place is the one the list entry made, as in a refresh, where
        // a character is fetched for the place its list entry gave it: what
        // the list says of the character (#985) is not read again from the
        // character's own reply, which was fetched at another moment.
        const ItemLocation location(characters[i], realm);
        if (const auto fetched = character_times->find(character->id);
            fetched != character_times->end()) {
            result.fetched_at.emplace(FetchSourceKey::forLocation(location), fetched->second);
        }
        appendWireItems(game_data,
                        *character,
                        location,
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

std::jthread startCacheLoad(RefreshWorker &worker,
                            std::shared_ptr<const GameData> game_data,
                            const QDir &data_dir,
                            const SessionIdentity &identity)
{
    return std::jthread([&worker, game_data = std::move(game_data), data_dir, identity](
                            std::stop_token stop) mutable {
        // Progress lines go out as the worker's own status signal; its
        // receivers live on the main thread, so they arrive queued.
        CachedItems result
            = loadCachedItems(*game_data, data_dir, identity, stop, [&worker](const QString &s) {
                  emit worker.statusUpdate(ProgramState::Initializing, s);
              });
        if (stop.stop_requested()) {
            return;
        }
        QMetaObject::invokeMethod(
            &worker,
            [&worker, game_data = std::move(game_data), result = std::move(result)]() mutable {
                worker.seed(std::move(game_data), std::move(result));
            },
            Qt::QueuedConnection);
    });
}
