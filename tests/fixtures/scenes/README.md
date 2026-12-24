# Scenes

Real replies that tests assert on. A test reads one with `readScene(name)`
or `readSceneTab(name, ...)` (`tests/testfixtures.h`).

`../payloads` is something else: a sample, read only by the suites that read
every file in it. Its files are added, refreshed when the game changes a
reply, and retired (`../payloads/README.md`), so a test that named one of
them would break for no reason of its own. The rules, which the
`payloads_boundary` test checks (`cmake/payloads_boundary.cmake`):

- A reply file that a source under `tests/` names, `stash-<...>.json` or
  `character-<...>.json`, is a scene. So no test names a file of the sample.
- A scene is called `stash-<what>.json` or `character-<what>.json`, in lower
  case letters and hyphens. `tst_payloads` finds it by those patterns and
  reads it strictly, as it reads the sample; a file of the sample ends its
  name in a number, so the two are told apart by name.
- The scene of a Path of Exile 2 reply says the realm first:
  `poe2-character-<what>.json`, or `poe2-characters-<what>.json` for a
  character list. The two patterns above do not take such a name, so what
  reads every `character-*.json` as a Path of Exile 1 reply does not read
  one. `tst_payloads` reads these strictly too, by those two patterns of
  their own, and fails if a scene is taken by no pattern.
- The website's list of stash tabs is called `website-stash-index.json`, or
  `website-stash-index-<what>.json`. It is no stash tab, so it must not have
  a name that `stash-*.json` takes. `tst_payloads` reads it strictly by a
  pattern of its own.
- Every scene is named by a test. One that nothing reads is deleted.
- What is made from the sample changes with it: the game-data
  excerpt in `../payloads-repoe` and the golden files in
  `../payloads-golden`. Only `tst_golden` and the corpus tools name those
  directories; game data a test needs is in `../repoe`.
- `tst_golden` writes out what every item of every scene becomes and
  compares it with `../scenes-golden` (`../poe2-golden` for a Path of
  Exile 2 character), as it does for the sample, and asks the rules of
  `tests/corpusrules.h` of it. So a scene that is added or replaced has its
  game-data excerpt cut again (`../scenes-repoe/README.md`,
  `../poe2-repoe/README.md`) and its golden file written.

Nothing writes these files. To add a scene, copy a file of the sample (its
character and account names are already replaced) under a name that says
what it holds, and add a row below. A file that came into the sample after
December 14, 2026 has a stand-in for its tab's name and for a note without
a `~` too (`../payloads/README.md`); the scenes below keep the tab names
they have. A scene is replaced only when a test
needs something else of it, or when the game changes a reply so that the
scene no longer reads; the tests that read it change in the same pull
request.

The Path of Exile 2 scenes are not from the sample, which holds no such
reply. They are replies of the capture of December 13, 2026 (#640; N48 to
N55 in `docs/design/network-ground-truth.md` say what it showed), each one
whole: the character list as it was sent, and of a character's reply the
`character` object, as a user store would hold it. They are one account's
list and four of the eight characters it names. A character's name is
replaced as the export replaces one, by `ExampleCharacter<n>`, where n is
the character's place in the list, in the list and in the character's own
reply alike. Each is spelled as the export spells a reply; written on one
line again, it is the bytes that were received, but for the names.

The scene of the website is not from the sample either. It is the whole
reply of `character-window/get-stash-items`, captured by the maintainer on
December 22, 2026, for one account in the league `Covens` (#630). Each tab's
name is `Tab <n>`, where n is its place in the list, and each id, of a tab or
of an item, is a made-up one, 64 characters long as sent. So its ids match no
other scene's. It is spelled as the export spells a reply; written on one
line again, it is the bytes that were received, but for the names and ids.

| Scene | What it is | What a test can rely on |
|---|---|---|
| `character-guardian.json` | a Standard character | its guardian holds five items, one of them `Leer Cast` (a Festival Mask); it has equipment with gems socketed in it, an inventory, and seven jewels, each described in its `passives.jewel_data`; its wand, `Morbid Call` (a Convoking Wand), holds gems and has a fractured mod and the crafting bench's trigger craft |
| `character-wickerman.json` | a Covens character | its Wickerman holds two parts; a rare map in its inventory, `Pain Abyss` (`Map (Tier 6)`), has four explicit mods and then a rare-only one |
| `poe2-character-granted-skill.json` | a Path of Exile 2 character of level 4, the seventh of the list in `poe2-characters-two-leagues.json` | its shield, a `Splintered Tower Shield`, grants `Raise Shield`: the skill is the first of `skills`, with no `id` and with `x`, `y` and `inventoryId` sent as `null`, and is sent again in the shield's `socketedItems`, which has no socket for it; all three of its skills carry `weaponRequirements`; no skill has a support and no item a rune |
| `poe2-character-level-one.json` | a Path of Exile 2 character of level 1, the first of that list | the smallest reply: two flasks as `equipment`, `skills` and `jewels` empty, no `inventory`, and `passives` with nothing allocated |
| `poe2-character-null-override.json` | a Path of Exile 2 character of level 26, the fifth of that list, in the league `Conquerors of Wraeclast`; its `class` is `Witch3` | one of its nine `passives.skill_overrides`, `22820`, is `null`, and the other eight are nodes, each with an `id` (#678); three items carry `forgemarked` and `fractured`, and the first explicit mod of each has both as its `flags`: `Wrapped Sandals`, `Ruinous Withered Wand of Talent` and `Silk Robe`; the sandals have one socket, of type `rune`, with a `Lesser Desert Rune` in it, `runeMods` of their own and `bondedMods` on the rune; the wand grants `Chaos Bolt`, as the shield above grants its skill |
| `poe2-character-supported-granted-skill.json` | a Path of Exile 2 character of level 33, the eighth of that list | its `Rattling Sceptre` grants `Skeletal Warrior`, in which a support is socketed, `Meat Shield I`: skill and support have no `id`, in `skills` and in the sceptre alike, and are its only items without one; nine more supports sit in its other seven skills, each with an `id`; its `Beryl Woven Focus of the Mage` holds a `Desert Rune` in a socket of type `rune` |
| `poe2-characters-two-leagues.json` | the character list of a Path of Exile 2 account, the whole reply | eight entries, `ExampleCharacter1` to `ExampleCharacter8`, every one with `realm` `poe2`; six name the league `Early Access` and two `Conquerors of Wraeclast`; the fourth is `current`; the fifth's `class` is `Witch3` |
| `stash-blighted-maps.json` | a Blight tab | two items, both blighted maps (`Blighted Map (Tier 1)`, `Blighted Map (Tier 11)`) |
| `stash-captured-beast.json` | a premium tab | one item, a captured beast (`Farric Lynx Alpha`) with its `Genus`, `Group` and `Family` properties |
| `stash-folder.json` | a folder | named `~price 3333 chaos`; no items |
| `stash-in-folder.json` | a premium tab inside a folder | eleven items, one of them a belt and one a fractured ring, `Fate Finger` (a Bone Ring), whose fractured mod is lightning resistance |
| `stash-map-child.json` | a child of the map tab in `stash-map-parent.json` | one item, the unique map `Death and Taxes`; its `parent` is that tab's id |
| `stash-map-parent.json` | a map tab, as its own fetch answers | no items of its own; it lists three children, one of them the tab in `stash-map-child.json` |
| `stash-one-belt.json` | a premium tab | one item, a belt |
| `stash-one-helmet.json` | a premium tab | one item, a helmet (`Glyph Corona`, a Divine Crown); four gems are socketed in it, the second a Frenzy |
| `stash-priced-by-name.json` | a premium tab | named `~price 2 chaos`; three items, each with explicit mods and none with a socket |
| `stash-priced-by-name-public.json` | a public premium tab | named `~price 20 chaos`; three items |
| `stash-priced-by-note.json` | a public premium tab | one item, with the note `~price 3 chaos` |
| `stash-two-items.json` | a premium tab | no price; two items: a body armour with one gem socketed in it, then a jewel (`Hollow Vision`) |
| `stash-unique-child.json` | a child of the unique tab in `stash-unique-parent.json` | one item, the unique bow `Silverbranch`; its `parent` is that tab's id |
| `stash-unique-parent.json` | a unique tab, as its own fetch answers | no items of its own; it lists eight children, one of them the tab in `stash-unique-child.json` |
| `stash-veiled-suffix.json` | a quad tab, cut to one item from a reply of December 21, 2026 | a rare ring, `Cataclysm Spiral` (an Iron Ring), with three explicit mods and one veiled mod, a suffix, sent as an object |
| `stash-viscera.json` | a premium tab | five items: three parts for the Wickerman, one of them `Greater Justicar's Helm`, beside boots and a ring |
| `website-stash-index.json` | the website's list of an account's stash tabs, the whole reply | 48 tabs, numbered 0 to 47 in order, each `id` 64 characters long and unique in its first ten; no folder among them, but tabs of the map and unique types (11, 13 and 14); beside the list, the 22 items of the first tab, a quad tab, one of them a ring with a veiled suffix sent as an object |
