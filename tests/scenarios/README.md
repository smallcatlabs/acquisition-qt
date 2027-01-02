# Scenarios

A scenario is a text file that one compiled interpreter (`tests/scenario.cpp`)
runs on the real `Application` (`tests/appfixture.h`): a temporary data
directory, the network answered from `tests/fixtures/scenes`, everything else
the application's own. The interpreter reads the file and compares; what
each line does, what a checkpoint shows and the rules below are the driver's
(`tests/appdriver.h`), which knows nothing of files. `docs/design/scenario-harness.md` has the design and
what is not built yet. It is a prototype. A scenario of a suite that is a
file here is removed from the suite, once the file is shown to fail for what
it failed for (`tests/mutation`): `tst_appexpansion` is gone whole, and of
`tst_appsmoke` all but what a file cannot say.

## Where a file lives is how often it runs

| Directory | Runs | For |
|---|---|---|
| `regular/` | every `ctest`, as `scenario.<file name>` | what a pull request must not break. The steps of the release smoke list are files here, and `RELEASE.md` names them: the `smoke_list_names` test fails when one it names is moved away |
| `diagnostic/` | when asked: `acq_tests scenario tests/scenarios/diagnostic` | kept to look closer once something is red, or to run on a schedule |
| anywhere else | when asked | a scenario written to reproduce one defect: the proof in its pull request. Afterwards it is moved into one of the two, or not kept |

Moving a file changes its tier. No file is named in CMake; a new file in
`regular/` is found the next time the build runs, and nothing is compiled.

## Running one

```sh
export QT_QPA_PLATFORM=offscreen
acq_tests scenario tests/scenarios/regular/typed-price-is-saved-on-enter.scenario
```

- Plain: one line, `PASS` or `FAIL`; a failure names the line of the file and
  the first lines that differ (`-` the file, `+` now).
- `--trace`, or `ACQ_SCENARIO_TRACE=1`: every line as it runs, then every
  request made, every line logged at info and above, the status bar and the
  tree. `--trace=<directory>` also saves a picture of the window after each
  line, in a directory of that one named after the file.
- `--update`, or `ACQ_UPDATE_GOLDEN=1`: rewrites the expected lines with what
  is shown now. Read the diff before committing it: an update accepts whatever
  the application does, right or wrong.
- A directory in place of a file runs each `*.scenario` in it, a process each.

## Before a build: `scenario_lint.py`

`tests/scenario_lint.py` reads a file against the words below and runs
nothing, so it needs no build:

```sh
python3 -I tests/scenario_lint.py tests/scenarios/regular/typed-price-is-saved-on-enter.scenario
```

- With no file it reads every file under `tests/scenarios`. That is the
  `scenario_lint` test, which the required check runs before it builds.
- It reports every mistake it can see, not the first: a line that is no
  word of the tables below or is not written in the word's form, a `check`
  of a thing that cannot be shown, a line on the wrong side of `start`,
  expected lines that follow no `check`, a file that holds the steps and the
  expected lines of another.
- It reports a `setting` whose key `AppSettings` does not name
  (`src/appsettings.h`).
- It reads the words from the two tables the driver dispatches on
  (`tests/appdriver.cpp`), as `help` does, so a word added there needs no
  change to it.
- What only the running application knows it cannot see: `select Vyper
  Suit` passes it, and fails when the file runs.

## A line at a time: `acq_drive`

`acq_drive` (`tests/acq_drive.cpp`, built by the default build) is the same
language typed by hand, or by an agent: it reads lines from standard input,
does each on the application in its sandbox when it arrives, and prints what
a scenario file would hold.

```sh
build/dev/tests/acq_drive --record session.scenario
```

Typing `start`, `login`, `expand all`, `check row Viper Suit` and
`select Vyper Suit` prints, and records:

```
start
login
expand all
check row Viper Suit
  | Viper Suit Loricated Ringmail
# not done: select Vyper Suit
# ! the tree shows no such row
```

- The transcript is a scenario file: `acq_tests scenario session.scenario`
  runs it. So a session that found something is its reproduction, and a file
  for `regular/` can be written by trying it out. A scenario file piped in
  comes out as it is, with what is shown now in place of its expected lines.
- A line that cannot be done is printed as a comment with the reason, and so
  is a rule that a line broke; the session goes on. It ends with 1 if there
  was any, else 0.
- `help` lists the words, from the tables the driver dispatches on.
  `picture <file.png>` saves the window. `--show` puts the windows on the
  screen; without it they are drawn off it.
- A `check` of something that grows (`api`, `dialogs`) shows what is new since
  the last look at it, as in a file.

## For an agent: `acq_drive --mcp`

With `--mcp` the same tool is a Model Context Protocol server on its standard
input and output, so an agent's client can start it and drive the application
without a shell. It serves the sandbox only: no real account, no real data
directory.

| Tool | Takes | Gives |
|---|---|---|
| `acquisition_do` | `sandbox`, `lines` | does the lines, in order; the transcript, as above |
| `acquisition_look` | `sandbox`, `what` | what `check <what>` shows, as plain text; `transcript` is the session so far as a scenario file |
| `acquisition_screenshot` | `sandbox` | the window, as a PNG |
| `acquisition_words` | | the words, as `help` lists them |
| `acquisition_reset` | `sandbox` | ends that sandbox; its name starts a fresh one |

`sandbox` is a name the agent chooses. `acquisition_do` starts a sandbox the
first time it is given a name, and the sandbox lives until it is reset or the
server ends; up to four at once, each an application in a process of its own.
The protocol's current revision keeps no state for a connection, which is why
every call names its sandbox.

A line that cannot be done, or a rule a line broke, makes the tool's result an
error that holds the transcript, so the agent reads why and goes on.

To install it, give the client the command. Most clients read this form; put
it where yours keeps its servers, with the path of your build:

```json
{
  "mcpServers": {
    "acquisition": {
      "command": "/path/to/acquisition-qt/build/dev/tests/acq_drive",
      "args": ["--mcp"]
    }
  }
}
```

Add `"--show"` to the arguments to watch the windows while the agent works.
On Windows the server needs Qt's `bin` directory on its `PATH`, as the tests
do. The repository holds no client configuration: installing it is yours to
do.

The server speaks revision 2026-07-28 of the protocol, and 2025-11-25 to a
client that opens with `initialize`. `src/util/mcpprotocol.h` says what of the
protocol is left out; `tests/test_drive_mcp.py` (the `drive_mcp` test) speaks
both to it.

## The file

One line does one thing. `#` begins a comment. A line `check <what>` is a
checkpoint; the lines after it that begin with `|` are what it expects, and
none means it expects nothing.

No line says how long to wait. Before each line, and before the end, the
application is let settle: everything the lines before set off has happened,
with the waits on the application's clock skipped (`AppFixture::settle`). A
checkpoint looks once, and what is shown equals what is expected or the
scenario fails. To look while a refresh is on its way, keep a reply back
with `hold`.

State is reached the way a user reaches it: a refresh into an empty store, a
price typed, a `restart`. The two lines that write a store a user could not
have left say so: `data of version`, `damage stored stash` and `write user
store as a later version`. Two lines stand for a timer of the application
that runs for hours, and say so too: `login refresh is due` and `auto refresh
is due`.

A scenario starts where a user of an installed, signed-in Acquisition is,
unless it says otherwise:

- The data directory is one this version made and used last: its global
  store was made, and the version recorded in it, by the application's own
  start-up (`AppFixture`), so the start makes no backup and says nothing of
  one. A scenario about the data of an earlier version says `data of version`.
- A login an earlier run stored is refreshed as the application starts, so
  `login` starts a session of a login in force, and the status bar says
  nothing of the login. A scenario about the login names its tokens (`stored
  token`, `serve token`); one that starts with nobody signed in says `no
  stored token`, and then `login` is refused, as the login window offers
  none: sign in with `click Authenticate` and `browser returns`.

Before `start` (what the application starts over):

| Line | Meaning |
|---|---|
| `empty store` | no account data: what is shown later came by a refresh. Without it the store holds the scene's three tabs, written by the fixture. The global store stays, with its version and the stored login: the user has signed in here and never logged in |
| `scene poe2` | a session of the realm `poe2`, which serves characters and no stashes (#643), in place of the three tabs; the store holds its list of characters |
| `data of version <version>` | the data directory is one that version of Acquisition used last: a start backs it up (#292) |
| `setting <key> <value>` | a line of `settings.ini` |
| `stored token <name>` | the login an earlier run stored is this token, for a scenario that names it afterwards (`<name access>`, `<name refresh>`). Without the line one is stored all the same (`<kept access>`), and the token endpoint grants `<renewed access>` for it |
| `no stored token` | nobody is signed in: no run stored a login, or the one it stored has ended |
| `serve token <name>`, `serve token <name> as <account>` | the token endpoint grants this token, to the fixture's account or to the one named (also after `start`) |
| `serve token refusal`, `serve token failure` | the token endpoint refuses the login (HTTP 400, `invalid_grant`), or cannot be reached (also after `start`) |
| `hold newer version <version>` | the check for updates made at every start finds that version, and its answer is kept back until `release`, which may come before the login or after it |
| `secret <name> <value>` | a text that must never be logged; write it `<name>` afterwards |
| `start` | builds the application; the login window is shown |

After `start`:

| Line | Meaning |
|---|---|
| `login` | what the login window does once Login is pressed, for the login in force, then the load of what the store holds. Refused while no login is in force, or while the one in force is another account's than the scene's |
| `click <button>` | a button by its text, once it is enabled (`click Login`) |
| `choose <entry> in <list>` | `league`, `realm`, `theme`, `view`, `trade league`, `price type`, `price currency`, or a list of the search form by its caption (`Type`, `Priced`) |
| `select <row>` | the first row whose name contains the text |
| `select shop history <n>` | the nth row of the update history window, from the top |
| `expand <row>`, `collapse <row>`, `expand all`, `collapse all` | the tree |
| `type <text> in <field>`, `clear <field>` | `price`, `<filter> min`, `<filter> max`, or `Type`, the list of the search form that takes text; replaces what the box holds |
| `press enter` | in the box typed in last |
| `open group <heading>` | a group of the search form |
| `name search tab <n> <name>` | renames the nth search tab from the left, as **Rename Tab** of the menu a right-click on the tab opens does |
| `menu <item>` | a menu item by its text, the tree's context menu included; an item that is off is refused |
| `answer <text>` | for the dialog the next `menu` or `click` line opens to ask for a text: `answer <a trade link>`, then `click Import Trade Link` |
| `refresh <menu item>` | the menu item, and a refresh must then end; `menu` where a reply is kept back |
| `serve stash <n> without <item>`, `serve stash <n> with note <note> on <item>`, `serve stash <n> as <text>`, `serve stash <n>` | what the API answers for a tab from now on: an item gone, an item priced in the game by a note, any text, the tab's own reply again |
| `serve stash <n> named <name>` | the tab renamed in the game: in the list and in its own reply, until it is named again |
| `serve list without <name>` | the tab, or the character, of that name deleted in the game: no list the API serves holds it from now on |
| `serve list with <name> flagged <flag>` | the character of that name flagged in the game, as `deleted`, `expired`, `current` or `ruthless`: its entry in every list the API serves from now on has the flag, as the game sends one (`"deleted": true`). No captured reply has `deleted` or `expired`, which is why a line writes them |
| `hold stash <n>`, `hold game data`, `release`, `release game data` | keeps that tab's reply back, or what the game data's server of the session's game says its version is, until released: all of them, or only the game data's. A session whose first game data is kept back shows no items until then |
| `serve game data version <version>` | what the game data's server of the session's game says its version is: another than the one saved, and the files are downloaded (also before `start`; a new process answers as the first did until it is written again) |
| `damage stored stash <n> unreadable`, `damage stored stash <n> outdated` | before `login`, for a scenario about a store that lost a tab (#518, #521): the tab's stored reply cannot be read, or is of an earlier payload version. Nothing a user does leaves a store so, which is why the line says it |
| `serve forum`, `serve forum signed out` | the captured forum pages |
| `browser returns` | the user has approved in the browser, which comes back with a code: a request over the loopback to the login's own listener, at the address the browser was sent to last. The code is a made-up one, written `<code>` afterwards |
| `reject stash list once` | the API answers 401 to the next request for the stash list, once |
| `login refresh is due` | the login's refresh timer, set for the hours a token lives, fires now |
| `auto refresh is due` | what the automatic refresh's timer does when it fires, now |
| `write user store as a later version` | before `login`, for a scenario about data a later version of Acquisition wrote (#295): the account's store gets a version this one does not know |
| `expect log <text>` | an error line this scenario is about |
| `restart` | quits and starts again over the same data directory, in a new process, with the script as at `start` |

What a checkpoint can print:

| `check ...` | Prints |
|---|---|
| `tree` | name and price of every visible row, as `tests/viewtranscript.h`; then, in brackets, what the list says while nothing is downloaded |
| `rows` | the same without the marks of the selection and the current row, for a scenario that selects nothing: which row is current at a start depends on when the tree got the focus |
| `tree changes`, `rows changes` | the lines that differ from the last `check tree`, or `check rows` |
| `row <name>` | one row |
| `boxes` | the check box of every visible row that has one (a tab, a character, a folder), before the row's name: `ticked`, `empty`, or `partly filled`, which is a tab that is always refreshed or a folder whose tabs are not all alike |
| `status`, `editor`, `menus`, `menu <title>`, `list <list>` | the status bar; the price editor, or that it is not shown; the menus of the menu bar; a menu's entries, one that is off marked `(off)`, and `menu item list` for the menu a right-click on the item list opens; a list's entry |
| `search tabs` | the search tabs above the item list, as each is labelled, the one shown after `>` |
| `shop history` | the update history window, once `menu Update history...` opened it: its rows without their time, the marked one after `>`, and what the window says of that one |
| `backups` | the backups in the data directory; whether the status bar says what they use; how often the log said it |
| `field <field>` | what a box holds (`price`, `<filter> min`, `<filter> max`, `Type`), and after `!` what it says of it where it marks it as wrong |
| `prices` | the prices in the user store on disk |
| `api`, `website`, `game data`, `post <fields>`, `token posts` | requests made since the last checkpoint of the same kind. `website` leaves out the posts to the token endpoint, which is on the same host: `token posts` prints those. Of a code exchange, the verifier is printed as whether the challenge in the browser's address was made from it, and the redirect address as whether it is the one the browser was given |
| `refresh` | how each refresh since ended: `clean`, `completed, 1 skipped`, `failed` |
| `dialogs`, `browser` | what opened since. A message box is printed as what it says, without its title, which it has not on macOS. The address of a login is printed in parts, with `<state>`, `<challenge>` and `<port>` for what is another at every run |
| `listener` | whether the login listens for the browser to come back: `open` or `closed` |
| `login`, `session`, `stored token`, `cookie`, `clipboard` | the login window, with `(off)` after a button that cannot be pressed and `(not shown)` after an error that is hidden; who is logged in; the stored login; the POESESSID; the clipboard |
| `theme`, `icon` | the theme whose style sheet is in force; whether the picture of the selected item is shown, or what stands in its place |
| `control <tool> [arguments]` | what a tool of the local control (`src/control`, `docs/user/local-control.md`) answers, called over the socket of the data directory as `acquisition control <tool> [arguments]` calls it: its text, after `(the tool could not)` where it failed; the sentence that nothing answers, where the control is off or nobody is logged in. A tool that acts is called by this line too: it prints the tool's answer, and what the tool set off has happened before the next line, as after any line. A trade link in an answer is printed with the search it holds, between `<` and `>`, in place of the id at its end: the id is that search gzipped (T36), and its bytes differ with the zlib Qt was built on. The time a place's row says its items were fetched at (`fetched`), and the time the last refresh ended at (`last_refresh_ended`), is printed as `<just now>`, where it is written as a row writes one and lies in the ten minutes before the checkpoint; any other is printed as it is. A tool is tested by a file with this line |
| `log` | the lines logged at info and above since the last look. For reading with `acq_drive`, where the transcript holds it as comments; a file cannot expect it, since a line may hold a path or a time |

## What every scenario is held to

After every line: no request the script does not answer; no secret in the log;
no error logged that no `expect log` names; nothing Qt's model tester objects
to in the tree's model; no reset of that model inside a refresh. At the end:
no dialog and no browser address that no checkpoint printed. A scenario states
only what it is about.

A refresh is one the worker accepted, from its `refreshStarted` to its
`refreshFinished`. The first filling of the tree may reset the model, and is
inside none: a refresh asked for while the stored items load starts after it.
