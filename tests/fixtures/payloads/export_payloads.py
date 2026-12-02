#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Tom Holz
"""Export a small sample of real API replies from Acquisition user stores (#246).

The user store keeps the `stash` / `character` object of every reply exactly
as the API sent it (F62), so a store that has been refreshed is a capture.
This script reads the stash and character tables of one or more stores, picks
a small sample, replaces character and account names, and writes one JSON
file per reply into the directory it lives in, with README.md listing them.

    python3 -I export_payloads.py <userstore.db> [<userstore.db> ...]

Stores are read in the order given and earlier ones are preferred, so name
the store with the newest league first. Only stores copied out of, or
created outside, the platform's application-data location: never point this
at a real Acquisition data directory.

What is kept (maintainer's rulings, 2026-11-14 and 2026-12-01, #553):
  - one stash tab of each type, and of each role a type appears in (a parent
    with children, a child, a tab inside a folder, a plain tab), with its
    first HOME_ITEMS items;
  - a tab whose own keys, those outside its items, are not in the sample yet;
  - items so that every frame type appears FRAME_QUOTA times, every flag that
    is set on some item FLAG_QUOTA times (each as often as the stores hold
    it, if that is less), and each of these once: a key an
    item carries, at any depth; a property name on gear or a flask
    (PROPERTY_FRAMES; a gem's tag list and a currency's stack size are not
    coverage); a section of a character that holds an item; an item that
    holds others, in a stash and on a character. Also CURRENCY_QUOTA
    different currencies. An item stays in the tab or the section it was
    found in;
  - characters, while one adds any of that or a key of its own: each time
    the one that adds the most, with the first HOME_ITEMS items of each of
    its sections and those that add coverage. Its jewels are all kept: its
    `passives.jewel_data` describes each of them.
So nothing the stores hold is missing from the sample, and that is measured:
the script counts what it wrote against what the stores hold, README.md says
what is lacking ("none"), and the script stops with an error if anything is.

A frame type is the item's `frameTypeId`; the API reference calls the number
in `frameType` deprecated. An item without the id stops the script.

The whole sample is written again on every run, with other tabs, items and
characters if the stores or these rules changed. That is why no test names a
file written here: a test that asserts on a reply reads a scene
(tests/fixtures/scenes/README.md).

What is changed: character names and account names, and nothing else, except
that a reply is written back out by a JSON library after items are removed
from its lists, so the spelling of a number can differ (20.00 becomes 20.0).
"""

import collections
import json
import pathlib
import re
import sqlite3
import sys

FRAME_QUOTA = 3
FLAG_QUOTA = 2
CURRENCY_QUOTA = 8
CURRENCY_FRAME = "Currency"
PROPERTY_FRAMES = ("Normal", "Magic", "Rare", "Unique", "Foil", "SupporterFoil")  # gear, flasks
HOME_ITEMS = 2  # items kept, whatever they add, in a tab chosen for its type
# and in each section of a character
CHILD_DESCRIPTORS = 3  # entries kept in a parent tab's `children` list
# A list that is never cut: `passives.jewel_data` has an entry for each jewel,
# under the jewel's `x`.
UNCUT = ("jewels",)
# The lists of items in a reply, by its kind.
ITEM_LISTS = {
    "stash": ("items",),
    "character": (
        "equipment",
        "inventory",
        "rucksack",
        "jewels",
        "guardian",
        "wickerman",
        "skills",
    ),
}

OUT = pathlib.Path(__file__).resolve().parent


def open_store(path):
    # '#' in an account name would start a URI fragment.
    return sqlite3.connect("file:" + str(path).replace("#", "%23") + "?mode=ro", uri=True)


def role_of(reply):
    if "parent" in reply:
        return "child"
    if "children" in reply:
        return "parent"
    if "folder" in reply:
        return "in a folder"
    return "plain"


def key_paths(value, prefix):
    """Every key below `value`, as a path. List positions are not part of it,
    and a key with a digit in it is data, not a name (a node's hash, a layout
    cell "100,1", a jewel's group "expansion_12"): each of those is "#"."""
    if isinstance(value, list):
        for member in value:
            yield from key_paths(member, prefix)
    elif isinstance(value, dict):
        for key, member in value.items():
            if key == "socketedItems":
                continue  # items in their own right
            path = prefix + ("#" if any(c.isdigit() for c in key) else key)
            yield path
            yield from key_paths(member, path + ".")


def features(item, place):
    """What an item contributes to coverage. `place` is where it lies:
    "stash", the character's section, or None for an item socketed in
    another."""
    frame = item["frameTypeId"]
    found = [("frame", frame)]
    found += [("flag", key) for key, value in item.items() if value is True]
    found += [("key", path) for path in set(key_paths(item, ""))]
    if frame == CURRENCY_FRAME:
        found.append(("currency", item.get("typeLine")))
    if frame in PROPERTY_FRAMES:
        found += [("property", prop.get("name")) for prop in item.get("properties") or []]
    if place and place != "stash":
        found.append(("section", place))
    if place and item.get("socketedItems"):
        found.append(("holder", "in a stash" if place == "stash" else "on a character"))
    return found


def reply_features(kind, reply):
    """What a reply contributes outside its items: its own keys."""
    outside = {key: value for key, value in reply.items() if key not in ITEM_LISTS[kind]}
    return [(kind + " key", path) for path in set(key_paths(outside, ""))]


def placed_items(kind, reply):
    """A reply's items, each with its place: "stash" or the character's
    section."""
    for name in ITEM_LISTS[kind]:
        for item in reply.get(name) or []:
            yield (name if kind == "character" else "stash"), item


def census(replies):
    """How often each feature occurs in these (kind, reply) pairs, in the
    replies themselves and in all their items, socketed ones included."""
    count = collections.Counter()

    def add(item, place):
        count.update(features(item, place))
        for child in item.get("socketedItems", []):
            add(child, None)

    for kind, reply in replies:
        count.update(reply_features(kind, reply))
        for place, item in placed_items(kind, reply):
            add(item, place)
    return count


def distinct(count, kind):
    return sum(1 for found, _ in count if found == kind)


def quota(kind):
    """How often the sample wants a feature of this kind. Currencies have a
    quota of their own: CURRENCY_QUOTA different ones."""
    return {"frame": FRAME_QUOTA, "flag": FLAG_QUOTA}.get(kind, 1)


def lacking(count, feature):
    """How many more of the feature the sample wants, where `count` is what
    it holds."""
    kind, _ = feature
    if kind == "currency":
        return int(not count[feature] and distinct(count, "currency") < CURRENCY_QUOTA)
    return max(0, quota(kind) - count[feature])


def met(count):
    """How much of its quotas `count` has met."""
    return min(distinct(count, "currency"), CURRENCY_QUOTA) + sum(
        min(n, quota(kind)) for (kind, _), n in count.items() if kind != "currency"
    )


class Coverage:
    """What the sample holds so far, to choose by. What it holds in the end
    is counted again from the files (census)."""

    def __init__(self, count=()):
        self.count = collections.Counter(count)

    def wants(self, item, place):
        if any(lacking(self.count, feature) for feature in features(item, place)):
            return True
        return any(self.wants(child, None) for child in item.get("socketedItems", []))

    def take(self, item, place):
        self.count.update(features(item, place))
        for child in item.get("socketedItems", []):
            self.take(child, None)

    def take_reply(self, kind, reply):
        self.count.update(reply_features(kind, reply))


def cut(coverage, reply):
    """The character as the sample holds it, its sections cut; `coverage`
    counts what is kept."""
    out = dict(reply)
    coverage.take_reply("character", reply)
    for section in ITEM_LISTS["character"]:
        if not isinstance(reply.get(section), list):
            continue
        out[section] = []
        for position, item in enumerate(reply[section]):
            if section in UNCUT or position < HOME_ITEMS or coverage.wants(item, section):
                out[section].append(item)
                coverage.take(item, section)
    return out


def gain(coverage, reply):
    """How much nearer its quotas the character would bring the sample, cut
    as it would be."""
    trial = Coverage(coverage.count)
    cut(trial, reply)
    return met(trial.count) - met(coverage.count)


def main(store_paths):
    names = set()  # every character and account name seen, for the scrub
    stashes = []  # (store index, league, reply)
    characters = []  # (store index, reply)
    for index, path in enumerate(store_paths):
        account = re.fullmatch(r"userstore-(.*)\.db", pathlib.Path(path).name)
        if not account:
            sys.exit(f"not a user store file name: {pathlib.Path(path).name}")
        names.add(account.group(1))
        names.add(account.group(1).split("#")[0])
        db = open_store(path)
        for (name,) in db.execute("select name from characters"):
            names.add(name)
        for league, text in db.execute(
            "select league, json_data from stashes where json_data is not null"
            " order by league, stash_index, id"
        ):
            stashes.append((index, league, json.loads(text)))
        for (text,) in db.execute(
            "select json_data from characters where json_data is not null order by id"
        ):
            characters.append((index, json.loads(text)))

    coverage = Coverage()
    kept = {}  # id(reply) -> list of kept item positions
    replies = {}  # id(reply) -> (league, reply)

    def keep(league, reply, position):
        if id(reply) not in replies:
            replies[id(reply)] = (league, reply)
            coverage.take_reply("stash", reply)
        positions = kept.setdefault(id(reply), [])
        if position is not None and position not in positions:
            positions.append(position)
            coverage.take(reply["items"][position], "stash")

    # 1. One tab for each type and role, the first non-empty one found.
    homes = {}
    for index, league, reply in stashes:
        slot = (reply["type"], role_of(reply))
        best = homes.get(slot)
        if best is None or (not best[1].get("items") and reply.get("items")):
            homes[slot] = (league, reply)
    for league, reply in homes.values():
        keep(league, reply, None)
        for position in range(min(HOME_ITEMS, len(reply.get("items", [])))):
            keep(league, reply, position)

    # 2. Tabs whose own keys add coverage, whatever they hold.
    for _, league, reply in stashes:
        if any(lacking(coverage.count, feature) for feature in reply_features("stash", reply)):
            keep(league, reply, None)

    # 3. Items that add coverage: first from the tabs already chosen, then
    #    from any tab, so that as few tabs as possible are added.
    chosen = [value for value in replies.values()]
    for candidates in (chosen, [(league, reply) for _, league, reply in stashes]):
        for league, reply in candidates:
            for position, item in enumerate(reply.get("items", [])):
                if coverage.wants(item, "stash"):
                    keep(league, reply, position)

    # 4. Characters, while one adds coverage: each time the one that adds the
    #    most, counted as it is picked.
    picked = []
    remaining = [reply for _, reply in characters]
    while remaining:
        best = max(remaining, key=lambda reply: gain(coverage, reply))
        if not gain(coverage, best):
            break
        picked.append(cut(coverage, best) | {"name": f"ExampleCharacter{len(picked) + 1}"})
        remaining = [reply for reply in remaining if reply is not best]

    for old in OUT.glob("*.json"):
        old.unlink()
    rows = []
    written = []  # (kind, reply) as written
    serial = collections.Counter()

    def write(name, kind, reply):
        written.append((kind, reply))
        text = json.dumps(reply, ensure_ascii=False, indent=1) + "\n"
        (OUT / name).write_text(text, encoding="utf-8")
        return len(text.encode("utf-8"))

    kept_ids = {reply["id"] for _, reply in replies.values()}
    for league, reply in replies.values():
        out = dict(reply)
        total = len(reply.get("items", []))
        if "items" in reply:
            out["items"] = [reply["items"][p] for p in sorted(kept[id(reply)])]
        if "children" in reply:
            # The children that are in the sample, then others up to
            # CHILD_DESCRIPTORS, then any whose keys differ from all of those.
            mine = [c for c in reply["children"] if c["id"] in kept_ids]
            others = [c for c in reply["children"] if c["id"] not in kept_ids]
            out["children"] = []
            shapes = set()
            for child in mine + others:
                shape = frozenset(key_paths(child, ""))
                if (
                    len(out["children"]) < max(CHILD_DESCRIPTORS, len(mine))
                    or shape not in shapes
                ):
                    out["children"].append(child)
                    shapes.add(shape)
        slot = f"{league}-{reply['type']}".replace(" ", "")
        serial[slot] += 1
        name = f"stash-{slot}-{serial[slot]}.json"
        size = write(name, "stash", out)
        rows.append((name, league, reply["type"], role_of(reply), len(out.get("items", [])), total, size))

    for number, out in enumerate(picked, start=1):
        name = f"character-{number}.json"
        size = write(name, "character", out)
        items = sum(1 for _ in placed_items("character", out))
        rows.append((name, out.get("league", ""), "character", "", items, "", size))

    # The scrub is checked, not assumed: no name may survive anywhere.
    leaks = []
    for path in sorted(OUT.glob("*.json")):
        text = path.read_text(encoding="utf-8").lower()
        for name in names:
            if name and name.lower() in text:
                leaks.append(path.name)
    if leaks:
        sys.exit(
            "a character or account name survives in: "
            + ", ".join(sorted(set(leaks)))
            + " (the files were written; do not commit them)"
        )

    # Measured, not assumed: what the files just written lack and the stores
    # hold more of.
    held = census([("stash", reply) for _, _, reply in stashes])
    held += census([("character", reply) for _, reply in characters])
    sample = census(written)
    missing = sorted(
        f"{kind} {value} ({sample[(kind, value)]} of {n} in the stores)"
        for (kind, value), n in held.items()
        if lacking(sample, (kind, value)) and sample[(kind, value)] < n
    )

    def listed(kind):
        return ", ".join(
            f"{value} ×{n}"
            for (found, value), n in sorted(sample.items(), key=lambda entry: str(entry[0]))
            if found == kind
        )

    rows.sort()
    lines = [
        "# Real API replies",
        "",
        "Written by `export_payloads.py` in this directory; do not edit by hand.",
        "The script's header says what is kept and what is changed. Each file is the",
        "`stash` or `character` object of one reply, with items removed from its lists.",
        "",
        "Every run writes the whole sample again, so no test names a file here: a test",
        "that asserts on a reply reads a scene (`../scenes/README.md`).",
        "",
        "| File | League | Type | Role | Items kept | Items in the reply | Bytes |",
        "|---|---|---|---|---|---|---|",
    ]
    lines += ["| " + " | ".join(str(cell) for cell in row) + " |" for row in rows]
    lines += [
        "",
        "What the sample holds, counted from the files:",
        "",
        "- frame types: " + listed("frame"),
        "- flags: " + listed("flag"),
        "- sections of a character that hold an item: " + listed("section"),
        "- items that hold others: " + listed("holder"),
        "- currencies: " + ", ".join(sorted(value for kind, value in sample if kind == "currency")),
        f"- distinct item keys, at any depth: {distinct(sample, 'key')}",
        f"- distinct property names on gear and flasks: {distinct(sample, 'property')}",
        f"- distinct keys of a stash outside its items: {distinct(sample, 'stash key')}",
        f"- distinct keys of a character outside its items: {distinct(sample, 'character key')}",
        "- keys counted as one, being data (a digit in them): "
        + ", ".join(
            sorted(f"{kind} {path}" for kind, path in sample if str(path).endswith("#"))
        ),
        "- lacking in the sample, though the stores hold more: "
        + (", ".join(missing) if missing else "none"),
        "",
    ]
    (OUT / "README.md").write_text("\n".join(lines), encoding="utf-8")
    total = sum(row[-1] for row in rows)
    print(f"{len(rows)} files, {total} bytes, {len(names)} names checked")
    if missing:
        sys.exit(
            "the sample lacks what the stores hold more of: "
            + ", ".join(missing)
            + " (the files were written; do not commit them)"
        )


if __name__ == "__main__":
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    main(sys.argv[1:])
