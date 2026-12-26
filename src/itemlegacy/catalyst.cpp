// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "itemlegacy/catalyst.h"

#include <QString>

#include <tuple>

#include "poe/types/item.h"

double CatalystQuality(const poe::Item &reply)
{
    if (!reply.properties) {
        return 0;
    }
    for (const poe::ItemProperty &property : *reply.properties) {
        if (property.name.startsWith(QStringLiteral("Quality (")) && !property.values.empty()) {
            QString value = std::get<0>(property.values.front());
            return value.remove(u'+').remove(u'%').toDouble();
        }
    }
    return 0;
}
