// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "poe/realm.h"

#include <array>

namespace {

    struct KnownRealm
    {
        QStringView realm;
        poe::Game game;
    };

    // Every realm this application knows, and the game each is of.
    constexpr std::array kKnownRealms{
        KnownRealm{u"pc", poe::Game::PathOfExile1},
        KnownRealm{u"sony", poe::Game::PathOfExile1},
        KnownRealm{u"xbox", poe::Game::PathOfExile1},
        KnownRealm{u"poe2", poe::Game::PathOfExile2},
    };

} // namespace

std::optional<poe::Game> poe::GameOfRealm(QStringView realm)
{
    for (const KnownRealm &known : kKnownRealms) {
        if (known.realm == realm) {
            return known.game;
        }
    }
    return std::nullopt;
}
