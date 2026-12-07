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

A refresh that would download nothing does not start: **Refresh checked tabs**
or the timer with no tab ticked, or **Refresh Selected** on tabs that are no
longer listed (refresh all tabs or fetch the tabs list to update the list), or
either of them before any tab is known. The status bar says why, and an
automatic shop update does not run.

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
hits, limit, period, and timeout. Nothing here needs configuring; it exists so
you can see why a refresh is paused.

## Settings menu

- **Theme** — Dark, Light, or Default. Applied immediately. Under Dark and
  Light, the price and view drop-downs open as plain lists wide enough for
  their entries; one opened that way stays a plain list if you switch back
  to Default, until Acquisition is restarted.
- **Logging** — OFF, FATAL, ERROR, WARN, INFO, DEBUG, or TRACE. The default is
  INFO.
- **POESESSID** — Show or edit the session cookie used for forum posting.

## Logging

Log output goes to `log.txt` in the data directory, at the level chosen; the
**Event Log** panel at the bottom of the window shows its warnings and
errors. When reporting a problem, set the level to DEBUG, reproduce it, and
attach `log.txt`. You can also start with `acquisition --log-level DEBUG`.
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

The choice is read when Acquisition starts, so changing it takes effect at the
next launch. With it turned off, the crash reporter is not started at all.
A crash reporter that has started cannot be stopped, so clearing the box asks
whether to exit now: **Yes, exit now** closes Acquisition, and **No, keep crash
reporting on** leaves the box ticked.

## Files and where to find them

See [Getting started](getting-started.md#where-your-data-lives) for the data
directory. Deleting `data/` forces a full re-download and loses your buyouts,
your stored login and each league's settings (the forum shop, the tabs
**Refresh checked tabs** fetches, and the currency); deleting `cache/` only
loses cached item images; `settings.ini` holds the options from the login
window and the menus. A leftover `network_cache/` from
an earlier version is safe to delete. `settings.ini`, `data/` and the backup
folders below also hold your sign-in unencrypted; see
[Where your data lives](getting-started.md#where-your-data-lives) before
sharing any of them.

A version of Acquisition other than the one that last used the data directory
first copies the files in `data/` into `data-backup-<that version>/` beside it
(adding `-1`, `-2` and so on if that folder exists). From this version on, the
files are copied into a folder inside
`data-backup.unfinished/` first, and that folder takes the backup's name only
once every file is copied, so a backup it makes is a complete copy. Backup
folders made by earlier versions were not checked: look inside one before
relying on it. Acquisition removes a `data-backup.unfinished/` folder only if
it is empty, or if Acquisition made it and it holds nothing else; any other
folder of that name is left alone, and the backup fails. When all twenty names are taken, no copy is
made, the log says so, and Acquisition goes on.

Acquisition keeps the newest three backups. Once a new backup is complete, and
at no other time, it removes each older backup that has three newer than it;
earlier versions removed none, so the first backup this version makes can
remove several. One backup is newer than another when it was made later, by
the date of its folder, and its name does not carry an earlier version; the
one just made is the newest of all. After upgrades in their order that leaves
the backup just made and the two before it. Where the dates and the versions
disagree, more than three stay: for example after you went back to an earlier
version, or copied the data directory to another computer, which can give
every folder the date of the copy.

Only a backup Acquisition made is removed: a folder named exactly
`data-backup-<version>`, with or without the `-1` to `-20`, that holds files
and nothing else. To keep a backup for good, rename it: a folder with any
other name, `data-backup-0.18.11-keep` for example, is never removed and is not
counted among the three. Neither is `data-backup-UNKNOWN-VERSION/`, the backup
of data whose version was not recorded; delete it yourself when you no longer
want it. Do not keep a copy of your own under a name Acquisition gives a
backup.

A backup that is removed is first renamed from `data-backup-...` to
`data-backup.removed-...`, and its files are removed after that, so removing a
backup never leaves a part of one under a backup's name. You only see a
`data-backup.removed-...` folder if Acquisition could not finish: the log says
why, and nothing else is held up. What is in it may no longer be a complete
backup. Acquisition removes what is left the next time it makes a backup, and
you can delete the folder yourself.

When the copy cannot be made, for example because the disk is full or
Acquisition may not read `data/` or write to the data directory, nothing is
left of it, the log says what failed, and the login window refuses every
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
| *Acquisition is already running with this data directory* | Another Acquisition, on this or another computer, uses that directory: use it, or start with `--data-dir`. If none is running, delete the lock file the message names |
| *SSL support is missing* at start-up | Acquisition found no working TLS backend; the log lists the backends it found, and `acquisition --check-tls` prints the same. Report it with that output |
| Login button stays disabled | You have not authenticated, the login is being renewed (wait a moment) or its renewal failed (a red message says why; see [Logging in](getting-started.md#logging-in)), or the league list has not loaded (*Error requesting leagues*: choose the realm again to retry) |
| *The data of an earlier version of Acquisition could not be backed up* on the login window | The copy of `data/` made for a new version failed; the log says what failed. Free disk space, let Acquisition read `data/` and write to the folder the message names, or move away a `data-backup.unfinished` folder Acquisition did not make, then quit and start Acquisition again (see [Files and where to find them](#files-and-where-to-find-them)) |
| *The data for this account was written by a newer version of Acquisition* on the login window | A newer version last used this account; run that version or a later one (see [Logging in](getting-started.md#logging-in)) |
| *The data for this account could not be opened or read*, or *could not be updated*, on the login window | The account's database in `data/` is damaged or could not be brought up to date; the log says why, and the message names the file |
| *The data for this account cannot be changed* on the login window | Acquisition may not write the account's database in `data/`, or the folder; give your user permission to change both |
| *The settings of this account for this league ... could not be opened or read* on the login window | The per-league database in `data/` that the message names is damaged; the log says why (see [Logging in](getting-started.md#logging-in)) |
| *The settings of this account for this league cannot be changed* on the login window | Acquisition may not write the per-league database in `data/`, or the folder; give your user permission to change both |
| The button reads *Authenticating...* and nothing happens | The browser has not answered; click the button again to start over |
| *The stored login was refused by Path of Exile* at start-up | The stored token is no longer accepted and has been removed; click **Authenticate** |
| *Could not refresh the stored login* at start-up | The network or the Path of Exile server failed; the token is kept and Acquisition tries again by itself. Wait, or click **Authenticate** |
| *Authentication failed: ...* on the login window | The browser login did not complete; see [Logging in](getting-started.md#logging-in), then click **Authenticate** again |
| *Update failed: Path of Exile rejected the login (HTTP 401)* | The login had expired or was revoked; Acquisition renews it by itself. If the status bar then says *Logged out*, restart Acquisition and log in again |
| Automatic refresh does not run | The login is being renewed or has ended; the status bar says which (see [While you are logged in](getting-started.md#while-you-are-logged-in)) |
| Refresh seems stuck | Open the Rate Limit Status Window; the API is probably throttling |
| *No forum threads have been set* | Set a thread under **Shop → Forum shop thread…** |
| *POESESSID has not been set* / rejected | Enter a fresh cookie under **Shop → Update shop POESESSID** |
| Cannot change a price | The price comes from the game (tab name or item note); change it there |
| Windows: crash at startup in `MSVCP140.dll` | An outdated Visual C++ runtime; re-run the installer (it updates the runtime) and reboot if asked |

## Getting help

The best place to look or ask is [GitHub Issues](https://github.com/smallcatlabs/acquisition-qt/issues).
**Help → Report an issue (online)** opens it, and **Help → User guide
(online)** opens this guide.
