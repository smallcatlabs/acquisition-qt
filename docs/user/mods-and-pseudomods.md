# Stat filters and pseudomods

The **Stat Filters** at the foot of the [search form](searching.md#the-search-form)
find items by their modifiers, as the same section of the trade site does. A
*stat* is a modifier by its name, such as `+# to maximum Life`, with `#` where
the number is. This page says how the rows and groups work, how to find a
stat, what an item's value for a stat is, and which summed totals, the
[pseudomods](#pseudomods), there are.

## The Stat Filters

The section starts open; click its heading to close it. It holds groups, and
a group holds rows. An item must pass *every* group.

### Rows

A **row** names a stat and can have a **min** and a **max**. It *matches* an
item that has the stat with a value inside that range, both ends included. A
row with no min and no max matches any item that has the stat.

A row is two lines: its check box and the stat's name, and under them `wt`
(the weight, in a Weighted Sum v2 only), `min`, `max` and **X**, which removes
the row. Click **+ Add Stat Filter** at the foot of a group for another row.
A group starts with no row, so the first one is added this way too.

The check box before the name switches the row on and off. A row switched off
is greyed out, keeps what it holds, and takes no part in the search, as if it
were not there. A row with no name takes no part either, and a group with no
other rows takes none.

The number boxes take a number as every number field of the form does (see
[Filters](searching.md#filters)): text that is not a number is shown in red
and counts as left blank.

### Groups

A **group** has a type, chosen in the list at its top, which says what it asks
of an item:

| Type | An item passes when | Example |
|---|---|---|
| **And** | Every row matches | `+# to maximum Life` min 70 and `#% increased Movement Speed` min 25: boots with both |
| **Not** | No row matches | `#% reduced Movement Speed`: no item that slows you |
| **If** | Every row matches or names a stat the item does not have | `+#% to Fire Resistance` min 40: an item without the stat passes, one with 30% does not |
| **Count** | The number of rows that match is within the group's own min and max | Fire, cold and lightning resistance, each min 30, with the group's min 2: at least two good resistances |
| **Weighted Sum v2** | The values of the rows that match, each times its weight (`wt`), add up to a number within the group's own min and max | `+# to maximum Life` with weight 1 and `+#% total Elemental Resistance` with weight 0.5, with the group's min 120: 80 life and 90% resistance give 125 |

A row of a Weighted Sum v2 with no weight has the weight 1. A weight can be
negative. A row that does not match adds nothing, so an item where no row
matches has the sum 0. A group's min and max may be left blank, on either side
or on both; a Count or a Weighted Sum v2 with neither lets every item pass.
The types and their names are the trade site's. The site has a second weighted
type, *Weighted Sum*, which is not offered here; a
[trade site link](trade-links.md#opening-a-trade-site-link) that has one is
opened as a Weighted Sum v2.

The check box beside a group's type switches the whole group on and off. A
group switched off takes no part in the search and is closed: only its type,
greyed out, its check box and its **X** are left in sight. Its rows and bounds
are kept, and are back when you switch it on.

A new search has one empty **And** group. **+ Add Stat Group** adds another
And group, whose type you can then change, and the **X** beside a group's type
removes the group with its rows. Changing the type keeps the rows and what
they hold; weights and the group's min and max are out of sight while the type
has no use for them, and are back when it has.

## Finding a stat

As you type in a row's box, a list under it shows the stats whose names
match, whatever their case:

- **Text by itself** must appear in the name just as you type it, spaces
  included. `maximum life` shows `+# to maximum Life`; `max life` shows nothing.
- **Text after a `~`** is words, and each must appear somewhere in the name, in
  any order; a word may be part of a longer one. `~max life` and `~life max`
  both show `+# to maximum Life`, and `~socketed minion` shows
  `+# total to Level of Socketed Minion Gems`.

Two more words help to find a stat:

- `pseudo` finds the [pseudomods](#pseudomods), also those whose name does not
  have the word: `~pseu max life` shows `+# total maximum Life`. It is a word
  for finding only, and no part of such a name.
- The word of a [source](#sources) finds the stats of that source:
  `~impl max life` shows `implicit +# to maximum Life`. Here the word is part
  of the name.

**Choosing from the list.** The first name in the list is highlighted. The
arrow keys move through the list without changing what you typed; **Enter**,
or a click, puts the highlighted name in the box. **Esc** closes the list, and
**Tab** or a click elsewhere leaves the box, both keeping what you typed. The
list is as wide as the names it shows, up to the edge of the screen, so a name
wider than the search form can still be read. A chosen name too long for its
box shows its start; hover over it to read it whole.

**While you type**, the row already filters by the text in its box, which is
no stat's name yet: an And group finds nothing until you have chosen a name.
You can also type a whole name yourself. Text that is no stat's name is shown
in red, and matches no item; nothing is marked before the game data has
loaded.

**The order of the list.** The list shows the 50 best matches, in the order
of your own items. Names that more of your loaded items have come first, so
typing `life` puts the life stat that most of your items have at the top.
Names that none of your items has are still listed, after those. Names that
begin with a [source](#sources), such as `implicit +# to maximum Life`, come
after all the others, so type the source's word to bring them up. Among names
that as many items have, and before any item is loaded, names in which your
words start a word come first, then shorter names: typing `~max life` then
puts `+# to maximum Life` near the top. If the name you want is not in the
list, type more of it, or another word after `~`.

An item counts once for a name, however many of its lines have that stat, and
it counts for a pseudomod when it has a mod the pseudomod sums. Every loaded
item counts, whatever the current search shows. The list shows no numbers:
its order is all it tells you. Acquisition counts when it loads your items at
start-up and again each time a refresh ends, so the order stays as it is while
a refresh is running.

**Against the trade site.** The site's box follows the same two rules of
typing. There every stat has its kind in brackets, as in `(pseudo)`; here the
kind is a word before the name, and a name without a source has none. The site
lists every stat for a `~` alone; here a `~` with no word after it lists
nothing. The list here is also shorter than the site's, and in an order of
its own.

## What a stat's value is

Stat names use `#` as the placeholder for the number, exactly as the trade
site does.

**Any source, added up.** A name by itself means the stat from any source: a
single row matches the line wherever it appears on the item, implicit,
explicit, crafted, enchant or fractured. To ask for one of these alone, see
[Sources](#sources). If the same stat occurs more than once on one item (for
example as both an implicit and an explicit), its values add up: `+30 to
maximum Life` and `+80 to maximum Life` make `+# to maximum Life` 110. The
lines of an item's allocated [crucible passives](#crucible-passives) add up
with the others, and so do the lines a scourged item was given by the
scourging. Use the [pseudomods](#pseudomods) when you need different stats
added together.

**Case and spelling.** A row finds a stat whatever the case of its name. The
game data spells a few stats two ways, such as `+#% Chance to Block Spell
Damage while holding a Shield` and `+#% chance to Block Spell Damage while
holding a Shield`; the list offers one of them, and a row of either finds
both. On one item, their values add up.

**Square brackets.** The game marks some words in its texts with square
brackets, such as `[Onslaught]`. Acquisition shows the word without them, in
the tooltip and in the Stat Filters' list alike: the line `You gain
[Onslaught] for 4 seconds on Kill` is shown and searched as `You gain
Onslaught for # seconds on Kill`.

**Numbers.** A line with two numbers, such as `Adds 10 to 21 Fire Damage`, has
their average as its value (15.5). A negative roll keeps its sign: `-22% to
Lightning Resistance` is `+#% to Lightning Resistance` with the value -22.
Some names keep a number that is part of the stat's own text, such as `#%
chance to Trigger Level 20 Animate Weapon on Kill`; such a row matches only
lines with that same number. A line with another level is filed
[under its own text](#lines-the-game-data-has-no-name-for).

**Reduced and increased.** The game writes many mods the other way round when
the roll is negative: *reduced* for *increased*, *less* for *more*. The trade
site has one stat for both, and an item here has that stat too, below zero.
Boots with `10% reduced Movement Speed` are found by `#% increased Movement
Speed` with a max of -10, or with a range across zero such as -10 to 5. If an
item has both forms, they add up: `15% increased Attack Speed` and `10%
reduced Attack Speed` are `#% increased Attack Speed` 5. For a few mods the
site's stat is the *reduced* one, such as `#% reduced Effect of Curses on
you`, and it is the *increased* line that is below zero.

The line's own name still finds it as well: `#% reduced Movement Speed` with a
min of 10 finds the same boots. In a Weighted Sum v2 use one of the two names,
not both: the line is 10 under its own name and -10 under the site's, so with
the same weight the two cancel. A line the trade site has no stat for has its
own name only.

### Sources

A word before a stat's name asks for the stat from one source only:
`implicit +# to maximum Life` finds the life of a Coral Ring's implicit, and
not the life among its explicit mods. The words are the trade site's, and mean
what they mean there:

| Word | The lines it takes |
|---|---|
| `explicit` | Every explicit mod, also one that is crafted or fractured, and the mutated mods of a Foulborn item |
| `implicit` | The implicit mods, the vestigial ones among them |
| `crafted` | The mods crafted on a bench |
| `fractured` | The fractured mods |
| `enchant` | The enchantments |

A line can have more than one source. A crafted line is `crafted` and
`explicit`, a fractured one `fractured` and `explicit`, and one that is both
is all three. So in a Weighted Sum v2, `explicit` and `crafted` of one stat
count a crafted line twice, as on the trade site; and so do a stat's own name
and any of its sources.

To choose one, type `~`, the source's word and words of the stat's name, such
as `~implicit life`, and pick the name from the list. The list offers the
sources your loaded items have. You can also type the whole name yourself: the
word, a space, and the stat's name. Such a name is valid, and not red, even
when no item of yours has it.

If several lines of an item have the stat from the same source, their values
add up. With `+30 to maximum Life` as an implicit, `+80 to maximum Life` as an
explicit mod and `+20 to maximum Life` crafted, `+# to maximum Life` is 130,
`explicit +# to maximum Life` is 100, `implicit +# to maximum Life` is 30 and
`crafted +# to maximum Life` is 20.

What has no source of its own:

- Pseudomods: they sum the lines of every kind.
- The lines of allocated crucible passives, of the scourge and of Path of
  Exile 2 runes, which are found by the stat's name alone. A rune's `Bonded:`
  line stays under its own text, and adds to no stat and no total. The trade
  site's other sources, such as scourge, are not offered.

Lines the game marks as desecrated are shown and searched like any other
line. Lines the game marks as vestigial are shown in the item's tooltip in a block
of their own after the implicits, are searched and count towards pseudomods
like any other line, and are written with the implicits, as the game writes
them, in the text [**Copy for Path of Building**](searching.md#copy-for-path-of-building)
copies. The trade site treats them the same way: it finds a vestigial item by
such a line as an implicit and counts the line in its pseudo totals.

### Lines the game data has no name for

The names the Stat Filters offer come from the
[game data](settings-and-troubleshooting.md#game-data) Acquisition downloads.
Some lines on your items fit none of those names: a line that names a passive
(`Allocates Watchtowers`), the wording a mod had in an older league, a mod
from game data Acquisition does not load. Such a line is still searched,
under its own text with each number written `#`:

| Line on the item | Name to search for | Value |
|---|---|---|
| `Allocates Watchtowers` | `Allocates Watchtowers` | 0 |
| `Added Small Passive Skills grant: 12% increased Totem Damage` | `Added Small Passive Skills grant: #% increased Totem Damage` | 12 |
| `Players have -9% to all maximum Resistances` | `Players have -#% to all maximum Resistances` | 9 |

A plus or minus sign before a number stays part of the name, and several
numbers give their average.

The Stat Filters offer these names too, for the items Acquisition has loaded:
once your tabs are loaded, typing `allocates` shows every `Allocates …` line
on your items beside the game data's own names. A name stays in the list
until you restart Acquisition, even if the item that had it is gone.

The same holds for a line that names something the game looks up by a number:
a passive, a support gem, a timeless jewel's conqueror, a map's boss.
`Socketed Gems are Supported by Level 20 Spell Totem Support` is `Socketed
Gems are Supported by Level # Spell Totem Support` with the value 20. The
Stat Filters offer such names for the items you have loaded only, and do not
list every support gem in the game.

This does not apply to gems, currency items and divination cards. Their
lines describe the item; they are shown in the tooltip and cannot be
searched unless the Stat Filters have a name for them.

### Crucible passives

A weapon or a shield can carry a crucible passive tree. The lines of the
passives that are **allocated** on it are mod lines of the item like any
other. The item's tooltip shows them in a block of their own after the
explicit mods, in the orange the game gives them. The Stat Filters find the
item by them, under the names it has for the same lines elsewhere, and its
list offers those names. A passive that supports the socketed gems is shown
and found by its line too, as
`Socketed Gems are Supported by Level # Iron Grip Support`.

A crucible line's value adds to the same mod elsewhere on the item: a wand
with `33% increased Spell Damage` as its implicit and
`13% increased Spell Damage` on an allocated passive has
`#% increased Spell Damage` 46. Crucible lines count towards pseudomods as
well: `30% increased Attack Speed` on an allocated passive is part of the
item's `+#% total Attack Speed`.

Passives that are not allocated are neither shown nor searched. The crucible
is gone from the game, so such a passive can no longer be allocated. An item
with a crucible tree is a [legacy item](legacy-items.md).

### Utility flask effects

A utility flask's own effect, such as the `+40% to Fire Resistance` of a Ruby
Flask, is shown in the item's tooltip after its charges. The Stat Filters do
not search it, and it does not count towards pseudomods: the flask gives it
only while it is in use, and a search for fire resistance would otherwise list
every Ruby Flask among your rings. Find such a flask by its name instead. The
flask's other mods are searched like any item's.

## Pseudomods

Pseudomods are totals: stats whose value is the **sum of several real mods**
on the item. The Stat Filters offer them beside ordinary stats. They exist so
that you can search for "at least 100 total elemental resistance" without
naming every combination of single, dual, and all-resistance lines.

Most are named `… total …`. They are the trade site's totals under the site's
texts, with two exceptions: `+#% total increased Physical Damage` has a `+`
the site does not write, and a total whose text is a mod's name too has
`pseudo` before it here (see
[Totals named like a mod](#totals-named-like-a-mod)).

A mod can count with a weight: half of an item's Strength is part of its total
Life, and a line of all resistances counts four times toward the total of them.
The weights are the Path of Exile 1 trade site's, and an item of Path of
Exile 2 is counted the same way.

Lines of every kind feed into the sum, implicit and explicit ones, scourge
lines and the lines of allocated crucible passives alike, with their signs, so a
negative resistance lowers the totals it belongs to, and
`10% reduced Attack Speed` lowers `+#% total Attack Speed` by 10. A pseudomod is only
present on an item that has at least one of its contributing mods.

### Resistances

| Pseudomod | Sums |
|---|---|
| `+#% total to Fire Resistance` | Fire; Fire and Cold; Fire and Lightning; Fire and Chaos; all Elemental; All |
| `+#% total to Cold Resistance` | Cold; Fire and Cold; Cold and Lightning; Cold and Chaos; all Elemental; All |
| `+#% total to Lightning Resistance` | Lightning; Fire and Lightning; Cold and Lightning; Lightning and Chaos; all Elemental; All |
| `+#% total to Chaos Resistance` | Chaos; Fire and Chaos; Cold and Chaos; Lightning and Chaos; All |
| `+#% total Elemental Resistance` | Fire + Cold + Lightning totals (all Elemental and All count three times) |
| `+#% total Resistance` | Elemental total + Chaos total (All counts four times) |

*All* is `+#% to All Resistances`, a line of a few items that counts toward
chaos resistance as well.

### Attributes

| Pseudomod | Sums |
|---|---|
| `+# total to Strength` | Strength; Strength and Dexterity; Strength and Intelligence; all Attributes |
| `+# total to Dexterity` | Dexterity; Strength and Dexterity; Dexterity and Intelligence; all Attributes |
| `+# total to Intelligence` | Intelligence; Strength and Intelligence; Dexterity and Intelligence; all Attributes |

### Life, mana and energy shield

| Pseudomod | Sums |
|---|---|
| `+# total maximum Life` | `+# to maximum Life`; half of Strength, Strength and Dexterity, Strength and Intelligence, all Attributes |
| `+# total maximum Mana` | `+# to maximum Mana`; half of Intelligence, Strength and Intelligence, Dexterity and Intelligence, all Attributes |
| `+# total maximum Energy Shield` | `+# to maximum Energy Shield` |
| `#% total increased maximum Energy Shield` | `#% increased maximum Energy Shield` |
| `# Life Regenerated per Second` | `Regenerate # Life per second` |
| `#% of Life Regenerated per Second` | `Regenerate #% of Life per second` |

An item with `+80 to maximum Life` and `+31 to Strength` has
`+# total maximum Life` 95.5: a half is kept, as on the trade site. An item with
Strength and no life has the total too. If you want the life lines alone, use
`+# to maximum Life`, which adds up every such line of the item.

The energy shield total is what the item's modifiers add, as on the trade site,
not the *Energy Shield* the item shows: that is a filter of its own, in *Armour
Filters*.

### Speed, damage, and crit

| Pseudomod | Sums |
|---|---|
| `+#% total Attack Speed` | `#% increased Attack Speed` |
| `+#% total Cast Speed` | `#% increased Cast Speed` |
| `+#% total increased Physical Damage` | `#% increased Physical Damage`; `#% increased Global Physical Damage` |
| `+#% total Critical Strike Chance for Spells` | `#% increased Spell Critical Strike Chance`; `#% increased Global Critical Strike Chance` |
| `+#% Global Critical Strike Chance` | `#% increased Global Critical Strike Chance` |
| `+#% Global Critical Strike Multiplier` | `+#% to Global Critical Strike Multiplier` |
| `#% increased Fire Spell Damage` | `#% increased Fire Damage`; `#% increased Elemental Damage`; `#% increased Spell Damage` |
| `#% increased Cold Spell Damage` | The same with `#% increased Cold Damage` |
| `#% increased Lightning Spell Damage` | The same with `#% increased Lightning Damage` |
| `Adds # to # Elemental Damage to Attacks` | Every `Adds # to #` line of Fire, Cold or Lightning Damage: plain, `to Attacks` or `to Spells and Attacks` |
| `Adds # to # Damage to Attacks` | The same, with the `Adds # to #` lines of Physical and Chaos Damage, plain or `to Attacks` |

An `Adds # to #` line counts with the average of its two numbers, so
`Adds 10 to 20 Physical Damage` and `Adds 3 to 5 Chaos Damage to Attacks` are
`Adds # to # Damage to Attacks` 19.

### Totals named like a mod

Some totals of the trade site have the very text of a mod and count more than
it: its `#% increased Cold Damage` total counts increased Elemental Damage as
well. Here such a total has the word `pseudo` before its text, so that
`#% increased Cold Damage` stays the mod alone. Type `pseudo #%` or
`pseudo adds` to list them among the other totals.

| Pseudomod | Sums |
|---|---|
| `pseudo #% increased Fire Damage` | increased Fire Damage; increased Elemental Damage |
| `pseudo #% increased Cold Damage` | increased Cold Damage; increased Elemental Damage |
| `pseudo #% increased Lightning Damage` | increased Lightning Damage; increased Elemental Damage |
| `pseudo #% increased Burning Damage` | increased Burning Damage; increased Fire Damage; increased Elemental Damage |
| `pseudo #% increased Fire Damage with Attack Skills` | increased Fire Damage and increased Elemental Damage, each with and without *with Attack Skills*; the same for Cold and Lightning |
| `pseudo #% increased Elemental Damage with Attack Skills` | increased Elemental Damage, with and without *with Attack Skills* |
| `pseudo Adds # to # Fire Damage to Attacks` | `Adds # to # Fire Damage`, plain, `to Attacks` or `to Spells and Attacks`; the same for Cold and Lightning. Those for Physical and Chaos sum the plain line and `to Attacks` |
| `pseudo #% increased Rarity of Items found` | `+#% to Item Rarity`, and `#% increased Rarity of Items found`, as items from before the game changed the text have it |

### Socketed gem levels

`+# total to Level of Socketed … Gems` exists for **Gems** (the generic line
alone), Elemental, Fire, Cold, Lightning, Chaos, Spell, Projectile, Bow, Melee,
Minion, Strength, Dexterity, Intelligence, Aura, Movement, Curse, Vaal, Support,
Skill, Warcry, and Golem. Each sums its own specific line with the generic
`+# to Level of Socketed Gems`; Fire, Cold, and Lightning also include
`+# to Level of Socketed Elemental Gems`.

For example, on an item with `+1 to Level of Socketed Gems` and `+2 to Level of
Socketed Fire Gems`, `+# total to Level of Socketed Fire Gems` is 3.
