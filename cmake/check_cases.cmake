# SPDX-License-Identifier: GPL-3.0-or-later

# What the case tests of the source checks share (#617).
#
# A check that reads the tree is one test, run on the tree as it is, and it
# is green there whether or not it still refuses anything. So each check has
# a case test beside it (cmake/<check>_test.cmake): it writes small trees,
# one for each thing the check must refuse and some it must accept, runs the
# check on each, and compares what the check said.
#
# The files of a case are written from strings of the case test. They are
# never files of the checkout, where a source that breaks a rule on purpose
# would fail the check itself.
#
# A case test includes this file, having set
#   SCRATCH  a directory to write the cases' trees in (it is emptied first)
# and sets, before the first verdict and again whenever it changes,
#   check    the arguments CMake is given to run the check on a case's tree;
#            <case> in them stands for the tree's directory
#
#   case(<name>)           begins a case, with an empty tree of its own:
#                          case_dir is its directory
#   source(<path> <text>)  writes a file of the case's tree
#   refused(<text>...)     the check refuses the tree, and prints each text
#   accepted(<text>...)    the check accepts the tree, and prints each text
#   cases_done(<what>)     ends the test: it fails if a case did
#
# A text is compared with every run of blanks and line ends taken as one
# space, on both sides: CMake wraps a message where it likes. Each text is
# read as its own argument, never as an element of a list, so it may hold a
# semicolon or a square bracket.
#
# The verdicts count in the scope that calls them, and a case is the caller's:
# call these at the top level of the case test, or from a macro of it, never
# from a function.

if(NOT DEFINED SCRATCH)
    message(FATAL_ERROR "The case tests: SCRATCH is not given")
endif()

set(cases 0)
set(failures 0)
set(failed "")
file(REMOVE_RECURSE "${SCRATCH}")

function(case name)
    math(EXPR cases "${cases} + 1")
    file(MAKE_DIRECTORY "${SCRATCH}/${cases}")
    set(cases "${cases}" PARENT_SCOPE)
    set(case_name "${name}" PARENT_SCOPE)
    set(case_dir "${SCRATCH}/${cases}" PARENT_SCOPE)
endfunction()

function(source path text)
    file(WRITE "${case_dir}/${path}" "${text}")
endfunction()

macro(_cases_run)
    if(NOT DEFINED check)
        message(FATAL_ERROR "The case tests: `check` is not set")
    endif()
    string(REPLACE "<case>" "${case_dir}" _command "${check}")
    execute_process(
        COMMAND "${CMAKE_COMMAND}" ${_command}
        RESULT_VARIABLE status OUTPUT_VARIABLE out ERROR_VARIABLE out)
    string(REGEX REPLACE "[ \t\r\n]+" " " said "${out}")
endmacro()

# Sets `wrong` when the check did not print one of the texts its caller, a
# function, was given. The texts are that function's ARGV0, ARGV1 and so on:
# ARGN is a list, and would split a text at a semicolon.
macro(_cases_said)
    if(wanted GREATER 0)
        math(EXPR _last "${wanted} - 1")
        foreach(_index RANGE 0 ${_last})
            string(REGEX REPLACE "[ \t\r\n]+" " " want "${ARGV${_index}}")
            string(FIND "${said}" "${want}" at)
            if(at EQUAL -1)
                set(wrong "the check did not say \"${want}\"")
                break()
            endif()
        endforeach()
    endif()
endmacro()

macro(_cases_judge)
    if(NOT wrong STREQUAL "")
        string(REPLACE "\n" "\n    | " out "${out}")
        message("FAILED: ${case_name}\n    ${wrong}. It printed:\n    | ${out}")
        math(EXPR failures "${failures} + 1")
        set(failures "${failures}" PARENT_SCOPE)
        set(failed "${failed}\n  ${case_name}" PARENT_SCOPE)
    else()
        message("ok: ${case_name}")
    endif()
endmacro()

function(refused)
    set(wanted ${ARGC})
    _cases_run()
    set(wrong "")
    if(status EQUAL 0)
        set(wrong "the check accepted the tree")
    else()
        _cases_said()
    endif()
    _cases_judge()
endfunction()

function(accepted)
    set(wanted ${ARGC})
    _cases_run()
    set(wrong "")
    if(NOT status EQUAL 0)
        set(wrong "the check refused the tree")
    else()
        _cases_said()
    endif()
    _cases_judge()
endfunction()

function(cases_done what)
    if(cases EQUAL 0)
        message(FATAL_ERROR "${what}: no case was tried")
    endif()
    if(failures GREATER 0)
        message(FATAL_ERROR "${what}: ${failures} of its ${cases} cases failed:${failed}")
    endif()
    message("${what}: all its ${cases} cases passed")
endfunction()
