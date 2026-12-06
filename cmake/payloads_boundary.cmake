# SPDX-License-Identifier: GPL-3.0-or-later

# Keeps the two kinds of real replies apart (#557).
#
# tests/fixtures/payloads is a sample: its files are added, refreshed when
# the game changes a reply, and retired (its README.md). A test that named
# one of them would break on a change that has nothing to do with it.
# tests/fixtures/scenes holds the replies tests assert on; those change only
# with the tests that read them. So:
#
#   1. a reply file that a source under tests/ names, stash-<...>.json or
#      character-<...>.json, is a scene, also where a comment names it;
#   2. a scene is called stash-<what>.json or character-<what>.json, in lower
#      case letters and hyphens: the strict read of tst_payloads finds it by
#      those two patterns, and a file of the sample, which ends its name in
#      a number, is never taken for one;
#   3. every scene is named by a source under tests/: a scene nothing reads
#      is deleted;
#   4. what is made from the sample changes with it: the game-data
#      excerpt (payloads-repoe) and the golden files (payloads-golden). Only
#      the golden suite and the corpus tools name those directories. A test
#      that needs an entry of the game data reads tests/fixtures/repoe.
#
# Every violation names the file, the line and the rule. A line is read as
# the file has it, under its own number (cmake/source_lines.cmake).
#
# Invoked as a CTest test (cmake -P) with:
#   SOURCE_DIR  the repository root

# A reply file's name as a source can spell it: no quote, slash, space or
# pattern character, so "fixtures/scenes/" + name and "stash-*.json" are not one.
set(reply_name "(stash|character)-[^\"/ *<>%]+\\.json")
set(scene_name "^(stash|character)-[a-z]+(-[a-z]+)*\\.json$")
set(derived_name "payloads-(repoe|golden)")
set(derived_readers "^tests/(tst_golden\\.cpp|corpus[a-z_]*\\.(h|cpp))$")

include("${CMAKE_CURRENT_LIST_DIR}/source_lines.cmake")

file(GLOB_RECURSE sources RELATIVE "${SOURCE_DIR}"
    "${SOURCE_DIR}/tests/*.h" "${SOURCE_DIR}/tests/*.cpp" "${SOURCE_DIR}/tests/*.py")
file(GLOB scenes RELATIVE "${SOURCE_DIR}/tests/fixtures/scenes"
    "${SOURCE_DIR}/tests/fixtures/scenes/*.json")

# A string: a list cannot hold a source line, nor a name a source spells.
set(report "")
set(named "")
foreach(source IN LISTS sources)
    acq_read_source_lines("${SOURCE_DIR}/${source}" lines)
    set(number 0)
    foreach(element IN LISTS lines)
        math(EXPR number "${number} + 1")
        # Every name the rules are about holds one of these, and the pattern
        # reads an element as it reads the line.
        if(NOT element MATCHES "(stash|character)-|payloads-")
            continue()
        endif()
        acq_source_line("${element}" line)
        string(STRIP "${line}" shown)
        set(where "\n  ${source}:${number}: ${shown}\n    ")
        if(line MATCHES "${derived_name}" AND NOT source MATCHES "${derived_readers}")
            string(APPEND report
                "${where}only tst_golden and the corpus tools read what is made from the sample: game data for a test is in tests/fixtures/repoe")
        endif()
        # Each name of the line in turn: what is left of the line after one
        # is read for the next.
        set(rest "${line}")
        while(rest MATCHES "${reply_name}")
            set(name "${CMAKE_MATCH_0}")
            string(FIND "${rest}" "${name}" at)
            string(LENGTH "${name}" length)
            math(EXPR at "${at} + ${length}")
            string(SUBSTRING "${rest}" ${at} -1 rest)
            list(FIND scenes "${name}" found)
            if(NOT found EQUAL -1)
                list(APPEND named "${name}")
            else()
                string(APPEND report
                    "${where}${name} is not a scene: a test reads a scene (readScene), never a file of the sample")
            endif()
        endwhile()
    endforeach()
endforeach()

foreach(scene IN LISTS scenes)
    if(NOT scene MATCHES "${scene_name}")
        string(APPEND report
            "\n  tests/fixtures/scenes/${scene}\n    a scene is called stash-<what>.json or character-<what>.json, in lower case letters and hyphens")
    endif()
    list(FIND named "${scene}" at)
    if(at EQUAL -1)
        string(APPEND report
            "\n  tests/fixtures/scenes/${scene}\n    no source under tests/ names this scene: delete it")
    endif()
endforeach()

if(NOT report STREQUAL "")
    message(FATAL_ERROR
        "tests/fixtures/payloads is read whole and tests/fixtures/scenes by name (tests/fixtures/scenes/README.md):${report}")
endif()
list(LENGTH sources source_count)
list(LENGTH scenes scene_count)
message(STATUS "The reply files tests name are the ${scene_count} scenes, each named by a test (${source_count} files checked).")
