# SPDX-License-Identifier: GPL-3.0-or-later

# Reads a source file line by line, for the checks that read sources as text
# (#606).
#
# A CMake list cannot hold a source line as it is: a semicolon splits it, and
# an unmatched square bracket, or a backslash at its end, joins it to the
# lines after it. file(STRINGS) gives such a list, and a check that walked it
# took a line with an unmatched square bracket and the lines after it for one
# line, and read one include of them.
#
# So the file is read whole, those four characters are replaced by control
# characters, and only then is it split into lines. An element of the list is
# a line in that spelling: nothing in it means anything to a list, and it is
# not yet the line.
#
#   acq_read_source_lines(<path> <lines>)
#       <lines> becomes the list, an element for each line of the file, the
#       empty ones too, so an element's place, counted from one, is its
#       line's number. A file that ends with a line end has an empty element
#       last. A byte order mark that begins the file is no part of its first
#       line, as a compiler reads it and as file(STRINGS) did. Stops with an
#       error when the file holds one of the control characters, which no
#       source does.
#
#   acq_source_line(<element> <line>)
#       <line> becomes the line as the file has it, without its line end
#       (file(READ) has already dropped a carriage return before one).
#       Read it quoted ("${line}", or by its name in if()), and append it to
#       a string, never to a list.
#
#   foreach(element IN LISTS lines)   # IN LISTS keeps the empty lines
#       math(EXPR number "${number} + 1")
#       acq_source_line("${element}" line)
#
# A pattern that holds none of the four characters, and no class that could
# match one, matches an element exactly when it matches the line, so a check
# may pass over the elements such a pattern does not match before it asks
# for the line.

string(ASCII 1 _acq_semicolon)
string(ASCII 2 _acq_open_bracket)
string(ASCII 3 _acq_close_bracket)
string(ASCII 4 _acq_backslash)
string(ASCII 239 187 191 _acq_byte_order_mark)

function(acq_read_source_lines path out_lines)
    file(READ "${path}" content)
    string(FIND "${content}" "${_acq_byte_order_mark}" at)
    if(at EQUAL 0)
        string(LENGTH "${_acq_byte_order_mark}" length)
        string(SUBSTRING "${content}" ${length} -1 content)
    endif()
    if(content MATCHES "[${_acq_semicolon}${_acq_open_bracket}${_acq_close_bracket}${_acq_backslash}]")
        message(FATAL_ERROR "${path} holds a control character (one of the first four), so it cannot be read line by line")
    endif()
    string(REPLACE "\\" "${_acq_backslash}" content "${content}")
    string(REPLACE ";" "${_acq_semicolon}" content "${content}")
    string(REPLACE "[" "${_acq_open_bracket}" content "${content}")
    string(REPLACE "]" "${_acq_close_bracket}" content "${content}")
    string(REPLACE "\n" ";" content "${content}")
    set(${out_lines} "${content}" PARENT_SCOPE)
endfunction()

function(acq_source_line element out_line)
    string(REPLACE "${_acq_semicolon}" ";" element "${element}")
    string(REPLACE "${_acq_open_bracket}" "[" element "${element}")
    string(REPLACE "${_acq_close_bracket}" "]" element "${element}")
    string(REPLACE "${_acq_backslash}" "\\" element "${element}")
    set(${out_line} "${element}" PARENT_SCOPE)
endfunction()
