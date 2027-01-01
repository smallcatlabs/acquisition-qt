// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2014 Ilya Zhuravlev

#pragma once

#include <QString>

namespace Util {
    QString md5(const QString &value);

    // A text of the game's with its markup read as the text: "Allocates
    // [additional_spectre278|Death Attunement]" is "Allocates Death
    // Attunement" (#391), and "You gain [Onslaught] for {0} seconds on Kill"
    // is "You gain Onslaught for {0} seconds on Kill" (#420). Mod lines,
    // property names and the stat translations carry it. "[DNT]", which
    // begins some names of the game data, is not markup and is kept.
    QString withoutMarkup(const QString &text);

    // A mod line of the game's with its tags read as the text they hold:
    // "<uniqueitem>{Staff}", a divination card's reward, is "Staff" (#859).
    // withoutMarkup leaves them, because it also reads game data, where
    // "{0}" is the place of a value.
    QString withoutTags(const QString &line);

} // namespace Util
