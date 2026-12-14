// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "poe/realm.h"

#include <array>

namespace {

    // Every realm this application knows: the game it is of, and what can
    // be asked of it (#642).
    //
    // A realm serves what it has been seen to answer, and each yes below
    // names the observation, a claim of docs/design/network-ground-truth.md:
    //
    //   realm | characters | stashes | league list | legacy stash index
    //   ------+------------+---------+-------------+-------------------
    //   pc    | N23, N40   | N23     | yes (a)     | N21, N23
    //   sony  | yes (a)    | yes (a) | yes (a)     | yes (a)
    //   xbox  | yes (a)    | yes (a) | yes (a)     | yes (a)
    //   poe2  | N41, N42   | no (b)  | no (b)      | no (b)
    //
    // (a) No claim records it. The ledger's captures are of `pc` and of
    //     `poe2`, and none is of the login's league list. These cells say
    //     what every release has asked of these realms, and stay as they
    //     were so that nothing changes for a session that can exist today:
    //     the rule that a realm is asked only for what it was seen to
    //     answer was made for `poe2` (#492).
    // (b) Nobody has asked. The documentation says `poe2` has stashes and
    //     an account league list, which is no observation; when one is
    //     made and recorded, its cell changes here, with the claim.
    struct KnownRealm
    {
        QStringView realm;
        poe::Game game;
        bool characters;
        bool stashes;
        bool league_list;
        bool legacy_stash_index;
    };

    // clang-format off
    constexpr std::array kKnownRealms{
        KnownRealm{u"pc",   poe::Game::PathOfExile1, true, true,  true,  true},
        KnownRealm{u"sony", poe::Game::PathOfExile1, true, true,  true,  true},
        KnownRealm{u"xbox", poe::Game::PathOfExile1, true, true,  true,  true},
        KnownRealm{u"poe2", poe::Game::PathOfExile2, true, false, false, false},
    };
    // clang-format on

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
    }
    return false;
}
