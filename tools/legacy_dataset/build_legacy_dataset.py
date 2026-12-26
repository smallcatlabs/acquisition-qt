#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Tom Holz
"""Build the legacy reference dataset the application bundles (#840).

    python3 -I tools/legacy_dataset/build_legacy_dataset.py build [--check]
    python3 -I tools/legacy_dataset/build_legacy_dataset.py vendor <path-of-building-checkout>

`build` reads the copy of Path of Building's unique items kept in
data/legacy/pathofbuilding and the facts written by hand in
data/legacy/curated.json, and writes data/legacy/legacy_reference.json, the
file the application carries. With --check it writes nothing and fails when
the file is not what it would write. Its last line counts what it read.

`vendor` replaces that copy with the files of a checkout of
https://github.com/PathOfBuildingCommunity/PathOfBuilding, and records the
checkout's commit and that commit's day in data/legacy/pathofbuilding/REVISION.
Run `build` after it and review both diffs. README.md beside this script says
what the dataset holds and what it leaves out.

Nothing here reads the network, and nothing but the Python standard library
is used. The output depends on the inputs alone: no clock, no host name, and
every list is in an order the inputs give.
"""

import argparse
import json
import pathlib
import re
import shutil
import subprocess
import sys

sys.dont_write_bytecode = True

ROOT = pathlib.Path(__file__).resolve().parents[2]
DATA = ROOT / "data" / "legacy"
VENDORED = DATA / "pathofbuilding"
CURATED = DATA / "curated.json"
OUTPUT = DATA / "legacy_reference.json"

# Changing what the file means to a reader changes this, and the reader
# (src/legacyreference.cpp) with it.
FORMAT = 6

POB_URL = "https://github.com/PathOfBuildingCommunity/PathOfBuilding"

# Where a checkout keeps its unique items, and which of the files there are
# lists of items written out. The others in Special/ are programs and their
# tables (Generated.lua, WatchersEye.lua, BoundByDestiny.lua): they need
# Path of Building to run, and the dataset has none of their uniques but the
# few written by hand (`added_uniques` in curated.json).
POB_UNIQUES = pathlib.PurePosixPath("src/Data/Uniques")
POB_SPECIAL = ("Special/New.lua", "Special/race.lua")
POB_NOT_READ = ("Special/BoundByDestiny.lua", "Special/Generated.lua", "Special/WatchersEye.lua")

# The lines of an item that say something about it and are not its mods.
# A line shaped like one of these whose key is not here is a mod: Kalandra's
# Touch reads "Left Ring slot: ...".
HEADERS = {
    "Crafted",
    "Energy Shield",
    "Has Alt Variant",
    "Has Alt Variant Three",
    "Has Alt Variant Two",
    "Implicits",
    "Item Level",
    "League",
    "LevelReq",
    "Limited to",
    "Radius",
    "Selected Alt Variant",
    "Selected Alt Variant Three",
    "Selected Alt Variant Two",
    "Selected Variant",
    "Selected Variant Group",
    "Sockets",
    "Source",
    "Suffix",
    "Talisman Tier",
    "Upgrade",
    "Variant",
    "Version",
}
# What an item copied from the game begins with, ahead of its name.
PREAMBLE = {"Item Class", "Rarity"}

# The marks ahead of a mod's text. These say which forms of the item have the
# line, or how the line came to be on it; the rest are Path of Building's own
# (what it searches by, where a roll stands, which lines exclude each other).
INDEX_MARKS = {"variant": "variants", "version": "versions"}
FLAG_MARKS = {"crafted", "enchant", "fractured"}
DROPPED_MARKS = {"tags", "range", "group"}

NOT_OBTAINABLE = "No longer obtainable"

ITEM = re.compile(r"\[\[\n(.*?)\]\]", re.DOTALL)
HEADER = re.compile(r"^([A-Z][A-Za-z ]*): (.*)$")
MARK = re.compile(r"^\{([a-z]+)(?::([^}]*))?\}")
# Lines among the headers that are neither: what the item needs, and how it
# is influenced ("Elder Item").
PLAIN_HEADER = re.compile(
    r"^(Requires Level \d+"
    r"|(Shaper|Elder|Crusader|Redeemer|Hunter|Warlord|Searing Exarch|Eater of Worlds) Item)$"
)
# Path of Building's LICENSE.md opens with its own licence and goes on with
# those of the libraries it ships, each under a line of asterisks.
LICENCE_RULE = re.compile(r"^\*{20,}$", re.MULTILINE)
VERSION = r"\d+\.\d+(?:\.\d+)*[a-z]?"
PRE_VERSION = re.compile(rf"\bPre ({VERSION})")
ONLY_VERSION = re.compile(rf"^{VERSION}$")


class Unreadable(Exception):
    """An input is not in the shape this script reads."""


def take_marks(line, where):
    """A line without the marks ahead of it, and what the marks say."""
    marks = {}
    while match := MARK.match(line):
        name, value = match.group(1), match.group(2)
        line = line[match.end() :]
        if name in INDEX_MARKS:
            if not value or not all(part.isdigit() for part in value.split(",")):
                raise Unreadable(f"{where}: the mark {match.group(0)} lists no numbers")
            # Path of Building counts from 1; the dataset's lists from 0.
            indices = sorted({int(part) - 1 for part in value.split(",")})
            marks.setdefault(INDEX_MARKS[name], []).extend(indices)
        elif name in FLAG_MARKS and value is None:
            marks.setdefault("flags", []).append(name)
        elif name in DROPPED_MARKS and value is not None:
            pass
        else:
            raise Unreadable(f"{where}: the mark {match.group(0)} is not one this script knows")
    return line, marks


def form(name):
    """One of an item's variants or versions, from its name."""
    entry = {"name": name}
    if match := PRE_VERSION.search(name):
        entry["retired_in"] = match.group(1)
    elif ONLY_VERSION.match(name):
        # "Variant: 3.19.0" beside "Variant: Current": not the current form,
        # and the name does not say whether it ended or began with that version.
        entry["as_of"] = name
    return entry


def drop_undeclared(entry, key, count, where):
    """Path of Building has lines marked for a variant the item does not
    declare (Mutewind Pennant's fifth of four). It shows such a line for the
    variants that are declared, and so does the dataset; `build` says where."""
    undeclared = [index for index in entry.get(key, []) if not 0 <= index < count]
    if undeclared:
        entry[key] = [index for index in entry[key] if index not in undeclared]
        numbers = ", ".join(str(index + 1) for index in undeclared)
        print(
            f"{where}: {entry.get('text', entry.get('name'))!r} is marked for {key[:-1]} "
            f"{numbers}, and {count} are declared",
            file=sys.stderr,
        )
        if not entry[key]:
            raise Unreadable(f"{where}: and for no declared one")


def parse_item(text, where):
    """One unique item, from the lines Path of Building keeps for it."""
    lines = [line.strip() for line in text.split("\n")]
    lines = [line for line in lines if line]
    while lines and (match := HEADER.match(lines[0])) and match.group(1) in PREAMBLE:
        lines.pop(0)
    if len(lines) < 2:
        raise Unreadable(f"{where}: an item needs a name and a base type")
    name = lines.pop(0)
    where = f"{where} ({name})"

    # The base type, or one for each variant that has its own.
    bases = []
    while lines and (not bases or lines[0].startswith("{variant:")):
        base_name, marks = take_marks(lines.pop(0), where)
        if set(marks) - {"variants"}:
            raise Unreadable(f"{where}: the base type {base_name} carries more than a variant")
        bases.append({"name": base_name} | marks)

    # Headers and mods come in any order (a `Source:` can follow the first
    # mods), except that the implicits are the mods right after `Implicits:`.
    item = {"name": name, "bases": bases, "obtainable": True}
    variants, versions, mods = [], [], []
    implicits_from, implicit_count = 0, 0
    for line in lines:
        match = HEADER.match(line)
        if match and match.group(1) in HEADERS:
            key, value = match.groups()
            if key == "Variant":
                variants.append(form(value))
            elif key == "Version":
                versions.append(form(value))
            elif key == "Implicits":
                implicits_from, implicit_count = len(mods), int(value)
            elif key == "League":
                item["leagues"] = [league.strip() for league in value.split(",")]
            elif key == "Source" and value == NOT_OBTAINABLE:
                item["obtainable"] = False
        elif not PLAIN_HEADER.match(line):
            text, marks = take_marks(line, where)
            if not text:
                raise Unreadable(f"{where}: {line!r} is marks and no text")
            mods.append({"text": text} | marks)

    for entry in bases + mods:
        drop_undeclared(entry, "variants", len(variants), where)
        drop_undeclared(entry, "versions", len(versions), where)
    if variants:
        item["variants"] = variants
    if versions:
        item["versions"] = versions
    implicits_to = implicits_from + implicit_count
    if implicits_to > len(mods):
        raise Unreadable(f"{where}: {implicit_count} implicits declared, and fewer lines follow")
    item["implicits"] = mods[implicits_from:implicits_to]
    item["explicits"] = mods[:implicits_from] + mods[implicits_to:]
    return item


def parse_file(text, where):
    """The unique items of one of Path of Building's files, in its order."""
    return [
        parse_item(match.group(1), f"{where}, item {number}")
        for number, match in enumerate(ITEM.finditer(text), start=1)
    ]


def vendored_files(directory):
    """The files of unique items in a directory laid out as POB_UNIQUES is."""
    files = sorted(path for path in directory.glob("*.lua"))
    files += [directory / name for name in POB_SPECIAL if (directory / name).is_file()]
    return files


def read_revision(path):
    """The commit and its day, as `vendor` records them."""
    fields = dict(
        line.split(": ", 1) for line in path.read_text(encoding="utf-8").splitlines() if line
    )
    if not re.fullmatch(r"[0-9a-f]{40}", fields.get("commit", "")):
        raise Unreadable(f"{path}: no commit")
    if not re.fullmatch(r"\d{4}-\d{2}-\d{2}", fields.get("date", "")):
        raise Unreadable(f"{path}: no date")
    return fields["commit"], fields["date"]


# The sections of an item a retired modifier's line can be in, by the name of
# the reply's member without its "Mods".
SECTIONS = ("implicit", "explicit", "fractured", "crafted")

KEY_RANGE = re.compile(r"[+-]?\(-?\d+(?:\.\d+)?-+-?\d+(?:\.\d+)?\)")
KEY_NUMBER = re.compile(r"[+-]?\d+(?:\.\d+)?")


def key_of(line):
    """A line with its numbers taken out, as AffixTable::KeyOf writes it:
    what a retired modifier's line is written as."""
    return " ".join(KEY_NUMBER.sub("#", KEY_RANGE.sub("#", line)).split())


def spread(path, entries, what, required, optional):
    """The entries of one list of the facts written by hand, one for each
    name: an entry says a thing of one `name`, or of each of its `names`."""
    rows = []
    for entry in entries:
        named = [entry["name"]] if "name" in entry else entry.get("names", [])
        if (
            not isinstance(entry, dict)
            or ("name" in entry) == ("names" in entry)
            or not named
            or not all(isinstance(name, str) and name for name in named)
        ):
            raise Unreadable(f"{path}: {entry!r} is not {what} with a `name` or `names`")
        facts = {key: value for key, value in entry.items() if key not in ("name", "names")}
        if set(facts) - set(required) - set(optional) or not all(
            isinstance(facts.get(key), kind) for key, kind in required.items()
        ) or not all(isinstance(facts[key], optional[key]) for key in facts if key in optional):
            raise Unreadable(f"{path}: {entry!r} is not {what}")
        if not facts.get("source"):
            raise Unreadable(f"{path}: {named[0]} names no source")
        rows += [{"name": name, **facts} for name in named]
    names = [row["name"] for row in rows]
    for name in names:
        if names.count(name) > 1:
            raise Unreadable(f"{path}: {name} is listed twice among the {what}s")
    return sorted(rows, key=lambda row: row["name"])


def read_retired_mods(path, retired_mods):
    def strings(value):
        return isinstance(value, list) and value and all(isinstance(one, str) for one in value)

    for entry in retired_mods:
        name = entry.get("name")
        unknown = set(entry) - {
            "name", "lines", "item_classes", "sections", "synthesised", "since", "source"
        }  # fmt: skip
        if unknown or not isinstance(name, str) or not name:
            raise Unreadable(f"{path}: {entry!r} is not a retired modifier with a `name`")
        for key in ("lines", "item_classes", "sections"):
            if not strings(entry.get(key)):
                raise Unreadable(f"{path}: {name} has no {key}")
        for line in entry["lines"]:
            if line != key_of(line):
                raise Unreadable(f"{path}: {name}: \"{line}\" is not written with # for numbers")
        if set(entry["sections"]) - set(SECTIONS):
            raise Unreadable(f"{path}: {name} names a section that is none of {SECTIONS}")
        if not isinstance(entry.get("synthesised", False), bool):
            raise Unreadable(f"{path}: {name}: `synthesised` is true or false")
        if entry.get("synthesised") and entry["sections"] != ["implicit"]:
            raise Unreadable(f"{path}: {name} is for synthesised items and not for implicits alone")
        if not entry.get("since") or not entry.get("source"):
            raise Unreadable(f"{path}: {name} names no version or no source")
    names = [entry["name"] for entry in retired_mods]
    if len(set(names)) != len(names):
        raise Unreadable(f"{path}: a retired modifier is listed twice")
    return sorted(retired_mods, key=lambda entry: entry["name"])


def read_curated(path):
    """The facts written by hand: the item types that no longer drop, the
    uniques that can no longer be obtained or have a new name, the lines of
    uniques whose change reached the copies there were, the lines and the
    uniques Path of Building's lists do not have, and the modifiers that can
    no longer roll on a kind of item."""
    curated = json.loads(path.read_text(encoding="utf-8"))
    lists = (
        "item_types", "uniques", "unique_lines", "retired_lines", "added_uniques", "retired_mods"
    )  # fmt: skip
    if set(curated) - set(lists):
        raise Unreadable(f"{path}: a list that is none of {', '.join(f'`{name}`' for name in lists)}")
    item_types = spread(
        path,
        curated.get("item_types", []),
        "an item type",
        {"drops": bool},
        {"since": str, "source": str, "enchantments": list},
    )
    for item_type in item_types:
        # Compared as a retired modifier's lines are. An empty list would
        # say the whole type is gone, which leaving it out says.
        lines = item_type.get("enchantments", ["#"])
        if not lines or not all(isinstance(line, str) and line for line in lines):
            raise Unreadable(f"{path}: {item_type['name']}: `enchantments` lists no lines")
        for line in lines:
            if line != key_of(line):
                raise Unreadable(
                    f"{path}: {item_type['name']}: \"{line}\" is not written with # for numbers"
                )
    notes = spread(
        path,
        curated.get("uniques", []),
        "a unique",
        {},
        {"obtainable": bool, "renamed_to": str, "since": str, "source": str},
    )
    for note in notes:
        # A note says one thing: that the unique is gone, or what it is
        # called now. One that says neither says nothing.
        if (note.get("obtainable") is False) == bool(note.get("renamed_to")):
            raise Unreadable(
                f"{path}: {note['name']} is neither no longer obtainable nor renamed, or both"
            )
    lines = curated.get("unique_lines", [])
    for line in lines:
        if (
            not isinstance(line, dict)
            or set(line) != {"name", "text", "updated_in", "source"}
            or not all(isinstance(value, str) and value for value in line.values())
        ):
            raise Unreadable(f"{path}: {line!r} is not a line of a unique")
        if lines.count(line) > 1 or sum(
            (other["name"], other["text"]) == (line["name"], line["text"]) for other in lines
        ) > 1:
            raise Unreadable(f"{path}: {line['text']!r} of {line['name']} is listed twice")
    retired_lines = curated.get("retired_lines", [])
    for line in retired_lines:
        if (
            not isinstance(line, dict)
            or set(line) != {"name", "section", "text", "retired_in", "source"}
            or not all(isinstance(value, str) and value for value in line.values())
            or line["section"] not in ("implicit", "explicit")
            or not re.fullmatch(VERSION, line["retired_in"])
        ):
            raise Unreadable(f"{path}: {line!r} is not a retired line of a unique")
    added = []
    for entry in curated.get("added_uniques", []):
        if (
            not isinstance(entry, dict)
            or set(entry) != {"item", "sources"}
            or not all(
                isinstance(value, list) and value and all(isinstance(one, str) for one in value)
                for value in entry.values()
            )
        ):
            raise Unreadable(f"{path}: {entry!r} is not a unique with its `item` and `sources`")
        added.append(parse_item("\n".join(entry["item"]), f"{path}, `added_uniques`"))
    return {
        "item_types": item_types,
        "unique_notes": notes,
        "unique_lines": lines,
        "retired_lines": retired_lines,
        "added_uniques": added,
        "retired_mods": read_retired_mods(path, curated.get("retired_mods", [])),
    }


def has_today(unique, line):
    """Whether a form of today has the line: one that is neither retired nor
    named by a version alone. A unique without forms has the one."""

    def today(key):
        forms = unique.get(key)
        if not forms:
            return True
        return any(
            "retired_in" not in forms[index] and "as_of" not in forms[index]
            for index in line.get(key, range(len(forms)))
        )

    return today("variants") and today("versions")


def mark_updated(path, uniques, lines):
    """Says of each line the facts name that its change reached the copies
    there were (`updated_in`). The line is one only retired forms have: what
    a form of today has, every copy can have."""
    for fact in lines:
        named = [unique for unique in uniques if unique["name"] == fact["name"]]
        if not named:
            raise Unreadable(f"{path}: {fact['name']} is no unique of Path of Building's")
        found = [
            (unique, line)
            for unique in named
            for line in unique["implicits"] + unique["explicits"]
            if line["text"] == fact["text"]
        ]
        if not found:
            raise Unreadable(f"{path}: {fact['name']} has no line {fact['text']!r}")
        for unique, line in found:
            if has_today(unique, line):
                raise Unreadable(f"{path}: {fact['text']!r} is a line {fact['name']} has today")
            line["updated_in"] = fact["updated_in"]


def add_retired(path, uniques, lines):
    """Gives each unique the facts name a line it no longer has and Path of
    Building does not list: one no form has, with the version that took it
    (`retired_in`)."""
    for fact in lines:
        named = [unique for unique in uniques if unique["name"] == fact["name"]]
        if not named:
            raise Unreadable(f"{path}: {fact['name']} is no unique of Path of Building's")
        for unique in named:
            section = unique[fact["section"] + "s"]
            if any(line["text"] == fact["text"] for line in section):
                raise Unreadable(f"{path}: {fact['name']} has the line {fact['text']!r} already")
            section.append({"text": fact["text"], "retired_in": fact["retired_in"]})


def add_uniques(path, uniques, added):
    """The uniques written by hand, which Path of Building's lists must not
    have: once they do, theirs is the one to go by."""
    names = {unique["name"] for unique in uniques}
    for unique in added:
        if unique["name"] in names:
            raise Unreadable(f"{path}: Path of Building's lists have {unique['name']}, or it is twice")
        names.add(unique["name"])
        uniques.append(unique)


def build(vendored=VENDORED, curated=CURATED):
    """The dataset, as the text of its file."""
    commit, date = read_revision(vendored / "REVISION")
    facts = read_curated(curated)
    uniques = []
    for path in vendored_files(vendored / "Uniques"):
        where = path.relative_to(vendored).as_posix()
        uniques += parse_file(path.read_text(encoding="utf-8"), where)
    add_uniques(curated, uniques, facts["added_uniques"])
    # By name, then base type; Python's sort keeps the files' order within
    # those, and a name can be there more than once with one base type
    # (Precursor's Emblem).
    uniques.sort(key=lambda item: (item["name"], item["bases"][0]["name"]))
    mark_updated(curated, uniques, facts["unique_lines"])
    add_retired(curated, uniques, facts["retired_lines"])
    dataset = {
        "format": FORMAT,
        "sources": [
            {
                "name": "Path of Building Community",
                "url": POB_URL,
                "revision": commit,
                "date": date,
                "licence": "MIT",
                "notice": (vendored / "LICENSE.md").read_text(encoding="utf-8"),
            }
        ],
        "uniques": uniques,
        "item_types": facts["item_types"],
        "unique_notes": facts["unique_notes"],
        "retired_mods": facts["retired_mods"],
    }
    return render(dataset)


def render(dataset):
    """One unique, one item type, one note and one retired modifier, to a line: a release's
    changes are then
    a diff of the lines of the items that changed."""

    def compact(value):
        return json.dumps(value, ensure_ascii=False, separators=(",", ":"))

    def rows(values):
        if not values:
            return "[]"
        return "[\n" + ",\n".join("    " + compact(value) for value in values) + "\n  ]"

    return (
        "{\n"
        f'  "format": {compact(dataset["format"])},\n'
        f'  "sources": {rows(dataset["sources"])},\n'
        f'  "uniques": {rows(dataset["uniques"])},\n'
        f'  "item_types": {rows(dataset["item_types"])},\n'
        f'  "unique_notes": {rows(dataset["unique_notes"])},\n'
        f'  "retired_mods": {rows(dataset["retired_mods"])}\n'
        "}\n"
    )


def summary(text):
    dataset = json.loads(text)
    uniques = dataset["uniques"]

    def retired(item):
        return [
            entry
            for entry in item.get("variants", []) + item.get("versions", [])
            if "retired_in" in entry
        ]

    updated = sum(
        "updated_in" in line for item in uniques for line in item["implicits"] + item["explicits"]
    )
    return (
        f"{len(uniques)} uniques, {sum(1 for item in uniques if retired(item))} with a retired "
        f"form ({sum(len(retired(item)) for item in uniques)} such forms), "
        f"{sum(1 for item in uniques if not item['obtainable'])} no longer obtainable, "
        f"{len(dataset['item_types'])} item types, {len(dataset['unique_notes'])} notes on uniques, "
        f"{updated} lines whose change reached the copies there were, "
        f"{len(dataset['retired_mods'])} retired modifiers"
    )


def vendor(checkout):
    source = checkout / POB_UNIQUES
    if not source.is_dir():
        raise Unreadable(f"{source} is not a directory: not a Path of Building checkout")

    def git(*arguments):
        return subprocess.run(
            ["git", "-C", str(checkout), *arguments], check=True, capture_output=True, text=True
        ).stdout.strip()

    if git("status", "--porcelain", "--", str(POB_UNIQUES), "LICENSE.md"):
        raise Unreadable(f"{checkout} has changes of its own in the files to copy")
    commit = git("rev-parse", "HEAD")
    date = git("log", "-1", "--format=%cd", "--date=format:%Y-%m-%d")

    target = VENDORED / "Uniques"
    if target.exists():
        shutil.rmtree(target)
    for path in vendored_files(source):
        copy = target / path.relative_to(source)
        copy.parent.mkdir(parents=True, exist_ok=True)
        # As text, so that the copy has the line ends this repository keeps.
        copy.write_text(path.read_text(encoding="utf-8"), encoding="utf-8", newline="\n")
    # Its own licence only: nothing of the libraries it ships is copied.
    licence = LICENCE_RULE.split((checkout / "LICENSE.md").read_text(encoding="utf-8"))
    if len(licence) < 3 or "Path of Building" not in licence[0] or "Copyright" not in licence[1]:
        raise Unreadable(f"{checkout / 'LICENSE.md'} does not open with Path of Building's licence")
    (VENDORED / "LICENSE.md").write_text(
        f"{licence[0].strip()}\n\n{licence[1].strip()}\n", encoding="utf-8", newline="\n"
    )
    (VENDORED / "REVISION").write_text(
        f"commit: {commit}\ndate: {date}\n", encoding="utf-8", newline="\n"
    )
    print(f"Copied {POB_UNIQUES} of {commit} ({date}); not read: {', '.join(POB_NOT_READ)}")


def main(arguments):
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    commands = parser.add_subparsers(dest="command", required=True)
    build_command = commands.add_parser("build")
    build_command.add_argument("--check", action="store_true")
    commands.add_parser("vendor").add_argument("checkout", type=pathlib.Path)
    options = parser.parse_args(arguments)
    try:
        if options.command == "vendor":
            vendor(options.checkout.resolve())
            return 0
        text = build()
        if not options.check:
            OUTPUT.write_text(text, encoding="utf-8", newline="\n")
        elif not OUTPUT.is_file() or OUTPUT.read_text(encoding="utf-8") != text:
            print(f"{OUTPUT} is not what `build` writes from the inputs", file=sys.stderr)
            return 1
        print(summary(text))
        return 0
    except Unreadable as error:
        print(error, file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
