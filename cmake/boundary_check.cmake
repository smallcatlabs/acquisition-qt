# Enforces a library boundary: the sources of one library may not reach Qt
# Widgets or another library's headers. Two boundaries use it (see
# tests/CMakeLists.txt): the filter core (Phase 5, non-spec D5) and the core library
# (#299), neither of which may reach the UI. The core library may not link
# Qt Widgets either.
#
# Three checks, because none alone is sufficient:
#
#   1. Includes. The library links only non-widget Qt modules, but it is a
#      STATIC archive, so its "link" step only archives -- it never resolves
#      symbols and cannot reject anything. Whether a widget header even
#      compiles there depends on the Qt layout (unreachable with macOS
#      frameworks, reachable through the umbrella include dir on a normal Unix
#      install), so the include ban has to be checked explicitly rather than
#      assumed.
#
#   2. Undefined symbols. An include ban cannot see through a header that has
#      already been included elsewhere in the closure, so also assert the
#      archive asks the linker for no widget symbols. Skipped when nm is
#      unavailable (e.g. MSVC), where check 1 still applies.
#
#   3. Link libraries. A library can link Qt Widgets and use none of it, which
#      checks 1 and 2 cannot see, and whatever links the library then links
#      Qt Widgets too. Qt6::Widgets gives the definition QT_WIDGETS_LIB to
#      every target that links it, or that links a library handing it on (a
#      PUBLIC or INTERFACE dependency, followed to the end), whatever name it
#      is linked by: Qt::Widgets, a module built on it such as
#      Qt6::PrintSupport, a library of this project. CMake works that out
#      when it generates, and tests/CMakeLists.txt asks it, of the library
#      and of each library on its link list, whether the definition is among
#      those the target is compiled with or among those it hands on.
#
#      Only a target can be asked, so every entry of the link list has to be
#      a target's name, as each is today. Any other entry is a violation: an
#      expression, a bare library name, a flag, and the `::@` markers CMake
#      puts around a library linked from another directory, where its name
#      is looked up. So is an entry of the list CMake generates from that was
#      not asked about.
#
#      A static library hands on nothing of what it links privately, so a
#      private dependency shows on the library that names it and nowhere
#      else: one named by a library that is not itself on the checked
#      library's link list is not seen. Run where LINKS_FILE is given.
#
# Every violation names the file, the line and the include, the archive
# member and the symbol, or the library linked.
#
# Invoked as a CTest test (cmake -P) with:
#   BOUNDARY        what is checked, for the report ("The filter core")
#   SOURCES_DIR     every .h and .cpp under this directory is checked, or
#   SOURCES_FILE    a file listing the sources to check, one path per line
#                   (relative paths are taken from the working directory)
#   SRC_DIR         the directory includes are relative to (src/), with
#   FORBIDDEN_FILE  optionally, a file listing headers of other libraries the
#                   sources may not include, one path per line
#   ARCHIVE         the library's archive, for check 2
#   LINKS_FILE      optionally, for check 3, what CMake wrote when it
#                   generated, a line each:
#                     asked <target> <1 or 0>  for the library and for each
#                         entry of its link list that names a target: 1 when
#                         the target is compiled with QT_WIDGETS_LIB or
#                         hands it on
#                     refused <entry>  an entry that names no target
#                     linked <entry>   an entry of the list as CMake held it
#                         when it generated
#                   with
#   WIDGETS_SEEN    the answer for Qt6::Widgets itself, which must be 1

# A script run with -P starts with no policy set, and before CMake 4.0 that
# means if() does not know IN_LIST (CMP0057) and the check stops with an
# error. The project's minimum sets it.
cmake_minimum_required(VERSION 3.24)

# A line is read as the file has it, under its own number
# (cmake/source_lines.cmake).
include("${CMAKE_CURRENT_LIST_DIR}/source_lines.cmake")

# Widget headers, and the class names their symbols carry.
set(forbidden_headers
    QtWidgets
    QWidget
    QLayout
    QBoxLayout
    QVBoxLayout
    QHBoxLayout
    QGridLayout
    QFormLayout
    QLineEdit
    QComboBox
    QCheckBox
    QPushButton
    QAbstractButton
    QLabel
    QCompleter
    QAbstractItemView
    QApplication
    QMainWindow
    QDialog
    QMessageBox
    QTreeView
    QTreeWidget
    QStyle
)

if(DEFINED SOURCES_FILE)
    file(STRINGS "${SOURCES_FILE}" sources)
else()
    file(GLOB_RECURSE sources "${SOURCES_DIR}/*.h" "${SOURCES_DIR}/*.cpp")
endif()
if(NOT sources)
    message(FATAL_ERROR "${BOUNDARY} boundary check: no sources to check")
endif()

# Other libraries' headers, as an include names them: relative to SRC_DIR.
set(foreign_headers "")
if(DEFINED FORBIDDEN_FILE)
    file(STRINGS "${FORBIDDEN_FILE}" foreign_paths)
    foreach(path IN LISTS foreign_paths)
        # A relative path is taken from the working directory.
        get_filename_component(path "${path}" ABSOLUTE)
        file(RELATIVE_PATH relative "${SRC_DIR}" "${path}")
        list(APPEND foreign_headers "${relative}")
    endforeach()
endif()

# What checks 2 and 3 find is a list. What check 1 finds is a string: a list
# cannot hold a source line.
set(violations "")
set(include_violations "")

foreach(source IN LISTS sources)
    acq_read_source_lines("${source}" lines)
    set(number 0)
    foreach(element IN LISTS lines)
        math(EXPR number "${number} + 1")
        # No line is an include that does not begin as one, and the pattern
        # reads an element as it reads the line.
        if(NOT element MATCHES "^[ \t]*#[ \t]*include")
            continue()
        endif()
        acq_source_line("${element}" line)
        if(NOT line MATCHES "#[ \t]*include[ \t]*[\"<]([^\">]+)[\">]")
            continue()
        endif()
        set(target "${CMAKE_MATCH_1}")
        set(forbidden FALSE)
        if(target MATCHES "^ui/")
            set(forbidden TRUE)
        endif()
        foreach(header IN LISTS forbidden_headers)
            if((target STREQUAL header) OR (target MATCHES "^${header}/"))
                set(forbidden TRUE)
            endif()
        endforeach()
        if(target IN_LIST foreign_headers)
            set(forbidden TRUE)
        endif()
        if(forbidden)
            string(STRIP "${line}" shown)
            string(APPEND include_violations "\n  ${source}:${number}: ${shown}")
        endif()
    endforeach()
endforeach()

# A symbol names a class by its length and its name (Itanium mangling:
# 6QStyle), so QStyle is not found in QStyleHints, a Qt Gui class.
find_program(NM_EXECUTABLE NAMES nm llvm-nm)
if(NM_EXECUTABLE AND EXISTS "${ARCHIVE}")
    execute_process(
        COMMAND "${NM_EXECUTABLE}" -u "${ARCHIVE}"
        OUTPUT_VARIABLE undefined_symbols
        ERROR_VARIABLE nm_errors
        RESULT_VARIABLE nm_result
    )
    if(NOT nm_result EQUAL 0)
        message(WARNING "${BOUNDARY} boundary check: ${NM_EXECUTABLE} failed: ${nm_errors}")
    else()
        set(patterns "")
        foreach(header IN LISTS forbidden_headers)
            if(NOT header STREQUAL "QtWidgets")
                string(LENGTH "${header}" length)
                list(APPEND patterns "(^|[^0-9])${length}${header}")
            endif()
        endforeach()
        string(REPLACE "\n" ";" symbol_lines "${undefined_symbols}")
        set(member "${ARCHIVE}")
        foreach(symbol_line IN LISTS symbol_lines)
            string(STRIP "${symbol_line}" symbol_line)
            if(symbol_line MATCHES ":$")
                # The archive member the symbols below belong to.
                string(REGEX REPLACE ":$" "" member "${symbol_line}")
                continue()
            endif()
            string(REGEX REPLACE "^.*[ \t]" "" symbol "${symbol_line}")
            foreach(pattern IN LISTS patterns)
                if(symbol MATCHES "${pattern}")
                    list(APPEND violations "${member}: undefined symbol ${symbol}")
                endif()
            endforeach()
        endforeach()
    endif()
else()
    message(STATUS "${BOUNDARY} boundary check: nm unavailable, checking includes only")
endif()

if(DEFINED LINKS_FILE)
    if(NOT WIDGETS_SEEN STREQUAL "1")
        message(FATAL_ERROR "${BOUNDARY} boundary check: Qt6::Widgets does not "
            "give QT_WIDGETS_LIB to what links it, so check 3 would see nothing")
    endif()
    file(STRINGS "${LINKS_FILE}" link_lines)
    set(answered "")
    set(linked "")
    foreach(line IN LISTS link_lines)
        if(line MATCHES "^asked ([^ ]+) ([01])$")
            list(APPEND answered "${CMAKE_MATCH_1}")
            if(CMAKE_MATCH_2 EQUAL 1)
                list(APPEND violations
                    "link libraries: ${CMAKE_MATCH_1} is Qt Widgets or is built on it")
            endif()
        elseif(line MATCHES "^refused (.+)$")
            set(entry "${CMAKE_MATCH_1}")
            list(APPEND answered "${entry}")
            if(entry MATCHES "^::@")
                # One marker opens and one closes: the same line for both.
                list(APPEND violations
                    "link libraries: a library is linked from another directory (CMake marks it ::@), where its name is looked up, so it cannot be asked: link it in the directory that makes the checked library")
            else()
                list(APPEND violations
                    "link libraries: ${entry} is not a target's name, so it cannot be asked: link the library by its target's name")
            endif()
        elseif(line MATCHES "^linked (.+)$")
            list(APPEND linked "${CMAKE_MATCH_1}")
        elseif(NOT line MATCHES "^linked *$")
            list(APPEND violations "${LINKS_FILE}: not a line of check 3: ${line}")
        endif()
    endforeach()
    if(linked STREQUAL "")
        message(FATAL_ERROR "${BOUNDARY} boundary check: no link libraries to check")
    endif()
    foreach(library IN LISTS linked)
        list(FIND answered "${library}" at)
        if(at EQUAL -1)
            list(APPEND violations
                "link libraries: ${library} is linked and was not asked about")
        endif()
    endforeach()
endif()

set(report "${include_violations}")
if(violations)
    list(REMOVE_DUPLICATES violations)
    string(REPLACE ";" "\n  " rest "${violations}")
    string(APPEND report "\n  ${rest}")
endif()
if(NOT report STREQUAL "")
    message(FATAL_ERROR "${BOUNDARY} must not reach the UI or the headers of a library above it:${report}")
endif()

message(STATUS "${BOUNDARY} boundary check: OK")
