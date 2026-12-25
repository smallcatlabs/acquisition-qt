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
# The reader decides which scenarios run and is green on the suites as they
# are whether or not it still refuses anything, so it carries a control
# (cmake/check_control.cmake, at the end of this file): when this file is
# included, before any suite is read, it reads suites it writes itself, one
# it must read whole and one for each thing above.
#
# The file is read whole and walked as text, never as a CMake list: a list
# joins lines at an unmatched square bracket (#606), and file(STRINGS) ends a
# line at a character outside ASCII, so a comment between two slots could
# hide the slots after it or come as a line that is no comment.

function(acq_read_test_slots path out_slots)
    _acq_test_slots("${path}" slots refusal)
    if(NOT refusal STREQUAL "")
        message(FATAL_ERROR "${refusal}")
    endif()
    set(${out_slots} "${slots}" PARENT_SCOPE)
endfunction()

# The reader itself: <refusal> is empty, or why the file is not read.
function(_acq_test_slots path out_slots out_refusal)
    set(${out_slots} "" PARENT_SCOPE)
    set(${out_refusal} "" PARENT_SCOPE)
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
        string(CONCAT refusal
            "${path}: the line \"private slots:\" is read as the start of the suite's test "
            "functions, and the file must have it once: the test class is the only class "
            "of a suite's file with private slots, in one section "
            "(cmake/test_slots.cmake says why).")
        set(${out_refusal} "${refusal}" PARENT_SCOPE)
        return()
    endif()
    string(LENGTH "${heading}" heading_length)
    math(EXPR begin "${first} + ${heading_length}")
    string(SUBSTRING "${text}" ${begin} -1 text)

    set(slots "")
    while(TRUE)
        string(FIND "${text}" "\n" line_end)
        if(line_end EQUAL -1)
            string(CONCAT refusal
                "${path}: the file ends under \"private slots:\", before the class does "
                "(cmake/test_slots.cmake).")
            set(${out_refusal} "${refusal}" PARENT_SCOPE)
            return()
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
            string(CONCAT refusal
                "${path}: this line under \"private slots:\" is not read as a test function:\n"
                "${line}\n"
                "Write a slot as \"void <name>();\" on a line of its own "
                "(cmake/test_slots.cmake says why).")
            set(${out_refusal} "${refusal}" PARENT_SCOPE)
            return()
        endif()
        set(slot "${CMAKE_MATCH_1}")
        if(NOT slot MATCHES "^(initTestCase|cleanupTestCase|init|cleanup)$|_data$")
            list(APPEND slots "${slot}")
        endif()
    endwhile()
    if(NOT slots)
        string(CONCAT refusal
            "${path}: no test function is declared under \"private slots:\" "
            "(cmake/test_slots.cmake).")
        set(${out_refusal} "${refusal}" PARENT_SCOPE)
        return()
    endif()
    set(${out_slots} "${slots}" PARENT_SCOPE)
endfunction()

# The control (cmake/check_control.cmake). One suite the reader must read
# whole, which has everything it reads past: line ends of two characters, a
# helper class with public slots, Qt Test's own slots and a function that
# gives a test its data, a comment with the characters a CMake list cannot
# hold (#606) and one outside ASCII, a comment after a slot, and members
# after the next access specifier. Then a suite for each thing it must
# refuse, the second section in each way its heading can be written.
block()
    set(CONTROL_DIR "${CMAKE_CURRENT_BINARY_DIR}/test_slots_control")
    include("${CMAKE_CURRENT_LIST_DIR}/check_control.cmake")

    string(CONCAT whole
        "class Helper : public QObject\n{\npublic slots:\n    void handle();\n};\n\n"
        "class SuiteTest : public QObject\n{\n    Q_OBJECT\nprivate slots:\n"
        "    void initTestCase();\n    void second();\n"
        "    // network-redesign § 6 [and an unmatched bracket; with a semicolon\n\n"
        "    void first(); // after it\n    void first_data();\n    void cleanup();\n"
        "\nprivate:\n    void helper();\n    int m_count{0};\n};\n")
    string(REPLACE "\n" "\r\n" whole "${whole}")
    acq_control_file(whole.cpp "${whole}")
    _acq_test_slots("${CONTROL_DIR}/whole.cpp" slots refusal)
    if(NOT slots STREQUAL "second;first")
        message(FATAL_ERROR
            "test_slots: the reader no longer reads the suite of its control "
            "(${CONTROL_DIR}/whole.cpp). Its test functions are second and first, and "
            "it gave \"${slots}\" ${refusal}\n"
            "so a pass on the real suites would mean nothing (cmake/check_control.cmake).")
    endif()

    # A suite with `slots` under the heading and `rest` after the section.
    function(_acq_test_slots_refuses name slots rest)
        acq_control_file(${name}.cpp
            "class SuiteTest : public QObject\n{\n    Q_OBJECT\nprivate slots:\n${slots}${rest}};\n")
        _acq_test_slots("${CONTROL_DIR}/${name}.cpp" read refusal)
        set(report "${report}\n${refusal}" PARENT_SCOPE)
    endfunction()
    set(report "")
    set(second "\nprivate:\n    int m_count{0};\n\n")
    _acq_test_slots_refuses(body "    void first();\n    void second() { QVERIFY(true); }\n" "")
    _acq_test_slots_refuses(argument "    void first(int row);\n" "")
    _acq_test_slots_refuses(condition
        "    void first();\n#ifdef Q_OS_MACOS\n    void second();\n#endif\n" "")
    _acq_test_slots_refuses(block_comment "    void first();\n    /* void second(); */\n" "")
    _acq_test_slots_refuses(no_function "    void initTestCase();\n    void first_data();\n" "")
    _acq_test_slots_refuses(second_section
        "    void first();\n" "${second}private slots:\n    void second();\n")
    _acq_test_slots_refuses(second_with_comment
        "    void first();\n" "${second}private slots: // the login\n    void second();\n")
    _acq_test_slots_refuses(second_q_slots
        "    void first();\n" "${second}private Q_SLOTS:\n    void second();\n")
    _acq_test_slots_refuses(second_spaced
        "    void first();\n" "${second}  private  slots :\n    void second();\n")
    acq_control_file(no_heading.cpp
        "class SuiteTest : public QObject\n{\npublic:\n    void first();\n};\n")
    _acq_test_slots("${CONTROL_DIR}/no_heading.cpp" read refusal)
    string(APPEND report "\n${refusal}")

    set(not_read "this line under \"private slots:\" is not read as a test function:\n")
    set(once "the line \"private slots:\" is read as the start")
    acq_control_refused("test_slots" "${report}"
        "/body.cpp: ${not_read}    void second() { QVERIFY(true); }"
        "/argument.cpp: ${not_read}    void first(int row);"
        "/condition.cpp: ${not_read}#ifdef Q_OS_MACOS"
        "/block_comment.cpp: ${not_read}    /* void second(); */"
        "/no_function.cpp: no test function is declared"
        "/second_section.cpp: ${once}"
        "/second_with_comment.cpp: ${once}"
        "/second_q_slots.cpp: ${once}"
        "/second_spaced.cpp: ${once}"
        "/no_heading.cpp: ${once}")
endblock()
