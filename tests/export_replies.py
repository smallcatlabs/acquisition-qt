#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Tom Holz
"""Write every reply that Acquisition user stores hold to a directory (#246, #560).

The user store keeps the `stash` / `character` object of every reply exactly
as the API sent it (F62), so a store that has been refreshed is a capture.
This script writes each of them to a JSON file of its own, with the names
and notes that are the account's replaced, into a new directory outside the
repository:

    python3 -I tests/export_replies.py <out-dir> <userstore.db> [<userstore.db> ...]

It chooses nothing and says nothing about what the replies hold. The corpus
tools read the directory (BUILD.md, "Real replies"), and a reply that shows
something the application gets wrong is cut from it into
tests/fixtures/payloads or tests/fixtures/scenes (tests/cut_replies.py).
This is the only way a reply leaves a store for anything that can be
shared: what it replaces is replaced here, once, and nothing that reads the
directory afterwards hides anything (#560, ruled 2026-12-14).

Only stores copied out of, or created outside, the platform's
application-data location: never point this at a real Acquisition data
directory. A store or an output directory under one of the platform's data
directories is refused before anything is opened, as a live run refuses
them (tests/liveguards.h).

What is replaced, by field:

    a character's name   ExampleCharacter<n>
    a tab's name         Tab <n>, with an ending "(Remove-only)" kept
    an item's note       note <n>

A tab's name or a note that holds a "~" stays as it is, whole: it is
addressed to the trade site, and the application reads a price wherever
the pattern stands in one. The game writes "(Remove-only)" and the
application reads it (ItemLocation). A tab's name is the `name` of a stash
reply and of every tab under its `children`; one tab, known by its id, has
one stand-in wherever it stands. A note is one of the three fields of an
item that the game's reference calls user-generated text (NOTES), on an
item of any list the wire types name (src/poe/types), an item socketed in
another too; one text has one stand-in. The stand-ins are numbered in the
order the replies are read, which is the same for a store every time, so
two exports of one store are the same files.

Nothing else is changed: an item's name and id and the league's name stay,
a private league's too. A reply is written back out by a JSON library, so
the spelling of a number can differ (20.00 becomes 20.0).

Two checks read the files back, and the script says which files and fails
if either finds something:

- A character's name or the account's, anywhere in a file or in its name,
  in any spelling of upper and lower case. A character's names are the one
  the store lists and the one its stored reply carries, which differ after
  a rename until the character is fetched again. This is a search of the
  text. It does not find a name spelled another way.
- A tab's name or a note that is neither a stand-in nor a text with a "~".
  This is by field: a tab called "Maps" or "1" is also the game's text, so
  a search for it would find it in every export. It looks at the name of
  each file's reply, the name of every tab in a list called `children`, and
  every one of the three note fields, in any object at any depth; so it
  finds a note in a list of items the export does not know of, and one
  that is not a text, which the export does not replace. It does not
  find a name or a note the game carries under another key, a text that
  only looks like a stand-in, or anything the account wrote that is in a
  field of another kind.

Nothing of a file either check names goes into the repository until the
place is found.

The refusals and the checks catch a slip. They prove nothing: a store can
be reached in ways no comparison of paths sees, and a reply can carry the
account's text where nobody has looked. Whoever runs this keeps the rule
about real data directories, and whoever takes a reply into the repository
reads what they commit.
"""

import collections
import json
import os
import pathlib
import re
import sqlite3
import sys

REPOSITORY = pathlib.Path(__file__).resolve().parents[1]

# Where the wire types hold items (src/poe/types): a tab's list and a
# character's lists, and an item's own list of what is socketed in it.
ITEM_LISTS = (
    "items",
    "equipment",
    "skills",
    "inventory",
    "rucksack",
    "jewels",
    "guardian",
    "wickerman",
)
SOCKETED = "socketedItems"
# The fields of an item that the game's reference calls user-generated text.
NOTES = ("note", "forum_note", "flavourTextNote")
# What the game writes at the end of the name of a tab that only gives.
REMOVE_ONLY = "(Remove-only)"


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


def stays(text):
    """Whether a tab's name or a note stays as it is: one with a "~" is
    addressed to the trade site."""
    return "~" in text


class StandIns:
    """The number of each tab, by its id, and of each note, by its text, in
    the order they are first met."""

    def __init__(self):
        self.tabs = {}
        self.notes = {}


def text_at(reply, key):
    """What `reply` holds at `key`, where it is an object and holds a text
    there; else nothing. A store can hold a reply that today's reader
    refuses, and the export writes it as it is, for the audit to name."""
    value = reply.get(key) if isinstance(reply, dict) else None
    return value if isinstance(value, str) else None


def tab_stand_in(stand_ins, tab):
    """What is written for the name of `tab`."""
    name = tab["name"]
    if stays(name):
        return name
    # A tab without an id is known by its name.
    known_by = text_at(tab, "id") or ("name", name)
    number = stand_ins.tabs.setdefault(known_by, len(stand_ins.tabs) + 1)
    return f"Tab {number}" + (" " + REMOVE_ONLY if name.endswith(REMOVE_ONLY) else "")


def note_stand_in(stand_ins, note):
    """What is written for a note."""
    if stays(note):
        return note
    return f"note {stand_ins.notes.setdefault(note, len(stand_ins.notes) + 1)}"


def objects(value):
    """The objects of a list. Of a reply that today's reader refuses, with a
    number where a list belongs or a null among its items, what is not a
    list of objects is left as it is."""
    return [inner for inner in value if isinstance(inner, dict)] if isinstance(value, list) else []


def replace_in_item(item, stand_ins):
    for key in NOTES:
        if isinstance(item.get(key), str):
            item[key] = note_stand_in(stand_ins, item[key])
    for socketed in objects(item.get(SOCKETED)):
        replace_in_item(socketed, stand_ins)


def replace_in_items(holder, stand_ins):
    """The notes of the items of a tab or of a character."""
    if not isinstance(holder, dict):
        return
    for key in ITEM_LISTS:
        for item in objects(holder.get(key)):
            replace_in_item(item, stand_ins)


def replace_in_tab(tab, stand_ins):
    """The name of a tab, the names of the tabs under it, and the notes of
    all their items."""
    if not isinstance(tab, dict):
        return
    if isinstance(tab.get("name"), str):
        tab["name"] = tab_stand_in(stand_ins, tab)
    replace_in_items(tab, stand_ins)
    for child in objects(tab.get("children")):
        replace_in_tab(child, stand_ins)


def left_as_it_was(value, stand_in):
    """Whether what a name's or a note's field holds is neither a stand-in
    nor a text with a "~". Anything but a text is neither: the export
    replaces a text, and what else such a field holds it has not read."""
    return not (isinstance(value, str) and (stays(value) or re.fullmatch(stand_in, value)))


def fields_left(value, is_tab):
    """How many names of tabs and notes in a written reply are neither a
    stand-in nor a text with a "~". Every object of the reply is looked at,
    and not only the places the export replaces in. A field that is not
    there, or is null, holds nothing."""
    found = 0
    if isinstance(value, dict):
        if is_tab and value.get("name") is not None:
            found += left_as_it_was(value["name"], r"Tab [0-9]+( \(Remove-only\))?")
        for key, inner in value.items():
            if key in NOTES:
                found += inner is not None and left_as_it_was(inner, r"note [0-9]+")
            elif key == "children" and isinstance(inner, list):
                found += sum(fields_left(child, True) for child in inner)
            else:
                found += fields_left(inner, False)
    elif isinstance(value, list):
        found += sum(fields_left(inner, False) for inner in value)
    return found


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
    stand_ins = StandIns()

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
            replace_in_tab(reply, stand_ins)
            kind = text_at(reply, "type") or "unknown"
            write(re.sub(r"[^A-Za-z0-9-]", "", f"stash-{league}-{kind}"), reply)
        for (text,) in db.execute(
            "select json_data from characters where json_data is not null order by id"
        ):
            reply = json.loads(text)
            names.add(text_at(reply, "name"))  # the name when it was fetched
            if isinstance(reply, dict):
                reply["name"] = f"ExampleCharacter{serial['character'] + 1}"
            replace_in_items(reply, stand_ins)
            write("character", reply)
        db.close()
    names -= {"", None}

    written = sorted(out.glob("*.json"))
    if len(written) != sum(serial.values()):
        sys.exit(f"{sum(serial.values())} replies were written and {len(written)} files are there")
    leaks = []
    left = []
    for path in written:
        read = path.read_text(encoding="utf-8")
        # The file's name too: it carries the league's, which an account
        # can choose for a private league.
        text = (path.name + "\n" + read).casefold()
        found = sum(text.count(name.casefold()) for name in names)
        if found:
            leaks.append(f"{path.name} ({found})")
        found = fields_left(json.loads(read), path.name.startswith("stash-"))
        if found:
            left.append(f"{path.name} ({found})")
    print(f"{len(written)} files in {out}, {len(names)} names checked")
    print(f"{len(stand_ins.tabs)} tabs and {len(stand_ins.notes)} notes have a stand-in")
    said = []
    if leaks:
        said.append("a character or account name is found in: " + ", ".join(leaks))
    if left:
        said.append("a tab's name or a note was not replaced in: " + ", ".join(left))
    if said:
        sys.exit(
            "; ".join(said)
            + " (how often, in brackets). The files were written; take nothing from these"
            " into the repository until you know where it stands"
        )


if __name__ == "__main__":
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    main(sys.argv[1], sys.argv[2:])
