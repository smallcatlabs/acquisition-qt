#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Tom Holz
#
# Prints the Qt version the workflows install. It is written in one place:
# the QT_VERSION line in the env of the Linux job of
# .github/workflows/tests.yml. That job uses the line as it stands. The
# setup-qt action, the one way a job installs Qt, reads it here, and so do
# the jobs that compare an installed Qt with it (BUILD.md, "Release
# Packaging"). check-one-qt-pin.sh fails a pull request that writes the
# number anywhere else under .github, or names the install action anywhere
# but in that action.
#
# Fails unless the file has exactly one QT_VERSION line and its value is
# <n>.<n>.<n> and nothing more: no quotes, and no comment after it.
#
# Prints the version, and appends QT_VERSION=<version> to $GITHUB_ENV when
# that is set, which gives the later steps of the job $QT_VERSION and
# ${{ env.QT_VERSION }}. Runs under macOS's bash 3.2 and BSD sed, and under
# Git Bash on Windows.
#
# Usage: qt-version.sh [path/to/tests.yml]

set -euo pipefail

workflow=${1:-.github/workflows/tests.yml}

if [ ! -r "$workflow" ]; then
    echo "::error::Could not read $workflow for the Qt version" >&2
    exit 1
fi

pins=$(grep -c '^ *QT_VERSION:' "$workflow" || true)
if [ "$pins" -ne 1 ]; then
    echo "::error::Expected one QT_VERSION: line in $workflow, found $pins" >&2
    exit 1
fi

version=$(sed -n 's/^ *QT_VERSION: *//p' "$workflow")
if ! printf '%s' "$version" | grep -Eq '^[0-9]+\.[0-9]+\.[0-9]+$'; then
    echo "::error::The QT_VERSION line of $workflow does not give a version x.y.z (got '$version')" >&2
    exit 1
fi

echo "$version"
if [ -n "${GITHUB_ENV:-}" ]; then
    echo "QT_VERSION=$version" >> "$GITHUB_ENV"
fi
