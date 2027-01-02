# SPDX-License-Identifier: GPL-3.0-or-later

# The source checks: the tests that need a checkout and nothing that is built
# (#1023). They are listed here and nowhere else, and this file has two
# readers.
#
# tests/CMakeLists.txt adds this directory, so every check here is a CTest
# entry of every build, and `ctest --preset dev` runs it with the suites.
#
# The directory is also a project of its own, which has no languages and so
# needs neither Qt nor a compiler:
#
#   cmake -S tests/source_checks -B build/source-checks
#   ctest --test-dir build/source-checks --parallel
#
# The required Linux job does that before it installs Qt ("Run the source
# checks" in .github/workflows/tests.yml), so a broken rule is reported in
# seconds, and is reported when the build fails.
#
# Both readers run the add_test calls below, so a check that is added here is
# in both, with one command. A check belongs here when its command names only
# files of the checkout, a directory under CMAKE_CURRENT_BINARY_DIR to write
# in, and what every CMake run has (CMAKE_COMMAND, the generator). One that
# names a target, a file the build generates or the build's own tests stays in
# tests/CMakeLists.txt: core_boundary, smoke_list_names, and filters_boundary
# for the symbols of its archive.
cmake_minimum_required(VERSION 3.31)
project(acquisition_source_checks LANGUAGES NONE)
enable_testing()

get_filename_component(repository "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)

# Four specs number their decisions from one, so a comment that cites a number
# says whose it is: its file declares a spec or the citation names one, and
# the number is a heading of that spec (#574).
add_test(NAME decision_citations
    COMMAND ${CMAKE_COMMAND}
        -D "SOURCE_DIR=${repository}"
        -P "${repository}/cmake/decision_citations.cmake")

# The checker is run on small trees of each rule's cases, which it must refuse
# or accept as the rule says.
add_test(NAME decision_citations_cases
    COMMAND ${CMAKE_COMMAND}
        -D "SOURCE_DIR=${repository}"
        -D "CHECKER=${repository}/cmake/decision_citations.cmake"
        -D "SCRATCH=${CMAKE_CURRENT_BINARY_DIR}/decision_citations_cases"
        -P "${repository}/cmake/decision_citations_test.cmake")

# The checks below that read sources as text are green on a tree that keeps
# their rules whether or not they still refuse anything. So each is given a
# directory of this build tree, CONTROL_DIR, and writes a small tree there
# that breaks each of its rules once: it must refuse that before it reads the
# real one (cmake/check_control.cmake, #617).

# The filter core must stay free of the UI (F19): the rule on what its
# sources include, which needs no archive. filters_boundary, in
# tests/CMakeLists.txt, runs the same script with the archive, for the rule on
# its symbols as well.
add_test(NAME filters_boundary_includes
    COMMAND ${CMAKE_COMMAND}
        "-DBOUNDARY=The filter core (Phase 5, D5)"
        -D "SOURCES_DIR=${repository}/src/filters"
        -D "CONTROL_DIR=${CMAKE_CURRENT_BINARY_DIR}/filters_boundary_includes_control"
        -P "${repository}/cmake/boundary_check.cmake")

# The refresh pipeline holds no request or reply of a rate-limited call
# (network-redesign D7, #573). FetchError carries Qt's error code, so
# <QNetworkReply> reaches the worker and the compiler cannot hold this.
add_test(NAME worker_network_boundary
    COMMAND ${CMAKE_COMMAND}
        -D "SOURCE_DIR=${repository}"
        -D "CONTROL_DIR=${CMAKE_CURRENT_BINARY_DIR}/worker_network_boundary_control"
        -P "${repository}/cmake/worker_network_boundary.cmake")

# glaze is reached only through util/json_glaze.h, and only from .cpp files
# (#476): a file that went around it would compile and use other JSON keys.
add_test(NAME glaze_boundary
    COMMAND ${CMAKE_COMMAND}
        -D "SOURCE_DIR=${repository}"
        -D "CONTROL_DIR=${CMAKE_CURRENT_BINARY_DIR}/glaze_boundary_control"
        -P "${repository}/cmake/glaze_boundary.cmake")

# The files of the sample of real replies are added, refreshed and retired, so
# no test names one of them; a test that asserts on a reply reads a scene (#557).
add_test(NAME payloads_boundary
    COMMAND ${CMAKE_COMMAND}
        -D "SOURCE_DIR=${repository}"
        -D "CONTROL_DIR=${CMAKE_CURRENT_BINARY_DIR}/payloads_boundary_control"
        -P "${repository}/cmake/payloads_boundary.cmake")

# This test holds cmake/mutex_definition.cmake (F78). It configures a small
# build with no languages (tests/fixtures/cmake/mutex_definition) in a
# directory of its own, with the generator of the build that runs it. The
# fixture is the F78 regression: a dependency added ahead of the module. The
# test passes only if the configure fails, names the dependency's directory
# and cites F78. The fixture writes the definition out for itself as well, so
# the test fails if the module's changes. What the module must accept is not
# tried here: the configure of the application's build is that case, on every
# platform.
add_test(NAME mutex_definition_refuses_a_dependency_added_before
    COMMAND ${CMAKE_COMMAND}
        -D "FIXTURE_DIR=${repository}/tests/fixtures/cmake/mutex_definition"
        -D "BINARY_DIR=${CMAKE_CURRENT_BINARY_DIR}/mutex_definition"
        -D "MODULE=${repository}/cmake/mutex_definition.cmake"
        -D "GENERATOR=${CMAKE_GENERATOR}"
        -D "MAKE_PROGRAM=${CMAKE_MAKE_PROGRAM}"
        -D "REFUSES=mutex_definition/dependency"
        -P "${repository}/cmake/mutex_definition_test.cmake")

# PRIVACY.md is shown by the Windows installer, which reads plain ASCII right
# on every system (cmake/privacy_policy_is_ascii.cmake, #960).
add_test(NAME privacy_policy_is_ascii
    COMMAND ${CMAKE_COMMAND}
        -D "FILE=${repository}/PRIVACY.md"
        -P "${repository}/cmake/privacy_policy_is_ascii.cmake")

# Under GitHub Actions the configure step refuses a Qt that is not the pinned
# one (#572). A configure that passes shows none of its refusals, so the rule
# is tried here on workflow files the test writes, and the script the
# workflows read the pin with is given the same files and must agree (not on
# Windows, where "bash" can be the launcher of WSL).
add_test(NAME qt_pin
    COMMAND ${CMAKE_COMMAND}
        -D "MODULE=${repository}/cmake/qt_pin.cmake"
        -D "SCRIPT=${repository}/.github/scripts/qt-version.sh"
        -D "WORKFLOW=${repository}/.github/workflows/tests.yml"
        -D "SCRATCH=${CMAKE_CURRENT_BINARY_DIR}/qt_pin"
        -P "${repository}/cmake/qt_pin_test.cmake")

# The script that cuts a real reply to the items named (#560) is tested by a
# script of its own, which cuts the scenes; and so is the script that writes
# a store's replies out with its names and notes replaced, by one that
# exports a store it makes; and the one that lists the items of the sample an
# export holds differently (#705). The script that watches the fetched libraries
# (#671) is tested on replies written down, without the network; its test
# also fails when a library in CMakeLists.txt is not pinned by commit with its
# tag in the comment. The script that writes the legacy reference dataset
# (#840) is tested beside it, in tools/legacy_dataset; its test also fails
# when the dataset the application carries is not what the script writes from
# data/legacy. The script that checks the dataset's retired modifiers against
# a RePoE export (#846) is tested there too, on game data written down. They
# need a Python interpreter and nothing that is built.
#
# The mutation check (tests/mutation) is run by hand, and the mutants and
# the baseline it is compared with are files that a change to src/ or to a
# test leaves behind without a word. `mutate.py --check` reads them against
# the tree as it is and builds nothing (#1022). What it refuses is planted in
# a small tree, once each, by its cases. mutate.py reads mutants.toml with
# tomllib, which Python has from 3.11.
#
# A scenario file (tests/scenarios) is read by the compiled runner, which
# stops at a file's first mistake. tests/scenario_lint.py reads every file
# against the driver's own tables and the keys AppSettings names, and runs
# nothing (#1025). It carries its control, as the checks above do: tables and
# files it writes itself, which hold each mistake once.
#
# Where CMake finds no Python, or one older than 3.11, the tests that need it
# are left out, and the configure says which. Under GitHub Actions it fails
# instead: a job that left them out would pass, and nobody would see them
# missing. GITHUB_ACTIONS is how the top-level CMakeLists.txt knows a job
# there too, for the Qt pin.
find_package(Python3 COMPONENTS Interpreter)
set(left_out "")
if(NOT Python3_Interpreter_FOUND)
    string(CONCAT left_out
        "No Python 3 interpreter found: the cut_replies, export_replies, "
        "stale_examples, watch_dependencies, legacy_dataset, legacy_retired_mods, "
        "scenario_lint, mutation_data and mutation_data_cases tests are not "
        "registered.")
elseif(Python3_VERSION VERSION_LESS 3.11)
    string(CONCAT left_out
        "Python ${Python3_VERSION} is older than 3.11: the mutation_data and "
        "mutation_data_cases tests are not registered.")
endif()
if(left_out AND "$ENV{GITHUB_ACTIONS}" STREQUAL "true")
    message(FATAL_ERROR "${left_out}\n"
        "Under GitHub Actions no test is left out for want of a Python: the job "
        "would pass without it (tests/source_checks/CMakeLists.txt).")
elseif(left_out)
    message(STATUS "${left_out}")
endif()
if(Python3_Interpreter_FOUND)
    add_test(NAME cut_replies
        COMMAND "${Python3_EXECUTABLE}" -I
            "${repository}/tests/test_cut_replies.py")
    add_test(NAME export_replies
        COMMAND "${Python3_EXECUTABLE}" -I
            "${repository}/tests/test_export_replies.py")
    add_test(NAME stale_examples
        COMMAND "${Python3_EXECUTABLE}" -I
            "${repository}/tests/test_stale_examples.py")
    add_test(NAME watch_dependencies
        COMMAND "${Python3_EXECUTABLE}" -I
            "${repository}/tests/test_watch_dependencies.py")
    add_test(NAME legacy_dataset
        COMMAND "${Python3_EXECUTABLE}" -I
            "${repository}/tools/legacy_dataset/test_build_legacy_dataset.py")
    add_test(NAME legacy_retired_mods
        COMMAND "${Python3_EXECUTABLE}" -I
            "${repository}/tools/legacy_dataset/test_check_retired_mods.py")
    add_test(NAME scenario_lint
        COMMAND "${Python3_EXECUTABLE}" -I
            "${repository}/tests/scenario_lint.py")
    if(NOT Python3_VERSION VERSION_LESS 3.11)
        add_test(NAME mutation_data
            COMMAND "${Python3_EXECUTABLE}" -I
                "${repository}/tests/mutation/mutate.py" --check)
        add_test(NAME mutation_data_cases
            COMMAND "${Python3_EXECUTABLE}" -I
                "${repository}/tests/mutation/test_mutate.py")
    endif()
endif()

# Where CMake finds no Python the tests above are left out, and under GitHub
# Actions that is an error. This configures this directory without Python,
# outside GitHub Actions and under it (cmake/source_checks_python_test.cmake).
add_test(NAME source_checks_without_python
    COMMAND ${CMAKE_COMMAND}
        -D "SOURCE_DIR=${CMAKE_CURRENT_LIST_DIR}"
        -D "BINARY_DIR=${CMAKE_CURRENT_BINARY_DIR}/source_checks_without_python"
        -D "GENERATOR=${CMAKE_GENERATOR}"
        -D "MAKE_PROGRAM=${CMAKE_MAKE_PROGRAM}"
        -P "${repository}/cmake/source_checks_python_test.cmake")
