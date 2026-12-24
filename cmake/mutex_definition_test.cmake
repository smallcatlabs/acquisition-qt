# SPDX-License-Identifier: GPL-3.0-or-later

# Configures tests/fixtures/cmake/mutex_definition in a directory of its own
# and checks how the configure ends: what holds cmake/mutex_definition.cmake
# (F78). The fixture adds a dependency ahead of the module, so the test
# passes only if the configure fails, names the dependency's directory, and
# cites F78. The fixture also says what the definition is, and fails for
# itself, which fails the test, when the module makes another.
#
# Invoked as a CTest test (cmake -P) with:
#   FIXTURE_DIR   the fixture's source directory
#   BINARY_DIR    where it is configured
#   MODULE        cmake/mutex_definition.cmake
#   GENERATOR     the generator of the build that runs the test, with
#   MAKE_PROGRAM  its build program
#   REFUSES       the end of the path of the directory the configure must
#                 refuse ("mutex_definition/dependency")

foreach(argument IN ITEMS FIXTURE_DIR BINARY_DIR MODULE GENERATOR MAKE_PROGRAM REFUSES)
    if(NOT DEFINED ${argument} OR "${${argument}}" STREQUAL "")
        message(FATAL_ERROR "mutex_definition test: ${argument} is not given")
    endif()
endforeach()

# No cache from an earlier run: every run starts as a new build does.
file(REMOVE "${BINARY_DIR}/CMakeCache.txt")
execute_process(
    COMMAND "${CMAKE_COMMAND}" -S "${FIXTURE_DIR}" -B "${BINARY_DIR}" -G "${GENERATOR}"
        "-DCMAKE_MAKE_PROGRAM=${MAKE_PROGRAM}" "-DMODULE=${MODULE}"
    RESULT_VARIABLE result
    OUTPUT_VARIABLE output
    ERROR_VARIABLE output)
string(REPLACE "\r\n" "\n" output "${output}")
message("${output}")

if(result EQUAL 0)
    message(FATAL_ERROR "mutex_definition test: the configure succeeded, "
        "and must refuse ${REFUSES}")
endif()
string(FIND "${output}" "what the fixture expects of the module" own)
if(NOT own EQUAL -1)
    message(FATAL_ERROR "mutex_definition test: the module no longer makes the "
        "definition the fixture writes out")
endif()
# The message names each directory on a line of its own.
string(FIND "${output}" "/${REFUSES}\n" named)
if(named EQUAL -1)
    message(FATAL_ERROR "mutex_definition test: the configure failed "
        "without naming ${REFUSES}")
endif()
string(FIND "${output}" "F78" cited)
if(cited EQUAL -1)
    message(FATAL_ERROR "mutex_definition test: the configure failed "
        "without citing F78")
endif()
