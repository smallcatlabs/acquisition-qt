# Releasing Acquisition

How a version goes from `master` to a published GitHub release. Building and
the CI checks themselves are in `BUILD.md`.

## The version

The version has one source: `project(VERSION ...)` plus `app_version_suffix`
in `CMakeLists.txt`. `.github/scripts/version.sh` reads it for every release
workflow.

1. From the first change of a train to its first beta, `master` carries
   `-dev` (for example `0.18.12-dev`).
2. When a train is in, read the issue "Fetched libraries: new releases and
   advisories", open or closed (`BUILD.md`, "Third-Party Dependencies"), and
   decide what the train takes. Then one commit changes the suffix to `-beta.1`; tag it. A
   fix found while it soaks becomes `-beta.2`, and so on. `master` carries
   the last suffix set until the next commit that changes it, so a build of
   `master` made after a beta is tagged and before that commit reports
   itself as that beta.
3. Promote by clearing the suffix and nothing else; tag it.
4. The first change of the next train sets the next version with `-dev`.

Each step is a pull request titled `chore: set the version to <version>` that
changes only those lines (#415, #428, #449, #451). A beta's suffix change can
ride in the last pull request of a train instead, to save a CI round
(0.18.10's `-beta.2` and `-beta.3` did). Sentry reports `-dev` builds as `development`,
other suffixes as `pre-release`, and no suffix as `production`.

## Cutting a beta or a final release

1. Merge the version pull request, after everything meant to ride in it.
   For a release that follows a new league or a game patch, that includes a
   refreshed legacy reference dataset ("The legacy reference dataset",
   below).
2. Tag a `master` commit whose `CMakeLists.txt` reads exactly that version
   (normally the version pull request's merge commit), with a signed tag,
   and push it. The Release workflow refuses to create a draft from a tag
   whose signature GitHub does not verify: a lightweight tag, an unsigned
   annotated tag (as 0.18.11-beta.1 and 0.18.11 were), or one signed by a key
   that is not a signing key on the tagger's GitHub account. The 0.18.10 tags
   pass.

   ```sh
   git tag -s v0.18.12-beta.1 -m "Acquisition v0.18.12-beta.1"
   git push origin v0.18.12-beta.1
   ```

   Start the runner on the maintainer's Mac first, and wait until it is up:
   macOS is then built there. Otherwise it is built on a GitHub-hosted Mac,
   which GitHub often cannot allocate (`BUILD.md`, "Where CI runs").

3. The tag starts three workflows:
   - **Release** (`release.yml`). Its first job reads the version and fails
     within a minute if the tag is not `v<version>`, the version ends in
     `-dev`, the tag is not signed, or a final is not a scanned beta (step
     4). Then Linux, macOS and Windows build, test and package in
     parallel (`build-{linux,macos,windows}.yml`, each also uploading its
     debug symbols to Sentry). When all three have passed, the last job
     checks the three packages are named for the version, creates the
     Sentry release, and creates one **draft** release with generated notes
     and three files: the AppImage, the DMG and
     `acquisition_setup_<version>.exe`. A version with a suffix is marked as
     a pre-release.
   - **CodeQL** (`codeql.yml`), which fails on any open alert.
   - **Sanitizers** (`sanitizers.yml`).

   The release job does not wait for the CodeQL or sanitizer run of its own
   tag.
4. **A final release is always preceded by a beta.** Tag the final only
   after the beta's CodeQL and sanitizer runs came back clean (`BUILD.md`,
   "Code Scanning"). A finding is fixed on `master` and gets a new beta. The final's pull request
   clears the suffix and nothing else, so the final's tree is the beta's.

   The Release workflow's first job checks this on a final tag
   (`.github/scripts/check-final-is-scanned-beta.sh`). It fails unless some
   pre-release tag of the version (`v0.18.12-beta.1` for `v0.18.12`; a
   development tag, `v0.18.12-dev`, is not one) meets all of these:
   - that tag is a release's tag for the tree it is on: the tree's version,
     numbers and suffix, is the tag's;
   - the final's tree is exactly that tree with its suffix cleared:
     `CMakeLists.txt` reads `set(app_version_suffix "")` on the suffix line,
     and nothing else differs, in any file's content or mode;
   - for CodeQL and for Sanitizers, the last run that the push of that tag
     started on the commit the tag points to (the one with the highest run
     number) is completed and successful. A hundred such runs or more are
     refused: GitHub is asked for a hundred, and the last cannot be told.

   What was scanned is what ships: the tag need not be the version's newest
   pre-release, so a final may be an earlier beta again when a later one is
   given up.

   What makes a tag a release's is one rule, `version.sh`'s: the check asks
   it about the final and about every tag that could be its pre-release, and
   has none of its own.

   To ask before tagging, once the pull request that clears the suffix is
   merged, name the commit the final would be tagged on. This needs `gh` and
   the repository's tags (`git fetch --tags origin`):

   ```sh
   .github/scripts/check-final-is-scanned-beta.sh smallcatlabs/acquisition-qt v0.18.12 origin/master
   ```

   Asked this way it reads the tags of your clone, and `git fetch --tags`
   neither moves a tag that was moved on GitHub nor removes one that was
   deleted there. The Release workflow asks again on a fresh checkout, and
   its answer is the one that decides.

   **The steps checked by hand are run on that pre-release too.** Before the
   final is tagged, run the steps of the smoke list marked *By hand* ("The
   smoke list", below) on the packages of the pre-release the final will be:
   the one whose tree is the final's but for the suffix, which need not be
   the newest. What its packages show is what the final ships. No workflow
   checks that this was done.

5. **Publish by hand.** Read and edit the draft's notes, then publish. A
   published pre-release is offered to users by the update checker
   (`src/util/updatechecker.cpp`); a beta's draft may also be left
   unpublished (the 0.18.10 betas were). A final is published as the latest
   release.
6. The next train starts by setting the next version with `-dev`.

**Debug symbols go to Sentry only.** Releases carry the three packages and
nothing else. Each build uploads its symbols with
`.github/actions/sentry-symbols`: the `.pdb` with `acquisition.exe` on
Windows, `acquisition.debug` with the stripped `acquisition` on Linux, and
the dSYM with the executable on macOS. None of them is kept anywhere else,
not even as a workflow artifact.

## The legacy reference dataset

The application carries `data/legacy/legacy_reference.json`, which says what
forms a unique item has had, which can no longer be obtained (#840), and
which modifiers can no longer roll on a kind of item (#846). It
is not downloaded, so a release knows what its tree knew. Each league
retires something: before the version pull request of a release that follows
a league or a patch, refresh the copy of Path of Building's unique items,
add what the patch notes retire to `data/legacy/curated.json`, run the
script and review its diff, and check the retired modifiers against the
game data of the day. `tools/legacy_dataset/README.md`, "For each release",
has the commands. It goes in as a pull request of its own. No
workflow checks that it was done; the `legacy_dataset` test checks only that
the dataset is what the script writes from the inputs in the tree.

## Signing the macOS package

The DMG of a `v*` tag is signed with the Developer ID Application certificate
of Small Cat Labs LLC and notarized by Apple (`BUILD.md`, "Release
Packaging"). What the workflow needs is in the `macos-signing` environment of
the repository (Settings, Environments), which only `v*` tags may use:

| Secret | What it is |
|---|---|
| `MACOS_CERTIFICATE_P12` | The certificate, its private key and Apple's Developer ID G2 intermediate as one PKCS#12 file, base64 |
| `MACOS_CERTIFICATE_PASSWORD` | The password of that file |
| `NOTARY_API_KEY_P8` | An App Store Connect team API key with the Developer role, the text of its `.p8` file |
| `NOTARY_KEY_ID`, `NOTARY_ISSUER_ID` | The identifiers App Store Connect shows for that key |

The maintainer keeps the private key and the `.p8` file; neither can be
downloaded from Apple again.

- **The certificate expires on 25 January 2028.** A DMG signed before then
  keeps opening afterwards, because its signature carries a timestamp; only a
  new release needs a new certificate. To renew, the Account Holder of the
  developer account requests a new Developer ID Application certificate
  (developer.apple.com, Certificates) from a signing request for the same
  private key or a new one, and the first two secrets are set again. Build
  the PKCS#12 file with `-keypbe PBE-SHA1-3DES -certpbe PBE-SHA1-3DES -macalg
  sha1`: `security import` on a Mac does not read what OpenSSL 3 writes by
  default.
- **The API key does not expire.** Revoke it in App Store Connect (Users and
  Access, Integrations) and set the last three secrets again if it may have
  leaked.
- **To try signing on a branch,** add the branch to the environment's
  deployment rules, start Build & Package (macOS) by hand on it with `sign`
  on, and remove the rule afterwards. Each such run adds an entry to the
  notarization history of the account.

## The smoke list

Ten steps that take a person through the application: logging in, the cached
items, a refresh, prices, the search form and the forum shop. The scenario
tests are measured against them and cite them by number (`BUILD.md`,
"Application scenarios").

Each step says what a person does and sees, and then what checks it:

- **Covered** names the tests that run it. `scenario.starts-with-cached-items`
  is the scenario file
  `tests/scenarios/regular/starts-with-cached-items.scenario`, which CTest
  runs under that name: a text file of what a person does and what is then
  shown, a line each (`tests/scenarios/README.md`).
  `tst_applogin::poe2LoginShowsItsCharacters` is the test function
  `poe2LoginShowsItsCharacters` of `tests/tst_applogin.cpp`. A
  scenario file, and a test of `tst_appsmoke` or `tst_applogin`, runs on the
  real `Application`, on Qt's offscreen platform, which draws no native
  dialog, with the network answered from files. So it shows what the
  application does, and not what a browser, Path of Exile's servers or a
  screen do with it. A test of another suite runs on less than the
  application, and the line says on what.
- **By hand** says what no test runs on the real application. A person runs
  it in the packaged application, started with
  `--data-dir <temporary directory>`, before a final is tagged (step 4 of
  "Cutting a beta or a final release"). That directory keeps Acquisition's
  files apart from the person's own, and nothing else: a note, a tab's name
  or a forum post that a step changes is changed on the account for real.

The `smoke_list_names` test (`cmake/smoke_list_names.cmake`) fails when a
test named here is not one CTest has, or is one it has disabled, so a
renamed test cannot leave a step pointing at nothing; nor can a scenario
file moved out of `tests/scenarios/regular`, since CTest runs the files of
that directory and no others. It does not read what a test does, and it
does not see what one run of ctest leaves out.

1. **Log in, quit, and log in again.** On a data directory nobody has logged
   in on, click **Authenticate**: the browser opens Path of Exile's page.
   Approve the request: the browser says the page can be closed, and the
   login window shows *You are authenticated as "<account>"*. Choose a
   league and click **Login**: the main window opens. Quit and start again:
   the login window names the account without opening the browser, and
   **Login** opens the main window.
   - **Covered:** `scenario.the-browser-login-stores-the-token-and-logs-in`
     for the first login and the start after it, and
     `scenario.stored-token-is-refreshed-and-logs-in` for a start from a
     token the scenario stored. A URL handler stands in for the browser, the
     scenario sends the request the browser would make on coming back, and
     the script answers for Path of Exile.
   - **By hand:** the whole step, for the real browser and the real server:
     the browser opens, Path of Exile accepts the request and sends the
     browser back to Acquisition, and the token it granted logs in at the
     next start.
   - **Path of Exile 2:** choose the realm *poe2*: the league box offers the
     leagues of the account's characters. Log in and choose **Refresh all
     tabs**: the characters and their items are listed, with no stash tab.
     **Covered:** `tst_applogin::poe2LoginShowsItsCharacters`, over replies
     from before the API change of December 18, 2026. **By hand:** the same
     on an account with Path of Exile 2 characters.
2. **Start from cached items.** On a data directory that holds items from an
   earlier run, log in: the main window opens and stays usable while the
   items load, then lists the tabs and items of that run. No tab or
   character is fetched.
   - **Covered:** `scenario.starts-with-cached-items`; that the window stays
     usable while the items load,
     `tst_appsmoke::windowAnswersWhileTheCachedItemsLoad`.
3. **Refresh.** With one tab open, an item in it selected and the other tabs
   collapsed, choose **Refresh checked tabs**: every checked tab is fetched.
   With a tab's header selected, choose **Refresh Selected** from the list's
   context menu: that tab alone is fetched. After each, the list shows what
   changed in the game and nothing else: the selection, the current row and
   the collapsed tabs are as they were.
   - **Covered:** `scenario.refresh-checked-keeps-the-view` and
     `scenario.refresh-selected-keeps-the-view`.
4. **The price editor.** Select an item and type a value in the price box:
   nothing is saved while typing, and the row's price does not change. The
   value is saved, and the row shows it, on Enter, on choosing a buyout type
   or a currency (the price is saved with that choice), and on selecting
   other rows. It is saved on closing Acquisition too, and is there at the
   next start. Text that is not a price, such as `abc`, is shown in red;
   Enter then saves nothing, and the status line says the text is not a
   price. An item that its own note prices in the game is locked: with it
   selected, the price box is disabled. An item that shows the price of its
   tab's name is not locked, and can be given a price of its own
   (`docs/user/pricing.md`, "Prices set in the game").
   - **Covered:** `scenario.typed-price-is-saved-on-enter`: nothing saved
     while typing, the value saved on Enter, text that is not a price saving
     nothing with the status line saying so, and the lock on an item its
     note prices.
   - **By hand:** a typed value saved on choosing a buyout type or a
     currency, on selecting other rows, and on closing (the price is there at
     the next start); and the red text. Of these,
     `tst_mainwindow::typedValueThenCurrencyCommitsOnceAcrossEventLoop` and
     `tst_mainwindow::clickOnAnotherRowCommitsToTheRowsTypedFor` run the
     currency and the other rows on a window the test wires, and
     `tst_buyoutpanel::textThatIsNotAPriceCommitsNothingAndShows` the mark
     on the panel alone. No test closes the window on a typed value.
5. **Prices in force.** Price an item, give it a note in the game that is a
   price (`~b/o 5 chaos`) and refresh: the row shows the note's price.
   Remove the note and refresh: the row shows the price set in Acquisition
   again. Then a tab. Watch an item of it that has no price of its own,
   neither a note nor a price set in Acquisition, so not the item priced a
   moment ago. Price the tab: that item shows the tab's price. Rename the
   tab in the game to a name that is a price (`~price 9 chaos`) and refresh:
   it shows the name's price. Rename the tab back and refresh: it shows the
   tab's price again. An item with a price of its own keeps that price
   through all of this, which is the order `docs/user/pricing.md` gives
   ("Prices set in the game"): an item's note comes first, then the price
   set on the item, then the tab's name, then the price set on the tab. A
   tab's price is stored once, for the tab, and not once for each of its
   items; the window does not show that, and the test reads it from the
   store.
   - **Covered:** `scenario.note-price-overrides-and-gives-way` for the
     item, and `scenario.tab-name-price-overrides-and-gives-way` for the tab,
     on an item with no price of its own; the one stored row by
     `scenario.typed-price-is-saved-on-enter`. The order of the four prices
     is run by `tst_effectiveprice::readersAgree`, on the buyout manager and
     what reads a price from it, not on the application.
6. **A note's currency.** A note names its currency by one of the words
   `docs/user/pricing.md` lists ("Currencies"): `~b/o 5 jewellers`, for
   Jeweller's Orbs, shows as the item's price, *b/o 5 jewellers*. So does a
   note in a currency that is read from a note and cannot be chosen for a
   price in Acquisition, such as `~b/o 2 annul`.
   - **Covered:** `scenario.note-price-overrides-and-gives-way`, whose note
     is the first; Jeweller's Orb is one of the nineteen currencies a price
     can be set in. A note in a currency read only from notes is run by
     `tst_buyoutmanager::noteOnlyCurrencyIsNeverPosted`, with
     `~price 3 offer-gift`, on the buyout manager alone and not on the
     application.
7. **The Priced filter.** Open *Miscellaneous* in the search form and set
   **Priced** to *Yes*: the list shows only what has a price. In a tab that
   has no price, set a priced item's buyout type back to *[Inherit]*: the item
   has no price now, and its row leaves. Select that tab's header and price the
   tab: its items that had no price join, that one among them. The header
   stays selected, and a tab that was collapsed stays collapsed.
   - **Covered:** `scenario.priced-filter-follows-prices`.
8. **Number fields of the search form.** A number with a decimal comma, such
   as `0,5`, is taken, and the list is filtered by it. `5%` is not a number:
   the field shows it in red and nothing is filtered out.
   - **Covered:** `scenario.number-fields-take-a-comma-and-refuse-a-percent`,
     on one field, the item level's minimum.
     `tst_searchform::numberFieldsRejectTextThatIsNotANumber` runs the other
     kinds of field, a socket colour and a mod's value, on a form the test
     wires.
9. **The forum shop.** Use a forum thread of one's own that is kept for
   testing, whose contents may be replaced, and never a shop thread in use.
   An update rewrites every thread it is given with the prices this data
   directory holds, which here is one test price
   (`docs/user/forum-shop.md`, "Publishing"); the temporary data directory
   keeps Acquisition's files apart, not the forum's posts. With that thread
   and a POESESSID set (**Shop > Forum shop thread...**, **Shop > Update
   shop POESESSID**) and an item priced, choose **Shop > Update forum
   shop(s)**: the status line says *Shop threads updated*, and the thread
   lists the items the user priced, each at its price, and none the game
   priced. **Shop > Copy shop data to clipboard** then copies the same text
   and posts nothing.
   - **Covered:** `scenario.manual-shop-update-posts-the-users-prices`: what
     is asked of the site and in what order, the form that is posted, the
     shop in it, and the clipboard.
     `scenario.automatic-shop-update-waits-for-a-clean-refresh` goes beyond the
     step: with **Shop > Automatically update shop** ticked, a refresh that
     skipped a tab posts nothing, a clean refresh posts the shop with the
     user's price in it, and a second clean refresh, nothing having changed,
     posts nothing more. The forum of both is an edit page and a saved page
     captured from the real one, and a list of tabs the fixture writes.
   - **By hand:** on a thread kept for testing, never a shop thread in use,
     since the update replaces what the thread holds: that the real forum
     accepts the post and the thread then reads as it should. The scenarios
     answer the post with the captured page whatever was sent, and their
     requests carry no cookie, so only here is the POESESSID sent to the
     site.
10. **On Windows.** The steps above, in the application installed on
    Windows.
    - **By hand:** the parts marked by hand above, in the application that
      `acquisition_setup_<version>.exe` installs. The tests named above run
      on Windows without a person: when the Release workflow builds a tag
      (`build-windows.yml`), and in the pull-request job, which does not
      gate.

## When something fails

- **The version job fails**: nothing was built. Delete the tag
  (`git push origin :refs/tags/<tag>` and `git tag -d <tag>`), fix the
  version on `master` through a pull request, and tag again.
- **One platform fails for a passing reason** (a runner, a download, a
  timeout): open the Release run and use **Re-run failed jobs**. Only the
  failed build runs again, and the release job runs once it passes. If macOS
  was built on the maintainer's Mac, start its runner again first: the re-run
  keeps the Mac that was picked, and that runner takes one job.
- **A platform fails for a real reason** (a test, packaging): nothing was
  released. The fix goes into `master` with the next `-beta.N`, which is
  tagged.
- **Apple does not notarize the DMG** ("Notarize the DMG" fails): the step
  prints Apple's log, which names each file it refused and why. An expired or
  revoked certificate, or a file `macdeployqt` did not sign, shows there. If
  the certificate has expired, renew it ("Signing the macOS package") and
  use **Re-run failed jobs**; a file that is not signed is a real failure,
  fixed on `master`.
- **Apple's notary service does not answer** (the same step times out after
  30 minutes, or cannot connect): use **Re-run failed jobs**.
- **GitHub cannot allocate a Mac** (the macOS job is cancelled after 15
  minutes, "not acquired by Runner of type hosted"): this happens only when
  the maintainer's runner was not up as the tag was pushed (step 2). Try
  **Re-run failed jobs** once. If it is still stuck, let the tag's run finish, or cancel it
  only after its Linux and Windows builds have passed: the fallback takes
  their packages from that run, and a cancelled build leaves none. Then start Release by hand (Actions, Release, Run workflow) on the
  tag, with `dry_run` off and `macos_runner: laptop`, and start the one-job
  VM on the maintainer's Mac (`BUILD.md`, "Platform Notes"). That run builds
  only macOS; its release job takes the Linux and Windows packages from the
  run the tag push started (the newest such run for the tag's commit) and
  creates the draft. If `dry_run` is left on, it creates nothing and says
  so in the run summary; start it again with `dry_run` off.
- **The macOS job waits for the maintainer's runner** (`Pick Mac runner` chose
  it, and it went down before it took the job): start the runner again, and it
  takes the job. To build on GitHub's Mac instead, stop the runner, cancel the
  run and use **Re-run all jobs**: "Re-run failed jobs" keeps the choice.
- **The tag is not signed**: the version job fails and nothing is built.
  Delete the tag, make it again with `git tag -s`, and push it.
- **A final is not a scanned beta**: the version job fails and nothing is
  built. The error names every tag that could be the final's pre-release
  with what it fails first, then the scan that has not passed on the tag
  whose tree the final is, or the files that differ from the pre-release
  with the fewest that do. If a scan of that tag is still running, wait for
  it to pass and use **Re-run failed jobs**. Otherwise delete the final's
  tag and set the next `-beta.N` on
  `master`, after the fix if a scan failed; tag it and let CodeQL and the
  sanitizers pass on it. Then clear the suffix in a pull request that
  changes nothing else, and tag the final again.
- **The release job fails before the draft exists**: re-run it. The error
  names what it expected and found. Re-running repeats the Sentry step
  safely: for a release that exists Sentry answers `208 Already Reported`,
  which `sentry-cli releases new` takes as success.
- **The Sentry step fails**: it cannot block the draft (it continues on
  error) and shows as a failed step in a green job. Symbols were uploaded by
  the builds; only release health and suspect commits are missing. Create it
  by hand with `sentry-cli releases new acquisition@<version>`, then
  `set-commits --auto` and `finalize`, or leave it: Sentry also creates the
  release from the first event that names it.
- **The release job fails after the draft exists**: attach what is missing
  with `gh release upload <tag> <files> --clobber`, or delete the draft
  (`gh release delete <tag>`, which keeps the tag) and re-run the job.
- **The workflow cannot work at all**: download the run's artifacts
  (`gh run download <run-id> -D dist`) and create the draft by hand:
  `gh release create <tag> --draft --generate-notes --verify-tag`, with
  `--prerelease` for a suffix, and the three packages.

A single platform can also be built from its own workflow (Actions, Build &
Package, Run workflow). That run uploads its symbols to Sentry and its files
as workflow artifacts; it never creates or changes a release.

## Trying the workflow without a tag

Starting Release by hand on a branch, with `dry_run` on (the default), runs
the version job (which only reads the version, because the ref is not a tag)
and all three builds (only macOS with `macos_runner: laptop`), and skips the
release job. Note that the builds upload
symbols to Sentry. Only a tag exercises the tag, signature and scanned-beta
checks, the release job and the draft; a dry run on a tag skips the
signature and scanned-beta checks. The DMG of a branch is not signed or
notarized; that of a `v*` tag is, in a dry run too ("Signing the macOS
package").
