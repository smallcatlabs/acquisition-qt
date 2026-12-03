#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Tom Holz
#
# Fails unless a final release is a pre-release that CodeQL and the sanitizers
# passed, with its suffix cleared (RELEASE.md). Neither runs on every merge,
# and both run on every tag, so a change that reaches a final without riding
# in a tagged pre-release may have been through neither.
#
# What makes a tag a release's is version.sh's to say, here as in the Release
# workflow; this script keeps no rule of its own for it. It asks version.sh
#
# - what the tag it is given names. A pre-release passes unchecked: it is
#   what gets scanned. A development tag is refused;
# - which of the tags that are the final's with a hyphen and more after it
#   (v<version>-...) name a pre-release. A development tag (v<version>-dev)
#   does not, though it is scanned like any v tag. The newest of them by
#   version order is the one compared, whatever its suffix;
# - whether that tag is a release's tag for the tree it is on: the tree's
#   version, numbers and suffix, is the tag's;
# - whether the final tag is a release's tag for that tree with its suffix
#   cleared.
#
# For a final tag v<version> it then requires that
#
# - the final's tree equals the pre-release's tree with one change made to
#   it: the set(app_version_suffix "...") line of its CMakeLists.txt reads
#   set(app_version_suffix "") instead. Every path is compared, with its mode
#   and content. A final that keeps the suffix, sets another, or changes
#   anything else is not that tree. The final's version has no rule here: it
#   is the version of that tree, which version.sh was asked about;
# - for CodeQL (codeql.yml) and for Sanitizers (sanitizers.yml), the last
#   run that the push of the pre-release tag started on the commit the tag
#   points to is completed and successful. The last is the run with the
#   highest run number; an earlier run that passed does not make up for a
#   later one that did not. A run started by hand or by a schedule is not
#   one the push started. A tag pushed a second time, on another commit, has
#   runs for both commits under its name; only those on its commit count.
#
# It reports everything it finds wrong, not only the first.
#
# Reads the tags and history of the repository in the current directory, which
# must hold all of them (fetch-depth: 0), and asks GitHub for the runs. With
# a commit it answers for a final that would be tagged there; that tag need
# not exist. Runs on Linux. test-check-final-is-scanned-beta.sh tries it.
#
# Usage: GH_TOKEN=... check-final-is-scanned-beta.sh <owner/repo> <tag> [commit]

set -euo pipefail

repo=$1
tag=$2
commit=${3:-$tag}
version_sh=$(dirname "${BASH_SOURCE[0]}")/version.sh

if ! named=$("$version_sh" --tag-name "$tag"); then
    echo "$named"
    exit 1
fi
if grep -qx 'prerelease=true' <<<"$named"; then
    echo "$tag is a pre-release: nothing to check"
    exit 0
fi

if ! sha=$(git rev-parse --verify --quiet "$commit^{commit}"); then
    echo "::error::Could not find $commit in this repository"
    exit 1
fi

beta=
candidates=$(git tag --sort=-version:refname --list "$tag-*")
while IFS= read -r candidate; do
    if [ -n "$candidate" ] && "$version_sh" --tag-name "$candidate" >/dev/null; then
        beta=$candidate
        break
    fi
done <<<"$candidates"
if [ -z "$beta" ]; then
    echo "::error::$tag has no pre-release tag ($tag-<suffix>; a development tag is not one) to compare with. A final is a pre-release that CodeQL and the sanitizers passed, with its suffix cleared: tag a beta and let it be scanned first (RELEASE.md)."
    exit 1
fi
beta_sha=$(git rev-parse --verify "$beta^{commit}")

final="$tag (${sha:0:8})"
scanned="$beta (${beta_sha:0:8})"
remedy="Tag a new beta and let it be scanned (RELEASE.md)."
failed=0

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
mkdir "$work/pre-release" "$work/final"

# The tree. One tree is accepted: the pre-release's, with the suffix line of
# its CMakeLists.txt reading "" instead. version.sh is asked about that file
# before and after the change, so the tree is the pre-release tag's version
# and becomes the final tag's. It is written out here as every path with its
# mode and content, and the final's tree is the same list or is refused. What
# is printed after a refusal is for the reader and decides nothing.
git cat-file blob "$beta_sha:CMakeLists.txt" > "$work/pre-release/CMakeLists.txt" 2>/dev/null || true
sed 's/^set(app_version_suffix "[^"]*")$/set(app_version_suffix "")/' \
    "$work/pre-release/CMakeLists.txt" > "$work/final/CMakeLists.txt"
tab=$'\t'

# The line for CMakeLists.txt, at the top, in a listing of a tree.
cmakelists_of() {
    grep "${tab}CMakeLists\.txt\$" <<<"$1" || true
}

if ! said=$("$version_sh" --for-tag "$beta" "$work/pre-release/CMakeLists.txt"); then
    echo "::error::$scanned is not a release's tag for the tree it is on: ${said#::error::}. A final cannot be compared with it. $remedy"
    failed=1
elif ! said=$("$version_sh" --for-tag "$tag" "$work/final/CMakeLists.txt"); then
    echo "::error::$tag is not a release's tag for the tree of $scanned with its suffix cleared: ${said#::error::}. $beta cannot become $tag. $remedy"
    failed=1
else
    accepted_blob=$(git hash-object --no-filters "$work/final/CMakeLists.txt")
    accepted=$(git ls-tree -r --full-tree "$beta_sha" \
        | sed "s/^\([0-7]* blob\) [0-9a-f]*\(${tab}CMakeLists\.txt\)\$/\1 $accepted_blob\2/")
    tree=$(git ls-tree -r --full-tree "$sha")
    if [ "$tree" = "$accepted" ]; then
        echo "$final is $scanned with its suffix cleared and nothing else changed"
    else
        echo "::error::$final is not $scanned with its suffix cleared and nothing else changed; what differs is below. A final clears the suffix of its newest pre-release, and any other change needs a new beta, tagged and scanned (RELEASE.md)."
        names=$(git diff --no-renames --name-only "$beta_sha" "$sha")
        others=$(grep -vxF CMakeLists.txt <<<"$names" || true)
        if [ -n "$others" ]; then
            count=$(grep -c '' <<<"$others")
            echo "    Files besides CMakeLists.txt that differ: $count"
            sed -n '1,20s/^/        /p' <<<"$others"
            if [ "$count" -gt 20 ]; then
                echo "        ... and $((count - 20)) more"
            fi
        fi
        if [ "$(cmakelists_of "$tree")" != "$(cmakelists_of "$accepted")" ]; then
            echo "    CMakeLists.txt is not $beta's with its suffix line reading set(app_version_suffix \"\"). It differs from $beta's so:"
            diff=$(git diff --no-renames --no-ext-diff --no-color --unified=0 "$beta_sha" "$sha" -- ':(top)CMakeLists.txt')
            if [ -z "$diff" ]; then
                echo "        in nothing: its suffix is not cleared"
            else
                sed -n '1,40s/^/        /p' <<<"$diff"
            fi
        fi
        failed=1
    fi
fi

# The scans. One state of a workflow is accepted: the last of its runs that
# the push of the pre-release tag started on the tag's commit is completed and
# successful. The last is the run with the highest run number. GitHub numbers
# the runs of one workflow in the order it creates them, gives no two of them
# the same number, and keeps a run's number when the run is run again, so the
# numbers are compared here, as numbers, and the order of the list decides
# nothing. A list as long as GitHub was asked for may not be all the runs
# there are, and then it does not say which is the last.
limit=100
# scan_passed <workflow file> <workflow name>
scan_passed() {
    local workflow=$1 name=$2 runs count number created url status conclusion judged
    if ! runs=$(gh run list --repo "$repo" --workflow "$workflow" --event push \
        --branch "$beta" --commit "$beta_sha" --limit "$limit" \
        --json number,createdAt,url,status,conclusion \
        --jq '.[] | "\(.number) \(.createdAt) \(.url) \(.status) \(.conclusion)"'); then
        echo "::error::Could not list the $name runs on $beta from GitHub"
        return 1
    fi
    if [ -z "$runs" ]; then
        echo "::error::$name has no run from the push of $beta on its commit, $beta_sha. $remedy"
        return 1
    fi
    count=$(grep -c '' <<<"$runs")
    if [ "$count" -ge "$limit" ]; then
        echo "::error::$name has $count runs from the push of $beta on its commit, as many as GitHub was asked for, so there may be more and the last cannot be told. $remedy"
        return 1
    fi
    runs=$(LC_ALL=C sort -k1,1nr <<<"$runs")
    read -r number created url status conclusion <<<"$runs"
    judged="$url, run $number, created $created"
    if [ "$count" -gt 1 ]; then
        judged+=", the last of its $count runs there"
    fi
    if [ "$status" = completed ] && [ "$conclusion" = success ]; then
        echo "$name passed on $scanned: $judged"
        return 0
    fi
    echo "::error::$name has not passed on $scanned: its last run there is $status${conclusion:+, $conclusion} ($judged). If it is still in progress, wait for it and run this check again. If it failed, fix what it found on master, tag a new beta and let it be scanned (RELEASE.md)."
    if [ "$count" -gt 1 ]; then
        echo "    Its runs there, last first:"
        while read -r number created url status conclusion; do
            echo "        run $number, created $created: $status${conclusion:+ $conclusion} $url"
        done <<<"$runs"
    fi
    return 1
}

if ! scan_passed codeql.yml CodeQL; then failed=1; fi
if ! scan_passed sanitizers.yml Sanitizers; then failed=1; fi

if [ "$failed" -ne 0 ]; then
    exit 1
fi
echo "$tag: $beta with its suffix cleared, and CodeQL and Sanitizers passed on $beta"
