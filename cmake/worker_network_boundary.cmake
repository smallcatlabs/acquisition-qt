# SPDX-License-Identifier: GPL-3.0-or-later

# Keeps the refresh pipeline above the network boundary (network-redesign D7).
#
# The worker asks PoeApiClient for a payload and gets back a future of the
# payload or a FetchError; it builds no request, holds no reply and sends
# nothing itself. FetchError carries Qt's error code (network-redesign D8), so
# <QNetworkReply> reaches the worker through ratelimit/fetcherror.h, and the
# compiler cannot hold the boundary. So, over the refresh pipeline's sources:
#
#   1. no source includes <QNetworkRequest>, <QNetworkReply> or
#      <QNetworkAccessManager> (in any spelling), the QtNetwork module header
#      (<QtNetwork> or <QtNetwork/QtNetwork>), util/networkmanager.h, which
#      wraps the access manager, or poe/poe_utils.h, which builds requests:
#      the facade builds them;
#   2. no source names QNetworkRequest, QNetworkReply, QNetworkAccessManager
#      or NetworkManager outside a // comment, not even Qt's error code,
#      by its type or as FetchError's member network_error: a failure is
#      read through FetchError's kind and DescribeForUser.
#
# It reads text, and holds the direct forms: an include, a name. A type
# reached through an alias made elsewhere is not seen.
#
# Each source below must exist, so a renamed file is not silently left out.
# Every violation names the file, the line and the rule.
#
# Invoked as a CTest test (cmake -P) with:
#   SOURCE_DIR   the repository root
#   CONTROL_DIR  a directory of the build tree for the control

include("${CMAKE_CURRENT_LIST_DIR}/check_control.cmake")

set(sources
    src/itemsmanagerworker.h
    src/itemsmanagerworker.cpp
    src/itemsmanager.h
    src/itemsmanager.cpp
    src/itemsfromwire.h
    src/itemsfromwire.cpp
    src/cacheload.h
    src/cacheload.cpp)
if(NOT sources)
    message(FATAL_ERROR "The refresh pipeline boundary check: no sources to check")
endif()

# A header is banned by whatever path it is reached: "./poe/poe_utils.h"
# is poe/poe_utils.h.
set(banned_include "^(.*/)?((qtnetwork/)?(qnetworkrequest|qnetworkreply|qnetworkaccessmanager|qtnetwork)(\\.h)?|util/networkmanager\\.h|poe/poe_utils\\.h)$")
set(banned_name "(^|[^A-Za-z0-9_])(QNetworkRequest|QNetworkReply|QNetworkAccessManager|NetworkManager|network_error)([^A-Za-z0-9_]|$)")

# A CMake list cannot hold a source line as it is: a semicolon splits it, and
# an unmatched square bracket, or a backslash at its end, joins it to the
# lines after it. So the file is read whole, those four characters are
# replaced by control characters no source contains, and only then is it split
# into lines; each line gets its characters back before it is read. Empty
# lines stay elements, so a line's position is its number.
string(ASCII 1 semicolon)
string(ASCII 2 open_bracket)
string(ASCII 3 close_bracket)
string(ASCII 4 backslash)

# What the rules find in the sources under SOURCE_DIR.
function(acq_worker_network_boundary SOURCE_DIR out_report)
    set(report "")
    foreach(source IN LISTS sources)
        if(NOT EXISTS "${SOURCE_DIR}/${source}")
            string(APPEND report "\n  ${source}\n    does not exist: the list of the refresh pipeline's sources is out of date")
            continue()
        endif()
        file(READ "${SOURCE_DIR}/${source}" content)
        string(REPLACE "\\" "${backslash}" content "${content}")
        string(REPLACE ";" "${semicolon}" content "${content}")
        string(REPLACE "[" "${open_bracket}" content "${content}")
        string(REPLACE "]" "${close_bracket}" content "${content}")
        string(REPLACE "\n" ";" lines "${content}")
        set(number 0)
        foreach(line IN LISTS lines)
            math(EXPR number "${number} + 1")
            string(REPLACE "${semicolon}" ";" line "${line}")
            string(REPLACE "${open_bracket}" "[" line "${line}")
            string(REPLACE "${close_bracket}" "]" line "${line}")
            string(REPLACE "${backslash}" "\\" line "${line}")
            string(STRIP "${line}" shown)
            if(line MATCHES "^[ \t]*#[ \t]*include[ \t]*[\"<]([^\">]+)[\">]")
                string(TOLOWER "${CMAKE_MATCH_1}" target)
                if(target MATCHES "${banned_include}")
                    string(APPEND report "\n  ${source}:${number}: ${shown}\n    the refresh pipeline includes no network request, reply or access manager, and no request builder")
                endif()
                continue()
            endif()
            string(REGEX REPLACE "//.*$" "" code "${line}")
            if(code MATCHES "${banned_name}")
                string(APPEND report "\n  ${source}:${number}: ${shown}\n    the refresh pipeline names no network request, reply or access manager: PoeApiClient sends, and a failure is a FetchError")
            endif()
        endforeach()
    endforeach()
    set(${out_report} "${report}" PARENT_SCOPE)
endfunction()

# The control (cmake/check_control.cmake): two of the sources, each breaking
# one rule on the line its finding must name, after a line with the
# characters a CMake list cannot hold; and the other six missing.
acq_control_file(src/itemsmanagerworker.cpp
    "// [ one; two \\\n#include <QNetworkReply> // three; four\n")
acq_control_file(src/itemsmanager.cpp
    "// ] one; two\n\nQNetworkReply *reply = nullptr; // [\n")
acq_worker_network_boundary("${CONTROL_DIR}" control_report)
acq_control_refused("worker_network_boundary" "${control_report}"
    "src/itemsmanagerworker.cpp:2: #include <QNetworkReply> // three; four\n    the refresh pipeline includes no"
    "src/itemsmanager.cpp:3: QNetworkReply *reply = nullptr; // [\n    the refresh pipeline names no"
    "src/cacheload.cpp\n    does not exist")

acq_worker_network_boundary("${SOURCE_DIR}" report)
if(report)
    message(FATAL_ERROR
        "The refresh pipeline holds no request or reply of a rate-limited call (network-redesign D7):${report}")
endif()
list(LENGTH sources count)
message(STATUS "The refresh pipeline names no network request, reply or access manager (${count} files checked).")
