# Searching

## The main window

From top to bottom:

- **Search tabs.** Each tab is an independent search with its own filters. The
  trailing **+** tab creates a new one. Tab captions show the search name and the
  number of matching items, e.g. `Rings [42]`. Right-click a tab for
  **Rename Tab** and **Delete Tab**; middle-click closes a tab. Your tabs are
  there again the next time you start Acquisition: see
  [Your searches after a restart](#your-searches-after-a-restart).
  Each search remembers the rows you selected in it and the row you were on:
  switch to another search and back, and they are as you left them, a row
  you had unselected still unselected. Folders you closed stay closed; tabs
  keep the state you left them in when no filter is active and the search
  is in *By Tab* (with a filter, the tabs with a match are open again, as
  below). If a refresh brought changes while the search was not shown, it is
  filtered again when you come back: the rows you had selected that are
  still in the same tab are selected again, and another selected item that
  was sold or moved to another tab is no longer selected. The row you were
  on follows its item, even to another tab, and is selected there if it
  was, so check the selection before pricing several rows at once.
- **Search form.** A column of text fields, drop-downs, and min/max ranges.
  Searches update as you type. Under the top row (*Tab*, *Name*, *Type*,
  *Rarity*) the filters are in groups named and ordered as on the Path of
  Exile trade site: *Weapon Filters*, *Armour Filters*, *Socket Filters*,
  *Requirements*, *Map Filters*, *Miscellaneous*, and *Stat Filters*. A
  group's heading is a button: click it to open the group, and again to close
  it. The groups start closed, except *Stat Filters*, which starts open. A
  group that holds a value in the search you are looking at is always shown
  open while the group is on, so that a filter in force is never hidden:
  clicking its heading does not close it. A group never closes while you type
  in it. One that only its values held open stays open when you remove the
  last of them, and is closed the next time you switch to a search with no
  value there, press **Clear**, or click its heading. Which groups you opened
  belongs to the form and not to a search: they stay as you left them when you
  switch searches, and are as they started the next time Acquisition starts.
  The check box at the right of a heading switches the group on and off, as on
  the trade site. Switching a group off takes its filters out of the search at
  once and closes the group. The fields keep what they hold, and count again
  when you switch the group back on. The heading of a group that is off is
  greyed out; click it to look at the fields or change them. Which groups are
  off belongs to the search, as its values do. A search whose only values are
  in groups that are off shows everything, as an empty one does. In *Stat
  Filters* each stat group has a check box of its own (see [Mods and
  pseudomods](mods-and-pseudomods.md#the-stat-filters)). On the trade site
  *Type* and *Rarity* are a group with a check box too; here they have none:
  choose `<any>` to leave one out. A filter name too long for the column is
  cut short with `…`; hover over it to read it whole.
  **Clear**, under the form, empties every filter of the search you are
  looking at and switches every group on, and the list shows everything again
  at once. The search keeps its name and its view (*By Tab* or *By Item*), and
  other searches keep their filters.
  **Import Trade Link**, beside it, opens a search of the trade site as a new
  search: see [Opening a trade site link](#opening-a-trade-site-link).
  **Export Trade Link**, under them, copies the search you are looking at as a
  link of the trade site, for the league in the list beside it: see [Copying a
  search as a trade site link](#copying-a-search-as-a-trade-site-link).
- **View selector.** *By Tab* groups items under the stash tab or character they
  came from; *By Item* is a flat list.
- **Item list.** A tree of tabs/characters and their items. In *By Tab*, a stash
  folder is a row of its own with the tabs it holds underneath it. Folders start
  expanded; a folder you collapse stays collapsed in that search until you
  expand it again. While a search filter is active, a folder is shown only when
  at least one of its tabs has a match.
  Tabs start closed, and each search keeps track of the ones you open. A search
  filter shows the tabs with a match open. When the filter is removed, the list
  is as you left it before the filter: the tabs you had open are open again and
  the rest are closed. A tab you open or close while a filter is active is not
  remembered once the filter is gone (a folder you collapse is). Switching to
  *By Item* and back keeps the open tabs too. The item you are on stays
  selected through a switch, and through a change to the search that still
  shows it; the other selected rows are let go. A change to the search that
  hides the item leaves no row current, and a later refresh does not select
  the item again. After a switch between
  *By Tab* and *By Item* the item is scrolled back into view if it was in
  view, unless its tab or folder is closed: a switch does not open one. A
  change to the search keeps the list scrolled where it was instead. A tab's own row is not in
  *By Item*, so switching there with a tab selected leaves nothing selected.
  A character's row also holds the items on its guardian and the parts
  attached to its Wickerman. Their names in the list end in *(Guardian)* or
  *(Wickerman)*, and the item panel's location line reads *Name (Guardian)*
  or *Name (Wickerman)*, where Name is the character's. The **Guardian** and
  **Wickerman** filters, in *Miscellaneous*, find them. They cannot be
  priced (see [Pricing](pricing.md)). The names of a Path of Exile 2
  character's skill gems end in *(Skill)* in the same way.
  The check box on a tab or character controls whether it is included in
  **Refresh checked tabs**. A folder's check box covers the tabs shown under it
  in the current search: it is ticked when all of them are, empty when none
  are, and partly filled when some are. Ticking or clearing it ticks or clears
  those tabs. (A tab that has a price, or holds a priced item, also shows a
  partly filled box: it is always refreshed so its prices stay current, and
  cannot be cleared.) The check boxes are saved for the account in that
  league. If they cannot be read when you log in, the login is refused (see
  [Logging in](getting-started.md#logging-in)). A change that cannot be saved
  is tried again at the next save, and the log says why.
  Right-click for **Refresh Selected**, **Check Selected**, **Uncheck Selected**,
  **Check All**, **Uncheck All**, **Expand All**, **Collapse All**, and **Copy
  for PoB**, which copies the item you right-clicked as **Copy for Path of
  Building** in the item panel does (below). Check
  All and Uncheck All act on the tab and character rows shown, so they do
  nothing in *By Item*, whose only header is *All Items*. Tabs hidden by the
  current search keep their check state and are still refreshed by **Refresh
  checked tabs**. During a refresh the row you are on follows its item, even
  if the item moves to another tab. Other selected rows stay selected while
  their item stays where it is; an item that was sold or moved to another tab
  is no longer selected, and nor may one moved between the sub-tabs of a map
  or unique tab. A price you set applies to the rows selected at that moment.
  The selection's known limitations are listed under
  [Pricing](pricing.md#known-limitations-of-the-selection).
- **Buyout controls** under the list — see [Pricing](pricing.md).
- **Item panel** on the right: the item's name, an in-game-style **Tooltip** tab,
  a plain **Text** tab, and **Hide**. Both tabs show the lines of the
  allocated passives of an item's crucible tree in a block of their own
  after the explicit mods, in the game's orange; passives that are not
  allocated are not shown (see
  [Crucible passives](mods-and-pseudomods.md#crucible-passives)).
  A line that the game breaks in two, such as a fossil's, is two lines in
  both tabs.
  What a utility flask does while it is in use, such as
  `40% increased Movement Speed`, is shown after its charges; the *Stat
  Filters* do not search it (see
  [Utility flask effects](mods-and-pseudomods.md#utility-flask-effects)).
  The lines a scourged item got from the scourge are shown below its
  enchantments, and its tier, such as *Scourged (Tier 3)*, near the end, as in
  the game.
  **Upload to imgur** uploads the rendered
  tooltip and copies the URL to the clipboard; **Copy for Path of Building**
  copies the item as the game copies it with Ctrl+Alt+C, so it can be pasted
  into Path of Building or Awakened PoE Trade. Only gear, flasks and jewels
  can be copied: for any other item both **Copy for Path of Building** and
  **Copy for PoB** are greyed out. The game's API does not say
  everything the game's own copy does. Each mod is written under a header
  that names its kind (implicit, crafted, fractured and so on): not its
  affix name, tier or roll range. The API does not say whether a mod is a
  prefix or a suffix either. For a crafted and a fractured mod Acquisition
  works the side out from the game data and writes it in the header as the
  game does, so that Awakened PoE Trade reads the mod as crafted or
  fractured. A side is written only when the game data leaves no doubt:
  when every mod that can show the line is on the same side. Crafts, fossil
  mods and mods the game no longer gives all count, since an item can still
  carry them, so many common lines have no side written: Item Rarity, which
  is a prefix and a suffix, and lightning resistance, which a fossil once
  gave as a prefix. Such a header names no side and Awakened PoE Trade reads
  the mod as an ordinary one: Path of Building computes with the side, so
  Acquisition never guesses it. A mod can be both crafted and fractured: its
  header then names both kinds, as the game's does (*Fractured Master
  Crafted*). Path of Building reads both from it; Awakened PoE Trade reads
  such a mod as an ordinary one, in the game's own copy as in Acquisition's.
  The game data that says the side is
  downloaded at the first start after an upgrade; until then no header names
  one. A veiled mod is
  written as the game writes it. The item's properties are written as the
  game writes them (a weapon's damage, critical strike chance and attacks
  per second, armour, evasion and energy shield, quality), so Awakened PoE
  Trade searches by them. So are a flask's utility mod, an item's scourge
  mods (without their reminder text), *Mirrored*, *Twice Corrupted*,
  *Scourged*, a foil's *Foil Unique* line and the item's note. Path of
  Building reads a twice-corrupted item as not corrupted, from the game's
  own copy too. The allocated passives of an item's crucible tree are
  written as the game writes them, in a section of their own at the end of
  the text, with only the item's note after it: each passive under a header
  that names its tier (*Allocated Crucible Passive Skill (Tier: 2)*), with
  its lines below it. Path of Building reads them from that header. A
  passive that supports the socketed gems with a support gem is written the
  same way. Two things the game adds there are not written, because the API
  does not send them: the words *Unscalable Value* after such a support
  line, and the reminder text in brackets under some passives. Nothing is
  written for a passive that is not allocated.
  The flavour text is not written.
- **Status bar** with the current activity, a **Rate Limit Status** button, and
  an **Update available** button when a newer release exists.
- **Event Log** at the bottom. Collapsed by default; its button changes to
  *N error(s)* or *N warning(s)* when something needs attention.

## Filters

All filters are ANDed together. Min/max fields are inclusive and either side may
be left blank.

Number fields (min/max, the socket colour counts, and the min, max and weight
of the stat filters) take a single number: `5`, `-3`, `2.5` or `2,5` (a point or a comma as the
decimal separator), with spaces around it allowed; `1e3` is read as 1000. The
colour counts take whole numbers only. A comma followed by exactly three
digits, such as `1,000`, is not accepted, because it could mean one thousand
or one; type `1000` or `1.0`. Text that is not a number, such as `5%` or
`abc`, is shown in red and does not filter at all: the field counts as left
blank until its text is a number again. Hover over a red field to see what it
accepts.

A flag in *Miscellaneous*, such as *Corrupted*, is a choice of *Any*, *Yes* or
*No*. *Any* does not filter, *Yes* shows only the items that have the flag, and
*No* only the items that do not have it. The list is filtered as soon as you
pick one. The mouse wheel over a drop-down scrolls the form and picks nothing.

| Group | Filter | Matches |
|---|---|---|
| Top row | Tab | Substring of the stash tab or character name |
| | Name | Substring of the item name |
| | Type | Item category (from the game's item classes, and Captured Beasts, which the game data has no class for), or one of the trade site's sets of them, which are first in the list (see [below](#sets-of-types)); `<any>` disables it. Text you type that is no entry of the list finds every category that contains it, and stays with the search |
| | Rarity | `<any>`, Normal, Magic, Rare, Unique, Unique (Foil), Any Non-Unique |
| Weapon Filters | Attacks per Second | Attacks per Second |
| | Critical Chance | Critical Strike Chance |
| | Damage per Second, Physical DPS, Elemental DPS, Chaos DPS | Total, physical, elemental, and chaos DPS; an item that deals none of that damage is not found |
| Armour Filters | Armour, Evasion, Energy Shield, Ward, Block | Armour, Evasion Rating, Energy Shield, Ward, Chance to Block |
| Socket Filters | Sockets | How many sockets the item has (min and max), and at least this many red (R), green (G), blue (B) and white (W) ones |
| | Link Groups | The same, asked of one group of linked sockets |
| Requirements | Level, Strength, Dexterity, Intelligence | Requirement values |
| Map Filters | Map Tier | The tier in a map's name, as in `Map (Tier 16)`, and in a blighted or blight-ravaged map's, as in `Blighted Map (Tier 11)`. A map named without one has the tier the trade site gives it, from its monster level: 16 for a Nightmare Map, 17 for a Valdo Map |
| | Pack Size, Item Quantity, Item Rarity | The item's *Monster Pack Size*, *Item Quantity* and *Item Rarity* (on the trade site *Increased Packsize*, *Increased Item Quantity* and *Increased Item Rarity*, too long for the form). Not the modifiers on your gear: search for those with a stat filter |
| | Atlas Drops | The item's *Atlas Drops*, as a map has it |
| | Area Level | The item's *Area Level*, as a contract, a blueprint or a chart has one |
| Miscellaneous | Quality | Quality (unlisted quality counts as 0) |
| | Item Level | Item level |
| | Gem Level | Gem level, or the *Level* property on other items |
| | Fractured Item, Synthesised Item, Searing Exarch Item, Eater of Worlds Item, Identified, Corrupted, Twice Corrupted, Mirrored, Split, Crafted, Veiled | *Yes*: items with that flag |
| | Stack Size | How many are in the stack; an item that does not stack is not found |
| | Alternate Art | *Yes*: alternate-art items |
| | Foulborn | *Yes*: Foulborn unique items |
| | Influenced, Enchanted | *Yes*: items with that flag |
| | Priced | *Yes*: items with an active buyout |
| | Guardian, Wickerman | *Yes*: items on a character's guardian, or attached to its Wickerman |
| | Legacy | `<any>`, *Any legacy*, or one kind of legacy item: *Crucible*, *Scourged*, *Synthesised*, *Fractured unique*, *Labyrinth enchantment*, *Incubated*, *Harvest flask enchantment*, *Discontinued*, *Renamed*, *Old variant*, *Retired modifier*, *Old modifier value*, *Base implicit* (see [Legacy items](#legacy-items)) |
| Stat Filters | Groups of modifier rows | What the group's type asks: *And* every row, *Not* none, *If* every row whose mod the item has, *Count* a number of rows, *Weighted Sum v2* the rows' values times their weights. Each row and each group can be switched off. See [Mods and pseudomods](mods-and-pseudomods.md#the-stat-filters) |

The names are the trade site's where the site has the filter, but for the three
in *Map Filters* noted above. *Chaos DPS*,
*Influenced*, *Enchanted*, *Priced*, *Guardian*, *Wickerman* and *Legacy* are
not filters of the site's.

To find unidentified items, set *Identified* to *No*.

Each of the two *Socket Filters* asks for a count and for colours together:

- Each colour counts its own sockets, as on the trade site. A white socket is
  found with *W* and is no red, green or blue one: an item with one red and
  two white sockets is found by *R* 1 and *W* 2, and not by *R* 2.
- *Link Groups* finds an item when one of its groups passes everything you
  set, as on the trade site. *B* 1 with a min of 4 is a group of at least four
  that has a blue socket. A max of 4 finds an item that has some group of at
  most four sockets, even if another of its groups is larger.
- *Sockets* reads an item without sockets as having 0, so a max alone finds
  it. *Link Groups* never finds such an item. Nor does it find a Path of Exile
  2 item, whose sockets have no links.
- Abyss and resonator sockets are counted and have no colour.
- Hover over a filled colour box to see which colour it is.

Earlier versions had four socket filters. *Colors* is now part of *Sockets*,
and *Links* and *Linked* are *Link Groups*. *Links* read only the largest
group, so its max of 4 left out an item with a larger one; and *Links* and
*Linked* could each be met by a different group.

*Level*, under *Requirements*, is the level a character needs for the item.
Heist gear needs a level in a job instead, which the item panel shows as the
game's API sends it (*Requires Level 4 in Any Job*): it is not a character's
level, and *Level* does not read it.

*Influenced* means Shaper, Elder, Crusader, Redeemer, Hunter, or Warlord only;
fractured, synthesised, and eldritch items have their own filters.

*Corrupted* finds an item corrupted twice as well; *Twice Corrupted* finds only
those. *Veiled* means the item has a veiled mod that is not unveiled yet.

*Crafted* means the item has a crafted mod. A crafted mod that has since been
fractured still counts, since the game still calls it Master Crafted: such an
item is found by *Crafted* and by *Fractured Item*, and has its mark in the *Mast*
column.

*Priced* follows the prices: when you save a price, on an item or a tab, the
search is filtered again at once. With *Yes*, an item whose price you cleared
leaves it and an item that now has a price joins it; with *No* it is the other
way round. The rows you had selected that
are still shown stay selected, and a tab you collapsed stays collapsed for as
long as it stays in the results. A price saved by clicking another row is
followed when you release the mouse button, so that no row moves under the
pointer during the click (see [Pricing](pricing.md#setting-a-price)); the
same goes for the order of a list sorted by *Price* or *Last Update*. A
price saved while a refresh is running is followed when the refresh ends. A
refresh, an item's note or a tab's name priced in the game, and an import of
old prices are followed too. Other searches that use *Priced* are filtered
again when you next open them.

### Legacy items

A legacy item is one that was acquired in an older version of Path of Exile
and cannot be created in the current one. The game does not mark such an item,
so Acquisition recognises each kind by a rule of its own. *Legacy*, in
*Miscellaneous*, is one list for all of them: `<any>` does not filter, *Any
legacy* finds the items of at least one kind, and a kind finds the items of that
kind. An item can be of several kinds.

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

The last lines of an item's tooltip say which kinds it is of, and what decided
each: *Legacy (Crucible): has a crucible passive skill tree*, or *Legacy (Old
variant): has "+500 to maximum Life", a value the unique had before 3.25.0*.
Where several lines of a unique are old, the first is named and the others
are counted.

Which enchantments were the Labyrinth's or the Horticrafting Bench's is read
from the game data Acquisition downloads, as is the kind of item they are on.
Until that data has loaded, and for an item whose base it does not know, these
two kinds find nothing. An anointment, a flask enchanted by an Instilling or
an Enkindling Orb and every other enchantment the game still gives are not
legacy, and nor is a cluster jewel's, but for the two *Discontinued* names.

An incubator that was kept can still be applied in a permanent league, so an
*Incubated* item need not be an old one: it is one that could not be made
without an item that is.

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

A catalyst's quality is allowed for. Like *Base implicit* below, it can name
items wrongly just after a patch, until the new game data is in use.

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

What the filter cannot find:

- An old modifier whose value a modifier of today can have too. The game sends
  a modifier's text and value and not its name, so the two read the same.
- A retired modifier that is not in the table above. An item with one is not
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

In a trade site link ([below](#copying-a-search-as-a-trade-site-link)),
*Crucible* becomes the site's *Crucible Item* and *Scourged* its *Scourge Tier*
with a min of 1. *Any legacy* and the other kinds have no counterpart on the
site and are left out, with a message. A link opened here that asks for *Crucible Item* or *Scourge
Tier* does not set *Legacy*: the message lists them as filters that are not in
the table.

### Sets of types

The *Type* list starts with the trade site's categories that take in several
item classes, such as *Any Weapon*, *One-Handed Melee Weapon*, *Any Armour* and
*Any Currency*, in the site's order. The classes themselves follow. The site's
*Flask* and *Map* are *Any Flask* and *Any Map* here. *Any Map* finds map
fragments, breachstones, invitations and vault keys as well as maps; *Maps*
finds the maps alone.

A set is offered when the game data has a class of it. The sets are those of the
Path of Exile 1 trade site: in a Path of Exile 2 session they do not find the
classes only that game has, so *Any Weapon* leaves out crossbows and spears.

## Your searches after a restart

The search tabs come back when you start Acquisition again, in the same order.
Each keeps its name, its filters, the groups you switched off, and its view
(*By Tab* or *By Item*). The rows you had selected, the tabs you had open and
the order you sorted the list in are not kept. The first tab is shown. Another
tab shows its number of items once you have opened it.

The searches belong to your account and the realm you log in to. All leagues of
the realm share them, so a new league starts with the searches you have; *poe2*
has its own.

**Closing a tab deletes its search for good, without a question.** Nothing else
deletes one. When you close the last tab, an empty search takes its place.

The searches are saved when you add, leave, rename or close a tab, when you
change the view, and when you quit. If Acquisition crashes, what you changed in
the tab you were on since then is lost. A search this version cannot read is
not shown, and the log says so; it is kept for a version that can.

The searches are in the account's data in `data/`, so only one Acquisition at a
time can change them: a second one
[cannot start](settings-and-troubleshooting.md#common-problems) with the same
data directory, and one with a directory of its own has searches of its own.

Versions 0.18.10 to 0.19 cannot open an account's data once this version has:
they refuse the login and say that a newer version wrote it. To return to one
of them you need a copy of `data/` from before: see
[Backups](settings-and-troubleshooting.md#backups).

## Opening a trade site link

The address of a search on the Path of Exile trade site holds the search
itself. Copy it from the browser, press **Import Trade Link** under the search form
and paste it: Acquisition opens the search in a new search tab and runs it over
your own items. The search you were looking at stays as it is. Nothing is sent
to the trade site or asked of it.

The link looks like `https://www.pathofexile.com/trade/search/Standard/H4sI…`.
The live view of a search (`/live` at the end) and the last part alone work
too. Older links end in a short id of about ten letters. They do not hold their
search and cannot be opened here. Nor can links of the Path of Exile 2 trade
site.

What comes across:

- Every filter that is in the table [above](#filters) under the site's name,
  with its numbers or its *Yes* or *No*. A group of filters that is switched
  off on the site is switched off here, with its values.
- The item category, when it is made of whole types: one (*Ring* is *Rings*) or
  a [set of them](#sets-of-types) (*Any Weapon*, *Flask*, *Map*). *Base
  Jewel* becomes *Jewels*, which finds cluster jewels too, and *Support Gem*
  becomes *Support Gems*, which finds awakened ones too.
- The stat groups with their types and bounds, and their rows. A row switched
  off on the site is switched off here, and so is a stat group. The site's
  *Explicit*, *Implicit*, *Crafted*, *Fractured* or *Enchant* before a stat is
  kept, as the [source](mods-and-pseudomods.md#sources) before its name:
  `implicit +# to maximum Life`. As on the site, an explicit stat does not find
  the same mod as an implicit; take the word away to find it from any source. A
  total of the site's, such as *+#% total to Cold Resistance*, becomes the
  pseudomod of the same name, if there is one. One whose text is a mod's name
  too has [`pseudo`](mods-and-pseudomods.md#totals-named-like-a-mod) before it.
- The item's name and type, or the words typed in the site's search box, as the
  *Name*.

If some of the link does not come across, a message lists it. It is what
Acquisition has no counterpart for:

- the *Trade Filters*, such as price and seller, and filters that are not in
  the table;
- *Type* and *Rarity* when the site's group of them, *Type Filters*, is switched
  off, since they have no check box here;
- a category that is only a part of a type, such as *Cluster Jewel*, *Awakened
  Support Gem* or *Scarab*;
- a stat the game data does not name, and a total of the site's that is no
  pseudomod here, such as *# total Resistances*;
- a stat of a source that is not told apart here, such as *Scourge* or
  *Veiled*;
- a stat that is asked with an option, the *Crucible* and *Mercenary* groups,
  and a unique's variant.

The message also says when a filter comes across and is read differently here.
Armour, evasion, energy shield, ward and damage per second are compared as the
item shows them, where the site compares them at maximum quality. The site has two
weighted types; the one here is its *Weighted Sum v2*, and a group of its
first, *Weighted Sum*, is opened as one, which reads a min or max on a stat
differently. The league, the realm and the site's choice of listings (*Instant Buyout*
and the others) are not used, and the message does not mention them.

The site's totals of added damage, such as *Adds # to # Fire Damage* and *Adds #
to # Fire Damage to Spells*, are read as the plain stat of the same text, and
the message says so: the site leaves a weapon's own damage out of the first and
counts more lines in the second. Its totals *to Attacks* are pseudomods here.

The site has some pairs of stats that are one mod here, such as *Adds # to #
Physical Damage* with and without *(Local)*. A group that asks for both from
the same source gets one row, with the bounds of the first, and the message
says so.

## Copying a search as a trade site link

**Export Trade Link**, under the search form, copies the search you are looking
at as a link of the trade site. Paste it into the browser to run the same search
over what others sell. The list beside the button is the league the link is for:
it starts at the league you have open, and holds the leagues the login offered.
The status bar says when the link is on the clipboard. Nothing is sent to the
trade site or asked of it.

The link holds what [comes across](#opening-a-trade-site-link) the other way:
the filters that have the site's name, with their values, and the stat groups.
What is switched off here is switched off there. The *Name* becomes the words in
the site's search box. The link asks for listings of any kind; to see only
*Instant Buyout*, choose it on the site.

If something of the search is not in the link, or means something else on the
site, a message lists it. The link is on the clipboard all the same, with the
rest. The message names:

- a filter that is only here, such as *Tab*, *Priced* or *Influenced*, and
  *Legacy* when it is set to *Any legacy*;
- a *Type* that is no entry of its list, only words you typed;
- the Types *Jewels*, which are the site's *Base Jewel* without cluster jewels,
  and *Support Gems*, which are its *Support Gem* without awakened ones;
- a stat the site does not have;
- armour, evasion, energy shield, ward and damage per second, which the site
  compares at maximum quality;
- a stat with no [source](mods-and-pseudomods.md#sources) before its name, which
  here is one of any source. For a few of them, such as `#% increased Movement
  Speed`, the site has a total of the same text, and the link asks for that
  without a message. For the others it asks for the explicit stat, which finds no
  implicit, or for that of the first source the site has;
- a stat the site has more than once. It marks a weapon's or an armour's own
  stat *(Local)* to tell it from the same text on another item. The link asks for
  the right one when the search has a *Type* of the list. Without one it asks for
  the first, and the message says which;
- a mod the game writes the other way round below zero, such as `#% reduced
  Movement Speed`. The link asks for it as the site has it: *increased*, with a
  negative number.

In a session of Path of Exile 2 the button and the list are greyed out: the link
is for the Path of Exile 1 trade site.

## Item table columns

Name · Price · Last Update · Q (quality) · Stack · Corr · Mast (crafted) · Ench ·
Inf · PD · ED (three elemental columns) · CD · APS · DPS · pDPS · eDPS · cDPS ·
Crit · Ar · Ev · ES · B · Lvl · ilvl.

*Inf* shows up to two symbols: the item's influences, and the marks of a
synthesised, fractured or eldritch item. It sorts by the six influences only.

Click a column header to sort. *Last Update* is when the price was last changed,
written as the largest unit of which a whole one has passed (`3 months ago`,
`1 day ago`), a month being 30 days and a year 365.
