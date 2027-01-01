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
# measures (gamedata_benchmark and items_benchmark below, run by hand in a
# Release build). The
# test support libraries do not keep it: optimized, they took 43 s to compile
# and not optimized 25 s, and the suites ran as long either way.
function(_acq_keep_optimization target)
    foreach(config IN ITEMS RELEASE RELWITHDEBINFO MINSIZEREL)
        foreach(flag IN LISTS _acq_optimization_${config})
            string(STRIP "${flag}" flag)
            target_compile_options(${target} PRIVATE "$<$<CONFIG:${config}>:${flag}>")
        endforeach()
    endforeach()
endfunction()

# The test support libraries: the fixtures the suites and the hand-run tools
# share, compiled once (#476). A fixture's header declares it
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
    modtable.cpp
    modtable.h
    scenarioclock.cpp
    scenarioclock.h
    strictread.cpp
    strictread.h
    testfixtures.cpp
    testfixtures.h
    transcriptchanges.cpp
    transcriptchanges.h
)
target_link_libraries(acq_testsupport_core PUBLIC acquisition_core Qt6::Test)

qt_add_library(acq_testsupport STATIC
    appdriver.cpp
    appdriver.h
    loginbench.cpp
    loginbench.h
    priceeditordriver.cpp
    priceeditordriver.h
    viewtranscript.cpp
    viewtranscript.h
)
target_link_libraries(acq_testsupport PUBLIC acq_testsupport_core acquisition_gui)

foreach(library acq_testsupport_core acq_testsupport)
    acq_first_party(${library})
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

# Adds a suite and registers each of its test functions as its OWN CTest
# invocation, ${name}.<function> (network-redesign.md, "Shutdown and task
# ownership"): each shutdown proof intentionally leaves detached QCoro frames
# and forbids any event-loop turn after owner destruction, so exactly one
# destructive scenario may run per process. The suite registers with
# ACQ_TEST_SCENARIO_MAIN, so the runner passes the single slot-name argument to
# QTest::qExec (and rejects any other count), and `acq_tests ${name} <scenario>`
# runs only that slot. GUILESS is as for acq_add_test.
#
# The scenarios are the suite's own test functions, read from its source
# (cmake/test_slots.cmake): a scenario is named in one place, so one cannot be
# declared in the suite and left unregistered. A change to the file runs the
# configure step again at the next build.
include("${acquisition_SOURCE_DIR}/cmake/test_slots.cmake")
function(acq_add_scenario_test name)
    _acq_add_suite_source(${name} unexpected ${ARGN})
    if(unexpected)
        message(FATAL_ERROR "acq_add_scenario_test(${name}): not understood: ${unexpected}. "
            "The scenarios are read from ${name}.cpp and are not listed here.")
    endif()
    set(source "${CMAKE_CURRENT_SOURCE_DIR}/${name}.cpp")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${source}")
    acq_read_test_slots("${source}" scenarios)
    foreach(scenario IN LISTS scenarios)
        _acq_add_ctest(${name}.${scenario} ${name} ${scenario})
    endforeach()
endfunction()

# What reading the game data costs at start (#551): reads a directory of the
# RePoE files named on the command line and builds the game data from them,
# with and without the mods. A hand-run measurement, not a test; build it
# explicitly with --target gamedata_benchmark, as modmatch_census below. Not
# on Windows: it measures with POSIX calls (getrusage) and has never been
# built there. It needs nothing of the tests or the GUI, so it links the core
# alone, which keeps a Release build for it short.
qt_add_executable(gamedata_benchmark EXCLUDE_FROM_ALL gamedata_benchmark.cpp)
acq_first_party(gamedata_benchmark)
_acq_keep_optimization(gamedata_benchmark)
target_link_libraries(gamedata_benchmark PRIVATE acquisition_core)

# What an item costs in memory and time at 26,000, 260,000 and a million
# items (#1003): builds a world of items from real replies and measures the
# load, the texts, a refilter by kind of filter, a sort and a delta
# (items_benchmark.cpp says what and how). A hand-run measurement like
# gamedata_benchmark above, built explicitly with --target items_benchmark in
# a Release build. It reads the fixtures of this source tree unless told
# otherwise, and links the core alone.
qt_add_executable(items_benchmark EXCLUDE_FROM_ALL items_benchmark.cpp modtable.cpp modtable.h)
acq_first_party(items_benchmark)
_acq_keep_optimization(items_benchmark)
target_link_libraries(items_benchmark PRIVATE acquisition_core)
target_compile_definitions(items_benchmark PRIVATE ACQ_SOURCE_DIR="${acquisition_SOURCE_DIR}")

# The live capture (#378): builds the real Application on a data directory in
# which the user has logged in and refreshes one league against the real API.
# Not a test: ctest never runs it, because it talks to the live API under the
# project's identity. The default build compiles it so it cannot rot unseen,
# on Windows too: the Windows pull-request job builds it (#379).
qt_add_executable(live_capture live_capture.cpp)
acq_first_party(live_capture)
target_link_libraries(live_capture PRIVATE acq_testsupport)
# It looks at this source tree's branch before it runs (tests/liveguards.h).
target_compile_definitions(live_capture PRIVATE ACQ_SOURCE_DIR="${acquisition_SOURCE_DIR}")

# The application in its sandbox, driven a line at a time by a person or an
# agent (acq_drive.cpp says how). Not a test, though one test below runs it.
# The default build compiles it, as it does live_capture.
qt_add_executable(acq_drive acq_drive.cpp)
acq_first_party(acq_drive)
target_link_libraries(acq_drive PRIVATE acq_testsupport)

# The mod-match census (#265, #296): runs the mod matching over real RePoE
# stat translation files named on the command line. Not a test; build
# explicitly with --target modmatch_census.
qt_add_executable(modmatch_census EXCLUDE_FROM_ALL modmatch_census.cpp modtable.cpp modtable.h)
acq_first_party(modmatch_census)
target_link_libraries(modmatch_census PRIVATE acquisition_core)

# The game data the payload corpus needs (#246): cuts the excerpt in
# fixtures/payloads-repoe from a directory of RePoE files and shows that the
# excerpt gives the same items as the whole. Not a test: it needs the whole
# game data, which is not in the repository. The default build compiles it,
# as it does live_capture.
qt_add_executable(corpus_gamedata corpus_gamedata.cpp)
acq_first_party(corpus_gamedata)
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

# The checks below that read sources as text are green on a tree that keeps
# their rules whether or not they still refuse anything. So each is given a
# directory of this build tree, CONTROL_DIR, and writes a small tree there
# that breaks each of its rules once: it must refuse that before it reads the
# real one (cmake/check_control.cmake, #617).

# The filter core must stay free of the UI (F19). A STATIC archive has
# no link step, so this cannot be left to target_link_libraries.
add_test(NAME filters_boundary
    COMMAND ${CMAKE_COMMAND}
        "-DBOUNDARY=The filter core (Phase 5, D5)"
        -D "SOURCES_DIR=${acquisition_SOURCE_DIR}/src/filters"
        -D "ARCHIVE=$<TARGET_FILE:acquisition_filters>"
        -D "CONTROL_DIR=${CMAKE_CURRENT_BINARY_DIR}/filters_boundary_control"
        -P "${acquisition_SOURCE_DIR}/cmake/boundary_check.cmake")

# The refresh pipeline holds no request or reply of a rate-limited call
# (network-redesign D7, #573). FetchError carries Qt's error code, so
# <QNetworkReply> reaches the worker and the compiler cannot hold this.
add_test(NAME worker_network_boundary
    COMMAND ${CMAKE_COMMAND}
        -D "SOURCE_DIR=${acquisition_SOURCE_DIR}"
        -D "CONTROL_DIR=${CMAKE_CURRENT_BINARY_DIR}/worker_network_boundary_control"
        -P "${acquisition_SOURCE_DIR}/cmake/worker_network_boundary.cmake")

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
        -D "CONTROL_DIR=${CMAKE_CURRENT_BINARY_DIR}/core_boundary_control"
        -P "${acquisition_SOURCE_DIR}/cmake/boundary_check.cmake"
    WORKING_DIRECTORY "${acquisition_SOURCE_DIR}")

# glaze is reached only through util/json_glaze.h, and only from .cpp files
# (#476): a file that went around it would compile and use other JSON keys.
add_test(NAME glaze_boundary
    COMMAND ${CMAKE_COMMAND}
        -D "SOURCE_DIR=${acquisition_SOURCE_DIR}"
        -D "CONTROL_DIR=${CMAKE_CURRENT_BINARY_DIR}/glaze_boundary_control"
        -P "${acquisition_SOURCE_DIR}/cmake/glaze_boundary.cmake")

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

# This test holds the module itself. It configures a small build with no
# languages (fixtures/cmake/mutex_definition) in a directory of its own, with
# this build's generator. The fixture is the F78 regression: a dependency
# added ahead of the module. The test passes only if the configure fails,
# names the dependency's directory and cites F78. The fixture writes the
# definition out for itself as well, so the test fails if the module's
# changes. What the module must accept is not tried here: this build's own
# configure is that case, on every platform.
add_test(NAME mutex_definition_refuses_a_dependency_added_before
    COMMAND ${CMAKE_COMMAND}
        -D "FIXTURE_DIR=${CMAKE_CURRENT_SOURCE_DIR}/fixtures/cmake/mutex_definition"
        -D "BINARY_DIR=${CMAKE_CURRENT_BINARY_DIR}/mutex_definition"
        -D "MODULE=${acquisition_SOURCE_DIR}/cmake/mutex_definition.cmake"
        -D "GENERATOR=${CMAKE_GENERATOR}"
        -D "MAKE_PROGRAM=${CMAKE_MAKE_PROGRAM}"
        -D "REFUSES=mutex_definition/dependency"
        -P "${acquisition_SOURCE_DIR}/cmake/mutex_definition_test.cmake")

# The files of the sample of real replies are added, refreshed and retired, so
# no test names one of them; a test that asserts on a reply reads a scene (#557).
add_test(NAME payloads_boundary
    COMMAND ${CMAKE_COMMAND}
        -D "SOURCE_DIR=${acquisition_SOURCE_DIR}"
        -D "CONTROL_DIR=${CMAKE_CURRENT_BINARY_DIR}/payloads_boundary_control"
        -P "${acquisition_SOURCE_DIR}/cmake/payloads_boundary.cmake")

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
# need a Python interpreter and nothing that
# is built; where CMake finds none, the tests are left out.
#
# The mutation check (tests/mutation) is run by hand, and the mutants and
# the baseline it is compared with are files that a change to src/ or to a
# test leaves behind without a word. `mutate.py --check` reads them against
# the tree as it is and builds nothing (#1022). What it refuses is planted in
# a small tree, once each, by its cases. mutate.py reads mutants.toml with
# tomllib, which Python has from 3.11: an older one leaves both tests out.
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
    add_test(NAME legacy_dataset
        COMMAND "${Python3_EXECUTABLE}" -I
            "${acquisition_SOURCE_DIR}/tools/legacy_dataset/test_build_legacy_dataset.py")
    add_test(NAME legacy_retired_mods
        COMMAND "${Python3_EXECUTABLE}" -I
            "${acquisition_SOURCE_DIR}/tools/legacy_dataset/test_check_retired_mods.py")
    if(Python3_VERSION VERSION_LESS 3.11)
        message(STATUS "Python ${Python3_VERSION} is older than 3.11: the "
                       "mutation_data and mutation_data_cases tests are not "
                       "registered.")
    else()
        add_test(NAME mutation_data
            COMMAND "${Python3_EXECUTABLE}" -I
                "${CMAKE_CURRENT_SOURCE_DIR}/mutation/mutate.py" --check)
        add_test(NAME mutation_data_cases
            COMMAND "${Python3_EXECUTABLE}" -I
                "${CMAKE_CURRENT_SOURCE_DIR}/mutation/test_mutate.py")
    endif()
else()
    message(STATUS "No Python 3 interpreter found: the cut_replies, export_replies, "
                   "stale_examples, watch_dependencies, legacy_dataset, "
                   "legacy_retired_mods, mutation_data, mutation_data_cases "
                   "and drive_mcp tests are not registered.")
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

acq_add_test(tst_appsettings GUILESS)
acq_add_test(tst_buyout GUILESS)
acq_add_test(tst_buyoutmanager GUILESS)
acq_add_test(tst_applybuyout GUILESS)
acq_add_test(tst_effectiveprice)
acq_add_test(tst_buyoutpanel)
acq_add_test(tst_currencymanager)
acq_add_test(tst_currency)
acq_add_test(tst_itemlocation GUILESS)
acq_add_test(tst_item GUILESS)
acq_add_test(tst_itemlegacy GUILESS)
acq_add_test(tst_legacybaseimplicit GUILESS)
acq_add_test(tst_liveguards GUILESS)
acq_add_test(tst_logcapture GUILESS)
acq_add_test(tst_gameartwork)
acq_add_test(tst_datastoreutils GUILESS)
acq_add_test(tst_globalstore GUILESS)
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
acq_add_test(tst_control)
# One of its tests runs `acquisition mcp` against a control of its own, and is
# skipped without the executable. Not in a sanitized tree, which builds
# acq_tests alone.
if(NOT ACQ_SANITIZE)
    set_property(TEST tst_control APPEND PROPERTY
        ENVIRONMENT "ACQ_ACQUISITION=$<TARGET_FILE:acquisition>")
endif()
acq_add_test(tst_placeselector GUILESS)
acq_add_test(tst_rowselector GUILESS)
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
acq_add_test(tst_policypump GUILESS)
acq_add_test(tst_ratelimitpolicy GUILESS)
acq_add_test(tst_ratelimiter GUILESS)
acq_add_test(tst_search)
acq_add_test(tst_treeviewcontroller)
acq_add_test(tst_searchform)
acq_add_test(tst_searchjson GUILESS)
acq_add_test(tst_securitylogging GUILESS)
acq_add_test(tst_oauthmanager)
acq_add_test(tst_logindialog)
acq_add_test(tst_shell)
# Alone, when ctest runs tests side by side (BUILD.md, "Tests"):
# dataDirLockTakesOverStaleLock writes a lock file with the number of a
# process that has just exited, and a lock is stale only while no process
# named as this one has that number. Windows gives a number out again at
# once, and every test ctest starts beside this one is another acq_tests.
set_tests_properties(tst_shell PROPERTIES RUN_SERIAL TRUE)
acq_add_test(tst_shop)
acq_add_test(tst_shopupdate GUILESS)
acq_add_test(tst_stopsleep GUILESS)
acq_add_test(tst_timerscheduler GUILESS)
acq_add_test(tst_tradelink GUILESS)
# Qt Test's own lines reach ctest's log, on Windows too (#534): a small suite
# run again, passing only when its Totals line is in what ctest captured.
_acq_add_ctest(qttest_output_reaches_ctest tst_timerscheduler)
set_tests_properties(qttest_output_reaches_ctest PROPERTIES
    PASS_REGULAR_EXPRESSION "Totals: [0-9]+ passed, 0 failed")
acq_add_test(tst_gamedata GUILESS)
acq_add_test(tst_legacyreference GUILESS)
acq_add_test(tst_uniquevariant GUILESS)
acq_add_test(tst_legacyoldvalue GUILESS)
acq_add_test(tst_legacyretiredmod GUILESS)
acq_add_test(tst_legacyscenes GUILESS)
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

# The scenario runner (docs/design/scenario-harness.md): scenarios written as
# text files, read by one interpreter, on the real Application. A file of
# scenarios/regular is a test of every run, in a process of its own, named
# scenario.<file>. No file is named here: one that is added is found when the
# build next runs, and nothing is compiled for it. scenarios/README.md says
# how one is run by hand and what the other directories are for.
target_sources(acq_tests PRIVATE scenario.cpp)
file(GLOB _acq_scenarios CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/scenarios/regular/*.scenario")
foreach(file IN LISTS _acq_scenarios)
    get_filename_component(scenario "${file}" NAME_WE)
    _acq_add_ctest(scenario.${scenario} scenario "${file}")
endforeach()

# The transcript of an acq_drive session is a scenario file
# (drive_transcript.cmake): one of the regular files, with two restarts and a
# secret in it, is typed in and must come out as it is. Not in a sanitized
# tree, which builds acq_tests alone.
if(NOT ACQ_SANITIZE)
    add_test(NAME drive_transcript
        COMMAND ${CMAKE_COMMAND}
            -D "ACQ_DRIVE=$<TARGET_FILE:acq_drive>"
            -D "ACQ_TESTS=$<TARGET_FILE:acq_tests>"
            -D "SCENARIO=${CMAKE_CURRENT_SOURCE_DIR}/scenarios/regular/a-session-id-is-kept-until-the-website-refuses-it.scenario"
            -D "OUT=${CMAKE_CURRENT_BINARY_DIR}/drive_transcript"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/drive_transcript.cmake")
    _acq_test_environment(test_environment)
    set_tests_properties(drive_transcript PROPERTIES
        ENVIRONMENT "${test_environment}")
    _acq_test_dll_path(drive_transcript)

    # `acq_drive --mcp` answers an agent's client (test_drive_mcp.py): the
    # server is started and spoken to as a client does it, logs in and
    # refreshes in its sandbox, and the transcript it leaves runs as a
    # scenario.
    if(Python3_Interpreter_FOUND)
        add_test(NAME drive_mcp
            COMMAND "${Python3_EXECUTABLE}" -I
                "${CMAKE_CURRENT_SOURCE_DIR}/test_drive_mcp.py"
                "$<TARGET_FILE:acq_drive>" "$<TARGET_FILE:acq_tests>")
        set_tests_properties(drive_mcp PROPERTIES
            ENVIRONMENT "${test_environment}"
            TIMEOUT 300)
        _acq_test_dll_path(drive_mcp)
    endif()
endif()

# `acquisition control` and `acquisition mcp` (control_modes.cmake), run
# through pipes with no Acquisition to answer them. Not in a sanitized tree,
# which builds acq_tests alone.
if(NOT ACQ_SANITIZE)
    add_test(NAME control_modes
        COMMAND ${CMAKE_COMMAND}
            -D "ACQUISITION=$<TARGET_FILE:acquisition>"
            -D "OUT=${CMAKE_CURRENT_BINARY_DIR}/control_modes"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/control_modes.cmake")
    _acq_test_environment(test_environment)
    set_tests_properties(control_modes PROPERTIES
        ENVIRONMENT "${test_environment}")
    _acq_test_dll_path(control_modes)

    # `acquisition --report-crashes on|off` (report_crashes_option.cmake), as
    # the Windows installer runs it (#960).
    add_test(NAME report_crashes_option
        COMMAND ${CMAKE_COMMAND}
            -D "ACQUISITION=$<TARGET_FILE:acquisition>"
            -D "OUT=${CMAKE_CURRENT_BINARY_DIR}/report_crashes_option"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/report_crashes_option.cmake")
    set_tests_properties(report_crashes_option PROPERTIES
        ENVIRONMENT "${test_environment}")
    _acq_test_dll_path(report_crashes_option)
endif()

# Logging in on the real Application and a scripted network (#380), one
# scenario per process (appfixture.h says why).
acq_add_scenario_test(tst_applogin)

acq_add_scenario_test(tst_workerintegration GUILESS)

# The real Application on a scripted network (#377): the release smoke list
# (RELEASE.md, "The smoke list") as scenarios, one per process (appfixture.h
# says why).
acq_add_scenario_test(tst_appsmoke)

# PRIVACY.md is shown by the Windows installer, which reads plain ASCII right
# on every system (cmake/privacy_policy_is_ascii.cmake, #960).
add_test(NAME privacy_policy_is_ascii
    COMMAND ${CMAKE_COMMAND}
        -D "FILE=${acquisition_SOURCE_DIR}/PRIVACY.md"
        -P "${acquisition_SOURCE_DIR}/cmake/privacy_policy_is_ascii.cmake")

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
