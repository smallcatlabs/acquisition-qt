# SPDX-License-Identifier: GPL-3.0-or-later

# Gives a source's lines to the checks that read sources as text (#606).
#
# file(STRINGS) reads a file as CMake reads text, and gives its lines as a
# CMake list. A list cannot hold a source line as it is: an unmatched square
# bracket in a line, opening or closing, joins it to the lines after it. A
# check that walked the list took such a line and the lines after it for one
# line, and read one include of them.
#
# The reader is not the fault, so it stays: what file(STRINGS) makes of a
# file's encoding, its byte order mark and its line ends is what the checks
# have always read. Only its list is taken apart here before it is walked.
# file(STRINGS) writes a semicolon of a line as "\;", so any other semicolon
# parts two lines; the lines' own semicolons and the square brackets are
# replaced by control characters, which file(STRINGS) never gives (a line
# ends at one). What is left is a list of lines in that spelling: nothing in
# an element means anything to a list, and it is not yet the line.
#
#   acq_read_source_lines(<path> <lines> [<regex>])
#       <lines> becomes the list, an element for each line of the file, or
#       for each line the pattern matches. file(STRINGS) applies the pattern,
#       to the line as the file has it.
#
#   acq_source_line(<element> <line>)
#       <line> becomes the line as the file has it. Read it quoted
#       ("${line}", or by its name in if()), and append it to a string,
#       never to a list.
#
#   foreach(element IN LISTS lines)
#       acq_source_line("${element}" line)
#
# Two things are as they were, and as a list walked whole had them. A line
# that ends with a backslash comes joined to the next, a semicolon where the
# backslash and the line end were: "\;" is all there is to tell a line's
# semicolon by. (A compiler joins the two as well.) And an element's place is
# not its line's number.

string(ASCII 1 _acq_semicolon)
string(ASCII 2 _acq_open_bracket)
string(ASCII 3 _acq_close_bracket)

function(acq_read_source_lines path out_lines)
    if(ARGC GREATER 2)
        file(STRINGS "${path}" text REGEX "${ARGV2}")
    else()
        file(STRINGS "${path}" text)
    endif()
    string(REPLACE "\;" "${_acq_semicolon}" text "${text}")
    string(REPLACE "[" "${_acq_open_bracket}" text "${text}")
    string(REPLACE "]" "${_acq_close_bracket}" text "${text}")
    set(${out_lines} "${text}" PARENT_SCOPE)
endfunction()

function(acq_source_line element out_line)
    string(REPLACE "${_acq_semicolon}" ";" element "${element}")
    string(REPLACE "${_acq_open_bracket}" "[" element "${element}")
    string(REPLACE "${_acq_close_bracket}" "]" element "${element}")
    set(${out_line} "${element}" PARENT_SCOPE)
endfunction()
