#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Tom Holz
"""Tests of tests/stale_examples.py (#705). ctest runs them as `stale_examples`:

    python3 -I tests/test_stale_examples.py

The sample and the export are directories made here, of scenes
(tests/fixtures/scenes) in which a test changes something. The tool is run as
it is run by hand, with a home of the test's own (setUp).
"""

import json
import os
import pathlib
import subprocess
import sys
import tempfile
import unittest
import unittest.mock

TESTS = pathlib.Path(__file__).resolve().parent
TOOL = TESTS / "stale_examples.py"
SCENES = TESTS / "fixtures" / "scenes"

TWO_ITEMS = "stash-two-items.json"
BELT = "stash-one-belt.json"
# When the export's replies were fetched, as a store writes it, and the day
# the sample was cut.
FETCHED = "2026-12-21T18:14:41.123Z"
CUT = "2026-12-01"
WICKERMAN = "character-wickerman.json"


def scene(name):
    return json.loads((SCENES / name).read_text(encoding="utf-8"))


def spelled(reply):
    """A reply as tests/export_replies.py writes one."""
    return json.dumps(reply, ensure_ascii=False, indent=1) + "\n"


class StaleExamples(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.directory = pathlib.Path(directory.name)
        # The tool refuses the platform's data directories, and on Windows
        # the directory for temporary files is under one of the user's.
        home = self.directory / "home"
        environment = unittest.mock.patch.dict(
            os.environ,
            {
                "HOME": str(home),
                "USERPROFILE": str(home),
                "XDG_DATA_HOME": str(home / ".local" / "share"),
                "XDG_DATA_DIRS": str(home / "share"),
                "LOCALAPPDATA": str(home / "AppData" / "Local"),
                "APPDATA": str(home / "AppData" / "Roaming"),
            },
        )
        environment.start()
        self.addCleanup(environment.stop)
        self.sample = self.directory / "sample"
        self.export = self.directory / "export"
        for made in (home, self.sample, self.export):
            made.mkdir()
        self.fetched = {}

    def checked(self, times):
        """Says when the export's replies were fetched, as an export that
        passed its checks does."""
        (self.export / "CHECKED").write_text(json.dumps(times), encoding="utf-8")

    def put(self, directory, name, reply):
        path = directory / name
        path.write_bytes(spelled(reply).encode("utf-8"))
        if directory == self.export:
            self.fetched[name] = FETCHED
            self.checked(self.fetched)
        return path

    def run_tool(self, *ids):
        return subprocess.run(
            [sys.executable, "-I", str(TOOL), str(self.export), str(self.sample), *ids],
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            universal_newlines=True,
        )

    def listed(self):
        done = self.run_tool()
        self.assertEqual((done.returncode, done.stderr), (0, ""), done.stdout)
        return done.stdout.splitlines()

    def test_an_item_the_export_holds_differently_is_listed_and_an_absent_one_is_not(self):
        self.put(self.sample, TWO_ITEMS, scene(TWO_ITEMS))
        belt = scene(BELT)
        self.put(self.sample, BELT, belt)
        fresh = scene(TWO_ITEMS)
        changed = fresh["items"][1]
        changed["explicitMods"][0] = dict(changed["explicitMods"][0], newKey=1)
        changed["newKey"] = True
        del changed["name"]
        # The number of a file is another one from export to export.
        self.put(self.export, "other.json", fresh)

        *lines, count = self.listed()
        keys = "explicitMods, -name, +newKey"
        self.assertEqual(
            lines, [f"{TWO_ITEMS}  {changed['id']}  {keys}  [other.json, 2026-12-21]"]
        )
        # The armour, the gem in it and the jewel; the belt.
        self.assertEqual(count, "1 of 3 items differ; 1 more are not in the export")

    def test_a_socketed_item_is_compared_by_itself(self):
        fresh = scene(TWO_ITEMS)
        self.put(self.sample, TWO_ITEMS, scene(TWO_ITEMS))
        armour = fresh["items"][0]
        gem = armour["socketedItems"][0]
        gem["ilvl"] = 99
        self.put(self.export, TWO_ITEMS, fresh)
        self.assertEqual(
            self.listed()[:-1], [f"{TWO_ITEMS}  {gem['id']}  ilvl  [{TWO_ITEMS}, 2026-12-21]"]
        )

        # Taken out of the armour, both have changed.
        armour["socketedItems"] = []
        fresh["items"].append(gem)
        self.put(self.export, TWO_ITEMS, fresh)
        self.assertEqual(
            self.listed()[:-1],
            [
                f"{TWO_ITEMS}  {armour['id']}  socketedItems  [{TWO_ITEMS}, 2026-12-21]",
                f"{TWO_ITEMS}  {gem['id']}  ilvl  [{TWO_ITEMS}, 2026-12-21]",
            ],
        )

    def test_the_number_of_a_notes_stand_in_is_no_difference(self):
        old, new = scene(TWO_ITEMS), scene(TWO_ITEMS)
        old["items"][0]["note"], new["items"][0]["note"] = "note 1", "note 7"
        old["items"][1]["note"], new["items"][1]["note"] = "~price 1 chaos", "~price 7 chaos"
        self.put(self.sample, TWO_ITEMS, old)
        self.put(self.export, TWO_ITEMS, new)
        self.assertEqual(
            self.listed()[:-1],
            [f"{TWO_ITEMS}  {old['items'][1]['id']}  note  [{TWO_ITEMS}, 2026-12-21]"],
        )

    def test_an_item_named_is_written_in_the_old_ones_place(self):
        old = scene(TWO_ITEMS)
        path = self.put(self.sample, TWO_ITEMS, old)
        belt = self.put(self.sample, BELT, scene(BELT))
        untouched = belt.read_bytes()
        fresh = scene(TWO_ITEMS)
        fresh["name"] = "Tab 12"
        fresh["items"].reverse()
        jewel, armour = fresh["items"]
        jewel["ilvl"] = armour["ilvl"] = armour["socketedItems"][0]["ilvl"] = 99
        self.put(self.export, "other.json", fresh)

        # The gem stands for the armour, which is written once and whole.
        gem = armour["socketedItems"][0]["id"]
        done = self.run_tool(CUT, gem, armour["id"])
        self.assertEqual((done.returncode, done.stderr), (0, ""))
        self.assertEqual(done.stdout, f"{TWO_ITEMS}  {armour['id']}  written\n")
        old["items"][0] = armour
        self.assertEqual(path.read_bytes(), spelled(old).encode("utf-8"))
        self.assertEqual(belt.read_bytes(), untouched)
        # The jewel was not named.
        self.assertEqual(
            self.listed()[:-1], [f"{TWO_ITEMS}  {jewel['id']}  ilvl  [other.json, 2026-12-21]"]
        )

    def test_nothing_is_written_from_a_directory_no_check_passed(self):
        # An export that failed its checks, or stopped, leaves its files; so
        # does whoever saved replies of the API. A name or a note can stand
        # in any of them.
        old = scene(TWO_ITEMS)
        path = self.put(self.sample, TWO_ITEMS, old)
        fresh = scene(TWO_ITEMS)
        fresh["items"][0]["ilvl"] = 99
        self.put(self.export, "other.json", fresh)
        (self.export / "CHECKED").unlink()
        done = self.run_tool(CUT, fresh["items"][0]["id"])
        self.assertEqual((done.returncode, done.stdout), (1, ""))
        self.assertIn("passed its checks", done.stderr)
        self.assertEqual(path.read_bytes(), spelled(old).encode("utf-8"))
        # Listing writes nothing, so it needs no check.
        line, _ = self.listed()
        self.assertIn("[other.json, no fetch time]", line)

    def test_nothing_is_written_from_a_reply_not_fetched_after_the_day_given(self):
        # A store keeps a tab as it was when it was last fetched (#759).
        old = scene(TWO_ITEMS)
        path = self.put(self.sample, TWO_ITEMS, old)
        fresh = scene(TWO_ITEMS)
        for item in fresh["items"]:
            item["ilvl"] = 99
        armour, jewel = (item["id"] for item in fresh["items"])
        self.put(self.export, "new.json", dict(fresh, items=fresh["items"][:1]))
        self.put(self.export, "old.json", dict(fresh, items=fresh["items"][1:]))

        for time, said in (
            ("2026-09-13T07:33:57.000Z", "was fetched on 2026-09-13, not after 2026-12-01"),
            ("2026-12-01T23:59:59.999Z", "was fetched on 2026-12-01, not after 2026-12-01"),
            (None, "has no fetch time"),
        ):
            with self.subTest(time=time):
                self.checked({"new.json": FETCHED, "old.json": time})
                done = self.run_tool(CUT, armour, jewel)
                self.assertEqual((done.returncode, done.stdout), (1, ""))
                self.assertIn(f"{jewel} {said}", done.stderr)
                self.assertNotIn(armour, done.stderr)
                self.assertEqual(path.read_bytes(), spelled(old).encode("utf-8"))

        # An export made before the times were kept has an empty file.
        (self.export / "CHECKED").write_bytes(b"")
        done = self.run_tool(CUT, armour)
        self.assertEqual((done.returncode, done.stdout), (1, ""))
        self.assertIn(f"{armour} has no fetch time", done.stderr)

    def test_an_item_named_without_a_day_is_refused(self):
        self.put(self.sample, TWO_ITEMS, scene(TWO_ITEMS))
        self.put(self.export, TWO_ITEMS, scene(TWO_ITEMS))
        for given in ([scene(TWO_ITEMS)["items"][0]["id"]], ["2026-13-01", "x"], ["2026-12-1", "x"], [CUT]):
            with self.subTest(given=given):
                done = self.run_tool(*given)
                self.assertEqual((done.returncode, done.stdout), (1, ""))
                self.assertIn("a day (YYYY-MM-DD) and then the ids", done.stderr)

    def test_nothing_is_written_if_one_of_the_items_named_cannot_be(self):
        stash, character, belt = scene(TWO_ITEMS), scene(WICKERMAN), scene(BELT)
        armour, jewel = (item["id"] for item in stash["items"])
        worn, moved = (item["id"] for item in character["equipment"][:2])
        self.put(self.sample, TWO_ITEMS, stash)
        self.put(self.sample, WICKERMAN, character)
        belt_path = self.put(self.sample, BELT, belt)
        belt_path.write_text(json.dumps(belt), encoding="utf-8")  # spelled another way
        before = {path.name: path.read_bytes() for path in self.sample.iterdir()}

        for item in stash["items"] + character["equipment"] + belt["items"]:
            item["ilvl"] = 99
        character["inventory"].append(character["equipment"].pop(1))
        self.put(self.export, TWO_ITEMS, stash)
        self.put(self.export, "again.json", dict(stash, items=stash["items"][1:]))
        self.put(self.export, WICKERMAN, dict(character, equipment=character["equipment"][1:]))
        self.put(self.export, BELT, belt)

        for named, said in (
            ("0" * 64, "the sample has no item " + "0" * 64),
            (worn, f"{worn} is in equipment, and in the export in no list"),
            (moved, f"{moved} is in equipment, and in the export in inventory"),
            (jewel, f"{jewel} is in items, and in the export in items, items"),
            (character["jewels"][0]["id"], "is in jewels, which are described by their places"),
            (belt["items"][0]["id"], BELT + " is not spelled as the export spells a reply"),
        ):
            with self.subTest(said=said):
                done = self.run_tool(CUT, armour, named)
                self.assertEqual((done.returncode, done.stdout), (1, ""), done.stderr)
                self.assertIn(said, done.stderr)
                self.assertNotIn("Traceback", done.stderr)
                after = {path.name: path.read_bytes() for path in self.sample.iterdir()}
                self.assertEqual(after, before)

    def test_a_directory_without_replies_is_refused(self):
        self.put(self.sample, TWO_ITEMS, scene(TWO_ITEMS))
        done = self.run_tool()
        self.assertEqual((done.returncode, done.stdout), (1, ""))
        self.assertIn("holds no reply", done.stderr)


if __name__ == "__main__":
    unittest.main()
