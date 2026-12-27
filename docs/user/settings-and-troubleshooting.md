# Settings and troubleshooting

## Refreshing items

The **Tabs** menu:

| Item | What it does |
|---|---|
| Fetch tabs list | Downloads the list of stash tabs and characters only, without their contents |
| Refresh checked tabs | Downloads the tabs and characters whose check box in the item list is ticked |
| Refresh all tabs | Downloads everything |
| Auto refresh checked tabs | Checkable; repeats *Refresh checked tabs* on a timer, silently skipping a turn while a refresh is running or items are still loading |
| Auto refresh interval... | Sets that timer in minutes, from 1 to 1440 (a day); opens on the current value |
| Get map stashes / Get unique stashes | Checkable; also download the sub-tabs of Map and Unique stash tabs |

Right-click one or more tabs in the item list and choose **Refresh Selected** to
update just those. Refresh Selected on a folder updates the ticked tabs shown
under it in the current search. Tabs whose price is set in the game are always
refreshed. Acquisition also requests the folders themselves, during **Refresh
checked tabs** whenever at least one of a folder's tabs is ticked.

Acquisition runs one refresh at a time. While one is running, **Fetch tabs
list**, **Refresh checked tabs**, **Refresh all tabs** and **Refresh Selected**
are greyed out, until it has ended or failed.

A refresh that would download nothing does not start: **Refresh checked tabs**
or the timer with no tab ticked, or **Refresh Selected** on tabs that are no
longer listed (refresh all tabs or fetch the tabs list to update the list), or
either of them before any tab is known. The status bar says why, and an
automatic shop update does not run.

With **Get map stashes** or **Get unique stashes** off, refreshing a Map or
Unique stash tab keeps the sub-tabs of it that Acquisition had saved, as they
were when last downloaded. To update their items, turn the option on before you
refresh; that takes one request for each sub-tab, which can take hours for a
large tab. A sub-tab that is gone from the game is removed either way.

Items already on disk are shown immediately at startup; the refresh replaces
them tab by tab as downloads finish.

If a refresh fails, the status bar reads *Update failed:* followed by the reason,
for example a network error, an HTTP status, or rate limiting. The tabs that
arrived before the failure keep their new contents.

## Rate limiting

The Path of Exile API limits how fast Acquisition may fetch. Acquisition reads the
limits the API sends back and paces itself, so a large account simply takes a
while. The status bar button reads **Rate Limit Status** normally, or
*Rate limited for N seconds* while a wait of a second or more is under way, and
returns to **Rate Limit Status** when the wait ends or the refresh is stopped. Clicking it opens the
**Rate Limit Status Window**, which lists each policy and rule with its current
hits, limit, period, and timeout. Other tools on the same account share these
limits. When the API reports a full limit, whoever filled it, Acquisition waits
one full period from that report before it sends another request. A request that
gets no answer counts as used, because the server may have counted it. So after a
lost connection the next request can have to wait, for the list of characters up
to almost 5 minutes. Nothing here needs configuring; it exists so you can see why
a refresh is paused.

## Settings menu

- **Theme** — Dark, Light, or Default. Applied immediately. Under Dark and
  Light, the view drop-down opens as a plain list wide enough for its
  entries; once opened that way it stays a plain list if you switch back to
  Default, until Acquisition is restarted.
- **Logging** — OFF, FATAL, ERROR, WARN, INFO, DEBUG, or TRACE. The default is
  INFO.
- **POESESSID** — Show or edit the session cookie used for forum posting.
- **Allow local control** — Lets a command line or an AI agent's client on
  this computer look at and drive the window while it runs. Off until you
  tick it (see [Local control](local-control.md)).
- **Open backups folder** — Opens the folder that holds the backups of your
  data in your file manager (see [Backups](#backups)).

## Logging

Log output goes to `log.txt` in the data directory, at the level chosen; the
**Event Log** panel at the bottom of the window shows its warnings and
errors. Lines that start with `Qt:` come from the Qt library Acquisition is
built on; they are only in the file. When reporting a problem, set the level
to DEBUG, reproduce it, and attach `log.txt`. You can also start with
`acquisition --log-level DEBUG`, which sets the level for that start only.
What the forum shop's updates write at each level is in
[Forum shop](forum-shop.md#what-each-update-did).

## Updates

Acquisition checks the GitHub releases at startup and once a day after that.
When a newer version exists, an **Update available** button appears in the
status bar. Clicking it names the new version and offers **Go to Github** (the
download page), **Ignore**, or **Ignore, and don't ask again**. Pre-releases are
offered separately from stable releases, and only when newer than the latest
stable release. A version you choose not to be asked
about again is not offered again, and the button goes away.

## Crash reports

With **Report crashes** enabled on the login window, native crashes are sent to
the developer through Sentry. Reports contain a stack trace and the Acquisition
version; they do not include your item data.

Sentry is also told that Acquisition ran, for how long, and whether it ended
in a crash, together with its version. This shows how often a version crashes.

The choice is read when Acquisition starts, so changing it takes effect at the
next launch. With it turned off, the crash reporter is not started at all.
A crash reporter that has started cannot be stopped, so clearing the box asks
whether to exit now: **Yes, exit now** closes Acquisition, and **No, keep crash
reporting on** leaves the box ticked.

## Files and where to find them

See [Getting started](getting-started.md#where-your-data-lives) for the data
directory. Deleting `data/` forces a full re-download and loses your buyouts,
your stored login, your search tabs and each league's settings (the forum
shop, the tabs **Refresh checked tabs** fetches, and the currency); deleting
`cache/` only loses cached item images; `settings.ini` holds the options from the login
window and the menus. A leftover `network_cache/` from
an earlier version is safe to delete. `settings.ini`, `data/`, the
`backups/` folder below and any `data-backup-*` folder still beside `data/`
also hold your sign-in unencrypted; see
[Where your data lives](getting-started.md#where-your-data-lives) before
sharing any of them.

### Backups

A version of Acquisition other than the one that last used the data directory
first copies the files in `data/` into `backups/data-backup-<that version>/`
(adding `-1`, `-2` and so on if that folder exists). Earlier versions made
these folders beside `data/`; the first start that makes a backup moves them
into `backups/`, and leaves one there, with a line in the log, if a folder of
its name is already in `backups/`. That start also says how much space the
backups use, in the log and at the right of the status bar; click it to open
the folder. **Settings → Open backups folder** opens it at any time.

Acquisition never deletes a backup. Each one is a full copy of `data/`, so
they add up over many versions: delete the ones you no longer want from
`backups/` yourself. To go back to a backup, quit Acquisition and rename
`data/`, for example to `data-old/`. Then copy the backup's folder to where
`data/` was, name the copy `data`, and start the version that made the data in
it. Do not copy the backup's files over those in `data/`: a file the newer
version left there, such as one ending in `-wal`, can damage the database you
put back. Delete `data-old/` once everything is there; it holds your sign-in
too.

The files are copied into a folder whose name ends in `.partial`, which
takes the backup's name once every file is copied, so a folder under a
backup's name is a complete copy. A `.partial` folder left when Acquisition
was stopped while copying is not complete; Acquisition leaves it alone, and
you can delete it. So can you a `data-backup.unfinished/` folder an earlier
version left beside `data/`. Backups made by older versions of Acquisition
were not checked: look inside one before relying on it. When all twenty names are
taken, no copy is made, the log says so, and Acquisition goes on.

When the copy cannot be made, for example because the disk is full or
Acquisition may not read `data/` or write to the data directory, what was
copied is removed, the log says what failed, and the login window refuses every
**Login** with a message that names the data directory: no account is
opened, so no account's data is read, changed or brought up to date, until
the backup is made. The file in `data/` that holds your stored login is
opened as at every start, and a renewed login is saved there. Free some
space or fix the permissions, then quit Acquisition and start it again; it
tries the backup again at every start until it is made.

## Common problems

| Symptom | Likely cause |
|---|---|
| *Error requesting leagues* on the login window | The API is unreachable; check your connection or proxy |
| *This account has no Path of Exile 2 character in a league*, or *Path of Exile allows no more requests for this account's characters for now*, on the login window | See [Path of Exile 2](getting-started.md#path-of-exile-2) |
| No stash tabs, prices, **Shop** or **Currency** menu | You logged in to the realm *poe2*, which has characters only (see [Path of Exile 2](getting-started.md#path-of-exile-2)) |
| *Acquisition is already running with this data directory* | Another Acquisition, on this or another computer, uses that directory: use it, or start with `--data-dir`. If none is running, delete the lock file the message names |
| *SSL support is missing* at start-up | Acquisition found no working TLS backend; the log lists the backends it found, and `acquisition --check-tls` prints the same. Report it with that output |
| Login button stays disabled | You have not authenticated, the login is being renewed (wait a moment) or its renewal failed (a red message says why; see [Logging in](getting-started.md#logging-in)), or the league list has not loaded (*Error requesting leagues*: choose the realm again to retry; for *poe2*, the login window says when it asks again by itself) |
| *The data of an earlier version of Acquisition could not be backed up* on the login window | The copy of `data/` made for a new version failed; the log says what failed. Free disk space, let Acquisition read `data/` and write to the folder the message names, or move away a file named `backups` in the data directory, then quit and start Acquisition again (see [Backups](#backups)) |
| *The data for this account was written by a newer version of Acquisition* on the login window | A newer version last used this account; run that version or a later one (see [Logging in](getting-started.md#logging-in)) |
| *The data for this account could not be opened or read*, or *could not be updated*, on the login window | The account's database in `data/` is damaged or could not be brought up to date; the log says why, and the message names the file |
| *The data for this account cannot be changed* on the login window | Acquisition may not write the account's database in `data/`, or the folder; give your user permission to change both |
| *The settings of this account for this league ... could not be opened or read* on the login window | The file in `data/` that a version before 0.19 kept this league's settings in, which the message names, is damaged; the log says why (see [Logging in](getting-started.md#logging-in)) |
| A league shows the forum shop threads of another realm | Each of the realms `pc`, `sony` and `xbox` copies a league's settings from the file a version before 0.19 left, at your first login to that league in that realm (see [Logging in](getting-started.md#logging-in)). Change the threads in **Shop → Forum shop thread…** |
| The button reads *Authenticating...* and nothing happens | The browser has not answered; click the button again to start over |
| *The stored login was refused by Path of Exile* at start-up | The stored token is no longer accepted and has been removed; click **Authenticate** |
| *Could not refresh the stored login* at start-up | The network or the Path of Exile server failed; the token is kept and Acquisition tries again by itself. Wait, or click **Authenticate** |
| *Authentication failed: ...* on the login window | The browser login did not complete; see [Logging in](getting-started.md#logging-in), then click **Authenticate** again |
| *Update failed: Path of Exile rejected the login (HTTP 401)* | The login had expired or was revoked; Acquisition renews it by itself. If the status bar then says *Logged out*, restart Acquisition and log in again |
| Automatic refresh does not run | The login is being renewed or has ended; the status bar says which (see [While you are logged in](getting-started.md#while-you-are-logged-in)) |
| Refresh seems stuck | Open the Rate Limit Status Window; the API is probably throttling |
| *No forum threads have been set* | Set a thread under **Shop → Forum shop thread…** |
| *POESESSID has not been set* / rejected | Enter a fresh cookie under **Shop → Update shop POESESSID** |
| A tab or character is empty after an update of Acquisition, and the log says its cached items *cannot be read by this version* | The game changed how it sends some items; refresh that tab or character, or refresh all tabs |
| Cannot change a price | The price comes from the game (tab name or item note); change it there |
| Windows: crash at startup in `MSVCP140.dll` | An outdated Visual C++ runtime; re-run the installer (it updates the runtime) and reboot if asked |

## Getting help

The best place to look or ask is [GitHub Issues](https://github.com/smallcatlabs/acquisition-qt/issues).
**Help → Report an issue (online)** opens it, and **Help → User guide
(online)** opens this guide.
