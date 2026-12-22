#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Tom Holz
"""Compares the libraries CMake fetches with what their projects publish (#671).

    watch-dependencies.py [--issue OWNER/REPO]

The pins are read from CMakeLists.txt. For each library this reports:

- a tag that no longer names the pinned commit;
- a release newer than the pin, by its tag (pre-releases are left out);
- an advisory its repository published, unless the pin has the fix, and a
  vulnerability OSV lists for the pinned commit. Finding none is weak
  evidence: a project may publish none, and OSV may not follow it.

It prints the findings. With --issue it also keeps them in one issue of that
repository, which needs GITHUB_TOKEN. The issue gets a comment, and is opened
again if it was closed, only when there is a finding it does not list yet.

It fails when it could not check everything, and then changes no issue. A
finding is not a failure. tests/test_watch_dependencies.py tests it.
"""

import argparse
import json
import os
import pathlib
import re
import subprocess
import time
import typing
import urllib.error
import urllib.request

CMAKELISTS = pathlib.Path(__file__).resolve().parents[2] / "CMakeLists.txt"
GITHUB = "https://api.github.com/repos"
OSV = "https://api.osv.dev/v1/query"
PAGE = 100
TITLE = "Fetched libraries: new releases and advisories"
INTRO = """\
The `Dependencies` workflow keeps this list. It compares the libraries pinned in `CMakeLists.txt` with what their projects publish, once a week.

Close this issue to set the list aside. It opens again, with a comment, when there is something new, and closes by itself when nothing is left.
"""


class Pin(typing.NamedTuple):
    name: str
    url: str
    commit: str
    tag: str

    @property
    def repository(self):
        return self.url.removeprefix("https://github.com/").removesuffix(".git")


def version(tag):
    """The numbers of a release's tag, or None for any other tag."""
    if re.fullmatch(r"v?\d+(\.\d+)+", tag):
        return numbers(tag.removeprefix("v"))
    return None


def numbers(text):
    return tuple(int(n) for n in text.split("."))


def read_pins(text):
    pins = []
    for block in re.findall(r"^[ \t]*FetchContent_Declare\(([^)]*)\)", text, re.MULTILINE):
        name = block.split()[0]
        url = re.search(r"^\s*GIT_REPOSITORY\s+(https://github\.com/\S+)$", block, re.MULTILINE)
        tag = re.search(r"^\s*GIT_TAG\s+([0-9a-f]{40}) # (\S+)$", block, re.MULTILINE)
        if not url or not tag or not version(tag[2]):
            raise SystemExit(
                f"{name} is not pinned as this script reads it: a GIT_REPOSITORY on "
                "https://github.com, and GIT_TAG <commit> # <release tag>."
            )
        pins.append(Pin(name, url[1], tag[1], tag[2]))
    if not pins:
        raise SystemExit("No FetchContent_Declare( was found.")
    return pins


def whole_page(reply):
    if len(reply) >= PAGE:
        raise SystemExit(f"GitHub listed {PAGE} or more; this script reads one page.")
    return reply


def has_fix(pin, advisory):
    """Whether the pin is at or past every version the advisory says is patched.

    The field is free text, as in "1.6.59, 1.8.0 (trunk)", and can be empty.
    What cannot be read counts as not fixed.
    """
    fixes = [
        re.findall(r"\d+(?:\.\d+)+", v["patched_versions"] or "")
        for v in advisory["vulnerabilities"]
    ]
    return bool(fixes) and all(
        found and all(numbers(f) <= version(pin.tag) for f in found) for found in fixes
    )


def find(pins, ls_remote, request):
    """One line for each finding. A line is also how a finding is known again."""
    lines = []
    for pin in pins:
        # An annotated tag has a second line, ending in ^{}: its commit.
        tags = {}
        for line in ls_remote(pin.url).splitlines():
            commit, ref = line.split("\t")
            tags[ref.removeprefix("refs/tags/").removesuffix("^{}")] = commit

        if pin.tag not in tags:
            lines.append(
                f"**{pin.name}**: the tag {pin.tag} is gone. The pin is {pin.commit}."
            )
        elif tags[pin.tag] != pin.commit:
            lines.append(
                f"**{pin.name}**: the tag {pin.tag} names {tags[pin.tag]}, "
                f"and the pin is {pin.commit}."
            )

        newest = max(filter(version, tags), key=version, default=pin.tag)
        if version(newest) > version(pin.tag):
            lines.append(
                f"**{pin.name}**: {newest} is out, and the pin is {pin.tag}. "
                f"https://github.com/{pin.repository}/releases"
            )

        known = set()
        advisories = whole_page(
            request("GET", f"{GITHUB}/{pin.repository}/security-advisories?per_page={PAGE}")
        )
        for advisory in advisories:
            if advisory["withdrawn_at"] or has_fix(pin, advisory):
                continue
            known |= {advisory["ghsa_id"], advisory["cve_id"]}
            lines.append(
                f"**{pin.name}**: an advisory may affect {pin.tag}. "
                f"https://github.com/{pin.repository}/security/advisories/{advisory['ghsa_id']}"
            )
        for vulnerability in request("POST", OSV, {"commit": pin.commit}).get("vulns", []):
            names = {vulnerability["id"], *(vulnerability.get("aliases") or [])}
            if not names & known:
                lines.append(
                    f"**{pin.name}**: OSV lists a vulnerability for {pin.tag}. "
                    f"https://osv.dev/vulnerability/{vulnerability['id']}"
                )
            known |= names
    return lines


def listed(lines):
    return "".join(f"- {line}\n" for line in lines)


def tell(repo, lines, request):
    """Brings the repository's one issue in line with the findings."""
    issues = f"{GITHUB}/{repo}/issues"
    # Oldest first, so that later issues of the bot cannot push it off the page.
    mine = request(
        "GET",
        f"{issues}?creator=github-actions%5Bbot%5D&state=all"
        f"&sort=created&direction=asc&per_page={PAGE}",
    )
    issue = next((i for i in mine if i["title"] == TITLE), None)
    body = f"{INTRO}\n{listed(lines) or 'Nothing is left.'}"
    if issue is None:
        if lines:
            request("POST", issues, {"title": TITLE, "body": body, "labels": ["area:build-ci"]})
        return

    url = f"{issues}/{issue['number']}"
    said = [
        line.removeprefix("- ")
        for line in (issue["body"] or "").splitlines()
        if line.startswith("- ")
    ]
    new = [line for line in lines if line not in said]
    if new:
        # The comment goes first: if the next request fails, next week's run
        # says it twice and not never.
        request("POST", f"{url}/comments", {"body": f"New:\n\n{listed(new)}"})
        request("PATCH", url, {"body": body, "state": "open"})
    elif not lines and said:
        request("PATCH", url, {"body": body, "state": "closed"})
    elif lines != said:
        request("PATCH", url, {"body": body})


def ls_remote(url):
    return subprocess.run(
        ["git", "ls-remote", "--tags", url], check=True, capture_output=True, text=True
    ).stdout


def request(method, url, body=None):
    headers = {"Content-Type": "application/json", "User-Agent": "watch-dependencies"}
    token = os.environ.get("GITHUB_TOKEN")
    if token and url.startswith(GITHUB):
        headers["Authorization"] = f"Bearer {token}"
    data = None if body is None else json.dumps(body).encode()
    # What only asks is tried again after a failure on the way or in the server.
    tries = 3 if method == "GET" or url == OSV else 1
    while True:
        tries -= 1
        try:
            call = urllib.request.Request(url, data, headers, method=method)
            with urllib.request.urlopen(call, timeout=30) as reply:
                return json.load(reply)
        except urllib.error.URLError as error:
            if tries == 0 or getattr(error, "code", 500) < 500:
                raise SystemExit(f"{method} {url}: {error}") from error
            time.sleep(10)


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--issue", metavar="OWNER/REPO", help="keep the findings in one issue")
    args = parser.parse_args()

    pins = read_pins(CMAKELISTS.read_text(encoding="utf-8"))
    lines = find(pins, ls_remote, request)
    print(f"Checked {', '.join(f'{pin.name} {pin.tag}' for pin in pins)}.\n")
    print(listed(lines) or "Nothing to report.")
    if args.issue:
        tell(args.issue, lines, request)


if __name__ == "__main__":
    main()
