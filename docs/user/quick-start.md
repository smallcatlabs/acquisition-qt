# Quick start

From the download to your first search in a few minutes. This page is for
Path of Exile 1; for Path of Exile 2 Acquisition shows your characters' items
only ([what it covers](getting-started.md#path-of-exile-2)).

## 1. Download and start

Take the newest version on the
[releases page](https://github.com/smallcatlabs/acquisition-qt/releases); its
files are under **Assets**.

- **Windows:** run `acquisition_setup_<version>.exe`. The installer is not
  signed yet, so Windows may say *Windows protected your PC*: choose **More
  info**, then **Run anyway**. Start Acquisition from the Start menu.
- **macOS** (Apple silicon): open `Acquisition_<version>_arm64.dmg`, drag
  Acquisition to *Applications* and open it there. macOS asks once whether to
  open an application that was downloaded from the Internet.
- **Linux:** make `acquisition-<version>-x86_64.AppImage` executable
  (`chmod +x`, or its properties in the file manager) and run it.

Acquisition reports its own crashes to the developer unless you switch that
off: the Windows installer has a box for it, and
[Crash reports](settings-and-troubleshooting.md#crash-reports) says how
elsewhere.

## 2. Sign in

![The login window before anyone has signed in](images/login-window.png)

1. Click **Authenticate**. Your browser opens a page of Path of Exile's own
   website, which asks whether Acquisition may read your account. Approve it.
   - Acquisition never sees your password: you type it, if at all, into Path
     of Exile's page.
   - What it may do is read your account name, your leagues, your stash tabs
     and your characters. It cannot change anything in the game.
2. Back in Acquisition the window now says *You are authenticated as* your
   account. Pick your **League**. The **Realm** is *pc* unless you play on a
   console.
3. Click **Login**.

You approve once: at later starts you only click **Login**.

## 3. Refresh

After the first login the window is empty, because nothing has been
downloaded yet, and the item list says so: *Nothing is downloaded yet. Choose
Tabs > Refresh all tabs to download your items.* Choose **Tabs → Refresh all
tabs**.

- Path of Exile limits how fast an application may ask for stash tabs, and
  Acquisition keeps to it. A large account takes some minutes.
- While it waits, the button at the bottom right reads *Rate limited for N
  seconds* in bold red. That is normal, and nothing is wrong.
- The status bar at the bottom left says what is being fetched, and ends with
  how many tabs arrived.

Acquisition keeps what it downloaded. At the next start your items are there
at once, as of the last refresh, and you refresh when you want them up to
date: all of them, or only the tabs you tick
([Refreshing](refreshing.md)).

## 4. Find an item

Your stash tabs and characters are now in the list, each as a closed row.

- **Type part of a name into *Name***, at the top left. The list shows the
  items that match, with their tabs opened.
- Or open a row with the arrow in front of it, or switch **View**, under the
  list, to *By Item* for one flat list.
- Click an item: the panel on the right shows it as the game does.

The form on the left has the filters of the official trade site, group by
group: [Searching](searching.md) says each. A search of the trade site can be
opened over your own items with **Import Trade Link**
([Trade site links](trade-links.md)).

## 5. Price an item (if you sell)

Select an item, or a stash tab for everything in it, and choose the kind of
price, the currency and the amount in the boxes under the list.
[Pricing](pricing.md) has the kinds of price, and [Forum shop](forum-shop.md)
how to list priced items for trade. A price you set in the game, in a tab's
name or an item's note, is read and shown as it is.

## Where next

- Something does not work: [Common problems](settings-and-troubleshooting.md#common-problems).
- What Acquisition sends, and to whom: the [privacy policy](../../PRIVACY.md).
- You want a script or an AI agent to look at your items:
  [Local control](local-control.md).
- You used Acquisition before: your data is backed up before a new version
  uses it ([Your data](your-data.md)).
