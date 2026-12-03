#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Tom Holz
#
# Tries check-final-is-scanned-beta.sh, and version.sh, whose rule for a
# release's tag the check asks, on repositories it builds in a temporary
# directory, each with tags of its own. The runs GitHub would list come from
# a gh of the test's own, put first on PATH. It answers `gh run list` from a
# file of runs and applies every filter it is given: the workflow, the event,
# the branch (for a run that a tag's push started, the tag's name), the
# commit and the limit. It lists the runs in the order a case wrote them,
# which need be no order of time or of number, and it fails on an argument it
# does not know. No case uses the network, and none shows what the real gh
# answers; that is seen by running the check against this repository's own
# tags.
#
# Prints a line for each case and fails if any case did. Runs on Linux; the
# Linux job of tests.yml runs it on every pull request.
#
# Usage: test-check-final-is-scanned-beta.sh

set -euo pipefail

scripts=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
check=$scripts/check-final-is-scanned-beta.sh
version_sh=$scripts/version.sh

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

# The repositories take nothing from the machine: no identity, signing
# setting or default of the user's, and no repository the environment names.
unset GIT_DIR GIT_WORK_TREE GIT_INDEX_FILE
export GIT_CONFIG_GLOBAL=/dev/null GIT_CONFIG_SYSTEM=/dev/null
export GIT_AUTHOR_NAME=test GIT_AUTHOR_EMAIL=test@example.invalid
export GIT_COMMITTER_NAME=test GIT_COMMITTER_EMAIL=test@example.invalid

# Nor do the cases take the ref and the step output of the run this test is
# part of, which version.sh reads when it is called as the workflows call it.
unset GITHUB_REF_TYPE GITHUB_REF_NAME GITHUB_OUTPUT

# The stand-in for gh. A line of $RUNS is one run:
# "<workflow> <event> <branch> <commit> <number> <created at> <status> <conclusion>".
# It answers only `gh run list`, and only for the repository the cases name.
# A filter it is given leaves out every run that does not match it; a filter
# it is not given leaves out none, and without --limit it lists 20, as gh
# does. For each run left, in the order of the file, it prints the fields
# --json names, in the order --json names them, with a space between: what
# the check's --jq makes of gh's answer. It stands in for no other --jq.
mkdir "$work/bin"
cat > "$work/bin/gh" <<'EOF'
#!/usr/bin/env bash
set -euo pipefail
refuse() {
    echo "the test's gh: $*" >&2
    exit 2
}
[ "${1:-} ${2:-}" = 'run list' ] || refuse "it answers only run list, not: $*"
shift 2
repo='' workflow='' event='' branch='' commit='' limit=20 fields='' jq=''
while [ $# -gt 0 ]; do
    [ $# -ge 2 ] || refuse "no value for $1"
    case $1 in
        --repo) repo=$2 ;;
        --workflow) workflow=$2 ;;
        --event) event=$2 ;;
        --branch) branch=$2 ;;
        --commit) commit=$2 ;;
        --limit) limit=$2 ;;
        --json) fields=$2 ;;
        --jq) jq=$2 ;;
        *) refuse "an argument it does not know: $1" ;;
    esac
    shift 2
done
[ "$repo" = example/acquisition ] || refuse "a repository it has no runs of: $repo"
answer='.[] | "'
for field in ${fields//,/ }; do
    case $field in
        number | createdAt | url | status | conclusion) ;;
        *) refuse "a field it does not know: $field" ;;
    esac
    answer+="\\(.$field) "
done
answer="${answer% }\""
[ "$jq" = "$answer" ] || refuse "a --jq it does not stand in for: $jq"
listed=0
while read -r run_workflow run_event run_branch run_commit number createdAt status conclusion; do
    [ -z "$workflow" ] || [ "$run_workflow" = "$workflow" ] || continue
    [ -z "$event" ] || [ "$run_event" = "$event" ] || continue
    [ -z "$branch" ] || [ "$run_branch" = "$branch" ] || continue
    [ -z "$commit" ] || [ "$run_commit" = "$commit" ] || continue
    [ "$listed" -lt "$limit" ] || break
    listed=$((listed + 1))
    url=https://github.invalid/$run_workflow/runs/$number
    line=''
    for field in ${fields//,/ }; do
        line+="${!field} "
    done
    echo "${line% }"
done < "$RUNS"
EOF
chmod +x "$work/bin/gh"

cases=0
failures=0

# Starts a repository: version 1.2.3-dev, on top of the release before it.
begin() {
    cases=$((cases + 1))
    repo=$work/repo$cases
    RUNS=$work/runs$cases
    : > "$RUNS"
    runs_made=0
    git init -q -b master "$repo"
    cat > "$repo/CMakeLists.txt" <<'EOF'
cmake_minimum_required(VERSION 3.28)
project(acquisition
    VERSION 1.2.2
    LANGUAGES CXX
)
set(app_version_suffix "-beta.1")
add_executable(acquisition main.cpp)
EOF
    echo 'int main() {}' > "$repo/main.cpp"
    commit 'set the version to 1.2.2-beta.1'
    tag v1.2.2-beta.1
    scanned v1.2.2-beta.1
    suffix ''
    tag v1.2.2
    sed -i 's/VERSION 1\.2\.2$/VERSION 1.2.3/' "$repo/CMakeLists.txt"
    suffix -dev
}

commit() {
    git -C "$repo" add -A
    git -C "$repo" commit -q -m "$1"
}

# Sets the suffix line and nothing else, as a version pull request does.
suffix() {
    sed -i "s/^set(app_version_suffix \".*\")\$/set(app_version_suffix \"$1\")/" "$repo/CMakeLists.txt"
    commit "set the suffix to \"$1\""
}

# A change to a file that is not CMakeLists.txt.
fix() {
    echo "// $1" >> "$repo/main.cpp"
    commit "$1"
}

tag() {
    git -C "$repo" tag -a -m "$1" "$1"
}

# record <workflow> <event> <branch> <commit> <number> <created at> <status>
# [conclusion]: one run, as it is written here.
record() {
    echo "$1 $2 $3 $(git -C "$repo" rev-parse "$4^{commit}") $5 $6 $7 ${8:-}" >> "$RUNS"
}

# run <workflow> <event> <branch> <commit> <status> [conclusion]: the next run
# of the case. Its number is one more than that of the run before it, and it
# is created a minute later.
run() {
    runs_made=$((runs_made + 1))
    record "$1" "$2" "$3" "$4" "$runs_made" \
        "$(printf '2026-01-01T%02d:%02d:00Z' $((10 + runs_made / 60)) $((runs_made % 60)))" \
        "$5" "${6:-}"
}

# Both scans passed on the tag, where it points now.
scanned() {
    run codeql.yml push "$1" "$1" completed success
    run sanitizers.yml push "$1" "$1" completed success
}

# Runs the check in the repository and leaves what it printed in $out. Ends
# with the check's status, or with 3 when the check asked the test's gh for
# something it does not answer.
run_check() {
    local status=0
    out=$(cd "$repo" && PATH="$work/bin:$PATH" RUNS="$RUNS" "$check" example/acquisition "$@" 2>&1) || status=$?
    if grep -q "^the test's gh: " <<<"$out"; then
        return 3
    fi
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

# accepts <case> <tag> [commit]
accepts() {
    local name=$1 status=0
    shift
    run_check "$@" || status=$?
    case $status in
        0) echo "ok: $name" ;;
        3) failed "$name" "The check asked the test's gh for something it does not answer." ;;
        *) failed "$name" "The check refused $*." ;;
    esac
}

# accepts_as <case> <pre-release tag> <tag> [commit]: the check accepts the
# tag and says that pre-release is what makes it a final.
accepts_as() {
    local name=$1 pre=$2 status=0
    shift 2
    run_check "$@" || status=$?
    if [ "$status" -eq 3 ]; then
        failed "$name" "The check asked the test's gh for something it does not answer."
    elif [ "$status" -ne 0 ]; then
        failed "$name" "The check refused $*."
    elif ! grep -qxF -- "$1: $pre with its suffix cleared, and CodeQL and Sanitizers passed on $pre" <<<"$out"; then
        failed "$name" "The check accepted $* without saying it is $pre with its suffix cleared."
    else
        echo "ok: $name"
    fi
}

# refuses <case> <text the refusal must contain> <tag> [commit]
refuses() {
    local name=$1 reason=$2 status=0
    shift 2
    run_check "$@" || status=$?
    if [ "$status" -eq 0 ]; then
        failed "$name" "The check accepted $*."
    elif [ "$status" -eq 3 ]; then
        failed "$name" "The check asked the test's gh for something it does not answer."
    elif ! grep -qF -- "$reason" <<<"$out"; then
        failed "$name" "The check refused $* without saying \"$reason\"."
    else
        echo "ok: $name"
    fi
}

# says <case> <status> <output> <command>...: the command, run in the
# repository, ends with that status having printed exactly that output.
says() {
    local name=$1 status=$2 want=$3 got=0
    shift 3
    out=$(cd "$repo" && "$@" 2>&1) || got=$?
    if [ "$got" -eq "$status" ] && [ "$out" = "$want" ]; then
        echo "ok: $name"
    else
        failed "$name" "It should end with status $status and ended with $got; it should print \"${want//$'\n'/\\n}\"."
    fi
}

# version.sh as the workflows call it: the checkout's CMakeLists.txt, and the
# ref and the step's output file from the environment.
begin
suffix -beta.1
says 'version.sh on a branch prints the version and whether it is a pre-release' \
    0 $'version=1.2.3-beta.1\nprerelease=true' \
    env GITHUB_REF_TYPE=branch GITHUB_REF_NAME=master GITHUB_OUTPUT="$work/output" "$version_sh"
says 'version.sh writes the same two lines to the step output' \
    0 $'version=1.2.3-beta.1\nprerelease=true' cat "$work/output"
says 'version.sh on the tag of the version prints the same' \
    0 $'version=1.2.3-beta.1\nprerelease=true' \
    env GITHUB_REF_TYPE=tag GITHUB_REF_NAME=v1.2.3-beta.1 "$version_sh"
says 'version.sh on a tag that is not the version refuses it' \
    1 '::error::Tag v1.2.4-beta.1 does not match the version in CMakeLists.txt (1.2.3-beta.1)' \
    env GITHUB_REF_TYPE=tag GITHUB_REF_NAME=v1.2.4-beta.1 "$version_sh"
suffix -dev
says 'version.sh off a tag prints a development version' \
    0 $'version=1.2.3-dev\nprerelease=true' "$version_sh"
says 'version.sh on the tag of a development version refuses it' \
    1 '::error::1.2.3-dev is a development version; tag a -beta.N or final version (RELEASE.md)' \
    env GITHUB_REF_TYPE=tag GITHUB_REF_NAME=v1.2.3-dev "$version_sh"
suffix ''
says 'version.sh on the tag of a final prints that it is no pre-release' \
    0 $'version=1.2.3\nprerelease=false' \
    env GITHUB_REF_TYPE=tag GITHUB_REF_NAME=v1.2.3 "$version_sh"

# version.sh as the check asks it: for a tag and a file it names, or for a
# tag's name alone, whatever the environment says and with no step output.
: > "$work/output"
says 'version.sh --for-tag answers for the tag and the file it is given' \
    0 $'version=1.2.3\nprerelease=false' \
    env GITHUB_REF_TYPE=tag GITHUB_REF_NAME=v9.9.9 GITHUB_OUTPUT="$work/output" \
    "$version_sh" --for-tag v1.2.3 "$repo/CMakeLists.txt"
says 'version.sh --for-tag writes no step output' 0 '' cat "$work/output"
says 'version.sh --for-tag refuses a tag that is not the version of the file' \
    1 '::error::Tag v1.2.4 does not match the version in CMakeLists.txt (1.2.3)' \
    "$version_sh" --for-tag v1.2.4 "$repo/CMakeLists.txt"
says 'version.sh --tag-name gives the version a pre-release tag names' \
    0 $'version=1.2.3-beta.1\nprerelease=true' "$version_sh" --tag-name v1.2.3-beta.1
says 'version.sh --tag-name gives the version a final tag names' \
    0 $'version=1.2.3\nprerelease=false' "$version_sh" --tag-name v1.2.3
says 'version.sh --tag-name refuses a development tag' \
    1 '::error::1.2.3-dev is a development version; tag a -beta.N or final version (RELEASE.md)' \
    "$version_sh" --tag-name v1.2.3-dev
says 'version.sh --tag-name refuses a tag that names no version' \
    1 '::error::Tag nightly names no version: it is not v<x.y.z> with an optional suffix' \
    "$version_sh" --tag-name nightly

begin
suffix -beta.1
tag v1.2.3-beta.1
accepts 'a pre-release tag is not checked' v1.2.3-beta.1

begin
tag v1.2.3-dev
refuses 'a development tag is refused, not passed as a pre-release' \
    'is a development version' v1.2.3-dev

begin
suffix -beta.1
tag v1.2.3-beta.1
scanned v1.2.3-beta.1
suffix ''
accepts 'a commit that only clears the suffix of a scanned beta would make a final' v1.2.3 HEAD
tag v1.2.3
accepts 'a final that only clears the suffix of its scanned beta is released' v1.2.3

begin
suffix -beta.1
tag v1.2.3-beta.1
scanned v1.2.3-beta.1
fix 'a fix after the beta'
suffix ''
tag v1.2.3
refuses 'a final with another file changed since its beta is refused' main.cpp v1.2.3

begin
suffix -beta.1
tag v1.2.3-beta.1
scanned v1.2.3-beta.1
echo 'option(ACQ_EXTRA "A second line changed" ON)' >> "$repo/CMakeLists.txt"
suffix ''
tag v1.2.3
refuses 'a final with a second line of CMakeLists.txt changed since its beta is refused' ACQ_EXTRA v1.2.3

begin
suffix -beta.1
tag v1.2.3-beta.1
scanned v1.2.3-beta.1
refuses 'the commit of the beta itself, its suffix not cleared, is refused as a final' \
    'its suffix is not cleared' v1.2.3 v1.2.3-beta.1

begin
suffix -beta.1
tag v1.2.3-beta.1
scanned v1.2.3-beta.1
suffix -beta.2
refuses 'a commit that sets another suffix and does not clear it is refused as a final' \
    '+set(app_version_suffix "-beta.2")' v1.2.3 HEAD

begin
suffix -beta.1
tag v1.2.3-beta.1
scanned v1.2.3-beta.1
chmod +x "$repo/CMakeLists.txt"
suffix ''
tag v1.2.3
refuses 'a final that clears the suffix and makes CMakeLists.txt executable is refused' \
    'new mode 100755' v1.2.3

# The tag names -beta.2; the tree it is on reads -beta.1.
begin
suffix -beta.1
tag v1.2.3-beta.2
scanned v1.2.3-beta.2
suffix ''
tag v1.2.3
refuses 'a final whose beta does not carry the suffix its tag names is refused' \
    'does not match the version in CMakeLists.txt (1.2.3-beta.1)' v1.2.3

# The tag says 1.2.3; the tree it was pushed on says 1.2.2.
begin
sed -i 's/VERSION 1\.2\.3$/VERSION 1.2.2/' "$repo/CMakeLists.txt"
suffix -beta.1
tag v1.2.3-beta.1
scanned v1.2.3-beta.1
suffix ''
refuses 'a final whose beta is on a tree of another version is refused' \
    'does not match the version in CMakeLists.txt (1.2.2-beta.1)' v1.2.3 HEAD

# version.sh takes v1.2.34-beta.1 for a tree of version 1.2.3 whose suffix is
# 4-beta.1. With the suffix cleared that tree is 1.2.3, not 1.2.34.
begin
suffix 4-beta.1
tag v1.2.34-beta.1
scanned v1.2.34-beta.1
suffix ''
refuses 'a final that is not the version of its beta with the suffix cleared is refused' \
    'does not match the version in CMakeLists.txt (1.2.3)' v1.2.34 HEAD

# The release before has a beta, v1.2.2-beta.1; it is not this version's.
begin
suffix ''
tag v1.2.3
refuses 'a final with no pre-release tag of its version is refused' 'no pre-release tag' v1.2.3

# The final's own tag is scanned like any v tag. That does not make it the
# pre-release it has to be.
begin
suffix ''
tag v1.2.3
scanned v1.2.3
refuses 'a final is not its own pre-release, though its own scans passed' 'no pre-release tag' v1.2.3

# A development tag is scanned like any v tag, and is no pre-release.
begin
tag v1.2.3-dev
scanned v1.2.3-dev
suffix ''
tag v1.2.3
refuses 'a final with a scanned development tag and no beta is refused' 'no pre-release tag' v1.2.3

begin
tag v1.2.3-dev
scanned v1.2.3-dev
fix 'the train'
suffix -beta.1
tag v1.2.3-beta.1
scanned v1.2.3-beta.1
suffix ''
tag v1.2.3
accepts_as 'a development tag beside the scanned beta does not disturb a final' v1.2.3-beta.1 v1.2.3

# version.sh takes a suffix that does not begin with a hyphen.
begin
suffix rc1
tag v1.2.3rc1
scanned v1.2.3rc1
suffix ''
tag v1.2.3
accepts_as 'a final whose pre-release has no hyphen in its suffix is released' v1.2.3rc1 v1.2.3

# v1.2.30-beta.1 begins as v1.2.3 does, and is a pre-release of another
# version.
begin
suffix -beta.1
tag v1.2.3-beta.1
scanned v1.2.3-beta.1
sed -i 's/VERSION 1\.2\.3$/VERSION 1.2.30/' "$repo/CMakeLists.txt"
commit 'set the version to 1.2.30-beta.1'
tag v1.2.30-beta.1
scanned v1.2.30-beta.1
sed -i 's/VERSION 1\.2\.30$/VERSION 1.2.3/' "$repo/CMakeLists.txt"
suffix ''
tag v1.2.3
accepts_as 'a pre-release of another version whose name begins the same does not disturb a final' \
    v1.2.3-beta.1 v1.2.3

begin
sed -i 's/VERSION 1\.2\.3$/VERSION 1.2.30/' "$repo/CMakeLists.txt"
suffix -beta.1
tag v1.2.30-beta.1
scanned v1.2.30-beta.1
sed -i 's/VERSION 1\.2\.30$/VERSION 1.2.3/' "$repo/CMakeLists.txt"
suffix ''
tag v1.2.3
refuses 'a pre-release of another version whose name begins the same is no pre-release of a final' \
    'no pre-release tag' v1.2.3

# Two betas with a fix between them. The final is the second with its suffix
# cleared; the first was never scanned.
begin
suffix -beta.9
tag v1.2.3-beta.9
fix 'a fix found while the beta soaked'
suffix -beta.10
tag v1.2.3-beta.10
scanned v1.2.3-beta.10
suffix ''
tag v1.2.3
accepts_as 'a final is the one of its betas whose tree it is' v1.2.3-beta.10 v1.2.3

# The second beta carried a change that failed CodeQL and was taken back: the
# final is the first beta with its suffix cleared.
begin
suffix -beta.1
tag v1.2.3-beta.1
scanned v1.2.3-beta.1
fix 'a change that is taken back'
suffix -beta.2
tag v1.2.3-beta.2
run codeql.yml push v1.2.3-beta.2 v1.2.3-beta.2 completed failure
run sanitizers.yml push v1.2.3-beta.2 v1.2.3-beta.2 completed success
git -C "$repo" checkout -q v1.2.3-beta.1 -- main.cpp
suffix ''
tag v1.2.3
accepts_as 'a final that is an earlier scanned beta again is released, though a later beta differs' \
    v1.2.3-beta.1 v1.2.3

# The second beta changed nothing but the suffix, and was never scanned.
begin
suffix -beta.1
tag v1.2.3-beta.1
scanned v1.2.3-beta.1
suffix -beta.2
tag v1.2.3-beta.2
suffix ''
tag v1.2.3
accepts_as 'a final is released by the scanned one of two betas that differ only in the suffix' \
    v1.2.3-beta.1 v1.2.3

# Neither of the two was scanned clean.
begin
suffix -beta.1
tag v1.2.3-beta.1
run codeql.yml push v1.2.3-beta.1 v1.2.3-beta.1 completed failure
run sanitizers.yml push v1.2.3-beta.1 v1.2.3-beta.1 completed success
suffix -beta.2
tag v1.2.3-beta.2
suffix ''
tag v1.2.3
refuses 'a final is refused when neither of two betas with its tree passed: the first failed a scan' \
    'CodeQL has not passed on v1.2.3-beta.1' v1.2.3
refuses 'a final is refused when neither of two betas with its tree passed: the second has no scan' \
    'CodeQL has no run from the push of v1.2.3-beta.2' v1.2.3

# The fix after the scanned beta rode in a beta that was never scanned.
begin
suffix -beta.1
tag v1.2.3-beta.1
scanned v1.2.3-beta.1
fix 'a fix after the scanned beta'
suffix -beta.2
tag v1.2.3-beta.2
suffix ''
tag v1.2.3
refuses 'a final whose beta was not scanned is refused, though an earlier beta with another tree was' \
    'no run from the push of v1.2.3-beta.2' v1.2.3
refuses 'a refusal says of each pre-release what it fails first' \
    ' is not its tree with the suffix cleared: 1 path differs' v1.2.3

# Two scanned betas, and a change after the second. The second is the nearer:
# one path differs from it, and two from the first.
begin
suffix -beta.1
tag v1.2.3-beta.1
scanned v1.2.3-beta.1
fix 'a fix found while the beta soaked'
suffix -beta.2
tag v1.2.3-beta.2
scanned v1.2.3-beta.2
echo 'int other() { return 0; }' > "$repo/other.cpp"
suffix ''
tag v1.2.3
refuses 'a refusal shows what differs from the pre-release with the fewest paths that differ' \
    'What differs from v1.2.3-beta.2' v1.2.3
refuses 'a refusal counts the paths that differ from every pre-release' \
    ' is not its tree with the suffix cleared: 2 paths differ' v1.2.3

begin
suffix -beta.1
tag v1.2.3-beta.1
run codeql.yml push v1.2.3-beta.1 v1.2.3-beta.1 completed success
run sanitizers.yml push v1.2.3-beta.1 v1.2.3-beta.1 completed failure
suffix ''
tag v1.2.3
refuses 'a final whose beta failed a scan is refused' 'Sanitizers has not passed' v1.2.3

# The tag was pushed a second time on the same commit, and CodeQL failed that
# time. The runs are listed oldest first.
begin
suffix -beta.1
tag v1.2.3-beta.1
scanned v1.2.3-beta.1
run codeql.yml push v1.2.3-beta.1 v1.2.3-beta.1 completed failure
suffix ''
tag v1.2.3
refuses 'a final whose beta failed its last scan is refused, though an earlier one passed' \
    'CodeQL has not passed' v1.2.3

# Sanitizers failed on the first push of the tag and passed on the second.
# The runs are listed last first.
begin
suffix -beta.1
tag v1.2.3-beta.1
run codeql.yml push v1.2.3-beta.1 v1.2.3-beta.1 completed success
record sanitizers.yml push v1.2.3-beta.1 v1.2.3-beta.1 5 2026-01-01T11:00:00Z completed success
record sanitizers.yml push v1.2.3-beta.1 v1.2.3-beta.1 4 2026-01-01T10:30:00Z completed failure
suffix ''
tag v1.2.3
accepts 'a final whose beta passed its last scan is released, though an earlier one failed' v1.2.3

# CodeQL ran twice on the tag within one second: run 9 passed, and run 10
# failed.
begin
suffix -beta.1
tag v1.2.3-beta.1
run sanitizers.yml push v1.2.3-beta.1 v1.2.3-beta.1 completed success
record codeql.yml push v1.2.3-beta.1 v1.2.3-beta.1 9 2026-01-01T12:00:00Z completed success
record codeql.yml push v1.2.3-beta.1 v1.2.3-beta.1 10 2026-01-01T12:00:00Z completed failure
suffix ''
tag v1.2.3
refuses 'a final whose beta failed its last scan is refused, though one passed in the same second' \
    'CodeQL has not passed' v1.2.3

# The five cases below each have a run that one filter of the check leaves
# out, and that would pass the beta if it were let in.

# CodeQL failed on the push of the tag. Someone then started it by hand on
# the tag, and that run passed.
begin
suffix -beta.1
tag v1.2.3-beta.1
run codeql.yml push v1.2.3-beta.1 v1.2.3-beta.1 completed failure
run sanitizers.yml push v1.2.3-beta.1 v1.2.3-beta.1 completed success
run codeql.yml workflow_dispatch v1.2.3-beta.1 v1.2.3-beta.1 completed success
suffix ''
tag v1.2.3
refuses 'a final whose beta failed a scan is refused, though a run started by hand passed after it' \
    'CodeQL has not passed' v1.2.3

# Only CodeQL ran on the tag.
begin
suffix -beta.1
tag v1.2.3-beta.1
run codeql.yml push v1.2.3-beta.1 v1.2.3-beta.1 completed success
suffix ''
tag v1.2.3
refuses 'a final whose beta passed one scan and never ran the other is refused' \
    'Sanitizers has no run from the push of v1.2.3-beta.1' v1.2.3

# Both scans passed on the commit of the tag, for the push of another tag.
begin
suffix -beta.1
tag v1.2.3-beta.1
run codeql.yml push nightly v1.2.3-beta.1 completed success
run sanitizers.yml push nightly v1.2.3-beta.1 completed success
suffix ''
tag v1.2.3
refuses 'a final whose beta was scanned only as another tag is refused' \
    'no run from the push of v1.2.3-beta.1' v1.2.3

# The tag was pushed once, scanned, then made again on a later commit.
begin
suffix -beta.1
run codeql.yml push v1.2.3-beta.1 HEAD completed success
run sanitizers.yml push v1.2.3-beta.1 HEAD completed success
fix 'a fix after the first push of the tag'
tag v1.2.3-beta.1
suffix ''
tag v1.2.3
refuses 'a final whose beta tag was scanned only on another commit is refused' \
    'no run from the push of v1.2.3-beta.1' v1.2.3

# The tag was pushed thirty times, and CodeQL failed the last time. The
# failed run is written last, past the 20 that gh lists when it is given no
# limit.
begin
suffix -beta.1
tag v1.2.3-beta.1
run sanitizers.yml push v1.2.3-beta.1 v1.2.3-beta.1 completed success
for _ in {1..29}; do
    run codeql.yml push v1.2.3-beta.1 v1.2.3-beta.1 completed success
done
run codeql.yml push v1.2.3-beta.1 v1.2.3-beta.1 completed failure
suffix ''
tag v1.2.3
refuses 'a final whose beta failed the last of thirty scans is refused' 'CodeQL has not passed' v1.2.3

# The tag was pushed a hundred and one times, and CodeQL failed the last
# time. The check asks GitHub for a hundred runs, and the failed one is not
# among the hundred it is given.
begin
suffix -beta.1
tag v1.2.3-beta.1
run sanitizers.yml push v1.2.3-beta.1 v1.2.3-beta.1 completed success
for _ in {1..100}; do
    run codeql.yml push v1.2.3-beta.1 v1.2.3-beta.1 completed success
done
run codeql.yml push v1.2.3-beta.1 v1.2.3-beta.1 completed failure
suffix ''
tag v1.2.3
refuses 'a final whose beta has as many scans as GitHub was asked for is refused' \
    'as many as GitHub was asked for' v1.2.3

if [ "$failures" -ne 0 ]; then
    echo "::error::check-final-is-scanned-beta.sh: $failures of its test cases failed"
    exit 1
fi
echo "check-final-is-scanned-beta.sh: all its test cases passed"
