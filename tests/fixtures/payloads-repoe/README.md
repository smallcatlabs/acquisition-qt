# Game data for the payload corpus

An excerpt of the RePoE files the application downloads from
`https://repoe-fork.github.io`, laid out like the `repoe` directory of a data
directory. `tst_golden` loads it before it builds the items of `../payloads`.
`version.txt` is the game version the files were cut from.

Written by `corpus_gamedata` (`tests/corpus_gamedata.cpp`); do not edit by
hand. Entries are copied byte for byte.

- `item_classes.min.json`: the whole file.
- `base_items.min.json`: the entries named like the base type of an item in
  the corpus, and the support gems named in a mod name of an item's mod
  table (#419).
- `stat_translations.min.json`, `stat_translations/necropolis.min.json`: the
  entries that give a mod name in an item's mod table, and the entries whose
  text is the text of a mod line in the corpus once numbers and signs are
  left out of both and the game's `[id|text]` markup is read as its text.
- `mods.min.json`: the prefixes and suffixes that are asked for the affix
  side of a line in the corpus whose side an item asks for, which is an
  explicit line the game flags fractured, crafted or rare-only (#551). A mod
  is kept when, loaded alone beside the domains the whole game data's base
  items have, it gives one of those lines a side: then it is one of the
  affixes the application asks for that item, and the excerpt holds every
  one of them, so a line whose affixes disagree has no side here either. A
  mod shows the lines of its own `text`, numbers aside, and is asked on the
  items of its domain, or on every item when no base item has its domain,
  so a common line keeps many: every craft, fossil mod and unveiled mod
  that shows it.
  Kept the same way are the mods that say where an enchantment line of the
  corpus comes from (#837): the Labyrinth's enchantments and the
  Horticrafting Bench's flask enchantments whose own text shows the line,
  which give an item its legacy kind.
  Kept the same way are the prefixes and suffixes an explicit line of a magic
  or rare item in a permanent league is held against (#845): every one whose
  own text shows the line, or shows its stat the other way round ("reduced"
  for "increased"), on an item of that domain. The rule of old modifier
  values is wrong where one is missing, so a line has all of them or the
  excerpt gives another result than the whole.

After cutting, the tool builds the corpus's items with the whole game data
and with the excerpt and compares every line `tests/corpusdump.h` writes,
and the side every such line gets. The excerpt was kept only because they
were the same. The golden files show a line's side only for an item Path of
Building takes, in the header above the line; a map's rare-only line is
compared by the tool alone.

## One class for a name

The game data gives some base item names entries of several item classes.
The application lets an item's frame choose among them (#562) and then takes
the entry whose key comes last (#390), whatever else is loaded, so the
excerpt holds every entry of such a name and resolves it as the whole game
data does. Which names those are depends on the sample; the tests of the
rule have entries of their own (`../repoe/base_items_several_classes.json`
and `../repoe/base_items.json`).

## When the excerpt is not enough

A change to how a mod line is matched can make a line reach a translation
that is not in the excerpt, if it matches more loosely than "the same text,
numbers and signs aside". The excerpt cannot show that. Nor can it show a
change to which affixes can be on an item that lets a line ask a mod it did
not ask before: the excerpt holds only the mods asked now. With the whole game
data at hand (the `repoe` directory of any data directory the application
has started in):

```sh
ACQ_GOLDEN_GAMEDATA=<repoe-dir> QT_QPA_PLATFORM=offscreen ./build/dev/tests/acq_tests tst_golden
```

## Cutting again

After new payloads, a new game version, or a change that should use more of
the game data:

```sh
./build/dev/tests/corpus_gamedata <repoe-dir> tests/fixtures/payloads tests/fixtures/payloads-repoe
ACQ_UPDATE_GOLDEN=1 QT_QPA_PLATFORM=offscreen ./build/dev/tests/acq_tests tst_golden
```

The first command also prints the census for the whole game data, and how
many of the lines that ask for an affix side got one; it exits with 1, and
says where, if the excerpt gives a different result.
