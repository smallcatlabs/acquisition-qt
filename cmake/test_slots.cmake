# SPDX-License-Identifier: GPL-3.0-or-later

# Gives the test functions of a suite, read from the suite's own source.
#
# A scenario suite runs each test function in a process of its own, so CTest
# has an entry for each (acq_add_scenario_test in tests/CMakeLists.txt). The
# names were once written a second time there, and a scenario declared in
# the suite and left out of that list was compiled and never run: nothing
# reports a test that is not registered. So the suite's source is the one
# place a scenario is named, and the entries are made from it.
#
#   acq_read_test_slots(<path> <slots>)
#       <slots> becomes the list of the suite's test functions, in the order
#       the file declares them.
#
# Qt Test runs the private slots of the test class that take no argument,
# but for initTestCase, cleanupTestCase, init and cleanup, and for the
# functions that give a test its data (<name>_data). This reads the same
# from the text, which .clang-format keeps in one shape: under the line
# "private slots:", to the next access specifier or the end of the class,
# each line "void <name>();" is a slot.
#
# A reader that passed over what it did not know would bring the fault back:
# a slot written some other way would be left out, and nobody told. So it
# refuses instead, and the configure fails, when
#   - a line under "private slots:" is anything but a slot written that way,
#     a comment (//) or blank: a slot with a body, or one inside #if, is
#     written as the others are, with its condition in its body;
#   - the file has "private slots:" twice, or not at all: the test class is
#     the only class of a suite's file with private slots, since nothing
#     here says which of two would be the test class. A second heading
#     written another way counts as one: with a comment after it, with other
#     blanks, or as "private Q_SLOTS:";
#   - no test function is found.
#
# The file is read whole and walked as text, never as a CMake list: a list
# joins lines at an unmatched square bracket (#606), and file(STRINGS) ends a
# line at a character outside ASCII, so a comment between two slots could
# hide the slots after it or come as a line that is no comment.

function(acq_read_test_slots path out_slots)
    file(READ "${path}" text)
    string(REPLACE "\r" "" text "${text}")
    set(heading "\nprivate slots:\n")
    string(FIND "${text}" "${heading}" first)
    # Every way of writing the heading is counted, so that a second section
    # whose heading the line above does not find is refused, and not passed
    # over with the slots under it.
    set(rest "${text}")
    set(headings 0)
    while(rest MATCHES "\n[ \t]*private[ \t]+(slots|Q_SLOTS)[ \t]*:")
        math(EXPR headings "${headings} + 1")
        string(FIND "${rest}" "${CMAKE_MATCH_0}" at)
        string(LENGTH "${CMAKE_MATCH_0}" length)
        math(EXPR at "${at} + ${length}")
        string(SUBSTRING "${rest}" ${at} -1 rest)
    endwhile()
    if(first EQUAL -1 OR NOT headings EQUAL 1)
        message(FATAL_ERROR
            "${path}: the line \"private slots:\" is read as the start of the suite's test "
            "functions, and the file must have it once: the test class is the only class "
            "of a suite's file with private slots, in one section "
            "(cmake/test_slots.cmake says why).")
    endif()
    string(LENGTH "${heading}" heading_length)
    math(EXPR begin "${first} + ${heading_length}")
    string(SUBSTRING "${text}" ${begin} -1 text)

    set(slots "")
    while(TRUE)
        string(FIND "${text}" "\n" line_end)
        if(line_end EQUAL -1)
            message(FATAL_ERROR
                "${path}: the file ends under \"private slots:\", before the class does "
                "(cmake/test_slots.cmake).")
        endif()
        string(SUBSTRING "${text}" 0 ${line_end} line)
        math(EXPR next "${line_end} + 1")
        string(SUBSTRING "${text}" ${next} -1 text)

        string(STRIP "${line}" stripped)
        if(stripped STREQUAL "" OR stripped MATCHES "^//")
            continue()
        endif()
        # The end of the class, or the next access specifier.
        if(line MATCHES "^}|^[A-Za-z_]+( [A-Za-z_]+)?:$")
            break()
        endif()
        if(NOT line MATCHES "^[ \t]+void ([A-Za-z_][A-Za-z0-9_]*)\\(\\);([ \t]*//.*)?$")
            message(FATAL_ERROR
                "${path}: this line under \"private slots:\" is not read as a test function:\n"
                "${line}\n"
                "Write a slot as \"void <name>();\" on a line of its own "
                "(cmake/test_slots.cmake says why).")
        endif()
        set(slot "${CMAKE_MATCH_1}")
        if(NOT slot MATCHES "^(initTestCase|cleanupTestCase|init|cleanup)$|_data$")
            list(APPEND slots "${slot}")
        endif()
    endwhile()
    if(NOT slots)
        message(FATAL_ERROR
            "${path}: no test function is declared under \"private slots:\" "
            "(cmake/test_slots.cmake).")
    endif()
    set(${out_slots} "${slots}" PARENT_SCOPE)
endfunction()
