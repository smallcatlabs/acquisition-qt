// SPDX-License-Identifier: GPL-3.0-or-later

#include <QTest>

#include <QFile>

#include <limits>
#include <optional>

#include "cruciblerecords.h"
#include "filters/fieldnumber.h"
#include "filters/filtermatchers.h"
#include "filters/filterspec.h"
#include "filters/itemcategories.h"
#include "gamedata.h"
#include "itemlocation.h"
#include "itemsfromwire.h"
#include "modlist.h"
#include "testfixtures.h"
#include "testsuite.h"
#include "util/json_readers.h"

class FiltersTest : public QObject
{
    Q_OBJECT

private slots:
    void everyFilterHasAnIdOfItsOwn();
    void tabFilter();
    void nameFilter();
    void categoryFilter();
    void categoryChoiceMatchesExactly();
    // #779: the trade site's sets of item classes.
    void categorySetFindsItsClasses_data();
    void categorySetFindsItsClasses();
    void categorySetsAreNoClassOfTheGame_data();
    void categorySetsAreNoClassOfTheGame();
    void categorySetsComeFirstWhenTheGameDataHasThem();
    void minMaxFilter();
    void percentPropertyFilters();
    void wardMapAndStackSizeFilters();
    void damageBoundFindsOnlyWeaponsWithThatDamage();
    void defaultAndRequiredFilters();
    void requirementSpellingsAndCatalystQuality();
    void requirementsWithMarkupAreFound();
    void pathOfExile2DamageCritAndBlockAreFound();
    void socketFilters();
    void whiteSocketIsNoOtherColour();
    void linkGroupIsOneGroup();
    void itemWithoutColouredSockets();
    void booleanFilter();
    void booleanPredicates();
    void containerFiltersSelectTheirItems_data();
    void containerFiltersSelectTheirItems();
    void rarityFilter();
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
    void mapTierFromBaseType();
    void mapTierFindsBlightedMaps();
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

static const FilterSpec *findMinMaxFilterSpec(const FilterCatalog &catalog, const QString &caption)
{
    for (const auto &spec : catalog) {
        if ((spec.caption == caption) && std::holds_alternative<MinMaxPayload>(spec.payload)) {
            return &spec;
        }
    }
    return nullptr;
}

static const FilterSpec *findTextFilterSpec(const FilterCatalog &catalog, const QString &caption)
{
    for (const auto &spec : catalog) {
        if ((spec.caption == caption) && std::holds_alternative<TextPayload>(spec.payload)) {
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

void FiltersTest::tabFilter()
{
    BuyoutManagerFixture buyoutFixture;
    const FilterCatalog catalog = BuildFilterCatalog(*buyoutFixture.manager, emptyGameData());
    const auto *tab = findTextFilterSpec(catalog, "Tab");
    QVERIFY(tab);
    QCOMPARE(tab->refreshMode, RefreshMode::Debounced);
    const FilterState defaultState = MakeDefaultState(*tab);
    QVERIFY(std::holds_alternative<TextState>(defaultState));
    QVERIFY(!IsActive(defaultState));

    TextState state{"test"};
    QVERIFY(MatchesFilter(*makeFilterItem("tab-match", ""), *tab, state));
    state.query = "missing";
    QVERIFY(!MatchesFilter(*makeFilterItem("tab-miss", ""), *tab, state));
}

// The items of a real character reply (#418), as AppendWireItems makes them:
// the character's own, and those of its `guardian` or `wickerman` array.
static Items characterReplyItems(const QString &file)
{
    const auto character = json::readCharacter(readScene(file));
    if (!character) {
        return {};
    }
    Items items;
    AppendWireItems(emptyGameData(), *character, ItemLocation(*character), items);
    return items;
}

// #418: on the real replies, the Guardian filter selects exactly the five items
// on character-2's guardian, and the Wickerman filter exactly the two parts
// attached to character-1's Wickerman: never the character's own gear.
void FiltersTest::containerFiltersSelectTheirItems_data()
{
    QTest::addColumn<QString>("caption");
    QTest::addColumn<QString>("file");
    QTest::addColumn<int>("container");
    QTest::addColumn<int>("expected");
    QTest::newRow("guardian") << "Guardian" << "character-guardian.json"
                              << static_cast<int>(ItemLocation::Container::Guardian) << 5;
    QTest::newRow("wickerman") << "Wickerman" << "character-wickerman.json"
                               << static_cast<int>(ItemLocation::Container::Wickerman) << 2;
}

void FiltersTest::containerFiltersSelectTheirItems()
{
    QFETCH(QString, caption);
    QFETCH(QString, file);
    QFETCH(int, container);
    QFETCH(int, expected);
    BuyoutManagerFixture buyoutFixture;
    const FilterCatalog catalog = BuildFilterCatalog(*buyoutFixture.manager, emptyGameData());
    const auto *spec = findFilterSpec(catalog, caption);
    QVERIFY(spec);
    QVERIFY(std::holds_alternative<BoolPayload>(spec->payload));
    QCOMPARE(spec->refreshMode, RefreshMode::Immediate);
    QVERIFY(!IsActive(MakeDefaultState(*spec)));

    // Membership alone is tested here, not in booleanPredicates' matrix: a
    // guardian item can carry other flags too (character-2's Asenath's
    // Gentle Touch is corrupted).
    const Items items = characterReplyItems(file);
    QVERIFY(!items.empty());
    int selected = 0;
    int own = 0;
    for (const auto &item : items) {
        const bool contained = static_cast<int>(item->location().container()) == container;
        own += item->location().container() == ItemLocation::Container::None ? 1 : 0;
        const bool matched = MatchesFilter(*item, *spec, BoolState{true});
        QVERIFY2(matched == contained, qPrintable(item->PrettyName()));
        selected += matched ? 1 : 0;
    }
    QCOMPARE(selected, expected);
    QVERIFY(own > 0); // the character's own gear was there to be rejected
}

void FiltersTest::nameFilter()
{
    BuyoutManagerFixture buyoutFixture;
    const FilterCatalog catalog = BuildFilterCatalog(*buyoutFixture.manager, emptyGameData());
    const auto *name = findTextFilterSpec(catalog, "Name");
    QVERIFY(name);
    QCOMPARE(name->refreshMode, RefreshMode::Debounced);

    TextState state{"alpha"};
    QVERIFY(MatchesFilter(*makeFilterItem("name-match", ""), *name, state));

    state.query = "ALPHA";
    QVERIFY(MatchesFilter(*makeFilterItem("name-match-case", ""), *name, state));

    state.query = "missing";
    QVERIFY(!MatchesFilter(*makeFilterItem("name-miss", ""), *name, state));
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

void FiltersTest::minMaxFilter()
{
    BuyoutManagerFixture buyoutFixture;
    const FilterCatalog catalog = BuildFilterCatalog(*buyoutFixture.manager, emptyGameData());

    for (const QString caption : {"Attacks per Second",
                                  "Critical Chance",
                                  "Damage per Second",
                                  "Physical DPS",
                                  "Elemental DPS",
                                  "Chaos DPS",
                                  "Armour",
                                  "Evasion",
                                  "Energy Shield",
                                  "Ward",
                                  "Block",
                                  "Level",
                                  "Strength",
                                  "Dexterity",
                                  "Intelligence",
                                  "Map Tier",
                                  "Pack Size",
                                  "Item Quantity",
                                  "Item Rarity",
                                  "Atlas Drops",
                                  "Area Level",
                                  "Quality",
                                  "Item Level",
                                  "Gem Level",
                                  "Stack Size"}) {
        const auto *spec = findMinMaxFilterSpec(catalog, caption);
        QVERIFY2(spec, qPrintable(caption));
        QCOMPARE(spec->refreshMode, RefreshMode::Debounced);
        const FilterState defaultState = MakeDefaultState(*spec);
        QVERIFY(std::holds_alternative<MinMaxState>(defaultState));
        QVERIFY(!IsActive(defaultState));
    }

    const auto *crit = findMinMaxFilterSpec(catalog, "Critical Chance");
    QVERIFY(crit);
    const auto withCrit = makeFilterItem("crit",
                                         R"json(,
        "properties": [
            {
                "displayMode": 0,
                "name": "Critical Strike Chance",
                "type": 6,
                "values": [["20", 1]]
            }
        ])json");
    const auto withoutCrit = makeFilterItem("missing-crit", "");

    MinMaxState state;
    state.min = 10.0;
    QVERIFY(MatchesFilter(*withCrit, *crit, state));

    state.min = 25.0;
    QVERIFY(!MatchesFilter(*withCrit, *crit, state));

    state.min.reset();
    state.max = 20.0;
    QVERIFY(MatchesFilter(*withCrit, *crit, state));

    state.max = 19.0;
    QVERIFY(!MatchesFilter(*withCrit, *crit, state));

    state.min = 1.0;
    state.max.reset();
    QVERIFY(!MatchesFilter(*withoutCrit, *crit, state));

    state.min.reset();
    QVERIFY(MatchesFilter(*withoutCrit, *crit, state));
}

// #229: Crit and Block arrive as "8.00%" and "23%". The filters read the
// number, not the display string.
void FiltersTest::percentPropertyFilters()
{
    BuyoutManagerFixture buyoutFixture;
    const FilterCatalog catalog = BuildFilterCatalog(*buyoutFixture.manager, emptyGameData());
    const auto item = makeFilterItem("percent",
                                     R"json(,
        "properties": [
            {"displayMode": 0, "name": "Critical Strike Chance", "values": [["8.00%", 1]]},
            {"displayMode": 0, "name": "Chance to Block", "values": [["23%", 0]]}
        ])json");

    const auto *crit = findMinMaxFilterSpec(catalog, "Critical Chance");
    QVERIFY(crit);
    MinMaxState state;
    state.min = 7.5;
    QVERIFY(MatchesFilter(*item, *crit, state));
    state.min = 8.5;
    QVERIFY(!MatchesFilter(*item, *crit, state));
    state.min.reset();
    state.max = 5.0;
    QVERIFY(!MatchesFilter(*item, *crit, state));

    const auto *block = findMinMaxFilterSpec(catalog, "Block");
    QVERIFY(block);
    state = MinMaxState{};
    state.min = 20.0;
    QVERIFY(MatchesFilter(*item, *block, state));
    state.min = 24.0;
    QVERIFY(!MatchesFilter(*item, *block, state));
}

void FiltersTest::defaultAndRequiredFilters()
{
    BuyoutManagerFixture buyoutFixture;
    const FilterCatalog catalog = BuildFilterCatalog(*buyoutFixture.manager, emptyGameData());
    const auto withoutQuality = makeFilterItem("default-quality", "");
    const auto *quality = findMinMaxFilterSpec(catalog, "Quality");
    QVERIFY(quality);
    MinMaxState qualityState;
    qualityState.min = 0.0;
    QVERIFY(MatchesFilter(*withoutQuality, *quality, qualityState));
    qualityState.min = 1.0;
    QVERIFY(!MatchesFilter(*withoutQuality, *quality, qualityState));

    const auto withRequirement = makeFilterItem("requirement",
                                                R"json(,
        "requirements": [
            {"displayMode": 0, "name": "Level", "values": [["12", 0]]}
        ])json");
    const auto withoutRequirement = makeFilterItem("no-requirement", "");
    const auto *required = findMinMaxFilterSpec(catalog, "Level");
    QVERIFY(required);
    MinMaxState requiredState;
    requiredState.min = 12.0;
    QVERIFY(MatchesFilter(*withRequirement, *required, requiredState));
    QVERIFY(!MatchesFilter(*withoutRequirement, *required, requiredState));
    requiredState.min.reset();
    requiredState.max = 0.0;
    QVERIFY(MatchesFilter(*withoutRequirement, *required, requiredState));
}

// Whether the min/max filter with this caption reads `value` on the item.
static bool finds(const FilterCatalog &catalog, const char *caption, const Item &item, double value)
{
    const auto *filter = findMinMaxFilterSpec(catalog, caption);
    MinMaxState state;
    state.min = value - 0.001;
    state.max = value + 0.001;
    return filter && MatchesFilter(item, *filter, state);
}

// #764: the numbers the trade site filters on that an item has as a property,
// under the trade site's names for them. An item without the property is not
// found once a bound is set, whatever the bound.
void FiltersTest::wardMapAndStackSizeFilters()
{
    BuyoutManagerFixture buyoutFixture;
    const FilterCatalog catalog = BuildFilterCatalog(*buyoutFixture.manager, emptyGameData());

    // No scene has an item with ward.
    const auto crown = makeFilterItem("ward",
                                      R"json(,
        "properties": [
            {"displayMode": 0, "name": "Ward", "type": 54, "values": [["400", 1]]}
        ])json");
    const auto map = readSceneItem("character-guardian.json", "Ceremonial Map of Miring (Tier 16)");
    const auto ofTab = [](const QString &file, const QString &typeLine) {
        const SceneTab tab = readSceneTab(file, emptyGameData());
        const auto item = std::ranges::find(tab.items, typeLine, &Item::typeLine);
        return item == tab.items.end() ? nullptr : *item;
    };
    const auto blighted = ofTab("stash-blighted-maps.json", "Blighted Map (Tier 11)");
    const auto research = ofTab("stash-in-folder.json", "Sanctum Vaults Research");
    QVERIFY(blighted);
    QVERIFY(research);
    // "21/40": the count, not the size of a full stack.
    const auto scrolls = readSceneItem("character-wickerman.json", "Scroll of Wisdom");
    const auto without = makeFilterItem("without", "");

    struct Expected
    {
        const char *caption;
        const Item *item;
        double value;
    };
    for (const auto &[caption, item, value] :
         {Expected{"Ward", crown.get(), 400},
          Expected{"Pack Size", map.get(), 9},
          Expected{"Item Quantity", blighted.get(), 5},
          Expected{"Item Rarity", map.get(), 14},
          // The game sends the name in its markup, "[AtlasDropScaling|Atlas Drops]".
          Expected{"Atlas Drops", map.get(), 23},
          Expected{"Area Level", research.get(), 83},
          Expected{"Stack Size", scrolls.get(), 21}}) {
        QVERIFY2(finds(catalog, caption, *item, value), caption);
        QVERIFY2(!finds(catalog, caption, *item, value + 1), caption);
        const auto *filter = findMinMaxFilterSpec(catalog, caption);
        QVERIFY2(!MatchesFilter(*without, *filter, MinMaxState{0.0, std::nullopt}), caption);
        QVERIFY2(!MatchesFilter(*without, *filter, MinMaxState{std::nullopt, 1000.0}), caption);
    }
}

// #776: a max on a weapon's damage does not find what deals none of it: a ring,
// or an axe with no chaos damage. Without a bound the filter finds both.
void FiltersTest::damageBoundFindsOnlyWeaponsWithThatDamage()
{
    BuyoutManagerFixture buyoutFixture;
    const FilterCatalog catalog = BuildFilterCatalog(*buyoutFixture.manager, emptyGameData());
    const auto ring = readSceneItem("character-wickerman.json", "Topaz Ring");
    // 11-21 physical, 1.50 attacks a second.
    const auto axe = readSceneItem("character-wickerman.json", "Boarding Axe");

    struct Expected
    {
        const char *caption;
        bool findsAxe;
    };
    for (const auto &[caption, findsAxe] : {Expected{"Damage per Second", true},
                                            Expected{"Physical DPS", true},
                                            Expected{"Elemental DPS", false},
                                            Expected{"Chaos DPS", false},
                                            Expected{"Attacks per Second", true},
                                            Expected{"Critical Chance", true}}) {
        const auto *filter = findMinMaxFilterSpec(catalog, caption);
        QVERIFY2(filter, caption);
        const MinMaxState atMost100{std::nullopt, 100.0};
        QVERIFY2(!MatchesFilter(*ring, *filter, atMost100), caption);
        QVERIFY2(!MatchesFilter(*ring, *filter, MinMaxState{0.0, std::nullopt}), caption);
        QVERIFY2(MatchesFilter(*axe, *filter, atMost100) == findsAxe, caption);
        QVERIFY2(!IsActive(MakeDefaultState(*filter)), caption);
        QVERIFY2(MatchesFilter(*ring, *filter, MinMaxState{}), caption);
        QVERIFY2(MatchesFilter(*axe, *filter, MinMaxState{}), caption);
    }
}

// #645: Path of Exile 2 names an attribute requirement in the game's markup,
// "[Intelligence|Int]" or "[Strength|Strength]".
void FiltersTest::requirementsWithMarkupAreFound()
{
    BuyoutManagerFixture buyoutFixture;
    const FilterCatalog catalog = BuildFilterCatalog(*buyoutFixture.manager, emptyGameData());

    const auto mask = readSceneItem("poe2-character-null-override.json", "Hooded Mask");
    QVERIFY(finds(catalog, "Level", *mask, 16));
    QVERIFY(finds(catalog, "Dexterity", *mask, 15));
    QVERIFY(finds(catalog, "Intelligence", *mask, 15));
    const auto hammer = readSceneItem("poe2-character-granted-skill.json",
                                      "Heated Smithing Hammer of the Brute");
    QVERIFY(finds(catalog, "Strength", *hammer, 11));
}

// #645: Path of Exile 2 sends a property for each element, "Fire Damage",
// where Path of Exile 1 sends one "Elemental Damage", and has names of its
// own for the critical strike chance and the chance to block.
void FiltersTest::pathOfExile2DamageCritAndBlockAreFound()
{
    BuyoutManagerFixture buyoutFixture;
    const FilterCatalog catalog = BuildFilterCatalog(*buyoutFixture.manager, emptyGameData());

    // 5-9 physical and 8-14 fire, 1.40 attacks a second.
    const auto hammer = readSceneItem("poe2-character-granted-skill.json",
                                      "Heated Smithing Hammer of the Brute");
    QVERIFY(finds(catalog, "Physical DPS", *hammer, 9.8));
    QVERIFY(finds(catalog, "Elemental DPS", *hammer, 15.4));
    QVERIFY(finds(catalog, "Damage per Second", *hammer, 25.2));
    QVERIFY(finds(catalog, "Critical Chance", *hammer, 5));

    const auto shield = readSceneItem("poe2-character-granted-skill.json",
                                      "Splintered Tower Shield");
    QVERIFY(finds(catalog, "Block", *shield, 26));

    // No scene has a weapon of two elements: these names are written after
    // the fire damage's.
    const auto elements = makeFilterItem("elements",
                                         R"json(,
        "properties": [
            {"displayMode": 0, "name": "Cold Damage", "type": 10, "values": [["10-20", 5]]},
            {"displayMode": 0, "name": "Lightning Damage", "type": 10, "values": [["1-29", 6]]},
            {"displayMode": 0, "name": "Attacks per Second", "type": 13, "values": [["2.00", 0]]}
        ])json");
    QVERIFY(finds(catalog, "Elemental DPS", *elements, 60));
}

// #263: requirements arrive as both "Int" and "Intelligence" (likewise Str
// and Dex), and catalyst quality as "Quality (<kind>)".
void FiltersTest::requirementSpellingsAndCatalystQuality()
{
    BuyoutManagerFixture buyoutFixture;
    const FilterCatalog catalog = BuildFilterCatalog(*buyoutFixture.manager, emptyGameData());

    const auto longForm = makeFilterItem("long-form",
                                         R"json(,
        "requirements": [
            {"displayMode": 0, "name": "Level", "values": [["68", 0]]},
            {"displayMode": 1, "name": "Strength", "values": [["111", 0]]},
            {"displayMode": 1, "name": "Dexterity", "values": [["98", 0]]},
            {"displayMode": 1, "name": "Intelligence", "values": [["242", 0]]}
        ])json");
    const auto shortForm = makeFilterItem("short-form",
                                          R"json(,
        "requirements": [
            {"displayMode": 0, "name": "Level", "values": [["68", 0]]},
            {"displayMode": 1, "name": "Str", "values": [["111", 0]]},
            {"displayMode": 1, "name": "Dex", "values": [["98", 0]]},
            {"displayMode": 1, "name": "Int", "values": [["242", 0]]}
        ])json");

    struct Expected
    {
        const char *caption;
        double value;
    };
    for (const auto &[caption, value] : {Expected{"Strength", 111.0},
                                         Expected{"Dexterity", 98.0},
                                         Expected{"Intelligence", 242.0}}) {
        const auto *spec = findMinMaxFilterSpec(catalog, caption);
        QVERIFY2(spec, caption);
        MinMaxState state;
        state.min = value;
        state.max = value;
        QVERIFY2(MatchesFilter(*longForm, *spec, state), caption);
        QVERIFY2(MatchesFilter(*shortForm, *spec, state), caption);
        state.min = value + 1;
        state.max.reset();
        QVERIFY2(!MatchesFilter(*longForm, *spec, state), caption);
    }

    const auto catalyst = makeFilterItem("catalyst",
                                         R"json(,
        "properties": [
            {"displayMode": 0, "name": "Stack Size", "values": [["3/10", 0]]},
            {"displayMode": 0, "name": "Quality (Attribute Modifiers)", "values": [["+20%", 1]]}
        ])json");
    const auto *quality = findMinMaxFilterSpec(catalog, "Quality");
    QVERIFY(quality);
    MinMaxState qualityState;
    qualityState.min = 15.0;
    QVERIFY(MatchesFilter(*catalyst, *quality, qualityState));
    qualityState.min = 21.0;
    QVERIFY(!MatchesFilter(*catalyst, *quality, qualityState));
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
            {"group": 0, "attr": "DV", "sColour": "DV"}
        ])json");
    for (const auto *spec : {sockets, groups}) {
        QVERIFY(MatchesFilter(*resonator, *spec, SocketsState{.min = 2, .max = 2}));
        QVERIFY(!MatchesFilter(*resonator, *spec, SocketsState{.max = 1}));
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

void FiltersTest::booleanPredicates()
{
    BuyoutManagerFixture buyoutFixture;
    const FilterCatalog catalog = BuildFilterCatalog(*buyoutFixture.manager, emptyGameData());
    const auto ordinary = makeFilterItem("ordinary", "");

    // One item per predicate, each setting only the flag that predicate is
    // supposed to read. Every item is then checked against every other
    // predicate, so a payload wired to the wrong Item accessor fails here
    // rather than passing on an item that happens to have every flag set.
    struct BooleanCase
    {
        QString caption;
        std::shared_ptr<Item> item;
        // The choice that finds the item and not an ordinary one.
        bool choice = true;
    };
    const std::vector<BooleanCase> cases{
        {"Alternate Art",
         makeFilterItem("alt-art", "", 2, "Rare", "https://web.poecdn.com/image/RedBeak2.png")},
        {"Priced", makeFilterItem("priced", "")},
        {"Identified",
         makeFilterItem("unidentified",
                        "",
                        2,
                        "Rare",
                        "https://web.poecdn.com/image/test.png",
                        "Test Item",
                        false),
         false},
        {"Influenced", makeFilterItem("influenced", R"json(, "influences": {"shaper": true})json")},
        {"Crafted",
         makeFilterItem(
             "crafted",
             R"json(, "explicitMods": [{"description": "Crafted modifier", "flags": {"crafted": true}}])json")},
        {"Enchanted",
         makeFilterItem("enchanted", R"json(, "enchantMods": ["Enchanted modifier"])json")},
        {"Corrupted", makeFilterItem("corrupted", R"json(, "corrupted": true)json")},
        {"Fractured Item", makeFilterItem("fractured", R"json(, "fractured": true)json")},
        {"Split", makeFilterItem("split", R"json(, "split": true)json")},
        {"Synthesised Item", makeFilterItem("synthesized", R"json(, "synthesised": true)json")},
        {"Foulborn", makeFilterItem("mutated", R"json(, "mutated": true)json")},
        {"Searing Exarch Item", makeFilterItem("searing", R"json(, "searing": true)json")},
        {"Eater of Worlds Item", makeFilterItem("tangled", R"json(, "tangled": true)json")},
        {"Mirrored", makeFilterItem("mirrored", R"json(, "duplicated": true)json")},
        {"Veiled",
         makeFilterItem(
             "veiled",
             R"json(, "veiled": true, "veiledMods": [{"description": "Veiled Suffix", "image": "Suffix02", "flags": {"veiled": true}}])json")},
    };

    // The priced predicate reads the buyout manager rather than the item JSON.
    const auto &pricedItem = cases.at(1).item;
    buyoutFixture.manager->Set(*pricedItem, makeChaosBuyout(5.0));

    for (const auto &current : cases) {
        const auto *spec = findFilterSpec(catalog, current.caption);
        QVERIFY2(spec, qPrintable(current.caption));
        QVERIFY(std::holds_alternative<BoolPayload>(spec->payload));
        QCOMPARE(spec->refreshMode, RefreshMode::Immediate);
        const FilterState defaultState = MakeDefaultState(*spec);
        QVERIFY(std::holds_alternative<BoolState>(defaultState));
        QVERIFY(!IsActive(defaultState));

        // Tells its own item from a plain one, whichever is chosen.
        verifyBooleanPredicate(*spec,
                               current.choice ? current.item : ordinary,
                               current.choice ? ordinary : current.item);

        // ...and rejects every other predicate's item. This includes the
        // Influenced/Fractured and Influenced/Synthesized pairs: the F38 fix
        // gave the Influenced filter its own six-influence predicate, so the
        // fractured/synthesised markers on Item's influence list no longer
        // leak into it.
        for (const auto &other : cases) {
            if (other.caption == current.caption) {
                continue;
            }
            const bool matched = MatchesFilter(*other.item, *spec, BoolState{current.choice});
            QVERIFY2(!matched,
                     qPrintable(
                         QString("%1 matched the %2 item").arg(current.caption, other.caption)));
        }
    }

    // #680: a bench craft that has been fractured is still a craft. The API
    // flags the line both ways and the item fractured, so each of the two
    // filters finds the item, and no other filter does.
    const auto fracturedCraft = makeFilterItem(
        "fractured-craft",
        R"json(, "fractured": true, "explicitMods": [{"description": "+25 to Strength", "flags": {"fractured": true, "crafted": true}}])json");
    for (const auto &current : cases) {
        const auto *spec = findFilterSpec(catalog, current.caption);
        QVERIFY2(spec, qPrintable(current.caption));
        const bool expected = (current.caption == "Crafted")
                              || (current.caption == "Fractured Item");
        QVERIFY2(MatchesFilter(*fracturedCraft, *spec, BoolState{current.choice}) == expected,
                 qPrintable(current.caption));
    }

    // #764: an item corrupted twice is corrupted as well, so both filters
    // find it, and no other does; one corrupted once is not corrupted twice.
    const auto *twice = findFilterSpec(catalog, "Twice Corrupted");
    QVERIFY(twice);
    const auto twiceCorrupted
        = makeFilterItem("twice-corrupted",
                         R"json(, "corrupted": true, "doubleCorrupted": true)json");
    verifyBooleanPredicate(*twice, twiceCorrupted, ordinary);
    for (const auto &current : cases) {
        QVERIFY2(!MatchesFilter(*current.item, *twice, BoolState{true}),
                 qPrintable(current.caption));
        const auto *spec = findFilterSpec(catalog, current.caption);
        QVERIFY2(MatchesFilter(*twiceCorrupted, *spec, BoolState{current.choice})
                     == (current.caption == "Corrupted"),
                 qPrintable(current.caption));
    }

    // The altart predicate is an icon-needle list, so check a few more needles.
    const auto *altart = findFilterSpec(catalog, "Alternate Art");
    QVERIFY(altart);
    for (const QString needle : {"RedBeak2.png", "dGlsbGF0ZUFsdCI7czoy", "WinterHeart.png"}) {
        const auto item = makeFilterItem("alt-" + needle,
                                         "",
                                         2,
                                         "Rare",
                                         "https://web.poecdn.com/image/" + needle);
        QVERIFY(MatchesFilter(*item, *altart, BoolState{true}));
    }
}

void FiltersTest::rarityFilter()
{
    BuyoutManagerFixture buyoutFixture;
    const FilterCatalog catalog = BuildFilterCatalog(*buyoutFixture.manager, emptyGameData());
    const auto *rarity = findComboFilterSpec(catalog, "Rarity");
    QVERIFY(rarity);
    QCOMPARE(rarity->refreshMode, RefreshMode::Debounced);
    const auto *payload = std::get_if<ComboPayload>(&rarity->payload);
    QVERIFY(payload);
    QCOMPARE(payload->matchKind, ComboMatchKind::Rarity);
    QCOMPARE(payload->anySentinel, kAnyFilterChoice);

    const auto normal = makeFilterItem("normal", "", 0, "Normal");
    const auto rare = makeFilterItem("rare", "", 2, "Rare");
    const auto unique = makeFilterItem("unique", "", 3, "Unique");
    const auto foil = makeFilterItem("foil", "", 9, "Foil");

    ComboState state{"Any Non-Unique"};
    QVERIFY(MatchesFilter(*normal, *rarity, state));
    QVERIFY(MatchesFilter(*rare, *rarity, state));
    QVERIFY(!MatchesFilter(*unique, *rarity, state));

    state.value = "Unique";
    QVERIFY(MatchesFilter(*unique, *rarity, state));
    QVERIFY(!MatchesFilter(*foil, *rarity, state));

    state.value = "Unique (Foil)";
    QVERIFY(MatchesFilter(*foil, *rarity, state));
    QVERIFY(!MatchesFilter(*unique, *rarity, state));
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
// Orb (Tier N)" is a quest item and has no map tier.
void FiltersTest::mapTierFromBaseType()
{
    BuyoutManagerFixture buyoutFixture;
    const FilterCatalog catalog = BuildFilterCatalog(*buyoutFixture.manager, emptyGameData());
    const auto *tier = findMinMaxFilterSpec(catalog, "Map Tier");
    QVERIFY(tier);

    const auto map16 = makeFilterItem("map16", "", 2, "Rare", kIcon, "Map (Tier 16)");
    const auto map3 = makeFilterItem("map3", "", 0, "Normal", kIcon, "Map (Tier 3)");
    const auto orb = makeFilterItem("orb", "", 0, "Normal", kIcon, "Shaper's Orb (Tier 3)");
    const auto sword = makeFilterItem("sword", "", 2, "Rare", kIcon, "Rusted Sword");

    MinMaxState state;
    state.min = 14.0;
    QVERIFY(MatchesFilter(*map16, *tier, state));
    QVERIFY(!MatchesFilter(*map3, *tier, state));
    QVERIFY(!MatchesFilter(*orb, *tier, state));
    QVERIFY(!MatchesFilter(*sword, *tier, state));

    state.min.reset();
    state.max = 5.0;
    QVERIFY(MatchesFilter(*map3, *tier, state));
    QVERIFY(!MatchesFilter(*map16, *tier, state));
    QVERIFY(!MatchesFilter(*orb, *tier, state));
    QVERIFY(!MatchesFilter(*sword, *tier, state));

    // A property, where an item has one, wins over the base type.
    const auto withProperty = makeFilterItem("map-property",
                                             R"json(,
        "properties": [{"displayMode": 0, "name": "Map Tier", "values": [["7", 0]]}]
    )json",
                                             0,
                                             "Normal",
                                             kIcon,
                                             "Map (Tier 3)");
    QVERIFY(!MatchesFilter(*withProperty, *tier, state));
    state.max = 7.0;
    QVERIFY(MatchesFilter(*withProperty, *tier, state));

    // An unexpected shape yields no tier rather than a wrong one.
    state = MinMaxState{.min = 0.0, .max = std::nullopt};
    for (const QString base :
         {"Map (Tier )", "Map (Tier 16", "Map (Tier x)", "Map (Tier 3) Extra"}) {
        QVERIFY2(!MatchesFilter(*makeFilterItem("odd", "", 0, "Normal", kIcon, base), *tier, state),
                 qPrintable(base));
    }
}

// #669: a blighted map is named after its map, "Blighted Map (Tier 11)",
// and the filter finds it by the tier in that name. The scene is a Blight
// tab's reply: two blighted maps, of tiers 1 and 11.
void FiltersTest::mapTierFindsBlightedMaps()
{
    BuyoutManagerFixture buyoutFixture;
    const FilterCatalog catalog = BuildFilterCatalog(*buyoutFixture.manager, emptyGameData());
    const auto *tier = findMinMaxFilterSpec(catalog, "Map Tier");
    QVERIFY(tier);

    const SceneTab tab = readSceneTab("stash-blighted-maps.json", emptyGameData());
    QCOMPARE(tab.items.size(), size_t{2});
    // The scene's maps the filter finds, by their type lines, sorted.
    const auto found = [&tab, tier](const MinMaxState &state) {
        QStringList names;
        for (const auto &item : tab.items) {
            if (MatchesFilter(*item, *tier, state)) {
                names << item->typeLine();
            }
        }
        names.sort();
        return names;
    };
    const QString tier1 = "Blighted Map (Tier 1)";
    const QString tier11 = "Blighted Map (Tier 11)";

    QCOMPARE(found({.min = 1.0, .max = std::nullopt}), QStringList({tier1, tier11}));
    QCOMPARE(found({.min = 11.0, .max = std::nullopt}), QStringList({tier11}));
    QCOMPARE(found({.min = 12.0, .max = std::nullopt}), QStringList());
    QCOMPARE(found({.min = std::nullopt, .max = 10.0}), QStringList({tier1}));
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
