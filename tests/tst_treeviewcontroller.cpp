// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz
// Decisions: M2

#include <QTest>

#include <QCoreApplication>

#include <QContextMenuEvent>
#include <QFocusEvent>
#include <QItemSelectionModel>
#include <QPointer>
#include <QScopeGuard>
#include <QScrollBar>
#include <QSignalSpy>
#include <QTreeView>

#include <algorithm>
#include <initializer_list>
#include <memory>
#include <variant>
#include <vector>

#include "currentrow.h"
#include "filters/filterspec.h"
#include "items_model.h"
#include "locationinventory.h"
#include "modelprobes.h"
#include "search.h"
#include "testfixtures.h"
#include "testsuite.h"
#include "ui/treeviewcontroller.h"
#include "viewtranscript.h"

// How the item tree keeps its place (#298), below the window: a bare
// QTreeView over a Search, driven through TreeViewController, with the real
// stash replies of tests/fixtures/scenes. The window tests
// (tst_mainwindow, tst_foldertree) remain the integration tests; these give
// the tree's rules a home of their own.
class TreeViewControllerTest : public QObject
{
    Q_OBJECT

private slots:
    // What is current after each kind of change, and what the controller
    // tells its owner: how the row is to be drawn, and how often the
    // selection is the user's to act on.
    void currentRowTransitions_data();
    void currentRowTransitions();
    // M3 D3: the current item that leaves mid-refresh is remembered by id
    // and made current again where a later delta of the same refresh shows
    // it.
    void intentFollowsTheItemWithinARefresh();
    // M3 D3: every end of a refresh forgets the intent, so a later refresh
    // does not bring its item back.
    void intentClosesWhenTheRefreshEnds_data();
    void intentClosesWhenTheRefreshEnds();
    // #529: the intent belongs to a refresh. An item whose row leaves while
    // none runs is not remembered, so the next refresh does not make it
    // current again.
    void itemThatLeavesOutsideARefreshIsNotRemembered_data();
    void itemThatLeavesOutsideARefreshIsNotRemembered();
    // Within a refresh a refilter keeps the intent, as a delta does.
    void refilterWithinARefreshKeepsTheIntent();
    // M3 D6: where a reset leaves the scroll position, by the reset's
    // LostScrollAnchor policy.
    void resetKeepsTheScrollPosition_data();
    void resetKeepsTheScrollPosition();
    // Folder-tree D9 and #387: open tabs and closed folders survive a
    // reset, and a filter's default expansion does not overwrite them.
    void expansionSurvivesAReset();
    // #298 (ruled 2026-11-28): each search keeps its own selection model.
    // Switching away and back restores the selection and the current row
    // as they were left; a search that refiltered while away selects again
    // the rows still shown in their tab, and its current row follows its
    // item.
    void switchKeepsTheSelection_data();
    void switchKeepsTheSelection();
    // During a refresh two tabs can briefly hold the same item (moved, its
    // old tab not refreshed yet). A search shown again after refiltering
    // keeps its current row in the current item's own tab, and one row
    // selected stays one row.
    void currentRowStaysInItsTabWhenItsIdIsShownTwice();
    // Selected tab and folder headers are selected again after a search
    // that refiltered while away is shown, as after the final snapshot.
    void selectedHeadersSurvive_data();
    void selectedHeadersSurvive();
    // A current row under a collapsed tab or folder comes back where it is,
    // nothing expanded (folder-tree D9), and the controller and the view
    // agree on it.
    void currentRowUnderACollapsedAncestorIsRestoredInPlace_data();
    void currentRowUnderACollapsedAncestorIsRestoredInPlace();
    // A search's selection model lives as long as the search, shown or not.
    void selectionModelLivesWithItsSearch_data();
    void selectionModelLivesWithItsSearch();
    // A search in the background drives nothing: a change to its selection
    // draws nothing and shows the price editor nothing.
    void backgroundSearchSignalsNothing();
    // With no search shown (before the first, or after the shown one was
    // deleted), every command the window can give does nothing.
    void aSearchThatIsLeftDropsItsMatcher();
    void commandsWithNoSearchShownDoNothing_data();
    void commandsWithNoSearchShownDoNothing();
    // #639: while a mouse press is open on the rows, what a price change
    // asks of them waits, and is done once when the press has ended, however
    // it ends.
    void pressHoldsWhatAPriceChangeAsks_data();
    void pressHoldsWhatAPriceChangeAsks();
    // With two buttons down, the press lasts until the second is up.
    void pressLastsUntilTheLastButtonIsUp();
    // A press right after another: the first is finished before the second
    // opens, and its queued end does not end the second.
    void nextPressFinishesTheOneBefore();
    // A refresh is not held by a press, and ends none.
    void refreshIsAppliedWhileAPressIsOpen();
    // The sort that waited is of the buckets still to sort, in their scope.
    void sortThatWaitedIsDoneInTheScopeItHas_data();
    void sortThatWaitedIsDoneInTheScopeItHas();
    // The window destroys the view before the controller.
    void viewDestroyedFirstIsAskedNothing();
};

namespace {

    QString describe(const CurrentRow &row)
    {
        if (const auto *item = std::get_if<CurrentItem>(&row)) {
            return "item " + item->item->PrettyName();
        }
        if (const auto *bucket = std::get_if<CurrentBucket>(&row)) {
            return "bucket " + bucket->location.GetHeader();
        }
        if (const auto *lapsed = std::get_if<LapsedItem>(&row)) {
            return "lapsed " + lapsed->id;
        }
        return "nothing";
    }

    QString drawName(CurrentRowDraw draw)
    {
        switch (draw) {
        case CurrentRowDraw::WhenSettled:
            return "later";
        case CurrentRowDraw::Now:
            return "now";
        case CurrentRowDraw::LocationLine:
            return "location";
        }
        return "?";
    }

    qsizetype nameFilterIndex(const FilterCatalog &catalog)
    {
        for (qsizetype index = 0; index < catalog.size(); ++index) {
            const auto &spec = catalog[index];
            if ((spec.caption == "Name") && std::holds_alternative<TextPayload>(spec.payload)) {
                return index;
            }
        }
        return -1;
    }

    // Four real tabs: a folder holding one tab of eleven items, and two
    // tabs of three items in no folder.
    //   "~price 3333 chaos", the folder (its reply given the id the tab in
    //       it names: the fixtures hold no folder together with its tab)
    //     "Special Gear (Remove-only)": eleven items
    //   "~price 2 chaos" (alpha): Grim Arbiter Searching Eye Jewel, and two
    //   "~price 20 chaos" (beta): three
    // The view is shown and small, so it lays rows out and scrolls.
    struct Scene
    {
        Scene()
        {
            tabs = {folder.location, inside.location, alpha.location, beta.location};
            buyouts.manager->SetStashTabLocations(tabs);
            inventory.ResetTo(tabs);
            for (const SceneTab *tab : {&inside, &alpha, &beta}) {
                published.insert(published.end(), tab->items.begin(), tab->items.end());
            }
            search = std::make_unique<Search>(*buyouts.manager, "Search", catalog, &inventory);
            other = std::make_unique<Search>(*buyouts.manager, "Other", catalog, &inventory);
            // Filtered once, as the window filters a search it makes.
            other->FilterItems(published);
            QObject::connect(&tree,
                             &TreeViewController::currentRowChanged,
                             &tree,
                             [this](const CurrentRow &row, CurrentRowDraw draw) {
                                 drawn << drawName(draw) + ": " + describe(row);
                             });
            QObject::connect(&tree, &TreeViewController::selectionSettled, &tree, [this] {
                ++settled;
            });
            view.resize(400, 160);
            view.show();
            if (!QTest::qWaitForWindowExposed(&view)) {
                qFatal("Scene: the view was not shown");
            }
            show(*search);
            // The user opens alpha and beta; the folder is open already.
            view.expand(header(alpha));
            view.expand(header(beta));
            drawn.clear();
            settled = 0;
        }

        // As the window shows a search: it is filtered and its model reset.
        void show(Search &shown)
        {
            tree.ShowSearch(shown, [this] { refilter(); });
        }
        // As the window leaves the shown search for `next`, which refilters
        // only if it changed while away (Search::FilterItems).
        void switchTo(Search &next)
        {
            tree.LeaveSearch();
            next.SetRefreshReason(Search::RefreshReason::TabChanged);
            show(next);
        }
        // As the window refilters: the search is filtered and shown.
        void refilter()
        {
            tree.ResetModel(TreeViewController::LostScrollAnchor::RestoreRawScrollValue, [this] {
                tree.search()->FilterItems(published);
                tree.ShowModel();
            });
        }
        void filterByName(const QString &text)
        {
            search->setFilterState(nameFilterIndex(catalog), TextState{text});
            refilter();
        }
        // As the window switches the view mode, with the given policy.
        void switchMode(Search::ViewMode mode,
                        TreeViewController::LostScrollAnchor anchor
                        = TreeViewController::LostScrollAnchor::BringCurrentRowIntoView)
        {
            tree.ResetModel(anchor, [this, mode] { search->SetViewMode(mode); });
        }
        // As the items manager hands the window a delta: its location
        // feeds the inventory first (D6).
        Search::DeltaApplication delta(const ItemLocation &location, const Items &items)
        {
            inventory.Ingest(location);
            return tree.ApplyTabDelta(location, items, [](bool) {});
        }
        // A tab's items as a refresh delivers them again: new objects, from
        // the same reply, filed under `location`.
        static Items refetched(const SceneTab &tab, const ItemLocation &location)
        {
            Items items;
            for (const poe::Item &wire : tab.wire) {
                items.push_back(std::make_shared<Item>(emptyGameData(), wire, location));
            }
            return items;
        }
        // Alpha's items, refetched, without the first (the jewel).
        Items alphaWithoutJewel() const
        {
            Items items = refetched(alpha, alpha.location);
            items.erase(items.begin());
            return items;
        }
        // Beta's items, refetched, with the jewel moved in from alpha.
        Items betaWithJewel() const
        {
            Items items = refetched(beta, beta.location);
            items.push_back(
                std::make_shared<Item>(emptyGameData(), alpha.wire.front(), beta.location));
            return items;
        }

        QModelIndex header(const ItemLocation &location) const
        {
            const int row = search->rowForKey(LocationInventory::KeyFor(location));
            return (row < 0) ? QModelIndex() : search->model().BucketIndex(row);
        }
        QModelIndex header(const SceneTab &tab) const { return header(tab.location); }
        // The row of the item with this id, wherever it is shown.
        QModelIndex row(const QString &id) const
        {
            return search->index(search->visibleItemById(id));
        }
        void select(const QModelIndex &index)
        {
            view.selectionModel()->setCurrentIndex(index,
                                                   QItemSelectionModel::ClearAndSelect
                                                       | QItemSelectionModel::Rows);
        }
        QString current() const { return describe(tree.currentRow()); }
        QString viewCurrent() const
        {
            return view.selectionModel()->currentIndex().data().toString();
        }
        bool onScreen(const QModelIndex &index) const
        {
            const QRect rect = view.visualRect(index);
            return rect.isValid() && (rect.top() >= 0)
                   && (rect.bottom() < view.viewport()->height());
        }
        QString topRow() const { return view.indexAt(QPoint(0, 0)).data().toString(); }

        const SceneTab folder = readSceneTab("stash-folder.json", emptyGameData(), "44d6d31502");
        const SceneTab inside = readSceneTab("stash-in-folder.json", emptyGameData());
        const SceneTab alpha = readSceneTab("stash-priced-by-name.json", emptyGameData());
        const SceneTab beta = readSceneTab("stash-priced-by-name-public.json", emptyGameData());
        std::vector<ItemLocation> tabs;
        Items published;
        BuyoutManagerFixture buyouts;
        LocationInventory inventory;
        const FilterCatalog catalog = BuildFilterCatalog(*buyouts.manager, emptyGameData());
        std::unique_ptr<Search> search;
        std::unique_ptr<Search> other;
        QTreeView view;
        TreeViewController tree{view};
        QStringList drawn;
        int settled = 0;
    };

} // namespace

// Each row is one kind of change from a starting state (the jewel current,
// unless the row says otherwise). `drawn` is every current row the
// controller told its owner to draw, in order, and how: "later" once the
// selection settles, "now", or only the "location" line. `settled` is how
// often it said the selection is the user's to act on (the price editor is
// shown it each time). In the expected text, {x} is the jewel's name, {id}
// its id, and {alpha}, {beta} and {renamed} the tabs' headers.
void TreeViewControllerTest::currentRowTransitions_data()
{
    QTest::addColumn<QString>("transition");
    QTest::addColumn<QStringList>("drawn");
    QTest::addColumn<QString>("current");
    QTest::addColumn<int>("settled");
    // A click is a selection change and then a current-row change.
    QTest::newRow("an item clicked")
        << "itemClicked" << QStringList{"later: item {x}"} << "item {x}" << 2;
    QTest::newRow("a header clicked")
        << "headerClicked" << QStringList{"later: bucket {alpha}"} << "bucket {alpha}" << 2;
    // Rows that move are not the user's; the settled selection is shown once.
    QTest::newRow("the item leaves mid-refresh")
        << "itemLeaves" << QStringList{"later: lapsed {id}"} << "lapsed {id}" << 1;
    QTest::newRow("it comes back in another tab")
        << "itemReturns" << QStringList{"later: item {x}"} << "item {x}" << 1;
    QTest::newRow("the refresh ends without it")
        << "intentCloses" << QStringList{} << "nothing" << 1;
    QTest::newRow("its tab's refresh replaces it")
        << "itemReplaced" << QStringList{"later: lapsed {id}", "later: item {x}"} << "item {x}"
        << 1;
    QTest::newRow("the current header's tab is renamed")
        << "headerRenamed" << QStringList{"later: bucket {renamed}"} << "bucket {renamed}" << 1;
    // A reset makes the row current again through the view, as a click
    // would, and the pass after it draws its location line again; the
    // selection is shown once, when it has settled.
    QTest::newRow("a refilter keeps the item")
        << "filterKeepsItem" << QStringList{"later: item {x}", "location: item {x}"} << "item {x}"
        << 1;
    // Outside a refresh the item is not remembered (#529).
    QTest::newRow("a refilter hides the item")
        << "filterHidesItem" << QStringList{"later: nothing"} << "nothing" << 1;
    QTest::newRow("a refilter hides the header")
        << "filterHidesHeader" << QStringList{"later: nothing"} << "nothing" << 1;
    QTest::newRow("a mode switch keeps the item")
        << "modeKeepsItem" << QStringList{"later: item {x}", "location: item {x}"} << "item {x}"
        << 1;
    QTest::newRow("a mode switch drops the header")
        << "modeDropsHeader" << QStringList{"later: nothing"} << "nothing" << 1;
    // A search switch draws what is current at once, at its end.
    QTest::newRow("another search")
        << "otherSearch" << QStringList{"now: nothing"} << "nothing" << 1;
    // Back to the search: its own selection model still holds the row, so
    // the view is not made current again (#298); the selection is shown
    // once, at the end.
    QTest::newRow("back to the search")
        << "searchBack" << QStringList{"location: item {x}", "now: item {x}"} << "item {x}" << 1;
}

void TreeViewControllerTest::currentRowTransitions()
{
    QFETCH(QString, transition);
    QFETCH(QStringList, drawn);
    QFETCH(QString, current);
    QFETCH(int, settled);
    Scene s;
    ScreenshotOnFailure screenshot{s.view};
    const std::shared_ptr<Item> jewel = s.alpha.items.front();
    const ItemLocation renamed
        = readSceneTab("stash-priced-by-name.json", emptyGameData(), {}, "Renamed").location;

    // The starting state.
    if (transition == "headerRenamed" || transition == "modeDropsHeader") {
        s.select(s.header(s.alpha));
    } else if (transition == "filterHidesHeader") {
        s.select(s.header(s.beta));
    } else if (transition != "itemClicked") {
        s.select(s.row(jewel->id()));
        QCOMPARE(s.current(), "item " + jewel->PrettyName());
    }
    if (transition == "itemReturns" || transition == "intentCloses") {
        s.delta(s.alpha.location, s.alphaWithoutJewel());
        QCOMPARE(s.current(), "lapsed " + jewel->id());
    } else if (transition == "searchBack") {
        s.switchTo(*s.other);
    }
    s.drawn.clear();
    s.settled = 0;

    if (transition == "itemClicked") {
        s.select(s.row(jewel->id()));
    } else if (transition == "headerClicked") {
        s.select(s.header(s.alpha));
    } else if (transition == "itemLeaves") {
        s.delta(s.alpha.location, s.alphaWithoutJewel());
    } else if (transition == "itemReturns") {
        s.delta(s.beta.location, s.betaWithJewel());
    } else if (transition == "intentCloses") {
        // As the terminal event, then a later refresh showing it again.
        s.tree.EndRefresh();
        s.delta(s.beta.location, s.betaWithJewel());
    } else if (transition == "itemReplaced") {
        s.delta(s.alpha.location, Scene::refetched(s.alpha, s.alpha.location));
    } else if (transition == "headerRenamed") {
        s.delta(renamed, Scene::refetched(s.alpha, renamed));
    } else if (transition == "filterKeepsItem") {
        s.filterByName("Grim");
    } else if (transition == "filterHidesItem") {
        s.filterByName("Buckle");
    } else if (transition == "filterHidesHeader") {
        s.filterByName("Grim Arbiter");
    } else if (transition == "modeKeepsItem" || transition == "modeDropsHeader") {
        s.switchMode(Search::ViewMode::ByItem);
    } else if (transition == "otherSearch") {
        s.switchTo(*s.other);
    } else if (transition == "searchBack") {
        s.switchTo(*s.search);
    } else {
        QFAIL(qPrintable("unknown transition " + transition));
    }

    const auto expand = [&](QString text) {
        text.replace("{x}", jewel->PrettyName());
        text.replace("{id}", jewel->id());
        text.replace("{alpha}", s.alpha.location.GetHeader());
        text.replace("{beta}", s.beta.location.GetHeader());
        text.replace("{renamed}", renamed.GetHeader());
        return text;
    };
    for (QString &line : drawn) {
        line = expand(line);
    }
    QCOMPARE(s.drawn, drawn);
    QCOMPARE(s.current(), expand(current));
    QCOMPARE(s.settled, settled);
}

void TreeViewControllerTest::intentFollowsTheItemWithinARefresh()
{
    Scene s;
    ScreenshotOnFailure screenshot{s.view};
    const std::shared_ptr<Item> jewel = s.alpha.items.front();
    s.select(s.row(jewel->id()));
    QVERIFY(!s.tree.refreshOpen());

    // The jewel leaves alpha: the view has no current row, the jewel is
    // remembered, and the refresh holds the intent's window open.
    s.delta(s.alpha.location, s.alphaWithoutJewel());
    QVERIFY(s.tree.refreshOpen());
    QCOMPARE(s.current(), "lapsed " + jewel->id());
    QVERIFY(!s.view.selectionModel()->currentIndex().isValid());

    // A delta that does not show it changes nothing.
    s.delta(s.inside.location, Scene::refetched(s.inside, s.inside.location));
    QCOMPARE(s.current(), "lapsed " + jewel->id());

    // Beta's delta shows it: it is current and selected there again.
    s.delta(s.beta.location, s.betaWithJewel());
    QCOMPARE(s.current(), "item " + jewel->PrettyName());
    const QModelIndex now = s.view.selectionModel()->currentIndex();
    QCOMPARE(now.data().toString(), jewel->PrettyName());
    QCOMPARE(now.parent(), s.header(s.beta));
    QVERIFY(s.view.selectionModel()->isSelected(now));

    // The final snapshot and the terminal event keep it.
    Items published = Scene::refetched(s.inside, s.inside.location);
    const Items beta = s.betaWithJewel();
    const Items alpha = s.alphaWithoutJewel();
    published.insert(published.end(), alpha.begin(), alpha.end());
    published.insert(published.end(), beta.begin(), beta.end());
    s.tree.ReconcileFinalSnapshot(published, [](bool) {});
    s.tree.EndRefresh();
    QVERIFY(!s.tree.refreshOpen());
    QCOMPARE(s.current(), "item " + jewel->PrettyName());
    QCOMPARE(s.view.selectionModel()->currentIndex().parent(), s.header(s.beta));
}

void TreeViewControllerTest::intentClosesWhenTheRefreshEnds_data()
{
    QTest::addColumn<QString>("end");
    QTest::newRow("the final snapshot") << "snapshot";
    QTest::newRow("a terminal failure, no snapshot") << "failure";
    // A price change made during the refresh is reconciled at its end
    // (#268), which can show the item again; the refresh has ended.
    QTest::newRow("a terminal failure, then a reconciliation that shows it") << "failureShown";
}

void TreeViewControllerTest::intentClosesWhenTheRefreshEnds()
{
    QFETCH(QString, end);
    Scene s;
    const std::shared_ptr<Item> jewel = s.alpha.items.front();
    s.select(s.row(jewel->id()));
    s.delta(s.alpha.location, s.alphaWithoutJewel());
    QCOMPARE(s.current(), "lapsed " + jewel->id());

    // The refresh ends without the jewel, in the window's order for each.
    Items published = Scene::refetched(s.inside, s.inside.location);
    const Items alpha = s.alphaWithoutJewel();
    const Items beta = (end == "failureShown") ? s.betaWithJewel()
                                               : Scene::refetched(s.beta, s.beta.location);
    published.insert(published.end(), alpha.begin(), alpha.end());
    published.insert(published.end(), beta.begin(), beta.end());
    if (end == "snapshot") {
        s.tree.ReconcileFinalSnapshot(published, [](bool) {});
        s.tree.EndRefresh();
    } else if (end == "failure") {
        s.tree.EndRefresh();
    } else {
        s.tree.EndRefresh();
        s.tree.ReconcileFinalSnapshot(published, [](bool) {});
        QVERIFY(s.row(jewel->id()).isValid());
    }
    QCOMPARE(s.current(), QString("nothing"));

    // A later refresh shows it again: it is not made current.
    s.delta(s.beta.location, s.betaWithJewel());
    QCOMPARE(s.current(), QString("nothing"));
    QVERIFY(!s.view.selectionModel()->currentIndex().isValid());
}

void TreeViewControllerTest::itemThatLeavesOutsideARefreshIsNotRemembered_data()
{
    QTest::addColumn<QString>("leaves");
    // The steps of #529: a filter hides the item, and is cleared.
    QTest::newRow("a refilter hides it, and another shows it") << "refilter";
    // A price change with a filter that depends on prices (#268; recorded
    // on #361): the reconciliation removes the row, and another shows it.
    QTest::newRow("a reconciliation removes it, and another shows it") << "reconciliation";
}

void TreeViewControllerTest::itemThatLeavesOutsideARefreshIsNotRemembered()
{
    QFETCH(QString, leaves);
    Scene s;
    ScreenshotOnFailure screenshot{s.view};
    const std::shared_ptr<Item> jewel = s.alpha.items.front();
    s.select(s.row(jewel->id()));
    QCOMPARE(s.current(), "item " + jewel->PrettyName());
    QVERIFY(!s.tree.refreshOpen());

    // The jewel's row leaves, and nothing is current.
    if (leaves == "refilter") {
        s.filterByName("Buckle");
    } else {
        Items without = s.published;
        std::erase(without, jewel);
        s.tree.ReconcileFinalSnapshot(without, [](bool) {});
    }
    QVERIFY(!s.row(jewel->id()).isValid());
    QCOMPARE(s.current(), QString("nothing"));

    // Its row is shown again: nothing is current, as no row was chosen.
    if (leaves == "refilter") {
        s.filterByName("");
    } else {
        s.tree.ReconcileFinalSnapshot(s.published, [](bool) {});
    }
    QVERIFY(s.row(jewel->id()).isValid());
    QCOMPARE(s.current(), QString("nothing"));
    QVERIFY(!s.view.selectionModel()->currentIndex().isValid());

    // The next refresh's first delta, to another tab, leaves it so.
    s.delta(s.beta.location, Scene::refetched(s.beta, s.beta.location));
    QVERIFY(s.tree.refreshOpen());
    QCOMPARE(s.current(), QString("nothing"));
    QVERIFY(!s.view.selectionModel()->currentIndex().isValid());
    QVERIFY(!s.view.selectionModel()->isSelected(s.row(jewel->id())));
}

void TreeViewControllerTest::refilterWithinARefreshKeepsTheIntent()
{
    Scene s;
    ScreenshotOnFailure screenshot{s.view};
    const std::shared_ptr<Item> jewel = s.alpha.items.front();
    s.select(s.row(jewel->id()));
    // A delta to another tab opens the refresh; the jewel stays current.
    s.delta(s.beta.location, Scene::refetched(s.beta, s.beta.location));
    QVERIFY(s.tree.refreshOpen());
    QCOMPARE(s.current(), "item " + jewel->PrettyName());

    // A filter hides it: it is remembered, as when a delta removes it.
    s.filterByName("Buckle");
    QCOMPARE(s.current(), "lapsed " + jewel->id());

    // The filter is cleared within the refresh: it is current and selected
    // again.
    s.filterByName("");
    QCOMPARE(s.current(), "item " + jewel->PrettyName());
    const QModelIndex now = s.view.selectionModel()->currentIndex();
    QCOMPARE(now.data().toString(), jewel->PrettyName());
    QVERIFY(s.view.selectionModel()->isSelected(now));
}

// Every tab open, the view scrolled to `scrollTo` at its top, and `select`
// current, before the reset.
void TreeViewControllerTest::resetKeepsTheScrollPosition_data()
{
    QTest::addColumn<QString>("reset");
    QTest::addColumn<QString>("expect");
    // The top row is found again, though the rows above it changed: it is
    // the top row again.
    QTest::newRow("a refilter keeping the top row") << "refilter" << "same top row";
    // The top row's item is filtered out while its tab stays: the raw
    // scroll value is restored, and the tab's header is not scrolled to the
    // top in its place (M3 D6).
    QTest::newRow("a refilter hiding the top row") << "filterTopRowOut" << "raw value";
    // A mode switch never finds its top row: the raw value, then the
    // current row, which was on screen, brought back on screen.
    QTest::newRow("a mode switch") << "mode" << "current row on screen";
    // The same switch under the refilter's policy keeps the raw value
    // alone, which leaves the current row off screen.
    QTest::newRow("a mode switch, refilter policy") << "modeRaw" << "current row off screen";
}

void TreeViewControllerTest::resetKeepsTheScrollPosition()
{
    QFETCH(QString, reset);
    QFETCH(QString, expect);
    Scene s;
    ScreenshotOnFailure screenshot{s.view};
    for (const ItemLocation &tab : {s.inside.location, s.alpha.location, s.beta.location}) {
        s.view.expand(s.header(tab));
    }
    QTRY_VERIFY_WITH_TIMEOUT(s.view.verticalScrollBar()->maximum() > 0, 2000);

    // The jewel is current and on screen, two rows below the top row.
    const std::shared_ptr<Item> jewel = s.alpha.items.front();
    const QModelIndex jewelRow = s.row(jewel->id());
    const QModelIndex top = s.view.indexAbove(s.view.indexAbove(jewelRow));
    s.view.scrollTo(top, QAbstractItemView::PositionAtTop);
    s.select(jewelRow);
    QVERIFY(s.onScreen(jewelRow));
    QString topBefore = s.topRow();
    const int valueBefore = s.view.verticalScrollBar()->value();
    QVERIFY(valueBefore > 0);

    if (reset == "refilter") {
        // The top row is the fifth item of the folder's tab, and beta's
        // items, above it, are gone from what the search is given.
        const QModelIndex insideTop = s.search->model().index(4, 0, s.header(s.inside));
        s.view.scrollTo(insideTop, QAbstractItemView::PositionAtTop);
        QCOMPARE(s.view.indexAt(QPoint(0, 0)), insideTop);
        topBefore = s.topRow();
        std::erase_if(s.published, [&](const auto &item) {
            return LocationInventory::KeyFor(item->location())
                   == LocationInventory::KeyFor(s.beta.location);
        });
        s.refilter();
    } else if (reset == "filterTopRowOut") {
        // The top row is alpha's first item, the one item "r" leaves out.
        QCOMPARE(s.topRow(), QString("Sol Buckle Chain Belt"));
        s.filterByName("r");
    } else if (reset == "mode") {
        s.switchMode(Search::ViewMode::ByItem);
    } else {
        s.switchMode(Search::ViewMode::ByItem,
                     TreeViewController::LostScrollAnchor::RestoreRawScrollValue);
    }
    QCOMPARE(s.viewCurrent(), jewel->PrettyName());
    const QModelIndex current = s.view.selectionModel()->currentIndex();
    if (expect == "same top row") {
        QCOMPARE(s.topRow(), topBefore);
    } else if (expect == "raw value") {
        QCOMPARE(s.view.verticalScrollBar()->value(),
                 qMin(valueBefore, s.view.verticalScrollBar()->maximum()));
    } else if (expect == "current row on screen") {
        QVERIFY(s.onScreen(current));
    } else {
        QVERIFY(!s.onScreen(current));
    }
}

void TreeViewControllerTest::expansionSurvivesAReset()
{
    Scene s;
    ScreenshotOnFailure screenshot{s.view};
    // The user closes beta and the folder (alpha stays open).
    s.view.collapse(s.header(s.beta));
    s.view.collapse(s.header(s.folder.location));
    // Whether a top-level header shows with this mark ("[+]" closed, "[-]"
    // open); the tree adds a tab's price after its header.
    const auto shows = [](const QStringList &transcript, const char *mark, const SceneTab &tab) {
        const QString start = QString("  ") + mark + " " + tab.location.GetHeader();
        return std::any_of(transcript.begin(), transcript.end(), [&](const QString &line) {
            return line.startsWith(start);
        });
    };
    const QStringList before = viewTranscript(s.view, 1);
    QVERIFY(shows(before, "[+]", s.folder));
    QVERIFY(shows(before, "[+]", s.beta));

    // A refilter keeps both.
    s.refilter();
    QStringList after = viewTranscript(s.view, 1);
    QVERIFY2(after == before, qPrintable(viewTranscriptChanges(before, after, {}).join('\n')));

    // A filter opens every tab, but not the closed folder.
    s.filterByName("Ring");
    after = viewTranscript(s.view, 1);
    QVERIFY(shows(after, "[+]", s.folder));
    QVERIFY(shows(after, "[-]", s.beta));

    // Clearing the filter brings back the tree as the user left it (#387).
    s.filterByName("");
    after = viewTranscript(s.view, 1);
    QVERIFY2(after == before, qPrintable(viewTranscriptChanges(before, after, {}).join('\n')));

    // So does another search and back.
    s.switchTo(*s.other);
    s.switchTo(*s.search);
    after = viewTranscript(s.view, 1);
    QVERIFY2(after == before, qPrintable(viewTranscriptChanges(before, after, {}).join('\n')));
}

namespace {

    QStringList selectedNames(const QTreeView &view)
    {
        QStringList names;
        for (const QModelIndex &row : view.selectionModel()->selectedRows()) {
            names.append(row.data().toString());
        }
        names.sort();
        return names;
    }

} // namespace

// Selected: the jewel and Sol Buckle (alpha), Grim Knot (beta), and the
// first row of the folder's tab; then the jewel, current, is Ctrl-
// deselected. Changed while away: every tab's items arrive again as new
// objects, and Grim Knot has left beta.
void TreeViewControllerTest::switchKeepsTheSelection_data()
{
    QTest::addColumn<bool>("changed");
    QTest::newRow("nothing changed") << false;
    QTest::newRow("refiltered while away") << true;
}

void TreeViewControllerTest::switchKeepsTheSelection()
{
    QFETCH(bool, changed);
    Scene s;
    ScreenshotOnFailure screenshot{s.view};
    const std::shared_ptr<Item> jewel = s.alpha.items.front();
    s.view.expand(s.header(s.inside));
    const QString insideFirst = s.search->model().index(0, 0, s.header(s.inside)).data().toString();
    s.select(s.row(jewel->id()));
    for (const QModelIndex &row : {s.row(s.alpha.items[1]->id()),
                                   s.row(s.beta.items[1]->id()),
                                   s.search->model().index(0, 0, s.header(s.inside))}) {
        s.view.selectionModel()->select(row,
                                        QItemSelectionModel::Select | QItemSelectionModel::Rows);
    }
    s.view.selectionModel()->select(s.row(jewel->id()),
                                    QItemSelectionModel::Deselect | QItemSelectionModel::Rows);
    const auto sorted = [](QStringList names) {
        names.sort();
        return names;
    };
    QCOMPARE(selectedNames(s.view),
             sorted({"Grim Knot Gold Ring", insideFirst, "Sol Buckle Chain Belt"}));
    const QStringList before = viewTranscript(s.view, 1);

    s.switchTo(*s.other);
    QCOMPARE(selectedNames(s.view), QStringList());
    if (changed) {
        Items published = Scene::refetched(s.inside, s.inside.location);
        const Items alpha = Scene::refetched(s.alpha, s.alpha.location);
        Items beta = Scene::refetched(s.beta, s.beta.location);
        beta.erase(beta.begin() + 1);
        published.insert(published.end(), alpha.begin(), alpha.end());
        published.insert(published.end(), beta.begin(), beta.end());
        s.published = published;
        s.search->setItemsDirty(true);
    }
    s.drawn.clear();
    s.settled = 0;
    s.switchTo(*s.search);

    QStringList expected{insideFirst, "Sol Buckle Chain Belt"};
    if (!changed) {
        expected.append("Grim Knot Gold Ring");
    }
    QCOMPARE(selectedNames(s.view), sorted(expected));
    QCOMPARE(s.viewCurrent(), jewel->PrettyName());
    QVERIFY(!s.view.selectionModel()->isSelected(s.view.selectionModel()->currentIndex()));
    QCOMPARE(s.current(), "item " + jewel->PrettyName());
    QCOMPARE(s.drawn.back(), "now: item " + jewel->PrettyName());
    // The selection is shown once, when it has settled, refiltered or not.
    QCOMPARE(s.settled, 1);
    if (changed) {
        // The jewel is its replacement now.
        const auto *current = std::get_if<CurrentItem>(&s.tree.currentRow());
        QVERIFY(current && (current->item != jewel));
    } else {
        const QStringList after = viewTranscript(s.view, 1);
        QVERIFY2(after == before, qPrintable(viewTranscriptChanges(before, after, {}).join('\n')));
    }
}

void TreeViewControllerTest::currentRowStaysInItsTabWhenItsIdIsShownTwice()
{
    Scene s;
    ScreenshotOnFailure screenshot{s.view};
    const std::shared_ptr<Item> jewel = s.alpha.items.front();
    s.select(s.row(jewel->id()));
    QCOMPARE(selectedNames(s.view), QStringList({jewel->PrettyName()}));

    // While away, the jewel shows in beta too, whose items come first.
    s.switchTo(*s.other);
    Items published = s.betaWithJewel();
    for (const SceneTab *tab : {&s.alpha, &s.inside}) {
        const Items items = Scene::refetched(*tab, tab->location);
        published.insert(published.end(), items.begin(), items.end());
    }
    s.published = published;
    s.search->setItemsDirty(true);
    s.switchTo(*s.search);

    QCOMPARE(selectedNames(s.view), QStringList({jewel->PrettyName()}));
    const QModelIndex current = s.view.selectionModel()->currentIndex();
    QCOMPARE(current.data().toString(), jewel->PrettyName());
    QCOMPARE(current.parent(), s.header(s.alpha));
    const auto *row = std::get_if<CurrentItem>(&s.tree.currentRow());
    QVERIFY(row);
    QCOMPARE(LocationInventory::KeyFor(row->item->location()),
             LocationInventory::KeyFor(s.alpha.location));
}

void TreeViewControllerTest::selectedHeadersSurvive_data()
{
    QTest::addColumn<QString>("change");
    QTest::newRow("a search that refiltered while away is shown") << "switch";
    QTest::newRow("the final snapshot") << "snapshot";
}

void TreeViewControllerTest::selectedHeadersSurvive()
{
    QFETCH(QString, change);
    Scene s;
    ScreenshotOnFailure screenshot{s.view};
    // Alpha's header is current; beta's and the folder's are selected too.
    s.select(s.header(s.alpha));
    for (const QModelIndex &header : {s.header(s.beta), s.header(s.folder)}) {
        s.view.selectionModel()->select(header,
                                        QItemSelectionModel::Select | QItemSelectionModel::Rows);
    }
    const QStringList before = selectedNames(s.view);
    QCOMPARE(before.size(), 3);

    // Every tab's items arrive again as new objects.
    Items published = Scene::refetched(s.inside, s.inside.location);
    for (const SceneTab *tab : {&s.alpha, &s.beta}) {
        const Items items = Scene::refetched(*tab, tab->location);
        published.insert(published.end(), items.begin(), items.end());
    }
    s.settled = 0;
    if (change == "switch") {
        s.switchTo(*s.other);
        s.published = published;
        s.search->setItemsDirty(true);
        s.settled = 0;
        s.switchTo(*s.search);
    } else {
        s.tree.ReconcileFinalSnapshot(published, [](bool) {});
    }
    QCOMPARE(selectedNames(s.view), before);
    QCOMPARE(s.settled, 1);
    QCOMPARE(s.current(), "bucket " + s.alpha.location.GetHeader());
}

void TreeViewControllerTest::currentRowUnderACollapsedAncestorIsRestoredInPlace_data()
{
    QTest::addColumn<bool>("folder");
    QTest::newRow("under a collapsed tab") << false;
    QTest::newRow("under a collapsed folder") << true;
}

void TreeViewControllerTest::currentRowUnderACollapsedAncestorIsRestoredInPlace()
{
    QFETCH(bool, folder);
    Scene s;
    ScreenshotOnFailure screenshot{s.view};
    QModelIndex row;
    if (folder) {
        s.view.expand(s.header(s.inside));
        row = s.search->model().index(2, 0, s.header(s.inside));
    } else {
        row = s.row(s.beta.items.front()->id());
    }
    const QString name = row.data().toString();
    s.select(row);
    s.view.collapse(folder ? s.header(s.folder) : s.header(s.beta));
    const QStringList before = viewTranscript(s.view, 1);
    QVERIFY(!before.join('\n').contains(name));

    s.switchTo(*s.other);
    s.switchTo(*s.search);

    const QStringList after = viewTranscript(s.view, 1);
    QVERIFY2(after == before, qPrintable(viewTranscriptChanges(before, after, {}).join('\n')));
    QCOMPARE(s.viewCurrent(), name);
    QCOMPARE(s.current(), "item " + name);
    if (folder) {
        // The tab inside the closed folder is still open.
        QVERIFY(s.view.isExpanded(s.header(s.inside)));
    }
}

void TreeViewControllerTest::selectionModelLivesWithItsSearch_data()
{
    QTest::addColumn<bool>("shown");
    QTest::newRow("deleted while shown") << true;
    QTest::newRow("deleted in the background") << false;
}

void TreeViewControllerTest::selectionModelLivesWithItsSearch()
{
    QFETCH(bool, shown);
    Scene s;
    s.select(s.row(s.alpha.items.front()->id()));
    QPointer<QItemSelectionModel> selection = s.view.selectionModel();
    QVERIFY(selection);

    // Away and back: the same selection model, kept all the while.
    s.switchTo(*s.other);
    QPointer<QItemSelectionModel> others = s.view.selectionModel();
    QVERIFY(others != selection);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(selection);
    s.switchTo(*s.search);
    QCOMPARE(s.view.selectionModel(), selection.data());

    // The search goes, as the window deletes one: shown, the controller
    // forgets it and the other search is shown.
    if (shown) {
        s.tree.ForgetSearch();
        s.search.reset();
        QVERIFY(selection.isNull());
        s.show(*s.other);
    } else {
        s.switchTo(*s.other);
        s.search.reset();
        QVERIFY(selection.isNull());
    }
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QCOMPARE(s.view.selectionModel(), others.data());
    QCOMPARE(s.tree.search(), s.other.get());
    // The view works on: a row of the other search can be made current.
    s.select(s.other->model().index(0, 0));
    QCOMPARE(s.drawn.back(), "later: " + describe(s.tree.currentRow()));
}

void TreeViewControllerTest::backgroundSearchSignalsNothing()
{
    Scene s;
    QPointer<QItemSelectionModel> selection = s.view.selectionModel();
    s.switchTo(*s.other);
    QVERIFY(selection);
    s.drawn.clear();
    s.settled = 0;

    // The search in the background has its current row and selection
    // changed: the shown search's current row stays, and nothing is drawn.
    selection->setCurrentIndex(s.search->index(s.alpha.items.front()),
                               QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    QCOMPARE(s.drawn, QStringList());
    QCOMPARE(s.settled, 0);
    QCOMPARE(s.current(), QString("nothing"));
}

// #1003: what the Mods filter works out for each mod line of the session is
// held for the search that is shown, and for no other tab.
void TreeViewControllerTest::aSearchThatIsLeftDropsItsMatcher()
{
    Scene s;
    const auto mods = std::ranges::find_if(s.catalog, [](const FilterSpec &spec) {
        return std::holds_alternative<ModsPayload>(spec.payload);
    });
    QVERIFY(mods != s.catalog.end());
    s.search->setFilterState(mods - s.catalog.begin(),
                             ModsState{{StatGroup{StatGroupType::Not, {ModRow{"# to a Mod"}}}}});
    s.refilter();

    auto &probes = ModelProbes::instance();
    const auto counting = qScopeGuard([&probes] {
        probes.enabled = false;
        probes.reset();
    });
    probes.reset();
    probes.enabled = true;
    const Item &item = *s.alpha.items.front();
    QVERIFY(s.search->MatchesActiveFilters(item));
    QCOMPARE(probes.mod_lines_read, 0);

    s.switchTo(*s.other);
    probes.reset();
    QVERIFY(s.search->MatchesActiveFilters(item));
    QCOMPARE(probes.mod_lines_read,
             static_cast<std::int64_t>(item.mod_line_table()->read().lineCount()));
    QVERIFY(probes.mod_lines_read > 0);
}

void TreeViewControllerTest::commandsWithNoSearchShownDoNothing_data()
{
    QTest::addColumn<bool>("forgotten");
    QTest::newRow("before the first search") << false;
    QTest::newRow("after the shown search was deleted") << true;
}

void TreeViewControllerTest::commandsWithNoSearchShownDoNothing()
{
    QFETCH(bool, forgotten);
    std::unique_ptr<Scene> scene;
    QTreeView bare;
    std::unique_ptr<TreeViewController> own;
    TreeViewController *tree = nullptr;
    SceneTab alpha;
    if (forgotten) {
        scene = std::make_unique<Scene>();
        alpha = scene->alpha;
        scene->select(scene->row(alpha.items.front()->id()));
        scene->tree.ForgetSearch();
        scene->search.reset();
        tree = &scene->tree;
    } else {
        alpha = readSceneTab("stash-priced-by-name.json", emptyGameData());
        own = std::make_unique<TreeViewController>(bare);
        tree = own.get();
    }
    int drawn = 0;
    int settled = 0;
    QObject::connect(tree, &TreeViewController::currentRowChanged, tree, [&] { ++drawn; });
    QObject::connect(tree, &TreeViewController::selectionSettled, tree, [&] { ++settled; });

    bool reset = false;
    bool applied = false;
    tree->ResetModel(TreeViewController::LostScrollAnchor::RestoreRawScrollValue,
                     [&] { reset = true; });
    tree->ShowModel();
    QVERIFY(
        !tree->ApplyTabDelta(alpha.location, alpha.items, [&](bool) { applied = true; }).processed);
    QVERIFY(!tree->ApplyChildReconciliation(alpha.location, {}, [&](bool) { applied = true; })
                 .processed);
    tree->ReconcileFinalSnapshot(alpha.items, [&](bool) { applied = true; });
    tree->EndRefresh();
    tree->ExpandAll();
    tree->CollapseAll();
    tree->SortAfterPriceChange({0});
    QVERIFY(!tree->HoldPriceReconciliation());
    tree->LeaveSearch();

    QVERIFY(!reset);
    QVERIFY(!applied);
    QVERIFY(!tree->refreshOpen());
    QVERIFY(!tree->pressOpen());
    QCOMPARE(tree->search(), nullptr);
    QCOMPARE(describe(tree->currentRow()), QString("nothing"));
    QCOMPARE(drawn, 0);
    QCOMPARE(settled, 0);
}

namespace {

    // The scene with a row to press, and what the controller does of a
    // price change's two requests: `sorts` holds the sorts of the shown
    // model (each ends in layoutChanged), `due` the reconciliations it told
    // its owner to ask for again.
    struct PressScene : Scene
    {
        PressScene()
        {
            const QModelIndex jewel = row(alpha.items.front()->id());
            view.scrollTo(jewel);
            at = view.visualRect(jewel).center();
        }
        ~PressScene()
        {
            // QTest keeps the buttons it pressed; a test that ended a press
            // some other way leaves none down for the next.
            QTest::mouseRelease(view.viewport(), Qt::LeftButton, Qt::NoModifier, at);
        }

        void press(Qt::MouseButton button = Qt::LeftButton)
        {
            QTest::mousePress(view.viewport(), button, Qt::NoModifier, at);
        }
        void release(Qt::MouseButton button = Qt::LeftButton)
        {
            QTest::mouseRelease(view.viewport(), button, Qt::NoModifier, at);
        }
        // What the window does after a price change of the first item of
        // each of `changed`: the order of their buckets is invalid, the tree
        // is asked to sort them, and is asked whether the reconciliation is
        // to wait, which is returned.
        bool priceChanged(std::initializer_list<const SceneTab *> changed)
        {
            BuyoutChangeSet changes;
            for (const SceneTab *tab : changed) {
                changes.item_ids.insert(tab->items.front()->id());
            }
            const int column = search->model().GetSortColumn();
            tree.SortAfterPriceChange(search->InvalidateBuyoutOrder(changes, column));
            return tree.HoldPriceReconciliation();
        }
        bool askBoth() { return priceChanged({&alpha}); }
        // The headers of the buckets the last sort was of: none for a pass
        // over the whole view.
        QStringList lastSortScope() const
        {
            QStringList headers;
            const auto parents = sorts.back().front().value<QList<QPersistentModelIndex>>();
            for (const QPersistentModelIndex &parent : parents) {
                headers << parent.data().toString();
            }
            return headers;
        }

        QPoint at;
        QSignalSpy sorts{&search->model(), &QAbstractItemModel::layoutChanged};
        QSignalSpy due{&tree, &TreeViewController::priceReconciliationDue};
    };

} // namespace

void TreeViewControllerTest::pressHoldsWhatAPriceChangeAsks_data()
{
    QTest::addColumn<QString>("end");
    QTest::newRow("the button is released") << "release";
    QTest::newRow("a context menu is asked for") << "contextMenu";
    QTest::newRow("the view loses the focus") << "focusOut";
    QTest::newRow("the window is deactivated") << "deactivate";
    QTest::newRow("the view is hidden") << "hide";
}

void TreeViewControllerTest::pressHoldsWhatAPriceChangeAsks()
{
    QFETCH(QString, end);
    PressScene s;

    // No press is open: the sort is done at once, and the owner may
    // reconcile now.
    QVERIFY(!s.tree.pressOpen());
    QVERIFY(!s.askBoth());
    QCOMPARE(s.sorts.count(), 1);
    QCOMPARE(s.due.count(), 0);

    // A button goes down on a row: both wait, however often they are asked
    // and however long the button stays down.
    s.press();
    QVERIFY(s.tree.pressOpen());
    QVERIFY(s.askBoth());
    QVERIFY(s.askBoth());
    QCoreApplication::processEvents();
    QVERIFY(s.tree.pressOpen());
    QCOMPARE(s.sorts.count(), 1);
    QCOMPARE(s.due.count(), 0);

    if (end == "release") {
        s.release();
    } else if (end == "contextMenu") {
        QContextMenuEvent menu(QContextMenuEvent::Mouse, s.at, s.view.viewport()->mapToGlobal(s.at));
        QCoreApplication::sendEvent(s.view.viewport(), &menu);
    } else if (end == "focusOut") {
        QFocusEvent focus(QEvent::FocusOut, Qt::TabFocusReason);
        QCoreApplication::sendEvent(&s.view, &focus);
    } else if (end == "deactivate") {
        QEvent deactivate(QEvent::WindowDeactivate);
        QCoreApplication::sendEvent(&s.view, &deactivate);
    } else if (end == "hide") {
        s.view.hide();
    } else {
        QFAIL(qPrintable("unknown end " + end));
    }
    // The press is over, and the rows are held while the view handles the
    // event that ended it: until the event loop turns.
    QVERIFY(s.tree.pressOpen());
    QVERIFY(s.askBoth());
    QCOMPARE(s.sorts.count(), 1);
    QCOMPARE(s.due.count(), 0);

    // Then each is done once; the sort is the one tab's, as it is with no
    // press open.
    QCoreApplication::processEvents();
    QVERIFY(!s.tree.pressOpen());
    QCOMPARE(s.sorts.count(), 2);
    QCOMPARE(s.lastSortScope(), QStringList{s.header(s.alpha).data().toString()});
    QCOMPARE(s.due.count(), 1);

    // Nothing is left waiting: a press during which nothing was asked ends
    // with nothing done, and a button that comes up with no press open
    // (the one that was still down above) ends none.
    s.release();
    s.press();
    s.release();
    QCoreApplication::processEvents();
    QVERIFY(!s.tree.pressOpen());
    QCOMPARE(s.sorts.count(), 2);
    QCOMPARE(s.due.count(), 1);
    QVERIFY(!s.askBoth());
    QCOMPARE(s.sorts.count(), 3);
}

void TreeViewControllerTest::pressLastsUntilTheLastButtonIsUp()
{
    PressScene s;
    const auto releaseRight = qScopeGuard([&] { s.release(Qt::RightButton); });
    s.press(Qt::LeftButton);
    s.press(Qt::RightButton);
    QVERIFY(s.askBoth());

    s.release(Qt::RightButton);
    QCoreApplication::processEvents();
    QVERIFY(s.tree.pressOpen());
    QCOMPARE(s.sorts.count(), 0);
    QCOMPARE(s.due.count(), 0);

    s.release(Qt::LeftButton);
    QCoreApplication::processEvents();
    QVERIFY(!s.tree.pressOpen());
    QCOMPARE(s.sorts.count(), 1);
    QCOMPARE(s.due.count(), 1);
}

void TreeViewControllerTest::nextPressFinishesTheOneBefore()
{
    PressScene s;
    s.press();
    QVERIFY(s.askBoth());
    s.release();
    QCOMPARE(s.sorts.count(), 0);

    // The second press arrives before the event loop has turned (the
    // second click of a double click can): the view has handled the first
    // release by now, so what waited is done before the second press is
    // handled, and the second holds the rows in its turn.
    s.press();
    QCOMPARE(s.sorts.count(), 1);
    QCOMPARE(s.due.count(), 1);
    QVERIFY(s.tree.pressOpen());
    QVERIFY(s.askBoth());

    // The first press's queued end arrives now, and ends nothing.
    QCoreApplication::processEvents();
    QVERIFY(s.tree.pressOpen());
    QCOMPARE(s.sorts.count(), 1);
    QCOMPARE(s.due.count(), 1);

    s.release();
    QCoreApplication::processEvents();
    QVERIFY(!s.tree.pressOpen());
    QCOMPARE(s.sorts.count(), 2);
    QCOMPARE(s.due.count(), 2);
}

void TreeViewControllerTest::refreshIsAppliedWhileAPressIsOpen()
{
    PressScene s;
    const std::shared_ptr<Item> jewel = s.alpha.items.front();
    s.press();
    QVERIFY(s.askBoth());
    QCOMPARE(s.current(), "item " + jewel->PrettyName());

    // A delta takes the pressed row away while the button is down: it is
    // applied at once, and opens the refresh as any delta does.
    QVERIFY(s.delta(s.alpha.location, s.alphaWithoutJewel()).processed);
    QVERIFY(s.tree.refreshOpen());
    QVERIFY(!s.row(jewel->id()).isValid());
    QCOMPARE(s.current(), "lapsed " + jewel->id());

    // So is the final snapshot's reconciliation, and the refresh ends; the
    // press is still open, and what waited still waits for its end.
    Items published = Scene::refetched(s.inside, s.inside.location);
    const Items alpha = s.alphaWithoutJewel();
    const Items beta = Scene::refetched(s.beta, s.beta.location);
    published.insert(published.end(), alpha.begin(), alpha.end());
    published.insert(published.end(), beta.begin(), beta.end());
    s.tree.ReconcileFinalSnapshot(published, [](bool) {});
    s.tree.EndRefresh();
    QCoreApplication::processEvents();
    QVERIFY(!s.tree.refreshOpen());
    QVERIFY(s.tree.pressOpen());
    QCOMPARE(s.due.count(), 0);

    // The delta sorted the tab it replaced the rows of, so the sort that
    // waited finds nothing to sort, and does no pass.
    const qsizetype sorts = s.sorts.count();
    s.release();
    QCoreApplication::processEvents();
    QVERIFY(!s.tree.pressOpen());
    QCOMPARE(s.sorts.count(), sorts);
    QCOMPARE(s.due.count(), 1);
}

void TreeViewControllerTest::sortThatWaitedIsDoneInTheScopeItHas_data()
{
    QTest::addColumn<bool>("both");
    QTest::newRow("one tab's order changed") << false;
    QTest::newRow("two tabs' order changed") << true;
}

void TreeViewControllerTest::sortThatWaitedIsDoneInTheScopeItHas()
{
    QFETCH(bool, both);
    PressScene s;
    s.press();
    QVERIFY(s.priceChanged({&s.alpha}));
    if (both) {
        QVERIFY(s.priceChanged({&s.beta}));
    }
    // Asked again for a tab that waits already: it is sorted once.
    QVERIFY(s.priceChanged({&s.alpha}));
    QCOMPARE(s.sorts.count(), 0);

    s.release();
    QCoreApplication::processEvents();
    // One tab is sorted as one tab, which leaves the rest of the view as it
    // is laid out; several are one pass over the view.
    QCOMPARE(s.sorts.count(), 1);
    QCOMPARE(s.lastSortScope(),
             both ? QStringList{} : QStringList{s.header(s.alpha).data().toString()});

    // Nothing is left to sort, and the model knows: the indicator's own
    // request, which every reset and every search switch makes, is skipped
    // as it is for a model that waited for nothing.
    ItemsModel &model = s.search->model();
    model.sort(model.GetSortColumn(), model.GetSortOrder());
    QCOMPARE(s.sorts.count(), 1);
}

// The filter is called with the events of a view that is being destroyed
// (QWidget's destructor sends one), when the view is no longer a tree view
// and may be asked nothing. A sanitizer build fails this if it is.
void TreeViewControllerTest::viewDestroyedFirstIsAskedNothing()
{
    auto view = std::make_unique<QTreeView>();
    TreeViewController tree(*view);
    view->resize(200, 100);
    view->show();
    QVERIFY(QTest::qWaitForWindowExposed(view.get()));
    // Shown, so it is hidden on its way out as well: two events at least.
    view.reset();
    QVERIFY(!tree.pressOpen());
}

ACQ_TEST_MAIN(TreeViewControllerTest)

#include "tst_treeviewcontroller.moc"
