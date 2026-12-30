# Trade site links

*New in 0.20.*

A search on the Path of Exile trade site and a search in Acquisition ask the
same kind of question, and Acquisition reads and writes the site's links. You
can open a search of the site over your own items, and copy a search of yours
as a link to run on the site. Nothing is sent to the trade site or asked of
it either way: a link holds its search, and Acquisition only reads or writes
that text.

Both work once the game data has loaded, which takes a moment after login;
before that a message says *The game data has not loaded yet. Try again in a
moment.*

## Opening a trade site link

The address of a search on the Path of Exile trade site holds the search
itself. Copy it from the browser, press **Import Trade Link** under the
[search form](searching.md#the-search-form) and paste it: Acquisition opens
the search in a new search tab and runs it over your own items. The search you
were looking at stays as it is.

The link looks like `https://www.pathofexile.com/trade/search/Standard/H4sI…`.
The live view of a search (`/live` at the end) and the last part alone work
too. A link that cannot be opened is refused with a message, and no search
tab is added:

| Message | Meaning |
|---|---|
| *This is not a search link of the Path of Exile trade site.* | The text is not such a link |
| *This link does not hold its search. The site's older, short links are only a name the site knew the search by.* | The link is an older one that ends in a short id of about ten letters. Open it in the browser, search again there, and copy the link the site then shows |
| *The search in this link could not be read.* | The link is cut short or damaged; copy it again from the browser |
| *The search in this link has more than 100 stats.* | Acquisition opens at most 100 stat rows |

A link of the Path of Exile 2 trade site is refused too: the search form is
that of the Path of Exile 1 site.

What comes across:

- Every filter that is in the [table of filters](searching.md#filters) under the site's name,
  with its numbers or its *Yes* or *No*. A group of filters that is switched
  off on the site is switched off here, with its values.
- The item category, when it is made of whole types: one (*Ring* is *Rings*) or
  a [set of them](searching.md#sets-of-types) (*Any Weapon*, *Flask*, *Map*). *Base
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
- The item's name, its type and the words typed in the site's search box,
  one after the other, as the *Name*.

If some of the link does not come across, a message that begins *Some of the
link is left out of the new search, or is read differently:* lists it. It is
what Acquisition has no counterpart for:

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
  and a unique's variant;
- anything in the search that Acquisition does not read at all, said as
  *Nothing here reads "…" of the link's search.* The site writes no such
  thing today, so this is a search somebody wrote by hand, or a later
  version of the site.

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
The status bar says for ten seconds that the link is on the clipboard: *The
trade link for Standard is on the clipboard.*

The link holds what [comes across](#opening-a-trade-site-link) the other way:
the filters that have the site's name, with their values, and the stat groups.
What is switched off here is switched off there. The *Name* becomes the words in
the site's search box. The link asks for listings of any kind; to see only
*Instant Buyout*, choose it on the site.

If something of the search is not in the link, or means something else on the
site, a message lists it under *Some of the search is left out of it, or is
read differently there:*. The link is on the clipboard all the same, with the
rest. The message names:

- a filter that is only here, such as *Tab*, *Priced* or *Influenced*, and
  [*Legacy*](legacy-items.md#in-a-trade-site-link) with any choice but
  *Crucible* and *Scourged*. One whose group is switched off is left out
  without a word, since it asks nothing here either;
- a *Type* the site has no category of its own for: words you typed that are
  no entry of the list, and entries such as *Maps*, *Life Flasks* and
  *Stackable Currency*, which the site has only as part of a wider category.
  Choose the [set](searching.md#sets-of-types) instead (*Any Map*, *Any
  Flask*, *Any Currency*) to have it in the link;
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

## From a script or an AI agent

[Local control](local-control.md) reads and writes the same links: its tool
`items` takes a trade link as a search and answers your items that match, and
`searches` gives each search tab's link where its argument `detail` asks for
it. What does not come across is in the answer, where the window shows a
message. A search with something in it that
Acquisition does not read at all is refused there, where the window opens the
rest of it.
