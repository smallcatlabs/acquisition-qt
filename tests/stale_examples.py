#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Tom Holz
"""List the items of the reply sample that an export holds differently, and
write the ones named anew (#705).

    python3 -I tests/stale_examples.py <replies-dir> <sample-dir> [<day> <item-id> ...]

<replies-dir> is an export (tests/export_replies.py), and <sample-dir> is
tests/fixtures/payloads (its README.md, "Refreshed").

An export is not newer than the sample because it was made today: a store
keeps a tab as it was when it was last fetched, which can be long ago (#759).
So each line says the day the export's reply was fetched, and an item is
written only from a reply fetched after <day> (YYYY-MM-DD), the day the
sample's file was last cut or refreshed.

Without an id it writes nothing. Each item of the sample whose id the export
holds is compared with the export's, and each that differs is a line: its
file, its id, the keys that differ ("+" before one only the export has, "-"
before one only the sample has), and the export's file with its day. Which of
them is worth refreshing is the reader's to say: an item the player moved, or a
stack that grew, differs too. An item the export does not hold is counted and not listed: it
may be another account's or a legacy item, and it stays as what an old store
may hold.

An item socketed in another is compared by itself; the other one differs in
`socketedItems` only when what is socketed in it is not the same items. A note
without a "~" is the export's stand-in, whose number says nothing, so two of
them are equal.

With ids, the item of the export is written in the place of the sample's,
whole, and nothing else of the reply changes. An id of a socketed item stands
for the item it is socketed in. Nothing at all is written if one of the ids
cannot be:

- the directory is not an export that passed its checks, which has the file
  CHECKED: a name or a note of the account can stand in any other;
- the export's reply was not fetched after <day>, or the export does not say
  when it was;
- the sample does not hold it, or the export does not, or holds it twice;
- the export has the item in another list of a reply, or socketed;
- it is one of a character's `jewels`, which its `passives.jewel_data`
  describes by their places: cut that character again (tests/cut_replies.py);
- the sample's file is not spelled as the export spells a reply, so that more
  than the item would change.

It prints no name of an item, no note and no tab name.
"""

import datetime
import json
import pathlib
import sys

# With -I Python does not look for modules where the script is.
sys.dont_write_bytecode = True
sys.path.append(str(pathlib.Path(__file__).resolve().parent))
import cut_replies  # noqa: E402

EXPORT = cut_replies.export_script()
SOCKETED = cut_replies.SOCKETED


def replies_of(directory):
    """The replies of a directory, by their files."""
    # The export's own refusal: real Acquisition data is not read.
    paths = sorted(EXPORT.refuse_platform_data(directory).glob("*.json"))
    if not paths:
        sys.exit(f"{directory} holds no reply")
    return {path: json.loads(path.read_text(encoding="utf-8")) for path in paths}


def fetch_days(directory):
    """The day each reply of an export was fetched, by the name of its file,
    or None if the export did not pass its checks. An export made before the
    days were kept has an empty file."""
    path = pathlib.Path(directory) / EXPORT.CHECKED
    if not path.is_file():
        return None
    times = json.loads(path.read_text(encoding="utf-8") or "{}")
    return {name: time[:10] for name, time in times.items() if time}


def with_socketed(item):
    """An item, then all that is socketed into it."""
    yield item
    for socketed in item.get(SOCKETED) or ():
        yield from with_socketed(socketed)


def items_of(replies):
    """Every element of every list of items: its file, the list's name, its
    index there, and the item."""
    for path, reply in replies.items():
        for name in cut_replies.LISTS:
            for index, item in enumerate(reply.get(name) or ()):
                yield path, name, index, item


def comparable(item):
    """The item's values by key, as texts: 1, 1.0 and true are not equal."""
    values = dict(item)
    for key in EXPORT.NOTES:
        if isinstance(values.get(key), str) and not EXPORT.stays(values[key]):
            values[key] = "note"
    if SOCKETED in values:
        values[SOCKETED] = [socketed.get("id") for socketed in values[SOCKETED] or ()]
    return {key: json.dumps(value, sort_keys=True) for key, value in values.items()}


def differences(old, new):
    """The keys in which the sample's item and the export's differ."""
    old, new = comparable(old), comparable(new)
    return [
        ("" if key in old and key in new else "+" if key in new else "-") + key
        for key in sorted(old.keys() | new.keys())
        if old.get(key) != new.get(key)
    ]


def list_stale(sample, fresh, days):
    held = {}  # by id, the file and the item of each place in the export
    for path, _, _, holder in items_of(fresh):
        for item in with_socketed(holder):
            held.setdefault(item.get("id"), []).append((path, item))
    compared = stale = absent = 0
    for path, _, _, holder in items_of(sample):
        for item in with_socketed(holder):
            if not item.get("id") or item["id"] not in held:
                absent += 1
                continue
            compared += 1
            found = [(where, differences(item, new)) for where, new in held[item["id"]]]
            stale += any(keys for _, keys in found)
            for where, keys in found:
                if keys:
                    day = days.get(where.name, "no fetch time")
                    print(f"{path.name}  {item['id']}  {', '.join(keys)}  [{where.name}, {day}]")
    print(f"{stale} of {compared} items differ; {absent} more are not in the export")


def refresh(sample, fresh, days, after, ids):
    held = {}  # by id, the list, the item and the day of each place in the export
    for path, name, _, item in items_of(fresh):
        held.setdefault(item.get("id"), []).append((name, item, (days or {}).get(path.name)))
    faults = [] if days is not None else ["the replies are not of an export that passed its checks"]
    places = {}  # each once, though two ids can stand for one item
    for named in ids:
        found = [
            (path, name, index, holder)
            for path, name, index, holder in items_of(sample)
            if any(item.get("id") == named for item in with_socketed(holder))
        ]
        if not found:
            faults.append(f"the sample has no item {named}")
        for path, name, index, holder in found:
            new = held.get(holder.get("id"), [])
            if name in cut_replies.WHOLE:
                faults.append(f"{named} is in {name}, which are described by their places")
            elif [where for where, _, _ in new] != [name]:
                there = ", ".join(where for where, _, _ in new) or "no list"
                faults.append(f"{holder.get('id')} is in {name}, and in the export in {there}")
            elif new[0][2] is None:
                faults.append(f"{holder.get('id')} has no fetch time in the export")
            elif new[0][2] <= after:
                faults.append(f"{holder.get('id')} was fetched on {new[0][2]}, not after {after}")
            else:
                places[path, name, index] = new[0][1]
    for path in sorted({path for path, _, _ in places}):
        if cut_replies.spell(sample[path]) != path.read_text(encoding="utf-8"):
            faults.append(f"{path.name} is not spelled as the export spells a reply")
    if faults:
        sys.exit("; ".join(faults) + ". Nothing is written")

    for (path, name, index), item in places.items():
        sample[path][name][index] = item
        print(f"{path.name}  {item['id']}  written")
    for path in sorted({path for path, _, _ in places}):
        path.write_bytes(cut_replies.spell(sample[path]).encode("utf-8"))


def main(replies_dir, sample_dir, named):
    if named:
        after, *ids = named
        try:
            # Days are compared as texts, so a day has to be spelled in full.
            whole = str(datetime.datetime.strptime(after, "%Y-%m-%d").date()) == after
        except ValueError:
            whole = False
        if not (whole and ids):
            sys.exit("what is to be written is named by a day (YYYY-MM-DD) and then the ids")
    fresh, sample = replies_of(replies_dir), replies_of(sample_dir)
    days = fetch_days(replies_dir)
    if named:
        refresh(sample, fresh, days, after, ids)
    else:
        list_stale(sample, fresh, days or {})


if __name__ == "__main__":
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    main(sys.argv[1], sys.argv[2], sys.argv[3:])
