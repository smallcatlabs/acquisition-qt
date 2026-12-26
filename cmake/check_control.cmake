# SPDX-License-Identifier: GPL-3.0-or-later

# The control of a check that reads the tree (#617).
#
# Such a check is one test, run on the tree as it is, and it is green there
# whether or not it still refuses anything. So each check carries a control:
# before it reads the tree it reads a small tree it writes itself, which
# breaks each of its rules once, with the function it then reads the real
# tree with, and it must refuse everything planted there. A check that has
# stopped seeing (a pattern that matches nothing, a reader that drops lines)
# fails by itself, on every run and on every platform.
#
# The control shows that each rule still refuses. It does not show what a
# rule accepts: an exception widened too far passes it. A change to a rule is
# proved in the pull request that makes it, by planting the violation in the
# tree by hand and seeing the check fail.
#
# The control tree is written from strings of the check, into the build tree.
# Its files are never files of the checkout, where a source that breaks a
# rule on purpose would fail the check itself. A file is written over the one
# an earlier run left; nothing is deleted.
#
# A check includes this file, having been given
#   CONTROL_DIR  a directory of its own, in the build tree
#
#   acq_control_file(<path> <text>)
#       writes a file of the control tree.
#   acq_control_refused(<check> <report> <planted>...)
#       fails unless <report>, what the check found in the control tree,
#       holds every <planted>: the part of a finding that names what was
#       planted. Each is read as its own argument, so it may hold a semicolon
#       or a square bracket.

if(NOT DEFINED CONTROL_DIR OR CONTROL_DIR STREQUAL "")
    message(FATAL_ERROR "CONTROL_DIR is not given: a directory of the build "
        "tree for the check's control (cmake/check_control.cmake)")
endif()

function(acq_control_file path text)
    file(WRITE "${CONTROL_DIR}/${path}" "${text}")
endfunction()

function(acq_control_refused check report)
    if(ARGC LESS 3)
        message(FATAL_ERROR "${check}: its control plants nothing")
    endif()
    math(EXPR last "${ARGC} - 1")
    foreach(index RANGE 2 ${last})
        string(FIND "${report}" "${ARGV${index}}" at)
        if(at EQUAL -1)
            message(FATAL_ERROR
                "${check}: the check no longer refuses what its control plants "
                "(${CONTROL_DIR}). It did not find\n"
                "  ${ARGV${index}}\n"
                "so it has stopped seeing, and a pass on the real tree would "
                "mean nothing (cmake/check_control.cmake). Of the control it "
                "found:${report}")
        endif()
    endforeach()
endfunction()
