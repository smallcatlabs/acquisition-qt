# Findings Register

This is the living register of design and correctness problems, begun during
the July 2026 code investigation that motivated the (now completed) design
cleanup and carried forward by the items-pipeline redesign
(`docs/design/items-pipeline.md`). Findings are anchored to symbols rather
than line numbers so they survive drift.

Rules of the register:

- **F-numbers are permanent and never reused.** Code comments, commit
  messages, and design docs cite them. New findings continue from the
  highest number ever assigned, even though most earlier numbers now live
  only in the resolved ledger.
- Resolved findings are compacted to one ledger line below. Their full
  prose — mechanisms, decisions, amendments — is in git history
  (`git log -p -- docs/cleanup/findings.md`, before July 2026's register
  trim).
- Confidence levels: **Confirmed** means the defective code path was
  verified by reading it end-to-end; **Likely** means strong evidence with
  a gap needing a runtime check.
- **GitHub issues are the work queue.** Defects and tasks are filed and
  tracked there. A problem gets an F-number here only when it leaves a
  standing constraint or a design decision that later work must cite. An
  open finding names the issue that carries its work.

---

## Open findings

None.

## Standing constraints and lessons

Rules distilled from resolved findings that remain binding on future work.
The F-numbers refer to the ledger below.

- **F5 — one HEAD at a time.** Users got Cloudflare-blocked when HEAD
  requests flooded, so at most one HEAD may ever be in flight. Amended
  by network-redesign phase 3 (July 20, 2026, per spec D4/D5): the
  property is now enforced at the gate — a HEAD probe holds the gate's
  exclusive permit, so concurrent endpoint setups serialize there — and
  the old nested-event-loop implementation is deleted. Still binding:
  the hub runs on the main thread (in every build
  `RateLimiter::SubmitFuture` refuses a submission unless it arrives on
  the hub's thread and that thread is the application's main thread;
  `tst_ratelimiter`'s `submissionFromAnotherThreadIsRefused` and
  `hubOffTheMainThreadRefusesItsOwnThread` check the two halves), and
  any change to the gate's HEAD exclusivity must preserve
  one-HEAD-at-a-time deliberately.
- **F28, F56 — an update's identity is its `std::stop_token`.** Every
  per-fetch coroutine checks it after each `co_await`, the last time
  in `ProcessIfLive`, before touching worker state, and a reply replaces
  its source's items atomically (network-redesign D2, D6). What acts on a
  reply takes a `RefreshWorker::LiveReply`, which only `ProcessIfLive` makes
  and no coroutine can take: the four handlers, `ApplyAcceptedReply`,
  `PersistReply` and `LaunchContent` do not compile when called by code that
  has not passed the check. The type says the check was passed, not that it
  asks the fetch's own token: `tst_workerupdate`'s
  `oldSuccessfulStragglerDoesNotCorruptASubsequentUpdate` and its three
  twins hold that. Two things stay conventions: a pointer to the
  `LiveReply` carried out of its handler, and worker state touched after a
  `co_await` through a function that takes none.
- **F22 — scope goes in columns, not in filenames.** A setting's or a
  row's scope (realm, league) is kept in the columns of the user store's
  tables, never encoded in a file's name (ruled on #536, December 9, 2026).
  Versions before schema 4 kept a league's settings in a file named from a
  hash of account and league. The name could take no realm later, and no
  migration could tell which league a file belonged to, so one account's
  Standard in two realms, or in Path of Exile 1 and 2, would have been one
  file. Since schema 4 nothing creates such a file: `LeagueSettings` is a
  part of the user store, and `UserStore::open` copies a league's settings
  from the old file once. `tst_leaguesettings` holds it
  (`leaguesOfTwoRealmsShareNothing`, `newLeagueStartsEmptyAndMakesNoFile`).
- **F29 — logging teardown comes last.** Any log call after
  `spdlog::shutdown()` crashes from any thread. Shutdown (`logging::shutdown`,
  which first stops Qt's messages from reaching the log) lives in a
  `qScopeGuard` declared before `Application` in `main.cpp` so it runs
  after all threads are joined; keep it that way.
- **F30 — BORDERLINE is not an error.** The frequent "policy is
  BORDERLINE" rate-limit messages during refreshes are normal saturation
  pacing, not a failure signal (downgraded from `warn` to `info`,
  August 2026).
- **F31 — check acceptance criteria against non-goals.** A grep-shaped
  acceptance criterion once forced out a load-bearing guard the same
  spec's non-goals said to keep. Mechanical criteria are subordinate to
  stated intent.
- **F42 — never mutate `logger->sinks()` outside `logging::init`.**
  UI-lifetime sinks attach/detach through the permanent
  `dist_sink_mt` hub, whose mutex makes detach safe against worker-thread
  logging.
- **F60 — every API request carries the transfer timeout.** `PoeApiClient`
  sets `kPoeApiTimeout` on every request it builds; without it a stalled
  reply holds a gate permit and can stall the hub (network-redesign D5).
  `tst_poeapiclient`'s `everyRequestCarriesTheTransferTimeout` checks each
  builder, and the hub refuses a request that carries none
  (`tst_ratelimiter`'s `requestWithoutTransferTimeoutIsRefused`).
  `NetworkManager`'s default timeout, for requests outside the hub that set
  none, does not count: Qt adds it only as it sends, after the hub's check.
- **F62 — only accepted replies are persisted.** A stash or character reply
  is accepted when the update it belongs to is still live (the post-await
  check, `ProcessIfLive`), it arrived as a value and not an error, and its
  items have been built. Only then are its bytes saved, verbatim, from the
  worker's emit, before the reply replaces its source:
  `RefreshWorker::ApplyAcceptedReply` is the one place that emits, and
  it takes the check's `LiveReply` (F28) and the built items as arguments.
  `PersistReply`, which it emits through, takes the `LiveReply` too, so
  neither can be called where the check was not passed. A stopped
  straggler, a failed parse and a reply whose items could not be built
  never reach the store.
  What the worker keeps of an accepted reply's items is another matter: a
  folder's reply is saved though none of its items is kept
  (folder-tree D12). `tst_workerupdate` checks it:
  `stashReplyWhoseItemsCannotBeBuiltIsNotPersisted` and its character
  twin, `acceptedReplyIsPersistedBeforeItsDelta` and
  `folderReplyIsPersistedThoughItsItemsAreNotKept`.
- **F63 — a guardian's and the Wickerman's items, and skill gems, are never
  priced.** They show under their character, at the character's location, and
  carry where they sit (`ItemLocation::Container`, set from the array of the
  reply they arrived in: a guardian's items name the character's own slots). There
  `ItemLocation::CanBeListed()` is false: `BuyoutManager::Effective` gives no
  price from any source (`PriceSource::Unlistable`, checked before the note),
  an edit is refused, nothing posts them or another copy of their id, and
  they have no forum code and no place in the inventory picture.
- **F64 — a change to a repo table's DDL bumps `SCHEMA_VERSION` and adds
  a step to `UserStore::migrate()`, in the same commit.** `CREATE TABLE IF
  NOT EXISTS` keeps whatever shape an existing database has, so a bump
  alone changes nothing for it.
- **F66 — the legacy stores key a location by its bare id, by decision.**
  The worker's refresh selection (`m_tabs_to_update`), refresh locks and
  tab buyouts (`BuyoutManager`, keyed on `loc.id()`) and
  `ItemLocation::operator==` (`m_unique_id` only) take no location type,
  so a character and a stash tab with one id would be one location to
  them. None has been observed: a stash id is 10 hexadecimal digits and a
  character id 64, for as long as GGG keeps those formats. The keys M2
  introduced are type-qualified (`FetchSourceKey`, M2 D3). The legacy
  stores are not rekeyed: that is a migration, persisted buyout keys
  included, out of proportion to the risk. F66 is the hook if a collision
  is ever seen or the stores are otherwise reworked.
- **F77 — the login's state is OAuthManager's alone.** The login is an
  explicit state machine (`OAuthManager::LoginState`: None, Renewing,
  Retrying, Active, Ended), and the rest of the application reads that
  state rather than keeping its own: only an Active login lets requests go
  out by themselves (`ConnectRefreshRequests`), the login dialog offers
  Login only for an Active login and keeps no token of its own, and the
  dialog and the main window show the state. A 401 from the API is an event
  of that machine, reported by `NetworkManager` with the token the request
  carried. Any refusal of a refresh ends the login and removes the token
  from the store.
- **F78 — the constexpr-mutex macro is global.**
  `_DISABLE_CONSTEXPR_MUTEX_CONSTRUCTOR` is an `add_compile_definitions()`
  placed ahead of the `FetchContent` block, so every target and every
  fetched dependency is compiled with it. `cmake/mutex_definition.cmake`
  makes it, can be included from the top-level directory only, and fails the
  configure, on every platform, when a directory of the build lacks it; the
  `mutex_definition_refuses_a_dependency_added_before` test holds that module
  on the regression itself, and says what the definition is.
  Defined on some targets only, the inline `std::mutex` constructor disagrees
  across translation units and the process dies on its first lock against an
  old `msvcp140.dll`. The installer runs the Visual C++ redistributable as a
  mandatory prerequisite for the same reason.
- **#292 — backups are a convenience.** Before a new version uses `data/`,
  Acquisition copies it into `backups/`, says how much space the backups
  use, and leaves the rest to the user; it never deletes a backup. When it
  notices something going wrong, it logs it and moves on; only a copy that
  could not be made stops anything (the login is refused, #577). It does not
  try to handle every arrangement of links, permissions or file systems. A
  review finding is in scope only if it loses data, exposes data, or stops a
  normal start.

---

## Resolved ledger

Full prose for every entry is in git history (see the register rules
above). "PR #161" refers to the post-Phase-6 follow-ups branch
(`cleanup-followups`).

| F | Finding | Resolution |
|----|---------|------------|
| F1 | Detached parser thread mutated worker state | Fixed, Phase 2 |
| F2 | End-of-parse `Update()` ran network code on the parser thread | Fixed, Phase 2 |
| F3 | `QMessageBox` created inside the worker | Fixed, Phase 1 |
| F4 | Error paths left the update state machine inconsistent | Fixed, Phase 2 |
| F5 | `SetupEndpoint` nested event loop | Standing constraint (above) |
| F6 | Core included `ui/mainwindow.h` for `ProgramState` | Fixed, Phase 1 |
| F7 | Gratuitous `application.h` includes | Fixed, Phase 1 |
| F8 | Filters located `MainWindow` via the widget tree | Fixed, Phase 1 |
| F9 | Dialog UI defined inside business classes | Fixed, Phase 1 (worker) + Phase 6 (Shop, CurrencyManager, UpdateChecker) |
| F10 | Model consumers emitted the model's signals | Fixed, Phase 3 |
| F11 | `FilterItems` rebuilt the model's store with no reset | Fixed, Phase 3 |
| F12 | Sort emitted bare `layoutChanged` | Fixed, Phase 3 |
| F13 | `ImportBuyouts` was a stub behind a working menu action | Retired, Phase 1 |
| F14 | Clearing a buyout left a stale in-memory entry | Fixed, Phase 6 |
| F15 | Tab-signature machinery dead and incoherent | Deleted, Phase 1; its metadata-refresh sketch is absorbed by items-pipeline M1 |
| F16 | Leftover hardcoded debug probe | Deleted, Phase 1 |
| F17 | Signals declared with non-void return types | Fixed, Phase 1 |
| F18 | `Search` owned a `QTreeView&` | Fixed, Phase 4 |
| F19 | Filter classes were widgets-plus-logic | Fixed, Phase 5 |
| F20 | `MainWindow` owns workflow state | Scoped down and done, Phase 6 (opportunistic extraction only) |
| F21 | Every `Item` stores its raw JSON | Overtaken by events (glaze migration); dead persistence path swept, PR #161 |
| F22 | The settings a session keeps per league (the forum shop's threads, template, posted hash and last post, the Refresh Checked boxes, the currency ratios, last value and history) were kept beside the user store, in a file per account and league whose name was a hash of the two (`oldFileName` in `leaguesettings.cpp`). The cause was scope encoded in a filename: the name had no realm and could take none, so two realms with a league of one name, and Path of Exile 1 and 2 with their Standard, would have shared one file. One type, `LeagueSettings`, knew the keys and the file since #295 | Fixed in #536 with schema 4, which ships in 0.19.0. The settings are in the user store, in `league_settings` and `currency_history`, keyed by realm and league; no game is stored, since the game is derived from the realm (ruled on #492). `UserStore::open` takes the session's identity and gives a store with the league's settings loaded, or refuses. In the transaction of the migration it copies the nine keys and the history from the old file, byte for byte, once for each of `pc`, `sony` and `xbox` and the league; `poe2` and any other realm start empty. The old file is opened for reading and writing, so that a journal an earlier version left is rolled back, and is only read: it stays as input to the buyout importer. One that cannot be read refuses the login and is asked again at the next. The same step deletes the game-set price rows (ruled on #292). Versions 0.18.10-beta.1 to 0.18.12 refuse a store at schema 4 (#257). Versions 0.16.0-alpha.1 to 0.18.9 have no such check and open it: they read and write the league's settings in the old file again, which is not copied a second time, and a game-set price row they store stays, since the step does not run again (`selectAuthored` still leaves such rows out). Standing constraint (above) |
| F23 | `ModelViewRefresh` accumulated duplicate connections | Fixed, Phase 3 |
| F24 | Dead update-cancellation members | Removed, Phase 2 |
| F25 | `ItemsModel` minted out-of-contract indexes | Fixed, Phase 3 |
| F26 | `MemoryDataStore` dead code | Deleted, Phase 1 |
| F27 | Re-entrant completions could finish an update early | Resolved three times. The Phase 2 network rework closed it with a single request in flight; batched content fetches (network-redesign D6) put several in flight and made it reachable again, by a slot that runs the event loop while a reply is handled (#598, latent: no slot did). #598 left replies handled inside one another and had the completion check stand back while any handler ran. #693 ended the nesting: a reply is handled alone, one that arrives while another is being handled waits for it (`ReplyTurn`), and `ProcessIfLive` makes the check when a handler has returned (network-redesign D6, "A reply is handled alone"; `replyThatWaitedCannotCompleteTheUpdateBeforeTheChildrenAreCounted`, and for a reply ready at once `readyChildWaitsForItsParentsHandler`) |
| F28 | In-flight replies from an aborted update were misattributed to the next one, and updates began destructively — a terminal failure left `m_items` silently short, published by the next successful partial refresh (the likely "item missing until restart" mechanism) | Fixed, items-pipeline M1 (update generation tag + atomic per-reply replacement). Validated by the offline fake-network harness (mutation-verified stale-discard and fail-mid-update pins) and the July 16 live network-kill; the recorded missing-item repro was retired as moot once the destructive cull path was deleted. **Superseded mechanism (network-redesign phases 4b/5, July 2026):** the generation guard was first made unreachable by the phase-4b future boundary (each fetch is completed exactly once by the pump; the old duplicate-emission path the stale-discard pin relied on is gone), then deleted outright with the generation tag in phase 5 (D6). Update identity is the per-update `std::stop_token`: batch submission puts several fetches in flight at abort, but they resolve `Canceled` as accounted stopped siblings, and a straggler that resolved successfully is discarded by the mandatory post-await check. F28's protection is structural at the future boundary; no generation machinery remains. `tst_workerupdate`'s `failedUpdateDoesNotLeakIntoTheNext` asserts the observable half — a terminal failure loses nothing and the next update starts clean. Standing constraint (above) |
| F29 | `spdlog::shutdown()` raced logging threads | Fixed, Phase 2; standing lesson (above) |
| F30 | Rate limiter never surfaced failed replies | Fixed, Phase 2; BORDERLINE note (above) |
| F31 | Phase 3 spec forced out a load-bearing view-signal guard | Resolved after Phase 3 (coalesced resize); standing lesson (above) |
| F32 | Per-search view state not preserved across tab switches | Fixed, Phase 6 (items 6.5/6.6) |
| F33 | Filter activity flags shared across searches | Fixed, Phase 5 |
| F34 | `Bucket::Sort` inverted Qt sort-order semantics | Fixed, Phase 6 item 6.8 |
| F35 | Socket-color boxes never cleared across searches | Fixed, Phase 5 |
| F36 | Mods filter form-sync quirks (a–e) | Fixed, Phase 5 step 6 |
| F37 | No `MainWindow` end-to-end test | Fixture built, Phase 6 item 6.7 |
| F38 | "Influenced" filter matched fractured/synthesised items | Fixed, PR #161 |
| F39 | Current-bucket pointer could dangle or start null | Fixed, Phase 6 item 6.6 |
| F40 | `LogPanel` leaked dangling spdlog sinks | Fixed, Phase 6 item 6.7 |
| F41 | Fast tab switch left the outgoing tab's caption stale | Fixed, PR #161 |
| F42 | `LogPanel` sink teardown lifetime race | Fixed, PR #161; sink-hub rule (above) |
| F43 | Restored bucket selection not highlighted in the tree | Fixed, PR #161 |
| F44 | Item-path warning branches kept stale selection state | Fixed, PR #161 |
| F45 | Shop threads could not be cleared; no-threads warning unreachable | Fixed, July 2026 (own change) |
| F46 | `ItemsManager::OnItemsRefreshed` ran an O(items) uncategorized-items scan purely for logging, even with both log levels disabled | Fixed, items-pipeline M2 stage 2 (R1-9): gated behind `spdlog::should_log(debug)` in the same commit that reworked the function for streaming; the scan never runs on the delta path |
| F47 | `ItemLocation::FixUid()` was dead code | Deleted, items-pipeline M1 |
| F49 | Folder children suspected of being fetched twice via two paths | Closed by live observation, July 2026: the paths are complementary in the live API — folder children arrive only via the stash list (Standard, 16 child lists; the two individually fetched folders returned no `children` and no items), map/unique children only via the individual reply (Mirage, 73 children). The `OnStashReceived` tripwire warning stays in the code as a permanent guard should the API ever change. July 17 amendment: the warning's "fetched twice this update" claim can be false — during a partial refresh a known-but-unselected child is never queued from the stash list, so the parent path would be its only fetch. Reworded to "may be fetched twice" in the F53/F55 follow-up PR |
| F48 | Character-list skip-check compared names against an id-keyed index (never matched), so a partial update re-added and re-fetched every character in the league, duplicating their tab entries and items | Found and fixed, items-pipeline M1 (character entries rebuilt from the fresh list, keyed by id) |
| F51 | Unnamed stash tabs (~30 on the validating account, real in-game data) collapse the label component of the legacy item-buyout hash, suspected of shadowing item buyouts across tabs | Reframed and closed, July 2026: active item buyouts key on the API item id (`BuyoutManager::Set`/`Get` use `item.id()`); the label-based hash (`Item::hash_v4`) was no longer a buyout key: the v4→v5 migration that read it was deleted (#290, see F54). Its one remaining use, the last sort tie-break between items with no API id, ended December 27, 2026 (M3 D5 as amended): the hash and its label component (`ItemLocation::GetLegacyHash`) are deleted. The legacy importer computes its own (`LegacyItem::hash`) |
| F52 | `PropagateTabBuyouts` issued one no-op buyout DELETE per item on every refresh (~17k per refresh on an 18.5k-item account) | Fixed, PR #163: the clear path touches the repo only when the in-memory map holds an entry; per review, `removeItemBuyout`/`removeLocationBuyout` report success and the map entry is erased only afterward, so a failed DELETE is retried on the next clear (pinned by a `BEFORE DELETE RAISE(FAIL)` trigger test). Saves follow the same order (#257): `BuyoutManager` calls the repo directly and changes the map only after the save succeeded (pinned by `failedSaveLeavesEntryUnchanged`), and writes nothing while the buyouts are not loaded. Accepted, test-pinned: a row written behind the manager's back survives an in-session clear and heals at the next `Load()`. Drift note: `CompressTabBuyouts` drifts the map only toward orphan repo rows, which the guard leaves alone. (`CompressTabBuyouts` was removed in #295: a snapshot's tab list is not a list of the account's tabs, so a manual tab price no longer leaves memory during a session.) Standing M2 constraint: the per-tab delta path must scope buyout propagation to the delta, not rerun the loop per tab reply. Since #293 step 2 no tab price is propagated at all (an item shows its tab's price when read), so no pass writes or deletes a row per item. Since #293 step 3 a price from a note or a tab's name is not stored either; game and inherited rows that earlier versions wrote are ignored on load (`selectAuthored`), never deleted |
| F53 | Deleted stash tabs and characters resurrected from the cache at restart: the repos only upserted listed rows and could not even express "everything was deleted" (empty lists returned early) | Fixed, F53/F55 follow-up PR: authoritative-list signals (`stashListReplaced`/`characterListReplaced`, emitted only for fresh top-level lists — never for `ProcessTab`'s folder-children re-emits) drive `reconcileStashList`/`reconcileCharacterList`, deleting rows absent from the recursively flattened list (realm-wide for characters, matching the endpoint) with empty lists handled; children of surviving Map/Unique parents are preserved and reconciled by `stashChildrenReplaced` on the parent's reply instead — scoped to Map/Unique parents only, because live folder replies carry no children (F49) and keying off them would wipe legitimate child rows. As first fixed, a parent's reply deleted its cached child rows when child fetching was off. Changed by #741 (ruled December 23, 2026): the children the reply lists decide what is kept, and the settings decide only what is fetched; a reply without `children` lists none. Pinned at repo level (`tst_reconcile`) and end-to-end through the fake network |
| F54 | The v4→v5 buyout migration (`ItemsManager::MigrateBuyouts`, `BuyoutManager::MigrateItem`) rekeyed buyouts in memory only and never persisted; it ran once per new per-league data file and stamped `db_version` 5 into the file the legacy importer reads | Resolved by removal, #290: the migration, `Item::old_hash`, and the `db_version` read and write are deleted. It could never match anything — the buyout map is loaded from `BuyoutRepo` keyed by API item id, and nothing writes hash-keyed rows — and the legacy importer supersedes it. Files already stamped 5 keep the stamp; the importer accepts 4 and 5 |
| F50 | Header-less and transport-failed replies were logged as rate-limit-header anomalies, framing plain network failures as protocol problems (they were misread that way during M1 validation) and conflating two distinct cases | Fixed in network-redesign phase 4a: `RateLimitManager::Update()` logs the parse failure at `debug` when the reply carried a transport error or no `X-Rate-Limit-Policy` header at all — neither indicates anything about the protocol, and GGG does not header every error response. The loud `error` is reserved for the case that genuinely does indicate a protocol change: a would-be-clean 2xx, which classification now also completes as `FetchError{Protocol}` rather than delivering it as a success (D8/IR1). The split the finding asked for is therefore structural, not just a rewording — the two cases now differ in outcome, not only in log level |
| F59 | `RateLimitedReply`'s ownership contract was contradictory: `RateLimiter::Submit`'s declaration told the caller to `deleteLater()` the reply, while the pump's entry owned it via `unique_ptr` and destroyed it synchronously after the completion emit — benign only because `complete` was a direct same-thread connection, one reordering or queued connection away from a use-after-free | Resolved in network-redesign phase 4b: the worker's call sites moved to `PoeApiClient`, and with no caller left holding a reply object the legacy `Submit()` adapter, `RateLimitedReply` (`.h`/`.cpp`), and the synthetic reply were deleted together — the contract no longer exists. (Phase 4a had narrowed it to the adapter only; an earlier claim that 4a resolved it by construction was wrong and corrected then.) `tst_workerupdate` moved to a typed facade fake and `tst_ratelimiter` lost its legacy-wrapper pins |
| F60 | The legacy stash-index request was built bare — no `setTransferTimeout` — so a stalled GET (or the endpoint's HEAD probe, which inherits the request) had no client-side bound and could hang until the OS gave up, leaving the shop update waiting forever; under the redesign it would also hold a gate permit indefinitely and, with a HEAD waiting under writer preference, stall the entire hub | Fixed in network-redesign phase 4a by construction: `PoeApiClient` owns request building for every API call including this one, and sets the 10 s transfer timeout the gate's liveness invariant depends on (D5/R5-3). `Shop` no longer builds a request at all. Pinned by `tst_poeapiclient`'s `everyRequestCarriesTheTransferTimeout`, which checks EVERY builder rather than only the one that was broken — verified to fail when the call is removed. Standing constraint (above) |
| F55 | A terminal failure between list receipt and a new tab's first fetch consumed the tab's newness durably (metadata persists at list receipt), so later partial refreshes published the tab empty — release-blocking for M1's always-fetch note | Fixed, F53/F55 follow-up PR: the always-fetch decision keys on a contents-known set — seeded in `ParseCachedItems` from rows whose stash/character json was actually saved, extended on successful replies — instead of list membership (`previously_known` removed). No schema change: the `listed_at` vs `json_fetched_at`/`json_data` split already existed, and no path writes json without its timestamp (`LegacyDataStore` is unwired). Rejected: skipping the list-receipt metadata save (regresses the absorbed-F15 metadata refresh and misses the in-session case). Pinned by `failedFirstFetchDoesNotConsumeNewness` (the ledger-specified scenario) and `listedButNeverFetchedTabIsFetchedOnNextUpdate` (the restart shape). Review follow-up (July 17): a Map/Unique parent counts as contents-known only once every enabled child fetch has landed — completion is deferred to the last child reply in-session, and a cached parent whose saved reply records children with a missing child row stays "new" at startup (special children never appear in a top-level list, so nothing else would retry them); pinned by `failedChildFetchKeepsParentNew` and `cachedParentWithMissingChildRowStaysNew`. Round 2: starting a child-fetch cycle also *evicts* an already-known parent from contents-known (chosen over per-child-id completeness tracking: eviction is uniformly conservative — worst case one redundant refetch after a mid-cycle failure — while stale in-memory child known-ness could re-strand a child after rows were cleared under a disabled setting), pinned by `knownParentWithNewFailedChildIsRetried`; and the `ParseCachedItems` settings reads were hoisted to the main thread (the parser thread must not touch the shared `QSettings` instance the UI writes — reentrant, not thread-safe). Known residual, accepted: re-enabling `get_map_stashes`/`get_unique_stashes` mid-session leaves the parent known until it is next fetched (full refresh or selection) or the next restart's seed check. Release-note wording narrowed to "any content refresh": `TabsOnly` records a new tab without fetching it and the next content refresh picks it up. **Superseded by F61 (PR #175 testing):** the always-fetch behavior and the entire contents-known apparatus this entry describes were reverted — a partial refresh now fetches strictly its selection — so the `failedFirstFetchDoesNotConsumeNewness`, `failedChildFetchKeepsParentNew`, `cachedParentWithMissingChildRowStaysNew`, and `knownParentWithNewFailedChildIsRetried` pins were removed and `listedButNeverFetchedTabIsFetchedOnNextUpdate` became `partialRefreshSkipsNeverFetchedTabs` |
| F56 | Single-lane item-request serialization (`m_queue` / `SubmitNextItemRequest`, at most one request in flight, stashes-first) starved the character policy: with the per-policy managers idle behind the worker's mixed FIFO, refresh time degraded from max(stash, character) to stash + character | Fixed, network-redesign phase 5 (July 21, 2026): the worker's queue and update-generation machinery are deleted. The root orchestration (`RunUpdate`, a synchronous counter-driven join) launches every required list without awaiting one another, and each list handler launches its whole content batch through `LaunchContent`, so all lanes are concurrently outstanding under the hub's per-policy coroutine pumps and the global gate (cap 2). One `std::stop_source` per update is the sole cancellation-and-identity channel — the post-await token check replaces the deleted generation guard (`IsStale`), and per-fetch coroutine handles are owned in `m_fetch_tasks` and reclaimed by a deferred, coalesced sweep. Pinned at worker level by `tst_workerupdate`'s staged-batching pins (`W-F56-*`: both lists submitted before either settles, each lane's whole content batch out before any reply lands, folder/Map/Unique child batches, lane-local source order, a stopped sibling that mutates nothing) and end-to-end by the `tst_workerintegration` full-chain runner (real worker → facade → hub with `FakeScheduler`/`FakeNetworkManager`): cross-layer cancellation at every pump checkpoint (`I-CANCEL-PACING/GATE/FLIGHT`), the post-event-loop destruction contract (`I-SHUT-PACING/GATE/FLIGHT/RETRY`), bounded detached-frame leaks (`I-LEAK-BOUND`), and non-accumulating completed-frame retention (`I-RETENTION`), each shutdown scenario in its own CTest process. `I-LEAK-BOUND` is enforced on Linux CI by `.github/workflows/sanitizers.yml`, which builds `acq_tests` with `-DACQ_SANITIZE=address,undefined` and runs each scenario as its own process under LeakSanitizer, in two steps: the shutdown scenarios (`i_shut_*`, `i_leak_bound`) run with `tests/lsan.supp` (which matches the accepted detached-QCoro-frame coroutine names in the allocation stack), and the leak-clean scenarios (`i_cancel_*`, `i_retention`, `fullChainStashListSucceeds`) run with no suppression file at all so any leak fails the job. A leak whose stack falls outside the coroutine closure fails the job in either step (proven load-bearing: a deliberate out-of-closure leak turned the job red while every suppressed scenario stayed green). The suppression matches allocation-stack frames rather than object reachability, so within a suppressed scenario a leak allocated beneath one of those coroutines is silenced; the leak-clean/suppressed split bounds that to the scenarios that legitimately strand frames (see the verification contract's "Leak and retention interpretation"). Standing constraint with F28 (above) |
| F57 | A 429 retry destroyed the caller's `RateLimitedReply`, dropped the retried completion, and wedged the update until restart (reproduced offline by the phase-1 harness) | Fixed, network-redesign phase 3 (July 20, 2026): the pump retries invisibly inside the drain loop — bounded attempts, padded deadline, permit-free sleep — and the caller sees exactly one final completion; the phase-1 wedge pin flipped to `retry429CompletesCallerExactlyOnce` |
| F58 | The minimum-send-interval spacing was dead code (`last_send` never assigned) | Fixed, network-redesign phase 3 (July 20, 2026): the dead block deleted with `ActivateRequest`; the intent is implemented deliberately at the right scope as the gate's `MIN_SEND_SPACING` floor (250 ms across everything the hub sends, measured from dispatch stamps — spec D5), pinned exactly on the injected clock |
| F61 | The revised-F55 always-fetch rule keyed "new" on cached contents (`m_contents_known`), so a partial refresh (refresh selected / refresh checked) fetched every tab whose contents were not cached — turning it into a full refresh whenever the contents cache was cold: a fresh install, an upgrade from an older Acquisition (whose contents live in a separate `userstore-*.db` that is never migrated from the legacy store), or a datastore that had only ever stored tab lists. Reported during PR #175 testing (July 22, 2026): "refresh selected/checked refreshes all my tabs" | Fixed, PR #175: the per-tab fetch gate in `ProcessTab`/`OnCharacterListReceived` drops its contents-known clause and keys purely on the selection (`m_update_all || m_tabs_to_update.count(id)`), so a partial refresh fetches strictly the tabs it was asked for; a newly discovered tab is still added to the tab list (metadata surfaces in the UI) but waits for a full refresh or an explicit selection. Children of a selected Map/Unique parent are unaffected — they are discovered in the parent's reply (`OnStashReceived`, gated only by `get_map_stashes`/`get_unique_stashes`) and ride the parent's fetch decision, never appearing in a top-level list. With the selection now the sole gate, the whole contents-known apparatus is dead and was deleted: `m_contents_known`/`m_pending_children`, the `ParseCachedItems` seeding and its `get_*_stashes` parameters (the parser thread no longer reads any setting), and the Map/Unique deferred-completion accounting. Deliberate policy change superseding F55's always-fetch note: a newly created tab no longer auto-fills on a partial refresh. Pinned by `partialRefreshSkipsNeverFetchedTabs` (partial skips a never-fetched tab, a full refresh fetches it) and `partialRefreshFetchesChildrenOfSelectedMapParent` (a selected special stash still reaches its children); design doc "F55, revised" section and M1 release notes updated. **0.18 note (July 2026):** the `json_version` payload invalidation adds another concrete listed-but-cold state this policy governs — version-mismatched rows keep tab metadata but yield no contents (pinned by `staleRowsKeepMetadataButYieldNoJson`), so the 3.29 wire-format change puts every upgrader there; contents stay cold until a full refresh or an explicit selection refills them |
| F64 | Databases created by v0.16.0-alpha.2 through alpha.6 were permanently broken by an unversioned schema change: those alphas built `stashes`/`characters` with composite primary keys — `(realm, league, id)` and `(realm, id)` — and stamped `user_version` 1; alpha.7 switched to `id`-only keys and `ON CONFLICT(id)` upserts, and added the buyout tables, without bumping `SCHEMA_VERSION`. Every later release then rejected such a database's stash/character saves at prepare time ("ON CONFLICT clause does not match any PRIMARY KEY or UNIQUE constraint") and failed every buyout operation ("no such table: item_buyouts"); 0.18.0-alpha.1's 1→2 ALTER step even succeeded on the old tables and stamped them fully current. User-reported against v0.18.0-alpha.1 ("can't fetch tabs or update the shop"), July 27, 2026 | Fixed on `fix/userstore-schema-repair`: `SCHEMA_VERSION` 3 with a repair step that rebuilds `stashes`/`characters` via `resetRepo()` only when `PRAGMA table_info` shows the primary key is not exactly `(id)` — refetchable caches, but a healthy database keeps its rows (the tab/character lists drive the UI until the next refresh, pinned by `migratesVersion1ToCurrent`) — and runs `BuyoutRepo::ensureSchema()` (`CREATE IF NOT EXISTS`; user-authored buyouts are never dropped, pinned by `everyShippedStoreKeepsItsPrices`). The broken shape itself is pinned by `compositeKeyDatabaseIsRebuilt`, which exercises the `ON CONFLICT(id)` paths on the rebuilt tables. `migrate()` also now logs when `BEGIN IMMEDIATE` fails instead of silently skipping the migration. Standing constraint (above) |
| F65 | The legacy stash endpoint returned the same `backend-item-request-limit` policy name with an `Ip`-only shape for an invalid/unauthenticated POESESSID and an `Account,Ip` shape after a valid POESESSID was installed. The pump adopted the new definition but logged the expected authentication transition as a warning and error, which surfaced to the user, and retained request history recorded against a different counter set | Fixed July 28, 2026: same-name shape changes are explicitly supported. `RateLimitPolicy::HasSameShape()` compares rule names, item counts, and bucket periods; `RateLimitManager::Update()` clears history before adopting a different shape, logs one concise `info` message, and leaves the full transition at `debug`. Same-shape limit-value changes retain history. Pinned by `tst_ratelimitmanager::policyShapeChangeClearsHistory`, which transitions `Ip` to `Account,Ip` after recording a saturating event and proves the next request is delayed only by the gate floor rather than the obsolete history |
| F62 | The stash/character cache stored a lossy re-serialization (`json::writeStash`/`writeCharacter` of the parsed structs), not the JSON GGG sent: reads tolerate unknown keys but glaze writes only declared members, so every unmodeled API field was silently dropped before it reached `json_data`. The cache could not backfill a newly modeled field, could not reproduce a parse bug, and could answer a wire-format change only by invalidation — 3.28→3.29 would otherwise have been a mechanical blob transform instead of emptying the cache (found July 24, 2026, while designing that invalidation) | Fixed July 28, 2026, per the July 26 decision (full prose in git history): raw wire bytes flow through the persistence lane at per-reply granularity. The facade captures the reply's stash/character sub-object losslessly (`glz::raw_json`), parses the typed payload from that same substring, and returns both (`poe::StashPayload`/`poe::CharacterPayload`); `stashReceived`/`characterReceived` carry the bytes as an opaque `QByteArray` the worker never interprets; `saveStash`/`saveCharacter` persist the bytes verbatim. `json_data` keeps its shape — the tolerant reader parses old re-serialized rows and new wire rows alike — and `json_version` labels GGG's wire format from then on, which is what makes a future blob upgrader possible. The save trigger stays the worker's post-acceptance emit, so nothing the worker discards (stopped stragglers, failed parses) is ever persisted. A 200 whose reply lacks its stash/character sub-object (missing or null) is classified at the facade as `FetchError{Parse}` per M2 D5/R2-4 — the payload members are non-optional, so a success cannot represent that state, and the worker's untyped "is empty" abort branches are deleted (independent review of the first implementation caught that it initially preserved them as successful empty payloads, contradicting D5). Network-redesign D7 amended in place: nothing above the boundary *interprets* bytes. Rejected alternatives: a facade/pump-level persistence tap (persists replies the worker discards — reintroduces the cache/memory divergence class M1 eliminated) and glaze unknown-field capture on every poe type (known-field parse bugs still bake in; every nested type carries an `extra` map forever). Tests serialize typed fixtures where real replies' bytes would flow (`FakePoeApiClient`, `saveStashFixture`/`saveCharacterFixture`) — re-serialization is harmless in tests; it is the production cache that must be faithful. Pinned by `tst_poeapiclient`'s byte-fidelity pins (`stashPayloadCarriesTheWireBytes`, `characterPayloadCarriesTheWireBytes`, `missingStashSubObjectIsAParseError`, `missingCharacterSubObjectIsAParseError`) and `tst_reconcile`'s verbatim-storage pins (`savedStashBytesAreStoredVerbatim`, `savedCharacterBytesAreStoredVerbatim`). Backfill fidelity begins with the first refresh after the fix ships — nothing recovers fields already dropped from existing caches. Standing constraint (above) |
| F63 | `Character::guardian` and `skills` were modeled but never ingested; a guardian's items are unsellable once equipped, so showing them needed a place to show them and an exclusion from pricing and the shop | Settled, #418. The maintainer's ruling, November 21, 2026, revised the same day: "wickerman and guardian items are associated with a specific character, so they should show up under that character", and they can never be priced or posted. `guardian` and `wickerman` are walked by `AppendWireItems` into the character's own location (standing constraint above). `skills` (PoE2 only) is walked the same way since #643, without the copy of a skill that an item grants (N44) |
| F66 | Several long-standing stores key stash and character locations by `ItemLocation::id()` alone, with no type qualifier: the worker's refresh selection set (`m_tabs_to_update`, filled in `ItemsManagerWorker::Update`), refresh locks and tab buyouts (`BuyoutManager`, keyed on `loc.id()`), and `ItemLocation::operator==` itself (`m_unique_id` only). A cross-type id collision — a character whose identifying id equals a stash tab's uid — would conflate the two: selecting one location could fetch both types, and lock and buyout state would be shared between them. Found July 28, 2026, during M2 spec review round 6 (R6-5, `docs/archive/items-pipeline-m2-reviews.md`); registered as F64 on the M2 spec branch and renumbered at the July 28 master merge, master's released alpha.3 history having independently assigned F64 to the userstore schema repair and F65 to the rate-limit policy-shape fix | Contained by decision (Tom, July 28, 2026), not fixed. No collision has ever been observed: a stash id is a 10-digit hexadecimal string and a character id, which `ItemLocation` keys a character by, a 64-digit one (`poe::StashTab::id`, `poe::Character::id`), so the two cannot be equal while GGG keeps those formats — but it is not provable, since both namespaces are GGG-controlled. M2 type-qualifies the keys it introduces (`FetchSourceKey{type, fetch_id}` for the replacement erases and the child reconciliation, so the worker and the published copy can never diverge on a collision) and documents this boundary in M2 D3. Rekeying the legacy stores is a migration project (persisted buyout keys included) out of proportion to the risk; this finding is the hook if a collision ever materializes or the stores are otherwise reworked. M3 was named the natural opportunity but completed July 31, 2026 without reworking the stores — M3 D7 records the deliberate non-exercise; the hook stands. It carries no work and names no issue, so it left the open findings on December 2, 2026 (#577). Standing constraint (above) |
| F67 | `Item::operator<` compared `m_hash` against itself: the tie-break tuple's third element was the left-hand hash on both sides, so the intended hash-level determinism for id-less items was dead code (found July 30, 2026, during the M3 sort-profiling spike) | Fixed, items-pipeline M3 S1 (spec D5): the one-token change to `rhs.m_hash` restores the intended `(name, uid, hash)` order, and the keyed-sort suffix carries the same order so keyed and comparator sorts agree. `keyedOrderMatchesComparatorOrder` in `tst_search` pins the equivalence. Superseded December 27, 2026 (M3 D5 as amended): the hash is deleted, the order is `(name, uid)`, and items that tie keep the order they had (`tieBreakOrdersByNameThenId`, `tiesKeepTheirOrder`) |
| F68 | `src/poe/endpoints/website/` was dead code — no includers anywhere, and two headers (`webleagues.h`, `webstashitems.h`) were copy-paste casualties defining types under filenames that promised something else | Deleted, August 2026 mechanical-findings sweep: the directory and its `CMakeLists.txt` entries removed |
| F69 | `Shop::StashesIndexed` was declared, never emitted, never connected | Deleted, August 2026 mechanical-findings sweep |
| F70 | The "Failed to find item" recovery advice in `Shop::OnShopSubmitted` pointed at a Shop → "Update stash index" menu action that no longer exists (and every job fetches a fresh index anyway) | Reworded, August 2026 mechanical-findings sweep: the message now says to try submitting again |
| F71 | `NetworkManager::createRequest` logged the full `Bearer …` value at trace level, a user-selectable log level — "turn on trace logging and send the log" shipped the token | Fixed, August 2026 mechanical-findings sweep: the value is masked the way `setPoeSessionId` masks POESESSID |
| F72 | The Authorization mask in `NetworkManager::logHeaders` compared `name` (the "request"/"reply" label) instead of `header`, so masking could never fire; latent today, but any future post-send request log would have leaked the bearer unmasked | Fixed, August 2026 mechanical-findings sweep: the check compares `header` |
| F73 | Token bytes could reach the error log via `glz::format_error`'s buffer context on token serialization failure (now `OAuthManager::hold`) and token parse failure (`readOAuthToken`) | Fixed, August 2026 mechanical-findings sweep: `OAuthManager::hold` formats the error without the buffer, and `readOAuthToken` reads through `read_sensitive_json` (`BufferSensitivity::credentials`), which logs the error code and position only |
| F74 | The POESESSID cookie was set on `.pathofexile.com`, so the jar sent it to every `*.pathofexile.com` host: the API, the OAuth token endpoint and the image CDN as well as `www.`, the only host that reads it. Scoping it to `www.` alone broke the shop (#511, closed): the server gives every request without a POESESSID a new anonymous session on `.pathofexile.com`, from the API and the token endpoint too, and with two POESESSIDs `www.` reads the first, so the anonymous one made the shop's requests anonymous (403 from the stash index, 401 from the forum). Measured live 2026-11-28 with exact `Cookie` headers | Fixed, November 2026 (#498): `PoeCookieJar` keeps the user's POESESSID for `www.` only, and the server's anonymous session for the API and the token endpoint, so neither reaches the other's requests and the API does not start a session per request; `tst_networkmanager` |
| F75 | The User-Agent was `acquisition/<version> (contact: …)`, without the `OAuth ` prefix of the form GGG's developer docs ask of API clients, `OAuth {clientId}/{version} (contact: {contact})` | Fixed, November 2026 (#499): the header is built from `POE_OAUTH_CLIENT_ID`, the client id the OAuth flow signs in with; `tst_networkmanager` checks it on every request |
| F76 | Dead OAuth/session code: `OAuthManager::m_authenticated` never written, `isAuthenticatedChanged` connected nowhere, `LoginDialog::OnSessionIDChanged` never connected | Deleted, August 2026 mechanical-findings sweep (F69 precedent) |
| F77 | After login, OAuth failures reached only the log: a refused refresh left the token held and stored, a refresh with no answer was retried unseen, a 401 from the API was never told to the login, and the refresh timer kept sending requests sure to be refused | Fixed, November 2026 (#500): the login became an explicit state machine whose state the application reads (standing constraint above); a 401 renews the login at once, a refusal ends it and removes the token, and the window and the login dialog say which state it is in |
| F78 | `_DISABLE_CONSTEXPR_MUTEX_CONSTRUCTOR` was defined for `acquisition_core` only, so `main.cpp`, the filters library, the tests and the fetched dependencies were compiled without it; the mixed definitions of the inline `std::mutex` constructor crashed 0.18.3 on its first lock (`logging::init` → spdlog's registry) on a machine with a 2021 `msvcp140.dll` (Sentry, August 22, 2026) | Fixed August 22, 2026: the macro is a global definition ahead of `FetchContent`; verified on Windows across all 55 targets, with `_Mtx_init_in_situ` imported by `acquisition.exe`. Installer gap closed August 27, 2026: the redistributable is a mandatory, signature-checked prerequisite and stale app-local CRT DLLs are removed. Not reproduced against an actual old runtime. Known limit kept: `checkMicrosoftRuntime()` runs after `logging::init` and inspects only DLLs beside the executable. Standing constraint (above) |
