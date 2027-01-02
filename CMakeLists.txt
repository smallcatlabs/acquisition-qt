# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2024 Tom Holz

cmake_minimum_required(VERSION 3.31)

# The oldest macOS the application runs on (BUILD.md, "Platform Notes").
# Without it the compiler takes the macOS of the machine that builds, so the
# floor would move with the build image. It must be set before project().
# Other platforms ignore it.
set(CMAKE_OSX_DEPLOYMENT_TARGET "15.0" CACHE STRING "Oldest macOS to run on")

project(acquisition
    VERSION 0.21.0
    DESCRIPTION "Stash and forum shop management for Path of Exile (TM)"
    HOMEPAGE_URL "https://github.com/smallcatlabs/acquisition-qt"
    LANGUAGES CXX
)

include(CTest)
include(GNUInstallDirs)

# The pre-release suffix. The first change of a train sets the next version
# with "-dev". A tagged pre-release replaces it with "-beta.1" (and so on),
# and a final release clears it. Master carries the last suffix set until the
# next commit that changes this line: a build of master made after a beta is
# tagged and before that commit reports itself as that beta.
set(app_version_suffix "-dev")

# Variables used in version_defines.h and platform-specific files and properties.
set(app_name            "${PROJECT_NAME}")
set(app_version         "${PROJECT_VERSION}")
set(app_version_string  "${PROJECT_VERSION}${app_version_suffix}")
set(app_url             "${PROJECT_HOMEPAGE_URL}")
set(app_publisher       "GERWARIC")
set(app_publisher_email "gerwaric@gmail.com")
set(app_copyright       "Copyright (C) 2014-2026 Ilya Zhuravlev and other Acquisition Contributors")
set(app_trademark       "Path of Exile is a trademark of Grinding Gear Games, Ltd.")

#------------------------------------------------------
# Version Checks
#------------------------------------------------------

# The version is a semantic one (https://semver.org/spec/v2.0.0.html): three
# numbers, then a pre-release suffix or nothing.
if(NOT PROJECT_VERSION MATCHES "^[0-9]+\\.[0-9]+\\.[0-9]+$")
    message(FATAL_ERROR "The project version is not MAJOR.MINOR.PATCH: '${PROJECT_VERSION}'")
endif()

# The suffix is a hyphen and identifiers with dots between them. One that is a
# number has no leading zero.
set(identifier "(0|[1-9][0-9]*|[0-9]*[A-Za-z-][0-9A-Za-z-]*)")
if(NOT app_version_suffix MATCHES "^(-${identifier}(\\.${identifier})*)?$")
    message(FATAL_ERROR "app_version_suffix is neither empty nor a pre-release "
        "suffix such as -beta.1: '${app_version_suffix}'")
endif()
unset(identifier)

#------------------------------------------------------
# Compiler Floors
#------------------------------------------------------

# The coroutine code (QCoro and the ratelimit primitives) needs more than
# CXX_STANDARD 23, which does not enforce a compiler version
# (network-redesign.md, "Dependency: QCoro"). GCC below 13 miscompiles
# coroutines with captures in temporary lambdas, and GCC 14 is the oldest any
# build uses (the AppImage's). Xcode 16's libc++ keeps std::jthread and
# std::stop_token experimental, so AppleClang's floor is Xcode 26.0's, which
# also calls itself 17.0.0: the build number tells them apart. libstdc++
# declares std::expected only to a compiler that reports C++20 concepts in
# full (__cpp_concepts 202002L), which Clang does from 19, so Clang 18 fails
# to compile. The MSVC minimum is the one QCoro v0.13.0 documents. BUILD.md
# states the same floors.

if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    if(CMAKE_CXX_COMPILER_VERSION VERSION_LESS 14)
        message(FATAL_ERROR "GCC ${CMAKE_CXX_COMPILER_VERSION} is not supported: "
            "acquisition requires GCC 14 or newer (BUILD.md, \"Compiler Requirements\").")
    endif()
elseif(CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    if(CMAKE_CXX_COMPILER_VERSION VERSION_LESS 19)
        message(FATAL_ERROR "Clang ${CMAKE_CXX_COMPILER_VERSION} is not supported: "
            "acquisition requires Clang 19 or newer (BUILD.md, \"Compiler Requirements\").")
    endif()
elseif(CMAKE_CXX_COMPILER_ID STREQUAL "AppleClang")
    if(CMAKE_CXX_COMPILER_VERSION VERSION_LESS 17.0.0.17000319)
        message(FATAL_ERROR "AppleClang ${CMAKE_CXX_COMPILER_VERSION} is not supported: "
            "acquisition requires AppleClang 17.0.0.17000319 / Xcode 26.0 or newer "
            "(BUILD.md, \"Compiler Requirements\").")
    endif()
elseif(CMAKE_CXX_COMPILER_ID STREQUAL "MSVC")
    if(CMAKE_CXX_COMPILER_VERSION VERSION_LESS 19.40)
        message(FATAL_ERROR "MSVC ${CMAKE_CXX_COMPILER_VERSION} is not supported: "
            "acquisition requires MSVC 19.40 / Visual Studio 2022 17.10 or newer "
            "(QCoro v0.13.0 floor).")
    endif()
else()
    message(WARNING "Unrecognized compiler '${CMAKE_CXX_COMPILER_ID}': the coroutine "
        "compiler floors (see BUILD.md) cannot be checked.")
endif()

#------------------------------------------------------
# MSVC runtime compatibility
#------------------------------------------------------

# MSVC 14.38 (VS 2022 17.8) made std::mutex's constructor constexpr, which
# leaves the mutex's storage zero-initialized instead of set up by
# _Mtx_init_in_situ. An older msvcp140.dll on the user's machine does not
# understand that representation, and its mtx_do_lock dereferences a null
# handle: an access violation reading 0x0 on the process's very first lock.
# Acquisition hit this in the wild on 0.18.3 (a Windows 10 box whose system
# CRT dated from February 2021), crashing inside spdlog's registry mutex
# before logging::init() had returned.
#
# _DISABLE_CONSTEXPR_MUTEX_CONSTRUCTOR restores the old non-constexpr
# constructor, so the binary works against any 14.x runtime rather than
# requiring users to have a current redistributable.
#
# This MUST be global, and MUST stay ahead of the FetchContent block below.
# std::mutex's constructor is inline, so a mutex inside an inline function or
# a header-only library (spdlog's registry singleton, for one) is emitted as a
# COMDAT by every translation unit that uses it. Defining the macro for only
# some targets makes those definitions disagree and the linker keeps whichever
# one it likes - an ODR violation that reintroduces exactly this crash. The
# fetched dependencies are compiled into the same binaries, so they need it
# too; add_compile_definitions() applies to C as well as C++, which is what
# sentry-native and crashpad want.
#
# The module makes the definition for this directory and, when this directory
# is done, fails the configure if a directory of the build lacks it (F78): one
# fetched or added above this line would.
include(cmake/mutex_definition.cmake)

#------------------------------------------------------
# Sanitizers (test/CI only)
#------------------------------------------------------

# ACQ_SANITIZE builds a separate tree with a runtime sanitizer for the checked-in
# test suite. It is a TEST/CI-ONLY knob: it is OFF by default, and release
# packaging (build-{linux,macos,windows}.yml, installer.iss) never sets it, so
# shipped binaries are never sanitized. Configure a throwaway tree and build only
# test targets, e.g.:
#
#     cmake -S . -B build-asan -DACQ_SANITIZE=address,undefined \
#         -DCMAKE_BUILD_TYPE=RelWithDebInfo
#     cmake --build build-asan --target acq_tests
#     ASAN_OPTIONS=abort_on_error=1 ctest --test-dir build-asan \
#         --output-on-failure
#
# Do NOT build/run the `acquisition` app target here: it links crashpad, whose
# signal handlers are only installed by sentry_init() in src/main.cpp (never in
# the test binaries), so the app under ASAN can conflict with the sanitizer.
#
# On macOS ASAN does no leak detection (LSAN is unavailable); this knob is for
# use-after-free and undefined-behaviour coverage. Linux CI
# (.github/workflows/sanitizers.yml) builds the test targets (acq_tests) with
# address,undefined, runs the whole suite, and enforces leak-boundedness
# (I-LEAK-BOUND, network-redesign-phase5-verification.md §6) by running the
# integration runner under LeakSanitizer.
set(ACQ_SANITIZE "" CACHE STRING
    "Sanitizer for the test suite (test/CI only): address, undefined, or a \
comma list. Empty (default) disables it. Never set for release builds.")

if(ACQ_SANITIZE)
    if(MSVC)
        message(FATAL_ERROR "ACQ_SANITIZE is only wired for Clang/GCC toolchains.")
    endif()
    message(STATUS "Building the test suite with -fsanitize=${ACQ_SANITIZE} "
        "(test/CI only; shipped binaries are never sanitized).")
    # UndefinedBehaviorSanitizer prints a report and carries on by default, so
    # a test that hits undefined behaviour would still pass. Make every report
    # fatal, here rather than in UBSAN_OPTIONS, so a local ctest run fails the
    # same way CI does. AddressSanitizer is fatal already.
    add_compile_options(-fsanitize=${ACQ_SANITIZE} -fno-sanitize-recover=all
        -fno-omit-frame-pointer -g)
    add_link_options(-fsanitize=${ACQ_SANITIZE})
endif()

#------------------------------------------------------
# External Dependencies
#------------------------------------------------------

include(FetchContent)

# Each library is pinned by commit, with its release tag in the comment: a tag
# can be moved to other sources, a commit cannot (#671). For an annotated tag
# the commit is what `git ls-remote <url> 'refs/tags/<tag>^{}'` prints; the
# line without ^{} is the tag object. To take a new release, change both.
#
# THIRD_PARTY_NOTICES.txt carries the licence notice of each library here and
# of what it bundles. A new library, or a changed licence, changes it too.
#
# CMake documents GIT_SHALLOW as not working with a commit hash. It works for
# these because the shallow clone holds the tip of every tag, and each commit
# here is one. If a tag is moved or deleted, a fresh configure fails.
#
# EXCLUDE_FROM_ALL keeps a library's install rules out of this project's, and
# builds only the targets that one of ours needs. A target needed only at run
# time has to be named with add_dependencies(), as crashpad_handler is.

FetchContent_Declare(
    sentry-native
    GIT_REPOSITORY https://github.com/getsentry/sentry-native
    GIT_TAG        3a75314cf1549faf24ba34e63162687469d57b69 # 0.17.8
    GIT_SHALLOW    TRUE
    EXCLUDE_FROM_ALL
)
FetchContent_MakeAvailable(sentry-native)

# Sentry causes some compiler warnings we want to ignore. Sentry sets its own
# warning flags on this target (/W4 on MSVC, -Wall -Wextra on gcc/clang), and
# target_compile_options only appends, which makes MSVC emit D9025 for every
# sentry translation unit. Replace the target's options instead of adding to
# them; everything sentry puts there is warning-related.
set_property(TARGET sentry PROPERTY COMPILE_OPTIONS
    $<$<C_COMPILER_ID:GNU,Clang,AppleClang>:-w>
    $<$<CXX_COMPILER_ID:GNU,Clang,AppleClang>:-w>
    $<$<C_COMPILER_ID:MSVC>:/w>
    $<$<CXX_COMPILER_ID:MSVC>:/w>
)

FetchContent_Declare(
    glaze
    GIT_REPOSITORY https://github.com/stephenberry/glaze.git
    GIT_TAG        43b175e7446862b84ed07b2e5f5138433777680e # v9.1.0
    GIT_SHALLOW    TRUE
    EXCLUDE_FROM_ALL
)
FetchContent_MakeAvailable(glaze)

FetchContent_Declare(
    semver
    GIT_REPOSITORY https://github.com/z4kn4fein/cpp-semver
    GIT_TAG        b2f4696a2dfac6a0b8d221529471a982e561f539 # v0.4.0
    GIT_SHALLOW    TRUE
    EXCLUDE_FROM_ALL
)
FetchContent_MakeAvailable(semver)

# QCoro v0.13.0 is a hard floor, pinned exactly (network-redesign spec,
# "Dependency: QCoro"): the semantics the shutdown contract leans on are
# spike-verified at 0.13 exactly, and the FetchContent include-path fix
# landed in that release.
#
# FetchContent hygiene: QCoro's examples default ON and its tests follow
# BUILD_TESTING, which this project enables globally. QCORO_BUILD_TESTING maps
# onto a directory-scoped BUILD_TESTING of QCoro's own, so the parent flag — and
# acquisition's own test suite — stay intact. Never force the global
# BUILD_TESTING off here.
set(QCORO_BUILD_EXAMPLES OFF)
set(QCORO_BUILD_TESTING OFF)
set(QCORO_WITH_QTDBUS OFF)
set(QCORO_WITH_QTWEBSOCKETS OFF)
set(QCORO_WITH_QTQUICK OFF)
set(QCORO_WITH_QML OFF)
FetchContent_Declare(
    qcoro
    GIT_REPOSITORY https://github.com/qcoro/qcoro.git
    GIT_TAG        98f23d8d8d67e9e24217d268927faec97c713fb0 # v0.13.0
    GIT_SHALLOW    TRUE
    EXCLUDE_FROM_ALL
)
FetchContent_MakeAvailable(qcoro)

# spdlog is linked as a compiled library (spdlog::spdlog), not header-only:
# header-only, every translation unit that logs compiled spdlog and its
# bundled fmt again, about 0.3 GB and 2.5 s each (#476). The archive goes
# into position-independent executables, so it is built that way too.
set(SPDLOG_BUILD_PIC ON)
# On Windows spdlog opens files by a narrow path, which the C runtime
# reads in the ANSI code page, so a data directory under a profile named
# outside it got no log (#288). spdlog's own option puts the definition on
# both of its targets, so every translation unit agrees on filename_t;
# src/util/logging.cpp refuses to build on Windows without it.
if(WIN32)
    set(SPDLOG_WCHAR_FILENAMES ON)
endif()
FetchContent_Declare(
    spdlog
    GIT_REPOSITORY https://github.com/gabime/spdlog.git
    GIT_TAG        79524ddd08a4ec981b7fea76afd08ee05f83755d # v1.17.0
    GIT_SHALLOW    TRUE
    EXCLUDE_FROM_ALL
)
FetchContent_MakeAvailable(spdlog)

# The legacy buyout importer (#302) is the only user of QXlsx, and QXlsx is
# the only reason the build needs Qt's private Gui module, which a
# distribution's Qt usually lacks. With this off, QXlsx is not fetched and the
# application has no Buyouts menu.
option(ACQ_LEGACY_IMPORT
    "Build the legacy buyout importer, which needs QXlsx and Qt's private Gui module." ON)

if(ACQ_LEGACY_IMPORT)
    # QXlsx links the private Gui module but finds it in its own directory
    # alone; without it here, Qt warns that an executable's dependency is not
    # declared. Qt also warns that a private module ties the build to one Qt
    # version, and every build here is made with, and ships, the Qt it was
    # built with.
    set(QT_NO_PRIVATE_MODULE_WARNING ON)
    find_package(Qt6 REQUIRED COMPONENTS GuiPrivate)

    FetchContent_Declare(
        qxlsx
        GIT_REPOSITORY https://github.com/QtExcel/QXlsx.git
        GIT_TAG        8a13e1c86e5d4fb5e3b2fb09c7b632514f1d54ca # v1.5.1.1
        GIT_SHALLOW    TRUE
        EXCLUDE_FROM_ALL
        SOURCE_SUBDIR  QXlsx
    )
    FetchContent_MakeAvailable(qxlsx)

    # Its only option is /permissive on MSVC, which Qt's /permissive- overrides
    # with a warning for each file.
    set_property(TARGET QXlsx PROPERTY COMPILE_OPTIONS)
endif()

#------------------------------------------------------
# Acquisition Sources
#------------------------------------------------------

set(ACQ_CORE
    src/applybuyout.cpp
    src/applybuyout.h
    src/bucket.cpp
    src/bucket.h
    src/buyout.cpp
    src/buyout.h
    src/buyoutmanager.cpp
    src/buyoutmanager.h
    src/cacheload.cpp
    src/cacheload.h
    src/column.cpp
    src/column.h
    src/sortkey.h
    src/currency.cpp
    src/currency.h
    src/currentrow.h
    src/currencymanager.cpp
    src/currencymanager.h
    src/fetchsourcekey.h
    src/affixtable.cpp
    src/affixtable.h
    src/appsettings.cpp
    src/appsettings.h
    src/gameartwork.cpp
    src/gameartwork.h
    src/gamedata.cpp
    src/gamedata.h
    src/imagecache.cpp
    src/imagecache.h
    src/influence.cpp
    src/influence.h
    src/item.cpp
    src/item.h
    src/itemconstants.cpp
    src/itemconstants.h
    src/itemlegacy/baseimplicit.cpp
    src/itemlegacy/baseimplicit.h
    src/itemlegacy/catalyst.cpp
    src/itemlegacy/catalyst.h
    src/itemlegacy/crucible.cpp
    src/itemlegacy/discontinued.cpp
    src/itemlegacy/fracturedunique.cpp
    src/itemlegacy/harvestflask.cpp
    src/itemlegacy/incubated.cpp
    src/itemlegacy/itemlegacy.cpp
    src/itemlegacy/itemlegacy.h
    src/itemlegacy/labyrinth.cpp
    src/itemlegacy/modline.cpp
    src/itemlegacy/modline.h
    src/itemlegacy/names.h
    src/itemlegacy/oldvalue.cpp
    src/itemlegacy/renamedunique.cpp
    src/itemlegacy/retiredmod.cpp
    src/itemlegacy/rules.h
    src/itemlegacy/scourged.cpp
    src/itemlegacy/synthesised.cpp
    src/itemlegacy/uniquevariant.cpp
    src/itemlocation.cpp
    src/itemlocation.h
    src/items_model.cpp
    src/items_model.h
    src/modelprobes.h
    src/itemsmanager.cpp
    src/itemsmanager.h
    src/itemsfromwire.cpp
    src/itemsfromwire.h
    src/legacyreference.cpp
    src/legacyreference.h
    src/locationinventory.h
    src/modcatalogue.cpp
    src/modcatalogue.h
    src/modlinetable.cpp
    src/modlinetable.h
    src/modlist.cpp
    src/modlist.h
    src/modnamelist.cpp
    src/modnamelist.h
    src/modnamemap.h
    src/propertytable.cpp
    src/propertytable.h
    src/pseudomods.cpp
    src/pseudomods.h
    src/refreshoutcome.h
    src/refreshworker.cpp
    src/refreshworker.h
    src/replytimeout.h
    src/search.cpp
    src/searchjson.cpp
    src/searchjson.h
    src/search_tree.cpp
    src/search.h
    src/searchviewstate.h
    src/sessionidentity.h
    src/shop.cpp
    src/shop.h
    src/shoprender.cpp
    src/shoprender.h
    src/shopupdate.cpp
    src/shopupdate.h
    src/sourceexclusiveitems.cpp
    src/sourceexclusiveitems.h
    src/sourcekeyeditems.h
    src/textpool.cpp
    src/textpool.h
    src/tradelink.cpp
    src/tradelink.h
)

set(ACQ_FILTERS
    src/filters/fieldnumber.cpp
    src/filters/fieldnumber.h
    src/filters/filtermatchers.cpp
    src/filters/filtermatchers.h
    src/filters/itemmatcher.cpp
    src/filters/itemmatcher.h
    src/filters/modsmatcher.cpp
    src/filters/modsmatcher.h
    src/filters/filterstate.cpp
    src/filters/filterstate.h
    src/filters/filterspec.cpp
    src/filters/filterspec.h
    src/filters/itemcategories.cpp
    src/filters/itemcategories.h
)

set(ACQ_DATASTORE
    src/datastore/buyoutrepo.cpp
    src/datastore/buyoutrepo.h
    src/datastore/characterrepo.cpp
    src/datastore/characterrepo.h
    src/datastore/datastore_utils.cpp
    src/datastore/datastore_utils.h
    src/datastore/globalstore.cpp
    src/datastore/globalstore.h
    src/datastore/leaguesettings.cpp
    src/datastore/leaguesettings.h
    src/datastore/searchrepo.cpp
    src/datastore/searchrepo.h
    src/datastore/stashrepo.cpp
    src/datastore/stashrepo.h
    src/datastore/userstore.cpp
    src/datastore/userstore.h
)

set(ACQ_LEGACY
    src/legacy/glaze_meta.h
    src/legacy/legacybuyout.h
    src/legacy/legacybuyoutimporter.cpp
    src/legacy/legacybuyoutimporter.h
    src/legacy/legacycharacter.h
    src/legacy/legacydatastore.cpp
    src/legacy/legacydatastore.h
    src/legacy/legacyimportflow.cpp
    src/legacy/legacyimportflow.h
    src/legacy/legacyitem.cpp
    src/legacy/legacyitem.h
    src/legacy/legacystash.h
    src/legacy/json_glaze.h
)

# The control (#930). What both ends know is here, in the core library; the
# application's end, which needs the window, is ACQ_CONTROL_GUI.
set(ACQ_CONTROL
    src/control/controlclient.cpp
    src/control/controlclient.h
    src/control/controltools.cpp
    src/control/controltools.h
    src/control/placeselector.cpp
    src/control/placeselector.h
    src/control/rowselector.cpp
    src/control/rowselector.h
)

set(ACQ_RATELIMIT
    src/ratelimit/fetcherror.h
    src/ratelimit/gate.cpp
    src/ratelimit/gate.h
    src/ratelimit/networkcapture.cpp
    src/ratelimit/networkcapture.h
    src/ratelimit/policypump.cpp
    src/ratelimit/policypump.h
    src/ratelimit/ratelimit.cpp
    src/ratelimit/ratelimit.h
    src/ratelimit/ratelimitedrequest.cpp
    src/ratelimit/ratelimitedrequest.h
    src/ratelimit/ratelimiter.cpp
    src/ratelimit/ratelimiter.h
    src/ratelimit/ratelimitpolicy.cpp
    src/ratelimit/ratelimitpolicy.h
    src/ratelimit/scheduler.cpp
    src/ratelimit/scheduler.h
    src/ratelimit/stopsleep.cpp
    src/ratelimit/stopsleep.h
)

set(ACQ_REPOE
    src/repoe/repoe.cpp
    src/repoe/repoe.h
    src/repoe/baseitem.h
    src/repoe/itemclass.h
    src/repoe/mod.h
    src/repoe/stattranslation.h
)

set(ACQ_POE
    src/poe/poe_utils.cpp
    src/poe/poe_utils.h
    src/poe/poeapiclient.cpp
    src/poe/poeapiclient.h
    src/poe/realm.cpp
    src/poe/realm.h
    src/poe/types/character.h
    src/poe/types/cruciblenode.h
    src/poe/types/displaymode.h
    src/poe/types/frametype.h
    src/poe/types/gempage.h
    src/poe/types/gemtab.h
    src/poe/types/glaze_meta.h
    src/poe/types/item.h
    src/poe/types/itemjeweldata.h
    src/poe/types/itemmod.h
    src/poe/types/itemproperty.h
    src/poe/types/itemsocket.h
    src/poe/types/league.h
    src/poe/types/leaguerule.h
    src/poe/types/mercenaryskill.h
    src/poe/types/passivegroup.h
    src/poe/types/passivenode.h
    src/poe/types/rawjson.h
    src/poe/types/stashtab.h
    src/poe/types/website/webstashtab.h
)

# The application shell and the files outside src/ui that need Qt Widgets:
# they go into the GUI library with src/ui (#299). The rate-limit dialog and
# the MSVC check keep their places in the tree; the boundary test goes by
# library, not by folder.
set(ACQ_SHELL
    src/application.cpp
    src/application.h
    src/ratelimit/ratelimitdialog.cpp
    src/ratelimit/ratelimitdialog.h
    src/util/checkmsvc.cpp
    src/util/checkmsvc.h
)

set(ACQ_CONTROL_GUI
    src/control/controlserver.cpp
    src/control/controlserver.h
    src/control/controlservice.cpp
    src/control/controlservice.h
)

set(ACQ_UI
    src/ui/buyoutpanel.cpp
    src/ui/buyoutpanel.h
    src/ui/currencydialog.cpp
    src/ui/currencydialog.h
    src/ui/fieldvalidity.cpp
    src/ui/fieldvalidity.h
    src/ui/fittedcombobox.cpp
    src/ui/fittedcombobox.h
    src/ui/flowlayout.cpp
    src/ui/flowlayout.h
    src/ui/itemdetailspanel.cpp
    src/ui/itemdetailspanel.h
    src/ui/itemtooltip.cpp
    src/ui/itemtooltip.h
    src/ui/itemtooltiptext.cpp
    src/ui/itemtooltiptext.h
    src/ui/logindialog.cpp
    src/ui/logindialog.h
    src/ui/logpanel.cpp
    src/ui/logpanel.h
    src/ui/mainwindow_bridge.cpp
    src/ui/mainwindow_bridge.h
    src/ui/mainwindow.cpp
    src/ui/mainwindow.h
    src/ui/mainwindowhelpers.cpp
    src/ui/mainwindowhelpers.h
    src/ui/menuchoicebutton.cpp
    src/ui/menuchoicebutton.h
    src/ui/modsfilterform.cpp
    src/ui/modsfilterform.h
    src/ui/searchcombobox.cpp
    src/ui/searchcombobox.h
    src/ui/searchform.cpp
    src/ui/searchform.h
    src/ui/shophistorydialog.cpp
    src/ui/shophistorydialog.h
    src/ui/treeviewcontroller.cpp
    src/ui/treeviewcontroller.h
    src/ui/uidelays.h
    src/ui/updateprompt.cpp
    src/ui/updateprompt.h
    src/ui/verticalscrollarea.cpp
    src/ui/verticalscrollarea.h
    # Forms
    src/ui/itemdetailspanel.ui
    src/ui/logindialog.ui
    src/ui/mainwindow.ui
)

set(ACQ_UTIL
    src/util/credential.h
    src/util/databackup.cpp
    src/util/databackup.h
    src/util/datadirlock.cpp
    src/util/datadirlock.h
    src/util/fatalerror.cpp
    src/util/fatalerror.h
    src/util/glaze_qt.h
    src/util/json_glaze.h
    src/util/gunzip.cpp
    src/util/gunzip.h
    src/util/json_readers.cpp
    src/util/json_readers.h
    src/util/json_writers.cpp
    src/util/json_writers.h
    src/util/logging.cpp
    src/util/logging.h
    src/util/mcpprotocol.cpp
    src/util/mcpprotocol.h
    src/util/networkmanager.cpp
    src/util/networkmanager.h
    src/util/oauthmanager.cpp
    src/util/oauthmanager.h
    src/util/oauthtoken.cpp
    src/util/oauthtoken.h
    src/util/poecookiejar.cpp
    src/util/poecookiejar.h
    src/util/programstate.h
    src/util/spdlog_qt.h
    src/util/text.cpp
    src/util/text.h
    src/util/updatechecker.cpp
    src/util/updatechecker.h
)

#------------------------------------------------------
# Resources
#------------------------------------------------------

set(ACQ_RESOURCES
    assets/backgrounds/ElderBackground_1x1.png
    assets/backgrounds/ElderBackground_1x3.png
    assets/backgrounds/ElderBackground_1x4.png
    assets/backgrounds/ElderBackground_2x1.png
    assets/backgrounds/ElderBackground_2x2.png
    assets/backgrounds/ElderBackground_2x3.png
    assets/backgrounds/ElderBackground_2x4.png
    assets/backgrounds/ShaperBackground_1x1.png
    assets/backgrounds/ShaperBackground_1x3.png
    assets/backgrounds/ShaperBackground_1x4.png
    assets/backgrounds/ShaperBackground_2x1.png
    assets/backgrounds/ShaperBackground_2x2.png
    assets/backgrounds/ShaperBackground_2x3.png
    assets/backgrounds/ShaperBackground_2x4.png
    assets/fonts/Fontin-SmallCaps.ttf
    assets/headers/CurrencyLeft.png
    assets/headers/CurrencyRight.png
    assets/headers/CurrencyMiddle.png
    assets/headers/GemLeft.png
    assets/headers/GemRight.png
    assets/headers/GemMiddle.png
    assets/headers/MagicLeft.png
    assets/headers/MagicRight.png
    assets/headers/MagicMiddle.png
    assets/headers/RareLeft.png
    assets/headers/RareRight.png
    assets/headers/RareMiddle.png
    assets/headers/RareSingleLineLeft.png
    assets/headers/RareSingleLineRight.png
    assets/headers/RareSingleLineMiddle.png
    assets/headers/UniqueLeft.png
    assets/headers/UniqueRight.png
    assets/headers/UniqueMiddle.png
    assets/headers/UniqueSingleLineLeft.png
    assets/headers/UniqueSingleLineRight.png
    assets/headers/UniqueSingleLineMiddle.png
    assets/headers/WhiteLeft.png
    assets/headers/WhiteRight.png
    assets/headers/WhiteMiddle.png
    assets/icons/icon.svg
    assets/separators/SeparatorWhite.png
    assets/separators/SeparatorMagic.png
    assets/separators/SeparatorRare.png
    assets/separators/SeparatorUnique.png
    assets/separators/SeparatorGem.png
    assets/separators/SeparatorCurrency.png
    assets/sockets/Socket_A.png
    assets/sockets/Socket_D.png
    assets/sockets/Socket_G.png
    assets/sockets/Socket_I.png
    assets/sockets/Socket_Link_Horizontal.png
    assets/sockets/Socket_Link_Vertical.png
    assets/sockets/Socket_S.png
    assets/symbols/CrusaderSymbol.png
    assets/symbols/EaterOfWorldsSymbol.png
    assets/symbols/ElderSymbol.png
    assets/symbols/FracturedSymbol.png
    assets/symbols/HunterSymbol.png
    assets/symbols/RedeemerSymbol.png
    assets/symbols/SearingExarchSymbol.png
    assets/symbols/ShaperSymbol.png
    assets/symbols/SynthesisedSymbol.png
    assets/symbols/WarlordSymbol.png
)

#------------------------------------------------------
# Other files
#------------------------------------------------------

# Automatically populate and include the versions header file.
configure_file("src/version_defines.h.in" "version_defines.h" @ONLY)

#------------------------------------------------------
# Qt Project Setup
#------------------------------------------------------

find_package(Qt6 6.11 REQUIRED COMPONENTS Core Gui Network NetworkAuth Sql Test Widgets)

# Every job on GitHub Actions builds with the one pinned Qt, whatever
# installed it: there the Qt found here must be the version on the QT_VERSION
# line of .github/workflows/tests.yml, which cmake/qt_pin.cmake reads from the
# checkout (BUILD.md, "Where CI runs"). A build anywhere else takes the Qt it
# is pointed at, and reads no workflow.
if("$ENV{GITHUB_ACTIONS}" STREQUAL "true")
    include(cmake/qt_pin.cmake)
    acq_check_qt_pin("${Qt6_VERSION}" "${CMAKE_CURRENT_SOURCE_DIR}/.github/workflows/tests.yml")
endif()

qt_standard_project_setup()

#------------------------------------------------------
# First-party targets
#------------------------------------------------------

# One set of warning flags for every first-party target, and none for the
# fetched dependencies or deps/. ACQ_WERROR turns warnings into errors; only
# the pull-request test job sets it, so a newer compiler on a release build
# warns instead of failing.
option(ACQ_WERROR "Treat warnings in first-party code as errors." OFF)
add_library(acq_warnings INTERFACE)
target_compile_options(acq_warnings INTERFACE
    $<$<CXX_COMPILER_ID:GNU,Clang,AppleClang>:-Wall>
    $<$<CXX_COMPILER_ID:GNU,Clang,AppleClang>:-Wextra>
    $<$<CXX_COMPILER_ID:GNU,Clang,AppleClang>:-Wsuggest-override>
    $<$<CXX_COMPILER_ID:MSVC>:/W4>
    # "Not all control paths return a value". Qt does not tell MSVC that
    # qFatal() never returns (qlogging.h), so MSVC reports every function that
    # ends in one. GCC checks the same code with -Wreturn-type.
    $<$<CXX_COMPILER_ID:MSVC>:/wd4715>
    $<$<AND:$<BOOL:${ACQ_WERROR}>,$<CXX_COMPILER_ID:GNU,Clang,AppleClang>>:-Werror>
    # A call to an API newer than CMAKE_OSX_DEPLOYMENT_TARGET, not guarded by
    # @available, is only a warning by default; the DMG's macOS floor needs it
    # to fail, in every build (BUILD.md, "Platform Notes").
    $<$<CXX_COMPILER_ID:AppleClang>:-Werror=unguarded-availability>
    $<$<AND:$<BOOL:${ACQ_WERROR}>,$<CXX_COMPILER_ID:MSVC>>:/WX>
)

# Qt's strict mode, at the oldest Qt this builds with (find_package above): no
# implicit conversion from QByteArray, no connection without a context. A newer
# Qt adds no rule until the number is raised; -Wall reports deprecated calls.
target_compile_definitions(acq_warnings INTERFACE QT_ENABLE_STRICT_MODE_UP_TO=0x060B00)

# MSVC would have standard C functions replaced by ones only it has.
target_compile_definitions(acq_warnings INTERFACE
    $<$<CXX_COMPILER_ID:MSVC>:_CRT_SECURE_NO_WARNINGS>)

# The job pool the first-party sources compile in, sized from memory (#476).
include(cmake/compile_pool.cmake)

# Call this on every first-party target (the libraries, the app, the tests
# and the benchmarks) right after creating it: it sets the language level and
# links the warning flags first, so a dependency's own flags (glaze's
# -Wno-missing-braces) come after them on every target alike. It also puts
# the target's compiles in the memory-sized job pool.
#
# The directory of the target's generated moc and ui files is passed with -I,
# where CMake's default is -isystem. Clang takes a header for a system header
# when the include that first reaches it stands in one, and clang-tidy reports
# nothing in a system header: ui_mainwindow.h includes three headers of
# src/ui, and nothing was reported in them for the sources that include it
# first (#1042). So the generated files are held to the warning flags too.
function(acq_first_party target)
    set_target_properties(${target} PROPERTIES
        CXX_STANDARD 23
        CXX_STANDARD_REQUIRED YES
        CXX_EXTENSIONS NO
        JOB_POOL_COMPILE acq_compile
        AUTOGEN_USE_SYSTEM_INCLUDE OFF
    )
    target_link_libraries(${target} PRIVATE acq_warnings)
endfunction()

# This target is the build gate for the filter core: its include and link
# closure deliberately contains no Qt Widgets module.
qt_add_library(acquisition_filters STATIC ${ACQ_FILTERS})
acq_first_party(acquisition_filters)
target_include_directories(acquisition_filters PUBLIC "${acquisition_SOURCE_DIR}/src")
target_link_libraries(acquisition_filters
    PUBLIC
        Qt6::Core
        Qt6::Gui
    # Item's include closure reaches ItemLocation's Qt Network/spdlog formatter,
    # and poe::ItemMod's glaze reader for GGG's "flags": [] quirk.
    # These remain deliberately non-widget so the filter-core boundary stays intact.
    PRIVATE
        Qt6::Network
        glaze::glaze
        spdlog::spdlog
)

# The core library: everything but the widgets (#299). Its sources include no
# widget header, and neither it nor a library it links is built on a Qt
# Widgets module or hands one on; core_boundary holds that line. The test can
# ask only about a target, so each library is linked by its target's name, in
# this directory.
qt_add_library(acquisition_core STATIC
    ${ACQ_CORE}
    ${ACQ_CONTROL}
    ${ACQ_DATASTORE}
    ${ACQ_RATELIMIT}
    ${ACQ_REPOE}
    ${ACQ_POE}
    ${ACQ_UTIL}
    # Generated version header
    "${CMAKE_BINARY_DIR}/version_defines.h"
)
acq_first_party(acquisition_core)

qt_add_resources(acquisition_core
    PREFIX "/"
    BASE "assets"
    FILES ${ACQ_RESOURCES}
)

# The legacy reference dataset (#840), which tools/legacy_dataset writes and
# the `legacy_dataset` test compares with what it would write. It is carried
# in the application, not downloaded (LegacyReference::bundledPath).
qt_add_resources(acquisition_core "legacy_reference"
    PREFIX "/gamedata"
    BASE "data/legacy"
    FILES data/legacy/legacy_reference.json
)

# Setup include directories.
target_include_directories(acquisition_core PUBLIC
    "${acquisition_SOURCE_DIR}/src"
    "${acquisition_BINARY_DIR}"
)

add_subdirectory(deps/qdarkstyle)

# Link required libraries.
target_link_libraries(acquisition_core PUBLIC
    acquisition_filters
    # Qt libraries
    Qt6::Core
    Qt6::Gui
    Qt6::Network
    Qt6::NetworkAuth
    Qt6::Sql
    # External libraries
    glaze::glaze
    QCoro6::Core
    QCoro6::Network
    sentry::sentry
    semver
    spdlog::spdlog
)

# The GUI library: the widgets and the application shell that builds them.
qt_add_library(acquisition_gui STATIC
    ${ACQ_CONTROL_GUI}
    ${ACQ_SHELL}
    ${ACQ_UI}
)
acq_first_party(acquisition_gui)
target_link_libraries(acquisition_gui PUBLIC
    acquisition_core
    Qt6::Widgets
    qdarkstyle
)

# The legacy buyout importer and its menu flow (#302): the only library that
# links QXlsx. ACQ_LEGACY_IMPORT reaches every target that links the GUI
# library, so the main window and the tests see whether it is built.
if(ACQ_LEGACY_IMPORT)
    qt_add_library(acquisition_legacy STATIC ${ACQ_LEGACY})
    acq_first_party(acquisition_legacy)
    # Widgets and QXlsx stay private: no header of the library names
    # either, and the importer's GUILESS suites are compiled without widgets.
    target_link_libraries(acquisition_legacy
        PUBLIC
            acquisition_core
        PRIVATE
            Qt6::Widgets
            QXlsx::QXlsx
    )
    target_link_libraries(acquisition_gui PUBLIC acquisition_legacy)
    target_compile_definitions(acquisition_gui PUBLIC ACQ_LEGACY_IMPORT)
endif()

# The libraries the application is built from, for the per-platform compile
# options below (exception handling, debug information).
set(ACQ_APP_LIBRARIES acquisition_core acquisition_gui)
if(ACQ_LEGACY_IMPORT)
    list(APPEND ACQ_APP_LIBRARIES acquisition_legacy)
endif()

qt_add_executable(acquisition WIN32 MACOSX_BUNDLE
    src/main.cpp
)
acq_first_party(acquisition)

target_link_libraries(acquisition PRIVATE acquisition_gui)

#----------------------------------
# Platform-specific section
#----------------------------------

if(WIN32)

    # /Zi makes every compile write into one shared .pdb, which a compiler
    # cache cannot store, so ccache passes such a compile straight through.
    # ACQ_MSVC_EMBEDDED_DEBUG_INFO asks for /Z7 instead, which keeps each
    # file's debug information in its own object. Only the pull-request test
    # job sets it (BUILD.md, "Where CI runs"); release builds keep /Zi.
    option(ACQ_MSVC_EMBEDDED_DEBUG_INFO
        "MSVC: /Z7 instead of /Zi, so a compiler cache can store the objects." OFF)
    foreach(library IN LISTS ACQ_APP_LIBRARIES)
        target_compile_options(${library} PRIVATE
            $<$<CXX_COMPILER_ID:MSVC>:/EHsc>
            $<$<AND:$<CXX_COMPILER_ID:MSVC>,$<NOT:$<CONFIG:Debug>>>:$<IF:$<BOOL:${ACQ_MSVC_EMBEDDED_DEBUG_INFO}>,/Z7,/Zi>>
        )
    endforeach()
    target_link_options(acquisition PRIVATE
        $<$<AND:$<CXX_COMPILER_ID:MSVC>,$<NOT:$<CONFIG:Debug>>>:/DEBUG>
        $<$<AND:$<CXX_COMPILER_ID:MSVC>,$<NOT:$<CONFIG:Debug>>>:/OPT:REF>
        $<$<AND:$<CXX_COMPILER_ID:MSVC>,$<NOT:$<CONFIG:Debug>>>:/OPT:ICF>
    )

    # Define versions for the versioninfo.
    math(EXPR app_version_major "${acquisition_VERSION_MAJOR} + 0")
    math(EXPR app_version_minor "${acquisition_VERSION_MINOR} + 0")
    math(EXPR app_version_patch "${acquisition_VERSION_PATCH} + 0")
    # Always zero: the project rejects tweak versions (see the VERSION checks
    # at the top of this file), so the fourth VERSIONINFO field is unused.
    set(app_version_tweak 0)

    # Define the rest of the versioninfo data.
    set(app_company_name        "")
    set(app_file_description    "")
    set(app_file_version        "${app_version_string}")
    set(app_internal_name       "${app_name}")
    set(app_legal_copyright     "${app_copyright}")
    set(app_legal_trademark     "${app_trademark}")
    set(app_original_filename   "${app_name}.exe")
    set(app_product_name        "${app_name}")
    set(app_product_version     "${app_version_string}")
    set(app_icon                "${acquisition_SOURCE_DIR}/assets/icons/icon.ico")

    # Create the windows VERSIONINFO resource file.
    configure_file(version_info.rc.in version_info.rc @ONLY)

    target_sources(acquisition PRIVATE
        "${app_icon}"
        "version_info.rc")
        
elseif(APPLE)

    set(macos_app_icon "${acquisition_SOURCE_DIR}/assets/icons/icon.icns")

    # Setup the macOS bundle
    set_target_properties(acquisition PROPERTIES
        MACOSX_BUNDLE TRUE
        MACOSX_BUNDLE_BUNDLE_NAME "Acquisition"
        MACOSX_BUNDLE_BUNDLE_VERSION "${app_version}"
        MACOSX_BUNDLE_COPYRIGHT "${app_copyright}"
        # build-macos.yml checks the packaged bundle for this: change both.
        MACOSX_BUNDLE_GUI_IDENTIFIER "com.smallcatlabs.acquisition"
        MACOSX_BUNDLE_ICON_FILE "icon.icns"
        MACOSX_BUNDLE_INFO_STRING "${acquisition_DESCRIPTION}"
        MACOSX_BUNDLE_SHORT_VERSION_STRING "${app_version}"
    )

    # Add the macOS application icon
    target_sources(acquisition PRIVATE "${macos_app_icon}")
    set_source_files_properties("${macos_app_icon}" PROPERTIES
        MACOSX_PACKAGE_LOCATION "Resources"
    )

    # The licence and the third-party notices ship in the bundle.
    target_sources(acquisition PRIVATE LICENSE THIRD_PARTY_NOTICES.txt)
    set_source_files_properties(LICENSE THIRD_PARTY_NOTICES.txt PROPERTIES
        MACOSX_PACKAGE_LOCATION "Resources"
    )
    
    # Generate debugging symbols file.
    target_compile_options(acquisition PRIVATE $<$<NOT:$<CONFIG:Debug>>:-g>)
    add_custom_command(TARGET acquisition POST_BUILD
        COMMAND xcrun dsymutil
            "$<TARGET_FILE:acquisition>"
            -o "${CMAKE_BINARY_DIR}/acquisition_${app_version_string}.dSYM"
        VERBATIM
    )
    
elseif(UNIX)

    # Link OpenSSL on Linux.
    find_package(OpenSSL REQUIRED)
    target_link_libraries(acquisition_core PUBLIC OpenSSL::SSL OpenSSL::Crypto)

    # Generate debug symbols.
    foreach(library IN LISTS ACQ_APP_LIBRARIES)
        target_compile_options(${library} PRIVATE $<$<NOT:$<CONFIG:Debug>>:-g>)
    endforeach()
    target_compile_options(acquisition PRIVATE $<$<NOT:$<CONFIG:Debug>>:-g>)
    if(CMAKE_OBJCOPY AND CMAKE_STRIP)
        set(binary "$<TARGET_FILE:acquisition>")
        add_custom_command(TARGET acquisition POST_BUILD
            COMMAND ${CMAKE_OBJCOPY} --only-keep-debug "${binary}" "${binary}.debug"
            COMMAND ${CMAKE_STRIP} --strip-debug --strip-unneeded "${binary}"
            COMMAND ${CMAKE_OBJCOPY} "--add-gnu-debuglink=${binary}.debug" "${binary}"
            COMMAND chmod -x "${binary}.debug"
            VERBATIM
        )
    else()
        message(NOTICE "Could not create acquisition.debug")
    endif()
    
endif()

#------------------------------------------------------
# Crashpad for Sentry
#------------------------------------------------------

# Make sure the crashpad handler is copied next to the output executable.
# Ask CMake for the handler's location rather than assuming a single-config
# output layout: multi-config generators (e.g. Visual Studio) put it under a
# per-config subdirectory of crashpad_build/handler/.
set(CRASHPAD_HANDLER_DST "$<TARGET_FILE_DIR:acquisition>/$<TARGET_FILE_NAME:crashpad_handler>")
add_dependencies(acquisition crashpad_handler)
add_custom_command(TARGET acquisition POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:crashpad_handler>" "${CRASHPAD_HANDLER_DST}"
    COMMAND_EXPAND_LISTS
    VERBATIM
)

# On Windows, Crashpad's module for Windows Error Reporting goes beside the
# handler, where sentry looks for it. Without it no report is sent of a
# __fastfail, which is how qFatal() ends the process there (#903).
if(WIN32)
    add_dependencies(acquisition crashpad_wer)
    add_custom_command(TARGET acquisition POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "$<TARGET_FILE:crashpad_wer>" "$<TARGET_FILE_DIR:acquisition>"
        VERBATIM
    )
    install(FILES "$<TARGET_FILE:crashpad_wer>"
        DESTINATION "${CMAKE_INSTALL_BINDIR}"
        COMPONENT Runtime
    )
endif()

# Install the application and the Crashpad handler it launches at runtime.
install(TARGETS acquisition
    BUNDLE DESTINATION . COMPONENT Runtime
    RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}" COMPONENT Runtime
)

if(APPLE)
    install(PROGRAMS "$<TARGET_FILE:crashpad_handler>"
        DESTINATION "acquisition.app/Contents/MacOS"
        COMPONENT Runtime
    )
else()
    install(PROGRAMS "$<TARGET_FILE:crashpad_handler>"
        DESTINATION "${CMAKE_INSTALL_BINDIR}"
        COMPONENT Runtime
    )
endif()

# On macOS both are in the bundle.
if(NOT APPLE)
    install(FILES LICENSE THIRD_PARTY_NOTICES.txt
        DESTINATION "${CMAKE_INSTALL_DOCDIR}"
        COMPONENT Runtime
    )
endif()

if(UNIX AND NOT APPLE)
    install(FILES acquisition.desktop
        DESTINATION "${CMAKE_INSTALL_DATAROOTDIR}/applications"
        COMPONENT Runtime
    )
endif()

if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
