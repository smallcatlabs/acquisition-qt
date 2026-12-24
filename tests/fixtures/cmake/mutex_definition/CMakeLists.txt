# SPDX-License-Identifier: GPL-3.0-or-later

# A build with no languages and no targets, which the test
# mutex_definition_refuses_a_dependency_added_before configures
# (tests/CMakeLists.txt, cmake/mutex_definition_test.cmake). It is the F78
# regression itself: `dependency` stands for a fetched dependency, and it is
# added ahead of cmake/mutex_definition.cmake, so it lacks the definition and
# the module must fail the configure, naming it. What the module must accept,
# the real build shows at every configure.
cmake_minimum_required(VERSION 3.31)
project(mutex_definition_fixture LANGUAGES NONE)

add_subdirectory(dependency)
include("${MODULE}")

# The definition the module must have made for this directory, written out
# here and not taken from the module. It is the one place outside the module
# that says what the definition is, so a change there to the macro's name or
# to its condition fails the test until this line is changed with it. Change
# both only when the definition is meant to change. Among them, not all of
# them: a toolchain file may add its own.
set(expected
    "$<$<OR:$<C_COMPILER_ID:MSVC>,$<CXX_COMPILER_ID:MSVC>>:_DISABLE_CONSTEXPR_MUTEX_CONSTRUCTOR>")
get_property(definitions DIRECTORY PROPERTY COMPILE_DEFINITIONS)
if(NOT expected IN_LIST definitions)
    message(FATAL_ERROR "The fixture's own definitions are\n"
        "  ${definitions}\n"
        "and among them is not what the fixture expects of the module:\n"
        "  ${expected}")
endif()
