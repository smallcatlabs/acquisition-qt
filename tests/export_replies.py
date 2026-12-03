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
tests/fixtures/payloads or tests/fixtures/scenes (tests/cut_replies.py).

Only stores copied out of, or created outside, the platform's
application-data location: never point this at a real Acquisition data
directory. A store or an output directory under one of the platform's data
directories is refused before anything is opened, as a live run refuses
them (tests/liveguards.h).

What is changed: a character's name becomes ExampleCharacter<n>, and nothing
else, except that a reply is written back out by a JSON library, so the
spelling of a number can differ (20.00 becomes 20.0). Notes, tab names and
item ids are the account's own and stay.

The scrub is checked: the files are read back, and if a character's name
or the account's is found in one or in its file name, in any spelling of
upper and lower case, the script says which files and fails. A character's
names are the one the store lists and the one its stored reply carries,
which differ after a rename until the character is fetched again. Nothing
of such a file goes into the repository until the place is found.

The refusals and the check catch a slip. They prove nothing: a name spelled
another way is not found, and a store can be reached in ways no comparison
of paths sees. Whoever runs this keeps the rule about real data
directories, and whoever takes a reply into the repository reads what they
commit.
"""

import collections
import json
import os
import pathlib
import re
import sqlite3
import sys

REPOSITORY = pathlib.Path(__file__).resolve().parents[1]


def platform_data_roots():
    """The directories a user's real Acquisition data lives under."""
    home = pathlib.Path.home()
    # The platform's own places always, and with them the ones the
    # environment names: the application may have run in another environment
    # than this script does.
    if sys.platform == "win32":
        found = [home / "AppData/Local", home / "AppData/Roaming", "C:/ProgramData"]
        found += [os.environ.get(name) for name in ("LOCALAPPDATA", "APPDATA", "PROGRAMDATA")]
    elif sys.platform == "darwin":
        found = [home / "Library/Application Support", "/Library/Application Support"]
    else:
        found = [home / ".local/share", "/usr/local/share", "/usr/share"]
        found += [os.environ.get("XDG_DATA_HOME")]
        found += (os.environ.get("XDG_DATA_DIRS") or "").split(":")
    return [pathlib.Path(root).resolve() for root in found if root]


def under(path, root):
    """Whether `path` is `root` or inside it; both with their symbolic links
    resolved. Without regard to case, as the live guards compare: a volume
    may not tell upper case from lower, and refusing a directory that only
    looks like a forbidden one costs nothing."""
    parts = [part.lower() for part in path.parts]
    root_parts = [part.lower() for part in root.parts]
    return parts[: len(root_parts)] == root_parts


def refuse_platform_data(path):
    """`path` with its symbolic links resolved; stops if that is under one of
    the platform's data directories. The resolved path is the only one used
    afterwards: what is checked is what is opened."""
    resolved = pathlib.Path(path).resolve()
    for root in platform_data_roots():
        if under(resolved, root):
            sys.exit(
                f"{path} is under {root}, where real Acquisition data lives:"
                " nothing there is read or written; work on a copy made elsewhere"
            )
    return resolved


def open_store(path):
    # Read-only needs a URI, and as_uri() writes one for exactly this path:
    # a '#' in an account name, or a '%' or '?' in a directory's, is escaped.
    return sqlite3.connect(path.as_uri() + "?mode=ro", uri=True)


def main(out, store_paths):
    # Every refusal comes before a store is opened or a file is written.
    out = refuse_platform_data(out)
    if under(out, REPOSITORY):
        sys.exit(f"{out} is inside the repository: the replies of a store are not committed")
    if out.exists() and any(out.iterdir()):
        sys.exit(f"{out} is not empty: files of an earlier export would pass for this one's")
    stores = []  # (path, account)
    for given in store_paths:
        path = refuse_platform_data(given)
        # The account is in the name of the file that is opened, not in the
        # name of a link to it.
        account = re.fullmatch(r"userstore-(.*)\.db", path.name)
        if not account:
            sys.exit(f"not a user store file name: {path.name}")
        if not path.is_file():
            sys.exit(f"there is no such store: {path}")
        stores.append((path, account.group(1)))

    os.umask(0o077)  # what is written is the account's: for its owner only
    out.mkdir(parents=True, exist_ok=True)
    out.chmod(0o700)
    names = set()  # every character and account name seen, for the check
    serial = collections.Counter()  # by file name without its number

    def write(slot, reply):
        serial[slot] += 1
        text = json.dumps(reply, ensure_ascii=False, indent=1) + "\n"
        (out / f"{slot}-{serial[slot]}.json").write_text(text, encoding="utf-8")

    # A reply is written as it is read: nothing compares one with another.
    for path, account in stores:
        names.add(account)
        names.add(account.split("#")[0])
        db = open_store(path)
        for (name,) in db.execute("select name from characters"):
            names.add(name)
        for league, text in db.execute(
            "select league, json_data from stashes where json_data is not null"
            " order by league, stash_index, id"
        ):
            reply = json.loads(text)
            write(re.sub(r"[^A-Za-z0-9-]", "", f"stash-{league}-{reply['type']}"), reply)
        for (text,) in db.execute(
            "select json_data from characters where json_data is not null order by id"
        ):
            reply = json.loads(text)
            names.add(reply.get("name"))  # the name when it was fetched
            reply["name"] = f"ExampleCharacter{serial['character'] + 1}"
            write("character", reply)
    names -= {"", None}

    written = sorted(out.glob("*.json"))
    if len(written) != sum(serial.values()):
        sys.exit(f"{sum(serial.values())} replies were written and {len(written)} files are there")
    leaks = []
    for path in written:
        # The file's name too: it carries the league's, which an account
        # can choose for a private league.
        text = (path.name + "\n" + path.read_text(encoding="utf-8")).casefold()
        found = sum(text.count(name.casefold()) for name in names)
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
