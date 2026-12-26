#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Tom Holz
"""Tests of tools/legacy_dataset/check_retired_mods.py (#846). ctest runs
them as `legacy_retired_mods`:

    python3 -I tools/legacy_dataset/test_check_retired_mods.py

The game data here is written in RePoE's shape and cut to what a test reads:
a dagger and a rune dagger, and the ways a line still comes onto one. No
export is read: the check of the entries the application carries is run by
hand for each release, against the export of the day (README.md).
"""

import json
import pathlib
import sys
import unittest

HERE = pathlib.Path(__file__).resolve().parent

# With -I Python does not look for modules where the script is.
sys.dont_write_bytecode = True
sys.path.append(str(HERE))
import check_retired_mods as tool  # noqa: E402

ITEM_CLASSES = {
    "Dagger": {"name": "Daggers", "influence_tags": ["dagger_shaper", None]},
    "Rune Dagger": {"name": "Rune Daggers", "influence_tags": ["rune_dagger_shaper"]},
    "Microtransaction": {"name": None},
}

BASE_ITEMS = {
    "Metadata/Items/Weapons/OneHandWeapons/Daggers/Dagger1": {
        "name": "Glass Shank",
        "item_class": "Dagger",
        "domain": "item",
        "release_state": "released",
        "tags": ["attack_dagger", "dagger", "weapon", "default"],
        "implicits": ["CriticalStrikeChanceImplicitDagger1"],
    },
    "Metadata/Items/Weapons/OneHandWeapons/Daggers/Dagger2": {
        "name": "Carving Knife",
        "item_class": "Rune Dagger",
        "domain": "item",
        "release_state": "released",
        "tags": ["rune_dagger", "dagger", "weapon", "default"],
        "implicits": [],
    },
    "Metadata/Items/Weapons/OneHandWeapons/Daggers/DaggerOld": {
        "name": "Unreleased Knife",
        "item_class": "Dagger",
        "domain": "item",
        "release_state": "unreleased",
        "tags": ["weapon_can_roll_all", "default"],
        "implicits": [],
    },
}


def mod(text, generation="suffix", domain="item", weights=()):
    return {
        "text": text,
        "generation_type": generation,
        "domain": domain,
        "spawn_weights": [{"tag": tag, "weight": weight} for tag, weight in weights],
    }


MODS = {
    # Retired: every weight is zero.
    "FireResist1": mod("+(6-11)% to Fire Resistance", weights=[("weapon", 0), ("default", 0)]),
    # The first tag an item has decides: no dagger, every other weapon.
    "SpellDamage1": mod(
        "(10-19)% increased Spell Damage",
        "prefix",
        weights=[("attack_dagger", 0), ("weapon", 1000), ("default", 0)],
    ),
    "SpellDamageEssence1": mod("(20-29)% increased Spell Damage", "prefix"),
    "SpellDamageCraft1": mod("(30-39)% increased Spell Damage", "prefix", "crafted"),
    "ColdResistShaper1": mod(
        "+(6-11)% to Cold Resistance", weights=[("dagger_shaper", 100), ("default", 0)]
    ),
    "CastSpeedDelve1": mod(
        "(5-7)% increased Cast Speed", domain="delve", weights=[("dagger", 100), ("default", 0)]
    ),
    "CastSpeedJewel1": mod(
        "(2-4)% increased Cast Speed", domain="jewel", weights=[("default", 100)]
    ),
    # Unveiled only from the item of one member of the Syndicate, and not on
    # a rune dagger.
    "DamageVeiledMember1": mod(
        "(20-23)% increased Damage",
        "prefix",
        "unveiled",
        weights=[("rune_dagger", 0), ("leo_veiled_prefix", 2000), ("default", 0)],
    ),
    "UnreleasedOnly1": mod(
        "+(1-2) to Level of Socketed Gems", weights=[("weapon_can_roll_all", 100), ("default", 0)]
    ),
    "ExplodeCorrupted1": mod(
        "Enemies you Kill have a (10-20)% chance to Explode",
        "corrupted",
        weights=[("rune_dagger", 100), ("default", 0)],
    ),
    "CriticalStrikeChanceImplicitDagger1": mod(
        "30% increased Global Critical Strike Chance", "unique"
    ),
    "TriggerEnchant1": mod("Trigger [WordOfBlades|Word of Blades] on Hit", "enchantment"),
    "Hybrid1": mod(
        "+(3-5) to maximum Life\n(1-2)% increased Light Radius",
        "prefix",
        weights=[("default", 100)],
    ),
}

ESSENCES = {
    "Metadata/Items/Currency/CurrencyEssenceWoe1": {
        "name": "Whispering Essence of Woe",
        "mods": {"Dagger": "SpellDamageEssence1"},
    }
}

BENCH = [
    {"actions": {"add_explicit_mod": "SpellDamageCraft1"}, "item_classes": ["Dagger"]},
    {"actions": {"change_socket_count": 2}, "item_classes": ["Dagger"]},
]


def entry(lines, item_classes, sections, **more):
    return {
        "name": "An entry",
        "lines": lines,
        "item_classes": item_classes,
        "sections": sections,
        "since": "3.26.0",
        "source": "https://e/1",
        **more,
    }


class Checking(unittest.TestCase):
    def setUp(self):
        self.game_data = tool.GameData(MODS, BASE_ITEMS, ITEM_CLASSES, ESSENCES, BENCH)

    def check(self, *arguments, **more):
        return tool.check([entry(*arguments, **more)], self.game_data)

    def test_a_line_no_mod_gives_the_class_today_has_no_source(self):
        self.assertEqual(
            self.check(["#% to Fire Resistance"], ["Daggers", "Rune Daggers"], ["explicit"]),
            ([], []),
        )

    def test_a_modifier_of_a_syndicate_member_is_a_source_where_its_weights_allow(self):
        problems, unreadable = self.check(
            ["#% increased Damage"], ["Daggers", "Rune Daggers"], ["explicit"]
        )
        self.assertEqual(unreadable, [])
        self.assertEqual(
            problems,
            [
                'An entry: "#% increased Damage" as explicit on Daggers: DamageVeiledMember1, '
                "a unveiled prefix that rolls on Glass Shank with leo_veiled_prefix"
            ],
        )

    def test_a_weight_on_a_base_of_the_class_is_a_source(self):
        problems, unreadable = self.check(
            ["# to maximum Life"], ["Daggers"], ["explicit", "fractured"]
        )
        self.assertEqual(unreadable, [])
        self.assertEqual(
            problems,
            [
                'An entry: "# to maximum Life" as explicit on Daggers: '
                "Hybrid1, a item prefix that rolls on Glass Shank",
                'An entry: "# to maximum Life" as fractured on Daggers: '
                "Hybrid1, a item prefix that rolls on Glass Shank",
            ],
        )

    def test_the_first_tag_an_item_has_decides_the_weight(self):
        problems, _ = self.check(["#% increased Spell Damage"], ["Rune Daggers"], ["explicit"])
        self.assertEqual(len(problems), 1)
        self.assertIn("SpellDamage1, a item prefix that rolls on Carving Knife", problems[0])

    def test_an_essence_and_the_bench_are_sources_each_in_its_section(self):
        problems, _ = self.check(
            ["#% increased Spell Damage"], ["Daggers"], ["explicit", "crafted"]
        )
        self.assertEqual(
            [problem.split(": ", 2)[2] for problem in problems],
            [
                "SpellDamageEssence1, from the Whispering Essence of Woe",
                "SpellDamageCraft1, a craft of the bench",
            ],
        )

    def test_an_influence_tag_of_the_class_counts(self):
        problems, _ = self.check(["#% to Cold Resistance"], ["Daggers"], ["explicit"])
        self.assertEqual(len(problems), 1)
        self.assertIn("rolls on Glass Shank with dagger_shaper", problems[0])
        self.assertEqual(self.check(["#% to Cold Resistance"], ["Rune Daggers"], ["explicit"])[0], [])

    def test_a_domain_that_says_how_a_mod_comes_is_asked_on_every_class(self):
        problems, _ = self.check(["#% increased Cast Speed"], ["Daggers"], ["explicit"])
        self.assertEqual(len(problems), 1)
        self.assertIn("CastSpeedDelve1, a delve suffix", problems[0])

    def test_a_base_item_that_was_never_released_gives_no_source(self):
        self.assertEqual(
            self.check(["# to Level of Socketed Gems"], ["Daggers"], ["explicit"]), ([], [])
        )

    def test_an_implicit_is_a_corruption_or_the_base_items_own(self):
        line = "Enemies you Kill have a #% chance to Explode"
        problems, _ = self.check([line], ["Daggers", "Rune Daggers"], ["implicit", "explicit"])
        self.assertEqual(len(problems), 1)
        self.assertIn("as implicit on Rune Daggers: ExplodeCorrupted1, a corrupted mod", problems[0])
        problems, _ = self.check(
            ["#% increased Global Critical Strike Chance"], ["Daggers"], ["implicit"]
        )
        self.assertEqual(len(problems), 1)
        self.assertIn("the implicit of Glass Shank", problems[0])

    def test_an_entry_for_synthesised_items_is_not_checked_for_sources(self):
        self.assertEqual(
            self.check(
                ["#% increased Global Critical Strike Chance"],
                ["Daggers"],
                ["implicit"],
                synthesised=True,
            ),
            ([], []),
        )

    def test_what_the_game_data_does_not_know_cannot_be_checked(self):
        _, unreadable = self.check(
            ["#% to Fire Resistence", "+5% to Fire Resistance"], ["Dagger"], ["explicit"]
        )
        self.assertEqual(
            unreadable,
            [
                "An entry: the game data has no item class Dagger",
                'An entry: no mod of the game data shows "#% to Fire Resistence"',
                'An entry: "+5% to Fire Resistance" is not written with # for numbers',
            ],
        )

    def test_a_mods_text_is_read_without_markup_and_by_every_run_of_its_lines(self):
        self.assertEqual(
            tool.keys_of("Trigger [WordOfBlades|Word of Blades] on [Hit]"),
            {"Trigger Word of Blades on Hit"},
        )
        self.assertEqual(
            tool.keys_of("+(3-5) to maximum Life\n(1-2)% increased Light Radius"),
            {
                "# to maximum Life",
                "#% increased Light Radius",
                "# to maximum Life #% increased Light Radius",
            },
        )

    def test_the_entries_the_application_carries_are_written_so_they_can_be_checked(self):
        for one in json.loads(tool.CURATED.read_text(encoding="utf-8")).get("retired_mods", []):
            for line in one["lines"]:
                self.assertEqual(line, tool.key_of(line), one["name"])


if __name__ == "__main__":
    unittest.main()
