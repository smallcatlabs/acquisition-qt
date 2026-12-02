#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Tom Holz
"""Write every reply that Acquisition user stores hold to a directory (#246, #560).

The user store keeps the `stash` / `character` object of every reply exactly
as the API sent it (F62), so a store that has been refreshed is a capture.
This script writes each of them to a JSON file of its own, with character
names replaced, into a new directory outside the repository:

    python3 -I tests/export_replies.py <out-dir> <userstore.db> [<userstore.db> ...]

It chooses nothing and says nothing about what the replies hold. The corpus
tools read the directory (BUILD.md, "Real replies"), and a reply that shows
something the application gets wrong is cut from it into
tests/fixtures/payloads or tests/fixtures/scenes.

Only stores copied out of, or created outside, the platform's
application-data location: never point this at a real Acquisition data
directory.

What is changed: a character's name becomes ExampleCharacter<n>, and nothing
else, except that a reply is written back out by a JSON library, so the
spelling of a number can differ (20.00 becomes 20.0). Notes, tab names and
item ids are the account's own and stay.

The scrub is checked, not assumed: the files are read back, and if a
character's name or the account's is found in one, in any spelling of upper
and lower case, the script says which files and fails. Nothing of such a
file goes into the repository until the place is found.
"""

import collections
import json
import pathlib
import re
import sqlite3
import sys

REPOSITORY = pathlib.Path(__file__).resolve().parents[1]


def open_store(path):
    # '#' in an account name would start a URI fragment.
    return sqlite3.connect("file:" + str(path).replace("#", "%23") + "?mode=ro", uri=True)


def main(out, store_paths):
    out = pathlib.Path(out).resolve()
    if out == REPOSITORY or REPOSITORY in out.parents:
        sys.exit(f"{out} is inside the repository: the replies of a store are not committed")
    if out.exists() and any(out.iterdir()):
        sys.exit(f"{out} is not empty: files of an earlier export would pass for this one's")

    names = set()  # every character and account name seen, for the check
    replies = []  # (file name without its number, reply)
    for path in store_paths:
        account = re.fullmatch(r"userstore-(.*)\.db", pathlib.Path(path).name)
        if not account:
            sys.exit(f"not a user store file name: {pathlib.Path(path).name}")
        if not pathlib.Path(path).is_file():
            sys.exit(f"there is no such store: {path}")
        names.add(account.group(1))
        names.add(account.group(1).split("#")[0])
        db = open_store(path)
        for (name,) in db.execute("select name from characters"):
            names.add(name)
        for league, text in db.execute(
            "select league, json_data from stashes where json_data is not null"
            " order by league, stash_index, id"
        ):
            reply = json.loads(text)
            slot = re.sub(r"[^A-Za-z0-9-]", "", f"stash-{league}-{reply['type']}")
            replies.append((slot, reply))
        for (text,) in db.execute(
            "select json_data from characters where json_data is not null order by id"
        ):
            replies.append(("character", json.loads(text)))
    names.discard("")

    out.mkdir(parents=True, exist_ok=True)
    serial = collections.Counter()
    for slot, reply in replies:
        serial[slot] += 1
        if slot == "character":
            reply["name"] = f"ExampleCharacter{serial[slot]}"
        text = json.dumps(reply, ensure_ascii=False, indent=1) + "\n"
        (out / f"{slot}-{serial[slot]}.json").write_text(text, encoding="utf-8")

    written = sorted(out.glob("*.json"))
    if len(written) != len(replies):
        sys.exit(f"the stores hold {len(replies)} replies and {len(written)} files are there")
    leaks = []
    for path in written:
        text = path.read_text(encoding="utf-8").lower()
        found = sum(text.count(name.lower()) for name in names)
        if found:
            leaks.append(f"{path.name} ({found})")
    print(f"{len(written)} files in {out}, {len(names)} names checked")
    if leaks:
        sys.exit(
            "a character or account name is found in: "
            + ", ".join(leaks)
            + " (how often, in brackets). The files were written; take nothing from these"
            " into the repository until you know where the name stands"
        )


if __name__ == "__main__":
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    main(sys.argv[1], sys.argv[2:])
