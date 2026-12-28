# Acquisition User Guide

Acquisition downloads your Path of Exile stash tabs and character inventories so
you can search them offline, price items, and publish those prices to forum shop
threads that the official trade site indexes. For Path of Exile 2 it shows
characters only: see [Path of Exile 2](getting-started.md#path-of-exile-2).

Acquisition is neither affiliated with nor endorsed by Grinding Gear Games.

## Pages

| Page | What it covers |
|---|---|
| [Quick start](quick-start.md) | From the download to your first search, one page |
| [Getting started](getting-started.md) | Installing, logging in with OAuth, choosing a realm and league, what works with Path of Exile 2, where your data lives, the command line |
| [Refreshing](refreshing.md) | Fetching your stash tabs and characters, by hand or on a timer; what the status bar says; rate limiting |
| [Searching](searching.md) | The window, search tabs, the search form and every filter, the item list and its columns, the item panel, **Copy for Path of Building** |
| [Stat filters and pseudomods](mods-and-pseudomods.md) | The Stat Filters: rows, groups, finding a stat, sources; and the summed "total" pseudomods |
| [Trade site links](trade-links.md) | Opening a search of the trade site over your own items, and copying a search of yours as a trade site link |
| [Legacy items](legacy-items.md) | The *Legacy* filter: the kinds of item the game no longer makes, and how each is recognised |
| [Pricing](pricing.md) | Setting a price, buyout types, tab prices, currencies, prices set in the game, recovering prices from old versions |
| [Forum shop](forum-shop.md) | Shop threads, POESESSID, publishing and automatic updates, what each update did, the template |
| [Currency](currency.md) | The currency overview dialog and CSV export |
| [Local control](local-control.md) | Letting a command line or an AI agent's client look at and drive the running window: `acquisition control`, `acquisition mcp` |
| [For AI agents](agents.md) | Written for the agent itself: how to behave with a user's Acquisition |
| [Your data](your-data.md) | What is in the data directory, backups, going back to an earlier version, data from older versions |
| [Settings and troubleshooting](settings-and-troubleshooting.md) | The Settings menu, the status bar, logging, updates, crash reports, login problems, common problems |

## Sixty-second overview

[Quick start](quick-start.md) has these steps in full, from the download on.

1. Launch Acquisition and click **Authenticate**. Your browser opens Path of
   Exile's own page, where you approve Acquisition; it never sees your
   password. Pick a realm and league, then click **Login**.
2. Acquisition shows what it stored in the last session. Choose
   **Tabs → Refresh all tabs** to download your stash tabs and characters;
   after a first login the window is empty until you do.
3. Use the search form at the left of the window to filter items. Each search
   lives in its own tab; click **+** to open another.
4. Select an item or a stash tab and set a price in the boxes under the item
   list.
5. Optional, to advertise those prices on the forum: set a forum shop thread
   and a POESESSID under the **Shop** menu, then choose **Update forum
   shop(s)**.

## New in 0.20

This guide describes version 0.20, its betas included, and marks what it adds
over 0.19 as *New in 0.20*:

- A search form laid out like the trade site's, with groups that open, close
  and switch off, and [Stat Filters](mods-and-pseudomods.md) with And, Not,
  If, Count and Weighted Sum v2 groups: [Searching](searching.md).
- [Trade site links](trade-links.md): **Import Trade Link** and **Export Trade
  Link**.
- The [*Legacy* filter](legacy-items.md), and the tooltip's lines that say
  why an item is a legacy item.
- Search tabs that are
  [there again after a restart](searching.md#your-searches-after-a-restart).
- [Local control](local-control.md): `acquisition control` and
  `acquisition mcp`, from 0.20.0-beta.3 on.

Before you move to 0.20, a beta included, on the data you use, read
[Going back to an earlier version](your-data.md#going-back-to-an-earlier-version):
0.19 cannot open an account's data once 0.20 has.

## Getting help

- If Acquisition does something wrong,
  [report a bug](https://github.com/smallcatlabs/acquisition-qt/issues/new/choose):
  the form asks for your version, your system and your `log.txt`.
  [Common problems](settings-and-troubleshooting.md#common-problems) may
  already have the answer.
- Ideas and questions are welcome in
  [Discussions](https://github.com/smallcatlabs/acquisition-qt/discussions).
- Discord: `gerwaric`

## A note on this guide

Menu and dialog names are quoted exactly as they appear in the application,
with **→** between a menu and its entry. If something here disagrees with the
program, the program wins — please open an issue so the page can be
corrected.
