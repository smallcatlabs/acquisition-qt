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

The legacy scenes, `stash-legacy-<what>.json`, are not from the sample
either. They are 52 tabs of one account's Standard stash as a refresh of
December 24, 2026 stored them, exported as the sample is
(`tests/export_replies.py`, which replaces a tab's name and a note without a
`~`) and each cut to the items named below with `tests/cut_replies.py`, which
keeps an item whole: 72 items, picked because a legacy rule (#835) says
something of them, or says nothing where one could think it would (#844).
The account's owner agreed to their publication. `tst_legacyscenes` lists
every item with the kinds it is of and each rule's reason; the last column
below gives the kinds by name. The game data they are read with is in
`../repoe` (`legacy_scenes_base_items.json`, `legacy_scenes_mods.json`).

One legacy scene is not of that refresh. `stash-legacy-bought-items.json` is
a whole tab of the same stash as stored on December 25, 2026, exported the
same way and not cut: 17 items its owner bought that day in Standard, for the
kinds the stash had no item of and for what no rule finds yet. The owner
agreed to its publication too. Its item ids are the game's.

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
| `stash-legacy-abyss-jewel-and-ring.json` | a quad tab, cut | two items: `Foul Bane Synthesised Murderous Eye Jewel` (Synthesised and Retired modifier); `Skull Gyre Iron Ring` (Retired modifier) |
| `stash-legacy-abyss-jewel-curse-effect.json` | a premium tab, cut | one item: `Hollow Glare Hypnotic Eye Jewel` (Retired modifier) |
| `stash-legacy-abyss-jewel-damage-reduction.json` | a premium tab, cut | one item: `Morbid Orb Ghastly Eye Jewel` (Retired modifier and Old modifier value) |
| `stash-legacy-abyss-jewel-minion-speed.json` | a premium tab, cut | one item: `Whispering Globe Ghastly Eye Jewel` (Retired modifier and Old modifier value) |
| `stash-legacy-amethyst-ring.json` | a premium tab, cut | one item: `Carrion Gyre Amethyst Ring` (Base implicit) |
| `stash-legacy-awakened-gem.json` | a gem tab, cut | one item: `Awakened Controlled Destruction Support` (Discontinued) |
| `stash-legacy-axe-bleeding.json` | a premium tab, cut | one item: `Viper Thirst Sundering Axe` (Retired modifier) |
| `stash-legacy-black-maw-talisman.json` | a premium tab, cut | one item: `Sol Choker Black Maw Talisman` (of no legacy kind) |
| `stash-legacy-bloodboil.json` | a premium tab, cut | one item: `Bloodboil Coral Ring` (Renamed) |
| `stash-legacy-bought-items.json` | a premium tab, whole | 17 items: `Soul Catcher Quartz Flask` (Harvest flask enchantment), `Anarchy Leaguestone`, an unidentified unique `Carved Wand` and two Medium Cluster Jewels, `Eagle Wound` and `Brood Glimmer` (Discontinued), `Carrion Collar Turquoise Amulet`, `Eagle Trail Dragonscale Boots`, `Chayula's Grasping Mail of Haunting` and `Victory Glance Lich's Circlet`, a rare with the Sentinel recombinator line `Your Cold Damage can Ignite` (Retired modifier), `Iron Heart Crusader Plate` (Renamed), `Blight Knot Ruby Ring` (Old modifier value), two fractured uniques, `Circle of Regret Topaz Ring` and `Perepiteia Ezomyte Spiked Shield`, each with `fractured` on the item and `flags.fractured` on one explicit line (Fractured unique), `Skin of the Lords Simple Robe`, which holds an incubator (Incubated, Old variant), `Watcher's Eye Prismatic Jewel` (Old variant), an unidentified `Superior Imbued Wand` of the relic frame (`frameType` 10), which no rule finds, and `Replica Dragonfang's Flight Onyx Amulet` (Old variant), one of whose lines the game sends with markup, `+3 to Level of all [Metadata/Items/Gems/SkillGemChainHook<gemlevel=0>\|Chain Hook] Gems` |
| `stash-legacy-bow-bleeding.json` | a premium tab, cut | one item: `Vengeance Wing Imperial Bow` (Retired modifier) |
| `stash-legacy-bow-poison.json` | a premium tab, cut | one item: `Vortex Reach Maraketh Bow` (Retired modifier) |
| `stash-legacy-catalysed-ring.json` | a premium tab, cut | two items: `Rapture Wrap Vaal Regalia` (Retired modifier); `Pain Turn Amethyst Ring` (Retired modifier and Base implicit) |
| `stash-legacy-claw-poison.json` | a premium tab, cut | one item: `Damnation Hunger Eagle Claw` (Retired modifier) |
| `stash-legacy-clutching-talisman.json` | a premium tab, cut | one item: `Death Gorget Clutching Talisman` (Discontinued) |
| `stash-legacy-convoking-wand.json` | a premium tab, cut | one item: `Beast Cry Convoking Wand` (Base implicit) |
| `stash-legacy-corrupted-jewels.json` | a premium tab, cut | two items: `Fortress Covenant Cobalt Jewel` (Old variant); `Energised Armour Crimson Jewel` (of no legacy kind) |
| `stash-legacy-crucible-maul.json` | a premium tab, cut | one item: `Spiny Maul` (Crucible) |
| `stash-legacy-demons-horn.json` | a premium tab, cut | one item: `Demon's Horn` (Base implicit) |
| `stash-legacy-divination-distillate.json` | a flask tab, cut | one item: `Divination Distillate Large Hybrid Flask` (Old variant) |
| `stash-legacy-enchanted-gloves.json` | a premium tab, cut | three items: `Call of the Brotherhood Two-Stone Ring` (Incubated); `Survival Instincts Viridian Jewel` (Discontinued and Old variant); `Maligaro's Virtuosity Deerskin Gloves`, with 4 gems socketed in it (Labyrinth enchantment) |
| `stash-legacy-enchanted-helmet-and-boots.json` | a premium tab, cut | three items: `Pain Hoof Shagreen Boots` (Labyrinth enchantment); `Dire Ward Deicide Mask` (Labyrinth enchantment); `Frigid Carved Wand of Craft` (Discontinued and Retired modifier) |
| `stash-legacy-fiend-dagger.json` | a premium tab, cut | one item: `Chimeric Skewer Fiend Dagger` (Retired modifier and Base implicit) |
| `stash-legacy-flasks.json` | a flask tab, cut | four items: `Endless Gold Flask of the Lynx` (of no legacy kind); `Taste of Hate Sapphire Flask` (Old variant); `Dabbler's Topaz Flask of the Dove` (Retired modifier); `Bismuth Flask of the Hummingbird` (Retired modifier) |
| `stash-legacy-forbidden-flame.json` | a premium tab, cut | one item: `Forbidden Flame Crimson Jewel` (of no legacy kind) |
| `stash-legacy-forbidden-taste.json` | a flask tab, cut | one item: `Forbidden Taste Quartz Flask` (Old variant) |
| `stash-legacy-foulborn-unique.json` | a premium tab, cut | one item: `Foulborn Rime Gaze Mind Cage` (of no legacy kind) |
| `stash-legacy-fragments.json` | a fragment tab, cut | two items: `Esh's Breachstone` (of no legacy kind); `Sacrifice at Midnight` (Discontinued) |
| `stash-legacy-imbued-wand.json` | a premium tab, cut | three items: `Soul Branch Imbued Wand` (Discontinued); `Honour Desire Cobalt Jewel` (Retired modifier); `Honour Breaker Brass Maul` (Retired modifier and Old modifier value) |
| `stash-legacy-inward-eye.json` | a premium tab, cut | three items: `Crown of the Inward Eye Prophet Crown` (Labyrinth enchantment); `Diviner's Incubator` (Discontinued); `Viper Breeze Synthesised Assassin Bow` (Synthesised, Retired modifier and Old modifier value) |
| `stash-legacy-jewel-mana-cost.json` | a premium tab, cut | two items: `Pandemonium Heart Crimson Jewel` (Retired modifier and Old modifier value); `Havoc Butcher Siege Axe` (Retired modifier and Old modifier value) |
| `stash-legacy-mace-bleeding.json` | a premium tab, cut | one item: `Rune Smasher Wyrm Mace` (Retired modifier) |
| `stash-legacy-map-series-fourteen.json` | a child of a map tab, cut | one item: `Hate Trap Map (Tier 7)` (of no legacy kind) |
| `stash-legacy-map-series-thirteen.json` | a child of a map tab, cut | one item: `Forsaken Haven Map (Tier 10)` (of no legacy kind) |
| `stash-legacy-map-series-twenty-four.json` | a child of a map tab, cut | one item: `Map (Tier 16)` (of no legacy kind) |
| `stash-legacy-moonstone-ring.json` | a normal tab, cut | three items: `Piscator's Vigil Imbued Wand` (Discontinued and Old variant); `Ralakesh's Impatience Riveted Boots` (Old variant); `Plague Grasp Moonstone Ring` (Base implicit) |
| `stash-legacy-orb-of-binding.json` | a currency tab, cut | one item: `Orb of Binding` (Discontinued) |
| `stash-legacy-perandus-coin.json` | a currency tab, cut | two items: `Perandus Coin` (Discontinued); `Cartographer's Chisel` (Discontinued) |
| `stash-legacy-primordial-staff.json` | a quad tab, cut | one item: `Wrath Goad Primordial Staff` (Base implicit) |
| `stash-legacy-rustic-sash.json` | a premium tab, cut | one item: `Sorrow Clasp Rustic Sash` (Retired modifier) |
| `stash-legacy-scourged-helmet.json` | a premium tab, cut | two items: `Gloom Ward Eternal Burgonet` (Labyrinth enchantment and Retired modifier); `Hypnotic Crown Mind Cage` (Scourged and Labyrinth enchantment) |
| `stash-legacy-scouting-report.json` | a currency tab, cut | one item: `Influenced Scouting Report` (Discontinued) |
| `stash-legacy-signal-fire.json` | a premium tab, cut | one item: `The Signal Fire Fire Arrow Quiver` (Discontinued and Old variant) |
| `stash-legacy-spiked-gloves.json` | a premium tab, cut | one item: `Corpse Grip Spiked Gloves` (Base implicit) |
| `stash-legacy-spirit-shield.json` | a quad tab, cut | one item: `Empyrean Call Fossilised Spirit Shield` (Base implicit) |
| `stash-legacy-sword-bleeding.json` | a premium tab, cut | one item: `Blasting Elder Sword of Bloodletting`, with 3 gems socketed in it (Retired modifier) |
| `stash-legacy-syndicates-garb.json` | a premium tab, cut | one item: `Sol Shell Syndicate's Garb`, with 6 gems socketed in it (of no legacy kind) |
| `stash-legacy-talisman-quantity.json` | a premium tab, cut | one item: `Grim Heart Spinefuse Talisman` (Discontinued and Retired modifier) |
| `stash-legacy-the-beachhead.json` | a child of a map tab, cut | one item: `The Beachhead Map (Tier 15)` (Discontinued) |
| `stash-legacy-two-hand-sword-bleeding.json` | a quad tab, cut | one item: `Smoking Footman Sword of Haemophilia` (Crucible and Retired modifier) |
| `stash-legacy-two-life-lines.json` | a premium tab, cut | one item: `Rift Visage Eternal Burgonet`, with 4 gems socketed in it (Labyrinth enchantment); two of its explicit lines are `+# to maximum Life`, and the second is flagged `crafted`: the game keeps a crafted line apart from a rolled one of the same stat, and sums what it flags alike |
| `stash-legacy-two-toned-boots.json` | a premium tab, cut | one item: `Sol Stride Two-Toned Boots` (Base implicit) |
| `stash-legacy-war-buckler.json` | a premium tab, cut | one item: `Empyrean Sanctuary War Buckler` (Retired modifier) |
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
