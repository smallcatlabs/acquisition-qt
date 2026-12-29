# Settings and troubleshooting

The settings are few, and most of this page is for when something does not
work: what the status bar and the login window say, and what to do about it.
Refreshing and rate limits have a page of their own, [Refreshing](refreshing.md),
and so have your files and backups, [Your data](your-data.md).

## Settings menu

- **Theme** — Dark, Light, or Default (the platform theme). Applied
  immediately.
- **Logging** — OFF, FATAL, ERROR, WARN, INFO, DEBUG, or TRACE (see
  [Logging](#logging)).
- **POESESSID → Show or edit the session cookie** — the cookie the
  [forum shop](forum-shop.md) posts and copies with. **Shop → Update shop
  POESESSID** opens the same dialog.
- **Allow local control** — *New in 0.20.* Lets a command line or an AI
  agent's client on this computer look at and drive the window while it runs.
  Off until you tick it (see [Local control](local-control.md)).
- **Download Path of Exile artwork...** — *New in 0.21.* Item tooltips are
  drawn with images of Acquisition's own. This downloads the game's own
  headers, separators, sockets and influence symbols, about 20 MB, and uses
  them instead. They come from [ggpk.exposed](https://www.ggpk.exposed), a
  community service, and only when you ask. Choose it again to get them anew,
  for example after the game has changed them. The backgrounds of Shaper and
  Elder items stay Acquisition's own.
- **Remove Path of Exile artwork** — *New in 0.21.* Deletes what was
  downloaded, and goes back to Acquisition's own images.
- **Open backups folder** — Opens the folder that holds the backups of your
  data in your file manager (see [Backups](your-data.md#backups)).

The login window has a few more under **Show Advanced Options**: see
[Advanced options](getting-started.md#advanced-options). Its **Theme** and
**Logging Level** are the same two settings as here.

What the other menus hold is on the page of its subject: **Tabs** in
[Refreshing](refreshing.md), **Shop** in [Forum shop](forum-shop.md),
**Currency** in [Currency](currency.md), and **Buyouts** in
[Recovering prices from old versions](pricing.md#recovering-prices-from-old-versions).

## The status bar

At the left the status bar says what Acquisition is doing, beginning with
*Initializing*, *Busy* or *Ready* (see
[What the status bar says](refreshing.md#what-the-status-bar-says)). At the
right it holds, each only while it has something to say:

| What | Meaning |
|---|---|
| A note about the login, in bold | The login is being renewed or has ended: see [While you are logged in](#while-you-are-logged-in) |
| **Local control on** | [Local control](local-control.md) is switched on; it also names the tool that was called last |
| *New game data: restart to use it* | See [Game data](#game-data) |
| **Update available** | A newer version exists: see [Updates](#updates) |
| *Backups use 512.3 MB* | A backup was made at this start; click it to open the folder (see [Backups](your-data.md#backups)) |
| *Path of Exile 2: characters only, without stash tabs, prices or a forum shop* | You are logged in to the realm *poe2* (see [Path of Exile 2](getting-started.md#path-of-exile-2)) |
| **Rate Limit Status** | Always there. It reads *Rate limited for N seconds*, in bold red, during a wait; click it for the detail (see [Rate limiting](refreshing.md#rate-limiting)) |
| **Event Log** | Always there. It reads *N error(s)* or *N warning(s)* when the log has some; click it to show or hide them (see [Logging](#logging)) |

## Logging

Log output goes to `log.txt` in the
[data directory](getting-started.md#where-your-data-lives), at the level
chosen under **Settings → Logging**, which is INFO until you change it
(DEBUG in a debug build you made yourself). The
login window's **Logging Level** is the same setting.

The **Event Log** button in the status bar opens a panel above it, closed
until you click, that shows
the warnings and errors of the log, the last two hundred lines of them. The
button counts those that came since you last opened the panel.

Lines that start with `Qt:` come from the Qt library Acquisition is built on;
they are only in the file.

When reporting a problem, set the level to DEBUG, reproduce it, and attach
`log.txt`. You can also start with `acquisition --log-level DEBUG`, which sets
the level for that start only. A log that has grown to 10 MB is set aside
under a numbered name beside `log.txt`, so a long session's start can be in
one of those.

What the forum shop's updates write at each level is in
[Forum shop](forum-shop.md#what-each-update-did).

## Game data

The names of mods, the item categories and much of what the
[legacy filter](legacy-items.md) knows come from game data that Acquisition
downloads, apart for Path of Exile 1 and 2.

Until the first download is finished, the status bar says *Initializing:
Waiting for the game data* and no items are shown. For that time the *Type*
list holds `<any>` alone, the Stat Filters mark nothing red, and a [trade site
link](trade-links.md) is answered *The game data has not loaded yet. Try again
in a moment.* At later logins the data is there at once; it is downloaded
again only if the saved files are incomplete.

Acquisition looks for newer game data after each login and uses it from the
next start on. When it has downloaded some, the right of the status bar says
*New game data: restart to use it*, and the log says so too. Until then, items
a new league brings can lack their category, and their mods a name.

## Updates

Acquisition checks the GitHub releases at startup and once a day after that.

- A newer version found at startup, while the login window is open, is
  asked about at once, in a window titled *Acquisition Update Checker*.
- One found later puts an **Update available** button in the status bar;
  clicking it asks the same.

The question names the new version and offers **Go to Github** (the download
page), **Ignore**, or **Ignore, and don't ask again**. The last one stops the
question for the newest release and the newest pre-release there are now, and
the button goes away; a still newer version is asked about again.

Pre-releases are offered separately from stable releases, and only when newer
than the latest stable release.

## Crash reports

With **Report crashes with Sentry.io** ticked, which it is until you clear
it, a crash of Acquisition is reported to the developer through
[Sentry](https://sentry.io). A report says where the program crashed, with a
small part of its memory at that moment and the Acquisition version.
Acquisition adds none of your data to it, but memory at a crash can hold
pieces of what the program was working on, such as an item's name. The
[privacy policy](../../PRIVACY.md) says in full what is sent and to whom.

Sentry is also told that Acquisition ran, for how long, and whether it ended
in a crash, together with its version. This shows how often a version crashes.
Both carry a random number made up for your installation, which tells its
reports from another's and says nothing of who you are.

The choice can be made in three places, and is the same setting in each:

- **The Windows installer** has the box on its page of additional tasks, and
  shows the privacy policy before it. The box starts ticked, or unticked if
  you had switched crash reports off before.
- **The login window** has it under **Show Advanced Options**.
- **The command line**: `acquisition --report-crashes off`, or `on`, stores
  the choice and exits without starting Acquisition.

The choice is read when Acquisition starts, so changing it takes effect at the
next launch. With it turned off, the crash reporter is not started at all.
Ticking the box asks first: **Enable crash reports** or **Cancel**. A crash
reporter that has started cannot be stopped, so clearing the box asks whether
to exit now: **Yes, exit now** closes Acquisition, and **No, keep crash
reporting on** leaves the box ticked.

## While you are logged in

Acquisition renews the login by itself before it expires, and at once if
Path of Exile turns it away (for example after the computer has slept). While
the login is not in force, the status bar says so, in bold, and the automatic
refresh is skipped; refreshes you start yourself still go out:

| Status bar | Meaning |
|---|---|
| *Renewing the login...* | A renewal is on its way; this normally lasts a moment |
| *Cannot reach Path of Exile to renew the login; trying again* | The network or the server failed; the renewal is tried again after a short wait |
| *Logged out: restart Acquisition to log in again* | Path of Exile refused the login. A message says so once; restart Acquisition and click **Authenticate** |

## Login problems

The login window says what is wrong in a red message above **Login**.

### The browser login

If the browser login fails, the button offers **Authenticate** again (or
*Re-authenticate (as someone else).*, where an earlier login is still held):

| Message | Meaning |
|---|---|
| *Authentication failed: access_denied (...)*, or another error code | Path of Exile refused, for example because you declined the request in the browser; the code and the text in brackets are the server's |
| *Authentication failed: the reply from the browser did not match this login attempt.* | The browser answered for another attempt, or something else answered in its place |
| *Authentication failed: no token was received from Path of Exile.* | The browser answered, but Path of Exile did not complete the login, or could not be reached |
| *Cannot start authentication: Acquisition could not listen for the browser's reply on 127.0.0.1.* | The browser was not opened: Acquisition could not wait for its answer on this computer, which security software can forbid |

If the button reads *Authenticating...* and nothing happens, the browser has
not answered: click the button again to start over.

### The stored login

On a later launch the stored login is refreshed at startup, and **Login** is
enabled once that has worked. It is also disabled, for a moment, whenever the
login is being renewed while the window is open. If the refresh fails,
**Login** stays disabled and the message says which of two things happened:

| Message | Meaning |
|---|---|
| *The stored login was refused by Path of Exile. Please authenticate again.* | Path of Exile no longer accepts the stored token (it can expire or be withdrawn on their side). Acquisition has removed it, and the window says again what signing in does, as before a first login; click **Authenticate** |
| *Could not refresh the stored login: the Path of Exile server could not be reached. Trying again.* | The network or the server failed. The stored token is kept and refreshed again after a short wait (30 seconds, doubling up to 2 minutes); **Login** is enabled once that works. You can also click **Re-authenticate (as someone else).** to log in afresh |

### The realm and the league

| Message | Meaning |
|---|---|
| *Error requesting leagues* | The Path of Exile API is unreachable; check your connection or proxy, and choose the realm again to retry |
| *Please select a league before logging in.* | The league box is empty |
| *The OAuth token does not name an account; please authenticate again.* | Click **Authenticate** again |
| The messages of the realm *poe2* | See [Path of Exile 2](getting-started.md#path-of-exile-2) |

A refused login does not save the realm.

### The account's data

Login is refused when the account's data in the data directory
(`data/userstore-<account>.db`, see [Your data](your-data.md)) cannot be
used. The login window stays open, and you can log in as another account or
close the window to quit. Nothing is saved, the data in the file stays as it
was, and a browser login you had started goes on. The message puts the file's
path on lines of its own; you can select it to copy it.

| Message begins | Meaning |
|---|---|
| *The data for this account was written by a newer version of Acquisition* | A newer version last used this account, and this one cannot read or write what it left. Run that version or a later one, or see [Going back to an earlier version](your-data.md#going-back-to-an-earlier-version). Acquisition changes nothing in the file |
| *The data for this account could not be opened or read* | The file is damaged, is not an Acquisition database, or could not be opened; the log says why |
| *The data for this account could not be updated for this version of Acquisition* | The file is from an older version and bringing it up to date failed; its data was not changed, and the log says why |
| *The data for this account cannot be changed* | Acquisition may not write the file, or the folder it is in (`data/`). Give your user permission to change both, then log in again |
| *The settings of this account for this league ... could not be opened or read* | The file a version before 0.19 kept this league's settings in is damaged: see [When the old file cannot be read](your-data.md#when-the-old-file-cannot-be-read) |
| *The data of an earlier version of Acquisition could not be backed up* | The copy of `data/` made for a new version failed, and no account is opened until it is made; the log says what failed. Free disk space, let Acquisition read `data/` and write to the folder the message names, or move away a file named `backups` in the data directory, then quit and start Acquisition again (see [Backups](your-data.md#backups)) |

## Common problems

**At start-up**

| Symptom | Likely cause |
|---|---|
| *Acquisition is already running with this data directory* | Another Acquisition, on this or another computer, uses that directory: use it, or start with `--data-dir`. If none is running, delete the lock file the message names (see [One Acquisition for a data directory](your-data.md#one-acquisition-for-a-data-directory)) |
| *SSL support is missing* | Acquisition found no working TLS backend; the log lists the backends it found, and `acquisition --check-tls` prints the same. Report it with that output |
| Windows: *The application directory contains one or more MSVC runtime dlls* | Copies of the Visual C++ runtime lie beside `acquisition.exe` and can cause crashes. **Open folder and quit**, delete the files the message lists, and start again |
| Windows: crash at startup in `MSVCP140.dll` | An outdated Visual C++ runtime; re-run the installer (it updates the runtime) and reboot if asked |
| Login button stays disabled, or a red message on the login window | See [Login problems](#login-problems) |

**In the window**

| Symptom | Likely cause |
|---|---|
| The window is empty after a first login | Nothing is fetched until you ask, and the item list says so until the first stash tab or character arrives: **Tabs → Refresh all tabs** (see [After login](getting-started.md#after-login)) |
| No stash tabs, prices, **Shop**, **Buyouts** or **Currency** menu | You logged in to the realm *poe2*, which has characters only (see [Path of Exile 2](getting-started.md#path-of-exile-2)) |
| *Update failed:* and a reason | See [What the status bar says](refreshing.md#what-the-status-bar-says). After *Path of Exile rejected the login (HTTP 401)* Acquisition renews the login by itself; if the status bar then says *Logged out*, restart Acquisition and log in again |
| *Nothing refreshed:* and a reason | The refresh had nothing to download; the same section says why |
| Refresh seems stuck | Open the Rate Limit Status Window; the API is probably throttling (see [Rate limiting](refreshing.md#rate-limiting)) |
| Automatic refresh does not run | The login is being renewed or has ended; the status bar says which (see [While you are logged in](#while-you-are-logged-in)) |
| A tab or character is empty after an update of Acquisition, and the log says its cached items *cannot be read by this version* | The game changed how it sends some items; refresh that tab or character, or refresh all tabs |
| The *Type* list holds only `<any>`, or a stat's name is not offered | The game data has not loaded yet, or is older than the league (see [Game data](#game-data)) |

**Prices and the shop**

| Symptom | Likely cause |
|---|---|
| Cannot change a price | The price comes from the game (tab name or item note); change it there (see [Prices set in the game](pricing.md#prices-set-in-the-game)) |
| *Price not saved* | See [When prices cannot be saved](pricing.md#when-prices-cannot-be-saved) |
| *No forum threads have been set* | Set a thread under **Shop → Forum shop thread...** |
| *POESESSID has not been set* / rejected | Enter a fresh cookie under **Shop → Update shop POESESSID**, and tick **Shop → Automatically update shop** again if it was on |
| *Forum shop not updated*, or *not confirmed* | See [When a post is stopped or limited](forum-shop.md#when-a-post-is-stopped-or-limited) |
| A league shows the forum shop threads of another realm | Each of the realms `pc`, `sony` and `xbox` copies a league's settings from the file a version before 0.19 left, at your first login to that league in that realm (see [League settings from before 0.19](your-data.md#league-settings-from-before-019)). Change the threads in **Shop → Forum shop thread...** |

**Local control**

| Symptom | Likely cause |
|---|---|
| *Local control could not be started:* and a reason, in the status bar | The entry stays unticked. The reason names the folder Acquisition could not make or keep to yourself, or says that the data directory's path is too long (see [Allowing it](local-control.md#allowing-it)) |
| *Nothing answers for the data directory ...* from `acquisition control` or an agent | Acquisition is not running on that directory, nobody is logged in, or **Settings → Allow local control** is not ticked. If Acquisition was started with `--data-dir`, give the command the same option |
| `acquisition control ...` opens a second Acquisition, or says it is already running | That Acquisition is older than 0.20 and has no local control |

## Getting help

If Acquisition does something wrong,
[report a bug](https://github.com/smallcatlabs/acquisition-qt/issues/new/choose):
the form asks for your version, your system and your `log.txt`.
**Help → Report an issue (online)** opens the list of issues, and **Help →
User guide (online)** opens this guide. Ideas and questions are welcome in
[Discussions](https://github.com/smallcatlabs/acquisition-qt/discussions).
