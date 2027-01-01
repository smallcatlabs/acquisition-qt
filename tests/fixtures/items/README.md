# Items

One item in each file, as the stash API sends one: the cases of "this item
becomes this". `tst_golden` reads every `*.json` here as the one item of a
tab of its own, with the game data of `../scenes-repoe`, writes out what the item
becomes (`tests/corpusdump.h`: its fields, mod table, tooltip, Path of
Building text, and what every search filter reads from it) and compares that
with the file of the same name in `../items-golden`. It asks the rules of
`tests/corpusrules.h` of it too.

A fix for what the application makes of an item adds its item here, not a
test function:

1. Write the item to a file named for what it shows, in lower case letters
   and hyphens. Not `stash-...` or `character-...`: those are replies
   (`../scenes/README.md`). A real item is copied from a reply, character
   and account names replaced as the sample has them; an item nobody has
   seen is made up from the shapes the game sends (`AGENTS.md`, "Fixtures use
   what the game actually sends") and has an id that says so.
2. Cut the game data again, as `../scenes-repoe/README.md` says: the excerpt
   holds what the scenes and these items use, and the tool fails if they
   become something else with it than with the whole game data.
3. `QT_QPA_PLATFORM=offscreen ACQ_UPDATE_GOLDEN=1 ./build/dev/tests/acq_tests tst_golden`
   writes the golden file. Read it: it is the expectation, and nothing but
   the rules checks that it is right.
4. Add a row below.

Nothing is compiled and no CMake file changes. The golden file's lines that
the fix changes, in the pull request, are the proof that the fix does
something; before the fix the same command shows them wrong.

An item that needs its reply around it (a character's equipment, a tab's
name, a parent tab) is a scene.

The files whose names begin with `mix-` have no row. They are 110 real items
from a user store, there for what goes together and not for one case each
(#1016): an item class with a rarity, an influence with a craft, a crucible
tree with a fractured line, a corrupted item nobody has identified. A script
listed the features of each of the 44,707 items of the permanent leagues, and the pairs
of them, and chose the fewest items that have every feature and every pair
found on ten items or more that no real item of the repository had, and then
twelve with the most of the rarer pairs. The golden file is all that is
claimed of them. One that shows a defect gets a name and a row of its own.

An item from a user store has an id made from its file's name, no note but one
that is made up, its place in the tab as 0, 0, and a permanent league.

Most rows below were test functions of `tst_item` that built one item and
compared a few of its fields. The item is the file; what the function compared
is in the golden file, with everything else the item becomes. "Made up" says
that no reply seen has the item: its fields are in the forms the game sends,
and its base type is one of the game's, so that it has a class and, where the
row is about the copied text, is an item Path of Building takes. A real item
given other fields (a crucible tree's nodes, a name) has an id that begins
`made-up-` too.

| Item | What it is | What its golden file shows |
|---|---|---|
| `a-belt-with-a-veiled-suffix.json` | a real belt, `Wrath Bind` (a Studded Belt), as the stash API sent it | the copied text in the game's own format: a header above each mod, and the veiled suffix under the game's name for it, `{ Suffix Modifier "of the Veil" }` (#548) |
| `a-bow-with-two-veiled-mods.json` | a real bow, `Storm Thunder` (a Spine Bow), as the stash API sent it | the properties as a section of their own that begins with the kind of weapon; the sockets line, which the game ends with a space; a veiled prefix and a veiled suffix (#548) |
| `a-bow-whose-veiled-mods-are-texts.json` | the same real bow as the stash API sent it on 1 December 2026, when `veiledMods` was a list of identifiers (`["Prefix01", "Suffix06"]`, N58): what a reply stored before 18 December holds | the same as the bow above, line for line: a reply stored before the change is read, and its veiled prefix and suffix are counted (#969) |
| `a-wand-whose-craft-is-fractured.json` | real, from a user store: a Convoking Wand whose bench craft, the trigger, is crafted and fractured both | the line is filed as a fractured one, under `{ Fractured Master Crafted Suffix Modifier }`; the item is crafted and fractured both (#668, #680) |
| `a-mod-on-two-kinds-of-line.json` | real, from a user store: a Ruby Ring with fire resistance as an implicit and as an explicit line | a mod on two kinds of line is one mod, its value their sum, and each line reaches a total once (#262) |
| `life-strength-and-all-attributes.json` | real, from a user store: an Onyx Amulet | the site's total life is the life and half of the Strength, a half kept; its total mana half of the Intelligence (T42, T43) |
| `strength-alone.json` | real, from a user store: an unidentified Heavy Belt, whose one line is its implicit | total life needs no line of life, and there is no total mana (T42) |
| `dexterity-and-intelligence.json` | real, from a user store: a Turquoise Amulet | total mana needs no line of mana (T43) |
| `all-elemental-resistances.json` | real, from a user store: an unidentified Etched Kite Shield, whose one line is its implicit | the line counts once for each element, so three times toward both totals, and not for chaos (T44) |
| `all-resistances.json` | real, from the sample or a scene: a Grasping Mail with a line of All Resistances | the line counts for chaos too: three times toward the elemental total and four toward the total of all (T44) |
| `a-mod-of-every-kind-the-sites-totals-sum.json` | made up: sixteen lines: one of every kind the site's other totals sum, and of the kinds they leave out. No item has sixteen lines. | the totals whose text is no mod's: energy shield, critical strikes, life regenerated, spell damage of each element, damage added to attacks (T38, T45) |
| `mods-named-like-the-sites-totals.json` | made up: seven lines whose mod names are also the text of a total of the site. No one item can have them. | such a total has a name of its own, `pseudo ...`, and the mod's value stays the mod's |
| `item-rarity-in-both-of-its-texts.json` | made up: item rarity as the game wrote it before 3.30 and as it writes it now | the total counts both texts, of which the game data names one |
| `a-stack-size-without-a-slash.json` | made up: a stack whose size is sent as `7`, a form no reply has had | the count is the whole value (#229) |
| `requirements-spelled-out.json` | real, from the sample or a scene: an unidentified Demon's Horn, whose one requirement is spelled `Intelligence` | the requirement has its short name where a number is read, and the tooltip keeps the name the game sent (#263) |
| `a-ring-with-catalyst-quality.json` | real, from the sample or a scene: an Amethyst Ring with `Quality (<kind>)` | it is read as Quality, and the property keeps the game's name and text (#263, #1002) |
| `resonator-sockets.json` | real, from the sample or a scene: a Powerful Alchemical Resonator with three sockets (`DV`) | a resonator socket is a socket, each a group of its own, and has no colour (#267) |
| `sockets-with-a-colour-and-no-attribute.json` | made up: four sockets that carry `sColour` and no `attr`. No reply has such a socket. | the colour is read in the colour's alphabet: `G` is green, not the attribute `G`, which is white |
| `a-mod-without-a-number.json` | real, from a user store: Wanderlust, `Cannot be Frozen` | a mod with no number has the value 0, not the NaN that passed every minimum and maximum (#265) |
| `a-ring-with-a-decimal-roll.json` | real, from a user store: a Breach Ring with a line of `0.26%` | `0.26` is read as that under a comma locale (the rule `locale`, #132) |
| `a-line-whose-first-stat-is-not-shown.json` | made up: `Projectiles have 30% chance to Return to you`, whose translation does not show its first stat | the line reaches its mod name, with `#` where the second stat stands (#265) |
| `energy-shield-on-three-kinds-of-line.json` | made up: energy shield as an implicit, an explicit and a crafted line | the site's total maximum Energy Shield counts the one mod wherever it stands (#764) |
| `a-trigger-of-another-level.json` | made up: the first of those lines at level 19, which is no mod of the game data here. The game sends level 20 alone. | the number in a name has to be the line's: the line is filed under its own text (#265) |
| `a-negative-roll-of-lightning-resistance.json` | real, from a user store: Ventor's Gamble, `-23% to Lightning Resistance` | a negative roll of a `+#` mod is that mod below zero, and takes from the totals (#265) |
| `increased-effect-of-curses.json` | real, from a user store: Coward's Legacy, `50% increased Effect of Curses on you` | the line is the site's *reduced* stat as well, below zero (#780) |
| `attack-speed-increased-and-reduced.json` | made up: `15% increased Attack Speed` as an implicit and `10% reduced Attack Speed` as an explicit line | the two forms add up under the site's name, each keeps its source under both names, and the total counts the reduced line below zero (#780) |
| `fire-resistance-from-every-source.json` | made up: fire resistance as an enchantment, an implicit, a vestigial, an explicit, a crafted, a fractured, a crafted and fractured, and a mutated line. No item can have them all: a mutated line is a unique's. | each source sums its own lines as the trade site does: explicit is every explicit line, a line both crafted and fractured has three sources, a vestigial one is implicit, and a total has no source |
| `a-line-with-two-numbers.json` | real, from a user store: a Battered Foil, `Adds 10 to 18 Fire Damage` | a line with two numbers has their mean |
| `a-cluster-jewels-notable.json` | real, from the sample or a scene: a Medium Cluster Jewel with the lines of its notables, markup and all | the `1` is part of the name and the mod has no value (#391) |
| `a-line-with-a-minus-of-its-own.json` | made up: `-5 to Accuracy Rating per 10 Dexterity on Unallocated Passives in Radius`, which the game data has an entry for beside the `+` one | the line goes to the entry with the minus, the number as written, and to the site's stat below zero (#780) |
| `lines-no-mod-name-fits.json` | four lines the game sent that fit no mod name of the game data, and one that fits; the item is made up. No one item can have them. | each of the four is in the mod table under its own text, its numbers written `#` and its sign kept, and under its source (#429) |
| `a-bonded-line-beside-the-same-mod.json` | made up: a rune's `Bonded:` line of fire resistance on an item that has fire resistance itself. A line of Path of Exile 2, read as an item of Path of Exile 1, as every file here is. | the bonded line stays under its own text and adds to no mod and no total (#645) |
| `names-where-the-game-data-has-a-placeholder.json` | four lines replies sent that name a passive or a support gem where the game data has a placeholder; the item is made up. No one item can have them. | each is found under its own text with the value it had under #419 (#430) |
| `a-gem-named-like-two-swords.json` | real, from a user store: the gem Energy Blade, whose name the game data gives a skill gem and two swords | an item of the name says by its frame which it is: a skill gem, and no item Path of Building takes (#562) |
| `a-transfigured-gem-whose-gem-has-an-of.json` | real, from the sample or a scene: Eye of Winter of Transience | a transfigured gem is found by the name before the last ` of ` in its own (#561) |
| `a-gem-the-game-data-calls-unreleased.json` | real, from the sample or a scene: the gem Blade Trap, whose entry is marked unreleased and which players hold | an item in a stash has been released, whatever its entry says (#561) |
| `a-transfigured-unreleased-gem.json` | real, from the sample or a scene: Blade Trap of Greatswords | both rules at once (#561) |
| `a-blight-ravaged-map.json` | real, from a user store: a Blight-ravaged Map (Tier 16) | the map is found without the word before its name, and has the tier that name holds (#561, #669) |
| `a-nightmare-map.json` | a real map, `Blood Court` (a Nightmare Map), as the stash API sent it, with no tier as a property or in its name | the map has the tier its monster level gives, 83 less 67, which is the one the trade site finds it by: 16 (T49, #920) |
| `a-valdo-map.json` | a real map, `Ancient Refuge` (a Valdo Map), as the stash API sent it, with no tier either | the same, of a monster level of 84: 17, a tier no map has in its name (T49, #920) |
| `a-mirrored-ring-with-a-note.json` | real, from a user store: a mirrored Amethyst Ring; the note is made up | `Mirrored` is a section after the mods, and the note is the last section (#550) |
| `a-foil-with-no-variation-and-a-crucible-tree.json` | real, from a user store: The Annihilating Light, a foil of frame 9 the API names no variation for, with one crucible node allocated | `Foil Unique` alone, the line Awakened PoE Trade reads, as a section of its own before the crucible section; the node's two lines stand under one header |
| `a-foil-with-a-note.json` | real, from a user store: a corrupted foil Megalomaniac; the note is made up | the note is the last section, after the foil's |
| `a-foil-of-the-twelfth-variation.json` | real, from a user store: Obliteration, a foil unique of `foilVariation` 12, the last | the variation's name, as Path of Building's account import gives it |
| `a-crafted-line-and-its-case-twin.json` | made up: a ring with an explicit line and, after it, a crafted one whose names differ only in case, as two stats of the game do (#541) | the two are one mod, spelled as the crafted line has it: the mod table takes the crafted lines first, whatever the order they were sent in |
| `a-ring-with-a-crafted-and-a-fractured-line.json` | real, from a user store: a Sapphire Ring | the fractured line, lightning resistance, comes first and has no side; the crafted one, Intelligence, comes last and is a suffix (#551) |
| `a-wand-with-the-benchs-trigger.json` | real, from the sample or a scene: a Convoking Wand with the trigger crafted and not fractured | the line comes last, under `{ Master Crafted Suffix Modifier }` (#668) |
| `a-bow-with-a-fractured-line-and-no-craft.json` | real, from the sample or a scene: a Maraketh Bow with a fractured line and no crafted one | the item is fractured and not crafted (#680) |
| `boots-whose-craft-of-two-sides-is-fractured.json` | real, from a user store: Bronzescale Boots with `100% chance to Avoid being Frozen` flagged crafted and fractured: the bench adds it as a prefix and boots roll it as a suffix | the line has no side, and its header names both kinds (#668) |
| `boots-with-a-fractured-line-of-two-sides.json` | real, from a user store: Ancient Greaves with the same line fractured alone, beside a second fractured line | no side for that line (#668) |
| `boots-with-a-crafted-line-of-two-sides.json` | real, from a user store: Eelskin Boots with `80% chance to Avoid being Frozen` crafted: the bench adds it as a prefix and boots roll it as a suffix | the line's header names no side (#668) |
| `a-maul-with-a-path-of-five-crucible-nodes.json` | the real maul of the payload sample (`Spiny Maul`, #666) with a whole path through its tree allocated: nodes 0, 1, 3, 6 and 10; no such item was sent | the nodes are written by their number, as numbers: 10 after 6, not after 1 (#666) |
| `a-staff-with-two-support-nodes-unleash-first.json` | the real staff of the payload sample (a Highborn Staff, #666) with its first two nodes allocated, which both give a support gem, and the two support lines seen, Unleash first; no item read has two such nodes | the nodes without stat lines take the lines no node accounts for, in the order `crucibleMods` has them (a guess: no copy shows it) |
| `a-staff-with-two-support-nodes-iron-grip-first.json` | the same staff with the two lines the other way round | the lines are written in the order they were sent |
| `a-wand-with-a-crucible-node-without-a-tier.json` | the real wand of the payload sample (`Obliteration`, #666) with the tier taken from its second allocated node; every node seen has one, and the API's reference makes it optional | the header says nothing the API did not send |
| `a-foil-staff-with-a-crucible-tree.json` | the real staff of the payload sample (a Highborn Staff, #666) as a foil of the seventh variation | the crucible section comes after a foil's line |
| `a-bow-with-its-crucible-support-line-last.json` | the real bow of the payload sample (a Thicket Bow, #666) with the line of its support node last in `crucibleMods`; it is first in the five trees seen that have one | the support node takes its own line, wherever it stands, and not one another node has |
| `a-belt-with-alternate-art.json` | real, from a user store: a rare Rustic Sash given as a race reward (`cisRaceReward`), whose icon ends in `RusticSashAlt2.png`, a file name of the application's list of alternate art | the Alternate Art filter finds it, and it is the only item of the samples the filter finds |
| `a-corrupted-sword-with-a-crucible-tree.json` | real, from a user store: a corrupted rare Copper Sword with a fractured line and two crucible nodes allocated | each node's lines stand under its own header, on an item that is corrupted and fractured too |
| `a-weapon-of-two-elements.json` | made up: a sword with `Cold Damage`, `Lightning Damage` and `Attacks per Second`, the names Path of Exile 2 gives a weapon's elements one by one (#645); no scene has a weapon of two. Read as an item of Path of Exile 1, as every file here is. | each element counts toward the elemental damage per second: 15 and 15 at two attacks a second are 60 |

| `a-synthesised-and-corrupted-ring.json` | real, from a user store: Circle of Nostalgia, corrupted | `Synthesised Item` is a section after `Corrupted` |
| `gloves-of-both-eldritch-influences.json` | real, from the sample or a scene: Murder Mitts, fractured, of the Searing Exarch and the Eater of Worlds | the eldritch lines are written with the section `Fractured Item` |
| `a-body-armour-of-two-influences.json` | real, from the sample or a scene: a Vaal Regalia of two influences | the two share a section |
| `a-foil-unique.json` | real, from the sample or a scene: Perandus Blazon of `foilVariation` 7 | `Foil Unique` with the variation's name; the frame is a foil's, 10, and the rarity Unique |
| `a-weapon-with-quality.json` | real, from a user store: a Headsman Axe | each property keeps the text the game sent and has the number in it: a range has none; `5.00%`, `1.30` and a quality have one (#229) |
| `a-shield-with-block.json` | real, from a user store: a Steel Kite Shield | the same of `26%`, a chance to block (#229) |
| `a-gem-at-its-highest-level.json` | real, from a user store: Item Rarity Support of level `20 (Max)` | the level's number is 20 (#229) |
| `a-sword-whose-mod-name-holds-a-level.json` | real, from the sample or a scene: Jorrhast's Blacksteel, `Trigger Level 20 Animate Weapon` | the line reaches its mod name, the number in it left as it is (#265) |
| `a-ring-whose-mod-name-holds-a-decimal.json` | real, from a user store: an Unset Ring with a line of `0.5 second` | the same of a number with a decimal point (#265) |
| `a-body-armour-with-bare-brackets.json` | real, from a user store: Daresso's Defiance, with `[Onslaught]` | a bracket without a bar is markup too and is read as its word (#420) |
| `an-amulet-with-markup-in-each-kind-of-mod-line.json` | real, from a user store: Bisco's Collar, anointed: `[id\|text]` in an enchantment, an implicit and an explicit line | the item holds their text, in the tooltip and in the copied text (#391) |
| `boots-with-a-fractured-line-of-no-one-side.json` | real, from a user store: Crusader Boots with fractured Item Rarity | Item Rarity rolls as a prefix and as a suffix, so its header names no side (#551) |
| `a-ring-with-a-fractured-line-of-no-one-side.json` | real, from a user store: a magic Gold Ring with fractured Item Rarity | the same on a ring (#551) |
| `boots-with-crafted-lightning-resistance.json` | real, from a user store: Crusader Boots | one retired prefix of the game data shows lightning resistance on boots, so the crafted line's header names no side (#551) |
| `a-ring-with-crafted-lightning-resistance.json` | real, from a user store: a Two-Stone Ring | the same on a ring (#551) |
| `coloured-and-abyss-sockets.json` | real, from the sample or a scene: Hydrascale Gauntlets with a socket of each attribute and an abyss one | each colour is counted once, the abyss socket has none, and the copied text keeps their letters (#267) |
| `a-white-socket-among-coloured-ones.json` | real, from a user store: a Thicket Bow with two white sockets beside coloured ones | a white socket is counted as white and as no other colour (#267) |
| `gloves-with-a-fractured-suffix.json` | real, from a user store: Conjurer Gloves with a fractured line of Intelligence | a fractured line that has a side is written with it (#551) |
| `a-bow-with-quality-from-a-crucible-node.json` | real, from the sample or a scene: a Thicket Bow | the quality an allocated node gives is in the mod table (#675) |
| `a-bow-with-markup-in-a-crucible-line.json` | real, from a user store: a Decimation Bow | a node's stat line is written as the game shows it (#391, #420) |
| `a-claw-with-attack-speed-from-a-crucible-node.json` | real, from a user store: Mortem Morsu, with attack speed of its own as well | a crucible line feeds a total as a line of any section does (#675) |
| `a-map-with-markup-in-a-mod-name.json` | real, from a user store: a magic map with a line whose mod name the game data writes with markup | the line reaches the name, which is its text (#391) |
| `a-scourged-item.json` | real, from a user store: a Mind Cage with a Labyrinth enchantment | the item is of two kinds of legacy item: the tooltip's last section has a line for each, and the Legacy filter finds it by either and by `Any legacy` (L22) |
