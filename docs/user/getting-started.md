# Getting started

## Installing

Download a package for Windows, macOS, or Linux from the
[releases page](https://github.com/smallcatlabs/acquisition-qt/releases). On Windows the
installer will update the Microsoft Visual C++ runtime and may need a reboot. To
build from source, see [BUILD.md](../../BUILD.md).

| Package | Runs on |
|---|---|
| Windows installer | Windows 10 version 1809 or later, 64-bit |
| macOS DMG | macOS 15 or later, on a Mac with Apple silicon |
| Linux AppImage | Ubuntu 24.04, Debian 13, or newer, on x86_64: glibc 2.39 and the libstdc++ of GCC 14, or later |

## Logging in

The login window has an **OAuth** tab with an **Authenticate** button.

1. Click **Authenticate**. Your web browser opens the Path of Exile OAuth page.
   Approve the request. The browser page then says *You can close this page and
   return to Acquisition.*, whatever the outcome; the login window says whether
   it worked. The button changes to *Re-authenticate (as someone else).* and the
   label shows *You are authenticated as "<account>"*.
2. Choose a **Realm** (*pc*, *sony* for PlayStation, or *xbox*) and a
   **League**. The league list is fetched live for the chosen realm, so an
   error here usually means the Path of Exile API is unreachable. Changing the
   realm reloads the league list; the league box is unavailable until it
   arrives, and your saved league stays
   selected if the new list has it. A saved league that is not in the new list
   stays in the box as you typed it, so a **Private League** is kept: you can
   edit this field by hand to name one. If the list cannot be loaded, choose
   the realm again to retry. For Path of Exile 2 choose the realm *poe2*; its
   leagues work differently (see [Path of Exile 2](#path-of-exile-2)).
3. Click **Login**. The button is disabled until you are authenticated and the
   league list has loaded.

While Acquisition waits for the browser, the button reads *Authenticating...*
and stays usable. If the browser page was closed or never answered, click the
button again: the earlier attempt is dropped, so its page can no longer log
you in, and the browser opens afresh. The wait has no time limit.

If the browser login fails, a red message in the login window says why and
the button offers **Authenticate** again:

| Message | Meaning |
|---|---|
| *Authentication failed: access_denied (...)*, or another error code | Path of Exile refused, for example because you declined the request in the browser; the code and the text in brackets are the server's |
| *Authentication failed: the reply from the browser did not match this login attempt.* | The browser answered for another attempt, or something else answered in its place |
| *Authentication failed: no token was received from Path of Exile.* | The browser answered, but Path of Exile did not complete the login, or could not be reached |
| *Cannot start authentication: Acquisition could not listen for the browser's reply on 127.0.0.1.* | The browser was not opened: Acquisition could not wait for its answer on this computer, which security software can forbid |

Acquisition keeps the OAuth token, so on later launches you only need to click
**Login**. The label names the stored login's account at once, and the token is
refreshed at startup; **Login** is enabled once that has worked. If it fails,
**Login** stays disabled and a red message says which of two things happened:

| Message | Meaning |
|---|---|
| *The stored login was refused by Path of Exile. Please authenticate again.* | Path of Exile no longer accepts the stored token (it can expire or be withdrawn on their side). Acquisition has removed it; click **Authenticate** |
| *Could not refresh the stored login: the Path of Exile server could not be reached. Trying again.* | The network or the server failed. The stored token is kept and refreshed again after a short wait (30 seconds, doubling up to 2 minutes); **Login** is enabled once that works. You can also click **Re-authenticate (as someone else).** to log in afresh |

### While you are logged in

Acquisition renews the login by itself before it expires, and at once if
Path of Exile turns it away (for example after the computer has slept). While
the login is not in force, the status bar says so, in bold, and the automatic
refresh is skipped; refreshes you start yourself still go out:

| Status bar | Meaning |
|---|---|
| *Renewing the login...* | A renewal is on its way; this normally lasts a moment |
| *Cannot reach Path of Exile to renew the login; trying again* | The network or the server failed; the renewal is tried again after a short wait |
| *Logged out: restart Acquisition to log in again* | Path of Exile refused the login. A message says so once; restart Acquisition and click **Authenticate** |

In the login window, **Login** is offered only while the login is in force. It
is disabled while the login is being renewed, which normally lasts a moment,
and comes back by itself: wait for it. A login whose token ran out while the
computer slept is renewed the same way. If the renewal fails, the two red
messages above apply as they do at startup: after *Could not refresh the
stored login* you wait, or authenticate again; after *The stored login was
refused* the label reads *You must be authenticated to login.* again, and you
click **Authenticate**.

Login is also refused, with a message under the button, when it cannot tell
who the session is for: *The OAuth token does not name an account; please
authenticate again.* (click **Authenticate** again), or *Please select a league
before logging in.* A refused login does not save the realm.

Login is refused too when the account's data in the data directory
(`data/userstore-<account>.db`, see [Where your data lives](#where-your-data-lives))
cannot be used. The login window stays open, a red message names the file and
says why, and you can log in as another account or close the window to quit.
Nothing is saved, the data in the file stays as it was, and a browser login
you had started (**Authenticate**) goes on. The message puts the file's path
on lines of its own; you can select it to copy it:

| Message begins | Meaning |
|---|---|
| *The data for this account was written by a newer version of Acquisition* | A newer version last used this account, and this one cannot read or write what it left. Run that version or a later one. Acquisition changes nothing in the file |
| *The data for this account could not be opened or read* | The file is damaged, is not an Acquisition database, or could not be opened; the log says why |
| *The data for this account could not be updated for this version of Acquisition* | The file is from an older version and bringing it up to date failed; its data was not changed, and the log says why |
| *The data for this account cannot be changed* | Acquisition may not write the file, or the folder it is in (`data/`). Give your user permission to change both, then log in again |

Acquisition keeps settings for each league you log in to: your forum shop's
threads and template, which tabs **Refresh checked tabs** fetches, and your
currency ratios and history. Since 0.19 they are in the account's database,
kept apart for each realm and league. A league you have not played in
Acquisition before has no settings yet.

Versions before 0.19 kept them in a file of their own for each account and
league, in `data/`. The first time you log in to a league with 0.19 or later,
Acquisition copies that league's settings from the file into the account's
database. It only reads the file and leaves it where it is: **Recover legacy
buyouts…** can still read it.

The old file's name does not say which realm it was used with. So each of the
realms `pc`, `sony` and `xbox` copies it the first time you log in to that
league in that realm, your forum shop's threads included. A realm you first
log in to months later gets the settings as the version before 0.19 left
them, not as you have changed them since in another realm. Check your shop
threads there before you update the shop. A Path of Exile 2 league never
copies the file and starts with no settings.

Login is refused when that old file cannot be read. The message names the
file, and neither it nor the account's database is changed, so Acquisition
tries again at your next login:

| Message begins | Meaning |
|---|---|
| *The settings of this account for this league ... could not be opened or read* | The file a version before 0.19 kept this league's settings in is damaged, is not an Acquisition database, or could not be opened; the log says why. What can still be kept of it is below |

To log in to the league, the file has to become readable or be moved out of
`data/`. Moving it away is final for that league in that realm: Acquisition
takes nothing from that file for it again. The league then starts with no
settings, unless `data/` also holds the same name without the account's
number at its end; that older file is then copied.

If the file is a link, or is on a drive that is not connected, connect the
drive or put the link's target back, and start the new version again. Do not
start an earlier version before that: it makes an empty file where the link
points, and the league then starts with no settings for good.

Otherwise, first take out of the file what an earlier version can still read.
Version 0.18.12 reads less of the file at login than the copy does, and can
show the shop threads and the template of a file whose currency history is
damaged.

1. Quit Acquisition, start version 0.18.12 and log in to the league. If this
   is the first league of the account that you log in to with 0.19 or later,
   the refusal left the account's database as 0.18.12 wrote it, and 0.18.12
   opens it. 0.18.12 may rename the file: from here on its name may end in
   the account's number, such as `-1234`.
2. If 0.18.12 says *The data for this account was written by a newer version
   of Acquisition*, you have logged in to another league of the account with
   0.19 already. Then give 0.18.12 a copy of the file instead: make a new
   folder with a folder named `data` in it, copy the file into that `data`,
   start 0.18.12 with `--data-dir <the new folder>`, and log in to the same
   account and league.
3. Note the thread numbers under **Shop → Forum shop thread…** and copy the
   template from **Shop → Edit Shop Template**. If 0.18.12 refuses the file
   as well, nothing of it can be read this way.
4. Quit, move the file out of your `data/`, start the new version and log
   in. Enter the threads and the template, tick the tabs for **Refresh
   checked tabs**, and set your currency ratios again. The currency history
   of the file is not brought over.

OAuth covers reading your stashes and characters. Posting to forum shop threads
still needs a POESESSID cookie; see [Forum shop](forum-shop.md).

### Advanced options

**Show Advanced Options** reveals:

| Option | Effect |
|---|---|
| Remember me | Keep the sign-in (account, OAuth token and POESESSID) for the next launch; unchecked, only those are forgotten on exit |
| Report crashes | Send crash reports to the developer via [Sentry](https://sentry.io); a change takes effect at the next launch |
| Use system proxy | Route network traffic through the operating system's proxy settings |
| Logging Level | Same as the **Settings → Logging** menu in the main window, named in lower case; *critical* is the menu's FATAL and *warning* its WARN |
| Theme | *dark*, *light*, or *default* (the platform theme) |

## What happens after login

The main window title reads `Acquisition [version] - <League> League [<account>]`.

Acquisition first loads any items it cached from a previous session, so a large
account is searchable within seconds of logging in. If the cache cannot be read,
the status bar says *Could not read the cached items; see the log*; the window
starts empty until a refresh fetches the tabs again. Then you can use it to fetch
the stash tab list from the API. You can refresh **all tabs**, **checked tabs**,
or **selected tabs** using the right click context menu and/or menubar. See
[Settings and troubleshooting](settings-and-troubleshooting.md#refreshing-items)
for the refresh modes and [Searching](searching.md) for the layout of the window.

## Path of Exile 2

Choose the realm *poe2* to see the items of your Path of Exile 2 characters.
Path of Exile does not give applications Path of Exile 2 stashes yet, so this
is what you get:

| Works | Not available |
|---|---|
| What each character wears, with what is socketed in it, and its skill gems | Stash tabs, and what a character carries |
| Searching and filtering those items | Prices, the forum shop and the currency overview |
| Refreshing characters, by hand or automatically | **Copy for Path of Building** and **Copy for PoB** |

The names of skill gems end in *(Skill)*. Some of what Path of Exile 2 adds to
an item is not shown yet.

The **League** box offers the leagues your characters are in, private leagues
included. Acquisition has to ask for your characters to know them, so
authenticate first. You cannot type a league, and one you have no character in
is not offered. The league you used last is chosen for you while a character is
in it; otherwise choose another. It is remembered apart from the league of the
other realms.

Once it has your characters' leagues, Acquisition keeps them for as long as
you stay signed in as that account. If you make a character
in another league while the login window is open, restart Acquisition to see
that league.

| Message on the login window | Meaning |
|---|---|
| *This account has no Path of Exile 2 character in a league. Once it has one, restart Acquisition.* | There is nothing to show for this account. Sign in as another account, or restart Acquisition once this one has a character |
| *Error requesting leagues: ... Acquisition asks again at ...* | Your characters could not be fetched. Acquisition tries again by itself after a minute and a half |
| *Your Path of Exile 2 characters cannot be asked for yet. Acquisition asks again at ...* | You restarted Acquisition during such a wait |
| *Path of Exile allows no more requests for this account's characters for now. Acquisition asks again at ...* | Your characters were asked for too often in a short time, by Acquisition or another tool. Leave the window open until the time shown; choosing the realm again, signing in as someone else or restarting does not shorten the wait. You can use another realm meanwhile |

After the first login the window is empty: choose **Tabs → Refresh all tabs**
to fetch your characters. Path of Exile allows the list of characters to be
fetched twice in ten seconds, and the login has used one of the two. The first
refresh starts at once; a second one right after it waits for some seconds.

## Where your data lives

Everything Acquisition writes goes into one data directory:

| Platform | Default |
|---|---|
| Windows | `%localappdata%\acquisition` |
| macOS | `~/Library/Application Support/acquisition` |
| Linux | `~/.local/share/acquisition` |

Before 0.18.12 the Linux AppImage named its data directory after the AppImage
file, for example `~/.local/share/acquisition-0.18.11-x86_64.AppImage`, so each
release started empty. To keep your data from such a version, close
Acquisition and copy that directory's contents into
`~/.local/share/acquisition`.

On macOS the directory was `~/Library/Application Support/Acquisition` before
0.18.12. On a standard (case-insensitive) volume that is the same folder and
nothing changes. On a case-sensitive volume it is a different one: close
Acquisition and copy its contents into
`~/Library/Application Support/acquisition`.

Inside it you will find `settings.ini`, `log.txt`, a `data/` folder with one
SQLite database per account (`userstore-<account>.db`), which also holds your
search tabs and each league's settings (the forum shop, **Refresh checked
tabs** and the currency),
and a `cache/` folder for item images. `data/` can also hold a file per
account and league from a version before 0.19, named by a hash of the two:
those versions kept the league's settings there. Acquisition no longer
changes these files (see [Logging in](#logging-in)).

Earlier versions also kept a `network_cache/` folder of downloaded web
replies, in the default directory even when `--data-dir` named another one.
Acquisition no longer writes it and deletes it from the data directory it
starts with. If you only ever ran with `--data-dir`, an old `network_cache/`
may remain in the default directory; it is safe to delete.

Your sign-in is stored there unencrypted: `settings.ini` holds the POESESSID,
and the global database in `data/` holds the OAuth token. Anyone who can read
those files can act as your account, so do not share `settings.ini` or the data
directory, and turn off **Remember me** on a computer you share.

The directory is chosen when Acquisition starts: use `--data-dir <path>` to run
with a different one, for example to keep two accounts apart or to try a beta
without touching your real data:

```
acquisition --data-dir /path/to/other/dir
```

Only one Acquisition at a time can use a data directory. A second one started
on the same directory says so, shows what holds the lock and where the lock
file is, and exits. The running one keeps a lock file, `acquisition.lock`,
which is removed when it closes. One left behind by a crash on the same
computer is taken over at the next start. One written on another computer (a
shared or synced data directory) or one that cannot be read is not: if you are
sure no Acquisition is using the directory, delete the file named in the
message.

The other command-line options are `--log-level <level>`; see
[Settings and troubleshooting](settings-and-troubleshooting.md#logging), and
`--check-tls`, which prints the TLS backends Acquisition finds and exits
without starting.
