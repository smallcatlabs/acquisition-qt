# SPDX-License-Identifier: GPL-3.0-or-later

# Tries the line reader of the source checks (cmake/source_lines.cmake, #606)
# on files it writes: each line must come back as the file has it, under its
# own number, whatever a CMake list would make of its characters.
#
# Invoked as a CTest test (cmake -P) with:
#   MODULE   cmake/source_lines.cmake
#   SCRATCH  a directory to write the files in

cmake_minimum_required(VERSION 3.24)
foreach(variable MODULE SCRATCH)
    if(NOT DEFINED ${variable})
        message(FATAL_ERROR "source_lines cases: ${variable} is not given")
    endif()
endforeach()
include("${MODULE}")

if(DEFINED CASE_FILE)
    # A refusal ends a script, so the case that must be refused runs as a
    # child of this one.
    acq_read_source_lines("${CASE_FILE}" lines)
    return()
endif()

set(failures 0)
set(cases 0)
file(REMOVE_RECURSE "${SCRATCH}")

# reads(<case> <file's text> <line>...): the reader gives exactly these
# lines, in this order.
function(reads name text)
    math(EXPR cases "${cases} + 1")
    set(cases "${cases}" PARENT_SCOPE)
    set(file "${SCRATCH}/${cases}.txt")
    file(WRITE "${file}" "${text}")
    acq_read_source_lines("${file}" lines)
    set(wrong "")
    set(number 0)
    foreach(element IN LISTS lines)
        math(EXPR number "${number} + 1")
        acq_source_line("${element}" line)
        math(EXPR at "${number} + 1")
        if(at GREATER_EQUAL ARGC)
            set(wrong "it gave a line ${number}, \"${line}\", and the file has fewer")
            break()
        endif()
        if(NOT "${line}" STREQUAL "${ARGV${at}}")
            set(wrong "line ${number} came back as \"${line}\", not \"${ARGV${at}}\"")
            break()
        endif()
    endforeach()
    math(EXPR wanted "${ARGC} - 2")
    if(wrong STREQUAL "" AND NOT number EQUAL wanted)
        set(wrong "it gave ${number} lines of ${wanted}")
    endif()
    if(wrong STREQUAL "")
        message("ok: ${name}")
    else()
        message("FAILED: ${name}\n    ${wrong}")
        math(EXPR failures "${failures} + 1")
        set(failures "${failures}" PARENT_SCOPE)
    endif()
endfunction()

reads("plain lines, and the empty element after the last line end"
    "one\ntwo\n" "one" "two" "")
reads("a file whose last line has no line end"
    "one\ntwo" "one" "two")
reads("empty lines keep their numbers"
    "one\n\n\nfour\n" "one" "" "" "four" "")
reads("a first line that is empty is line one"
    "\none\n" "" "one" "")
string(ASCII 239 187 191 byte_order_mark)
reads("a byte order mark that begins the file is no part of line one"
    "${byte_order_mark}one\ntwo\n" "one" "two" "")
reads("a byte order mark anywhere else is a character of its line"
    "one\n${byte_order_mark}two\n" "one" "${byte_order_mark}two" "")
reads("a semicolon does not split a line"
    "int a = 0; int b = 0;\nnext\n" "int a = 0; int b = 0;" "next" "")
reads("an unmatched opening square bracket does not join a line to the next"
    "#include <QString> // [\n#include <QWidget>\n" "#include <QString> // [" "#include <QWidget>" "")
reads("square brackets that close lines later join nothing"
    "int a[\n  3\n];\nnext\n" "int a[" "  3" "];" "next" "")
reads("an unmatched closing square bracket is a character of its line"
    "]\nnext ]]\n" "]" "next ]]" "")
reads("a backslash at a line's end does not join it to the next"
    "#define A \\\n  1\nnext\n" "#define A \\" "  1" "next" "")
reads("a backslash before a semicolon, and two backslashes, are read as written"
    "a\\;b\n\\\\\n" "a\\;b" "\\\\" "")
if(NOT CMAKE_HOST_WIN32)
    # Not on Windows, where CMake writes a text file's line ends its own way.
    reads("a line end of two characters ends a line as one does"
        "one\r\ntwo\r\n" "one" "two" "")
endif()
reads("blanks at a line's ends are kept"
    "  one\t\n\t two \n" "  one\t" "\t two " "")
reads("an empty file has no lines"
    "")
reads("a variable's reference is text"
    "\${SOURCE_DIR} and \$ENV{HOME} and @x@\n" "\${SOURCE_DIR} and \$ENV{HOME} and @x@" "")

# A file that holds one of the reader's own characters is refused.
math(EXPR cases "${cases} + 1")
string(ASCII 2 control)
file(WRITE "${SCRATCH}/control.txt" "one${control}\ntwo\n")
execute_process(
    COMMAND "${CMAKE_COMMAND}" "-DMODULE=${MODULE}" "-DSCRATCH=${SCRATCH}"
        "-DCASE_FILE=${SCRATCH}/control.txt" -P "${CMAKE_CURRENT_LIST_FILE}"
    RESULT_VARIABLE status OUTPUT_VARIABLE out ERROR_VARIABLE out)
# CMake wraps a message where it likes; one space for every run of them.
string(REGEX REPLACE "[ \t\r\n]+" " " said "${out}")
if(status EQUAL 0 OR NOT said MATCHES "control\\.txt holds a control character")
    message("FAILED: a file that holds one of the reader's control characters is refused\n    It printed: ${out}")
    math(EXPR failures "${failures} + 1")
else()
    message("ok: a file that holds one of the reader's control characters is refused")
endif()

if(failures GREATER 0)
    message(FATAL_ERROR "source_lines: ${failures} of its ${cases} cases failed")
endif()
message("source_lines: all its ${cases} cases passed")
