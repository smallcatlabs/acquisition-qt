# SPDX-License-Identifier: GPL-3.0-or-later

# `acquisition --report-crashes on|off` (#960), run as the Windows installer
# runs it: the application stores the choice made at installation in its
# settings and ends, having started nothing else.
#
#   cmake -D ACQUISITION=<acquisition> -D OUT=<a directory to write in>
#         -P report_crashes_option.cmake

foreach(name ACQUISITION OUT)
    if(NOT DEFINED ${name})
        message(FATAL_ERROR "report_crashes_option.cmake: ${name} is not set")
    endif()
endforeach()
file(REMOVE_RECURSE "${OUT}")
file(MAKE_DIRECTORY "${OUT}")
# A first installation: the data directory is not there yet.
set(data "${OUT}/data")

function(run expected_code)
    execute_process(COMMAND "${ACQUISITION}" ${ARGN} --data-dir "${data}"
        OUTPUT_VARIABLE printed
        ERROR_VARIABLE said
        RESULT_VARIABLE code
        TIMEOUT 60)
    if(NOT code EQUAL expected_code)
        message(FATAL_ERROR
            "acquisition ${ARGN} ended with ${code}, not ${expected_code}.\n"
            "Standard output:\n${printed}\nStandard error:\n${said}")
    endif()
    set(printed "${printed}" PARENT_SCOPE)
    set(said "${said}" PARENT_SCOPE)
endfunction()

# The settings file holds the line, once.
function(expect_stored line)
    file(READ "${data}/settings.ini" settings)
    string(REPLACE "\r" "" settings "${settings}")
    string(REGEX MATCHALL "(^|\n)report_crashes=[^\n]*" found "${settings}")
    list(LENGTH found count)
    if(NOT count EQUAL 1 OR NOT settings MATCHES "(^|\n)${line}\n")
        message(FATAL_ERROR "settings.ini does not hold `${line}` once:\n${settings}")
    endif()
endfunction()

# Off, where nothing is yet: the directory is made and the choice stored. It
# says nothing, and nothing else of the application has started: no log, no
# crash reporter, no lock left behind, no store.
run(0 --report-crashes off)
expect_stored("report_crashes=false")
if(NOT "${printed}${said}" STREQUAL "")
    message(FATAL_ERROR "`--report-crashes off` said something:\n${printed}\n${said}")
endif()
file(GLOB left RELATIVE "${data}" "${data}/*")
if(NOT left STREQUAL "settings.ini")
    message(FATAL_ERROR "`--report-crashes off` left more than the settings: ${left}")
endif()

# On again.
run(0 --report-crashes on)
expect_stored("report_crashes=true")

# What else the settings hold is kept.
file(WRITE "${data}/settings.ini" "[General]\naccount=someone\nreport_crashes=true\ntheme=dark\n")
run(0 --report-crashes off)
expect_stored("report_crashes=false")
file(READ "${data}/settings.ini" settings)
foreach(kept "account=someone" "theme=dark")
    if(NOT settings MATCHES "(^|\n)${kept}\r?\n")
        message(FATAL_ERROR "`--report-crashes off` lost `${kept}`:\n${settings}")
    endif()
endforeach()

# A value that is neither is refused on standard error, with the status of a
# command line that is not understood, and the settings stay as they were.
run(2 --report-crashes maybe)
if(NOT said MATCHES "^acquisition: --report-crashes takes `on` or `off`, not `maybe`\r?\n$")
    message(FATAL_ERROR "Standard error of `--report-crashes maybe`:\n${said}")
endif()
expect_stored("report_crashes=false")
