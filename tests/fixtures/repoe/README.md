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

Four more were added the same way from the file as served on 2026-12-07,
the same game version, at its positions 500 (the crafting bench's trigger
craft, a text of two lines), 847 (`+# to Intelligence`), 9101 (`Minions have
+#% to Critical Strike Multiplier`) and 10559 (`Area contains the Viridian
Wildwood`): lines whose affix side the tests ask for (#551).

## `mods.json`

Whole entries of `mods.min.json`, copied byte for byte, one source entry
(key and value) per line, cut the same way from the file as served on
2026-12-07, game version 3.30.0.6. The file gives the affix side of a mod
line (#551).

The entries are every one that is a prefix or a suffix (`generation_type`)
and has one of these stats, 96 in all, in file order:
`base_lightning_damage_resistance_%`, `additional_intelligence`,
`base_item_found_rarity_+%`, `map_azmeri_league`,
`minion_critical_strike_multiplier_+` and
`trigger_socketed_spell_on_skill_use_%`. Every one, so that a line of one of
these stats has the side here that the whole file gives it, on a base item
of this directory: Intelligence is a suffix wherever it is, Item Rarity is a
prefix and a suffix on the same items, the Wildwood is a rare map's, and the
trigger is the bench's alone. Lightning resistance is a suffix, and among its
entries is `DelveArmourLightningResistance1`, a prefix no item rolls today:
every weight of it is zero, under `quiver`, `shield`, `body_armour`,
`boots` and `gloves`, the kinds of item that can still carry it.
`StrIntMasterItemRarityCrafted` is a craft the bench no longer offers.

## `crafting_bench_options.json`

Whole entries of `crafting_bench_options.min.json`, copied byte for byte, one
to a line, cut the same way from the file as served on 2026-12-07, game
version 3.30.0.6: every option that adds a mod of `mods.json`, at the
source positions 17, 20, 26, 27, 45, 46, 334, 728, 729 and 730. The bench
says which item classes it adds a mod to (#551).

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
`character-wickerman.json`), whose tags say which affixes can be on them
(#551).

`Metadata/Items/Armours/Boots/BootsStr1` (Iron Greaves) was added the same
way from the same file: boots, which the retired prefix for lightning
resistance names and a ring or a helmet does not (#551).

## `base_items_several_classes.json`

The six entries of `base_items.min.json` for three names the game data
files under two item classes each (Polaric Invitation, Potent Chaotic
Resonator, Powerful Alchemical Resonator), cut the same way from the file as
served on 2026-12-01, game version 3.30.0.6. `tst_golden` shows with them
that such a name gets the same class whatever else is loaded (#390).
