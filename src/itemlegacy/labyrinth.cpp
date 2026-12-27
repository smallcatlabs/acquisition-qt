// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "itemlegacy/rules.h"

#include <QStringList>

#include "gamedata.h"
#include "item.h"

// The Divine Font at the end of the Labyrinth enchanted a helmet, gloves,
// boots or a belt until 3.23, when it became a device for gems: nothing has
// given one of its enchantments since. The game sends an enchantment as a
// line among the item's enchantMods, where an anointment, a cluster jewel's
// passives and a flask's orb enchantment are sent too, so the line has to be
// one the game data files as the Labyrinth's (GameData::EnchantmentSourceOf)
// and the item one of the four the font took. Without game data, or on a
// base it does not know, the rule says nothing.
std::optional<QString> LabyrinthEnchantmentLegacy(const LegacySubject &subject)
{
    static const QStringList categories{"helmets", "gloves", "boots", "belts"};
    if (!categories.contains(subject.item.category())) {
        return std::nullopt;
    }
    for (const QString &line : subject.item.text_mods(ModSection::Enchant)) {
        if (subject.game_data.EnchantmentSourceOf(line) == EnchantmentSource::Labyrinth) {
            return QStringLiteral("has the Labyrinth enchantment \"%1\"").arg(line.simplified());
        }
    }
    return std::nullopt;
}
