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
#      character-<...>.json, is a scene, also where a comment names it. So
#      is one whose name says a realm first, poe2-character-<...>.json or
#      poe2-characters-<...>.json, or the website, website-stash-<...>.json:
#      such a name is read whole;
#   2. a scene is called stash-<what>.json or character-<what>.json, in lower
#      case letters and hyphens: the strict read of tst_payloads finds it by
#      those two patterns, and a file of the sample, which ends its name in
#      a number, is never taken for one. The scene of a Path of Exile 2
#      reply says the realm first (#640): poe2-character-<what>.json, or
#      poe2-characters-<what>.json for a character list. The two patterns
#      do not take such a name, so what reads every character-*.json as a
#      Path of Exile 1 reply does not read one. The website's tab list is no
#      stash tab, so it has a name of its own for the same reason (#630):
#      website-stash-index.json or website-stash-index-<what>.json;
#   3. every scene is named by a source under tests/: a scene nothing reads
#      is deleted;
#   4. what is made from the sample changes with it: the game-data
#      excerpt (payloads-repoe) and the golden files (payloads-golden). Only
#      the golden suite and the corpus tools name those directories. A test
#      that needs an entry of the game data reads tests/fixtures/repoe.
#
# Every violation names the file, the line and the rule.
#
# Invoked as a CTest test (cmake -P) with:
#   SOURCE_DIR   the repository root
#   CONTROL_DIR  a directory of the build tree for the control

# A reply file's name as a source can spell it: no quote, slash, space or
# pattern character, so "fixtures/scenes/" + name and "stash-*.json" are not one.
# Both begin as a scene's name may: with the kind, the realm poe2, or the
# website.
set(reply_name "(website-stash|stash|character|poe2-characters?)-[^\"/ *<>%]+\\.json")
set(scene_name "^((stash|character|poe2-characters?)-[a-z]+|website-stash-index)(-[a-z]+)*\\.json$")
set(derived_name "payloads-(repoe|golden)")
set(derived_readers "^tests/(tst_golden\\.cpp|corpus[a-z_]*\\.(h|cpp))$")

# A source's lines, each as the file has it (cmake/source_lines.cmake).
include("${CMAKE_CURRENT_LIST_DIR}/source_lines.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/check_control.cmake")

# What the rules find under SOURCE_DIR, and how many sources and scenes were
# read.
function(acq_payloads_boundary SOURCE_DIR out_report out_source_count out_scene_count)
    file(GLOB_RECURSE sources RELATIVE "${SOURCE_DIR}"
        "${SOURCE_DIR}/tests/*.h" "${SOURCE_DIR}/tests/*.cpp" "${SOURCE_DIR}/tests/*.py")
    file(GLOB scenes RELATIVE "${SOURCE_DIR}/tests/fixtures/scenes"
        "${SOURCE_DIR}/tests/fixtures/scenes/*.json")

    # A string: a list cannot hold a source line, nor a name a source spells.
    set(report "")
    set(named "")
    foreach(source IN LISTS sources)
        if(NOT source MATCHES "${derived_readers}")
            acq_read_source_lines("${SOURCE_DIR}/${source}" lines "${derived_name}")
            foreach(element IN LISTS lines)
                acq_source_line("${element}" line)
                string(STRIP "${line}" shown)
                string(APPEND report
                    "\n  ${source}: ${shown}\n    only tst_golden and the corpus tools read what is made from the sample: game data for a test is in tests/fixtures/repoe")
            endforeach()
        endif()
        acq_read_source_lines("${SOURCE_DIR}/${source}" lines "${reply_name}")
        foreach(element IN LISTS lines)
            acq_source_line("${element}" line)
            string(STRIP "${line}" shown)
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
                        "\n  ${source}: ${shown}\n    ${name} is not a scene: a test reads a scene (readScene), never a file of the sample")
                endif()
            endwhile()
        endforeach()
    endforeach()

    foreach(scene IN LISTS scenes)
        if(NOT scene MATCHES "${scene_name}")
            string(APPEND report
                "\n  tests/fixtures/scenes/${scene}\n    a scene is called stash-<what>.json or character-<what>.json, or poe2-character-<what>.json or poe2-characters-<what>.json for a Path of Exile 2 reply, or website-stash-index.json or website-stash-index-<what>.json for the website's tab list, in lower case letters and hyphens")
        endif()
        list(FIND named "${scene}" at)
        if(at EQUAL -1)
            string(APPEND report
                "\n  tests/fixtures/scenes/${scene}\n    no source under tests/ names this scene: delete it")
        endif()
    endforeach()
    set(${out_report} "${report}" PARENT_SCOPE)
    list(LENGTH sources count)
    set(${out_source_count} "${count}" PARENT_SCOPE)
    list(LENGTH scenes count)
    set(${out_scene_count} "${count}" PARENT_SCOPE)
endfunction()

# The control (cmake/check_control.cmake): one scene a source names, and
# beside it a thing for each rule's message. The name of a file of the sample
# comes after a line with an unmatched square bracket, the line a CMake list
# cannot hold (#606), and is the second name of its own line.
acq_control_file(tests/fixtures/scenes/stash-one-belt.json "{}\n")
acq_control_file(tests/names_the_sample.cpp
    "// stash-one-belt.json is the first tab [of two\n// stash-one-belt.json; it was cut from stash-0012.json.\n")
acq_control_file(tests/names_what_is_derived.py "# See fixtures/payloads-golden.\n")
acq_control_file(tests/fixtures/scenes/stash-belt-2.json "{}\n")
acq_control_file(tests/fixtures/scenes/stash-unread.json "{}\n")
acq_payloads_boundary("${CONTROL_DIR}" control_report control_sources control_scenes)
acq_control_refused("payloads_boundary" "${control_report}"
    "tests/names_the_sample.cpp: // stash-one-belt.json; it was cut from stash-0012.json.\n    stash-0012.json is not a scene"
    "tests/names_what_is_derived.py: # See fixtures/payloads-golden.\n    only tst_golden and the corpus tools"
    "tests/fixtures/scenes/stash-belt-2.json\n    a scene is called"
    "tests/fixtures/scenes/stash-unread.json\n    no source under tests/ names this scene")

acq_payloads_boundary("${SOURCE_DIR}" report source_count scene_count)
if(NOT report STREQUAL "")
    message(FATAL_ERROR
        "tests/fixtures/payloads is read whole and tests/fixtures/scenes by name (tests/fixtures/scenes/README.md):${report}")
endif()
message(STATUS "The reply files tests name are the ${scene_count} scenes, each named by a test (${source_count} files checked).")
