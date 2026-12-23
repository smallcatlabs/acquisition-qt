// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2025 Tom Holz

#include "pseudomods.h"

// Key: a pseudo-mod; value: the mods whose values it sums. A mod listed n
// times is counted n times (an all-elemental line counts three times toward
// the total elemental resistance). Lines of every section of an item feed the
// sums. The list follows the one poe.trade used.

// clang-format off
const PseudoModMap PseudoModManager::SUMMING_MODS = {
    {
        "+#% total to Cold Resistance",
        {
            "+#% to Cold Resistance",
            "+#% to Fire and Cold Resistances",
            "+#% to Cold and Lightning Resistances",
            "+#% to Cold and Chaos Resistances",
            "+#% to all Elemental Resistances"
        }
    },
    {
        "+#% total to Fire Resistance",
        {
            "+#% to Fire Resistance",
            "+#% to Fire and Cold Resistances",
            "+#% to Fire and Lightning Resistances",
            "+#% to Fire and Chaos Resistances",
            "+#% to all Elemental Resistances"
        }
    },
    {
        "+#% total to Lightning Resistance",
        {
            "+#% to Lightning Resistance",
            "+#% to Fire and Lightning Resistances",
            "+#% to Cold and Lightning Resistances",
            "+#% to Lightning and Chaos Resistances",
            "+#% to all Elemental Resistances"
        }
    },
    {
        "+#% total Elemental Resistance",
        {
            // "+#% total to Fire Resistance":
            "+#% to Fire Resistance",
            "+#% to Fire and Cold Resistances",
            "+#% to Fire and Lightning Resistances",
            "+#% to Fire and Chaos Resistances",
            "+#% to all Elemental Resistances",
            // "+#% total to Cold Resistance":
            "+#% to Cold Resistance",
            "+#% to Fire and Cold Resistances",
            "+#% to Cold and Lightning Resistances",
            "+#% to Cold and Chaos Resistances",
            "+#% to all Elemental Resistances",
            // "+#% total to Lightning Resistance":
            "+#% to Lightning Resistance",
            "+#% to Fire and Lightning Resistances",
            "+#% to Cold and Lightning Resistances",
            "+#% to Lightning and Chaos Resistances",
            "+#% to all Elemental Resistances"
        }
    },
    {
        "+#% total to Chaos Resistance",
        {
            "+#% to Chaos Resistance",
            "+#% to Fire and Chaos Resistances",
            "+#% to Cold and Chaos Resistances",
            "+#% to Lightning and Chaos Resistances"
        }
    },
    {
        "+#% total Resistance",
        {
            // "+#% total to Fire Resistance":
            "+#% to Fire Resistance",
            "+#% to Fire and Cold Resistances",
            "+#% to Fire and Lightning Resistances",
            "+#% to Fire and Chaos Resistances",
            "+#% to all Elemental Resistances",
            // "+#% total to Cold Resistance":
            "+#% to Cold Resistance",
            "+#% to Fire and Cold Resistances",
            "+#% to Cold and Lightning Resistances",
            "+#% to Cold and Chaos Resistances",
            "+#% to all Elemental Resistances",
            // "+#% total to Lightning Resistance":
            "+#% to Lightning Resistance",
            "+#% to Fire and Lightning Resistances",
            "+#% to Cold and Lightning Resistances",
            "+#% to Lightning and Chaos Resistances",
            "+#% to all Elemental Resistances",
            //"+#% total to Chaos Resistance":
            "+#% to Chaos Resistance",
            "+#% to Fire and Chaos Resistances",
            "+#% to Cold and Chaos Resistances",
            "+#% to Lightning and Chaos Resistances"
        }
    },
    {
        "+# total to Strength",
        {
            "+# to Strength",
            "+# to Strength and Dexterity",
            "+# to Strength and Intelligence",
            "+# to all Attributes"
        }
    },
    {
        "+# total to Dexterity",
        {
            "+# to Dexterity",
            "+# to Strength and Dexterity",
            "+# to Dexterity and Intelligence",
            "+# to all Attributes"
        }
    },
    {
        "+# total to Intelligence",
        {
            "+# to Intelligence",
            "+# to Strength and Intelligence",
            "+# to Dexterity and Intelligence",
            "+# to all Attributes"
        }
    },
    {
        "+# total maximum Energy Shield",
        {
            "+# to maximum Energy Shield"
        }
    },
    {
        "+#% total Attack Speed",
        {
            "#% increased Attack Speed"
        }
    },
    {
        "+#% total Cast Speed",
        {
            "#% increased Cast Speed"
        }
    },
    {
        "+#% total increased Physical Damage",
        {
            "#% increased Physical Damage",
            "#% increased Global Physical Damage"
        }
    },
    {
        "+#% total Critical Strike Chance for Spells",
        {
            "#% increased Global Critical Strike Chance",
            "#% increased Spell Critical Strike Chance"
        }
    },
    {
        "+# total to Level of Socketed Gems",
        {
            "+# to Level of Socketed Gems"
        }
    },
    {
        "+# total to Level of Socketed Elemental Gems",
        {
            "+# to Level of Socketed Elemental Gems",
            "+# to Level of Socketed Gems"
        }
    },
    {
        "+# total to Level of Socketed Fire Gems",
        {
            "+# to Level of Socketed Fire Gems",
            "+# to Level of Socketed Elemental Gems",
            "+# to Level of Socketed Gems"
        }
    },
    {
        "+# total to Level of Socketed Cold Gems",
        {
            "+# to Level of Socketed Cold Gems",
            "+# to Level of Socketed Elemental Gems",
            "+# to Level of Socketed Gems"
        }
    },
    {
        "+# total to Level of Socketed Lightning Gems",
        {
            "+# to Level of Socketed Lightning Gems",
            "+# to Level of Socketed Elemental Gems",
            "+# to Level of Socketed Gems"
        }
    },
    {
        "+# total to Level of Socketed Chaos Gems",
        {
            "+# to Level of Socketed Chaos Gems",
            "+# to Level of Socketed Gems"
        }
    },
    {
        "+# total to Level of Socketed Spell Gems",
        {
            "+# to Level of Socketed Spell Gems",
            "+# to Level of Socketed Gems"
        }
    },
    {
        "+# total to Level of Socketed Projectile Gems",
        {
            "+# to Level of Socketed Projectile Gems",
            "+# to Level of Socketed Gems"
        }
    },
    {
        "+# total to Level of Socketed Bow Gems",
        {
            "+# to Level of Socketed Bow Gems",
            "+# to Level of Socketed Gems"
        }
    },
    {
        "+# total to Level of Socketed Melee Gems",
        {
            "+# to Level of Socketed Melee Gems",
            "+# to Level of Socketed Gems"
        }
    },
    {
        "+# total to Level of Socketed Minion Gems",
        {
            "+# to Level of Socketed Minion Gems",
            "+# to Level of Socketed Gems"
        }
    },
    {
        "+# total to Level of Socketed Strength Gems",
        {
            "+# to Level of Socketed Strength Gems",
            "+# to Level of Socketed Gems"
        }
    },
    {
        "+# total to Level of Socketed Dexterity Gems",
        {
            "+# to Level of Socketed Dexterity Gems",
            "+# to Level of Socketed Gems"
        }
    },
    {
        "+# total to Level of Socketed Intelligence Gems",
        {
            "+# to Level of Socketed Intelligence Gems",
            "+# to Level of Socketed Gems"
        }
    },
    {
        "+# total to Level of Socketed Aura Gems",
        {
            "+# to Level of Socketed Aura Gems",
            "+# to Level of Socketed Gems"
        }
        },
    {
        "+# total to Level of Socketed Movement Gems",
        {
            "+# to Level of Socketed Movement Gems",
            "+# to Level of Socketed Gems"
        }
    },
    {
        "+# total to Level of Socketed Curse Gems", {
            "+# to Level of Socketed Curse Gems",
            "+# to Level of Socketed Gems"
        }
    },
    {
        "+# total to Level of Socketed Vaal Gems",
        {
            "+# to Level of Socketed Vaal Gems",
            "+# to Level of Socketed Gems"
        }
    },
    {
        "+# total to Level of Socketed Support Gems",
        {
            "+# to Level of Socketed Support Gems",
            "+# to Level of Socketed Gems"
        }
    },
    {
        "+# total to Level of Socketed Skill Gems",
        {
            "+# to Level of Socketed Skill Gems",
            "+# to Level of Socketed Gems"
        }
    },
    {
        "+# total to Level of Socketed Warcry Gems",
        {
            "+# to Level of Socketed Warcry Gems",
            "+# to Level of Socketed Gems"
        }
    },
    {
        "+# total to Level of Socketed Golem Gems",
        {
            "+# to Level of Socketed Golem Gems",
            "+# to Level of Socketed Gems"
        }
    }
};
// clang-format on

PseudoModMap PseudoModManager::reverseMap(const PseudoModMap &map)
{
    PseudoModMap reverse_map;
    for (const auto &[pseudo_mod, real_mods] : map) {
        for (const auto &real_mod : real_mods) {
            reverse_map[real_mod].push_back(pseudo_mod);
        }
    }
    return reverse_map;
}

const PseudoModMap PseudoModManager::SUMMING_MODS_LOOKUP = PseudoModManager::reverseMap(
    PseudoModManager::SUMMING_MODS);
