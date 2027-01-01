# Scenario Harness

Status: **PROTOTYPE, for the maintainer to judge.** Not accepted, not a
spec. `tests/appdriver.h` is the driver, `tests/scenario.cpp` the
interpreter, `tests/acq_drive.cpp` the same language a line at a time for a
person or an agent, `tests/scenarios/` the files and
`tests/scenarios/README.md` the words. `tst_appexpansion` was removed for
its file, and of `tst_appsmoke` all but eight tests no file can say; the
steps of the release smoke list are files, which `RELEASE.md` names;
of `tst_applogin` the rules of the login went into two tables
(`tst_oauthmanager`, `tst_logindialog`) and what the login hands to the
application into files, and fifteen tests stay that no file can say. The last section proposes a live mode, of which nothing is built.

## The idea

A scenario is a text file, read by one compiled interpreter, that drives the
real `Application` (`tests/appfixture.h`: a temporary data directory, the
network answered from `tests/fixtures/scenes`) the way a user does, and says
at checkpoints what must then be shown. A new case is a file: nothing is
compiled and no name is written in CMake. Where the file lives says how often
it runs.

```
select Viper Suit
type 7 in price
check prices                     # typing alone saves nothing
press enter
check prices
  | item Viper Suit: b/o 7 chaos
```

The expectations are inline after `|`, not in a golden file beside: a tier
change is then one `git mv`, and an expectation is read where the story is,
which makes it harder to regenerate blindly.

## One rule: state comes by the real paths

A mutation run over `src/` (84 one-line defects) left five alive, all wiring
in the composition root, because fixtures do that wiring themselves:
`mainwindowfixture.h` connects `onTabRefreshed`, `appfixture.h` writes the
stash rows. So: **a scenario reaches a state the way a user does.** Items get
into the store by a refresh against scenes (`empty store`, then a refresh); a
later start is a `restart` over what the run left; a session id is typed into
its dialog. The interpreter connects no signal for the application. What the
fixture still seeds (the three cached tabs unless `empty store` is said,
the stored login unless `no stored token` is, `setting`) stands for an
earlier run and is the exception to shrink. What it seeds is a state a user
is in: the global store is made by the application's own start-up, at this
version, and the stored login is refreshed at the start, so a session is one
of a login in force (`tests/scenarios/README.md`). A state no user path reaches (a damaged store) is not a scenario.
Four files written to this rule kill all five survivors.

## The words

About 35 lines-that-do and 22 things a checkpoint prints are implemented
(`tests/scenarios/README.md`). Counted by reading the 107 scenario slots of
`tst_appsmoke` (28), `tst_applogin` (75) and `tst_appexpansion` (4), as they
were before any was removed:

- **12 as they stand**: the seven ported, `refreshSelectedKeepsTheView`,
  `automaticShopUpdateWaitsForACleanRefresh` and the other three of
  `tst_appexpansion`.
- **About 68 more with about 25 more words**: `login as <realm> <league>`;
  `scene` (which replies the account has, `poe2` among them); a note or a
  name set on a served tab; the price editor's type and currency; `hold`,
  `fail` and `silent` for any address; the token endpoint refusing, failing
  or kept back; the league list likewise; the browser coming back (with a
  code, a wrong state, a denial); `advance`; search tabs; a second selected
  row; a few more things to print (a marked field, the log, stored searches).
  Most of `tst_applogin` is these.
- **About 27 not**: five test a hand-run tool (`poe2Capture…`, the live
  record); about thirteen start on a store or a file no user path produces
  (#295, #521); one is a platform check (#799); one needs a hook on another
  thread (#610, left out of the port of `startsWithCachedItems`); the rest
  need a raw socket or an exact time.

The window suites' delta and selection pins (`tst_mainwindow`,
`tst_foldertree`; about 4,400 lines) are deliveries and a comparison of the
view, so the same words say them once `scene` exists; a seeded walk one
level down, on the controller, holds them more cheaply.

## The oracle

**Checkpoints.** `check <what>` prints one named thing and compares it with
the lines under it, once, on the settled application ("Time", below): they
are equal or they are not. `--update` rewrites the lines with what is shown,
at the same moment.

**Rules, held on every scenario after every line**: no request the script
does not answer; no secret (a token, a session id) in the log; no error
logged that the scenario did not expect; nothing Qt's model tester objects to
in the tree's model; no reset of that model inside a refresh; at the end no
dialog or browser address that no checkpoint printed. A scenario states its
exceptions and nothing else.

The two do different work. A transcript flags *change*: an update accepts a
wrong answer as readily as a right one, and the history of this repository
has goldens that pinned a defect. A rule flags *wrongness* and cannot be
regenerated. So the rules are where an invariant from AGENTS.md's "Must not
break" belongs, best of all as a check in product code that every scenario
then runs; and a transcript is for what only an example can say.

**Keeping a transcript small**, so that one UI change does not touch every
file: a checkpoint names what it prints (`row Viper Suit` is one line);
`tree changes` prints only what differs from the last full print; lists that
grow (requests, dialogs) print only what is new since the last checkpoint of
the same kind; `rows` leaves out the selection marks where a scenario selects
nothing. The ten regular files hold 157 expected lines.

## Three tiers, by directory

`regular/` runs in every `ctest`, a test per file, found by a glob.
`diagnostic/` is kept and run when asked, or on a schedule. Anywhere else is
ad hoc: an agent writes a file that fails before its fix and passes after,
and that file is the proof in the pull request; afterwards it is moved into
one of the two, or dropped because a broader file or a rule already fails
for it. Promotion and retirement are moves and deletions of data.

**Detail on demand.** A plain run prints `PASS`, or `FAIL` with the file's
line and the first lines that differ. `--trace` prints every line as it runs
with its requests, the log, the status bar and the tree, and with a
directory a picture of the window after each line. Same file, same
interpreter.

## Time and the order of replies

**Every line finds the application settled.** Before a line runs, and before
the end, the interpreter runs the event loop until it delivers nothing and
moves the application's clock to the next thing waited for on it, again and
again until nothing waits (`AppFixture::settle`). So everything the lines
before set off has happened; a checkpoint looks once; "nothing more is
asked" is a look at a settled application, not a sleep; and no word of the
format says how long to wait: `wait` is gone. What is still open at a line is
only what the script keeps back with `hold`, which is how a scenario looks at
a refresh on its way: `hold stash 3`, the refresh, `check rows`, `release`.

The clock is `ScenarioClock` (`tests/scenarioclock.h`): real time plus what
was skipped, handed to `Application` through the constructor that takes a
`RateLimit::Scheduler`. The limiter's spacing and waits and the shop's pauses
are on it. `src/ratelimit/` is unchanged, so **no ruling under
`network-redesign.md` is needed**: the limiter still reads the time of day,
and after a skip it waits longer than it must, never shorter.

| | Before | Now |
|---|---|---|
| The ten regular files, one after another | 11.9 s | 1.7 s |
| The same, eight side by side | 3.1 s | 0.4 s |
| One file | 0.12 s to 3.1 s | 0.06 s to 0.43 s |

The two files that needed a `wait` to be stable need none, and an update and
a run now look at the same moment. Each file ran 100 times without a failure.

What is outside the clock, and so not settled or skipped:

- **The stored items at login**, which another thread loads. The interpreter
  waits for them by name before the next line; it is the one such wait.
- **Timers of Qt's own**: the token's refresh timer and its expiry against
  the wall clock (`OAuthManager`), the automatic refresh (`ItemsManager`),
  the update check. No scenario here is about them. The login suite's are,
  and porting those wants the timers on the same scheduler, a change in
  `src/util/` and `src/itemsmanager.cpp` that no frozen text covers; then
  `advance <time>` is the word. It is not added while nothing needs it.
- **The window's debounces** are zero in every test (`src/ui/uidelays.h`).
- A scenario cannot show that something takes *at least* a time; that is a
  suite's, on the clock's `Now()`, as `tst_applogin` does it.

Reply order: `hold stash <n>` and `release` keep one tab's reply back
(`ScriptedNetwork::Answer::hold`). Holding any address and releasing one by
name is a small change to the test double.

## Isolation

A process holds one user session, and its owners are destroyed only once no
further event is processed (`appfixture.h`; network-redesign, "Shutdown and
task ownership"). Kept: the runner refuses more than one file per process,
CTest has one entry per file, a directory argument starts a process per
file, and `restart` ends the process and goes on with the rest of the file
in a new one over the same data directory.

## One driver, three front ends

Built. What does a line and what compares it are two things:

| Part | Where | What it does |
|---|---|---|
| The driver | `tests/appdriver.h` | Owns the application in its sandbox. `line(text)` does one line and answers: done or not, what a `check` shows, which rule is broken. `picture()` gives the window. It knows nothing of files, expected lines or Qt Test |
| The interpreter | `tests/scenario.cpp` | Reads a file, gives its lines to the driver, compares what is shown with what is expected, rewrites the file at `--update` |
| `acq_drive` | `tests/acq_drive.cpp` | Reads lines from standard input and prints the transcript |
| `acq_drive --mcp` | the same file | A Model Context Protocol server: tools that take lines and give transcripts |

**The transcript is a scenario file.** `acq_drive` prints a line that was
done as it was typed and what a `check` shows after `|`, which is how a file
holds it. So a session that found something is its reproduction, a file for
`regular/` can be written by trying it, and all ten regular files piped in
come out byte for byte (the `drive_transcript` test). What cannot be done is
a comment, and the session goes on: the driver refuses a row, a menu item or
a filter that is not there, where the fixture's helpers stop the process.

**The words are one table.** The driver dispatches on a table of the lines
and one of what `check` shows, each entry with its form and its meaning.
`help`, the tool `acquisition_words` and the refusals are printed from it, so
a word cannot be added without being listed.

**Two processes.** A process holds one user session, and `restart` ends it.
`acq_drive` therefore keeps the application in a second process, which it
starts again over the same data directory at a `restart`, and which reads its
input on a thread so that its event loop keeps turning. The first process has
no application: it blocks on its input. The MCP server's sandboxes are such
processes too, up to four, each under a name the agent chooses.

**The MCP server** speaks revision 2026-07-28 of the protocol, written by
hand on Qt's JSON classes: `server/discover`, `tools/list`, `tools/call`. That
revision keeps no state for a connection, so every call names its sandbox. A
client that opens with `initialize` is answered as revision 2025-11-25 says.
`src/util/mcpprotocol.h` has the protocol and lists what is left out, and
`tests/scenarios/README.md` has the tools and the configuration a client
needs. No client configuration is in the repository.

**Everything here is test code.** The three front ends link the test support
library, which holds the scripted network, the fixture and the door into
`Application` that only tests may use. None of it is installed or packaged.

### Where the sandbox ends

The driver reaches the application through `AppFixture`, in about seventy
places, for three different things:

- **The environment**: a temporary data directory, the scripted network, the
  clock that is moved so that no line waits. Nine of the 27 lines and four of
  the 23 things are about it and nothing else (`serve stash`, `hold`,
  `stored token`, `check api`); the tables mark them (`script`).
- **The hands**: finding a row, a menu item, a filter's boxes, and operating
  them with Qt Test's keys and clicks.
- **The door**: `ApplicationTestAccess`, for what has no widget to ask (is
  somebody logged in, the stored prices).

A second environment needs the first of these behind an interface (make the
application, settle, end) and the marked words in a table of the sandbox's
own. The hands and the door would be shared as they are. That split is not
made: there is one environment, and making an interface for one is guessing.

## Next: a seeded walk

The same words, chosen by a seed instead of written down, with the rules as
the only oracle (and "a refresh that changes nothing shows nothing new",
"what a restart shows is what was shown"). A failing seed prints its lines,
which are a scenario file. Designed for (an action is a line of text, a rule
needs no expectation), and a run repeats, since every line acts on a settled
application. Not built.

## What stays outside

- What an item is derived from a reply: `tst_golden`'s corpus, which reads
  every reply without a window.
- Store migration, and stores that are damaged or newer.
- Platform, packaging and build checks; the hand-run tools.
- Logic with many cases (filters, price parsing, rate-limit arithmetic). The
  mutation run found 26 defects that only unit and component suites caught,
  in 10 s; no tier replaced another.
- Orderings below the network (a completion inside a handler, a stop token):
  the worker's own fixture, which could read the same format.

## What gets worse

- **Diagnosis is coarser.** A red scenario names a line and a difference,
  not a function. `--trace` is the second step.
- **An update can bless a defect.** Expected lines must be read in review.
  The rules are the guard, and they cover a small part today.
- **A settled look sees no state in between.** What is shown for a moment
  and then replaced is seen only by a `hold` that stops the application
  there. (Before the clock, a checkpoint passed if its state was ever
  reached, and two files were flaky; that class is gone.) Which row is
  current at start still depends on when the tree gets the focus: `rows`
  prints no marks.
- **A format is a thing to maintain.** The driver and the interpreter are
  1,970 lines for eleven files, and the tool with its MCP server 1,100 more.
  It pays only if the suites it mirrors are then retired, or the tool is
  used; beside them it is more code.
- **Words leak the fixture**: `serve stash 2`, the three tabs, the one
  account. `scene` is the fix.
- **Lines are not the saving at this level.** The seven originals are 364
  lines of C++; their files are 100 lines that do something and 121
  expected. The saving is no compile, no registration, the rules for free.
- **A process each** is now most of what a file costs (0.06 s).

## Proposal: a live mode (not built; each point needs a ruling)

The sandbox answers "what does this build do". It cannot answer "what does
it do with my account", and it is of no use to somebody who wants an agent
to work on their real stash. A live mode is the driver over a real data
directory and the real API. Nothing of it exists. Six things have to be ruled
first, and they are not independent: 4 decides most of 5.

**1. Which data directory, and whose login.**
An account has one login: a second directory that logs in or renews the
token leaves the first one logged out. `live_capture` already has the rules
for a test program on real data (`tests/liveguards.h`): a directory the user
names in a local setting, never the platform's application-data location or
anything inside it, in which the user has logged in by hand; the tool never
authenticates, and stops when the stored token is not usable.
*Recommendation:* the same, reusing those refusals unchanged.
*Effect:* an agent can never open the installed application's data. The user
sets a live directory up once and logs in there, and while it holds the login
their own Acquisition may have to log in again. The driver must also never
remove a directory in this mode (today it removes the temporary one it made).

**2. What may write prices or post to the forum.**
Three kinds of line: those that look (`check`, `select`, `expand`, a
filter), those that change the user's store (a typed price, a setting), and
those that go out (`refresh` spends the rate limit; `Update shops` posts).
`live_capture` refuses a directory with a shop thread or auto-update on, so
that it cannot post at all.
*Recommendation:* the first live mode looks and refreshes, and refuses the
rest by a mark in the words' table, with the directory refused as
`live_capture` refuses it. No confirmation step yet. If writing prices is
wanted later, the confirmation must be the user's act on a channel the agent
does not hold: over MCP an elicitation, which the client puts to the user;
at a terminal a prompt on the terminal itself. It shows what would change
("3 prices: Viper Suit 5 → 7 chaos …"; "forum post of 41 items to thread
N") before anything is written.
*Effect:* at first an agent can read a real stash and cannot change a price
or a post. "User-authored prices are never dropped" and "prices set in the
game are never posted" hold because nothing is written.

**3. The rate-limit budget.**
The application's limiter keeps within the API's policies whoever presses
the button, but the counters are the account's (N37): what an agent spends,
the user waits for, and two programs on one account spend it twice as fast
without knowing of each other.
*Recommendation:* a budget given when the session starts, by default one
refresh, counted by the driver, which refuses a `refresh` beyond it; a
directory with auto-refresh on is refused (as the Path of Exile 2 capture
does); the start says in words that no other Acquisition may be running on
the account, since that cannot be checked.
*Effect:* an agent cannot loop on `refresh`, and a mistake costs one refresh.

**4. The window, or the core without one.**
*Replaced by #930 (ruled 2026-12-27):* the running application itself serves
tools on a local socket (`src/control`), reads beside the window and actions
through it.
The driver's words are a user's actions on widgets. `acquisition_core` links
no Qt Widgets, by rule, so on the core there is nothing to click: a headless
mode is another surface (items, searches and prices as data), not this
driver with the window hidden.
*Recommendation:* decide by purpose. For a developer's agent that must see
real data in the real window (a bug only one account shows), drive the
window: the driver as it is, with a second environment. For an agent that
acts for a user, design a small data-shaped tool set on `acquisition_core`
as its own piece of work; the two would share the protocol code and the idea
of a transcript, and little else. Do not make the window driver the product.
*Effect:* the first is perhaps a week and stays test code. The second is a
feature with its own design note, and the place to spend the care.

**5. What ships, and how.**
*Replaced by #930 (ruled 2026-12-27):* what ships is two modes of the one
`acquisition` executable, `control` and `mcp`, built from `src/`.
The test support library must not ship: it holds the scripted network and
the door into `Application`.
*Recommendation:* nothing ships from `tests/`. A developer's live mode stays
a hand-run tool beside `live_capture`. If the user-facing server is built,
it is built from `src/` (the JSON-RPC part of `acq_drive.cpp`, about 150
lines, moves to `src/util/`), as a second executable the installer carries
or as a mode of `acquisition`; `installer.iss` and the packaging workflows
change with it. One session a process and one login an account mean it
cannot run beside the window on the same account: it runs instead of it, or
the window itself serves, which needs another transport than standard input
and, with it, authorization.
*Effect:* nothing changes for users until a separate decision is made.

**6. Which rulings of `AGENTS.md` bind it.**
- *Credentials never reach the log.* In the sandbox a secret is declared and
  the driver looks for it. Real secrets are not declared, and what a tool
  returns goes to the model's provider: `check cookie`, `stored token`,
  `token posts` and `post` are refused in live mode, and `log` with them
  unless it is ruled otherwise.
- *The directory and the account are local settings.* What a live session
  shows names the user's tabs, characters and items. `--record` is refused
  inside the source tree, as `live_capture` refuses `--out`, and a live
  transcript is not a scenario file: the sandbox would not answer the same.
- *Never on a branch that changes the refresh or network code.* A
  developer's live mode checks as `live_capture` does, and refuses.
- *One user session per process*, *owners are destroyed after the event loop
  stops*, *every API request carries the transfer timeout*: the driver adds
  no path of its own; it presses the application's buttons.
- *Automatic shop submission only after a clean completed refresh*, and the
  pricing rulings: kept by ruling 2.
- *Data a user could want back is removed only by the user's own action.*
  Kept by ruling 1: no removal, and the handed-on mark of a `restart` is
  never written to a real directory.

**What live cannot keep.** The sandbox moves its clock, so every line finds
the application settled. Real time cannot be moved: a refresh under the rate
limit takes minutes. A live line must be able to answer "still running", and
a look must say whether a refresh is under way. That is a change to what a
line means, the one place where live is more than another environment.
