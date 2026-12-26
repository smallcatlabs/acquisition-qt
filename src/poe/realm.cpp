// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "poe/realm.h"

#include <array>

namespace {

    // Every realm this application knows: the game it is of, and what can
    // be asked of it (#642).
    //
    // A realm serves what it has been seen to answer, and each yes below
    // names the observation, a claim of docs/design/network-ground-truth.md.
    // The console realms have none of their own and follow `pc` (a):
    //
    //   realm | characters    | stashes | league list | legacy stash index
    //   ------+---------------+---------+-------------+-------------------
    //   pc    | N23, N40      | N23     | N56         | N21, N23
    //   sony  | follows pc (a)
    //   xbox  | follows pc (a)
    //   poe2  | N41, N42, N48 | no (b)  | no (c)      | no (b)
    //
    // (a) Ruled 2026-12-14 (#695): `sony` and `xbox` are asked what `pc` is
    //     asked. Neither has been observed, and nobody on the project has
    //     the hardware to observe one. A console user's report can overturn
    //     the rule; until one does, each of their rows is pc's under another
    //     name (FollowsPc), so it cannot come to differ from pc's unnoticed.
    // (b) Nobody has asked. The documentation heads its stash endpoints
    //     "(PoE1 only)" (read 2026-12-26) and does not cover the website's
    //     stash index. Neither is an observation; when one is made and
    //     recorded, its cell changes here, with the claim (#893).
    // (c) Asked, and not served (N57): the list answers `realm=poe2` with
    //     success and pc's leagues, every entry saying `pc`, so a login
    //     that asked would offer Path of Exile 1 leagues. The account
    //     league list the documentation gives `poe2` is another request,
    //     which was not found (N61) and the application does not make.
    struct KnownRealm
    {
        QStringView realm;
        poe::Game game;
        bool characters;
        bool stashes;
        bool league_list;
        bool legacy_stash_index;
        // No request, so no observation: off for `poe2` by ruling
        // (2026-12-22, #644).
        bool path_of_building_copy;
    };

    // The two rows that stand on observations.
    // clang-format off
    constexpr KnownRealm kPc  {u"pc",   poe::Game::PathOfExile1, true, true,  true,  true,  true};
    constexpr KnownRealm kPoe2{u"poe2", poe::Game::PathOfExile2, true, false, false, false, false};
    // clang-format on

    // The row of a console realm: pc's, cell for cell, under its own name (a).
    constexpr KnownRealm FollowsPc(QStringView realm)
    {
        KnownRealm row = kPc;
        row.realm = realm;
        return row;
    }

    constexpr std::array kKnownRealms{kPc, FollowsPc(u"sony"), FollowsPc(u"xbox"), kPoe2};

    const KnownRealm *Find(QStringView realm)
    {
        for (const KnownRealm &known : kKnownRealms) {
            if (known.realm == realm) {
                return &known;
            }
        }
        return nullptr;
    }

} // namespace

std::optional<poe::Game> poe::GameOfRealm(QStringView realm)
{
    const KnownRealm *known = Find(realm);
    if (!known) {
        return std::nullopt;
    }
    return known->game;
}

bool poe::RealmServes(QStringView realm, RealmService service)
{
    const KnownRealm *known = Find(realm);
    if (!known) {
        return false;
    }
    switch (service) {
    case RealmService::Characters:
        return known->characters;
    case RealmService::Stashes:
        return known->stashes;
    case RealmService::LeagueList:
        return known->league_list;
    case RealmService::LegacyStashIndex:
        return known->legacy_stash_index;
    case RealmService::PathOfBuildingCopy:
        return known->path_of_building_copy;
    }
    return false;
}
