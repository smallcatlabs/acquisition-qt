# Releasing Acquisition

How a version goes from `master` to a published GitHub release. Building and
the CI checks themselves are in `BUILD.md`.

## The version

The version has one source: `project(VERSION ...)` plus `app_version_suffix`
in `CMakeLists.txt`. `.github/scripts/version.sh` reads it for every release
workflow.

1. From the first change of a train to its first beta, `master` carries
   `-dev` (for example `0.18.12-dev`).
2. When a train is in, one commit changes the suffix to `-beta.1`; tag it. A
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

## When something fails

- **The version job fails**: nothing was built. Delete the tag
  (`git push origin :refs/tags/<tag>` and `git tag -d <tag>`), fix the
  version on `master` through a pull request, and tag again.
- **One platform fails for a passing reason** (a runner, a download, a
  timeout): open the Release run and use **Re-run failed jobs**. Only the
  failed build runs again, and the release job runs once it passes.
- **A platform fails for a real reason** (a test, packaging): nothing was
  released. The fix goes into `master` with the next `-beta.N`, which is
  tagged.
- **GitHub cannot allocate a Mac** (the macOS job is cancelled after 15
  minutes, "not acquired by Runner of type hosted"): try **Re-run failed
  jobs** once. If it is still stuck, let the tag's run finish, or cancel it
  only after its Linux and Windows builds have passed: the fallback takes
  their packages from that run, and a cancelled build leaves none. Then start Release by hand (Actions, Release, Run workflow) on the
  tag, with `dry_run` off and `macos_runner: laptop`, and start the one-job
  VM on the maintainer's Mac (`BUILD.md`, "Platform Notes"). That run builds
  only macOS; its release job takes the Linux and Windows packages from the
  run the tag push started (the newest such run for the tag's commit) and
  creates the draft. If `dry_run` is left on, it creates nothing and says
  so in the run summary; start it again with `dry_run` off. Only a run
  started by hand, which needs write access to the repository, can send a
  job to that machine; a tag push never does.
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
signature and scanned-beta checks.
