#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Tom Holz
#
# Tries check-one-qt-pin.sh on copies of this checkout's .github, which is all
# that check reads. A case makes one change to a fresh copy and runs the
# copy's own check: a change that breaks a rule must be refused, with the
# file and line of the change in what the check prints, and a change that
# breaks none must pass, as the copy does unchanged. A case whose change
# cannot be made, because the line it changes is gone from the workflows,
# fails; the cases cannot go stale unseen.
#
# The pinned number is not written here: this file is under .github, where
# the check allows it on one line. The cases take it from qt-version.sh, and
# make another version from it.
#
# Prints a line for each case and fails if any case did. Runs on Linux, and
# uses no network; the Linux job of tests.yml runs it on a pull request that
# changes .github.
#
# Usage: test-check-one-qt-pin.sh

set -euo pipefail

scripts=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
github=$(dirname "$scripts")

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

# GITHUB_ENV is emptied because this only asks: the job it runs in keeps the
# QT_VERSION of its own env.
pin=$(GITHUB_ENV='' "$scripts/qt-version.sh" "$github/workflows/tests.yml")
# Another version: the pinned one with its last part one higher.
other=${pin%.*}.$((${pin##*.} + 1))

tree=$work/tree
tests=.github/workflows/tests.yml
sanitizers=.github/workflows/sanitizers.yml
windows=.github/workflows/build-windows.yml
setup=.github/actions/setup-qt/action.yml
reader=.github/scripts/qt-version.sh
# The line of $setup that gives the install action its version. It is an
# expression for GitHub, which the shell is to leave alone.
# shellcheck disable=SC2016
hands_on='version: ${{ steps.pin.outputs.version }}'

failures=0

# A fresh copy for the next case. $at is where its change was made, as
# "file:line", and $unmade says why the change could not be made.
begin() {
    rm -rf "$tree"
    mkdir "$tree"
    cp -R "$github" "$tree/.github"
    at=''
    unmade=''
    out=''
}

# add <file> <line>...: the lines, at the end of the file. $at is the last.
add() {
    local file=$1
    shift
    if [ ! -f "$tree/$file" ]; then
        unmade="there is no $file"
        return
    fi
    printf '%s\n' "$@" >> "$tree/$file"
    at="$file:$(wc -l < "$tree/$file")"
}

# one_line <file> <text>: $number is the number of the one line of the file
# that has the text. If there is not one such line it is empty, and $unmade
# says why.
one_line() {
    local numbers
    number=''
    if [ ! -f "$tree/$1" ]; then
        unmade="there is no $1"
        return
    fi
    numbers=$(grep -nF -- "$2" "$tree/$1" | cut -d: -f1 || true)
    if [ "$(wc -w <<<"$numbers")" -ne 1 ]; then
        unmade="$1 has $(wc -w <<<"$numbers") lines with \"$2\", not one"
        return
    fi
    number=$numbers
}

# change <file> <text> <other text>: the one line of the file that has the
# text has the other text in its place. $at is that line.
change() {
    one_line "$1" "$2"
    if [ -z "$number" ]; then
        return
    fi
    OLD=$2 NEW=$3 awk -v n="$number" '
        NR == n {
            i = index($0, ENVIRON["OLD"])
            $0 = substr($0, 1, i - 1) ENVIRON["NEW"] substr($0, i + length(ENVIRON["OLD"]))
        }
        { print }' "$tree/$1" > "$work/changed"
    cat "$work/changed" > "$tree/$1"
    at="$1:$number"
}

# drop <file> <text>: the one line of the file that has the text is removed.
drop() {
    one_line "$1" "$2"
    if [ -z "$number" ]; then
        return
    fi
    awk -v n="$number" 'NR != n' "$tree/$1" > "$work/changed"
    cat "$work/changed" > "$tree/$1"
}

# Runs the copy's check and leaves what it printed in $out. Ends with the
# check's status.
run_check() {
    local status=0
    out=$("$tree/.github/scripts/check-one-qt-pin.sh" 2>&1) || status=$?
    return "$status"
}

failed() {
    failures=$((failures + 1))
    echo "FAILED: $1"
    echo "    $2 It printed:"
    while IFS= read -r line; do
        echo "    | $line"
    done <<<"$out"
}

# passes <case>
passes() {
    if [ -n "$unmade" ]; then
        failed "$1" "Its change could not be made: $unmade."
    elif run_check; then
        echo "ok: $1"
    else
        failed "$1" "The check refused it."
    fi
}

# refuses <case> <text>...: the check fails, and prints each text.
refuses() {
    local name=$1 text
    shift
    if [ -n "$unmade" ]; then
        failed "$name" "Its change could not be made: $unmade."
        return
    fi
    if run_check; then
        failed "$name" "The check passed."
        return
    fi
    for text in "$@"; do
        if ! grep -qF -- "$text" <<<"$out"; then
            failed "$name" "The check failed without printing \"$text\"."
            return
        fi
    done
    echo "ok: $name"
}

begin
passes 'the checkout as it is passes'

# 1. The pinned number is written once under .github.
wrote="writes Qt $pin"

begin
add "$windows" "# Qt $pin has the TLS backend."
refuses 'the pinned number in a comment of a workflow is refused' "$at:" "$wrote"

begin
add "$windows" "# It is built with Qt $pin."
refuses 'the pinned number at the end of a sentence is refused' "$at:" "$wrote"

begin
add "$reader" "# libQt6Core.so.$pin"
refuses 'the pinned number at the end of a file name, in a script, is refused' "$at:" "$wrote"

begin
add "$windows" "# ${pin}0, 1$pin, 1.$pin, $pin.1"
passes 'a longer number that holds the pinned one passes'

begin
add "$windows" "# Not $other."
passes 'another version in a comment passes'

# 2. An install-qt-action is named once, in the action.
named='names an install-qt-action'

begin
add "$sanitizers" '      - uses: jurplel/install-qt-action@v4'
refuses 'a workflow that uses the install action is refused' "$at:" "$named"

begin
add "$sanitizers" '      - uses: Someone/Install-Qt-Action@v4'
refuses 'a workflow that uses a copy of it, of another owner and in other letters, is refused' "$at:" "$named"

begin
add "$sanitizers" '      # The install-qt-action is behind setup-qt.'
passes 'a sentence that mentions the install action passes'

begin
change "$setup" '/install-qt-action@' '/another-action@'
refuses 'the action without the install action is refused' "$setup $named 0 times"

begin
add "$setup" '    - uses: jurplel/install-qt-action@v4'
refuses 'the action with the install action twice is refused' "$setup $named 2 times" "$at:"

# 3. "version" is a key of the action on one line, which hands on the pin.
one='must have "version" as a key on one line'

begin
change "$setup" "$hands_on" "version: '$other'"
refuses 'the action with a version of its own is refused' "$one" "$at:"

begin
drop "$setup" "$hands_on"
refuses 'the action with no version is refused' "$one"

begin
add "$setup" '    - uses: ./elsewhere' "      with: { version: $other }"
refuses 'a second version key of the action, in a {...}, is refused' "$one" "$at:"

begin
add "$setup" "        \"version\": $other"
refuses 'a second version key of the action, quoted, is refused' "$one" "$at:"

begin
add "$setup" "        aqtversion: '==3.3.*'" "        py7zrversion: '==1.0.*'"
passes 'a key of the action whose name ends in version passes'

# 4. QT_VERSION is a key on the pin line only.
sets='sets QT_VERSION'

begin
add "$sanitizers" "      QT_VERSION: $other"
refuses 'a second QT_VERSION key, in a block, is refused' "$at:" "$sets"

begin
add "$sanitizers" "      - QT_VERSION: $other"
refuses 'a second QT_VERSION key, the first of a list item, is refused' "$at:" "$sets"

begin
add "$sanitizers" "      QT_VERSION : $other"
refuses 'a second QT_VERSION key with a space before its colon is refused' "$at:" "$sets"

begin
add "$sanitizers" "        env: { QT_VERSION: $other }"
refuses 'a second QT_VERSION key, in a {...}, is refused' "$at:" "$sets"

begin
add "$sanitizers" "        env: { CC: gcc, QT_VERSION: $other }"
refuses 'a second QT_VERSION key, not the first of a {...}, is refused' "$at:" "$sets"

begin
add "$sanitizers" "      \"QT_VERSION\": $other"
refuses 'a second QT_VERSION key, quoted, is refused' "$at:" "$sets"

begin
add "$sanitizers" "        env: {\"QT_VERSION\":\"$other\"}"
refuses 'a second QT_VERSION key, quoted in a {...} with no space, is refused' "$at:" "$sets"

begin
add "$setup" '      env:' "        QT_VERSION: $other"
refuses 'a QT_VERSION key in the action is refused' "$at:" "$sets"

begin
add "$tests" "        env: { QT_VERSION: $other }"
refuses 'a second QT_VERSION key in tests.yml, in a {...}, is refused' "$at:" "$sets"

begin
add "$tests" "      QT_VERSION: $other"
refuses 'a second QT_VERSION line in tests.yml is refused' "Expected one QT_VERSION: line in $tests, found 2"

begin
add "$sanitizers" '      MIN_QT_VERSION: 6.11' '      QT_VERSION_MAJOR: 6' '      MY_QT_VERSION: x'
passes 'a key with a longer name passes'

begin
add "$sanitizers" '        env: { MIN_QT_VERSION: 6.11, QT_VERSION_MAJOR: 6, "MY_QT_VERSION": x }'
passes 'keys with longer names in a {...}, one of them quoted, pass'

begin
add "$tests" '      MIN_QT_VERSION: 6.11'
passes 'a key with a longer name in tests.yml passes'

# A change that cannot be made fails its case, whichever way the case is to
# end. Each is tried apart, in a subshell, so that it does not count here.
begin
change "$setup" 'a line the action does not have' 'another'
if grep -q '^FAILED: ' <<<"$(passes 'a change to a line that is not there')" &&
    grep -q '^FAILED: ' <<<"$(refuses 'a change to a line that is not there' "$named")"; then
    echo 'ok: a case whose change cannot be made fails'
else
    failures=$((failures + 1))
    echo 'FAILED: a case whose change cannot be made fails'
fi

if [ "$failures" -ne 0 ]; then
    echo "::error::check-one-qt-pin.sh: $failures of its test cases failed"
    exit 1
fi
echo "check-one-qt-pin.sh: all its test cases passed"
