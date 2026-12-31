// SPDX-License-Identifier: GPL-3.0-or-later
// Decisions: M3

#include <random>
#include <set>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTest>

#include <QTreeView>

#include <algorithm>
#include <iterator>
#include <memory>
#include <optional>
#include <variant>

#include "bucket.h"
#include "buyout.h"
#include "control/controltools.h"
#include "currency.h"
#include "filters/filterspec.h"
#include "filters/modsmatcher.h"
#include "gamedata.h"
#include "itemsfromwire.h"
#include "locationinventory.h"
#include "modelprobes.h"
#include "modtable.h"
#include "search.h"
#include "sourcekeyeditems.h"
#include "testfixtures.h"
#include "testsuite.h"
#include "util/json_readers.h"
#include "viewtranscript.h"

class SearchTest : public QObject
{
    Q_OBJECT

private slots:
    void bucketConstruction();
    void nameFilterMembership();
    void backgroundRefilterUsesOwnState();
    void backgroundBooleanRefilterUsesOwnState();
    void backgroundMinMaxRefilterUsesOwnState();
    // #268: the filters whose decision follows the prices are marked, as
    // columns are; a search reports one while it is active.
    void priceFiltersAreMarked();
    void tabChangeSkipsRefilterWhenStateIsUnchanged();
    void tabChangeRefiltersAfterStateChange();
    void probeCountersTrackRefilterAndSort();
    void sortAgreesWithComparingTwoItems();
    // #577: the tie-break orders by name, then id, in the worker's sort and
    // in a keyed sort alike.
    void tieBreakOrdersByNameThenId();
    // Items equal in the sorted column, name and id keep the order they had,
    // in each of the four sorts of items.
    void tiesKeepTheirOrder();
    // #269: the Inf column sorts by influence, through both the keyed sort
    // and the comparator, and still displays icons only.
    void aColumnOrdersNumbersRangesStacksAndTexts();
    void aReplacedSourceMergesIntoTheOrder();
    void influenceColumnSortsByInfluence();
    // #985: a column has its heading, which is the window's, and beside it
    // its key and kind in a row of the local control's `items`.
    void everyColumnHasAHeadingAndAKeyOfARow();
    void everyFilterHasAKeyInWords();
    // The final reconciliation is authoritative at the row grain (D3), which is
    // what licenses clearing the fail-safe dirty flag a skipped delta left
    // behind: the clause of `appliedDeltasLeaveActiveSearchClean` the
    // MainWindow fixture cannot reach, because the window has no way to skip a
    // delta.
    void reconciliationDischargesFailSafeDirtiness();
    // The reconciliation's diff is per stable key, not global pointer
    // membership. ApplyTabDelta can park an item under the delta anchor's
    // bucket even when the item's own location keys elsewhere (insertions
    // target the anchor); the reconciliation must move it home, never
    // retain-and-duplicate.
    void reconciliationRehomesWrongBucketRow();
    // #271: a mods row with no mod chosen leaves the search unfiltered.
    void blankModsRowLeavesSearchUnfiltered();
    void groupThatIsOffTakesNoPart();
    // #1003: a mod is summed by the ids of an item's lines.
    void aModIsSummedFromTheLinesOfAnItem_data();
    void aModIsSummedFromTheLinesOfAnItem();
    void aLineSeenFirstAfterTheSearchWasSetIsFound();
    void aDeltaReadsOnlyTheModLinesItBrought();
    void anItemIsFoundByItsIdWhereItIsShown();
    void aPriceReordersEveryTabThatHoldsTheId();
    // #418: a guardian's items show under their character.
    void containerItemsShowUnderTheirCharacterThroughADelta_data();
    void containerItemsShowUnderTheirCharacterThroughADelta();
};

template<typename Payload>
static qsizetype findFilterIndex(const FilterCatalog &catalog, const QString &caption)
{
    for (qsizetype index = 0; index < catalog.size(); ++index) {
        const auto &spec = catalog[index];
        if ((spec.caption == caption) && std::holds_alternative<Payload>(spec.payload)) {
            return index;
        }
    }
    return -1;
}

static std::shared_ptr<Item> makeSearchItem(const QString &id,
                                            const QString &name,
                                            const QString &typeLine,
                                            const ItemLocation &location,
                                            const QString &extraJson = {})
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
        "y": 0%4
    })json")
                                .arg(id, name, typeLine, extraJson)
                                .toUtf8();
    return std::make_shared<Item>(makeTestItem(json.constData(), location));
}

void SearchTest::priceFiltersAreMarked()
{
    BuyoutManagerFixture buyoutFixture;
    const FilterCatalog catalog = BuildFilterCatalog(*buyoutFixture.manager, emptyGameData());
    // Only a filter built from the BuyoutManager can read a price, and
    // those are built marked (filterspec.cpp); Priced is the one today.
    const qsizetype pricedIndex = findFilterIndex<BoolPayload>(catalog, "Priced");
    const qsizetype corruptedIndex = findFilterIndex<BoolPayload>(catalog, "Corrupted");
    QVERIFY(pricedIndex >= 0);
    QVERIFY(corruptedIndex >= 0);
    QCOMPARE(catalog.buyoutDependentIndices(), std::vector<qsizetype>{pricedIndex});

    Search search(*buyoutFixture.manager, "Marked", catalog);
    QVERIFY(!search.UsesBuyoutDependentFilter());
    search.setFilterState(corruptedIndex, BoolState{true});
    QVERIFY(!search.UsesBuyoutDependentFilter());
    search.setFilterState(pricedIndex, BoolState{true});
    QVERIFY(search.UsesBuyoutDependentFilter());
    search.setFilterState(pricedIndex, BoolState{false});
    QVERIFY(search.UsesBuyoutDependentFilter());
    search.setFilterState(pricedIndex, BoolState{});
    QVERIFY(!search.UsesBuyoutDependentFilter());
}

void SearchTest::bucketConstruction()
{
    BuyoutManagerFixture buyoutFixture;
    const ItemLocation firstTab = makeTestStashLocation("stash-a", "Alpha Tab", 0);
    const ItemLocation secondTab = makeTestStashLocation("stash-b", "Beta Tab", 1);
    const ItemLocation emptyTab = makeTestStashLocation("stash-empty", "Empty Tab", 2);
    buyoutFixture.manager->SetStashTabLocations({firstTab, secondTab, emptyTab});

    Items items;
    items.push_back(makeSearchItem("alpha-item", "Alpha Bite", "Vaal Axe", firstTab));
    items.push_back(makeSearchItem("beta-item", "Beta Guard", "Copper Shield", secondTab));

    const FilterCatalog catalog = BuildFilterCatalog(*buyoutFixture.manager, emptyGameData());
    Search search(*buyoutFixture.manager, "All", catalog);
    search.FilterItems(items);

    QCOMPARE(search.GetCaption(), "All [2]");
    QCOMPARE(search.buckets().size(), 3);
    QCOMPARE(search.buckets()[0].location().id(), firstTab.id());
    QCOMPARE(search.buckets()[0].items().size(), 1);
    QCOMPARE(search.buckets()[1].location().id(), secondTab.id());
    QCOMPARE(search.buckets()[1].items().size(), 1);
    QCOMPARE(search.buckets()[2].location().id(), emptyTab.id());
    QCOMPARE(search.buckets()[2].items().size(), 0);

    search.SetViewMode(Search::ViewMode::ByItem);
    QCOMPARE(search.buckets().size(), 1);
    QCOMPARE(search.buckets()[0].items().size(), 2);
}

void SearchTest::nameFilterMembership()
{
    BuyoutManagerFixture buyoutFixture;
    const ItemLocation firstTab = makeTestStashLocation("stash-a", "Alpha Tab", 0);
    const ItemLocation secondTab = makeTestStashLocation("stash-b", "Beta Tab", 1);
    const ItemLocation emptyTab = makeTestStashLocation("stash-empty", "Empty Tab", 2);
    buyoutFixture.manager->SetStashTabLocations({firstTab, secondTab, emptyTab});

    const FilterCatalog catalog = BuildFilterCatalog(*buyoutFixture.manager, emptyGameData());
    const qsizetype nameIndex = findFilterIndex<TextPayload>(catalog, "Name");
    QVERIFY(nameIndex >= 0);
    Search search(*buyoutFixture.manager, "Filtered", catalog);
    search.setFilterState(nameIndex, TextState{"alpha"});

    Items items;
    items.push_back(makeSearchItem("alpha-item", "Alpha Bite", "Vaal Axe", firstTab));
    items.push_back(makeSearchItem("beta-item", "Beta Guard", "Copper Shield", secondTab));

    search.FilterItems(items);

    QCOMPARE(search.GetCaption(), "Filtered [1]");
    QCOMPARE(search.buckets().size(), 1);
    QCOMPARE(search.buckets()[0].location().id(), firstTab.id());
    QCOMPARE(search.buckets()[0].items().size(), 1);
    QCOMPARE(search.buckets()[0].items()[0]->id(), "alpha-item");

    search.SetViewMode(Search::ViewMode::ByItem);
    QCOMPARE(search.buckets().size(), 1);
    QCOMPARE(search.buckets()[0].items().size(), 1);
    QCOMPARE(search.buckets()[0].items()[0]->id(), "alpha-item");
}

void SearchTest::backgroundRefilterUsesOwnState()
{
    BuyoutManagerFixture buyoutFixture;
    const ItemLocation firstTab = makeTestStashLocation("stash-a", "Alpha Tab", 0);
    const ItemLocation secondTab = makeTestStashLocation("stash-b", "Beta Tab", 1);
    buyoutFixture.manager->SetStashTabLocations({firstTab, secondTab});

    Items items;
    items.push_back(makeSearchItem("alpha-item", "Alpha Bite", "Vaal Axe", firstTab));
    items.push_back(makeSearchItem("beta-item", "Beta Guard", "Copper Shield", secondTab));

    const FilterCatalog catalog = BuildFilterCatalog(*buyoutFixture.manager, emptyGameData());
    const qsizetype nameIndex = findFilterIndex<TextPayload>(catalog, "Name");
    QVERIFY(nameIndex >= 0);
    Search background(*buyoutFixture.manager, "Background", catalog);
    background.setFilterState(nameIndex, TextState{"alpha"});
    // The current search leaves its name empty: under the old shared-activity
    // design that made the name filter inactive for every search, so the
    // background search's own query was skipped and it kept both items.
    Search current(*buyoutFixture.manager, "Current", catalog);
    background.FilterItems(items);

    // F33: a background search uses its own saved activity and query.
    QCOMPARE(background.GetCaption(), "Background [1]");
    QCOMPARE(background.items().size(), 1);
    QCOMPARE(background.items().front()->id(), "alpha-item");
}

void SearchTest::backgroundBooleanRefilterUsesOwnState()
{
    BuyoutManagerFixture buyoutFixture;
    const ItemLocation firstTab = makeTestStashLocation("stash-a", "Alpha Tab", 0);
    const ItemLocation secondTab = makeTestStashLocation("stash-b", "Beta Tab", 1);
    buyoutFixture.manager->SetStashTabLocations({firstTab, secondTab});

    Items items;
    items.push_back(makeSearchItem("corrupted-item",
                                   "Corrupted Bite",
                                   "Vaal Axe",
                                   firstTab,
                                   R"json(, "corrupted": true)json"));
    items.push_back(makeSearchItem("ordinary-item", "Ordinary Guard", "Copper Shield", secondTab));

    const FilterCatalog catalog = BuildFilterCatalog(*buyoutFixture.manager, emptyGameData());
    const qsizetype corruptedIndex = findFilterIndex<BoolPayload>(catalog, "Corrupted");
    QVERIFY(corruptedIndex >= 0);
    Search background(*buyoutFixture.manager, "Background", catalog);
    background.setFilterState(corruptedIndex, BoolState{true});
    Search current(*buyoutFixture.manager, "Current", catalog);
    current.setFilterState(corruptedIndex, BoolState{false});
    background.FilterItems(items);

    QCOMPARE(background.GetCaption(), "Background [1]");
    QCOMPARE(background.items().size(), 1);
    QCOMPARE(background.items().front()->id(), "corrupted-item");
}

void SearchTest::backgroundMinMaxRefilterUsesOwnState()
{
    BuyoutManagerFixture buyoutFixture;
    const ItemLocation firstTab = makeTestStashLocation("stash-a", "Alpha Tab", 0);
    const ItemLocation secondTab = makeTestStashLocation("stash-b", "Beta Tab", 1);
    buyoutFixture.manager->SetStashTabLocations({firstTab, secondTab});

    Items items;
    items.push_back(makeSearchItem("critical-item",
                                   "Critical Bite",
                                   "Vaal Axe",
                                   firstTab,
                                   R"json(,
        "properties": [
            {
                "displayMode": 0,
                "name": "Critical Strike Chance",
                "type": 12,
                "values": [["6.00%", 1]]
            }
        ])json"));
    items.push_back(makeSearchItem("ordinary-item", "Ordinary Guard", "Copper Shield", secondTab));

    const FilterCatalog catalog = BuildFilterCatalog(*buyoutFixture.manager, emptyGameData());
    const qsizetype critIndex = findFilterIndex<MinMaxPayload>(catalog, "Critical Chance");
    QVERIFY(critIndex >= 0);
    Search background(*buyoutFixture.manager, "Background", catalog);
    background.setFilterState(critIndex, MinMaxState{5.0, std::nullopt});
    // As above: the current search leaves both bounds empty, which is what made
    // the old shared activity flag drop the background search's own bounds.
    Search current(*buyoutFixture.manager, "Current", catalog);
    background.FilterItems(items);

    QCOMPARE(background.GetCaption(), "Background [1]");
    QCOMPARE(background.items().size(), 1);
    QCOMPARE(background.items().front()->id(), "critical-item");
}

// The TabChanged short-circuit is an optimization: switching tabs alone cannot
// change what a search matches, so it keeps its buckets.
void SearchTest::tabChangeSkipsRefilterWhenStateIsUnchanged()
{
    BuyoutManagerFixture buyoutFixture;
    const ItemLocation firstTab = makeTestStashLocation("stash-a", "Alpha Tab", 0);
    const ItemLocation secondTab = makeTestStashLocation("stash-b", "Beta Tab", 1);
    buyoutFixture.manager->SetStashTabLocations({firstTab, secondTab});

    Items items;
    items.push_back(makeSearchItem("alpha-item", "Alpha Bite", "Vaal Axe", firstTab));
    items.push_back(makeSearchItem("beta-item", "Beta Guard", "Copper Shield", secondTab));

    const FilterCatalog catalog = BuildFilterCatalog(*buyoutFixture.manager, emptyGameData());
    Search search(*buyoutFixture.manager, "Search", catalog);
    search.FilterItems(items);
    QCOMPARE(search.items().size(), 2);

    // Nothing changed, so a tab change must not re-run the filters: the new
    // item list is ignored entirely.
    Items moreItems = items;
    moreItems.push_back(makeSearchItem("gamma-item", "Gamma Blade", "Vaal Axe", firstTab));
    search.SetRefreshReason(Search::RefreshReason::TabChanged);
    search.FilterItems(moreItems);
    QCOMPARE(search.items().size(), 2);
}

// ...but a filter state edited while this search was in the background (the
// mods form writes through to the bound search) must force the refilter that
// the debounced refresh gave to whichever search was current when it fired.
void SearchTest::tabChangeRefiltersAfterStateChange()
{
    BuyoutManagerFixture buyoutFixture;
    const ItemLocation firstTab = makeTestStashLocation("stash-a", "Alpha Tab", 0);
    const ItemLocation secondTab = makeTestStashLocation("stash-b", "Beta Tab", 1);
    buyoutFixture.manager->SetStashTabLocations({firstTab, secondTab});

    Items items;
    items.push_back(makeSearchItem("alpha-item", "Alpha Bite", "Vaal Axe", firstTab));
    items.push_back(makeSearchItem("beta-item", "Beta Guard", "Copper Shield", secondTab));

    const FilterCatalog catalog = BuildFilterCatalog(*buyoutFixture.manager, emptyGameData());
    const qsizetype nameIndex = findFilterIndex<TextPayload>(catalog, "Name");
    QVERIFY(nameIndex >= 0);
    Search search(*buyoutFixture.manager, "Search", catalog);
    search.FilterItems(items);
    QCOMPARE(search.items().size(), 2);

    search.setFilterState(nameIndex, TextState{"alpha"});
    search.SetRefreshReason(Search::RefreshReason::TabChanged);
    search.FilterItems(items);

    QCOMPARE(search.GetCaption(), "Search [1]");
    QCOMPARE(search.items().size(), 1);
    QCOMPARE(search.items().front()->id(), "alpha-item");

    // The refilter clears the dirty flag: the short-circuit is back in force.
    Items moreItems = items;
    moreItems.push_back(makeSearchItem("gamma-item", "Alpha Blade", "Vaal Axe", firstTab));
    search.SetRefreshReason(Search::RefreshReason::TabChanged);
    search.FilterItems(moreItems);
    QCOMPARE(search.items().size(), 1);
}

// M3 D6: what the selection follows its item by. Of two rows with one id
// (M2 D6, "What is left") the first shown is found, and once its tab drops
// it, the other.
void SearchTest::anItemIsFoundByItsIdWhereItIsShown()
{
    BuyoutManagerFixture buyoutFixture;
    const ItemLocation first = makeTestStashLocation("stash-a", "Alpha Tab", 0);
    const ItemLocation second = makeTestStashLocation("stash-b", "Beta Tab", 1);
    buyoutFixture.manager->SetStashTabLocations({first, second});
    const FilterCatalog catalog = BuildFilterCatalog(*buyoutFixture.manager, emptyGameData());

    const auto in_second = makeSearchItem("twice", "Beta Bite", "Vaal Axe", second);
    const auto in_first = makeSearchItem("twice", "Alpha Bite", "Vaal Axe", first);
    const auto once = makeSearchItem("once", "Beta Guard", "Copper Shield", second);
    const auto nameless = makeSearchItem("", "No Id", "Copper Shield", second);
    Search search(*buyoutFixture.manager, "Found", catalog);
    search.FilterItems({in_second, in_first, once, nameless});

    QCOMPARE(search.visibleItemById("once"), once);
    QCOMPARE(search.visibleItemById("twice"), in_first);
    QVERIFY(!search.visibleItemById("nowhere"));
    QVERIFY(!search.visibleItemById(""));

    QVERIFY(search.ApplyTabDelta(first, {}).content_changed);
    QCOMPARE(search.visibleItemById("twice"), in_second);
    QCOMPARE(search.GetCaption(), "Found [3]");
}

// A price is an id's, so the order of each tab that shows the id is invalid
// after it changes, and of no other tab.
void SearchTest::aPriceReordersEveryTabThatHoldsTheId()
{
    BuyoutManagerFixture buyoutFixture;
    const std::vector<ItemLocation> tabs{makeTestStashLocation("stash-a", "Alpha Tab", 0),
                                         makeTestStashLocation("stash-b", "Beta Tab", 1),
                                         makeTestStashLocation("stash-c", "Gamma Tab", 2)};
    buyoutFixture.manager->SetStashTabLocations(tabs);
    const FilterCatalog catalog = BuildFilterCatalog(*buyoutFixture.manager, emptyGameData());
    Search search(*buyoutFixture.manager, "Priced", catalog);
    search.FilterItems({makeSearchItem("twice", "Alpha Bite", "Vaal Axe", tabs[0]),
                        makeSearchItem("other", "Beta Guard", "Copper Shield", tabs[1]),
                        makeSearchItem("twice", "Gamma Bite", "Vaal Axe", tabs[2])});
    int price_column = 0;
    while (!search.columns().at(price_column)->buyoutDependent()) {
        ++price_column;
    }
    search.model().sort(price_column, Qt::AscendingOrder);
    for (int row = 0; row < 3; ++row) {
        search.model().OnBucketExpanded(row);
        QVERIFY(search.bucket(row).sorted());
    }

    BuyoutChangeSet changes;
    changes.item_ids.insert("twice");
    QCOMPARE(search.InvalidateBuyoutOrder(changes, price_column), std::vector<int>({0, 2}));
    QVERIFY(search.bucket(1).sorted());
}

// The probe surface: refilter, model reset (with per-model
// attribution), bucket sort (with stable (type, id) attribution), and all three
// comparator implementations. Probes count nothing while disabled.
void SearchTest::probeCountersTrackRefilterAndSort()
{
    BuyoutManagerFixture buyoutFixture;
    const ItemLocation firstTab = makeTestStashLocation("stash-a", "Alpha Tab", 0);
    const ItemLocation secondTab = makeTestStashLocation("stash-b", "Beta Tab", 1);
    buyoutFixture.manager->SetStashTabLocations({firstTab, secondTab});

    Items items;
    items.push_back(makeSearchItem("alpha-item", "Alpha Bite", "Vaal Axe", firstTab));
    items.push_back(makeSearchItem("beta-item", "Beta Guard", "Copper Shield", secondTab));

    const FilterCatalog catalog = BuildFilterCatalog(*buyoutFixture.manager, emptyGameData());
    Search search(*buyoutFixture.manager, "Probed", catalog);

    auto &probes = ModelProbes::instance();

    // Disabled (the production default): sites count nothing.
    probes.reset();
    QVERIFY(!probes.enabled);
    search.FilterItems(items);
    QCOMPARE(probes.refilters, 0);
    QCOMPARE(probes.model_resets, 0);

    // Enabled: the same refilter counts (the gate only short-circuits
    // TabChanged, so this run does full work again).
    probes.enabled = true;
    search.FilterItems(items);
    QCOMPARE(probes.refilters, 1);
    QCOMPARE(probes.model_resets, 1);
    QCOMPARE(probes.model_resets_by_model[&search.model()], 1);
    QCOMPARE(probes.bucket_sorts, 0); // FilterItems never sorts

    // SetViewMode sorts the active buckets — here the By-Item flat bucket,
    // which reports the null location's stable key.
    search.SetViewMode(Search::ViewMode::ByItem);
    QCOMPARE(probes.bucket_sorts, 1);
    QCOMPARE(probes.bucket_sorts_by_location[LocationInventory::KeyFor(ItemLocation())], 1);
    QCOMPARE(probes.model_resets, 2);

    // The TabChanged gate skips clean searches: no refilter, no reset.
    search.SetRefreshReason(Search::RefreshReason::TabChanged);
    search.FilterItems(items);
    QCOMPARE(probes.refilters, 1);
    QCOMPARE(probes.model_resets, 2);

    // The batched-model-update site lives in MainWindow's batch response, which
    // this direct harness never reaches.
    QCOMPARE(probes.model_updates, 0);

    probes.enabled = false;
}

// Mixed-path item maker for the sort pins. An empty id yields an id-less item
// (m_uid stays empty); extraJson supplies the properties that steer
// Column::sortKey down its double / dash-range / slash-range / string paths.
static std::shared_ptr<Item> makeKeyedItem(const QString &id,
                                           const QString &name,
                                           const QString &typeLine,
                                           const ItemLocation &location,
                                           const QString &extraJson = {})
{
    const QString idJson = id.isEmpty() ? QString() : QString(R"json("id": "%1",)json").arg(id);
    const QByteArray json = QString(R"json({
        "baseType": "%3",
        "frameType": 2,
        "frameTypeId": "Rare",
        "h": 1,
        "icon": "https://web.poecdn.com/image/test.png",
        %1
        "identified": true,
        "ilvl": 1,
        "name": "%2",
        "typeLine": "%3",
        "verified": false,
        "w": 1,
        "x": 0,
        "y": 0%4
    })json")
                                .arg(idJson, name, typeLine, extraJson)
                                .toUtf8();
    return std::make_shared<Item>(makeTestItem(json.constData(), location));
}

static QString propertyJson(const QString &name, const QString &value)
{
    return QString(R"json(,
        "properties": [
            {"displayMode": 0, "name": "%1", "type": 6, "values": [["%2", 0]]}
        ])json")
        .arg(name, value);
}

// The mixed dataset the sort pins use: double path, dash range, slash
// range, string path, heavy ties on both column values and names, and
// id-less items, two of which tie on their name too.
static Items makeMixedSortItems(const ItemLocation &tab)
{
    Items items;
    // Double path (Quality is stored stripped: "+20%" -> "20").
    items.push_back(
        makeKeyedItem("q20", "Gloom Bite", "Vaal Axe", tab, propertyJson("Quality", "+20%")));
    items.push_back(
        makeKeyedItem("q7", "Iron Song", "Copper Shield", tab, propertyJson("Quality", "+7%")));
    // Heavy tie on the Quality column value (suffix decides).
    items.push_back(
        makeKeyedItem("q20b", "Storm Mark", "Vaal Axe", tab, propertyJson("Quality", "+20%")));
    // Dash range: mean of the bounds.
    items.push_back(
        makeKeyedItem("pd1", "Dread Roar", "Sword", tab, propertyJson("Physical Damage", "12-24")));
    items.push_back(
        makeKeyedItem("pd2", "Sacred Whorl", "Sword", tab, propertyJson("Physical Damage", "30-50")));
    // Slash range: (PrettyName, first value).
    items.push_back(
        makeKeyedItem("st1", "Whisper Card", "Card", tab, propertyJson("Stack Size", "10/20")));
    items.push_back(
        makeKeyedItem("st2", "Ancient Card", "Card", tab, propertyJson("Stack Size", "5/40")));
    // String path: a property value neither regex matches.
    items.push_back(
        makeKeyedItem("txt", "Hollow Grasp", "Wand", tab, propertyJson("Armour", "N/A")));
    // Plain items (every property column empty -> string path on "").
    items.push_back(makeKeyedItem("plain1", "Frozen Pledge", "Amulet", tab));
    items.push_back(makeKeyedItem("plain2", "", "Belt", tab));
    // Name ties: identical PrettyName, distinct uids.
    items.push_back(makeKeyedItem("twin-a", "Twin Ward", "Dagger", tab));
    items.push_back(makeKeyedItem("twin-b", "Twin Ward", "Dagger", tab));
    items.push_back(makeKeyedItem("twin-c", "Twin Ward", "Dagger", tab));
    // Id-less items tying on PrettyName: nothing in the tie-break separates
    // them, so they keep this order in every column that shows them alike.
    items.push_back(
        makeKeyedItem("", "Nameless Twin", "Claw", tab, propertyJson("Evasion Rating", "31")));
    items.push_back(
        makeKeyedItem("", "Nameless Twin", "Claw", tab, propertyJson("Evasion Rating", "77")));
    // Name ties that arrive against the order of their ids: two ids, and an
    // id against none.
    items.push_back(makeKeyedItem("cross-b", "Mirror Ward", "Dagger", tab));
    items.push_back(makeKeyedItem("cross-a", "Mirror Ward", "Dagger", tab));
    items.push_back(makeKeyedItem("twin-z", "Twin Ward", "Dagger", tab));
    items.push_back(makeKeyedItem("", "Twin Ward", "Dagger", tab));
    return items;
}

// For every column, the keyed Bucket::Sort of the mixed dataset is identical to
// a direct Column::before sort (D5), both directions.
void SearchTest::sortAgreesWithComparingTwoItems()
{
    BuyoutManagerFixture buyoutFixture;
    const ItemLocation tab = makeTestStashLocation("stash-keys", "Keyed Tab", 0);
    buyoutFixture.manager->SetStashTabLocations({tab});

    const Items items = makeMixedSortItems(tab);

    // Buyout variety for the Price and Date columns: distinct currencies,
    // values, and timestamps, plus items left at the default (no buyout).
    buyoutFixture.manager->Set(*items[0], makeChaosBuyout(9.0));
    buyoutFixture.manager->Set(*items[1], makeChaosBuyout(2.5));
    buyoutFixture.manager->Set(*items[3],
                               Buyout(1.0,
                                      Buyout::BUYOUT_TYPE_BUYOUT,
                                      Currency::CURRENCY_EXALTED_ORB,
                                      QDateTime::fromSecsSinceEpoch(1700000000)));
    buyoutFixture.manager->Set(*items[5],
                               Buyout(9.0,
                                      Buyout::BUYOUT_TYPE_BUYOUT,
                                      Currency::CURRENCY_CHAOS_ORB,
                                      QDateTime::fromSecsSinceEpoch(1600000000)));

    const FilterCatalog catalog = BuildFilterCatalog(*buyoutFixture.manager, emptyGameData());
    Search search(*buyoutFixture.manager, "Keyed", catalog);
    const auto &columns = search.columns();
    QVERIFY(!columns.empty());

    for (size_t column_index = 0; column_index < columns.size(); ++column_index) {
        const Column &column = *columns[column_index];
        for (const Qt::SortOrder order : {Qt::AscendingOrder, Qt::DescendingOrder}) {
            Bucket bucket(tab);
            bucket.AddItems(items);
            bucket.Sort(column, order);

            Items expected = items;
            std::stable_sort(expected.begin(),
                             expected.end(),
                             [&column, order](const auto &lhs, const auto &rhs) {
                                 return column.before(*lhs, *rhs, order);
                             });

            const bool same_order = bucket.items() == expected;
            if (!same_order) {
                qWarning("column %zu (%s), order %d",
                         column_index,
                         qPrintable(column.name()),
                         static_cast<int>(order));
            }
            QVERIFY(same_order);
        }
    }
}

// What each shape of a cell is sorted by (Column::sortKey), as an order written
// out here.
void SearchTest::aColumnOrdersNumbersRangesStacksAndTexts()
{
    BuyoutManagerFixture buyoutFixture;
    const ItemLocation tab = makeTestStashLocation("stash-cells", "Cells", 0);
    const std::vector<std::pair<QString, QString>> cells{
        {"9", "nine"},
        {"100", "hundred"},
        {"12-24", "range18"},
        {"17.5", "seventeen"},
        {"0", "zero"},
        {"N/A", "text"},
        {"5/40", "stack5"},
        {"10/20", "stack10"},
        {"1,234", "comma"},
        {"3-", "open"},
        {"1/2/3", "three"},
    };
    Items items;
    for (const auto &[value, id] : cells) {
        // The stacks are all of one name, which their order begins with.
        items.push_back(makeKeyedItem(id, "Mirror", "Card", tab, propertyJson("Armour", value)));
    }
    items.push_back(makeKeyedItem("empty", "Mirror", "Card", tab));

    const FilterCatalog catalog = BuildFilterCatalog(*buyoutFixture.manager, emptyGameData());
    Search search(*buyoutFixture.manager, "Cells", catalog);
    const auto armour = std::ranges::find(search.columns(), QString("armour"), &Column::rowKey);
    QVERIFY(armour != search.columns().end());

    (*armour)->sort(items, Qt::AscendingOrder);
    QStringList ids;
    for (const auto &item : items) {
        ids.push_back(item->id());
    }
    QCOMPARE(ids,
             QStringList({"zero",
                          "empty",
                          "comma",
                          "three",
                          "open",
                          "stack5",
                          "stack10",
                          "text",
                          "nine",
                          "seventeen",
                          "range18",
                          "hundred"}));
}

// The By-Item bucket's replace gives what a full sort of the same items gives,
// wherever the removed rows and the arrivals fall among the others (M3 D4).
void SearchTest::aReplacedSourceMergesIntoTheOrder()
{
    BuyoutManagerFixture buyoutFixture;
    const ItemLocation tab = makeTestStashLocation("stash-merge", "Merge", 0);
    const FilterCatalog catalog = BuildFilterCatalog(*buyoutFixture.manager, emptyGameData());
    Search search(*buyoutFixture.manager, "Merge", catalog);
    const Column &name = *search.columns().front();

    std::mt19937 random(1003);
    const auto below = [&random](unsigned limit) { return static_cast<int>(random() % limit); };
    Items all;
    for (int n = 0; n < 60; ++n) {
        const QString id = QString("item-%1").arg(n, 2, 10, QChar('0'));
        all.push_back(makeKeyedItem(id, QString(QChar('A' + below(26))), "Ring", tab));
    }
    for (int round = 0; round < 40; ++round) {
        // Each item is a row that stays, a row that leaves, or an arrival.
        Items rows;
        Items arrivals;
        Items expected;
        std::set<const Item *> leaving;
        for (const auto &item : all) {
            const int part = below(3);
            (part == 2 ? arrivals : rows).push_back(item);
            if (part == 1) {
                leaving.insert(item.get());
            } else {
                expected.push_back(item);
            }
        }
        const Qt::SortOrder order = (round % 2) ? Qt::DescendingOrder : Qt::AscendingOrder;
        Bucket bucket(tab);
        bucket.AddItems(rows);
        bucket.Sort(name, order);
        bucket.ReplaceSourceRows([&leaving](const Item &item) { return leaving.contains(&item); },
                                 arrivals,
                                 &name,
                                 order,
                                 [](int, int) {},
                                 [] {},
                                 [](int, int) {},
                                 [] {});
        name.sort(expected, order);
        QVERIFY2(bucket.items() == expected, qPrintable(QString("round %1").arg(round)));
    }
}

void SearchTest::influenceColumnSortsByInfluence()
{
    BuyoutManagerFixture buyoutFixture;
    const ItemLocation tab = makeTestStashLocation("stash-inf", "Inf Tab", 0);
    buyoutFixture.manager->SetStashTabLocations({tab});

    // Names in a different order from the influences, so a column that
    // falls back to the name cannot produce the expected order.
    Items items;
    items.push_back(makeKeyedItem("none", "Alpha Ward", "Belt", tab));
    items.push_back(makeKeyedItem("shaper",
                                  "Bravo Ward",
                                  "Belt",
                                  tab,
                                  R"json(, "influences": {"shaper": true})json"));
    items.push_back(makeKeyedItem("elder",
                                  "Charlie Ward",
                                  "Belt",
                                  tab,
                                  R"json(, "influences": {"elder": true})json"));
    items.push_back(makeKeyedItem("hunter-warlord",
                                  "Delta Ward",
                                  "Belt",
                                  tab,
                                  R"json(, "influences": {"hunter": true, "warlord": true})json"));

    const FilterCatalog catalog = BuildFilterCatalog(*buyoutFixture.manager, emptyGameData());
    Search search(*buyoutFixture.manager, "Inf", catalog);
    const Column *inf = nullptr;
    for (const auto &column : search.columns()) {
        if (column->name() == "Inf") {
            inf = column.get();
        }
    }
    QVERIFY(inf);

    // The cell shows the influence icons and no text.
    QVERIFY(inf->value(*items[1]).toString().isEmpty());

    const QStringList expected{"none", "elder", "hunter-warlord", "shaper"};

    Bucket bucket(tab);
    bucket.AddItems(items);
    bucket.Sort(*inf, Qt::AscendingOrder);
    QStringList keyed;
    for (const auto &item : bucket.items()) {
        keyed.push_back(item->id());
    }
    QCOMPARE(keyed, expected);

    Items byComparator = items;
    std::sort(byComparator.begin(), byComparator.end(), [inf](const auto &lhs, const auto &rhs) {
        return inf->before(*lhs, *rhs, Qt::AscendingOrder);
    });
    QStringList compared;
    for (const auto &item : byComparator) {
        compared.push_back(item->id());
    }
    QCOMPARE(compared, expected);
}

// The columns of the item list, each as the window heads it and as a row of
// the local control's `items` names it (Column::rowKey, Column::rowKind;
// #985). The headings are the window's and are not to change with the keys.
// A column added to the list is a line here, and a key of a row at once
// (ItemRow, src/control), so the tool's help has to name it. A key is words
// in lower case joined by `_`, and none of the keys a row has from elsewhere,
// but for the column of the influences: it draws symbols, a row in full says
// them in words as `influences`, and the two are one thing under one key
// (#995).
void SearchTest::everyColumnHasAHeadingAndAKeyOfARow()
{
    BuyoutManagerFixture buyoutFixture;
    const FilterCatalog catalog = BuildFilterCatalog(*buyoutFixture.manager, emptyGameData());
    const Search search(*buyoutFixture.manager, "Columns", catalog);

    static const QRegularExpression words("^[a-z]+(_[a-z]+)*$");
    const QStringList of_a_row_already{"id",
                                       "place",
                                       "place_id",
                                       "container",
                                       "price_from",
                                       "rarity",
                                       "category",
                                       "text",
                                       "legacy",
                                       "influences",
                                       "mods"};
    const ControlTool *items = FindControlTool("items");
    QVERIFY(items);
    QStringList said;
    for (const auto &column : search.columns()) {
        const QString key = column->rowKey();
        QString kind;
        switch (column->rowKind()) {
        case Column::RowKind::Text:
            kind = "text";
            break;
        case Column::RowKind::Number:
            kind = "number";
            break;
        case Column::RowKind::Flag:
            kind = "flag";
            break;
        }
        said << QString("%1 | %2 | %3").arg(column->name(), key, kind);
        QVERIFY2(words.match(key).hasMatch(), qPrintable(key));
        QVERIFY2(!of_a_row_already.contains(key) || (column->name() == "Inf"), qPrintable(key));
        // A column that is in no row is named in no help (ItemRow).
        if (!column->relativeToNow()) {
            QVERIFY2(items->description.contains(QString("`%1`").arg(key)),
                     qPrintable(QString("the help of `items` does not name `%1`").arg(key)));
        }
    }
    QCOMPARE(said,
             QStringList({
                 "Name | name | text",
                 "Price | price | text",
                 "Last Update | last_update | text",
                 "Q | quality | number",
                 "Stack | stack_size | number",
                 "Corr | corrupted | flag",
                 "Mast | crafted | flag",
                 "Ench | enchanted | flag",
                 "Inf | influences | text",
                 "PD | physical_damage | text",
                 "ED | elemental_damage | text",
                 " | elemental_damage | text",
                 " | elemental_damage | text",
                 "CD | chaos_damage | text",
                 "APS | attacks_per_second | number",
                 "DPS | dps | number",
                 "pDPS | physical_dps | number",
                 "eDPS | elemental_dps | number",
                 "cDPS | chaos_dps | number",
                 "Crit | crit_chance | number",
                 "Ar | armour | number",
                 "Ev | evasion | number",
                 "ES | energy_shield | number",
                 "B | block_chance | number",
                 "Lvl | gem_level | number",
                 "ilvl | item_level | number",
             }));
}

// The filters of the search form, each with the key a caller of the local
// control asks it under (FilterSpec::key, #998) and the id it is stored
// under. A filter added to the catalogue is a line here. A key is words in
// lower case joined by `_`, each key once, and none is an id, so that a name
// means one filter whichever of the two it is. Where a column of the item
// list has the key, a row of `items` says under it what the filter asks, and
// the two are of one kind: a number and a range, a flag and a flag, a text
// and a text, or a text and the flag that asks whether a row says it
// (`price`). What they say of every item is held together by the rule
// `shared-key` of tests/corpusrules.h.
void SearchTest::everyFilterHasAKeyInWords()
{
    BuyoutManagerFixture buyoutFixture;
    const FilterCatalog catalog = BuildFilterCatalog(*buyoutFixture.manager, emptyGameData());
    const Search search(*buyoutFixture.manager, "Keys", catalog);

    struct KindName
    {
        QString operator()(const TextPayload &) const { return "text"; }
        QString operator()(const ComboPayload &) const { return "list"; }
        QString operator()(const MinMaxPayload &) const { return "range"; }
        QString operator()(const BoolPayload &) const { return "flag"; }
        QString operator()(const SocketsPayload &) const { return "sockets"; }
        QString operator()(const ModsPayload &) const { return "mods"; }
    };
    static const QRegularExpression words("^[a-z]+(_[a-z]+)*$");
    QStringList said;
    QStringList keys;
    QStringList shared;
    for (const FilterSpec &spec : catalog) {
        const QString kind = std::visit(KindName{}, spec.payload);
        said << QString("%1 | %2 | %3").arg(spec.key, spec.id, kind);
        QVERIFY2(words.match(spec.key).hasMatch(), qPrintable(spec.id + ": " + spec.key));
        QVERIFY2(!keys.contains(spec.key), qPrintable(spec.key));
        keys << spec.key;
        QCOMPARE(catalog.indexOfKey(spec.key), catalog.indexOf(spec.id));
        QCOMPARE(catalog.indexOf(spec.key), -1);
        QCOMPARE(catalog.indexOfKey(spec.id), -1);
        for (const auto &column : search.columns()) {
            if (column->rowKey() != spec.key) {
                continue;
            }
            QString of_a_row;
            switch (column->rowKind()) {
            case Column::RowKind::Text:
                of_a_row = "text";
                break;
            case Column::RowKind::Number:
                of_a_row = "number";
                break;
            case Column::RowKind::Flag:
                of_a_row = "flag";
                break;
            }
            shared << QString("%1: %2, %3").arg(spec.key, of_a_row, kind);
        }
    }
    QCOMPARE(catalog.indexOfKey("item_levels"), -1);
    QCOMPARE(said,
             QStringList({
                 "place | acquisition.tab | text",
                 "name | acquisition.name | text",
                 "category | type_filters.category | list",
                 "rarity | type_filters.rarity | list",
                 "attacks_per_second | weapon_filters.aps | range",
                 "crit_chance | weapon_filters.crit | range",
                 "dps | weapon_filters.dps | range",
                 "physical_dps | weapon_filters.pdps | range",
                 "elemental_dps | weapon_filters.edps | range",
                 "chaos_dps | acquisition.cdps | range",
                 "armour | armour_filters.ar | range",
                 "evasion | armour_filters.ev | range",
                 "energy_shield | armour_filters.es | range",
                 "ward | armour_filters.ward | range",
                 "block_chance | armour_filters.block | range",
                 "sockets | socket_filters.sockets | sockets",
                 "links | socket_filters.links | sockets",
                 "required_level | req_filters.lvl | range",
                 "required_strength | req_filters.str | range",
                 "required_dexterity | req_filters.dex | range",
                 "required_intelligence | req_filters.int | range",
                 "map_tier | map_filters.map_tier | range",
                 "pack_size | map_filters.map_packsize | range",
                 "item_quantity | map_filters.map_iiq | range",
                 "item_rarity | map_filters.map_iir | range",
                 "atlas_drops | map_filters.map_bonus | range",
                 "area_level | map_filters.area_level | range",
                 "quality | misc_filters.quality | range",
                 "item_level | misc_filters.ilvl | range",
                 "gem_level | misc_filters.gem_level | range",
                 "fractured | misc_filters.fractured_item | flag",
                 "synthesised | misc_filters.synthesised_item | flag",
                 "searing_exarch | misc_filters.searing_item | flag",
                 "eater_of_worlds | misc_filters.tangled_item | flag",
                 "identified | misc_filters.identified | flag",
                 "corrupted | misc_filters.corrupted | flag",
                 "twice_corrupted | misc_filters.twice_corrupted | flag",
                 "mirrored | misc_filters.mirrored | flag",
                 "split | misc_filters.split | flag",
                 "crafted | misc_filters.crafted | flag",
                 "veiled | misc_filters.veiled | flag",
                 "stack_size | misc_filters.stack_size | range",
                 "alternate_art | misc_filters.alternate_art | flag",
                 "foulborn | misc_filters.mutated | flag",
                 "influenced | acquisition.influenced | flag",
                 "enchanted | acquisition.enchanted | flag",
                 "price | acquisition.priced | flag",
                 "guardian | acquisition.guardian | flag",
                 "wickerman | acquisition.wickerman | flag",
                 "skill | acquisition.skill | flag",
                 "legacy | acquisition.legacy | list",
                 "mods | acquisition.stats | mods",
             }));
    // The keys a column and a filter share, as `key: the column in a row,
    // the filter`.
    QCOMPARE(shared,
             QStringList({
                 "name: text, text",
                 "attacks_per_second: number, range",
                 "crit_chance: number, range",
                 "dps: number, range",
                 "physical_dps: number, range",
                 "elemental_dps: number, range",
                 "chaos_dps: number, range",
                 "armour: number, range",
                 "evasion: number, range",
                 "energy_shield: number, range",
                 "block_chance: number, range",
                 "quality: number, range",
                 "item_level: number, range",
                 "gem_level: number, range",
                 "corrupted: flag, flag",
                 "crafted: flag, flag",
                 "stack_size: number, range",
                 "enchanted: flag, flag",
                 "price: text, flag",
             }));
}

// The tie-break's order (M3 D5): name, then id. The items arrive in the
// opposite order, and the first two order the other way by id. Item::operator<
// (the worker's sort) and a keyed sort on a column every item ties on (Price,
// nothing priced) both give it.
void SearchTest::tieBreakOrdersByNameThenId()
{
    BuyoutManagerFixture buyoutFixture;
    const ItemLocation tab = makeTestStashLocation("stash-order", "Order Tab", 0);
    buyoutFixture.manager->SetStashTabLocations({tab});

    Items items;
    items.push_back(makeKeyedItem("z-last", "Alpha Ward", "Belt", tab));
    items.push_back(makeKeyedItem("a-first", "Beta Ward", "Belt", tab));
    items.push_back(makeKeyedItem("cross-a", "Mirror Ward", "Dagger", tab));
    items.push_back(makeKeyedItem("cross-b", "Mirror Ward", "Dagger", tab));
    items.push_back(makeKeyedItem("", "Twin Ward", "Dagger", tab));
    items.push_back(makeKeyedItem("twin-z", "Twin Ward", "Dagger", tab));
    std::reverse(items.begin(), items.end());
    const QStringList expected{"z-last", "a-first", "cross-a", "cross-b", "", "twin-z"};
    const auto ids = [](const Items &sorted) {
        QStringList result;
        for (const auto &item : sorted) {
            result.push_back(item->id());
        }
        return result;
    };

    Items compared = items;
    std::sort(compared.begin(), compared.end(), [](const auto &lhs, const auto &rhs) {
        return *lhs < *rhs;
    });
    QCOMPARE(ids(compared), expected);

    const FilterCatalog catalog = BuildFilterCatalog(*buyoutFixture.manager, emptyGameData());
    Search search(*buyoutFixture.manager, "Order", catalog);
    const Column &price_column = *search.columns()[1];
    QCOMPARE(price_column.name(), "Price");
    Bucket bucket(tab);
    bucket.AddItems(items);
    bucket.Sort(price_column, Qt::AscendingOrder);
    QCOMPARE(ids(bucket.items()), expected);
}

// Items equal in the sorted column, name and id: skills that weapons grant
// have no id (N44), so two of one name tie. They keep the order they had
// wherever items are sorted: in a bucket, among the arrivals of a delta in
// either view, and in the worker's snapshot.
void SearchTest::tiesKeepTheirOrder()
{
    BuyoutManagerFixture buyoutFixture;
    const ItemLocation tab = makeTestStashLocation("stash-ties", "Tie Tab", 0);
    buyoutFixture.manager->SetStashTabLocations({tab});
    LocationInventory inventory;
    inventory.ResetTo({tab});

    // Three names, interleaved, of twenty alike each. An unstable sort of a
    // few rows leaves ties alone by chance; this many it moves.
    const QStringList names{"Alpha Skill", "Bravo Skill", "Charlie Skill"};
    Items items;
    for (int n = 0; n < 60; ++n) {
        items.push_back(makeKeyedItem("", names[(n * 7) % 3], "Gem", tab));
    }
    const auto grouped = [&items](const QStringList &order) {
        Items result;
        for (const QString &name : order) {
            std::ranges::copy_if(items, std::back_inserter(result), [&name](const auto &item) {
                return item->name() == name;
            });
        }
        return result;
    };
    const Items ascending = grouped(names);
    const Items descending = grouped({names[2], names[1], names[0]});
    QCOMPARE(ascending.size(), items.size());

    const FilterCatalog catalog = BuildFilterCatalog(*buyoutFixture.manager, emptyGameData());

    // A bucket, sorted again and in the other direction.
    Search by_tab(*buyoutFixture.manager, "By tab", catalog, &inventory);
    const Column &name_column = *by_tab.columns()[0];
    Bucket bucket(tab);
    bucket.AddItems(items);
    for (int round = 0; round < 3; ++round) {
        bucket.Sort(name_column, Qt::AscendingOrder);
        QVERIFY(bucket.items() == ascending);
        bucket.Sort(name_column, Qt::AscendingOrder);
        QVERIFY(bucket.items() == ascending);
        bucket.Sort(name_column, Qt::DescendingOrder);
        QVERIFY(bucket.items() == descending);
    }

    // A delta into an expanded tab, and into the By-Item list. A search
    // starts sorted by name, descending.
    by_tab.FilterItems({});
    by_tab.model().OnBucketExpanded(0);
    QVERIFY(by_tab.ApplyTabDelta(tab, items).processed);
    QVERIFY(by_tab.buckets().front().items() == descending);

    Search by_item(*buyoutFixture.manager, "By item", catalog, &inventory);
    by_item.FilterItems({});
    by_item.SetViewMode(Search::ViewMode::ByItem);
    QVERIFY(by_item.ApplyTabDelta(tab, items).processed);
    QVERIFY(by_item.buckets().front().items() == descending);

    // The snapshot.
    SourceKeyedItems published;
    published.ResetTo(items);
    published.SortFlat([](const auto &a, const auto &b) { return *a < *b; });
    QVERIFY(published.Flat() == ascending);
}

void SearchTest::reconciliationDischargesFailSafeDirtiness()
{
    BuyoutManagerFixture buyoutFixture;
    const ItemLocation tabA = makeTestStashLocation("stash-a", "Alpha Tab", 0);
    const ItemLocation tabB = makeTestStashLocation("stash-b", "Beta Tab", 1);
    buyoutFixture.manager->SetStashTabLocations({tabA, tabB});
    LocationInventory inventory;
    inventory.ResetTo({tabA, tabB});

    const FilterCatalog catalog = BuildFilterCatalog(*buyoutFixture.manager, emptyGameData());
    Search search(*buyoutFixture.manager, "Search", catalog, &inventory);

    Items initial;
    initial.push_back(makeSearchItem("alpha-item", "Alpha Bite", "Vaal Axe", tabA));
    initial.push_back(makeSearchItem("beta-item", "Beta Guard", "Copper Shield", tabB));
    search.FilterItems(initial);
    QVERIFY(!search.itemsDirty());

    // A skipped delta (the fail-safe direction): the flag goes dirty and the
    // published state moves on without the model — tab A's content was
    // replaced, tab B was deleted, tab C was discovered.
    search.setItemsDirty(true);
    const ItemLocation tabC = makeTestStashLocation("stash-c", "Gamma Tab", 2);
    Items published;
    published.push_back(makeSearchItem("alpha-two", "Alpha Two", "Vaal Axe", tabA));
    buyoutFixture.manager->SetStashTabLocations({tabA, tabC});
    inventory.ResetTo({tabA, tabC});

    QSignalSpy resets(&search.model(), &QAbstractItemModel::modelReset);
    const auto result = search.ReconcileFinalSnapshot(published);

    // Authoritative at the row grain, via row operations only: the model
    // equals a fresh refilter of the published state, so the flag clears.
    QCOMPARE(resets.count(), 0);
    QVERIFY(result.content_changed);
    QVERIFY(!search.itemsDirty());
    QCOMPARE(search.GetCaption(), "Search [1]");
    const auto &buckets = search.buckets();
    QCOMPARE(buckets.size(), 2);
    QCOMPARE(buckets[0].location().id(), tabA.id());
    QCOMPARE(buckets[0].items().size(), 1);
    QCOMPARE(buckets[0].items()[0]->id(), "alpha-two");
    QCOMPARE(buckets[1].location().id(), tabC.id());
    QCOMPARE(buckets[1].items().size(), 0);

    // Clean again: a tab change refilters nothing.
    search.SetRefreshReason(Search::RefreshReason::TabChanged);
    search.FilterItems(published);
    QCOMPARE(resets.count(), 0);
}

void SearchTest::reconciliationRehomesWrongBucketRow()
{
    BuyoutManagerFixture buyoutFixture;
    const ItemLocation tabA = makeTestStashLocation("stash-a", "Alpha Tab", 0);
    const ItemLocation tabB = makeTestStashLocation("stash-b", "Beta Tab", 1);
    buyoutFixture.manager->SetStashTabLocations({tabA, tabB});
    LocationInventory inventory;
    inventory.ResetTo({tabA, tabB});

    const FilterCatalog catalog = BuildFilterCatalog(*buyoutFixture.manager, emptyGameData());
    Search search(*buyoutFixture.manager, "Search", catalog, &inventory);

    const auto alpha_item = makeSearchItem("alpha-item", "Alpha Bite", "Vaal Axe", tabA);
    const auto beta_item = makeSearchItem("beta-item", "Beta Guard", "Copper Shield", tabB);
    Items initial;
    initial.push_back(alpha_item);
    initial.push_back(beta_item);
    search.FilterItems(initial);

    // Fabricate the wrong-bucket state through the public delta API: the
    // arrival's own location keys to tab B, but ApplyTabDelta inserts
    // into the delta anchor's bucket — tab A.
    const auto wanderer = makeSearchItem("wanderer", "Wanderer", "Vaal Axe", tabB);
    const auto delta = search.ApplyTabDelta(tabA, {wanderer});
    QVERIFY(delta.processed);
    QCOMPARE(search.buckets()[0].location().id(), tabA.id());
    QCOMPARE(search.buckets()[0].items().size(), 1);
    QCOMPARE(search.buckets()[0].items()[0]->id(), "wanderer");

    // The snapshot publishes that same object (plus tab B's resident):
    // the per-key diff must re-home it — removed from A, inserted under
    // B, exactly one occurrence — via row operations.
    Items published;
    published.push_back(wanderer);
    published.push_back(beta_item);
    QSignalSpy resets(&search.model(), &QAbstractItemModel::modelReset);
    const auto result = search.ReconcileFinalSnapshot(published);
    QCOMPARE(resets.count(), 0);
    QVERIFY(result.content_changed);

    const auto &buckets = search.buckets();
    QCOMPARE(buckets.size(), 2);
    QCOMPARE(buckets[0].location().id(), tabA.id());
    QCOMPARE(buckets[0].items().size(), 0); // unfiltered: empty bucket row stays
    QCOMPARE(buckets[1].location().id(), tabB.id());
    QCOMPARE(buckets[1].items().size(), 2);
    int occurrences = 0;
    for (const auto &bucket : buckets) {
        for (const auto &item : bucket.items()) {
            occurrences += (item->id() == "wanderer") ? 1 : 0;
        }
    }
    QCOMPARE(occurrences, 1);
    QCOMPARE(search.GetCaption(), "Search [2]");
}

void SearchTest::blankModsRowLeavesSearchUnfiltered()
{
    BuyoutManagerFixture buyoutFixture;
    const ItemLocation firstTab = makeTestStashLocation("stash-a", "Alpha Tab", 0);
    const ItemLocation emptyTab = makeTestStashLocation("stash-empty", "Empty Tab", 1);
    buyoutFixture.manager->SetStashTabLocations({firstTab, emptyTab});

    Items items;
    items.push_back(makeSearchItem("alpha-item", "Alpha Bite", "Vaal Axe", firstTab));

    const FilterCatalog catalog = BuildFilterCatalog(*buyoutFixture.manager, emptyGameData());
    const qsizetype modsIndex = findFilterIndex<ModsPayload>(catalog, "Mods");
    QVERIFY(modsIndex >= 0);
    Search search(*buyoutFixture.manager, "Blank", catalog);
    search.setFilterState(modsIndex, ModsState{{StatGroup{StatGroupType::And, {ModRow{}}}}});
    search.FilterItems(items);

    // Unfiltered: the empty tab is still shown and buckets start collapsed.
    QCOMPARE(search.buckets().size(), 2);
    QCOMPARE(search.buckets()[1].location().id(), emptyTab.id());
    QVERIFY(!search.defaultExpanded());
}

// What an item has of a mod, by the name a row gives it: cases the samples of
// replies do not have (the rule of corpusrules.h asks those). The game data
// knows the totals and no other name, so a line that is no total's is filed
// under its own text, on an item that files such a line.
void SearchTest::aModIsSummedFromTheLinesOfAnItem_data()
{
    QTest::addColumn<QString>("lines");
    QTest::addColumn<bool>("gem");
    QTest::addColumn<QString>("name");
    QTest::addColumn<QString>("sum"); // "none" where the item lacks the mod

    const QString rarity = R"json(, "explicitMods": [
        {"description": "9% increased Rarity of Items found"}])json";
    QTest::newRow("an unknown line, under its own text")
        << rarity << false << "#% increased Rarity of Items found" << "9";
    QTest::newRow("and in a total")
        << rarity << false << "pseudo #% increased Rarity of Items found" << "9";
    QTest::newRow("on a gem, which does not file it")
        << rarity << true << "#% increased Rarity of Items found" << "none";
    QTest::newRow("nor under its source")
        << rarity << true << "explicit #% increased Rarity of Items found" << "none";
    QTest::newRow("and in a total all the same")
        << rarity << true << "pseudo #% increased Rarity of Items found" << "9";

    // The rule of a line's own text and that of the totals read it otherwise.
    const QString point = R"json(, "explicitMods": [{"description": "+.5% to Cold Resistance"}])json";
    QTest::newRow("a number read two ways, by its own text")
        << point << false << "+.#% to Cold Resistance" << "5";
    QTest::newRow("a number read two ways, in a total")
        << point << false << "+#% total to Cold Resistance" << "0.5";

    const QString twins = R"json(, "explicitMods": [
        {"description": "9% reduced Hiring Fee"}, {"description": "3% Reduced hiring fee"}])json";
    for (const char *name :
         {"#% reduced Hiring Fee", "#% Reduced hiring fee", "#% REDUCED HIRING FEE"}) {
        QTest::newRow(name) << twins << false << name << "12";
    }

    const QString sources = R"json(, "implicitMods": [{"description": "3% reduced Hiring Fee"}],
        "explicitMods": [{"description": "10% reduced Hiring Fee"},
                         {"description": "20% reduced Hiring Fee", "flags": {"crafted": true}}],
        "scourgeMods": ["40% reduced Hiring Fee"])json";
    QTest::newRow("of any source") << sources << false << "#% reduced Hiring Fee" << "73";
    QTest::newRow("implicit") << sources << false << "implicit #% reduced Hiring Fee" << "3";
    QTest::newRow("explicit") << sources << false << "explicit #% reduced Hiring Fee" << "30";
    QTest::newRow("crafted") << sources << false << "Crafted #% Reduced Hiring Fee" << "20";
    QTest::newRow("fractured") << sources << false << "fractured #% reduced Hiring Fee" << "none";

    // Summed by section and the scourge lines last, whatever order they came
    // in. Any other order ends in another last digit, which no item of the
    // samples would show.
    const QString fractions = R"json(, "scourgeMods": ["0.3% reduced Hiring Fee"],
        "explicitMods": [{"description": "0.1% reduced Hiring Fee"},
                         {"description": "0.2% reduced Hiring Fee"}])json";
    QTest::newRow("fractions, in the order of the lines")
        << fractions << false << "#% reduced Hiring Fee" << "0.60000000000000009";

    const QString flat = R"json(, "explicitMods": [{"description": "Cannot be Hired"}])json";
    QTest::newRow("a mod without a number is there") << flat << false << "Cannot be Hired" << "0";
    QTest::newRow("and another is not") << flat << false << "Cannot be Fired" << "none";

    // A name that begins with the word of a source is the name under that
    // source: the one line is filed under it as its text, the other as an
    // implicit.
    const QString word = R"json(, "implicitMods": [{"description": "Fee of 2 Hats"}],
        "explicitMods": [{"description": "implicit Fee of 5 Hats"}])json";
    QTest::newRow("a source in the text itself")
        << word << false << "Implicit Fee of # Hats" << "7";
    QTest::newRow("the name without it") << word << false << "Fee of # Hats" << "2";
}

void SearchTest::aModIsSummedFromTheLinesOfAnItem()
{
    QFETCH(QString, lines);
    QFETCH(bool, gem);
    QFETCH(QString, name);
    QFETCH(QString, sum);
    const auto data = GameData::Build({});
    const QByteArray json = QString(R"json({"baseType": "Hat", "frameType": %1, "h": 1, "icon": "",
        "id": "hat", "identified": true, "ilvl": 1, "name": "", "typeLine": "Hat",
        "verified": false, "w": 1%2})json")
                                .arg(QString::number(gem ? 4 : 2), lines)
                                .toUtf8();
    const Item item = makeTestItem(*data, json.constData(), makeTestStashLocation());
    const auto given = ModSum(name).of(item);
    QCOMPARE(given ? QString::number(*given, 'g', 17) : QString("none"), sum);
    // As the item's lines filed one by one have it.
    const ModTable filed = filedLineByLine(*data, item);
    const auto entry = filed.find(name);
    QCOMPARE(given, (entry != filed.end()) ? std::optional(entry->second) : std::nullopt);
}

// A search is set before a refresh brings a line no item had, and finds the
// item that has it; so does a sum that is asked for an item built after it
// was first asked, or for one of other game data.
void SearchTest::aLineSeenFirstAfterTheSearchWasSetIsFound()
{
    BuyoutManagerFixture buyoutFixture;
    const ItemLocation tab = makeTestStashLocation("stash-a", "Alpha Tab", 0);
    buyoutFixture.manager->SetStashTabLocations({tab});
    const FilterCatalog catalog = BuildFilterCatalog(*buyoutFixture.manager, emptyGameData());
    const qsizetype modsIndex = findFilterIndex<ModsPayload>(catalog, "Mods");
    const auto hat = [&tab](const QString &id, const QString &line) {
        return makeSearchItem(id,
                              id,
                              "Hat",
                              tab,
                              QString(R"json(, "explicitMods": [{"description": "%1"}])json")
                                  .arg(line));
    };

    const QString name = "Grants # Feathers to a late Hat";
    Search search(*buyoutFixture.manager, "Late", catalog);
    search.setFilterState(modsIndex,
                          ModsState{{StatGroup{StatGroupType::And, {ModRow{name, 5.0}}}}});
    search.FilterItems({hat("early", "Grants a late Hat nothing")});
    QCOMPARE(search.GetCaption(), "Late [0]");
    const auto late = hat("late", "Grants 6 Feathers to a late Hat");
    QVERIFY(search.ApplyTabDelta(tab, {late, hat("less", "Grants 4 Feathers to a late Hat")})
                .content_changed);
    QCOMPARE(search.GetCaption(), "Late [1]");
    QVERIFY(search.visibleItemById("late"));

    ModSum sum(name);
    QCOMPARE(sum.of(*late), std::optional(6.0));
    QCOMPARE(sum.of(*hat("later", "Grants 7 Feathers to a late Hat")), std::optional(7.0));
    const auto other_data = GameData::Build({});
    const Item other = makeTestItem(*other_data,
                                    R"json({"baseType": "Hat", "frameType": 2, "h": 1, "icon": "",
        "id": "other", "identified": true, "ilvl": 1, "name": "", "typeLine": "Hat",
        "verified": false, "w": 1,
        "explicitMods": [{"description": "Grants 8 Feathers to a late Hat"}]})json",
                                    tab);
    QCOMPARE(sum.of(other), std::optional(8.0));
    QCOMPARE(sum.of(*late), std::optional(6.0));
}

// A delta costs what it brings (M3 D3): the rows of the Mods filter read the
// lines that came with it, each for itself, and not those the session has
// seen before. One of the names here is on no item until the delta.
void SearchTest::aDeltaReadsOnlyTheModLinesItBrought()
{
    BuyoutManagerFixture buyoutFixture;
    const ItemLocation tab = makeTestStashLocation("stash-a", "Alpha Tab", 0);
    const ItemLocation other = makeTestStashLocation("stash-b", "Beta Tab", 1);
    buyoutFixture.manager->SetStashTabLocations({tab, other});
    const FilterCatalog catalog = BuildFilterCatalog(*buyoutFixture.manager, emptyGameData());
    const qsizetype modsIndex = findFilterIndex<ModsPayload>(catalog, "Mods");
    const auto hat = [](const ItemLocation &place, const QString &id, int buttons, int bells) {
        QString lines = QString(R"json({"description": "%1 Buttons on this Hat"})json").arg(buttons);
        if (bells > 0) {
            lines += QString(R"json(, {"description": "%1 Bells on this Hat"})json").arg(bells);
        }
        return makeSearchItem(id,
                              id,
                              "Hat",
                              place,
                              QString(R"json(, "explicitMods": [%1])json").arg(lines));
    };
    // At least 5 buttons, or at least 5 bells.
    const auto asking = [](double least) {
        return ModsState{{StatGroup{StatGroupType::Count,
                                    {ModRow{"# Buttons on this Hat", least},
                                     ModRow{"explicit # Bells on this Hat", least}},
                                    1.0}}};
    };
    const auto shown = [](const Search &search) {
        QStringList ids;
        for (const auto &item : search.items()) {
            ids << item->id();
        }
        ids.sort();
        return ids;
    };

    Search search(*buyoutFixture.manager, "Hats", catalog);
    search.setFilterState(modsIndex, asking(5));
    auto &probes = ModelProbes::instance();
    const auto counting = qScopeGuard([&probes] {
        probes.enabled = false;
        probes.reset();
    });
    probes.reset();
    probes.enabled = true;

    const Items first = {hat(tab, "four", 4, 0), hat(tab, "six", 6, 0)};
    search.FilterItems(first);
    QCOMPARE(shown(search), QStringList{"six"});
    const auto line_count = [&first] {
        return static_cast<std::int64_t>(first.front()->mod_line_table()->read().lineCount());
    };
    const std::int64_t before = line_count();
    QCOMPARE(probes.mod_lines_read, 2 * before);

    // Four lines nobody had, and one the first items have.
    Items arrivals = {hat(other, "bells", 1, 7), hat(other, "few", 4, 2)};
    arrivals.push_back(hat(other, "seven", 7, 0));
    const std::int64_t brought = line_count() - before;
    QCOMPARE(brought, std::int64_t(4));
    probes.reset();
    QVERIFY(search.ApplyTabDelta(other, arrivals).processed);
    QCOMPARE(shown(search), QStringList({"bells", "seven", "six"}));
    QCOMPARE(probes.mod_lines_read, 2 * brought);

    // Lines it has read already: nothing to read, in either kind of scan.
    probes.reset();
    QVERIFY(search.ApplyTabDelta(other, {arrivals.front()}).processed);
    search.ReconcileFinalSnapshot({first[0], first[1], arrivals.front()});
    search.FilterItems({first[0], first[1], arrivals.front()});
    QCOMPARE(shown(search), QStringList({"bells", "six"}));
    QCOMPARE(probes.mod_lines_read, 0);

    // Another state asks anew.
    search.setFilterState(modsIndex, asking(7));
    search.FilterItems({first[0], first[1], arrivals.front()});
    QCOMPARE(shown(search), QStringList{"bells"});
    QCOMPARE(probes.mod_lines_read, 2 * line_count());
}

// #784: the filters of a group that is off are no filters. A search with no
// other is unfiltered (M3 D2 rule 5), one with another is filtered by that
// one, and the states stay.
void SearchTest::groupThatIsOffTakesNoPart()
{
    BuyoutManagerFixture buyoutFixture;
    const ItemLocation firstTab = makeTestStashLocation("stash-a", "Alpha Tab", 0);
    const ItemLocation emptyTab = makeTestStashLocation("stash-empty", "Empty Tab", 1);
    buyoutFixture.manager->SetStashTabLocations({firstTab, emptyTab});
    Items items;
    items.push_back(makeSearchItem("alpha-item", "Alpha Bite", "Vaal Axe", firstTab));
    items.push_back(makeSearchItem("beta-item", "Beta Bite", "Vaal Axe", firstTab));

    const FilterCatalog catalog = BuildFilterCatalog(*buyoutFixture.manager, emptyGameData());
    const qsizetype pricedIndex = findFilterIndex<BoolPayload>(catalog, "Priced");
    const qsizetype nameIndex = findFilterIndex<TextPayload>(catalog, "Name");
    QVERIFY(pricedIndex >= 0);
    QVERIFY(nameIndex >= 0);
    Search search(*buyoutFixture.manager, "Off", catalog);
    search.setFilterState(pricedIndex, BoolState{true});
    search.FilterItems(items);
    QCOMPARE(search.GetCaption(), "Off [0]");
    QCOMPARE(search.buckets().size(), 0);

    // Off, by the refilter a tab change makes only when something changed.
    search.SetRefreshReason(Search::RefreshReason::TabChanged);
    search.setGroupsOff({FilterGroup::Misc});
    search.FilterItems(items);
    QCOMPARE(search.GetCaption(), "Off [2]");
    QCOMPARE(search.buckets().size(), 2);
    QVERIFY(!search.defaultExpanded());
    QVERIFY(search.MatchesActiveFilters(*items.front()));
    QVERIFY(!search.UsesBuyoutDependentFilter());
    QCOMPARE(std::get<BoolState>(search.filterStateAt(pricedIndex)), BoolState{true});

    // A filter of another group is in force as ever.
    search.setFilterState(nameIndex, TextState{"alpha"});
    search.FilterItems(items);
    QCOMPARE(search.GetCaption(), "Off [1]");
    QVERIFY(search.defaultExpanded());
    QVERIFY(!search.MatchesActiveFilters(*items.back()));

    search.setGroupsOff({});
    search.FilterItems(items);
    QCOMPARE(search.GetCaption(), "Off [0]");
    QVERIFY(search.UsesBuyoutDependentFilter());
}

void SearchTest::containerItemsShowUnderTheirCharacterThroughADelta_data()
{
    QTest::addColumn<QString>("file");
    QTest::addColumn<QString>("suffix");
    QTest::addColumn<QStringList>("names");
    QTest::newRow("guardian") << "character-guardian.json" << " (Guardian)"
                              << QStringList{"Asenath's Gentle Touch Silk Gloves",
                                             "Cospri's Will Assassin's Garb",
                                             "Dying Breath Iron Staff",
                                             "Leer Cast Festival Mask",
                                             "Windscream Reinforced Greaves"};
    QTest::newRow("skills") << "poe2-character-granted-skill.json" << " (Skill)"
                            << QStringList{"Boneshatter", "Rolling Slam"};
}

// #418, #643: the items on a real reply's guardian, and the skill gems of
// another, show under the character's own row, among its items, each name
// saying which it is, both as published and when the same reply arrives again
// as a refresh delta before the final snapshot, which leaves the tree as it
// was.
void SearchTest::containerItemsShowUnderTheirCharacterThroughADelta()
{
    QFETCH(QString, file);
    QFETCH(QString, suffix);
    QFETCH(QStringList, names);
    const auto character = json::readCharacter(readScene(file));
    QVERIFY(character);
    const ItemLocation location(*character);

    BuyoutManagerFixture buyoutFixture;
    buyoutFixture.manager->SetStashTabLocations({location});
    LocationInventory inventory;
    inventory.ResetTo({location});
    const FilterCatalog catalog = BuildFilterCatalog(*buyoutFixture.manager, emptyGameData());
    Search search(*buyoutFixture.manager, "Search", catalog, &inventory);

    Items published;
    AppendWireItems(emptyGameData(), *character, location, published);
    search.FilterItems(published);
    QTreeView view;
    view.setModel(&search.model());
    view.expandAll();
    const QStringList before = viewTranscript(view, 1);
    QCOMPARE(before.size(), qsizetype(1 + published.size()));
    QCOMPARE(before.front(), "  [-] " + character->name);
    QStringList marked;
    for (const QString &line : before) {
        if (line.endsWith(suffix)) {
            marked.append(line.trimmed().chopped(suffix.size()));
        }
    }
    marked.sort();
    QCOMPARE(marked, names);

    Items delta;
    AppendWireItems(emptyGameData(), *character, location, delta);
    QVERIFY(search.ApplyTabDelta(location, delta).processed);
    view.expandAll();
    const QStringList after = viewTranscript(view, 1);
    QVERIFY2(after == before, qPrintable(viewTranscriptChanges(before, after, {}).join('\n')));
}

ACQ_TEST_MAIN(SearchTest)

#include "tst_search.moc"
