# Your data

Everything Acquisition writes goes into one data directory.
[Where your data lives](getting-started.md#where-your-data-lives) says where it
is on each system. This page says what is in it, how it is backed up, and what
to do when you change versions.

## What is in the data directory

| File or folder | What it holds |
|---|---|
| `settings.ini` | The options from the login window and the menus, and the POESESSID |
| `log.txt` | The log (see [Logging](settings-and-troubleshooting.md#logging)). A log that has grown to 10 MB is set aside under a numbered name, and up to twenty are kept |
| `data/` | Your data: one SQLite database for each account, `userstore-<account>.db`, with its items, prices, search tabs and each league's settings (the forum shop, the tabs **Refresh checked tabs** fetches, and the currency); and one file with a long name of letters and digits that holds the stored login |
| `cache/` | The item images Acquisition has downloaded |
| `artwork/` | The [game's artwork](settings-and-troubleshooting.md#settings-menu), if you have downloaded it |
| `repoe/` | The [game data](settings-and-troubleshooting.md#game-data) Acquisition has downloaded |
| `backups/` | Copies of `data/` made when the version changed (see [Backups](#backups)) |
| `control/` | The socket of [local control](local-control.md), while it is switched on; not on Windows |
| `sentry-native-db/` | What the crash reporter keeps, while **Report crashes with Sentry.io** is on |
| `acquisition.lock` | Present while Acquisition runs (see [One Acquisition for a data directory](#one-acquisition-for-a-data-directory)) |
| `buyout-import-<time>.xlsx` | A plan of **Buyouts → Recover legacy buyouts…** (see [Recovering prices from old versions](pricing.md#recovering-prices-from-old-versions)) |

On Windows the installer also keeps a folder `installer-logs` there.

`data/` can also hold a file for each account and league from a version before
0.19, named by a hash of the two: see
[League settings from before 0.19](#league-settings-from-before-019).

## Your sign-in is stored there

Your sign-in is in the data directory unencrypted: `settings.ini` holds the
POESESSID, and the file of the stored login in `data/` holds the OAuth token.
Every backup in `backups/` holds a copy of that token too. Anyone who can read
those files can act as your account, so do not share `settings.ini`, `data/`,
`backups/` or the whole directory, and turn off **Remember me** on a computer
you share.

## Deleting things

Acquisition deletes none of your data by itself. What you can delete:

- `cache/` loses only the cached item images, which are downloaded again.
- A backup in `backups/` you no longer want (see [Backups](#backups)).
- `repoe/` is downloaded again at the next login; the window waits for it
  (*Waiting for the game data*).
- `data/` forces a full re-download and loses your prices, your stored login,
  your search tabs and each league's settings. Do not delete it to fix a
  problem before you have a copy.

## One Acquisition for a data directory

Only one Acquisition at a time can use a data directory. A second one started
on the same directory says so (*Acquisition is already running with this data
directory*), shows what holds the lock and where the lock file is, and exits.
The running one keeps a lock file, `acquisition.lock`, which is removed when
it closes. One left behind by a crash on the same computer is taken over at
the next start. One written on another computer (a shared or synced data
directory) or one that cannot be read is not: if you are sure no Acquisition
is using the directory, delete the file named in the message.

To run two at once, give one of them a directory of its own with `--data-dir`
(see [Where your data lives](getting-started.md#where-your-data-lives)). It
then has a login, prices and searches of its own.

`acquisition control` and `acquisition mcp` ([local control](local-control.md))
are not a second Acquisition: they take no lock and write nothing to the
directory.

## Backups

A version of Acquisition other than the one that last used the data directory
first copies the files in `data/` into `backups/data-backup-<that version>/`,
before it opens any account. That start says how much space the backups use,
in the log and at the right of the status bar (*Backups use 512.3 MB*); click
it to open the folder. **Settings → Open backups folder** opens it at any
time.

Acquisition never deletes a backup. Each one is a full copy of `data/`, so
they add up over many versions: delete the ones you no longer want from
`backups/` yourself.

**Going back to a backup.** Quit Acquisition and rename `data/`, for example
to `data-old/`. Then copy the backup's folder to where `data/` was, name the
copy `data`, and start the version that made the data in it. Do not copy the
backup's files over those in `data/`: a file the newer version left there,
such as one ending in `-wal`, can damage the database you put back. Delete
`data-old/` once everything is there; it holds your sign-in too.

**Names.** If the folder `data-backup-<version>` exists already, the new one
has `-1`, `-2` and so on, up to `-20`, at its end; when all of those are
taken, no copy is made, the log says so, and Acquisition goes on. Where the
earlier version is not known, the folder is `data-backup-UNKNOWN-VERSION`.

**Complete and incomplete copies.** The files are copied into a folder whose
name ends in `.partial`, which takes the backup's name once every file is
copied, so a folder under a backup's name is a complete copy. A `.partial`
folder left when Acquisition was stopped while copying is not complete;
Acquisition leaves it alone, and you can delete it.

**When the copy cannot be made**, for example because the disk is full or
Acquisition may not read `data/` or write to the data directory, what was
copied is removed, the log says what failed, and the login window refuses
every **Login** with a message that begins *The data of an earlier version of
Acquisition could not be backed up* and names the data directory. No account
is opened until the backup is made. Free some space or fix the permissions,
then quit Acquisition and start it again; it tries the backup again at every
start until it is made.

**From older versions.** Earlier versions made the `data-backup-` folders
beside `data/`. The first start that makes a backup moves them into
`backups/`; one whose name is already taken there stays where it is, with a
line in the log. Those older backups were not checked when they were made, so
look inside one before relying on it. A `data-backup.unfinished/` folder that
such a version left beside `data/` is an incomplete copy, and you can delete
it.

## Going back to an earlier version

A newer version of Acquisition can change how an account's data is stored, and
an older one then cannot read it: its login window says *The data for this
account was written by a newer version of Acquisition*, and changes nothing in
the file.

Version 0.20, its betas included, changes the data of each account you log in
to with it, because it stores your search tabs there. Versions 0.18.10 to 0.19
do not open that account's data afterwards; 0.18.12 and 0.19 say so in the
login window. To return to one of them you need
the copy of `data/` from before: the [backup](#backups) that 0.20 made at its
first start, put back as that section says. What you did in 0.20 since, your
prices included, is not in that copy.

To try a beta without that risk, run it with a data directory of its own (see
[Where your data lives](getting-started.md#where-your-data-lives)).

## League settings from before 0.19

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

### When the old file cannot be read

Login is refused when that old file cannot be read. The message begins *The
settings of this account for this league ... could not be opened or read* and
names the file: it is damaged, is not an Acquisition database, or could not
be opened, and the log says why. Neither it nor the account's database is
changed, so Acquisition tries again at your next login.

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
   0.19 or later already. Then give 0.18.12 a copy of the file instead: make a
   new folder with a folder named `data` in it, copy the file into that
   `data`, start 0.18.12 with `--data-dir <the new folder>`, and log in to the
   same account and league.
3. Note the thread numbers under **Shop → Forum shop thread...** and copy the
   template from **Shop → Edit Shop Template**. If 0.18.12 refuses the file
   as well, nothing of it can be read this way.
4. Quit, move the file out of your `data/`, start the new version and log
   in. Enter the threads and the template, tick the tabs for **Refresh
   checked tabs**, and set your currency ratios again. The currency history
   of the file is not brought over.

## Directories of older versions

- **Linux, before 0.18.12.** The data directory was named after the AppImage
  file, as that file was called on your disk:
  `~/.local/share/acquisition-0.18.11-x86_64.AppImage` for the file of
  0.18.11 as it was downloaded, and `~/.local/share/acquisition.appimage` for
  one you had renamed to `acquisition.appimage`. So each release started
  empty. `ls -d ~/.local/share/acquisition*` lists the directories there are.
  To keep your data from such a version, close Acquisition and copy that
  directory's contents into `~/.local/share/acquisition`.
- **macOS, before 0.18.12.** The directory was
  `~/Library/Application Support/Acquisition`. On a standard
  (case-insensitive) volume that is the same folder and nothing changes. On a
  case-sensitive volume it is a different one: close Acquisition and copy its
  contents into `~/Library/Application Support/acquisition`.
- **`network_cache/`.** Earlier versions kept this folder of downloaded web
  replies, in the default directory even when `--data-dir` named another one.
  Acquisition no longer writes it and deletes it from the data directory it
  starts with. If you only ever ran with `--data-dir`, an old `network_cache/`
  may remain in the default directory; it is safe to delete.
