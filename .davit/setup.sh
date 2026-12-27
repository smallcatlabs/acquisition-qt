#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Tom Holz
#
# Prepares the image that this repository's davit boxes start from: what the
# required Linux check needs, and the `check` preset built, so that a new box
# compiles only what a branch changed. BUILD.md, "Linux from another
# machine", has the commands.
#
# davit runs this at the top of the synced tree when the image is built, and
# again on top of it at `davit box image update`, so every step can be
# repeated. It runs the text of this file (`bash -c`), so $0 is no path.

set -euo pipefail

if [ ! -f CMakePresets.json ]; then
    echo "setup: $PWD is not the top of the tree" >&2
    exit 1
fi

# davit's default box, 2 GiB of memory and 8 GiB of disk, is too small.
free_gib=$(df --output=avail -BG . | tail -1 | tr -dc 0-9)
mem_gib=$(awk '/^MemTotal/ { print int($2 / 1048576) }' /proc/meminfo)
if [ "$free_gib" -lt 25 ] || [ "$mem_gib" -lt 7 ]; then
    echo "setup: ${free_gib} GiB of free disk and ${mem_gib} GiB of memory are too little: davit box image rm --yes && davit box image build --cpus 8 --memory 14GiB --disk 40GiB" >&2
    exit 1
fi

# The compiler and packages of the Linux job in .github/workflows/tests.yml,
# and the libraries Qt loads that GitHub's image already has.
export DEBIAN_FRONTEND=noninteractive
sudo apt-get update -qq
sudo apt-get install -y -qq \
    gcc-14 g++-14 ninja-build llvm openssl locales \
    libcurl4-openssl-dev libgl-dev libssl-dev libvulkan-dev zlib1g-dev \
    libxcb-cursor0 libxcb-cursor-dev \
    libdbus-1-3 libegl1 libfontconfig1 libglib2.0-0t64 \
    libxkbcommon-dev libxkbcommon-x11-0 \
    libxcb-icccm4 libxcb-image0 libxcb-keysyms1 libxcb-render-util0 \
    libxcb-shape0 libxcb-xinerama0 >/dev/null
sudo locale-gen de_DE.UTF-8

# The oldest CMake the tree configures under, which no workflow runs; Ubuntu
# 24.04's is older.
export PATH="$HOME/.local/bin:$PATH"
cmake_min=$(sed -n 's/^cmake_minimum_required(VERSION \([0-9]*\.[0-9]*\)).*/\1/p' CMakeLists.txt)
uv tool install -q "cmake~=${cmake_min:?CMakeLists.txt states no minimum}.0"

# The Qt the workflows pin, with their one extra module.
qt=$(.github/scripts/qt-version.sh)
if [ ! -x "$HOME/Qt/$qt/gcc_64/bin/qmake" ]; then
    uvx -q --from aqtinstall aqt install-qt linux desktop "$qt" linux_gcc_64 \
        -m qtnetworkauth -O "$HOME/Qt"
fi

# What the workflow's steps set, for every command `davit box run` starts.
cat >"$HOME/.acquisition-qt.env" <<ENV
export PATH="\$HOME/.local/bin:$HOME/Qt/$qt/gcc_64/bin:\$PATH"
export CMAKE_PREFIX_PATH="$HOME/Qt/$qt/gcc_64"
export CC=gcc-14 CXX=g++-14 ASM=gcc-14
export ACQ_REQUIRE_COMMA_LOCALE=1
ENV
grep -qF .acquisition-qt.env "$HOME/.profile" ||
    echo '. "$HOME/.acquisition-qt.env"' >>"$HOME/.profile"
. "$HOME/.acquisition-qt.env"

cmake --preset check
cmake --build --preset check --parallel
