#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Tom Holz
"""Check the retired modifiers of data/legacy/curated.json against RePoE (#846).

    python3 -I tools/legacy_dataset/check_retired_mods.py <directory of a RePoE export>

A retired modifier is a line a patch note says can no longer roll on a kind
of item. The application calls an item legacy for having such a line, so an
entry is only right while nothing in the game today puts the same line in the
same place on that kind of item. The patch note cannot promise that: an
essence, the crafting bench, a fossil or a corruption often still gives the
line the note took out of the ordinary pool, and a later league can bring it
back. This script asks the game data instead, for each line, item class and
section of each entry, and prints every source it finds. It exits with 1 when
it printed one, and with 2 when an entry cannot be checked at all.

The directory holds mods.json, base_items.json, item_classes.json,
essences.json and crafting_bench_options.json of one export
(https://github.com/repoe-fork/repoe-fork.github.io, under data/). Nothing
here reads the network, and nothing but the Python standard library is used.
README.md beside this script says what the check can and cannot see.
"""

import collections
import json
import pathlib
import re
import sys

sys.dont_write_bytecode = True

ROOT = pathlib.Path(__file__).resolve().parents[2]
CURATED = ROOT / "data" / "legacy" / "curated.json"

FILES = ("mods", "base_items", "item_classes", "essences", "crafting_bench_options")

# The domains that name how a mod comes onto an item and not which items it
# is on (src/affixtable.h): a mod of one of them is asked on every class.
ANY_ITEM_DOMAINS = {"delve", "unveiled"}

# The base items an item of today can be: one that drops, and one that no
# longer drops but can still be rolled again.
RELEASED = {"released", "legacy"}

ELDRITCH = {"searing_exarch_implicit", "eater_of_worlds_implicit"}

RANGE = re.compile(r"[+-]?\(-?\d+(?:\.\d+)?-+-?\d+(?:\.\d+)?\)")
NUMBER = re.compile(r"[+-]?\d+(?:\.\d+)?")
MARKUP = re.compile(r"\[(?:[^\]|]*\|)?([^\]]*)\]")


def key_of(line):
    """A line with its numbers taken out, as AffixTable::KeyOf writes it."""
    return " ".join(NUMBER.sub("#", RANGE.sub("#", line)).split())


def keys_of(text):
    """The keys a mod's text is found by: those of every run of its lines."""
    lines = [key for key in map(key_of, MARKUP.sub(r"\1", text or "").split("\n")) if key]
    return {
        " ".join(lines[first : last + 1])
        for first in range(len(lines))
        for last in range(first, len(lines))
    }


class GameData:
    def __init__(self, mods, base_items, item_classes, essences, crafting_bench_options):
        self.mods = mods
        self.by_key = collections.defaultdict(list)
        for mod_id, mod in mods.items():
            for key in keys_of(mod.get("text")):
                self.by_key[key].append(mod_id)
        # The class as the game writes it ("One Hand Swords") -> its id.
        self.class_ids = {
            item_class["name"]: class_id
            for class_id, item_class in item_classes.items()
            if item_class.get("name")
        }
        self.influence_tags = {
            class_id: [tag for tag in item_class.get("influence_tags") or [] if tag]
            for class_id, item_class in item_classes.items()
        }
        self.bases = collections.defaultdict(list)
        for base in base_items.values():
            if base.get("release_state") in RELEASED:
                self.bases[base["item_class"]].append(base)
        self.essences = collections.defaultdict(set)
        for essence in essences.values():
            for class_id, mod_id in (essence.get("mods") or {}).items():
                self.essences[mod_id].add((class_id, essence["name"]))
        self.bench = collections.defaultdict(set)
        for option in crafting_bench_options:
            mod_id = (option.get("actions") or {}).get("add_explicit_mod")
            if mod_id:
                self.bench[mod_id].update(option.get("item_classes") or [])

    @classmethod
    def read(cls, directory):
        return cls(
            *(
                json.loads((pathlib.Path(directory) / f"{name}.json").read_text(encoding="utf-8"))
                for name in FILES
            )
        )

    def rolls_on(self, mod, class_id):
        """A base item of the class the mod has a weight on, by itself or with
        one more tag: an influence, or the one an item veiled by a member of
        the Syndicate has ("leo_veiled_prefix"), which no base item lists.
        None when it has none. The first tag of the mod's list that the item
        has decides, as in the game."""
        veiled = [
            weight["tag"]
            for weight in mod.get("spawn_weights") or []
            if weight["tag"].endswith(("_veiled_prefix", "_veiled_suffix"))
        ]
        for base in self.bases[class_id]:
            for more in [None, *self.influence_tags.get(class_id, []), *veiled]:
                tags = set(base["tags"]) | ({more} if more else set())
                for weight in mod.get("spawn_weights") or []:
                    if weight["tag"] in tags:
                        if weight["weight"] > 0:
                            return base["name"] + (f" with {more}" if more else "")
                        break
        return None

    def sources(self, key, class_id, section):
        """What gives a line of this key to an item of the class today, in
        this section of the item: one sentence's end for each."""
        domains = {base["domain"] for base in self.bases[class_id]}
        found = []
        for mod_id in self.by_key.get(key, []):
            mod = self.mods[mod_id]
            domain, generation = mod["domain"], mod["generation_type"]
            if section in ("explicit", "fractured"):
                for essence_class, essence in sorted(self.essences.get(mod_id, ())):
                    if essence_class == class_id:
                        found.append(f"{mod_id}, from the {essence}")
                rolled = generation in ("prefix", "suffix") and (
                    domain in domains or domain in ANY_ITEM_DOMAINS
                )
                if rolled and (base := self.rolls_on(mod, class_id)):
                    found.append(f"{mod_id}, a {domain} {generation} that rolls on {base}")
            elif section == "crafted":
                if class_id in self.bench.get(mod_id, ()):
                    found.append(f"{mod_id}, a craft of the bench")
            elif section == "implicit":
                given = generation == "corrupted" or generation in ELDRITCH
                if given and domain in domains and (base := self.rolls_on(mod, class_id)):
                    found.append(f"{mod_id}, a {generation} mod on {base}")
        if section == "implicit":
            for base in self.bases[class_id]:
                for mod_id in base.get("implicits") or []:
                    if key in keys_of(self.mods.get(mod_id, {}).get("text")):
                        found.append(f"{mod_id}, the implicit of {base['name']}")
        return found


def check(retired_mods, game_data):
    """(problems, unreadable): the sources found, and the entries that cannot
    be checked."""
    problems, unreadable = [], []
    for entry in retired_mods:
        for item_class in entry["item_classes"]:
            if item_class not in game_data.class_ids:
                unreadable.append(f"{entry['name']}: the game data has no item class {item_class}")
        for line in entry["lines"]:
            if line != key_of(line):
                unreadable.append(f"{entry['name']}: \"{line}\" is not written with # for numbers")
            elif line not in game_data.by_key:
                unreadable.append(f"{entry['name']}: no mod of the game data shows \"{line}\"")
        if entry.get("synthesised"):
            # The implicits of a synthesised item are not in the export.
            continue
        for line in entry["lines"]:
            for item_class in entry["item_classes"]:
                class_id = game_data.class_ids.get(item_class)
                for section in entry["sections"]:
                    for source in game_data.sources(line, class_id, section):
                        problems.append(
                            f"{entry['name']}: \"{line}\" as {section} on {item_class}: {source}"
                        )
    return problems, unreadable


def main(arguments):
    if len(arguments) != 1:
        print(__doc__.strip().split("\n\n")[1].strip(), file=sys.stderr)
        return 2
    retired_mods = json.loads(CURATED.read_text(encoding="utf-8")).get("retired_mods", [])
    problems, unreadable = check(retired_mods, GameData.read(arguments[0]))
    for line in unreadable + problems:
        print(line)
    print(
        f"{len(retired_mods)} retired modifiers: {len(problems)} sources found for them today, "
        f"{len(unreadable)} things that cannot be checked"
    )
    return 2 if unreadable else 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
