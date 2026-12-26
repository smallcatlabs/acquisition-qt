# The legacy reference dataset

The game's replies never say that an item is legacy. The legacy filters
(#835) find such items by comparing an item with what is known of older
versions of the game, and for unique items and item types that is a table no
source publishes in a usable form. This directory makes that table (#840):

| Path | What it is |
|---|---|
| `tools/legacy_dataset/build_legacy_dataset.py` | The script that writes the dataset. Python's standard library only; it reads no network. |
| `tools/legacy_dataset/test_build_legacy_dataset.py` | Its tests; ctest runs them as `legacy_dataset`. |
| `tools/legacy_dataset/check_retired_mods.py` | Checks the retired modifiers of `curated.json` against a RePoE export (#846). Run by hand; it reads no network. |
| `tools/legacy_dataset/test_check_retired_mods.py` | Its tests; ctest runs them as `legacy_retired_mods`. |
| `data/legacy/pathofbuilding/` | A copy of Path of Building's unique items at one commit (`REVISION`), with its licence. Replaced whole by the script, never edited. |
| `data/legacy/curated.json` | Facts written by hand, each with the patch note that says it. |
| `data/legacy/legacy_reference.json` | The dataset: what the script writes from the two above. The application carries it in its resources. Never edited by hand. |

The application reads the file with `LegacyReference`
(`src/legacyreference.h`), as one more input of `GameData`. It is carried in
each release and is not downloaded (ruled on #835).

## Sources and licences

- **Path of Building Community**
  (<https://github.com/PathOfBuildingCommunity/PathOfBuilding>), MIT. The
  copy in `data/legacy/pathofbuilding/` and everything under `uniques` in the
  dataset come from it. `data/legacy/pathofbuilding/LICENSE.md` is its
  licence, and the dataset carries the same text in `sources[].notice`, so
  that the notice goes wherever the file goes. Path of Building's files say
  of themselves: "Item data (c) Grinding Gear Games".
- **Grinding Gear Games' patch notes**, for `data/legacy/curated.json`. Each
  entry names the note it is taken from, or the post of the same forum that
  says what a league leaves behind when it ends. Where a note retires a
  group without naming its members ("Incubators", "old Talisman base
  types"), the members' names are the game's own, as the game data RePoE
  exports has them.
- **The wiki is not a source.** Its licence is non-commercial share-alike,
  which a GPL release cannot carry. It may be read to cross-check, and
  nothing is copied from it. A separate download of its data was considered
  and closed as not needed (#843): what it had that was missing here has a
  source of its own.

## For each release

Each league retires something, so the dataset is refreshed before the
version pull request of a release (`RELEASE.md`, "The legacy reference
dataset"):

```sh
git clone --depth 1 https://github.com/PathOfBuildingCommunity/PathOfBuilding.git <somewhere>
python3 -I tools/legacy_dataset/build_legacy_dataset.py vendor <somewhere>
python3 -I tools/legacy_dataset/build_legacy_dataset.py build
git diff --stat data/legacy
```

`vendor` replaces the copy and records the commit. `build` writes the
dataset and prints what it counted; a line it prints before that is
something in Path of Building's files worth a look (see "Known oddities").
Review both diffs: the dataset has one unique to a line, so its diff is the
uniques that changed. Add to `curated.json` what the league's patch notes
retire, and take out what they bring back. Commit the copy, `curated.json` and the dataset together.

`tst_golden` builds the items of the sample with the dataset, so a refresh
can change which of them is a legacy item and why. It then fails with the
lines that differ; rewrite the golden files (`BUILD.md`, "Golden files"),
read what changed, and commit them with the dataset.

Then check the retired modifiers against the game data of the day, whether
or not an entry was added: a league can bring a line back.

```sh
git clone --depth 1 https://github.com/repoe-fork/repoe-fork.github.io.git <elsewhere>
python3 -I tools/legacy_dataset/check_retired_mods.py <elsewhere>/data
```

It prints every source it finds for a line an entry calls retired, and
exits with 1 when it found one. Take the line, or the item class, out of the
entry; see "Retired modifiers" below.

`build --check` writes nothing and fails when the dataset is not what the
inputs give. The `legacy_dataset` test does the same, so a copy or a
`curated.json` committed without its dataset fails the pull request.

When `build` stops with a line it cannot read, Path of Building has a shape
the script does not know: a new header or a new mark. Teach the script the
shape, with a test, instead of editing the copy.

## The format

One JSON object. `format` is 6; the script and `LegacyReference` change
together, and the reader refuses a key it does not know.

```json
{
  "format": 6,
  "sources": [{"name": "...", "url": "...", "revision": "<commit>", "date": "YYYY-MM-DD",
               "licence": "MIT", "notice": "<the licence's text>"}],
  "uniques": [
    {"name": "Berek's Grip",
     "bases": [{"name": "Two-Stone Ring"}],
     "obtainable": true,
     "leagues": ["Domination", "Nemesis"],
     "variants": [{"name": "Pre 2.6.0", "retired_in": "2.6.0"},
                  {"name": "Pre 3.8.0", "retired_in": "3.8.0"},
                  {"name": "Current"}],
     "implicits": [{"text": "+(12-16)% to Cold and Lightning Resistances"}],
     "explicits": [{"text": "(10-15)% increased Cold Damage", "variants": [0]},
                   {"text": "(25-30)% increased Cold Damage", "variants": [1, 2]},
                   {"text": "+(30-40) to maximum Life"}]}
  ],
  "item_types": [
    {"name": "<base type>", "drops": false, "since": "<game version>", "source": "<address of the patch note>"},
    {"name": "Medium Cluster Jewel", "drops": false, "since": "3.16.0", "source": "<address>",
     "enchantments": ["Added Small Passive Skills grant: #% increased Effect of your Curses"]}
  ],
  "unique_notes": [
    {"name": "Iron Heart", "renamed_to": "The Iron Fortress", "since": "3.17.0", "source": "<address>"},
    {"name": "The Beachhead", "obtainable": false, "since": "3.28.0", "source": "<address>"}
  ],
  "retired_mods": [
    {"name": "Resistances on weapons",
     "lines": ["#% to Fire Resistance", "#% to Cold Resistance"],
     "item_classes": ["Daggers", "One Hand Swords"],
     "sections": ["explicit", "fractured", "crafted"],
     "since": "3.26.0", "source": "<address of the patch note>"}
  ]
}
```

A unique:

- `name` and `bases`. Usually one base type. A unique whose base type
  changed has one for each group of variants (Blightwell), and a name that
  is on several base types at once is several uniques (Grand Spectrum).
  Uniques are in order of name, then of first base type.
- `obtainable` is false where Path of Building says "Source: No longer
  obtainable".
- `leagues`, where Path of Building names any.
- `variants` and `versions` are the forms the unique has or had. Path of
  Building uses `versions` for the few uniques that have both a choice (which
  of three mods) and a history (Eber's Unification); the two are kept apart
  as it keeps them. A form whose name has "Pre x.y.z" in it has `retired_in`;
  one named by a version alone has `as_of` (see "Known oddities"); any other
  is a current form or a choice ("Fire", "Current").
- `implicits` and `explicits` are the mod lines, with rolls as ranges. A
  line's `variants` and `versions` are the forms that have it, counted from
  0; without them every form has it. So a line only retired forms have is a
  legacy line, which is how a unique can be judged line by line (#842).
  `flags` are `crafted`, `enchant` or `fractured`.
- A line can have `updated_in`, a game version: the patch notes of that
  version say the change that retired the line reached the copies there
  were, so a copy that still shows it is the item of today (see
  "`curated.json`"). Only a line no form of today has can have it.
- A line can have `retired_in`, a game version, where the patch notes say an
  old line Path of Building does not list: no form has the line now, whatever
  forms the unique has, and copies from before that version can. It names no
  forms and has no `updated_in`.

An item type says whether it can still be obtained (`drops`), since which
version, and where that is said. `name`, `drops` and `source` are required.
The name is the item's base type as the game sends it. Only types that can
still be in a stash are listed: what a note converted or deleted (the old
scarabs, the sextants, alternate quality gems, most league currency) is not.

A divination card (or the gem Vaal Breach) that a note calls "temporarily
disabled" is listed, since nothing gives it today, and has to leave the list
when a later note says it "has been re-enabled". Cards do come back: three
that 3.16.0 and 3.17.0 withdrew were listed here as gone until December 2026,
though 3.26.0 had brought them back (The Mayor, Squandered Prosperity,
Monochrome). So search the notes of each release for "re-enabled" and "once
again" as well as for what they retire.

With `enchantments`, the entry is of an item of the type that has one of
those enchantment lines, and says nothing of any other: a Medium Cluster
Jewel can be obtained, and one whose small passives grant aura or curse
effect cannot since 3.16.0, which moved those two to the Small Cluster Jewel
and left the ones there were (#841). A line is written with `#` for every
number, as a retired modifier's is; the wording is that of RePoE's
`cluster_jewels.json`, which tags both `old_do_not_use`.

A note on a unique is a fact written by hand about a unique's name. It says
one of two things, with the version and the source:

- `obtainable` false: the unique can no longer be obtained. This is for a
  unique Path of Building's lists do not have (a unique map, a Harbinger
  piece, a unique it computes) or has and does not mark. For the others,
  `uniques[].obtainable` says it.
- `renamed_to`: new copies have this name, and copies from before kept the
  old one, which is the note's `name`. A rename that reached existing items
  (Divide and Conquer, now Seething Fury) left no copy under the old name
  and is not listed.

### `curated.json`

Two lists, `item_types` and `uniques`, of entries with the keys above. An
entry says its facts of one `name`, or of each of its `names`: a note that
retires a group at once is written once. The dataset has a row for each
name; a name in two entries stops the script.

A third list, `unique_lines`, is where the patch notes win over Path of
Building's forms (#842). An entry names a unique (`name`), one of its lines
exactly as Path of Building writes it (`text`), a version (`updated_in`) and
the note (`source`), and says: the change of that version reached the copies
there were, "This change automatically affects existing items, but the
level will display incorrectly unless a Divine Orb is used". The line gets
`updated_in` in the dataset, and the legacy filter then takes a copy that
shows it for the item of today. A change a Divine Orb is needed for to get
at all is not such a change, and is not listed: those copies are legacy.
The script stops on an entry whose unique or line Path of Building does not
have, or whose line a form of today has, so a refreshed copy cannot leave an
entry behind unnoticed.

A fourth list, `retired_mods`, is written as it goes into the dataset, one
entry for each statement of a patch note: see "Retired modifiers".

A fifth list, `retired_lines`, is for an old line of a unique that Path of
Building does not list, though the patch notes give it and leave the copies
there were as they are. An entry names the unique (`name`), the `section`
(`implicit` or `explicit`), the line as Path of Building would write it
(`text`), the version that ended it (`retired_in`) and the note (`source`).
The script stops on an entry whose unique Path of Building does not have, or
whose line it has by now, so a refresh cannot leave one behind unnoticed.

A sixth list, `added_uniques`, is of uniques Path of Building has no text
for, because it computes them. `item` is the unique's text as Path of
Building would write it, one line of it to a string, and `sources` are the
notes that give its old lines. Only what the notes say is needed: the lines
of the Watcher's Eye that never changed are not there, since a line the
dataset does not have says nothing. The script stops when Path of Building
has a unique of that name.

## Retired modifiers

A retired modifier is one statement of a patch note that a modifier "can no
longer roll" on a kind of item (#846), that the crafting bench lost a craft,
or that a league did not stay (#845). The items that had the line kept it,
so the line on that kind of item makes a normal, magic or rare item a legacy
item (`src/itemlegacy/retiredmod.cpp`). An entry has:

- `name`, for whoever reads the file, and `since` and `source`: the version
  of the note and its address. All three are required.
- `lines`: each line with `#` for every number and no sign before it, as
  `AffixTable::KeyOf` writes an item's line. Take the text from the mod's
  row in RePoE's `mods.json`, which keeps a retired mod with its weights at
  zero, and not from the note, which describes a modifier in its own words.
- `item_classes`, as the game writes them: "Daggers", "Abyss Jewels".
- `sections`: where on the item the line counts, of `implicit`, `explicit`,
  `fractured` and `crafted`. A note that says a modifier can no longer roll
  takes `explicit` and `fractured`; `crafted` only when the note, or the
  bench of today, says the craft went too.
- `synthesised`, true for a line a synthesis no longer gives as an implicit.
  The entry is then for `implicit` alone, and counts only on an item the
  game flags synthesised that is not corrupted.

A note is not enough for an entry. It says a modifier left the ordinary
pool, and an essence, the crafting bench, a fossil, a veiled modifier, an
influence or a corruption often still gives the same line to the same kind
of item. `check_retired_mods.py` looks for each of those in a RePoE export,
and an entry stays only while it finds none. What that left out when the
section was first written (RePoE of 2026-12-23, game version 3.30):

- **Spell modifiers on daggers and warstaves** (3.8.0). The Essences of Woe,
  Misery, Anguish, Suffering, Torment and Scorn, the bench and two
  corruptions still give spell damage, cast speed, added spell damage and
  spell critical strike chance there.
- **Increased Damage with Poison on daggers and rune daggers** (3.25.0): a
  Shaper modifier still shows the line. The entry is for the other weapons.
- **Increased Burning Damage on weapons** (3.25.0): influenced wands,
  sceptres and staves still roll the line.
- **Global Critical Strike Chance and Multiplier on quivers** (3.14.0):
  essences still give them.
- **Damage taken from Mana before Life on body armours** (3.19.0): a fossil
  still gives it.
- **Modifiers a note moved or renamed without changing the line**: a prefix
  that became a suffix (3.15.0), the maximum resistances on shields that
  moved from influence to the ordinary pool (3.17.0).
- **"Curse Enemies with Level # … on Hit"** (3.12.0): RePoE has no mod that
  shows a level in the line, and the 3.12.0 notes do not say old items kept
  one.

What #845 looked at and left out (the same RePoE):

- **Infamous modifiers.** The 3.30.0 notes only end one source of them, the
  Afarud Rogue Exiles. Mercenaries of Trarthus is in the core game since
  3.29.0, and an Infamous Mercenary's items still have them.
- **Some modifiers "of the Sentinel"**, which RePoE keys
  `RecombinatorSpecial…`: maximum charges, Effect of Non-Curse Auras and
  Effect of your Marks, whose lines other modifiers have or had. The rest are
  an entry. GGG said that Recombinators would stop dropping with the league,
  and no text of theirs says whether the recombinator of Kingsmarch adds
  these. Trade searches by the maintainer on December 25, 2026, for fifteen of
  them, showed no item in the 3.30 league, and items in Standard.
- **Haunted modifiers with the line of another modifier.** An influence, an
  essence or a fossil still gives the same line to the same kind of item.
- **Crafts no note withdraws.** The bench no longer has them, but nothing
  found says since when, and `since` is required: reduced Mana Cost and
  "Total Mana Cost" on amulets, an additional curse, Life Regeneration
  percent, and crafts of the masters of before 3.5.0.

- **Lines no note withdraws.** RePoE has no source today for some lines that
  old items have, and no note was found that says since when: "Recharges #
  Charges when you take a Critical Strike" on flasks, the levels of every
  Intelligence, Dexterity or Strength skill gem on amulets.
- **Global Physical Damage on shields** (3.16.0): the Syndicate's Aisling
  still gives the line.
- **The names of a magic item's affixes.** A magic item's name says which
  modifiers it has, so a name no modifier of today has would tell an old item
  whose lines still roll. In a Standard stash of some 2,000 magic items that
  found about 20 that no other rule finds, nearly all of them flasks with
  the "Delinquent's" or "Sinner's" prefix (3.19.0), and it named cluster
  jewels of a current league wrongly, whose weights depend on the jewel's
  enchantment. So names are not read.

What the check cannot see: the implicits a synthesis gives, which no export
lists, so an entry with `synthesised` rests on its note alone; and a source
RePoE does not model as a weight, an essence or a bench craft: the Incursion
temple's modifiers ("Xopec's", "of Tacati"), the Elevated ones and the
Infamous ones have no weights, so look for the line among those by hand. A mod that
left the game keeps its weights in RePoE in some cases, so a source the
check prints can be a false alarm; it is never a false calm for the sources
above.

## What it does not hold, and cannot say

- **Whether old copies kept an old form.** A "Pre x.y.z" form says the
  unique read that way before that version. Some changes reached existing
  items and some did not; only the patch note of the change says which, and
  rolling an item again with a Divine Orb can move it to the current form
  line by line. `unique_lines` in `curated.json` has the lines found so far
  whose change reached existing copies while Path of Building still lists
  the old text; the notes were searched for the wordings "affects existing
  items" and "will display incorrectly", and older notes that state the rule
  for a whole block of changes were not gone through line by line.
- **Uniques Path of Building computes.** `Special/Generated.lua`,
  `Special/WatchersEye.lua` and `Special/BoundByDestiny.lua` are programs and
  their tables, not lists of items. They need Path of Building to run, so
  their uniques (Megalomaniac, Forbidden Shako, Sublime Vision, Impossible
  Escape, The Balance of Terror, Bound by Destiny and a few more) are not
  copied. Three of them have old copies the notes describe and are in
  `added_uniques`: the Watcher's Eye, Replica Dragonfang's Flight and Skin of
  the Lords. One change of the Watcher's Eye is left out there: Damage over
  Time Multiplier with Malevolence (3.8.0), since the note says it "affected
  all versions of the item".
- **Path of Exile 2.** Out of the legacy filters for now (#835); its game
  data has an empty dataset.
- **Mods of rare and magic items** other than the retired modifiers above.
  Their values are held against the game data the application downloads
  (`src/itemlegacy/oldvalue.cpp`, #845), which needs nothing from here.
- **A base type whose name went on.** The quiver base types of before
  3.17.0 and two of the old Talisman base types (Black Maw, Greatwolf) have
  the names of base types that drop today, so a name does not tell them
  apart; their implicit does (#838).
- **What no note retires.** Leagues that did not stay are often not in the
  patch notes at all. Bestiary nets and Bestiary Orbs, itemised corpses,
  breachstones and their splinters, currency shards, tattoos and the uniques
  and gems of the Curse of the Allflame league are not listed: no statement
  that they can no longer be obtained was found for them as they are today.
  The Kalguuran and Challenging Delirium Orbs are, since the notes that made
  them by a conversion say that it was their only source, and so are the
  charts and the Message in a Bottle of Curse of the Allflame, which "will
  not be going core" (the FAQ of 3.30).

## Known oddities

Things in Path of Building's files the dataset passes on as they are:

- A mod the game shows over two lines is two lines here, each with the same
  marks.
- Three forms are named by a version alone, beside a "Current" one: The Rat
  Cage and Rathpith Globe ("3.19.0"), Font of Thunder ("3.16.0"). They are
  not the current form, and the name does not say more. They have `as_of`
  and no `retired_in`.
- A line can be marked for a variant its unique does not declare (Mutewind
  Pennant's fifth of four). `build` prints such a line and keeps it for the
  variants that are declared.
- "Implicits: 1" counts lines, not mods of one form: where two forms each
  have their own implicit, both lines are implicits.
