# SPDX-License-Identifier: GPL-3.0-or-later

# Runs the decision citation checker (cmake/decision_citations.cmake, #574)
# on small trees it writes, one for each case of its rules: it must refuse
# each tree that breaks a rule, saying where and which rule, and accept each
# that keeps them, resolving each number it is about to the spec the case
# names.
#
# Each tree holds the four real specs, copied from the checkout, so a spec's
# last decision is the one the checker reads in the tree, and a source or two
# under src/. The sources are written from the strings below and are never
# files of the checkout: the checker reads src/, tests/ and cmake/, and a
# source that breaks a rule on purpose would fail it there. A D<n> in a string
# of this file is no citation, by the checker's own rule.
#
# Invoked as a CTest test (cmake -P) with:
#   SOURCE_DIR  the repository root, whose docs/design holds the specs
#   CHECKER     cmake/decision_citations.cmake
#   SCRATCH     a directory to write the cases' trees in

cmake_minimum_required(VERSION 3.24)

foreach(variable SOURCE_DIR CHECKER SCRATCH)
    if(NOT DEFINED ${variable})
        message(FATAL_ERROR "decision_citations cases: ${variable} is not given")
    endif()
endforeach()

set(spec_files items-pipeline-m2.md items-pipeline-m3.md folder-tree.md network-redesign.md)
set(failures 0)
set(failed "")
set(cases 0)
file(REMOVE_RECURSE "${SCRATCH}")

# case(<name>) begins a case: a tree of its own, holding the four specs.
function(case name)
    math(EXPR cases "${cases} + 1")
    set(dir "${SCRATCH}/${cases}")
    foreach(spec_file ${spec_files})
        file(COPY "${SOURCE_DIR}/docs/design/${spec_file}" DESTINATION "${dir}/docs/design")
    endforeach()
    set(cases "${cases}" PARENT_SCOPE)
    set(case_name "${name}" PARENT_SCOPE)
    set(case_dir "${dir}" PARENT_SCOPE)
endfunction()

# source(<path> <text>) writes a file of the case's tree.
function(source path text)
    file(WRITE "${case_dir}/${path}" "${text}")
endfunction()

# A file that cites one number, by name, for a case that has to cite one to
# be accepted: the checker refuses a tree in which nothing is cited.
function(cites)
    source(src/cites.h "// SPDX-License-Identifier: GPL-3.0-or-later\n\n// The tree is folder-tree D12.\n")
endfunction()

# Runs the checker on the case's tree. `said` is what it printed, every run of
# blanks one space, as CMake wraps a message where it likes; `table` is its
# RESOLUTIONS, a newline before each line.
macro(_run)
    execute_process(
        COMMAND "${CMAKE_COMMAND}" -D "SOURCE_DIR=${case_dir}"
            -D "RESOLUTIONS=${case_dir}/resolutions.tsv" -P "${CHECKER}"
        RESULT_VARIABLE status OUTPUT_VARIABLE out ERROR_VARIABLE out)
    string(REGEX REPLACE "[ \t\r\n]+" " " said "${out}")
    set(table "")
    if(EXISTS "${case_dir}/resolutions.tsv")
        file(READ "${case_dir}/resolutions.tsv" table)
    endif()
    set(table "\n${table}")
endmacro()

macro(_judge)
    if(NOT wrong STREQUAL "")
        string(REPLACE "\n" "\n    | " out "${out}")
        message("FAILED: ${case_name}\n    ${wrong}. It printed:\n    | ${out}")
        math(EXPR failures "${failures} + 1")
        set(failures "${failures}" PARENT_SCOPE)
        set(failed "${failed}\n  ${case_name}" PARENT_SCOPE)
    else()
        message("ok: ${case_name}")
    endif()
endmacro()

# refused(<text>...): the checker refuses the case's tree, and what it prints
# holds each text (blanks compared as in `said`).
function(refused)
    _run()
    set(wrong "")
    if(status EQUAL 0)
        set(wrong "the checker accepted the tree")
    else()
        foreach(want IN LISTS ARGN)
            string(REGEX REPLACE "[ \t\r\n]+" " " want "${want}")
            string(FIND "${said}" "${want}" at)
            if(at EQUAL -1)
                set(wrong "the checker refused the tree without saying \"${want}\"")
                break()
            endif()
        endforeach()
    endif()
    _judge()
endfunction()

# accepted(<resolution>...): the checker accepts the case's tree, and each
# resolution, "<path> <k> D<n> <spec>" with a space for each tab, is a line
# of its RESOLUTIONS.
function(accepted)
    _run()
    set(wrong "")
    if(NOT status EQUAL 0)
        set(wrong "the checker refused the tree")
    else()
        foreach(want IN LISTS ARGN)
            string(REPLACE " " "\t" line "${want}")
            string(FIND "${table}" "\n${line}\n" at)
            if(at EQUAL -1)
                set(wrong "its RESOLUTIONS have no line \"${want}\"")
                string(APPEND out "RESOLUTIONS:${table}")
                break()
            endif()
        endforeach()
    endif()
    _judge()
endfunction()

set(none_of "is none of M2, M3, folder-tree, network-redesign")
set(bare "cited bare, and the file declares no spec")

# Where a number resolves.

case("a bare number is the declared spec's, and a named one its name's")
source(src/a.cpp [=[
// SPDX-License-Identifier: GPL-3.0-or-later
// Decisions: M3

// As D5 says, and folder-tree D12.
]=])
accepted("src/a.cpp 1 D5 m3" "src/a.cpp 2 D12 folder-tree")

case("a bare number in a file that declares no spec is refused")
source(src/a.h [=[
// SPDX-License-Identifier: GPL-3.0-or-later

// D3 says so.
]=])
refused("src/a.h:3: // D3 says so." "D3: ${bare}")

case("numbers past a spec's last decision are refused: bare, named and a range's end")
source(src/a.cpp [=[
// SPDX-License-Identifier: GPL-3.0-or-later
// Decisions: M3

// As D8 has it.
// And network-redesign D9.
// And folder-tree D11-D14.
]=])
refused("src/a.cpp:4: // As D8 has it."
    "D8: docs/design/items-pipeline-m3.md has no \"### D8. \" heading (its last is D7)"
    "src/a.cpp:5: // And network-redesign D9."
    "network-redesign D9: docs/design/network-redesign.md has no \"### D9. \" heading (its last is D8)"
    "src/a.cpp:6: // And folder-tree D11-D14."
    "folder-tree D11-D14: docs/design/folder-tree.md has no \"### D14. \" heading (its last is D12)")

case("a range whose end is far past the spec's last decision is refused by its end")
source(src/a.h [=[
// SPDX-License-Identifier: GPL-3.0-or-later

// M3 D1-D10000000 is a typo.
]=])
refused("src/a.h:3: // M3 D1-D10000000 is a typo."
    "M3 D1-D10000000: docs/design/items-pipeline-m3.md has no \"### D10000000. \" heading (its last is D7)")

case("a range cites every number between its ends")
source(src/a.h [=[
// SPDX-License-Identifier: GPL-3.0-or-later

// network-redesign D2-D6 are a range.
]=])
accepted("src/a.h 1 D2 network-redesign" "src/a.h 2 D6 network-redesign")

case("a word that reads as a name and is none of the four is refused")
source(src/a.h [=[
// SPDX-License-Identifier: GPL-3.0-or-later

// M4 D3, folder-trees D3 and m2 D3.
// Also M3's D7.
]=])
refused("src/a.h:3: // M4 D3, folder-trees D3 and m2 D3."
    "M4 D3: \"M4\" stands where a spec's name does, and ${none_of}"
    "folder-trees D3: \"folder-trees\" stands where a spec's name does, and ${none_of}"
    "m2 D3: \"m2\" stands where a spec's name does, and ${none_of}"
    "src/a.h:4: // Also M3's D7."
    "M3's D7: \"M3's\" stands where a spec's name does, and ${none_of}")

case("a number in a string is no citation, and a non-spec one in a comment is none")
source(src/a.h [=[
// SPDX-License-Identifier: GPL-3.0-or-later

inline const char *kNote = "see D99 and M4 D3"; // non-spec D99 is no decision

// The tree is folder-tree D12.
]=])
accepted("src/a.h 1 D99 none" "src/a.h 2 D3 none" "src/a.h 3 D99 none" "src/a.h 4 D12 folder-tree")

# What a comment's text is.

case("a name that ends a comment line holds for the number that begins the next")
source(src/a.h [=[
// SPDX-License-Identifier: GPL-3.0-or-later

// What the tree shows is in the folder spec (folder-tree
// D4), and so on.
]=])
accepted("src/a.h 1 D4 folder-tree")

case("a name that ends a comment line, and a number its spec has not, is refused under that name")
source(src/a.h [=[
// SPDX-License-Identifier: GPL-3.0-or-later

// What the tree shows is in the folder spec (folder-tree
// D13).
]=])
refused("src/a.h:4: // D13)."
    "folder-tree D13: docs/design/folder-tree.md has no \"### D13. \" heading (its last is D12)")

case("a list over comment lines carries its name through a line without a number")
source(src/a.cpp [=[
// SPDX-License-Identifier: GPL-3.0-or-later
// Decisions: M3

// As M2 D4
// and
// D5 say.
]=])
accepted("src/a.cpp 1 D4 m2" "src/a.cpp 2 D5 m2")

case("a list does not go on through code into a block comment the code opens")
source(src/a.h [=[
// SPDX-License-Identifier: GPL-3.0-or-later

// See M2 D4,
int kAfter = 0; /*
   D5 */
]=])
refused("src/a.h:5: D5 */" "D5: ${bare}")

case("a block comment's text does not go on in a line comment below it")
source(src/a.h [=[
// SPDX-License-Identifier: GPL-3.0-or-later

/* As M2 D4 and
 */
// D5 says.
]=])
refused("src/a.h:5: // D5 says." "D5: ${bare}")

case("a CMake line comment's text does not go on in a bracket comment below it")
source(src/a.cmake [=[
# SPDX-License-Identifier: GPL-3.0-or-later

# As M2 D4 and
#[[ D5 ]]
]=])
refused("src/a.cmake:4: #[[ D5 ]]" "D5: ${bare}")

case("a list in one block comment goes on over a blank line")
source(src/a.h [=[
// SPDX-License-Identifier: GPL-3.0-or-later

/* As M2 D4 and

   D5 say. */
]=])
accepted("src/a.h 1 D4 m2" "src/a.h 2 D5 m2")

case("a blank line ends a list in line comments")
source(src/a.h [=[
// SPDX-License-Identifier: GPL-3.0-or-later

// As M2 D4 and

// D5 says.
]=])
refused("src/a.h:5: // D5 says." "D5: ${bare}")

case("a trailing comment's name holds for the comment line below it")
source(src/a.cpp [=[
// SPDX-License-Identifier: GPL-3.0-or-later
// Decisions: M3

int kTrail = 0; // See folder-tree
                // D12 for this case.
]=])
accepted("src/a.cpp 1 D12 folder-tree")

case("a trailing comment's list goes on in the comment line below it")
source(src/a.cpp [=[
// SPDX-License-Identifier: GPL-3.0-or-later
// Decisions: M3

int kList = 0; // as M2 D4,
               // D5 and D6
]=])
accepted("src/a.cpp 1 D4 m2" "src/a.cpp 2 D5 m2" "src/a.cpp 3 D6 m2")

case("a trailing comment that ends a sentence leaves the number below it bare")
source(src/a.cpp [=[
// SPDX-License-Identifier: GPL-3.0-or-later
// Decisions: M3

int kEnd = 0; // That is all.
// D5 is bare here.
]=])
accepted("src/a.cpp 1 D5 m3")

case("a C++ string literal a backslash continues goes on in the next line")
source(src/a.h [=[
// SPDX-License-Identifier: GPL-3.0-or-later

inline const char *kContinued = "a string \
// D99 goes on";
]=])
cites()
accepted("src/a.h 1 D99 none")

case("a Python string a backslash continues goes on in the next line")
source(src/a.py [=[
# SPDX-License-Identifier: GPL-3.0-or-later

NOTE = "a string \
# D99 goes on"
]=])
cites()
accepted("src/a.py 1 D99 none")

case("a Python triple-quoted string over lines is no comment")
source(src/a.py [=[
# SPDX-License-Identifier: GPL-3.0-or-later

DOC = """a string
# D5 is in it
"""
]=])
cites()
accepted("src/a.py 1 D5 none")

# Declarations.

case("a declaration of a spec that does not exist is refused")
source(src/a.cpp [=[
// SPDX-License-Identifier: GPL-3.0-or-later
// Decisions: M4

// D3 says so.
]=])
refused("src/a.cpp:2: // Decisions: M4" "\"M4\" is declared and ${none_of}")

case("a declared word that begins as a name does, and is none, is refused")
source(src/a.h [=[
// SPDX-License-Identifier: GPL-3.0-or-later
// Decisions: folder-trees

// The tree is folder-tree D12.
]=])
refused("src/a.h:2: // Decisions: folder-trees" "\"folder-trees\" is declared and ${none_of}")

case("a declaration of two specs in one line is refused")
source(src/a.cpp [=[
// SPDX-License-Identifier: GPL-3.0-or-later
// Decisions: M3, folder-tree

// D3 says so.
]=])
refused("src/a.cpp:2: // Decisions: M3, folder-tree"
    "a declaration is one spec's name and nothing after it; a file declares at most one spec")

case("a declaration line whose first word is no spec's name, with more after it, is refused")
source(src/a.h [=[
// SPDX-License-Identifier: GPL-3.0-or-later
// Decisions: M9 and M2

// The tree is folder-tree D12.
]=])
refused("src/a.h:2: // Decisions: M9 and M2"
    "\"M9\" is declared and ${none_of}; a declaration is one spec's name and nothing after it")

case("a Decisions: line whose first word reads as no name is prose")
source(src/a.h [=[
// SPDX-License-Identifier: GPL-3.0-or-later

// Decisions: columns print first, and hidden ones not at all.
// The tree is folder-tree D12.
]=])
accepted("src/a.h 1 D12 folder-tree")

case("a second declaration is refused")
source(src/a.cpp [=[
// SPDX-License-Identifier: GPL-3.0-or-later
// Decisions: M3
// Decisions: M2

// D3 says so.
]=])
refused("src/a.cpp:3: // Decisions: M2" "a file declares at most one spec, and this is its second declaration")

case("an indented second declaration, after code, is refused")
source(src/a.cpp [=[
// SPDX-License-Identifier: GPL-3.0-or-later
// Decisions: M2

int f()
{
    // Decisions: M3
    return 0;
}

// D3 says so.
]=])
refused("src/a.cpp:6: // Decisions: M3"
    "a file declares at most one spec, and this is its second declaration"
    "a declaration comes before any code, after the licence lines")

case("an indented declaration after the licence lines declares the spec")
source(src/a.cpp [=[
// SPDX-License-Identifier: GPL-3.0-or-later
    // Decisions: M3

// D3 says so.
]=])
accepted("src/a.cpp 1 D3 m3")

case("a declaration after code is refused")
source(src/a.cpp [=[
// SPDX-License-Identifier: GPL-3.0-or-later

int x = 0;
// Decisions: M3

// D3 says so.
]=])
refused("src/a.cpp:4: // Decisions: M3" "a declaration comes before any code, after the licence lines")

case("a declaration's line in a C++ raw string is no declaration")
source(src/a.h [=[
// SPDX-License-Identifier: GPL-3.0-or-later

inline const char *kRaw = R"(
// Decisions: M3
)";
]=])
cites()
accepted("src/cites.h 1 D12 folder-tree")

case("a declaration's line in a leading block comment is no declaration")
source(src/a.h [=[
// SPDX-License-Identifier: GPL-3.0-or-later
/*
// Decisions: M3
*/

// D3 says so.
]=])
refused("src/a.h:6: // D3 says so." "D3: ${bare}")

case("a declaration's line in a CMake bracket argument is no declaration")
source(src/a.cmake [=[
# SPDX-License-Identifier: GPL-3.0-or-later

set(_note [[
# Decisions: M3
]])
]=])
cites()
accepted("src/cites.h 1 D12 folder-tree")

case("a declaration's line in a Python triple-quoted string is no declaration")
source(src/a.py [=[
# SPDX-License-Identifier: GPL-3.0-or-later

NOTE = """
# Decisions: M3
"""
]=])
cites()
accepted("src/cites.h 1 D12 folder-tree")

# The tree as a whole.

case("a spec with no decision heading is refused")
file(READ "${case_dir}/docs/design/items-pipeline-m3.md" text)
string(REPLACE "### D" "### Decision " text "${text}")
file(WRITE "${case_dir}/docs/design/items-pipeline-m3.md" "${text}")
cites()
refused("docs/design/items-pipeline-m3.md has no \"### D<n>.\" heading to resolve a citation to")

case("a spec that is missing is refused")
file(REMOVE "${case_dir}/docs/design/folder-tree.md")
cites()
refused("docs/design/folder-tree.md is missing")

case("a tree with no sources is refused")
refused("no sources to check under")

case("sources with no citation are refused")
source(src/a.h "// SPDX-License-Identifier: GPL-3.0-or-later\n\nint x = 0;\n")
refused("cites a decision, so nothing was checked")

if(failures GREATER 0)
    message(FATAL_ERROR "decision_citations: ${failures} of its ${cases} cases failed:${failed}")
endif()
message("decision_citations: all its ${cases} cases passed")
