// SPDX-License-Identifier: GPL-3.0-or-later
// Decisions: M3

#include <QTest>

#include <QAbstractItemModelTester>
#include <QSignalSpy>
#include <QTreeView>

#include <algorithm>
#include <memory>
#include <utility>

#include "buyoutmanager.h"
#include "filters/filterspec.h"
#include "items_model.h"
#include "modelprobes.h"
#include "poe/types/stashtab.h"
#include "search.h"
#include "testfixtures.h"
#include "testsuite.h"

class ItemsModelTest : public QObject
{
    Q_OBJECT

private slots:
    void testerSurvivesRebuildModeSwitchAndSort();
    void selectionSurvivesSort();
    void sortDirectionMatchesOrder();
    // Folder-tree D4: the two conversions every bucket-or-item decision goes
    // through.
    void bucketRowConversionsRoundTrip();
    void rowsAndColumnsPastTheEdgesAnswerNothing();
    // #272: relocating rows by item costs one walk, not one per row.
    void sortRemapWalksEachBucketOnce();
    void indexLooksInTheItemsBucketOnly();
    void tabHeaderTextIsReadableOnTheTabsColour();
};

static std::shared_ptr<Item> makeModelItem(const QString &id,
                                           const QString &name,
                                           const QString &typeLine,
                                           const ItemLocation &location)
{
    const QByteArray json = QString(R"json({
        "baseType": "%3",
        "frameType": 2,
        "frameTypeId": "Rare",
        "h": 1,
        "icon": "https://web.poecdn.com/image/test.png",
        "id": "%1",
        "identified": true,
        "ilvl": 1,
        "name": "%2",
        "typeLine": "%3",
        "verified": false,
        "w": 1,
        "x": 0,
        "y": 0
    })json")
                                .arg(id, name, typeLine)
                                .toUtf8();
    return std::make_shared<Item>(makeTestItem(json.constData(), location));
}

void ItemsModelTest::testerSurvivesRebuildModeSwitchAndSort()
{
    BuyoutManagerFixture buyoutFixture;
    const ItemLocation firstTab = makeTestStashLocation("stash-a", "Alpha Tab", 0);
    const ItemLocation secondTab = makeTestStashLocation("stash-b", "Beta Tab", 1);
    buyoutFixture.manager->SetStashTabLocations({firstTab, secondTab});

    Items items;
    items.push_back(makeModelItem("alpha-2", "Zulu Bite", "Vaal Axe", firstTab));
    items.push_back(makeModelItem("alpha-1", "Alpha Bite", "Copper Sword", firstTab));
    items.push_back(makeModelItem("beta-1", "Beta Guard", "Copper Shield", secondTab));

    QTreeView view;
    FilterCatalog catalog({});
    Search search(*buyoutFixture.manager, "Model", catalog);
    search.FilterItems(items);
    view.setModel(&search.model());

    auto *model = &search.model();
    QAbstractItemModelTester tester(model,
                                    QAbstractItemModelTester::FailureReportingMode::Fatal,
                                    this);

    QSignalSpy aboutToReset(model, &QAbstractItemModel::modelAboutToBeReset);
    QSignalSpy reset(model, &QAbstractItemModel::modelReset);
    search.SetRefreshReason(Search::RefreshReason::SearchFormChanged);
    search.FilterItems(items);
    QCOMPARE(aboutToReset.count(), 1);
    QCOMPARE(reset.count(), 1);

    QSignalSpy dataChanged(model, &QAbstractItemModel::dataChanged);
    for (const auto &bucket : search.buckets()) {
        buyoutFixture.manager->SetRefreshChecked(bucket.location(), true);
    }
    model->refreshCheckStates();
    QCOMPARE(dataChanged.count(), 1);
    const auto dataChangedArguments = dataChanged.takeFirst();
    const auto roles = qvariant_cast<QList<int>>(dataChangedArguments.at(2));
    QCOMPARE(roles, QList<int>{Qt::CheckStateRole});

    aboutToReset.clear();
    reset.clear();
    search.SetViewMode(Search::ViewMode::ByItem);
    QCOMPARE(aboutToReset.count(), 1);
    QCOMPARE(reset.count(), 1);

    QStringList layoutEvents;
    QObject::connect(model,
                     &QAbstractItemModel::layoutAboutToBeChanged,
                     this,
                     [&](const QList<QPersistentModelIndex> &,
                         QAbstractItemModel::LayoutChangeHint) { layoutEvents.push_back("about"); });
    QObject::connect(model,
                     &QAbstractItemModel::layoutChanged,
                     this,
                     [&](const QList<QPersistentModelIndex> &,
                         QAbstractItemModel::LayoutChangeHint) {
                         layoutEvents.push_back("changed");
                     });
    QSignalSpy layoutAboutToChange(model, &QAbstractItemModel::layoutAboutToBeChanged);
    QSignalSpy layoutChanged(model, &QAbstractItemModel::layoutChanged);

    model->sort(0, Qt::AscendingOrder);
    QCOMPARE(layoutAboutToChange.count(), 1);
    QCOMPARE(layoutChanged.count(), 1);
    QCOMPARE(layoutEvents, QStringList({"about", "changed"}));
}

void ItemsModelTest::selectionSurvivesSort()
{
    BuyoutManagerFixture buyoutFixture;
    const ItemLocation firstTab = makeTestStashLocation("stash-a", "Alpha Tab", 0);
    buyoutFixture.manager->SetStashTabLocations({firstTab});

    Items items;
    items.push_back(makeModelItem("alpha-2", "Zulu Bite", "Vaal Axe", firstTab));
    items.push_back(makeModelItem("alpha-1", "Alpha Bite", "Copper Sword", firstTab));
    items.push_back(makeModelItem("alpha-3", "Mid Bite", "Iron Hammer", firstTab));
    items.push_back(makeModelItem("alpha-4", "Omega Bite", "Steel Dagger", firstTab));
    items.push_back(makeModelItem("alpha-5", "Beta Bite", "Bronze Mace", firstTab));

    QTreeView view;
    FilterCatalog catalog({});
    Search search(*buyoutFixture.manager, "Model", catalog);
    search.FilterItems(items);
    view.setModel(&search.model());

    auto *model = &search.model();

    const QModelIndex bucket0 = model->index(0, 0);
    QCOMPARE(model->rowCount(bucket0), 5);

    // Only materialized buckets sort (D2): mark the bucket expanded the way the
    // view's expand signal would, so the view-wide sorts below reach it.
    model->OnBucketExpanded(0);

    // Sort one way first so the opposite re-sort below is guaranteed to
    // reorder rows regardless of fixture insertion order; a no-op sort would
    // make the remap assertion vacuous. (This test asserts only that the
    // arrangement changes; sortDirectionMatchesOrder pins which direction
    // each order enum produces.)
    model->sort(0, Qt::DescendingOrder);
    const QString first_before = model->index(0, 0, bucket0).data().toString();

    // Select rows 0-2 as one range, like a user shift-clicking three items.
    // The selection model tracks multi-row ranges with persistent indexes it
    // creates during layoutAboutToBeChanged; the model must remap them.
    const QItemSelection range(model->index(0, 0, bucket0), model->index(2, 0, bucket0));
    view.selectionModel()->select(range,
                                  QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    QStringList selected_before;
    for (const QModelIndex &idx : view.selectionModel()->selectedRows()) {
        selected_before << model->data(idx).toString();
    }
    selected_before.sort();
    QCOMPARE(selected_before.size(), 3);

    // Re-sort in the opposite order; the selection should follow the items.
    model->sort(0, Qt::AscendingOrder);
    QVERIFY(model->index(0, 0, bucket0).data().toString() != first_before);

    QStringList selected_after;
    for (const QModelIndex &idx : view.selectionModel()->selectedRows()) {
        selected_after << model->data(idx).toString();
    }
    selected_after.sort();
    QCOMPARE(selected_after, selected_before);
}

// F34: the Qt sort-order enums must produce the arrangement they name, so
// the header's sort indicator points the way the rows actually run.
void ItemsModelTest::sortDirectionMatchesOrder()
{
    BuyoutManagerFixture buyoutFixture;
    const ItemLocation firstTab = makeTestStashLocation("stash-a", "Alpha Tab", 0);
    buyoutFixture.manager->SetStashTabLocations({firstTab});

    Items items;
    items.push_back(makeModelItem("alpha-2", "Zulu Bite", "Vaal Axe", firstTab));
    items.push_back(makeModelItem("alpha-1", "Alpha Bite", "Copper Sword", firstTab));
    items.push_back(makeModelItem("alpha-3", "Mid Bite", "Iron Hammer", firstTab));

    FilterCatalog catalog({});
    Search search(*buyoutFixture.manager, "Model", catalog);
    search.FilterItems(items);
    auto *model = &search.model();
    const QModelIndex bucket0 = model->index(0, 0);
    QCOMPARE(model->rowCount(bucket0), 3);

    // Only materialized buckets sort (D2): materialize the bucket as the view's
    // expand signal would.
    model->OnBucketExpanded(0);

    const auto rowNames = [&]() {
        QStringList names;
        for (int row = 0; row < model->rowCount(bucket0); ++row) {
            names << model->index(row, 0, bucket0).data().toString();
        }
        return names;
    };

    model->sort(0, Qt::AscendingOrder);
    const QStringList ascending = rowNames();
    QStringList expected = ascending;
    std::sort(expected.begin(), expected.end());
    QCOMPARE(ascending, expected);

    model->sort(0, Qt::DescendingOrder);
    const QStringList descending = rowNames();
    std::reverse(expected.begin(), expected.end());
    QCOMPARE(descending, expected);
}

// Folder-tree D4: bucket row -> header index and model index -> (bucket row,
// item row) round-trip for every header and every item, in both view modes,
// and reject what is not this model's.
void ItemsModelTest::bucketRowConversionsRoundTrip()
{
    BuyoutManagerFixture buyoutFixture;
    const ItemLocation firstTab = makeTestStashLocation("stash-a", "Alpha Tab", 0);
    const ItemLocation emptyTab = makeTestStashLocation("stash-e", "Empty Tab", 1);
    const ItemLocation secondTab = makeTestStashLocation("stash-b", "Beta Tab", 2);
    buyoutFixture.manager->SetStashTabLocations({firstTab, emptyTab, secondTab});

    Items items;
    items.push_back(makeModelItem("alpha-1", "Alpha Bite", "Copper Sword", firstTab));
    items.push_back(makeModelItem("alpha-2", "Zulu Bite", "Vaal Axe", firstTab));
    items.push_back(makeModelItem("beta-1", "Beta Guard", "Copper Shield", secondTab));

    FilterCatalog catalog({});
    Search search(*buyoutFixture.manager, "Model", catalog);
    search.FilterItems(items);
    auto &model = search.model();

    const auto checkMode = [&]() {
        int headers = 0;
        int rows = 0;
        for (int bucket_row = 0; bucket_row < static_cast<int>(search.buckets().size());
             ++bucket_row) {
            const QModelIndex header = model.BucketIndex(bucket_row);
            QVERIFY(header.isValid());
            QCOMPARE(header.data().toString(), model.data(header).toString());
            const auto located = model.Locate(header);
            QCOMPARE(located.bucket_row, bucket_row);
            QCOMPARE(located.item_row, -1);
            QVERIFY(located.isBucket());
            QCOMPARE(model.BucketIndex(bucket_row, 2).column(), 2);
            QCOMPARE(model.BucketIndex(bucket_row, 2).row(), header.row());
            ++headers;
            for (int item_row = 0; item_row < model.rowCount(header); ++item_row) {
                const QModelIndex item = model.index(item_row, 1, header);
                const auto located_item = model.Locate(item);
                QCOMPARE(located_item.bucket_row, bucket_row);
                QCOMPARE(located_item.item_row, item_row);
                QVERIFY(located_item.isItem());
                ++rows;
            }
        }
        QCOMPARE(headers, static_cast<int>(search.buckets().size()));
        QCOMPARE(rows, static_cast<int>(search.items().size()));
        QVERIFY(!model.BucketIndex(-1).isValid());
        QVERIFY(!model.BucketIndex(static_cast<int>(search.buckets().size())).isValid());
        QCOMPARE(model.Locate(QModelIndex()).bucket_row, -1);
        QVERIFY(!model.Locate(QModelIndex()).isBucket());
        QVERIFY(!model.Locate(QModelIndex()).isItem());
    };
    checkMode();
    QCOMPARE(static_cast<int>(search.buckets().size()), 3);

    search.SetViewMode(Search::ViewMode::ByItem);
    checkMode();
    QCOMPARE(static_cast<int>(search.buckets().size()), 1);

    // An index from another model is never located.
    FilterCatalog other_catalog({});
    Search other(*buyoutFixture.manager, "Other", other_catalog);
    other.FilterItems(items);
    QCOMPARE(model.Locate(other.model().index(0, 0)).bucket_row, -1);
}

// One before the first and one after the last, for columns and for bucket rows:
// each is refused without a fault, and the last one is still there.
void ItemsModelTest::rowsAndColumnsPastTheEdgesAnswerNothing()
{
    BuyoutManagerFixture buyoutFixture;
    const ItemLocation tab = makeTestStashLocation("stash-a", "Alpha Tab", 0);
    buyoutFixture.manager->SetStashTabLocations({tab});

    FilterCatalog catalog({});
    Search search(*buyoutFixture.manager, "Model", catalog);
    search.FilterItems({makeModelItem("alpha-1", "Alpha Bite", "Copper Sword", tab)});
    auto &model = search.model();
    model.sort(0, Qt::AscendingOrder);
    search.MarkBucketExpanded(0);
    BuyoutChangeSet everything;
    everything.everything = true;

    const int columns = model.columnCount();
    QVERIFY(model.headerData(columns - 1, Qt::Horizontal, Qt::DisplayRole).isValid());
    QVERIFY(model.BucketIndex(0, columns - 1).isValid());
    QSignalSpy layoutChanged(&model, &QAbstractItemModel::layoutChanged);
    for (const int column : {-1, columns}) {
        QVERIFY(!model.headerData(column, Qt::Horizontal, Qt::DisplayRole).isValid());
        QVERIFY(!model.BucketIndex(0, column).isValid());
        model.sort(column, Qt::DescendingOrder);
        QCOMPARE(model.GetSortColumn(), 0);
        QCOMPARE(model.GetSortOrder(), Qt::AscendingOrder);
        search.InvalidateAllOrder();
        search.Sort(column, Qt::AscendingOrder);
        search.SortBucket(0, column, Qt::AscendingOrder);
        QVERIFY(!search.bucket(0).sorted());
        QVERIFY(search.InvalidateBuyoutOrder(everything, column).empty());
    }
    QCOMPARE(layoutChanged.count(), 0);

    const int rows = static_cast<int>(search.buckets().size());
    QCOMPARE(rows, 1);
    QCOMPARE(search.parentBucketRow(0), -1);
    QCOMPARE(search.rowInParent(0), 0);
    QCOMPARE(search.childBucketRow(-1, 0), 0);
    for (const int row : {-1, rows}) {
        QVERIFY(!search.has_bucket(row));
        QVERIFY(!search.isFolderBucket(row));
        QCOMPARE(search.parentBucketRow(row), -1);
        QCOMPARE(search.rowInParent(row), -1);
        QCOMPARE(search.childBucketRow(-1, row), -1);
        search.SortBucket(row, 0, Qt::AscendingOrder);
        search.MarkBucketCollapsed(row);
        search.MarkBucketExpanded(row);
    }
    // A parent of -1 is the top level.
    QCOMPARE(search.childBucketCount(-1), rows);
    QCOMPARE(search.childBucketCount(rows), 0);
    QVERIFY(search.bucket(0).expanded());
    QVERIFY(!search.bucket(0).sorted());
}

// #272: restoring the selection after a sort walks the sorted bucket once,
// whatever the number of selected rows. Under a vertical sort the
// selection model keeps one persistent index per selected row, so
// remapping each one by a search of the bucket cost (selected rows x
// bucket size).
void ItemsModelTest::sortRemapWalksEachBucketOnce()
{
    BuyoutManagerFixture buyoutFixture;
    const ItemLocation tab = makeTestStashLocation("stash-a", "Alpha Tab", 0);
    buyoutFixture.manager->SetStashTabLocations({tab});

    constexpr int kItems = 200;
    Items items;
    for (int n = 0; n < kItems; ++n) {
        items.push_back(makeModelItem(QString("item-%1").arg(n),
                                      QString("Bite %1").arg(n, 3, 10, QChar('0')),
                                      "Vaal Axe",
                                      tab));
    }

    QTreeView view;
    FilterCatalog catalog({});
    Search search(*buyoutFixture.manager, "Model", catalog);
    search.FilterItems(items);
    view.setModel(&search.model());
    auto *model = &search.model();
    model->OnBucketExpanded(0);
    model->sort(0, Qt::AscendingOrder);

    const QModelIndex bucket = model->index(0, 0);
    QCOMPARE(model->rowCount(bucket), kItems);
    // All rows but the last: a selection of the whole table takes a
    // shortcut in QItemSelectionModel that keeps no persistent indexes.
    constexpr int kSelected = kItems - 1;
    view.selectionModel()->select(QItemSelection(model->index(0, 0, bucket),
                                                 model->index(kSelected - 1, 0, bucket)),
                                  QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    const QString first_before = model->index(0, 0, bucket).data().toString();

    auto &probes = ModelProbes::instance();
    probes.reset();
    probes.enabled = true;
    model->sort(0, Qt::DescendingOrder);
    probes.enabled = false;

    QVERIFY(model->index(0, 0, bucket).data().toString() != first_before);
    QCOMPARE(view.selectionModel()->selectedRows().size(), kSelected);
    QVERIFY(!view.selectionModel()->isRowSelected(0, bucket)); // the unselected item moved first
    // One walk of the bucket, plus one lookup per persistent index.
    const std::int64_t bound = kItems + kSelected;
    QVERIFY2(probes.sort_remap_steps <= bound,
             qPrintable(QString("%1 steps, bound %2").arg(probes.sort_remap_steps).arg(bound)));
    probes.reset();
}

// #272: finding an item's row in By-Tab looks in its own bucket, found by
// its stable key, instead of testing every bucket.
void ItemsModelTest::indexLooksInTheItemsBucketOnly()
{
    BuyoutManagerFixture buyoutFixture;
    constexpr int kTabs = 100;
    Items items;
    std::vector<ItemLocation> tabs;
    for (int n = 0; n < kTabs; ++n) {
        tabs.push_back(makeTestStashLocation(QString("stash-%1").arg(n),
                                             QString("Tab %1").arg(n),
                                             static_cast<unsigned>(n)));
        items.push_back(makeModelItem(QString("item-%1").arg(n), "Bite", "Vaal Axe", tabs.back()));
    }
    buyoutFixture.manager->SetStashTabLocations(tabs);

    FilterCatalog catalog({});
    Search search(*buyoutFixture.manager, "Model", catalog);
    search.FilterItems(items);

    auto &probes = ModelProbes::instance();
    probes.reset();
    probes.enabled = true;
    const QModelIndex found = search.index(items.back());
    probes.enabled = false;

    QVERIFY(found.isValid());
    QCOMPARE(found.data().toString(), QString("Bite Vaal Axe"));
    QCOMPARE(found.parent().data().toString(), tabs.back().GetHeader());
    // The item's bucket holds one item.
    QVERIFY2(probes.index_lookup_steps <= 1, qPrintable(QString::number(probes.index_lookup_steps)));
    probes.reset();
}

// A tab's header is drawn on the tab's colour, in black on a light one and
// in white on a dark one.
void ItemsModelTest::tabHeaderTextIsReadableOnTheTabsColour()
{
    BuyoutManagerFixture buyoutFixture;
    const auto coloured = [](const QString &id, unsigned index, const QString &colour) {
        poe::StashTab stash;
        stash.id = id;
        stash.name = id;
        stash.type = "PremiumStash";
        stash.index = index;
        stash.metadata.colour = colour;
        return ItemLocation(stash);
    };
    const ItemLocation light = coloured("light", 0, "ffd500");
    const ItemLocation dark = coloured("dark", 1, "638000");
    buyoutFixture.manager->SetStashTabLocations({light, dark});

    FilterCatalog catalog({});
    Search search(*buyoutFixture.manager, "Model", catalog);
    search.FilterItems({makeModelItem("item-a", "Bite", "Vaal Axe", light),
                        makeModelItem("item-b", "Bite", "Vaal Axe", dark)});

    const auto colours = [&search](int row) {
        const QModelIndex header = search.model().index(row, 0);
        return std::pair{header.data(Qt::BackgroundRole).value<QColor>(),
                         header.data(Qt::ForegroundRole).value<QColor>()};
    };
    QCOMPARE(colours(0), (std::pair{light.color(), QColor(Qt::black)}));
    QCOMPARE(colours(1), (std::pair{dark.color(), QColor(Qt::white)}));
}

ACQ_TEST_MAIN(ItemsModelTest)

#include "tst_itemsmodel.moc"
