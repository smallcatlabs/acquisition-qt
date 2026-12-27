# Pricing

Acquisition calls a price a **buyout**. Buyouts are stored in your data directory,
never in the game, and are what the [forum shop](forum-shop.md) publishes.
Acquisition also reads the prices you set in the game, on an item's note or in
a stash tab's name, and shows them beside its own: see
[Prices set in the game](#prices-set-in-the-game).

A session of Path of Exile 2 has no prices: the controls described here are
not shown (see [Path of Exile 2](getting-started.md#path-of-exile-2)).

## Setting a price

Select an item, or a whole stash tab or character, in the
[item list](searching.md#the-item-list), and use the three controls under the
list, from left to right:

1. Choose the **type** of price, *Buyout* or *Fixed price* (see
   [Buyout types](#buyout-types)).
2. Choose the **currency**.
3. Type the **value** and press Enter.

For a row that has no price yet, the currency and the value cannot be used
until you have chosen *Buyout* or *Fixed price*. The *Price* and *Last Update*
columns of the list show the result. To take a price away again, choose
*[Inherit]*: the item then shows its tab's price, if the tab has one, and a
tab or character has none.

The rest of this section says exactly what the controls show and when a price
is saved, which matters once you price several rows at once.

### The controls

Folders cannot be priced: with a folder selected the controls are disabled.
Price the tabs inside it instead. The same holds for the *All Items* row at the top of the
*By Item* view, which is not a tab. With nothing priceable selected (nothing,
or only folders and that row) the controls are disabled; if a refresh removes
the item you had selected, they are cleared and disabled until a row is
selected again.

The three controls have no captions. The first two are buttons that read
what the selected rows have, and the third is a box:

1. **Buyout type**: *[Ignore]*, *Buyout*, *Fixed price*, *No price* or
   *[Inherit]*
2. **Currency**
3. **Value**

With several rows selected, each control shows what the rows have in common.
Where they differ it reads *(mixed)*, in grey in the value box, and shows no
row's value: two buyouts of 5 and 12 chaos show *Buyout*, *Chaos Orb* and
*(mixed)*. A row with no price counts as differing from a row that has one.
For rows that all have no price, the currency keeps the one it last showed,
and a price you enter for them is in it. It is not something you chose, so
it never replaces a currency a row has.

The buyout type and the currency are each a button that shows what the rows
have and opens a menu of the choices. The menu marks the entry the button
shows, and none where the rows differ. Click the button, or with it focused
press the Up or Down arrow key, Space or Enter: the menu opens, and nothing
changes yet. Choosing an entry in the open menu applies it at once: click
it, or move to it with the arrow keys and press Enter (or whatever key
chooses an entry of a menu on your system; on some that is Space as well).
Escape, or a click anywhere else, closes the menu and changes nothing. A
type or a currency changes only when you choose an entry in the open menu;
the closed button changes nothing, whatever you type on it and however you
turn the mouse wheel over it.

The currency menu lists the currencies a price can be set in (see
[Currencies](#currencies)), and has no blank entry for no currency. Where
there is no currency to show, the button reads nothing. A price loses its
currency only together with its amount, when you choose *No price*,
*[Ignore]* or *[Inherit]* (see [Buyout types](#buyout-types)).

### What a choice changes

A choice of buyout type or currency applies at once, to every selected row,
together with anything else you have entered and not yet saved. Only what
you entered is changed; each row keeps the rest of its own price. With a
buyout of 150 chaos and a fixed price of 12 alchemy selected, choosing
*Divine Orb* gives a buyout of 150 divine and a fixed price of 12 divine. An
item that shows its tab's price keeps the tab's type, currency and amount
for whatever you did not enter, and has a price of its own from then on.
When a price needs a value and the rows have none, a choice waits for you
to type one (a refresh does not undo it).

### When a typed value is saved

A value you type is saved, to the rows that were selected when you began
typing it and to no others, when you:

- press Enter;
- choose a buyout type or currency (the price is saved once, with your choice);
- select other rows, by any means: clicking a row, switching to another search
  (coming back shows the rows you left selected, with the saved price) or
  opening a new one, closing the search, or a switch between *By Tab* and
  *By Item* or a search change that changes which rows are selected;
- close Acquisition, update the forum shops by hand
  (**Shop → Update forum shop(s)**), or copy the shop to the clipboard
  (**Shop → Copy shop data to clipboard**).

After it is saved, the controls show what the rows now have. With the *Priced* filter on,
the search is filtered again when a price is saved: a row whose price you
cleared leaves the list, and the controls then show the rows still selected (see
[Filters](searching.md#filters)).

When a click on another row is what saves the price, the rows stay where
they are for as long as you hold the mouse button. The price shows at once,
in the row it was typed for. Only when you release the button is the list
sorted again (if it is sorted by *Price* or *Last Update*) and filtered
again (with the *Priced* filter on). So the row you clicked stays under the
pointer while the button is down, and a small movement of the mouse during
the click selects no other row. Right after you let go, the rows settle:
the row you priced goes to its new place, and the row you clicked stays
selected, wherever in the list it now is.

Nothing else saves it: moving between the three controls, a message window
appearing, or a refresh, a switch between *By Tab* and *By Item* or a search
change that keeps the same rows selected leaves it in the box.
So you can select several priced rows, type one value and press Enter to give
them all that amount, each in its own type and currency. A refresh that
changes which rows are selected (one of them was sold, say)
saves the value as typed so far, to the rows it was typed for; rows that are
no longer there are skipped, and the status line says how many.
The *Price* and *Last Update* columns in the item table show the result.

### What counts as a value

The value must be a number greater than zero. Use a point or a comma as the
decimal separator (`2.5` or `2,5`). Text that is not such a number, for example
`79/20`, `abc` or `0`, is shown in red and is not saved: the rows keep their
previous price, and the status line says the text is not a price. The same
goes for Enter on an empty box and for a price with no currency chosen. What
you entered stays in the box to be corrected, also after closing the window
is cancelled or the shop is updated or copied; only when other rows are
selected instead is it dropped. A comma followed by exactly three
digits, such as `1,000`, is not saved either, because it could mean one
thousand or one; type `1000` or `1.0` instead.

### Rows a price is not saved to

A row that lacks part of a price you did not enter is left as it was, and
the others are saved: a value alone cannot price a row that has no type and
no currency. The status line says how many rows were left, and the log file
has a warning. What you entered stays in the controls and is applied again,
whole, when you choose a type or a currency or press Enter. To price rows
with and without a price in one go, enter all three: once every row has
taken what you entered, nothing is waiting any more. If you select other
rows first, what stayed in the controls is dropped; it has been applied,
and is not applied a second time.

Rows [priced in the game](#prices-set-in-the-game) keep their price when you price a selection
that includes them; the status line says so. The controls show the selected
rows that can be priced in Acquisition, and one such row is enough to use
them. Only when every selected row is priced in the game, or cannot be
priced at all, are the controls disabled; they then show what those rows
have.

## Buyout types

| Type | Forum tag | Meaning |
|---|---|---|
| Buyout | `~b/o` | Asking price; buyers may still offer less |
| Fixed price | `~price` | Non-negotiable price |
| No price | — | Listed in the shop with no price |
| [Ignore] | — | Excluded from the shop entirely |
| [Inherit] | — | No price of its own: an item shows its tab's price, and a tab or character has none. It is what every row starts with, and choosing it removes a price |

*No price*, *[Ignore]* and *[Inherit]* are a type and nothing else. Choosing
one for a row that had an amount and a currency drops both: they are not
stored, the *Price* column sorts the row with the rows that have no currency,
and choosing *Buyout* or *Fixed price* for the row later does not bring the
old amount back. (Earlier versions stored the amount and currency of a *No
price* or *[Ignore]* row, out of sight. Such a row is read as before, and
keeps them, unseen, until you edit it.)

Earlier versions also offered *Current Offer* (`~c/o`), the best offer received
so far. It is retired and can no longer be chosen. A price you set with it is
kept, and is posted with `~c/o` as before. The trade site probably shows no
price for such an item, though people who read your forum thread still see the
offer; choose *Buyout* or *Fixed price* to have a price shown there. The price
editor shows it as *Current Offer*, with its amount and currency greyed out: to
change the price, choose one of those two types, which keeps the amount and
currency and lets you edit them. When Acquisition loads your prices it writes
one line to the log saying how many such prices there are.

## Tab prices and inheritance

Pricing a stash tab or character prices every item in it that is still on
*[Inherit]*. Setting an item's own buyout overrides the tab's for that item;
setting it back to *[Inherit]* restores the tab price. Only the tab's price
is stored: an item on *[Inherit]* shows the tab's price, in grey, for as long
as the tab has one, and its *Last Update* is when the tab's price was set.

## Currencies

You can set a price in these currencies. The *Tag* is the word Acquisition
shows in the Price column and posts to the forum shop; a price note may also
name the currency by any of the *Note words*, in any case.

| Currency | Tag | Note words |
|---|---|---|
| Orb of Alteration | `alt` | alt, alts, alteration, alterations |
| Orb of Fusing | `fuse` | fusing, fuse, fuses, fusings |
| Orb of Alchemy | `alch` | alch, alchs, alchemy |
| Chaos Orb | `chaos` | chaos |
| Gemcutter's Prism | `gcp` | gcp, gcps, gemcutter, gemcutters |
| Exalted Orb | `exa` | exalted, exa, exal |
| Chromatic Orb | `chrom` | chrome, chrom, chromes, chromatic, chromatics |
| Jeweller's Orb | `jewellers` | jewellers, jew, jewel, jewels, jeweler, jewelers |
| Orb of Chance | `chance` | chance |
| Orb of Scouring | `scour` | scour, scours, scouring |
| Blessed Orb | `blessed` | blessed |
| Orb of Regret | `regret` | regret, regrets |
| Regal Orb | `regal` | regal, regals |
| Divine Orb | `divine` | divine, divines |
| Vaal Orb | `vaal` | vaal |
| Mirror of Kalandra | `mirror` | mirror, mir |

Earlier versions also offered three currencies that are no longer in the
game. They are retired and can no longer be chosen:

| Currency | Tag | Note words |
|---|---|---|
| Cartographer's Chisel | `chisel` | chisel, chisels, cartographer, cartographers |
| Perandus Coin | `coin` | coin, coins, perandus, p, shekel |
| Silver Coin | `silver` | silver |

A price you set in one of them is kept, and is posted as before. The price
editor shows it with the currency's name and its amount greyed out: to change
the price, choose another currency, which keeps the type and amount and lets
you edit the amount. Choosing *Buyout* or *Fixed price* for it changes
nothing until you have chosen a currency. When Acquisition loads your prices
it writes one line to the log saying how many such prices there are, and in
which of the three. A note written in the game that names one of them is
still read.

Notes written in the game may also name the currencies below; Acquisition
reads such a price, but you cannot choose these currencies for a price of
your own, because the forum shop is not known to read their words.

| Currency | Note word |
|---|---|
| Orb of Annulment | annul |
| Orb of Augmentation | aug |
| Orb of Transmutation | transmute |
| Scroll of Wisdom | wisdom |
| Portal Scroll | portal |
| Armourer's Scrap | scrap |
| Blacksmith's Whetstone | whetstone |
| Glassblower's Bauble | bauble |
| Offering to the Goddess | offer |
| Dedication to the Goddess | offer-dedication |
| Gift to the Goddess | offer-gift |
| Tribute to the Goddess | offer-tribute |
| Lesser Eldritch Ember | lesser-ember |
| Greater Eldritch Ember | greater-ember |
| Grand Eldritch Ember | grand-ember |
| Exceptional Eldritch Ember | excep-ember |
| Lesser Eldritch Ichor | lesser-echor |
| Greater Eldritch Ichor | greater-echor |
| Grand Eldritch Ichor | grand-echor |
| Exceptional Eldritch Ichor | excep-echor |
| Facetor's Lens | facetors |
| Engineer's Orb | engineers |
| Infused Engineer's Orb | infused-engineers-orb |

A note word followed by a hyphen and more text, such as `chaos-each`, is read
as the word before the hyphen.

The *Price* column sorts by currency first, most valuable first:

1. Mirror of Kalandra, Divine Orb, Exceptional Eldritch Ichor, Exceptional
   Eldritch Ember, Grand Eldritch Ember, Orb of Annulment, Grand Eldritch
   Ichor, Gemcutter's Prism, Chromatic Orb, Greater Eldritch Ember, Exalted
   Orb, Chaos Orb, Orb of Regret, Glassblower's Bauble, Orb of Scouring, Orb
   of Chance, Vaal Orb, Greater Eldritch Ichor, Lesser Eldritch Ember, Orb of
   Augmentation, Regal Orb, Lesser Eldritch Ichor, Orb of Alteration,
   Armourer's Scrap, Orb of Fusing, Blacksmith's Whetstone, Orb of Alchemy,
   Blessed Orb, Portal Scroll, Orb of Transmutation, Scroll of Wisdom,
   Jeweller's Orb.
2. The four Goddess offerings, which have no market value of their own:
   Tribute, Gift, Dedication, then Offering.
3. The ones that are no longer in the game or can no longer be used for a
   price: Infused Engineer's Orb, Engineer's Orb, Facetor's Lens, Silver
   Coin, Perandus Coin and Cartographer's Chisel.

The order is fixed in the application. It follows the values in the challenge
league on November 27, 2026, and is only approximate: values move over time
and differ between leagues.

A price in a currency this version does not know (stored by a newer
version, say) is shown but not posted to the forum shop.

## Prices set in the game

If a stash tab's name, or an item's note, contains a trade-site price string such
as `~b/o 5 chaos` or `~price 1 divine`, naming the currency by one of its note
words (see [Currencies](#currencies)), Acquisition reads it as the price of
the tab or the item and shows it in the *Price* column. `~gb/o` is read as
`~b/o`.

A price set in the game is **locked**: you cannot change it in Acquisition,
and it is never posted to the forum shop. Edit the tab name or item note in
the game instead. With only such rows selected, a tab priced by its name or
an item priced by its note, the buyout controls are disabled.

Acquisition reads these prices from the game on every refresh and does not
store them, so they have no *Last Update*.

### Which price is in force

An item can have a price from four places. The first of these that it has is
its price:

1. the item's note, written in the game;
2. the price you set on the item in Acquisition;
3. the name of its stash tab, written in the game;
4. the price you set on its tab or character in Acquisition.

So an item's note wins over the item's price set in Acquisition and over its
tab's price. A tab's name prices only the items in it that have no price of
their own: an item you priced in Acquisition keeps that price, which you can
still change and which the forum shop posts (the trade site lists the forum's
price for it). An item that shows its tab's price from the name can be given a
price of its own in Acquisition at any time.

A price you set in Acquisition is kept underneath: when the note or the priced
tab name is removed in the game, your price shows again.

### Tabs that are always refreshed

A tab with a price of its own, set in the game or in Acquisition, is always
refreshed regardless of its check box, so its prices stay current; this holds
even while the tab is empty or not yet fetched, and for remove-only tabs, whose
items the forum shop lists. A tab is also always refreshed while it holds an
item with a price of its own. Such a tab shows a partly filled
[check box](searching.md#refresh-check-boxes) that cannot be cleared.

### Ratios

The price may be a ratio, as the trade site's bulk exchange writes it:
`~price 22/10 chaos` asks 22 Chaos Orbs for 10 of the item, and
`~b/o 5000/2 chaos` 5000 for 2. A ratio is read like any other price set in
the game, and is shown as written (`price 22/10 chaos`); the *Price* column
sorts it by what one item costs (2.2 chaos here). A ratio cannot be typed as a
price in Acquisition.

A ratio prices only an item that stacks, such as currency: for any other item
the trade site lists nothing, and Acquisition reads the ratio as no price.
Such an item keeps the price you set in Acquisition, and in a tab named with a
ratio it is not priced by the name.

A tab named with a ratio is locked like any tab priced by its name: you cannot
set its price in Acquisition while it has that name. The name prices only the
items in the tab that stack. To price the others, set the tab's price in
Acquisition before you name the tab in the game (that price is kept under the
name, and is the price of the items the name does not price), or price those
items one by one.

### Do not index

An item you set to *Do not index* in the game carries the note `~skip`.
Acquisition shows it as `[ignore]`, locked like a price set in the game, and
the forum shop leaves it out, also when you priced the item or its tab in
Acquisition. Clear the setting in the game and refresh the tab, and your price
applies again. A tab that holds such an item with a price underneath is always
refreshed, so the next refresh of the checked tabs brings the item back. The
*Priced* filter finds these items, as it finds those you set to *[Ignore]*. A
tab whose name is `~skip` is not read this way.

### Texts that are not read as prices

Two texts are not read as prices set in the game: one tagged `~c/o`, which the
trade site ignores, and one whose amount is zero. The item or tab is then
priced as if the text were not there, and each time Acquisition reads the text
it writes an error to the log naming it, so you can find and correct it in
the game.

## Items that cannot be priced

The items on a character's guardian and the parts attached to its Wickerman
show under the character, their names ending in *(Guardian)* or
*(Wickerman)* (see [The item list](searching.md#the-item-list)), but they cannot be
listed for sale where they are: a guardian's gear cannot be taken off it, and
a Wickerman part has to be taken off before it can be listed. Such an item
has no price at all, whatever its note, a price you set on it or its
character's price says, and it is never posted to the forum shop. With only
such items selected, the buyout controls are disabled; selected with rows
that can be priced, such an item is left alone by a price set for the
selection, and the status line says so. A price you
set on an item before it went onto the guardian or the Wickerman is kept: take
the item off and, once its new place is refreshed, the price shows again.
The forum shop waits a little longer: while the character's last refresh
still has the item on the guardian or the Wickerman, no copy of it is posted,
even one priced in a stash tab. Refresh the character to post it (characters
are refreshed with **Refresh checked tabs** unless you uncheck them).

## Items you moved in the game

An item you moved to another tab in the game is listed once, in the tab it
went to, as soon as that tab has been refreshed: it leaves the tab it was in
at the same moment, whether or not that tab is refreshed too. The same goes
for a character, and for the sub-tabs of a map or unique tab. It is the same
item, and keeps the price you set. When a refresh finds that the item has
left the tab of the row you were typing for, that row is no longer there,
and the item is a row of the tab it went to: nothing is saved, and the
status line and the log file say so.

In one case an item can still be listed in two places for a while: the tab
or character it was in has been deleted in the game, and the refresh that
found the item elsewhere is still running, or failed. It is one item with
one price, shown in two rows, and while there are two, the
[forum shop](forum-shop.md) lists neither. Select one of the two rows and it
is priced as any other row. What you type with one row selected is saved to
that row when you click the other, as it is when you click any other row; it
is not carried over. If you select both rows, neither is changed, whatever you
enter: the status line and the log file say how many rows are copies of one
item, and nothing stays in the controls. The other rows you selected are
saved as usual. When a refresh completes, one row remains.

## Known limitations of the selection

The selection and the price controls have these known limitations. None of
them saves a price to an item that is not selected. Before you price several
rows at once, check which rows are selected and what the controls show.

- **A double-click right after typing a price.** In a list sorted by *Price*
  or *Last Update*, or with the *Priced* filter on, the first click saves the
  price and the rows settle when you release the button (see
  [Setting a price](#setting-a-price)). The second click then goes to the row
  that is under the pointer by then, which can be another row, and selects
  it.
- **A refresh can move rows while the mouse button is down.** A price you
  save moves no row while you hold the button, but a refresh is not held
  back: when it replaces the rows of a tab, they can move under the pointer.
  If the pointer then moves before you release the button, the selection is
  dragged from where you pressed over the rows that are there now, and other
  items end up selected.
- **A refresh in the middle of a Shift or Ctrl selection.** If a refresh
  replaces rows you have selected while you are extending the selection
  (Shift+click, Shift with the arrow keys, or dragging with Ctrl held), the
  rest of that selection does not go as it would have: rows you then move
  back over stay selected, and the next Shift+click or Shift+arrow can
  unselect the rows the refresh selected again.
- **The item panel and the price controls can show different rows.** Ctrl+click
  the row you are on to unselect it while other rows stay selected: the item
  panel goes on showing that row, and the price controls show what the rows
  still selected have, and nothing of that row (folders and the *All Items*
  row are passed over). A price you set goes to the selected rows only.
- **A change to the search selects the row you are on again.** If you
  unselected the row you are on, a change to the search, or a switch between
  *By Tab* and *By Item*, that still shows it selects it again and lets the
  other selected rows go. The price controls then show its price.
- **A click on empty space does not let go of an item during a refresh.** If
  the item you are on leaves the list during a refresh and comes back before
  the refresh ends (it moved to another tab, say), it is the row you are on
  again, and selected if it was. Clicking the empty space below the rows,
  while the list already has the keyboard focus, does not stop this;
  selecting another row does.
- **Items that move during a refresh.** A selected item that a refresh moves
  to another tab is no longer selected, and nor may one moved between the
  sub-tabs of a map or unique tab; only the row you are on follows its item
  (see [Selection](searching.md#selection)).
- **An item the game sends without an id** can lose its selection when a
  refresh replaces its tab, when a refresh ends, or when you come back to a
  search that a refresh changed while you were away. Unless it is socketed
  in another item, the log names it, as an error, when Acquisition starts and
  each time a refresh fetches its tab or character.
- **An item in two tabs at once.** An item you moved in the game is listed
  once, where the last refresh found it. It can be listed in its new tab and
  in its old one only while the old tab or character has been deleted in the
  game and no refresh has completed since
  (see [Items you moved in the game](#items-you-moved-in-the-game)). The two rows are then one item:
  a price you set in Acquisition with one of them selected is stored once,
  for both, though each row still shows its own note's price first. With
  both selected, a price you enter changes neither, and the status line says
  so. If it is the row you are on, a refresh can leave both rows selected,
  with the row you are on moved to the other copy, and a change to the
  search can also move the row you are on to the other copy. Click one of
  the two rows to price it, or refresh again.

## When prices cannot be saved

If the account's database cannot be used at all (a newer version of
Acquisition last wrote it, or it cannot be opened, read, updated or written),
the login is refused and says why; see
[Login problems](settings-and-troubleshooting.md#login-problems).

If the database opens but the prices in it cannot be read when you log in, a
warning says that prices cannot be saved in this session and
gives the location of the log file, which says why. Prices may still be shown,
but for the rest of that session they are read-only: an edit is not saved, and
the status line says *Price not saved for N row(s): prices cannot be saved in
this session.* Refreshes leave the stored prices alone,
the legacy import refuses to start, and the [forum shop](forum-shop.md) is not
updated. Check the log, fix the cause, and restart.

If the database rejects a single edit at another time, the status line says
*Price not saved for N row(s). Check the log file for details.* and the log
file records the error. The notice goes away after ten seconds, or as soon as
an edit is saved.

## Recovering prices from old versions

Before version 0.16, Acquisition stored buyouts in a different database. Two
items under the **Buyouts** menu bring them forward:

- **Recover legacy buyouts…** — choose a pre-0.16 data file. Acquisition matches
  the old buyouts against the current stashes and characters and shows how many
  it matched, how many are ambiguous, and how many are orphaned. You can
  **Import now**, or **Save plan for review…** to get a copy of the plan, an
  editable `.xlsx` workbook. The plan is also written to the data directory,
  as `buyout-import-<time>.xlsx`, and the dialog says where.
- **Import buyout plan…** — apply a saved (and optionally edited) plan. Each row
  has an *action* of `import` or `skip`.

Nothing is written before you confirm (*Import buyouts into the current
account?*), and a box then says how many prices were imported, were already
present, were protected, were skipped or failed. A plan with a row that cannot
be read is refused whole: *Plan validation failed; no changes were applied*.

If the current prices cannot be read, planning stops with an error rather than
treating every target as unpriced. The same is true of the current stash tabs
and characters: if they cannot be read, planning stops rather than matching the
old buyouts against an account with none.

An old price that came from an item's note or a tab's name is not imported:
its plan row is set to `skip` with the reason `game`, and it stays skipped
even if you change it to `import`. Acquisition reads that price from the game
again at the next refresh.

Run a full refresh of stashes and characters first so the matcher has current
data.

A price you set yourself is not overwritten unless you ask for it. Where a
target already has one, its plan row is set to `skip` with the reason
`existing-manual`; change the row's action to `import` to replace that price
with the old one. A price you set after the plan was made is kept in any
case.
