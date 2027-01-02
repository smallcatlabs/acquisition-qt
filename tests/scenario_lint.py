#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2027 Tom Holz
"""Reads the scenario files as the compiled runner reads them, and runs
nothing (#1025). ctest runs it as `scenario_lint`, one of the source checks
(tests/source_checks/CMakeLists.txt):

    python3 -I tests/scenario_lint.py [<file.scenario> ...]

With no file it reads every *.scenario under tests/scenarios.

The runner (tests/scenario.cpp) needs the build, stops at a file's first
mistake, and has done the lines before it by then. This reports every
mistake of every file that can be seen without the application:

  - a line that is none of the driver's words, or is not written in the
    word's form; a `check` of a thing the driver cannot show;
  - a line on the wrong side of `start`, and a file that never starts;
  - expected lines (`|`) that follow no `check`;
  - a `setting` whose key AppSettings does not name;
  - a file that holds the same steps and expectations as another.

It keeps no list of words. The line forms and the things `check` shows are
read from the two tables of tests/appdriver.cpp, which the driver dispatches
on, and the setting keys from src/appsettings.h. The messages are the driver's
where the driver has one.

What a form says is all that is held: its words, and an argument for each
<name>. Four things go further than the text of a form:

  - `start`, `check` and `setting` are known by name, for the rules above
    that are about them, and the tables must have all three;
  - an argument named <n> is a whole number from 1, as every line that has
    one takes it;
  - of an argument written <a|b> nothing is asked. The tables write a closed
    set so (<unreadable|outdated>) and an open one too (<row|all>);
  - a setting that AppSettings makes by a function has no key written in the
    header. Its key is taken to be the function's name, or to begin with the
    name and `_`, as `league` and `league_poe2` do. Which of those keys there
    are the driver says, when the file is run.

What only the running application knows is not looked at: whether a row, a
list or a menu item exists, a tab's number, what a checkpoint shows.

Before it reads the tree it reads a control it writes itself
(cmake/check_control.cmake says why): tables and scenario files that hold
each mistake once, which it must refuse, each for its own reason.
"""
import collections
import difflib
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent

# What the driver says of a line (AppDriver::Impl::act and check), and the
# runner of a file (Scenario::run).
NO_WORD = "no such word; tests/scenarios/README.md lists them"
NO_THING = "no such thing to check; tests/scenarios/README.md lists them"
AFTER_START = "this comes before `start`"
BEFORE_START = "the application is not started: `start` comes first"
NEVER_STARTS = "the scenario never starts the application"
NO_CHECK_BEFORE = "expected lines follow a check"

# An entry of one of the driver's tables: the form as the table writes it,
# the words it begins with, what may follow them, and for a line when it may
# be written.
Entry = collections.namedtuple("Entry", "form key arguments when")
# What was read of the sources: the two tables, the keys AppSettings names,
# and the beginnings of the keys a function of it puts together.
Words = collections.namedtuple("Words", "lines things keys key_prefixes")


class Unreadable(Exception):
    """A source is not written as this reads it: the reader has to follow."""


def key_of(form):
    """The words a form begins with (keyOf in tests/appdriver.cpp)."""
    return re.split(r"[<\[]", form, maxsplit=1)[0].strip()


def arguments_of(form):
    """What may follow a form's words, as a pattern for a space and the rest
    of the line: a word for a word, text for a <name>, a number for <n>, and
    the part in square brackets or none of it, its choices parted by `|`."""
    tokens = re.findall(r"<[^>]*>|[\[\]|]|[^\s<>\[\]|]+", form[len(key_of(form)):])

    def choices(at, closing):
        found = [""]
        while at < len(tokens) and tokens[at] != closing:
            token = tokens[at]
            at += 1
            if token == "|":
                found.append("")
            elif token == "[":
                inner, at = choices(at, "]")
                found[-1] += f"(?:{inner})?"
            elif token == "]":
                raise Unreadable(f"the form `{form}` closes a bracket it did not open")
            elif token == "<n>":
                found[-1] += " [1-9][0-9]*"
            elif token.startswith("<"):
                found[-1] += " .+"
            else:
                found[-1] += " " + re.escape(token)
        if closing and at == len(tokens):
            raise Unreadable(f"the form `{form}` does not close its bracket")
        return "|".join(found), at + 1

    return re.compile(choices(0, None)[0])


def read_table(driver, kind, column):
    """The entries of `static const std::vector<kind> table{ ... }`: each
    begins with its form, and `column` is what follows it. Every entry names
    a member function once, so their number says whether all were read."""
    opening = f"static const std::vector<{kind}> table{{"
    if driver.count(opening) != 1 or "return table;" not in driver.split(opening)[-1]:
        raise Unreadable(f"tests/appdriver.cpp has no table of {kind}")
    body = driver.split(opening)[1].split("return table;")[0]
    found = re.findall(r'\{\s*"([^"\\]*)"\s*,\s*' + column, body)
    if not found or len(found) != body.count("&Impl::"):
        raise Unreadable(f"the table of {kind} in tests/appdriver.cpp has "
                         f"{body.count('&Impl::')} entries, and {len(found)} could be read")
    return found


def read_words(driver, settings_header):
    """The words, from the text of tests/appdriver.cpp and src/appsettings.h."""
    lines = [Entry(form, key_of(form), arguments_of(form), when)
             for form, when in read_table(driver, "Line", r"When::(\w+)")]
    things = [Entry(form, key_of(form), arguments_of(form), None)
              for form in read_table(driver, "Thing", r"(?:true|false)\b")]
    times = {"BeforeStart", "Any", "Started", "Session"}
    for line in lines:
        if line.when not in times:
            raise Unreadable(f"`{line.form}` is written When::{line.when}, a time this "
                             "does not know")
    for word in ("start", "check", "setting"):
        if word not in [line.key for line in lines]:
            raise Unreadable(f"the table of Line in tests/appdriver.cpp has no `{word}`")

    # A setting is a member of AppSettings with its key, or a function of it
    # that puts the key together: the function's name, or the name and `_`
    # before something more.
    declared = settings_header.split("class AppSettings")[-1]
    members = re.findall(r'\bSetting<\w+>\s+\w+\s*\{\s*m_file\s*,\s*"([^"\\]+)"', declared)
    functions = re.findall(r"\bSetting<\w+>\s+(\w+)\s*\(", declared)
    settings = len(re.findall(r"\bSetting<\w+>\s+\w+", declared))
    if not members or settings != len(members) + len(functions):
        raise Unreadable(f"src/appsettings.h declares {settings} settings in AppSettings, and "
                         f"{len(members) + len(functions)} could be read")
    return Words(lines, things, set(members + functions), [name + "_" for name in functions])


def match(table, text):
    """The entry `text` is written in, the one with the most words, and what
    follows them (match in tests/appdriver.cpp)."""
    found, rest = None, ""
    for entry in table:
        takes = len(entry.form) > len(entry.key)
        if text == entry.key or (takes and text.startswith(entry.key + " ")):
            if found is None or len(entry.key) > len(found.key):
                found, rest = entry, text[len(entry.key):].strip()
    return found, rest


def written(entry, rest):
    """Whether `rest` is what the entry's form lets follow its words."""
    return entry.arguments.fullmatch(" " + rest if rest else "") is not None


def lint_file(text, words):
    """What is wrong in one file, as (line number, the line, the problem),
    and its steps: each line that does something, with what it expects."""
    problems = []
    steps = []
    started = False
    # That a line came before `start` is said once: the runner stops there.
    told = False
    for number, line in enumerate(text.split("\n"), start=1):
        line = line.strip()
        if line.startswith("|"):
            if not steps or steps[-1][0].split(" ", 1)[0] != "check":
                problems.append((number, line, NO_CHECK_BEFORE))
            else:
                steps[-1][1].append(line[2:] if line.startswith("| ") else line[1:])
            continue
        if not line or line.startswith("#"):
            continue
        steps.append((line, []))
        entry, rest = match(words.lines, line)
        if entry is None:
            problems.append((number, line, NO_WORD))
            continue
        if not written(entry, rest):
            problems.append((number, line, "it is written: " + entry.form))
            continue
        if entry.when == "BeforeStart" and started:
            problems.append((number, line, AFTER_START))
        if entry.when in ("Started", "Session") and not started and not told:
            problems.append((number, line, BEFORE_START))
            told = True
        if entry.key == "start":
            started = True
        elif entry.key == "check":
            thing, thing_rest = match(words.things, rest)
            if thing is None:
                problems.append((number, line, NO_THING))
            elif not written(thing, thing_rest):
                problems.append((number, line, "it is written: check " + thing.form))
        elif entry.key == "setting":
            key = rest.split(" ", 1)[0]
            if key not in words.keys and not any(key.startswith(p) for p in words.key_prefixes):
                close = difflib.get_close_matches(key, sorted(words.keys), n=1)
                problems.append((number, line, f"AppSettings names no key `{key}`"
                                 + (f"; it names `{close[0]}`" if close else "")
                                 + " (src/appsettings.h)"))
    if not started and not told:
        problems.append((len(text.split("\n")), "the end", NEVER_STARTS))
    return problems, tuple((step, tuple(expected)) for step, expected in steps)


def lint(files, words):
    """What is wrong in the files, {name: text}: a line for each problem."""
    report = []
    same = collections.defaultdict(list)
    for name in sorted(files):
        problems, steps = lint_file(files[name], words)
        report.extend(f"{name}:{number}: {line}\n    {problem}"
                      for number, line, problem in problems)
        same[steps].append(name)
    for names in same.values():
        for name in names[1:]:
            report.append(f"{name}:1: the file\n    it holds the steps and the expected lines "
                          f"of {names[0]}: one of the two tests nothing")
    return report


# The control: tables and settings written as the sources write them, a file
# that is right, and a file for each mistake, with the problem it must be
# refused for. `kept.scenario` holds what must pass: a key a function puts
# together, the longer of two forms that begin alike, each choice in a
# bracket and none of them.
CONTROL_DRIVER = """
        static const std::vector<Line> table{
            {"empty store", When::BeforeStart, true, &Impl::emptyStore, "no account data"},
            {"setting <key> <value>", When::BeforeStart, true, &Impl::setting,
             "a line of settings.ini"},
            {"expect log <text>", When::Any, false, &Impl::expectLog, "an error line"},
            {"start", When::BeforeStart, false, &Impl::start, "builds the application"},
            {"login", When::Started, false, &Impl::login, "the login window"},
            {"select <row>", When::Session, false, &Impl::select, "a row"},
            {"select shop history <n>", When::Session, false, &Impl::selectShopHistory, "a row"},
            {"expand <row|all>", When::Session, false, &Impl::expand, "opens a row"},
            {"type <text> in <field>", When::Session, false, &Impl::type, "a box"},
            {"press enter", When::Session, false, &Impl::pressEnter, "in the box"},
            {"serve stash <n> [without <item> | with note <note> on <item>]",
             When::Session, true, &Impl::serveStash, "what the API answers"},
            {"check <what>", When::Started, false, &Impl::check, "shows one thing"},
        };
        return table;
        static const std::vector<Thing> table{
            {"tree", true, false, &Impl::showTree, "every visible row"},
            {"tree changes", true, false, &Impl::showTreeChanges, "the lines that differ"},
            {"row <name>", true, false, &Impl::showRow, "one row"},
        };
        return table;
"""
CONTROL_HEADER = """
class AppSettings
{
    Setting<QString> league(const QString &of_realm);
    Setting<bool> shopAutoupdate{m_file, "shop_autoupdate"};
    Setting<int> autoupdateInterval{m_file, "autoupdate_interval", 30}; // minutes
};
"""
CONTROL_KEPT = """\
# What must pass.
setting shop_autoupdate true
setting league Standard
setting league_poe2 Standard
expect log the text of an error
start
login
expand all
select Viper Suit
select shop history 2
type 7 chaos in price
press enter
serve stash 2
serve stash 2 without Sol Buckle
serve stash 1 with note ~b/o 5 chaos on Viper Suit
check tree changes
check row Viper Suit
  | Viper Suit Loricated Ringmail
"""
CONTROL = {
    "kept.scenario": (CONTROL_KEPT, []),
    "no-such-word.scenario": ("start\nlogin\npres enter\n", [(3, NO_WORD)]),
    "no-such-thing.scenario": ("start\ncheck price\n", [(2, NO_THING)]),
    "no-argument.scenario": ("start\nselect\n", [(2, "it is written: select <row>")]),
    "no-argument-of-a-thing.scenario": (
        "start\ncheck row\n", [(2, "it is written: check row <name>")]),
    "not-in-the-form.scenario": (
        "start\ntype 7 price\n", [(2, "it is written: type <text> in <field>")]),
    "no-choice-of-the-form.scenario": (
        "start\nserve stash 2 wthout Sol Buckle\n", [(2, "it is written: serve stash <n> [")]),
    "no-number.scenario": (
        "start\nselect shop history two\n", [(2, "it is written: select shop history <n>")]),
    "text-after-a-word-that-takes-none.scenario": ("start\npress enter twice\n", [(2, NO_WORD)]),
    "after-start.scenario": ("start\nlogin\nempty store\n", [(3, AFTER_START)]),
    "before-start.scenario": ("login\nstart\n", [(1, BEFORE_START)]),
    "never-starts.scenario": ("empty store\n", [(2, NEVER_STARTS)]),
    "expected-lines-after-no-check.scenario": (
        "start\nexpand all\n  | Viper Suit\n", [(3, NO_CHECK_BEFORE)]),
    "no-such-setting.scenario": (
        "setting shop_autoupdat true\nstart\n",
        [(1, "AppSettings names no key `shop_autoupdat`; it names `shop_autoupdate`")]),
    "the-same-steps-again.scenario": (
        "# Another comment, and the expected lines written another way.\n"
        + CONTROL_KEPT.replace("  | ", "|"),
        [(1, "it holds the steps and the expected lines of kept.scenario")]),
}


def control():
    """What the control's files were not refused for, or were refused for
    beside it: nothing, while every rule still sees."""
    try:
        words = read_words(CONTROL_DRIVER, CONTROL_HEADER)
    except Unreadable as problem:
        return [f"its own tables and settings are not read: {problem}"]
    report = lint({name: text for name, (text, _) in CONTROL.items()}, words)
    wrong = []
    for name, (_, planted) in CONTROL.items():
        found = [line for line in report if line.startswith(name + ":")]
        for number, problem in planted:
            refused = [line for line in found
                       if line.startswith(f"{name}:{number}:") and problem in line]
            if len(refused) != 1:
                wrong.append(f"{name}:{number}: not refused: {problem}")
            found = [line for line in found if line not in refused]
        wrong.extend("refused for nothing planted: " + line for line in found)
    return wrong


def main(arguments):
    sys.stdout.reconfigure(errors="backslashreplace")
    wrong = control()
    if wrong:
        print("scenario_lint: the check no longer refuses what its control plants, so it has "
              "stopped seeing, and a pass on the real files would mean nothing "
              "(cmake/check_control.cmake). Of the control:")
        print("\n".join("  " + line.replace("\n", "\n  ") for line in wrong))
        return 1

    words = read_words(*((ROOT / name).read_text(encoding="utf-8") for name in (
        "tests/appdriver.cpp", "src/appsettings.h")))
    paths = ([pathlib.Path(argument).resolve() for argument in arguments]
             or sorted((ROOT / "tests" / "scenarios").rglob("*.scenario")))
    if not paths:
        print("scenario_lint: no scenario file under tests/scenarios")
        return 1

    def name(path):
        try:
            return path.relative_to(ROOT).as_posix()
        except ValueError:
            return str(path)

    report = lint({name(path): path.read_text(encoding="utf-8") for path in paths}, words)
    if report:
        print("\n".join(report))
        print(f"scenario_lint: refused, {len(report)} in the {len(paths)} files read. The "
              "words are the tables of tests/appdriver.cpp, and tests/scenarios/README.md "
              "explains them.")
        return 1
    print(f"Every one of the {len(paths)} scenario files is written in the driver's words "
          f"({len(words.lines)} lines, {len(words.things)} things to check, "
          f"{len(words.keys)} setting keys).")
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main(sys.argv[1:]))
    except Unreadable as problem:
        print(f"scenario_lint: {problem}. This reads the driver's tables and the settings "
              "as text (tests/scenario_lint.py, read_words), and they are no longer "
              "written as it reads them.")
        sys.exit(1)
