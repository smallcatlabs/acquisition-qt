// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QItemSelectionModel>
#include <QString>

#include <memory>
#include <optional>
#include <set>

#include "currentrow.h"
#include "locationinventory.h"

// How a search's tree was left, so that it is shown again the same way
// (#297, #298): which tabs were open, which folders the user closed, where
// it was scrolled, and what was current. A Search holds one for the tree's
// controller (TreeViewController), which alone reads and writes it; the
// search itself never reads it.
struct SearchViewState
{
    // The tabs open in the unfiltered By Tab view, by the stable (type, id)
    // display key (M2 R6-3): header text mutates on rename, so a
    // header-keyed save would orphan the expansion state exactly when a
    // delta renames the expanded tab. Kept while a filter is active or By
    // Item is shown (#387).
    std::set<LocationInventory::Key> expanded_keys;

    // Folder expansion (folder-tree D9, R3): folders are expanded unless
    // the user collapsed them. The folders this search's user collapsed,
    // by stable key, maintained from the view's expanded and collapsed
    // signals; a folder in the set stays collapsed across resets and
    // re-insertion.
    std::set<LocationInventory::Key> collapsed_folder_keys;
    bool folderCollapsed(const LocationInventory::Key &key) const
    {
        return collapsed_folder_keys.count(key) > 0;
    }
    void setFolderCollapsed(const LocationInventory::Key &key, bool collapsed)
    {
        if (collapsed) {
            collapsed_folder_keys.insert(key);
        } else {
            collapsed_folder_keys.erase(key);
        }
    }

    // The scroll state captured immediately before the last reset of this
    // search's model (M2 R6-3): a top-row anchor plus the raw scrollbar
    // value as the fallback when the anchored row no longer exists.
    struct ScrollAnchor
    {
        // The top visible row's bucket, and the item's stable id when that
        // row was an item (empty when it was the bucket header itself).
        std::optional<LocationInventory::Key> bucket_key;
        QString item_id;
        int scrollbar_value{0};
    };
    ScrollAnchor scroll_anchor;

    // What is current in the search's tree: while another search is shown,
    // an item or a bucket, never an intent.
    CurrentRow current_row;

    // The search's own selection model (#298, ruled 2026-11-28): its
    // selection and current index, kept while another search is shown, and
    // given to the view when it is shown again. It is a selection model of
    // the search's model, and the search declares this state after its
    // model, so it is destroyed first; the view, if it shows the search
    // then, is left without one until it is given another.
    std::unique_ptr<QItemSelectionModel> selection;
};
