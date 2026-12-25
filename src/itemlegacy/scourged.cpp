// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "itemlegacy/rules.h"

#include "poe/types/item.h"

// An item was scourged in the Scourge league (3.16), which did not stay in
// the game. The game says so twice: with the item's scourge tier, and with
// the mods the scourging gave it. Either is enough; a map has the tier and
// can have no such mod.
std::optional<QString> ScourgedLegacy(const LegacySubject &subject)
{
    if (subject.reply.scourged) {
        return QStringLiteral("is scourged (tier %1)").arg(subject.reply.scourged->tier);
    }
    if (subject.reply.scourgeMods && !subject.reply.scourgeMods->empty()) {
        return QStringLiteral("has a scourge mod");
    }
    return std::nullopt;
}
