# Items

One item in each file, as the stash API sends one: the cases of "this item
becomes this". `tst_golden` reads every `*.json` here as the one item of a
tab of its own, with the game data of `../repoe`, writes out what the item
becomes (`tests/corpusdump.h`: its fields, mod table, tooltip, Path of
Building text, and what every search filter reads from it) and compares that
with the file of the same name in `../items-golden`. It asks the rules of
`tests/corpusrules.h` of it too.

A fix for what the application makes of an item adds its item here, not a
test function:

1. Write the item to a file named for what it shows, in lower case letters
   and hyphens. Not `stash-...` or `character-...`: those are replies
   (`../scenes/README.md`). A real item is copied from a reply, character
   and account names replaced as the sample has them; an item nobody has
   seen is made up from the shapes the game sends (`AGENTS.md`, "Fixtures use
   what the game actually sends") and has an id that says so.
2. If it needs an entry of the game data that `../repoe` lacks, add the entry
   as that directory's `README.md` says.
3. `QT_QPA_PLATFORM=offscreen ACQ_UPDATE_GOLDEN=1 ./build/dev/tests/acq_tests tst_golden`
   writes the golden file. Read it: it is the expectation, and nothing but
   the rules checks that it is right.
4. Add a row below.

Nothing is compiled and no CMake file changes. The golden file's lines that
the fix changes, in the pull request, are the proof that the fix does
something; before the fix the same command shows them wrong.

An item that needs its reply around it (a character's equipment, a tab's
name, a parent tab) is a scene.

| Item | What it is | What its golden file shows |
|---|---|---|
| `a-belt-with-a-veiled-suffix.json` | a real belt, `Wrath Bind` (a Studded Belt), as the stash API sent it | the copied text in the game's own format: a header above each mod, and the veiled suffix under the game's name for it, `{ Suffix Modifier "of the Veil" }` (#548) |
| `a-bow-with-two-veiled-mods.json` | a real bow, `Storm Thunder` (a Spine Bow), as the stash API sent it | the properties as a section of their own that begins with the kind of weapon; the sockets line, which the game ends with a space; a veiled prefix and a veiled suffix (#548) |
| `a-wand-whose-craft-is-fractured.json` | made up: a Convoking Wand whose bench craft, the trigger, is flagged crafted and fractured both, as the bow of #668 was sent | the line is filed as a fractured one, under `{ Fractured Master Crafted Suffix Modifier }`; the item is crafted and fractured both (#668, #680) |
