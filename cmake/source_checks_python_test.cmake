# SPDX-License-Identifier: GPL-3.0-or-later

# Configures tests/source_checks where CMake finds no Python 3, and checks how
# the configure ends (#1023). Some of the source checks are run by Python, and
# without one they are not registered:
#
#   - outside GitHub Actions the configure passes and says which tests are
#     left out, so that a machine without Python still builds and tests;
#   - under GitHub Actions it fails and says the same. A job there that left
#     them out would pass, and nobody would see them missing.
#
# CMAKE_DISABLE_FIND_PACKAGE_Python3 makes find_package(Python3) find
# nothing, as on a machine that has none. GITHUB_ACTIONS is set or taken away
# for each configure, so the test shows the same wherever it runs.
#
# Invoked as a CTest test (cmake -P) with:
#   SOURCE_DIR    tests/source_checks
#   BINARY_DIR    a directory to configure in
#   GENERATOR     the generator of the build that runs the test, with
#   MAKE_PROGRAM  its build program

foreach(argument IN ITEMS SOURCE_DIR BINARY_DIR GENERATOR MAKE_PROGRAM)
    if(NOT DEFINED ${argument} OR "${${argument}}" STREQUAL "")
        message(FATAL_ERROR "source_checks_without_python: ${argument} is not given")
    endif()
endforeach()

set(left_out "No Python 3 interpreter found")

# configure(<directory> <environment argument of `cmake -E env`>)
#
# Sets `result` and `output`. No cache from an earlier run: every run starts
# as a new build does.
function(configure directory environment)
    file(REMOVE_RECURSE "${BINARY_DIR}/${directory}")
    execute_process(
        COMMAND "${CMAKE_COMMAND}" -E env "${environment}"
            "${CMAKE_COMMAND}" -S "${SOURCE_DIR}" -B "${BINARY_DIR}/${directory}"
            -G "${GENERATOR}" "-DCMAKE_MAKE_PROGRAM=${MAKE_PROGRAM}"
            -DCMAKE_DISABLE_FIND_PACKAGE_Python3=TRUE
        RESULT_VARIABLE result
        OUTPUT_VARIABLE output
        ERROR_VARIABLE output)
    # CMake wraps a message where it likes; one space for every run of them.
    string(REGEX REPLACE "[ \t\r\n]+" " " said "${output}")
    string(FIND "${said}" "${left_out}" at)
    if(at EQUAL -1)
        message(FATAL_ERROR "source_checks_without_python: the configure did "
            "not say \"${left_out}\", so it found a Python 3 or no longer "
            "says what it leaves out. It printed:\n${output}")
    endif()
    set(result "${result}" PARENT_SCOPE)
    set(output "${output}" PARENT_SCOPE)
endfunction()

configure(elsewhere --unset=GITHUB_ACTIONS)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "source_checks_without_python: outside GitHub Actions "
        "the configure failed, and must leave the Python tests out and go "
        "on. It printed:\n${output}")
endif()

configure(github_actions GITHUB_ACTIONS=true)
if(result EQUAL 0)
    message(FATAL_ERROR "source_checks_without_python: under GitHub Actions "
        "the configure passed without Python, and must fail: the job would "
        "pass with the Python tests left out. It printed:\n${output}")
endif()
# Its own refusal, and not a configure that failed for something else.
string(FIND "${output}" "Under GitHub Actions" at)
if(at EQUAL -1)
    message(FATAL_ERROR "source_checks_without_python: under GitHub Actions "
        "the configure failed, and not for the Python it did not find. It "
        "printed:\n${output}")
endif()
message("source_checks_without_python: without Python the configure goes on "
    "outside GitHub Actions and fails under it")
