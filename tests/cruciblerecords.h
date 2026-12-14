// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

// Five items with allocated nodes of a crucible tree, each the JSON of the
// item as the stash API sent it (#666). The maintainer copied each of them
// in the game, and the issue has the copies beside the records. A suite
// builds one with makeTestItem (testfixtures.h); cruciblerecords.cpp says
// what each record shows.

// A normal Spiny Maul: ten nodes, the first allocated.
extern const char *const kCrucibleMaul;
// Obliteration, a unique wand: two nodes allocated, of two lines each, and an
// implicit mod of the same name as one of those lines.
extern const char *const kCrucibleWand;
// The Geomantic Gyre, a unique staff: one node allocated, which gives a
// support gem.
extern const char *const kCrucibleStaff;
// Hypnotic Siege, a rare bow: four nodes allocated, the last of them one
// that gives a support gem.
extern const char *const kCrucibleBow;
// Damnation Etcher, a rare axe with the Redeemer's influence: three nodes
// allocated.
extern const char *const kCrucibleAxe;
