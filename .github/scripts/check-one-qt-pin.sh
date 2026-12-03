#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Tom Holz
#
# Fails unless the workflows have one place that says which Qt to install
# (BUILD.md, "Release Packaging"). With two, the tests could pass on one Qt
# while a package is built with another. It does not look for ways of going
# wrong; it counts the places where a Qt version can be said, and there is one
# of each:
#
# 1. The pinned number is written once under .github: on the QT_VERSION line
#    of .github/workflows/tests.yml, which qt-version.sh reads. It is looked
#    for as text, in a comment as in a step, so a copy cannot stay behind when
#    the pin is bumped.
# 2. An install-qt-action, of any owner, is named once in the workflows and
#    actions, which are the files of .github/workflows and .github/actions:
#    in .github/actions/setup-qt/action.yml. A workflow therefore has no step
#    that hands that action a Qt version.
# 3. That action has "version" as a key on one line, and the line hands the
#    install action the version the action read with qt-version.sh.
# 4. QT_VERSION is a key on one line of the workflows and actions: the pin
#    line. The steps that compare an installed Qt with the pin read it there.
#
# It reports everything it finds wrong, naming file and line. It reads lines
# and not YAML: for parts 3 and 4 a key is what is written as one, so a line
# of a step's script that is written like "QT_VERSION: x" is reported too.
# Part 1 looks for the pinned number and no other, so a comment may name a Qt
# that is not the pin, as build-windows.yml names the one whose Windows
# package had no TLS (#370); another tool's version that is the same number
# as Qt's is reported. A step that installs Qt without the install action, at
# a version that is not the pin, is not read: its job fails when it
# configures.
#
# This script is the early warning: it reads text, on the pull request,
# before any job has a Qt. The build holds the rule itself, whatever installed
# its Qt: under GitHub Actions CMake does not configure unless the Qt it found
# is the version on the pin line, which it reads for itself and not from the
# job's environment (cmake/qt_pin.cmake).
#
# Runs on Linux, from any directory; the Linux job of tests.yml runs it on
# every pull request.
#
# Usage: check-one-qt-pin.sh

set -euo pipefail

cd "$(dirname "${BASH_SOURCE[0]}")/../.."

pin_file=.github/workflows/tests.yml
setup=.github/actions/setup-qt/action.yml
# The line of $setup that gives the install action its version. It is an
# expression for GitHub, which the shell is to leave alone.
# shellcheck disable=SC2016
hands_on='version: ${{ steps.pin.outputs.version }}'

# GITHUB_ENV is emptied because this only asks: the job it runs in keeps the
# QT_VERSION of its own env.
version=$(GITHUB_ENV='' .github/scripts/qt-version.sh "$pin_file")
pin="$pin_file:$(grep -n '^ *QT_VERSION:' "$pin_file" | cut -d: -f1)"
failed=0

# Sorts grep's "file:line:text" lines by file, then line.
in_order() { sort -t: -k1,1 -k2,2n; }

# The "file:line:text" lines on stdin that are at $1, a "file:line" or a
# "file", and those that are not.
only_at() { awk -v at="$1:" 'index($0, at) == 1'; }
not_at() { awk -v at="$1:" 'index($0, at) != 1'; }

# The extended regular expression for a line that has $1 as a mapping key,
# bare or quoted: where a line of a block begins, after "- " too, and in a
# {...} or [...], after "{", "[" or ",". The key is the whole name: a longer
# name that ends in $1, or begins with it, is another key.
key() {
    printf '%s' "(^|[[{,])[[:space:]]*(-[[:space:]]+)*($1[[:space:]]*:([[:space:]]|\$)|['\"]$1['\"][[:space:]]*:)"
}

# Says $2 of each "file:line:text" line of $1, and fails the check.
refuse() {
    local file line text
    while IFS=: read -r file line text; do
        echo "::error file=$file,line=$line::$file:$line $2"
        echo "$file:$line:$text"
    done <<<"$1"
    failed=1
}

# 1. The number where it stands alone, not inside a longer one: not after a
# digit, or a digit and a dot, and not before a digit, or a dot and a digit.
# A dot that ends a sentence or begins a file name's ending leaves it alone.
number=$(printf '%s' "$version" | sed 's/\./\\./g')
alone="(^|[^0-9.]|(^|[^0-9])\\.)$number(\$|[^0-9.]|\\.(\$|[^0-9]))"
found=$({ grep -rnIE "$alone" .github || true; } | not_at "$pin" | in_order)
if [ -n "$found" ]; then
    refuse "$found" "writes Qt $version, which has one place: the QT_VERSION line of $pin_file. A step takes it from .github/scripts/qt-version.sh; a comment says \"the pinned Qt\"."
fi

# 2. A "/" before the name leaves out a sentence that only mentions the
# action, and takes in a copy of it under another owner. The case of the
# letters is not looked at, as GitHub does not look at it in a "uses:"; a
# name that goes on after this one is a copy too.
named=$({ grep -rnIiF '/install-qt-action' .github/workflows .github/actions || true; } | in_order)
found=$(printf '%s\n' "$named" | not_at "$setup")
if [ -n "$found" ]; then
    refuse "$found" "names an install-qt-action. Only $setup does: a job installs Qt with \"uses: ./.github/actions/setup-qt\"."
fi
here=$(printf '%s\n' "$named" | only_at "$setup")
count=$(printf '%s' "$here" | grep -c . || true)
if [ "$count" -ne 1 ]; then
    echo "::error file=$setup::$setup names an install-qt-action $count times. It installs Qt in one step."
    if [ -n "$here" ]; then echo "$here"; fi
    failed=1
fi

# 3. The lines of the action that have "version" as a key, each without its
# line number and indent.
versions=$(grep -nE "$(key version)" "$setup" || true)
if [ "$(printf '%s' "$versions" | sed 's/^[0-9]*:[[:space:]]*//')" != "$hands_on" ]; then
    echo "::error file=$setup::$setup must have \"version\" as a key on one line, \"$hands_on\": the version it read from the pin with qt-version.sh."
    if [ -n "$versions" ]; then printf '%s\n' "$versions" | sed "s|^|$setup:|"; fi
    failed=1
fi

# 4. The lines that have QT_VERSION as a key.
found=$({ grep -rnIE "$(key QT_VERSION)" .github/workflows .github/actions || true; } | not_at "$pin" | in_order)
if [ -n "$found" ]; then
    refuse "$found" "sets QT_VERSION, which is set on one line: the pin, in $pin_file. A step that needs it runs .github/scripts/qt-version.sh first."
fi

if [ "$failed" -ne 0 ]; then
    exit 1
fi
echo "Qt $version is pinned at $pin, and $setup alone installs it."
