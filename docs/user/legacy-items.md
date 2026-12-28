# Legacy items

*New in 0.20.*

A legacy item is one that was acquired in an older version of Path of Exile
and cannot be created in the current one. The game does not mark such an item,
so Acquisition recognises each kind by a rule of its own.

*Legacy*, in the *Miscellaneous* group of the [search form](searching.md#filters),
is one list for all of them: `<any>` does not filter, *Any legacy* finds the
items of at least one kind, and a kind finds the items of that kind. An item
can be of several kinds.

Acquisition finds a legacy item only where it can be sure, so the filter
misses some: [What the filter cannot find](#what-the-filter-cannot-find) says
which.

## The kinds

| Kind | Finds |
|---|---|
| Crucible | An item with a crucible passive skill tree, whether or not a skill of it is allocated |
| Scourged | A scourged item or map, and an item with a scourge mod |
| Synthesised | A normal, magic or rare Synthesised item, but not a corrupted rare one: since 3.29, corrupting a Synthesis unique into a rare item is the only way to get a Synthesised item that is not unique |
| Fractured unique | A unique with a fractured modifier: some dropped that way in the Synthesis league, and nothing found in the patch notes or the game data makes one today |
| Labyrinth enchantment | A helmet, gloves, boots or a belt with an enchantment of the Labyrinth's font, which has enchanted nothing since 3.23. An enchantment the game retired before that, and one at a value the font later stopped giving, are found too |
| Incubated | An item with an incubator applied. Incubators can no longer be obtained since 3.29 |
| Harvest flask enchantment | A flask with one of the four enchantments the Horticrafting Bench gave until 3.28, each of which loses a little of its value every time the flask is used |
| Discontinued | An item of a type that can no longer be obtained, such as a Perandus Coin, a leaguestone, an incubator, a divination card that is disabled, an Awakened support gem other than Empower, Enlighten and Enhance, a Carved, Engraved or Imbued Wand, or a Medium Cluster Jewel whose small passives grant aura or curse effect; and a unique that can no longer be obtained, such as a fated unique or a Harbinger piece |
| Renamed | A unique under a name new copies do not have: Bloodboil, which is now Winterweave, and Iron Heart, which is now The Iron Fortress |
| Old variant | A unique in a form it had before some version of the game: with a line the unique no longer has, a value outside today's range, without a line the unique has gained, with an old implicit, whether the unique changed or its base type did, or on a base type the unique is no longer found on |
| Retired modifier | A normal, magic or rare item with a modifier that can no longer be added to its kind of item: the game stopped rolling it there, took its craft from the crafting bench, or ended the league it came from, and the items that had it kept it |
| Old modifier value | A magic or rare piece of gear, flask or jewel with a modifier at a value no modifier gives that line today |
| Base implicit | A normal, magic or rare piece of gear with an implicit its base does not have today, or with a value outside the range the base has today |

## What the tooltip says

The last lines of an item's tooltip say which kinds it is of, and what decided
each: *Legacy (Crucible): has a crucible passive skill tree*, or *Legacy (Old
variant): has "+500 to maximum Life", a value the unique had before 3.25.0*.
Where several lines of a unique are old, the first is named and the others
are counted.

## How each kind is recognised

*Crucible*, *Scourged*, *Synthesised*, *Fractured unique* and *Incubated* are
read from the item itself, as the table says. The others need a list or the
game data, and each has cases it leaves alone.

### Discontinued and Renamed

*Discontinued* and *Renamed* look the item up by name in a list that comes
with Acquisition: the item types and uniques that Grinding Gear Games'
patch notes say can no longer be obtained, and the uniques that Path of
Building marks as no longer obtainable. The list is as of the release you
run. It names only what can still be in a stash: what the game converted or
deleted is not in it. A divination card the notes call "temporarily disabled"
is on it for as long as nothing gives the card. A unique is found once it is identified. A unique on a
base type that can no longer be obtained, such as a Moonsorrow on an Imbued
Wand, is *Discontinued* too: it dropped before the unique moved to another
base type. An unidentified unique on such a base type is found only when no
unique drops on it any more, whichever it is: one on a Carved Wand is, and one
on an Imbued Wand is not, since it may be a Corpse Rose.

### Old variant

*Old variant* compares an identified unique, line by line, with the forms
the same list has for it: the lines and ranges Path of Building records for
the unique today and before each version that changed it. A Kaom's Heart
with *+500 to maximum Life* is one, since the unique has +1000 today and had
+500 before 3.25.0. A Divine Orb gives an old copy today's values and
leaves it its lines, so a copy is judged by each line and not as a whole,
and one line is enough. Where the unique's implicit is simply its base type's,
the copy is also compared with the base type as it is today, as *Base
implicit* does for other items: a Heartbound Loop with maximum Energy Shield
is one, since a Moonstone Ring has Cast Speed since 3.30.0. That comparison
waits for the game data Acquisition downloads. *Old variant* says nothing, and so does not find
the item, where it cannot be sure:

- a value that today's range has too: an Atziri's Step with 22% chance to
  Suppress Spell Damage rolled 21 to 24 before 3.16.0 and rolls 20 to 26
  now, and is the same item either way;
- a line the list does not have for the unique, or has in other words than
  the game's;
- a line whose change the patch notes say reached the copies there were,
  though the copy may still show the old text until a Divine Orb is used: a
  Law of the Wilds that reads *Level 20 Summon Spectral Wolf*;
- the values of a ring, an amulet or a belt with catalyst quality, which
  raises them, and the implicit of a corrupted or a synthesised unique,
  which may not be the unique's own;
- a foil: a relic holds the values the unique first had by design, and the
  item does not say whether it is one;
- a unique the list does not have, such as a unique map, a Heist contract, a
  Forbidden Flame or a Foulborn unique.

### Labyrinth and Harvest flask enchantments

Which enchantments were the Labyrinth's or the Horticrafting Bench's is read
from the game data Acquisition downloads, as is the kind of item they are on.
Until that data has loaded, and for an item whose base it does not know, these
two kinds find nothing. An anointment, a flask enchanted by an Instilling or
an Enkindling Orb and every other enchantment the game still gives are not
legacy, and nor is a cluster jewel's, but for the two *Discontinued* names.

### Incubated

An incubator that was kept can still be applied in a permanent league, so an
*Incubated* item need not be an old one: it is one that could not be made
without an item that is.

### Retired modifier

*Retired modifier* knows these modifiers, each from what Grinding Gear Games
wrote for the version named. *Crafted* means that only the crafted line
counts, because the same line still comes from somewhere else:

| Modifier | On | Since |
|---|---|---|
| Increased Quantity of Items found, rolled or as an implicit | Any weapon, armour, jewellery or quiver | 3.25.0 |
| A resistance, rolled or crafted, or as the implicit of a synthesised item | Weapons | 3.26.0 |
| Increased Damage with Bleeding | Weapons | 3.25.0 |
| Increased Damage with Poison | Weapons other than daggers and rune daggers | 3.25.0 |
| Enemies you Kill Explode, dealing a percentage of their Life as Physical Damage | Any equipment | 3.14.0 |
| Trigger a Mark when you Hit a Rare or Unique Enemy | Any equipment | 3.17.0 |
| +# to Level of Socketed Minion Gems, rolled | Helmets | 3.19.0 |
| +#% Chance to Block, rolled | Shields | 3.25.0 |
| Chance for Flasks you use to not consume Charges, rolled or crafted | Belts | 3.21.0 |
| An additional Trap thrown or Mine placed | Gloves | 3.8.0 |
| Recharges 1 Charge when you deal a Critical Strike | Flasks | 2.1.0 |
| Increased Attack Speed or Cast Speed during Effect | Utility flasks | 3.25.0 |
| Reduced Mana Cost of Skills; reduced Effect of Chill and Shock on you | Jewels | 3.24.0; 3.20.0 |
| Damage or Physical Damage Reduction against Abyssal Monsters; Physical Damage Reduction if you weren't Damaged by a Hit Recently | Abyss jewels | 3.29.0 |
| Increased Effect of your Curses; minion Attack and Cast Speed after a kill; Onslaught on Kill; Accuracy if you haven't Killed Recently | Abyss jewels | 3.20.0; 3.19.0; 3.15.0 |
| Haunted modifiers of the Necropolis league: +#% to All Resistances; Fire, Cold or Lightning Resistance cannot be Penetrated; Has no Attribute Requirements; Gems Socketed always have the Quality bonus from Socket Colour; Damage taken Recouped as Life | Body armours | 3.25.0 |
| Haunted modifiers: Your Warcries open Chests; maximum Mana per Intelligence; Accuracy Rating per Dexterity; Gain Arcane Surge after Spending Mana | Helmets | 3.25.0 |
| Haunted modifiers: Melee Attacks Knock Enemies Back on Hit; chance to Hinder or Unnerve on Hit with Spells; chance to Intimidate on Hit with Attacks | Gloves | 3.25.0 |
| Haunted modifiers: Cannot be Knocked Back; Movement Speed cannot be modified to below Base Value; reduced Bleed or Poison Duration on you | Boots | 3.25.0 |
| Faster start of Energy Shield Recharge, rolled or crafted | Rings | 3.16.0 |
| Quality, crafted | Weapons and armour | 3.16.0 |
| Increased Critical Strike Chance during Effect, crafted; reduced Mana Cost of Skills during Effect, crafted | Flasks | 3.16.0; 3.24.0 |
| Maximum Life gained as Extra Maximum Energy Shield, rolled or crafted | Body armours | 3.19.0 |
| Non-Aura Skills Cost no Mana or Life while Focused | Amulets | 3.19.0 |
| Physical Damage from Hits taken as Fire Damage, crafted | Body armours and helmets | 3.25.0 |
| Physical Damage from Hits taken as Lightning Damage, crafted | Body armours | 3.25.0 |
| +# to Level of Socketed AoE, Projectile or Melee Gems; Projectiles Pierce an additional Target; rolled or crafted | Gloves | 3.26.0 |
| Area Damage and Area of Effect, Projectile Damage and Projectile Speed, Melee Damage and Melee Strike Range, crafted | Amulets | 3.26.0 |
| Item drops on Death if Equipped by an Animated Guardian, crafted | Any equipment | 3.26.0 |
| Reduced Mana Cost of Skills, crafted | Rings | 3.29.0 |
| Increased Stun Duration on Enemies | Claws, daggers, rune daggers, sceptres, wands and staves that are not warstaves | 3.29.0 |
| Attacks have a chance to cause Bleeding; increased Bleeding Duration | Weapons | 3.25.0; 3.9.0 |
| Increased Minion Accuracy Rating; Minions have added Accuracy Rating | Jewels, abyss jewels, weapons, helmets, rings and amulets | 3.27.0 |
| Curse Skills have increased Skill Effect Duration | Rings | 3.27.0 |
| +#% to Item Rarity | Jewels | 3.25.0 |
| Life gained when you Block | Shields | 3.25.0 |
| Mana gained when you Block; chance to Block Projectile Attack Damage; chance to Avoid being Stunned; increased Elemental Damage or Attack Damage; no extra Damage from Moving while Bleeding | Shields | 3.16.0 |
| Increased Effect of your Curses | Body armours | 3.20.0 |
| +# to maximum number of Raised Zombies or Skeletons, rolled or crafted | Body armours | 3.10.0 |
| Increased Elemental Damage with Attack Skills; Damage over Time Multiplier | Quivers | 3.17.0; 3.14.0 |
| +# to Level of Socketed Fire, Cold, Lightning or Chaos Gems | Rune daggers, sceptres, wands and staves that are not warstaves | 3.8.0 |
| A utility flask's effect during Effect: resistances, Armour, Evasion Rating, speeds, Block and Stun Recovery, Accuracy Rating, leech, Mana Cost, Knockback, chance to Freeze, Shock and Ignite | Life, mana and hybrid flasks | 3.16.0 |
| Immunity to an ailment for some seconds if used while suffering from it; Removes Curses on use | Utility flasks | 3.16.0 |
| Physical Attack Damage Leeched as Life or Mana during Effect | Flasks | 3.8.0 |
| Modifiers only a Recombinator of the Sentinel league added: Your Fire Damage can Shock, Cold can Ignite or Lightning can Freeze; a keystone such as Iron Will; added Damage to Attacks per 10 of an Attribute; Effect of Arcane Surge, Onslaught or Magic Utility Flasks on you; Damage of Enemies Taunted by your Warcries; level 4 Empower, Enhance or Enlighten; Socketed Triggered Skills deal Double Damage | Any equipment | 3.19.0 |
| Modifiers only fossils gave: reduced Fire, Cold, Lightning or Chaos Damage taken; +# to Level of Socketed Curse Gems; Area of Effect of Hex Skills; Skill Effect Duration of Curses; Damage against Cursed Enemies or per Curse; Effect of Non-Curse Auras on Enemies; Duration of Cold Ailments; Chaos Resistance is Zero; minion Area of Effect; Raging Spirits and Phantasms refreshing their Duration; Damage Leeched by Enemy as Life | Gloves, amulets and shields | 3.10.0 |

The tooltip quotes the line: *Legacy (Retired modifier): has "+32% to Fire
Resistance", which can no longer be added to One Hand Swords (since 3.26.0)*.
The list is short on purpose. A modifier is on it only when nothing in the
game gives the same line to the same kind of item today, and an essence, the
crafting bench or a corruption often still gives what a patch took out of the
ordinary pool: the spell modifiers that daggers and warstaves lost in 3.8.0
are not on it for that reason. Nor is a modifier whose end nobody announced: a
craft that is gone from the bench with no word in the patch notes is not
found. The Infamous modifiers are not legacy, since Infamous Mercenaries still
carry them. A unique item is never of this kind.

### Old modifier value

*Old modifier value* compares the values of an item's modifiers with the
ranges the game data has for the same line today: *Legacy (Old modifier value):
has "Gain 1 Mana per Enemy Killed", a value no modifier gives it today*, since
that modifier starts at 4 since 3.26.0. A Divine Orb rolls such an item's values
anew. It says nothing, and so does not find the item, where it cannot be sure:

- a value some modifier in the game data has. The game data keeps modifiers
  that no longer roll and does not mark them, so an old high roll that only
  one of those had is not found;
- a high value of a line that two different modifiers can give together. The
  game adds them up into one line, so *44% increased Stun and Block Recovery*
  can be two modifiers of today. Such a line is found only when its value is
  below the least of them;
- a line that one modifier raises and another lowers, such as a flask's
  charges per use;
- a mirrored ring or amulet, since a Reflecting Mist changes values at random;
- an item with a line about modifier magnitudes, such as a Cogwork Ring, and
  one with a crucible passive skill tree;
- maps, contracts, tinctures and other items that are not gear, flasks or
  jewels.

A catalyst's quality is allowed for. Like [*Base implicit*](#base-implicit),
it can name items wrongly just after a patch, until the new game data is in
use.

### Base implicit

*Base implicit* compares an item's implicit lines with what the game data
says its base has today. When the game changes a base's implicit, the items
that exist keep the old one: *Legacy (Base implicit): has the implicit "+15 to
maximum Energy Shield"; Moonstone Ring now has "(7-10)% increased Cast
Speed"*. It leaves alone every item whose implicit may not be its base's own: a
corrupted or synthesised item, one with an implicit of the Searing Exarch or
the Eater of Worlds, and a unique. A catalyst's quality is allowed for, and
the line *Item sells for much more to vendors* is passed over. It
does not look for an implicit the base has today and the item lacks. The
comparison uses the game data Acquisition downloaded, so just after a patch
that rewords an implicit it can name items wrongly until the new game data is
in use, which is on the start after it was downloaded.

## What the filter cannot find

- An old modifier whose value a modifier of today can have too. The game sends
  a modifier's text and value and not its name, so the two read the same.
- A retired modifier that is not in [its table](#retired-modifier). An item with one is not
  found by *Any legacy* either.
- A discontinued item the list does not name. The patch notes often say
  nothing when a league does not stay in the game, so the list is not
  complete; and an old base type whose name a new one took over, such as the
  quivers of before 3.17.0, cannot be told from the new one by its name.
- An item outside the permanent leagues. Only an item in Standard, Hardcore, or
  their Solo Self-Found and Ruthless forms can be a legacy item: what is in a
  challenge league, an event or a private league was made in the current
  version of the game, whatever it looks like.
- A Path of Exile 2 item.

## In a trade site link

When a search is [copied as a trade site link](trade-links.md#copying-a-search-as-a-trade-site-link),
*Crucible* becomes the site's *Crucible Item* and *Scourged* its *Scourge Tier*
with a min of 1. *Any legacy* and the other kinds have no counterpart on the
site and are left out, with a message. A link [opened here](trade-links.md#opening-a-trade-site-link)
that asks for *Crucible Item* or *Scourge Tier* does not set *Legacy*: the
message lists them as filters Acquisition does not have.
