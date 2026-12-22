// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <optional>

#include <QStringView>

namespace poe {

    // The two games. Nothing stores one (ruled in #492): the realm is the
    // coordinate, and whoever needs the game asks GameOfRealm with the realm
    // it holds, so a game and a realm cannot disagree.
    enum class Game { PathOfExile1, PathOfExile2 };

    // The game a realm is of: `poe2` is Path of Exile 2; `pc`, `sony` and
    // `xbox` are Path of Exile 1. A realm is spelled as the API spells it in
    // a request, in lower case.
    //
    // Any other text, the empty one included, is a realm this application
    // does not know, and the answer is empty: never one of the two games. So
    // nothing is chosen for a realm nobody has seen by taking it for a game
    // it may not be; a caller has to say what it does without one.
    std::optional<Game> GameOfRealm(QStringView realm);

    // What this application asks of a realm, and what it does with a realm's
    // items that depends on the realm.
    enum class RealmService {
        Characters,         // the character list, and a character
        Stashes,            // the stash list, and a stash or a child of one
        LeagueList,         // the list of leagues the login offers
        LegacyStashIndex,   // the website's stash index, which the forum shop reads
        PathOfBuildingCopy, // items Copy for Path of Building can write (#644)
    };

    // Whether `realm` is known to serve `service` (#642). The table is in
    // realm.cpp, and it is the one place that says so. A request that names
    // a realm is built only by a function of poe/poe_utils.h, and each asks
    // here first, so a request for something a realm is not known to serve
    // cannot be built.
    //
    // A realm serves what it has been seen to answer. What the documentation
    // says a realm serves, and nobody has asked, it does not serve as far as
    // this goes; nor what it was asked and answered with another realm's, as
    // the league list answers `poe2` (N57). The console realms are the one
    // exception, by ruling (2026-12-14, #695): nobody on the project can
    // observe `sony` or `xbox`, so each serves what `pc` serves, until a
    // console user's report says otherwise. An unknown realm serves nothing.
    bool RealmServes(QStringView realm, RealmService service);

} // namespace poe
