# SPDX-License-Identifier: GPL-3.0-or-later

# Tries acq_check_qt_pin (cmake/qt_pin.cmake, #572) on workflow files it
# writes: the function must accept a found Qt that is the one the file pins,
# and must refuse, saying what it read, another Qt, a file with no pin line or
# with two, a pin it cannot read as a version x.y.z, and no file at all.
#
# A refusal is a message(FATAL_ERROR), which ends a script, so a case runs as
# a child of this script: given CASE_WORKFLOW, it only calls the function.
#
# The workflows read the pin with .github/scripts/qt-version.sh, by the same
# rule. Each case gives that script the same file: it must print the version
# this function read, or refuse the file this function could not read. Not on
# Windows, where "bash" can be the launcher of WSL: there the function is
# tried alone.
#
# Invoked as a CTest test (cmake -P) with:
#   MODULE    cmake/qt_pin.cmake
#   SCRIPT    .github/scripts/qt-version.sh
#   WORKFLOW  .github/workflows/tests.yml, the file with the real pin
#   SCRATCH   a directory to write the cases' workflow files in

# The function has here the policies it has in the project.
cmake_minimum_required(VERSION 3.24)
include("${MODULE}")

if(DEFINED CASE_WORKFLOW)
    acq_check_qt_pin("${CASE_FOUND}" "${CASE_WORKFLOW}")
    return()
endif()

set(self "${CMAKE_CURRENT_LIST_FILE}")
if(NOT CMAKE_HOST_WIN32)
    find_program(BASH_PROGRAM bash)
    if(NOT BASH_PROGRAM OR NOT EXISTS "${SCRIPT}")
        message(FATAL_ERROR "acq_check_qt_pin: its test cases need bash and ${SCRIPT}, the other reader of the pin")
    endif()
endif()
set(failures 0)
set(cases 0)

# check(<case> <found version> <workflow file> <pinned version, or empty>
#       <text the refusal must contain, or empty when it must pass>)
#
# With a pinned version, the function read that version from the file, and
# so must the script; with none, neither can read the file.
function(check name found workflow pinned want)
    execute_process(
        COMMAND "${CMAKE_COMMAND}" "-DMODULE=${MODULE}" "-DCASE_FOUND=${found}"
            "-DCASE_WORKFLOW=${workflow}" -P "${self}"
        RESULT_VARIABLE status OUTPUT_VARIABLE out ERROR_VARIABLE out)
    # CMake wraps a message where it likes; one space for every run of them.
    string(REGEX REPLACE "[ \t\r\n]+" " " said "${out}")
    set(wrong "")
    if(want STREQUAL "")
        if(NOT status EQUAL 0)
            set(wrong "the function refused Qt ${found}")
        endif()
    else()
        string(FIND "${said}" "${want}" at)
        if(status EQUAL 0)
            set(wrong "the function accepted Qt ${found}")
        elseif(at EQUAL -1)
            set(wrong "the function refused without saying \"${want}\"")
        endif()
    endif()

    if(BASH_PROGRAM AND NOT wrong)
        # GITHUB_ENV is taken away because this only asks: the job this test
        # runs in keeps the QT_VERSION of its own steps.
        execute_process(
            COMMAND "${CMAKE_COMMAND}" -E env --unset=GITHUB_ENV "${BASH_PROGRAM}" "${SCRIPT}" "${workflow}"
            RESULT_VARIABLE script_status OUTPUT_VARIABLE script_out ERROR_VARIABLE script_error
            OUTPUT_STRIP_TRAILING_WHITESPACE)
        if(pinned STREQUAL "")
            if(script_status EQUAL 0)
                set(wrong "the function cannot read the file, and qt-version.sh reads ${script_out} from it")
                set(out "${out}\n${script_out}")
            endif()
        elseif(NOT script_status EQUAL 0)
            set(wrong "the function reads ${pinned} from the file, and qt-version.sh refuses it")
            set(out "${out}\n${script_error}")
        elseif(NOT script_out STREQUAL pinned)
            set(wrong "the function reads ${pinned} from the file, and qt-version.sh reads ${script_out}")
        endif()
    endif()

    if(wrong)
        string(REPLACE "\n" "\n    | " out "${out}")
        message("FAILED: ${name}\n    ${wrong}. It printed:\n    | ${out}")
        math(EXPR failures "${failures} + 1")
        set(failures "${failures}" PARENT_SCOPE)
    else()
        message("ok: ${name}")
    endif()
endfunction()

# try(<case> <found version> <the workflow file's text> <pinned version, or
#     empty> <text the refusal must contain, or empty when it must pass>)
function(try name found text pinned want)
    math(EXPR cases "${cases} + 1")
    set(cases "${cases}" PARENT_SCOPE)
    set(workflow "${SCRATCH}/case${cases}/tests.yml")
    file(WRITE "${workflow}" "${text}")
    check("${name}" "${found}" "${workflow}" "${pinned}" "${want}")
    set(failures "${failures}" PARENT_SCOPE)
endfunction()

file(REMOVE_RECURSE "${SCRATCH}")
set(before "jobs:\n  ctest:\n    env:\n      CCACHE_MAXSIZE: 1G\n")
set(after "    steps:\n      - run: echo \"$QT_VERSION\"\n")
set(no_version "does not give a version x.y.z")

try("the pinned Qt is accepted" 6.5.4
    "${before}      QT_VERSION: 6.5.4\n${after}" 6.5.4 "")
try("the pinned Qt is accepted when the pin is the last line and has no newline" 6.5.4
    "${before}      QT_VERSION: 6.5.4" 6.5.4 "")
try("the pinned Qt is accepted with no space before the version" 6.5.4
    "${before}      QT_VERSION:6.5.4\n${after}" 6.5.4 "")
try("the pinned Qt is accepted with three spaces before the version" 6.5.4
    "${before}      QT_VERSION:   6.5.4\n${after}" 6.5.4 "")
try("a comment and longer names beside the pin are not pins" 6.5.4
    "${before}      # QT_VERSION: 7.0.0\n      MIN_QT_VERSION: 6.5\n      QT_VERSION: 6.5.4\n      QT_VERSION_MAJOR: 6\n${after}"
    6.5.4 "")

try("another Qt is refused" 6.5.5
    "${before}      QT_VERSION: 6.5.4\n${after}" 6.5.4
    "This job found Qt 6.5.5, and the pinned Qt is 6.5.4")
try("a longer version that begins with the pinned one is refused" 6.5.40
    "${before}      QT_VERSION: 6.5.4\n${after}" 6.5.4
    "This job found Qt 6.5.40, and the pinned Qt is 6.5.4")
try("no Qt version is refused" ""
    "${before}      QT_VERSION: 6.5.4\n${after}" 6.5.4
    "and the pinned Qt is 6.5.4")

try("a file with no pin line is refused" 6.5.4
    "${before}${after}" "" "Expected one QT_VERSION: line in")
try("a file with no pin line says it found none" 6.5.4
    "${before}${after}" "" "found 0.")
try("a file with two pin lines is refused" 6.5.4
    "${before}      QT_VERSION: 6.5.4\n${after}      QT_VERSION: 6.5.4\n" "" "found 2.")
try("a pin indented with a tab is no pin line" 6.5.4
    "${before}\tQT_VERSION: 6.5.4\n${after}" "" "found 0.")

try("a quoted pin is refused" 6.5.4
    "${before}      QT_VERSION: '6.5.4'\n${after}" "" "${no_version} (got ''6.5.4'')")
try("a pin with a comment after it is refused" 6.5.4
    "${before}      QT_VERSION: 6.5.4 # the pin\n${after}" "" "${no_version} (got '6.5.4 # the pin')")
try("a pin with a semicolon after it is refused" 6.5.4
    "${before}      QT_VERSION: 6.5.4;\n${after}" "" "${no_version} (got '6.5.4;')")
try("a pin of two parts is refused" 6.5
    "${before}      QT_VERSION: 6.5\n${after}" "" "${no_version} (got '6.5')")
try("a pin that is the name of a CMake variable is refused" 6.5.4
    "${before}      QT_VERSION: found\n${after}" "" "${no_version} (got 'found')")
try("a pin with a tab before it is refused" 6.5.4
    "${before}      QT_VERSION:\t6.5.4\n${after}" "" "${no_version} (got '\\t6.5.4')")
if(NOT CMAKE_HOST_WIN32)
    # A carriage return that ends the line is not read, by either reader; one
    # more is. Not on Windows, where CMake writes a text file's line ends its
    # own way.
    try("a pin in a file whose lines end with a carriage return too is read" 6.5.4
        "jobs:\r\n      QT_VERSION: 6.5.4\r\n    steps:\r\n" 6.5.4 "")
    try("a pin with two carriage returns at its end is refused" 6.5.4
        "${before}      QT_VERSION: 6.5.4\r\r\n${after}" "" "${no_version} (got '6.5.4\\r')")
endif()

check("a workflow file that is not there is refused" 6.5.4
    "${SCRATCH}/none/tests.yml" "" "There is no")

# The real pin: both readers can read it. Qt 0.0.0 is not it, so the function
# says which version it read, and qt-version.sh must print that one.
file(STRINGS "${WORKFLOW}" real REGEX "^ *QT_VERSION: *[0-9]+\\.[0-9]+\\.[0-9]+$")
string(REGEX REPLACE "^ *QT_VERSION: *" "" real "${real}")
check("the pin of this checkout is read, by both" 0.0.0
    "${WORKFLOW}" "${real}" "This job found Qt 0.0.0, and the pinned Qt is ${real}:")

if(failures GREATER 0)
    message(FATAL_ERROR "acq_check_qt_pin: ${failures} of its test cases failed")
endif()
message("acq_check_qt_pin: all its test cases passed")
