# Building Acquisition

Acquisition is a C++23 Qt Widgets application. It can be built on Windows,
macOS, and Linux with CMake and Qt 6.

The CMake project currently requires Qt 6.11 or newer with these Qt modules:

- Core
- Gui
- Network
- Network Authorization
- Sql
- Test
- Widgets

## CMake

CMake 3.31 or newer. That is the oldest CMake the tree configures under, and
the reason is a dependency: the fetched glaze v9.1.0 requires it. An older
CMake is refused on the first line of `CMakeLists.txt`.

The number is written wherever CMake needs to be told it, and a change of it
changes them all:

- `cmake_minimum_required` in `CMakeLists.txt`;
- `cmakeMinimumRequired` in `CMakePresets.json`;
- `cmake_minimum_required` in the scripts under `cmake/` that state one, and
  in the `mutex_definition` fixture (`tests/fixtures/cmake`). A script run
  with `-P` starts with no policy set, so one that needs a policy states the
  project's minimum to get the project's.

No job runs CMake 3.31. The workflows install no CMake and take what their
images carry, which today is a CMake 4. So the minimum is tried by hand, when
it is set and when a script under `cmake/` is added or changed. With the
`cmake` wheel no install is needed:

```sh
uvx --from cmake==3.31.10 cmake --version
uvx --from cmake==3.31.10 cmake -D "SOURCE_DIR=$PWD" -P cmake/decision_citations.cmake
```

The second line is a script run as its `add_test` in
`tests/source_checks/CMakeLists.txt` runs it, with that test's arguments
(paths absolute, as CTest gives them).
When the minimum was set (#614), the `dev` preset configured, built and
passed its tests under CMake 3.31.10, on Linux.

## Compiler Requirements

Acquisition uses C++ coroutines (via QCoro), which need more than a compiler
that accepts `-std=c++23`. CMake checks these floors explicitly and fails the
configure step below them:

- GCC 14 or newer
- Clang 19 or newer
- AppleClang 17.0.0.17000319 or newer (Xcode 26.0)
- MSVC 19.40 or newer (Visual Studio 2022 17.10)

The MSVC minimum is the one QCoro v0.13.0 documents. The other three are
stricter:

- GCC below 13 miscompiles coroutines with captures in temporary lambdas. GCC
  14 is the oldest compiler any build uses: the AppImage's, on Ubuntu 24.04
  ("Platform Notes"). Every pull request is built and tested with it too
  ("Protected Branch"). GCC 13 built the project when the floor was moved
  (Ubuntu 24.04's GCC 13.3), but its branch is closed and nothing tries it.
- Xcode 16's libc++ keeps `std::jthread` and `std::stop_token` behind
  `-fexperimental-library`, so Xcode 16.4 cannot build the project. Xcode 26.0
  can: on GitHub's macOS images Xcode 16.4 failed, and 26.0.1, 26.1.1, 26.2,
  26.3, 26.5 and 26.6 built. Xcode 16.4 and 26.0 both call their compiler AppleClang 17.0.0; CMake
  tells them apart by the build number (17.0.0.17000013 and 17.0.0.17000319).
  Xcode 26 runs on macOS 15.6 or later.
- libstdc++ declares `std::expected` only to a compiler that reports C++20
  concepts in full (`__cpp_concepts` 202002L), which Clang does from 19. On
  Ubuntu 24.04, with GCC 14's libstdc++ and `-DACQ_WERROR=ON`, Clang 18.1.3
  failed on `std::expected`, and Clang 19.1.1 built the project and passed
  its tests (#632). With libc++, `std::jthread` and `std::stop_token` need
  libc++ 20, and no build has tried it: the official Qt kits for Linux are
  built against libstdc++. No job builds with Clang 19, so nothing checks this
  floor again; the clang-tidy job reads the code with a newer Clang ("Static
  analysis").

## Third-Party Dependencies

CMake fetches third-party libraries (sentry-native, glaze, cpp-semver, spdlog,
QCoro, and QXlsx) at configure time via FetchContent; the vendored qdarkstyle
lives in `deps/`. Each is pinned by commit in `CMakeLists.txt`, with its release
tag in a trailing comment. A tag can be moved and a commit cannot, so a build
uses the sources that were reviewed or fails to configure.

`.github/workflows/dependencies.yml` compares the pins once a week with what
the libraries' projects publish. It keeps moved tags, newer releases and
advisories in one issue, "Fetched libraries: new releases and advisories", and
comments there only when something is new. To see the findings without the
issue, run `.github/scripts/watch-dependencies.py`. It does not look at the
libraries sentry-native brings as submodules, such as crashpad.

The application also carries third-party data: the legacy reference dataset
(`data/legacy/legacy_reference.json`), which a script writes from a copy of
Path of Building Community's unique items, kept in `data/legacy/pathofbuilding`
at the commit its `REVISION` names, under the MIT licence beside it. The
dataset carries that licence's notice in itself.
`tools/legacy_dataset/README.md` says how it is made and refreshed; the
`legacy_dataset` test fails when the dataset is not what the script writes
from the copy.

`THIRD_PARTY_NOTICES.txt` carries the licence notices of all of this, of what
the libraries bundle, and of the font in `assets/fonts`. It also says whose
the other images of `assets/` are: the game's interface artwork that draws an
item's tooltip is Grinding Gear Games', under no licence (#958), and the
application icon is in the public domain. It is kept by hand: when a library
is added, a new version brings other code or another licence, or an image is
added to `assets/`, change it in the same pull request. Every package carries
it beside `LICENSE`, and its workflow checks that it does (#902).

QCoro is pinned exactly at v0.13.0 — a hard floor, not a preference:
the coroutine semantics acquisition relies on are verified at that release (see
`docs/design/network-redesign.md`, "Dependency: QCoro"). Its examples and tests
are kept out of the build with `QCORO_BUILD_EXAMPLES=OFF` and
`QCORO_BUILD_TESTING=OFF`; the global `BUILD_TESTING` flag is never touched, so
acquisition's own test suite stays enabled.

glaze is the dependency most likely to raise a floor. It already sets the
CMake minimum ("CMake"). It aims to support only the latest three releases
of GCC and Clang, and v9.1.0 is tested with Clang 18 and newer and GCC 13 and
newer. When glaze is bumped, compare the compilers its README names with
"Compiler Requirements". No job builds with Clang 19 (#632), so a newer glaze
that leaves it behind would go unnoticed.

QXlsx links against Qt's private Gui module (`GuiPrivate`), which a
distribution's Qt usually does not ship. Only the legacy buyout importer
(`src/legacy/`, the `acquisition_legacy` library) uses QXlsx. Configure with
`-DACQ_LEGACY_IMPORT=OFF` to build without it. QXlsx is then not fetched, the
application has no Buyouts menu, and the importer's suites (`tst_legacydatastore`,
`tst_legacybuyoutimporter`, `tst_qxlsx`) are left out. Releases build with it
on, which is the default.

For day-to-day development, Qt Creator Community is the easiest setup on all
supported platforms. Open the repository as a CMake project, configure a Qt 6.11+
desktop kit, and build the `acquisition` target.

## Command Line Build

`CMakePresets.json` defines four build trees, each under `build/<preset>`:

| Preset | Build type | Use |
|---|---|---|
| `dev` | Debug | day-to-day development |
| `release` | Release | an optimized build; what the Windows pull-request job builds |
| `check` | Debug without optimization or debug information, Ninja, `ACQ_WERROR`, and libstdc++'s bounds checks (`_GLIBCXX_ASSERTIONS`) | what the required pull-request job builds (see Tests) |
| `asan` | RelWithDebInfo + AddressSanitizer + UndefinedBehaviorSanitizer | test suite only; see below |

CMake has to be able to find Qt. Either export `CMAKE_PREFIX_PATH` or put it in
a `CMakeUserPresets.json` (ignored by git):

```sh
export CMAKE_PREFIX_PATH=<qt-install>/6.11.3/<compiler>   # e.g. ~/Qt/6.11.3/macos
export CMAKE_GENERATOR=Ninja                              # optional, faster
```

From the repository root:

```sh
cmake --preset dev
cmake --build --preset dev
```

Replace `dev` with `release` for an optimized build. The executable is written
to the build tree. Run it with a temporary data directory while testing:

```sh
./build/dev/acquisition.app/Contents/MacOS/acquisition --data-dir /tmp/acq-data --log-level debug   # macOS
./build/dev/acquisition --data-dir /tmp/acq-data --log-level debug                                  # Linux
```

With Ninja or Makefiles, configuring a preset also writes
`build/<preset>/compile_commands.json`, the compile command of every source
file, which clangd and clang-tidy read.

### Memory and parallel jobs

A translation unit of this project can need more than a gigabyte to compile
(a test suite needs 0.7 GB on average and up to 1.4 GB, with GCC 16 in a
Debug build, #476), and a library's units all become ready at once. With
Ninja the first-party sources compile in a job pool whose size follows memory
instead of hardware threads: one job for every 2 GB of the machine's memory
or, on Linux, of the memory limit of the control group the configure step
runs in, whichever is smaller. Configuring prints the size:

```
-- First-party sources compile 15 at a time (31433 MB of memory); -DACQ_COMPILE_JOBS=<n> changes it.
```

Set the size yourself when that guess does not fit where the build runs:
several builds at once on one machine, a memory limit CMake cannot see (a
virtual machine's balloon, a job scheduler), or memory to spare.

```sh
cmake --preset dev -DACQ_COMPILE_JOBS=4
```

The value stays in the build tree's cache; `-UACQ_COMPILE_JOBS` goes back to
the computed size. `--parallel <n>` on the build still caps every job, these
included. The pool is in `cmake/compile_pool.cmake`; the fetched dependencies
and the links run outside it, and the other generators have no job pools and
ignore it.

The presets are a convenience, not a requirement: `cmake -S . -B <dir>` with
the same cache variables builds the same thing, and the release workflows
still configure that way.

## Tests

The checked-in tests use Qt Test and are registered with CTest. After building:

```sh
ctest --preset dev -j
```

`-j` (`--parallel`) with no number runs as many tests at a time as the
machine has processors, `-j 4` runs four, and without it CTest runs one at a
time, which takes about four times as long as `-j 4` does. The workflows run
`--parallel`. The presets do not say it for you: under the minimum CMake
a test preset's `jobs` is a number, the same for a laptop and a runner, and
"as many as there are processors" needs preset version 11 (CMake 4.3).

Tests can run side by side because they share nothing: each takes its files
from a temporary directory of its own (`QTemporaryDir`, or the `SCRATCH`
directory its `add_test` names), a listener binds a port the system gives
it, and a screenshot is named after its suite and function. Keep a new test
that way. A test that needs the machine's other processes to stay as they
are has `RUN_SERIAL` in `tests/CMakeLists.txt`, with the reason; `tst_shell`
is the only one.

Where the temporary directory is decides how long the tests on files take:
SQLite syncs a file to disk at its writes, and the tests on stores sync
thousands of times. On the Windows runner the system disk, which has the
temporary directory, takes 7 ms for a sync and the disk with the checkout
0.35 ms, so the Windows job of `tests.yml` sets `TMP` and `TEMP` to the
runner's temp directory for its test step: 96 s where it took 216 s. A test
step that is slow on one machine and not on another is first a question of
the disk under `TMP` (`TMPDIR` on Linux and macOS).

GUI-dependent tests are configured by CMake to use Qt's offscreen platform.

Every suite is linked into one executable, `acq_tests`, and CTest runs each
suite in a process of its own under the suite's name (`tst_search`). To run
one suite, or one test function of it, name the suite first and pass Qt Test's
arguments after it; `acq_tests` with no argument lists the suites:

```sh
ctest --preset dev -R '^tst_search$'
QT_QPA_PLATFORM=offscreen ./build/dev/tests/acq_tests tst_search
QT_QPA_PLATFORM=offscreen ./build/dev/tests/acq_tests tst_search <function> -v2
```

### Adding a test

A suite is a file `tests/tst_<name>.cpp` holding one Qt Test class. It
includes `testsuite.h` and ends with one registration line where a Qt Test
program has `QTEST_MAIN`, before its `#include "tst_<name>.moc"`:
`ACQ_TEST_MAIN(Class)` when it needs a `QApplication` (widgets), otherwise
`ACQ_TEST_GUILESS_MAIN(Class)`. Then add `acq_add_test(tst_<name>)` to
`tests/CMakeLists.txt`, or `acq_add_test(tst_<name> GUILESS)` for a suite
without a `QApplication`: it is compiled against the core library alone, with
no Qt Widgets header in reach. A suite that must run one test function per
process registers with `ACQ_TEST_SCENARIO_MAIN` and `acq_add_scenario_test`,
as `tst_workerintegration` does, or with `ACQ_TEST_GUI_SCENARIO_MAIN` when it
needs a `QApplication`, as `tst_appsmoke` and `tst_applogin` do.
`acq_add_scenario_test` takes the suite's name and reads its test functions
from the suite's source, so a scenario is named in one place: a slot declared
under `private slots:` is a CTest entry at the next build, with nothing to
add to `tests/CMakeLists.txt`. The slots are read as text
(`cmake/test_slots.cmake`), each written `void <name>();` on a line of its
own; the configure step refuses a line there that it cannot read, and a
second `private slots:` section however its heading is written, and does not
pass over either. The reader carries its control (`cmake/check_control.cmake`):
when the configure step includes it, before it reads a suite, it reads suites
it writes itself, one it must read whole and one for each thing it must
refuse.

What a suite includes is most of what it costs to compile (#476), so:

- Include `<QTest>` and the Qt classes the file names (`<QSignalSpy>`), not
  the module header `<QtTest>`.
- A fixture more than one suite uses is declared in a header and defined in a
  `.cpp` file of a test support library (`tests/CMakeLists.txt`):
  `acq_testsupport_core` for what needs only the core library,
  `acq_testsupport` for what builds a window. A suite then compiles the
  fixture's declaration, not its body. The shared headers older than this
  rule (`appfixture.h`, `mainwindowfixture.h`, the `fake*.h` doubles and
  others) are still header-only.
- A test of what the application logs uses `LogCapture` (`logcapture.h`): it
  stands in for spdlog's default logger while it lives, touches no logger's
  sinks (F42), and takes its own logger out of spdlog's registry when it
  goes. The suites older than it each carry a capture of their own.
- glaze is expensive, and it enters a file only through
  `util/json_glaze.h`, from a `.cpp` file (the `glaze_boundary` test). A
  suite that only needs a value parsed or written uses a helper from
  `testfixtures.h` (`makeTestWireItem`, `serializeTestToken`) or
  `util/json_readers.h`, and leaves glaze to the suites that test the JSON
  itself. A reader for the whole of an item is the most expensive thing to
  ask of it, and the tests have one: `strictread.h` reads a reply, an item or
  a league account and refuses a key no type names. Its header names nothing
  of glaze, and `tst_payloads`, the audit and `makeTestWireItem` all read
  through it.

What a test on files waits for when it runs is the sync to disk, not the
opening of a file: on the Windows runner's system disk a sync takes 7 ms and
opening and writing a file under one, and syncs queue when tests run side by
side. SQLite syncs at every write of a connection that was not told
otherwise, several times. So a connection of a test's own to an SQLite file,
to arrange what the application then finds or to read what it left, is a
`TestSqliteFile` (`testfixtures.h`), or a helper that makes one for a call
(`runOnSqliteFile`, `querySqliteFile`, `dumpSqliteContent`): it sets
`PRAGMA synchronous=OFF`, which is the connection's and is not written to
the file. The application opens its own connections, and they sync as it
tells them to. A connection that leaves a file as a stopped build leaves it
(a hot journal, a log not written back) is opened by hand, as
`tst_userstoremigration` does.

All suites share one link. Keep a file's helper classes and functions in an
anonymous namespace or `static`, and give the test class a name no other suite
uses: two different definitions of one name at namespace scope compile and
link without an error, and the program uses one of them for both. A file that
still ends with `QTEST_MAIN` fails the link with a second `main`. A
`tst_*.cpp` that `tests/CMakeLists.txt` does not name is neither built nor
run.

A struct that glaze reads or writes by reflection cannot be in an anonymous
namespace: Clang and MSVC refuse it, and GCC does not, so the Linux check
passes and only the advisory jobs fail.
Use a standard container or a wire type; if a struct of the suite's own is
needed, put it in a namespace named after the suite.

`.github/workflows/tests.yml` builds the `check` preset on Linux with GCC 14,
the AppImage's compiler, and runs the whole suite on every pull request and
every push to `master`; that job is the one required check. The preset sets
`ACQ_WERROR`, which makes a warning in first-party code an error, and the
Windows job does too; `dev` does not. It compiles without optimization, because that is quicker and the tests
run about as fast, and it keeps assertions on. Some warnings appear only in an
optimized build, and no check fails for those. The optimized build is tested by
the Windows job, the nightly sanitizer run and the release builds. In an
optimized configuration too, with GCC and Clang, the suites and the tools
under `tests/` are compiled without optimization: the optimizer was most of
what a suite cost to compile, and a suite is run once (`tests/CMakeLists.txt`
has the rule and its exceptions: the two benchmarks, `gamedata_benchmark` and
`items_benchmark` ("The items benchmark", below), and the Windows compiler,
where it saved nothing). To build what the check builds:

```sh
cmake --preset check
cmake --build --preset check
ctest --preset check --parallel
```

Run the suite locally before opening a pull request; a change to behaviour
comes with a test that fails without it.

### Source checks

A source check is a test that reads the checkout and needs nothing that is
built: the boundaries between libraries as their sources show them, the
decisions a comment cites, the scenario files, the tests of the scripts.
`tests/source_checks/CMakeLists.txt` is the list of them, and the only one.
That file has two readers.

`tests/CMakeLists.txt` adds the directory, so every source check is a CTest
entry of every build, and `ctest --preset dev` runs it with the suites.

The directory is also a CMake project of its own, with no languages, so it
configures without Qt and without a compiler:

```sh
cmake -S tests/source_checks -B build/source-checks
ctest --test-dir build/source-checks --parallel
```

The required Linux job runs these two commands before it installs Qt
("Run the source checks" in `.github/workflows/tests.yml`). A broken rule
fails there in seconds, and it fails when the build fails too. While the
checks were entries of the build alone, they reported only after everything
had compiled, and not at all in a run whose build failed (#1023). From an
export of the repository with no build directory, the project configures in
0.2 s and its checks pass in about 5 s on a Mac, run side by side, and in
twice that while the machine does other work: the time `decision_citations`
takes, the longest of them. `ctest` ends with the names of the checks that
failed.

Both readers run the same `add_test` calls, so a check that is added to the
file is in both, with one command. A check belongs there when its command
names only files of the checkout, a directory under
`CMAKE_CURRENT_BINARY_DIR` to write in, and what every CMake run has. A
check that names a target, a file the build generates or the build's own
tests stays in `tests/CMakeLists.txt`. Three do: `core_boundary` reads file
lists that CMake writes when it generates, and the library's archive;
`smoke_list_names` asks the built tests (#570); `filters_boundary` reads its
archive. The rule of `filters_boundary` on what the filter core includes
needs no archive, so it is a source check as well,
`filters_boundary_includes`.

Some of the source checks are run by Python (`python3 -I`): the tests of the
scripts under `tests/` and `tools/`, `mutation_data` and its cases, and
`scenario_lint`. Where CMake finds no Python 3 they are not registered, and
the configure says which; an interpreter older than 3.11 leaves out the two
`mutation_data` tests. Under GitHub Actions, which CMake knows by
`GITHUB_ACTIONS`, as it does for the Qt pin, the configure fails instead: a
job that left them out would pass, and nobody would see them missing. The
`source_checks_without_python` test configures the directory without Python
both ways (`cmake/source_checks_python_test.cmake`).

Some rules are held by a script that reads the sources as text, run with
`cmake -P`: `filters_boundary_includes`, `filters_boundary` and
`core_boundary` (`cmake/boundary_check.cmake`), `glaze_boundary`,
`payloads_boundary`, `worker_network_boundary` and `decision_citations`. Such
a test is green on a tree that keeps the rule whether or not the script still
refuses anything. So each script but the last carries a control
(`cmake/check_control.cmake`): on every run it first writes a small tree into
the build directory that breaks each of its rules once, and fails unless it
refuses everything planted there; only then does it read the real tree. A
script that has stopped seeing fails by itself. A rule added to a script
comes with a line of the control that breaks it, and the pull request that
changes a rule says how the violation was planted in the tree by hand and
seen to fail: the control shows that a rule refuses, not what it accepts.
`decision_citations` has a second test instead, `decision_citations_cases`,
which runs it on small trees of each rule's cases. `scenario_lint`
("Application scenarios", below) carries its control the same way, in the
script: tables, settings and scenario files with one mistake each.

A script that walks a source's lines gets them from
`cmake/source_lines.cmake`, not from `file(STRINGS)` as a list: a CMake list
joins lines at an unmatched square bracket, so a check that walked one passed
over the lines after such a bracket (#606). The reader is still
`file(STRINGS)`; its lines come back one to an element, each as the file has
it. Each control plants its violation after such a line.

### Window tests

`tests/viewtranscript.h` prints what a `QTreeView` shows, one line per
visible row with marks for expanded or collapsed, selected and current. A
window test takes the print before and after the operation it is about and
checks that only the lines it names changed (`viewTranscriptChanges`), so a
dropped selection or a re-opened tab fails a test written about something
else. Keep the scenes small and the expected text inline in the test.

A window test does not wait on the clock for the window. The waits the
window makes before it acts on typing, on a selection that moves or on the
replies of a refresh are named in `src/ui/uidelays.h`, and `acq_tests` runs
with all of them at zero: what the window puts off still happens from the
event loop, after what was asked before it, and takes no time. A test that
expects something waits for it (`QTRY_COMPARE`). A test that expects nothing
more to happen calls `settleEvents()` (`testfixtures.h`), which runs the event
loop until a turn of it delivers nothing, and then looks; it does not sleep
past a timer. A test about one of the waits sets its own, as
`deltaResizeDebounceCoalescesBurst` does. The shop of `MainWindowFixture`
runs on a `FakeScheduler` (`shopScheduler`): the pause it makes between two
requests ends when the test advances that clock.

Set `ACQ_TEST_SCREENSHOT_DIR` to a directory and a window test saves PNGs
there (`QWidget::grab()`) at the steps it names (`saveTestScreenshot`) and,
with a `ScreenshotOnFailure` in scope, when it fails; unset, nothing is
saved. The offscreen platform does not draw native dialogs. The
Tests workflow uploads the directory when a run fails.

```sh
ACQ_TEST_SCREENSHOT_DIR=$PWD/build/dev/screenshots ctest --preset dev -R tst_mainwindow
```

### Application scenarios

The files of `tests/scenarios/regular` run the release smoke list
(`RELEASE.md`, "The smoke list") on the real `Application`
(`tests/appfixture.h`): everything `main()` builds, over a temporary data
directory, with the network answered from files by
`tests/scriptednetwork.h`. The scene is three stash tabs from
`tests/fixtures/scenes`, in the user store before the application starts
and served again to a refresh. The start is that of an installed, signed-in
Acquisition: the data directory is one this version used last, so nothing
is backed up, and a stored login is refreshed as the application starts. A scenario is a text file, a line for each
thing a person does and for each thing then shown, read by one interpreter
(`tests/scenario.cpp`); `tests/scenarios/README.md` has the words. Each file
is its own process and its own CTest entry, `scenario.<file>`; a new one is
a file in that directory, and nothing is compiled or registered for it.
`tests/tst_appsmoke.cpp` and `tests/tst_applogin.cpp` hold the scenarios
that are not files (of the login: a socket that never answers, bytes no URL
class writes, a server that counts requests on the application's clock, and
the user stores that cannot be used): each function of those two is its own
process and CTest entry, `tst_appsmoke.<scenario>` ("Adding a test"). The rules of the login are not
scenarios but two tables, a transition to a row: `tests/tst_oauthmanager.cpp`
has those of the login's state machine and `tests/tst_logindialog.cpp` those
of the login window's league lists, both on the manager and the window alone
(`tests/loginbench.h`), with a network a row answers by hand. A rule of the
login is a row there; what the rest of the application does with a login is
a scenario file, with a URL handler in place of the browser and a request
over the loopback for its coming back.

```sh
ctest --preset dev -R '^scenario\.'
QT_QPA_PLATFORM=offscreen build/dev/tests/acq_tests scenario tests/scenarios/regular/refresh-checked-keeps-the-view.scenario --trace
```

A mistake in a scenario file does not wait for the build. The interpreter
stops at a file's first mistake, after it has run the lines before it.
`tests/scenario_lint.py` reads the files and runs nothing (#1025), and it is
the `scenario_lint` test, one of the source checks:

```sh
python3 -I tests/scenario_lint.py [<file.scenario> ...]
```

With no file it reads every file under `tests/scenarios`. It reports every
line that is none of the driver's words or is not written in the word's
form, a `check` of a thing the driver cannot show, a line on the wrong side
of `start`, expected lines that follow no `check`, and a file that holds the
steps and the expected lines of another. It also reports a `setting` whose
key `AppSettings` does not name. It keeps no list of words. The forms are
read from the two tables the driver dispatches on (`tests/appdriver.cpp`),
and the keys from `src/appsettings.h`; if it
cannot read one of them as it expects, the test fails and says which. A
setting that `AppSettings` makes by a function has no key in the header: the
key is taken to be the function's name, or to begin with it and `_`, as
`league` and `league_poe2` do, and which of those keys there are the driver
says when the file is run. What
only the running application knows it cannot see: a row that the tree does
not show, a list's entries, what a checkpoint prints.

A scenario does not sit through the application's own waits. What a session
waits on between requests, the rate limiter's pacing and the shop's pauses,
runs on the clock the application is built with: real time in `main()`, and
in a scenario a clock that is real time plus what the scenario has skipped
(`tests/scenarioclock.h`). A scenario file says nothing of time: every line
of it finds the application settled. In a test function,
`AppFixture::waitFor` waits for a condition and,
whenever the event loop has nothing left to deliver, moves that clock to the
next thing the application waits for; `refresh` waits that way. A scenario
that expects nothing more to happen calls `settle()`, which runs the event
loop and the clock until nothing waits on either, and then looks. A wait
with `QTest::qWaitFor` still works, in real time: about a quarter of a
second for each request. A scripted server that counts requests in a period
counts on the same clock (`poe2LoginShowsItsCharacters`). A scenario fails if
the application asked the network for something the script does not answer,
or opened a dialog box.

Which scenario covers which step of the list, and what of each step is left
to check by hand before a release, is said in one place: the list itself, in
`RELEASE.md`. A scenario written for a step is named there, under its step.
The `smoke_list_names` test fails when the list names a test that CTest does
not run, and prints the scenario files and the scenarios of these two suites
that no step names.

The scripted network stands in for `NetworkManager::send`, after
`createRequest` has added the User-Agent and the bearer token: they are
sent, and a 401 reaches the login, but no scenario checks the headers
(`tst_networkmanager` does). No cookie is attached to a request, so the
session cookie is not sent with a forum request; the shop scenario checks
that the cookie is set for the site.

### Real replies

Two directories hold replies the API sent, with character and account names
replaced:

- `tests/fixtures/scenes`: the replies tests assert on. A test reads one by
  name with `readScene` or `readSceneTab` (`tests/testfixtures.h`). Nothing
  rewrites them; the `README.md` there lists what each holds and says how one
  is added.
- `tests/fixtures/payloads`: a sample. `tst_payloads` reads every file
  of both directories strictly, so a key the wire types do not name fails
  there, and `tst_golden` (below) pins what the sample's items become.

The sample is not complete and nothing checks that it is: one account's
stores hold a small part of what the game sends. Its files are added,
refreshed when the game changes a reply, and retired; its `README.md` says
when and how. What is made from the sample changes with it: the game-data
excerpt in `tests/fixtures/payloads-repoe` and the golden files. That is why
no test names a file of the sample, and why only `tst_golden` and the corpus
tools read the excerpt; the `payloads_boundary` test checks both. A test
that needs an entry of the game data reads `tests/fixtures/repoe`.

To see what the application makes of everything a store holds, write every
reply of one realm to a directory outside the repository and read them all
with the whole game data. The stores are copies made outside the platform's
application-data location; `<realm>` is `pc`, `sony`, `xbox` or `poe2`, as
the store has it; `<repoe-dir>` is a directory of the RePoE files
of the same game version, and `<scratch>` receives an excerpt nobody needs.

```sh
python3 -I tests/export_replies.py <replies-dir> <realm> <userstore.db> [<userstore.db> ...]
./build/dev/tests/corpus_audit <repoe-dir> <replies-dir> --out <report.txt>
./build/dev/tests/corpus_gamedata <repoe-dir> <replies-dir> <scratch>
```

The first is the only way a reply leaves a store for anything that can be
shared, and what is the account's is replaced there, once, by field (#560):

| Field | Becomes | Stays as it is when |
|---|---|---|
| a character's name | `ExampleCharacter<n>` | never |
| a tab's name | `Tab <n>`, with an ending `(Remove-only)` kept | it holds a `~` |
| an item's note | `note <n>` | it holds a `~` |

A text with a `~` is addressed to the trade site, and the application reads
a price wherever the pattern stands in a name or a note, so it stays whole.
A note is any of the three fields of an item that the game's reference calls
user-generated text: `note`, `forum_note` and `flavourTextNote`. One tab has
one stand-in wherever it stands, in its own reply and under its parent's
`children`, and one note text has one. They are numbered in the
order the replies are read, so two exports of one store are the same files.
An item's name and id and a league's name stay. Nothing that reads the
directory afterwards hides anything: what is not to be seen is not in it.

The export leaves out a reply the application would not load, one whose
`json_version` is not `json::PAYLOAD_VERSION`, and says how many it left out.
The file of a `poe2` reply says the realm first (`poe2-character-1.json`), as
`corpus_gamedata` reads that game's replies; the audit reads Path of Exile 1's.

The export writes a reply only where every field it reads of it has the
shape the wire types give it. At any other it stops, says which reply (its
kind and its place in the store, never a name) and which field, and leaves
a directory that is incomplete and is to be deleted. The application stores
only replies its reader took (F62), which rules out most such replies and
not all: the script's own text says where the reader is laxer than this.

The export reads its files back and fails if it finds a character's or the
account's name anywhere in one, or a tab's name or a note that is neither a
stand-in nor a text with a `~`. The script's own text says what each of the
two checks can and cannot find. Its tests (`tests/test_export_replies.py`)
export a store they make, and CTest runs them as `export_replies` where
CMake finds a Python 3 interpreter.

The second is the audit ("The audit", below): a report of the keys the wire
types do not name, of the census that `census.txt` holds for the sample,
with what causes each count, and of what the application logged at warning
or above, each line with a reply and an item that shows it. The third prints
the census and the logged
lines too, and how many of the fractured, crafted and rare-only lines got an
affix side from the game data, with each such line and its side (#551),
which the audit does not. Something they show that is wrong is an issue, and
the reply that shows it, cut to the items concerned, comes into the sample
or the scenes with the fix.

A store cannot show that the game changed the shape of a key: the application
stores only replies it accepts (F62), so the store keeps the previous reply of
that tab or character, the audit names nothing, and the change shows only in
the application's log (`because its payload failed to parse`) and in the count
of skipped tabs at the end of a refresh.

`tests/cut_replies.py` makes the cut, from a file of `<replies-dir>` and the
ids of the items that show it, into a new file:

```sh
python3 -I tests/cut_replies.py <reply.json> <cut.json> <item-id> [<item-id> ...]
```

It removes the other items from the reply's lists and can do nothing else:
an item is removed, never moved into another reply and never edited. What
has to stay with the items named stays: the item one of them is socketed
in, and all of a character's jewels. As the export does, and by the same
check, it refuses a path under the platform's data directories. It creates
the cut for its owner only; on Windows, where a file has no such mode, the
cut takes the access rules of its directory. Its tests
(`tests/test_cut_replies.py`) cut the scenes, and CTest runs them as
`cut_replies` where CMake finds a Python 3 interpreter.

`tests/stale_examples.py` lists the items of the sample that a fresh export
holds differently, each with the keys that differ and the day the export's
reply was fetched. A store keeps a tab as it was when it was last fetched, so
the export's item can be the older one. Given a day and ids, the script writes
those items of the export in the place of the sample's, whole, and changes
nothing else. It writes none from a reply fetched on that day or before; give
the day the sample's files were last cut or refreshed:

```sh
python3 -I tests/stale_examples.py <replies-dir> tests/fixtures/payloads [<YYYY-MM-DD> <item-id> ...]
```

An item differs too when the player moved it or its stack grew, so whoever
runs it says which are worth refreshing. An item the export does not hold is
counted and not listed. The script's own text says what it refuses to write.
Its tests (`tests/test_stale_examples.py`) use the scenes, and CTest runs them
as `stale_examples` where CMake finds a Python 3 interpreter.

After a file of the sample is added, refreshed or retired, and after a
change of game version, run these two in order:

```sh
./build/dev/tests/corpus_gamedata <repoe-dir> tests/fixtures/payloads tests/fixtures/payloads-repoe
QT_QPA_PLATFORM=offscreen ACQ_UPDATE_GOLDEN=1 ./build/dev/tests/acq_tests tst_golden
```

No other file changes. If `tst_payloads` then fails its strict read, the API
sends a key the wire types do not name, and they are what changes
(`src/poe/types`). If `census.txt` gains mod lines that reach no mod name
after a change of game version, the game has reworded them: the items that
carry them are refreshed from a fresh export (`tests/stale_examples.py`). If
any other test fails, it depends on a particular file or item of the sample,
and that is the defect.

### Golden files

`tst_golden` turns each real reply in `tests/fixtures/payloads` into items
by the application's own walk and writes out what they become: each item's
fields, mod table, tooltip and Path of Building text, and the forum shop that
lists the items. It compares that with the file of the same name in
`tests/fixtures/payloads-golden`; `census.txt` there counts the items without
a category, the mod lines that reach no mod name, the mod lines filed under
their own text because the game data has no name for them, and the property
values that are not one number, and lists them.

What the application logs at warning or above while it builds an item or
writes it out is written under that item, and what it logs while the shop is
rendered under the shop, so a reply that makes the application log pins the
line. An item that logs nothing has no such lines. Every item says what is
logged about it, also where the application itself says a thing once at
warning and then at debug (`Item::ReportEveryOccurrence`), so the text
depends on the reply and the game data alone, not on what was read before.

A failure prints the lines that differ. If the change is intended, rewrite
the files and review the difference like any other change:

```sh
QT_QPA_PLATFORM=offscreen ACQ_UPDATE_GOLDEN=1 ./build/dev/tests/acq_tests tst_golden
```

The suite runs on an excerpt of the game data,
`tests/fixtures/payloads-repoe`; its `README.md` says what the excerpt
holds, how `corpus_gamedata` cuts it, and when to run the suite on the whole
game data instead. With either it has the legacy reference dataset the
application carries, read from the application's resources as the
application reads it, so a refreshed dataset can change what an item of the
sample is said to be.

The suite does the same for the Path of Exile 2 characters in
`tests/fixtures/scenes`, with that game's excerpt in
`tests/fixtures/poe2-repoe` and the golden files in
`tests/fixtures/poe2-golden` (#644). `corpus_gamedata` cuts that excerpt when
it is given the realm `poe2` as a fourth argument.

And for two more sources: the Path of Exile 1 scenes, with an excerpt of
their own in `tests/fixtures/scenes-repoe` and the golden files in
`tests/fixtures/scenes-golden`; and the single items in
`tests/fixtures/items`, each a file of one item as the stash API sends one,
read with the scenes' excerpt, which `corpus_gamedata` cuts for both, with the
golden files in `tests/fixtures/items-golden`. A fix for what the application makes of an
item adds the item there, not a test function: nothing is compiled, and the
golden file's changed lines are the proof (`tests/fixtures/items/README.md`).

Under each item, `filters:` says what every search filter reads from it
(`corpus::dumpFilters`): the number, the text, the choices of a list that
find it, the flags it has, the most a socket filter can ask of it. A filter
that comes to disagree with the real items about a name shows there.

A golden file says that something changed, not that something is wrong: it
holds a wrong line as faithfully as a right one. So every reply is also asked
the rules of `tests/corpusrules.h`, which hold whatever the golden file says:
every item has a category; no shown text holds an unfilled `{0}` or the
game's markup; a note that begins `~` is a price, the game's "do not index",
or said in the log to be neither; a reply written out and read again becomes
the same text, and so does one read under a locale whose decimal point is a
comma; and the others listed there. What breaks a rule today is listed in
`tests/fixtures/golden-known-violations.txt`. A violation that is not listed
fails the suite, and so does a line there that breaks no rule any more, so
the list only gets shorter. `ACQ_UPDATE_GOLDEN` does not write it.

One rule, `shared-key`, is of a key that a column of the item list and a
search filter share: what an item's row says under the key is what the filter
reads. What breaks it is listed in the same file by its kind, in one line
for all the replies, with the items that show it counted; a reply added with
such an item changes the count, and the failure says the new one.

### The audit (hand-run, not a test)

`corpus_audit` (`tests/corpus_audit.cpp`, `tests/corpusaudit.h`) runs the
application's own reading over every reply of a directory and prints what it
found (#560). `ctest` never runs it: it needs a store's replies and the whole
game data, and neither is in the repository. Run it after an export
("Real replies"):

```sh
python3 -I tests/export_replies.py <replies-dir> <realm> <userstore.db> [<userstore.db> ...]
./build/dev/tests/corpus_audit <repoe-dir> <replies-dir> [--out <report.txt>]
```

`<repoe-dir>` is a directory of the RePoE files of the game version the
replies are of, laid out as the application keeps them; the run ends if a
file of it does not read. Every `stash-*.json` and `character-*.json` of
`<replies-dir>` is read, in the order of their names. The report goes to
standard output, or to the file `--out` names, which is made its owner's
only, as the export's files are. The exit code is 0 when the
report was written, whatever it says: the audit finds, and certifies
nothing. One account's stores (664 replies, 26,000 items) take a few
seconds.

The report gives the game data's version and then three parts:

1. **Strict read.** How many replies there are; the replies the
   application's reader refuses, each by its file, of which nothing else is
   read (what the reader said of one goes to standard error, beside the
   report); and every key the wire types do not name (`src/poe/types`), with
   the number of replies that carry it. A key is written with its path from
   the top of the reply. `items[].socketedItems[].newKey` is a key of an
   item socketed in an item of a stash; a number on the way to the key is
   written `#`, so a key under each id of a dictionary is one key
   (`passives.jewel_data.#.newKey`). A key the types name as skipped is not
   reported, nor is one inside a value the types carry unread (a tab's
   `layout`).
2. **Census.** The counts `census.txt` holds for the sample ("Golden
   files"), for these replies, and under each count that lists something,
   what causes it: an item without a category by its frame type and its
   base type as the reply sent it; a mod line that reaches no mod name, or
   is filed under its own text, by the line; a property whose value is not
   one number by its name. Every number in a base type or a line is written
   `#`, as the application writes it to look a line up, so the tiers of a
   map and the rolls of a mod are one cause. `(empty)` is a line or a name
   that is the empty text.
3. **Logged.** What the application logged at warning or above while the
   items were built and written out ("Golden files"), by message: each line
   as it was logged, with its numbers written `#` as in part 2, so that
   lines that differ in a number are one. The rule is the same one, the
   application's, which takes a full stop for part of a number: a message
   that ends in one ends in `#` here. Nothing else is done to a line: one
   that says an item's name is a line of its own for each name.

A line under a count begins with how many there are and ends with one
example in square brackets, the file of a reply and the id of an item in it,
the first that showed the line:

```
     20  Base duration is # seconds  [character-1.json fa4864afbc6b...]
```

The most frequent line comes first, and lines as frequent as each other in
the order of their text. The file and the id are what `tests/cut_replies.py`
takes to cut the example; the id of an item socketed in another keeps that
other, as the script says. Where no item is concerned (a key outside every
item, a line logged about none), the example is the file alone, and an item
the game sent without an id is said to have none. The same replies and the
same game data give the same report, so two reports can be compared with
`diff`. The examples change from one export to the next, where a reply's
number may be another; `sed -E 's/  \[[^]]*\]$//'` takes them off.

**What the report holds.** The audit takes nothing out of what it prints.
What may be seen of a store is settled where the replies leave it, at the
export ("Real replies"), and a name that is not in what the audit reads is
not in what it prints. So run the audit on an export. Its report then holds:

- the names of the reply files, which are the export's: the kind, the
  league, the tab's type and a number, so they carry the name an account
  gave a private league;
- item ids, which are the account's own, as they are in the sample;
- JSON keys, and the game's own text: base types, mod lines and property
  names;
- in part 3, whatever the application said in a logged line: an item's
  name, the stand-in of a tab, a note or a tab's name with a `~`.

It does not hold a character's name, a tab's name or a note without a `~`:
the export wrote stand-ins for them. Nor does it hold the value of a
property. Run on replies that did not come from the export, as the API sent
them or cut from a store by hand, the report holds their tab names and
notes as they are, wherever a logged line says one; such a report is not
for an issue.

How the strict read goes on: `tst_payloads` reads the sample and the scenes
with glaze told to refuse a key the type does not name
(`tests/strictread.h`), and glaze stops at
the first. The audit reads with the same function, finds the key glaze stopped at in
the text, writes spaces over it and its value wherever the reply has them at
that path, and reads again, until glaze refuses nothing. glaze alone decides
which key is not named; a reply is read once more for each such key path.

Nothing of a report is committed. `tst_corpusaudit` runs the audit on the
scenes, each with one thing changed that the audit has to say, and
`tst_golden` compares what the audit says of the sample with `census.txt`
and the golden files, so the sample's figures stay written in one place.

### Live capture (hand-run, not a test)

`live_capture` (`tests/live_capture.cpp`) builds the real `Application` on a
data directory, logs in to one league with the token stored there, refreshes
every tab once against the real API, and exits. `ctest` never runs it. The
replies land in that directory's user store as a refresh in the application
stores them.

It needs a live directory: a data directory outside the platform's
application-data location in which you have logged in once, with
`acquisition --data-dir <dir>`. The account is a local setting; do not write
it into the repository, an issue or a pull request.

```sh
./build/dev/tests/live_capture --data-dir <dir> --account '<name#1234>' --league <league> [--out <dir>]
```

The directory and the account can come from the environment instead of the
command line: `ACQ_LIVE_DIR` and `ACQ_LIVE_ACCOUNT`. Set them once, somewhere
git does not hold, and a command no longer has to name them.

With `--out` it leaves two files in that directory when the refresh has
ended: `transcript.txt`, what the item tree shows with every tab opened
(`tests/viewtranscript.h` describes the format), and `window.png`, a picture
of the window. They name your tabs, characters and items. The directory must
exist, and it is refused inside the source tree, where the files could be
committed, and inside the platform's application-data location.

It refuses a directory that is the platform's application-data location or
inside it, a directory logged in as another account, and a session with a
forum shop thread or shop auto-update on (`tests/liveguards.h`, pinned by
`tst_liveguards`).

It also refuses a branch that changes the refresh or network code. It asks
git which files of the source tree it was built from differ from the commit
where the branch left `origin/master` (committed, staged, unstaged and not
yet added), and refuses if one of them matches a `src/` path in the `paths:`
list of `.github/workflows/sanitizers.yml`. Whatever it cannot tell it
refuses: no git, no `origin/master`, no such list. It reads the tree as it is
when it runs, not as it was when it was built, so build before you run. The
comparison is with `origin/master` as last fetched: if that is stale, what
`master` has changed since can look like the branch's, so fetch first.

It never authenticates: when the stored token is not
usable it stops and says so. It does not start Sentry. Do not run it while
another Acquisition is using the same account: the rate-limit counters are
per account (N37).

**The Path of Exile 2 characters (#640).** With `--poe2-characters` it
refreshes nothing. It needs the same live directory and account, logs in the
same way to a league of the directory's own realm, and then asks for the
character list of the realm `poe2` and for each character the list names, one
at a time (`tests/poe2capture.h`):

```sh
./build/dev/tests/live_capture --poe2-characters --data-dir <dir> --account '<name#1234>' --league <league> --out <dir>
```

It asks for nothing else of that realm: no stash, no league list, nothing of
the website. Nobody has seen those answer for `poe2` (#642), and the
`tst_appsmoke.poe2CaptureAsksForTheCharactersAndNothingElse` scenario holds
the capture to it. The two requests are made under endpoint labels of their
own, so the rate limiter learns their policies from their own replies (N41)
and not from the session's realm.

`--out` is required. It is refused as above, and also inside the live
directory, and when it already holds a file of an earlier capture: a second
run into it would add to the record of the exchanges and leave the first
run's surplus replies beside its own. A live directory with **Auto refresh
checked tabs** on is refused too, since its session would refresh during a
long capture; turn it off there first. It leaves in `--out`:

| File | What it holds |
|---|---|
| `poe2-characters.json` | the list's reply, byte for byte |
| `poe2-character.NN.json` | one character's reply, byte for byte, numbered in the list's order |
| `poe2-exchanges.jsonl` | the rate limiter's record of each exchange, probes included: URL, status, times and the rate-limit headers |
| `poe2-summary.txt` | a line for each request: its file, its size, and whether the application's reader takes the reply |

A reply is written before anything reads it, so one the wire types refuse is
kept like any other. None is stored in the live directory; its `log.txt`
names the routes asked, as it does for a refresh. The first failure ends the
run, and nothing is asked after it: a request refused, a list that is none
or leaves an entry unnamed, a file that cannot be written.

The replies and the exchanges hold your account's character names and their
leagues; the summary names nobody. Keep `--out` out of the repository, and
replace the names, as the scenes have them
(`tests/fixtures/scenes/README.md`), before any of it becomes a scene or is
quoted in an issue.

### The items benchmark (hand-run, not a test)

`items_benchmark` (`tests/items_benchmark.cpp`) says what an item costs, in
memory and in time, in an account of a given size (#1003). `ctest` never runs
it and the default build leaves it out: it needs the whole game data, an
optimized build and, for a million items, 7 GB of memory. It builds the
items with the application's own code, as the start-up load builds them from
stored replies, and prints one line for each thing it measured:

- the load: the time that passed, and its parts (reading the replies,
  building the items, the ids that only this program gives a copy, and the
  rest, which is what is in no part), the peak resident memory through it, the resident memory and the allocator's bytes after it,
  each per item, and `sizeof(Item)`;
- the texts an item holds, by kind (name, base type, icon, id, property
  names and values, modifier lines, and so on): how many there are, in how
  many buffers, how many are distinct, the bytes as held and the bytes if
  each distinct text were held once. A buffer Qt shares between texts is
  counted once;
- the table of modifier lines the items share (`modifier_table.*`): how many
  distinct lines it holds, what they are made of, and the bytes of its
  records without the texts;
- a refilter, for eleven searches (none, a flag, an item level, an armour and
  a DPS range, a name's text, a category, and four of modifiers): the share
  of the items that matches, the matching alone, the whole of
  `Search::filterItems` in each view, and the sort pass the window makes
  after it;
- a sort of every item by four columns (name, armour, DPS, price);
- a delta: one stash replaced while a filter is active (the item level, and
  a row of a modifier), in each view.

It does not measure the local control's `items`: what answers that is built
on the main window, and wants the whole application over a store of the
world's size. And it measures Path of Exile 1, the game whose data
`<repoe-dir>` holds: a reply of the realm `poe2` is left out, whether a
store, a file's name or the reply itself says the realm, the first lines
of the output count those left out, and `--realm poe2` is refused.

```sh
cmake --preset release
cmake --build --preset release --target items_benchmark
./build/release/tests/items_benchmark <repoe-dir> --items 26000 [--out <file.json>]
./build/release/tests/items_benchmark <repoe-dir> --items 260000
./build/release/tests/items_benchmark <repoe-dir> --items 1000000
```

`<repoe-dir>` is as the audit takes it ("The audit", above). One world to a
process, one process at a time, on a machine that does nothing else: the
load is timed once, being what builds the world, every other timing is the
median of `--runs` runs (5 unless said), a memory figure is of one run, and
a build of GCC or Clang that is not optimized says so in its first line
(MSVC does not tell the program). The runs whose numbers are reported were
each pinned to one core (`taskset -c <n> ./build/release/tests/items_benchmark
...`): the program has one thread, and one that the scheduler moves loses
its caches and, where the cores are of two kinds, changes its speed in the
middle of a timing. The
program ends with a sentence, and measures nothing, when the world asked
for needs more memory than the machine has free. `--out` writes the same
lines as JSON, with the world they are of, to a new file: a name that exists
is refused before anything is read, so a run writes over nothing, and a
later run gets a name of its own. The program's own text says what each line
is and how each instrument can mislead.

Without `--store` the world is made of the scenes and the sample of the
source tree, read again and again until it has `--items` items, each pass
with ids of its own. Those replies are cut down to a few items each, so a
reply holds its items `--fill` times over (13 unless said), which gives a
place the 40 items it has in one real account. Two things follow for the
reader. The distinct texts of such a world are a floor: it has the few
hundred names and modifier lines of the fixtures however large it is, where
a real account has more of them the larger it is, so "held once" says the
least that sharing could leave, not what it would leave, and the table of
modifier lines, with a search's reading of it, is at its smallest. And its items are
the fixtures' mix, which was chosen for what the items show and not for how
often an account holds them.

`--store <userstore.db>` reads the stashes and characters of a user store in
their place (`--realm` and `--league` narrow it; `--items` repeats them as
above). The file is opened read-only and immutable with SQLite itself, never
by the application's own opening, which would migrate it, and nothing is
written to it; what a write-ahead log beside it still holds is not read.
Of a store the program prints counts and sizes only: no name, no note, no
id, and not the values it chose to search for. `--write-store <dir>` writes
the fixtures into a new user store in an empty directory, to try `--store`
on a store that is nobody's; it is refused together with `--store` or
`--replies`, so it copies no account's replies.

`--store` reads the columns of this version's stores, so a store of another
schema is measured from its export: `--replies <replies-dir> --fill 1`
reads a directory that `tests/export_replies.py` wrote ("Real replies",
above) in place of the fixtures, each reply as it is, and may be given
several times. The searches chosen are then printed, as for the fixtures:
they are texts of the game, a modifier's name or a category, and say which
of them the account has most of.

### Mutation check (hand-run, not a test)

`tests/mutation/mutate.py` puts bugs of one line into `src/`, one at a time,
and runs the suite on each, to see which of them no test notices. `ctest` and
the workflows never run a mutant: all of them take more than an hour. A pull
request that retires, merges or speeds up tests runs it and compares with
`tests/mutation/baseline.tsv`, to show that what was caught still is.
`tests/mutation/README.md` says how to run it, how to read what it prints, how
a bug is added, and what it cannot show.

Its data is tested, where CMake finds Python 3.11 or later. `mutation_data`
runs `mutate.py --check`, which builds nothing and fails when a mutant no
longer aims at the code as it is, when the baseline lacks a mutant's row or
keeps the row of a mutant that is gone, and when the baseline names a test
that `tests/` no longer has. `mutation_data_cases`
(`tests/mutation/test_mutate.py`) plants each of these once in a small tree,
which the check must refuse.

### Windows from another machine

The pull-request job shows whether Windows builds and passes. To work on a
failure that only happens there, an agent session on another machine (or
anyone) can build and test on a Windows machine over SSH (#379). The machine
is reached by a host alias, `acq-win`, in the user's own `~/.ssh/config`. The
address, the user and the key are local settings: they stay in that file and
out of the repository, issues, pull requests and commits.

One-time setup of the Windows machine, with the pull-request job's Qt (the
job's compiler is whichever Visual Studio GitHub's `windows-latest` image
carries):

- OpenSSH Server, with key login and PowerShell as the shell SSH starts;
- Visual Studio 2022 Build Tools with "Desktop development with C++" (it
  brings the compiler, CMake and Ninja);
- Qt 6.11.3, the `msvc2022_64` kit with Qt Network Authorization, under
  `C:\Qt`;
- Git, and a clone of this repository at `C:\src\acquisition-qt`.

Build and test a branch that has been pushed. PowerShell goes on after a
program fails, hence the checks:

```sh
ssh acq-win '
  $vs = "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools"
  Import-Module "$vs\Common7\Tools\Microsoft.VisualStudio.DevShell.dll"
  Enter-VsDevShell -VsInstallPath $vs -SkipAutomaticLocation -DevCmdArguments "-arch=x64 -host_arch=x64" | Out-Null
  Set-Location C:\src\acquisition-qt
  git fetch origin; if ($LASTEXITCODE) { exit 1 }
  git checkout --detach origin/<branch>; if ($LASTEXITCODE) { exit 1 }
  cmake --preset release -G Ninja "-DCMAKE_PREFIX_PATH=C:\Qt\6.11.3\msvc2022_64" -DACQ_WERROR=ON; if ($LASTEXITCODE) { exit 1 }
  cmake --build --preset release --parallel 4; if ($LASTEXITCODE) { exit 1 }
  ctest --preset release --parallel
'
```

This is the `release` preset with `ACQ_WERROR`, as in the Windows
pull-request job. Give a long run `-o ServerAliveInterval=30`. To run one
suite, add `-R '^tst_search$'` to `ctest`, or run the executable, which on
Windows is `build\release\acq_tests.exe` and needs Qt on the path. Without a console
window, Qt Test on Windows sends its lines to the debugger instead of
stdout; `QT_FORCE_STDERR_LOGGING`, which CTest sets for every test, keeps
them on stdout (#534):

```sh
ssh acq-win '
  Set-Location C:\src\acquisition-qt
  $env:PATH = "C:\Qt\6.11.3\msvc2022_64\bin;$env:PATH"
  $env:QT_QPA_PLATFORM = "offscreen"
  $env:QT_FORCE_STDERR_LOGGING = "1"
  .\build\release\acq_tests.exe tst_search <function> -v2
'
```

Screenshots: on Windows the offscreen platform finds no fonts by itself, and
every letter in a picture is drawn as an empty box. Point Qt at the system's
fonts with `QT_QPA_FONTDIR`, as the pull-request job does, then copy the
pictures back:

```sh
ssh acq-win '
  ...the Visual Studio lines and Set-Location from above...
  $env:QT_QPA_FONTDIR = "C:\Windows\Fonts"
  $env:ACQ_SCENARIO_TRACE = "C:\src\shots"
  ctest --preset release -R "^scenario\."
'
scp -r "acq-win:C:/src/shots" <a directory outside the repository>/
```

Leave the clone as `git status` found it: change the code on the branch and
push, not on the Windows machine. There is no live directory on it, so
`live_capture` is not run there.

### Linux from another machine

The pull-request job shows whether Linux builds and passes. To build and test
there from another machine, before a push or without one, use
[davit](https://github.com/jayleaton/davit). It copies the working tree, with
its uncommitted changes, into a virtual machine (a box) on a Linux host of
yours, and runs a command in it. `davit connect <user>@<host>` sets up the
connection once. The host's address and user are local settings: they stay
out of the repository, issues, pull requests and commits.

davit is optional. Nothing in the repository needs it, and the project has no
host for others to use: the maintainer's is his own. To use it you set up
your own, as davit's
[installation page](https://github.com/jayleaton/davit/blob/main/docs/install-host.md)
says: the host on a Linux x86_64 machine with KVM and room for the box below
(14 GiB of memory, 40 GiB of disk), and the client on the machine with the
checkout, which needs SSH key access to the host before `davit connect`.
Without davit, build the `check` preset on a Linux machine of your own with
GCC 14 ("Tests"), or let the pull-request job show.

Build the image that boxes start from, once:

```sh
davit box image build --cpus 8 --memory 14GiB --disk 40GiB
```

`.davit/setup.sh` prepares it: the compiler and packages of the pull-request
job, the pinned Qt, the oldest CMake the tree configures under, and the
`check` preset, built. When the Qt pin, the packages or the fetched
dependencies change, `davit box image update` runs it again.

Then, from any checkout or worktree, build and test what the pull-request job
does:

```sh
.davit/run.sh --cpus 8 --memory 14GiB
```

That is the job's build and tests. Its formatting, licence and workflow checks
are not in it ("Formatting", "Workflows").

Each branch has a box of its own, which keeps its build and its size between
runs and stops when it is not used. After a build, run one suite, or copy a
scenario's pictures back:

```sh
.davit/run.sh -- ctest --preset check -R '^tst_search$'
.davit/run.sh -e ACQ_SCENARIO_TRACE=/tmp/shots -- ctest --preset check -R '^scenario\.'
davit box sync --pull /tmp/shots <a directory outside the repository>
```

`.davit/run.sh` is `davit box run` with one step more: it first deletes from
the box the files that this checkout does not have, and names them. davit
only adds and replaces files, so a plain `davit box run` also builds and tests
what was deleted or renamed here since the box, or the image, was made: a
scenario of a removed feature fails there, and a removed header is still
found. `davit box rm --yes` does not help with a file the image holds, since
the next box starts with it again.

There is no live directory in a box, so `live_capture` is not run there.

The commands of "Sanitizer Builds" run in a box too, but build with
`cmake --build --preset asan --parallel 3`: with no number, the build ran a
box of 14 GiB out of memory, which davit reports as a lost connection
(`guest agent: ... EOF`).

## Formatting

The C++ files under `src/` and `tests/` follow `.clang-format`, and the test
workflow fails a pull request whose files differ from the output of the
clang-format version pinned in `pyproject.toml`. Other versions format some
constructs differently, so use that one. [uv](https://docs.astral.sh/uv/)
installs it into `.venv/` in the clone, not system-wide:

```sh
uv sync                  # once, and again after pyproject.toml or uv.lock changes
uv run clang-format --version
```

To format the tree:

```sh
git ls-files -z 'src/*.cpp' 'src/*.h' 'tests/*.cpp' 'tests/*.h' | xargs -0 uv run clang-format -i
```

To change the version, edit the pin in `pyproject.toml`, run `uv lock`, and
reformat the tree in the same pull request.

`// clang-format off/on` blocks are left alone. Commits that only reformat are
listed in `.git-blame-ignore-revs`; run
`git config blame.ignoreRevsFile .git-blame-ignore-revs` once so `git blame`
skips them.

Each of those files, and `tests/CMakeLists.txt`, starts with an
`SPDX-License-Identifier: GPL-3.0-or-later` comment line; the test workflow
fails a pull request that adds one without it and names the file.

## Static analysis

`.clang-tidy` lists the clang-tidy checks the C++ files under `src/` and
`tests/` are held to. The version is pinned in `pyproject.toml` beside
clang-format's, and `uv sync` installs it. It reads the compile commands of a
tree that has been built, as it needs the generated `moc` and `ui` files:

```sh
uv run run-clang-tidy.py -p build/dev -quiet -j 8 "^$PWD/(src|tests)/"
```

That is the whole tree, in about a minute at 8 jobs of up to 1 GB
each. For a few files, name them in the pattern: `"^$PWD/src/search"`. A finding
in a header is reported with a file that includes it. `-fix` makes the edits
clang-tidy knows; format after it, and read them.

On a pull request `Clang-tidy (advisory)` does the same with GCC 14's compile
commands, and is red when there is a finding. It builds nothing, but it is the
one job where Clang reads the code: it fails on what Clang refuses and GCC
accepts.

One check holds a convention and no fault: `readability-identifier-naming`
is set so that every function is camelCase (`AGENTS.md`, "Names"). It reads a
function where it is declared, and says nothing of an override of a library's
function. A function that must have another name, as Qt Test's `<test>_data`
must, is an alternative of `FunctionIgnoredRegexp` in `.clang-tidy`, with its
reason in the comment above the option.

A finding is fixed. Where the code is meant, `// NOLINTNEXTLINE(<check>):` and
the reason say so; a check that needs that in several places is dropped from
the list instead.

## Workflows

The required Linux check runs [actionlint](https://github.com/rhysd/actionlint)
over the workflows and shellcheck over the shell in them, in `.github/scripts/`
and in `.githooks/`: a mistake in a release workflow otherwise shows only when a
release is tagged. actionlint does not read the actions under
`.github/actions/`. Both are pinned in `pyproject.toml`, in a group that
`uv sync` leaves out:

```sh
uv run --group workflows actionlint
uv run --group workflows shellcheck .github/scripts/*.sh .githooks/*
```

## Sanitizer Builds (test/CI only)

The `ACQ_SANITIZE` CMake option builds the checked-in test suite with a runtime
sanitizer. It is a test/CI-only knob: it is OFF by default and release packaging
never sets it, so shipped binaries are never sanitized. Use a throwaway build
tree so the normal results stay untouched; the `asan` preset is that tree
(`build/asan`):

```sh
cmake --preset asan
cmake --build --preset asan
```

On Linux, run the suite in the three parts `.github/workflows/sanitizers.yml`
runs (see below for why):

```sh
# the integration scenarios that must exit leak-clean
ASAN_OPTIONS=abort_on_error=1:detect_leaks=1 \
  ctest --preset asan -R tst_workerintegration -E 'i_shut_|i_leak_bound'
# the shutdown scenarios, which leave detached QCoro frames at exit; the
# suppressions match function names, so llvm-symbolizer must be on the PATH
ASAN_OPTIONS=abort_on_error=1:detect_leaks=1 LSAN_OPTIONS=suppressions=$PWD/tests/lsan.supp \
  ctest --preset asan -R 'tst_workerintegration\.(i_shut_|i_leak_bound)'
# everything else, with leak detection off
ASAN_OPTIONS=abort_on_error=1:detect_leaks=0 \
  ctest --preset asan -E '^tst_workerintegration\.' --parallel
```

On macOS, `ASAN_OPTIONS=abort_on_error=1 ctest --preset asan` runs it all.

The build preset builds only `acq_tests`, the executable that holds every
suite, and leaves out the app. The
preset sets `ACQ_SANITIZE=address,undefined`, the same as CI, and the knob
builds with `-fno-sanitize-recover=all`, so an UndefinedBehaviorSanitizer
report aborts its test and fails it; no `UBSAN_OPTIONS` setting is needed for
that.

This gives the phase-5 shutdown pins (`I-SHUT-*`, `I-LEAK-BOUND` in
`tst_workerintegration.cpp`) use-after-free teeth: if any event-loop turn ran
after owner destruction, a detached QCoro frame would resume into a freed
worker/hub and AddressSanitizer would report heap-use-after-free.

Do **not** build or run the `acquisition` app target under a sanitizer. The app
links crashpad, whose signal handlers are installed only by `sentry_init()` in
`src/main.cpp` (never in the test binaries), so a sanitized app can conflict with
the sanitizer's own handlers. The test binaries do not run crashpad and are safe.

On macOS, ASAN performs no leak detection (LSAN is unavailable there), so this
knob covers use-after-free and undefined behaviour only. On Linux, ASAN turns
LeakSanitizer on by default; only the integration runner's leaks are bounded,
so the rest of the suite runs with leak detection off. Leak-boundedness
(`I-LEAK-BOUND`, see
`docs/design/network-redesign-phase5-verification.md` §6) is enforced on Linux CI
by `.github/workflows/sanitizers.yml`, which builds `acq_tests` with
`-DACQ_SANITIZE=address,undefined` and runs the three parts above, each
`tst_workerintegration` scenario as its own process under LeakSanitizer. The accepted detached-QCoro-frame leaks of the shutdown
scenarios are matched by a tight, CI-tuned suppression in `tests/lsan.supp` that
names only those known detached roots; any leak with a stack outside that closure
is a real defect and fails the job.

## Code Scanning

Static analysis is run by `.github/workflows/codeql.yml` using GitHub CodeQL.
The workflow performs a manual Linux CMake build so CodeQL sees the same Qt,
compiler, generated sources, and include paths used by the application build.

When each check runs:

| Workflow | Pull request | Push to `master` | Release tag (`v*`) | Other |
|---|---|---|---|---|
| Tests (`tests.yml`) | always | yes | no | on demand |
| Sanitizers (`sanitizers.yml`) | only when the change touches the worker, the API client and its request builders, `src/ratelimit/`, the network manager, the login manager, the login dialog, the integration runner or the workflow itself; not a required check | no | yes | nightly on `master`, on demand |
| CodeQL (`codeql.yml`) | no | no | yes | weekly on `master`, on demand |

A pull request waits on the test suite and nothing else. CodeQL and the
sanitizer run are slow (17 to 83 minutes from start to result in November
2026) and rarely find anything, so they run on a schedule and when a release
is tagged, not when a change merges.

A final release is always preceded by a beta or release-candidate tag
(`v0.18.10-beta.1`). Tag the final release only after that tag's CodeQL and
sanitizer runs have come back clean; a finding is fixed on `master` and gets a
new beta tag. Nothing is released unscanned, at the price that a finding
points at the changes since the previous tag, not at one merge.

CodeQL files alerts against the ref it scanned and does not itself fail the
job, so the workflow's last step does: it fails when that ref has an open
alert (a dismissed alert does not count) and prints the alerts. A green CodeQL
job on a tag therefore means a clean scan. The weekly run keeps the alerts for
`master` current between releases.

## Protected Branch

The repository's `Protect default branch` ruleset applies to `master`. Changes
must arrive through a pull request, the `Build + CTest (Linux)` check must pass,
and all review conversations must be resolved. No approval is
required while the repository has a single maintainer, and a branch need not be
rebased onto the latest `master` before merging. Force pushes and deletion of
the default branch are blocked.

The same workflow (`.github/workflows/tests.yml`) builds and tests on Windows
as `Build + CTest (Windows, advisory)`. The ruleset does not require that job:
it shows a broken Windows build on the pull request that breaks it, and blocks
nothing. Nor does it require `Clang-tidy (advisory)` ("Static analysis").

The required check builds on the AppImage's image with its compilers
("Platform Notes"), so code that only a newer GCC accepts fails there and not
when a release is tagged (#631). To move the AppImage to another image or
compiler, move this job with it; a comment beside each says so, and nothing
else checks that they agree.

## Where CI runs

Every pull-request job runs on GitHub's own runners: `Build + CTest (Linux)`
and the clang-tidy job on `ubuntu-24.04`, the AppImage's image, and the
sanitizer job on `ubuntu-latest`. From November to December 2026 the required
and the sanitizer job ran on a pool of the
project's own machines. It took two jobs at a time, and over three days the
required check's median from queued to done was 19 minutes there and 6 on
GitHub's runners.

The clang-tidy job compiles nothing. The others build through ccache, each with a cache of its own, as another
compiler or other flags can use none of the rest. The caches are saved only
from `master`: by the push for the Linux and Windows jobs (#635), by the
nightly run for the sanitizers. A pull request restores master's and saves
nothing, which keeps the repository's 10 GB from filling with a copy per push.
A later push to a pull request therefore compiles what it changed again.

`Build + CTest (Windows, advisory)` always runs on GitHub's `windows-latest`.
It configures with `-DACQ_MSVC_EMBEDDED_DEBUG_INFO=ON`: MSVC's `/Zi` writes
all debug information into one shared file, which a compiler cache cannot
store, so this job compiles with `/Z7` instead. Release builds keep `/Zi`.

A release builds macOS on the maintainer's Mac when its runner is up, and on a
GitHub-hosted Mac otherwise (#742). `Pick Mac runner` in `release.yml` decides
by this rule: while the runner, a VM that takes one job, is up and free,
its host writes the time into the organization variable `SMALLCAT_MAC_POOL`
every minute, and `off` when it stops. A missing value, `off`, or a time more
than five minutes old sends the build to GitHub. So start the runner before
pushing the tag. A dry run goes there only with `laptop` chosen by hand. The
VM itself is described in "Platform Notes".

Every other job runs on GitHub-hosted runners.

On every one of these runners the build itself checks its Qt. When CMake
configures under GitHub Actions (the runner sets `GITHUB_ACTIONS` to `true`),
the Qt it found must be the pinned one: the version on the `QT_VERSION` line
of `.github/workflows/tests.yml`. CMake reads that line of the checkout for
itself (`cmake/qt_pin.cmake`) and takes no version from the job's
environment, so the rule holds whatever installed the Qt: the action, a
runner image, or a step that installs one some other way. When the Qt is
another, or the file has not exactly one such line giving a version `x.y.z`,
configuring fails and says what it found and what it read.
`.github/scripts/qt-version.sh` reads the line for the workflows by the same
rule. The `qt_pin` test tries the rule on workflow files it writes, and on
Linux and macOS gives the script the same files and compares what the two
make of them. `.github/scripts/check-one-qt-pin.sh` is the early warning: it
reads the text of the workflows, on the pull request. `Check the
laptop VM's Qt` fails sooner than configuring, and says that the runner's own
Qt is the wrong one. A build outside GitHub Actions takes the Qt
it is pointed at, and reads no workflow.

## Linux

Linux builds require OpenSSL 3.x support at build and runtime. On Ubuntu-like
systems, the GitHub Actions workflow installs these packages:

```sh
sudo apt-get install -y \
  patchelf openssl libfuse2 \
  libcurl4-openssl-dev \
  libgl-dev \
  libssl-dev \
  libvulkan-dev \
  libxcb-cursor0 \
  libxcb-cursor-dev \
  zlib1g-dev
```

Outside GitHub's image, which has it already, install `libxkbcommon-dev` too:
the private Qt Gui module needs it, and without it configuring stops at
`Failed to find required Qt component "GuiPrivate"`, with an official Qt kit
as well.

Other distributions may need equivalent packages. If Qt cannot find OpenSSL, set
`OPENSSL_ROOT_DIR` or adjust your library path for your local installation.

### Desktop Integration and LD_LIBRARY_PATH

When Acquisition is run with `LD_LIBRARY_PATH` pointing at an official Qt
installation, anything that opens an external URL or file can fail silently.
This affects OAuth login, the Help menu links, the update download, and the
crash-report links. The window appears and the rest of the application works,
so the only sign is a message on stderr such as:

```
version `Qt_6.11_PRIVATE_API' not found (required by /lib64/libKF6WindowSystem.so.6)
```

Those paths depend on the distribution and desktop environment; the shape of
the message is the part that matters.

The cause is environment inheritance, not a bug in the application.
`QDesktopServices::openUrl` hands the URL to `xdg-open`, which delegates to a
desktop-specific helper, and that helper is a distribution binary linked
against the distribution's Qt. The helper inherits `LD_LIBRARY_PATH` from
Acquisition, so it loads the official kit's Qt libraries instead of the system
ones. Distributions and the official Qt installers do not always tag private
symbols the same way, so the helper's own dependencies then fail to resolve.
Most helpers still exit successfully after this failure, which is why the
application reports nothing and the browser simply never opens.

Do not export `LD_LIBRARY_PATH` when running a local build. The binary's
`RUNPATH` already points at the Qt kit, and the Qt libraries locate each other
through `$ORIGIN`, so the application resolves its dependencies without it.
Confirm this for a given build before changing anything else; the following
should print nothing:

```sh
env -u LD_LIBRARY_PATH ldd ./build/dev/acquisition | grep "not found"
```

In Qt Creator, both sources of the variable are in Projects -> Run:

- Clear any `LD_LIBRARY_PATH` entry under Environment.
- Uncheck "Add build library search path to LD_LIBRARY_PATH".

Qt Creator rewrites `CMakeLists.txt.user` when it exits, so edit that file only
while Qt Creator is closed, or make the change through the user interface.

## Release Packaging

Release artifacts are built by GitHub Actions:

- `.github/workflows/build-linux.yml` builds the Linux AppImage.
- `.github/workflows/build-macos.yml` builds the macOS DMG.
- `.github/workflows/build-windows.yml` builds the Windows installer.

A tag matching `v*` starts `.github/workflows/release.yml`, which calls the
three and, when all have passed, creates one draft GitHub release with their
packages. Each can also be run by hand; it then only builds. How a release is
cut, and recovered when it fails, is in `RELEASE.md`.

Every workflow, these three and the test, CodeQL and sanitizer workflows,
installs the same Qt with the `qtnetworkauth` module, and none of them says
which. The version is written in one place: the `QT_VERSION` line in the `env`
of the Linux job of `.github/workflows/tests.yml`. One action,
`.github/actions/setup-qt`, installs Qt: it reads that line with
`.github/scripts/qt-version.sh` and hands the version to the install action.
A job that installs Qt uses that action. It gives the action the end of its
cache key and, on Windows, the build of Qt and the aqtinstall to use; the
action takes no version. The step that compares a Qt already installed with the
pin (the macOS fallback in "Platform Notes") reads the same line.

`Build + CTest (Linux)` looks for this in the text of the workflows and
actions on every pull request (`.github/scripts/check-one-qt-pin.sh`), and
names the file and line of what breaks it:

- The pinned number is written once under `.github/`, on that line. A copy in
  a comment counts as one.
- An install-qt-action is named once in the workflows and actions
  (`.github/workflows`, `.github/actions`), in `setup-qt/action.yml`, and the
  one line of that file with `version` as a key hands on the version it read.
- No other line of a workflow or action has `QT_VERSION` as a key. A longer
  name, such as `MIN_QT_VERSION`, is another key.

The step after it tries the check itself
(`.github/scripts/test-check-one-qt-pin.sh`): it breaks each of these in a
copy of `.github`, and fails unless the check refuses every one, naming the
file and line, and passes the copy as it stands. It reads nothing outside
`.github`, so it runs when a pull request changes a file there, and is
skipped otherwise ("See whether .github changed" in `tests.yml`); the test of
the release check, `test-check-final-is-scanned-beta.sh`, runs on the same
condition.

To change the Qt the workflows install, change that line.

A Windows package built with 6.12.0 failed at start-up with "SSL support is
missing" (#370). The Windows workflow runs the packaged binary with
`--check-tls` and fails when it finds no TLS backend that supports SSL.

The Windows installer removes what older packages left in the install folder
before it copies the new files (`[InstallDelete]` in `installer.iss`). A Qt
plugin left behind by an older package can stop the application: v0.18.10
reported "SSL support is missing" when installed over a folder that still held
a Qt 6.5 `tls\qopensslbackend.dll` (#440). The workflow installs the finished
installer over a folder seeded with such files, and fails if TLS does not work
afterwards or if any of them remain.

The installer shows the privacy policy (`PRIVACY.md`, which stays plain ASCII
for it: the `privacy_policy_is_ascii` test) and offers **Report crashes with
Sentry.io**. It does not write `settings.ini`: it runs the installed
application with `--report-crashes on` or `off`, which stores the choice and
exits (#960). The box starts unticked for a user who had switched crash
reports off, and a choice is stored only where the box was changed from how
it started: left alone, it leaves the setting alone. The workflow runs the
installer five times and reads what each run left.

Crash reports need files beside the application that nothing links against:
`crashpad_handler` on every platform and, on Windows, `crashpad_wer.dll`.
Without the handler no crash is reported; without the DLL, a `__fastfail` is
not, which is how Qt's `qFatal()` ends the process there (#903). Nothing tells
the user when one is missing, so the Linux and Windows workflows check their
packages for them.

## Platform Notes

Each package is built on an image its workflow names, never on a `-latest`
label: what a package needs of the machine it runs on follows from the image
it was built on, so a move to another image is a change of that line, made and
reviewed like any other (#572). The jobs that build nothing that ships (the
pull-request, CodeQL and sanitizer jobs, and the Release workflow's own) still
follow `-latest` ("Where CI runs").

| Package | Workflow | Image | Compiler | Runs on |
|---|---|---|---|---|
| AppImage (x86_64) | `build-linux.yml` | `ubuntu-24.04` | GCC 14.2 | glibc 2.39 and libstdc++ 14 or later |
| Installer (x64) | `build-windows.yml` | `windows-2025-vs2026` | MSVC 19.52 (Visual Studio 2026) | Windows 10 version 1809 or later |
| DMG (arm64) | `build-macos.yml` | `macos-26` | AppleClang 21 | macOS 15 or later |

The compilers are those of the last build on each image; a refreshed image of
the same label can carry a later one. Two floors are set: the AppImage is
built on the oldest Ubuntu it supports, 24.04, and the DMG for macOS 15
(`CMAKE_OSX_DEPLOYMENT_TARGET` in `CMakeLists.txt`). The last column was read
from packages built that way; for the installer it is what the Qt inside
supports:

- The AppImage carries its libraries but not glibc or libstdc++
  (`linuxdeploy` leaves both out by design), and the libraries it copies from
  the image ask for that image's glibc or older. So the image sets the floor:
  built on `ubuntu-26.04` the AppImage asked for glibc 2.43 and did not start
  on Ubuntu 24.04. Built on 24.04 (glibc 2.39), the newest any file asks for
  is 2.38, which the application itself asks for. It is built with GCC 14,
  not the image's default GCC 13, and of the host's libstdc++ it asks
  `GLIBCXX_3.4.32` at most; the image's libstdc++, GCC 14's, has up to
  `GLIBCXX_3.4.33`, and Debian 13 (glibc 2.41) has the same. The floors given
  are the image's, not the versions measured: after
  packaging, `build-linux.yml` fails when any file asks for a glibc newer than
  `APPIMAGE_GLIBC_FLOOR` or a libstdc++ newer than `APPIMAGE_GLIBCXX_FLOOR`.
  The tests run on the image, so 24.04 is tried on every package build.
- Without `CMAKE_OSX_DEPLOYMENT_TARGET` the compiler builds for the macOS of
  the machine that builds: the DMG of `v0.18.12-beta.1` asked for macOS 26.
  With it set, the executable and `crashpad_handler` are built for macOS 15.0
  (`minos` in their `LC_BUILD_VERSION`), and `Info.plist` gives
  `LSMinimumSystemVersion` 15.0; the Qt the DMG carries is built for macOS 13.
  The compiler holds the target at build time: it refuses a C++ library call
  that needs a later macOS, and in first-party code an unguarded call to a
  newer macOS API (`-Werror=unguarded-availability` in `CMakeLists.txt`). The
  dependencies are compiled without warnings and rely on their own guards.
  After packaging, the DMG job checks the load commands of every file in the
  bundle. Its tests run on the image's macOS 26. The `macos-15` image's default Xcode, 16.4, is below the
  compiler floor ("Compiler Requirements").
- The installer itself starts on any Windows 10 (`MinVersion=10.0` in
  `installer.iss`), which says nothing of the application it installs. The
  Qt 6.11 it carries supports Windows 10 from version 1809, and Windows 11
  (Qt's "Qt for Windows" page for 6.11); no older Windows 10 was tried. It
  carries the `vc_redist.x64.exe` that `windeployqt --compiler-runtime`
  finds on the image: 14.52 in that build.

To read the AppImage's glibc after a change of image, without running it
(the newest version any of its files asks for):

```sh
offset=$(readelf -h acquisition-*.AppImage | awk '/Start of section headers/{o=$5} /Size of section headers/{s=$5} /Number of section headers/{n=$5} END{print o+s*n}')
unsquashfs -q -n -o "$offset" -d appimage acquisition-*.AppImage
find appimage -type f -exec objdump -T {} + 2>/dev/null | grep -o 'GLIBC_[0-9.]*' | sort -V | tail -n 1
```

The DMG's macOS is the `minos` of the `LC_BUILD_VERSION` load command of
`acquisition.app/Contents/MacOS/acquisition`, which `otool -l` prints on a
Mac.

Windows release packaging uses the MSVC of that image, `windeployqt`, the
Visual C++ Redistributable, and Inno Setup via `installer.iss`.

macOS release packaging uses `macdeployqt` to produce a DMG, and names the
uploaded artifact as an arm64 DMG.

A release's DMG is signed and notarized, so that Gatekeeper opens it after a
download with no more than its "downloaded from the Internet" prompt. With
its `sign` input on, which `release.yml` sets for a `v*` tag,
`build-macos.yml`:

- imports the Developer ID Application certificate into a keychain made for
  the job, and has `macdeployqt` sign every executable, framework and plugin
  with it (`-sign-for-notarization`: the hardened runtime and a timestamp);
- signs the DMG, sends it to Apple with `notarytool`, and staples the ticket
  Apple returns to it;
- fails unless `spctl` reports both the DMG and the application in it as
  `Notarized Developer ID`.

The application needs no entitlement. `macdeployqt` exits 0 when `codesign`
fails, and `notarytool` exits 0 for a DMG Apple refuses, so the job reads
Apple's answer and Gatekeeper's and trusts neither exit code. Without `sign`
the job packages as before, signed ad hoc, and reads no secret. The bundle
identifier, `com.smallcatlabs.acquisition`, is set in `CMakeLists.txt` and
checked in every packaged bundle, signed or not. Where the certificate and
the notarization key are kept, and how they are renewed, is in `RELEASE.md`,
"Signing the macOS package".

GitHub often cannot allocate an arm64 Mac and cancels the job after 15
minutes ("not acquired by Runner of type hosted"). A release avoids that when
the maintainer's runner is up before the tag is pushed ("Where CI runs"). When
it was not, the fallback is a run on the
maintainer's Mac: cancel the stuck run, start `release.yml` by hand on the
same tag with `dry_run` off and `macos_runner: laptop` (`RELEASE.md`), and
start a one-job VM there. That run rebuilds only macOS and takes the Linux and
Windows packages from the tag's own run. The job then
needs the label `smallcat-macos`. That VM is a throwaway copy of a macOS 26
image with Xcode 26.6 and Qt 6.11.3 at `QT_ROOT_DIR`, matching GitHub's
`macos-26-arm64` image, and runs the job as a user without admin rights. Its
System keychain holds Apple's Developer ID G2 intermediate
(`DeveloperIDG2CA.cer`), as GitHub's image does. Without it a signing job
fails there: started over SSH, `codesign` does not find an intermediate that
is only in the job's own keychain, and every file ends in `unable to build
chain to self-signed root` and `errSecInternalComponent`. Only
the Release and macOS build workflows go there: a tag push or a hand-started
Release that is no dry run when the runner is up, or either workflow started by
hand with `laptop` chosen. No pull request does.

Linux release packaging uses `linuxdeploy` and `linuxdeploy-plugin-qt` to produce
an AppImage.
