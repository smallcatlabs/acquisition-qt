# Game data for the Path of Exile 1 scenes

An excerpt of the RePoE files the application downloads from
`https://repoe-fork.github.io`, laid out like the `repoe` directory of a data
directory. `tst_golden` loads it before it builds the items of the
`stash-*.json` and `character-*.json` files of `../scenes`, and the single
items of `../items`. `version.txt` is
the game version the files were cut from: 3.30.0.9.2, as served on
2026-12-26.

Written by `corpus_gamedata` (`tests/corpus_gamedata.cpp`); do not edit by
hand. What it keeps of each file, and when the excerpt is not enough, is in
`../payloads-repoe/README.md`.

The scenes have an excerpt of their own because neither of the other two
covers them: read with the sample's (`../payloads-repoe`), 63 of the 147
items they held when it was first cut had no category, and read with the
entries cut by hand for single tests (`../repoe`), most had none. With this one every item has a category,
as with the whole game data.

The items were read with `../repoe` before (#1016). Entries cut by hand said
of some lines what the application does not say of them with the whole game
data.

To cut it again, after a scene or an item is added or replaced:

```sh
./build/dev/tests/corpus_gamedata <repoe-dir> tests/fixtures/scenes tests/fixtures/scenes-repoe pc tests/fixtures/items
ACQ_UPDATE_GOLDEN=1 QT_QPA_PLATFORM=offscreen ./build/dev/tests/acq_tests tst_golden
```
