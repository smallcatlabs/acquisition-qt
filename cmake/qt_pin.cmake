# SPDX-License-Identifier: GPL-3.0-or-later

# A job on GitHub Actions builds with the pinned Qt (#572).
#
# The Qt version is written on one line: the QT_VERSION line of
# .github/workflows/tests.yml (BUILD.md, "Release Packaging").
# acq_check_qt_pin() stops the configure step unless the Qt that was found is
# that version. The top-level CMakeLists.txt calls it under GitHub Actions,
# so every job there builds with the pinned Qt, whatever installed its Qt. It
# reads the line of the checkout and takes nothing from the environment: a
# step can change what it compares with only by changing that line.
#
# The workflows read the same line with .github/scripts/qt-version.sh. CMake
# cannot call that script, since on a Windows runner "bash" can be the
# launcher of WSL, so this is a second reader, with the same rule: the file
# has one line that begins, after spaces only, with "QT_VERSION:", and what
# follows it, after spaces only, is a version x.y.z and nothing more. Each
# refuses a file it cannot read so, and each refuses a line the other
# refuses (a quoted version, a comment after it, a tab), so the two never
# read different versions from one file. file(READ) leaves out a carriage
# return that ends a line, and the script leaves it out too. The qt_pin test
# (cmake/qt_pin_test.cmake) gives both the same files and compares. A change
# to the rule here is a change to it there.
#
#   acq_check_qt_pin(<found version> <workflow file>)
function(acq_check_qt_pin found workflow)
    set(pin "That line pins the Qt of every job on GitHub Actions (BUILD.md, \"Release Packaging\").")
    if(NOT EXISTS "${workflow}")
        message(FATAL_ERROR
            "There is no ${workflow} to read the QT_VERSION line of.\n"
            "${pin} The workflows of this repository build a checkout, which has the file.")
    endif()

    # CMake's regular expressions know the start of the text, not of a line,
    # so every line is given a newline before it.
    file(READ "${workflow}" text)
    set(text "\n${text}")
    string(REGEX MATCHALL "\n *QT_VERSION:" lines "${text}")
    list(LENGTH lines count)
    if(NOT count EQUAL 1)
        message(FATAL_ERROR "Expected one QT_VERSION: line in ${workflow}, found ${count}.\n${pin}")
    endif()

    # What follows that "QT_VERSION:" and spaces, to the end of its line. It is
    # cut out by position, which leaves every character as it is:
    # string(REGEX MATCH) gives a match that ends in a semicolon without the
    # semicolon (CMake 4.3), and stops with an error when its match is empty
    # (CMake 3.31), which that of "^ +" never is.
    string(FIND "${text}" "${lines}" at)
    string(LENGTH "${lines}" length)
    math(EXPR at "${at} + ${length}")
    string(SUBSTRING "${text}" ${at} -1 pinned)
    string(FIND "${pinned}" "\n" end)
    string(SUBSTRING "${pinned}" 0 ${end} pinned)
    string(REGEX MATCH "^ +" spaces "${pinned}")
    string(LENGTH "${spaces}" length)
    string(SUBSTRING "${pinned}" ${length} -1 pinned)
    if(NOT "${pinned}" MATCHES "^[0-9]+\\.[0-9]+\\.[0-9]+$")
        string(REPLACE "\r" "\\r" pinned "${pinned}")
        string(REPLACE "\t" "\\t" pinned "${pinned}")
        message(FATAL_ERROR
            "The QT_VERSION line of ${workflow} does not give a version x.y.z (got '${pinned}').\n${pin}")
    endif()

    if(NOT "${found}" STREQUAL "${pinned}")
        if(Qt6_DIR)
            set(where " in ${Qt6_DIR}")
        endif()
        message(FATAL_ERROR
            "This job found Qt ${found}${where}, and the pinned Qt is ${pinned}: "
            "the QT_VERSION line of ${workflow}.\n"
            "${pin} It is the Qt to build with, whatever installed the one that was found.")
    endif()
endfunction()
