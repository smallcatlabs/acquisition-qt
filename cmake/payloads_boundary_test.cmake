# SPDX-License-Identifier: GPL-3.0-or-later

# Runs the check that keeps the sample of replies and the scenes apart
# (cmake/payloads_boundary.cmake, #557) on small trees it writes
# (cmake/check_cases.cmake, #617): the check must refuse each tree that
# breaks one of its rules, naming the file and the rule, and accept the tree
# that keeps them all.
#
# Each case is the tree that keeps the rules, with one file more, so a
# refusal is that file's.
#
# Invoked as a CTest test (cmake -P) with:
#   CHECKER  cmake/payloads_boundary.cmake
#   SCRATCH  a directory to write the cases' trees in

cmake_minimum_required(VERSION 3.31)
include("${CMAKE_CURRENT_LIST_DIR}/check_cases.cmake")
if(NOT DEFINED CHECKER)
    message(FATAL_ERROR "payloads_boundary cases: CHECKER is not given")
endif()
set(check -D "SOURCE_DIR=<case>" -D "CONTROL_DIR=${SCRATCH}/control" -P "${CHECKER}")

# Two scenes, each named by a test, and the readers of what is made from the
# sample.
macro(allowed_tree)
    source(tests/fixtures/scenes/stash-one-belt.json "{}\n")
    source(tests/fixtures/scenes/character-guardian.json "{}\n")
    source(tests/tst_item.cpp
        "const auto belt = readScene(\"stash-one-belt.json\")\nconst auto guardian = readScene(\"character-guardian.json\")\n")
    source(tests/tst_golden.cpp "const QString golden = \"fixtures/payloads-golden\"\n")
    source(tests/corpusdump.h "// Reads fixtures/payloads-repoe.\n")
    source(tests/corpus_gamedata.cpp "const QString excerpt = \"fixtures/payloads-repoe\"\n")
endmacro()

set(not_a_scene "is not a scene: a test reads a scene (readScene), never a file of the sample")
set(scene_name "a scene is called stash-<what>.json or character-<what>.json, or poe2-character-<what>.json or poe2-characters-<what>.json for a Path of Exile 2 reply, or website-stash-index.json or website-stash-index-<what>.json for the website's tab list, in lower case letters and hyphens")
set(unread "no source under tests/ names this scene: delete it")
set(derived "only tst_golden and the corpus tools read what is made from the sample: game data for a test is in tests/fixtures/repoe")

case("scenes named by tests, and the readers of what is made from the sample, are accepted")
allowed_tree()
accepted("The reply files tests name are the 2 scenes, each named by a test (4 files checked).")

# 1. A reply file that a source under tests/ names is a scene.

case("a test that names a file of the sample is refused")
allowed_tree()
source(tests/tst_shop.cpp "const auto reply = readPayload(\"stash-0012.json\")\n")
refused("tests/tst_shop.cpp: const auto reply = readPayload(\"stash-0012.json\")"
    "stash-0012.json ${not_a_scene}")

case("a character's reply that is no scene is refused")
allowed_tree()
source(tests/tst_shop.cpp "const auto reply = readPayload(\"character-0003.json\")\n")
refused("character-0003.json ${not_a_scene}")

case("a comment that names a file of the sample is refused")
allowed_tree()
source(tests/tst_shop.cpp "// The belt of stash-0012.json.\n")
refused("tests/tst_shop.cpp: // The belt of stash-0012.json." "stash-0012.json ${not_a_scene}")

case("a header and a Python source are read as well")
allowed_tree()
source(tests/shopfixture.h "// As in stash-0012.json.\n")
source(tests/cut_reply.py "# As in character-0003.json.\n")
refused("tests/shopfixture.h: // As in stash-0012.json." "stash-0012.json ${not_a_scene}"
    "tests/cut_reply.py: # As in character-0003.json." "character-0003.json ${not_a_scene}")

case("the second name of a line is read too")
allowed_tree()
source(tests/tst_shop.cpp "// stash-one-belt.json was cut from stash-0012.json.\n")
refused("stash-0012.json ${not_a_scene}")

case("a pattern, and a name put together from parts, are no names")
allowed_tree()
source(tests/tst_shop.cpp
    "// Every stash-*.json and character-<what>.json, and stash-%1.json.\nconst QString path = \"fixtures/scenes/\" + name\n")
accepted("(5 files checked).")

case("a name after a line with an unmatched square bracket is reported with its own line")
allowed_tree()
source(tests/tst_shop.cpp "// stash-one-belt.json is the first tab [of two\n// and was cut from stash-0012.json.\n")
refused("tests/tst_shop.cpp: // and was cut from stash-0012.json. stash-0012.json ${not_a_scene}")

case("a name is read to its end past a semicolon or a square bracket, which no scene's name has")
allowed_tree()
source(tests/tst_shop.cpp "// stash-one-belt.json, then stash-a]b.json and stash-c;d.json\n")
refused("tests/tst_shop.cpp: // stash-one-belt.json, then stash-a]b.json and stash-c;d.json stash-a]b.json ${not_a_scene}"
    "stash-c;d.json ${not_a_scene}")

# 2. How a scene is called.

case("a scene with a capital in its name is refused")
allowed_tree()
source(tests/fixtures/scenes/stash-One.json "{}\n")
source(tests/tst_shop.cpp "const auto reply = readScene(\"stash-One.json\")\n")
refused("tests/fixtures/scenes/stash-One.json ${scene_name}")

case("a scene whose name ends in a number, as a file of the sample does, is refused")
allowed_tree()
source(tests/fixtures/scenes/stash-belt-2.json "{}\n")
source(tests/tst_shop.cpp "const auto reply = readScene(\"stash-belt-2.json\")\n")
refused("tests/fixtures/scenes/stash-belt-2.json ${scene_name}")

case("a scene that is neither a stash nor a character is refused")
allowed_tree()
source(tests/fixtures/scenes/leagues.json "{}\n")
refused("tests/fixtures/scenes/leagues.json ${scene_name}")

# A Path of Exile 2 reply's scene says the realm first (#640).

case("Path of Exile 2 scenes, a character and a character list, named by a test are accepted")
allowed_tree()
source(tests/fixtures/scenes/poe2-character-level-one.json "{}\n")
source(tests/fixtures/scenes/poe2-characters-two-leagues.json "{}\n")
source(tests/tst_shop.cpp
    "const auto one = readScene(\"poe2-character-level-one.json\")\nconst auto list = readScene(\"poe2-characters-two-leagues.json\")\n")
accepted("The reply files tests name are the 4 scenes, each named by a test (5 files checked).")

case("a Path of Exile 2 reply that is no scene is refused, by its whole name")
allowed_tree()
source(tests/tst_shop.cpp "// As in poe2-character-0003.json and poe2-characters-0001.json.\n")
refused("poe2-character-0003.json ${not_a_scene}" "poe2-characters-0001.json ${not_a_scene}")

case("a Path of Exile 2 scene is not the Path of Exile 1 scene its name ends in")
allowed_tree()
source(tests/tst_shop.cpp "const auto reply = readScene(\"poe2-character-guardian.json\")\n")
refused("poe2-character-guardian.json ${not_a_scene}")

case("a Path of Exile 2 scene that no source names is refused")
allowed_tree()
source(tests/fixtures/scenes/poe2-character-level-one.json "{}\n")
source(tests/tst_shop.cpp "const auto reply = readScene(\"character-level-one.json\")\n")
refused("tests/fixtures/scenes/poe2-character-level-one.json ${unread}"
    "character-level-one.json ${not_a_scene}")

case("a scene of a realm or a kind that no reply here has is refused")
allowed_tree()
source(tests/fixtures/scenes/poe2-stash-one-belt.json "{}\n")
source(tests/fixtures/scenes/sony-character-guardian.json "{}\n")
source(tests/fixtures/scenes/characters-two-leagues.json "{}\n")
refused("tests/fixtures/scenes/poe2-stash-one-belt.json ${scene_name}"
    "tests/fixtures/scenes/sony-character-guardian.json ${scene_name}"
    "tests/fixtures/scenes/characters-two-leagues.json ${scene_name}")

case("a Path of Exile 2 scene whose name ends in a number is refused")
allowed_tree()
source(tests/fixtures/scenes/poe2-character-level-1.json "{}\n")
source(tests/tst_shop.cpp "const auto reply = readScene(\"poe2-character-level-1.json\")\n")
refused("tests/fixtures/scenes/poe2-character-level-1.json ${scene_name}")

# The website's tab list, which is no stash tab (#630).

case("the website's tab list, alone or with what it shows, named by a test is accepted")
allowed_tree()
source(tests/fixtures/scenes/website-stash-index.json "{}\n")
source(tests/fixtures/scenes/website-stash-index-one-tab.json "{}\n")
source(tests/tst_shop.cpp
    "const auto list = readScene(\"website-stash-index.json\")\nconst auto one = readScene(\"website-stash-index-one-tab.json\")\n")
accepted("The reply files tests name are the 4 scenes, each named by a test (5 files checked).")

case("a reply of the website that is no scene is refused, by its whole name")
allowed_tree()
source(tests/tst_shop.cpp "// As in website-stash-index-0001.json.\n")
refused("website-stash-index-0001.json ${not_a_scene}")

case("another reply of the website, or a list whose name ends in a number, is refused")
allowed_tree()
source(tests/fixtures/scenes/website-stash-items.json "{}\n")
source(tests/fixtures/scenes/website-stash-index-2.json "{}\n")
refused("tests/fixtures/scenes/website-stash-items.json ${scene_name}"
    "tests/fixtures/scenes/website-stash-index-2.json ${scene_name}")

# 3. Every scene is named by a source under tests/.

case("a scene that no source names is refused")
allowed_tree()
source(tests/fixtures/scenes/stash-unread.json "{}\n")
refused("tests/fixtures/scenes/stash-unread.json ${unread}")

# 4. Only the golden suite and the corpus tools name what is made from the
#    sample.

case("a test that names the game-data excerpt of the sample is refused")
allowed_tree()
source(tests/tst_shop.cpp "const QString excerpt = \"fixtures/payloads-repoe\"\n")
refused("tests/tst_shop.cpp: const QString excerpt = \"fixtures/payloads-repoe\"" "${derived}")

case("a test that names the golden files is refused, in a comment too")
allowed_tree()
source(tests/tst_shop.cpp "// See fixtures/payloads-golden.\n")
refused("tests/tst_shop.cpp: // See fixtures/payloads-golden." "${derived}")

cases_done("payloads_boundary")
