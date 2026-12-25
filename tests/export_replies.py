#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Tom Holz
"""Write the replies of one realm that Acquisition user stores hold to a directory (#246, #560).

The user store keeps the `stash` / `character` object of every reply exactly
as the API sent it (F62), so a store that has been refreshed is a capture.
This script writes each of them to a JSON file of its own, with the names
and notes that are the account's replaced, into a new directory outside the
repository:

    python3 -I tests/export_replies.py <out-dir> <realm> <userstore.db> [<userstore.db> ...]

<realm> is the realm as the store has it: pc, sony, xbox or poe2. A
directory holds the replies of one, because what reads it reads one game's
replies with that game's data. The file of a poe2 reply says the realm
first, as the scenes' files do.

A reply whose `json_version` is not json::PAYLOAD_VERSION, which is read from
src/util/json_writers.h, is one the application does not load. It is left
out, and the script says how many were, and how many were of another realm.
Where nothing is left to write, it fails.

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

A reply is replaced and written only where every field the export reads
of it has the shape the wire types give it: lists of objects where items
and tabs stand, texts for a tab's id and name, a character's name and a
note, and a text for a stash's type, which names its file. At any other
reply the export stops, and says which reply (its kind and its place in
the order they are read, never a name), which field, and that the
directory is incomplete and is to be deleted. This is the one way out of a
store, so it writes no reply it cannot account for. The application stores
only replies its reader took (F62), and the reader takes most of these
fields in these shapes only. It is laxer about the two note fields it
skips, a list under a key the reply's own type does not name, and a stash
without a type, so a store can hold a reply the export stops at; none has
been seen. The check looks at the fields the export reads and no others:
a reply that passes can still be one the application's reader refuses.

Two checks read the files back, and the script says which files and fails
if either finds something:

- A character's name or the account's, anywhere in a file or in its name,
  in any spelling of upper and lower case. A character's names are the one
  the store lists, in any realm, and the one its stored reply carries, which
  differ after a rename until the character is fetched again; a reply that
  is left out is not read for its name. This is a search of the
  text. It does not find a name spelled another way.
- A tab's name or a note that is neither a stand-in nor a text with a "~".
  This is by field: a tab called "Maps" or "1" is also the game's text, so
  a search for it would find it in every export. It looks at the name of
  each file's reply, the name of every tab in a list called `children`, and
  every one of the three note fields, in any object at any depth; so it
  finds a note in a list of items the export does not know of, one there
  that is not a text too. It does not find a name or a note the game
  carries under another key, a text that only looks like a stand-in, or
  anything the account wrote that is in a field of another kind.

Nothing of a file either check names goes into the repository until the
place is found. Only when both find nothing is the file CHECKED put beside
the replies: tests/stale_examples.py writes from no directory without it, so
not from an export that failed or stopped. It holds when each reply was
fetched, by the name of its file, as the store has it (`json_fetched_at`): a
store keeps a tab as it was when it was last fetched, so a reply can be much
older than the export (#759).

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
PAYLOAD_VERSION_SOURCE = REPOSITORY / "src/util/json_writers.h"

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
# The file that says an export passed its checks, and when each reply was
# fetched; it is written last.
CHECKED = "CHECKED"

# Every field the export reads of a reply, with the shape the wire types give
# it: a text, a [list of one shape], or an object, whose fields are these.
# Made of the lists above, so the check goes where the replacing goes.
ITEM = dict.fromkeys(NOTES, str)
ITEM[SOCKETED] = [ITEM]
TAB = {"id": str, "name": str, **{key: [ITEM] for key in ITEM_LISTS}}
TAB["children"] = [TAB]
STASH = {**TAB, "type": str}
CHARACTER = {"name": str, **{key: [ITEM] for key in ITEM_LISTS}}
# A field that is not there, or is null, holds nothing. Only a stash's type
# has to be there: its file is named by it.
NEEDED = ("type",)
# What a value read from JSON is, in words.
KINDS = {
    type(None): "null",
    bool: "true or false",
    int: "a number",
    float: "a number",
    str: "a text",
    list: "a list",
    dict: "an object",
}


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


def payload_version():
    """The version of the replies the application loads: it compares a row's
    `json_version` with this one for equality."""
    text = PAYLOAD_VERSION_SOURCE.read_text(encoding="utf-8")
    found = re.findall(r"constexpr int PAYLOAD_VERSION = ([0-9]+);", text)
    if len(found) != 1:
        sys.exit(f"{PAYLOAD_VERSION_SOURCE} does not define PAYLOAD_VERSION once, as a number")
    return int(found[0])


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


class NotAsExpected(Exception):
    """A field of a stored reply is not in the shape the wire types give it.
    It says which field and what kind of value is there, never the value."""


def expect(value, shape, where):
    """Raises NotAsExpected at the first place where `value`, which stands
    at `where` in a reply, is not of `shape` (ITEM and the shapes after
    it). This is the only place a reply's shape is looked at: what replaces
    in a reply afterwards takes every field it reads as this passed it."""
    kind = dict if isinstance(shape, dict) else list if isinstance(shape, list) else shape
    if not isinstance(value, kind):
        raise NotAsExpected(
            f"{where or 'the reply itself'} is {KINDS[type(value)]} where {KINDS[kind]} belongs"
        )
    if kind is dict:
        for key, inner in shape.items():
            at = f"{where}.{key}" if where else key
            if value.get(key) is not None:
                expect(value[key], inner, at)
            elif key in NEEDED:
                raise NotAsExpected(f"{at} is null or not there where {KINDS[inner]} belongs")
    elif kind is list:
        for index, inner in enumerate(value):
            expect(inner, shape[0], f"{where}[{index}]")


def stored_reply(text, shape):
    """The reply a store holds as `text`, every field the export reads of
    it in its shape; raises NotAsExpected for any other."""
    try:
        reply = json.loads(text)
    except ValueError:
        raise NotAsExpected("the stored text is not JSON") from None
    expect(reply, shape, "")
    return reply


def tab_stand_in(stand_ins, tab):
    """What is written for the name of `tab`."""
    name = tab["name"]
    if stays(name):
        return name
    # A tab without an id is known by its name.
    number = stand_ins.tabs.setdefault(tab.get("id") or ("name", name), len(stand_ins.tabs) + 1)
    return f"Tab {number}" + (" " + REMOVE_ONLY if name.endswith(REMOVE_ONLY) else "")


def note_stand_in(stand_ins, note):
    """What is written for a note."""
    if stays(note):
        return note
    return f"note {stand_ins.notes.setdefault(note, len(stand_ins.notes) + 1)}"


def replace_in_item(item, stand_ins):
    for key in NOTES:
        if isinstance(item.get(key), str):
            item[key] = note_stand_in(stand_ins, item[key])
    for socketed in item.get(SOCKETED) or []:
        replace_in_item(socketed, stand_ins)


def replace_in_items(holder, stand_ins):
    """The notes of the items of a tab or of a character."""
    for key in ITEM_LISTS:
        for item in holder.get(key) or []:
            replace_in_item(item, stand_ins)


def replace_in_tab(tab, stand_ins):
    """The name of a tab, the names of the tabs under it, and the notes of
    all their items."""
    if isinstance(tab.get("name"), str):
        tab["name"] = tab_stand_in(stand_ins, tab)
    replace_in_items(tab, stand_ins)
    for child in tab.get("children") or []:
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


def main(out, realm, store_paths):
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
    version = payload_version()

    os.umask(0o077)  # what is written is the account's: for its owner only
    out.mkdir(parents=True, exist_ok=True)
    out.chmod(0o700)
    names = set()  # every character and account name seen, for the check
    serial = collections.Counter()  # by file name without its number
    left_out = collections.Counter()  # replies, by why they are not written
    fetched = {}  # when each reply was fetched, by the name of its file
    stand_ins = StandIns()
    prefix = "poe2-" if realm == "poe2" else ""

    def write(slot, reply, time):
        slot = prefix + slot
        serial[slot] += 1
        text = json.dumps(reply, ensure_ascii=False, indent=1) + "\n"
        name = f"{slot}-{serial[slot]}.json"
        (out / name).write_text(text, encoding="utf-8")
        fetched[name] = time

    def expected(text, shape, kind, number, store):
        """The reply a store holds as `text`. The export stops at one that
        is not in its shape, before anything of it is replaced or written."""
        try:
            return stored_reply(text, shape)
        except NotAsExpected as found:
            # The reply by its place, and the store too: a store's name is
            # the account's.
            sys.exit(
                f"{kind} reply {number} of store {store}, counted as they are read, is not in"
                f" the shape the wire types give it: {found}. Nothing of that reply was"
                f" written and the export stopped there: {out} is incomplete and is to be"
                " deleted"
            )

    wanted = {"realm": realm, "version": version}
    # A reply is written as it is read: nothing compares one with another.
    for place, (path, account) in enumerate(stores, 1):
        names.add(account)
        names.add(account.split("#")[0])
        db = open_store(path)
        for (name,) in db.execute("select name from characters"):
            names.add(name)
        try:
            for table in ("stashes", "characters"):
                held = db.execute(
                    f"select realm, json_version, count(*) from {table}"
                    " where json_data is not null group by realm, json_version"
                )
                for of_realm, of_version, count in held:
                    if of_realm != realm:
                        left_out["realm"] += count
                    elif of_version != version:
                        left_out["version"] += count
        except sqlite3.OperationalError as error:
            sys.exit(
                f"store {place} cannot be read: {error}. The application loads no reply of a"
                " store from before replies had a version"
            )
        stashes = db.execute(
            "select league, json_data, json_fetched_at from stashes where json_data is not null"
            " and realm = :realm and json_version = :version order by league, stash_index, id",
            wanted,
        )
        for number, (league, text, time) in enumerate(stashes, 1):
            reply = expected(text, STASH, "stash", number, place)
            replace_in_tab(reply, stand_ins)
            write(re.sub(r"[^A-Za-z0-9-]", "", f"stash-{league}-{reply['type']}"), reply, time)
        characters = db.execute(
            "select json_data, json_fetched_at from characters where json_data is not null"
            " and realm = :realm and json_version = :version order by id",
            wanted,
        )
        for number, (text, time) in enumerate(characters, 1):
            reply = expected(text, CHARACTER, "character", number, place)
            names.add(reply.get("name"))  # the name when it was fetched
            reply["name"] = f"ExampleCharacter{serial[prefix + 'character'] + 1}"
            replace_in_items(reply, stand_ins)
            write("character", reply, time)
        db.close()
    names -= {"", None}

    if not serial:
        sys.exit(
            f"no reply was written: {left_out['version']} are of another version, and"
            f" {left_out['realm']} of another realm than {realm}"
        )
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
        found = fields_left(json.loads(read), path.name.startswith(prefix + "stash-"))
        if found:
            left.append(f"{path.name} ({found})")
    print(f"{len(written)} files in {out}, {len(names)} names checked")
    print(
        f"{left_out['version']} replies of another version were left out, and"
        f" {left_out['realm']} of another realm"
    )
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
    (out / CHECKED).write_text(json.dumps(fetched, indent=1) + "\n", encoding="utf-8")


if __name__ == "__main__":
    if len(sys.argv) < 4:
        sys.exit(__doc__)
    main(sys.argv[1], sys.argv[2], sys.argv[3:])
