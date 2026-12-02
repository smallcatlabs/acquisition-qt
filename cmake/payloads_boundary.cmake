# SPDX-License-Identifier: GPL-3.0-or-later

# Keeps the two kinds of real replies apart (#557).
#
# tests/fixtures/payloads is a sample: export_payloads.py writes it whole, and
# choosing again renames its files and changes what is in them. A test that
# named one of them would break on a re-export that has nothing to do with
# it. tests/fixtures/scenes holds the replies tests assert on; nothing
# rewrites those. So:
#
#   1. no source under tests/ names a file of the sample, which is called
#      stash-<league>-<type>-<n>.json or character-<n>.json, not even in a
#      comment;
#   2. a scene is called stash-<what>.json or character-<what>.json, in lower
#      case and not ending in a number: the strict read of tst_payloads finds
#      it by those two patterns, and it cannot be taken for a sample file;
#   3. every scene is named by a source under tests/: a scene nothing reads
#      is deleted.
#
# Every violation names the file, the line and the rule.
#
# Invoked as a CTest test (cmake -P) with:
#   SOURCE_DIR  the repository root

set(sample_name "(stash|character)-([A-Za-z-]+-)?[0-9]+\\.json")
set(scene_name "^(stash|character)-[a-z]+(-[a-z]+)*\\.json$")

file(GLOB_RECURSE sources RELATIVE "${SOURCE_DIR}"
    "${SOURCE_DIR}/tests/*.h" "${SOURCE_DIR}/tests/*.cpp")
file(GLOB scenes RELATIVE "${SOURCE_DIR}/tests/fixtures/scenes"
    "${SOURCE_DIR}/tests/fixtures/scenes/*.json")

set(violations "")
set(named "")
foreach(source ${sources})
    file(STRINGS "${SOURCE_DIR}/${source}" lines REGEX "${sample_name}")
    foreach(line ${lines})
        string(STRIP "${line}" line)
        string(REPLACE ";" "\\;" line "${line}")
        list(APPEND violations
            "${source}: ${line}\n    a test reads a scene (readScene), never a file of the sample")
    endforeach()
    file(READ "${SOURCE_DIR}/${source}" text)
    foreach(scene ${scenes})
        string(FIND "${text}" "\"${scene}\"" at)
        if(NOT at EQUAL -1)
            list(APPEND named "${scene}")
        endif()
    endforeach()
endforeach()

foreach(scene ${scenes})
    if(NOT scene MATCHES "${scene_name}" OR scene MATCHES "${sample_name}")
        list(APPEND violations
            "tests/fixtures/scenes/${scene}\n    a scene is called stash-<what>.json or character-<what>.json, in lower case, not ending in a number")
    endif()
    list(FIND named "${scene}" seen)
    if(seen EQUAL -1)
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
message(STATUS "No test names a file of the sample; ${scene_count} scenes, each named by a test (${source_count} files checked).")
