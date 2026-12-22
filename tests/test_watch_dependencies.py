#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Tom Holz
"""Tests of .github/scripts/watch-dependencies.py (#671). ctest runs them as
`watch_dependencies`:

    python3 -I tests/test_watch_dependencies.py

Nothing here uses the network. `Upstream` stands for git, GitHub and OSV, and
holds what they answered on 2026-12-22, cut to the fields the script reads.
"""

import contextlib
import copy
import importlib.util
import io
import pathlib
import unittest

ROOT = pathlib.Path(__file__).resolve().parent.parent
SCRIPT = ROOT / ".github" / "scripts" / "watch-dependencies.py"
REPO = "smallcatlabs/acquisition-qt"

spec = importlib.util.spec_from_file_location("watch_dependencies", SCRIPT)
watch = importlib.util.module_from_spec(spec)
spec.loader.exec_module(watch)

QCORO = "https://github.com/qcoro/qcoro.git"
SPDLOG = "https://github.com/gabime/spdlog.git"
QCORO_TAG_OBJECT = "d1b52b5db2ff9560185c39a4ed9f944dc610c235"
QCORO_COMMIT = "98f23d8d8d67e9e24217d268927faec97c713fb0"
SPDLOG_COMMIT = "79524ddd08a4ec981b7fea76afd08ee05f83755d"
OTHER_COMMIT = "740313523edd50e3a0cfe2f8f931e893ed7423a5"

PINS = f"""
include(FetchContent)
# FetchContent_Declare( in a comment is not a pin.
if(NOT TARGET QCoro6::Core)
    FetchContent_Declare(
        qcoro
        GIT_REPOSITORY {QCORO}
        GIT_TAG        {QCORO_COMMIT} # v0.13.0
        GIT_SHALLOW    TRUE
    )
    FetchContent_MakeAvailable(qcoro)
endif()
FetchContent_Declare(
    spdlog
    GIT_REPOSITORY {SPDLOG}
    GIT_TAG        {SPDLOG_COMMIT} # v1.17.0
    GIT_SHALLOW    TRUE
)
"""


def advisory(ghsa, cve, patched, withdrawn=None):
    return {
        "ghsa_id": ghsa,
        "cve_id": cve,
        "state": "published",
        "withdrawn_at": withdrawn,
        "vulnerabilities": [{"patched_versions": p} for p in patched],
    }


class Upstream:
    def __init__(self):
        self.tags = {
            QCORO: {
                "v0.12.0": OTHER_COMMIT,
                "v0.13.0": QCORO_TAG_OBJECT,
                "v0.13.0^{}": QCORO_COMMIT,
            },
            SPDLOG: {"v1.9.2": OTHER_COMMIT, "v1.17.0": SPDLOG_COMMIT},
        }
        self.advisories = {}
        self.osv = {}
        self.issues = []
        self.comments = []
        self.writes = 0

    def ls_remote(self, url):
        return "".join(f"{c}\trefs/tags/{t}\n" for t, c in self.tags[url].items())

    def request(self, method, url, body=None):
        if url == "https://api.osv.dev/v1/query":
            return self.osv.get(body["commit"], {})
        path = url.removeprefix("https://api.github.com/repos/").split("?")[0]
        if path.endswith("/security-advisories"):
            assert method == "GET"
            return self.advisories.get(path.removesuffix("/security-advisories"), [])
        if (method, path) == ("GET", f"{REPO}/issues"):
            assert "state=all" in url and "creator=github-actions%5Bbot%5D" in url
            return copy.deepcopy(self.issues)
        self.writes += 1
        if (method, path) == ("POST", f"{REPO}/issues"):
            self.issues.append({"number": len(self.issues) + 1, "state": "open", **body})
            return {}
        number = int(path.split("/")[3])
        if method == "POST" and path.endswith("/comments"):
            self.comments.append((number, body["body"]))
            return {}
        assert method == "PATCH", (method, url)
        self.issues[number - 1].update(body)
        return {}


class Case(unittest.TestCase):
    def setUp(self):
        self.up = Upstream()

    def find(self, text=PINS):
        return watch.find(watch.read_pins(text), self.up.ls_remote, self.up.request)

    def run_week(self, text=PINS):
        """One weekly run, and how many times it wrote to GitHub."""
        before = self.up.writes
        with contextlib.redirect_stdout(io.StringIO()):
            watch.tell(REPO, self.find(text), self.up.request)
        return self.up.writes - before


class Pins(Case):
    def test_reads_every_library_this_project_fetches(self):
        text = (ROOT / "CMakeLists.txt").read_text(encoding="utf-8")
        names = [pin.name for pin in watch.read_pins(text)]
        self.assertIn("sentry-native", names)
        self.assertEqual(len(names), text.count("FetchContent_MakeAvailable("))

    def test_reads_name_repository_commit_and_tag(self):
        self.assertEqual(
            [tuple(pin) for pin in watch.read_pins(PINS)],
            [
                ("qcoro", QCORO, QCORO_COMMIT, "v0.13.0"),
                ("spdlog", SPDLOG, SPDLOG_COMMIT, "v1.17.0"),
            ],
        )

    def test_refuses_a_library_it_cannot_read(self):
        for change in (
            (f"{SPDLOG_COMMIT} # v1.17.0", "v1.17.0"),
            (f"{SPDLOG_COMMIT} # v1.17.0", SPDLOG_COMMIT),
            (f"GIT_REPOSITORY {SPDLOG}", "URL https://example.com/spdlog.tar.gz"),
        ):
            with self.subTest(change[1]), self.assertRaisesRegex(SystemExit, "spdlog"):
                watch.read_pins(PINS.replace(*change))

    def test_refuses_a_file_without_pins(self):
        with self.assertRaises(SystemExit):
            watch.read_pins("project(acquisition)\n")


class Findings(Case):
    def test_nothing_when_all_is_as_pinned(self):
        self.assertEqual(self.find(), [])

    def test_a_comment_that_names_another_tag(self):
        [line] = self.find(PINS.replace("# v0.13.0", "# v0.12.0"))[:1]
        self.assertIn("qcoro", line)
        self.assertIn("v0.12.0", line)
        self.assertIn(QCORO_COMMIT, line)
        self.assertIn(OTHER_COMMIT, line)

    def test_a_tag_that_was_moved(self):
        self.up.tags[SPDLOG]["v1.17.0"] = OTHER_COMMIT
        [line] = self.find()
        self.assertIn(OTHER_COMMIT, line)

    def test_a_tag_that_is_gone(self):
        del self.up.tags[SPDLOG]["v1.17.0"]
        [line] = self.find()
        self.assertIn("gone", line)

    def test_a_pin_that_is_the_tag_object(self):
        [line] = self.find(PINS.replace(QCORO_COMMIT, QCORO_TAG_OBJECT))
        self.assertIn(QCORO_COMMIT, line)

    def test_a_newer_release(self):
        self.up.tags[SPDLOG].update({"v1.18.0": OTHER_COMMIT, "v1.100.1": OTHER_COMMIT})
        [line] = self.find()
        self.assertIn("v1.100.1", line)
        self.assertIn("v1.17.0", line)

    def test_no_pre_release_or_other_tag(self):
        self.up.tags[SPDLOG].update({"2.0.0-beta.1": OTHER_COMMIT, "nightly": OTHER_COMMIT})
        self.assertEqual(self.find(), [])

    # The words in patched_versions are libpng's.
    def test_an_advisory_the_pin_does_not_have_the_fix_for(self):
        for patched in (["1.17.1"], [""], [None], ["1.16.9, 1.18.0 (trunk)"], ["1.0.0", ""], []):
            with self.subTest(patched):
                self.up.advisories["gabime/spdlog"] = [
                    advisory("GHSA-qvg3-h654-xq3j", "CVE-2026-46675", patched)
                ]
                [line] = self.find()
                self.assertIn("GHSA-qvg3-h654-xq3j", line)

    def test_no_advisory_that_is_fixed_in_the_pin_or_withdrawn(self):
        self.up.advisories["gabime/spdlog"] = [
            advisory("GHSA-7wv6-48j4-hj3g", "CVE-2025-65018", ["1.16.51", "1.17.0"]),
            advisory("GHSA-g8hp-mq4h-rqm3", "CVE-2026-25646", [""], "2026-12-01T00:00:00Z"),
        ]
        self.assertEqual(self.find(), [])

    def test_a_vulnerability_osv_lists_for_the_commit(self):
        self.up.osv[SPDLOG_COMMIT] = {"vulns": [{"id": "CVE-2025-6140"}]}
        [line] = self.find()
        self.assertIn("https://osv.dev/vulnerability/CVE-2025-6140", line)

    def test_one_line_for_what_both_list(self):
        self.up.advisories["gabime/spdlog"] = [
            advisory("GHSA-qvg3-h654-xq3j", "CVE-2026-46675", [""])
        ]
        self.up.osv[SPDLOG_COMMIT] = {
            "vulns": [
                {"id": "CVE-2026-46675"},
                {"id": "OSV-2026-1", "aliases": ["GHSA-qvg3-h654-xq3j"]},
            ]
        }
        self.assertEqual(len(self.find()), 1)

    def test_a_list_that_may_be_cut_short_is_refused(self):
        self.up.advisories["gabime/spdlog"] = [
            advisory("GHSA-7wv6-48j4-hj3g", None, ["1.0"])
        ] * 100
        with self.assertRaises(SystemExit):
            self.find()


class Issue(Case):
    def release(self, tag):
        self.up.tags[SPDLOG][tag] = OTHER_COMMIT

    def test_no_issue_while_there_is_nothing_to_say(self):
        self.assertEqual(self.run_week(), 0)

    def test_the_same_finding_is_said_once(self):
        self.release("v1.18.0")
        self.assertEqual(self.run_week(), 1)
        self.assertIn("v1.18.0", self.up.issues[0]["body"])
        self.assertEqual(self.run_week(), 0)

    def test_a_closed_issue_stays_closed_until_there_is_something_new(self):
        self.release("v1.18.0")
        self.run_week()
        self.up.issues[0]["state"] = "closed"
        self.assertEqual(self.run_week(), 0)

        self.up.osv[SPDLOG_COMMIT] = {"vulns": [{"id": "CVE-2025-6140"}]}
        self.run_week()
        self.assertEqual(len(self.up.issues), 1)
        self.assertEqual(self.up.issues[0]["state"], "open")
        self.assertIn("v1.18.0", self.up.issues[0]["body"])
        [(number, comment)] = self.up.comments
        self.assertEqual(number, 1)
        self.assertIn("CVE-2025-6140", comment)
        self.assertNotIn("v1.18.0", comment)
        self.assertEqual(self.run_week(), 0)

    def test_a_finding_that_is_gone_leaves_without_a_comment(self):
        self.release("v1.18.0")
        self.up.osv[SPDLOG_COMMIT] = {"vulns": [{"id": "CVE-2025-6140"}]}
        self.run_week()
        self.up.osv.clear()
        self.run_week()
        self.assertNotIn("CVE-2025-6140", self.up.issues[0]["body"])
        self.assertEqual(self.up.issues[0]["state"], "open")
        self.assertEqual(self.up.comments, [])

    def test_the_issue_closes_when_nothing_is_left(self):
        self.release("v1.18.0")
        self.run_week()
        del self.up.tags[SPDLOG]["v1.18.0"]
        self.run_week()
        self.assertEqual(self.up.issues[0]["state"], "closed")
        self.assertEqual(self.run_week(), 0)

        self.release("v1.18.0")
        self.run_week()
        self.assertEqual(self.up.issues[0]["state"], "open")
        self.assertEqual(len(self.up.comments), 1)

    def test_another_issue_of_the_bot_is_left_alone(self):
        self.up.issues.append({"number": 1, "state": "open", "title": "Other", "body": None})
        self.release("v1.18.0")
        self.run_week()
        self.assertEqual(self.up.issues[0]["body"], None)
        self.assertEqual(len(self.up.issues), 2)


if __name__ == "__main__":
    unittest.main()
