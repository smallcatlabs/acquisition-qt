#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Tom Holz
#
# Tries warn-downloaded-dependencies.sh on build directories it makes in a
# temporary directory, each holding the directories a configure leaves under
# _deps: <name>-build for every dependency, and <name>-src and
# <name>-subbuild beside it for one CMake downloaded. No case configures
# anything; that a real configure leaves these directories is seen by running
# the script on a build tree.
#
# Prints a line for each case and fails if any case did. The Linux job of
# tests.yml runs it on every pull request.
#
# Usage: test-warn-downloaded-dependencies.sh

set -euo pipefail

scripts=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
warn=$scripts/warn-downloaded-dependencies.sh

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

failures=0

# try <case> <status> <names warned of, or none> <directory under _deps>...
# "no-build-directory" as the first directory makes no build directory at
# all, and "no-deps" a build directory without _deps.
try() {
    local name=$1 want_status=$2 want_names=$3
    shift 3
    local build=$work/$name/build/release
    local dir
    for dir in "$@"; do
        case $dir in
            no-build-directory) ;;
            no-deps) mkdir -p "$build" ;;
            *) mkdir -p "$build/_deps/$dir" ;;
        esac
    done

    local out status=0
    out=$("$warn" "$build" 2>&1) || status=$?

    local got_names
    got_names=$(printf '%s\n' "$out" | sed -n 's/^::warning[^:]*::Configure downloaded \(.*\): the runner image.*$/\1/p')
    [ -n "$got_names" ] || got_names=none

    if [ "$status" = "$want_status" ] && [ "$got_names" = "$want_names" ]; then
        echo "ok: $name"
    else
        echo "FAILED: $name: status $status and warned of \"$got_names\"," \
            "wanted status $want_status and \"$want_names\". It printed:"
        printf '%s\n' "$out" | sed 's/^/    /'
        failures=$((failures + 1))
    fi
}

try 'every dependency from the image' 0 none \
    glaze-build spdlog-build sentry-native-build
try 'no dependency at all' 0 none \
    no-deps
try 'one downloaded' 0 'spdlog' \
    glaze-build spdlog-build spdlog-src spdlog-subbuild
try 'two downloaded, one with a hyphen in its name' 0 'qxlsx sentry-native' \
    glaze-build qxlsx-build qxlsx-src qxlsx-subbuild \
    sentry-native-build sentry-native-src sentry-native-subbuild
try 'every dependency downloaded' 0 'glaze spdlog' \
    glaze-build glaze-src glaze-subbuild spdlog-build spdlog-src spdlog-subbuild
try 'a build directory that is not there' 1 none \
    no-build-directory

if [ "$failures" -ne 0 ]; then
    echo "::error::warn-downloaded-dependencies.sh: $failures of its test cases failed"
    exit 1
fi
echo "warn-downloaded-dependencies.sh: all its test cases passed"
