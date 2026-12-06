# SPDX-License-Identifier: GPL-3.0-or-later

# Enforces the one way into glaze (src/util/json_glaze.h, #476), and the
# legacy importer's own way in beside it (src/legacy/json_glaze.h, #302).
#
# glaze reflects any struct it is given, so a file that includes glaze without
# the project's own declarations for a type (the glaze_meta.h files) compiles
# and quietly reads and writes other JSON. So:
#
#   1. only src/util/glaze_qt.h includes a glaze header;
#   2. only the glaze_meta.h files and src/util/json_glaze.h include
#      util/glaze_qt.h, and each glaze_meta.h is included only by the
#      json_glaze.h of its own directory's way in: poe/types/glaze_meta.h by
#      util/json_glaze.h, legacy/glaze_meta.h by legacy/json_glaze.h;
#   3. no header includes util/json_glaze.h or legacy/json_glaze.h, which are
#      too expensive to hand to every file that includes the header, except
#      that legacy/json_glaze.h is built on util/json_glaze.h;
#   4. a file under src/legacy/ reads JSON through legacy/json_glaze.h, so it
#      cannot read a legacy type without the legacy declarations.
#
# Every violation names the file, the line and the rule. A line is read as
# the file has it, under its own number (cmake/source_lines.cmake).
#
# Invoked as a CTest test (cmake -P) with:
#   SOURCE_DIR  the repository root; every .h and .cpp under src/ and tests/
#               is checked

include("${CMAKE_CURRENT_LIST_DIR}/source_lines.cmake")

file(GLOB_RECURSE sources RELATIVE "${SOURCE_DIR}"
    "${SOURCE_DIR}/src/*.h" "${SOURCE_DIR}/src/*.cpp"
    "${SOURCE_DIR}/tests/*.h" "${SOURCE_DIR}/tests/*.cpp")

# A string: a list cannot hold a source line.
set(report "")
foreach(source IN LISTS sources)
    acq_read_source_lines("${SOURCE_DIR}/${source}" lines)
    set(number 0)
    foreach(element IN LISTS lines)
        math(EXPR number "${number} + 1")
        # No line is an include that does not begin as one, and the pattern
        # reads an element as it reads the line. What follows the word is
        # the rules' to read: a blank or none, a comment, the header.
        if(NOT element MATCHES "^[ \t]*#[ \t]*include")
            continue()
        endif()
        acq_source_line("${element}" line)
        string(STRIP "${line}" shown)
        set(where "\n  ${source}:${number}: ${shown}\n    ")
        if(line MATCHES "[<\"]glaze/" AND NOT source STREQUAL "src/util/glaze_qt.h")
            string(APPEND report "${where}only src/util/glaze_qt.h includes a glaze header")
        endif()
        if(line MATCHES "\"util/glaze_qt\\.h\""
           AND NOT source MATCHES "^src/(util/json_glaze|poe/types/glaze_meta|legacy/glaze_meta)\\.h$")
            string(APPEND report "${where}util/glaze_qt.h is included through util/json_glaze.h")
        endif()
        if(line MATCHES "\"legacy/glaze_meta\\.h\"")
            if(NOT source STREQUAL "src/legacy/json_glaze.h")
                string(APPEND report "${where}legacy/glaze_meta.h is included through legacy/json_glaze.h")
            endif()
        elseif(line MATCHES "glaze_meta\\.h\"" AND NOT source STREQUAL "src/util/json_glaze.h")
            string(APPEND report "${where}a glaze_meta.h is included through util/json_glaze.h")
        endif()
        if(line MATCHES "\"(util|legacy)/json_glaze\\.h\"" AND source MATCHES "\\.h$"
           AND NOT source STREQUAL "src/legacy/json_glaze.h")
            string(APPEND report "${where}a json_glaze.h is included from .cpp files only")
        endif()
        if(line MATCHES "\"util/json_glaze\\.h\"" AND source MATCHES "^src/legacy/"
           AND NOT source STREQUAL "src/legacy/json_glaze.h")
            string(APPEND report "${where}a file of the legacy importer includes legacy/json_glaze.h")
        endif()
    endforeach()
endforeach()

if(NOT report STREQUAL "")
    message(FATAL_ERROR
        "The way into glaze is src/util/json_glaze.h (src/legacy/json_glaze.h for the legacy importer), from a .cpp file:${report}")
endif()
list(LENGTH sources count)
message(STATUS "glaze is reached only through util/json_glaze.h (${count} files checked).")
