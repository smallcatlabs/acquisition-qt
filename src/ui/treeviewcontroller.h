// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QObject>

#include <vector>

class QModelIndex;
class QTreeView;

class Search;

// How the item tree keeps its place (#298): expansion, scroll, what is
// current and the selection, across a search's deltas, resets and switches.
// It works on one QTreeView and the Search it shows, and keeps each
// search's place in that search's SearchViewState.
class TreeViewController : public QObject
{
    Q_OBJECT
public:
    explicit TreeViewController(QTreeView &view, QObject *parent = nullptr);

    // The search the view shows, or is about to show.
    void setSearch(Search *search) { m_search = search; }

    // The view-side tail for buckets a delta or the snapshot inserted:
    // folders by the user-collapsed set, tabs by the default-expanded rule.
    void ExpandInsertedBuckets(const std::vector<int> &bucket_rows);
    // Every bucket header, and never an item row (folder-tree D9).
    void ExpandAll();
    void CollapseAll();

    void SaveViewExpansion(Search &search);
    void RestoreViewExpansion(Search &search);
    // R6-3 scroll preservation: a top-row anchor (bucket stable key +
    // item stable id) with the raw scrollbar value as the fallback when
    // the anchored row no longer exists after the reset. Restoring returns
    // whether the anchor was found.
    void SaveViewScroll(Search &search);
    bool RestoreViewScroll(Search &search);

private:
    // The view's expanded/collapsed signals (folder-tree D9): the
    // materialization hooks for bucket headers, and the user-collapsed
    // folder set of the current search.
    void OnTreeExpansionChanged(const QModelIndex &index, bool expanded);
    // Whether the view shows the search's model: false only in the middle
    // of a search switch (F41).
    bool ViewShowsSearch() const;

    QTreeView &m_view;
    Search *m_search{nullptr};
};
