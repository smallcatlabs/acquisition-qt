# Currency

Acquisition counts the currency items in your stashes and characters when it
loads your items at start-up, and again after each refresh that completes. A
session of Path of Exile 2 has no **Currency** menu.

## Currency overview

**Currency → List currency...** opens a table with one row per currency type
(nineteen types: the sixteen a price can be set in and the three retired ones,
all listed in [Pricing](pricing.md#currencies)) and these columns, from left
to right:

- **Name** and **Count**
- **Value in Chaos Orb** and **Amount a chaos Orb can buy**
- **Value in Divine Orb** and **Amount a Divine Orb can buy**

The *Amount … can buy* fields are ratios you enter yourself (for example, how
many Alteration Orbs one Chaos buys), up to 100000; Acquisition does not fetch
market rates. The *Value* columns are worked out from your count and that
ratio.

Totals at the bottom show **Total Chaos Orbs**, **Total Divine Orbs**, and
**Total Scrolls of Wisdom**. The last one adds up five items that are no row
of the table, each at a fixed worth in Scrolls of Wisdom: a Scroll of Wisdom
and a Portal Scroll as 1, an Armourer's Scrap as 2, an Orb of Transmutation
and a Blacksmith's Whetstone as 4.

The **show chaos ratio** and **show divine ratio** check boxes hide or reveal
that currency's two columns and its total. They are remembered between runs,
for every league alike, and both are ticked the first time you open a league.

The dialog stays open and updates as refreshes complete.

The ratios and the history are saved for the account in that league. A ratio
or a snapshot that cannot be saved is logged as a warning; the ratios are
saved again at the next edit and when Acquisition closes, and the snapshot at
the next refresh.

Before version 0.18.12 the second pair of columns was in Exalted Orbs. The
first time a league is opened with 0.18.12 or later, the ratios you entered
against the Exalted Orb are restated against the Divine Orb, using your own
figure for how many Divine Orbs an Exalted Orb buys. If that figure was 0,
the Divine ratios start at 1: check the column once after updating.

## Export

**Currency → Export to CSV...** writes a history file (default name
`acquisition_export_currency.csv` in your home directory) with a `Date` column,
a `Total value` column, and one column per currency type, so that the file can
be charted to see your wealth over time.

Each row is a snapshot of your counts. One is taken when the counts or the
values differ from the last snapshot, and you have some currency: at start-up,
after a completed refresh, and when Acquisition closes. `Date` is your local
time, as `2026-12-27 15:24`. `Total value` is in Divine Orbs; rows recorded
before version 0.18.12 are in Exalted Orbs.

If the history cannot be read, or the file cannot be written, nothing is
written and a message says why.
