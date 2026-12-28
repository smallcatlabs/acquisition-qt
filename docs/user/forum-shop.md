# Forum shop

The official trade site indexes the *Trading* forums, so a forum thread that
lists your priced items makes them searchable there — including items in
remove-only tabs and character inventories, which the site does not index from
your stash directly. Acquisition writes and updates those threads for you.

Only prices you set in Acquisition are posted. A price you
[set in the game](pricing.md#prices-set-in-the-game), on an item's note or in
a tab's name, never is. A session of Path of Exile 2 has no forum shop and no
**Shop** menu (see [Path of Exile 2](getting-started.md#path-of-exile-2)).

## One-time setup

1. Create one or more threads in the appropriate Trading forum on
   pathofexile.com. Note the number in each thread's URL.
2. **Shop → Forum shop thread...** — enter the thread number. Enter several,
   separated by commas, if you have more items than fit in one post; Acquisition
   spreads the items across them in order. The menu item shows the configured
   numbers, e.g. *Forum shop thread... [1234567]*. List each thread once:
   a list that names a thread twice is refused with a message, and the
   threads stay as they were.
3. **Shop → Update shop POESESSID** — paste your `POESESSID` cookie from
   pathofexile.com. OAuth cannot edit forum posts, so this cookie is required.
   The same dialog is under **Settings → POESESSID → Show or edit the session
   cookie**. An empty entry clears the cookie. If the site rejects the cookie,
   Acquisition warns you, clears it, and turns **Automatically update shop**
   off. Entering a new cookie does not turn it on again: tick the entry
   yourself.

The threads and the template (**Shop → Edit Shop Template**) are saved as soon
as you set them, with the other settings Acquisition keeps for the account in
that league. If one cannot be saved, a message says so and the shop keeps the
threads or template it had: nothing is posted to a thread that would be
forgotten at the next start. If those settings cannot be read when you log in,
the login is refused (see
[Login problems](settings-and-troubleshooting.md#login-problems)).

The POESESSID and **Automatically update shop** are not kept for a league:
they are one setting each, for every account and league you use with the
same data directory.

Changing the threads makes the next update post, even if no price changed.
Confirming an empty box clears them. The threads cannot be changed while an
update is running: the change is dropped, with a line in the log.

## Publishing

- **Shop → Update forum shop(s)** rewrites every configured thread with the
  current buyouts. Within a post, items with the same price are listed together
  in one `[spoiler]` titled with that price, and each post wraps its part of the list
  in a `[spoiler]` placed where `[items]` appears in the template. If an
  update is still running, you are told to try again when it has finished.
  A post holds 50,000 characters, and the list goes on in the next thread
  where one is full. A thread the list does not reach is posted with the one
  word `Empty`, and so is every thread when nothing is priced.
- **Shop → Automatically update shop** (checkable) republishes after every
  refresh that downloads everything it asked for, but only if something
  changed since the last post. That holds for every such refresh, whoever
  started it: you, the timer of **Auto refresh checked tabs**, or a script or
  an AI agent through [local control](local-control.md). A refresh that failed, or that could not
  download one of its tabs or characters, posts nothing. If no thread or
  no POESESSID is set, a warning says so once per session rather than after
  every refresh; updating by hand tells you each time.
- **Shop → Copy shop data to clipboard** builds the forum markup from the
  current prices and copies it without posting, for pasting by hand. It needs
  no thread, but it does need the POESESSID: a stash item's link carries its
  tab's number, which pathofexile.com gives only to a POESESSID. Without one
  nothing is copied and you are told why; nor is anything copied when your
  prices could not be loaded, or when nothing is priced (*Shop not copied:
  nothing is priced*). Every page is copied, separated by a
  `-------- next page --------` line, and the status bar says how many pages
  were copied. An item whose tab is not in pathofexile.com's list of your tabs
  cannot be linked: it is left out of the copy, as it is of a post, and the
  status bar says how many items were left out. Copying never changes what was last posted, so the next update
  still posts if the shop changed.

Items priced *[Ignore]* are omitted; *No price* items appear without a tag.
Items you set to *Do not index* in the game are omitted too, whatever their
price in Acquisition. The update's record, and the status bar after a copy,
count those that have a price (see
[Prices set in the game](pricing.md#prices-set-in-the-game)).
Which tag each buyout type produces is listed in
[Buyout types](pricing.md#buyout-types). The groups of one price are in the
order of their type (*Buyout*, *Fixed price*, *Current Offer*, *No price*),
then of their currency, roughly as [Currencies](pricing.md#currencies) lists
them, then of their amount.

### When a post is stopped or limited

These situations stop or limit a post, and Acquisition tells you about each:

- **More items than the threads hold.** The pages that fit are posted and the
  rest are not. A warning says how many more threads to add under
  **Shop → Forum shop thread...**. It appears each time you update by hand, and
  once per session when the shop updates automatically.
- **An item's tab is not in pathofexile.com's list of your tabs.** A stash
  item is linked by its tab's number in that list, which is read at each
  update; an item whose tab it does not have cannot be linked, and is left
  out of the post. A warning says how many items were left out, the log names
  them, and the update's record counts them. It appears each time you update
  by hand, and once per session when the shop updates automatically.
- **An item is in two tabs.** An item you moved in the game is listed once,
  where the last refresh found it (see
  [Items you moved in the game](pricing.md#items-you-moved-in-the-game)). In one case it can still be
  in two places: the tab or character it was in has been deleted in the game,
  and no refresh has completed since. A link to the old place would be refused
  by the forum, so the item is left out of the post, and of a copy to the
  clipboard, until only one place is left. A warning in the log names the item
  and both tabs or characters, a tab by its number and name as the item list
  shows them, and the update's record counts such items. Refresh the tab the
  item is in now and update again. The log has the warning each time you
  update or copy by hand; automatic updates do not repeat it while nothing
  about it changes.
- **A thread is listed twice.** Each thread holds a page of the shop, so a
  thread listed twice would be posted and then overwritten. If the saved
  threads name one twice (an earlier version allowed it), nothing is posted
  until you list each thread once under **Shop → Forum shop thread...**. The
  warning appears each time you update by hand, and once per session when
  the shop updates automatically.
- **Your prices could not be loaded.** If Acquisition could not read your
  prices when you logged in, it posts nothing and leaves your threads as they are,
  so a problem on your computer cannot blank your shop. Check the log, fix
  the cause, and restart.
- **The site or the forum does not take the update.** The status bar says
  "Forum shop not updated" and why: the site did not answer, a thread could
  not be opened for editing, or the forum did not save the post. When the
  forum gives a reason, the message repeats it in the forum's own words. Two
  you may see:
  - *"Failed to find item. Did you specify the correct location and x y?"*
    An item is not where the shop says it is: your stash has probably
    changed in the game since the last refresh. Refresh your tabs and update
    again. For an item you moved, refreshing the tab it went to is enough:
    the shop lists an item once, where the last refresh found it, and no
    longer also at the place it left. For an item from a sub-tab of a map or
    unique tab, turn on **Get map stashes** or **Get unique stashes** before
    you refresh.
  - *"Permission Denied: You don't have permission to access this area."*
    The thread number belongs to a thread another account started. Check
    the number under **Shop → Forum shop thread...**.

  A message gives the same reason each time you update by hand, and once per
  session when the shop updates automatically. Threads already updated in
  that run keep their new content; the next update starts again from the
  first thread.
- **The forum does not say whether it took the update.** Only the forum's own
  answer says a post was not saved. When the site did not answer a post,
  answered it with a server error, cut its answer off, or answered with a
  page Acquisition does not recognise, the post may have been saved. The
  status bar says "Forum shop update not confirmed" and why, and the message
  names the thread. Please update the shop again later: until it is
  confirmed, the next update, automatic or by hand, posts every thread
  again, which replaces what the thread holds whether or not the earlier post
  was saved. After a restart, only **Shop → Update forum shop(s)** is sure to
  post again.
- **You are no longer logged in.** If the forum answers with its "Login
  Required" page, Acquisition clears the saved POESESSID and turns automatic
  updates off. Enter a new one under **Shop → Update shop POESESSID** to
  update again, and tick **Shop → Automatically update shop** again if you
  want it.
- **The forum asks you to wait.** For a wait of a minute or less, Acquisition
  waits and tries that thread again, starting from a fresh edit page; each
  thread gets at most three attempts in all. A longer wait stops the update,
  and the message says how long to wait before updating again.

## What each update did

Every update of the shop, automatic or by hand, is recorded, compared with the
last post, and written to `log.txt` (see
[Logging](settings-and-troubleshooting.md#logging)):

- At INFO, the default, one line for each update: how it was started, how
  many items were posted to how many threads, and how many items were added,
  removed and repriced since the last post, which is named by the number of
  items it listed. For example: *Shop update (automatic): 154 items posted to
  3 threads; 3 added, 58 removed, 4 repriced since the last post (212
  items).* An update that finds nothing changed says so; one that was refused
  or failed says why, and the post before it stays the last post. A failed
  update says how many threads the forum confirmed were updated, and names a
  thread whose post was not confirmed (see
  [When a post is stopped or limited](#when-a-post-is-stopped-or-limited)).
- At DEBUG, also one line for each item added, removed or repriced: its name,
  its price (the old and the new one for a repriced item) and its tab or
  character, e.g. *Shop update: removed "Viper Suit Loricated Ringmail", b/o
  7 chaos, tab "Sale 3"*.
- At TRACE, also one line for each item posted.

**Shop → Update history...** lists the updates since Acquisition started, newest
first: when, how each was started, its outcome (posted, unchanged, refused or
failed), how many items the shop listed, and how many were added, removed and
repriced. The oldest row is the last post from before this run, when one is
remembered. Select an update to see its line from the log and every item it
added, removed or repriced, with price and tab or character, whatever the
logging level. The window follows new updates while it is open; the history
itself lasts until Acquisition closes, and `log.txt` keeps it after that.

Changes are changes to the shop as posted. An item that moved to another tab
at the same price is not one, and is not listed. An item that took another's
place in the same stash slot at the same price leaves the post's text as it
was, so nothing is posted and no change is listed; the two are listed, one
added and one removed, when a post next goes out. The last post is remembered across restarts,
so the first update after Acquisition starts is compared with the last post
of the run before. Until a post has been made with a version that remembers
it, an update says there is no earlier post to compare with. When an update
finds your threads already hold the shop but nothing of the last post is
remembered, it remembers that one, without a time: the log line and the
history then say when it was posted is not known.

**What the shop is made from.** The shop lists the priced items Acquisition
holds at the time of the update. A tab whose items it does not hold — the
cached items could not be read at start-up, the tab was never fetched, or its
cached copy could not be used — contributes nothing, and an update rewrites
your threads without that tab's listings. Acquisition does not hold the
update back for this: nothing tells a tab it has not loaded apart from items
you sold or moved. The update's record, in the log and in **Shop → Update history...**, is where it
shows: a run of removals
from one tab you did not touch means that tab was not loaded. Refresh that
tab, or all tabs, and the next update puts its listings back.

## The template

**Shop → Edit Shop Template** opens the text that becomes the thread body. The
default is simply `[items]`. Anything else you type — a greeting, contact
details, rules — is kept, and `[items]` is replaced with the generated list.
The template is applied to every thread that holds a part of the list; a
thread the list does not reach holds the word `Empty` and nothing of the
template.

A template without `[items]` lists no items: the thread gets the template's
text and nothing else. Acquisition warns you when you save such a template and
each time you update the shop by hand; an automatic update warns once per
session. The update still goes ahead.
