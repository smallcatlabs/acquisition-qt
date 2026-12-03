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
# - the final's tree is that tag's but for the one
#   set(app_version_suffix "...") line of CMakeLists.txt;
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

# The tree. No file but CMakeLists.txt differs from the pre-release's.
names=$(git diff --no-renames --name-only "$beta_sha" "$sha")
others=$(grep -vxF CMakeLists.txt <<<"$names" || true)
if [ -n "$others" ]; then
    count=$(grep -c '' <<<"$others")
    noun='files'
    if [ "$count" -eq 1 ]; then noun='file'; fi
    echo "::error::$final differs from $scanned in $count $noun besides CMakeLists.txt, so no scan has seen its tree. $remedy"
    sed -n '1,20s/^/    /p' <<<"$others"
    if [ "$count" -gt 20 ]; then
        echo "    ... and $((count - 20)) more"
    fi
    failed=1
fi

# In CMakeLists.txt, no line differs but the suffix line: one out, one in.
suffix_line='set\(app_version_suffix "[^"]*"\)'
diff=$(git diff --no-renames --no-ext-diff --no-color --unified=0 "$beta_sha" "$sha" -- CMakeLists.txt)
hunks=$(sed -n '/^@@/,$p' <<<"$diff")
lines=$(grep -c '^[-+]' <<<"$hunks" || true)
removed=$(grep -Ecx -- "-$suffix_line" <<<"$hunks" || true)
added=$(grep -Ecx -- "\+$suffix_line" <<<"$hunks" || true)
if [ "$lines" -ne 0 ] && { [ "$lines" -ne 2 ] || [ "$removed" -ne 1 ] || [ "$added" -ne 1 ]; }; then
    echo "::error::$final differs from $scanned in more of CMakeLists.txt than the one set(app_version_suffix \"...\") line, so no scan has seen its tree. $remedy"
    sed -n '1,40s/^/    /p' <<<"$hunks"
    failed=1
fi

if [ "$failed" -eq 0 ]; then
    if [ -z "$names" ]; then
        echo "$final has the tree of $scanned"
    else
        echo "$final differs from $scanned only in the app_version_suffix line of CMakeLists.txt"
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
