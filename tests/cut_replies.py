#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Tom Holz
"""Cut one exported reply to the items named, into a new file (#560).

A reply that shows something comes into tests/fixtures/payloads or
tests/fixtures/scenes with only the items that show it
(tests/fixtures/payloads/README.md). This script makes that cut from a file
that tests/export_replies.py wrote:

    python3 -I tests/cut_replies.py <reply.json> <cut.json> <item-id> [<item-id> ...]

What it may do is one thing: remove items from the lists of the reply that
hold items. An item stays whole or is removed whole. None is edited, and
none is moved: not within its list, not into another list, not into
another reply. Everything else of the reply is written as it was read.

The lists are the ones the application's walk reads (src/itemsfromwire.cpp):
a stash's `items`, and a character's `equipment`, `inventory`, `rucksack`,
`jewels`, `guardian`, `wickerman` and `skills`. An item is named by its
`id`; an id named twice counts once. The items named stay and the others in those
lists are removed, except that:

- An item socketed into another is part of that item (its `socketedItems`):
  removing it, or keeping it alone, would edit the item it sits in. Naming
  it keeps that item, whole, and the script says so.
- A character's `jewels` all stay, whatever is named: its
  `passives.jewel_data` describes each of them by its place. A jewel may be
  named; that changes nothing.

What the walk does not read is not cut: the `children` of a stash, which
are tabs whose items come in replies of their own. The reply of a map or unique tab's child carries the
number of its items as `metadata.items`. That number stays as the game sent
it, so after a cut it is larger than the list.

Nothing is written when:

- No id is given. This text is printed.
- <reply.json> or <cut.json> is under one of the platform's data
  directories, where real Acquisition data lives: nothing there is read or
  written. The refusal is the export's own (refuse_platform_data in
  tests/export_replies.py), made of both paths with their symbolic links
  resolved, before either is opened.
- An id named is not the id of an item in those lists, nor of an item
  socketed into one; or two items of the reply carry it. Each such id is
  said.
- Anything is at <cut.json>: a file, or a symbolic link, whether or not
  what the link names is there. A cut goes to a new file: in the sample,
  under the next free number of the reply's name. The file is created only
  if the name is still free then.
- <reply.json> is not spelled as the export spells a reply, so that its
  text changes when it is read and written back. A cut therefore differs
  from the file it was cut from by the items removed and by nothing else:
  no number is spelled another way. This also turns away a reply as the
  API sent it, on one line and with no name replaced.
- The cut is not the reply less the items removed. Before writing, the
  script reads the text it is about to write, puts back into it the items
  it removed, each at its place and taken from the text it read, and
  compares what it then has with the text it read. Putting back is all
  that is done to it, and only into the lists that are cut. So if the two
  are equal, what is written is what was read less those items; if they
  are not, the script has a defect, and says so.

This script replaces no name: the export did. Turning away a path under a
data directory, and a file the export did not spell, catches a slip and
proves nothing. Whoever runs this keeps the rule about real data
directories, and whoever takes a reply into the repository reads what they
commit.

The cut is created for its owner only: the notes, tab names and item ids
in it are the account's own. On Windows a file has no such mode, and the
cut takes the access rules of the directory it is created in.

It prints, for each list of the reply, how many items were kept and how
many removed, and the ids of the ones kept. It prints no name of an item,
no note and no tab name.
"""

import json
import os
import pathlib
import sys
import types

# The lists of a reply that hold items, as the application's one walk from a
# reply to items reads them (src/itemsfromwire.cpp): a stash's, then a
# character's.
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
# The lists that stay whole whatever is named, and what is printed of each.
WHOLE = {"jewels": "a character's jewels all stay"}
# The key of an item under which the walk finds the items socketed into it.
SOCKETED = "socketedItems"


def export_script():
    """tests/export_replies.py as a module: what the two scripts share has
    one definition, there. Read from beside this file, because with -I
    Python does not look for modules where the script is; and compiled here,
    so that running this leaves no __pycache__ beside the scripts."""
    path = pathlib.Path(__file__).resolve().with_name("export_replies.py")
    module = types.ModuleType(path.stem)
    module.__file__ = str(path)
    exec(compile(path.read_text(encoding="utf-8"), str(path), "exec"), module.__dict__)
    return module


def spell(reply):
    """A reply as text, as tests/export_replies.py writes one."""
    return json.dumps(reply, ensure_ascii=False, indent=1) + "\n"


def ids_of(item):
    """An item's id, then the ids of all that is socketed into it, as the
    walk descends."""
    yield item.get("id")
    for socketed in item.get(SOCKETED, ()):
        yield from ids_of(socketed)


def places(reply):
    """For each id in the reply's lists, the places of the items that carry
    it. An item's place is a list's name and the index, in that list, of the
    item itself or of the item it is socketed into: what is kept or removed
    is always an element of one of the lists."""
    found = {}
    for name in LISTS:
        for index, item in enumerate(reply.get(name, ())):
            for carried in ids_of(item):
                found.setdefault(carried, []).append((name, index))
    return found


def cut(reply, keep):
    """Removes from the reply's lists the items whose places are not in
    `keep`, and gives the places it removed from. Nothing else changes a
    reply, and deleting an element of a list is all this does."""
    removed = []
    for name in LISTS:
        if name in WHOLE:
            continue
        items = reply.get(name, [])
        for index in reversed(range(len(items))):
            if (name, index) not in keep:
                del items[index]
                removed.append((name, index))
    return sorted(removed)


def create(path, text):
    """Writes `text` to a new file at `path`, as tests/export_replies.py
    writes a reply's text, and for its owner only: what is written is the
    account's. One call makes the file, fails if anything is at the path,
    and says who may read the file. The export asks for that through the
    process's mask. The mode is asked for here instead, where the file is
    made, because the cut goes into a directory that is already there: if
    that directory has a default ACL the mask is not used, and a mode given
    at creation still holds."""
    flags = os.O_WRONLY | os.O_CREAT | os.O_EXCL
    # Where the system knows text files, the descriptor is not one: the
    # line ends are written once, by Python, as open() writes them.
    flags |= getattr(os, "O_BINARY", 0)
    with os.fdopen(os.open(path, flags, 0o600), "w", encoding="utf-8") as file:
        file.write(text)


def is_cut_of(written, read, removed):
    """Whether the text `written` is the text `read` less the items at the
    places `removed`. Both texts are read anew, so nothing here is the reply
    that `cut` worked on. The items are put back from `read`, each at its
    place, and the texts are compared, so that the order of keys and the
    spelling of every value count. Putting back is all that is done, and
    only into the lists that are cut: if the texts are equal, no item that
    was written is edited or moved, and nothing else of the reply differs."""
    original, result = json.loads(read), json.loads(written)
    try:
        for name, index in sorted(removed):
            if name not in LISTS or name in WHOLE:
                return False
            result[name].insert(index, original[name][index])
    except (AttributeError, IndexError, KeyError, TypeError):
        return False
    return spell(result) == read


def main(source, out, ids):
    # Both refusals come before a file is read or written. Each gives the
    # path with its symbolic links resolved, the only one used afterwards:
    # what is checked is what is opened.
    refuse_platform_data = export_script().refuse_platform_data
    named_out = out
    source, out = refuse_platform_data(source), refuse_platform_data(out)
    # Whether the name is free is asked of the name as it was given. Of the
    # resolved path it is another question: a link to a file that is not
    # there resolves to a free path, and the cut would go where the link
    # points.
    taken = (
        f"{named_out} exists: nothing is written. A cut goes to a new file; in"
        " the sample, under the next free number of the reply's name"
    )
    if os.path.lexists(named_out):
        sys.exit(taken)
    read = source.read_text(encoding="utf-8")
    reply = json.loads(read)
    if spell(reply) != read:
        sys.exit(
            f"{source} is not spelled as tests/export_replies.py spells a reply:"
            " read and written back, its text changes. Nothing is written: give a"
            " file the export wrote, or one that was cut from such a file"
        )

    found = places(reply)
    ids = list(dict.fromkeys(ids))  # each once, in the order given
    faults = [f"no item has the id {named}" for named in ids if named not in found]
    faults += [
        f"{len(found[named])} items have the id {named}"
        for named in ids
        if len(found.get(named, ())) > 1
    ]
    if faults:
        sys.exit(f"{source}: " + "; ".join(faults) + ". Nothing is written")

    keep = set()
    socketed = []  # what is said of each id named that is a socketed item's
    for named in ids:
        (place,) = found[named]
        keep.add(place)
        name, index = place
        holder = reply[name][index].get("id")
        if holder != named:
            socketed.append(f"{named} is socketed in {holder}, which is kept whole")

    removed = cut(reply, keep)
    written = spell(reply)
    if not is_cut_of(written, read, removed):
        sys.exit(
            "the cut is not the reply less the items removed: nothing is written."
            " This is a defect of tests/cut_replies.py"
        )
    try:
        create(out, written)
    except FileExistsError:  # it has come to be there since the name was looked at
        sys.exit(taken)

    for line in socketed:
        print(line)
    for name in LISTS:
        if name not in reply:
            continue
        gone = sum(1 for held, _ in removed if held == name)
        why = f" ({WHOLE[name]})" if name in WHOLE else ""
        print(f"{name}: {len(reply[name])} kept, {gone} removed{why}")
        for item in reply[name]:
            print(f"  {item.get('id')}")


if __name__ == "__main__":
    if len(sys.argv) < 4:
        sys.exit(__doc__)
    main(sys.argv[1], sys.argv[2], sys.argv[3:])
