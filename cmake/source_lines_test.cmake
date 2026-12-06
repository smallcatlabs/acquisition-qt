# SPDX-License-Identifier: GPL-3.0-or-later

# Tries the line reader of the source checks (cmake/source_lines.cmake, #606)
# on files it writes: each line must come back as the file has it, whatever a
# CMake list would make of its characters, and what file(STRINGS) makes of a
# file must be what it was.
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

set(failures 0)
set(cases 0)
file(REMOVE_RECURSE "${SCRATCH}")

# reads(<case> <pattern, or empty for every line> <file's text> <line>...):
# the reader gives exactly these lines, in this order.
function(reads name pattern text)
    math(EXPR cases "${cases} + 1")
    set(cases "${cases}" PARENT_SCOPE)
    set(file "${SCRATCH}/${cases}.txt")
    file(WRITE "${file}" "${text}")
    if(pattern STREQUAL "")
        acq_read_source_lines("${file}" lines)
    else()
        acq_read_source_lines("${file}" lines "${pattern}")
    endif()
    set(wrong "")
    set(count 0)
    foreach(element IN LISTS lines)
        math(EXPR count "${count} + 1")
        acq_source_line("${element}" line)
        math(EXPR at "${count} + 2")
        if(at GREATER_EQUAL ARGC)
            set(wrong "it gave one line more, \"${line}\"")
            break()
        endif()
        if(NOT "${line}" STREQUAL "${ARGV${at}}")
            set(wrong "line ${count} came back as \"${line}\", not \"${ARGV${at}}\"")
            break()
        endif()
    endforeach()
    math(EXPR wanted "${ARGC} - 3")
    if(wrong STREQUAL "" AND NOT count EQUAL wanted)
        set(wrong "it gave ${count} lines of ${wanted}")
    endif()
    if(wrong STREQUAL "")
        message("ok: ${name}")
    else()
        message("FAILED: ${name}\n    ${wrong}")
        math(EXPR failures "${failures} + 1")
        set(failures "${failures}" PARENT_SCOPE)
    endif()
endfunction()

reads("plain lines" ""
    "one\ntwo\n" "one" "two")
reads("a file whose last line has no line end" ""
    "one\ntwo" "one" "two")
reads("a semicolon does not split a line" ""
    "int a = 0; int b = 0;\nnext\n" "int a = 0; int b = 0;" "next")
reads("an unmatched opening square bracket does not join a line to the next" ""
    "#include <QString> // [\n#include <QWidget>\n" "#include <QString> // [" "#include <QWidget>")
reads("an unmatched closing square bracket does not join a line to the next" ""
    "#include <QString> // ]\n#include <QWidget>\n" "#include <QString> // ]" "#include <QWidget>")
reads("square brackets that close lines later join nothing" ""
    "int a[\n  3\n];\nnext\n" "int a[" "  3" "];" "next")
reads("blanks at a line's ends are kept" ""
    "  one\t\n\t two \n" "  one\t" "\t two ")
reads("a variable's reference is text" ""
    "\${SOURCE_DIR} and \$ENV{HOME} and @x@\n" "\${SOURCE_DIR} and \$ENV{HOME} and @x@")
reads("a backslash inside a line is a character of it" ""
    "a\\b \\n\nnext\n" "a\\b \\n" "next")

# With a pattern, only the lines it matches, and it reads the line as the
# file has it.
reads("only the lines a pattern matches are given" "^#include"
    "// [\n#include <a> // ]\nint x;\n#include <b>\n" "#include <a> // ]" "#include <b>")
reads("a pattern reads a square bracket and a semicolon as the file has them" "\\[0\\];$"
    "a[0];\nb(0);\n" "a[0];")

# What file(STRINGS) makes of a file, which the checks have always read.
string(ASCII 239 187 191 byte_order_mark)
reads("a byte order mark that begins the file is no part of line one" "^#include"
    "${byte_order_mark}#include <a>\ntwo\n" "#include <a>")
if(NOT CMAKE_HOST_WIN32)
    # Not on Windows, where CMake writes a text file's line ends its own way.
    reads("a line end of two characters ends a line as one does" ""
        "one\r\ntwo\r\n" "one" "two")
endif()
reads("a line that ends with a backslash comes joined to the next, a semicolon between them" ""
    "#define A \\\n  1\nnext\n" "#define A ;  1" "next")

if(failures GREATER 0)
    message(FATAL_ERROR "source_lines: ${failures} of its ${cases} cases failed")
endif()
message("source_lines: all its ${cases} cases passed")
