# Mutation check

A gauge of whether the tests still notice a bug. `mutants.toml` holds bugs of
one line ("mutants"), written from reading the application: a connection left
out, a comparison inverted, two values swapped. `mutate.py` puts each into
`src/` alone, builds, runs the whole suite and writes down what failed. A
mutant that fails something is **killed**; one that fails nothing **survived**.

It is a hand-run diagnostic: `ctest` and the workflows never run a mutant. Its
use is a pull request that retires, merges or speeds up tests: what was killed
before it must be killed after it. Tests only have to flag that something is
wrong, and this says whether they still do.

What `ctest` does run is `--check`, as the test `mutation_data`: it builds
nothing, and fails when the files here no longer fit the tree ("Reading the
result"). So a pull request that changes a line a mutant aims at, or renames
a test the baseline names, brings the mutant or the row up to date.

## Running it

It needs Python 3.11, a POSIX system, a tree with nothing uncommitted, and
`build/release` configured and built (`--preset dev` uses `build/dev`).

```sh
python3 -I tests/mutation/mutate.py --compare tests/mutation/baseline.tsv  # all: more than an hour
python3 -I tests/mutation/mutate.py UI04 pricing src/shop.cpp --verbose    # some: by id, area, kind or file
python3 -I tests/mutation/mutate.py --check                                # is the data right; builds nothing
python3 -I tests/mutation/mutate.py --read <result> --compare <older one>  # runs nothing
```

Each mutant costs an incremental build and a run of the suite, `--jobs <n>`
tests at a time; the baseline's line `# <n> mutants in <s> s` is what all of
them took last. The file is put back after each, and the tree built again at
the end, also on an interrupt. A run killed outright can leave a mutant in the
tree; the next run refuses to start and names the command that restores it. A
mutant in a file the configuration leaves out (STO08 with
`-DACQ_LEGACY_IMPORT=OFF`) changes nothing, and survives.

A run leaves the test `mutation_data` out of the suite. That test reads the
tree as it is: it would call every mutant stale while the mutant is in the
tree, and so count it killed, and it fails for a mutant just added until its
row is in the baseline.

## Reading the result

1. What it prints, which is usually enough: how many were killed, the ids
   that were not, and with `--compare` every mutant whose status changed and
   every mutant still killed, but by no test of a tier that killed it before.
   The tiers: `app` (the whole application: `scenario.*` and the suites built
   on `tests/appfixture.h`), `window` and `data`, each with its suites named
   in `mutate.py`; `unit` (every other suite), `check` (no suite). The exit
   code is 1 when a mutant killed in the older result is not killed now.
2. `--verbose`, or the result file (`build/<preset>/mutation/result.tsv`): for
   each mutant, the CTest entries and Qt Test functions that failed, and the
   entries that crashed or timed out.
3. `build/<preset>/mutation/<id>.log`: everything that mutant's run printed.

A `stale` mutant's `old` text is not in the file exactly once: the code it
aims at changed. Write the same bug into the new code, or remove the mutant.
An `invalid` one did not build.

`baseline.tsv` is the result of all mutants at the commit its first line
names; a pull request that changes what kills what on purpose copies its
result over it, and one that ran only some of them copies those rows and says
at the end of the file which and at what commit. All are killed in it but
the nine joins below. A mutant whose `entries` column holds one name hangs on
that entry alone: the thinnest places. Most of those are item mutants that only the golden files
of `tst_golden` notice, so a golden file rewritten without being read lets
them through.

`--check` says whether these files still fit the tree, and exits with 1 when
they do not. It refuses a stale mutant; a mutant with no row in the baseline,
or with two; a row of a mutant that is gone; and a row that names a CTest
entry or a test function that `tests/` no longer has, which a comparison
would count as a test that still fails; and a tier of `mutate.py` that names
a suite `tests/` no longer has. Each line it prints says what to do.

## The joins nothing notices

`CON01` to `CON63` are one mutant for each place where two components are
joined: a `connect`, or a call that hands one component's value to another,
in `src/application.cpp`, in `src/ui/mainwindow_bridge.cpp` and one level
out. A suite below the application calls the slot itself, or makes the
connection itself, so it passes when the application leaves the join out:
only a test of the whole application can fail for it. Nine survive. They are
in the baseline as survived, so that a comparison says when one is closed,
and each waits for something a scenario cannot say yet:

| Mutants | What nothing notices | What a scenario lacks |
|---|---|---|
| `CON09`, `CON18`, `CON39` | a sub-tab of a map or unique tab that is gone from the game: its rows while the refresh runs, and its stored reply | a scene with such a tab (`tests/fixtures/scenes` has the replies) |
| `CON40` | the window is not told that a refresh failed | a reply that makes a refresh fail |
| `CON60`, `CON61`, `CON62` | the rate limit window lists no policy, no queue and no pause | a check of that window; its queue and its pause are filled by timers that no test setting shortens |
| `CON33` | the window is given another folder than the application's (the log it names, the backups it opens) | `check browser` for an address that is a folder |
| `CON11` | the currency overview is never brought up to date | left as it is: `AGENTS.md`, "Pricing and shop" |

## Adding a mutant

Add a record to `mutants.toml` (its first lines say what each field is): one
change, in one file under `src/`, chosen from the application and not from the
tests. It has to build with `-DACQ_WERROR=ON`, so a parameter left unused gets
`Q_UNUSED(<name>);`. Run it by its id, and add its row to the baseline.

## What it cannot show

- **That the tests are enough.** Some 250 bugs in 42,000 lines: a share of
  them is good to about 6 points either way, and tests that kill them all cover
  this sample, not the bugs to come. A result says "no worse at these", no more.
- **Other kinds of bug.** One author's idea of a plausible one-line bug: no
  missing feature, no bug in two places, no race, nothing slow, nothing in a
  header, a `.ui` file, CMake or a workflow. No mutant is in `gunzip`,
  `networkcapture`, `stopsleep`, the timer scheduler, `globalstore`,
  `legacydatastore`, `logging`, `databackup`, `datadirlock`, `updatechecker`,
  `imagecache`, `currencymanager`, `modsfilterform`, `itemtooltip` or
  `main.cpp`, so their suites kill nothing here.
- **The worth of tests that guard something else.** The source checks, the
  suites that pin Qt and the tools, and what only Windows, macOS, another
  compiler or a sanitizer shows, cannot fail for a mutant.
- **Diagnosis, or chance.** A failure counts whether or not it points at the
  cause, or was chance. A crash hides the functions after it.
