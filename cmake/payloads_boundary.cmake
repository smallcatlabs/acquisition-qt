# SPDX-License-Identifier: GPL-3.0-or-later

# Keeps the two kinds of real replies apart (#557).
#
# tests/fixtures/payloads is a sample: export_payloads.py writes it whole, and
# choosing again renames its files and changes what is in them. A test that
# named one of them would break on a re-export that has nothing to do with
# it. tests/fixtures/scenes holds the replies tests assert on; nothing
# rewrites those. So:
#
#   1. a reply file that a source under tests/ names, stash-<...>.json or
#      character-<...>.json, is a scene, also where a comment names it;
#   2. a scene is called stash-<what>.json or character-<what>.json, in lower
#      case letters and hyphens: the strict read of tst_payloads finds it by
#      those two patterns, and the export script, which ends a name in a
#      number, can never write a file of that name;
#   3. every scene is named by a source under tests/: a scene nothing reads
#      is deleted.
#
# Every violation names the file, the line and the rule.
#
# Invoked as a CTest test (cmake -P) with:
#   SOURCE_DIR  the repository root

# A reply file's name as a source can spell it: no quote, slash, space or
# pattern character, so "fixtures/scenes/" + name and "stash-*.json" are not one.
set(reply_name "(stash|character)-[^\"/ *<>%]+\\.json")
set(scene_name "^(stash|character)-[a-z]+(-[a-z]+)*\\.json$")

file(GLOB_RECURSE sources RELATIVE "${SOURCE_DIR}"
    "${SOURCE_DIR}/tests/*.h" "${SOURCE_DIR}/tests/*.cpp")
file(GLOB scenes RELATIVE "${SOURCE_DIR}/tests/fixtures/scenes"
    "${SOURCE_DIR}/tests/fixtures/scenes/*.json")

set(violations "")
set(named "")
foreach(source ${sources})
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
