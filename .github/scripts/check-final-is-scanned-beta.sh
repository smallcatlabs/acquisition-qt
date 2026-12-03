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
# workflow. This script has no rule of its own for it, and reads no version
# and no suffix out of a tag's name. It asks version.sh about the tag it is
# given and the tree that tag is on, or would be on:
#
# - not a release's tag for that tree: the check fails;
# - a pre-release: it passes unchecked, being what gets scanned;
# - a final: it passes when some other tag, the pre-release, meets all four
#   of these. Every tag whose name begins with the final's is asked; no other
#   tag can meet 1 and 2, as is said where they are listed.
#
# 1. version.sh says that tag is a release's tag for the tree it is on. A
#    development tag (v<version>-dev) is scanned like any v tag and is no
#    release's tag.
# 2. version.sh says the final tag is a release's tag for that tree with one
#    change made to it: the set(app_version_suffix "...") line of its
#    CMakeLists.txt reads set(app_version_suffix "") instead. This is what
#    makes the tag a pre-release of this final, and not of another version.
# 3. The final's tree equals that changed tree. Every path is compared, with
#    its mode and content. A final that keeps the suffix, sets another, or
#    changes anything else is not that tree.
# 4. For CodeQL (codeql.yml) and for Sanitizers (sanitizers.yml), the last
#    run that the push of the tag started on the commit the tag points to is
#    completed and successful. The last is the run with the highest run
#    number; an earlier run that passed does not make up for a later one
#    that did not. A run started by hand or by a schedule is not one the
#    push started. A tag pushed a second time, on another commit, has runs
#    for both commits under its name; only those on its commit count. A
#    hundred such runs or more are as many as GitHub is asked for: there may
#    be others, the last cannot be told, and the tag does not meet 4.
#
# Which tag it is does not matter, nor how many there are: it need not be the
# version's newest pre-release, and nothing puts the tags in an order. What
# was scanned is what ships. Two pre-releases whose trees differ only in the
# suffix both meet 1 to 3, and one of them that meets 4 is enough. Every tag
# that meets all four is named.
#
# For a tag that meets 3, 2 says nothing new: version.sh has answered for the
# final's own tree, which is that changed tree byte for byte. It is asked so
# that a tag of another version whose name begins the same is called that,
# and is not compared with the final.
#
# When no tag meets all four it says, of every tag asked, the first of the
# four it fails. It then shows the scans of each tag that meets 1 to 3, or,
# when none does, what differs from the tags that meet 1 and 2 with the
# fewest paths that differ, and their scans. That choice is for the reader
# and decides nothing.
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

if ! sha=$(git rev-parse --verify --quiet "$commit^{commit}"); then
    echo "::error::Could not find $commit in this repository"
    exit 1
fi
final="$tag (${sha:0:8})"
first="A final is a pre-release that CodeQL and the sanitizers passed, with its suffix cleared: tag a beta and let it be scanned first (RELEASE.md)."
remedy="Tag a new beta and let it be scanned (RELEASE.md)."

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

# write_cmakelists <commit> <directory>: the commit's CMakeLists.txt, as
# <directory>/CMakeLists.txt, for version.sh to read. A commit that has none
# leaves an empty file, which version.sh refuses.
write_cmakelists() {
    mkdir -p "$2"
    git cat-file blob "$1:CMakeLists.txt" > "$2/CMakeLists.txt" 2>/dev/null || true
}

# What the tag is: version.sh answers for it and the tree it is on. A tag
# version.sh refuses is no final that could pass, and what follows for it is
# printed for the reader.
write_cmakelists "$sha" "$work/asked"
is_final=true
if said=$("$version_sh" --for-tag "$tag" "$work/asked/CMakeLists.txt"); then
    if grep -qx 'prerelease=true' <<<"$said"; then
        echo "$tag is a pre-release: nothing to check"
        exit 0
    fi
else
    echo "::error::$final is not a release's tag for its tree: ${said#::error::}"
    is_final=false
fi

# The tags that could be the pre-release. version.sh takes a tag for a tree
# only when the tag is v<version><suffix> of that tree, and takes the final
# for the same tree with its suffix cleared only when the final is
# v<version>. So the pre-release's name is the final's name with the suffix
# after it: it begins with the final's name and goes on, and that it goes on
# is what makes it a pre-release and not the final's own tag. The names are
# compared as they are spelled, and nothing is asked of what comes after. A
# tag of another version that begins the same (v1.2.30-beta.1, for v1.2.3)
# is among them, and fails 2.
tags=()
while IFS= read -r name; do
    if [[ $name == "$tag"?* ]]; then
        tags+=("$name")
    fi
done < <(git tag --list)

if [ "${#tags[@]}" -eq 0 ]; then
    if [ "$is_final" = true ]; then
        echo "::error::$tag has no pre-release tag: no other tag's name begins with $tag. $first"
    fi
    exit 1
fi

tab=$'\t'
tree=$(git ls-tree -r --full-tree "$sha")

# The line for CMakeLists.txt, at the top, in a listing of a tree.
cmakelists_line() {
    grep "${tab}CMakeLists\.txt\$" <<<"$1" || true
}

# 1 to 3, for every tag. Of each: where it points, the first of the four it
# fails, whether it meets 1 and 2 (it is a pre-release of this final),
# whether it meets 3 as well (the final is its tree with the suffix cleared),
# and, when it does not, how many paths differ and whether CMakeLists.txt is
# one of them.
shas=() at=() fails=() of_final=() is_tree=() differing=() cmakelists_differs=()
for i in "${!tags[@]}"; do
    pre=${tags[i]}
    shas[i]='' at[i]=$pre fails[i]='' of_final[i]=false is_tree[i]=false
    differing[i]=0 cmakelists_differs[i]=false
    if ! pre_sha=$(git rev-parse --verify --quiet "$pre^{commit}"); then
        fails[i]="it does not point to a commit"
        continue
    fi
    shas[i]=$pre_sha
    at[i]="$pre (${pre_sha:0:8})"

    write_cmakelists "$pre_sha" "$work/$i/pre-release"
    if ! said=$("$version_sh" --for-tag "$pre" "$work/$i/pre-release/CMakeLists.txt"); then
        fails[i]="it is not a release's tag for the tree it is on: ${said#::error::}"
        continue
    fi

    mkdir "$work/$i/final"
    sed 's/^set(app_version_suffix "[^"]*")$/set(app_version_suffix "")/' \
        "$work/$i/pre-release/CMakeLists.txt" > "$work/$i/final/CMakeLists.txt"
    if ! said=$("$version_sh" --for-tag "$tag" "$work/$i/final/CMakeLists.txt"); then
        fails[i]="its tree is of another version: ${said#::error::}"
        continue
    fi
    of_final[i]=true

    # The one tree that is accepted, written out as every path with its mode
    # and content: the tag's, with the CMakeLists.txt version.sh was just
    # asked about in place of its own. The final's tree is the same list or
    # it is not this tag's. The count of paths is for the reader.
    cleared_blob=$(git hash-object --no-filters "$work/$i/final/CMakeLists.txt")
    cleared=$(git ls-tree -r --full-tree "$pre_sha" \
        | sed "s/^\([0-7]* blob\) [0-9a-f]*\(${tab}CMakeLists\.txt\)\$/\1 $cleared_blob\2/")
    if [ "$tree" = "$cleared" ]; then
        is_tree[i]=true
        continue
    fi
    others=$(git diff --no-renames --name-only "$pre_sha" "$sha" | grep -vxF CMakeLists.txt || true)
    count=0
    if [ -n "$others" ]; then
        count=$(grep -c '' <<<"$others")
    fi
    if [ "$(cmakelists_line "$tree")" != "$(cmakelists_line "$cleared")" ]; then
        cmakelists_differs[i]=true
        count=$((count + 1))
    fi
    differing[i]=$count
    noun='paths differ'
    if [ "$count" -eq 1 ]; then noun='path differs'; fi
    fails[i]="$final is not its tree with the suffix cleared: $count $noun"
done

# 4, the scans. One state of a workflow is accepted: the last of its runs that
# the push of the tag started on the tag's commit is completed and
# successful. The last is the run with the highest run number. GitHub numbers
# the runs of one workflow in the order it creates them, gives no two of them
# the same number, and keeps a run's number when the run is run again, so the
# numbers are compared here, as numbers, and the order of the list decides
# nothing. A list as long as GitHub was asked for may not be all the runs
# there are, and then it does not say which is the last.
limit=100
# scan <workflow file> <workflow name> <index of the tag>: whether the scan
# passed on the tag. Leaves what to print of it in $said, and when it did not
# pass, the failure in a few words in $brief.
scan() {
    local workflow=$1 name=$2 pre=${tags[$3]} pre_sha=${shas[$3]} on=${at[$3]}
    local runs count number created url status conclusion judged
    if ! runs=$(gh run list --repo "$repo" --workflow "$workflow" --event push \
        --branch "$pre" --commit "$pre_sha" --limit "$limit" \
        --json number,createdAt,url,status,conclusion \
        --jq '.[] | "\(.number) \(.createdAt) \(.url) \(.status) \(.conclusion)"'); then
        brief="the $name runs on it could not be listed"
        said="Could not list the $name runs on $pre from GitHub"
        return 1
    fi
    if [ -z "$runs" ]; then
        brief="$name has no run from its push on its commit"
        said="$name has no run from the push of $pre on its commit, $pre_sha. $remedy"
        return 1
    fi
    count=$(grep -c '' <<<"$runs")
    if [ "$count" -ge "$limit" ]; then
        brief="$name has as many runs on it as GitHub was asked for"
        said="$name has $count runs from the push of $pre on its commit, as many as GitHub was asked for, so there may be more and the last cannot be told. $remedy"
        return 1
    fi
    runs=$(LC_ALL=C sort -k1,1nr <<<"$runs")
    read -r number created url status conclusion <<<"$runs"
    judged="$url, run $number, created $created"
    if [ "$count" -gt 1 ]; then
        judged+=", the last of its $count runs there"
    fi
    if [ "$status" = completed ] && [ "$conclusion" = success ]; then
        said="$name passed on $on: $judged"
        return 0
    fi
    brief="$name has not passed on it"
    said="$name has not passed on $on: its last run there is $status${conclusion:+, $conclusion} ($judged). If it is still in progress, wait for it and run this check again. If it failed, fix what it found on master, tag a new beta and let it be scanned (RELEASE.md)."
    if [ "$count" -gt 1 ]; then
        said+=$'\n'"    Its runs there, last first:"
        while read -r number created url status conclusion; do
            said+=$'\n'"        run $number, created $created: $status${conclusion:+ $conclusion} $url"
        done <<<"$runs"
    fi
    return 1
}

# scans <index of the tag>: both scans of the tag. Leaves what to print of
# each in $codeql and $sanitizers, with ::error:: before one that did not
# pass, and the first failure in a few words in $brief.
scans() {
    local passed=0 first=''
    if scan codeql.yml CodeQL "$1"; then
        codeql=$said
    else
        codeql="::error::$said" first=$brief passed=1
    fi
    if scan sanitizers.yml Sanitizers "$1"; then
        sanitizers=$said
    else
        sanitizers="::error::$said" first=${first:-$brief} passed=1
    fi
    brief=$first
    return "$passed"
}

# Every tag that meets 1 to 3 is asked for its scans, so that none is chosen.
released=()
shown=()
for i in "${!tags[@]}"; do
    if [ "${is_tree[i]}" = false ]; then
        continue
    fi
    if scans "$i"; then
        released+=("$i")
    else
        fails[i]=$brief
    fi
    shown[i]="$codeql"$'\n'"$sanitizers"
done

if [ "$is_final" = true ] && [ "${#released[@]}" -gt 0 ]; then
    for i in "${released[@]}"; do
        echo "$final is ${at[i]} with its suffix cleared and nothing else changed"
        echo "${shown[i]}"
        echo "$tag: ${tags[i]} with its suffix cleared, and CodeQL and Sanitizers passed on ${tags[i]}"
    done
    exit 0
fi

# Refused. Everything below is for the reader.
some_of_final=false some_tree=false
for i in "${!tags[@]}"; do
    if [ "${of_final[i]}" = true ]; then some_of_final=true; fi
    if [ "${is_tree[i]}" = true ]; then some_tree=true; fi
done

if [ "$some_of_final" = true ]; then
    echo "::error::$final is not a pre-release that CodeQL and the sanitizers passed, with its suffix cleared and nothing else changed. A final clears the suffix of a scanned pre-release, and any other change needs a new beta, tagged and scanned (RELEASE.md)."
elif [ "$is_final" = true ]; then
    echo "::error::$tag has no pre-release tag: none of the tags below is a pre-release of it. $first"
fi
echo "    The other tags whose names begin with $tag, and what each fails first:"
for i in "${!tags[@]}"; do
    echo "        ${at[i]}: ${fails[i]}"
done

# indented <text>: its lines, eight columns in.
indented() {
    while IFS= read -r line; do
        echo "        $line"
    done <<<"$1"
}

if [ "$some_tree" = true ]; then
    for i in "${!tags[@]}"; do
        if [ "${is_tree[i]}" = true ]; then
            echo "${shown[i]}"
        fi
    done
    exit 1
fi
if [ "$some_of_final" = false ]; then
    exit 1
fi

fewest=''
for i in "${!tags[@]}"; do
    if [ "${of_final[i]}" = true ] && { [ -z "$fewest" ] || [ "${differing[i]}" -lt "$fewest" ]; }; then
        fewest=${differing[i]}
    fi
done
for i in "${!tags[@]}"; do
    if [ "${of_final[i]}" = false ] || [ "${differing[i]}" -ne "$fewest" ]; then
        continue
    fi
    pre=${tags[i]}
    pre_sha=${shas[i]}
    echo "    What differs from ${at[i]}, a pre-release of $tag with the fewest paths that differ:"
    others=$(git diff --no-renames --name-only "$pre_sha" "$sha" | grep -vxF CMakeLists.txt || true)
    if [ -n "$others" ]; then
        count=$(grep -c '' <<<"$others")
        echo "        Files besides CMakeLists.txt that differ: $count"
        sed -n '1,20s/^/            /p' <<<"$others"
        if [ "$count" -gt 20 ]; then
            echo "            ... and $((count - 20)) more"
        fi
    fi
    if [ "${cmakelists_differs[i]}" = true ]; then
        echo "        CMakeLists.txt is not $pre's with its suffix line reading set(app_version_suffix \"\"). It differs from $pre's so:"
        diff=$(git diff --no-renames --no-ext-diff --no-color --unified=0 "$pre_sha" "$sha" -- ':(top)CMakeLists.txt')
        if [ -z "$diff" ]; then
            echo "            in nothing: its suffix is not cleared"
        else
            sed -n '1,40s/^/            /p' <<<"$diff"
        fi
    fi
    scans "$i" || true
    indented "${codeql#::error::}"
    indented "${sanitizers#::error::}"
done
exit 1
