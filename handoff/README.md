# Handoff: item memory and item facts for 0.21 (#1003)

Written on 2026-12-30 for a session that continues this work on another
machine. This branch (`handoff/1003-item-memory`) carries only these two
files. It is not for merging: delete it when the work has moved on.

Read `AGENTS.md` first. Then #1003 and its comments, which are the record of
this work: the targets, the baseline, the design for modifiers and each
step's result. This file says where things stand, what is decided, what
waits for the maintainer, and what did not travel with the repository.

## Where things stand

`develop/0.21` is at `b60bdf4c`. Everything below is merged into it; no pull
request is open and no branch holds unmerged work.

| Pull request | What |
|---|---|
| #986 to #993, #996, #997, #1000, #1001 | The local control for 0.21 (#985, #994, #995, #998, #999) |
| #1004 | Step 2 of #1003: the list of differences between a row and its filter (`shared-key` rule, three known ones in `tests/fixtures/golden-known-violations.txt`) |
| #1005 | Step 1 of #1003: `items_benchmark` (`BUILD.md`, "The items benchmark") |
| #1006 | A modifier line is read apart from the filing of it (`ReadModLine`) |
| #1007 | Modifier lines by id: `ModLineTable`, `ItemModLine`, `ModSum`, a matcher the search owns |

The issues #985, #994, #995, #998, #999 and #1003 stay open until 0.21
reaches master. #1002 (two differences of a column and its filter) waits for
the maintainer's ruling; recommendations are on it.

## What the work is

#1003: an item has one description, read by columns, filters and the local
control, and it holds for a million items. Rulings so far:

- **Soft targets:** a million items within 1 GB, a refilter within 100 ms.
  Simplicity and understandability weigh against speed and memory; look for
  designs that win on both. Accounts ten to a hundred times the
  maintainer's are the design point.
- **Refactoring core components is welcome** where there is a clean,
  idiomatic, modern way.
- **Modifiers came first**, by the design recorded on #1003 ("The design for
  modifiers"). The rest of the order proposed there is a proposal, not a
  ruling.
- **The end of it for the local control** is one way to ask for items: the
  `items` argument of the tool `items` goes, and `id` comes back as a filter
  key. Not started.

## Measured, at a million items

The replies of one real account (26,122 items, 20,591 distinct modifier
lines), filled to 1,000,134, `items_benchmark`, Release, one core:

| | Before #1006 | At `b60bdf4c` | Target |
|---|---|---|---|
| Heap in use for an item | 5,489 B | 3,744 B | about 1,000 B |
| Heap in use after the load | 5.3 GB | 3.6 GB | 1 GB |
| Load | 15.2 s | 10.6 s | none set |
| A refilter by one row of a modifier, by tab | 285 ms | 137 ms | 100 ms |
| A refilter without a filter, by tab | 590 ms | 576 ms | 100 ms |

The full table is in the comment on #1003 headed "Modifiers by id are on
`develop/0.21`".

## The latest finding, not yet on the issue

`memory-gap-report.md`, beside this file, is an agent's account of why an
item costs about 3,500 bytes here and 263 in the Rust implementation, with
both loaded from the same 260,026 sample items on one machine. It is
verbatim; its paths under `/tmp` exist only on the machine it was written
on. Two of its claims were checked by hand afterwards (`Item::socket_groups`
has no reader in `src/`; the benchmark's renumbered ids keep spare
capacity); the rest was read and not reproduced.

In short:

- Nothing structural is in the way. With `Item` kept as an object behind a
  `shared_ptr`, a prototype measured about 330 B an item.
- The gap is properties and requirements held in several forms (about
  1,130 B), equal texts held once for each item (1,108 B, the icon address
  alone 357), the place copied into every item (about 300 B), and the rest of
  the object (about 510 B).
- The two figures compared before did not count the same things. The Rust
  figure of 405 to 558 MB is whole programs after a search; its items alone
  are 298 B each. The benchmark here overstates an item by 112 B
  (`renumber` in `tests/items_benchmark.cpp`; `squeeze()` on the id corrects
  it), and it leaves out what stands beside the items (about 300 B an item,
  560 with a sorted by-item view), which counts against the target.

Its recommended order, which would replace the one proposed on #1003:

1. Hold equal texts once (a small pool beside `ModLineTable`, filled at the
   end of `Item`'s constructor), drop `socket_groups`, build the display
   lists at their exact size: 3,543 to 2,341 B. No reader changes.
2. Properties and requirements by id, as modifier lines are: to about
   1,270 B.
3. One shared place that an item points at: to about 964 B.

After that, three steps inside `item.*` reach about 500 B. The refilter's
bookkeeping is a separate step and is now what the 100 ms target depends on.

## What waits for the maintainer

1. **Whether the text pool comes first.** Asked at the end of the last
   session and not answered. If properties by id is certain to follow, the
   pool can leave out the property and requirement texts (438 of its
   1,108 B). Nothing is to be built before this is answered; putting the
   report's summary on #1003 was offered and also waits.
2. **A design for properties and requirements by id.** None is agreed. The
   modifier design was worked out with the maintainer over several turns
   before anything was built; do the same here.
3. **#1002.**
4. **Rulings that item facts will need**, collected so far: the three
   `shared-key` differences (name suffix, catalyst quality, `item_level`);
   the row saying `legacy` as `Kind: reason` where the filter's choice is
   `Kind`; six differences among the readers of modifiers (duplicate lines
   summed or shown twice; case ignored by sums and not by the catalogue; an
   unknown line rewritten by two rules; a fractured and crafted line; rune
   lines absent from the copied game text; the order of own-text names);
   lines of the kind "X per Y", whose mean of numbers is not a value.

## How the work has been run

- One step at a time, in series: this is a 30 GB machine's rule (never two
  builds at once, stop every process a session or its agents start), but
  the order of work is the same anywhere.
- A step is built by a builder agent from a written brief (for #1003 the
  maintainer asked for Opus builders), on a branch from
  `origin/develop/0.21`, one commit a step, each building and passing.
- Then: read the diff; `codex review --base origin/develop/0.21` until
  clean, but stop and think after two or three passes that find the same
  kind of thing, and prefer one structural rule to a list of cases; the
  Linux check (`BUILD.md`, "Linux from another machine", where a davit host
  exists; otherwise the pull request's own job); a pull request into
  `develop/0.21` with the milestone 0.21.0; all three GitHub jobs; merge
  with `gh pr merge <n> --merge --match-head-commit <sha>`; a comment on the
  issue. The maintainer allowed merging into `develop/0.21` once confident.
  Never into master.
- A change to `src/item.*` or `src/search.*` starts no sanitizer run by its
  paths: `gh workflow run sanitizers.yml --ref <branch>` starts one.
- Fixes on a pushed branch are new commits. A frozen spec under
  `docs/design/` is not edited to follow a rename.
- Measure before and after with `items_benchmark`, on the fixtures and,
  with the maintainer's permission for that machine, on a real account's
  replies: copy the user store (SQLite backup, opened read-only and
  immutable, application not running), `tests/export_replies.py <out> pc
  <copy>`, run with `--replies <out> --fill 1`, then delete the copy and the
  export. Only counts leave the machine; no name from a store goes into the
  repository, an issue or a pull request.

## What did not travel

- **The game data for the benchmark** (`<repoe-dir>`): fetch it as
  `BUILD.md` says.
- **The benchmark's outputs** for the runs above: the numbers are on #1003
  and in #1007.
- **The probes behind the memory report** (a copy of the benchmark with
  three included fragments, and scripts that load the same items into the
  Rust project): described in the report's last section, not kept.
- **The session's memory notes and local settings** (a live-capture
  directory, a Windows host, a davit client): set up or ask again on the
  new machine. Permission to read a real user store was given for the old
  machine; ask for the new one.

## Not verified

- ThreadSanitizer on `ModLineTable::text`, which reads without the lock.
  AddressSanitizer and UndefinedBehaviorSanitizer pass.
- The modifier sums on arm64: the product of a value and its weight is
  computed apart from the sum now, so a last digit could differ from 0.20.
  macOS tests run only at release.
- The fix of #999 in a real window (a scenario and a test cover it).
- How the vocabulary of texts grows in a real million items; every large
  world measured repeats a few thousand items.
- Search speed after any step of the memory report.

## Left on purpose

- The first match after a search is shown again reads the whole table of
  modifier lines once for each row; a row whose mod no item had gets its
  array when the first such line comes. Both are in a comment at
  `Search::ReleaseMatcher`.
- `ModLineTable` does not shrink in a session.
- Six mutants were stale before this work and still are (SRCH03, SRCH04,
  SRCH31, SRCH36, SRCH41, X12); `tests/mutation/baseline.tsv` is not
  updated for the mutants added since.
- Two edge cases of the benchmark listed in #1005, and its `squeeze()` fix
  above.
- Merged branches are still on the remote.
