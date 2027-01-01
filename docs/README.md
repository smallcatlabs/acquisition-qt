# Documentation Map

One entry per document, plus the traceability rules that connect them.
Each document states its own status and provenance in its header; when
this map and a header disagree, the header wins.

## User-facing

- `user/README.md` — index of the end-user guide (`user/*.md`): login,
  refreshing, searching, stat filters and pseudomods, trade site links,
  legacy items, pricing, forum shop, currency, local control (the command
  line and the MCP server), the data directory and backups, settings and
  troubleshooting. Linked from the top-level README, the application's Help
  menu and the bug report form.

## Active

Specs and registers that govern work here. Each frozen spec opens
with "Current rules", a summary of what still binds, each rule citing
its decision.

- `design/network-redesign.md` — **frozen** spec (revision 11) for
  rate-limited networking: typed facade, coroutine pumps, gate.
- `design/items-pipeline.md` — the plan for the delta-native items
  pipeline; Milestones 1–3 shipped July 2026. M1 has no spec of its own:
  its section here records the M1 rules that still bind (atomic per-reply
  replacement, list reconciliation, selection-only fetching), and
  `network-redesign.md` D6 gives the worker's current shape. The "Why now"
  and cascade sections are a dated record. Its one open follow-up, the
  filter-loop optimization, is recorded in M3's D7.
- `design/items-pipeline-m2.md` — **frozen** spec for the streaming
  refresh signal. D1–D8 and D10 are live for the worker, manager and
  shop; D9's consumer side was retired by M3.
- `design/items-pipeline-m3.md` — **frozen** spec for the delta-native
  items model: bucket-scoped row operations, sorting, the By-Item
  merge.
- `design/folder-tree.md` — spec for the folder level in the By-Tab tree
  (#234), implemented November 11, 2026. For By-Tab only, it supersedes
  M3's "a bucket is a top-level row".
- `design/legacy-buyout-import.md` — design for importing pre-0.16
  hash-keyed buyouts through an editable XLSX plan; implemented August
  14, 2026. Its evidence: `design/legacy-buyout-import-investigation.md`
  and `design/legacy-buyout-hash-check.py`.
- `design/scenario-harness.md` — prototype, not accepted: scenarios as
  text files read by one interpreter (`tests/scenario.cpp`,
  `tests/scenarios/`), and the same driver a line at a time for a person or
  an agent (`tests/acq_drive.cpp`, with an MCP server), for the maintainer
  to judge. Ends with a proposal for a live mode and the rulings it needs.
- `design/network-redesign-phase5-verification.md` — home of the
  phase-5 evidence IDs (`M-*`, `W-*`, `P-*`, `I-*`) and the
  shutdown/retention harness; cited by F56, `BUILD.md` and
  `tests/lsan.supp`.
- `design/network-ground-truth.md` — N-claims: how the Path of Exile API
  limits requests, each with evidence.
- `design/trade-ground-truth.md` — T-claims: the trade site, forum link
  code, and the in-game price dialog and its notes.
- `design/legacy-ground-truth.md` — L-claims: how an item comes to be one
  the game no longer makes, and what a reply and the reference data show
  of it. The legacy filters (#835) rest on it.
- `cleanup/findings.md` — the register: open findings, standing
  constraints, the resolved ledger (F-numbers). The `cleanup/` path is
  historical and kept for its git history.
- `adr/0003-rewrite-vs-evolve.md` — **accepted** (October 2026): the Rust
  implementation becomes the agent surface by PoE2 1.0, the GUI to
  follow. This repository is the Qt application, maintained; the frozen
  specs remain full authority here.
- <https://github.com/smallcatlabs/acquisition> — the Rust
  implementation. Its decision registry is its `decisions/` directory,
  with the cross-cutting rulings in its `AGENTS.md`. It keeps
  ground-truth ledgers of its own for the network and the trade site,
  under the same file names. The ledgers above are kept in this
  repository and are the authority for this code; neither repository's
  ledgers are copies of the other's, and an N- or T-number cited here
  means the claim written here.

## Test data

Paths from the repository root. Each README says what its directory holds,
where it came from and how it changes.

- `tests/fixtures/scenes/README.md` — the real replies tests assert on,
  and how one is added.
- `tests/fixtures/payloads/README.md` — the sample of real replies: when a
  file is added, refreshed or retired.
- `tests/fixtures/payloads-repoe/README.md` — the game-data excerpt the
  sample is read with, and how `corpus_gamedata` cuts it.
- `tests/fixtures/payloads-golden/README.md` — what `tst_golden` writes
  from the sample.
- `tests/fixtures/poe2-repoe/README.md`, `tests/fixtures/poe2-golden/README.md`
  — the same two for the Path of Exile 2 scenes.
- `tests/fixtures/scenes-repoe/README.md`, `tests/fixtures/scenes-golden/README.md`
  — the same two for the Path of Exile 1 scenes.
- `tests/fixtures/items/README.md`, `tests/fixtures/items-golden/README.md`
  — single items as cases of "this item becomes this", how a fix adds one,
  and what `tst_golden` writes from them.
- `tests/fixtures/repoe/README.md` — the game-data excerpts tests read,
  and the game version they come from.
- `tools/legacy_dataset/README.md` — the legacy reference dataset the
  application carries (`data/legacy/`): its sources and their licences, its
  format, and how it is refreshed for a release.
- `tests/mutation/README.md` — the mutation check, a hand-run gauge of
  whether the suite still notices a bug: how it is run and read, how a bug
  is added, what it cannot show, and what `ctest` checks of its data.

## Historical

Finished work. Not authority; read it to resolve a citation.

- `archive/` — measurement results (`m1-m2-result`, `m2-m2-result`,
  `m1-m3-result`, `m3-sort-profile-result`) and review histories
  (`items-pipeline-m2-reviews`, `items-pipeline-m3-reviews`,
  `network-redesign-reviews`, `legacy-buyout-import-reviews`). The specs
  cite their round IDs (ER, IR, `R6-5`, …) and gate results. `.ignore`
  keeps the directory out of default searches; name it to search it. A
  bare file name inside these documents, such as `items-pipeline-m2.md`,
  means the file in `design/`. The harnesses the first three results were
  measured with, and their dataset generator `tests/spikedataset.h`, are no
  longer in the tree: `v0.20.0-beta.2` is the last release that has them,
  and each result names its own.
- `adr/0001-qml-ui-migration-strategy.md` — superseded: incremental QML
  migration proposal. Its plan was on the `prepare-qml` branch, which is
  gone: the plan is in no branch, tag or pull request of this repository.
- `adr/0002-defer-qml-migration.md` — accepted: defer the QML migration,
  do the interior design cleanup instead.

## Names that changed

Classes and methods renamed since the specs were written. The bodies of the
frozen specs, the resolved ledger, other dated records and `archive/` keep
the old name; the code, and each spec's "Current rules", have the new one. A
file, test suite or log prefix named after a class changed with it.

| Old name | New name | File |
|---|---|---|
| `ItemsManagerWorker` | `RefreshWorker` | `src/refreshworker.*` |
| `RateLimitManager` | `PolicyPump` | `src/ratelimit/policypump.*`, `tests/tst_policypump.cpp` |
| `ItemsManager::PropagateTabBuyouts` | `ItemsManager::RecomputeRefreshLocks` | `src/itemsmanager.*` |

## Citation rules

- Work is tracked in GitHub issues, grouped by milestone. The findings
  register holds standing constraints, design-level findings and the
  resolved ledger; an open finding names the issue that carries its work.
- Problems get F-numbers in `cleanup/findings.md`, are never renumbered,
  and are cited by number everywhere else.
- Ground-truth claims get N-numbers in `network-ground-truth.md`,
  T-numbers in `trade-ground-truth.md` and L-numbers in
  `legacy-ground-truth.md`, and are never renumbered;
  designs cite claims rather than restating evidence. When a claim
  falls, every design that cites it falls with it.
- Spec review findings get round-scoped IDs (ER, IR, R4-\*, …) recorded
  in the spec's review history under `archive/`; specs cite the IDs
  inline and record only current decisions.
- Phase-5 verification IDs (`M-*`, `W-*`, `P-*`, `I-*`) are local to the
  phase-5 verification contract. They organize completion evidence but
  are not project-wide finding IDs.
- Code and tests cite the spec decision, not the archived evidence behind
  it. Four specs number their decisions from D1, so a citation says whose
  decision it is. The `decision_citations` test
  (`cmake/decision_citations.cmake`) resolves every citation in `src/`,
  `tests/` and `cmake/` to a `### D<n>.` heading of its spec, and the
  `decision_citations_cases` test runs it on small trees of each rule's
  cases (`cmake/decision_citations_test.cmake`). That proves the number is
  a decision of that spec, not that it is the decision meant: D1 to D7
  exist in all four, so a number under the wrong name resolves too.
  - A spec has one name: `M2` is `design/items-pipeline-m2.md`, `M3` is
    `design/items-pipeline-m3.md`, `folder-tree` is `design/folder-tree.md`
    and `network-redesign` is `design/network-redesign.md`. The last two
    take a capital where they begin a sentence.
  - A file declares at most one spec, in a line of its own directly after
    its licence lines: `// Decisions: M3`, or `# Decisions: M3` in CMake
    and Python. It is the name a citation carries, so one word means a spec
    everywhere, and `git grep 'Decisions: M3'` lists the files.
  - A citation is a `D<n>` in a comment. Alone, `D5` is a decision of the
    spec the file declares. One of another spec has that spec's name and a
    space before it: `folder-tree D4`. The declared spec may be named too,
    and a file that cites nothing alone needs no declaration.
  - A name holds for the numbers joined to its own by `/`, `, ` or `and`:
    `M3 D3/D4`, `folder-tree D2, D3 and D7`. A dash makes a range, which
    cites every number in between: `network-redesign D2-D6`. A name that
    ends a comment line holds for the number that begins the next.
  - Nothing but a name stands directly before a number as a name does: a
    word there with a digit or a dot in it, or one that begins as a name
    does, is refused (`M1 D3`, `items-pipeline-m3.md D1`, `Folder-Tree D4`,
    `M2's D9`). The same test reads the first word after `Decisions:` in a
    comment line: where it reads as a name the line is a declaration, refused
    unless it is one name and nothing after it (`// Decisions: M9`,
    `// Decisions: M2 and M3`); where it does not, the line is prose.
  - A `D<n>` in a comment that is no decision of the four specs is written
    `non-spec D<n>`. One in a string is no citation.
- Retired documents live in git history, not in the tree: the cleanup
  plan, the phase-5 execution plan and its handoff notes, the QCoro spike
  (`spikes/qcoro/`), the M2 and M3 sequencing documents, the S1-M2 spike
  result, the plan's consumed M2/M3 inboxes, and the GGG email draft.
