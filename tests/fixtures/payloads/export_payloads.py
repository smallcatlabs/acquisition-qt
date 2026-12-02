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
    first HOME_ITEMS items; the first one found that is not empty;
  - a tab whose own keys, those outside its items, are not in the sample yet;
  - items so that every frame type appears FRAME_QUOTA times, every flag that
    is set on some item FLAG_QUOTA times (each as often as the stores hold
    it, if that is less), and each of these once: a key an
    item carries, at any depth; a property name on an item whose frame is
    a rarity's (PROPERTY_FRAMES, as ruled: that is gear, flasks, jewels and
    maps, and leaves out a gem's tag list and a currency's stack size; it
    goes by the frame, not by the item's `rarity`); a section of a character
    that holds an item; an item that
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
Before it reads a store it tries its choosing on made-up replies
(check_choosing), so a change to the rules that breaks them is seen at once;
with no store named it does only that.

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
# The frames named after a rarity: gear, flasks, jewels, maps and the like.
PROPERTY_FRAMES = ("Normal", "Magic", "Rare", "Unique", "Foil", "SupporterFoil")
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
    """Every key below `value`, as a path. List positions are not part of
    it. A dictionary whose every key has a digit in it is keyed by data, not
    by names (a node's hash, a layout cell "100,1", a jewel's group
    "expansion_12"): its keys are one, "#". A field with a digit in its name
    beside fields without stays what it is. The rule looks at the keys and
    not at a list of places, because a place is not always one or the other:
    a tab's `metadata.layout` is cells in one tab type and named fields in
    another. README.md lists the places the rule found, so a new one shows
    when the sample is written again."""
    if isinstance(value, list):
        for member in value:
            yield from key_paths(member, prefix)
    elif isinstance(value, dict):
        data = all(any(c.isdigit() for c in key) for key in value)
        for key, member in value.items():
            path = prefix + ("#" if data else key)
            yield path
            if key != "socketedItems":  # those are items in their own right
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
    """What a reply contributes outside its items: its own keys, those of
    its item lists among them, empty or not, and for a tab its type and
    role."""
    outside = {key: None if key in ITEM_LISTS[kind] else value for key, value in reply.items()}
    found = [(kind + " key", path) for path in set(key_paths(outside, ""))]
    if kind == "stash":
        found.append(("tab", f"{reply['type']} ({role_of(reply)})"))
    return found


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


def choose(stashes, characters):
    """The sample of these replies, in the order it is written: for each
    reply kept its kind, its league, the reply as the sample holds it, and
    how many items it had. `stashes` are (league, reply) pairs, `characters`
    replies."""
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
    for league, reply in stashes:
        slot = (reply["type"], role_of(reply))
        best = homes.get(slot)
        if best is None or (not best[1].get("items") and reply.get("items")):
            homes[slot] = (league, reply)
    for league, reply in homes.values():
        keep(league, reply, None)
        for position in range(min(HOME_ITEMS, len(reply.get("items", [])))):
            keep(league, reply, position)

    # 2. Tabs whose own keys add coverage, whatever they hold.
    for league, reply in stashes:
        if any(lacking(coverage.count, feature) for feature in reply_features("stash", reply)):
            keep(league, reply, None)

    # 3. Items that add coverage: first from the tabs already chosen, then
    #    from any tab, so that as few tabs as possible are added.
    for candidates in (list(replies.values()), stashes):
        for league, reply in candidates:
            for position, item in enumerate(reply.get("items", [])):
                if coverage.wants(item, "stash"):
                    keep(league, reply, position)

    sample = []
    kept_ids = {reply["id"] for _, reply in replies.values()}
    for league, reply in replies.values():
        out = dict(reply)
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
        sample.append(("stash", league, out, len(reply.get("items", []))))

    # 4. Characters, while one adds coverage: each time the one that adds the
    #    most, counted as it is picked.
    remaining = list(characters)
    number = 0
    while remaining:
        best = max(remaining, key=lambda reply: gain(coverage, reply))
        if not gain(coverage, best):
            break
        number += 1
        out = cut(coverage, best) | {"name": f"ExampleCharacter{number}"}
        sample.append(("character", best.get("league", ""), out, ""))
        remaining = [reply for reply in remaining if reply is not best]
    return sample


def lacks(held, sample):
    """What the replies of `sample` lack though those of `held` have more of
    it; both are (kind, reply) pairs. Measured, not assumed."""
    want, have = census(held), census(sample)
    return sorted(
        f"{kind} {value} ({have[(kind, value)]} of {n} in the stores)"
        for (kind, value), n in want.items()
        if lacking(have, (kind, value)) and have[(kind, value)] < n
    )


def check_choosing():
    """The choosing, tried on made-up replies before a store is read. Each
    character but the first is there for one thing that went wrong once, and
    the tab's shields and gems for the property rule: a property name keeps
    a shield, and does not keep a gem. A key keeps an item though its list
    is empty."""

    def item(name, frame, **more):
        return {"typeLine": name, "frameTypeId": frame, "identified": True, **more}

    def character(name, *more, **sections):
        return {"id": name, "name": name, "inventory": gear[:2] + list(more), **sections}

    gear = [item(name, "Rare") for name in ("Ring", "Belt", "Amulet")]
    currencies = [item(f"Currency {n}", "Currency") for n in range(1, CURRENCY_QUOTA + 1)]
    jewels = [item("Jewel", "Rare", x=x) for x in range(3)]
    shields = [
        item(f"{name} Shield", "Rare", properties=[{"name": name}]) for name in ("Armour", "Ward")
    ]
    gems = [item(f"Gem {n}", "Gem", properties=[{"name": f"Tag {n}"}]) for n in range(4)]
    no_sockets = item("Empty Sockets", "Rare", socketedItems=[])  # the only item with the key
    tab = {
        "id": "tab",
        "type": "PremiumStash",
        "items": gear + shields + [no_sockets] + gems + currencies[:-1],
    }
    characters = [
        character("adds nothing"),
        character("the last currency", currencies[-1]),
        character("a flag", item("Helmet", "Rare", corrupted=True)),
        character("the flag again", item("Boots", "Rare", corrupted=True)),
        character("an empty list", rucksack=[]),
        character("a field with a digit", slot2=1),
        character("another such field", slot3=1),
        character(
            "jewels",
            jewels=jewels,
            passives={"jewel_data": {str(x): {"type": "JewelStr"} for x in range(3)}},
        ),
    ]
    other_type = {"id": "other", "type": "NormalStash", "items": []}
    sample = choose([("Standard", tab), ("Standard", other_type)], characters)
    kept = {reply["id"]: reply for kind, _, reply, _ in sample if kind == "character"}
    held = [("stash", tab), ("stash", other_type)]
    held += [("character", reply) for reply in characters]
    written = [(kind, reply) for kind, _, reply, _ in sample]
    failures = lacks(held, written)
    if not lacks(held, [(kind, reply) for kind, reply in written if reply["id"] != "other"]):
        failures.append("a sample without a tab of one type passed for whole")
    left_out = [
        found["typeLine"]
        for found in tab["items"]
        if not any(found in reply.get("items", []) for _, reply in written)
    ]
    if left_out != ["Gem 3"]:
        failures.append("left out of the tab: " + (", ".join(left_out) or "nothing"))
    if set(kept) != {reply["id"] for reply in characters[1:]}:
        failures.append("kept the characters " + ", ".join(sorted(kept)))
    if len(kept.get("jewels", {}).get("jewels", [])) != len(jewels):
        failures.append("cut a character's jewels")
    if failures:
        sys.exit("the script's check of its own choosing failed: " + "; ".join(failures))


def main(store_paths):
    check_choosing()
    names = set()  # every character and account name seen, for the scrub
    stashes = []  # (league, reply)
    characters = []
    for path in store_paths:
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
            stashes.append((league, json.loads(text)))
        for (text,) in db.execute(
            "select json_data from characters where json_data is not null order by id"
        ):
            characters.append(json.loads(text))

    sample = choose(stashes, characters)
    for old in OUT.glob("*.json"):
        old.unlink()
    rows = []
    serial = collections.Counter()
    for kind, league, reply, total in sample:
        slot = kind if kind == "character" else f"stash-{league}-{reply['type']}".replace(" ", "")
        serial[slot] += 1
        name = f"{slot}-{serial[slot]}.json"
        text = json.dumps(reply, ensure_ascii=False, indent=1) + "\n"
        (OUT / name).write_text(text, encoding="utf-8")
        rows.append(
            (
                name,
                league,
                "character" if kind == "character" else reply["type"],
                "" if kind == "character" else role_of(reply),
                sum(1 for _ in placed_items(kind, reply)),
                total,
                len(text.encode("utf-8")),
            )
        )

    # The files are read back: what is checked and counted is what was
    # written. The scrub is checked, not assumed: no name may survive.
    written = []  # (kind, reply)
    leaks = []
    for path in sorted(OUT.glob("*.json")):
        text = path.read_text(encoding="utf-8")
        written.append((path.name.split("-")[0], json.loads(text)))
        for name in names:
            if name and name.lower() in text.lower():
                leaks.append(path.name)
    if len(written) != len(sample):
        sys.exit(f"{len(sample)} replies were chosen and {len(written)} files are there")
    if leaks:
        sys.exit(
            "a character or account name survives in: "
            + ", ".join(sorted(set(leaks)))
            + " (the files were written; do not commit them)"
        )

    held = [("stash", reply) for _, reply in stashes]
    held += [("character", reply) for reply in characters]
    missing = lacks(held, written)
    sample = census(written)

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
        "- tabs by type and role: " + listed("tab"),
        "- frame types: " + listed("frame"),
        "- flags: " + listed("flag"),
        "- sections of a character that hold an item: " + listed("section"),
        "- items that hold others: " + listed("holder"),
        "- currencies: " + ", ".join(sorted(value for kind, value in sample if kind == "currency")),
        f"- distinct item keys, at any depth: {distinct(sample, 'key')}",
        f"- distinct property names on items of a rarity's frame: {distinct(sample, 'property')}",
        f"- distinct keys of a stash outside its items: {distinct(sample, 'stash key')}",
        f"- distinct keys of a character outside its items: {distinct(sample, 'character key')}",
        "- keys counted as one, being data (every key beside them has a digit too): "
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
        check_choosing()
        print("The choosing passes its check. To export, name the stores:\n\n" + __doc__)
        sys.exit(0)
    main(sys.argv[1:])
