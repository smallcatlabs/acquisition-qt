// SPDX-License-Identifier: GPL-3.0-or-later

#include <QTest>

#include <QFile>

#include <cmath>
#include <limits>
#include <optional>

#include "cruciblerecords.h"
#include "filters/fieldnumber.h"
#include "filters/filtermatchers.h"
#include "filters/filterspec.h"
#include "filters/itemcategories.h"
#include "gamedata.h"
#include "itemlocation.h"
#include "modlist.h"
#include "testfixtures.h"
#include "testsuite.h"

class FiltersTest : public QObject
{
    Q_OBJECT

private slots:
    void everyFilterHasAnIdOfItsOwn();
    // How a filter compares what it reads; what each reads is in the golden
    // files.
    void everyFilterStartsTakingNoPart();
    void aTextFilterFindsWhatItsTextHasInIt_data();
    void aTextFilterFindsWhatItsTextHasInIt();
    void aBoundFindsWhatIsWithinIt_data();
    void aBoundFindsWhatIsWithinIt();
    void anItemWithoutALevelIsWithinNoBoundOfIt();
    void categoryFilter();
    void categoryChoiceMatchesExactly();
    // #779: the trade site's sets of item classes.
    void categorySetFindsItsClasses_data();
    void categorySetFindsItsClasses();
    void categorySetsAreNoClassOfTheGame_data();
    void categorySetsAreNoClassOfTheGame();
    void categorySetsComeFirstWhenTheGameDataHasThem();
    void socketFilters();
    void whiteSocketIsNoOtherColour();
    void linkGroupIsOneGroup();
    void itemWithoutColouredSockets();
    void booleanFilter();
    void alternateArtIsToldByAPartOfTheIconsAddress();
    void noRarityFindsAnItemOfAFrameWithoutOne();
    // #836: one list for the kinds of legacy item.
    void legacyFilter();
    void modsFilter();
    void valuelessModFilter();
    void unnamedLineFilter();
    // #765: the types of a stat group.
    void statGroupTypes_data();
    void statGroupTypes();
    void statGroupFindsANegatedLine_data();
    void statGroupFindsANegatedLine();
    void everyStatGroupMustPass();
    void statRowsThatTakeNoPart();
    void statGroupThatIsOffTakesNoPart();
    void modsRowFindsAModWhateverItsCase();
    void modsRowFindsAnItemByACrucibleLine();
    void mapTierFromBaseType_data();
    void mapTierFromBaseType();
    // #270: number fields accept a number and nothing else.
    void fieldNumber_data();
    void fieldNumber();
    void fieldInteger_data();
    void fieldInteger();
};

static const QString kIcon = "https://web.poecdn.com/image/test.png";

static std::shared_ptr<Item> makeFilterItem(
    const QString &id,
    const QString &extraJson,
    int frameType = 2,
    const QString &frameTypeId = "Rare",
    const QString &icon = "https://web.poecdn.com/image/test.png",
    const QString &baseType = "Test Item",
    bool identified = true,
    const GameData &gameData = emptyGameData())
{
    const QByteArray json = QString(R"json({
        "baseType": "%6",
        "frameType": %3,
        "frameTypeId": "%4",
        "h": 1,
        "icon": "%5",
        "id": "%1",
        "identified": %7,
        "ilvl": 1,
        "name": "Alpha Bite",
        "typeLine": "Test Item",
        "verified": false,
        "w": 1,
        "x": 0,
        "y": 0%2
    })json")
                                .arg(id,
                                     extraJson,
                                     QString::number(frameType),
                                     frameTypeId,
                                     icon,
                                     baseType,
                                     identified ? "true" : "false")
                                .toUtf8();
    return std::make_shared<Item>(makeTestItem(gameData, json.constData(), makeTestStashLocation()));
}

static const FilterSpec *findFilterSpec(const FilterCatalog &catalog, const QString &caption)
{
    for (const auto &spec : catalog) {
        if (spec.caption == caption) {
            return &spec;
        }
    }
    return nullptr;
}

static const FilterSpec *findComboFilterSpec(const FilterCatalog &catalog, const QString &caption)
{
    for (const auto &spec : catalog) {
        if ((spec.caption == caption) && std::holds_alternative<ComboPayload>(spec.payload)) {
            return &spec;
        }
    }
    return nullptr;
}

static const FilterSpec *findSocketsFilterSpec(const FilterCatalog &catalog, SocketsScope scope)
{
    for (const auto &spec : catalog) {
        const auto *payload = std::get_if<SocketsPayload>(&spec.payload);
        if (payload && payload->scope == scope) {
            return &spec;
        }
    }
    return nullptr;
}

static void verifyBooleanPredicate(const FilterSpec &spec,
                                   const std::shared_ptr<Item> &with,
                                   const std::shared_ptr<Item> &without)
{
    const BoolState yes{true};
    QVERIFY(MatchesFilter(*with, spec, yes));
    QVERIFY(!MatchesFilter(*without, spec, yes));

    const BoolState no{false};
    QVERIFY(!MatchesFilter(*with, spec, no));
    QVERIFY(MatchesFilter(*without, spec, no));

    const BoolState any;
    QVERIFY(MatchesFilter(*with, spec, any));
    QVERIFY(MatchesFilter(*without, spec, any));
}

// #766: a filter's id names it in a trade site link, so no two share one.
void FiltersTest::everyFilterHasAnIdOfItsOwn()
{
    BuyoutManagerFixture buyoutFixture;
    const FilterCatalog catalog = BuildFilterCatalog(*buyoutFixture.manager, emptyGameData());
    for (qsizetype index = 0; index < catalog.size(); ++index) {
        QVERIFY2(!catalog[index].id.isEmpty(), qPrintable(catalog[index].caption));
        // The first with the id is this one.
        QCOMPARE(catalog.indexOf(catalog[index].id), index);
    }
    QCOMPARE(catalog.indexOf("weapon_filters.none"), -1);
}

// What each filter reads of an item is in the golden files, for every filter
// and every item of the samples (dumpFilters in tests/corpusdump.h, and
// GoldenTest::everyFilterReadsSomethingOfSomeItem). The functions from here
// to the sockets are of how a filter compares what it reads with what is
// asked of it.

// Every filter starts taking no part. A flag is applied as it is chosen, and
// so is the Legacy list, which stands among the flags (#836); anything typed
// after a pause, and the lists of the category and the rarity with it.
void FiltersTest::everyFilterStartsTakingNoPart()
{
    BuyoutManagerFixture buyoutFixture;
    const FilterCatalog catalog = BuildFilterCatalog(*buyoutFixture.manager, emptyGameData());
    for (const FilterSpec &spec : catalog) {
        QVERIFY2(!IsActive(MakeDefaultState(spec)), qPrintable(spec.id));
        const auto *list = std::get_if<ComboPayload>(&spec.payload);
        const bool atOnce = std::holds_alternative<BoolPayload>(spec.payload)
                            || (list && (list->matchKind == ComboMatchKind::Legacy));
        QVERIFY2(spec.refreshMode == (atOnce ? RefreshMode::Immediate : RefreshMode::Debounced),
                 qPrintable(spec.id));
    }
}

// A text filter finds an item whose text has what is typed somewhere in it,
// whatever the case of either. The item is a scene's unique ring, "Kikazaru"
// over "Topaz Ring", on the character ExampleCharacter1.
void FiltersTest::aTextFilterFindsWhatItsTextHasInIt_data()
{
    QTest::addColumn<QString>("id");
    QTest::addColumn<QString>("typed");
    QTest::addColumn<bool>("found");

    QTest::newRow("the start of the name") << "acquisition.name" << "Kika" << true;
    QTest::newRow("in lower case") << "acquisition.name" << "kikazaru" << true;
    QTest::newRow("in upper case") << "acquisition.name" << "TOPAZ" << true;
    QTest::newRow("across the name and the type") << "acquisition.name" << "zaru top" << true;
    QTest::newRow("another ring") << "acquisition.name" << "Sapphire" << false;
    QTest::newRow("the character") << "acquisition.tab" << "examplecharacter1" << true;
    QTest::newRow("another character") << "acquisition.tab" << "ExampleCharacter2" << false;
}

void FiltersTest::aTextFilterFindsWhatItsTextHasInIt()
{
    QFETCH(QString, id);
    QFETCH(QString, typed);
    QFETCH(bool, found);

    BuyoutManagerFixture buyoutFixture;
    const FilterCatalog catalog = BuildFilterCatalog(*buyoutFixture.manager, emptyGameData());
    const auto ring = readSceneItem("character-wickerman.json", "Topaz Ring");
    QVERIFY(catalog.indexOf(id) >= 0);
    QCOMPARE(MatchesFilter(*ring, catalog[catalog.indexOf(id)], TextState{typed}), found);
}

// A bound finds what is within it, the bound itself included. An item with
// nothing for the filter to compare is found by no bound, and by the filter
// when it has none (#764, #776); a filter that has a number for every item
// compares that one (Quality is 0 on an item without quality). The item is a
// scene's Boarding Axe: 1.50 attacks a second, no chaos damage, no quality.
void FiltersTest::aBoundFindsWhatIsWithinIt_data()
{
    QTest::addColumn<QString>("id");
    QTest::addColumn<double>("min");
    QTest::addColumn<double>("max");
    QTest::addColumn<bool>("found");

    const double none = std::numeric_limits<double>::quiet_NaN();
    const QString aps = "weapon_filters.aps";
    QTest::newRow("at least what it has") << aps << 1.5 << none << true;
    QTest::newRow("at least a little more") << aps << 1.51 << none << false;
    QTest::newRow("at most what it has") << aps << none << 1.5 << true;
    QTest::newRow("at most a little less") << aps << none << 1.49 << false;
    QTest::newRow("between two bounds") << aps << 1.0 << 2.0 << true;
    QTest::newRow("above both bounds") << aps << 0.5 << 1.0 << false;
    QTest::newRow("no bound") << aps << none << none << true;

    const QString chaos = "acquisition.cdps";
    QTest::newRow("nothing to compare, no bound") << chaos << none << none << true;
    QTest::newRow("nothing to compare, at least 0") << chaos << 0.0 << none << false;
    QTest::newRow("nothing to compare, at most 100") << chaos << none << 100.0 << false;

    const QString quality = "misc_filters.quality";
    QTest::newRow("no quality is at least 0") << quality << 0.0 << none << true;
    QTest::newRow("no quality is not at least 1") << quality << 1.0 << none << false;
    QTest::newRow("no quality is at most 0") << quality << none << 0.0 << true;
}

void FiltersTest::aBoundFindsWhatIsWithinIt()
{
    QFETCH(QString, id);
    QFETCH(double, min);
    QFETCH(double, max);
    QFETCH(bool, found);

    BuyoutManagerFixture buyoutFixture;
    const FilterCatalog catalog = BuildFilterCatalog(*buyoutFixture.manager, emptyGameData());
    const auto axe = readSceneItem("character-wickerman.json", "Boarding Axe");
    QVERIFY(catalog.indexOf(id) >= 0);
    MinMaxState state;
    if (!std::isnan(min)) {
        state.min = min;
    }
    if (!std::isnan(max)) {
        state.max = max;
    }
    QCOMPARE(MatchesFilter(*axe, catalog[catalog.indexOf(id)], state), found);
}

// The game sends item level 0 for what has none, such as gems and currency:
// no bound of Item Level finds it, a max alone neither (#1003). The item is a
// scene's stack of scrolls.
void FiltersTest::anItemWithoutALevelIsWithinNoBoundOfIt()
{
    BuyoutManagerFixture buyoutFixture;
    const FilterCatalog catalog = BuildFilterCatalog(*buyoutFixture.manager, emptyGameData());
    const FilterSpec &level = catalog[catalog.indexOf("misc_filters.ilvl")];
    const auto scrolls = readSceneItem("character-wickerman.json", "Scroll of Wisdom");
    QCOMPARE(scrolls->ilvl(), 0);
    QVERIFY(!MatchesFilter(*scrolls, level, MinMaxState{.min = {}, .max = 50.0}));
    QVERIFY(!MatchesFilter(*scrolls, level, MinMaxState{.min = 0.0, .max = {}}));
    QVERIFY(MatchesFilter(*scrolls, level, MinMaxState{}));

    const auto axe = readSceneItem("character-wickerman.json", "Boarding Axe");
    QVERIFY(MatchesFilter(*axe, level, MinMaxState{.min = {}, .max = 100.0}));
}

void FiltersTest::categoryFilter()
{
    const auto data = GameData::Build({
        .item_classes = R"json({"TestClass":{"name":"Weapons"}})json",
        .base_items
        = R"json({"Metadata/Items/TestSword":{"item_class":"TestClass","name":"Test Sword","release_state":"released"}})json",
    });

    BuyoutManagerFixture buyoutFixture;
    const FilterCatalog catalog = BuildFilterCatalog(*buyoutFixture.manager, *data);
    const auto *category = findComboFilterSpec(catalog, "Category");
    QVERIFY(category);
    QCOMPARE(category->refreshMode, RefreshMode::Debounced);
    const auto *payload = std::get_if<ComboPayload>(&category->payload);
    QVERIFY(payload);
    QCOMPARE(payload->matchKind, ComboMatchKind::CategoryContains);
    QCOMPARE(payload->anySentinel, kAnyFilterChoice);

    ComboState state{"weapons"};

    const auto weapon
        = makeFilterItem("category-match", "", 2, "Rare", {}, "Test Sword", true, *data);
    const auto unknown
        = makeFilterItem("category-miss", "", 2, "Rare", kIcon, "Test Item", true, *data);
    QVERIFY(MatchesFilter(*weapon, *category, state));
    QVERIFY(!MatchesFilter(*unknown, *category, state));
}

// #269: a category chosen from the list matches that category only; free
// text typed into the box still matches by substring.
void FiltersTest::categoryChoiceMatchesExactly()
{
    const auto data = GameData::Build({
        .item_classes = R"json({
        "Jewel": {"name": "Jewels"},
        "AbyssJewel": {"name": "Abyss Jewels"},
        "One Hand Sword": {"name": "One Hand Swords"},
        "Thrusting One Hand Sword": {"name": "Thrusting One Hand Swords"}
    })json",
        .base_items = R"json({
        "Metadata/Items/Jewels/JewelInt": {"item_class": "Jewel", "name": "Cobalt Jewel", "release_state": "released"},
        "Metadata/Items/Jewels/JewelAbyssCaster": {"item_class": "AbyssJewel", "name": "Hypnotic Eye Jewel", "release_state": "released"},
        "Metadata/Items/Weapons/OneHandWeapons/OneHandSwords/OneHandSword1": {"item_class": "One Hand Sword", "name": "Rusted Sword", "release_state": "released"},
        "Metadata/Items/Weapons/OneHandWeapons/OneHandThrustingSwords/Rapier1": {"item_class": "Thrusting One Hand Sword", "name": "Rusted Spike", "release_state": "released"}
    })json",
    });

    BuyoutManagerFixture buyoutFixture;
    const FilterCatalog catalog = BuildFilterCatalog(*buyoutFixture.manager, *data);
    const auto *category = findComboFilterSpec(catalog, "Category");
    QVERIFY(category);

    const auto jewel = makeFilterItem("jewel", "", 2, "Rare", {}, "Cobalt Jewel", true, *data);
    const auto abyss = makeFilterItem("abyss", "", 2, "Rare", {}, "Hypnotic Eye Jewel", true, *data);
    const auto sword = makeFilterItem("sword", "", 2, "Rare", {}, "Rusted Sword", true, *data);
    const auto rapier = makeFilterItem("rapier", "", 2, "Rare", {}, "Rusted Spike", true, *data);
    QCOMPARE(jewel->category(), QString("jewels"));
    QCOMPARE(abyss->category(), QString("abyss jewels"));

    // The category as the list spells its choice, which a row of the local
    // control says (#985); where the list has no such choice, as the item
    // has it.
    QCOMPARE(CategoryOf(*abyss, catalog), QString("Abyss Jewels"));
    QCOMPARE(CategoryOf(*sword, catalog), QString("One Hand Swords"));
    QCOMPARE(CategoryOf(*abyss, BuildFilterCatalog(*buyoutFixture.manager, emptyGameData())),
             QString("abyss jewels"));

    // The form lower-cases the chosen text before it reaches the matcher.
    ComboState state{"jewels"};
    QVERIFY(MatchesFilter(*jewel, *category, state));
    QVERIFY(!MatchesFilter(*abyss, *category, state));

    state.value = "abyss jewels";
    QVERIFY(MatchesFilter(*abyss, *category, state));
    QVERIFY(!MatchesFilter(*jewel, *category, state));

    state.value = "one hand swords";
    QVERIFY(MatchesFilter(*sword, *category, state));
    QVERIFY(!MatchesFilter(*rapier, *category, state));

    // Free text that is not a listed choice keeps substring matching.
    state.value = "jewel";
    QVERIFY(MatchesFilter(*jewel, *category, state));
    QVERIFY(MatchesFilter(*abyss, *category, state));
    state.value = "swords";
    QVERIFY(MatchesFilter(*sword, *category, state));
    QVERIFY(MatchesFilter(*rapier, *category, state));
    QVERIFY(!MatchesFilter(*jewel, *category, state));
}

namespace {

    std::shared_ptr<const GameData> gameDataWithClasses(const QByteArray &item_classes)
    {
        return GameData::Build({.item_classes = item_classes});
    }

    QByteArray classesFixture(const QString &directory)
    {
        QFile file(QFINDTESTDATA("fixtures/" + directory + "/item_classes.min.json"));
        if (!file.open(QIODevice::ReadOnly)) {
            qFatal("missing item classes of %s", qPrintable(directory));
        }
        return file.readAll();
    }

    QStringList categoryChoices(const GameData &data)
    {
        BuyoutManagerFixture buyoutFixture;
        const FilterCatalog catalog = BuildFilterCatalog(*buyoutFixture.manager, data);
        return std::get<ComboPayload>(findComboFilterSpec(catalog, "Category")->payload).choices;
    }

} // namespace

// #779: the choice of a set finds the items of its classes and no other, one
// of a set in it included.
void FiltersTest::categorySetFindsItsClasses_data()
{
    QTest::addColumn<QString>("set");
    QTest::addColumn<QStringList>("found");
    QTest::newRow("weapon") << "any weapon" << QStringList{"Claws", "Sceptres", "Bows"};
    QTest::newRow("one-handed") << "one-handed weapon" << QStringList{"Claws", "Sceptres"};
    QTest::newRow("mace") << "any one-handed mace" << QStringList{"Sceptres"};
    QTest::newRow("map") << "any map" << QStringList{"Maps", "Breachstones"};
    // The class of the nearly same name is that class only, and text that is
    // no choice is a part of a class.
    QTest::newRow("the class") << "maps" << QStringList{"Maps"};
    QTest::newRow("text") << "s"
                          << QStringList{"Claws", "Sceptres", "Bows", "Maps", "Breachstones"};
    QTest::newRow("a part of a set's name") << "any" << QStringList{};
}

void FiltersTest::categorySetFindsItsClasses()
{
    QFETCH(QString, set);
    QFETCH(QStringList, found);
    const QStringList classes{"Claws", "Sceptres", "Bows", "Maps", "Breachstones"};
    QStringList class_rows;
    QStringList base_rows;
    for (const QString &name : classes) {
        class_rows << QString(R"("%1":{"name":"%1"})").arg(name);
        base_rows << QString(R"("Items/%1":{"item_class":"%1","name":"Base of %1",)"
                             R"("release_state":"released"})")
                         .arg(name);
    }
    const auto data = GameData::Build({
        .item_classes = "{" + class_rows.join(",").toUtf8() + "}",
        .base_items = "{" + base_rows.join(",").toUtf8() + "}",
    });
    BuyoutManagerFixture buyoutFixture;
    const FilterCatalog catalog = BuildFilterCatalog(*buyoutFixture.manager, *data);
    const auto *category = findComboFilterSpec(catalog, "Category");
    QVERIFY(category);
    QStringList matching;
    for (const QString &name : classes) {
        const auto item = makeFilterItem(name, "", 2, "Rare", {}, "Base of " + name, true, *data);
        QCOMPARE(item->category(), name.toLower());
        if (MatchesFilter(*item, *category, ComboState{set})) {
            matching << name;
        }
    }
    QCOMPARE(matching, found);
}

// #779: the filter holds one string, so no set can have a class's name.
void FiltersTest::categorySetsAreNoClassOfTheGame_data()
{
    QTest::addColumn<QString>("directory");
    QTest::newRow("Path of Exile 1") << "repoe";
    QTest::newRow("Path of Exile 2") << "poe2-repoe";
}

void FiltersTest::categorySetsAreNoClassOfTheGame()
{
    QFETCH(QString, directory);
    const auto data = gameDataWithClasses(classesFixture(directory));
    const QStringList &classes = data->item_categories();
    QVERIFY(classes.size() > 50);
    QStringList names;
    for (const ItemCategory &category : ItemCategories()) {
        QVERIFY2(!names.contains(category.name), qPrintable(category.name));
        names << category.name;
        if (!category.classes.isEmpty()) {
            QVERIFY2(!classes.contains(category.name, Qt::CaseInsensitive),
                     qPrintable(category.name));
        }
    }
    // Path of Exile 1 has every class of the table.
    if (directory == "repoe") {
        for (const ItemCategory &category : ItemCategories()) {
            for (const QString &name :
                 category.classes.isEmpty() ? QStringList{category.name} : category.classes) {
                QVERIFY2(classes.contains(name), qPrintable(name));
            }
        }
    }
}

// #779: the sets are offered first, in the trade site's order, and only those
// the game data has a class of.
void FiltersTest::categorySetsComeFirstWhenTheGameDataHasThem()
{
    const auto all = gameDataWithClasses(classesFixture("repoe"));
    const QStringList sets{"Any Weapon",
                           "One-Handed Weapon",
                           "One-Handed Melee Weapon",
                           "Two-Handed Melee Weapon",
                           "Any Dagger",
                           "Any One-Handed Sword",
                           "Any One-Handed Mace",
                           "Any Staff",
                           "Any Armour",
                           "Any Accessory",
                           "Any Gem",
                           "Any Jewel",
                           "Any Flask",
                           "Any Map",
                           "Any Heist Equipment",
                           "Any Heist Mission",
                           "Sanctum Relic",
                           "Any Currency",
                           "Resonator"};
    QCOMPARE(categoryChoices(*all), QStringList{kAnyFilterChoice} + sets + all->item_categories());

    QCOMPARE(categoryChoices(*gameDataWithClasses(R"({"Ring":{"name":"Rings"}})")),
             QStringList({kAnyFilterChoice, "Any Accessory", "Captured Beasts", "Rings"}));
}

// #763: the trade site's two rows, Sockets over the whole item and Link
// Groups over one group of linked sockets, each with four colours and a count.
void FiltersTest::socketFilters()
{
    BuyoutManagerFixture buyoutFixture;
    const FilterCatalog catalog = BuildFilterCatalog(*buyoutFixture.manager, emptyGameData());
    const auto *sockets = findSocketsFilterSpec(catalog, SocketsScope::Item);
    const auto *groups = findSocketsFilterSpec(catalog, SocketsScope::LinkGroup);
    QVERIFY(sockets);
    QVERIFY(groups);
    QCOMPARE(sockets->caption, "Sockets");
    QCOMPARE(groups->caption, "Link Groups");
    for (const auto *spec : {sockets, groups}) {
        QCOMPARE(spec->group, FilterGroup::Sockets);
        QCOMPARE(spec->refreshMode, RefreshMode::Debounced);
        QVERIFY(std::holds_alternative<SocketsState>(MakeDefaultState(*spec)));
        QVERIFY(!IsActive(MakeDefaultState(*spec)));
    }
    // Any one of the six makes the filter active.
    QVERIFY(IsActive(SocketsState{.r = 0}));
    QVERIFY(IsActive(SocketsState{.g = 0}));
    QVERIFY(IsActive(SocketsState{.b = 0}));
    QVERIFY(IsActive(SocketsState{.w = 0}));
    QVERIFY(IsActive(SocketsState{.min = 0}));
    QVERIFY(IsActive(SocketsState{.max = 0}));

    // R-W B
    const auto item = makeFilterItem("sockets",
                                     R"json(,
        "sockets": [
            {"group": 0, "attr": "S", "sColour": "R"},
            {"group": 0, "attr": "G", "sColour": "W"},
            {"group": 1, "attr": "I", "sColour": "B"}
        ])json");

    // Each colour counts its own sockets, as on the site.
    QVERIFY(MatchesFilter(*item, *sockets, SocketsState{.r = 1, .b = 1}));
    QVERIFY(MatchesFilter(*item, *sockets, SocketsState{.r = 1, .b = 1, .w = 1}));
    QVERIFY(!MatchesFilter(*item, *sockets, SocketsState{.r = 1, .g = 1, .b = 1}));
    QVERIFY(!MatchesFilter(*item, *sockets, SocketsState{.r = 1, .b = 2}));
    QVERIFY(MatchesFilter(*item, *groups, SocketsState{.r = 1, .w = 1}));
    QVERIFY(!MatchesFilter(*item, *groups, SocketsState{.r = 1, .b = 1}));

    QVERIFY(MatchesFilter(*item, *sockets, SocketsState{.min = 3, .max = 3}));
    QVERIFY(!MatchesFilter(*item, *sockets, SocketsState{.min = 4}));
    QVERIFY(!MatchesFilter(*item, *sockets, SocketsState{.max = 2}));
    QVERIFY(MatchesFilter(*item, *groups, SocketsState{.min = 2, .max = 2}));
    QVERIFY(!MatchesFilter(*item, *groups, SocketsState{.min = 3}));
}

// #763: W asks for white sockets, and a white socket is no other colour: the
// site's rule (ruled 2026-12-23).
void FiltersTest::whiteSocketIsNoOtherColour()
{
    BuyoutManagerFixture buyoutFixture;
    const FilterCatalog catalog = BuildFilterCatalog(*buyoutFixture.manager, emptyGameData());
    // R-W-W, one group: the two filters read the same sockets.
    const auto item = makeFilterItem("whites",
                                     R"json(,
        "sockets": [
            {"group": 0, "attr": "S", "sColour": "R"},
            {"group": 0, "attr": "G", "sColour": "W"},
            {"group": 0, "attr": "G", "sColour": "W"}
        ])json");
    for (const SocketsScope scope : {SocketsScope::Item, SocketsScope::LinkGroup}) {
        const auto *spec = findSocketsFilterSpec(catalog, scope);
        QVERIFY(spec);
        QVERIFY(MatchesFilter(*item, *spec, SocketsState{.w = 2}));
        QVERIFY(!MatchesFilter(*item, *spec, SocketsState{.w = 3}));
        QVERIFY(MatchesFilter(*item, *spec, SocketsState{.r = 1, .w = 2}));
        QVERIFY(!MatchesFilter(*item, *spec, SocketsState{.r = 2, .w = 1}));
        QVERIFY(!MatchesFilter(*item, *spec, SocketsState{.g = 1}));
        QVERIFY(!MatchesFilter(*item, *spec, SocketsState{.b = 1}));
        // A count of zero or below asks for nothing.
        QVERIFY(MatchesFilter(*item, *spec, SocketsState{.g = 0}));
        QVERIFY(MatchesFilter(*item, *spec, SocketsState{.r = 1, .g = -1}));
        // Counts no item has are not found, however large.
        const int most = std::numeric_limits<int>::max();
        QVERIFY(!MatchesFilter(*item, *spec, SocketsState{.r = most, .g = most, .b = most}));
    }
}

// #763: the count and the colours are asked of the same group.
void FiltersTest::linkGroupIsOneGroup()
{
    BuyoutManagerFixture buyoutFixture;
    const FilterCatalog catalog = BuildFilterCatalog(*buyoutFixture.manager, emptyGameData());
    const auto *groups = findSocketsFilterSpec(catalog, SocketsScope::LinkGroup);
    QVERIFY(groups);

    // R-R-R-R B-G
    const auto item = makeFilterItem("groups",
                                     R"json(,
        "sockets": [
            {"group": 0, "attr": "S", "sColour": "R"},
            {"group": 0, "attr": "S", "sColour": "R"},
            {"group": 0, "attr": "S", "sColour": "R"},
            {"group": 0, "attr": "S", "sColour": "R"},
            {"group": 1, "attr": "I", "sColour": "B"},
            {"group": 1, "attr": "D", "sColour": "G"}
        ])json");
    QVERIFY(MatchesFilter(*item, *groups, SocketsState{.min = 4}));
    QVERIFY(MatchesFilter(*item, *groups, SocketsState{.b = 1}));
    // One group has the size and the other the colour.
    QVERIFY(!MatchesFilter(*item, *groups, SocketsState{.b = 1, .min = 4}));
    QVERIFY(MatchesFilter(*item, *groups, SocketsState{.b = 1, .min = 2}));
    // The colours are not gathered over the groups.
    QVERIFY(!MatchesFilter(*item, *groups, SocketsState{.r = 1, .b = 1}));
    // Some group is no larger than this, though the largest is.
    QVERIFY(MatchesFilter(*item, *groups, SocketsState{.max = 2}));
    // There is no smaller group.
    QVERIFY(!MatchesFilter(*item, *groups, SocketsState{.max = 1}));
    QVERIFY(!MatchesFilter(*item, *groups, SocketsState{.max = 0}));
    QVERIFY(!MatchesFilter(*item, *groups, SocketsState{.min = 3, .max = 3}));
}

// #763: an item with no sockets has 0 of them and no group. An abyss or a
// resonator socket is counted and has no colour (#267); so is a Path of
// Exile 2 one, which is sent without a colour and is linked to nothing.
void FiltersTest::itemWithoutColouredSockets()
{
    BuyoutManagerFixture buyoutFixture;
    const FilterCatalog catalog = BuildFilterCatalog(*buyoutFixture.manager, emptyGameData());
    const auto *sockets = findSocketsFilterSpec(catalog, SocketsScope::Item);
    const auto *groups = findSocketsFilterSpec(catalog, SocketsScope::LinkGroup);
    QVERIFY(sockets);
    QVERIFY(groups);

    const auto none = makeFilterItem("none", "");
    QVERIFY(MatchesFilter(*none, *sockets, SocketsState{.max = 4}));
    QVERIFY(MatchesFilter(*none, *sockets, SocketsState{.max = 0}));
    QVERIFY(!MatchesFilter(*none, *sockets, SocketsState{.min = 1}));
    QVERIFY(!MatchesFilter(*none, *sockets, SocketsState{.r = 1}));
    QVERIFY(!MatchesFilter(*none, *groups, SocketsState{.max = 4}));
    QVERIFY(!MatchesFilter(*none, *groups, SocketsState{.max = 0}));
    QVERIFY(!MatchesFilter(*none, *groups, SocketsState{.min = 0}));
    // A filter with nothing set finds every item.
    QVERIFY(MatchesFilter(*none, *sockets, SocketsState{}));
    QVERIFY(MatchesFilter(*none, *groups, SocketsState{}));

    const auto resonator = makeFilterItem("resonator",
                                          R"json(,
        "sockets": [
            {"group": 0, "attr": "DV", "sColour": "DV"},
            {"group": 1, "attr": "DV", "sColour": "DV"}
        ])json");
    // Each socket is a group of its own.
    QVERIFY(MatchesFilter(*resonator, *sockets, SocketsState{.min = 2, .max = 2}));
    QVERIFY(!MatchesFilter(*resonator, *sockets, SocketsState{.max = 1}));
    QVERIFY(MatchesFilter(*resonator, *groups, SocketsState{.min = 1, .max = 1}));
    QVERIFY(!MatchesFilter(*resonator, *groups, SocketsState{.min = 2}));
    for (const auto *spec : {sockets, groups}) {
        QVERIFY(!MatchesFilter(*resonator, *spec, SocketsState{.w = 1}));
    }

    const auto poe2 = makeFilterItem("poe2",
                                     R"json(,
        "sockets": [
            {"group": 0, "type": "rune"},
            {"group": 1, "type": "rune"}
        ])json");
    QVERIFY(MatchesFilter(*poe2, *sockets, SocketsState{.min = 2, .max = 2}));
    QVERIFY(!MatchesFilter(*poe2, *sockets, SocketsState{.min = 3}));
    QVERIFY(!MatchesFilter(*poe2, *groups, SocketsState{.min = 1}));
}

// #762: a flag is a choice. Yes demands the flag, No demands that it is
// absent, and either makes the filter active; no choice filters nothing.
void FiltersTest::booleanFilter()
{
    BuyoutManagerFixture buyoutFixture;
    const FilterCatalog catalog = BuildFilterCatalog(*buyoutFixture.manager, emptyGameData());
    const auto *corrupted = findFilterSpec(catalog, "Corrupted");
    QVERIFY(corrupted);
    QVERIFY(std::holds_alternative<BoolPayload>(corrupted->payload));

    const FilterState defaultState = MakeDefaultState(*corrupted);
    QVERIFY(std::holds_alternative<BoolState>(defaultState));
    QVERIFY(!IsActive(defaultState));

    QVERIFY(IsActive(BoolState{true}));
    QVERIFY(IsActive(BoolState{false}));

    verifyBooleanPredicate(*corrupted,
                           makeFilterItem("corrupted", R"json(, "corrupted": true)json"),
                           makeFilterItem("not-corrupted", ""));
}

// The Alternate Art filter knows such an item by a part of its icon's
// address: a file name of the art, or a run of the encoded text that the
// older addresses had. The one item of the golden files that has alternate
// art is found by a file name; these are more of them, one with an encoded
// space as the trade site sends it, an encoded run, and an icon with none.
void FiltersTest::alternateArtIsToldByAPartOfTheIconsAddress()
{
    BuyoutManagerFixture buyoutFixture;
    const FilterCatalog catalog = BuildFilterCatalog(*buyoutFixture.manager, emptyGameData());
    QVERIFY(catalog.indexOf("misc_filters.alternate_art") >= 0);
    const FilterSpec &filter = catalog[catalog.indexOf("misc_filters.alternate_art")];
    for (const QString part : {"RedBeak2.png",
                               "dGlsbGF0ZUFsdCI7czoy",
                               "WinterHeart.png",
                               "DivinationDistillateAlt.png",
                               "NgamahuTikiALTART%20.png",
                               "CoralRingAlt.png",
                               "DemigodsTouch.png"}) {
        const auto item = makeFilterItem("alternate-art",
                                         "",
                                         2,
                                         "Rare",
                                         "https://web.poecdn.com/image/" + part);
        QVERIFY2(MatchesFilter(*item, filter, BoolState{true}), qPrintable(part));
    }
    QVERIFY(!MatchesFilter(*makeFilterItem("plain", ""), filter, BoolState{true}));
}

// What each rarity finds is in the golden files. No reply there has a frame
// the application does not know, or none at all.
void FiltersTest::noRarityFindsAnItemOfAFrameWithoutOne()
{
    BuyoutManagerFixture buyoutFixture;
    const FilterCatalog catalog = BuildFilterCatalog(*buyoutFixture.manager, emptyGameData());
    const auto *rarity = findComboFilterSpec(catalog, "Rarity");
    QVERIFY(rarity);

    poe::Item wire = makeTestWireItemWithId("frame");
    const auto found = [&](std::optional<poe::FrameType> frame) {
        wire.frameType = frame;
        const Item item(emptyGameData(), wire, makeTestStashLocation());
        QStringList choices;
        for (const QString &choice : RarityChoices().sliced(1)) {
            if (MatchesFilter(item, *rarity, ComboState{choice})) {
                choices << choice;
            }
        }
        return choices;
    };
    QCOMPARE(found(poe::FrameType::Normal), (QStringList{"Normal", "Any Non-Unique"}));
    QCOMPARE(found(static_cast<poe::FrameType>(99)), QStringList());
    QCOMPARE(found(std::nullopt), QStringList());
}

void FiltersTest::legacyFilter()
{
    BuyoutManagerFixture buyoutFixture;
    const FilterCatalog catalog = BuildFilterCatalog(*buyoutFixture.manager, emptyGameData());
    const auto *legacy = findComboFilterSpec(catalog, "Legacy");
    QVERIFY(legacy);
    QCOMPARE(legacy->id, "acquisition.legacy");
    QCOMPARE(legacy->group, FilterGroup::Misc);
    QCOMPARE(legacy->refreshMode, RefreshMode::Immediate);
    QVERIFY(!legacy->buyoutDependent);
    const auto *payload = std::get_if<ComboPayload>(&legacy->payload);
    QVERIFY(payload);
    QCOMPARE(payload->matchKind, ComboMatchKind::Legacy);
    QCOMPARE(payload->anySentinel, kAnyFilterChoice);
    QCOMPARE(payload->choices,
             (QStringList{"<any>",
                          "Any legacy",
                          "Crucible",
                          "Scourged",
                          "Synthesised",
                          "Fractured unique",
                          "Labyrinth enchantment",
                          "Incubated",
                          "Harvest flask enchantment",
                          "Discontinued",
                          "Renamed",
                          "Old variant",
                          "Retired modifier",
                          "Old modifier value",

                          "Base implicit"}));
    QCOMPARE(payload->choices, LegacyChoices());
    QVERIFY(!IsActive(MakeDefaultState(*legacy)));

    const auto ordinary = makeFilterItem("ordinary", R"json(, "league": "Standard")json");
    const auto crucible = std::make_shared<Item>(
        makeTestItem(kCrucibleWand, makeTestStashLocation()));
    const QString scourge = R"json(, "scourged": {"tier": 2}, "league": "%1")json";
    const auto scourged = makeFilterItem("scourged", scourge.arg("Standard"));
    // The same item in a challenge league is no legacy item.
    const auto current = makeFilterItem("current", scourge.arg("Covens"));

    const auto found = [&](const QString &choice) {
        QStringList ids;
        for (const auto &item : {ordinary, crucible, scourged, current}) {
            if (MatchesFilter(*item, *legacy, ComboState{choice})) {
                ids << (item == crucible ? "crucible" : item->id());
            }
        }
        return ids;
    };
    QCOMPARE(found(""), (QStringList{"ordinary", "crucible", "scourged", "current"}));
    QCOMPARE(found("Any legacy"), (QStringList{"crucible", "scourged"}));
    QCOMPARE(found("Crucible"), QStringList{"crucible"});
    QCOMPARE(found("Scourged"), QStringList{"scourged"});
    // What names no kind finds nothing.
    QCOMPARE(found("crucible"), QStringList());
    QCOMPARE(found("Of a later version"), QStringList());
}

void FiltersTest::modsFilter()
{
    const auto data = GameData::Build({.stat_translations = {R"json([
        {"English":[{"format":["+#"],"string":"{0} to maximum Life"}]}
    ])json"}});

    const auto item = makeFilterItem("mods",
                                     R"json(,
        "explicitMods": [{"description": "+42 to maximum Life"}]
    )json",
                                     2,
                                     "Rare",
                                     kIcon,
                                     "Test Item",
                                     true,
                                     *data);
    BuyoutManagerFixture buyoutFixture;
    const FilterCatalog catalog = BuildFilterCatalog(*buyoutFixture.manager, emptyGameData());
    const auto *mods = findFilterSpec(catalog, "Mods");
    QVERIFY(mods);
    QCOMPARE(mods->group, FilterGroup::Mods);
    QCOMPARE(mods->refreshMode, RefreshMode::Debounced);
    QVERIFY(std::holds_alternative<ModsPayload>(mods->payload));

    const FilterState defaultState = MakeDefaultState(*mods);
    const auto *defaultMods = std::get_if<ModsState>(&defaultState);
    QVERIFY(defaultMods);
    QVERIFY(defaultMods->groups == std::vector{StatGroup{}});
    QVERIFY(!defaultMods->isActive());

    ModsState state;
    ModRow emptyRow;
    emptyRow.min = 100.0;
    emptyRow.max = 1.0;
    state.groups.front().rows.push_back(emptyRow);
    // #271: a row with no mod chosen filters nothing, so it does not make
    // the filter active.
    QVERIFY(!state.isActive());
    QCOMPARE(state.groups.front().rows.size(), 1);
    QVERIFY(state.groups.front().rows.front().mod.isEmpty());
    QVERIFY(MatchesFilter(*item, *mods, state));

    state.groups.front().rows.push_back(ModRow{"+# to maximum Life", 40.0, 45.0});
    QVERIFY(state.isActive());
    QVERIFY(MatchesFilter(*item, *mods, state));
    state.groups.front().rows.back().min = 43.0;
    QVERIFY(!MatchesFilter(*item, *mods, state));
    state.groups.front().rows.back().min = 40.0;
    state.groups.front().rows.back().max = 41.0;
    QVERIFY(!MatchesFilter(*item, *mods, state));
    state.groups.front().rows.back().max = 45.0;
    state.groups.front().rows.push_back(ModRow{"+# to missing stat", std::nullopt, std::nullopt});
    QVERIFY(!MatchesFilter(*item, *mods, state));
}

// #265: a mod with no number is present, with value 0; a minimum above 0
// rejects it instead of passing a NaN.
void FiltersTest::valuelessModFilter()
{
    const auto data = GameData::Build({.stat_translations = {R"json([
        {"English":[{"format":["ignore"],"string":"Cannot be Frozen"}]}
    ])json"}});

    const auto item = makeFilterItem("valueless",
                                     R"json(,
        "explicitMods": [{"description": "Cannot be Frozen"}]
    )json",
                                     2,
                                     "Rare",
                                     kIcon,
                                     "Test Item",
                                     true,
                                     *data);
    BuyoutManagerFixture buyoutFixture;
    const FilterCatalog catalog = BuildFilterCatalog(*buyoutFixture.manager, emptyGameData());
    const auto *mods = findFilterSpec(catalog, "Mods");
    QVERIFY(mods);

    ModsState state;
    state.groups.front().rows.push_back(ModRow{"Cannot be Frozen", std::nullopt, std::nullopt});
    QVERIFY(MatchesFilter(*item, *mods, state));
    state.groups.front().rows.back().min = 1.0;
    QVERIFY(!MatchesFilter(*item, *mods, state));
}

// #429: a line no mod name of the game data fits is found by its own text,
// its numbers written "#", and its value is checked against the row's range.
// No game data is loaded here, so no line has a mod name: an item's lines
// can be searched whatever the game data holds. Both lines are a cluster
// jewel's and a belt's in the payload corpus.
void FiltersTest::unnamedLineFilter()
{
    const auto data = GameData::Build({});

    const auto item = makeFilterItem("unnamed",
                                     R"json(,
        "enchantMods": [
            "Added Small Passive Skills grant: 12% increased Totem Damage",
            "Allocates [totem_ranged_notable2670|Watchtowers]"
        ]
    )json",
                                     2,
                                     "Rare",
                                     kIcon,
                                     "Test Item",
                                     true,
                                     *data);
    BuyoutManagerFixture buyoutFixture;
    const FilterCatalog catalog = BuildFilterCatalog(*buyoutFixture.manager, emptyGameData());
    const auto *mods = findFilterSpec(catalog, "Mods");
    QVERIFY(mods);

    const QString grant = "Added Small Passive Skills grant: #% increased Totem Damage";
    ModsState state;
    state.groups.front().rows.push_back(ModRow{grant, 12.0, std::nullopt});
    QVERIFY(MatchesFilter(*item, *mods, state));
    state.groups.front().rows.back().min = 13.0;
    QVERIFY(!MatchesFilter(*item, *mods, state));

    state.groups.front().rows = {ModRow{"Allocates Watchtowers", std::nullopt, std::nullopt}};
    QVERIFY(MatchesFilter(*item, *mods, state));
    state.groups.front().rows = {ModRow{"Allocates Death Attunement", std::nullopt, std::nullopt}};
    QVERIFY(!MatchesFilter(*item, *mods, state));
}

// A ring with +42 to maximum Life and 12% increased Cast Speed. No game data
// is loaded, so each line is filed under its own text.
static std::shared_ptr<Item> makeStatRing()
{
    const auto data = GameData::Build({});
    return makeFilterItem("stat-ring",
                          R"json(,
        "explicitMods": [
            {"description": "+42 to maximum Life"},
            {"description": "12% increased Cast Speed"}
        ]
    )json",
                          2,
                          "Rare",
                          kIcon,
                          "Test Item",
                          true,
                          *data);
}

static const QString kLife = "+# to maximum Life";
static const QString kCast = "#% increased Cast Speed";
static const QString kMana = "+# to maximum Mana"; // the ring has none

void FiltersTest::statGroupTypes_data()
{
    using enum StatGroupType;
    constexpr auto none = std::nullopt;
    QTest::addColumn<StatGroup>("group");
    QTest::addColumn<bool>("matches");

    const ModRow life{kLife, none, none};
    const ModRow lifeIn{kLife, 42.0, 42.0};
    const ModRow lifeOut{kLife, 43.0, none};
    const ModRow cast{kCast, none, none};
    const ModRow mana{kMana, none, none};

    QTest::newRow("and: every row") << StatGroup{And, {lifeIn, cast}} << true;
    QTest::newRow("and: one out of bounds") << StatGroup{And, {lifeOut, cast}} << false;
    QTest::newRow("and: one missing") << StatGroup{And, {life, mana}} << false;
    // The bounds of a group that was a Count before are kept, not applied.
    QTest::newRow("and: ignores bounds") << StatGroup{And, {life}, 5.0, none} << true;

    QTest::newRow("not: missing") << StatGroup{Not, {mana}} << true;
    QTest::newRow("not: out of bounds") << StatGroup{Not, {lifeOut, mana}} << true;
    QTest::newRow("not: one matches") << StatGroup{Not, {mana, lifeIn}} << false;

    QTest::newRow("if: missing") << StatGroup{If, {mana}} << true;
    QTest::newRow("if: in bounds or missing") << StatGroup{If, {lifeIn, mana}} << true;
    QTest::newRow("if: out of bounds") << StatGroup{If, {lifeOut, mana}} << false;

    const std::vector<ModRow> two{lifeIn, cast, lifeOut, mana};
    QTest::newRow("count: at min") << StatGroup{Count, two, 2.0, none} << true;
    QTest::newRow("count: under min") << StatGroup{Count, two, 3.0, none} << false;
    QTest::newRow("count: at max") << StatGroup{Count, two, none, 2.0} << true;
    QTest::newRow("count: over max") << StatGroup{Count, two, none, 1.0} << false;
    QTest::newRow("count: no bounds") << StatGroup{Count, {mana}} << true;

    // 42 * 2 + 12 (an absent weight is 1); the row out of its bounds and the
    // missing stat add nothing.
    const std::vector<ModRow> sum{ModRow{kLife, none, none, 2.0},
                                  cast,
                                  ModRow{kLife, 43.0, none, 100.0},
                                  ModRow{kMana, none, none, 100.0}};
    QTest::newRow("sum: is 96") << StatGroup{WeightedSum, sum, 96.0, 96.0} << true;
    QTest::newRow("sum: under min") << StatGroup{WeightedSum, sum, 97.0, none} << false;
    QTest::newRow("sum: over max") << StatGroup{WeightedSum, sum, none, 95.0} << false;
    const std::vector<ModRow> negative{cast, ModRow{kLife, none, none, -0.5}};
    QTest::newRow("sum: negative weight") << StatGroup{WeightedSum, negative, -9.0, -9.0} << true;
    // 12 * 0.1 is a hair more than 1.2 in binary, and 42 * 0.57 a hair less
    // than 23.94.
    QTest::newRow("sum: is its max on paper")
        << StatGroup{WeightedSum, {ModRow{kCast, none, none, 0.1}}, none, 1.2} << true;
    QTest::newRow("sum: is its min on paper")
        << StatGroup{WeightedSum, {ModRow{kLife, none, none, 0.57}}, 23.94, none} << true;
    QTest::newRow("sum: no match is 0") << StatGroup{WeightedSum, {mana}, 0.0, 0.0} << true;
    QTest::newRow("sum: no match under min") << StatGroup{WeightedSum, {mana}, 1.0, none} << false;
}

// #765: what each type of stat group asks of an item.
void FiltersTest::statGroupTypes()
{
    QFETCH(StatGroup, group);
    QFETCH(bool, matches);
    const auto ring = makeStatRing();
    BuyoutManagerFixture buyoutFixture;
    const FilterCatalog catalog = BuildFilterCatalog(*buyoutFixture.manager, emptyGameData());
    const auto *mods = findFilterSpec(catalog, "Mods");
    QVERIFY(mods);
    QCOMPARE(MatchesFilter(*ring, *mods, ModsState{{group}}), matches);
}

void FiltersTest::statGroupFindsANegatedLine_data()
{
    using enum StatGroupType;
    constexpr auto none = std::nullopt;
    QTest::addColumn<StatGroup>("group");
    QTest::addColumn<bool>("matches");

    const QString increased = "#% increased Movement Speed";
    const QString reduced = "#% reduced Movement Speed";
    QTest::newRow("max is the roll") << StatGroup{And, {ModRow{increased, none, -10.0}}} << true;
    QTest::newRow("max under the roll")
        << StatGroup{And, {ModRow{increased, none, -11.0}}} << false;
    QTest::newRow("across zero") << StatGroup{And, {ModRow{increased, -10.0, 5.0}}} << true;
    QTest::newRow("above zero") << StatGroup{And, {ModRow{increased, 0.0, none}}} << false;
    QTest::newRow("as the line is written")
        << StatGroup{And, {ModRow{reduced, 10.0, none}}} << true;
    QTest::newRow("weighted sum") << StatGroup{WeightedSum,
                                               {ModRow{increased, none, none, 2.0}},
                                               -20.0,
                                               -20.0}
                                  << true;
}

// #780: boots with 10% reduced Movement Speed have the stat the trade site
// names, at -10.
void FiltersTest::statGroupFindsANegatedLine()
{
    QFETCH(StatGroup, group);
    QFETCH(bool, matches);
    const auto data = GameData::Build({.stat_translations = {R"json([
        {"English":[{"condition":[{"min":1}],"format":["#"],"index_handlers":[[]],
                     "string":"{0}% increased Movement Speed"},
                    {"condition":[{"max":-1}],"format":["#"],"index_handlers":[["negate"]],
                     "string":"{0}% reduced Movement Speed"}],
         "ids":["base_movement_velocity_+%"],
         "trade_stats":[{"id":"explicit.stat_2250533757",
                         "text":"#% increased Movement Speed","type":"explicit"}]}
    ])json"}});
    const auto boots = makeFilterItem("slow-boots",
                                      R"json(,
        "explicitMods": [{"description": "10% reduced Movement Speed"}]
    )json",
                                      2,
                                      "Rare",
                                      kIcon,
                                      "Test Item",
                                      true,
                                      *data);
    BuyoutManagerFixture buyoutFixture;
    const FilterCatalog catalog = BuildFilterCatalog(*buyoutFixture.manager, emptyGameData());
    const auto *mods = findFilterSpec(catalog, "Mods");
    QVERIFY(mods);
    QCOMPARE(MatchesFilter(*boots, *mods, ModsState{{group}}), matches);
}

// #765: an item must pass every group, whatever their types.
void FiltersTest::everyStatGroupMustPass()
{
    const auto ring = makeStatRing();
    BuyoutManagerFixture buyoutFixture;
    const FilterCatalog catalog = BuildFilterCatalog(*buyoutFixture.manager, emptyGameData());
    const auto *mods = findFilterSpec(catalog, "Mods");
    QVERIFY(mods);

    const StatGroup hasLife{StatGroupType::And, {ModRow{kLife, 40.0, std::nullopt}}};
    const StatGroup noMana{StatGroupType::Not, {ModRow{kMana, std::nullopt, std::nullopt}}};
    const StatGroup noCast{StatGroupType::Not, {ModRow{kCast, std::nullopt, std::nullopt}}};
    QVERIFY(MatchesFilter(*ring, *mods, ModsState{{hasLife, noMana}}));
    QVERIFY(!MatchesFilter(*ring, *mods, ModsState{{hasLife, noMana, noCast}}));
    QVERIFY(!MatchesFilter(*ring, *mods, ModsState{{noCast, hasLife}}));
    // Every group removed.
    QVERIFY(MatchesFilter(*ring, *mods, ModsState{{}}));
    QVERIFY(!ModsState{{}}.isActive());
}

// #765: a row that is switched off or names no stat is as if it were not
// there, and a group with no other row takes no part: it rejects nothing
// whatever its type and bounds, and does not make the search filtered
// (#271).
void FiltersTest::statRowsThatTakeNoPart()
{
    const auto ring = makeStatRing();
    BuyoutManagerFixture buyoutFixture;
    const FilterCatalog catalog = BuildFilterCatalog(*buyoutFixture.manager, emptyGameData());
    const auto *mods = findFilterSpec(catalog, "Mods");
    QVERIFY(mods);

    const ModRow blank;
    const ModRow offMissing{kMana, std::nullopt, std::nullopt, std::nullopt, false};
    const ModRow offPresent{kLife, std::nullopt, std::nullopt, std::nullopt, false};
    for (const auto type : {StatGroupType::And,
                            StatGroupType::Not,
                            StatGroupType::If,
                            StatGroupType::Count,
                            StatGroupType::WeightedSum}) {
        const ModsState state{{StatGroup{type, {blank, offMissing, offPresent}, 5.0, 6.0}}};
        QVERIFY(!state.isActive());
        QVERIFY2(MatchesFilter(*ring, *mods, state), qPrintable(QString::number(int(type))));
    }

    // Beside a row that takes part.
    const ModRow life{kLife, std::nullopt, std::nullopt};
    const ModsState state{{StatGroup{StatGroupType::And, {offMissing, blank, life}}}};
    QVERIFY(state.isActive());
    QVERIFY(MatchesFilter(*ring, *mods, state));
    QVERIFY(!MatchesFilter(
        *ring,
        *mods,
        ModsState{{StatGroup{StatGroupType::Count, {offPresent, life}, 2.0, std::nullopt}}}));
}

// #784: a stat group that is off is as if it were not there, whatever its
// type and rows, and does not make the search filtered.
void FiltersTest::statGroupThatIsOffTakesNoPart()
{
    const auto ring = makeStatRing();
    BuyoutManagerFixture buyoutFixture;
    const FilterCatalog catalog = BuildFilterCatalog(*buyoutFixture.manager, emptyGameData());
    const auto *mods = findFilterSpec(catalog, "Mods");
    QVERIFY(mods);

    // The ring has life, and no mana.
    StatGroup mana{StatGroupType::And, {ModRow{kMana, std::nullopt, std::nullopt}}};
    QVERIFY(!MatchesFilter(*ring, *mods, ModsState{{mana}}));
    mana.enabled = false;
    QVERIFY(MatchesFilter(*ring, *mods, ModsState{{mana}}));
    QVERIFY(!ModsState{{mana}}.isActive());

    // Beside a group that is on.
    const StatGroup noLife{StatGroupType::Not, {ModRow{kLife, std::nullopt, std::nullopt}}};
    QVERIFY(ModsState({mana, noLife}).isActive());
    QVERIFY(!MatchesFilter(*ring, *mods, ModsState{{mana, noLife}}));
}

// #541: a row names a mod whatever its case. The game data spells this mod
// two ways, for two stats; a row with either spelling, or another, finds
// the line, and its value is checked against the row's range.
void FiltersTest::modsRowFindsAModWhateverItsCase()
{
    // The game data's two entries, of two stats, whose names differ only in
    // case.
    const auto data = GameData::Build({.stat_translations = {R"json([
        {"English":[{"condition":[{}],"format":["+#"],"index_handlers":[[]],
                     "string":"{0}% Chance to Block Spell Damage while holding a Shield"}],
         "ids":["shield_spell_block_%"]},
        {"English":[{"condition":[{}],"format":["+#"],"index_handlers":[[]],
                     "string":"{0}% chance to Block Spell Damage while holding a Shield"}],
         "ids":["block_spells_chance_%_while_holding_shield"]}
    ])json"}});
    const auto item = makeFilterItem("shield",
                                     R"json(,
        "explicitMods": [{"description": "+7% Chance to Block Spell Damage while holding a Shield"}]
    )json",
                                     2,
                                     "Rare",
                                     kIcon,
                                     "Test Item",
                                     true,
                                     *data);
    BuyoutManagerFixture buyoutFixture;
    const FilterCatalog catalog = BuildFilterCatalog(*buyoutFixture.manager, emptyGameData());
    const auto *mods = findFilterSpec(catalog, "Mods");
    QVERIFY(mods);

    for (const QString &name :
         {QString("+#% Chance to Block Spell Damage while holding a Shield"),
          QString("+#% chance to Block Spell Damage while holding a Shield"),
          QString("+#% CHANCE TO BLOCK SPELL DAMAGE WHILE HOLDING A SHIELD")}) {
        ModsState state;
        state.groups.front().rows.push_back(ModRow{name, 5.0, std::nullopt});
        QVERIFY2(MatchesFilter(*item, *mods, state), qPrintable(name));
        state.groups.front().rows.back().min = 8.0;
        QVERIFY2(!MatchesFilter(*item, *mods, state), qPrintable(name));
    }
}

// #675: a Mods row finds an item by a line of an allocated node of its
// crucible tree, and its range is checked against the item's value for that
// mod, which is the sum of its lines of that name whatever their section:
// the wand has `33% increased Spell Damage` as its implicit and
// `13% increased Spell Damage` on an allocated node. A node that gives a
// support gem has its line found too, under the line's own text (#429). A
// line of a node that is not allocated finds nothing: `+12% to Quality` is
// on such a node of the wand's tree and on an allocated one of the bow's.
// Both items as the stash API sent them; the game data's own entries.
void FiltersTest::modsRowFindsAnItemByACrucibleLine()
{
    const auto data = GameData::Build({.stat_translations = {R"json([
        {"English":[{"condition":[{"min":1}],"format":["#"],"index_handlers":[[]],
                     "string":"{0}% increased Spell Damage"},
                    {"condition":[{"max":-1}],"format":["#"],"index_handlers":[["negate"]],
                     "string":"{0}% reduced Spell Damage"}],
         "ids":["spell_damage_+%"]},
        {"English":[{"condition":[{}],"format":["+#"],"index_handlers":[[]],
                     "string":"{0}% to Critical Strike Multiplier for Spell Damage"}],
         "ids":["base_spell_critical_strike_multiplier_+"]},
        {"English":[{"condition":[{}],"format":["+#"],"index_handlers":[[]],
                     "string":"{0}% to Quality"}],
         "ids":["local_item_quality_+"]}
    ])json"}});
    const Item wand = makeTestItem(*data, kCrucibleWand, makeTestStashLocation());
    const Item bow = makeTestItem(*data, kCrucibleBow, makeTestStashLocation());
    BuyoutManagerFixture buyoutFixture;
    const FilterCatalog catalog = BuildFilterCatalog(*buyoutFixture.manager, emptyGameData());
    const auto *mods = findFilterSpec(catalog, "Mods");
    QVERIFY(mods);
    const auto finds = [mods](const Item &item, const ModRow &row) {
        ModsState state;
        state.groups.front().rows.push_back(row);
        return MatchesFilter(item, *mods, state);
    };

    // A line the wand has from a node alone.
    const QString multiplier = "+#% to Critical Strike Multiplier for Spell Damage";
    QVERIFY(finds(wand, ModRow{multiplier, std::nullopt, std::nullopt}));
    QVERIFY(finds(wand, ModRow{multiplier, 50.0, 50.0}));
    QVERIFY(!finds(wand, ModRow{multiplier, 51.0, std::nullopt}));
    QVERIFY(!finds(bow, ModRow{multiplier, std::nullopt, std::nullopt}));

    // The implicit's 33 and the node's 13.
    const QString spell_damage = "#% increased Spell Damage";
    QVERIFY(finds(wand, ModRow{spell_damage, 46.0, 46.0}));
    QVERIFY(!finds(wand, ModRow{spell_damage, std::nullopt, 45.0}));
    QVERIFY(!finds(wand, ModRow{spell_damage, 47.0, std::nullopt}));

    // The bow's node that gives a support gem.
    const QString support = "Socketed Gems are Supported by Level # Iron Grip Support";
    QVERIFY(finds(bow, ModRow{support, 10.0, 10.0}));
    QVERIFY(!finds(wand, ModRow{support, std::nullopt, std::nullopt}));

    // Allocated on the bow, not allocated on the wand.
    const QString quality = "+#% to Quality";
    QVERIFY(finds(bow, ModRow{quality, 12.0, 12.0}));
    QVERIFY(!finds(wand, ModRow{quality, std::nullopt, std::nullopt}));
}

// #229: maps carry no "Map Tier" property; the tier is only in the base
// type. The census in that issue found the property on 0 of 7,273 maps in
// the maintainer's corpus, with base types such as "Map (Tier 16)". The
// base type "Map (Tier N)" is a real RePoE base (class MapKey); "Shaper's
// Orb (Tier N)" is a quest item and has no map tier. The tiers of the maps
// the game sends are in the golden files, a blighted map's among them (#669);
// these are the names and the property no reply at hand has.
void FiltersTest::mapTierFromBaseType_data()
{
    QTest::addColumn<QString>("baseType");
    QTest::addColumn<QString>("property");
    // 0: the reply has no monster level.
    QTest::addColumn<int>("monsterLevel");
    // 0: the item has no tier, and no bound on the tier finds it.
    QTest::addColumn<int>("tier");

    QTest::newRow("a map") << "Map (Tier 16)" << "" << 0 << 16;
    QTest::newRow("a quest item named like one") << "Shaper's Orb (Tier 3)" << "" << 0 << 0;
    QTest::newRow("no map") << "Rusted Sword" << "" << 0 << 0;
    // A property, where an item has one, wins over the base type.
    QTest::newRow("a map with the property") << "Map (Tier 3)" << "7" << 0 << 7;
    // So does the name over the monster level: every blight-ravaged map the
    // trade site was seen to have is of level 85 (T49).
    QTest::newRow("a blight-ravaged map") << "Blight-ravaged Map (Tier 14)" << "" << 85 << 14;
    // The first tier is level 68, and there is none below it (#920).
    QTest::newRow("the level of the first tier") << "Nightmare Map" << "" << 68 << 1;
    QTest::newRow("a level below the first tier") << "Nightmare Map" << "" << 67 << 0;
    // An unexpected shape yields no tier rather than a wrong one.
    QTest::newRow("no number") << "Map (Tier )" << "" << 0 << 0;
    QTest::newRow("no closing bracket") << "Map (Tier 16" << "" << 0 << 0;
    QTest::newRow("no digits") << "Map (Tier x)" << "" << 0 << 0;
    QTest::newRow("text after the tier") << "Map (Tier 3) Extra" << "" << 0 << 0;
}

void FiltersTest::mapTierFromBaseType()
{
    QFETCH(QString, baseType);
    QFETCH(QString, property);
    QFETCH(int, monsterLevel);
    QFETCH(int, tier);

    BuyoutManagerFixture buyoutFixture;
    const FilterCatalog catalog = BuildFilterCatalog(*buyoutFixture.manager, emptyGameData());
    QString fields;
    if (!property.isEmpty()) {
        fields += QString(R"json(,
        "properties": [{"displayMode": 0, "name": "Map Tier", "values": [["%1", 0]]}]
    )json")
                      .arg(property);
    }
    if (monsterLevel != 0) {
        fields += QString(R"json(, "monsterLevel": %1)json").arg(monsterLevel);
    }
    const auto item = makeFilterItem("map", fields, 0, "Normal", kIcon, baseType);
    const FilterSpec &filter = catalog[catalog.indexOf("map_filters.map_tier")];
    const auto found = [&item, &filter](double min, double max) {
        return MatchesFilter(*item, filter, MinMaxState{.min = min, .max = max});
    };
    QCOMPARE(found(0, 99), tier != 0);
    QCOMPARE(found(tier, tier), tier != 0);
    QVERIFY(!found(tier + 1, 99));
}

void FiltersTest::fieldNumber_data()
{
    QTest::addColumn<QString>("text");
    QTest::addColumn<bool>("valid");
    QTest::addColumn<double>("value");
    QTest::newRow("decimal comma") << "0,5" << true << 0.5;
    QTest::newRow("decimal point") << "2.5" << true << 2.5;
    QTest::newRow("surrounding spaces") << " 2.5 " << true << 2.5;
    QTest::newRow("zero") << "0" << true << 0.0;
    QTest::newRow("negative") << "-3" << true << -3.0;
    QTest::newRow("plus sign") << "+4" << true << 4.0;
    QTest::newRow("exponent") << "1e3" << true << 1000.0;
    QTest::newRow("four digits after comma") << "1,0005" << true << 1.0005;
    QTest::newRow("percent sign") << "5%" << false << 0.0;
    QTest::newRow("thousands comma") << "1,000" << false << 0.0;
    QTest::newRow("comma and point") << "1,000.5" << false << 0.0;
    QTest::newRow("two commas") << "1,0,0" << false << 0.0;
    QTest::newRow("letters") << "abc" << false << 0.0;
    QTest::newRow("empty") << "" << false << 0.0;
    QTest::newRow("spaces only") << "   " << false << 0.0;
    QTest::newRow("lone point") << "." << false << 0.0;
    QTest::newRow("infinity") << "inf" << false << 0.0;
    QTest::newRow("not a number") << "nan" << false << 0.0;
}

void FiltersTest::fieldNumber()
{
    QFETCH(QString, text);
    QFETCH(bool, valid);
    QFETCH(double, value);
    const std::optional<double> parsed = ParseFieldNumber(text);
    QCOMPARE(parsed.has_value(), valid);
    if (valid) {
        QCOMPARE(*parsed, value);
    }
}

void FiltersTest::fieldInteger_data()
{
    QTest::addColumn<QString>("text");
    QTest::addColumn<bool>("valid");
    QTest::addColumn<int>("value");
    QTest::newRow("digits") << "3" << true << 3;
    QTest::newRow("surrounding spaces") << " 2 " << true << 2;
    QTest::newRow("zero") << "0" << true << 0;
    QTest::newRow("negative") << "-1" << true << -1;
    QTest::newRow("plus sign") << "+4" << true << 4;
    QTest::newRow("decimal") << "2.5" << false << 0;
    QTest::newRow("decimal comma") << "2,5" << false << 0;
    QTest::newRow("exponent") << "1e3" << false << 0;
    QTest::newRow("trailing letter") << "3r" << false << 0;
    QTest::newRow("letters") << "abc" << false << 0;
    QTest::newRow("empty") << "" << false << 0;
}

void FiltersTest::fieldInteger()
{
    QFETCH(QString, text);
    QFETCH(bool, valid);
    QFETCH(int, value);
    const std::optional<int> parsed = ParseFieldInteger(text);
    QCOMPARE(parsed.has_value(), valid);
    if (valid) {
        QCOMPARE(*parsed, value);
    }
}

ACQ_TEST_GUILESS_MAIN(FiltersTest)

#include "tst_filters.moc"
