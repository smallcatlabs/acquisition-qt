# RePoE excerpts

Real game data for tests, taken from the public RePoE files the application
downloads from `https://repoe-fork.github.io` (game version 3.29.3.6, as
given by that site's `version.txt` when the files were fetched on
2026-11-12).

## `stat_translations.json`

Whole entries of `stat_translations.min.json`, copied byte for byte. The
file is a JSON array with one source entry per line; nothing inside an
entry is edited. Entries were cut by their position in the source array
with a script that slices each top-level element's raw text out of the
file and checks that it parses to the same object.

Source positions, in file order: 790, 802, 1202, 1385, 1593, 1644, 1650,
1656, 1661, 1674, 1863, 2832, 2857, 7662, 8152.

Seven entries were added later, cut the same way from the file as served on
2026-12-01, game version 3.30.0.6, at its positions 2059 (a name that
carries markup, `[ElementalThorns|Elemental Thorns]`), 7352 (a cluster
jewel's notable, `1 Added Passive Skill is Bodyguards`), and 861, 1264,
1265, 2033 and 9194: the entries nearest to the lines `tst_item` shows to
fit no mod name (#429), and the one for Item Rarity, which does.

Three entries were added on 2026-12-23, copied from the excerpt in
`../payloads-repoe`, game version 3.30.0.6: those of the first translation there
for spell suppression, for a weapon's own physical damage and for an armour's
own armour. The trade site searches read by `tst_tradelink` ask for them, and
the site adds "(Local)" to the text of the last two (#766).

Five more were copied from the same excerpt on the same day, the first there
for each of movement speed, attack speed, energy shield recharge rate, ignite
duration and the effect of curses on you: stats the game writes the other way
round below zero (#780). The site's text of the last is the *reduced* one.

Three were copied from the same excerpt on 2026-12-24: the entry for maximum
Mana, a stat of one of the trade site searches, and those for increased Cold
Damage and increased Elemental Damage. The site has a pseudo stat of the text of
each of the last two.

Two more were copied from the same excerpt on the same day: the first there for
increased Armour that is not an armour's own, and for a weapon's own increased
Attack Speed. Each has the text of an entry above but for the site's "(Local)",
and stands before or after it as it does there (#798).

Four more were copied from the same excerpt on the same day, each the first
there with its text: increased Spell Damage, Critical Strike Multiplier for
Spell Damage, Spell Critical Strike Chance and Quality. They are lines of the
crucible trees of the item cases (`../items`), which would be filed under
their own text without them: `-2% to Spell Critical Strike Chance` under a
name with a minus, where the game data's name has the plus (#675).

## `mods.json`

Whole entries of `mods.min.json`, copied byte for byte, one source entry
(key and value) per line, cut the same way from the file as served on
2026-12-07, game version 3.30.0.6. The file gives the affix side of a mod
line (#551).

The entries are every one that is a prefix or a suffix (`generation_type`)
and has one of these stats, 175 in all:
`base_lightning_damage_resistance_%`, `additional_intelligence`,
`base_item_found_rarity_+%`, `map_azmeri_league`,
`minion_critical_strike_multiplier_+` and
`trigger_socketed_spell_on_skill_use_%` (96 entries, in file order), then
`chaos_damage_+%`, `base_avoid_freeze_%` and
`local_affliction_notable_bodyguards` (79, in file order). Every one,
whatever its domain. A mod is asked for the lines of its own `text`, the
numbers taken out, and for each line named below these are every prefix and
suffix of the whole file whose text shows it, so the line has the side here
that the whole file gives it, on a base item of this directory. That holds
for those lines only: the second line of a hybrid mod here ("#% chance to
Poison on Hit") is shown by mods this file does not have.

- Intelligence is a suffix wherever it is, the Wildwood is a rare map's
  suffix, the trigger is the bench's alone and a suffix, and the notable
  Bodyguards is a cluster jewel's prefix (`AfflictionNotableBodyguards`,
  whose spawn weights name `affliction_minion_life`, a tag no base item
  has).
- Item Rarity is a prefix and a suffix on the same items.
- Lightning resistance is a suffix, but for
  `DelveArmourLightningResistance1`, a prefix no item rolls today: every
  weight of it is zero, under `quiver`, `shield`, `body_armour`, `boots` and
  `gloves`.
- Chaos damage is a regular jewel's prefix (`ChaosDamageJewel`) and a
  fossil's suffix on one (`DelveJewelChaosDamage1`).
- Avoiding being frozen is a suffix gear rolls and a prefix the bench adds
  to boots (`JunMaster2AvoidFreeze2_`).

A mod is asked for a line's side on the items of its domain, or on every
item if no base item has its domain. Some of these mods are of a domain the
base items had none of (`brequel_graft`, `sanctum_relic`), which would have
made them mods for every item here and for their own items alone in the
whole file: `base_items.json` got a base item of each.

Nine entries that are no affix were added on 2026-12-24 for the legacy kinds
that are read from an enchantment's line (#837), from the export of game
version 3.30.0.6 in the repository behind the site,
`repoe-fork/repoe-fork.github.io` at `df587d9` (2026-12-04). That repository
has `mods.json` and no `mods.min.json`; an entry is written here as the min
file writes it, compact and without the members whose value is null, which
gives every entry of `../payloads-repoe` byte for byte.

- Five of the generation type `enchantment`, the Labyrinth's:
  `EnchantmentOfBladesOnHit1` (gloves, its text with markup),
  `EnchantmentSpellDodgeWhenHitBySpells1` (boots, its text on two lines),
  `EnchantmentIceSpearDamage2` (a helmet's, every spawn weight zero), and
  `EnchantmentFirestormExplosionAreaOfEffect1` and `2`, the two values of the
  line the real helmet of `stash-priced-by-note.json` has.
- The four whose key begins `HarvestFlaskEnchantment`, of the domain `flask`
  and the generation type `unique`: every enchantment the Horticrafting Bench
  gave a flask.

## `item_classes.min.json`

The whole file, unchanged, as served on 2026-12-01, game version 3.30.0.6:
the file of `../payloads-repoe`. It replaced the file of 3.29.3.6, which
had no class for parts for the Wickerman (#561).

## `base_items.json`

Whole entries of `base_items.min.json`, copied byte for byte. The file is
a JSON object with one source entry (key and value) per line; nothing
inside an entry is edited. Entries were cut by key with a script that
slices each value's raw text out of the file and checks that it parses to
the same object.

Keys, in file order: `Metadata/Items/Rings/Ring4`,
`Metadata/Items/Armours/Helmets/HelmetStr1`,
`Metadata/Items/Weapons/OneHandWeapons/OneHandSwords/OneHandSword1`,
`Metadata/Items/Flasks/FlaskLife1`, `Metadata/Items/Jewels/JewelInt`,
`Metadata/Items/Jewels/JewelAbyssCaster`,
`Metadata/Items/Currency/CurrencyRerollRare`,
`Metadata/Items/Maps/MapKeyTier16`,
`Metadata/Items/DivinationCards/DivinationCardTheDoctor`.

`Metadata/Items/Belts/Belt6` (Studded Belt) and
`Metadata/Items/Weapons/TwoHandWeapons/Bows/Bow20` (Spine Bow) were added
later, cut the same way from the file as served on 2026-11-30, game
version 3.30.0.6.

`Metadata/Items/Gems/SupportGemSpellTotem` (Spell Totem Support) was added
the same way from the file as served on 2026-12-01, the same game version:
a support gem among the base items, which gives the Mods filter no name.

`Metadata/Items/Gems/SkillGemEnergyBlade`,
`Metadata/Items/Weapons/OneHandWeapons/OneHandSwords/StormBladeOneHand`,
`Metadata/Items/Weapons/TwoHandWeapons/TwoHandSwords/StormBladeTwoHand`
and `Metadata/Items/Gems/SkillGemEyeOfWinter` were added the same way from
the file as served on 2026-12-01, the same game version: the three entries
named Energy Blade, a skill gem and two swords (#562), and the gem a
transfigured gem with an " of " of its own is named after (#561).

`Metadata/Items/Maps/MapKeyTier1`, `Metadata/Items/Maps/MapKeyTier11` and
`Metadata/Items/Viscera/VisceraJusticarCasticus` were added the same way
from the file as served on 2026-12-01, the same game version: the entries a
blighted map and a greater part for the Wickerman are found by without the
word the game puts before their names (#561).

`Metadata/Items/Gems/SkillGemBladeTrap` was added the same way from the file
as served on 2026-12-01, the same game version: an entry marked
`"release_state":"unreleased"` whose gem players hold (#561).

`Metadata/Items/Rings/Ring16` (Bone Ring),
`Metadata/Items/Weapons/OneHandWeapons/Wands/WandAtlas1` (Convoking Wand)
and `Metadata/Items/Maps/MapKeyTier6` (Map (Tier 6)) were added the same way
from the file as served on 2026-12-07, the same game version: the bases of
real items with a fractured, a crafted and a rare-only mod (the scenes
`stash-in-folder.json`, `character-guardian.json` and
`character-wickerman.json`), whose domain says which affixes can be on them
(#551).

`Metadata/Items/Armours/Boots/BootsStr1` (Iron Greaves) was added the same
way from the same file: boots, which the retired prefix for lightning
resistance names and the bench crafts a prefix on (#551).

`Metadata/Items/Jewels/JewelDex` (Viridian Jewel) and
`Metadata/Items/Jewels/JewelPassiveTreeExpansionLarge` (Large Cluster Jewel)
were added the same way from the same file: a regular jewel, of the domain
`jewel`, and a cluster jewel, of the domain `affliction_jewel` (#551). The
Cobalt Jewel above is of the file of 3.29.3.6, which gave a jewel the domain
`misc`.

`Metadata/Items/Relics/SanctumSpecialRelic1` (Sanctified Relic) and
`Metadata/Items/Chayula/TutorialGraft` (Fleshgraft) were added the same way
from the same file: the first base item of each of the domains
`sanctum_relic` and `brequel_graft`, so that the mods of `mods.json` of those
domains are a base item's here as they are in the whole file (#551).

`Metadata/Items/Weapons/TwoHandWeapons/TwoHandMaces/TwoHandMace11` (Spiny
Maul), `Metadata/Items/Weapons/OneHandWeapons/Wands/Wand13` (Imbued Wand),
`Metadata/Items/Weapons/TwoHandWeapons/Staves/Staff12` (Highborn Staff),
`Metadata/Items/Weapons/TwoHandWeapons/Bows/Bow16` (Thicket Bow) and
`Metadata/Items/Weapons/TwoHandWeapons/TwoHandAxes/TwoHandAxe18` (Despot Axe)
were copied on 2026-12-24 from the excerpt in `../payloads-repoe`, game
version 3.30.0.6: the bases of the five real items with a crucible tree,
which the item cases give other nodes (#666).

`Metadata/Items/Armours/Helmets/HelmetStr4` (Close Helmet),
`Metadata/Items/Belts/BeltFaridun` (Cord Belt),
`Metadata/Items/Armours/Gloves/GlovesStr1` (Iron Gauntlets) and
`Metadata/Items/Flasks/FlaskUtility2` (Ruby Flask) were added on 2026-12-24
from the export named under `mods.json` above, written the same way: the bases
of a real helmet with a Labyrinth enchantment, a real anointed belt and a real
flask an orb enchanted (the scenes `stash-priced-by-note.json`,
`stash-one-belt.json` and `character-guardian.json`), and gloves, which the
Labyrinth enchanted too (#837).

`Metadata/Items/Maps/MapKeyNightmareBoss` (Nightmare Map) and
`Metadata/Items/Maps/MapKeyReliquary` (Valdo Map) were copied on 2026-12-26
from the excerpt in `../payloads-repoe`, game version 3.30.0.6: the maps named
without a tier (#920).

`Metadata/Items/Rings/Ring9` (Moonstone Ring), `Metadata/Items/Belts/Belt2`
(Chain Belt) and `Metadata/Items/Jewels/JewelAbyssRanged` (Searching Eye
Jewel) were copied on 2026-12-30 from the excerpt in `../scenes-repoe`, game
version 3.30.0.9.2: the bases of the ring, the belt and the second abyss jewel
of the scenes a scenario starts with (`stash-priced-by-name.json`), which had
no category in a scenario's game data, so that a search by the category
*Rings* or *Belts* found nothing there (#985). The body armour and the
support gem of those scenes (`stash-two-items.json`: Loricated Ringmail and
Iron Will Support) still have no entry: an item without a category is a case
too.

## `base_items_several_classes.json`

The six entries of `base_items.min.json` for three names the game data
files under two item classes each (Polaric Invitation, Potent Chaotic
Resonator, Powerful Alchemical Resonator), cut the same way from the file as
served on 2026-12-01, game version 3.30.0.6. `tst_golden` shows with them
that such a name gets the same class whatever else is loaded (#390).

## `implicits_base_items.json`, `implicits_mods.json`

Ten base items and the nine mods that are their implicits, for the legacy
kind that compares an item's implicit with its base's (#838;
`tst_legacybaseimplicit`). Whole entries of `base_items.json` and `mods.json`
as served on 2026-12-24, game version 3.30.0.9.2, one entry (key and value)
per line. They were cut from the files that are not minified, read from
`raw.githubusercontent.com/repoe-fork/repoe-fork.github.io/master/data`, and
written again without white space: the content of an entry is unchanged, its
bytes are not those of the `.min.json` files.

Base items, in file order: `Metadata/Items/Rings/Ring9` (Moonstone Ring, whose
implicit 3.30 changed), `Ring2` (Coral Ring, for a catalyst's quality),
`Ring12`, `Ring13` and `Ring14` (three base items named Two-Stone Ring),
`Metadata/Items/Amulets/Amulet4` (Jade Amulet, a range),
`Metadata/Items/Weapons/OneHandWeapons/OneHandThrustingSwords/Rapier20` (Vaal
Rapier, a fixed value),
`Metadata/Items/Armours/Boots/BootsDexRitual1` (Cloudwhisper Boots, an
implicit of two lines), `Metadata/Items/Weapons/TwoHandWeapons/Bows/Bow20`
(Spine Bow, no implicit) and `Metadata/Items/Heist/HeistEquipmentBrooch3`
(Enamel Brooch, of the domain `heist_npc`).

The mods are the `implicits` of those base items, every one. They are in files
of their own so that the base items of `base_items.json` keep implicits the
mods of `mods.json` do not have, which is how the other suites build items.

## `legacy_scenes_base_items.json`, `legacy_scenes_mods.json`

The game data the legacy scenes are read with (`../scenes/README.md`, "The
legacy scenes"; `tst_legacyscenes`), so that each legacy rule (#835) judges
89 real items against the game data it would have in the application. Whole
entries of `base_items.json` and `mods.json` as served on 2026-12-24, game
version 3.30.0.9.2, cut and written as the two files above are: one entry
(key and value) per line, in file order, the content of an entry unchanged.

- Base items, 87: every entry whose `name` is the `baseType` of an item of
  those scenes, also where several entries share the name (three named
  Two-Toned Boots, two named Black Maw Talisman, two named Fire Arrow
  Quiver, two named Onyx Amulet). The gems socketed in those items have no entry.
- Mods, 619: the `implicits` of those base items, every one, and every entry
  of the generation type `enchantment` whose text, the numbers and the markup
  taken out, is an enchantment line of one of those items: all values of the
  Labyrinth's enchantment, not only the item's. One more is the Harvest
  enchantment of the flask of `stash-legacy-bought-items.json`
  (`HarvestFlaskEnchantmentDurationLoweredOnUse1_`), which is of the
  generation type `unique`.
  563 of them are prefixes and suffixes, for the items that are of the kind
  *Old modifier value* (#845): every one, of the item's domain or of no base
  item's, whose text shows the line that makes an item of the scenes one, and,
  since a mod can show two lines, every one that shows another line of an
  item of the scenes that one of these shows. A line of the scenes has all its
  mods here or none.

With the whole of both files the rules say the same of these items, each
reason word for word (checked 2026-12-25).

## `old_value_mods.json`

Whole entries of `mods.json` as served on 2026-12-23, game version 3.30.0.9.2,
written without the members whose value is null, one entry (key and value) per
line, in file order. The 78 entries are every prefix and suffix whose text,
the numbers taken out, shows one of these lines: "Gain # Mana per Enemy
Killed", "#% additional Elemental Resistances during Effect", "#% increased
Stun and Block Recovery" and "#% increased" and "#% reduced Charges per use".
`tst_legacyoldvalue` holds lines against them.
