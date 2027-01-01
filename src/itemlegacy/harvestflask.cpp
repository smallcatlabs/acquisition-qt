// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "itemlegacy/rules.h"

#include "gamedata.h"
#include "item.h"

// The Horticrafting Bench gave a flask one of four enchantments, each of
// which loses a little of its value every time the flask is used, until
// 3.28 took those crafts away and left the flasks that had one. An
// Instilling or an Enkindling Orb enchants a flask still, so the line has to
// be one of the bench's four (GameData::enchantmentSourceOf) and the item a
// flask. Without game data, or on a base it does not know, the rule says
// nothing.
std::optional<QString> harvestFlaskEnchantmentLegacy(const LegacySubject &subject)
{
    if (!subject.item.category().endsWith(QLatin1StringView{"flasks"})) {
        return std::nullopt;
    }
    for (const QString &line : subject.item.textMods(ModSection::Enchant)) {
        if (subject.game_data.enchantmentSourceOf(line) == EnchantmentSource::HarvestFlask) {
            return QStringLiteral("has the Harvest enchantment \"%1\"").arg(line.simplified());
        }
    }
    return std::nullopt;
}
