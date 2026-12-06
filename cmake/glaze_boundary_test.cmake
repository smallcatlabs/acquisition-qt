# SPDX-License-Identifier: GPL-3.0-or-later

# Runs the check of the way into glaze (cmake/glaze_boundary.cmake, #476) on
# small trees it writes (cmake/check_cases.cmake, #617): the check must
# refuse each tree that breaks one of its rules, naming the file and the
# rule, and accept the tree that keeps them all.
#
# Each case is the tree that keeps the rules, with one file more or one file
# changed, so a refusal is that file's.
#
# Invoked as a CTest test (cmake -P) with:
#   CHECKER  cmake/glaze_boundary.cmake
#   SCRATCH  a directory to write the cases' trees in

cmake_minimum_required(VERSION 3.24)
include("${CMAKE_CURRENT_LIST_DIR}/check_cases.cmake")
if(NOT DEFINED CHECKER)
    message(FATAL_ERROR "glaze_boundary cases: CHECKER is not given")
endif()
set(check -D "SOURCE_DIR=<case>" -P "${CHECKER}")

# The ways in, as the tree has them: every include the rules allow.
macro(allowed_tree)
    source(src/util/glaze_qt.h "#include <glaze/glaze.hpp>\n#include <QString>\n")
    source(src/util/json_glaze.h "#include \"poe/types/glaze_meta.h\"\n#include \"util/glaze_qt.h\"\n")
    source(src/poe/types/glaze_meta.h "#include \"util/glaze_qt.h\"\n")
    source(src/legacy/glaze_meta.h "#include \"util/glaze_qt.h\"\n")
    source(src/legacy/json_glaze.h "#include \"legacy/glaze_meta.h\"\n#include \"util/json_glaze.h\"\n")
    source(src/legacy/import.cpp "#include \"legacy/json_glaze.h\"\n")
    source(src/item.cpp "#include \"item.h\"\n\n#include \"util/json_glaze.h\"\n")
    source(src/item.h "#include <QString>\n")
    source(tests/tst_item.cpp "#include \"util/json_glaze.h\"\n")
endmacro()

set(only_glaze_qt "only src/util/glaze_qt.h includes a glaze header")
set(through_json_glaze "util/glaze_qt.h is included through util/json_glaze.h")
set(legacy_meta "legacy/glaze_meta.h is included through legacy/json_glaze.h")
set(a_meta "a glaze_meta.h is included through util/json_glaze.h")
set(cpp_only "a json_glaze.h is included from .cpp files only")
set(legacy_way "a file of the legacy importer includes legacy/json_glaze.h")

case("the ways in are accepted")
allowed_tree()
accepted("glaze is reached only through util/json_glaze.h (9 files checked).")

# 1. Only src/util/glaze_qt.h includes a glaze header.

case("a source that includes a glaze header is refused")
allowed_tree()
source(src/shop.cpp "#include <QString>\n#include <glaze/json.hpp>\n")
refused("src/shop.cpp:2: #include <glaze/json.hpp>" "${only_glaze_qt}")

case("a glaze header in quotes is refused")
allowed_tree()
source(src/shop.cpp "#include \"glaze/glaze.hpp\"\n")
refused("src/shop.cpp:1: #include \"glaze/glaze.hpp\"" "${only_glaze_qt}")

case("a test that includes a glaze header is refused")
allowed_tree()
source(tests/tst_shop.cpp "#include <glaze/glaze.hpp>\n")
refused("tests/tst_shop.cpp:1: #include <glaze/glaze.hpp>" "${only_glaze_qt}")

case("an include written with blanks around its # is read")
allowed_tree()
source(src/shop.cpp "  #  include <glaze/glaze.hpp>\n")
refused("src/shop.cpp:1: # include <glaze/glaze.hpp>" "${only_glaze_qt}")

case("an include with no blank before its header is read")
allowed_tree()
source(src/shop.cpp "#include<glaze/glaze.hpp>\n#include\"util/glaze_qt.h\"\n")
refused("src/shop.cpp:1: #include<glaze/glaze.hpp>" "${only_glaze_qt}"
    "src/shop.cpp:2: #include\"util/glaze_qt.h\"" "${through_json_glaze}")

# 2. util/glaze_qt.h and the glaze_meta.h files are reached through a
#    json_glaze.h.

case("a source that includes util/glaze_qt.h is refused")
allowed_tree()
source(src/shop.cpp "#include \"util/glaze_qt.h\"\n")
refused("src/shop.cpp:1: #include \"util/glaze_qt.h\"" "${through_json_glaze}")

case("a header that includes util/glaze_qt.h is refused")
allowed_tree()
source(src/item.h "#include \"util/glaze_qt.h\"\n")
refused("src/item.h:1: #include \"util/glaze_qt.h\"" "${through_json_glaze}")

case("a source that includes the wire types' glaze_meta.h is refused")
allowed_tree()
source(src/shop.cpp "#include \"poe/types/glaze_meta.h\"\n")
refused("src/shop.cpp:1: #include \"poe/types/glaze_meta.h\"" "${a_meta}")

case("a source that includes the legacy glaze_meta.h is refused")
allowed_tree()
source(src/legacy/import.cpp "#include \"legacy/glaze_meta.h\"\n#include \"legacy/json_glaze.h\"\n")
refused("src/legacy/import.cpp:1: #include \"legacy/glaze_meta.h\"" "${legacy_meta}")

case("util/json_glaze.h may not include the legacy glaze_meta.h")
allowed_tree()
source(src/util/json_glaze.h
    "#include \"legacy/glaze_meta.h\"\n#include \"poe/types/glaze_meta.h\"\n#include \"util/glaze_qt.h\"\n")
refused("src/util/json_glaze.h:1: #include \"legacy/glaze_meta.h\"" "${legacy_meta}")

case("legacy/json_glaze.h may not include the wire types' glaze_meta.h")
allowed_tree()
source(src/legacy/json_glaze.h
    "#include \"legacy/glaze_meta.h\"\n#include \"poe/types/glaze_meta.h\"\n#include \"util/json_glaze.h\"\n")
refused("src/legacy/json_glaze.h:2: #include \"poe/types/glaze_meta.h\"" "${a_meta}")

# 3. No header includes a json_glaze.h.

case("a header that includes util/json_glaze.h is refused")
allowed_tree()
source(src/item.h "#include <QString>\n#include \"util/json_glaze.h\"\n")
refused("src/item.h:2: #include \"util/json_glaze.h\"" "${cpp_only}")

case("a header that includes legacy/json_glaze.h is refused")
allowed_tree()
source(src/legacy/import.h "#include \"legacy/json_glaze.h\"\n")
refused("src/legacy/import.h:1: #include \"legacy/json_glaze.h\"" "${cpp_only}")

case("a test's header that includes util/json_glaze.h is refused")
allowed_tree()
source(tests/testfixtures.h "#include \"util/json_glaze.h\"\n")
refused("tests/testfixtures.h:1: #include \"util/json_glaze.h\"" "${cpp_only}")

# 4. A file of the legacy importer reads JSON through legacy/json_glaze.h.

case("a legacy source that includes util/json_glaze.h is refused")
allowed_tree()
source(src/legacy/import.cpp "#include \"util/json_glaze.h\"\n")
refused("src/legacy/import.cpp:1: #include \"util/json_glaze.h\"" "${legacy_way}")

# How a line is read.

case("an include after a line with an unmatched square bracket is read for itself")
allowed_tree()
source(src/legacy/json_glaze.h
    "#include \"legacy/glaze_meta.h\" // [\n#include \"poe/types/glaze_meta.h\"\n#include \"util/json_glaze.h\"\n")
refused("src/legacy/json_glaze.h:2: #include \"poe/types/glaze_meta.h\" ${a_meta}")

case("a line with a semicolon is one line")
allowed_tree()
source(src/shop.cpp "#include <QString> // one; two\n#include <glaze/glaze.hpp> // three; four\n")
refused("src/shop.cpp:2: #include <glaze/glaze.hpp> // three" "${only_glaze_qt}")

case("an include on the first line of a file that begins with a byte order mark is read")
allowed_tree()
string(ASCII 239 187 191 byte_order_mark)
source(src/shop.cpp "${byte_order_mark}#include <glaze/glaze.hpp>\n")
refused("src/shop.cpp:1: #include <glaze/glaze.hpp>" "${only_glaze_qt}")

case("an include with a comment before its header is read")
allowed_tree()
source(src/shop.cpp "#include /* the JSON */ <glaze/glaze.hpp>\n")
refused("src/shop.cpp:1: #include /* the JSON */ <glaze/glaze.hpp>" "${only_glaze_qt}")

# What is no include of the rules' headers.

case("a comment that names a glaze header is accepted, and so is another header")
allowed_tree()
source(src/shop.cpp "// #include <glaze/glaze.hpp>\n#include <QString>\n#include \"glazed.h\"\n")
accepted("(10 files checked).")

cases_done("glaze_boundary")
