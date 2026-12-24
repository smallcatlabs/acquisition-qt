// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "itemlegacy/rules.h"

#include "poe/types/item.h"

// A crucible tree was forged onto a weapon or a shield in the Crucible
// league (3.21), which did not stay in the game: no tree has been made
// since. The tree is enough, whether or not a node of it is allocated.
std::optional<QString> CrucibleLegacy(const LegacySubject &subject)
{
    if (!subject.reply.crucible) {
        return std::nullopt;
    }
    return QStringLiteral("has a crucible passive skill tree");
}
