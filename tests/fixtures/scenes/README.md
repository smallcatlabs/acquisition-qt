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
  one: a test reads it by its name.
- Every scene is named by a test. One that nothing reads is deleted.
- What is made from the sample changes with it: the game-data
  excerpt in `../payloads-repoe` and the golden files in
  `../payloads-golden`. Only `tst_golden` and the corpus tools name those
  directories; game data a test needs is in `../repoe`.

Nothing writes these files. To add a scene, copy a file of the sample (its
character and account names are already replaced) under a name that says
what it holds, and add a row below. A scene is replaced only when a test
needs something else of it, or when the game changes a reply so that the
scene no longer reads; the tests that read it change in the same pull
request.

The Path of Exile 2 scenes are not from the sample, which holds no such
reply. They are replies of the capture of December 13, 2026 (#640), each one
whole: of a character's reply the `character` object, as a user store would
hold it. A character's name is replaced as the export replaces one, by
`ExampleCharacter<n>`, where n is the character's place in the account's
character list. Each is spelled as the export spells a reply; written on one
line again, it is the bytes that were received, but for the name.

| Scene | What it is | What a test can rely on |
|---|---|---|
| `character-guardian.json` | a Standard character | its guardian holds five items; it has equipment with gems socketed in it, an inventory, and seven jewels, each described in its `passives.jewel_data`; its wand, `Morbid Call` (a Convoking Wand), has a fractured mod and the crafting bench's trigger craft |
| `character-wickerman.json` | a Covens character | its Wickerman holds two parts; a rare map in its inventory, `Pain Abyss` (`Map (Tier 6)`), has four explicit mods and then a rare-only one |
| `poe2-character-null-override.json` | a Path of Exile 2 character of level 26, the fifth of its account's list, in the league `Conquerors of Wraeclast`; its `class` is `Witch3` | one of its nine `passives.skill_overrides`, `22820`, is `null`, and the other eight are nodes (#678) |
| `stash-blighted-maps.json` | a Blight tab | two items, both blighted maps (`Blighted Map (Tier 1)`, `Blighted Map (Tier 11)`) |
| `stash-captured-beast.json` | a premium tab | one item, a captured beast (`Farric Lynx Alpha`) with its `Genus`, `Group` and `Family` properties |
| `stash-folder.json` | a folder | named `~price 3333 chaos`; no items |
| `stash-in-folder.json` | a premium tab inside a folder | eleven items, one of them a belt and one a fractured ring, `Fate Finger` (a Bone Ring), whose fractured mod is lightning resistance |
| `stash-map-child.json` | a child of the map tab in `stash-map-parent.json` | one item, the unique map `Death and Taxes`; its `parent` is that tab's id |
| `stash-map-parent.json` | a map tab, as its own fetch answers | no items of its own; it lists three children, one of them the tab in `stash-map-child.json` |
| `stash-one-belt.json` | a premium tab | one item, a belt |
| `stash-one-helmet.json` | a premium tab | one item, a helmet; four gems are socketed in it, the second a Frenzy |
| `stash-priced-by-name.json` | a premium tab | named `~price 2 chaos`; three items, each with explicit mods and none with a socket |
| `stash-priced-by-name-public.json` | a public premium tab | named `~price 20 chaos`; three items |
| `stash-priced-by-note.json` | a public premium tab | one item, with the note `~price 3 chaos` |
| `stash-two-items.json` | a premium tab | no price; two items: a body armour with one gem socketed in it, then a jewel (`Hollow Vision`) |
| `stash-viscera.json` | a premium tab | five items: three parts for the Wickerman, one of them `Greater Justicar's Helm`, beside boots and a ring |
