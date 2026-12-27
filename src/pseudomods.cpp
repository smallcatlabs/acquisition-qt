// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2025 Tom Holz

#include "pseudomods.h"

// The list began as the one poe.trade used. Its trade ids are those of the same
// text on the site, which writes no "+" before "#% total increased Physical
// Damage", and its mods and weights are those the site counts (T38, T42 to T45).

namespace {

    // The name of a total whose text on the site is a mod's name too: an
    // item's values are kept by name, and the total must not add to the mod's.
    QString Pseudo(const char *text)
    {
        return WithPseudo(text);
    }

} // namespace

QString WithPseudo(const QString &name)
{
    const auto word = QStringLiteral("pseudo ");
    return name.startsWith(word) ? name : word + name;
}

// clang-format off
const PseudoModMap &PseudoMods()
{
    static const PseudoModMap pseudo_mods = {
    {
        "+#% total to Cold Resistance",
        {"pseudo.pseudo_total_cold_resistance", {
            "+#% to Cold Resistance",
            "+#% to Fire and Cold Resistances",
            "+#% to Cold and Lightning Resistances",
            "+#% to Cold and Chaos Resistances",
            "+#% to all Elemental Resistances",
            "+#% to All Resistances"
        }}
    },
    {
        "+#% total to Fire Resistance",
        {"pseudo.pseudo_total_fire_resistance", {
            "+#% to Fire Resistance",
            "+#% to Fire and Cold Resistances",
            "+#% to Fire and Lightning Resistances",
            "+#% to Fire and Chaos Resistances",
            "+#% to all Elemental Resistances",
            "+#% to All Resistances"
        }}
    },
    {
        "+#% total to Lightning Resistance",
        {"pseudo.pseudo_total_lightning_resistance", {
            "+#% to Lightning Resistance",
            "+#% to Fire and Lightning Resistances",
            "+#% to Cold and Lightning Resistances",
            "+#% to Lightning and Chaos Resistances",
            "+#% to all Elemental Resistances",
            "+#% to All Resistances"
        }}
    },
    {
        "+#% total Elemental Resistance",
        {"pseudo.pseudo_total_elemental_resistance", {
            "+#% to Fire Resistance",
            "+#% to Cold Resistance",
            "+#% to Lightning Resistance",
            {"+#% to Fire and Cold Resistances", 2},
            {"+#% to Fire and Lightning Resistances", 2},
            {"+#% to Cold and Lightning Resistances", 2},
            "+#% to Fire and Chaos Resistances",
            "+#% to Cold and Chaos Resistances",
            "+#% to Lightning and Chaos Resistances",
            {"+#% to all Elemental Resistances", 3},
            {"+#% to All Resistances", 3}
        }}
    },
    {
        "+#% total to Chaos Resistance",
        {"pseudo.pseudo_total_chaos_resistance", {
            "+#% to Chaos Resistance",
            "+#% to Fire and Chaos Resistances",
            "+#% to Cold and Chaos Resistances",
            "+#% to Lightning and Chaos Resistances",
            "+#% to All Resistances"
        }}
    },
    {
        "+#% total Resistance",
        {"pseudo.pseudo_total_resistance", {
            "+#% to Fire Resistance",
            "+#% to Cold Resistance",
            "+#% to Lightning Resistance",
            "+#% to Chaos Resistance",
            {"+#% to Fire and Cold Resistances", 2},
            {"+#% to Fire and Lightning Resistances", 2},
            {"+#% to Cold and Lightning Resistances", 2},
            {"+#% to Fire and Chaos Resistances", 2},
            {"+#% to Cold and Chaos Resistances", 2},
            {"+#% to Lightning and Chaos Resistances", 2},
            {"+#% to all Elemental Resistances", 3},
            {"+#% to All Resistances", 4}
        }}
    },
    {
        "+# total to Strength",
        {"pseudo.pseudo_total_strength", {
            "+# to Strength",
            "+# to Strength and Dexterity",
            "+# to Strength and Intelligence",
            "+# to all Attributes"
        }}
    },
    {
        "+# total to Dexterity",
        {"pseudo.pseudo_total_dexterity", {
            "+# to Dexterity",
            "+# to Strength and Dexterity",
            "+# to Dexterity and Intelligence",
            "+# to all Attributes"
        }}
    },
    {
        "+# total to Intelligence",
        {"pseudo.pseudo_total_intelligence", {
            "+# to Intelligence",
            "+# to Strength and Intelligence",
            "+# to Dexterity and Intelligence",
            "+# to all Attributes"
        }}
    },
    {
        "+# total maximum Life",
        {"pseudo.pseudo_total_life", {
            "+# to maximum Life",
            {"+# to Strength", 0.5},
            {"+# to Strength and Dexterity", 0.5},
            {"+# to Strength and Intelligence", 0.5},
            {"+# to all Attributes", 0.5}
        }}
    },
    {
        "+# total maximum Mana",
        {"pseudo.pseudo_total_mana", {
            "+# to maximum Mana",
            {"+# to Intelligence", 0.5},
            {"+# to Strength and Intelligence", 0.5},
            {"+# to Dexterity and Intelligence", 0.5},
            {"+# to all Attributes", 0.5}
        }}
    },
    {
        "+# total maximum Energy Shield",
        {"pseudo.pseudo_total_energy_shield", {
            "+# to maximum Energy Shield"
        }}
    },
    {
        "#% total increased maximum Energy Shield",
        {"pseudo.pseudo_increased_energy_shield", {
            "#% increased maximum Energy Shield"
        }}
    },
    {
        "# Life Regenerated per Second",
        {"pseudo.pseudo_total_life_regen", {
            "Regenerate # Life per second"
        }}
    },
    {
        "#% of Life Regenerated per Second",
        {"pseudo.pseudo_percent_life_regen", {
            "Regenerate #% of Life per second"
        }}
    },
    {
        "+#% total Attack Speed",
        {"pseudo.pseudo_total_attack_speed", {
            "#% increased Attack Speed"
        }}
    },
    {
        "+#% total Cast Speed",
        {"pseudo.pseudo_total_cast_speed", {
            "#% increased Cast Speed"
        }}
    },
    {
        "+#% total increased Physical Damage",
        {"pseudo.pseudo_increased_physical_damage", {
            "#% increased Physical Damage",
            "#% increased Global Physical Damage"
        }}
    },
    {
        "+#% total Critical Strike Chance for Spells",
        {"pseudo.pseudo_critical_strike_chance_for_spells", {
            "#% increased Global Critical Strike Chance",
            "#% increased Spell Critical Strike Chance"
        }}
    },
    {
        "+#% Global Critical Strike Chance",
        {"pseudo.pseudo_global_critical_strike_chance", {
            "#% increased Global Critical Strike Chance"
        }}
    },
    {
        "+#% Global Critical Strike Multiplier",
        {"pseudo.pseudo_global_critical_strike_multiplier", {
            "+#% to Global Critical Strike Multiplier"
        }}
    },
    {
        "#% increased Fire Spell Damage",
        {"pseudo.pseudo_increased_fire_spell_damage", {
            "#% increased Fire Damage",
            "#% increased Elemental Damage",
            "#% increased Spell Damage"
        }}
    },
    {
        "#% increased Cold Spell Damage",
        {"pseudo.pseudo_increased_cold_spell_damage", {
            "#% increased Cold Damage",
            "#% increased Elemental Damage",
            "#% increased Spell Damage"
        }}
    },
    {
        "#% increased Lightning Spell Damage",
        {"pseudo.pseudo_increased_lightning_spell_damage", {
            "#% increased Lightning Damage",
            "#% increased Elemental Damage",
            "#% increased Spell Damage"
        }}
    },
    {
        "Adds # to # Elemental Damage to Attacks",
        {"pseudo.pseudo_adds_elemental_damage_to_attacks", {
            "Adds # to # Fire Damage",
            "Adds # to # Fire Damage to Attacks",
            "Adds # to # Fire Damage to Spells and Attacks",
            "Adds # to # Cold Damage",
            "Adds # to # Cold Damage to Attacks",
            "Adds # to # Cold Damage to Spells and Attacks",
            "Adds # to # Lightning Damage",
            "Adds # to # Lightning Damage to Attacks",
            "Adds # to # Lightning Damage to Spells and Attacks"
        }}
    },
    {
        "Adds # to # Damage to Attacks",
        {"pseudo.pseudo_adds_damage_to_attacks", {
            "Adds # to # Physical Damage",
            "Adds # to # Physical Damage to Attacks",
            "Adds # to # Fire Damage",
            "Adds # to # Fire Damage to Attacks",
            "Adds # to # Fire Damage to Spells and Attacks",
            "Adds # to # Cold Damage",
            "Adds # to # Cold Damage to Attacks",
            "Adds # to # Cold Damage to Spells and Attacks",
            "Adds # to # Lightning Damage",
            "Adds # to # Lightning Damage to Attacks",
            "Adds # to # Lightning Damage to Spells and Attacks",
            "Adds # to # Chaos Damage",
            "Adds # to # Chaos Damage to Attacks"
        }}
    },
    {
        Pseudo("#% increased Fire Damage"),
        {"pseudo.pseudo_increased_fire_damage", {
            "#% increased Fire Damage",
            "#% increased Elemental Damage"
        }}
    },
    {
        Pseudo("#% increased Cold Damage"),
        {"pseudo.pseudo_increased_cold_damage", {
            "#% increased Cold Damage",
            "#% increased Elemental Damage"
        }}
    },
    {
        Pseudo("#% increased Lightning Damage"),
        {"pseudo.pseudo_increased_lightning_damage", {
            "#% increased Lightning Damage",
            "#% increased Elemental Damage"
        }}
    },
    {
        Pseudo("#% increased Burning Damage"),
        {"pseudo.pseudo_increased_burning_damage", {
            "#% increased Burning Damage",
            "#% increased Fire Damage",
            "#% increased Elemental Damage"
        }}
    },
    {
        Pseudo("#% increased Fire Damage with Attack Skills"),
        {"pseudo.pseudo_increased_fire_damage_with_attack_skills", {
            "#% increased Fire Damage with Attack Skills",
            "#% increased Fire Damage",
            "#% increased Elemental Damage with Attack Skills",
            "#% increased Elemental Damage"
        }}
    },
    {
        Pseudo("#% increased Cold Damage with Attack Skills"),
        {"pseudo.pseudo_increased_cold_damage_with_attack_skills", {
            "#% increased Cold Damage with Attack Skills",
            "#% increased Cold Damage",
            "#% increased Elemental Damage with Attack Skills",
            "#% increased Elemental Damage"
        }}
    },
    {
        Pseudo("#% increased Lightning Damage with Attack Skills"),
        {"pseudo.pseudo_increased_lightning_damage_with_attack_skills", {
            "#% increased Lightning Damage with Attack Skills",
            "#% increased Lightning Damage",
            "#% increased Elemental Damage with Attack Skills",
            "#% increased Elemental Damage"
        }}
    },
    {
        Pseudo("#% increased Elemental Damage with Attack Skills"),
        {"pseudo.pseudo_increased_elemental_damage_with_attack_skills", {
            "#% increased Elemental Damage with Attack Skills",
            "#% increased Elemental Damage"
        }}
    },
    {
        Pseudo("Adds # to # Physical Damage to Attacks"),
        {"pseudo.pseudo_adds_physical_damage_to_attacks", {
            "Adds # to # Physical Damage",
            "Adds # to # Physical Damage to Attacks"
        }}
    },
    {
        Pseudo("Adds # to # Fire Damage to Attacks"),
        {"pseudo.pseudo_adds_fire_damage_to_attacks", {
            "Adds # to # Fire Damage",
            "Adds # to # Fire Damage to Attacks",
            "Adds # to # Fire Damage to Spells and Attacks"
        }}
    },
    {
        Pseudo("Adds # to # Cold Damage to Attacks"),
        {"pseudo.pseudo_adds_cold_damage_to_attacks", {
            "Adds # to # Cold Damage",
            "Adds # to # Cold Damage to Attacks",
            "Adds # to # Cold Damage to Spells and Attacks"
        }}
    },
    {
        Pseudo("Adds # to # Lightning Damage to Attacks"),
        {"pseudo.pseudo_adds_lightning_damage_to_attacks", {
            "Adds # to # Lightning Damage",
            "Adds # to # Lightning Damage to Attacks",
            "Adds # to # Lightning Damage to Spells and Attacks"
        }}
    },
    {
        Pseudo("Adds # to # Chaos Damage to Attacks"),
        {"pseudo.pseudo_adds_chaos_damage_to_attacks", {
            "Adds # to # Chaos Damage",
            "Adds # to # Chaos Damage to Attacks"
        }}
    },
    {
        Pseudo("#% increased Rarity of Items found"),
        {"pseudo.pseudo_increased_rarity", {
            "#% increased Rarity of Items found",
            "+#% to Item Rarity"
        }}
    },
    {
        "+# total to Level of Socketed Gems",
        {"pseudo.pseudo_total_additional_gem_levels", {
            "+# to Level of Socketed Gems"
        }}
    },
    {
        "+# total to Level of Socketed Elemental Gems",
        {"pseudo.pseudo_total_additional_elemental_gem_levels", {
            "+# to Level of Socketed Elemental Gems",
            "+# to Level of Socketed Gems"
        }}
    },
    {
        "+# total to Level of Socketed Fire Gems",
        {"pseudo.pseudo_total_additional_fire_gem_levels", {
            "+# to Level of Socketed Fire Gems",
            "+# to Level of Socketed Elemental Gems",
            "+# to Level of Socketed Gems"
        }}
    },
    {
        "+# total to Level of Socketed Cold Gems",
        {"pseudo.pseudo_total_additional_cold_gem_levels", {
            "+# to Level of Socketed Cold Gems",
            "+# to Level of Socketed Elemental Gems",
            "+# to Level of Socketed Gems"
        }}
    },
    {
        "+# total to Level of Socketed Lightning Gems",
        {"pseudo.pseudo_total_additional_lightning_gem_levels", {
            "+# to Level of Socketed Lightning Gems",
            "+# to Level of Socketed Elemental Gems",
            "+# to Level of Socketed Gems"
        }}
    },
    {
        "+# total to Level of Socketed Chaos Gems",
        {"pseudo.pseudo_total_additional_chaos_gem_levels", {
            "+# to Level of Socketed Chaos Gems",
            "+# to Level of Socketed Gems"
        }}
    },
    {
        "+# total to Level of Socketed Spell Gems",
        {"pseudo.pseudo_total_additional_spell_gem_levels", {
            "+# to Level of Socketed Spell Gems",
            "+# to Level of Socketed Gems"
        }}
    },
    {
        "+# total to Level of Socketed Projectile Gems",
        {"pseudo.pseudo_total_additional_projectile_gem_levels", {
            "+# to Level of Socketed Projectile Gems",
            "+# to Level of Socketed Gems"
        }}
    },
    {
        "+# total to Level of Socketed Bow Gems",
        {"pseudo.pseudo_total_additional_bow_gem_levels", {
            "+# to Level of Socketed Bow Gems",
            "+# to Level of Socketed Gems"
        }}
    },
    {
        "+# total to Level of Socketed Melee Gems",
        {"pseudo.pseudo_total_additional_melee_gem_levels", {
            "+# to Level of Socketed Melee Gems",
            "+# to Level of Socketed Gems"
        }}
    },
    {
        "+# total to Level of Socketed Minion Gems",
        {"pseudo.pseudo_total_additional_minion_gem_levels", {
            "+# to Level of Socketed Minion Gems",
            "+# to Level of Socketed Gems"
        }}
    },
    {
        "+# total to Level of Socketed Strength Gems",
        {"pseudo.pseudo_total_additional_strength_gem_levels", {
            "+# to Level of Socketed Strength Gems",
            "+# to Level of Socketed Gems"
        }}
    },
    {
        "+# total to Level of Socketed Dexterity Gems",
        {"pseudo.pseudo_total_additional_dexterity_gem_levels", {
            "+# to Level of Socketed Dexterity Gems",
            "+# to Level of Socketed Gems"
        }}
    },
    {
        "+# total to Level of Socketed Intelligence Gems",
        {"pseudo.pseudo_total_additional_intelligence_gem_levels", {
            "+# to Level of Socketed Intelligence Gems",
            "+# to Level of Socketed Gems"
        }}
    },
    {
        "+# total to Level of Socketed Aura Gems",
        {"pseudo.pseudo_total_additional_aura_gem_levels", {
            "+# to Level of Socketed Aura Gems",
            "+# to Level of Socketed Gems"
        }}
    },
    {
        "+# total to Level of Socketed Movement Gems",
        {"pseudo.pseudo_total_additional_movement_gem_levels", {
            "+# to Level of Socketed Movement Gems",
            "+# to Level of Socketed Gems"
        }}
    },
    {
        "+# total to Level of Socketed Curse Gems",
        {"pseudo.pseudo_total_additional_curse_gem_levels", {
            "+# to Level of Socketed Curse Gems",
            "+# to Level of Socketed Gems"
        }}
    },
    {
        "+# total to Level of Socketed Vaal Gems",
        {"pseudo.pseudo_total_additional_vaal_gem_levels", {
            "+# to Level of Socketed Vaal Gems",
            "+# to Level of Socketed Gems"
        }}
    },
    {
        "+# total to Level of Socketed Support Gems",
        {"pseudo.pseudo_total_additional_support_gem_levels", {
            "+# to Level of Socketed Support Gems",
            "+# to Level of Socketed Gems"
        }}
    },
    {
        "+# total to Level of Socketed Skill Gems",
        {"pseudo.pseudo_total_additional_skill_gem_levels", {
            "+# to Level of Socketed Skill Gems",
            "+# to Level of Socketed Gems"
        }}
    },
    {
        "+# total to Level of Socketed Warcry Gems",
        {"pseudo.pseudo_total_additional_warcry_gem_levels", {
            "+# to Level of Socketed Warcry Gems",
            "+# to Level of Socketed Gems"
        }}
    },
    {
        "+# total to Level of Socketed Golem Gems",
        {"pseudo.pseudo_total_additional_golem_gem_levels", {
            "+# to Level of Socketed Golem Gems",
            "+# to Level of Socketed Gems"
        }}
    }
    };
    return pseudo_mods;
}
// clang-format on

const PseudoModLookup &PseudoModsBySummedMod()
{
    static const PseudoModLookup lookup = [] {
        PseudoModLookup by_mod;
        for (const auto &[name, pseudo_mod] : PseudoMods()) {
            for (const auto &summed : pseudo_mod.sums) {
                by_mod[summed.mod].emplace_back(name, summed.weight);
            }
        }
        return by_mod;
    }();
    return lookup;
}
