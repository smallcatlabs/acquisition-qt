# SPDX-License-Identifier: GPL-3.0-or-later

# Configures tests/fixtures/cmake/mutex_definition in a directory of its own
# and checks how the configure ends: what holds cmake/mutex_definition.cmake
# (F78). The fixture's README.md says what each case is.
#
# Invoked as a CTest test (cmake -P) with:
#   FIXTURE_DIR   the fixture's source directory
#   BINARY_DIR    where it is configured
#   MODULE        cmake/mutex_definition.cmake
#   GENERATOR     the generator of the build that runs the test, with
#   MAKE_PROGRAM  its build program
#   CASE          the fixture's case
#   REFUSES       left out when the configure must succeed. Otherwise the end
#                 of the path of the directory it must refuse
#                 ("mutex_definition/dependency"): the test passes only if the
#                 configure fails, names a directory whose path ends so, and
#                 cites F78.
#   TOP_LEVEL     with REFUSES, optionally: the end of the path of the
#                 fixture's top-level directory, which the failure must name
#                 as well, as where the module is to be included

foreach(argument IN ITEMS FIXTURE_DIR BINARY_DIR MODULE GENERATOR MAKE_PROGRAM CASE)
    if(NOT DEFINED ${argument} OR "${${argument}}" STREQUAL "")
        message(FATAL_ERROR "mutex_definition test: ${argument} is not given")
    endif()
endforeach()

# No cache from an earlier run: every run starts as a new build does.
file(REMOVE "${BINARY_DIR}/CMakeCache.txt")
execute_process(
    COMMAND "${CMAKE_COMMAND}" -S "${FIXTURE_DIR}" -B "${BINARY_DIR}" -G "${GENERATOR}"
        "-DCMAKE_MAKE_PROGRAM=${MAKE_PROGRAM}" "-DMODULE=${MODULE}" "-DCASE=${CASE}"
    RESULT_VARIABLE result
    OUTPUT_VARIABLE output
    ERROR_VARIABLE output)
string(REPLACE "\r\n" "\n" output "${output}")
message("${output}")

if(NOT DEFINED REFUSES)
    if(NOT result EQUAL 0)
        message(FATAL_ERROR "mutex_definition test (${CASE}): the configure must succeed")
    endif()
    return()
endif()

if(result EQUAL 0)
    message(FATAL_ERROR "mutex_definition test (${CASE}): the configure succeeded, "
        "and must refuse ${REFUSES}")
endif()
# The message names each directory on a line of its own.
string(FIND "${output}" "/${REFUSES}\n" named)
if(named EQUAL -1)
    message(FATAL_ERROR "mutex_definition test (${CASE}): the configure failed "
        "without naming ${REFUSES}")
endif()
if(DEFINED TOP_LEVEL)
    string(FIND "${output}" "/${TOP_LEVEL}\n" named)
    if(named EQUAL -1)
        message(FATAL_ERROR "mutex_definition test (${CASE}): the configure failed "
            "without naming ${TOP_LEVEL}, where the module is to be included")
    endif()
endif()
string(FIND "${output}" "F78" cited)
if(cited EQUAL -1)
    message(FATAL_ERROR "mutex_definition test (${CASE}): the configure failed "
        "without citing F78")
endif()
