# Legacy reference data

The inputs and the output of `tools/legacy_dataset/build_legacy_dataset.py`
(#840). `tools/legacy_dataset/README.md` says what each file is, how the
dataset is refreshed for a release, and what its format means.

- `pathofbuilding/` is copied from Path of Building Community
  (<https://github.com/PathOfBuildingCommunity/PathOfBuilding>) at the commit
  in `pathofbuilding/REVISION`, under the MIT licence in
  `pathofbuilding/LICENSE.md`. Do not edit it: the script replaces it whole.
- `curated.json` is written by hand, from Grinding Gear Games' patch notes:
  the item types and uniques that can no longer be obtained, and the uniques
  that were renamed (#841), and the lines of uniques whose change reached
  the copies there were (#842).
- `legacy_reference.json` is written by the script. Do not edit it: the
  `legacy_dataset` test compares it with what the script writes.

The rest of this repository is under the GPL (`LICENSE`); the files copied
from Path of Building keep their own licence.
