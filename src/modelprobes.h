// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz
// Decisions: M3

#pragma once

#include <cstdint>
#include <map>

#include "locationinventory.h"

// Cheap counters the model layer increments and only tests read; production
// code never reads them. Everything here lives on the UI thread, like the code
// that increments it, so plain integers suffice.
//
// Disabled by default: with `enabled` false every site is one predicted branch
// and no state accumulates — no per-location map growth over a process
// lifetime, no retained addresses of deleted models, and no per-comparison
// increments inside timed measurement windows. Tests set `enabled` in their
// init, call reset(), and assert deltas; they must scope per-model assertions
// to models they hold alive, since a freed model's address can be reused within
// an enabled window.
struct ModelProbes
{
    bool enabled = false;

    std::int64_t comparator_calls = 0; // Column::lt / PriceColumn::lt / DateColumn::lt entries
    std::int64_t bucket_sorts = 0;     // Bucket::Sort entries
    // Bucket::Sort entries keyed by the bucket's stable (type, id) display
    // key; the By-Item flat bucket reports KeyFor(ItemLocation{}).
    std::map<LocationInventory::Key, std::int64_t> bucket_sorts_by_location;
    std::int64_t model_resets = 0; // ItemsModel::beginUpdate (beginResetModel)
    std::map<const void *, std::int64_t> model_resets_by_model; // keyed by the ItemsModel
    std::int64_t refilters = 0;          // Search::FilterItems runs past the TabChanged gate
    std::int64_t index_rebuilds = 0;     // whole-collection visible-index rebuilds (FilterItems)
    std::int64_t expansion_captures = 0; // TreeViewController::SaveViewExpansion
    std::int64_t expansion_restores = 0; // TreeViewController::RestoreViewExpansion
    std::int64_t scroll_captures = 0;    // TreeViewController::SaveViewScroll
    std::int64_t scroll_restores = 0;    // TreeViewController::RestoreViewScroll
    std::int64_t reselects = 0;          // TreeViewController::ReselectCurrentItem

    std::int64_t key_builds = 0; // key-vector builds, keyed like bucket sorts
    std::map<LocationInventory::Key, std::int64_t> key_builds_by_location;
    std::int64_t keyed_compares = 0; // tuple comparisons inside a keyed sort

    // Batched reorder/model-update emissions, once per outer buyout batch
    // (MainWindow::OnBuyoutsChanged).
    std::int64_t model_updates = 0;

    // Search::ReconcileFinalSnapshot entries. Tests assert this alongside a
    // zero reset count, to prove that the row reconciliation and not a reset
    // did the final snapshot's work.
    std::int64_t final_reconciliations = 0;

    // MainWindow::ResizeTreeColumns entries: every actual column-resize pass,
    // whichever timer or call fired it.
    std::int64_t column_resizes = 0;

    // The work of relocating rows by item (#272). Items examined to remap the
    // persistent indexes after a sort (ItemsModel::ApplySort), and items
    // examined to find one item's row (Search::index).
    std::int64_t sort_remap_steps = 0;
    std::int64_t index_lookup_steps = 0;

    // Lines of the table of mod lines a sum by name read (ModSum), each row of
    // the Mods filter for itself.
    std::int64_t mod_lines_read = 0;

    // Selected rows examined to carry a selection through a delta (#282): rows
    // read from the selection before it and bucket rows walked to restore it
    // after (TreeViewController).
    std::int64_t selection_restore_steps = 0;

    // A gauge, not a counter: estimated bytes of resident sort keys (D1),
    // adjusted at hydration, entry rebuild, and eviction (ResidentKeyStore).
    // Maintained even with probes disabled: it must balance, or enabling probes
    // while keys are resident would drive it negative at the next eviction. The
    // cost is O(1) per key build, never per comparison, so measurement windows
    // stay unperturbed.
    std::int64_t live_key_bytes = 0;

    static ModelProbes &instance()
    {
        static ModelProbes probes;
        return probes;
    }

    // Clears the counters. `enabled` and the live_key_bytes gauge
    // survive: the gauge tracks live key ownership, so a
    // test's counter reset must not falsify it — zeroing it while keys
    // are resident would drive it negative at the next eviction.
    void reset()
    {
        const bool was_enabled = enabled;
        const std::int64_t live = live_key_bytes;
        *this = ModelProbes();
        enabled = was_enabled;
        live_key_bytes = live;
    }
};
