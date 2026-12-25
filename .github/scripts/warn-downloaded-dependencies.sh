#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Tom Holz
#
# For a job on the runner pool, after it has configured: warns when CMake
# downloaded a FetchContent dependency, and names each one.
#
# On the pool the runner image holds a copy of every dependency and a
# compiler cache built from those copies (BUILD.md, "Where CI runs"). A
# dependency is served from its copy only when the copy was saved for the
# exact repository and commit CMakeLists.txt asks for. Any other is
# downloaded into the build directory, and ccache keys on paths: that
# dependency, and every file that includes one of its headers, then compiles
# without the cache. The job still passes, only slower, and nothing else says
# so. After a pin changes this is expected, until the image is next
# refreshed; when no pin changed, the image is stale or its provider is not
# in use.
#
# The rule: FetchContent makes <build>/_deps/<name>-subbuild only for a
# dependency it downloads itself. One served from the image has no such
# directory.
#
# Always succeeds when the build directory is there: this reports, and does
# not gate. Elsewhere than on the pool every dependency is downloaded, and
# the workflows do not run this.
#
# Usage: warn-downloaded-dependencies.sh <build directory>

set -euo pipefail

build=${1:?usage: warn-downloaded-dependencies.sh <build directory>}

if [ ! -d "$build" ]; then
    echo "::error::There is no build directory $build to look for downloaded dependencies in" >&2
    exit 1
fi

downloaded=''
for dir in "$build"/_deps/*-subbuild; do
    [ -d "$dir" ] || continue
    name=${dir##*/}
    downloaded="$downloaded${downloaded:+ }${name%-subbuild}"
done

if [ -z "$downloaded" ]; then
    echo "Configure downloaded no FetchContent dependency into $build."
    exit 0
fi

echo "::warning title=Dependencies downloaded on the runner pool::Configure downloaded $downloaded:" \
    "the runner image holds no copy for the repository and commit CMakeLists.txt asks for." \
    "What uses them compiles without the image's compiler cache until the image is refreshed" \
    "(BUILD.md, \"Where CI runs\")."
