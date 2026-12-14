#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Tom Holz
"""Tests of tests/export_replies.py (#560). ctest runs them as `export_replies`:

    python3 -I tests/test_export_replies.py

The store that is exported is made here: its tables are the application's
own definitions (src/datastore), and its replies are scenes
(tests/fixtures/scenes) into which a test puts a name or a note of its own.
No real store is read and no real name is written.

The tool is run as it is run by hand, in a process of its own, with a home
of the test's own (setUp). Only the test of its check of the fields loads
it instead, to take away the replacing the check is there to miss.
"""

import contextlib
import copy
import io
import json
import os
import pathlib
import re
import sqlite3
import subprocess
import sys
import tempfile
import types
import unittest
import unittest.mock

TESTS = pathlib.Path(__file__).resolve().parent
TOOL = TESTS / "export_replies.py"
SCENES = TESTS / "fixtures" / "scenes"
DATASTORE = TESTS.parent / "src" / "datastore"
WIRE_TYPES = TESTS.parent / "src" / "poe" / "types"
ITEM_LOCATION = TESTS.parent / "src" / "itemlocation.cpp"

# Made up, and spelled so that no scene holds either by chance: the export
# looks for the account's name and a character's in all it wrote.
ACCOUNT = "Zqaccount#0001"
CHARACTER = "ZqRanger"

TAB = r"Tab [0-9]+"
NOTE = r"note [0-9]+"


def written_as(*parts):
    """The name the export gives a reply's file. Put together here: the
    name of a reply's file that a source under tests/ spells out is taken
    for a scene's (the payloads_boundary test)."""
    return "-".join(str(part) for part in parts) + ".json"


PREMIUM_1 = written_as("stash", "Standard", "PremiumStash", 1)
MAPS_1 = written_as("stash", "Standard", "MapStash", 1)
COVENS_MAPS_1 = written_as("stash", "Covens", "MapStash", 1)
CHARACTER_1 = written_as("character", 1)


def scene(name):
    return json.loads((SCENES / name).read_text(encoding="utf-8"))


def table(source, name):
    """The statement that makes a table of the user store, as the
    application's source has it."""
    text = (DATASTORE / source).read_text(encoding="utf-8")
    found = re.search(r"CREATE TABLE IF NOT EXISTS " + name + r" \(.*?\n\)", text, re.DOTALL)
    return found.group(0)


def home_environment(home):
    """The variables that make `home` the user's own directory, on any
    platform, for the tool's list of the platform's data directories."""
    return {
        "HOME": str(home),
        "USERPROFILE": str(home),
        "XDG_DATA_HOME": str(home / ".local" / "share"),
        "XDG_DATA_DIRS": str(home / "share"),
        "LOCALAPPDATA": str(home / "AppData" / "Local"),
        "APPDATA": str(home / "AppData" / "Roaming"),
    }


def load_tool():
    """The tool as a module of this test's own, which the test can change.
    Compiled here: an import would leave a __pycache__ in the source tree."""
    module = types.ModuleType(TOOL.stem)
    module.__file__ = str(TOOL)
    exec(compile(TOOL.read_text(encoding="utf-8"), str(TOOL), "exec"), module.__dict__)
    return module


class Store:
    """A user store with the application's tables and the replies given."""

    def __init__(self, directory, account=ACCOUNT):
        self.path = directory / f"userstore-{account}.db"
        self.db = sqlite3.connect(self.path)
        self.db.execute(table("stashrepo.cpp", "stashes"))
        self.db.execute(table("characterrepo.cpp", "characters"))

    def stash(self, reply, league="Standard", stored=None):
        """A row for `reply`, which the store holds as it is, or holds as
        `stored` where that is given."""
        self.db.execute(
            "insert into stashes (id, realm, league, parent, folder, name, type, stash_index,"
            " meta_public, meta_folder, json_data) values (?, 'pc', ?, ?, ?, ?, ?, ?, 0, 0, ?)",
            (
                reply["id"],
                league,
                reply.get("parent"),
                reply.get("folder"),
                reply["name"],
                reply["type"],
                reply.get("index"),
                json.dumps(reply if stored is None else stored),
            ),
        )
        return self

    def character(self, reply, stored=None):
        self.db.execute(
            "insert into characters (id, name, realm, league, listed_at, json_data)"
            " values (?, ?, 'pc', ?, '2026-01-01T00:00:00Z', ?)",
            (
                reply["id"],
                reply["name"],
                reply.get("league"),
                json.dumps(reply if stored is None else stored),
            ),
        )
        return self

    def close(self):
        self.db.commit()
        self.db.close()
        return self.path


class ExportReplies(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.directory = pathlib.Path(directory.name)
        self.out = self.directory / "out"
        # The tool refuses the platform's data directories, and every test
        # runs it with a home of the test's own: on Windows the directory
        # for temporary files is itself under one of the user's.
        self.home = self.directory / "home"
        self.home.mkdir()
        environment = unittest.mock.patch.dict(os.environ, home_environment(self.home))
        environment.start()
        self.addCleanup(environment.stop)

    def store(self):
        return Store(self.directory)

    def run_tool(self, out, *stores):
        return subprocess.run(
            [sys.executable, "-I", str(TOOL), str(out)] + [str(store) for store in stores],
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            universal_newlines=True,
        )

    def export(self, store, out=None):
        """Runs the tool, which is to write every reply of `store`; gives
        the replies it wrote, by the name of their files."""
        out = out or self.out
        done = self.run_tool(out, store)
        self.assertEqual((done.returncode, done.stderr), (0, ""), done.stdout)
        return {
            path.name: json.loads(path.read_text(encoding="utf-8"))
            for path in sorted(out.glob("*.json"))
        }

    def only(self, written, kind):
        """The one reply written whose file name begins `kind`."""
        found = [reply for name, reply in written.items() if name.startswith(kind)]
        self.assertEqual(len(found), 1, sorted(written))
        return found[0]

    def test_a_tabs_name_is_replaced_in_its_reply_and_in_its_parents_children(self):
        parent = scene("stash-map-parent.json")
        child = scene("stash-map-child.json")
        self.assertEqual(parent["children"][2]["id"], child["id"])
        parent["name"] = "All my maps"
        parent["children"][2]["name"] = child["name"] = "Uniques"
        written = self.export(self.store().stash(parent).stash(child).close())

        wrote_child = next(reply for reply in written.values() if reply["id"] == child["id"])
        wrote_parent = next(reply for reply in written.values() if reply["id"] == parent["id"])
        names = [wrote_parent["name"]] + [tab["name"] for tab in wrote_parent["children"]]
        for name in names:
            self.assertRegex(name, "^" + TAB + "$")
        # Four tabs, four stand-ins: the parent's and each child's own, also
        # where two children had one name.
        self.assertEqual(len(set(names)), 4)
        self.assertEqual(wrote_child["name"], wrote_parent["children"][2]["name"])
        # A tab's metadata names a map, which is the game's text.
        self.assertEqual(wrote_child["metadata"]["map"]["name"], "Death and Taxes")
        for text in (path.read_text(encoding="utf-8") for path in self.out.glob("*.json")):
            self.assertNotIn("All my maps", text)
            self.assertNotIn("Uniques", text)

    def test_an_ending_remove_only_is_kept(self):
        reply = scene("stash-captured-beast.json")
        self.assertTrue(reply["name"].endswith(" (Remove-only)"))
        written = self.export(self.store().stash(reply).close())
        self.assertRegex(self.only(written, "stash-")["name"], "^" + TAB + r" \(Remove-only\)$")

    def test_a_name_and_a_note_with_a_tilde_stay_whole(self):
        by_name = scene("stash-priced-by-name.json")
        by_note = scene("stash-priced-by-note.json")
        self.assertEqual(by_name["name"], "~price 2 chaos")
        self.assertEqual(by_note["items"][0]["note"], "~price 3 chaos")
        by_name["items"][0]["note"] = "for a friend ~b/o 1 divine"
        parent = scene("stash-map-parent.json")
        parent["children"][0]["name"] = "T14 ~price 5 chaos (Remove-only)"
        written = self.export(self.store().stash(by_name).stash(by_note).stash(parent).close())

        wrote = {reply["id"]: reply for reply in written.values()}
        self.assertEqual(wrote[by_name["id"]]["name"], "~price 2 chaos")
        self.assertEqual(wrote[by_name["id"]]["items"][0]["note"], "for a friend ~b/o 1 divine")
        self.assertEqual(wrote[by_note["id"]]["items"][0]["note"], "~price 3 chaos")
        self.assertRegex(wrote[by_note["id"]]["name"], "^" + TAB + "$")
        self.assertEqual(
            wrote[parent["id"]]["children"][0]["name"], "T14 ~price 5 chaos (Remove-only)"
        )

    def test_a_note_is_replaced_wherever_an_item_carries_one(self):
        stash = scene("stash-two-items.json")
        armour, jewel = stash["items"]
        gem = armour["socketedItems"][0]
        character = scene("character-wickerman.json")
        character["name"] = CHARACTER
        armour["note"] = "do not sell"
        jewel["note"] = gem["note"] = "for a friend"
        # The reference calls two more fields of an item user-generated text.
        jewel["forum_note"] = "ask me first"
        jewel["flavourTextNote"] = "for a friend"
        character["equipment"][0]["note"] = "for a friend"
        character["wickerman"][0]["note"] = "do not sell"
        written = self.export(self.store().stash(stash).character(character).close())

        wrote_stash = self.only(written, "stash-")
        wrote_character = self.only(written, "character-")
        wrote_armour, wrote_jewel = wrote_stash["items"]
        friend = wrote_jewel["note"]
        sell = wrote_armour["note"]
        ask = wrote_jewel["forum_note"]
        for note in (friend, sell, ask):
            self.assertRegex(note, "^" + NOTE + "$")
        # One text, one stand-in, wherever it stands.
        self.assertEqual(len({friend, sell, ask}), 3)
        self.assertEqual(wrote_armour["socketedItems"][0]["note"], friend)
        self.assertEqual(wrote_jewel["flavourTextNote"], friend)
        self.assertEqual(wrote_character["equipment"][0]["note"], friend)
        self.assertEqual(wrote_character["wickerman"][0]["note"], sell)
        for text in (path.read_text(encoding="utf-8") for path in self.out.glob("*.json")):
            for note in ("do not sell", "for a friend", "ask me first"):
                self.assertNotIn(note, text)

    def test_nothing_but_the_names_and_the_notes_changes(self):
        stash = scene("stash-two-items.json")
        stash["items"][1]["note"] = "for a friend"
        child = scene("stash-map-child.json")
        character = scene("character-guardian.json")
        character["name"] = CHARACTER
        written = self.export(
            self.store().stash(stash).stash(child, league="Covens").character(character).close()
        )
        self.assertEqual(
            sorted(written),
            [CHARACTER_1, COVENS_MAPS_1, PREMIUM_1],
        )
        # With the fields the export replaces put back, a reply is the one
        # the store holds: an item's name and id, the league and all else.
        for name, source in (
            (PREMIUM_1, stash),
            (COVENS_MAPS_1, child),
            (CHARACTER_1, character),
        ):
            wrote = copy.deepcopy(written[name])
            self.assertNotEqual(wrote["name"], source["name"])
            wrote["name"] = source["name"]
            if name == PREMIUM_1:
                self.assertRegex(wrote["items"][1]["note"], "^" + NOTE + "$")
                wrote["items"][1]["note"] = "for a friend"
            self.assertEqual(wrote, source)
        self.assertEqual(written[CHARACTER_1]["name"], "ExampleCharacter1")

    def test_two_exports_of_a_store_are_the_same_files(self):
        parent = scene("stash-map-parent.json")
        child = scene("stash-map-child.json")
        beast = scene("stash-captured-beast.json")
        stash = scene("stash-two-items.json")
        stash["items"][0]["note"] = "do not sell"
        stash["items"][1]["note"] = "for a friend"
        character = scene("character-wickerman.json")
        character["name"] = CHARACTER
        character["equipment"][0]["note"] = "for a friend"
        store = (
            self.store().stash(parent).stash(child).stash(beast).stash(stash).character(character)
        ).close()

        first = self.directory / "first"
        second = self.directory / "second"
        self.export(store, first)
        self.export(store, second)
        files = sorted(path.name for path in first.glob("*.json"))
        self.assertEqual(len(files), 5)
        self.assertEqual(sorted(path.name for path in second.glob("*.json")), files)
        for name in files:
            self.assertEqual((first / name).read_bytes(), (second / name).read_bytes(), name)

    def test_a_note_where_the_export_does_not_look_fails_the_check(self):
        # A list of items that no wire type names: the export replaces
        # nothing in it, and the check of the fields, which looks at every
        # object of a reply, finds the note.
        stash = scene("stash-two-items.json")
        stash["notInTheModel"] = [dict(stash["items"][1], note="for a friend")]
        done = self.run_tool(self.out, self.store().stash(stash).close())
        self.assertEqual(done.returncode, 1, done.stdout)
        self.assertNotIn("Traceback", done.stderr)
        self.assertIn(PREMIUM_1 + " (1)", done.stderr)
        self.assertIn("not replaced", done.stderr)
        # What it says holds no note.
        self.assertNotIn("for a friend", done.stdout + done.stderr)

    def test_a_note_that_is_not_a_text_fails_the_check(self):
        # The application skips two of the note fields, so a store can hold
        # one in a shape the reference does not give it. The export replaces
        # a text; anything else under a note's key is not a stand-in.
        for number, shape in enumerate((["for a friend"], {"text": "for a friend"}, 5)):
            with self.subTest(shape=shape):
                stash = scene("stash-two-items.json")
                stash["items"][0]["socketedItems"][0]["forum_note"] = shape
                directory = self.directory / str(number)
                directory.mkdir()
                done = self.run_tool(directory / "out", Store(directory).stash(stash).close())
                self.assertEqual(done.returncode, 1, done.stdout)
                self.assertNotIn("Traceback", done.stderr)
                self.assertIn("not replaced in: " + PREMIUM_1 + " (1)", done.stderr)
        # A note that is null is no note.
        stash = scene("stash-two-items.json")
        stash["items"][0]["forum_note"] = None
        self.export(self.store().stash(stash).close())

    def test_a_reply_in_a_shape_the_reader_refuses_is_written_as_it_is(self):
        # A store can hold a reply that today's reader refuses, and the
        # audit is there to name it: the export writes it and goes on.
        number = scene("stash-two-items.json")
        number["items"] = 5
        holes = scene("stash-captured-beast.json")
        holes["items"] = [None, "text", dict(holes["items"][0], socketedItems=[None, 7])]
        holes["children"] = [None, 3]
        character = scene("character-wickerman.json")
        character["name"] = CHARACTER
        character["equipment"] = {"not": "a list"}
        character["inventory"][0]["note"] = "for a friend"
        written = self.export(self.store().stash(number).stash(holes).character(character).close())

        wrote = {reply["id"]: reply for reply in written.values()}
        self.assertEqual(wrote[number["id"]]["items"], 5)
        self.assertEqual(wrote[holes["id"]]["items"], holes["items"])
        self.assertEqual(wrote[holes["id"]]["children"], [None, 3])
        self.assertRegex(wrote[holes["id"]]["name"], "^" + TAB + r" \(Remove-only\)$")
        self.assertEqual(wrote[character["id"]]["equipment"], {"not": "a list"})
        # What can be read of such a reply is replaced as in any other.
        self.assertRegex(wrote[character["id"]]["inventory"][0]["note"], "^" + NOTE + "$")

    def test_a_reply_with_no_text_where_the_export_reads_one_is_written_too(self):
        # The export reads a tab's id, a stash's type and a character's
        # name. A reply that has something else there, or is no object at
        # all, is written as it is.
        parent = scene("stash-map-parent.json")
        parent["children"][0]["id"] = ["not", "a text"]
        parent["children"][1]["id"] = {"nor": "this"}
        parent["children"][0]["name"] = "Fourteen"
        parent["children"][1]["name"] = "Three"
        typeless = scene("stash-two-items.json")
        typeless["type"] = 5
        row = scene("stash-captured-beast.json")
        character = scene("character-wickerman.json")
        character["name"] = CHARACTER
        nameless = scene("character-guardian.json")
        other = dict(nameless, name="ZqWitch")
        nameless["name"] = ["not", "a text"]
        store = (
            self.store()
            .stash(parent)
            .stash(dict(typeless, type="PremiumStash"), stored=typeless)
            .stash(row, league="Covens", stored=[1, 2])
            .character(character, stored="no object")
            .character(other, stored=nameless)
        ).close()
        written = self.export(store)

        self.assertEqual(written[written_as("stash", "Covens", "unknown", 1)], [1, 2])
        self.assertEqual(written[written_as("stash", "Standard", "unknown", 1)]["type"], 5)
        characters = [reply for name, reply in written.items() if name.startswith("character-")]
        self.assertEqual(len(characters), 2)
        self.assertIn("no object", characters)
        named = next(reply for reply in characters if isinstance(reply, dict))
        self.assertRegex(named["name"], "^ExampleCharacter[0-9]+$")
        wrote_parent = written[MAPS_1]
        first, second = wrote_parent["children"][:2]
        self.assertEqual(first["id"], ["not", "a text"])
        self.assertEqual(second["id"], {"nor": "this"})
        # Without a usable id a tab is known by its name.
        self.assertRegex(first["name"], "^" + TAB + "$")
        self.assertRegex(second["name"], "^" + TAB + "$")
        self.assertNotEqual(first["name"], second["name"])

    def test_the_check_fails_on_a_name_or_a_note_left_as_it_was(self):
        parent = scene("stash-map-parent.json")
        stash = scene("stash-two-items.json")
        stash["items"][1]["note"] = "for a friend"
        store = self.store().stash(parent).stash(stash).close()

        def exported(out, **slips):
            """Runs the tool, loaded into this process with `slips` in the
            place of its own functions; gives what it printed."""
            tool = load_tool()
            for name, slip in slips.items():
                self.assertTrue(callable(getattr(tool, name)))
                setattr(tool, name, slip)
            printed = io.StringIO()
            with contextlib.redirect_stdout(printed):
                tool.main(str(out), [str(store)])
            return printed.getvalue()

        # The harness itself changes nothing: with no slip the export passes.
        self.assertIn("2 files in", exported(self.directory / "honest"))

        with self.assertRaises(SystemExit) as stopped:
            exported(self.directory / "names", tab_stand_in=lambda stand_ins, tab: tab["name"])
        said = str(stopped.exception)
        self.assertIn("not replaced", said)
        # The parent's own name and its three children's; the other tab's.
        self.assertIn(MAPS_1 + " (4)", said)
        self.assertIn(PREMIUM_1 + " (1)", said)

        with self.assertRaises(SystemExit) as stopped:
            exported(self.directory / "notes", note_stand_in=lambda stand_ins, note: note)
        said = str(stopped.exception)
        self.assertIn("not replaced", said)
        self.assertIn(PREMIUM_1 + " (1)", said)
        self.assertNotIn("MapStash", said)
        self.assertNotIn("for a friend", said)

    def test_the_places_the_export_replaces_in_are_the_wire_types(self):
        tool = load_tool()

        def lists(header, of):
            """The members of the types in `header` that are lists of `of`."""
            text = (WIRE_TYPES / header).read_text(encoding="utf-8")
            return re.findall(r"std::optional<std::vector<poe::" + of + r">> (\w+);", text)

        # A tab's list and a character's lists, in the order of the types.
        self.assertEqual(
            lists("stashtab.h", "Item") + lists("character.h", "Item"), list(tool.ITEM_LISTS)
        )
        self.assertEqual(lists("item.h", "Item"), [tool.SOCKETED])
        self.assertEqual(lists("stashtab.h", "StashTab"), ["children"])
        # The fields the reference calls user-generated text: one the
        # application reads, two it skips.
        generated = r" // \?string; user-generated text"
        read = re.findall(
            r" (\w+); +" + generated.strip(), (WIRE_TYPES / "item.h").read_text(encoding="utf-8")
        )
        skipped = re.findall(
            r'"(\w+)", glz::skip\{\},' + generated,
            (WIRE_TYPES / "glaze_meta.h").read_text(encoding="utf-8"),
        )
        self.assertEqual(read + skipped, list(tool.NOTES))
        # And the ending the application reads off a tab's name.
        self.assertIn(
            'name.endsWith("' + tool.REMOVE_ONLY + '")', ITEM_LOCATION.read_text(encoding="utf-8")
        )

    def test_a_characters_name_is_replaced_and_looked_for(self):
        character = scene("character-wickerman.json")
        character["name"] = CHARACTER
        written = self.export(self.store().character(character).close())
        self.assertEqual(self.only(written, "character-")["name"], "ExampleCharacter1")

        # The search of the text stays for these names: one in a field the
        # export does not replace, here an item's name, is found.
        character["equipment"][0]["name"] = "Gift of " + CHARACTER.upper()
        store = Store(self.directory, account="Zqother#0002").character(character).close()
        done = self.run_tool(self.directory / "leak", store)
        self.assertEqual(done.returncode, 1, done.stdout)
        self.assertIn(
            "a character or account name is found in: " + CHARACTER_1 + " (1)", done.stderr
        )


if __name__ == "__main__":
    unittest.main()
