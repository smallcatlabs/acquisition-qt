// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "itemlegacy/rules.h"

#include "poe/types/item.h"

// An incubator is applied to an item and drops its reward after enough
// kills. Since 3.29 no incubator can be obtained; those that existed, and
// the items they were on, were left as they were. The game sends what the
// item is incubating, and nothing once the reward has dropped.
std::optional<QString> IncubatedLegacy(const LegacySubject &subject)
{
    if (!subject.reply.incubatedItem) {
        return std::nullopt;
    }
    return QStringLiteral("is incubating \"%1\"").arg(subject.reply.incubatedItem->name);
}
