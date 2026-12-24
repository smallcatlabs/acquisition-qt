# SPDX-License-Identifier: GPL-3.0-or-later

# Runs the library boundary check (cmake/boundary_check.cmake: the
# filters_boundary and core_boundary tests) on small trees and link lists it
# writes (cmake/check_cases.cmake, #617): the check must refuse each that
# breaks a rule, naming the file and the include or the library linked, and
# accept each that keeps the rules.
#
# Its checks 1 and 3 are tried, which read text. Check 2 reads an archive's
# undefined symbols and is tried only on the real libraries: every case names
# an archive that is not there, as a build without nm has none to read.
#
# Invoked as a CTest test (cmake -P) with:
#   CHECKER  cmake/boundary_check.cmake
#   SCRATCH  a directory to write the cases' trees in

cmake_minimum_required(VERSION 3.31)
include("${CMAKE_CURRENT_LIST_DIR}/check_cases.cmake")
if(NOT DEFINED CHECKER)
    message(FATAL_ERROR "boundary_check cases: CHECKER is not given")
endif()

set(refusal "The library must not reach the UI or the headers of a library above it:")
set(ok "The library boundary check: OK")

# Check 1, over every source of a directory.

set(check "-DBOUNDARY=The library" -D "SOURCES_DIR=<case>/src" -D "ARCHIVE=<case>/none.a" -D "CONTROL_DIR=${SCRATCH}/control" -P "${CHECKER}")

case("sources that include no widget are accepted, QStyleHints of Qt Gui among them")
source(src/filter.h "#include <QString>\n#include <QStyleHints>\n")
source(src/filter.cpp "#include \"filter.h\"\n\n#include <QtCore/QObject>\n#include \"util/util.h\"\n")
accepted("${ok}")

case("a source that includes a widget is refused")
source(src/filter.h "#include <QString>\n")
source(src/filter.cpp "#include \"filter.h\"\n\n#include <QWidget>\n")
refused("${refusal}" "src/filter.cpp: #include <QWidget>")

case("a header that includes a widget is refused")
source(src/filter.h "#include <QComboBox>\n")
refused("${refusal}" "src/filter.h: #include <QComboBox>")

case("a widget reached through the module's directory is refused, and so is the module header")
source(src/filter.cpp "#include <QtWidgets/QLabel>\n")
source(src/other.cpp "#include <QtWidgets>\n")
refused("${refusal}" "src/filter.cpp: #include <QtWidgets/QLabel>" "src/other.cpp: #include <QtWidgets>")

case("a header of the application's ui directory is refused")
source(src/filter.cpp "#include \"ui/mainwindow.h\"\n")
refused("${refusal}" "src/filter.cpp: #include \"ui/mainwindow.h\"")

case("an include written with blanks around its #, and none before its header, is read")
source(src/filter.cpp "  #  include<QDialog>\n")
refused("${refusal}" "src/filter.cpp: # include<QDialog>")

case("an include after a line with an unmatched square bracket is read")
source(src/filter.cpp "#include <QString> // [\n#include <QWidget>\n")
refused("${refusal}" "src/filter.cpp: #include <QWidget>")

case("an include after a line with an unmatched closing square bracket is read")
source(src/filter.cpp "#include <QString> // ]\n#include <QWidget>\n")
refused("${refusal}" "src/filter.cpp: #include <QWidget>")

case("includes between square brackets that close lines later are read")
source(src/filter.cpp "#include <QString> // see [1\n#include <QLabel>\n#include <QDialog> // 1]\n")
refused("${refusal}" "src/filter.cpp: #include <QLabel>" "src/filter.cpp: #include <QDialog> // 1")

case("an include on the first line of a file that begins with a byte order mark is read")
string(ASCII 239 187 191 byte_order_mark)
source(src/filter.cpp "${byte_order_mark}#include <QWidget>\n")
refused("${refusal}" "src/filter.cpp: #include <QWidget>")

case("a comment that names a widget is accepted")
source(src/filter.cpp "// #include <QWidget>\n#include <QString>\n")
accepted("${ok}")

case("a directory with no sources is refused")
source(src/notes.txt "#include <QString>\n")
refused("The library boundary check: no sources to check")

# Check 1, over the sources a file lists, with the headers of another library
# forbidden beside the widgets.

set(check "-DBOUNDARY=The library" -D "SOURCES_FILE=<case>/sources.txt" -D "SRC_DIR=<case>/src"
    -D "FORBIDDEN_FILE=<case>/forbidden.txt" -D "ARCHIVE=<case>/none.a" -D "CONTROL_DIR=${SCRATCH}/control" -P "${CHECKER}")

# The library's two sources, one source outside it, and the other library's
# two headers.
macro(listed_tree)
    source(sources.txt "${case_dir}/src/item.h\n${case_dir}/src/item.cpp\n")
    source(forbidden.txt "${case_dir}/src/application.h\n${case_dir}/src/legacy/import.h\n")
    source(src/item.h "#include <QString>\n")
    source(src/item.cpp "#include \"item.h\"\n\n#include \"util/util.h\"\n")
    source(src/application.cpp "#include \"application.h\"\n\n#include <QWidget>\n")
endmacro()

case("the listed sources are accepted, whatever a source outside the list includes")
listed_tree()
accepted("${ok}")

case("a listed source that includes a widget is refused")
listed_tree()
source(src/item.cpp "#include \"item.h\"\n\n#include <QMessageBox>\n")
refused("${refusal}" "src/item.cpp: #include <QMessageBox>")

case("a listed source that includes a header of the other library is refused")
listed_tree()
source(src/item.cpp "#include \"item.h\"\n\n#include \"application.h\"\n")
refused("${refusal}" "src/item.cpp: #include \"application.h\"")

case("a header of the other library in a directory of its own is refused")
listed_tree()
source(src/item.h "#include \"legacy/import.h\"\n")
refused("${refusal}" "src/item.h: #include \"legacy/import.h\"")

case("a list with no sources is refused")
listed_tree()
source(sources.txt "\n")
refused("The library boundary check: no sources to check")

# Check 3: the answers CMake wrote about the library's link list.

set(check "-DBOUNDARY=The library" -D "SOURCES_DIR=<case>/src" -D "ARCHIVE=<case>/none.a"
    -D "LINKS_FILE=<case>/links.txt" -D "WIDGETS_SEEN=1" -D "CONTROL_DIR=${SCRATCH}/control" -P "${CHECKER}")

case("a link list of targets that are not built on Qt Widgets is accepted")
source(src/item.cpp "#include <QString>\n")
source(links.txt "asked acquisition_core 0\nasked Qt6::Core 0\nasked Qt6::Gui 0\nlinked Qt6::Core\nlinked Qt6::Gui\n")
accepted("${ok}")

case("a linked library that is Qt Widgets, or is built on it, is refused")
source(src/item.cpp "#include <QString>\n")
source(links.txt "asked acquisition_core 0\nasked Qt6::Core 0\nasked Qt6::PrintSupport 1\nlinked Qt6::Core\nlinked Qt6::PrintSupport\n")
refused("${refusal}" "link libraries: Qt6::PrintSupport is Qt Widgets or is built on it")

case("the library itself built on Qt Widgets is refused")
source(src/item.cpp "#include <QString>\n")
source(links.txt "asked acquisition_core 1\nasked Qt6::Core 0\nlinked Qt6::Core\n")
refused("${refusal}" "link libraries: acquisition_core is Qt Widgets or is built on it")

case("an entry that names no target is refused")
source(src/item.cpp "#include <QString>\n")
source(links.txt "asked acquisition_core 0\nasked Qt6::Core 0\nrefused -lQt6Widgets\nlinked Qt6::Core\nlinked -lQt6Widgets\n")
refused("${refusal}"
    "link libraries: -lQt6Widgets is not a target's name, so it cannot be asked: link the library by its target's name")

case("a library linked from another directory is refused")
source(src/item.cpp "#include <QString>\n")
source(links.txt "asked acquisition_core 0\nrefused ::@(0x55d0)\nrefused Qt6::Widgets\nrefused ::@\nlinked ::@(0x55d0)\nlinked Qt6::Widgets\nlinked ::@\n")
refused("${refusal}" "link libraries: a library is linked from another directory (CMake marks it ::@)")

case("a linked library that was not asked about is refused")
source(src/item.cpp "#include <QString>\n")
source(links.txt "asked acquisition_core 0\nasked Qt6::Core 0\nlinked Qt6::Core\nlinked Qt6::Widgets\n")
refused("${refusal}" "link libraries: Qt6::Widgets is linked and was not asked about")

case("a line that is none of check 3's is refused")
source(src/item.cpp "#include <QString>\n")
source(links.txt "asked acquisition_core 0\nasked Qt6::Core 0\nasked Qt6::Gui yes\nlinked Qt6::Core\nlinked Qt6::Gui\n")
refused("${refusal}" "links.txt: not a line of check 3: asked Qt6::Gui yes")

case("an empty link list is refused")
source(src/item.cpp "#include <QString>\n")
source(links.txt "asked acquisition_core 0\nlinked \n")
refused("The library boundary check: no link libraries to check")

set(check "-DBOUNDARY=The library" -D "SOURCES_DIR=<case>/src" -D "ARCHIVE=<case>/none.a"
    -D "LINKS_FILE=<case>/links.txt" -D "WIDGETS_SEEN=0" -D "CONTROL_DIR=${SCRATCH}/control" -P "${CHECKER}")

case("answers taken where Qt Widgets itself does not answer are refused")
source(src/item.cpp "#include <QString>\n")
source(links.txt "asked acquisition_core 0\nasked Qt6::Core 0\nlinked Qt6::Core\n")
refused("The library boundary check: Qt6::Widgets does not give QT_WIDGETS_LIB to what links it, so check 3 would see nothing")

cases_done("boundary_check")
