# SPDX-License-Identifier: GPL-3.0-or-later

# _DISABLE_CONSTEXPR_MUTEX_CONSTRUCTOR for every target of the build (F78).
# The top-level CMakeLists.txt says why, where it includes this file.
#
# Including this file does two things: it makes the definition for the
# including directory, and it schedules a check for when that directory is
# done. They are one file so that the definition is never made unchecked, and
# the file refuses every including directory but the top-level one, so that
# both are of the whole build.
#
# The check. add_compile_definitions() reaches every target of its own
# directory, and every directory added after it, which starts from a copy of
# its parent's COMPILE_DEFINITIONS; a directory added before it gets nothing.
# So every target is compiled with the definition when every directory has it
# among its COMPILE_DEFINITIONS. That is what is checked: the including
# directory and every directory below it, whether FetchContent_MakeAvailable()
# or add_subdirectory() added it. The property holds the expression as written
# under every compiler, so a configure on Linux fails for a mistake that
# changes only what Windows compiles.
#
# The test mutex_definition_refuses_a_dependency_added_before
# (tests/CMakeLists.txt) holds this file: it configures
# tests/fixtures/cmake/mutex_definition, which adds a directory ahead of this
# file, as F78 was broken, and spells the expression out for itself. A change
# to what this file refuses is proved by hand where it is made: a directory
# that empties its definitions, at the top level and below it, and this file
# included from a directory below the top-level one.

# Only the top-level directory of the build may include this file. Included
# from another, it would make the definition for that directory and check that
# directory and those below it, and the rest of the build would have neither.
# The top-level directory is the one CMake gives no parent, in a property no
# CMakeLists.txt can set.
get_property(_acq_mutex_definition_parent DIRECTORY PROPERTY PARENT_DIRECTORY)
if(NOT _acq_mutex_definition_parent STREQUAL "")
    message(FATAL_ERROR
        "cmake/mutex_definition.cmake is included from\n"
        "  ${CMAKE_CURRENT_SOURCE_DIR}\n"
        "and must be included from the top-level directory of the build,\n"
        "  ${CMAKE_SOURCE_DIR}\n"
        "ahead of FetchContent and of every add_subdirectory(). Included from "
        "another directory it makes _DISABLE_CONSTEXPR_MUTEX_CONSTRUCTOR a "
        "definition of that directory and of those added below it, and of "
        "nothing else (F78 in docs/cleanup/findings.md).")
endif()
unset(_acq_mutex_definition_parent)

set(ACQ_MUTEX_DEFINITION
    "$<$<OR:$<C_COMPILER_ID:MSVC>,$<CXX_COMPILER_ID:MSVC>>:_DISABLE_CONSTEXPR_MUTEX_CONSTRUCTOR>")
add_compile_definitions("${ACQ_MUTEX_DEFINITION}")
# For the check, which runs when the directory is done: a variable set by an
# include() inside a function is gone by then.
set_property(GLOBAL PROPERTY ACQ_MUTEX_DEFINITION "${ACQ_MUTEX_DEFINITION}")

# Fails the configure unless the directory it is called in, and every
# directory below it, has the definition.
function(acq_check_mutex_definition)
    get_property(definition GLOBAL PROPERTY ACQ_MUTEX_DEFINITION)
    set(lacking "")
    set(pending "${CMAKE_CURRENT_SOURCE_DIR}")
    while(NOT pending STREQUAL "")
        list(POP_FRONT pending directory)
        get_property(definitions DIRECTORY "${directory}" PROPERTY COMPILE_DEFINITIONS)
        if(definition IN_LIST definitions)
            get_property(subdirectories DIRECTORY "${directory}" PROPERTY SUBDIRECTORIES)
            list(APPEND pending ${subdirectories})
        else()
            # The outermost is named; the directories below it started from it.
            list(APPEND lacking "${directory}")
        endif()
    endwhile()
    if(NOT lacking STREQUAL "")
        list(JOIN lacking "\n  " lacking)
        message(FATAL_ERROR
            "_DISABLE_CONSTEXPR_MUTEX_CONSTRUCTOR is not a compile definition of "
            "these directories, the outermost that lack it:\n"
            "  ${lacking}\n"
            "Every target must be compiled with it (F78 in "
            "docs/cleanup/findings.md): include cmake/mutex_definition.cmake "
            "at the top level, ahead of FetchContent and of every "
            "add_subdirectory().")
    endif()
endfunction()
cmake_language(DEFER CALL acq_check_mutex_definition)
