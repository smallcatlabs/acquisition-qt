# Path of Exile 2 game data for the scenes

An excerpt of the RePoE files the application downloads from
`https://repoe-fork.github.io/poe2`, laid out like the `repoe/poe2` directory
of a data directory. `tst_golden` loads it before it builds the items of the
`poe2-character-*.json` files of `../scenes` (#644). `version.txt` is the game
version the files were cut from.

Written by `corpus_gamedata` (`tests/corpus_gamedata.cpp`); do not edit by
hand. What it keeps of each file, and when the excerpt is not enough, is in
`../payloads-repoe/README.md`. Path of Exile 2 has one stat translation file,
`stat_translations/stat_descriptions.min.json`.

To cut it again, after a new scene or a new game version, give the tool the
realm:

```sh
./build/dev/tests/corpus_gamedata <repoe-dir> tests/fixtures/scenes tests/fixtures/poe2-repoe poe2
ACQ_UPDATE_GOLDEN=1 QT_QPA_PLATFORM=offscreen ./build/dev/tests/acq_tests tst_golden
```

The version alone does not name the files: upstream has published one version
twice with different contents (#644). This excerpt was cut on 2026-12-22 from
the second export of 1.0.0.5.3, the one with its stat translations filled.
