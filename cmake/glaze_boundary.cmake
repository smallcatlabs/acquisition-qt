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
# Every violation names the file, the line and the rule.
#
# Invoked as a CTest test (cmake -P) with:
#   SOURCE_DIR   the repository root; every .h and .cpp under src/ and tests/
#                is checked
#   CONTROL_DIR  a directory of the build tree for the control

# A source's lines, each as the file has it (cmake/source_lines.cmake).
include("${CMAKE_CURRENT_LIST_DIR}/source_lines.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/check_control.cmake")

# What the rules find under SOURCE_DIR, and how many files were read.
function(acq_glaze_boundary SOURCE_DIR out_report out_count)
    file(GLOB_RECURSE sources RELATIVE "${SOURCE_DIR}"
        "${SOURCE_DIR}/src/*.h" "${SOURCE_DIR}/src/*.cpp"
        "${SOURCE_DIR}/tests/*.h" "${SOURCE_DIR}/tests/*.cpp")

    # A string: a list cannot hold a source line.
    set(report "")
    foreach(source IN LISTS sources)
        acq_read_source_lines("${SOURCE_DIR}/${source}" includes "^[ \t]*#[ \t]*include[ \t]")
        foreach(element IN LISTS includes)
            acq_source_line("${element}" line)
            set(where "\n  ${source}: ${line}\n    ")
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
    set(${out_report} "${report}" PARENT_SCOPE)
    list(LENGTH sources count)
    set(${out_count} "${count}" PARENT_SCOPE)
endfunction()

# The control (cmake/check_control.cmake): a file for each rule's message,
# which breaks that rule alone. The first has its include after a line with
# an unmatched square bracket and a semicolon in both, the lines a CMake list
# cannot hold (#606).
acq_control_file(src/control/glaze.cpp
    "#include <QString> // [ one; two\n#include <glaze/glaze.hpp> // three; four\n")
acq_control_file(src/control/glaze_qt.cpp "#include \"util/glaze_qt.h\"\n")
acq_control_file(src/control/legacy_meta.cpp "#include \"legacy/glaze_meta.h\"\n")
acq_control_file(src/control/wire_meta.cpp "#include \"poe/types/glaze_meta.h\"\n")
acq_control_file(tests/control/json_glaze.h "#include \"util/json_glaze.h\"\n")
acq_control_file(src/legacy/control.cpp "#include \"util/json_glaze.h\"\n")
acq_glaze_boundary("${CONTROL_DIR}" control_report control_count)
acq_control_refused("glaze_boundary" "${control_report}"
    "src/control/glaze.cpp: #include <glaze/glaze.hpp> // three; four\n    only src/util/glaze_qt.h"
    "src/control/glaze_qt.cpp: #include \"util/glaze_qt.h\"\n    util/glaze_qt.h is included through"
    "src/control/legacy_meta.cpp: #include \"legacy/glaze_meta.h\"\n    legacy/glaze_meta.h is included through"
    "src/control/wire_meta.cpp: #include \"poe/types/glaze_meta.h\"\n    a glaze_meta.h is included through"
    "tests/control/json_glaze.h: #include \"util/json_glaze.h\"\n    a json_glaze.h is included from .cpp files only"
    "src/legacy/control.cpp: #include \"util/json_glaze.h\"\n    a file of the legacy importer includes")

acq_glaze_boundary("${SOURCE_DIR}" report count)
if(NOT report STREQUAL "")
    message(FATAL_ERROR
        "The way into glaze is src/util/json_glaze.h (src/legacy/json_glaze.h for the legacy importer), from a .cpp file:${report}")
endif()
message(STATUS "glaze is reached only through util/json_glaze.h (${count} files checked).")
