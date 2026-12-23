# Real API replies

Each file is the `stash` or `character` object of one reply the API sent,
with items removed from its lists and the character's name replaced. A file
cut from an export made since December 14, 2026 also has a stand-in for its
tab's name (`Tab <n>`) and for each note that holds no `~` (`note <n>`), as
`tests/export_replies.py` writes them (#560). The files that were here
before keep the tab names they have.
`tst_payloads` reads every file strictly, and `tst_golden` pins what every
item becomes (`../payloads-golden`).

No test names a file here: a test that asserts on a reply reads a scene
(`../scenes/README.md`). So a file can be added, refreshed or retired without
touching any test, and only the golden files change with it.

## What this is not

It is not complete, and nothing checks that it is. The files were cut from
one account's stores at game version 3.30.0 (#246, #553). One account holds
a small part of what the game sends; an older account holds items that can
no longer be obtained; a new league brings its own. What the application
does with everything a store holds is found by reading all of it (#560),
not by this directory.

## A file is added, refreshed or retired; the whole is never written again

- **Added**, when real data shows something the application gets wrong or
  that no file here shows. Export the store (`tests/export_replies.py`),
  and cut the reply (`tests/cut_replies.py`) into a file here under the
  next free number of its name: the script removes from its lists the items
  that do not show it, which are the ones not named, and can do nothing
  else. An item is removed, never moved into another reply and never
  edited. A character's jewels all stay: its `passives.jewel_data` describes
  each of them. The file comes in the pull request that fixes the defect or
  pins the behaviour.
- **Refreshed**, when the game sends the same item differently: the item
  from a fresh export takes the old one's place, whole.
  `tests/stale_examples.py` lists the items that differ, with the day each
  was fetched, and writes the ones named if they are newer than the day given.
- **Retired**, when the application stops reading the shape a file has. A
  user store keeps replies as they were sent, so a reply of an earlier game
  version is still something the application reads; a file is not retired
  only because the game no longer sends it.

After any of the three, cut the game-data excerpt again and rewrite the
golden files (`BUILD.md`, "Real replies"), and review the difference.
