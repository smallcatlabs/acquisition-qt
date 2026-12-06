# SPDX-License-Identifier: GPL-3.0-or-later

# Runs the check that keeps the refresh pipeline above the network boundary
# (cmake/worker_network_boundary.cmake, #573) on small trees it writes
# (cmake/check_cases.cmake, #617): the check must refuse each tree that
# breaks one of its rules, naming the file, the line and the rule, and accept
# the tree that keeps them.
#
# Each case is the tree that keeps the rules, with one of the pipeline's
# sources changed, so a refusal is that file's.
#
# Invoked as a CTest test (cmake -P) with:
#   CHECKER  cmake/worker_network_boundary.cmake
#   SCRATCH  a directory to write the cases' trees in

cmake_minimum_required(VERSION 3.24)
include("${CMAKE_CURRENT_LIST_DIR}/check_cases.cmake")
if(NOT DEFINED CHECKER)
    message(FATAL_ERROR "worker_network_boundary cases: CHECKER is not given")
endif()
set(check -D "SOURCE_DIR=<case>" -P "${CHECKER}")

# The pipeline's sources, as the check lists them, reaching the network only
# as the rules allow: through the facade, and a failure as a FetchError.
macro(allowed_tree)
    foreach(name itemsmanagerworker itemsmanager itemsfromwire cacheload)
        source(src/${name}.h "#include <QObject>\n\n#include \"ratelimit/fetcherror.h\"\n")
        source(src/${name}.cpp "#include \"${name}.h\"\n\n#include \"poe/poeapiclient.h\"\n")
    endforeach()
endmacro()

set(no_include "the refresh pipeline includes no network request, reply or access manager, and no request builder")
set(no_name "the refresh pipeline names no network request, reply or access manager: PoeApiClient sends, and a failure is a FetchError")

case("the pipeline reaching the network through the facade is accepted")
allowed_tree()
accepted("The refresh pipeline names no network request, reply or access manager (8 files checked).")

case("a source of the list that is not there is refused")
allowed_tree()
file(REMOVE "${case_dir}/src/cacheload.cpp")
refused("src/cacheload.cpp does not exist: the list of the refresh pipeline's sources is out of date")

# 1. No source includes a request, a reply, the access manager, or what
#    builds or wraps them.

case("including <QNetworkReply> is refused, with its line")
allowed_tree()
source(src/itemsmanagerworker.cpp "#include \"itemsmanagerworker.h\"\n\n#include <QNetworkReply>\n")
refused("src/itemsmanagerworker.cpp:3: #include <QNetworkReply>" "${no_include}")

case("including <QNetworkRequest> through the module's directory is refused")
allowed_tree()
source(src/itemsmanager.h "#include <QtNetwork/QNetworkRequest>\n")
refused("src/itemsmanager.h:1: #include <QtNetwork/QNetworkRequest>" "${no_include}")

case("including the access manager by its file's name is refused")
allowed_tree()
source(src/itemsfromwire.cpp "#include <qnetworkaccessmanager.h>\n")
refused("src/itemsfromwire.cpp:1: #include <qnetworkaccessmanager.h>" "${no_include}")

case("including the module header is refused, in both spellings")
allowed_tree()
source(src/cacheload.h "#include <QtNetwork>\n#include <QtNetwork/QtNetwork>\n")
refused("src/cacheload.h:1: #include <QtNetwork>" "src/cacheload.h:2: #include <QtNetwork/QtNetwork>"
    "${no_include}")

case("including util/networkmanager.h is refused")
allowed_tree()
source(src/itemsmanager.cpp "#include \"util/networkmanager.h\"\n")
refused("src/itemsmanager.cpp:1: #include \"util/networkmanager.h\"" "${no_include}")

case("including poe/poe_utils.h is refused, by whatever path it is reached")
allowed_tree()
source(src/itemsmanagerworker.h "#include \"./poe/poe_utils.h\"\n")
refused("src/itemsmanagerworker.h:1: #include \"./poe/poe_utils.h\"" "${no_include}")

case("an include written with blanks around its #, and none before its header, is read")
allowed_tree()
source(src/cacheload.cpp "  #  include<QNetworkReply>\n")
refused("src/cacheload.cpp:1: # include<QNetworkReply>" "${no_include}")

# 2. No source names one outside a // comment.

case("naming QNetworkReply is refused, with its line")
allowed_tree()
source(src/itemsmanagerworker.cpp "#include \"itemsmanagerworker.h\"\n\nvoid f(QNetworkReply *reply)\n")
refused("src/itemsmanagerworker.cpp:3: void f(QNetworkReply *reply)" "${no_name}")

case("naming Qt's error code by its type is refused")
allowed_tree()
source(src/itemsmanager.cpp "const auto code = QNetworkReply::NoError\n")
refused("src/itemsmanager.cpp:1: const auto code = QNetworkReply::NoError" "${no_name}")

case("reading FetchError's network_error is refused")
allowed_tree()
source(src/itemsmanager.cpp "const auto code = error.network_error\n")
refused("src/itemsmanager.cpp:1: const auto code = error.network_error" "${no_name}")

case("naming the request, the access manager and NetworkManager is refused")
allowed_tree()
source(src/itemsfromwire.h "class QNetworkRequest\nclass QNetworkAccessManager\nclass NetworkManager\n")
refused("src/itemsfromwire.h:1: class QNetworkRequest" "src/itemsfromwire.h:2: class QNetworkAccessManager"
    "src/itemsfromwire.h:3: class NetworkManager" "${no_name}")

case("a name in a // comment, and a longer name that holds one, are accepted")
allowed_tree()
source(src/itemsmanagerworker.cpp
    "#include \"itemsmanagerworker.h\"\n\n// The facade holds the QNetworkReply.\nint MyNetworkManagers = 0 // not NetworkManager\nint network_errors = 0\nint FakeQNetworkReply = 0\n")
accepted("(8 files checked).")

# How a line is read.

case("an include after a line with an unmatched square bracket is read")
allowed_tree()
source(src/cacheload.cpp "#include <QString> // [\n#include <QNetworkReply>\n")
refused("src/cacheload.cpp:2: #include <QNetworkReply>" "${no_include}")

case("an include on the first line of a file that begins with a byte order mark is read")
allowed_tree()
string(ASCII 239 187 191 byte_order_mark)
source(src/cacheload.cpp "${byte_order_mark}#include <QNetworkReply>\n")
refused("src/cacheload.cpp:1: #include <QNetworkReply>" "${no_include}")

cases_done("worker_network_boundary")
