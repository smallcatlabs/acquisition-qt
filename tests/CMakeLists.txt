# SPDX-License-Identifier: GPL-3.0-or-later
# Decisions: M2

# With GCC and Clang, test code is compiled without optimization, in every
# configuration. A suite is run once after it is compiled, and what it spends
# its time in is the application's libraries, which keep the configuration's
# flags: at -O3 the larger suites spent two thirds of their compile time or
# more in the optimizer, to shorten a run of a second. So the suites, and the
# tools beside them, compile as they do in a Debug build, with the
# configuration's other flags (NDEBUG among them) as they were.
#
# The flags are taken out of this directory's CMAKE_CXX_FLAGS_<CONFIG>, with
# which every target made in this file is compiled; in those variables every
# flag that begins -O is one of optimization. Debug has none. What a user
# gives in CMAKE_CXX_FLAGS or CXXFLAGS is not looked at, so a build that
# defines _FORTIFY_SOURCE there, which needs optimization, keeps the -O it
# gave.
#
# Not with cl: there the optimizer is not what a suite costs. The Windows
# pull-request job compiled this directory's 82 objects, 73 of them without
# /O2 and /Ob2, in 395 s, four at a time; with those flags, seven earlier
# runs took 3.3 to 5.8 s an object, which is 270 to 475 s for as many
# (#812). Were it tried again, the flags would have to be taken out as
# here, not followed by /Od, which cl warns of on every command line.
if(NOT MSVC)
    foreach(config IN ITEMS RELEASE RELWITHDEBINFO MINSIZEREL)
        string(REGEX MATCHALL "(^| )-O[^ ]*" _acq_optimization_${config}
            "${CMAKE_CXX_FLAGS_${config}}")
        string(REGEX REPLACE "(^| )-O[^ ]*" "" CMAKE_CXX_FLAGS_${config}
            "${CMAKE_CXX_FLAGS_${config}}")
    endforeach()
endif()

# Gives a target of this file the configuration's optimization back: for what
# measures. The harnesses below are run by hand in a Release build, and their
# rows are judged against the budgets of items-pipeline M2 and M3, so they
# and everything of this directory they link (the test support libraries) are
# compiled as the application is.
function(_acq_keep_optimization target)
    foreach(config IN ITEMS RELEASE RELWITHDEBINFO MINSIZEREL)
        foreach(flag IN LISTS _acq_optimization_${config})
            string(STRIP "${flag}" flag)
            target_compile_options(${target} PRIVATE "$<$<CONFIG:${config}>:${flag}>")
        endforeach()
    endforeach()
endfunction()

# The test support libraries: the fixtures the suites, the benchmarks and the
# hand-run tools share, compiled once (#476). A fixture's header declares it
# and its .cpp file here defines it, so that a suite that uses a fixture does
# not compile the fixture's body, or the JSON library under it, again.
#
# There are two, as there are two libraries under test: acq_testsupport_core
# reaches no further than acquisition_core, and the suites that need no widget
# are compiled against it alone (acq_add_test(... GUILESS) below);
# acq_testsupport adds the fixtures that build windows.
qt_add_library(acq_testsupport_core STATIC
    cruciblerecords.cpp
    cruciblerecords.h
    logcapture.cpp
    logcapture.h
    testfixtures.cpp
    testfixtures.h
    transcriptchanges.cpp
    transcriptchanges.h
)
target_link_libraries(acq_testsupport_core PUBLIC acquisition_core Qt6::Test)

qt_add_library(acq_testsupport STATIC
    priceeditordriver.cpp
    priceeditordriver.h
    viewtranscript.cpp
    viewtranscript.h
)
target_link_libraries(acq_testsupport PUBLIC acq_testsupport_core acquisition_gui)

foreach(library acq_testsupport_core acq_testsupport)
    acq_first_party(${library})
    _acq_keep_optimization(${library})
    target_include_directories(${library} PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
endforeach()

# Every suite (tst_*.cpp) is compiled into this one executable, which runs the
# suite its first argument names: `acq_tests tst_search [Qt Test arguments]`
# (testsuite.h). In a sanitized tree it is every executable ctest runs (the
# app tests below are left out there), so the sanitizer job
# (.github/workflows/sanitizers.yml) builds this target, and the `acquisition`
# app, which must never be built sanitized, is not built at all.
qt_add_executable(acq_tests testrunner.cpp)
acq_first_party(acq_tests)
target_link_libraries(acq_tests PRIVATE acq_testsupport)

# The suites that need no widget (GUILESS below) are compiled here, against
# the core library alone, and their objects go into acq_tests. Qt Widgets is
# not among what this target links, so its headers are not on these suites'
# include path and <QTest> leaves its widget support out: such a suite is
# cheaper to compile, and cannot come to need a window unnoticed.
qt_add_library(acq_tests_guiless OBJECT)
acq_first_party(acq_tests_guiless)
target_link_libraries(acq_tests_guiless PRIVATE acq_testsupport_core)
target_sources(acq_tests PRIVATE $<TARGET_OBJECTS:acq_tests_guiless>)

function(_acq_test_environment out_var)
    # QT_FORCE_STDERR_LOGGING: on Windows, Qt Test sends its stdout lines
    # (PASS, FAIL!, Totals) to OutputDebugString when the process has no
    # console window, and a process ctest starts on a CI runner has none. The
    # log then named a failed suite but not the function (#534). Set on every
    # platform so that the environment is the same everywhere.
    set(test_environment "QT_QPA_PLATFORM=offscreen" "QT_FORCE_STDERR_LOGGING=1")
    if(TARGET Qt6::QSQLiteDriverPlugin)
        list(APPEND test_environment
            "QT_PLUGIN_PATH=$<TARGET_FILE_DIR:Qt6::QSQLiteDriverPlugin>/..")
    endif()
    set(${out_var} "${test_environment}" PARENT_SCOPE)
endfunction()

# On Windows the test executables need the Qt DLLs on PATH. CI gets this from
# install-qt-action; a plain local shell does not, and every test would fail
# with 0xc0000135 (DLL not found). Prepending is a no-op when Qt is already
# on PATH.
function(_acq_test_dll_path test_name)
    if(WIN32)
        set_property(TEST ${test_name} APPEND PROPERTY ENVIRONMENT_MODIFICATION
            "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    endif()
endfunction()

# One CTest entry, running acq_tests with the arguments given.
function(_acq_add_ctest test_name)
    add_test(NAME ${test_name} COMMAND acq_tests ${ARGN})
    _acq_test_environment(test_environment)
    set_tests_properties(${test_name} PROPERTIES
        ENVIRONMENT "${test_environment}")
    _acq_test_dll_path(${test_name})
endfunction()

# Adds a suite's source: to acq_tests_guiless when the suite was added with
# GUILESS, to acq_tests otherwise. Sets ${out_args} to the arguments left.
function(_acq_add_suite_source name out_args)
    set(arguments ${ARGN})
    if("GUILESS" IN_LIST arguments)
        list(REMOVE_ITEM arguments GUILESS)
        target_sources(acq_tests_guiless PRIVATE ${name}.cpp)
    else()
        target_sources(acq_tests PRIVATE ${name}.cpp)
    endif()
    set(${out_args} "${arguments}" PARENT_SCOPE)
endfunction()

# Adds the suite ${name}.cpp to acq_tests and registers it with CTest as
# ${name}; the file ends with its registration line (testsuite.h). GUILESS
# after the name is for a suite that registers with ACQ_TEST_GUILESS_MAIN or
# ACQ_TEST_SCENARIO_MAIN and includes no widget: it is compiled without Qt
# Widgets (acq_tests_guiless above).
function(acq_add_test name)
    _acq_add_suite_source(${name} unused ${ARGN})
    _acq_add_ctest(${name} ${name})
endfunction()

# Adds a suite and registers each named scenario as its OWN CTest invocation
# (network-redesign phase 5, verification §6): each shutdown proof
# intentionally leaves detached QCoro frames and forbids any event-loop turn
# after owner destruction, so exactly one destructive scenario may run per
# process. The suite registers with ACQ_TEST_SCENARIO_MAIN, so the runner
# passes the single slot-name argument to QTest::qExec (and rejects any other
# count), and `acq_tests ${name} <scenario>` runs only that slot. GUILESS is
# as for acq_add_test.
function(acq_add_scenario_test name)
    _acq_add_suite_source(${name} scenarios ${ARGN})
    foreach(scenario ${scenarios})
        _acq_add_ctest(${name}.${scenario} ${name} ${scenario})
    endforeach()
endfunction()

# Hand-run measurement harnesses, not tests: ctest does not run them, but the
# default build compiles them, so a change that breaks one fails the build
# instead of rotting unseen. They reuse the test fakes and the deterministic
# dataset generator, so they live here. Run them by hand in a Release build.
# Not on Windows: they measure with POSIX calls (getrusage) and have never
# been built there, so the Windows build leaves them out of `all`; the Linux
# pull-request job and a macOS build still compile them.
#   m2m2_benchmark: the M2-M2 harness (items-pipeline M2, stage 4).
#   m3_holdpoint_benchmark: the M3 hold-point harness (items-pipeline M3,
#     working rule 3): the conditional budget rows at S3-S5 and the S7 gate's
#     model-side rows, with the spike presets.
#   m1m2_benchmark: the M1-M2 harness (items-pipeline M2, D10): the
#     batch-submit QueueUpdated burst vs status-widget frame time.
foreach(benchmark m2m2_benchmark m3_holdpoint_benchmark m1m2_benchmark)
    qt_add_executable(${benchmark} ${benchmark}.cpp)
    acq_first_party(${benchmark})
    _acq_keep_optimization(${benchmark})
    target_include_directories(${benchmark} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_link_libraries(${benchmark} PRIVATE acq_testsupport)
    if(WIN32)
        set_target_properties(${benchmark} PROPERTIES EXCLUDE_FROM_ALL TRUE)
    endif()
endforeach()

# What reading the game data costs at start (#551): reads a directory of the
# RePoE files named on the command line and builds the game data from them,
# with and without the mods. Hand-run like the harnesses above, compiled by
# the default build and left out of it on Windows for the same reasons. It
# needs nothing of the tests or the GUI, so it links the core alone, which
# keeps a Release build for it short.
qt_add_executable(gamedata_benchmark gamedata_benchmark.cpp)
acq_first_party(gamedata_benchmark)
_acq_keep_optimization(gamedata_benchmark)
target_link_libraries(gamedata_benchmark PRIVATE acquisition_core)
if(WIN32)
    set_target_properties(gamedata_benchmark PROPERTIES EXCLUDE_FROM_ALL TRUE)
endif()

# The live capture (#378): builds the real Application on a data directory in
# which the user has logged in and refreshes one league against the real API.
# Not a test: ctest never runs it, because it talks to the live API under the
# project's identity. The default build compiles it so it cannot rot unseen,
# on Windows too: the Windows pull-request job builds it (#379).
qt_add_executable(live_capture live_capture.cpp)
acq_first_party(live_capture)
target_include_directories(live_capture PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(live_capture PRIVATE acq_testsupport)
# It looks at this source tree's branch before it runs (tests/liveguards.h).
target_compile_definitions(live_capture PRIVATE ACQ_SOURCE_DIR="${acquisition_SOURCE_DIR}")

# The mod-match census (#265, #296): runs the mod matching over real RePoE
# stat translation files named on the command line. Not a test; build
# explicitly with --target modmatch_census.
qt_add_executable(modmatch_census EXCLUDE_FROM_ALL modmatch_census.cpp)
target_include_directories(modmatch_census PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(modmatch_census PRIVATE acquisition_core)

# The game data the payload corpus needs (#246): cuts the excerpt in
# fixtures/payloads-repoe from a directory of RePoE files and shows that the
# excerpt gives the same items as the whole. Not a test: it needs the whole
# game data, which is not in the repository. The default build compiles it,
# as it does live_capture.
qt_add_executable(corpus_gamedata corpus_gamedata.cpp)
acq_first_party(corpus_gamedata)
target_include_directories(corpus_gamedata PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
# The GUI library for the tooltip text (ui/itemtooltiptext), which is free
# of widgets but kept with the rest of src/ui.
target_link_libraries(corpus_gamedata PRIVATE acq_testsupport)

# The audit (#560): reads every reply of a directory that
# tests/export_replies.py wrote, as the application reads them, and prints
# what it found. Not a test: it needs a store's replies and the whole game
# data, neither of which is in the repository. The default build compiles it,
# as it does corpus_gamedata. What it does is in corpusaudit.cpp, in a test
# support library, so that its suite and tst_golden run the same code on
# replies that are in the repository: the library that reaches the GUI
# library, for the tooltip text, as corpus_gamedata does.
target_sources(acq_testsupport PRIVATE corpusaudit.cpp corpusaudit.h)
qt_add_executable(corpus_audit corpus_audit.cpp)
acq_first_party(corpus_audit)
target_include_directories(corpus_audit PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(corpus_audit PRIVATE acq_testsupport)
acq_add_test(tst_corpusaudit GUILESS)

# Four specs number their decisions from one, so a comment that cites a number
# says whose it is: its file declares a spec or the citation names one, and
# the number is a heading of that spec (#574).
add_test(NAME decision_citations
    COMMAND ${CMAKE_COMMAND}
        -D "SOURCE_DIR=${acquisition_SOURCE_DIR}"
        -P "${acquisition_SOURCE_DIR}/cmake/decision_citations.cmake")

# The checker is run on small trees of each rule's cases, which it must refuse
# or accept as the rule says.
add_test(NAME decision_citations_cases
    COMMAND ${CMAKE_COMMAND}
        -D "SOURCE_DIR=${acquisition_SOURCE_DIR}"
        -D "CHECKER=${acquisition_SOURCE_DIR}/cmake/decision_citations.cmake"
        -D "SCRATCH=${CMAKE_CURRENT_BINARY_DIR}/decision_citations_cases"
        -P "${acquisition_SOURCE_DIR}/cmake/decision_citations_test.cmake")

# The filter core must stay free of the UI (F19). A STATIC archive has
# no link step, so this cannot be left to target_link_libraries.
add_test(NAME filters_boundary
    COMMAND ${CMAKE_COMMAND}
        "-DBOUNDARY=The filter core (Phase 5, D5)"
        -D "SOURCES_DIR=${acquisition_SOURCE_DIR}/src/filters"
        -D "ARCHIVE=$<TARGET_FILE:acquisition_filters>"
        -P "${acquisition_SOURCE_DIR}/cmake/boundary_check.cmake")
add_dependencies(acq_tests acquisition_filters)

# The checks that read sources walk a file's lines, each as the file has it
# (#606): the reader is tried on lines a CMake list would split or join.
add_test(NAME source_lines
    COMMAND ${CMAKE_COMMAND}
        -D "MODULE=${acquisition_SOURCE_DIR}/cmake/source_lines.cmake"
        -D "SCRATCH=${CMAKE_CURRENT_BINARY_DIR}/source_lines"
        -P "${acquisition_SOURCE_DIR}/cmake/source_lines_test.cmake")

# Both boundary tests above and below are green on a tree that keeps the
# rules whether or not the check still refuses anything, so the check is run
# on small trees of each thing it must refuse (#617). The same holds for the
# other checks that read sources: each has its cases beside it.
add_test(NAME boundary_check_cases
    COMMAND ${CMAKE_COMMAND}
        -D "CHECKER=${acquisition_SOURCE_DIR}/cmake/boundary_check.cmake"
        -D "SCRATCH=${CMAKE_CURRENT_BINARY_DIR}/boundary_check_cases"
        -P "${acquisition_SOURCE_DIR}/cmake/boundary_check_test.cmake")

# The refresh pipeline holds no request or reply of a rate-limited call
# (network-redesign D7, #573). FetchError carries Qt's error code, so
# <QNetworkReply> reaches the worker and the compiler cannot hold this.
add_test(NAME worker_network_boundary
    COMMAND ${CMAKE_COMMAND}
        -D "SOURCE_DIR=${acquisition_SOURCE_DIR}"
        -P "${acquisition_SOURCE_DIR}/cmake/worker_network_boundary.cmake")
add_test(NAME worker_network_boundary_cases
    COMMAND ${CMAKE_COMMAND}
        -D "CHECKER=${acquisition_SOURCE_DIR}/cmake/worker_network_boundary.cmake"
        -D "SCRATCH=${CMAKE_CURRENT_BINARY_DIR}/worker_network_boundary_cases"
        -P "${acquisition_SOURCE_DIR}/cmake/worker_network_boundary_test.cmake")

# The core library must stay free of the UI as well (#299): its sources may
# not include a widget header or a header of the GUI library, and its archive
# asks for no widget symbols. Nor may they include a header of the legacy
# importer (#302), which a build may leave out. The lists are the targets'
# own sources, and the legacy sources are listed whether or not the library is
# built.
file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/core_boundary_sources.txt"
    CONTENT "$<JOIN:$<FILTER:$<TARGET_PROPERTY:acquisition_core,SOURCES>,INCLUDE,^src/.*\\.(h|cpp)$>,\n>\n")
set(_acq_legacy_headers ${ACQ_LEGACY})
list(FILTER _acq_legacy_headers INCLUDE REGEX "\\.h$")
list(JOIN _acq_legacy_headers "\n" _acq_legacy_headers)
file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/core_forbidden_headers.txt"
    CONTENT "$<JOIN:$<FILTER:$<TARGET_PROPERTY:acquisition_gui,SOURCES>,INCLUDE,^src/.*\\.h$>,\n>\n${_acq_legacy_headers}\n")
# Nor may it link Qt Widgets (check 3 of cmake/boundary_check.cmake). CMake
# writes the answers when it generates, a file for each configuration. A
# target is asked whether QT_WIDGETS_LIB, which Qt6::Widgets gives whatever
# links it, is among the definitions it is compiled with or among those it
# hands on: acquisition_core is asked, and each entry of its link list. Only
# a target can be asked, and every entry is a target's name today, so any
# other entry is written down as refused, which fails the test. The list as
# CMake holds it when it generates is written too, so that an entry that
# joins it after this file has read it is not passed over. The same question
# goes to Qt6::Widgets itself, whose answer must be 1: were it not, the check
# would see nothing.
function(_acq_links_widgets out_var target)
    set(built "$<IN_LIST:QT_WIDGETS_LIB,$<TARGET_PROPERTY:${target},COMPILE_DEFINITIONS>>")
    set(hands_on
        "$<IN_LIST:QT_WIDGETS_LIB,$<TARGET_PROPERTY:${target},INTERFACE_COMPILE_DEFINITIONS>>")
    set(${out_var} "$<OR:${built},${hands_on}>" PARENT_SCOPE)
endfunction()
get_target_property(_acq_core_libraries acquisition_core LINK_LIBRARIES)
list(REMOVE_DUPLICATES _acq_core_libraries)
_acq_links_widgets(answer acquisition_core)
set(_acq_core_links "asked acquisition_core ${answer}\n")
foreach(library IN LISTS _acq_core_libraries)
    if(TARGET "${library}")
        _acq_links_widgets(answer "${library}")
        string(APPEND _acq_core_links "asked ${library} ${answer}\n")
    else()
        # Written as it is read: "$<" becomes "$" and an expression that
        # gives "<", so the generator does not evaluate the entry.
        string(REPLACE "$<" "$$<1:<>" library "${library}")
        string(APPEND _acq_core_links "refused ${library}\n")
    endif()
endforeach()
string(APPEND _acq_core_links
    "linked $<JOIN:$<TARGET_PROPERTY:acquisition_core,LINK_LIBRARIES>,\nlinked >\n")
file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/core_boundary_links-$<CONFIG>.txt"
    CONTENT "${_acq_core_links}")
_acq_links_widgets(_acq_widgets_seen Qt6::Widgets)
add_test(NAME core_boundary
    COMMAND ${CMAKE_COMMAND}
        "-DBOUNDARY=The core library (#299)"
        -D "SOURCES_FILE=${CMAKE_BINARY_DIR}/core_boundary_sources.txt"
        -D "SRC_DIR=${acquisition_SOURCE_DIR}/src"
        -D "FORBIDDEN_FILE=${CMAKE_BINARY_DIR}/core_forbidden_headers.txt"
        -D "ARCHIVE=$<TARGET_FILE:acquisition_core>"
        -D "LINKS_FILE=${CMAKE_BINARY_DIR}/core_boundary_links-$<CONFIG>.txt"
        -D "WIDGETS_SEEN=${_acq_widgets_seen}"
        -P "${acquisition_SOURCE_DIR}/cmake/boundary_check.cmake"
    WORKING_DIRECTORY "${acquisition_SOURCE_DIR}")
add_dependencies(acq_tests acquisition_core)

# glaze is reached only through util/json_glaze.h, and only from .cpp files
# (#476): a file that went around it would compile and use other JSON keys.
add_test(NAME glaze_boundary
    COMMAND ${CMAKE_COMMAND}
        -D "SOURCE_DIR=${acquisition_SOURCE_DIR}"
        -P "${acquisition_SOURCE_DIR}/cmake/glaze_boundary.cmake")
add_test(NAME glaze_boundary_cases
    COMMAND ${CMAKE_COMMAND}
        -D "CHECKER=${acquisition_SOURCE_DIR}/cmake/glaze_boundary.cmake"
        -D "SCRATCH=${CMAKE_CURRENT_BINARY_DIR}/glaze_boundary_cases"
        -P "${acquisition_SOURCE_DIR}/cmake/glaze_boundary_test.cmake")

# _DISABLE_CONSTEXPR_MUTEX_CONSTRUCTOR is a definition of every directory of
# the build (F78). cmake/mutex_definition.cmake makes it and checks it, and
# the top-level CMakeLists.txt must be what includes it: without that include
# this build would have neither. That the module's function exists is enough
# to ask: in every directory but the top-level one the module stops the
# configure before it defines the function, so the function exists only when
# the definition was made in the top-level directory and the check starts
# there.
if(NOT COMMAND acq_check_mutex_definition)
    message(FATAL_ERROR "The top-level CMakeLists.txt does not include "
        "cmake/mutex_definition.cmake, which makes "
        "_DISABLE_CONSTEXPR_MUTEX_CONSTRUCTOR a definition of every directory "
        "and checks that it is (F78 in docs/cleanup/findings.md).")
endif()

# These tests hold the module itself. Each configures a small build with no
# languages (fixtures/cmake/mutex_definition; its README.md says what each
# case is) in a directory of its own, with this build's generator. The
# fixture writes the definition out for itself, so the two that must
# configure fail if the module's changes; each of the others passes only if
# the configure fails, names the directory given and cites F78. The last
# includes the module from a directory below the fixture's top-level one, and
# the failure must name that one too, as where the include belongs.
function(_acq_add_mutex_definition_test name case)
    add_test(NAME mutex_definition_${name}
        COMMAND ${CMAKE_COMMAND}
            -D "FIXTURE_DIR=${CMAKE_CURRENT_SOURCE_DIR}/fixtures/cmake/mutex_definition"
            -D "BINARY_DIR=${CMAKE_CURRENT_BINARY_DIR}/mutex_definition/${case}"
            -D "MODULE=${acquisition_SOURCE_DIR}/cmake/mutex_definition.cmake"
            -D "GENERATOR=${CMAKE_GENERATOR}"
            -D "MAKE_PROGRAM=${CMAKE_MAKE_PROGRAM}"
            -D "CASE=${case}"
            ${ARGN}
            -P "${acquisition_SOURCE_DIR}/cmake/mutex_definition_test.cmake")
endfunction()
_acq_add_mutex_definition_test(reaches_a_dependency_added_after after)
_acq_add_mutex_definition_test(reaches_a_dependency_when_a_function_includes_it function)
_acq_add_mutex_definition_test(refuses_a_dependency_added_before before
    -D "REFUSES=mutex_definition/dependency")
_acq_add_mutex_definition_test(refuses_a_root_without_it root
    -D "REFUSES=mutex_definition")
_acq_add_mutex_definition_test(refuses_an_inner_directory_without_it inner
    -D "REFUSES=mutex_definition/dependency/inner")
_acq_add_mutex_definition_test(refuses_to_be_included_below_the_top_level child
    -D "REFUSES=mutex_definition/dependency"
    -D "TOP_LEVEL=mutex_definition")

# The files of the sample of real replies are added, refreshed and retired, so
# no test names one of them; a test that asserts on a reply reads a scene (#557).
add_test(NAME payloads_boundary
    COMMAND ${CMAKE_COMMAND}
        -D "SOURCE_DIR=${acquisition_SOURCE_DIR}"
        -P "${acquisition_SOURCE_DIR}/cmake/payloads_boundary.cmake")
add_test(NAME payloads_boundary_cases
    COMMAND ${CMAKE_COMMAND}
        -D "CHECKER=${acquisition_SOURCE_DIR}/cmake/payloads_boundary.cmake"
        -D "SCRATCH=${CMAKE_CURRENT_BINARY_DIR}/payloads_boundary_cases"
        -P "${acquisition_SOURCE_DIR}/cmake/payloads_boundary_test.cmake")

# The script that cuts a real reply to the items named (#560) is tested by a
# script of its own, which cuts the scenes; and so is the script that writes
# a store's replies out with its names and notes replaced, by one that
# exports a store it makes; and the one that lists the items of the sample an
# export holds differently (#705). The script that watches the fetched libraries
# (#671) is tested on replies written down, without the network; its test
# also fails when a library in CMakeLists.txt is not pinned by commit with its
# tag in the comment. They need a Python interpreter and nothing that
# is built; where CMake finds none, the tests are left out.
find_package(Python3 COMPONENTS Interpreter)
if(Python3_Interpreter_FOUND)
    add_test(NAME cut_replies
        COMMAND "${Python3_EXECUTABLE}" -I
            "${CMAKE_CURRENT_SOURCE_DIR}/test_cut_replies.py")
    add_test(NAME export_replies
        COMMAND "${Python3_EXECUTABLE}" -I
            "${CMAKE_CURRENT_SOURCE_DIR}/test_export_replies.py")
    add_test(NAME stale_examples
        COMMAND "${Python3_EXECUTABLE}" -I
            "${CMAKE_CURRENT_SOURCE_DIR}/test_stale_examples.py")
    add_test(NAME watch_dependencies
        COMMAND "${Python3_EXECUTABLE}" -I
            "${CMAKE_CURRENT_SOURCE_DIR}/test_watch_dependencies.py")
else()
    message(STATUS "No Python 3 interpreter found: the cut_replies, export_replies, "
                   "stale_examples and watch_dependencies tests are not registered.")
endif()

# The application finds a TLS backend that supports SSL (#370): a Qt whose
# TLS plugins load but cannot make an encrypted connection fails here, not at
# a user's start-up. The packaging workflows run the same check against the
# packaged binary. --check-tls exits before the data directory is touched.
# Not in a sanitized tree: that tree never builds the app (BUILD.md).
if(NOT ACQ_SANITIZE)
    add_test(NAME app_check_tls
        COMMAND acquisition --check-tls
            --data-dir "${CMAKE_CURRENT_BINARY_DIR}/app_check_tls-data")
    _acq_test_environment(test_environment)
    set_tests_properties(app_check_tls PROPERTIES
        ENVIRONMENT "${test_environment}"
        PASS_REGULAR_EXPRESSION "SSL supported: yes")
    _acq_test_dll_path(app_check_tls)

    # The version the binary reports is the one it was built as, pre-release
    # suffix included. Qt on Windows otherwise takes it from the executable's
    # numeric version resource, so a beta called itself "0.18.11.0" in --version
    # and at the head of the log. The message-box variable makes a Windows GUI
    # build print to stdout. --version exits before the data directory is
    # touched. The test names one in the build tree all the same, as
    # app_check_tls does: the executable is never run without --data-dir
    # (AGENTS.md).
    string(REPLACE "." "\\." app_version_pattern "${app_version_string}")
    add_test(NAME app_version
        COMMAND acquisition --version
            --data-dir "${CMAKE_CURRENT_BINARY_DIR}/app_version-data")
    _acq_test_environment(test_environment)
    list(APPEND test_environment "QT_COMMAND_LINE_PARSER_NO_GUI_MESSAGE_BOXES=1")
    set_tests_properties(app_version PROPERTIES
        ENVIRONMENT "${test_environment}"
        PASS_REGULAR_EXPRESSION " ${app_version_pattern}[ \t\r\n]*$")
    _acq_test_dll_path(app_version)
endif()

# Under GitHub Actions the configure step refuses a Qt that is not the pinned
# one (#572). A configure that passes shows none of its refusals, so the rule
# is tried here on workflow files the test writes, and the script the
# workflows read the pin with is given the same files and must agree (not on
# Windows, where "bash" can be the launcher of WSL).
add_test(NAME qt_pin
    COMMAND ${CMAKE_COMMAND}
        -D "MODULE=${acquisition_SOURCE_DIR}/cmake/qt_pin.cmake"
        -D "SCRIPT=${acquisition_SOURCE_DIR}/.github/scripts/qt-version.sh"
        -D "WORKFLOW=${acquisition_SOURCE_DIR}/.github/workflows/tests.yml"
        -D "SCRATCH=${CMAKE_CURRENT_BINARY_DIR}/qt_pin"
        -P "${acquisition_SOURCE_DIR}/cmake/qt_pin_test.cmake")

acq_add_test(tst_buyout GUILESS)
acq_add_test(tst_buyoutmanager GUILESS)
acq_add_test(tst_applybuyout GUILESS)
acq_add_test(tst_effectiveprice)
acq_add_test(tst_buyoutpanel)
acq_add_test(tst_currencymanager)
acq_add_test(tst_currency)
acq_add_test(tst_itemlocation GUILESS)
acq_add_test(tst_item GUILESS)
acq_add_test(tst_liveguards GUILESS)
acq_add_test(tst_logcapture GUILESS)
acq_add_test(tst_sqlitedatastore GUILESS)
acq_add_test(tst_leaguesettings GUILESS)
acq_add_test(tst_qtassumptions)
# The legacy importer's suites need its library (#302), which a build with
# ACQ_LEGACY_IMPORT off does not have. They are GUILESS, so they take QXlsx's
# headers directly: the library links it privately.
if(ACQ_LEGACY_IMPORT)
    target_link_libraries(acq_tests_guiless PRIVATE acquisition_legacy QXlsx::QXlsx)
    acq_add_test(tst_legacydatastore GUILESS)
    acq_add_test(tst_legacybuyoutimporter GUILESS)
    acq_add_test(tst_qxlsx GUILESS)
endif()
acq_add_test(tst_itemdetailspanel)
acq_add_test(tst_itemtooltiptext GUILESS)
acq_add_test(tst_uismall)
acq_add_test(tst_itemsmodel)
acq_add_test(tst_mainwindow)
acq_add_test(tst_viewtranscript)
acq_add_test(tst_networkcapture GUILESS)
acq_add_test(tst_networkmanager GUILESS)
acq_add_test(tst_oauthratelimitlogging GUILESS)
acq_add_test(tst_payloads GUILESS)
acq_add_test(tst_poeapiclient GUILESS)
acq_add_test(tst_realm GUILESS)
acq_add_test(tst_ratelimitdialog)
acq_add_test(tst_ratelimitmanager GUILESS)
acq_add_test(tst_ratelimitpolicy GUILESS)
acq_add_test(tst_ratelimiter GUILESS)
acq_add_test(tst_search)
acq_add_test(tst_treeviewcontroller)
acq_add_test(tst_searchform)
acq_add_test(tst_searchjson GUILESS)
acq_add_test(tst_securitylogging GUILESS)
acq_add_test(tst_oauthmanager)
acq_add_test(tst_shell)
acq_add_test(tst_shop)
acq_add_test(tst_shopupdate GUILESS)
acq_add_test(tst_spikedataset GUILESS)
acq_add_test(tst_stopsleep GUILESS)
acq_add_test(tst_timerscheduler GUILESS)
acq_add_test(tst_tradelink GUILESS)
# Qt Test's own lines reach ctest's log, on Windows too (#534): a small suite
# run again, passing only when its Totals line is in what ctest captured.
_acq_add_ctest(qttest_output_reaches_ctest tst_timerscheduler)
set_tests_properties(qttest_output_reaches_ctest PROPERTIES
    PASS_REGULAR_EXPRESSION "Totals: [0-9]+ passed, 0 failed")
acq_add_test(tst_gamedata GUILESS)
acq_add_test(tst_gate GUILESS)
acq_add_test(tst_gunzip GUILESS)
acq_add_test(tst_golden GUILESS)
acq_add_test(tst_filters GUILESS)
acq_add_test(tst_foldertree)
acq_add_test(tst_reconcile GUILESS)
acq_add_test(tst_refreshchecked GUILESS)
acq_add_test(tst_repoe GUILESS)
acq_add_test(tst_userstoremigration)
acq_add_test(tst_workerparse GUILESS)
acq_add_test(tst_workerupdate GUILESS)
acq_add_test(tst_wiretypes GUILESS)

# Logging in on the real Application and a scripted network (#380), one
# scenario per process (appfixture.h says why).
acq_add_scenario_test(tst_applogin
    storedTokenIsRefreshedAndLogsIn
    browserLoginStoresTheTokenAndLogsIn
    rejectedStoredTokenIsDroppedAndSaid
    unreachableServerKeepsTheStoredToken
    serverErrorKeepsTheStoredToken
    otherRefusalEndsTheStoredLogin
    storedLoginRefusedWhileTheBrowserIsOut
    refreshRefusedDuringARunEndsTheLogin
    failedReauthenticationKeepsTheLogin
    redirectWithWrongStateEndsTheAttempt
    deniedInTheBrowserIsShown
    refusedCodeExchangeIsShown
    failedCodeExchangeIsShown
    refusedReauthenticationKeepsTheLogin
    secondAuthenticateReplacesTheFirst
    redirectForAnAbandonedAttemptIsRefused
    loginEndsAWaitingBrowserLogin
    refusedLoginLeavesTheBrowserLoginWaiting
    refreshWhileTheBrowserIsOutLeavesItWaiting
    failedRefreshWhileTheBrowserIsOutLeavesItWaiting
    loginDuringTheCodeExchangeKeepsTheSession
    secondAuthenticateDuringTheCodeExchange
    staleRefreshLeavesANewerLoginAlone
    redirectDuringARefreshIsTaken
    replayedRedirectIsNotExchangedAgain
    tokensInARedirectAreNotTaken
    heldLoginIsRefreshedOnTimeAfterAnAbandonedExchange
    exchangeWithNoAnswerEndsTheAttempt
    refreshWithNoAnswerAtStartIsSaid
    codeWithEscapesIsExchangedAsSent
    refreshWithoutARefreshTokenKeepsTheOneHeld
    refreshThatFailsIsTriedAgain
    realmChangeAbandonsTheEarlierLeagueRequest
    leagueListFailureIsClearedByTheNextRealm
    unreadableLeagueListIsAnError
    emptyLeagueListIsAnError
    loginWaitsForTheLeagueList
    signInErrorKeepsTheLeagueError
    firstRunSavesTheLeagueOnlyOnceChosen
    leagueListIsAskedForOnceForEachChoiceOfRealm
    newRealmsListIsWaitedForWhenTheEarlierIsDropped
    leagueListErrorStandsUntilTheNextAnswer
    savedLeagueIsShownThoughNoListHasIt
    poe2AsksForItsLeaguesOnceSignedIn
    poe2AnswerIsKeptWhileAnotherRealmIsChosen
    poe2LeaguesAreThoseOfTheAccountSignedIn
    poe2ListWithoutALeagueIsKept
    poe2ListThatFailsIsAskedAgainAfterAWait
    poe2ListRefusedForTheTokenIsAskedAgain
    poe2ListTooSoonWaitsAsToldBeforeAskingAgain
    poe2WaitOutlastsARestart
    savedPoe2LeagueIsChosenOnlyWhileItIsListed
    poe2LoginShowsItsCharacters
    apiRejectionRenewsTheLogin
    refusedRenewalEndsTheLoginInTheSession
    loginIsWithdrawnWhenTheHeldLoginIsRefused
    loginWaitsWhileTheLoginIsRenewed
    loginWithAnExpiredAccessTokenLogsIn
    pressOfLoginWithoutAnActiveLoginLogsNobodyIn
    accountShownAndLoggedInIsTheOneHeld
    newerStoreInDeleteModeRefusesTheLogin
    newerStoreInWalModeRefusesTheLogin
    unreadableStoreRefusesTheLogin
    unwritableStoreRefusesTheLogin
    refusedStoreLeavesTheBrowserLoginWaiting
    unreadableLeagueSettingsRefuseTheLogin
    loginRefusedByTheStoreWorksOnceTheStoreOpens
    loginRefusedByTheStoreWorksForAnotherRealm
    newLeagueMakesNoSettingsFileAtLogin
    refusedStoreLeavesTheLeagueSettingsAlone
    earlierLeagueSettingsAreCopiedAtLogin
    unreadableCurrencyHistoryRefusesTheLogin
    failedBackupRefusesTheLoginUntilItIsMade)

# Which tabs are open once a filter has come and gone (#387), on the real
# Application; one scenario per process, as tst_applogin.
acq_add_scenario_test(tst_appexpansion
    tabsOpenedWithExpandAllReturnAfterAFilter
    tabsOpenedOneByOneReturnAfterAFilter
    changesUnderAFilterStayWithTheFilter
    openedTabsReturnAfterByItem)

acq_add_scenario_test(tst_workerintegration GUILESS
    fullChainStashListSucceeds
    i_cancel_pacing
    i_cancel_gate
    i_cancel_flight
    i_shut_pacing
    i_shut_gate
    i_shut_flight
    i_shut_retry
    i_leak_bound
    i_retention)

# The real Application on a scripted network (#377): the release smoke list
# (RELEASE.md, "The smoke list") as scenarios, one per process (appfixture.h
# says why).
acq_add_scenario_test(tst_appsmoke
    startsWithCachedItems
    aLiveRunsRecordIsWhatTheWindowShows
    categoryFilterWorksOnceTheGameDataIsIn
    aPathOfExile2SessionHasItsOwnGameData
    savedGameDataNeedsNoAnswerFromItsServer
    newGameDataIsSaidInTheStatusBar
    anUnknownRealmIsRefused
    refreshCheckedKeepsTheView
    refreshSelectedKeepsTheView
    typedPriceIsSavedOnEnter
    notePriceOverridesAndGivesWay
    tabNamePriceOverridesAndGivesWay
    pricedFilterFollowsPrices
    numberFieldsTakeACommaAndRefuseAPercent
    searchTabsComeBackAtTheNextStart
    manualShopUpdatePostsTheUsersPrices
    automaticShopUpdateWaitsForACleanRefresh
    shopUpdateSaysWhatAnUnreadableCacheDropped
    shopUpdateSaysWhatAnUnloadedTabDropped
    shopUpdateHistoryListsTheSessionsUpdates
    backupOfAnEarlierVersionIsSaidInTheStatusBar
    startWithoutABackupSaysNothingOfBackups
    aSessionWithStashesOffersTheShopAndPrices
    aSessionWithoutStashesOffersCharactersOnly
    poe2CaptureAsksForTheCharactersAndNothingElse
    poe2CaptureAsksNothingAfterARefusal
    poe2CaptureAsksForNoCharacterOfAListThatLeavesOneUnnamed
    poe2CaptureIsNotCompleteWithoutEveryReplyOnRecord)

# The release smoke list (RELEASE.md, "The smoke list") names the tests that
# run each of its steps. Every name is a test CTest runs, so a renamed test
# cannot leave a step pointing at nothing (#570). The check asks ctest for
# the tests of this build directory, and asks a suite for its test functions
# by running it with -functions, so it is given the environment of a test.
add_test(NAME smoke_list_names
    COMMAND ${CMAKE_COMMAND}
        -D "SOURCE_DIR=${acquisition_SOURCE_DIR}"
        -D "BUILD_DIR=${CMAKE_BINARY_DIR}"
        -D "CTEST=${CMAKE_CTEST_COMMAND}"
        -D "CONFIG=$<CONFIG>"
        -P "${acquisition_SOURCE_DIR}/cmake/smoke_list_names.cmake")
_acq_test_environment(test_environment)
set_tests_properties(smoke_list_names PROPERTIES
    ENVIRONMENT "${test_environment}")
_acq_test_dll_path(smoke_list_names)
