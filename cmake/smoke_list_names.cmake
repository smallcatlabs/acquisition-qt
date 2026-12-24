# SPDX-License-Identifier: GPL-3.0-or-later

# Keeps the tests the release smoke list names in existence (#570).
#
# RELEASE.md, "The smoke list", holds ten numbered steps and says under each
# which tests run it: a scenario file, written as CTest names it
# (scenario.starts-with-cached-items, for
# tests/scenarios/regular/starts-with-cached-items.scenario), or a test
# function, written suite::function
# (tst_applogin::browserLoginStoresTheTokenAndLogsIn). A test that is renamed,
# removed or moved out of tests/scenarios/regular would leave the list
# pointing at nothing, and nobody would be told. So:
#
#   1. RELEASE.md has the section "## The smoke list", and the lines of it
#      that begin with a number and a full stop are its steps: 1 to 10, once
#      each and in order;
#   2. every step says **Covered:** or **By hand:**, and a **Covered:** line
#      names at least one test;
#   3. every name is a test CTest runs. CTest is asked what the tests of the
#      build directory are (ctest --show-only=json-v1). A name
#      scenario.<file> is good when CTest has a test of that name and has not
#      disabled it: tests/CMakeLists.txt makes one for each file of
#      tests/scenarios/regular, and for no other, so a file moved to
#      tests/scenarios/diagnostic is no longer one. A name suite::function is
#      good when CTest has, and has not disabled (the DISABLED property),
#        - a test suite.function: a scenario, which CTest runs in a process
#          of its own; or
#        - a test suite, which runs the suite whole, and function is one of
#          the test functions the suite lists when that test's command is run
#          with -functions (Qt Test's own list of what it runs).
#
# Nothing is read from the text of tests/CMakeLists.txt or of a suite, where
# a registration or a slot can be commented out and still be found: what is
# registered is what CTest answers, and what a suite runs is what its
# executable answers. So the check needs the tests built, and the environment
# a test runs in.
#
# This shows that a test is registered and not disabled; it does not see what
# a particular run leaves out, by a filter on ctest's command line or in a
# preset. Nor does it show that a test does what its step says: that is read
# from the test, by whoever changes the list or the test.
#
# Every violation names the step and the rule. Every name in the section is
# checked, the one in its introduction too.
#
# The check also prints, without failing, the scenarios CTest runs that no
# step names, so that a scenario written for a step and left out of the list
# is seen. It does so for the scenario files, and for the two suites that run
# on the real application, tst_appsmoke and tst_applogin, whether or not a
# step names one of their scenarios: their names are written below, since
# nothing CTest answers says which suites those are. Only a name under one of
# the ten steps counts there, not the example in the introduction.
#
# Asking CTest leaves the log of a run of no test in the build directory's
# Testing/Temporary/LastTest.log. The ctest run this check is part of writes
# its own log there when it ends.
#
# Invoked as a CTest test (cmake -P), with the environment
# tests/CMakeLists.txt gives every test, and with:
#   SOURCE_DIR  the repository root
#   BUILD_DIR   the build directory whose tests CTest is asked for
#   CTEST       the ctest to ask
#   CONFIG      the configuration to ask about, where the build directory
#               holds several (optional)

foreach(given SOURCE_DIR BUILD_DIR CTEST)
    if(NOT ${given})
        message(FATAL_ERROR
            "smoke_list_names.cmake: ${given} is not given. Pass -D SOURCE_DIR=<the repository root> -D BUILD_DIR=<the build directory> -D CTEST=<ctest>: a name is checked against the tests that ctest has in that build directory, and without them nothing is checked")
    endif()
endforeach()

set(title "The smoke list")
set(heading "## ${title}")
set(step_count 10)
set(function_pattern "tst_[a-z0-9_]+::[A-Za-z0-9_]+")
set(file_pattern "scenario\\.[a-z0-9]+(-[a-z0-9]+)*")
set(name_pattern "(${function_pattern}|${file_pattern})")
set(example "scenario.starts-with-cached-items for a scenario file, tst_applogin::browserLoginStoresTheTokenAndLogsIn for a test function")
# The suites that run on the real application, for the report at the end.
set(application_suites tst_appsmoke tst_applogin)

# The section, as one text that begins with the newline before its first
# line. It is never made a list: its lines hold semicolons and brackets.
file(READ "${SOURCE_DIR}/RELEASE.md" release)
string(REPLACE "\r" "" release "${release}")
string(FIND "\n${release}" "\n${heading}\n" heading_at)
if(heading_at EQUAL -1)
    message(FATAL_ERROR
        "RELEASE.md has no section \"${heading}\": the smoke list is read under that heading, and without it no name is checked")
endif()
string(LENGTH "${heading}" heading_length)
math(EXPR body_at "${heading_at} + ${heading_length}")
string(SUBSTRING "${release}" ${body_at} -1 section)
string(FIND "${section}" "\n## " next_heading_at)
if(NOT next_heading_at EQUAL -1)
    string(SUBSTRING "${section}" 0 ${next_heading_at} section)
endif()

# The steps: every line of the section that begins with a number and a full
# stop, whatever the number.
string(REGEX MATCHALL "\n[0-9]+\\. " numbered "${section}")
string(REGEX REPLACE "[^0-9;]" "" numbers "${numbered}")
set(expected "")
foreach(number RANGE 1 ${step_count})
    list(APPEND expected ${number})
endforeach()
if(NOT numbers STREQUAL expected)
    set(wrong "")
    foreach(number ${expected})
        set(times 0)
        foreach(found ${numbers})
            if(found STREQUAL number)
                math(EXPR times "${times} + 1")
            endif()
        endforeach()
        if(times EQUAL 0)
            list(APPEND wrong "step ${number} is not there")
        elseif(times GREATER 1)
            list(APPEND wrong "${times} lines are numbered ${number}")
        endif()
    endforeach()
    set(others "${numbers}")
    list(REMOVE_ITEM others ${expected})
    list(REMOVE_DUPLICATES others)
    foreach(other ${others})
        list(APPEND wrong "a line is numbered ${other}")
    endforeach()
    if(NOT wrong)
        set(wrong "the steps are out of order")
    endif()
    list(JOIN numbers ", " numbers_said)
    list(JOIN wrong "\n  " wrong_said)
    if(NOT numbers)
        set(numbers_said "none")
    endif()
    message(FATAL_ERROR
        "RELEASE.md, \"${title}\": the lines that begin with a number and a full stop are its steps, 1 to ${step_count}, once each and in order. Those lines are numbered: ${numbers_said}\n  ${wrong_said}\nA step added or taken away changes step_count in cmake/smoke_list_names.cmake with the list.")
endif()

# The text of each step: from its number to the next step's. The last step
# ends where the list does, at the first line after it that is neither
# empty nor indented.
foreach(number RANGE 1 ${step_count})
    string(FIND "${section}" "\n${number}. " step_${number}_at)
endforeach()
foreach(number RANGE 1 ${step_count})
    math(EXPR following "${number} + 1")
    if(number LESS step_count)
        math(EXPR length "${step_${following}_at} - ${step_${number}_at}")
        string(SUBSTRING "${section}" ${step_${number}_at} ${length} step_${number})
    else()
        string(SUBSTRING "${section}" ${step_${number}_at} -1 rest)
        string(REGEX MATCH "^\n[^\n]*(\n([ \t][^\n]*)?)*" step_${number} "${rest}")
        string(LENGTH "${step_${number}}" length)
        string(SUBSTRING "${rest}" ${length} -1 after_the_steps)
    endif()
endforeach()
string(SUBSTRING "${section}" 0 ${step_1_at} before_the_steps)

# What CTest has in the build directory.
set(asking "${CTEST}" --show-only=json-v1)
if(CONFIG)
    list(APPEND asking -C "${CONFIG}")
endif()
execute_process(
    COMMAND ${asking}
    WORKING_DIRECTORY "${BUILD_DIR}"
    RESULT_VARIABLE asked
    OUTPUT_VARIABLE inventory
    ERROR_VARIABLE complaint
    TIMEOUT 120)
list(JOIN asking " " asking_said)
if(NOT asked EQUAL 0)
    message(FATAL_ERROR
        "smoke_list_names.cmake: could not ask CTest for the tests of ${BUILD_DIR}: \"${asking_said}\" ended with \"${asked}\"\n${complaint}")
endif()
string(JSON ctest_count ERROR_VARIABLE unreadable LENGTH "${inventory}" tests)
if(unreadable)
    message(FATAL_ERROR
        "smoke_list_names.cmake: \"${asking_said}\" in ${BUILD_DIR} did not answer with a list of tests: ${unreadable}")
endif()
if(ctest_count EQUAL 0)
    message(FATAL_ERROR
        "smoke_list_names.cmake: CTest has no test in ${BUILD_DIR} (\"${asking_said}\"): there is nothing to check a name against. BUILD_DIR is the build directory, where ctest is run")
endif()
string(JSON tests GET "${inventory}" tests)

# The tests CTest runs, by name, each with its place in CTest's answer
# (ctest_places, in step with ctest_names); and the tests it has and does not
# run, because their DISABLED property is set.
math(EXPR last_test "${ctest_count} - 1")
set(ctest_names "")
set(ctest_places "")
set(disabled_names "")
foreach(index RANGE ${last_test})
    string(JSON entry GET "${tests}" ${index})
    string(JSON name GET "${entry}" name)
    set(disabled FALSE)
    string(JSON property_count ERROR_VARIABLE no_properties LENGTH "${entry}" properties)
    if(NOT no_properties AND property_count GREATER 0)
        math(EXPR last_property "${property_count} - 1")
        foreach(property RANGE ${last_property})
            string(JSON property_name GET "${entry}" properties ${property} name)
            if(property_name MATCHES "^DISABLED$")
                string(JSON disabled GET "${entry}" properties ${property} value)
            endif()
        endforeach()
    endif()
    if(disabled)
        list(APPEND disabled_names "${name}")
    else()
        list(APPEND ctest_names "${name}")
        list(APPEND ctest_places ${index})
    endif()
endforeach()
list(LENGTH disabled_names disabled_count)

set(violations "")
set(checked "")
set(named_in_a_step "")
set(file_count 0)
set(scenario_count 0)
set(function_count 0)
set(parts "")
foreach(number RANGE 1 ${step_count})
    list(APPEND parts ${number})
endforeach()
foreach(part before_the_steps ${parts} after_the_steps)
    if(part MATCHES "^[0-9]+$")
        set(where "step ${part}")
        set(text "${step_${part}}")

        string(FIND "${text}" "**Covered:**" covered_at)
        string(FIND "${text}" "**By hand:**" by_hand_at)
        if(covered_at EQUAL -1 AND by_hand_at EQUAL -1)
            list(APPEND violations
                "${where}\n    a step says what covers it: **Covered:** with the tests, or **By hand:**")
        endif()
        if(NOT covered_at EQUAL -1)
            string(SUBSTRING "${text}" ${covered_at} -1 covered)
            string(FIND "${covered}" "**By hand:**" covered_end)
            if(NOT covered_end EQUAL -1)
                string(SUBSTRING "${covered}" 0 ${covered_end} covered)
            endif()
            string(REGEX MATCHALL "${name_pattern}" covering "${covered}")
            list(LENGTH covering covering_count)
            if(covering_count EQUAL 0)
                list(APPEND violations
                    "${where}\n    its **Covered:** line names no test: a test is written ${example}")
            endif()
        endif()
    else()
        set(where "the text around the steps")
        set(text "${${part}}")
    endif()

    string(REGEX MATCHALL "${name_pattern}" names "${text}")
    foreach(named ${names})
        list(FIND checked "${named}" checked_at)
        list(APPEND checked "${named}")
        if(part MATCHES "^[0-9]+$")
            list(APPEND named_in_a_step "${named}")
        endif()

        # A scenario file: CTest names its test as the list does.
        if(named MATCHES "^scenario\\.(.+)$")
            set(file "${CMAKE_MATCH_1}")
            list(FIND ctest_names "${named}" file_at)
            list(FIND disabled_names "${named}" disabled_at)
            if(NOT file_at EQUAL -1)
                if(checked_at EQUAL -1)
                    math(EXPR file_count "${file_count} + 1")
                endif()
            elseif(NOT disabled_at EQUAL -1)
                list(APPEND violations
                    "${where}: ${named}\n    CTest has the test ${named} and does not run it: it is disabled (its DISABLED property)")
            else()
                list(APPEND violations
                    "${where}: ${named}\n    CTest has no test ${named}: it has one for each file of tests/scenarios/regular, and ${file}.scenario is not there")
            endif()
            continue()
        endif()
        string(REGEX MATCH "^(.+)::(.+)$" unused "${named}")
        set(suite "${CMAKE_MATCH_1}")
        set(test "${CMAKE_MATCH_2}")

        # A scenario: a test of CTest's own.
        list(FIND ctest_names "${suite}.${test}" scenario_at)
        if(NOT scenario_at EQUAL -1)
            if(checked_at EQUAL -1)
                math(EXPR scenario_count "${scenario_count} + 1")
            endif()
            continue()
        endif()
        list(FIND disabled_names "${suite}.${test}" disabled_at)
        if(NOT disabled_at EQUAL -1)
            list(APPEND violations
                "${where}: ${named}\n    CTest has the test ${suite}.${test} and does not run it: it is disabled (its DISABLED property)")
            continue()
        endif()

        list(FIND ctest_names "${suite}" suite_place)
        if(suite_place EQUAL -1)
            list(FIND disabled_names "${suite}" disabled_at)
            set(of_the_suite ${ctest_names} ${disabled_names})
            list(FILTER of_the_suite INCLUDE REGEX "^${suite}\\.")
            if(NOT disabled_at EQUAL -1)
                list(APPEND violations
                    "${where}: ${named}\n    CTest has the test ${suite} and does not run it: it is disabled (its DISABLED property)")
            elseif(of_the_suite)
                list(APPEND violations
                    "${where}: ${named}\n    CTest runs ${suite} one scenario to a test, and has no test ${suite}.${test}")
            else()
                list(APPEND violations
                    "${where}: ${named}\n    CTest has no test ${suite}.${test} and no test ${suite}")
            endif()
            continue()
        endif()
        list(GET ctest_places ${suite_place} suite_at)

        # A test function of a suite CTest runs whole. The suite is asked for
        # its test functions once, with the command CTest runs it with.
        if(NOT DEFINED functions_of_${suite})
            set(command "")
            string(JSON argument_count ERROR_VARIABLE no_command LENGTH "${tests}" ${suite_at} command)
            if(NOT no_command AND argument_count GREATER 0)
                math(EXPR last_argument "${argument_count} - 1")
                foreach(index RANGE ${last_argument})
                    string(JSON argument GET "${tests}" ${suite_at} command ${index})
                    list(APPEND command "${argument}")
                endforeach()
            endif()
            set(functions_of_${suite} "")
            if(NOT command)
                set(refusal_of_${suite} "CTest has the test ${suite} and gives no command for it")
            else()
                execute_process(
                    COMMAND ${command} -functions
                    RESULT_VARIABLE listed
                    OUTPUT_VARIABLE listing
                    ERROR_VARIABLE listing
                    TIMEOUT 120)
                string(REPLACE "\r" "" listing "\n${listing}\n")
                string(STRIP "${listing}" listing_said)
                list(JOIN command " " command_said)
                if(NOT listed EQUAL 0)
                    set(refusal_of_${suite}
                        "\"${command_said} -functions\" ended with \"${listed}\": ${listing_said}")
                elseif(NOT listing MATCHES "\n[A-Za-z0-9_]+\\(\\)\n")
                    set(refusal_of_${suite}
                        "\"${command_said} -functions\" listed no test function: ${listing_said}")
                else()
                    set(refusal_of_${suite} "")
                    set(functions_of_${suite} "${listing}")
                endif()
            endif()
        endif()
        if(refusal_of_${suite})
            list(APPEND violations
                "${where}: ${named}\n    the suite could not be asked for its test functions: ${refusal_of_${suite}}")
            continue()
        endif()
        string(FIND "${functions_of_${suite}}" "\n${test}()\n" function_at)
        if(function_at EQUAL -1)
            list(APPEND violations
                "${where}: ${named}\n    CTest runs ${suite} whole, and ${test} is not a test function of it (the suite's own list, -functions)")
            continue()
        endif()
        if(checked_at EQUAL -1)
            math(EXPR function_count "${function_count} + 1")
        endif()
    endforeach()
endforeach()

if(violations)
    list(JOIN violations "\n  " report)
    message(FATAL_ERROR
        "RELEASE.md, \"${title}\", names its tests as scenario.<file> or suite::function, and each is a test CTest runs in ${BUILD_DIR}:\n  ${report}")
endif()
list(LENGTH checked name_count)
if(name_count EQUAL 0)
    message(FATAL_ERROR
        "RELEASE.md, \"${title}\", names no test at all: a test is written ${example}")
endif()

# Not a failure: the scenario files CTest runs, and the scenarios it runs of
# the suites that run on the real application, that no step names.
set(files "${ctest_names}")
list(FILTER files INCLUDE REGEX "^scenario\\.")
list(LENGTH files files_count)
set(unnamed "${files}")
if(named_in_a_step)
    list(REMOVE_ITEM unnamed ${named_in_a_step})
endif()
list(LENGTH unnamed unnamed_count)
list(TRANSFORM unnamed REPLACE "^scenario\\." "")
list(JOIN unnamed ", " unnamed_said)
if(files_count EQUAL 0)
    message(STATUS "scenario files: CTest runs none")
elseif(unnamed)
    message(STATUS "scenario files: ${unnamed_count} of the ${files_count} CTest runs (tests/scenarios/regular) are named in no step: ${unnamed_said}")
else()
    message(STATUS "scenario files: each of the ${files_count} CTest runs is named in a step")
endif()
foreach(suite ${application_suites})
    set(of_the_suite "${ctest_names}")
    list(FILTER of_the_suite INCLUDE REGEX "^${suite}\\.")
    list(LENGTH of_the_suite suite_count)
    set(unnamed "")
    foreach(name ${of_the_suite})
        string(REPLACE "${suite}." "${suite}::" as_named "${name}")
        list(FIND named_in_a_step "${as_named}" named_at)
        if(named_at EQUAL -1)
            string(REPLACE "${suite}." "" scenario "${name}")
            list(APPEND unnamed "${scenario}")
        endif()
    endforeach()
    list(LENGTH unnamed unnamed_count)
    list(JOIN unnamed ", " unnamed_said)
    if(suite_count EQUAL 0)
        message(STATUS "${suite}: CTest runs no scenario of it")
    elseif(unnamed)
        message(STATUS "${suite}: ${unnamed_count} of the ${suite_count} scenarios CTest runs are named in no step: ${unnamed_said}")
    else()
        message(STATUS "${suite}: each of the ${suite_count} scenarios CTest runs is named in a step")
    endif()
endforeach()

list(REMOVE_DUPLICATES checked)
list(LENGTH checked test_count)
if(disabled_count EQUAL 0)
    set(disabled_said "none of them disabled")
else()
    set(disabled_said "${disabled_count} of them disabled and counted as not run")
endif()
message(STATUS "The smoke list in RELEASE.md names ${test_count} tests (${name_count} names, ${step_count} steps), checked against the ${ctest_count} tests CTest has in ${BUILD_DIR}, ${disabled_said}: ${file_count} are scenario files, ${scenario_count} are scenarios of a suite, each a test of CTest's own, and ${function_count} are test functions of a suite it runs whole.")
