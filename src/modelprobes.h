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

    std::int64_t bucket_sorts = 0; // Bucket::sort entries
    // Bucket::sort entries keyed by the bucket's stable (type, id) display
    // key; the By-Item flat bucket reports keyFor(ItemLocation{}).
    std::map<LocationInventory::Key, std::int64_t> bucket_sorts_by_location;
    std::int64_t model_resets = 0; // ItemsModel::beginUpdate (beginResetModel)
    std::map<const void *, std::int64_t> model_resets_by_model; // keyed by the ItemsModel
    std::int64_t refilters = 0;          // Search::filterItems runs past the TabChanged gate
    std::int64_t expansion_captures = 0; // TreeViewController::saveViewExpansion
    std::int64_t expansion_restores = 0; // TreeViewController::restoreViewExpansion
    std::int64_t scroll_captures = 0;    // TreeViewController::saveViewScroll
    std::int64_t scroll_restores = 0;    // TreeViewController::restoreViewScroll
    std::int64_t reselects = 0;          // TreeViewController::reselectCurrentItem

    // Batched reorder/model-update emissions, once per outer buyout batch
    // (MainWindow::onBuyoutsChanged).
    std::int64_t model_updates = 0;

    // Search::reconcileFinalSnapshot entries. Tests assert this alongside a
    // zero reset count, to prove that the row reconciliation and not a reset
    // did the final snapshot's work.
    std::int64_t final_reconciliations = 0;

    // MainWindow::resizeTreeColumns entries: every actual column-resize pass,
    // whichever timer or call fired it.
    std::int64_t column_resizes = 0;

    // The work of relocating rows by item (#272). Items examined to remap the
    // persistent indexes after a sort (ItemsModel::applySort), and items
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

    static ModelProbes &instance()
    {
        static ModelProbes probes;
        return probes;
    }

    // Clears the counters; `enabled` stays as it is.
    void reset()
    {
        const bool was_enabled = enabled;
        *this = ModelProbes();
        enabled = was_enabled;
    }
};
