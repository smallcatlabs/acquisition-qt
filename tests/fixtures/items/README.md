# Items

One item in each file, as the stash API sends one: the cases of "this item
becomes this". `tst_golden` reads every `*.json` here as the one item of a
tab of its own, with the game data of `../repoe`, writes out what the item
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
2. If it needs an entry of the game data that `../repoe` lacks, add the entry
   as that directory's `README.md` says.
3. `QT_QPA_PLATFORM=offscreen ACQ_UPDATE_GOLDEN=1 ./build/dev/tests/acq_tests tst_golden`
   writes the golden file. Read it: it is the expectation, and nothing but
   the rules checks that it is right.
4. Add a row below.

Nothing is compiled and no CMake file changes. The golden file's lines that
the fix changes, in the pull request, are the proof that the fix does
something; before the fix the same command shows them wrong.

An item that needs its reply around it (a character's equipment, a tab's
name, a parent tab) is a scene.

Most rows below were test functions of `tst_item` that built one item and
compared a few of its fields. The item is the file; what the function compared
is in the golden file, with everything else the item becomes. "Made up" says
that no reply seen has the item: its fields are in the forms the game sends,
and its base type is one of `../repoe`, so that it has a class and, where the
row is about the copied text, is an item Path of Building takes. A real item
given other fields (a crucible tree's nodes, a name) has an id that begins
`made-up-` too.

| Item | What it is | What its golden file shows |
|---|---|---|
| `a-belt-with-a-veiled-suffix.json` | a real belt, `Wrath Bind` (a Studded Belt), as the stash API sent it | the copied text in the game's own format: a header above each mod, and the veiled suffix under the game's name for it, `{ Suffix Modifier "of the Veil" }` (#548) |
| `a-bow-with-two-veiled-mods.json` | a real bow, `Storm Thunder` (a Spine Bow), as the stash API sent it | the properties as a section of their own that begins with the kind of weapon; the sockets line, which the game ends with a space; a veiled prefix and a veiled suffix (#548) |
| `a-bow-whose-veiled-mods-are-texts.json` | the same real bow as the stash API sent it on 1 December 2026, when `veiledMods` was a list of identifiers (`["Prefix01", "Suffix06"]`, N58): what a reply stored before 18 December holds | the same as the bow above, line for line: a reply stored before the change is read, and its veiled prefix and suffix are counted (#969) |
| `a-wand-whose-craft-is-fractured.json` | made up: a Convoking Wand whose bench craft, the trigger, is flagged crafted and fractured both, as the bow of #668 was sent | the line is filed as a fractured one, under `{ Fractured Master Crafted Suffix Modifier }`; the item is crafted and fractured both (#668, #680) |
| `a-mod-on-two-kinds-of-line.json` | made up: life and fire resistance, each as an implicit and as an explicit line | a mod on two kinds of line is one mod, its value their sum, and each line reaches a total once (#262) |
| `life-strength-and-all-attributes.json` | made up: life, Strength and all Attributes | the site's total life is the life and half of the Strength, a half kept; its total mana half of the Intelligence (T42, T43) |
| `strength-alone.json` | made up: Strength and no line of life | total life needs no line of life, and there is no total mana (T42) |
| `dexterity-and-intelligence.json` | made up: one line of Dexterity and Intelligence | total mana needs no line of mana, and there is no total life (T43) |
| `all-elemental-resistances.json` | made up: an implicit line of all Elemental Resistances | the line counts once for each element, so three times toward both totals, and not for chaos (T44) |
| `all-resistances.json` | made up: a line of All Resistances, which no item of the sample has | the line counts for chaos too: three times toward the elemental total and four toward the total of all (T44) |
| `a-mod-of-every-kind-the-sites-totals-sum.json` | made up: sixteen lines: one of every kind the site's other totals sum, and of the kinds they leave out | the totals whose text is no mod's: energy shield, critical strikes, life regenerated, spell damage of each element, damage added to attacks (T38, T45) |
| `mods-named-like-the-sites-totals.json` | made up: seven lines whose mod names are also the text of a total of the site | such a total has a name of its own, `pseudo ...`, and the mod's value stays the mod's |
| `item-rarity-in-both-of-its-texts.json` | made up: item rarity as the game wrote it before 3.30 and as it writes it now | the total counts both texts, of which the game data names one |
| `properties-in-display-form.json` | made up: a sword with six properties in the forms the game sends: `+20%`, `35-120`, `8.00%`, `1.50`, `23%`, `20 (Max)` | each property keeps the text the game sent, but for Quality and Level, and has the number in it; a range has none (#229) |
| `a-stack-size-without-a-slash.json` | made up: a stack whose size is sent as `7`, a form no reply has had | the count is the whole value (#229) |
| `requirements-spelled-out.json` | made up: requirements named `Strength` and `Intelligence` beside `Dex`, as some replies spell them | both spellings are the short name where a number is read, and the tooltip keeps the name the game sent (#263) |
| `a-ring-with-catalyst-quality.json` | made up: a ring whose only quality is a catalyst's, `Quality (Attribute Modifiers)` | the number is read as Quality too, and the property keeps the game's name and text (#263) |
| `plain-quality-before-catalyst-quality.json` | made up: a ring with `Quality` and then a catalyst's quality | the plain Quality is the number, whichever comes first (#263) |
| `plain-quality-after-catalyst-quality.json` | made up: the same two properties the other way round | the plain Quality is still the number (#263) |
| `resonator-sockets.json` | made up: three Delve resonator sockets (`DV`), two of them linked, on a belt so that the copied text is written | a resonator socket is a socket and takes part in a link, has no colour, and is copied as `DV`, not as a green one (#267) |
| `coloured-white-and-abyss-sockets.json` | made up: a socket of each attribute, a white one and an abyss one | each colour is counted once, the abyss socket has none, and the copied text keeps their letters (#267) |
| `sockets-with-a-colour-and-no-attribute.json` | made up: four sockets that carry `sColour` and no `attr` | the colour is read in the colour's alphabet: `G` is green, not the attribute `G`, which is white |
| `a-mod-without-a-number.json` | made up: `Cannot be Frozen` | a mod with no number has the value 0, not the NaN that passed every minimum and maximum (#265) |
| `a-ring-with-a-decimal-roll.json` | the four lines of a real ring, from a forum page; the rest is made up | the whole mod table: each mod under its name and under `explicit`, and every total they feed; `0.26` is read as that under a comma locale (the rule `locale`, #132) |
| `a-line-whose-first-stat-is-not-shown.json` | made up: `Projectiles have 30% chance to Return to you`, whose translation does not show its first stat | the line reaches its mod name, with `#` where the second stat stands (#265) |
| `energy-shield-on-three-kinds-of-line.json` | made up: energy shield as an implicit, an explicit and a crafted line | the site's total maximum Energy Shield counts the one mod wherever it stands (#764) |
| `mods-whose-names-hold-a-number.json` | made up: two lines whose mod names have a number of their own, `Level 20` and `0.5 second` | each reaches its mod name, the number in it left as it is (#265) |
| `a-trigger-of-another-level.json` | made up: the first of those lines at level 19, which is no mod of the game data here | the number in a name has to be the line's: the line is filed under its own text (#265) |
| `a-negative-roll-of-lightning-resistance.json` | made up: `-22% to Lightning Resistance` beside fire and cold resistance | a negative roll of a `+#` mod is that mod below zero, and takes from the totals (#265) |
| `increased-effect-of-curses.json` | made up: `20% increased Effect of Curses on you`, the form of the stat the trade site does not name | the line is the site's *reduced* stat as well, below zero (#780) |
| `attack-speed-increased-and-reduced.json` | made up: `15% increased Attack Speed` as an implicit and `10% reduced Attack Speed` as an explicit line | the two forms add up under the site's name, each keeps its source under both names, and the total counts the reduced line below zero (#780) |
| `fire-resistance-from-every-source.json` | made up: fire resistance as an enchantment, an implicit, a vestigial, an explicit, a crafted, a fractured, a crafted and fractured, and a mutated line | each source sums its own lines as the trade site does: explicit is every explicit line, a line both crafted and fractured has three sources, a vestigial one is implicit, and a total has no source |
| `a-line-with-two-numbers.json` | made up: `Adds 10 to 21 Fire Damage` | a line with two numbers has their mean |
| `a-cluster-jewels-notable.json` | made up: a cluster jewel with the line of a notable, markup and all, as the game sends it | the `1` is part of the name and the mod has no value (#391) |
| `a-line-with-a-minus-of-its-own.json` | made up: `-5 to Accuracy Rating per 10 Dexterity on Unallocated Passives in Radius`, which the game data has an entry for beside the `+` one | the line goes to the entry with the minus, the number as written, and to the site's stat below zero (#780) |
| `markup-in-each-kind-of-mod-line.json` | made up: three lines the game sent with its `[id|text]` markup, one as an enchantment, one implicit, one explicit | the item holds their text, in the tooltip and in the copied text (#391) |
| `markup-in-a-property-name.json` | made up: a map with the property `[AtlasDropScaling|Atlas Drops]` | the property is named by its text (#391) |
| `markup-in-a-mod-name.json` | made up: a map with a line whose mod name the game data writes with markup | the line reaches the name, which is its text (#391) |
| `bare-brackets-in-mod-lines.json` | two lines with the bare `[Onslaught]`: one as #420 quotes it, one a real reply's | a bracket without a bar is markup too and is read as its word (#420) |
| `lines-no-mod-name-fits.json` | four lines the game sent that fit no mod name of the game data, and one that fits; the item is made up | each of the four is in the mod table under its own text, its numbers written `#` and its sign kept, and under its source (#429) |
| `a-bonded-line-beside-the-same-mod.json` | made up: a rune's `Bonded:` line of fire resistance on an item that has fire resistance itself | the bonded line stays under its own text and adds to no mod and no total (#645) |
| `names-where-the-game-data-has-a-placeholder.json` | four lines replies sent that name a passive or a support gem where the game data has a placeholder; the item is made up | each is found under its own text with the value it had under #419 (#430) |
| `a-gem-named-like-two-swords.json` | a real gem, the Frenzy of the scene `stash-one-helmet.json`, under another gem's name: `Energy Blade`, which the game data gives a skill gem and two swords | an item of the name says by its frame which it is: a skill gem, and no item Path of Building takes (#562) |
| `a-transfigured-gem-whose-gem-has-an-of.json` | a real gem, the Frenzy of the scene `stash-one-helmet.json`, under another gem's name: `Eye of Winter of Transience` | a transfigured gem is found by the name before the last ` of ` in its own (#561) |
| `a-gem-the-game-data-calls-unreleased.json` | a real gem, the Frenzy of the scene `stash-one-helmet.json`, under another gem's name: `Blade Trap`, whose entry is marked unreleased and which players hold | an item in a stash has been released, whatever its entry says (#561) |
| `a-transfigured-unreleased-gem.json` | a real gem, the Frenzy of the scene `stash-one-helmet.json`, under another gem's name: `Blade Trap of Greatswords` | both rules at once (#561) |
| `a-blight-ravaged-map.json` | a real map, the first of the scene `stash-blighted-maps.json`, under the name #561 gives for a blight-ravaged one | the map is found without the word before its name, and has the tier that name holds (#561, #669) |
| `a-nightmare-map.json` | a real map, `Blood Court` (a Nightmare Map), as the stash API sent it, with no tier as a property or in its name | the map has the tier its monster level gives, 83 less 67, which is the one the trade site finds it by: 16 (T49, #920) |
| `a-valdo-map.json` | a real map, `Ancient Refuge` (a Valdo Map), as the stash API sent it, with no tier either | the same, of a monster level of 84: 17, a tier no map has in its name (T49, #920) |
| `every-kind-of-influence-line.json` | made up: a belt that is corrupted, of the Shaper and the Hunter, synthesised, fractured and of both eldritch influences; the flags are as the API sends them | Shaper, Elder and the conquerors share a section, and the eldritch lines are appended to the last section |
| `a-mirrored-ring-with-a-note.json` | the mods, the mirror and the note of a real ring as the stash API sent them (#550); the rest is made up | `Mirrored` is a section after the mods, and the note is the last section |
| `a-foil-with-no-variation-and-a-note.json` | made up: a foil unique the API names no variation for, with a note | `Foil Unique` alone, the line Awakened PoE Trade reads, as the last section but for the note |
| `a-foil-of-the-twelfth-variation.json` | made up: a foil unique of `foilVariation` 12, the last | the variation's name, as Path of Building's account import gives it |
| `a-crafted-line-and-its-case-twin.json` | made up: a ring with an explicit line and, after it, a crafted one whose names differ only in case, as two stats of the game do (#541) | the two are one mod, spelled as the crafted line has it: the mod table takes the crafted lines first, whatever the order they were sent in |
| `a-ring-with-a-crafted-and-a-fractured-line.json` | the fractured and the crafted line of the ring of #551, as the API sends them, on a Gold Ring; the line between them is made up | the crafted line, Intelligence, is a suffix; the fractured one, lightning resistance, has no side: one prefix of the game data shows it; the lines keep their order (#551) |
| `a-helmet-with-a-fractured-suffix.json` | made up: an Iron Hat with a fractured line of Intelligence | a fractured line that has a side is written with it (#551) |
| `a-helmet-with-lines-of-no-one-side.json` | made up: an Iron Hat with two fractured and two crafted lines: Item Rarity, Intelligence, the bench's trigger and lightning resistance | a side is written only where the game data gives exactly one: Item Rarity rolls as both and lightning resistance has one retired prefix, so neither has one; Intelligence and the trigger have (#551) |
| `boots-with-lines-of-no-one-side.json` | made up: the same four lines on Iron Greaves | the same headers on boots, which the retired prefix names |
| `a-ring-with-lines-of-no-one-side.json` | made up: the same four lines on a Gold Ring | the same headers on a ring |
| `a-wand-with-the-benchs-trigger.json` | made up: the Convoking Wand of `a-wand-whose-craft-is-fractured.json` with the trigger crafted and not fractured | the line stands after the explicit one, under `{ Master Crafted Suffix Modifier }`: with one flag it has the side it has with both (#668) |
| `a-bow-with-a-fractured-line-and-no-craft.json` | the lines of the bow of #668 with its first line fractured and not crafted, on a Spine Bow | with the fractured flag alone the line is no craft: the item is fractured and not crafted (#680) |
| `boots-whose-craft-of-two-sides-is-fractured.json` | made up: Iron Greaves with `80% chance to Avoid being Frozen` flagged crafted and fractured: the bench adds it as a prefix and boots roll it as a suffix | the line has no side, and its header names both kinds (#668) |
| `boots-with-a-fractured-line-of-two-sides.json` | made up: the same line fractured alone | no side (#668) |
| `boots-with-a-crafted-line-of-two-sides.json` | made up: the same line crafted alone | no side (#668) |
| `a-maul-with-a-path-of-five-crucible-nodes.json` | the real maul of the payload sample (`Spiny Maul`, #666) with a whole path through its tree allocated: nodes 0, 1, 3, 6 and 10; no such item was sent | the nodes are written by their number, as numbers: 10 after 6, not after 1 (#666) |
| `a-staff-with-two-support-nodes-unleash-first.json` | the real staff of the payload sample (a Highborn Staff, #666) with its first two nodes allocated, which both give a support gem, and the two support lines seen, Unleash first; no item read has two such nodes | the nodes without stat lines take the lines no node accounts for, in the order `crucibleMods` has them (a guess: no copy shows it) |
| `a-staff-with-two-support-nodes-iron-grip-first.json` | the same staff with the two lines the other way round | the lines are written in the order they were sent |
| `a-staff-with-two-support-nodes-and-one-line.json` | the same staff with one line for the two nodes | a node no line is left for has no header |
| `a-staff-with-one-support-node-and-two-lines.json` | the same staff with one such node allocated and both lines | a line no node is left for is not written in the copied text, since nothing says whose it is |
| `a-maul-with-no-crucible-node-allocated.json` | the real maul of the payload sample (`Spiny Maul`, #666) with none of its ten nodes allocated | a tree none of whose nodes is allocated adds no section, to the copied text or to the item's lines (#666, #675) |
| `a-maul-with-a-support-node-and-no-line-for-it.json` | the real maul of the payload sample (`Spiny Maul`, #666) with nodes 0, 1, 4 and 8 allocated; node 8 gives a support gem, and `crucibleMods` has no line left for it | the node is left out, and the nodes before it are written |
| `a-wand-with-the-lines-of-a-node-not-allocated.json` | the real wand of the payload sample (`Obliteration`, #666) with only its first node allocated; `crucibleMods` still has the two lines of the other | a line no allocated node accounts for is not written where no node takes it |
| `a-wand-with-markup-in-a-crucible-line.json` | the real wand of the payload sample (`Obliteration`, #666) with nodes 0, 1, 3 and 6 allocated; node 6 names `[Onslaught]` | a node's stat line is written as the game shows it (#391, #420) |
| `a-wand-with-a-crucible-node-without-a-tier.json` | the real wand of the payload sample (`Obliteration`, #666) with the tier taken from its second allocated node; every node seen has one, and the API's reference makes it optional | the header says nothing the API did not send |
| `a-searing-bow-with-a-crucible-tree.json` | the real bow of the payload sample (a Thicket Bow, #666) with `searing` added; neither exists like that | an eldritch influence line is appended to the last section before the crucible section, which stays the last |
| `a-bow-with-a-crucible-tree-and-every-ending.json` | the real bow of the payload sample (a Thicket Bow, #666) mirrored, corrupted, fractured, of the Eater of Worlds and with a note | the crucible section comes after `Mirrored`, `Corrupted` and `Fractured Item`, and the note is the last thing written (what no copy shows) |
| `a-foil-staff-with-a-crucible-tree.json` | the real staff of the payload sample (a Highborn Staff, #666) as a foil of the seventh variation | the crucible section comes after a foil's line |
| `a-wand-with-quality-from-a-crucible-node.json` | the real wand of the payload sample (`Obliteration`, #666) with node 1 allocated in place of node 2 | the line of an allocated node is in the mod table, and that of the node no longer allocated is not (#675) |
| `an-axe-with-attack-speed-from-a-crucible-node.json` | the real axe of the payload sample (a Despot Axe, #666) with node 2 allocated in place of nodes 1 and 3: `30% increased Attack Speed` beside its own 19% | a crucible line feeds a total as a line of any section does; no allocated node of the five real items feeds one (#675) |
| `a-ring-with-alternate-art.json` | made up: a unique ring whose icon has the address of the other items' icons and ends in `KaomsSignAlt.png`, a file name of the application's list of alternate art; no reply at hand has such an item | the Alternate Art filter finds it, and it is the only item of the samples the filter finds |
| `a-weapon-of-two-elements.json` | made up: a sword with `Cold Damage`, `Lightning Damage` and `Attacks per Second`, the names Path of Exile 2 gives a weapon's elements one by one (#645); no scene has a weapon of two | each element counts toward the elemental damage per second: 15 and 15 at two attacks a second are 60 |
| `a-scourged-maul-with-a-crucible-tree.json` | the real maul of the payload sample (`Spiny Maul`, #666) with a scourge tier of 1, which it never had, sent before its tree; no item seen is of two kinds of legacy item | the item is of both kinds, Crucible before Scourged whatever the order they were sent in: the tooltip's last section has a line for each, and the Legacy filter finds it by either and by `Any legacy` (#836) |
