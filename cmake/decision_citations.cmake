# SPDX-License-Identifier: GPL-3.0-or-later

# Resolves every decision a comment cites to a heading of its spec (#574).
#
# Four specs number their decisions from one, so a number alone does not say
# whose decision it is. The convention (docs/README.md, "Citation rules",
# which has the examples: this file cites none, being read itself):
#
#   1. each of the four specs has one name: M2, M3, folder-tree and
#      network-redesign, the last two also with a capital, to begin a
#      sentence. The settings below give each name its file, and a spec's
#      decisions are its "### D<n>. " headings, read here from that file;
#   2. a file declares at most one spec, before any code, in a line that
#      holds nothing but the comment "// Decisions: <name>" ("# Decisions:
#      <name>" in CMake and Python), indented or not. Such a line is a
#      declaration when the first word after "Decisions:" reads as a name by
#      rule 5's test, and then has to be one name and nothing after it; when
#      the word does not, the line is prose;
#   3. a citation is a D<n>, the letter and a number, that stands as a word
#      in a comment. With a name directly before it, a space between
#      ("<name> D<n>"), it is that spec's decision; without one it is the
#      declared spec's, and the file has to declare one;
#   4. a number joined to the number before it by "/", ", ", " and " or
#      ", and " is the same spec's. So is one joined by "-" or an en dash: a
#      range, which also cites every number in between;
#   5. a word directly before a number is read as a name when it has a digit
#      or a dot in it, or begins with one of rule 1's names in any case, and
#      it has to be one of them: a milestone that has no spec, a spec's file
#      name or a name misspelt is refused, not read as bare;
#   6. a D<n> that is no decision of the four specs (one of a retired
#      document, say) is written "non-spec D<n>" and is not resolved.
#
# What a comment is: in C++, "//" to the end of the line and "/* ... */",
# outside string, raw string and character literals; in CMake, "#" to the end
# of the line and "#[[ ... ]]", outside quoted and bracket arguments; in
# Python, "#" to the end of the line, outside strings, triple-quoted ones
# included. A string literal that a backslash ends the line in goes on in the
# next line, in C++ and in Python. A D<n> in a string or inside an identifier
# is no citation, and a line of a declaration's form in a string or inside a
# "/* ... */" is no declaration. A comment that goes on in the next line is
# read as one text, the line break as a space: inside one "/* ... */", and
# from a line that ends in a "//" (or "#") comment, after code or not, to a
# line below it that holds nothing but such a comment.
#
# The limit: this proves that a cited number is a decision of the spec it
# resolves to, not that it is the decision the comment means. The four specs
# share their first seven numbers, so a bare number in a file that declares
# the wrong spec still resolves, and so does a number under the wrong name.
#
# Three things the scanner does not follow. A Python triple-quoted string ends
# here at the first three quotes of its kind, a backslash before them or not
# ('\"""' inside one): one Python file is in scope, tests/export_replies.py,
# and it holds no D<n>. A C++ "//" comment that a backslash at the end of the
# line continues into the next ends with its line here: GCC reports one
# (-Wcomment, part of the -Wall every first-party target compiles with), and
# the pull-request build on Linux, GCC's, makes warnings errors (ACQ_WERROR),
# so no source that a first-party target compiles holds one. A C++ string
# literal whose line ends in two backslashes goes on in the next line, since
# the last backslash joins the two lines before any escape is read; here the
# two are one escaped backslash, and the literal ends with its line. No C++
# line under src/, tests/ or cmake/ ends in two backslashes.
#
# It was tried with CMake 3.31.10 (the project's minimum is 3.31) and 4.3.
#
# Every violation names the file, the line, the citation and the rule.
#
# Invoked as a CTest test (cmake -P) with:
#   SOURCE_DIR   the repository root: the specs are read from docs/design,
#                and every .h, .cpp, .cmake, .py and CMakeLists.txt under
#                src/, tests/ and cmake/ is checked
#   RESOLUTIONS  optionally, a file to write what was read to, one line for
#                every D<n> of one or two digits that stands as a word, in a
#                comment or not: "path<TAB>k<TAB>D<n><TAB>spec", k counting
#                them in the file from 1, and spec one of m2, m3,
#                folder-tree, network-redesign, none (no citation, or
#                non-spec) and unresolved (a violation)
#
# Its cases, each a small tree it is run on, are in
# cmake/decision_citations_test.cmake (the decision_citations_cases test).

cmake_minimum_required(VERSION 3.31)

set(spec_file_m2 "docs/design/items-pipeline-m2.md")
set(spec_file_m3 "docs/design/items-pipeline-m3.md")
set(spec_file_folder-tree "docs/design/folder-tree.md")
set(spec_file_network-redesign "docs/design/network-redesign.md")
set(specs m2 m3 folder-tree network-redesign)
# A citation's name, and a declaration's: lower case gives the key above.
set(citation_names M2 M3 folder-tree Folder-tree network-redesign Network-redesign)
set(declaration_names M2 M3 folder-tree network-redesign)
set(names_shown "M2, M3, folder-tree, network-redesign")
list(JOIN specs "|" begins_as_a_name)
set(begins_as_a_name "^(${begins_as_a_name})")

foreach(spec ${specs})
    if(NOT EXISTS "${SOURCE_DIR}/${spec_file_${spec}}")
        message(FATAL_ERROR "Decision citations: ${spec_file_${spec}} is missing")
    endif()
    file(READ "${SOURCE_DIR}/${spec_file_${spec}}" text)
    string(REGEX MATCHALL "(^|\n)### D[0-9]+\\. " headings "${text}")
    set(decisions_${spec} "")
    foreach(heading ${headings})
        string(REGEX REPLACE "[^0-9]" "" decision "${heading}")
        list(APPEND decisions_${spec} "${decision}")
    endforeach()
    if(NOT decisions_${spec})
        message(FATAL_ERROR
            "Decision citations: ${spec_file_${spec}} has no \"### D<n>.\" heading to resolve a citation to")
    endif()
endforeach()

file(GLOB_RECURSE sources RELATIVE "${SOURCE_DIR}"
    "${SOURCE_DIR}/src/*.h" "${SOURCE_DIR}/src/*.cpp" "${SOURCE_DIR}/src/*.cmake"
    "${SOURCE_DIR}/src/*.py" "${SOURCE_DIR}/src/CMakeLists.txt"
    "${SOURCE_DIR}/tests/*.h" "${SOURCE_DIR}/tests/*.cpp" "${SOURCE_DIR}/tests/*.cmake"
    "${SOURCE_DIR}/tests/*.py" "${SOURCE_DIR}/tests/CMakeLists.txt"
    "${SOURCE_DIR}/cmake/*.h" "${SOURCE_DIR}/cmake/*.cpp" "${SOURCE_DIR}/cmake/*.cmake"
    "${SOURCE_DIR}/cmake/*.py" "${SOURCE_DIR}/cmake/CMakeLists.txt")
if(NOT sources)
    message(FATAL_ERROR "Decision citations: no sources to check under ${SOURCE_DIR}")
endif()
list(SORT sources)

# While a file is a list of its lines these stand for the four characters a
# CMake list gives a meaning to: a backslash, a semicolon and the brackets.
string(ASCII 1 bs)
string(ASCII 2 semicolon)
string(ASCII 3 lb)
string(ASCII 4 rb)
set(tab "	")

set(report "")
set(violation_count 0)
set(citation_count 0)
set(cited_files 0)
set(declaring_files 0)
set(table "")

# A function, so that what a file says is never read as CMake.
function(_violation why)
    math(EXPR violation_count "${violation_count} + 1")
    string(STRIP "${line}" shown)
    string(REPLACE "${bs}" "\\" shown "${shown}")
    string(REPLACE "${semicolon}" ";" shown "${shown}")
    string(REPLACE "${lb}" "[" shown "${shown}")
    string(REPLACE "${rb}" "]" shown "${shown}")
    set(violation_count "${violation_count}" PARENT_SCOPE)
    set(report "${report}\n  ${source}:${number}: ${shown}\n      ${why}" PARENT_SCOPE)
endfunction()

# Moves the first `count` characters of `rest`, or all it has, to `code`.
macro(_take count)
    string(LENGTH "${rest}" _have)
    if(_have GREATER ${count})
        string(SUBSTRING "${rest}" 0 ${count} _piece)
        string(SUBSTRING "${rest}" ${count} -1 rest)
    else()
        set(_piece "${rest}")
        set(rest "")
    endif()
    string(APPEND code "${_piece}")
endmacro()

# Moves the run of characters of the class in the variable `class` (a
# bracket expression) that opens `rest` to `code`. There may be none: a regex
# that matches the empty string is an error in string(REGEX) before CMake 4,
# so the run is matched as one character or more, and nothing is taken when
# it does not match.
macro(_take_run class)
    if(rest MATCHES "^${${class}}+")
        string(LENGTH "${CMAKE_MATCH_0}" _length)
        _take(${_length})
    endif()
endmacro()

# Moves a string literal that opens `rest` with the character `quote` to
# `code`: to its closing quote, or to the end of the line.
macro(_take_literal)
    _take(1)
    _go_on_in_literal()
endmacro()

# Moves the rest of a string literal, closed by `quote`, to `code`. A
# backslash that ends the line continues the literal in the next one, and
# leaves in_string set for it.
macro(_go_on_in_literal)
    set(in_string FALSE)
    set(_in_literal "[^${quote}${bs}]")
    while(NOT rest STREQUAL "")
        _take_run(_in_literal)
        if(rest STREQUAL "${bs}")
            _take(1)
            set(in_string TRUE)
        elseif(rest MATCHES "^${bs}")
            _take(2)
        else()
            _take(1)
            break()
        endif()
    endwhile()
endmacro()

macro(_end_code)
    if(NOT code STREQUAL "")
        list(APPEND segments "X${code}")
        set(code "")
    endif()
endmacro()

# A line that ends inside a block comment ends in that comment's text, even
# when the line holds none of it (it is empty, or the comment opens at its
# end). `inside` names the variable that says whether it does.
macro(_end_line inside)
    _end_code()
    if(${inside})
        set(_final "")
        if(NOT segments STREQUAL "")
            list(GET segments -1 _final)
        endif()
        if(NOT _final MATCHES "^C")
            list(APPEND segments "C")
        endif()
    endif()
endmacro()

# The three scanners cut `line` into `segments`, in order: "C<text>" is a
# comment's text and "X<text>" anything else, and set `line_comment` when the
# line ends in a comment that ends with the line ("//" or "#"). What a line
# leaves open for the next one is kept in the variables each scanner names.

# What each scanner takes as code at once, outside anything open: a run of
# the characters it does not stop at.
set(plain_cpp "[^\"'/]")
set(plain_cmake "[^\"#${bs}${lb}]")
set(plain_python "[^\"'#]")
set(in_quoted_argument "[^\"${bs}]")

# C++: in_block (inside "/* */"), in_raw and raw_end (inside a raw string),
# in_string and quote (inside a string literal a backslash continued).
macro(_scan_cpp)
    set(segments "")
    set(line_comment FALSE)
    set(code "")
    set(rest "${line}")
    while(NOT rest STREQUAL "")
        if(in_string)
            _go_on_in_literal()
        elseif(in_block)
            string(FIND "${rest}" "*/" _at)
            if(_at EQUAL -1)
                list(APPEND segments "C${rest}")
                set(rest "")
            else()
                string(SUBSTRING "${rest}" 0 ${_at} _piece)
                list(APPEND segments "C${_piece}")
                math(EXPR _at "${_at} + 2")
                string(SUBSTRING "${rest}" ${_at} -1 rest)
                set(in_block FALSE)
            endif()
        elseif(in_raw)
            string(FIND "${rest}" "${raw_end}" _at)
            if(_at EQUAL -1)
                string(APPEND code "${rest}")
                set(rest "")
            else()
                string(LENGTH "${raw_end}" _length)
                math(EXPR _at "${_at} + ${_length}")
                _take(${_at})
                set(in_raw FALSE)
            endif()
        else()
            _take_run(plain_cpp)
            if(rest MATCHES "^//")
                _end_code()
                string(SUBSTRING "${rest}" 2 -1 _piece)
                list(APPEND segments "C${_piece}")
                set(line_comment TRUE)
                set(rest "")
            elseif(rest MATCHES "^/\\*")
                _end_code()
                string(SUBSTRING "${rest}" 2 -1 rest)
                set(in_block TRUE)
            elseif(rest MATCHES "^/")
                _take(1)
            elseif(rest MATCHES "^\"")
                set(_raw FALSE)
                if(code MATCHES "(^|[^A-Za-z0-9_])(u8|u|U|L)?R$")
                    if(rest MATCHES "^\"([^ ()${bs}${tab}]*)\\(")
                        set(_raw TRUE)
                        set(raw_end ")${CMAKE_MATCH_1}\"")
                        string(LENGTH "${CMAKE_MATCH_0}" _length)
                        _take(${_length})
                        set(in_raw TRUE)
                    endif()
                endif()
                if(NOT _raw)
                    set(quote "\"")
                    _take_literal()
                endif()
            elseif(rest MATCHES "^'(${bs}.[^']*|[^'${bs}])'")
                # A character literal; any other "'" separates digits.
                string(LENGTH "${CMAKE_MATCH_0}" _length)
                _take(${_length})
            elseif(rest MATCHES "^'")
                _take(1)
            endif()
        endif()
    endwhile()
    _end_line(in_block)
endmacro()

# CMake: in_quote (inside a quoted argument), in_bracket with bracket_end
# and bracket_is_comment (inside a bracket argument or a bracket comment).
macro(_scan_cmake)
    set(segments "")
    set(line_comment FALSE)
    set(code "")
    set(rest "${line}")
    while(NOT rest STREQUAL "")
        if(in_bracket)
            string(FIND "${rest}" "${bracket_end}" _at)
            if(_at EQUAL -1)
                set(_piece "${rest}")
                set(rest "")
            else()
                string(SUBSTRING "${rest}" 0 ${_at} _piece)
                string(LENGTH "${bracket_end}" _length)
                math(EXPR _at "${_at} + ${_length}")
                string(SUBSTRING "${rest}" ${_at} -1 rest)
                set(in_bracket FALSE)
            endif()
            if(bracket_is_comment)
                list(APPEND segments "C${_piece}")
            else()
                string(APPEND code "${_piece}")
            endif()
        elseif(in_quote)
            _take_run(in_quoted_argument)
            if(rest MATCHES "^${bs}")
                _take(2)
            elseif(rest MATCHES "^\"")
                _take(1)
                set(in_quote FALSE)
            endif()
        else()
            _take_run(plain_cmake)
            if(rest MATCHES "^${bs}")
                _take(2)
            elseif(rest MATCHES "^\"")
                _take(1)
                set(in_quote TRUE)
            elseif(rest MATCHES "^#${lb}(=*)${lb}")
                _end_code()
                set(bracket_end "${rb}${CMAKE_MATCH_1}${rb}")
                string(LENGTH "${CMAKE_MATCH_0}" _length)
                string(SUBSTRING "${rest}" ${_length} -1 rest)
                set(in_bracket TRUE)
                set(bracket_is_comment TRUE)
            elseif(rest MATCHES "^#")
                _end_code()
                string(SUBSTRING "${rest}" 1 -1 _piece)
                list(APPEND segments "C${_piece}")
                set(line_comment TRUE)
                set(rest "")
            elseif(rest MATCHES "^${lb}(=*)${lb}")
                set(bracket_end "${rb}${CMAKE_MATCH_1}${rb}")
                string(LENGTH "${CMAKE_MATCH_0}" _length)
                _take(${_length})
                set(in_bracket TRUE)
                set(bracket_is_comment FALSE)
            elseif(rest MATCHES "^${lb}")
                _take(1)
            endif()
        endif()
    endwhile()
    set(_inside FALSE)
    if(in_bracket AND bracket_is_comment)
        set(_inside TRUE)
    endif()
    _end_line(_inside)
endmacro()

# Python: in_triple and triple_end (inside a triple-quoted string), in_string
# and quote (inside a string a backslash continued).
macro(_scan_python)
    set(segments "")
    set(line_comment FALSE)
    set(code "")
    set(rest "${line}")
    while(NOT rest STREQUAL "")
        if(in_string)
            _go_on_in_literal()
        elseif(in_triple)
            string(FIND "${rest}" "${triple_end}" _at)
            if(_at EQUAL -1)
                string(APPEND code "${rest}")
                set(rest "")
            else()
                math(EXPR _at "${_at} + 3")
                _take(${_at})
                set(in_triple FALSE)
            endif()
        else()
            _take_run(plain_python)
            if(rest MATCHES "^#")
                _end_code()
                string(SUBSTRING "${rest}" 1 -1 _piece)
                list(APPEND segments "C${_piece}")
                set(line_comment TRUE)
                set(rest "")
            elseif(rest MATCHES "^(\"\"\"|''')")
                set(triple_end "${CMAKE_MATCH_1}")
                _take(3)
                set(in_triple TRUE)
            elseif(rest MATCHES "^\"")
                set(quote "\"")
                _take_literal()
            elseif(rest MATCHES "^'")
                set(quote "'")
                _take_literal()
            endif()
        endif()
    endwhile()
    _end_code()
endmacro()

# Rule 5's test: does `word` read as a spec's name? Sets `reads_as_name`.
macro(_word_reads_as_name)
    string(TOLOWER "${word}" _lower)
    set(reads_as_name FALSE)
    if(word MATCHES "[0-9.]" OR _lower MATCHES "${begins_as_a_name}")
        set(reads_as_name TRUE)
    endif()
endmacro()

# What a "whole" line says of a declaration, in `declaration`: "none" when
# it is no "Decisions:" line, or the first word after "Decisions:" does not
# read as a name (prose); otherwise "valid" for one of the four names and
# nothing after it, "unknown" for a word that is none of them and nothing
# after it, and "botched" when something follows the word. `word` is the
# first word. The line's indentation is no part of it.
macro(_read_declaration)
    set(declaration "none")
    if(line MATCHES "^[ ${tab}]*(${leader} Decisions:(.*))$")
        set(_written "${CMAKE_MATCH_1}")
        set(word "")
        if(CMAKE_MATCH_2 MATCHES "^[ ${tab}]*([^ ${tab},]+)")
            set(word "${CMAKE_MATCH_1}")
        endif()
        _word_reads_as_name()
        if(reads_as_name)
            if(NOT _written STREQUAL "${leader} Decisions: ${word}")
                set(declaration "botched")
            elseif(word IN_LIST declaration_names)
                set(declaration "valid")
            else()
                set(declaration "unknown")
            endif()
        endif()
    endif()
endmacro()

# Is `decision` a heading of `spec`? Reports it when not.
macro(_resolve decision)
    if(NOT "${decision}" IN_LIST decisions_${spec})
        list(GET decisions_${spec} -1 _last)
        _violation("${cited}: ${spec_file_${spec}} has no \"### D${decision}. \" heading (its last is D${_last})")
        set(spec "unresolved")
    endif()
endmacro()

# Reads the D<n> of one segment. `left` is the comment's text since the
# citation before, or since the comment began, and `has_previous` says which.
macro(_read_segment)
    while(text MATCHES "D[0-9]+")
        set(token "${CMAKE_MATCH_0}")
        string(FIND "${text}" "${token}" _at)
        string(SUBSTRING "${text}" 0 ${_at} _before)
        string(LENGTH "${token}" _length)
        math(EXPR _at "${_at} + ${_length}")
        string(SUBSTRING "${text}" ${_at} -1 text)
        string(APPEND left "${_before}")
        if(left MATCHES "[A-Za-z0-9_]$" OR text MATCHES "^[A-Za-z0-9_]")
            # Part of a longer word.
            string(APPEND left "${token}")
            continue()
        endif()
        string(SUBSTRING "${token}" 1 -1 decision)
        set(spec "none")
        if(is_comment)
            set(cited "${token}")
            if(has_previous AND left MATCHES "^(/|, |,? and |-|–)$")
                # A list or a range: the spec of the number before.
                set(spec "${previous_spec}")
                if(spec IN_LIST specs)
                    set(cited "${previous_cited}${left}${token}")
                    # A range's end is resolved first, as any number is, and
                    # the numbers between its ends are walked only when both
                    # ends are headings.
                    _resolve(${decision})
                    if(spec IN_LIST specs AND left MATCHES "^(-|–)$")
                        math(EXPR _first "${previous_decision} + 1")
                        math(EXPR _end "${decision} - 1")
                        if(_end GREATER_EQUAL _first)
                            foreach(_between RANGE ${_first} ${_end})
                                if(spec IN_LIST specs)
                                    _resolve(${_between})
                                endif()
                            endforeach()
                        endif()
                    endif()
                endif()
            else()
                # The word before it, if only blanks are between: a word
                # that ends in a full stop ends a sentence, and is none.
                set(word "")
                if(left MATCHES "(^|[^A-Za-z0-9._'-])['.-]*([A-Za-z0-9_][A-Za-z0-9._'-]*)?([A-Za-z0-9_'-])[ ${tab}]+$")
                    set(word "${CMAKE_MATCH_2}${CMAKE_MATCH_3}")
                    string(REGEX REPLACE "^'+" "" word "${word}")
                endif()
                _word_reads_as_name()
                if(word IN_LIST citation_names)
                    string(TOLOWER "${word}" spec)
                    set(cited "${word} ${token}")
                    _resolve(${decision})
                elseif(word STREQUAL "non-spec")
                    set(spec "none")
                elseif(reads_as_name)
                    _violation("${word} ${token}: \"${word}\" stands where a spec's name does, and is none of ${names_shown}")
                    set(spec "unresolved")
                elseif(declared STREQUAL "")
                    _violation("${token}: cited bare, and the file declares no spec")
                    set(spec "unresolved")
                else()
                    set(spec "${declared}")
                    if(spec IN_LIST specs)
                        _resolve(${decision})
                    endif()
                endif()
            endif()
            if(spec IN_LIST specs)
                math(EXPR citation_count "${citation_count} + 1")
                set(file_cites TRUE)
            endif()
            set(previous_spec "${spec}")
            set(previous_decision "${decision}")
            set(previous_cited "${cited}")
            set(has_previous TRUE)
        endif()
        if(token MATCHES "^D[0-9][0-9]?$")
            math(EXPR k "${k} + 1")
            string(APPEND table "${source}${tab}${k}${tab}${token}${tab}${spec}\n")
        endif()
        set(left "")
    endwhile()
    string(APPEND left "${text}")
endmacro()

foreach(source ${sources})
    file(STRINGS "${SOURCE_DIR}/${source}" hit REGEX "D[0-9]|Decisions:" LIMIT_COUNT 1)
    if(hit STREQUAL "")
        continue()
    endif()

    # A line that begins with a comment of the kind that ends with the line:
    # in CMake a "#" that opens no bracket comment.
    if(source MATCHES "\\.(h|cpp)$")
        set(language cpp)
        set(leader "//")
        set(comment_line "^[ ${tab}]*//")
    elseif(source MATCHES "\\.py$")
        set(language python)
        set(leader "#")
        set(comment_line "^[ ${tab}]*#")
    else()
        set(language cmake)
        set(leader "#")
        set(comment_line "^[ ${tab}]*#(|[^${lb}].*|${lb}=*|${lb}=*[^=${lb}].*)$")
    endif()
    set(plain_line "^${plain_${language}}+$")

    file(READ "${SOURCE_DIR}/${source}" content)
    string(REPLACE "\\" "${bs}" content "${content}")
    string(REPLACE ";" "${semicolon}" content "${content}")
    string(REPLACE "[" "${lb}" content "${content}")
    string(REPLACE "]" "${rb}" content "${content}")
    string(REPLACE "\r" "" content "${content}")
    # Every line begins with an "L", so that an empty one stays in the list.
    string(REPLACE "\n" ";L" content "L${content}")

    # The scanner reads the file first, and what it says of each line is
    # kept for the second reading: the line's segments, whether it ends in a
    # "//" (or "#") comment, and its kind, "whole" when it holds nothing but
    # such a comment, "open" when it begins inside a block comment, "other"
    # for any other. A declaration is a "whole" line, and is read in this
    # first reading: a comment above it may cite.
    set(number 0)
    set(declared "")
    set(declarations 0)
    set(in_block FALSE)
    set(in_raw FALSE)
    set(in_string FALSE)
    set(in_quote FALSE)
    set(in_bracket FALSE)
    set(in_triple FALSE)
    set(open FALSE)
    foreach(line IN LISTS content)
        math(EXPR number "${number} + 1")
        string(SUBSTRING "${line}" 1 -1 line)
        set(closed FALSE)
        if(NOT open AND NOT in_raw AND NOT in_string AND NOT in_quote AND NOT in_bracket
           AND NOT in_triple)
            set(closed TRUE)
        endif()
        if(closed AND (line STREQUAL "" OR line MATCHES "${plain_line}"))
            # Nothing open, and only characters the scanner takes as code at
            # once: the line is code, and leaves nothing open, without it.
            set(kind other)
            set(segments "")
            set(line_comment FALSE)
            if(NOT line STREQUAL "")
                set(segments "X${line}")
            endif()
        else()
            if(open)
                set(kind open)
            elseif(closed AND line MATCHES "${comment_line}")
                set(kind whole)
                _read_declaration()
                if(declaration MATCHES "^(valid|unknown)$")
                    math(EXPR declarations "${declarations} + 1")
                    if(declarations EQUAL 1)
                        set(declared "unresolved")
                        if(declaration STREQUAL "valid")
                            string(TOLOWER "${word}" declared)
                        endif()
                    endif()
                endif()
            else()
                set(kind other)
            endif()
            if(language STREQUAL "cpp")
                _scan_cpp()
                set(open ${in_block})
            elseif(language STREQUAL "cmake")
                _scan_cmake()
                set(open ${_inside})
            else()
                _scan_python()
            endif()
        endif()
        set(kind_${number} ${kind})
        set(line_comment_${number} ${line_comment})
        set(segments_${number} "${segments}")
    endforeach()
    if(declarations GREATER 0)
        math(EXPR declaring_files "${declaring_files} + 1")
    endif()

    set(number 0)
    set(k 0)
    set(file_cites FALSE)
    set(declarations 0)
    set(code_started FALSE)
    # What the line before left: `tail` the text of its comment since its
    # last citation, when it ended in a comment, and `tail_cited` whether it
    # had a citation; `tail_line` when that comment was a "//" (or "#") one.
    set(tail "")
    set(tail_line FALSE)
    set(tail_cited FALSE)
    set(previous_spec "")
    set(previous_decision 0)
    set(previous_cited "")

    foreach(line IN LISTS content)
        math(EXPR number "${number} + 1")
        string(SUBSTRING "${line}" 1 -1 line)
        set(kind ${kind_${number}})
        set(segments "${segments_${number}}")

        if(kind STREQUAL "whole")
            _read_declaration()
            if(declaration STREQUAL "botched")
                if(word IN_LIST declaration_names)
                    _violation("a declaration is one spec's name and nothing after it; a file declares at most one spec")
                else()
                    _violation("\"${word}\" is declared and is none of ${names_shown}; a declaration is one spec's name and nothing after it")
                endif()
            elseif(NOT declaration STREQUAL "none")
                math(EXPR declarations "${declarations} + 1")
                if(declarations GREATER 1)
                    _violation("a file declares at most one spec, and this is its second declaration")
                endif()
                if(code_started)
                    _violation("a declaration comes before any code, after the licence lines")
                endif()
                if(declaration STREQUAL "unknown")
                    _violation("\"${word}\" is declared and is none of ${names_shown}")
                endif()
            endif()
        endif()

        # Does this line's comment go on from the line before? Inside a
        # block comment it does, and a "whole" line goes on from a line that
        # ends in a "//" (or "#") comment, after code or not.
        set(left "")
        set(has_previous FALSE)
        set(continues FALSE)
        if(kind STREQUAL "open" OR (kind STREQUAL "whole" AND tail_line))
            set(continues TRUE)
            string(REGEX REPLACE "[ ${tab}]+$" "" tail "${tail}")
            if(tail MATCHES "(/|-|–)$")
                # A list or a range broken after its joiner.
                set(left "${tail}")
            else()
                set(left "${tail} ")
            endif()
            set(has_previous ${tail_cited})
        endif()

        set(first TRUE)
        set(is_comment FALSE)
        foreach(segment IN LISTS segments)
            string(SUBSTRING "${segment}" 1 -1 text)
            if(NOT code_started AND segment MATCHES "^X.*[^ ${tab}]")
                set(code_started TRUE)
            endif()
            if(segment MATCHES "^C")
                set(is_comment TRUE)
                if(first AND continues)
                    string(REGEX REPLACE "^[ ${tab}]+" "" text "${text}")
                else()
                    set(left "")
                    set(has_previous FALSE)
                endif()
            elseif(text MATCHES "^[ ${tab}]*$")
                # Indentation, or the space between two comments.
                continue()
            else()
                set(is_comment FALSE)
                set(left "")
            endif()
            set(first FALSE)
            if(text MATCHES "D[0-9]")
                _read_segment()
            else()
                # All that the macro does with a text that holds no D<n>.
                string(APPEND left "${text}")
            endif()
        endforeach()

        # What this line leaves for the next one.
        set(tail "")
        set(tail_cited FALSE)
        set(tail_line ${line_comment_${number}})
        if(is_comment)
            set(tail "${left}")
            set(tail_cited ${has_previous})
        endif()
    endforeach()

    if(file_cites)
        math(EXPR cited_files "${cited_files} + 1")
    endif()
endforeach()

if(DEFINED RESOLUTIONS)
    file(WRITE "${RESOLUTIONS}" "${table}")
endif()
if(violation_count GREATER 0)
    set(places "${violation_count} places break")
    if(violation_count EQUAL 1)
        set(places "1 place breaks")
    endif()
    message(FATAL_ERROR
        "Decision citations: ${places} the rules of docs/README.md, \"Citation rules\":${report}\n\n"
        "  A bare D<n> is a decision of the spec its file declares, in a line \"// Decisions: <name>\" after the licence lines (\"# Decisions: <name>\" in CMake and Python). Another spec's is written \"<name> D<n>\". <name> is one of ${names_shown}. A D<n> that is no decision of theirs is written \"non-spec D<n>\".")
endif()
if(citation_count EQUAL 0)
    message(FATAL_ERROR
        "Decision citations: no comment under ${SOURCE_DIR} cites a decision, so nothing was checked")
endif()
list(LENGTH sources source_count)
message(STATUS
    "Every decision a comment cites is a heading of its spec (${citation_count} citations in ${cited_files} files; ${declaring_files} files declare a spec; ${source_count} files checked).")
