#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Tom Holz
"""Tests of tests/cut_replies.py (#560). ctest runs them as `cut_replies`:

    python3 -I tests/test_cut_replies.py

The replies that are cut are the scenes (tests/fixtures/scenes): real
replies, written as tests/export_replies.py writes them. No reply is made
up here, so what no scene shows is not tested: a `rucksack`, an item
socketed into a socketed item, an item without an id, and an id that two
items of one reply carry. The test that goes through every scene says what
is right for the last two, and holds a scene that comes to show one to it.

The tool is run as it is run by hand, in a process of its own, with a home
of the test's own (setUp). Only the tests of its check before writing load
it instead, to put in the place of its cut one that does what the tool
must never do.
"""

import collections
import contextlib
import io
import json
import os
import pathlib
import re
import stat
import subprocess
import sys
import tempfile
import types
import unittest
import unittest.mock

TESTS = pathlib.Path(__file__).resolve().parent
TOOL = TESTS / "cut_replies.py"
EXPORT = TESTS / "export_replies.py"
SCENES = TESTS / "fixtures" / "scenes"
WALK = TESTS.parent / "src" / "itemsfromwire.cpp"

# Where a reply holds items, for the tests that go through all of them. That
# the tool's own list is the walk's is a test below.
LISTS = (
    "items",
    "equipment",
    "inventory",
    "rucksack",
    "jewels",
    "guardian",
    "wickerman",
    "skills",
)

NO_SUCH_ID = "0" * 64


def scene(name):
    """A scene's path and the reply it holds."""
    path = SCENES / name
    return path, json.loads(path.read_text(encoding="utf-8"))


def spelled(reply):
    """A reply as tests/export_replies.py writes one."""
    return json.dumps(reply, ensure_ascii=False, indent=1) + "\n"


def bytes_of(path):
    """A file's bytes, with the line ends of either platform taken as one:
    the scenes are checked out with \\n everywhere, and Python writes a
    text file with the platform's."""
    return path.read_bytes().replace(b"\r\n", b"\n")


def text_of(path):
    return bytes_of(path).decode("utf-8")


def carried_ids(item):
    """The ids an item carries: its own, and those of all that is socketed
    into it."""
    if "id" in item:
        yield item["id"]
    for socketed in item.get("socketedItems", []):
        yield from carried_ids(socketed)


def load_script(path):
    """A script as a module of this test's own, which the test can change.
    Compiled here: an import would leave a __pycache__ in the source tree."""
    module = types.ModuleType(path.stem)
    module.__file__ = str(path)
    exec(compile(path.read_text(encoding="utf-8"), str(path), "exec"), module.__dict__)
    return module


def load_tool():
    return load_script(TOOL)


def home_environment(home):
    """The variables that make `home` the user's own directory, on any
    platform, for the scripts' list of the platform's data directories
    (platform_data_roots in tests/export_replies.py): the directories of
    that list that are the user's own are then under `home`. The ones that
    are the system's stay where they are."""
    return {
        "HOME": str(home),
        "USERPROFILE": str(home),
        "XDG_DATA_HOME": str(home / ".local" / "share"),
        "XDG_DATA_DIRS": str(home / "share"),
        "LOCALAPPDATA": str(home / "AppData" / "Local"),
        "APPDATA": str(home / "AppData" / "Roaming"),
    }


class CutReplies(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.directory = pathlib.Path(directory.name)
        self.out = self.directory / "cut.json"
        # The tool refuses the platform's data directories, and every test
        # runs it with a home of the test's own. So no test depends on where
        # the user's data is, or looks there: on Windows the directory for
        # temporary files is itself under one of the user's data directories.
        # The tool's own processes inherit this, and so does a tool that is
        # loaded here.
        self.home = self.directory / "home"
        self.home.mkdir()
        environment = unittest.mock.patch.dict(os.environ, home_environment(self.home))
        environment.start()
        self.addCleanup(environment.stop)

    def run_tool(self, *arguments):
        return subprocess.run(
            [sys.executable, "-I", str(TOOL)] + [str(argument) for argument in arguments],
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            universal_newlines=True,
        )

    def cut(self, source, out, *ids):
        """Runs the tool, which is to write `out`; gives what it printed."""
        done = self.run_tool(source, out, *ids)
        self.assertEqual((done.returncode, done.stderr), (0, ""))
        return done.stdout

    def refused(self, source, out, *ids):
        """Runs the tool, which is to stop of its own accord and print
        nothing; gives what it said."""
        done = self.run_tool(source, out, *ids)
        self.assertEqual((done.returncode, done.stdout), (1, ""), done.stderr)
        self.assertNotIn("Traceback", done.stderr)
        return done.stderr

    def test_a_stash_is_cut_to_the_items_named(self):
        path, reply = scene("stash-in-folder.json")
        items = reply["items"]
        self.assertEqual(len(items), 11)
        # Named out of the reply's order.
        printed = self.cut(path, self.out, items[7]["id"], items[2]["id"])
        # The two are in the reply's order, as they were read, and nothing
        # else of the reply differs.
        self.assertEqual(text_of(self.out), spelled(dict(reply, items=[items[2], items[7]])))
        self.assertEqual(
            printed,
            "items: 2 kept, 9 removed\n  {}\n  {}\n".format(items[2]["id"], items[7]["id"]),
        )

    def test_naming_every_id_of_each_scene_does_what_the_scene_calls_for(self):
        """Every scene is cut with every id at the top of its lists named.
        What is right then depends on what the scene holds, and is worked
        out here for each, so that a scene to come is not held to what
        today's are."""
        written_as_read = set()
        for path in sorted(SCENES.glob("*.json")):
            text = text_of(path)
            reply = json.loads(text)
            top = [(name, item) for name in LISTS for item in reply.get(name, [])]
            ids = [item["id"] for _, item in top if "id" in item]
            if not ids:
                continue  # a folder: there is nothing to name
            carriers = collections.Counter(
                carried for _, item in top for carried in carried_ids(item)
            )
            twice = sorted(named for named in set(ids) if carriers[named] > 1)
            nameless = [item for name, item in top if "id" not in item and name != "jewels"]
            out = self.directory / path.name
            with self.subTest(scene=path.name):
                if spelled(reply) != text:
                    # Not spelled as the export spells a reply: not taken.
                    said = self.refused(path, out, *ids)
                    self.assertIn("tests/export_replies.py", said)
                    self.assertFalse(out.exists())
                elif twice:
                    # Two items carry an id: which is meant cannot be told.
                    said = self.refused(path, out, *ids)
                    for named in twice:
                        self.assertIn(named, said)
                    self.assertFalse(out.exists())
                elif nameless:
                    # An item without an id cannot be named: it is removed,
                    # unless it is a jewel, and the rest is as it was read.
                    self.cut(path, out, *ids)
                    expected = dict(reply)
                    for name in LISTS:
                        if name in reply and name != "jewels":
                            expected[name] = [item for item in reply[name] if "id" in item]
                    self.assertEqual(text_of(out), spelled(expected))
                else:
                    # All of it is named: it is written as it was read.
                    self.cut(path, out, *ids)
                    self.assertEqual(bytes_of(out), bytes_of(path))
                    written_as_read.add(path.name.split("-")[0])
        # A stash and a character, a Path of Exile 2 character, whose scene
        # says the realm first, and the website's tab list.
        self.assertEqual(written_as_read, {"stash", "character", "poe2", "website"})

    def test_naming_a_socketed_item_keeps_the_item_it_sits_in(self):
        path, reply = scene("stash-one-helmet.json")
        (helmet,) = reply["items"]
        gem = helmet["socketedItems"][0]
        # Named twice, and said once.
        printed = self.cut(path, self.out, gem["id"], gem["id"])
        self.assertEqual(bytes_of(self.out), bytes_of(path))
        self.assertEqual(
            printed,
            "{} is socketed in {}, which is kept whole\n"
            "items: 1 kept, 0 removed\n  {}\n".format(gem["id"], helmet["id"], helmet["id"]),
        )

    def test_an_item_is_kept_with_all_that_is_socketed_in_it(self):
        path, reply = scene("character-guardian.json")
        holder = next(item for item in reply["equipment"] if len(item.get("socketedItems", [])) > 1)
        gem = holder["socketedItems"][-1]
        printed = self.cut(path, self.out, gem["id"])
        self.assertEqual(
            text_of(self.out),
            spelled(dict(reply, equipment=[holder], inventory=[], guardian=[])),
        )
        self.assertIn(
            "{} is socketed in {}, which is kept whole\n".format(gem["id"], holder["id"]),
            printed,
        )
        self.assertIn(
            "equipment: 1 kept, {} removed\n  {}\n".format(
                len(reply["equipment"]) - 1, holder["id"]
            ),
            printed,
        )

    def test_a_characters_jewels_all_stay(self):
        path, reply = scene("character-guardian.json")
        jewels = reply["jewels"]
        # What the rule is for: the reply describes each jewel by its place.
        self.assertEqual(len(jewels), 7)
        self.assertEqual(
            sorted(reply["passives"]["jewel_data"]), sorted(str(jewel["x"]) for jewel in jewels)
        )
        one = reply["inventory"][1]
        printed = self.cut(path, self.out, one["id"])
        self.assertEqual(
            text_of(self.out),
            spelled(dict(reply, equipment=[], inventory=[one], guardian=[])),
        )
        self.assertEqual(
            printed,
            "equipment: 0 kept, {} removed\n".format(len(reply["equipment"]))
            + "inventory: 1 kept, {} removed\n  {}\n".format(len(reply["inventory"]) - 1, one["id"])
            + "jewels: 7 kept, 0 removed (a character's jewels all stay)\n"
            + "".join("  {}\n".format(jewel["id"]) for jewel in jewels)
            + "guardian: 0 kept, 5 removed\n",
        )

    def test_a_jewel_can_be_named_and_all_of_them_stay(self):
        path, reply = scene("character-guardian.json")
        self.cut(path, self.out, reply["jewels"][3]["id"])
        self.assertEqual(
            text_of(self.out), spelled(dict(reply, equipment=[], inventory=[], guardian=[]))
        )

    def test_each_list_of_a_character_is_cut(self):
        seen = set()
        for name in (
            "character-guardian.json",
            "character-wickerman.json",
            "poe2-character-granted-skill.json",
        ):
            path, reply = scene(name)
            cut_lists = [held for held in LISTS if reply.get(held) and held != "jewels"]
            for held in cut_lists:
                with self.subTest(scene=name, list=held):
                    one = reply[held][-1]
                    out = self.directory / "{}-{}".format(held, name)
                    self.cut(path, out, one["id"])
                    expected = dict(reply)
                    for other in cut_lists:
                        expected[other] = [one] if other == held else []
                    self.assertEqual(text_of(out), spelled(expected))
                    seen.add(held)
        self.assertEqual(seen, {"equipment", "inventory", "guardian", "wickerman", "skills"})

    def test_an_id_the_reply_does_not_hold_is_named_and_nothing_is_written(self):
        path, reply = scene("stash-in-folder.json")
        held = reply["items"][0]["id"]
        said = self.refused(path, self.out, held, NO_SUCH_ID)
        self.assertIn(NO_SUCH_ID, said)
        self.assertNotIn(held, said)
        self.assertFalse(self.out.exists())
        # A tab's own id is not an item's.
        said = self.refused(path, self.out, held, reply["id"])
        self.assertIn(reply["id"], said)
        self.assertFalse(self.out.exists())

    def test_a_file_that_is_there_is_not_written_over(self):
        path, reply = scene("stash-in-folder.json")
        named = reply["items"][0]["id"]
        self.out.write_text("something else\n", encoding="utf-8")
        said = self.refused(path, self.out, named)
        self.assertIn("exists", said)
        self.assertEqual(self.out.read_text(encoding="utf-8"), "something else\n")
        # Nor the reply that is cut, given as the place to write.
        copy = self.directory / "reply.json"
        copy.write_bytes(path.read_bytes())
        said = self.refused(copy, copy, named)
        self.assertIn("exists", said)
        self.assertEqual(copy.read_bytes(), path.read_bytes())

    def test_a_file_that_appears_while_the_tool_works_is_not_written_over(self):
        path, reply = scene("stash-in-folder.json")

        # The name is free when the tool looks, and taken before it creates
        # the file: the tool's cut is made in between.
        def appear(reply, removed):
            self.out.write_text("something else\n", encoding="utf-8")

        with self.assertRaises(SystemExit) as stopped:
            self.wrong_cut("stash-in-folder.json", self.out, [reply["items"][0]["id"]], appear)
        self.assertIn("exists", str(stopped.exception))
        self.assertEqual(self.out.read_text(encoding="utf-8"), "something else\n")

    def test_a_link_at_the_name_of_the_cut_is_not_written_through(self):
        path, reply = scene("stash-in-folder.json")
        named = reply["items"][0]["id"]
        # The name is taken, though what the link names is not there.
        missing = self.directory / "elsewhere.json"
        link = self.directory / "cut-link.json"
        try:
            link.symlink_to(missing)
        except (NotImplementedError, OSError):
            self.skipTest("no symbolic link can be made here")
        said = self.refused(path, link, named)
        self.assertIn("exists", said)
        self.assertIn(str(link), said)
        self.assertFalse(missing.exists())
        self.assertTrue(link.is_symlink())

    def data_directory(self):
        """A directory that the export's guard takes for a place of real
        Acquisition data, inside this test's home."""
        home = self.home.resolve()
        roots = load_script(EXPORT).platform_data_roots()
        root = next(root for root in roots if home in root.parents)
        data = root / "acquisition"
        data.mkdir(parents=True)
        return data

    def test_nothing_under_a_platform_data_directory_is_read_or_written(self):
        path, reply = scene("stash-in-folder.json")
        named = reply["items"][0]["id"]
        data = self.data_directory()
        # Written there.
        said = self.refused(path, data / "cut.json", named)
        self.assertIn("where real Acquisition data lives", said)
        self.assertEqual(os.listdir(str(data)), [])
        # Read from there: a reply the tool would otherwise cut.
        inside = data / "reply.json"
        inside.write_bytes(path.read_bytes())
        said = self.refused(inside, self.out, named)
        self.assertIn("where real Acquisition data lives", said)
        self.assertFalse(self.out.exists())
        # And a file there that is no reply: the tool stops before it reads
        # one, or it would stop at what this one holds.
        other = data / "other.txt"
        other.write_text("not a reply\n", encoding="utf-8")
        said = self.refused(other, self.out, named)
        self.assertIn("where real Acquisition data lives", said)

    def test_a_link_into_a_platform_data_directory_is_followed_and_refused(self):
        path, reply = scene("stash-in-folder.json")
        named = reply["items"][0]["id"]
        data = self.data_directory()
        inside = data / "reply.json"
        inside.write_bytes(path.read_bytes())
        read_link = self.directory / "reply-link.json"
        write_link = self.directory / "cut-link.json"
        try:
            read_link.symlink_to(inside)
            write_link.symlink_to(data / "cut.json")
        except (NotImplementedError, OSError):
            self.skipTest("no symbolic link can be made here")
        said = self.refused(read_link, self.out, named)
        self.assertIn("where real Acquisition data lives", said)
        self.assertFalse(self.out.exists())
        said = self.refused(path, write_link, named)
        self.assertIn("where real Acquisition data lives", said)
        self.assertEqual(os.listdir(str(data)), ["reply.json"])

    @unittest.skipUnless(os.name == "posix", "a file has no mode for its owner only here")
    def test_the_cut_is_for_its_owner_only(self):
        path, reply = scene("stash-in-folder.json")
        # What this process and the ones it starts make is for everyone,
        # where they do not say otherwise. The mask it had is put back.
        self.addCleanup(os.umask, os.umask(0))
        self.cut(path, self.out, reply["items"][0]["id"])
        self.assertEqual(stat.S_IMODE(self.out.stat().st_mode), 0o600)

    def test_without_an_id_the_tool_says_how_it_is_run_and_writes_nothing(self):
        path, _ = scene("stash-in-folder.json")
        said = self.refused(path, self.out)
        self.assertIn("tests/cut_replies.py <reply.json> <cut.json> <item-id>", said)
        self.assertFalse(self.out.exists())

    def test_a_reply_that_is_not_written_as_the_export_writes_is_refused(self):
        path, reply = scene("stash-in-folder.json")
        # The same reply on one line, as the API sends one.
        as_sent = self.directory / "as-sent.json"
        as_sent.write_text(
            json.dumps(reply, ensure_ascii=False, separators=(",", ":")), encoding="utf-8"
        )
        said = self.refused(as_sent, self.out, reply["items"][0]["id"])
        self.assertIn("tests/export_replies.py", said)
        self.assertFalse(self.out.exists())

    def test_what_is_printed_names_no_item_note_or_tab(self):
        path, reply = scene("stash-priced-by-note.json")
        (item,) = reply["items"]
        # The tab's name and the note, and what the item is called.
        private = [reply["name"], item["note"]]
        self.assertTrue(all(private))
        private += [item[key] for key in ("name", "typeLine", "baseType") if item[key]]
        printed = self.cut(path, self.out, item["id"])
        self.assertEqual(printed, "items: 1 kept, 0 removed\n  {}\n".format(item["id"]))
        said = self.refused(path, self.directory / "other.json", NO_SUCH_ID)
        for text in private:
            self.assertNotIn(text, printed)
            self.assertNotIn(text, said)

    def test_the_lists_that_are_cut_are_the_ones_the_walk_reads(self):
        tool = load_tool()
        walk = WALK.read_text(encoding="utf-8")
        # The walk names each list once: a stash's, then a character's.
        read = re.findall(r"\*stash\.(\w+)", walk) + re.findall(r"[&*]character\.(\w+)", walk)
        self.assertEqual(tuple(read), LISTS)
        self.assertEqual(tool.LISTS, LISTS)
        # And descends into one key of an item.
        self.assertEqual(set(re.findall(r"\*item\.(\w+)", walk)), {tool.SOCKETED})
        self.assertEqual(list(tool.WHOLE), ["jewels"])

    def wrong_cut(self, name, out, ids, slip):
        """Runs the tool on a scene, loaded into this process, with `slip`
        done after the tool's own cut and before its check and the writing;
        gives what it printed. `slip` takes the reply and the places the cut
        says it removed from."""
        path, _ = scene(name)
        tool = load_tool()
        honest = tool.cut

        def cut(reply, keep):
            removed = honest(reply, keep)
            slip(reply, removed)
            return removed

        tool.cut = cut
        printed = io.StringIO()
        with contextlib.redirect_stdout(printed):
            tool.main(str(path), str(out), ids)
        return printed.getvalue()

    def test_the_check_before_writing_stops_anything_but_a_removal(self):
        _, stash = scene("stash-in-folder.json")
        stash_ids = [stash["items"][index]["id"] for index in (2, 7)]
        _, helmet = scene("stash-one-helmet.json")
        helmet_ids = [helmet["items"][0]["id"]]
        _, character = scene("character-guardian.json")
        character_ids = [character["equipment"][0]["id"], character["inventory"][0]["id"]]

        # The harness itself changes nothing: with no slip the cut is written.
        printed = self.wrong_cut(
            "stash-in-folder.json", self.out, stash_ids, lambda reply, removed: None
        )
        self.assertEqual(printed.splitlines()[0], "items: 2 kept, 9 removed")
        self.assertTrue(self.out.exists())

        def remove_the_last_jewel(reply, removed):
            removed.append(("jewels", len(reply["jewels"]) - 1))
            reply["jewels"].pop()

        slips = [
            (
                "an item that is kept is edited",
                ("stash-in-folder.json", stash_ids),
                lambda reply, removed: reply["items"][0].update(note="~price 1 chaos"),
            ),
            (
                "two items that are kept change places",
                ("stash-in-folder.json", stash_ids),
                lambda reply, removed: reply["items"].reverse(),
            ),
            (
                "the tab is renamed",
                ("stash-in-folder.json", stash_ids),
                lambda reply, removed: reply.update(name="Tab"),
            ),
            (
                "the reply's keys change places",
                ("stash-in-folder.json", stash_ids),
                lambda reply, removed: reply.update(name=reply.pop("name")),
            ),
            (
                "an item is removed and not said",
                ("stash-in-folder.json", stash_ids),
                lambda reply, removed: reply["items"].pop(),
            ),
            (
                "an item is said to be removed and is there",
                ("stash-in-folder.json", stash_ids),
                lambda reply, removed: removed.append(("items", 2)),
            ),
            (
                "a socketed item is removed from the item it sits in",
                ("stash-one-helmet.json", helmet_ids),
                lambda reply, removed: reply["items"][0]["socketedItems"].pop(),
            ),
            (
                "an item moves into another list",
                ("character-guardian.json", character_ids),
                lambda reply, removed: reply["inventory"].append(reply["equipment"].pop()),
            ),
            (
                "a jewel is removed, and said",
                ("character-guardian.json", character_ids),
                remove_the_last_jewel,
            ),
        ]
        for number, (what, (name, ids), slip) in enumerate(slips):
            with self.subTest(what):
                out = self.directory / "slip-{}.json".format(number)
                with self.assertRaises(SystemExit) as stopped:
                    self.wrong_cut(name, out, ids, slip)
                self.assertIn("nothing is written", str(stopped.exception))
                self.assertFalse(out.exists())


if __name__ == "__main__":
    unittest.main()
