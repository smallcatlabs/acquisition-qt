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
# Every violation names the file, the line and the rule.
#
# Invoked as a CTest test (cmake -P) with:
#   SOURCE_DIR  the repository root

# A reply file's name as a source can spell it: no quote, slash, space or
# pattern character, so "fixtures/scenes/" + name and "stash-*.json" are not one.
set(reply_name "(stash|character)-[^\"/ *<>%]+\\.json")
set(scene_name "^(stash|character)-[a-z]+(-[a-z]+)*\\.json$")
set(derived_name "payloads-(repoe|golden)")
set(derived_readers "^tests/(tst_golden\\.cpp|corpus[a-z_]*\\.(h|cpp))$")

file(GLOB_RECURSE sources RELATIVE "${SOURCE_DIR}"
    "${SOURCE_DIR}/tests/*.h" "${SOURCE_DIR}/tests/*.cpp" "${SOURCE_DIR}/tests/*.py")
file(GLOB scenes RELATIVE "${SOURCE_DIR}/tests/fixtures/scenes"
    "${SOURCE_DIR}/tests/fixtures/scenes/*.json")

set(violations "")
set(named "")
foreach(source ${sources})
    if(NOT source MATCHES "${derived_readers}")
        file(STRINGS "${SOURCE_DIR}/${source}" lines REGEX "${derived_name}")
        foreach(line ${lines})
            string(STRIP "${line}" shown)
            string(REPLACE ";" "\;" shown "${shown}")
            list(APPEND violations
                "${source}: ${shown}\n    only tst_golden and the corpus tools read what is made from the sample: game data for a test is in tests/fixtures/repoe")
        endforeach()
    endif()
    file(STRINGS "${SOURCE_DIR}/${source}" lines REGEX "${reply_name}")
    foreach(line ${lines})
        string(REGEX MATCHALL "${reply_name}" names "${line}")
        string(STRIP "${line}" shown)
        string(REPLACE ";" "\;" shown "${shown}")
        foreach(name ${names})
            list(FIND scenes "${name}" at)
            if(NOT at EQUAL -1)
                list(APPEND named "${name}")
            else()
                list(APPEND violations
                    "${source}: ${shown}\n    ${name} is not a scene: a test reads a scene (readScene), never a file of the sample")
            endif()
        endforeach()
    endforeach()
endforeach()

foreach(scene ${scenes})
    if(NOT scene MATCHES "${scene_name}")
        list(APPEND violations
            "tests/fixtures/scenes/${scene}\n    a scene is called stash-<what>.json or character-<what>.json, in lower case letters and hyphens")
    endif()
    list(FIND named "${scene}" at)
    if(at EQUAL -1)
        list(APPEND violations
            "tests/fixtures/scenes/${scene}\n    no source under tests/ names this scene: delete it")
    endif()
endforeach()

if(violations)
    list(JOIN violations "\n  " report)
    message(FATAL_ERROR
        "tests/fixtures/payloads is read whole and tests/fixtures/scenes by name (tests/fixtures/scenes/README.md):\n  ${report}")
endif()
list(LENGTH sources source_count)
list(LENGTH scenes scene_count)
message(STATUS "The reply files tests name are the ${scene_count} scenes, each named by a test (${source_count} files checked).")
