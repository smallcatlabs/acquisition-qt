#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Tom Holz
#
# Fails unless a final release is a pre-release that CodeQL and the sanitizers
# passed, with its suffix cleared (RELEASE.md). Neither runs on every merge,
# and both run on every tag, so a change that reaches a final without riding
# in a tagged pre-release may have been through neither. For a final tag
# v<version> it requires that
#
# - the version has a pre-release tag (v<version>-<suffix>). The newest by
#   version order is the one compared, whatever its suffix;
# - the final's tree equals that tag's tree with one change made to it: the
#   one set(app_version_suffix "...") line of its CMakeLists.txt, which reads
#   the suffix the tag names, reads set(app_version_suffix "") instead. Every
#   path is compared, with its mode and content. A final that keeps the
#   suffix, sets another, or changes anything else is not that tree, and
#   there is no such tree when the tag's own does not read the tag's suffix;
# - CodeQL (codeql.yml) and Sanitizers (sanitizers.yml) each have a
#   successful run that the push of that tag started on the commit the tag
#   points to. A tag pushed a second time, on another commit, has runs for
#   both commits under its name; only those on its commit count.
#
# It reports everything it finds wrong, not only the first. A tag with a
# pre-release suffix passes unchecked: it is what gets scanned.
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

if [[ $tag =~ ^v[0-9]+\.[0-9]+\.[0-9]+-.+$ ]]; then
    echo "$tag is a pre-release: nothing to check"
    exit 0
fi
if ! [[ $tag =~ ^v[0-9]+\.[0-9]+\.[0-9]+$ ]]; then
    echo "::error::$tag is not a version tag (v<x.y.z> or v<x.y.z>-<suffix>)"
    exit 1
fi

if ! sha=$(git rev-parse --verify --quiet "$commit^{commit}"); then
    echo "::error::Could not find $commit in this repository"
    exit 1
fi

beta=$(git tag --sort=-version:refname --list "$tag-*" | sed -n 1p)
if [ -z "$beta" ]; then
    echo "::error::$tag has no pre-release tag ($tag-*) to compare with. A final is a pre-release that CodeQL and the sanitizers passed, with its suffix cleared: tag a beta and let it be scanned first (RELEASE.md)."
    exit 1
fi
beta_sha=$(git rev-parse --verify "$beta^{commit}")

final="$tag (${sha:0:8})"
scanned="$beta (${beta_sha:0:8})"
remedy="Tag a new beta and let it be scanned (RELEASE.md)."
failed=0

# The tree. One tree is accepted: the pre-release's, with the suffix line of
# its CMakeLists.txt, which reads the suffix its tag names, reading "" instead.
# It is written out here as every path with its mode and content, and the
# final's tree is the same list or is refused. What is printed after a refusal
# is for the reader and decides nothing.
suffix=${beta#"$tag"}
beta_line="set(app_version_suffix \"$suffix\")"
final_line='set(app_version_suffix "")'
suffix_line='set(app_version_suffix "[^"]*")'
tab=$'\t'

# The line for CMakeLists.txt, at the top, in a listing of a tree.
cmakelists_of() {
    grep "${tab}CMakeLists\.txt\$" <<<"$1" || true
}

beta_lines=$(git cat-file blob "$beta_sha:CMakeLists.txt" 2>/dev/null | grep -x "$suffix_line" || true)
if [ "$beta_lines" != "$beta_line" ]; then
    echo "::error::$scanned does not carry the suffix its tag names: its CMakeLists.txt should hold one set(app_version_suffix \"...\") line, reading $beta_line. A final cannot be compared with it. $remedy"
    echo "    Its CMakeLists.txt holds:"
    while IFS= read -r line; do
        echo "        $line"
    done <<<"${beta_lines:-no such line}"
    failed=1
else
    accepted_blob=$(git cat-file blob "$beta_sha:CMakeLists.txt" \
        | sed "s/^$suffix_line\$/$final_line/" | git hash-object --stdin)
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
            echo "    CMakeLists.txt is not $beta's with $beta_line changed to $final_line. It differs from $beta's so:"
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

# The scans. scan_passed <workflow file> <workflow name>
scan_passed() {
    local workflow=$1 name=$2 runs url status conclusion
    if ! runs=$(gh run list --repo "$repo" --workflow "$workflow" --event push \
        --branch "$beta" --commit "$beta_sha" \
        --json url,status,conclusion --jq '.[] | "\(.url) \(.status) \(.conclusion)"'); then
        echo "::error::Could not list the $name runs on $beta from GitHub"
        return 1
    fi
    if [ -z "$runs" ]; then
        echo "::error::$name has no run from the push of $beta on its commit, $beta_sha. $remedy"
        return 1
    fi
    while read -r url status conclusion; do
        if [ "$status" = completed ] && [ "$conclusion" = success ]; then
            echo "$name passed on $scanned: $url"
            return 0
        fi
    done <<<"$runs"
    echo "::error::$name has not passed on $scanned; its runs there are below. Wait for one still in progress, then run this check again. If it failed, fix what it found on master, tag a new beta and let it be scanned (RELEASE.md)."
    while read -r url status conclusion; do
        echo "    $status${conclusion:+ $conclusion} $url"
    done <<<"$runs"
    return 1
}

if ! scan_passed codeql.yml CodeQL; then failed=1; fi
if ! scan_passed sanitizers.yml Sanitizers; then failed=1; fi

if [ "$failed" -ne 0 ]; then
    exit 1
fi
echo "$tag: $beta with its suffix cleared, and CodeQL and Sanitizers passed on $beta"
