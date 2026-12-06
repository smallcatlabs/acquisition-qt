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
#   SOURCE_DIR  the repository root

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

# A line is read as the file has it, under its own number
# (cmake/source_lines.cmake).
include("${CMAKE_CURRENT_LIST_DIR}/source_lines.cmake")

set(report "")
foreach(source IN LISTS sources)
    if(NOT EXISTS "${SOURCE_DIR}/${source}")
        string(APPEND report "\n  ${source}\n    does not exist: the list of the refresh pipeline's sources is out of date")
        continue()
    endif()
    acq_read_source_lines("${SOURCE_DIR}/${source}" lines)
    set(number 0)
    foreach(element IN LISTS lines)
        math(EXPR number "${number} + 1")
        acq_source_line("${element}" line)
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

if(report)
    message(FATAL_ERROR
        "The refresh pipeline holds no request or reply of a rate-limited call (network-redesign D7):${report}")
endif()
list(LENGTH sources count)
message(STATUS "The refresh pipeline names no network request, reply or access manager (${count} files checked).")
