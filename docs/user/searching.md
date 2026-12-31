# Searching

Acquisition shows everything it has fetched for the league in one window, and
a search is a filter over it. This page covers the window, the search tabs,
the search form and its filters, the item list and its columns, and the item
panel. Two things that used to be here have pages of their own:
[Trade site links](trade-links.md) and [Legacy items](legacy-items.md).

## The main window

- **Search tabs** run across the top, one for each search: see
  [Search tabs](#search-tabs).
- **The search form** is the left column, with the buttons **Clear**, **Import
  Trade Link** and **Export Trade Link** under it: see
  [The search form](#the-search-form) and [Filters](#filters).
- **The item list** is in the middle: your stash tabs and characters, with
  their items under them. Under it are the buyout controls, which
  [price](pricing.md) what is selected, and the **View** selector. See
  [The item list](#the-item-list).
- **The item panel** is on the right: the item you are on, as the game shows
  it. See [The item panel](#the-item-panel).
- **The status bar** at the bottom says what Acquisition is doing, and holds
  the **Rate Limit Status** and **Event Log** buttons: see
  [The status bar](settings-and-troubleshooting.md#the-status-bar).

Drag the border between two of the three columns to give one more room. The
item panel opens wide enough to show most items whole; one with a longer line
gets a scroll bar until you drag the panel's border to widen it. A wider
window gives its room to the search form and the item list, not to the panel.
The widths are not kept between starts.

## Search tabs

Each tab is an independent search with its own filters. The **+** tab at the
end creates a new one, named *Search 1*, *Search 2* and so on. A tab's caption
shows the search's name and the number of matching items, such as
`Rings [42]`. Right-click a tab for **Rename Tab** and **Delete Tab**; a
middle click closes a tab too. A new name that is empty changes nothing.

**Closing a tab deletes its search for good, without a question.** Nothing
else deletes one. When you close the last tab, an empty search takes its
place.

A program you have allowed [local control](local-control.md) can open a
search tab too, replace the filters of one by its name
([`open_search`](local-control.md#open_search)), and close one
([`close_search`](local-control.md#close_search)). It is not asked first
either.

While Acquisition runs, each search remembers the rows you selected in it and
the row you were on: switch to another search and back, and they are as you
left them, a row you had unselected still unselected. Which folders and tabs
were open is kept too, as [Open and closed rows](#open-and-closed-rows) says.
If a refresh brought changes while the search was not shown, it is filtered
again when you come back, and the selection follows the items as it does
[during a refresh](#selection).

### Your searches after a restart

*New in 0.20.* The search tabs come back when you start Acquisition again, in
the same order. Each keeps its name, its filters, the groups you switched off,
and its view (*By Tab* or *By Item*). The rows you had selected, the tabs you
had open and the order you sorted the list in are not kept. The first tab is
shown. Another tab shows its number of items once you have opened it.

The searches belong to your account and the realm you log in to. All leagues of
the realm share them, so a new league starts with the searches you have; *poe2*
has its own.

The searches are saved when you add, leave, rename or close a tab, when you
change the view, and when you quit. If Acquisition crashes, what you changed in
the tab you were on since then is lost.

A search this version cannot read is not shown, and the log says so; it is
kept for a version that can. A single filter this version does not have is
left out of its search, with a warning in the log, and the search opens with
the rest.

The searches are in the account's data in `data/`, so only one Acquisition at a
time can change them: a second one
[cannot start](your-data.md#one-acquisition-for-a-data-directory) with the
same data directory, and one with a directory of its own has searches of its
own. An earlier version of Acquisition cannot open an account's data once
you have logged in to the account with 0.20: see
[Going back to an earlier version](your-data.md#going-back-to-an-earlier-version).

## The search form

A column of text fields, lists and min/max ranges. The list of items is
filtered as you type. At the top are *Tab*, *Name*, *Type* and *Rarity*; under
them the filters are in groups named and ordered as on the Path of Exile trade
site: *Weapon Filters*, *Armour Filters*, *Socket Filters*, *Requirements*,
*Map Filters*, *Miscellaneous*, and *Stat Filters*. A filter name too long for
the column is cut short with `…`; hover over it to read it whole.

**Opening a group.** A group's heading is a button: click it to open the
group, and again to close it. The groups start closed, except *Stat Filters*.
A group that holds a value in the search you are looking at is always shown
open while the group is on, so that a filter in force is never hidden:
clicking its heading does not close it. A group never closes while you type in
it; once you have removed its last value it stays open until you click its
heading, press **Clear**, or switch to a search with no value there. Which
groups you opened belongs to the form and not to a search: they stay as you
left them when you switch searches, and are as they started the next time
Acquisition starts.

**Switching a group off.** The check box at the right of a heading switches
the group on and off, as on the trade site. Switching a group off takes its
filters out of the search at once and closes the group. The fields keep what
they hold, and count again when you switch the group back on. The heading of a
group that is off is greyed out; click it to look at the fields or change
them. Which groups are off belongs to the search, as its values do. A search
whose only values are in groups that are off shows everything, as an empty one
does. In *Stat Filters* each stat group has a check box of its own (see
[Stat filters](mods-and-pseudomods.md#the-stat-filters)). On the trade site
*Type* and *Rarity* are a group with a check box too; here they have none:
choose `<any>` to leave one out.

**Clear**, under the form, empties every filter of the search you are looking
at and switches every group on, and the list shows everything again at once.
The search keeps its name and its view (*By Tab* or *By Item*), and other
searches keep their filters.

**Import Trade Link**, beside it, opens a search of the trade site as a new
search, and **Export Trade Link**, under them, copies the search you are
looking at as a link of the trade site, for the league in the list beside it:
see [Trade site links](trade-links.md).

## Filters

An item is shown when it passes every filter you have set. Min/max fields
are inclusive and either side may be left blank.

Number fields (min/max, the socket colour counts, and the min, max and weight
of the [stat filters](mods-and-pseudomods.md#the-stat-filters)) take a single number: `5`, `-3`, `2.5` or `2,5` (a point or a comma as the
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
| At the top | Tab | Part of the row of the stash tab or character as the list shows it, such as `#16, "Sale 1"`: so `#16` finds a tab by its position |
| | Name | Part of the item's name and base type, read as one text with a space between them; capitals do not matter |
| | Type | Item category (from the game's item classes, and Captured Beasts, which the game data has no class for), or one of the trade site's sets of them, which are first in the list (see [below](#sets-of-types)); `<any>` disables it. Text you type that is no entry of the list finds every category that contains it, and stays with the search. While you type, the list offers the entries that contain the text; an entry you choose, or one shown with its search, offers nothing |
| | Rarity | `<any>`, Normal, Magic, Rare, Unique, Unique (Foil), Any Non-Unique. *Unique* does not find foils, *Any Non-Unique* is normal, magic and rare, and an item without a rarity, such as a gem, currency or a divination card, is found by `<any>` alone |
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
| Miscellaneous | Quality | Quality of any kind: a weapon's or armour's, a gem's, a map's, or a catalyst's (unlisted quality counts as 0) |
| | Item Level | Item level |
| | Gem Level | Gem level, or the *Level* property on other items |
| | Fractured Item, Synthesised Item, Searing Exarch Item, Eater of Worlds Item, Identified, Corrupted, Twice Corrupted, Mirrored, Split, Crafted, Veiled | *Yes*: items with that flag |
| | Stack Size | How many are in the stack; an item that does not stack is not found |
| | Alternate Art | *Yes*: alternate-art items |
| | Foulborn | *Yes*: Foulborn unique items |
| | Influenced, Enchanted | *Yes*: items with that flag |
| | Priced | *Yes*: items with an active buyout |
| | Guardian, Wickerman, Skill | *Yes*: items on a character's guardian, attached to its Wickerman, or among the skill gems of a Path of Exile 2 character |
| | Legacy | `<any>`, *Any legacy*, or one kind of legacy item: *Crucible*, *Scourged*, *Synthesised*, *Fractured unique*, *Labyrinth enchantment*, *Incubated*, *Harvest flask enchantment*, *Discontinued*, *Renamed*, *Old variant*, *Retired modifier*, *Old modifier value*, *Base implicit* (see [Legacy items](legacy-items.md)) |
| Stat Filters | Groups of modifier rows | What the group's type asks: *And* every row, *Not* none, *If* every row whose mod the item has, *Count* a number of rows, *Weighted Sum v2* the rows' values times their weights. Each row and each group can be switched off. See [Stat filters and pseudomods](mods-and-pseudomods.md#the-stat-filters) |

The names are the trade site's where the site has the filter, but for the three
in *Map Filters* noted above. *Tab*, *Chaos DPS*, *Influenced*, *Enchanted*,
*Priced*, *Guardian*, *Wickerman*, *Skill* and *Legacy* are not filters of the site's.

A min or max asked of something the item does not have:

- The weapon, armour and map filters, *Item Level*, *Gem Level* and *Stack Size*
  do not find an item that lacks the property, whatever the numbers: no item
  level finds a gem or a currency item.
- *Quality*, the four *Requirements* and *Sockets* read it as 0, so a max alone
  finds the item.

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

*Legacy*, in *Miscellaneous*, finds the items that were made in an older
version of the game and cannot be made in the current one: an item with a
crucible tree, a unique with values it no longer rolls, a modifier that was
taken out of the game. It is one list of thirteen kinds, and the last lines of
an item's tooltip say which kinds it is of and why. [Legacy items](legacy-items.md)
has every kind, how each is recognised and what the filter cannot find.

### Sets of types

The *Type* list starts with the trade site's categories that take in several
item classes, such as *Any Weapon*, *One-Handed Melee Weapon*, *Any Armour* and
*Any Currency*, in the site's order. Most begin with *Any*; *One-Handed
Weapon*, *Sanctum Relic* and *Resonator* are sets too. The classes themselves
follow. The site's
*Flask* and *Map* are *Any Flask* and *Any Map* here. *Any Map* finds map
fragments, breachstones, invitations and vault keys as well as maps; *Maps*
finds the maps alone.

A set is offered when the game data has a class of it. Until the game data
has loaded, a moment after login, the list holds `<any>` alone. The sets are those of the
Path of Exile 1 trade site: in a Path of Exile 2 session they do not find the
classes only that game has, so *Any Weapon* leaves out crossbows and spears.
## The item list

A tree of your stash tabs and characters, with their items under them. A stash
tab's row reads `#16, "Sale 1"`, its position in the stash and its name; a
character's row is the character's name.

The game can list a character and mark it as deleted or as expired.
Acquisition shows such a character like any other, since the game still lists
it, and says the mark after the name: *Name (deleted)*, *Name (expired)*. The
mark comes with the list of your characters, so it appears, and goes again,
when that list is fetched: by a refresh, or by **Tabs → Fetch tabs list**.

The **View** selector under the list chooses between two views. *By Tab*
groups the items under the stash tab or character they came from, and a stash
folder is a row of its own with the tabs it holds underneath it. *By Item* is
one flat list under a single header, *All Items*.

A character's row also holds the items on its guardian and the parts attached
to its Wickerman. Their names in the list end in *(Guardian)* or
*(Wickerman)*, and the item panel's location line reads *Name (Guardian)* or
*Name (Wickerman)*, where Name is the character's. The **Guardian** and
**Wickerman** filters, in *Miscellaneous*, find them. They cannot be priced
(see [Items that cannot be priced](pricing.md#items-that-cannot-be-priced)).
The names of a Path of Exile 2 character's skill gems end in *(Skill)* in the
same way, their location line reads *Name (Skills)*, and the **Skill** filter
finds them. These marks are not part of the name: the *Name* filter does not
read them, and the list is not sorted by them.

### Open and closed rows

Folders start expanded; a folder you collapse stays collapsed in that search
until you expand it again. While a search filter is active, a folder is shown
only when at least one of its tabs has a match.

Tabs start closed, and each search keeps track of the ones you open. A search
filter shows the tabs with a match open. When the filter is removed, the list
is as you left it before the filter: the tabs you had open are open again and
the rest are closed. A tab you open or close while a filter is active is not
remembered once the filter is gone (a folder you collapse is). Switching to
*By Item* and back keeps the open tabs too.

### Selection

The row you are on is the one the item panel shows; you can select more rows
with Shift and Ctrl, and a price you set applies to the rows selected at that
moment.

- **Changing the search.** The item you are on stays selected through a change
  to the search that still shows it; the other selected rows are let go. A
  change that hides the item leaves no row current, and a later refresh does
  not select the item again. The list stays scrolled where it was.
- **Switching the view.** The item you are on stays selected through a switch
  between *By Tab* and *By Item*, and the other selected rows are let go. It
  is scrolled back into view if it was in view, unless its tab or folder is
  closed: a switch does not open one. A
  tab's own row is not in *By Item*, so switching there with a tab selected
  leaves nothing selected.
- **During a refresh.** The row you are on follows its item, even if the item
  moves to another tab, and is selected there if it was. Other selected rows
  stay selected while their item stays where it is; an item that was sold or
  moved to another tab is no longer selected, and nor may one moved between
  the sub-tabs of a map or unique tab. Check the selection before pricing
  several rows at once after a refresh.

The selection's known limitations are listed under
[Pricing](pricing.md#known-limitations-of-the-selection).

### Refresh check boxes

The check box on a tab or character controls whether
[**Refresh checked tabs**](refreshing.md) fetches it. A folder's check box
covers the tabs shown under it in the current search: it is ticked when all of
them are, empty when none are, and partly filled when some are. Ticking or
clearing it ticks or clears those tabs.

A tab that has a price, or holds a priced item, shows a partly filled box: it
is always refreshed so that its prices stay current, and cannot be cleared.

Tabs hidden by the current search keep their check state and are still
refreshed by **Refresh checked tabs**. The check boxes are saved for the
account in that league; a change that cannot be saved is tried again at the
next save, and the log says why.

### The context menu

Right-click in the list for:

| Entry | What it does |
|---|---|
| Refresh Selected | Fetches the selected tabs and characters again; on a folder, the ticked tabs shown under it. Greyed out while a refresh runs |
| Check Selected, Uncheck Selected | Tick or clear the refresh check boxes of the selected rows |
| Check All, Uncheck All | Tick or clear the check boxes of the tab and character rows shown. They do nothing in *By Item*, whose only header is *All Items* |
| Expand All, Collapse All | Open or close every row |
| Copy for PoB | Copies the item you right-clicked, as [**Copy for Path of Building**](#copy-for-path-of-building) in the item panel does |

## Item table columns

Click a column header to sort by it.

| Column | Shows |
|---|---|
| Name | The item's name and base type |
| Price | The [price in force](pricing.md), with its type first: `b/o 5 chaos`. A price the item takes from its tab or character is grey |
| Last Update | When the price was last changed, as the largest unit of which a whole one has passed (`3 months ago`, `1 day ago`), a month being 30 days and a year 365; *just now* for the first seconds. Empty for a price set in the game |
| Q | Quality, of whichever kind the item has: a catalyst's and a map's too |
| Stack | How many are in the stack |
| Corr, Mast, Ench | `C` for a corrupted item, `M` for one with a crafted mod, `En` for an enchanted one |
| Inf | Up to two symbols: the item's influences, and the marks of a synthesised, fractured or eldritch item. It sorts by the six influences only |
| PD, ED, CD | Physical, elemental and chaos damage. There are three *ED* columns, for up to three elemental damages |
| APS, Crit | Attacks per second and critical strike chance |
| DPS, pDPS, eDPS, cDPS | Total, physical, elemental and chaos damage per second |
| Ar, Ev, ES, B | Armour, evasion rating, energy shield and chance to block |
| Lvl | A gem's level |
| ilvl | Item level |

## The item panel

The panel on the right shows the item you are on: its name and where it lies,
an in-game-style **Tooltip** tab, a plain **Text** tab, and **Hide**. It reads
*Select an item* while no row is the current one, names the tab or character
while its row is, and opens on the tab you used last.

Both tabs show an item as the game does, with a few things worth knowing:

- The lines of the allocated passives of an item's crucible tree are in a
  block of their own after the explicit mods, in the game's orange; passives
  that are not allocated are not shown (see
  [Crucible passives](mods-and-pseudomods.md#crucible-passives)).
- A line that the game breaks in two, such as a fossil's, is two lines.
- What a utility flask does while it is in use, such as `40% increased
  Movement Speed`, is shown after its charges; the *Stat Filters* do not
  search it (see
  [Utility flask effects](mods-and-pseudomods.md#utility-flask-effects)).
- The lines a scourged item got from the scourge are shown below its
  enchantments, and its tier, such as *Scourged (Tier 3)*, near the end.
- The last lines say why an item is a [legacy item](legacy-items.md), if it
  is one.

**Upload to imgur** uploads the rendered tooltip and copies the URL to the
clipboard.

### Copy for Path of Building

**Copy for Path of Building**, and **Copy for PoB** in the item list's context
menu, copy the item as the game copies it with Ctrl+Alt+C, so that it can be
pasted into Path of Building or Awakened PoE Trade. Only gear, flasks and
jewels can be copied: for any other item both entries are greyed out, and so
they are for every item of Path of Exile 2.

The game's API does not say everything the game's own copy does, so the text
differs from the game's in these ways:

- **Mod headers.** Each mod is written under a header that names its kind
  (implicit, crafted, fractured and so on): not its affix name, tier or roll
  range. A mod can be both crafted and fractured: its header then names both
  kinds, as the game's does (*Fractured Master Crafted*). Path of Building
  reads both from it; Awakened PoE Trade reads such a mod as an ordinary one,
  in the game's own copy as in Acquisition's.
- **Prefix or suffix.** The API does not say which a mod is. For a crafted and
  a fractured mod Acquisition works the side out from the game data and writes
  it in the header as the game does, so that Awakened PoE Trade reads the mod
  as crafted or fractured. A side is written only when the game data leaves no
  doubt: when every mod that can show the line is on the same side. Crafts,
  fossil mods and mods the game no longer gives all count, since an item can
  still carry them, so many common lines have no side written: Item Rarity,
  which is a prefix and a suffix, and lightning resistance, which a fossil
  once gave as a prefix. Such a header names no side and Awakened PoE Trade
  reads the mod as an ordinary one: Path of Building computes with the side,
  so Acquisition never guesses it. The game data that says the side is
  downloaded at the first start after an upgrade from a version before
  0.18.12; until then no header names one.
- **Crucible passives.** The allocated passives of an item's crucible tree are
  written as the game writes them, in a section of their own at the end of the
  text, with only the item's note after it: each passive under a header that
  names its tier (*Allocated Crucible Passive Skill (Tier: 2)*), with its
  lines below it. Path of Building reads them from that header. A passive that
  supports the socketed gems with a support gem is written the same way.
  Nothing is written for a passive that is not allocated. Two things the game
  adds there are not written, because the API does not send them: the words
  *Unscalable Value* after such a support line, and the reminder text in
  brackets under some passives.
- **Flavour text** is not written.

The rest is written as the game writes it: a veiled mod; the item's
properties (a weapon's damage, critical strike chance and attacks per second,
armour, evasion and energy shield, quality), so that Awakened PoE Trade
searches by them; a flask's utility mod; an item's scourge mods, without
their reminder text; *Mirrored*, *Twice Corrupted*, *Scourged*, a foil's *Foil
Unique* line and the item's note. Path of Building reads a twice-corrupted
item as not corrupted, from the game's own copy too.
