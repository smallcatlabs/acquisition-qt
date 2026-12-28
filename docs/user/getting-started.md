# Getting started

## Installing

Download a package for Windows, macOS, or Linux from the
[releases page](https://github.com/smallcatlabs/acquisition-qt/releases). A
version marked *Pre-release* there is a beta. To build from source, see
[BUILD.md](../../BUILD.md).

| Package | File | Runs on |
|---|---|---|
| Windows installer | `acquisition_setup_<version>.exe` | Windows 10 version 1809 or later, 64-bit |
| macOS DMG | `Acquisition_<version>_arm64.dmg` | macOS 15 or later, on a Mac with Apple silicon |
| Linux AppImage | `acquisition-<version>-x86_64.AppImage` | Ubuntu 24.04, Debian 13, or newer, on x86_64: glibc 2.39 and the libstdc++ of GCC 14, or later |

**Windows.** Run the installer. It is not signed yet, so Windows may show
*Windows protected your PC* in place of starting it: choose **More info**,
then **Run anyway**. Your browser may ask first whether to keep the file. The
installer shows the licence and the [privacy policy](../../PRIVACY.md), and
offers **Report crashes with Sentry.io**
([Crash reports](settings-and-troubleshooting.md#crash-reports)). Acquisition
is then in the Start menu.

The installer needs no administrator rights for Acquisition itself. It
updates the Microsoft Visual C++ runtime when the one installed is older than
the one it brings; that step asks for an administrator's approval, and may
need a reboot.

**macOS.** Open the disk image and drag Acquisition to *Applications*, then
open it there. macOS asks once whether to open an application that was
downloaded from the Internet. There is no package for a Mac with an Intel
processor.

**Linux.** Make the AppImage executable, with `chmod +x` or its properties in
the file manager, and run it. It is one file and installs nothing; keep it
where you like. Under Wayland it runs through XWayland, and a terminal it is
started from shows a line about a missing *wayland* plugin, which can be
ignored.

If you already use Acquisition, a new version first makes a
[backup](your-data.md#backups) of your data. An older version may not be able
to read your data once a newer one has used it: before you try a beta, read
[Going back to an earlier version](your-data.md#going-back-to-an-earlier-version).

## Logging in

The login window has an **OAuth** tab with an **Authenticate** button. Until
you have signed in, the tab says what signing in does: *Sign in on Path of
Exile's own page, in your browser. Acquisition never sees your password, and
may only read your account name, leagues, stash tabs and characters.*

1. Click **Authenticate**. Your web browser opens a page of Path of Exile's
   own website, which asks whether Acquisition may read your account (this
   way of signing in is called OAuth). Approve the request. Acquisition never
   sees your password, and what it is given lets it read your account name,
   your leagues, your stash tabs and your characters, nothing more. The
   browser page then says *You can close this page and return to
   Acquisition.*, whatever the outcome; the login window says whether it
   worked. The button changes to *Re-authenticate (as someone else).* and the
   label shows *You are authenticated as "<account>"*.
2. Choose a **Realm** (*pc*, *sony* for PlayStation, or *xbox*) and a
   **League**. For Path of Exile 2 choose the realm *poe2*; its leagues work
   differently (see [Path of Exile 2](#path-of-exile-2)).
3. Click **Login**. The button is disabled until you are authenticated and the
   league list has loaded.

Acquisition keeps the OAuth token, so on later launches you only need to click
**Login**. The label names the stored login's account at once, and the token is
refreshed at startup; **Login** is enabled once that has worked.

OAuth covers reading your stashes and characters. Posting to forum shop
threads, which is optional, also needs a POESESSID, the cookie of your session
on the website; see [Forum shop](forum-shop.md).

**The league list** is fetched live for the chosen realm, so an error here
usually means the Path of Exile API is unreachable. Changing the realm reloads
the list; the league box is unavailable until it arrives, and your saved
league stays selected if the new list has it. If the list cannot be loaded,
choose the realm again to retry. The realms *pc*, *sony* and *xbox* share one
saved league; *poe2* has its own.

**A private league** is not in the list: type its name into the league box. A
saved league that is not in a new list stays in the box as you typed it, so a
private league is kept.

**While Acquisition waits for the browser**, the button reads
*Authenticating...* and stays usable. If the browser page was closed or never
answered, click the button again: the earlier attempt is dropped, so its page
can no longer log you in, and the browser opens afresh. The wait has no time
limit.

If the login does not work, a red message in the login window says why:
[Login problems](settings-and-troubleshooting.md#login-problems) lists the
messages and what to do about each.

### Advanced options

**Show Advanced Options** reveals:

| Option | Effect |
|---|---|
| Remember me | Keep the sign-in (account, OAuth token and POESESSID) for the next launch; unchecked, only those are forgotten on exit. On until you clear it |
| Report crashes with Sentry.io | Send crash reports to the developer through [Sentry](https://sentry.io). On until you clear it, here or in the Windows installer; a change asks first and takes effect at the next launch (see [Crash reports](settings-and-troubleshooting.md#crash-reports)) |
| Use system proxy | Route network traffic through the operating system's proxy settings |
| Logging Level | The same list, and the same setting, as **Settings → Logging** in the main window |
| Theme | *default* (the platform theme), *light*, or *dark* |

## After login

The main window's title reads `Acquisition [version] - <League> League [<account>]`.

Acquisition first loads the items it stored in the last session, so a large
account is searchable within seconds of logging in. Nothing is fetched until
you ask for it, unless you left **Auto refresh checked tabs** ticked:

- **Tabs → Refresh all tabs** downloads every stash tab and character. After
  a first login the window is empty until you do this.
- **Tabs → Refresh checked tabs** downloads the tabs and characters you have
  ticked in the list, and **Auto refresh checked tabs** repeats that on a
  timer, which starts again with each login while the entry is ticked.

[Refreshing](refreshing.md) has the rest, and [Searching](searching.md) the
layout of the window.

If the stored items cannot be read, the status bar says *Could not read the
cached items; see the log*; the window starts empty until a refresh fetches the
tabs again.

## Path of Exile 2

Choose the realm *poe2* to see the items of your Path of Exile 2 characters.
Path of Exile does not give applications Path of Exile 2 stashes yet, so this
is what you get:

| Works | Not available |
|---|---|
| What each character wears, with what is socketed in it, and its skill gems | Stash tabs, and what a character carries |
| Searching and filtering those items | Prices, the forum shop and the currency overview |
| Refreshing characters, by hand or automatically | **Copy for Path of Building**, **Copy for PoB** and **Export Trade Link** |

The login window says so under the realm box, and the main window in its
status bar: *Path of Exile 2: characters only, without stash tabs, prices or a
forum shop*. The main window has no **Shop**, **Buyouts** or **Currency**
menu and no price controls.

The names of skill gems end in *(Skill)*. Some of what Path of Exile 2 adds to
an item is not shown yet. [Local control](local-control.md) works in such a
session too.

**Leagues.** The **League** box offers the leagues your characters are in,
private leagues included. Acquisition has to ask for your characters to know
them, so authenticate first: until then the box reads *Authenticate to see
your leagues*. You cannot type a league, and one you have no character in is
not offered. The league you used last is chosen for you while a character is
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

**The first refresh.** After the first login the window is empty: choose
**Tabs → Refresh all tabs** to fetch your characters. Path of Exile allows the
list of characters to be fetched twice in ten seconds, and the login has used
one of the two. The first refresh starts at once; a second one right after it
waits for some seconds.

A Path of Exile 2 league starts with no settings: nothing is taken over from a
league of the other realms.

## Where your data lives

Everything Acquisition writes goes into one data directory:

| Platform | Default |
|---|---|
| Windows | `%localappdata%\acquisition` |
| macOS | `~/Library/Application Support/acquisition` |
| Linux | `~/.local/share/acquisition` |

It holds `settings.ini`, the log `log.txt`, your accounts' data in `data/`
and more: [Your data](your-data.md) lists it all, and covers backups, going
back to an earlier version, and data from older versions.

Your sign-in is stored there unencrypted. Anyone who can read the directory
can act as your account, so do not share it or `settings.ini`, and turn off
**Remember me** on a computer you share (see
[Your sign-in is stored there](your-data.md#your-sign-in-is-stored-there)).

The directory is chosen when Acquisition starts: use `--data-dir <path>` to run
with a different one, for example to try a beta without touching your real
data, or to run two Acquisitions at once:

```
acquisition --data-dir /path/to/other/dir
```

Such a directory starts empty, with a login, prices and searches of its own.
Only one Acquisition at a time can use a data directory (see
[One Acquisition for a data directory](your-data.md#one-acquisition-for-a-data-directory)).

## Command line

```
acquisition [--data-dir <path>] [--log-level <level>]
acquisition --check-tls
acquisition --report-crashes <on|off> [--data-dir <path>]
acquisition control [<tool> [<arguments>]] [--data-dir <path>]
acquisition mcp [--data-dir <path>]
```

| Option | Meaning |
|---|---|
| `--data-dir <path>` | The data directory, as above |
| `--log-level <level>` | How much the log holds, for this start only (see [Logging](settings-and-troubleshooting.md#logging)) |
| `--check-tls` | Prints the TLS backends Acquisition finds and exits without starting; the exit status is 1 when none supports SSL |
| `--report-crashes <on\|off>` | Stores whether [crash reports](settings-and-troubleshooting.md#crash-reports) are sent and exits without starting. The Windows installer runs this with what you chose there |
| `control`, `mcp` | Not options but other ways to run the program: they open no window, and call the Acquisition that is running. *New in 0.20*; see [Local control](local-control.md) |
| `--help`, `--version` | Show the options, or the version, and exit |
