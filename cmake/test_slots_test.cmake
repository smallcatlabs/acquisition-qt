# SPDX-License-Identifier: GPL-3.0-or-later

# Runs the reader of a scenario suite's test functions (cmake/test_slots.cmake)
# on suites it writes (cmake/check_cases.cmake, #617): the reader must give
# the test functions of a suite it can read, in the suite's order, and refuse
# each suite that holds a line or a heading it would otherwise pass over,
# since a slot passed over is a scenario that is compiled and never run.
#
# Invoked as a CTest test (cmake -P) with:
#   MODULE   cmake/test_slots.cmake
#   SCRATCH  a directory to write the cases' suites in
# and by itself for each case, with MODULE and
#   SUITE    the suite to read: its test functions are printed, or the
#            reader's refusal.

cmake_minimum_required(VERSION 3.31)
if(NOT DEFINED MODULE)
    message(FATAL_ERROR "test_slots cases: MODULE is not given")
endif()
if(DEFINED SUITE)
    include("${MODULE}")
    acq_read_test_slots("${SUITE}" slots)
    string(REPLACE ";" " " slots "${slots}")
    message("test functions: ${slots}.")
    return()
endif()
include("${CMAKE_CURRENT_LIST_DIR}/check_cases.cmake")
set(check -D "MODULE=${MODULE}" -D "SUITE=<case>/tst_suite.cpp" -P "${CMAKE_CURRENT_LIST_FILE}")

# A suite's file with `slots` as the lines under "private slots:" and `rest`
# as what follows the section in the class.
macro(suite slots rest)
    source(tst_suite.cpp
        "class SuiteTest : public QObject\n{\n    Q_OBJECT\nprivate slots:\n${slots}${rest}};\n")
endmacro()

set(not_read "is not read as a test function")
set(once "the file must have it once")

case("the test functions are given in the suite's order, without Qt Test's own slots")
suite("    void initTestCase();\n    void second();\n    void first();\n    void first_data();\n    void cleanup();\n" "")
accepted("test functions: second first.")

case("a comment between two slots hides neither, whatever its characters")
suite("    void first();\n    // network-redesign § 6 [and an unmatched bracket; with a semicolon\n\n    void second(); // after it\n" "")
accepted("test functions: first second.")

case("the section ends at the next access specifier")
suite("    void first();\n" "\nprivate:\n    void helper();\n    int m_count{0};\n")
accepted("test functions: first.")

case("line ends of two characters are read as one")
source(tst_suite.cpp
    "class SuiteTest : public QObject\r\n{\r\nprivate slots:\r\n    void first();\r\n    void second();\r\n};\r\n")
accepted("test functions: first second.")

case("a helper class with public slots is not the test class")
source(tst_suite.cpp
    "class Helper : public QObject\n{\npublic slots:\n    void handle();\n};\n\nclass SuiteTest : public QObject\n{\nprivate slots:\n    void first();\n};\n")
accepted("test functions: first.")

case("a slot with a body is refused, with its line")
suite("    void first();\n    void second() { QVERIFY(true); }\n" "")
refused("tst_suite.cpp: this line under \"private slots:\" ${not_read}" "void second() { QVERIFY(true); }")

case("a slot with an argument is refused")
suite("    void first(int row);\n" "")
refused("${not_read}" "void first(int row);")

case("a slot inside a condition of the preprocessor is refused")
suite("    void first();\n#ifdef Q_OS_MACOS\n    void second();\n#endif\n" "")
refused("${not_read}" "#ifdef Q_OS_MACOS")

case("a block comment under the heading is refused")
suite("    void first();\n    /* void second(); */\n" "")
refused("${not_read}")

case("a suite without the heading is refused")
source(tst_suite.cpp "class SuiteTest : public QObject\n{\npublic:\n    void first();\n};\n")
refused("${once}")

case("a suite with no test function is refused")
suite("    void initTestCase();\n    void first_data();\n" "")
refused("no test function is declared under \"private slots:\"")

case("a second section is refused")
suite("    void first();\n" "\nprivate:\n    int m_count{0};\n\nprivate slots:\n    void second();\n")
refused("${once}")

case("a second section whose heading has a comment after it is refused")
suite("    void first();\n" "\nprivate:\n    int m_count{0};\n\nprivate slots: // the login\n    void second();\n")
refused("${once}")

case("a second section headed private Q_SLOTS is refused")
suite("    void first();\n" "\nprivate:\n    int m_count{0};\n\nprivate Q_SLOTS:\n    void second();\n")
refused("${once}")

case("a second section whose heading is indented and spaced otherwise is refused")
suite("    void first();\n" "\nprivate:\n    int m_count{0};\n\n  private  slots :\n    void second();\n")
refused("${once}")

cases_done("test_slots")
