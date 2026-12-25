# The legacy reference dataset

The game's replies never say that an item is legacy. The legacy filters
(#835) find such items by comparing an item with what is known of older
versions of the game, and for unique items and item types that is a table no
source publishes in a usable form. This directory makes that table (#840):

| Path | What it is |
|---|---|
| `tools/legacy_dataset/build_legacy_dataset.py` | The script that writes the dataset. Python's standard library only; it reads no network. |
| `tools/legacy_dataset/test_build_legacy_dataset.py` | Its tests; ctest runs them as `legacy_dataset`. |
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
  nothing is copied from it. Its data may come later as a separate download
  from a repository of its own (#843).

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
retire. Commit the copy, `curated.json` and the dataset together.

`build --check` writes nothing and fails when the dataset is not what the
inputs give. The `legacy_dataset` test does the same, so a copy or a
`curated.json` committed without its dataset fails the pull request.

When `build` stops with a line it cannot read, Path of Building has a shape
the script does not know: a new header or a new mark. Teach the script the
shape, with a test, instead of editing the copy.

## The format

One JSON object. `format` is 3; the script and `LegacyReference` change
together, and the reader refuses a key it does not know.

```json
{
  "format": 3,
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
    {"name": "<base type>", "drops": false, "since": "<game version>", "source": "<address of the patch note>"}
  ],
  "unique_notes": [
    {"name": "Iron Heart", "renamed_to": "The Iron Fortress", "since": "3.17.0", "source": "<address>"},
    {"name": "The Beachhead", "obtainable": false, "since": "3.28.0", "source": "<address>"}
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

An item type says whether it can still be obtained (`drops`), since which
version, and where that is said. `name`, `drops` and `source` are required.
The name is the item's base type as the game sends it. Only types that can
still be in a stash are listed: what a note converted or deleted (the old
scarabs, the sextants, alternate quality gems, most league currency) is not.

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
  their uniques (Megalomaniac, Forbidden Shako, Watcher's Eye, Sublime
  Vision, Skin of the Lords, Impossible Escape, The Balance of Terror, Bound
  by Destiny and a few more) are not copied and not in the dataset.
- **Path of Exile 2.** Out of the legacy filters for now (#835); its game
  data has an empty dataset.
- **Mods of rare and magic items**, which are #845.
- **A base type whose name went on.** The quiver base types of before
  3.17.0 and two of the old Talisman base types (Black Maw, Greatwolf) have
  the names of base types that drop today, so a name does not tell them
  apart; their implicit does (#838).
- **What no note retires.** Leagues that did not stay are often not in the
  patch notes at all. Bestiary nets and Bestiary Orbs, itemised corpses,
  breachstones and the Delirium Orbs that exist only by conversion
  (Kalguuran, Challenging) are not listed: no statement that they can no
  longer be obtained was found for them as they are today.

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
