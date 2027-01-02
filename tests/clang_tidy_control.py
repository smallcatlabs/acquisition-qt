#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2027 Tom Holz
"""The control of .clang-tidy: every check must refuse what is planted for it.

    python3 -I tests/clang_tidy_control.py <build-dir> [<clang-tidy>]

The run over the tree is green when there is no finding, and it is as green
when a check has stopped seeing: an option that matches nothing, a name
dropped from the list. So tests/clang_tidy_control/src/planted.cpp breaks each
check once, under a line `// planted: <check>`, and this hands that file to
clang-tidy with the configuration the tree is read with. It fails unless

- every check that is enabled has a plant, and reports between its `planted`
  line and the next one;
- every plant names a check that is enabled.

<build-dir> is a configured tree whose moc and ui files are generated
(BUILD.md, "Static analysis"). The planted file is in no target. It is read
with the compile command of src/main.cpp, which has every include directory
of the application. <clang-tidy> is the program to run, `clang-tidy` if not
given.
"""

import json
import pathlib
import re
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parent.parent
PLANTED = ROOT / "tests" / "clang_tidy_control" / "src" / "planted.cpp"
BORROWED = ROOT / "src" / "main.cpp"


def compile_commands_for_planted(build_dir, into):
    """Write a compile_commands.json into `into` that reads PLANTED with the
    command of BORROWED."""
    commands = json.loads((build_dir / "compile_commands.json").read_text())
    entries = [e for e in commands if pathlib.Path(e["file"]).resolve() == BORROWED]
    if len(entries) != 1:
        sys.exit(
            f"{build_dir}/compile_commands.json has {len(entries)} commands for "
            f"{BORROWED.relative_to(ROOT)}; the control borrows exactly one"
        )
    entry = dict(entries[0])
    was = entry["file"]
    entry["file"] = str(PLANTED)
    if "arguments" in entry:
        entry["arguments"] = [str(PLANTED) if a == was else a for a in entry["arguments"]]
    else:
        entry["command"] = entry["command"].replace(was, str(PLANTED))
    (into / "compile_commands.json").write_text(json.dumps([entry]))


def plants():
    """The line of each `// planted: <check>`, in the order of the file."""
    found = []
    for number, line in enumerate(PLANTED.read_text().splitlines(), start=1):
        match = re.fullmatch(r"\s*// planted: (\S+)", line)
        if match:
            found.append((number, match.group(1)))
    return found


def main():
    if len(sys.argv) not in (2, 3):
        sys.exit(__doc__)
    build_dir = pathlib.Path(sys.argv[1]).resolve()
    clang_tidy = [sys.argv[2] if len(sys.argv) == 3 else "clang-tidy"]

    with tempfile.TemporaryDirectory() as temporary:
        compile_commands_for_planted(build_dir, pathlib.Path(temporary))
        at = ["-p", temporary, str(PLANTED)]
        listed = subprocess.run(
            clang_tidy + ["--list-checks"] + at, capture_output=True, text=True
        )
        # Findings are errors (WarningsAsErrors), so a run that works exits 1.
        report = subprocess.run(clang_tidy + ["--quiet"] + at, capture_output=True, text=True)

    enabled = set(re.findall(r"^    (\S+)$", listed.stdout, re.MULTILINE))
    if listed.returncode != 0 or not enabled:
        sys.exit(f"clang-tidy lists no enabled check:\n{listed.stdout}{listed.stderr}")

    # file:line:column: error: message [check,another,-warnings-as-errors]
    reported = {}
    finding = re.compile(
        r"^" + re.escape(str(PLANTED)) + r":(\d+):\d+: (?:error|warning): .* \[([^\]\s]+)\]$",
        re.MULTILINE,
    )
    for match in finding.finditer(report.stdout):
        for check in match.group(2).split(","):
            reported.setdefault(check, []).append(int(match.group(1)))

    planted = plants()
    failures = []
    for check in sorted(enabled - {check for _, check in planted}):
        failures.append(f"{check} is enabled and has no plant")
    ends = [line for line, _ in planted[1:]] + [sys.maxsize]
    for (line, check), end in zip(planted, ends):
        if check not in enabled:
            failures.append(f"line {line}: {check} is planted and not enabled")
        elif not any(line < at < end for at in reported.get(check, [])):
            failures.append(f"line {line}: {check} no longer refuses its plant")

    if failures:
        print(f"{PLANTED.relative_to(ROOT)}, the control of .clang-tidy:")
        for failure in failures:
            print(f"  {failure}")
        if not reported:
            print(f"clang-tidy reported nothing at all:\n{report.stdout}{report.stderr}")
        sys.exit(1)
    print(f"{len(enabled)} checks are enabled, and each refuses its plant")


if __name__ == "__main__":
    main()
