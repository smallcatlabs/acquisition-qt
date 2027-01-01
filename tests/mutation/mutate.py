#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Tom Holz
"""Mutation check: does the suite still fail when a bug is put into the
application? Hand-run; `ctest` runs only its `--check`, which builds nothing
(the test `mutation_data`). README.md beside this file says what it is for and
how to read what it prints.

    python3 -I tests/mutation/mutate.py [<id> | <area> | <kind> | <file> ...]
        [--compare <result>] [--verbose] [--jobs <n>] [--preset <preset>]
        [--out <result>] [--read <result>] [--check]

Each mutant of mutants.toml is one bug: in <file>, the text <old>, which must
be there exactly once, becomes <new>. For each one named (all, when none is)
it writes the bug, builds, runs the whole suite, writes down what failed and
puts the file back. It works on the tree this file is in and builds that
tree's build/<preset>, which must be configured.
"""
import argparse
import datetime
import os
import pathlib
import re
import signal
import subprocess
import sys
import time
import tomllib

HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parent.parent
COLUMNS = ["id", "area", "kind", "status", "entries", "functions", "abnormal"]

# Which kind of test failed (README.md, "Reading the result"). A suite named
# nowhere here is a unit suite, and an entry that is no suite is a check. The
# suites of the whole application are those built on tests/appfixture.h; the
# scenario files are of that tier too.
APP = {"tst_applogin", "tst_appsmoke"}
WINDOW = {"tst_mainwindow", "tst_foldertree", "tst_treeviewcontroller", "tst_searchform",
          "tst_buyoutpanel", "tst_itemdetailspanel", "tst_uismall", "tst_itemsmodel",
          "tst_shell", "tst_ratelimitdialog"}
DATA = {"tst_golden", "tst_corpusaudit", "tst_payloads", "tst_wiretypes"}


def tier(entry):
    suite = entry.split(".")[0]
    if not suite.startswith(("tst_", "scenario")):
        return "check"
    if suite in APP or suite == "scenario":
        return "app"
    return "window" if suite in WINDOW else "data" if suite in DATA else "unit"


def run(command):
    """Run a command in the tree, in a process group of its own, so that an
    interrupt stops it and, through it, the compilers and tests it started."""
    process = subprocess.Popen(command, cwd=ROOT, text=True, errors="replace",
                               stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                               start_new_session=True)
    try:
        output = process.communicate()[0]
    except BaseException:
        os.killpg(process.pid, signal.SIGTERM)  # ninja passes it on to its compilers
        process.wait()
        raise
    return process.returncode, output


def target(mutant):
    """The mutant's file, what is in it, and whether `old` is there exactly once."""
    path = ROOT / mutant["file"]
    before = path.read_bytes() if path.is_file() else b""
    return path, before, before.count(mutant["old"].encode()) == 1


def tracked_changes():
    return run(["git", "status", "--porcelain", "--untracked-files=no"])[1].strip()


FAILED = re.compile(r"^\s*\d+ - (\S+) \((.*)\)\s*$")
QT_FAIL = re.compile(r"^(?:FAIL!|QFATAL)\s*: (\w+::\w+)\(")
# CTest 4 says "tests passed out of" where none failed.
TOTAL = re.compile(r"tests (?:passed|failed) out of (\d+)")


def read_ctest(output):
    """What failed: {entry: CTest's word for it}, and the Qt Test functions."""
    failed, functions, listing = {}, [], False
    for line in output.splitlines():
        if line.startswith("The following tests FAILED"):
            listing = True
        elif listing and (match := FAILED.match(line)):
            failed[match.group(1)] = match.group(2)
        elif (match := QT_FAIL.match(line)) and match.group(1) not in functions:
            functions.append(match.group(1))
    return failed, functions


def try_mutant(mutant, build, ctest, logs):
    """One row of the result for one mutant. The file is put back whatever
    happens, and the tree is then as it was or the run ends."""
    row = dict(id=mutant["id"], area=mutant["area"], kind=mutant["kind"],
               entries=[], functions=[], abnormal=[])
    path, before, applies = target(mutant)
    if not applies:
        return row | dict(status="stale")
    try:
        path.write_bytes(before.replace(mutant["old"].encode(), mutant["new"].encode()))
        code, output = run(build)
        if code == 0:
            code, output = run(ctest)
            failed, row["functions"] = read_ctest(output)
            row["entries"] = sorted(failed)
            row["abnormal"] = sorted(f"{entry}={word.replace(' ', '_')}"
                                     for entry, word in failed.items() if word != "Failed")
            status = "killed" if failed else "survived" if TOTAL.search(output) else "error"
        else:
            status = "invalid"
        (logs / f"{mutant['id']}.log").write_text(output)
        return row | dict(status=status)
    finally:
        path.write_bytes(before)
        if tracked_changes():
            sys.exit(f"{mutant['id']}: the tree is not as it was after {mutant['file']} was "
                     "put back; `git status` says what differs")


def read_result(path):
    rows = {}
    for line in pathlib.Path(path).read_text(encoding="utf-8").splitlines():
        if line and not line.startswith(("#", "id\t")):
            row = dict(zip(COLUMNS, line.split("\t")))
            for column in COLUMNS[4:]:
                row[column] = row[column].split() if row[column] != "-" else []
            if row["id"] in rows:
                sys.exit(f"{path}: {row['id']} has two rows; a result has one for a mutant")
            rows[row["id"]] = row
    return rows


def check(mutants, chosen):
    """What `--check` refuses, a line for each: a mutant that is stale, and
    what of baseline.tsv no longer fits the mutants or the tests. It reads
    the tree as text and builds nothing, so a name the baseline holds is
    looked for as the tests write it: a suite is a file tests/<suite>.cpp, a
    scenario a file of tests/scenarios/regular, any other entry a test that
    tests/CMakeLists.txt adds by that name, and a test function is defined
    in a suite as `void <Class>::<function>()`. The suites the tiers name
    are looked for in the same way."""
    tests = ROOT / "tests"
    suites = {path.stem: path.read_text(encoding="utf-8") for path in tests.glob("tst_*.cpp")}
    cmake = (tests / "CMakeLists.txt").read_text(encoding="utf-8")

    def is_test(name):
        if "::" in name:
            return any(f"void {name}()" in text for text in suites.values())
        suite, _, function = name.partition(".")
        if suite == "scenario":
            return (tests / "scenarios" / "regular" / f"{function}.scenario").is_file()
        if suite.startswith("tst_"):
            return f"::{function}()" in suites.get(suite, "") if function else suite in suites
        return f"add_test(NAME {name}\n" in cmake or f"_acq_add_ctest({name} " in cmake

    lines = []
    rows = read_result(HERE / "baseline.tsv")
    stale = [m["id"] for m in chosen if not target(m)[2]]
    if stale:
        lines.append(f"stale: {' '.join(stale)}. The text of `old` is not in the file exactly "
                     "once: write the same bug into the code as it is now, or remove the mutant.")
    rowless = [m["id"] for m in chosen if m["id"] not in rows]
    if rowless:
        lines.append(f"no row in baseline.tsv: {' '.join(rowless)}. Run them by id and copy "
                     "their rows in (README.md, \"Reading the result\").")
    gone = sorted(set(rows) - {m["id"] for m in mutants})
    if gone:
        lines.append(f"a row in baseline.tsv and no mutant in mutants.toml: {' '.join(gone)}. "
                     "Remove the rows.")
    for row in rows.values():
        dead = [name for name in row["entries"] + row["functions"] if not is_test(name)]
        if dead:
            lines.append(f"the row of {row['id']} in baseline.tsv names what is not a test of "
                         f"this tree: {' '.join(dead)}. Run it again by id and copy its row in.")
    renamed = sorted((APP | WINDOW | DATA) - set(suites))
    if renamed:
        lines.append(f"the tiers of mutate.py name what is not a suite of this tree: "
                     f"{' '.join(renamed)}. Name the suite as it is called now, or remove it.")
    return lines


def write_row(file, row):
    cells = [row[c] if isinstance(row[c], str) else " ".join(row[c]) or "-" for c in COLUMNS]
    file.write("\t".join(cells) + "\n")
    file.flush()


def summary(rows, mutants, old, old_path, verbose):
    what = {m["id"]: m for m in mutants}
    by_status = {}
    for row in rows.values():
        by_status.setdefault(row["status"], []).append(row["id"])
    counts = ", ".join(f"{len(ids)} {status}" for status, ids in sorted(by_status.items()))
    print(f"{len(rows)} mutants: {counts}")
    for status, ids in sorted(by_status.items()):
        if status != "killed":
            print(f"{status}: {' '.join(sorted(ids))}")
    lost = False
    if old is not None:
        both = [i for i in rows if i in old]
        changed = [i for i in both if rows[i]["status"] != old[i]["status"]]
        lost = any(old[i]["status"] == "killed" for i in changed)
        thinner = []
        for i in both:
            if rows[i]["status"] == old[i]["status"] == "killed":
                now = {tier(e) for e in rows[i]["entries"]}
                gone = sorted({tier(e) for e in old[i]["entries"]} - now)
                if gone:
                    thinner.append(f"  {i}: no {', '.join(gone)} test fails now, "
                                   f"only {', '.join(sorted(now))}")
        print(f"compared with {old_path}: {len(both)} mutants in both, "
              f"{len(old) - len(both)} in the older one only")
        print(f"status changed: {len(changed)}")
        for i in changed:
            print(f"  {i}: {old[i]['status']} -> {rows[i]['status']}")
        print(f"still killed, but by no test of a tier that killed it before: {len(thinner)}")
        print("\n".join(thinner), end="\n" if thinner else "")
    if verbose:
        for i, row in rows.items():
            m = what.get(i, {})
            print(f"\n{i} {row['status']} ({row['area']}, {row['kind']}; {m.get('file', '?')})"
                  f"\n  {m.get('what', '')}")
            if row["entries"]:
                print(f"  {len(row['entries'])} entries: {' '.join(row['entries'])}")
                print(f"  {len(row['functions'])} functions: {' '.join(row['functions'])}")
            if row["abnormal"]:
                print(f"  not a plain failure: {' '.join(row['abnormal'])}")
    return 1 if lost else 0


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("names", nargs="*", help="ids, areas, kinds or files; none means all")
    parser.add_argument("--compare", metavar="RESULT", help="an earlier result to compare with")
    parser.add_argument("--verbose", action="store_true", help="what failed, for each mutant")
    parser.add_argument("--jobs", metavar="N", help="tests at a time (default: one per processor)")
    parser.add_argument("--preset", default="release", help="build and test preset (release)")
    parser.add_argument("--out", metavar="RESULT",
                        help="default: build/<preset>/mutation/result.tsv")
    parser.add_argument("--read", metavar="RESULT", help="run nothing: summarize this result")
    parser.add_argument("--check", action="store_true",
                        help="run nothing: say which mutants are stale, and what of "
                             "baseline.tsv does not fit the mutants and the tests")
    args = parser.parse_args()

    mutants = tomllib.loads((HERE / "mutants.toml").read_text(encoding="utf-8"))["mutant"]
    # Read before anything is written: it may be the file this run writes.
    old = read_result(args.compare) if args.compare else None
    if args.read:
        return summary(read_result(args.read), mutants, old, args.compare, args.verbose)
    chosen = [m for m in mutants
              if not args.names or {m["id"], m["area"], m["kind"], m["file"]} & set(args.names)]
    if not chosen:
        sys.exit("no mutant has that id, area, kind or file")
    if args.check:
        lines = check(mutants, chosen)
        print("\n".join(lines) or f"{len(chosen)} mutants: none is stale, and baseline.tsv "
                                  "fits them and the tests")
        return 1 if lines else 0

    if tracked_changes():
        sys.exit("the tree has changes that are not committed: commit them or set them aside "
                 "first (a mutant left by a run that was killed: `git checkout -- src`)")
    for number in (signal.SIGINT, signal.SIGTERM, signal.SIGHUP):
        signal.signal(number, lambda *_: sys.exit("interrupted"))
    build = ["cmake", "--build", "--preset", args.preset]
    # Without the test mutation_data, which is `--check` of this tree: with a
    # mutant in the tree it finds the mutant's text gone and fails for every
    # mutant, and a mutant just added, which has no row yet, fails it before.
    ctest = ["ctest", "--preset", args.preset, "--parallel", *([args.jobs] if args.jobs else []),
             "--timeout", "180", "--output-on-failure", "--exclude-regex", "^mutation_data$"]
    out = pathlib.Path(args.out or ROOT / "build" / args.preset / "mutation" / "result.tsv")
    logs = ROOT / "build" / args.preset / "mutation"
    logs.mkdir(parents=True, exist_ok=True)

    started = time.monotonic()
    code, output = run(build)
    if code == 0:
        code, output = run(ctest)
    if code != 0:
        (logs / "unmutated.log").write_text(output)
        sys.exit(f"the tree does not build and pass as it is (build/{args.preset} must be "
                 f"configured: BUILD.md); see {logs / 'unmutated.log'}")
    commit = run(["git", "rev-parse", "--short", "HEAD"])[1].strip()
    rows = {}
    try:
        with open(out, "w") as file:
            file.write(f"# Mutation check (tests/mutation/README.md), {datetime.date.today()} at "
                       f"{commit}: {TOTAL.search(output).group(1)} CTest entries, "
                       f"`{' '.join(ctest)}`.\n" + "\t".join(COLUMNS) + "\n")
            for count, mutant in enumerate(chosen, 1):
                if sys.stderr.isatty():
                    print(f"\r{count}/{len(chosen)} {mutant['id']}   ", end="", file=sys.stderr)
                rows[mutant["id"]] = try_mutant(mutant, build, ctest, logs)
                write_row(file, rows[mutant["id"]])
            seconds = round(time.monotonic() - started)
            file.write(f"# {len(rows)} mutants in {seconds} s.\n")
    finally:
        # The last mutant is still in what was built, also after an interrupt:
        # nobody should run that application. A second interrupt ends this too.
        try:
            unmutated = run(build)[0] == 0
        except BaseException:
            unmutated = False
        if not unmutated:
            print(f"\nbuild/{args.preset} may hold a mutant: build it before running anything "
                  "from it", file=sys.stderr)
    if sys.stderr.isatty():
        print("\r", end="", file=sys.stderr)
    print(f"{seconds} s; the result is {os.path.relpath(out)}, the output of each mutant's run "
          f"{os.path.relpath(logs)}/<id>.log")
    return summary(rows, mutants, old, args.compare, args.verbose)


if __name__ == "__main__":
    sys.exit(main())
