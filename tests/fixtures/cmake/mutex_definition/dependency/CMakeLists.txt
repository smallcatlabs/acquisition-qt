# SPDX-License-Identifier: GPL-3.0-or-later

# Stands for a fetched dependency, which FetchContent_MakeAvailable() adds
# with add_subdirectory(), and which has directories of its own.
project(mutex_definition_dependency LANGUAGES NONE)

if(CASE STREQUAL "child")
    # The module in a directory that is the top of a project of its own, and
    # not of the build.
    include("${MODULE}")
endif()
add_subdirectory(inner)
