# Scenario Harness

Status: **PROTOTYPE, for the maintainer to judge.** Not accepted, not a
spec. `tests/scenario.cpp` is the interpreter, `tests/scenarios/` the files
and `tests/scenarios/README.md` the words. Nothing was removed for it: the
suites it was ported from still run beside it.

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
`mainwindowfixture.h` connects `OnTabRefreshed`, `appfixture.h` writes the
stash rows. So: **a scenario reaches a state the way a user does.** Items get
into the store by a refresh against scenes (`empty store`, then a refresh); a
later start is a `restart` over what the run left; a session id is typed into
its dialog. The interpreter connects no signal for the application. What the
fixture still seeds (the three cached tabs unless `empty store` is said,
`stored token`, `setting`) stands for an earlier run and is the exception to
shrink. A state no user path reaches (a damaged store) is not a scenario.
Four files written to this rule kill all five survivors.

## The words

About 35 lines-that-do and 22 things a checkpoint prints are implemented
(`tests/scenarios/README.md`). Counted by reading the 107 scenario slots of
`tst_appsmoke` (28), `tst_applogin` (75) and `tst_appexpansion` (4):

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
- **A format is a thing to maintain.** The interpreter is 1,300 lines for
  eleven files, perhaps 1,800 with the words listed above. It pays only if
  the suites it mirrors are then retired; beside them it is more code.
- **Words leak the fixture**: `serve stash 2`, the three tabs, the one
  account. `scene` is the fix.
- **Lines are not the saving at this level.** The seven originals are 364
  lines of C++; their files are 100 lines that do something and 121
  expected. The saving is no compile, no registration, the rules for free.
- **A process each** is now most of what a file costs (0.06 s).
