// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QString>
#include <QStringList>

#include <optional>

#include "gamedata.h"
#include "itemlegacy/itemlegacy.h"

// An item's implicit lines held against what the game data says its base has
// today (#838). Two kinds ask: a normal, magic or rare item is of the kind
// "Base implicit" by it, and a unique whose implicit is its base's own is an
// "Old variant" (#842).

// The implicits a base has today, with the class they were asked of.
struct BaseImplicits
{
    GameData::ItemClass item_class;
    // Each mod's text, as GameData::BaseImplicitsOf gives them.
    QStringList texts;
};

// What the item's base has today, where the item's implicit lines can be
// held against it. Nothing for an item without such a line; for a corrupted
// or a synthesised item or one with an eldritch implicit, whose lines may not
// be the base's; for what is not gear; and where the game data does not know
// the base.
std::optional<BaseImplicits> BaseImplicitsToday(const LegacySubject &subject);

// Whether a line, with its rolls as ranges, is one of these implicits, range
// and all: "(7-10)% increased Cast Speed" of a Moonstone Ring.
bool IsImplicitOf(const BaseImplicits &base, const QString &line);

// Why the item has an implicit its base does not have today, or has it at a
// value outside today's range; nothing where every line is one the base can
// have.
std::optional<QString> OldBaseImplicit(const LegacySubject &subject, const BaseImplicits &base);
