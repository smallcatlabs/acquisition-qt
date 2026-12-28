// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2025 Tom Holz

#pragma once

#include <QByteArray>

#include <vector>

namespace poe {
    struct Character;
    struct StashTab;
} // namespace poe

// Writers and readers are broken up to avoid an issue on Windows where
// too many templated functions in one file causes a build error and would
// require using /bigobj.

namespace json {

    // Format of the JSON blob the datastore stores in stashes.json_data /
    // characters.json_data.
    //
    //   1  pre-3.29
    //   2  3.29: implicitMods/explicitMods became arrays of poe::ItemMod;
    //            craftedMods/fracturedMods/mutatedMods/desecratedMods removed
    //
    // Since the F62 fix, json_data holds the RAW WIRE BYTES of the reply's
    // stash/character sub-object, so from then on this constant labels GGG's
    // wire format — which is what makes a future blob upgrader possible when
    // the wire format changes (a mechanical transform instead of emptying
    // the cache). Version-2 rows written before the fix are lossy
    // re-serializations of the same shape; the tolerant reader parses both
    // alike, so they share the label.
    //
    // Bump this whenever an old blob would still parse but no longer mean
    // what the poe:: types expect, or when a change makes most old blobs
    // unreadable (3.29). A bump strands every cached tab and character until
    // each is refreshed, and until then an automatic shop update after a
    // refresh of the checked tabs posts without the items of the others.
    //
    // A change that makes a few blobs unreadable needs no bump: a blob that
    // does not parse is treated as never fetched, with a warning that names
    // the tab or character. So it was left at 2 when veiledMods became an
    // array of poe::ItemMod (December 18, 2026); the reader has since been
    // made to take both shapes (#969). Nor does a new field GGG
    // adds need one: old blobs simply lack it (and with raw storage, new
    // rows keep it even before it is modeled).
    //
    // Rows carry the version they were written with, and readers compare it
    // for EQUALITY, never `<`. A blob written by a newer Acquisition must be
    // refetched rather than misparsed when a user downgrades, so "newer than
    // I understand" has to fail the same way "older" does.
    constexpr int PAYLOAD_VERSION = 2;

    // For test fixtures only, which serialize a typed value where a real
    // reply's bytes would flow. The production cache must be faithful, so the
    // datastore stores the received wire bytes (F62), never a re-serialization.

    QByteArray writeCharacter(const poe::Character &character);

    QByteArray writeStash(const poe::StashTab &stash);

} // namespace json
