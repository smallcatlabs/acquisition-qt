#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Tom Holz
#
# Tries check-final-is-scanned-beta.sh on repositories it builds in a
# temporary directory, each with tags of its own. The runs GitHub would list
# come from a gh of the test's own, put first on PATH: it answers
# `gh run list` from a file, for the workflow, tag and commit it is asked
# about, in the order a case wrote them. No case uses the network, and none
# shows what the real gh answers; that is seen by running the check against
# this repository's own tags.
#
# Prints a line for each case and fails if any case did. Runs on Linux; the
# Linux job of tests.yml runs it on every pull request.
#
# Usage: test-check-final-is-scanned-beta.sh

set -euo pipefail

check=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/check-final-is-scanned-beta.sh

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

# The repositories take nothing from the machine: no identity, signing
# setting or default of the user's, and no repository the environment names.
unset GIT_DIR GIT_WORK_TREE GIT_INDEX_FILE
export GIT_CONFIG_GLOBAL=/dev/null GIT_CONFIG_SYSTEM=/dev/null
export GIT_AUTHOR_NAME=test GIT_AUTHOR_EMAIL=test@example.invalid
export GIT_COMMITTER_NAME=test GIT_COMMITTER_EMAIL=test@example.invalid

# The stand-in for gh. A line of $RUNS is one run that a tag's push started:
# "<workflow> <tag> <commit> <created at> <status> <conclusion>". For each run
# of the workflow, tag and commit asked about, in the order of the file, it
# prints the fields --json names, in the order --json names them, with a
# space between: what the check's --jq makes of gh's answer.
mkdir "$work/bin"
cat > "$work/bin/gh" <<'EOF'
#!/usr/bin/env bash
set -euo pipefail
workflow='' branch='' commit='' fields=''
while [ $# -gt 0 ]; do
    case $1 in
        --workflow) workflow=$2 ;;
        --branch) branch=$2 ;;
        --commit) commit=$2 ;;
        --json) fields=$2 ;;
    esac
    shift
done
while read -r run_workflow run_branch run_commit createdAt status conclusion; do
    if [ "$run_workflow" = "$workflow" ] && [ "$run_branch" = "$branch" ] \
        && { [ -z "$commit" ] || [ "$run_commit" = "$commit" ]; }; then
        url=https://github.invalid/$run_workflow/$run_commit/$createdAt
        line=''
        for field in ${fields//,/ }; do
            line+="${!field} "
        done
        echo "${line% }"
    fi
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

# run <workflow> <tag> <commit> <created at> <status> [conclusion]: a run of
# the workflow that a push of the tag started on the commit, at that time.
run() {
    echo "$1 $2 $(git -C "$repo" rev-parse "$3^{commit}") $4 $5 ${6:-}" >> "$RUNS"
}

# Both scans passed on the tag, where it points now.
scanned() {
    run codeql.yml "$1" "$1" 2026-01-01T10:00:00Z completed success
    run sanitizers.yml "$1" "$1" 2026-01-01T10:00:00Z completed success
}

# Runs the check in the repository; leaves what it printed in $out.
run_check() {
    out=$(cd "$repo" && PATH="$work/bin:$PATH" RUNS="$RUNS" "$check" example/acquisition "$@" 2>&1)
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
    local name=$1
    shift
    if run_check "$@"; then
        echo "ok: $name"
    else
        failed "$name" "The check refused $*."
    fi
}

# refuses <case> <text the refusal must contain> <tag> [commit]
refuses() {
    local name=$1 reason=$2
    shift 2
    if run_check "$@"; then
        failed "$name" "The check accepted $*."
    elif ! grep -qF -- "$reason" <<<"$out"; then
        failed "$name" "The check refused $* without saying \"$reason\"."
    else
        echo "ok: $name"
    fi
}

begin
suffix -beta.1
tag v1.2.3-beta.1
accepts 'a pre-release tag is not checked' v1.2.3-beta.1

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
    'does not carry the suffix its tag names' v1.2.3

# The release before has a beta, v1.2.2-beta.1; it is not this version's.
begin
suffix ''
tag v1.2.3
refuses 'a final with no pre-release tag of its version is refused' 'no pre-release tag' v1.2.3

# -beta.10 is the newer of the two by version and the older by spelling.
begin
suffix -beta.9
tag v1.2.3-beta.9
fix 'a fix found while the beta soaked'
suffix -beta.10
tag v1.2.3-beta.10
scanned v1.2.3-beta.10
suffix ''
tag v1.2.3
accepts 'a final is compared with the newest of its betas' v1.2.3

begin
suffix -beta.1
tag v1.2.3-beta.1
scanned v1.2.3-beta.1
suffix -beta.2
tag v1.2.3-beta.2
suffix ''
tag v1.2.3
refuses 'a final whose newest beta was not scanned is refused, though an older one was' \
    'no run from the push of v1.2.3-beta.2' v1.2.3

begin
suffix -beta.1
tag v1.2.3-beta.1
run codeql.yml v1.2.3-beta.1 v1.2.3-beta.1 2026-01-01T10:00:00Z completed success
run sanitizers.yml v1.2.3-beta.1 v1.2.3-beta.1 2026-01-01T10:00:00Z completed failure
suffix ''
tag v1.2.3
refuses 'a final whose beta failed a scan is refused' 'Sanitizers has not passed' v1.2.3

# The tag was pushed a second time on the same commit, and CodeQL failed that
# time. The runs are listed oldest first.
begin
suffix -beta.1
tag v1.2.3-beta.1
scanned v1.2.3-beta.1
run codeql.yml v1.2.3-beta.1 v1.2.3-beta.1 2026-01-01T11:00:00Z completed failure
suffix ''
tag v1.2.3
refuses 'a final whose beta failed its newest scan is refused, though an older one passed' \
    'CodeQL has not passed' v1.2.3

# Sanitizers failed on the first push of the tag and passed on the second.
# The runs are listed newest first.
begin
suffix -beta.1
tag v1.2.3-beta.1
run codeql.yml v1.2.3-beta.1 v1.2.3-beta.1 2026-01-01T10:00:00Z completed success
run sanitizers.yml v1.2.3-beta.1 v1.2.3-beta.1 2026-01-01T11:00:00Z completed success
run sanitizers.yml v1.2.3-beta.1 v1.2.3-beta.1 2026-01-01T10:00:00Z completed failure
suffix ''
tag v1.2.3
accepts 'a final whose beta passed its newest scan is released, though an older one failed' v1.2.3

# The tag was pushed once, scanned, then made again on a later commit.
begin
suffix -beta.1
run codeql.yml v1.2.3-beta.1 HEAD 2026-01-01T10:00:00Z completed success
run sanitizers.yml v1.2.3-beta.1 HEAD 2026-01-01T10:00:00Z completed success
fix 'a fix after the first push of the tag'
tag v1.2.3-beta.1
suffix ''
tag v1.2.3
refuses 'a final whose beta tag was scanned only on another commit is refused' \
    'no run from the push of v1.2.3-beta.1' v1.2.3

if [ "$failures" -ne 0 ]; then
    echo "::error::check-final-is-scanned-beta.sh: $failures of its test cases failed"
    exit 1
fi
echo "check-final-is-scanned-beta.sh: all its test cases passed"
