#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Tom Holz
"""Tests of tools/legacy_dataset/build_legacy_dataset.py (#840). ctest runs
them as `legacy_dataset`:

    python3 -I tools/legacy_dataset/test_build_legacy_dataset.py

The first is the one a release leans on: the file the application carries is
what the script writes from the inputs in data/legacy, byte for byte. The
others read items written here in Path of Building's shape: cuts of real
ones, and one put together to have its headers out of order.
"""

import json
import pathlib
import subprocess
import sys
import tempfile
import unittest

HERE = pathlib.Path(__file__).resolve().parent
TOOL = HERE / "build_legacy_dataset.py"

# With -I Python does not look for modules where the script is.
sys.dont_write_bytecode = True
sys.path.append(str(HERE))
import build_legacy_dataset as tool  # noqa: E402

RESISTANCES = {
    "name": "Resistances on weapons",
    "lines": ["#% to Fire Resistance"],
    "item_classes": ["Daggers", "Bows"],
    "sections": ["explicit", "crafted"],
    "since": "3.26.0",
    "source": "https://e/3",
}

QUANTITY = {
    "name": "Item Quantity on equipment",
    "lines": ["#% increased Quantity of Items found"],
    "item_classes": ["Rings"],
    "sections": ["implicit"],
    "synthesised": True,
    "since": "3.25.0",
    "source": "https://e/4",
}

BEREKS_GRIP = """\
Berek's Grip
Two-Stone Ring
League: Domination, Nemesis
Variant: Pre 2.6.0
Variant: Pre 3.8.0
Variant: Current
Implicits: 1
{tags:resistance}+(12-16)% to Cold and Lightning Resistances
{variant:1}{tags:elemental_damage}(10-15)% increased Cold Damage
{variant:2,3}{tags:elemental_damage}(25-30)% increased Cold Damage
{tags:resource}+(30-40) to maximum Life
"""

BLIGHTWELL = """\
Blightwell
{variant:1,2}Clutching Talisman
{variant:3}Shield Crab Talisman
Variant: Pre 3.16.0
Variant: Pre 3.29.0
Variant: Current
League: Talisman Hardcore
Talisman Tier: 2
Requires Level 28
Implicits: 1
{variant:1,2}{tags:defences}(15-25)% increased Global Defences
{tags:resistance}+(15-30)% to Fire Resistance
"""

EBERS_UNIFICATION = """\
Eber's Unification
Hubris Circlet
Version: Pre 3.5.0
Version: Current
Trigger Level 10 Void Gaze when you use a Skill
{version:1}(120-150)% increased Energy Shield
{version:2}(150-180)% increased Energy Shield
"""

# A `Source:` after the first mods, an influence, and a line that reads like
# a header and is a mod.
LATE_HEADERS = """\
Mark of the Elder
Steel Ring
Adds (3-4) to (10-14) Physical Damage to Attacks
Elder Item
Source: No longer obtainable
Requires Level 80
Implicits: 1
{tags:physical_damage}Adds (3-4) to (10-14) Physical Damage to Attacks
Left Ring slot: Cover Enemies in Ash for 5 seconds when you Ignite them
{crafted}{range:0.5}+(20-30) to Strength
"""


def lua(*items):
    return "-- Item data (c) Grinding Gear Games\n\nreturn {\n-- Ring\n[[\n" + "]],[[\n".join(
        items
    ) + "]],\n}\n"


class Parsing(unittest.TestCase):
    def one(self, text):
        return tool.parse_item(text, "test")

    def test_a_unique_has_its_forms_and_each_line_says_which_have_it(self):
        item = self.one(BEREKS_GRIP)
        self.assertEqual(item["name"], "Berek's Grip")
        self.assertEqual(item["bases"], [{"name": "Two-Stone Ring"}])
        self.assertEqual(item["leagues"], ["Domination", "Nemesis"])
        self.assertTrue(item["obtainable"])
        self.assertEqual(
            item["variants"],
            [
                {"name": "Pre 2.6.0", "retired_in": "2.6.0"},
                {"name": "Pre 3.8.0", "retired_in": "3.8.0"},
                {"name": "Current"},
            ],
        )
        self.assertEqual(
            item["implicits"], [{"text": "+(12-16)% to Cold and Lightning Resistances"}]
        )
        # Counted from 0, and Path of Building's own marks are gone.
        self.assertEqual(
            item["explicits"],
            [
                {"text": "(10-15)% increased Cold Damage", "variants": [0]},
                {"text": "(25-30)% increased Cold Damage", "variants": [1, 2]},
                {"text": "+(30-40) to maximum Life"},
            ],
        )

    def test_a_base_type_that_changed_is_one_for_each_of_its_variants(self):
        item = self.one(BLIGHTWELL)
        self.assertEqual(
            item["bases"],
            [
                {"name": "Clutching Talisman", "variants": [0, 1]},
                {"name": "Shield Crab Talisman", "variants": [2]},
            ],
        )
        self.assertEqual(
            item["implicits"],
            [{"text": "(15-25)% increased Global Defences", "variants": [0, 1]}],
        )
        self.assertEqual(item["explicits"], [{"text": "+(15-30)% to Fire Resistance"}])

    def test_versions_are_kept_apart_from_variants(self):
        item = self.one(EBERS_UNIFICATION)
        self.assertNotIn("variants", item)
        self.assertEqual(
            item["versions"], [{"name": "Pre 3.5.0", "retired_in": "3.5.0"}, {"name": "Current"}]
        )
        self.assertEqual(item["implicits"], [])
        self.assertEqual(
            item["explicits"][1], {"text": "(120-150)% increased Energy Shield", "versions": [0]}
        )

    def test_headers_stand_anywhere_and_the_implicits_follow_their_count(self):
        item = self.one(LATE_HEADERS)
        self.assertFalse(item["obtainable"])
        self.assertEqual(
            item["implicits"], [{"text": "Adds (3-4) to (10-14) Physical Damage to Attacks"}]
        )
        self.assertEqual(
            item["explicits"],
            [
                {"text": "Adds (3-4) to (10-14) Physical Damage to Attacks"},
                {"text": "Left Ring slot: Cover Enemies in Ash for 5 seconds when you Ignite them"},
                {"text": "+(20-30) to Strength", "flags": ["crafted"]},
            ],
        )

    def test_a_form_named_in_other_words_says_what_its_name_does(self):
        self.assertEqual(
            tool.form("Skill Reservation (Pre 3.16.0)"),
            {"name": "Skill Reservation (Pre 3.16.0)", "retired_in": "3.16.0"},
        )
        self.assertEqual(tool.form("3.19.0"), {"name": "3.19.0", "as_of": "3.19.0"})
        self.assertEqual(tool.form("Fire"), {"name": "Fire"})

    def test_a_mark_the_script_does_not_know_stops_it(self):
        with self.assertRaisesRegex(tool.Unreadable, r"\{mystery:1\}"):
            self.one(BEREKS_GRIP + "{mystery:1}+1 to Level of all Skill Gems\n")

    def test_a_line_for_an_undeclared_variant_alone_stops_it(self):
        with self.assertRaisesRegex(tool.Unreadable, "no declared one"):
            self.one(BEREKS_GRIP + "{variant:4}+1 to Level of all Skill Gems\n")

    def test_a_line_also_for_an_undeclared_variant_keeps_the_declared_ones(self):
        item = self.one(BEREKS_GRIP + "{variant:3,4}+1 to Level of all Skill Gems\n")
        self.assertEqual(
            item["explicits"][-1], {"text": "+1 to Level of all Skill Gems", "variants": [2]}
        )

    def test_a_file_gives_its_items_in_order(self):
        items = tool.parse_file(lua(BEREKS_GRIP, EBERS_UNIFICATION), "ring.lua")
        self.assertEqual([item["name"] for item in items], ["Berek's Grip", "Eber's Unification"])


class Building(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.vendored = pathlib.Path(directory.name) / "pathofbuilding"
        (self.vendored / "Uniques" / "Special").mkdir(parents=True)
        (self.vendored / "REVISION").write_text(f"commit: {'ab' * 20}\ndate: 2026-12-23\n")
        (self.vendored / "LICENSE.md").write_text("Copyright (c) 2016 David Gowor\n")
        (self.vendored / "Uniques" / "ring.lua").write_text(lua(EBERS_UNIFICATION, BEREKS_GRIP))
        (self.vendored / "Uniques" / "Special" / "race.lua").write_text(lua(LATE_HEADERS))
        # A program, not a list: never read.
        (self.vendored / "Uniques" / "Special" / "Generated.lua").write_text("[[\nNot\nRead\n]]")
        self.curated = pathlib.Path(directory.name) / "curated.json"
        self.put_curated(
            [
                {"name": "Eternal Orb", "drops": False, "since": "2.0.0", "source": "https://e/1"},
                {"name": "Albino Rhoa Feather", "drops": True, "source": "https://e/2"},
            ]
        )

    def put_curated(self, item_types, uniques=(), unique_lines=(), retired_mods=()):
        self.curated.write_text(
            json.dumps(
                {
                    "item_types": item_types,
                    "uniques": list(uniques),
                    "unique_lines": list(unique_lines),
                    "retired_mods": list(retired_mods),
                }
            ),
            encoding="utf-8",
        )

    def built(self):
        return tool.build(self.vendored, self.curated)

    def test_the_file_names_its_source_and_carries_the_notice(self):
        dataset = json.loads(self.built())
        self.assertEqual(dataset["format"], tool.FORMAT)
        self.assertEqual(
            dataset["sources"],
            [
                {
                    "name": "Path of Building Community",
                    "url": tool.POB_URL,
                    "revision": "ab" * 20,
                    "date": "2026-12-23",
                    "licence": "MIT",
                    "notice": "Copyright (c) 2016 David Gowor\n",
                }
            ],
        )

    def test_uniques_are_by_name_and_item_types_too(self):
        dataset = json.loads(self.built())
        self.assertEqual(
            [item["name"] for item in dataset["uniques"]],
            ["Berek's Grip", "Eber's Unification", "Mark of the Elder"],
        )
        self.assertEqual(
            [entry["name"] for entry in dataset["item_types"]],
            ["Albino Rhoa Feather", "Eternal Orb"],
        )

    def test_each_unique_is_one_line_of_the_file(self):
        lines = self.built().splitlines()
        self.assertEqual(sum(1 for line in lines if line.startswith('    {"name":"Berek')), 1)
        self.assertEqual(self.built(), self.built())
        self.assertTrue(self.built().endswith("}\n"))

    def test_an_item_type_without_a_source_stops_it(self):
        self.put_curated([{"name": "Eternal Orb", "drops": False}])
        with self.assertRaisesRegex(tool.Unreadable, "names no source"):
            self.built()

    def test_an_item_type_listed_twice_stops_it(self):
        entry = {"name": "Eternal Orb", "drops": False, "source": "https://e/1"}
        self.put_curated([entry, entry])
        with self.assertRaisesRegex(tool.Unreadable, "Eternal Orb is listed twice"):
            self.built()

    def test_an_entry_says_a_thing_of_each_of_its_names(self):
        # A note retires a group at once ("the following Scarabs"): the
        # entry is written once, and the dataset has a row for each name.
        self.put_curated(
            [
                {
                    "names": ["Engraved Wand", "Carved Wand"],
                    "drops": False,
                    "since": "3.27.0",
                    "source": "https://e/3",
                },
                {"name": "Eternal Orb", "drops": False, "source": "https://e/1"},
            ]
        )
        self.assertEqual(
            json.loads(self.built())["item_types"],
            [
                {"name": "Carved Wand", "drops": False, "since": "3.27.0", "source": "https://e/3"},
                {"name": "Engraved Wand", "drops": False, "since": "3.27.0", "source": "https://e/3"},
                {"name": "Eternal Orb", "drops": False, "source": "https://e/1"},
            ],
        )

    def test_an_item_type_can_be_gone_with_some_enchantments_only(self):
        entry = {
            "name": "Medium Cluster Jewel",
            "drops": False,
            "enchantments": ["Added Small Passive Skills grant: #% increased Effect of your Curses"],
            "source": "https://e/4",
        }
        self.put_curated([entry])
        self.assertEqual(json.loads(self.built())["item_types"], [entry])

        for enchantments, says in (
            ([], "lists no lines"),
            ([""], "lists no lines"),
            ([3], "lists no lines"),
            (["2% increased Effect of your Curses"], "is not written with # for numbers"),
        ):
            self.put_curated([entry | {"enchantments": enchantments}])
            with self.assertRaisesRegex(tool.Unreadable, says):
                self.built()

    def test_an_entry_with_a_name_and_names_or_neither_stops_it(self):
        for entry in (
            {"name": "Carved Wand", "names": ["Engraved Wand"], "drops": False, "source": "s"},
            {"drops": False, "source": "s"},
            {"names": [], "drops": False, "source": "s"},
        ):
            self.put_curated([entry])
            with self.assertRaisesRegex(tool.Unreadable, "`name` or `names`"):
                self.built()

    def test_a_name_in_two_entries_stops_it(self):
        self.put_curated(
            [
                {"names": ["Carved Wand", "Engraved Wand"], "drops": False, "source": "s"},
                {"name": "Carved Wand", "drops": False, "source": "s"},
            ]
        )
        with self.assertRaisesRegex(tool.Unreadable, "Carved Wand is listed twice"):
            self.built()

    def test_a_note_on_a_unique_says_it_is_gone_or_what_it_is_called_now(self):
        self.put_curated(
            [],
            [
                {"name": "Iron Heart", "renamed_to": "The Iron Fortress", "since": "3.17.0",
                 "source": "https://e/4"},
                {"names": ["The Beachhead", "Infused Beachhead"], "obtainable": False,
                 "since": "3.28.0", "source": "https://e/5"},
            ],
        )
        self.assertEqual(
            json.loads(self.built())["unique_notes"],
            [
                {"name": "Infused Beachhead", "obtainable": False, "since": "3.28.0",
                 "source": "https://e/5"},
                {"name": "Iron Heart", "renamed_to": "The Iron Fortress", "since": "3.17.0",
                 "source": "https://e/4"},
                {"name": "The Beachhead", "obtainable": False, "since": "3.28.0",
                 "source": "https://e/5"},
            ],
        )

    def test_a_note_that_says_neither_or_both_stops_it(self):
        for facts in (
            {},
            {"obtainable": True},
            {"obtainable": False, "renamed_to": "The Iron Fortress"},
        ):
            self.put_curated([], [{"name": "Iron Heart", "source": "s", **facts}])
            with self.assertRaisesRegex(tool.Unreadable, "neither no longer obtainable nor"):
                self.built()

    def test_a_note_without_a_source_stops_it(self):
        self.put_curated([], [{"name": "Iron Heart", "renamed_to": "The Iron Fortress"}])
        with self.assertRaisesRegex(tool.Unreadable, "Iron Heart names no source"):
            self.built()

    def test_a_list_the_script_does_not_know_stops_it(self):
        self.curated.write_text(json.dumps({"item_type": []}), encoding="utf-8")
        with self.assertRaisesRegex(tool.Unreadable, "is none of `item_types`, `uniques`"):
            self.built()

    def lines_of(self, name):
        (unique,) = [item for item in json.loads(self.built())["uniques"] if item["name"] == name]
        return unique["explicits"]

    def test_a_line_whose_change_reached_the_copies_there_says_since_when(self):
        cold = {"name": "Berek's Grip", "text": "(10-15)% increased Cold Damage",
                "updated_in": "2.6.0", "source": "https://e/6"}
        self.put_curated([], [], [cold])
        self.assertEqual(
            self.lines_of("Berek's Grip"),
            [
                {"text": "(10-15)% increased Cold Damage", "variants": [0], "updated_in": "2.6.0"},
                {"text": "(25-30)% increased Cold Damage", "variants": [1, 2]},
                {"text": "+(30-40) to maximum Life"},
            ],
        )
        # A version of a unique is a form as a variant is.
        shield = {"name": "Eber's Unification", "text": "(120-150)% increased Energy Shield",
                  "updated_in": "3.5.0", "source": "https://e/7"}
        self.put_curated([], [], [cold, shield])
        self.assertEqual(self.lines_of("Eber's Unification")[1]["updated_in"], "3.5.0")

    def test_a_line_the_unique_does_not_have_or_still_has_stops_it(self):
        def line(**facts):
            return {"name": "Berek's Grip", "text": "(10-15)% increased Cold Damage",
                    "updated_in": "2.6.0", "source": "https://e/6", **facts}

        for facts, why in (
            ({"name": "Berek's Grasp"}, "Berek's Grasp is no unique"),
            ({"text": "(10-16)% increased Cold Damage"}, "Berek's Grip has no line"),
            # A form of today has the line: every copy does, and nothing was retired.
            ({"text": "(25-30)% increased Cold Damage"}, "is a line Berek's Grip has today"),
            ({"text": "+(30-40) to maximum Life"}, "is a line Berek's Grip has today"),
        ):
            self.put_curated([], [], [line(**facts)])
            with self.assertRaisesRegex(tool.Unreadable, why):
                self.built()

    def test_a_line_without_its_version_or_source_or_listed_twice_stops_it(self):
        line = {"name": "Berek's Grip", "text": "(10-15)% increased Cold Damage",
                "updated_in": "2.6.0", "source": "https://e/6"}
        for key in ("updated_in", "source", "text", "name"):
            self.put_curated([], [], [{k: v for k, v in line.items() if k != key}])
            with self.assertRaisesRegex(tool.Unreadable, "is not a line of a unique"):
                self.built()
        self.put_curated([], [], [{**line, "since": "2.6.0"}])
        with self.assertRaisesRegex(tool.Unreadable, "is not a line of a unique"):
            self.built()
        self.put_curated([], [], [line, line])
        with self.assertRaisesRegex(tool.Unreadable, "is listed twice"):
            self.built()

    def put_lists(self, **lists):
        self.curated.write_text(json.dumps(lists), encoding="utf-8")

    def test_a_line_path_of_building_does_not_list_says_when_it_left_the_unique(self):
        gone = {"name": "Berek's Grip", "section": "explicit",
                "text": "(5-10)% increased Cast Speed", "retired_in": "3.26.0",
                "source": "https://e/8"}
        self.put_lists(retired_lines=[gone])
        self.assertEqual(
            self.lines_of("Berek's Grip")[-1],
            {"text": "(5-10)% increased Cast Speed", "retired_in": "3.26.0"},
        )
        for facts, says in (
            ({"name": "Berek's Grasp"}, "is no unique of Path of Building's"),
            ({"text": "+(30-40) to maximum Life"}, "has the line .* already"),
            ({"section": "enchant"}, "is not a retired line of a unique"),
            ({"retired_in": "Pre 3.26.0"}, "is not a retired line of a unique"),
            ({"source": ""}, "is not a retired line of a unique"),
            ({"variants": [0]}, "is not a retired line of a unique"),
        ):
            self.put_lists(retired_lines=[gone | facts])
            with self.assertRaisesRegex(tool.Unreadable, says):
                self.built()
        # The same line twice: the second finds the first there.
        self.put_lists(retired_lines=[gone, gone])
        with self.assertRaisesRegex(tool.Unreadable, "has the line .* already"):
            self.built()

    def test_a_unique_can_be_added_as_path_of_building_writes_one(self):
        robe = {
            "item": [
                "Skin of the Lords",
                "Simple Robe",
                "Version: Pre 3.16.0",
                "Version: Current",
                "Implicits: 0",
                "{version:1}+1 to Level of Socketed Gems",
                "{version:2}+2 to Level of Socketed Gems",
            ],
            "sources": ["https://e/9"],
        }
        self.put_lists(added_uniques=[robe])
        self.assertEqual(
            [item["name"] for item in json.loads(self.built())["uniques"]],
            ["Berek's Grip", "Eber's Unification", "Mark of the Elder", "Skin of the Lords"],
        )
        self.assertEqual(
            self.lines_of("Skin of the Lords"),
            [
                {"text": "+1 to Level of Socketed Gems", "versions": [0]},
                {"text": "+2 to Level of Socketed Gems", "versions": [1]},
            ],
        )
        for entry, says in (
            (robe | {"sources": []}, "is not a unique with its `item` and `sources`"),
            ({"item": robe["item"]}, "is not a unique with its `item` and `sources`"),
            (robe | {"item": ["Berek's Grip", "Two-Stone Ring"]}, "lists have Berek's Grip"),
        ):
            self.put_lists(added_uniques=[entry])
            with self.assertRaisesRegex(tool.Unreadable, says):
                self.built()
        self.put_lists(added_uniques=[robe, robe])
        with self.assertRaisesRegex(tool.Unreadable, "or it is twice"):
            self.built()

    def test_a_retired_modifier_is_carried_as_it_is_written_and_by_name(self):
        self.put_curated([], retired_mods=[RESISTANCES, QUANTITY])
        dataset = json.loads(self.built())
        self.assertEqual(dataset["retired_mods"], [QUANTITY, RESISTANCES])
        lines = self.built().splitlines()
        self.assertEqual(sum(1 for line in lines if line.startswith('    {"name":"Item Q')), 1)

    def test_a_retired_modifier_that_cannot_be_used_stops_it(self):
        for change, message in (
            ({"lines": ["+12% to Fire Resistance"]}, "not written with #"),
            ({"lines": []}, "has no lines"),
            ({"item_classes": []}, "has no item_classes"),
            ({"sections": ["enchant"]}, "names a section"),
            ({"synthesised": True}, "not for implicits alone"),
            ({"source": ""}, "no version or no source"),
            ({"since": ""}, "no version or no source"),
            ({"note": "x"}, "is not a retired modifier"),
        ):
            with self.subTest(change=change):
                self.put_curated([], retired_mods=[{**RESISTANCES, **change}])
                with self.assertRaisesRegex(tool.Unreadable, message):
                    self.built()

    def test_a_retired_modifier_listed_twice_stops_it(self):
        self.put_curated([], retired_mods=[QUANTITY, QUANTITY])
        with self.assertRaisesRegex(tool.Unreadable, "twice"):
            self.built()

    def test_a_line_is_written_as_the_application_reads_an_items_line(self):
        self.assertEqual(tool.key_of("+12% to Fire Resistance"), "#% to Fire Resistance")
        self.assertEqual(tool.key_of("+(12-16)% to  Fire Resistance"), "#% to Fire Resistance")
        self.assertEqual(
            tool.key_of("Adds 1.5 to (3-4) Fire Damage"), "Adds # to # Fire Damage"
        )
        self.assertEqual(tool.key_of("Self-Found"), "Self-Found")


class Bundled(unittest.TestCase):
    def test_the_file_the_application_carries_is_what_the_inputs_give(self):
        # Bytes, not text: what the application reads.
        self.assertEqual(
            tool.OUTPUT.read_bytes(),
            tool.build().encode("utf-8"),
            "data/legacy/legacy_reference.json is not what the script writes from "
            "data/legacy: run `build_legacy_dataset.py build` and review the diff",
        )

    def test_check_passes_as_it_is_run_by_hand_and_counts_what_it_read(self):
        done = subprocess.run(
            [sys.executable, "-I", str(TOOL), "build", "--check"],
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            universal_newlines=True,
        )
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertRegex(done.stdout, r"^\d+ uniques, \d+ with a retired form")

    def test_every_file_copied_is_one_the_script_reads(self):
        copied = {
            path.relative_to(tool.VENDORED / "Uniques").as_posix()
            for path in (tool.VENDORED / "Uniques").rglob("*")
            if path.is_file()
        }
        read = {
            path.relative_to(tool.VENDORED / "Uniques").as_posix()
            for path in tool.vendored_files(tool.VENDORED / "Uniques")
        }
        self.assertEqual(copied, read)


if __name__ == "__main__":
    unittest.main()
