#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Tom Holz
"""Build the facts-store fixture from tests/fixtures/payloads.

The fixture is a store file of the Rust implementation
(smallcatlabs/acquisition), written by that implementation's own ingest:
this script lays the payload fixtures out as the replies of one refresh and
`replay.rs` records them through `acquisition_store::Store::record`. The
importer under test (src/datastore/factsimporter.*) then has a real store to
read, and tst_factsimport compares what it rebuilds with the payloads.

    python3 -I make_facts_store.py <checkout of smallcatlabs/acquisition>

It writes, beside itself:
  facts-v9.db     the store file, at the facts schema version in its name
  manifest.json   for each payload file: its kind, league and id; and the
                  commit of the checkout that wrote the store

Nothing is downloaded (`cargo --offline`), nothing is written in the
checkout (the build goes to a temporary directory), and no data directory
is read: the store is created in a temporary directory.

What is real and what is made here:
  - every stash and character reply is a payload fixture, unchanged;
  - the stash lists and the character list are made from those replies (the
    payload set holds no list reply): a list entry is the reply's own object
    without its item lists and `children`, which is the shape the API lists;
  - a tab the payloads say sits in a folder is listed inside a folder entry
    with that folder's id; the folder's name, index and colour are made up,
    its shape is stash-Covens-Folder-1.json's;
  - the profile (account name and uuid) is made up.
"""

import json
import pathlib
import re
import shutil
import subprocess
import sys
import tempfile

HERE = pathlib.Path(__file__).resolve().parent
PAYLOADS = HERE.parent / "payloads"
REALM = "pc"
ACCOUNT = {"uuid": "00000000-0000-4000-8000-00000000f001", "name": "FactsFixture#0001"}
START = 1_790_000_000  # 2026-09-22; each reply is one second after the last
CHARACTER_LISTS = ("equipment", "inventory", "rucksack", "jewels", "guardian", "wickerman", "skills")
LIST_ENTRY_KEYS = ("id", "name", "realm", "class", "league", "level", "experience")

CARGO_TOML = """[package]
name = "replay"
version = "0.0.0"
edition = "2024"
publish = false

[workspace]

[[bin]]
name = "replay"
path = "replay.rs"

[dependencies]
acquisition-store = {{ path = "{store}" }}
serde_json = {{ version = "1", features = ["preserve_order"] }}
anyhow = "1"
"""


def leagues_by_file():
    """File name -> league, from the payload README's table."""
    table = {}
    for line in (PAYLOADS / "README.md").read_text().splitlines():
        cells = [c.strip() for c in line.split("|")]
        if len(cells) > 3 and cells[1].endswith(".json"):
            table[cells[1]] = cells[2]
    return table


def entry_of(stash):
    return {k: v for k, v in stash.items() if k not in ("items", "children")}


def replies():
    leagues = leagues_by_file()
    stashes, characters, manifest = {}, [], []
    for path in sorted(PAYLOADS.glob("*.json")):
        reply = json.loads(path.read_text())
        if path.name.startswith("character"):
            characters.append(reply)
            manifest.append({"file": path.name, "kind": "character", "league": reply["league"],
                             "id": reply["id"], "name": reply["name"]})
        else:
            league = leagues[path.name]
            stashes.setdefault(league, []).append(reply)
            manifest.append({"file": path.name, "kind": "stash", "league": league, "id": reply["id"]})

    out = [("profile", {}, ACCOUNT)]
    for league, tabs in sorted(stashes.items()):
        listed = []
        for tab in tabs:
            if "parent" in tab:
                continue  # a substash is listed by its parent's reply, never by the list
            entry = entry_of(tab)
            if "folder" in tab:
                listed.append({"id": tab["folder"], "name": "Folder", "type": "Folder",
                               "index": tab["index"] - 1,
                               "metadata": {"folder": True, "colour": "7c5436"},
                               "children": [entry]})
            else:
                listed.append(entry)
        listed.sort(key=lambda e: e["index"])
        out.append(("stashes", {"realm": REALM, "league": league}, {"stashes": listed}))
        # A parent is fetched before its substashes, as a refresh does.
        for tab in sorted(tabs, key=lambda t: "parent" in t):
            params = {"realm": REALM, "league": league, "id": tab.get("parent", tab["id"])}
            if "parent" in tab:
                params["sub"] = tab["id"]
            out.append(("stash", params, {"stash": tab}))
    out.append(("characters", {"realm": REALM},
                {"characters": [{k: c[k] for k in LIST_ENTRY_KEYS if k in c} for c in characters]}))
    for character in characters:
        out.append(("character", {"realm": REALM, "name": character["name"]}, {"character": character}))
    return [{"kind": k, "params": p, "body": b, "at": START + n} for n, (k, p, b) in enumerate(out)], manifest


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    checkout = pathlib.Path(sys.argv[1]).resolve()
    store = checkout / "crates" / "acquisition-store"
    if not store.is_dir():
        sys.exit(f"{checkout} is not a checkout of smallcatlabs/acquisition")
    commit = subprocess.run(["git", "-C", str(checkout), "rev-parse", "HEAD"],
                            check=True, capture_output=True, text=True).stdout.strip()
    schema = re.search(r"const FACT_SCHEMA_VERSION: i64 = (\d+);", (store / "src" / "lib.rs").read_text())
    version = int(schema.group(1))

    listed, manifest = replies()
    with tempfile.TemporaryDirectory() as tmp:
        tmp = pathlib.Path(tmp)
        (tmp / "Cargo.toml").write_text(CARGO_TOML.format(store=store.as_posix()))
        shutil.copy(checkout / "Cargo.lock", tmp / "Cargo.lock")
        shutil.copy(HERE / "replay.rs", tmp / "replay.rs")
        (tmp / "replies.json").write_text(json.dumps(listed))
        subprocess.run(["cargo", "run", "--offline", "--quiet", "--manifest-path", str(tmp / "Cargo.toml"),
                        "--target-dir", str(tmp / "target"), "--",
                        str(tmp / "replies.json"), str(tmp / "facts.db")], check=True)
        for old in HERE.glob("facts-v*.db"):
            old.unlink()
        shutil.copy(tmp / "facts.db", HERE / f"facts-v{version}.db")
    (HERE / "manifest.json").write_text(json.dumps(
        {"store": f"facts-v{version}.db", "schema": version, "written_by": commit,
         "account": ACCOUNT["name"], "realm": REALM, "payloads": manifest}, indent=1) + "\n")
    print(f"facts-v{version}.db: {len(listed)} replies, written by {commit[:8]}")


if __name__ == "__main__":
    main()
