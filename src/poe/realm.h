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

} // namespace poe
