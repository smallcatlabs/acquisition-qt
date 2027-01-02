#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
#
# clang-tidy as this repository runs it: with the rules .clang-tidy writes
# itself (CustomChecks), which this version reads only with the flag below.
# Without it they are silently off, and run-clang-tidy.py has no option that
# passes it, so the run over the tree and the control both name this script
# as their clang-tidy (BUILD.md, "Static analysis").
exec clang-tidy --experimental-custom-checks "$@"
