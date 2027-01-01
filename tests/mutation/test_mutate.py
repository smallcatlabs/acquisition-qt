#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Tom Holz
"""Cases of `mutate.py --check` (#1022). ctest runs them as
`mutation_data_cases`:

    python3 -I tests/mutation/test_mutate.py

The check is green on a tree whose data is right whether or not it still
refuses anything, so each thing it refuses is planted here once and must be
refused. mutate.py works on the tree its file is in: each case copies it into
a small tree made here, which the check passes, changes one thing and runs
the copy as it is run by hand.
"""

import importlib.util
import pathlib
import shutil
import subprocess
import sys
import tempfile
import unittest

TOOL = pathlib.Path(__file__).resolve().parent / "mutate.py"
spec = importlib.util.spec_from_file_location("mutate", TOOL)
mutate = importlib.util.module_from_spec(spec)
spec.loader.exec_module(mutate)

MUTANTS = """\
[[mutant]]
id = "SHOP01"
area = "pricing"
kind = "logic"
file = "src/shop.cpp"
what = "a shop with nothing to post is posted"
old = 'if (threads.empty()) {'
new = 'if (!threads.empty()) {'

[[mutant]]
id = "SHOP02"
area = "pricing"
kind = "wiring"
file = "src/shop.cpp"
what = "the window is not told that the shop was posted"
old = 'emit posted();'
new = ''
"""
SOURCE = """\
void Shop::post()
{
    if (threads.empty()) {
        return;
    }
    emit posted();
}
"""
# A row names each kind of test once: a scenario, a function of a suite that
# runs one to a process, a suite, and an entry that is no suite.
ENTRIES = "scenario.a-shop-is-posted tst_appsmoke.shopIsPostedOnce tst_shop drive_transcript"
FUNCTIONS = "ShopTest::postsOnce AppSmokeTest::shopIsPostedOnce"
HEADING = "# A result.\nid\tarea\tkind\tstatus\tentries\tfunctions\tabnormal\n"
KILLED = f"SHOP01\tpricing\tlogic\tkilled\t{ENTRIES}\t{FUNCTIONS}\ttst_shop=Timeout\n"
SURVIVED = "SHOP02\tpricing\twiring\tsurvived\t-\t-\t-\n"
TESTS = {
    "tst_shop.cpp": "void ShopTest::postsOnce()\n{\n}\n",
    "tst_appsmoke.cpp": "void AppSmokeTest::shopIsPostedOnce()\n{\n}\n",
    "scenarios/regular/a-shop-is-posted.scenario": "login\n",
    "CMakeLists.txt": "acq_add_test(tst_shop)\nadd_test(NAME drive_transcript\n    COMMAND x)\n",
}


class Check(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.tree = pathlib.Path(directory.name)
        self.data = self.tree / "tests" / "mutation"
        self.put("src/shop.cpp", SOURCE)
        # The suites the tiers name are suites of the tree.
        for suite in mutate.APP | mutate.WINDOW | mutate.DATA:
            self.put(f"tests/{suite}.cpp", "")
        for name, text in TESTS.items():
            self.put("tests/" + name, text)
        self.put("tests/mutation/mutants.toml", MUTANTS)
        self.put("tests/mutation/baseline.tsv", HEADING + KILLED + SURVIVED)
        shutil.copy(TOOL, self.data / "mutate.py")

    def put(self, name, text):
        path = self.tree / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text, encoding="utf-8")

    def check(self, *names):
        done = subprocess.run(
            [sys.executable, "-I", str(self.data / "mutate.py"), "--check", *names],
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
        )
        self.assertNotIn("Traceback", done.stderr)
        return done.returncode, done.stdout + done.stderr

    def refused(self, *said):
        code, output = self.check()
        self.assertEqual(code, 1, output)
        for text in said:
            self.assertIn(text, output)

    def test_data_that_fits_passes(self):
        self.assertEqual(
            self.check(),
            (0, "2 mutants: none is stale, and baseline.tsv fits them and the tests\n"),
        )

    def test_a_stale_mutant_is_refused(self):
        # The text is not there, and is there twice.
        for now in ("emit shopPosted();", "emit posted();\n    emit posted();"):
            with self.subTest(now=now):
                self.put("src/shop.cpp", SOURCE.replace("emit posted();", now))
                self.refused("stale: SHOP02.")
        (self.tree / "src" / "shop.cpp").unlink()
        self.refused("stale: SHOP01 SHOP02.")

    def test_a_mutant_without_a_row_is_refused(self):
        self.put("tests/mutation/baseline.tsv", HEADING + KILLED)
        self.refused("no row in baseline.tsv: SHOP02.")
        # Of the mutants named, as a mutant being written is checked.
        self.assertEqual(self.check("SHOP01")[0], 0)

    def test_a_row_of_a_mutant_that_is_gone_is_refused(self):
        gone = SURVIVED.replace("SHOP02", "SHOP03")
        self.put("tests/mutation/baseline.tsv", HEADING + KILLED + SURVIVED + gone)
        self.refused("a row in baseline.tsv and no mutant in mutants.toml: SHOP03.")

    def test_a_second_row_of_a_mutant_is_refused(self):
        self.put("tests/mutation/baseline.tsv", HEADING + KILLED + SURVIVED + KILLED)
        self.refused("SHOP01 has two rows")

    def test_a_name_that_is_no_test_of_the_tree_is_refused(self):
        for was, now in (
            ("ShopTest::postsOnce", "ShopTest::postsTwice"),
            ("ShopTest::postsOnce", "ShoppingTest::postsOnce"),
            ("scenario.a-shop-is-posted", "scenario.a-shop-is-closed"),
            ("tst_appsmoke.shopIsPostedOnce", "tst_appsmoke.shopIsPostedTwice"),
            ("tst_appsmoke.shopIsPostedOnce", "tst_applogin.shopIsPostedOnce"),
            ("tst_shop ", "tst_shopping "),
            ("drive_transcript", "drive_transcripts"),
        ):
            with self.subTest(now=now):
                row = KILLED.replace(was, now, 1)
                self.assertNotEqual(row, KILLED)
                self.put("tests/mutation/baseline.tsv", HEADING + row + SURVIVED)
                self.refused(
                    "the row of SHOP01 in baseline.tsv names what is not a test of this tree: "
                    f"{now.strip()}."
                )

    def test_a_tier_that_names_no_suite_of_the_tree_is_refused(self):
        (self.tree / "tests" / "tst_golden.cpp").unlink()
        self.refused("the tiers of mutate.py name what is not a suite of this tree: tst_golden.")

    def test_a_suite_is_of_the_whole_application_by_name_and_not_by_prefix(self):
        tiers = {entry: mutate.tier(entry) for entry in (
            "scenario.a-shop-is-posted", "tst_appsmoke.shopIsPostedOnce", "tst_applogin.x",
            "tst_applybuyout", "tst_appsettings", "tst_mainwindow", "tst_golden", "drive_mcp")}
        self.assertEqual(tiers, {
            "scenario.a-shop-is-posted": "app", "tst_appsmoke.shopIsPostedOnce": "app",
            "tst_applogin.x": "app", "tst_applybuyout": "unit", "tst_appsettings": "unit",
            "tst_mainwindow": "window", "tst_golden": "data", "drive_mcp": "check"})


if __name__ == "__main__":
    unittest.main()
