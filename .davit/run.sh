#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Tom Holz
#
# Runs a command in this checkout's davit box, on this checkout's files alone:
#
#   .davit/run.sh [flags of `davit box run`] [-- command...]
#
# With no command it builds and tests what the required Linux check does.
# BUILD.md, "Linux from another machine", has the commands.
#
# `davit box run` copies files into the box and deletes none. A file deleted
# or renamed since the box, or the image it came from, was made is still built
# and tested there. The box cannot tell which those are, because davit makes
# its git index from the files it finds. So this sends the checkout's own list
# of files, and the box deletes what its index has and the list has not. What
# git ignores, the build tree with it, is in neither and stays.

set -euo pipefail

cd "$(git rev-parse --show-toplevel)"

flags=()
while [ $# -gt 0 ] && [ "$1" != -- ]; do
    flags+=("$1")
    shift
done
if [ $# -gt 0 ]; then
    shift
fi
if [ $# -eq 0 ]; then
    set -- sh -c 'cmake --preset check && cmake --build --preset check --parallel && ctest --preset check --parallel'
fi

tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

# What davit copies: tracked files and untracked ones that are not ignored,
# without those git still tracks and the checkout no longer has.
git ls-files -z --cached --others --exclude-standard >"$tmp/listed"
count=0
while IFS= read -r -d '' file; do
    if [ -e "$file" ] || [ -L "$file" ]; then
        printf '%s\0' "$file"
        count=$((count + 1))
    fi
done <"$tmp/listed" >"$tmp/files"

# Runs in the box, at the top of the tree. A list that did not arrive whole
# would delete files the checkout has, so its length is checked first.
# shellcheck disable=SC2016
in_box='
set -eu
export LC_ALL=C
tmp=$(mktemp -d)
cat >"$tmp/files"
got=$(tr -dc "\000" <"$tmp/files" | wc -c)
if [ "$got" -ne "$1" ] || [ "$got" -eq 0 ]; then
    echo "run.sh: $got of $1 file names arrived; nothing deleted, nothing run" >&2
    exit 1
fi
shift
sort -zu "$tmp/files" >"$tmp/here"
git ls-files -z | sort -zu | comm -z -23 - "$tmp/here" >"$tmp/gone"
xargs -0r rm -fv -- <"$tmp/gone" >&2
rm -rf "$tmp"
unset LC_ALL
exec "$@"
'

davit box run ${flags[@]+"${flags[@]}"} --stdin -- \
    sh -c "$in_box" sh "$count" "$@" <"$tmp/files"
