// SPDX-License-Identifier: GPL-3.0-or-later

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QTest>

#include <algorithm>
#include <clocale>
#include <cmath>
#include <map>
#include <memory>
#include <string>

#include "cruciblerecords.h"
#include "gamedata.h"
#include "item.h"
#include "itemsfromwire.h"
#include "logcapture.h"
#include "modlist.h"
#include "modnamelist.h"
#include "pseudomods.h"
#include "testfixtures.h"
#include "testsuite.h"
#include "util/json_readers.h"
#include "util/util.h"

// Item is built once from a wire item; these tests pin what its constructor
// derives from the game's own formats.
class ItemTest : public QObject
{
    Q_OBJECT

private slots:
    void sameModInTwoSectionsIsSummed();
    void aPseudoModCountsAModByItsWeight();
    void allResistancesCountsForEachResistance();
    void theSitesOtherTotalsSumTheirMods();
    void aTotalNamedLikeAModIsApartFromIt();
    void theTotalOfItemRarityCountsBothOfItsTexts();
    void numericPropertiesKeepDisplayStrings();
    void stackSizeCount();
    void matchModWritesOutputOnMismatch();
    void md5OfATextNeverChanges_data();
    void md5OfATextNeverChanges();
    void requirementNamesAreCanonical();
    void catalystQualityCountsAsQuality();
    void resonatorAndAbyssSocketsHaveNoColour();
    void valuelessModStoresZero();
    void decimalModValueIgnoresProcessLocale();
    void ignoredFirstFormatStillSubstitutesTheRest();
    void resonatorSocketsExportAsResonators();
    void colourOnlySocketsUseTheColourAlphabet();
    void vestigialAndDesecratedModsAreKept();
    void realRingModTable();
    void totalEnergyShieldSumsEverySection();
    void templateWithLiteralNumber();
    void negativeRollReducesResistanceTotals();
    void aNegatedLineIsAlsoTheSitesStatBelowZero();
    void aNegatedLineAddsToTheSameStatAndItsTotals();
    void aLineIsAlsoFiledUnderItsSources();
    void aSourceSumsItsOwnLines();
    void aNegatedLineKeepsItsSourceUnderBothNames();
    void itemsShareTheGameDatasNames();
    void rangeIsAveraged();
    void clusterNotableIsPresent();
    void literalSignWinsOverSignedPlaceholder();
    void pathOfBuildingTakesGearFlasksAndJewels();
    void pathOfBuildingTakesNoItemOfPathOfExile2();
    void aGemNamedLikeTwoSwordsIsAGem();
    void aTransfiguredGemIsFoundByTheNameBeforeItsLastOf();
    void blightedMapsAndGreaterVisceraAreFoundWithoutTheirPrefix();
    // #669: the tier of such a map.
    void aBlightedMapHasTheTierInItsName();
    void aGemTheGameDataCallsUnreleasedIsAGem();
    void aCapturedBeastIsOfTheApplicationsOwnClass();
    void pathOfBuildingClassesMatchGameData();
    void copiedTextIsTheGamesOwnFormat();
    void copiedTextHasTheItemsProperties();
    void copiedTextWritesAugmentedAndPatternedValues();
    void copiedTextMarksARequirementAModHasChanged();
    void copiedTextPlacesInfluencesAsTheGameDoes();
    void copiedTextWritesMirroredAndTheNote();
    void copiedTextWritesTwiceCorrupted();
    void copiedTextWritesTheFoil();
    void copiedTextWritesAFlasksUtilityMods();
    void copiedTextWritesScourgeLines();
    void scourgeLinesFeedThePseudoMods();
    // #551: the affix side of a fractured, a crafted and a rare-only mod.
    void copiedTextNamesTheSideOfAFracturedAndACraftedMod();
    void copiedTextNamesTheSidesOfRealItems();
    void copiedTextNamesNoSideItCannotDecide();
    // #668: a line both crafted and fractured.
    void copiedTextNamesBothKindsOfALineCraftedAndFractured();
    // #680: such a line makes its item crafted.
    void anItemIsCraftedByALineThatIsFracturedAsWell();
    void copiedTextGivesACraftedAndFracturedLineNoWrongSide();
    // #666: the allocated nodes of a crucible tree.
    void copiedTextWritesTheAllocatedCrucibleNodes();
    void copiedTextOrdersCrucibleNodesByTheirNumber();
    void copiedTextWritesACrucibleSupportNodeWithItsLine();
    void copiedTextWritesATreeWhoseOnlyNodeIsASupportNode();
    void copiedTextPairsCrucibleSupportNodesAndLinesInOrder();
    void copiedTextWritesNoCrucibleNodeWithoutLines();
    void copiedTextReadsMarkupInACrucibleLine();
    void copiedTextNamesNoTierTheApiDoesNotSend();
    void copiedTextWritesTheCrucibleSectionAfterAnInfluence();
    void copiedTextWritesTheCrucibleSectionLastButForTheNote();
    // #675: the lines of those nodes among the item's mod lines.
    void allocatedCrucibleLinesAreASectionOfTheItem();
    void aCrucibleLineIsSummedWithTheSameModElsewhere();
    void crucibleLinesFeedThePseudoMods();
    void theModsFilterOffersTheNameOfACrucibleLine();
    void pseudoModNeedsAValue();
    // #645: the lines a rune gives the Path of Exile 2 item it is in.
    void aRunesLinesCountAsTheItemsOwn();
    void aBondedLineStaysUnderItsOwnText();
    void aFlasksEffectIsNotAModOfTheItem();
    // #391: the game's [id|text] markup.
    void markupInAModLineIsReadAsItsText();
    void markupInAPropertyNameIsReadAsItsText();
    void markupInAModNameIsReadAsItsText();
    // #420: the bare [word] form.
    void bareBracketsAreReadAsTheirWord();
    void aCardsRewardIsReadWithoutItsTag();
    // #429: lines that fit no mod name of the game data.
    void lineWithoutAModNameIsFiledUnderItsText();
    void describingLinesAreNotFiled();
    void aLineWithoutTextHasNoName();
    void ownTextNamesAreKnownToTheItem();
    void ownTextNamesJoinTheModList();
    void modNameListsAreTheirOwn();
    void sourcedNamesComeAfterPlainOnes();
    void aSourcedNameIsKnownByItsPlainName();
    // #541: what the Mods filter offers for what is typed.
    void modNameMatchesHoldTheTextOrItsWords();
    void pseudoModsAreFoundByTheirKind();
    void modNameMatchesRankWordStartsThenShortNames();
    void modNameMatchesRankNamesOfMoreItemsFirst();
    void modNameCountTakesCaseTwinsAsOneName();
    void modNameListHoldsCaseTwinsOnce();
    void caseTwinLinesAreOneMod();
    // #430, ruling 7, in place of #419's list.
    void placeholderForANameGivesNoModName();
    // #560: a report that can repeat for every item.
    void aRepeatedReportIsAtWarningOnceAndThenAtDebug();
    void everyOccurrenceIsAtWarningWhileAskedFor();
    // #668: fractured and crafted together are not reported.
    void aLineCraftedAndFracturedIsReportedOnlyWithMore();
};

// Real RePoE game data, whole entries cut from its files (see
// tests/fixtures/repoe/README.md). The excerpt cut for the sample of replies
// is cut again with the sample, so a test that needs an entry reads it here
// (the payloads_boundary test).
static QByteArray readRepoeFixture(const char *name)
{
    const QString path = QFINDTESTDATA(QString("fixtures/repoe/%1").arg(name));
    QFile file(path);
    if (path.isEmpty() || !file.open(QIODevice::ReadOnly)) {
        qFatal("missing RePoE fixture %s", name);
    }
    return file.readAll();
}

static std::shared_ptr<const GameData> realStatTranslations()
{
    return GameData::Build({.stat_translations = {readRepoeFixture("stat_translations.json")}});
}

// Game data of these stat translations alone.
static std::shared_ptr<const GameData> statTranslations(const char *json)
{
    return GameData::Build({.stat_translations = {json}});
}

// The fixture shape of tst_filters.cpp's makeFilterItem: a minimal wire item
// with extra JSON appended, built from `gameData`.
static std::shared_ptr<Item> makeItem(const GameData &gameData,
                                      const QString &id,
                                      const QString &extraJson)
{
    const QByteArray json = QString(R"json({
        "baseType": "Leather Belt",
        "frameType": 2,
        "frameTypeId": "Rare",
        "h": 1,
        "icon": "https://web.poecdn.com/image/test.png",
        "id": "%1",
        "identified": true,
        "ilvl": 84,
        "name": "Test Item",
        "typeLine": "Leather Belt",
        "verified": false,
        "w": 2,
        "x": 0,
        "y": 0%2
    })json")
                                .arg(id, extraJson)
                                .toUtf8();
    return std::make_shared<Item>(makeTestItem(gameData, json.constData(), makeTestStashLocation()));
}

// The same, built from no game data.
static std::shared_ptr<Item> makeItem(const QString &id, const QString &extraJson)
{
    return makeItem(emptyGameData(), id, extraJson);
}

// #645: the sandals have "+10% to [Resistances|Fire Resistance]" from their
// rune alone. The rest of what the rune gives them begins "Bonded:" and is no
// part of the +32 to maximum Life they have themselves.
void ItemTest::aRunesLinesCountAsTheItemsOwn()
{
    const auto sandals = readSceneItem("poe2-character-null-override.json",
                                       "Wrapped Sandals",
                                       *realStatTranslations());
    const ModTable &table = sandals->mod_table();
    QVERIFY(table.contains("+#% to Fire Resistance"));
    QCOMPARE(table.at("+#% to Fire Resistance"), 10.0);
    QCOMPARE(table.at("+#% total to Fire Resistance"), 10.0);
    QCOMPARE(table.at("Bonded: +# to maximum Life"), 20.0);
    QCOMPARE(table.at("+# to maximum Life"), 32.0);
}

// #645: a "Bonded:" line works for one class only, so it adds to no mod and
// no pseudo-mod, also where the line after the word is one that would.
void ItemTest::aBondedLineStaysUnderItsOwnText()
{
    const auto item = makeItem(*realStatTranslations(), "bonded", R"json(,
        "runeMods": ["[ShamanOnlyMods|Bonded]: +20% to [Resistances|Fire Resistance]"],
        "explicitMods": [{"description": "+5% to [Resistances|Fire Resistance]"}]
    )json");
    const ModTable &table = item->mod_table();
    QCOMPARE(table.at("Bonded: +#% to Fire Resistance"), 20.0);
    QCOMPARE(table.at("+#% to Fire Resistance"), 5.0);
    QCOMPARE(table.at("+#% total to Fire Resistance"), 5.0);
}

// #645: a flask gives its effect only while it is in use, so a search for
// fire resistance, or for total resistances, does not find the flask by it.
void ItemTest::aFlasksEffectIsNotAModOfTheItem()
{
    const auto flask = readSceneItem("character-guardian.json",
                                     "Ruby Flask",
                                     *realStatTranslations());
    const ModTable &table = flask->mod_table();
    QCOMPARE(table,
             (ModTable{{"Used when Charges reach full", 0},
                       {"enchant Used when Charges reach full", 0}}));
}

// #262: the same mod on two sections adds up. Pseudo-mods are computed per
// mod line, independently of the natural-mod entry, so the sum must not
// reach a pseudo total twice.
void ItemTest::sameModInTwoSectionsIsSummed()
{
    const auto data = statTranslations(R"json([
        {"English":[{"format":["+#"],"string":"{0} to maximum Life"}]},
        {"English":[{"format":["+#"],"string":"{0}% to Fire Resistance"}]}
    ])json");

    const auto item = makeItem(*data, "life-twice", R"json(,
        "implicitMods": [{"description": "+30 to maximum Life"},
                         {"description": "+10% to Fire Resistance"}],
        "explicitMods": [{"description": "+80 to maximum Life"},
                         {"description": "+20% to Fire Resistance"}]
    )json");

    const ModTable &table = item->mod_table();
    QCOMPARE(table.at("+# to maximum Life"), 110.0);
    QCOMPARE(table.at("+#% to Fire Resistance"), 30.0);

    // Pseudo totals that include these lines count each line once.
    QCOMPARE(table.at("+#% total to Fire Resistance"), 30.0);
    QCOMPARE(table.at("+#% total Elemental Resistance"), 30.0);
    QCOMPARE(table.at("+#% total Resistance"), 30.0);
    QCOMPARE(table.at("+# total maximum Life"), 110.0);
}

// The trade site's total life is the life and half of what each line gives in
// Strength, and a half is kept (T42); its total mana is the same with
// Intelligence (T43).
void ItemTest::aPseudoModCountsAModByItsWeight()
{
    const auto data = statTranslations(R"json([
        {"English":[{"format":["+#"],"string":"{0} to maximum Life"}]},
        {"English":[{"format":["+#"],"string":"{0} to Strength"}]},
        {"English":[{"format":["+#"],"string":"{0} to all Attributes"}]},
        {"English":[{"format":["+#"],"string":"{0} to Dexterity and Intelligence"}]}
    ])json");

    const auto item = makeItem(*data, "life", R"json(,
        "explicitMods": [{"description": "+80 to maximum Life"},
                         {"description": "+31 to Strength"},
                         {"description": "+10 to all Attributes"}]
    )json");
    QCOMPARE(item->mod_table().at("+# total maximum Life"), 100.5);
    QCOMPARE(item->mod_table().at("+# total maximum Mana"), 5.0);
    QCOMPARE(item->mod_table().at("+# total to Strength"), 41.0);

    // Neither needs a line of life or mana.
    const auto strength = makeItem(*data, "strength", R"json(,
        "explicitMods": [{"description": "+31 to Strength"}]
    )json");
    QCOMPARE(strength->mod_table().at("+# total maximum Life"), 15.5);
    QVERIFY(!strength->mod_table().contains("+# total maximum Mana"));
    const auto intelligence = makeItem(*data, "intelligence", R"json(,
        "explicitMods": [{"description": "+25 to Dexterity and Intelligence"}]
    )json");
    QCOMPARE(intelligence->mod_table().at("+# total maximum Mana"), 12.5);
    QVERIFY(!intelligence->mod_table().contains("+# total maximum Life"));
}

// A line of all resistances counts once toward each resistance, so three times
// toward the elemental total and four times toward the total of them all (T44).
void ItemTest::allResistancesCountsForEachResistance()
{
    const auto data = statTranslations(R"json([
        {"English":[{"format":["+#"],"string":"{0}% to All Resistances"}]},
        {"English":[{"format":["+#"],"string":"{0}% to all Elemental Resistances"}]}
    ])json");
    const auto totals = [&data](const char *id, const char *members) {
        const auto item = makeItem(*data, id, members);
        const ModTable &table = item->mod_table();
        QList<double> values;
        for (const char *name : {"+#% total to Fire Resistance",
                                 "+#% total to Cold Resistance",
                                 "+#% total to Lightning Resistance",
                                 "+#% total to Chaos Resistance",
                                 "+#% total Elemental Resistance",
                                 "+#% total Resistance"}) {
            const auto found = table.find(name);
            values << (found == table.end() ? 0.0 : found->second);
        }
        return values;
    };
    QCOMPARE(totals("elemental", R"json(,
        "implicitMods": [{"description": "+15% to all Elemental Resistances"}]
    )json"),
             (QList<double>{15, 15, 15, 0, 45, 45}));
    QCOMPARE(totals("all", R"json(,
        "explicitMods": [{"description": "+15% to All Resistances"}]
    )json"),
             (QList<double>{15, 15, 15, 15, 45, 60}));
}

// The totals whose text is no mod's, on an item with a mod of every kind they
// sum and with the kinds they do not.
void ItemTest::theSitesOtherTotalsSumTheirMods()
{
    const auto data = statTranslations(R"json([
        {"English":[{"format":["#"],"string":"{0}% increased maximum Energy Shield"}]},
        {"English":[{"format":["#"],"string":"{0}% increased Global Critical Strike Chance"}]},
        {"English":[{"format":["+#"],"string":"{0}% to Global Critical Strike Multiplier"}]},
        {"English":[{"format":["#"],"string":"Regenerate {0} Life per second"}]},
        {"English":[{"format":["#"],"string":"Regenerate {0}% of Life per second"}]},
        {"English":[{"format":["#"],"string":"{0}% increased Cold Damage"}]},
        {"English":[{"format":["#"],"string":"{0}% increased Fire Damage"}]},
        {"English":[{"format":["#"],"string":"{0}% increased Lightning Damage"}]},
        {"English":[{"format":["#"],"string":"{0}% increased Elemental Damage"}]},
        {"English":[{"format":["#"],"string":"{0}% increased Spell Damage"}]},
        {"English":[{"format":["#","#"],"string":"Adds {0} to {1} Physical Damage"}]},
        {"English":[{"format":["#","#"],"string":"Adds {0} to {1} Fire Damage"}]},
        {"English":[{"format":["#","#"],"string":"Adds {0} to {1} Lightning Damage to Attacks"}]},
        {"English":[{"format":["#","#"],"string":"Adds {0} to {1} Chaos Damage to Attacks"}]},
        {"English":[{"format":["#","#"],"string":"Adds {0} to {1} Cold Damage to Spells and Attacks"}]},
        {"English":[{"format":["#","#"],"string":"Adds {0} to {1} Fire Damage to Spells"}]}
    ])json");
    const auto item = makeItem(*data, "totals", R"json(,
        "explicitMods": [{"description": "40% increased maximum Energy Shield"},
                         {"description": "30% increased Global Critical Strike Chance"},
                         {"description": "+25% to Global Critical Strike Multiplier"},
                         {"description": "Regenerate 10.5 Life per second"},
                         {"description": "Regenerate 1.2% of Life per second"},
                         {"description": "1% increased Cold Damage"},
                         {"description": "2% increased Fire Damage"},
                         {"description": "4% increased Lightning Damage"},
                         {"description": "10% increased Elemental Damage"},
                         {"description": "60% increased Spell Damage"},
                         {"description": "Adds 10 to 20 Physical Damage"},
                         {"description": "Adds 100 to 200 Fire Damage"},
                         {"description": "Adds 1 to 3 Lightning Damage to Attacks"},
                         {"description": "Adds 3 to 5 Chaos Damage to Attacks"},
                         {"description": "Adds 6 to 10 Cold Damage to Spells and Attacks"},
                         {"description": "Adds 1000 to 2000 Fire Damage to Spells"}]
    )json");
    const ModTable expected{
        {"#% total increased maximum Energy Shield", 40.0},
        {"+#% Global Critical Strike Chance", 30.0},
        {"+#% Global Critical Strike Multiplier", 25.0},
        {"# Life Regenerated per Second", 10.5},
        {"#% of Life Regenerated per Second", 1.2},
        {"#% increased Cold Spell Damage", 71.0},
        {"#% increased Fire Spell Damage", 72.0},
        {"#% increased Lightning Spell Damage", 74.0},
        {"Adds # to # Elemental Damage to Attacks", 160.0},
        {"Adds # to # Damage to Attacks", 179.0},
    };
    for (const auto &[name, value] : expected) {
        QVERIFY2(item->mod_table().contains(name), qPrintable(name));
        QCOMPARE(item->mod_table().at(name), value);
    }
}

// The trade site has totals whose text is a mod's name. Here such a total has a
// name of its own, so the mod's value stays the mod's.
void ItemTest::aTotalNamedLikeAModIsApartFromIt()
{
    const auto data = statTranslations(R"json([
        {"English":[{"format":["#"],"string":"{0}% increased Burning Damage"}]},
        {"English":[{"format":["#"],"string":"{0}% increased Fire Damage"}]},
        {"English":[{"format":["#"],"string":"{0}% increased Elemental Damage"}]},
        {"English":[{"format":["#"],"string":"{0}% increased Fire Damage with Attack Skills"}]},
        {"English":[{"format":["#"],"string":"{0}% increased Elemental Damage with Attack Skills"}]},
        {"English":[{"format":["#","#"],"string":"Adds {0} to {1} Cold Damage"}]},
        {"English":[{"format":["#","#"],"string":"Adds {0} to {1} Cold Damage to Attacks"}]}
    ])json");
    const auto item = makeItem(*data, "named-alike", R"json(,
        "explicitMods": [{"description": "1% increased Burning Damage"},
                         {"description": "2% increased Fire Damage"},
                         {"description": "4% increased Elemental Damage"},
                         {"description": "8% increased Fire Damage with Attack Skills"},
                         {"description": "16% increased Elemental Damage with Attack Skills"},
                         {"description": "Adds 10 to 20 Cold Damage"},
                         {"description": "Adds 1 to 3 Cold Damage to Attacks"}]
    )json");
    const ModTable expected{
        {"#% increased Burning Damage", 1.0},
        {"#% increased Fire Damage", 2.0},
        {"#% increased Fire Damage with Attack Skills", 8.0},
        {"#% increased Elemental Damage with Attack Skills", 16.0},
        {"Adds # to # Cold Damage to Attacks", 2.0},
        {"pseudo #% increased Burning Damage", 7.0},
        {"pseudo #% increased Fire Damage", 6.0},
        {"pseudo #% increased Cold Damage", 4.0},
        {"pseudo #% increased Lightning Damage", 4.0},
        {"pseudo #% increased Fire Damage with Attack Skills", 30.0},
        {"pseudo #% increased Cold Damage with Attack Skills", 20.0},
        {"pseudo #% increased Lightning Damage with Attack Skills", 20.0},
        {"pseudo #% increased Elemental Damage with Attack Skills", 20.0},
        {"pseudo Adds # to # Cold Damage to Attacks", 17.0},
    };
    for (const auto &[name, value] : expected) {
        QVERIFY2(item->mod_table().contains(name), qPrintable(name));
        QCOMPARE(item->mod_table().at(name), value);
    }
}

// The game now writes "to Item Rarity", and an item stored before it did has
// the older text, which the game data does not name and the total has.
void ItemTest::theTotalOfItemRarityCountsBothOfItsTexts()
{
    const auto item = makeItem(*realStatTranslations(), "rarity", R"json(,
        "implicitMods": [{"description": "24% increased Rarity of Items found"}],
        "explicitMods": [{"description": "+10% to [PlayerItemRarity|Item Rarity]"}]
    )json");
    const ModTable &table = item->mod_table();
    QCOMPARE(table.at("#% increased Rarity of Items found"), 24.0);
    QCOMPARE(table.at("+#% to Item Rarity"), 10.0);
    QVERIFY(table.contains("pseudo #% increased Rarity of Items found"));
    QCOMPARE(table.at("pseudo #% increased Rarity of Items found"), 34.0);
}

// #229: property values arrive in display form ("8.00%", "+20%"). The
// display strings stay as they are for the columns and the tooltip; the
// numeric view carries the parsed number.
void ItemTest::numericPropertiesKeepDisplayStrings()
{
    const auto item = makeItem("weapon", R"json(,
        "properties": [
            {"displayMode": 0, "name": "Quality", "values": [["+20%", 1]]},
            {"displayMode": 0, "name": "Physical Damage", "values": [["35-120", 1]]},
            {"displayMode": 0, "name": "Critical Strike Chance", "values": [["8.00%", 1]]},
            {"displayMode": 0, "name": "Attacks per Second", "values": [["1.50", 1]]},
            {"displayMode": 0, "name": "Chance to Block", "values": [["23%", 0]]},
            {"displayMode": 0, "name": "Level", "values": [["20 (Max)", 0]]}
        ])json");

    // Display strings: unchanged, including the existing Quality and Level
    // normalisation.
    const auto &display = item->properties();
    QCOMPARE(display.at("Critical Strike Chance"), QString("8.00%"));
    QCOMPARE(display.at("Chance to Block"), QString("23%"));
    QCOMPARE(display.at("Quality"), QString("20"));
    QCOMPARE(display.at("Level"), QString("20"));
    QCOMPARE(display.at("Physical Damage"), QString("35-120"));

    const auto &numeric = item->numeric_properties();
    QCOMPARE(numeric.at("Critical Strike Chance"), 8.0);
    QCOMPARE(numeric.at("Chance to Block"), 23.0);
    QCOMPARE(numeric.at("Quality"), 20.0);
    QCOMPARE(numeric.at("Level"), 20.0);
    QCOMPARE(numeric.at("Attacks per Second"), 1.5);
    // A range is not a number; it is left out rather than read as 0.
    QVERIFY(!numeric.contains("Physical Damage"));
}

// #229: the count comes from the part before the slash. A value without a
// slash is not a format we have seen from the game; it must not trip
// QString::first(-1).
void ItemTest::stackSizeCount()
{
    const auto stack = makeItem("stack", R"json(,
        "properties": [
            {"displayMode": 0, "name": "Stack Size", "values": [["123/5000", 0]]}
        ])json");
    QCOMPARE(stack->count(), 123);

    const auto noSlash = makeItem("no-slash", R"json(,
        "properties": [
            {"displayMode": 0, "name": "Stack Size", "values": [["7", 0]]}
        ])json");
    QCOMPARE(noSlash->count(), 7);
}

// #229: AddModToTable sums MatchMod's output into pseudo-mods whether or not
// it matched, so MatchMod writes its output on every path.
void ItemTest::matchModWritesOutputOnMismatch()
{
    double value = 42.0;
    QVERIFY(!Util::MatchMod("+#% to Fire Resistance", "+12% to Cold Resistance", &value));
    QCOMPARE(value, 0.0);

    // A line that matches the template up to its end and then runs on also
    // reports 0, not the partial value.
    value = 42.0;
    QVERIFY(!Util::MatchMod("+# to maximum Life", "+80 to maximum Life and Mana", &value));
    QCOMPARE(value, 0.0);
}

// The hash names the files of the image cache and is stored for the shop last
// posted, so for one text it is the same in every version.
void ItemTest::md5OfATextNeverChanges_data()
{
    QTest::addColumn<QString>("text");
    QTest::addColumn<QString>("hash");
    QTest::newRow("null") << QString() << "d41d8cd98f00b204e9800998ecf8427e";
    QTest::newRow("empty") << "" << "d41d8cd98f00b204e9800998ecf8427e";
    QTest::newRow("ascii") << "|" << "b99834bc19bbad24580b3adfa04fb947";
    QTest::newRow("two bytes") << "é" << "66ddcd97cfdeabb2f6fb8a999b4bc76f";
    QTest::newRow("up to four bytes") << "Größe ñ 日本 😀" << "adf7ecdbe105b8a0a4df2fcd7b0128b6";
    // Read up to the NUL: the hash of "a".
    QTest::newRow("embedded NUL") << QString::fromUtf8("a\0b", 3)
                                  << "0cc175b9c0f1b6a831c399e269772661";
}

void ItemTest::md5OfATextNeverChanges()
{
    QFETCH(QString, text);
    QTEST(Util::Md5(text), "hash");
}

// #263: both spellings of a stat requirement land on the short key; the
// display list keeps the name the game sent.
void ItemTest::requirementNamesAreCanonical()
{
    const auto item = makeItem("requirements", R"json(,
        "requirements": [
            {"displayMode": 0, "name": "Level", "values": [["68", 0]]},
            {"displayMode": 1, "name": "Strength", "values": [["111", 0]]},
            {"displayMode": 1, "name": "Dex", "values": [["98", 0]]},
            {"displayMode": 1, "name": "Intelligence", "values": [["242", 0]]}
        ])json");

    const auto &requirements = item->requirements();
    QCOMPARE(requirements.size(), size_t(4));
    QCOMPARE(requirements.at("Level"), 68);
    QCOMPARE(requirements.at("Str"), 111);
    QCOMPARE(requirements.at("Dex"), 98);
    QCOMPARE(requirements.at("Int"), 242);

    const auto &text = item->text_requirements();
    QCOMPARE(text.size(), size_t(4));
    QCOMPARE(text[1].name, QString("Strength"));
    QCOMPARE(text[3].name, QString("Intelligence"));
}

// #263: catalyst quality is a "Quality (<kind>)" property. The numeric view
// reports it as Quality; the display strings keep the game's name, and a
// plain Quality property wins over it.
void ItemTest::catalystQualityCountsAsQuality()
{
    const auto catalyst = makeItem("catalyst", R"json(,
        "properties": [
            {"displayMode": 0, "name": "Stack Size", "values": [["3/10", 0]]},
            {"displayMode": 0, "name": "Quality (Attribute Modifiers)", "values": [["+20%", 1]]}
        ])json");
    QCOMPARE(catalyst->numeric_properties().at("Quality"), 20.0);
    QCOMPARE(catalyst->numeric_properties().at("Quality (Attribute Modifiers)"), 20.0);
    QVERIFY(!catalyst->properties().contains("Quality"));
    QCOMPARE(catalyst->properties().at("Quality (Attribute Modifiers)"), QString("+20%"));

    for (const bool plainFirst : {true, false}) {
        const QString plain
            = R"json({"displayMode": 0, "name": "Quality", "values": [["+5%", 1]]})json";
        const QString typed
            = R"json({"displayMode": 0, "name": "Quality (Attribute Modifiers)", "values": [["+20%", 1]]})json";
        const auto both = makeItem("both",
                                   QString(R"json(, "properties": [%1, %2])json")
                                       .arg(plainFirst ? plain : typed, plainFirst ? typed : plain));
        QCOMPARE(both->numeric_properties().at("Quality"), 5.0);
    }
}

// #267: the socket attribute is decided on the whole string. "DV" (a Delve
// resonator socket) is not a Dexterity socket, and "A" (abyss) has no colour
// either; both still count as sockets and take part in links.
void ItemTest::resonatorAndAbyssSocketsHaveNoColour()
{
    const auto resonator = makeItem("resonator", R"json(,
        "sockets": [
            {"group": 0, "attr": "DV", "sColour": "DV"},
            {"group": 0, "attr": "DV", "sColour": "DV"}
        ])json");
    QCOMPARE(resonator->sockets_cnt(), 2);
    QCOMPARE(resonator->links_cnt(), 2);
    QCOMPARE(resonator->sockets().r, 0);
    QCOMPARE(resonator->sockets().g, 0);
    QCOMPARE(resonator->sockets().b, 0);
    QCOMPARE(resonator->sockets().w, 0);

    const auto belt = makeItem("abyss-belt", R"json(,
        "sockets": [
            {"group": 0, "attr": "A", "sColour": "A"}
        ])json");
    QCOMPARE(belt->sockets_cnt(), 1);
    QCOMPARE(belt->links_cnt(), 1);
    QCOMPARE(belt->sockets().g, 0);

    // The ordinary attributes are unchanged.
    const auto armour = makeItem("armour", R"json(,
        "sockets": [
            {"group": 0, "attr": "S", "sColour": "R"},
            {"group": 0, "attr": "D", "sColour": "G"},
            {"group": 1, "attr": "I", "sColour": "B"},
            {"group": 1, "attr": "G", "sColour": "W"}
        ])json");
    QCOMPARE(armour->sockets().r, 1);
    QCOMPARE(armour->sockets().g, 1);
    QCOMPARE(armour->sockets().b, 1);
    QCOMPARE(armour->sockets().w, 1);
    QCOMPARE(armour->links_cnt(), 2);
}

// #265: a mod with no number has no value to average; it stores 0, not the
// NaN of a division by a zero count, which passed every min/max.
void ItemTest::valuelessModStoresZero()
{
    const auto data = statTranslations(R"json([
        {"English":[{"format":["ignore"],"string":"Cannot be Frozen"}]}
    ])json");

    const auto item = makeItem(*data, "valueless", R"json(,
        "explicitMods": [{"description": "Cannot be Frozen"}]
    )json");
    const ModTable &table = item->mod_table();
    QVERIFY(table.contains("Cannot be Frozen"));
    QVERIFY(!std::isnan(table.at("Cannot be Frozen")));
    QCOMPARE(table.at("Cannot be Frozen"), 0.0);

    double value = 42.0;
    QVERIFY(Util::MatchMod("Cannot be Frozen", "Cannot be Frozen", &value));
    QCOMPARE(value, 0.0);
}

// #132: QCoreApplication adopts the system locale on Unix, so a process
// whose LC_NUMERIC uses a decimal comma must still read "0.26" as 0.26.
void ItemTest::decimalModValueIgnoresProcessLocale()
{
    // Restores the process locale on every exit from this test.
    struct NumericLocaleGuard
    {
        std::string saved = std::setlocale(LC_NUMERIC, nullptr);
        ~NumericLocaleGuard() { std::setlocale(LC_NUMERIC, saved.c_str()); }
    } guard;

    bool haveCommaLocale = false;
    for (const char *candidate :
         {"de_DE.UTF-8", "de_DE.utf8", "fr_FR.UTF-8", "fr_FR.utf8", "de-DE", "German_Germany.1252"}) {
        if (std::setlocale(LC_NUMERIC, candidate) != nullptr) {
            haveCommaLocale = true;
            break;
        }
    }
    if (!haveCommaLocale) {
        // The pull-request workflow (.github/workflows/tests.yml) generates
        // de_DE.UTF-8 and sets this variable; there a missing locale is a
        // broken step, not a reason to skip. The release and sanitizer
        // workflows also run under CI but do not generate the locale.
        if (qEnvironmentVariableIsSet("ACQ_REQUIRE_COMMA_LOCALE")) {
            QFAIL("ACQ_REQUIRE_COMMA_LOCALE is set but no comma-decimal locale is installed");
        }
        QSKIP("No comma-decimal locale (de_DE or fr_FR) is installed on this machine");
    }
    QCOMPARE(std::localeconv()->decimal_point[0], ',');

    const auto data = realStatTranslations();
    // A line from a real ring.
    double direct = 0.0;
    QVERIFY(Util::MatchMod("#% of Physical Attack Damage Leeched as Life",
                           "0.26% of Physical Attack Damage Leeched as Life",
                           &direct));
    QCOMPARE(direct, 0.26);

    const auto item = makeItem(*data, "leech", R"json(,
        "explicitMods": [{"description": "0.26% of Physical Attack Damage Leeched as Life"}]
    )json");
    QCOMPARE(item->mod_table().at("#% of Physical Attack Damage Leeched as Life"), 0.26);
}

// #265: a translation whose first stat is not displayed ("ignore") still
// shows the others. Their placeholders become "#" like any other; they were
// left as a literal "{1}", which no item line can match.
void ItemTest::ignoredFirstFormatStillSubstitutesTheRest()
{
    const auto data = realStatTranslations();

    const QStringList &names = data->mod_names();
    QVERIFY(names.contains("Projectiles have #% chance to Return to you"));
    QVERIFY(!names.contains("Projectiles have {1}% chance to Return to you"));
    QVERIFY(names.contains("Projectiles Return to you"));

    const auto item = makeItem(*data, "return", R"json(,
        "explicitMods": [{"description": "Projectiles have 30% chance to Return to you"}]
    )json");
    QCOMPARE(item->mod_table().at("Projectiles have #% chance to Return to you"), 30.0);
}

// #267: a Delve resonator socket ("DV") is exported to Path of Building as
// itself, not as a green socket; abyss and coloured sockets keep their
// letters.
void ItemTest::resonatorSocketsExportAsResonators()
{
    const auto resonator = makeItem("resonator", R"json(,
        "sockets": [
            {"group": 0, "attr": "DV", "sColour": "DV"},
            {"group": 0, "attr": "DV", "sColour": "DV"},
            {"group": 1, "attr": "DV", "sColour": "DV"}
        ])json");
    QVERIFY2(resonator->GameText().contains("\nSockets: DV-DV DV \n"),
             qPrintable(resonator->GameText()));

    const auto gear = makeItem("gear", R"json(,
        "sockets": [
            {"group": 0, "attr": "S", "sColour": "R"},
            {"group": 0, "attr": "D", "sColour": "G"},
            {"group": 1, "attr": "I", "sColour": "B"},
            {"group": 1, "attr": "G", "sColour": "W"},
            {"group": 2, "attr": "A", "sColour": "A"}
        ])json");
    QVERIFY2(gear->GameText().contains("\nSockets: R-G B-W A \n"), qPrintable(gear->GameText()));
}

// #266: a mod flagged desecrated stays in the section of the array it
// arrived in, and is searchable there. A mod flagged vestigial is kept in a
// section of its own. Both were dropped.
// #360: a vestigial line applies to the item, so it counts like any other
// line (trade-ground-truth T35). The lines here are written by hand: no
// captured stash reply has one.
void ItemTest::vestigialAndDesecratedModsAreKept()
{
    const auto data = realStatTranslations();

    const auto item = makeItem(*data, "flagged", R"json(,
        "implicitMods": [
            {"description": "+30 to maximum Life", "flags": {"vestigial": true}},
            {"description": "+12 to maximum Life", "flags": {"desecrated": true}}
        ],
        "explicitMods": [
            {"description": "+80 to maximum Life", "flags": {"desecrated": true}},
            {"description": "+5 to maximum Life", "flags": {"vestigial": true}},
            {"description": "0.26% of Physical Attack Damage Leeched as Life"}
        ]
    )json");

    // Vestigial lines are shown in a section of their own and counted.
    const auto &text = item->text_mods();
    QCOMPARE(text.at("implicitMods"), (std::vector<QString>{"+12 to maximum Life"}));
    QCOMPARE(text.at("explicitMods"),
             (std::vector<QString>{"+80 to maximum Life",
                                   "0.26% of Physical Attack Damage Leeched as Life"}));
    QCOMPARE(text.at("vestigialMods"),
             (std::vector<QString>{"+30 to maximum Life", "+5 to maximum Life"}));
    QCOMPARE(item->mod_table().at("+# to maximum Life"), 127.0);

    const QString copied = item->GameText();
    // The lines go with the implicits, where the game documents the flag,
    // under the game's header for them.
    QVERIFY2(copied.contains("\n--------\n"
                             "{ Implicit Modifier }\n+12 to maximum Life\n"
                             "{ Vestigial Implicit Modifier }\n+30 to maximum Life\n"
                             "{ Vestigial Implicit Modifier }\n+5 to maximum Life\n"
                             "--------\n"
                             "{ Explicit Modifier }\n+80 to maximum Life\n"
                             "{ Explicit Modifier }\n0.26% of Physical"),
             qPrintable(copied));
}

// A socket's attribute ("S", "D", "I", "G") and its colour ("R", "G", "B",
// "W") name the same thing in two alphabets; the API reference, as recorded
// in poe/types/itemsocket.h, documents both on every PoE1 socket. Where only
// the colour is present it is read in the colour alphabet: "G" is green,
// not the attribute "G" (white).
void ItemTest::colourOnlySocketsUseTheColourAlphabet()
{
    const auto item = makeItem("colour-only", R"json(,
        "sockets": [
            {"group": 0, "sColour": "R"},
            {"group": 0, "sColour": "G"},
            {"group": 0, "sColour": "B"},
            {"group": 0, "sColour": "W"}
        ])json");
    QCOMPARE(item->sockets().r, 1);
    QCOMPARE(item->sockets().g, 1);
    QCOMPARE(item->sockets().b, 1);
    QCOMPARE(item->sockets().w, 1);
    QVERIFY2(item->GameText().contains("\nSockets: R-G-B-W \n"), qPrintable(item->GameText()));
}

// The whole mod table of a real ring (lines from a forum page the
// maintainer captured), against real stat translations: the natural mods
// under their names, any source's and explicit, and every pseudo-mod they
// feed.
void ItemTest::realRingModTable()
{
    const auto data = realStatTranslations();

    const auto ring = makeItem(*data, "ring", R"json(,
        "explicitMods": [
            {"description": "+13% to Fire and Cold Resistances"},
            {"description": "+48 to Strength"},
            {"description": "+107 to maximum Life"},
            {"description": "0.26% of Physical Attack Damage Leeched as Life"}
        ]
    )json");

    const ModTable expected{
        {"+#% to Fire and Cold Resistances", 13.0},
        {"+# to Strength", 48.0},
        {"+# to maximum Life", 107.0},
        {"#% of Physical Attack Damage Leeched as Life", 0.26},
        {"explicit +#% to Fire and Cold Resistances", 13.0},
        {"explicit +# to Strength", 48.0},
        {"explicit +# to maximum Life", 107.0},
        {"explicit #% of Physical Attack Damage Leeched as Life", 0.26},
        {"+#% total to Fire Resistance", 13.0},
        {"+#% total to Cold Resistance", 13.0},
        {"+#% total Elemental Resistance", 26.0},
        {"+#% total Resistance", 26.0},
        {"+# total to Strength", 48.0},
        {"+# total maximum Life", 131.0},
    };
    const ModTable &table = ring->mod_table();
    QCOMPARE(table.size(), expected.size());
    for (const auto &[name, value] : expected) {
        QVERIFY2(table.contains(name), qPrintable(name));
        QCOMPARE(table.at(name), value);
    }
}

// #764: the trade site's total maximum Energy Shield counts one mod, on
// whatever lines of the item it stands.
void ItemTest::totalEnergyShieldSumsEverySection()
{
    const auto data = realStatTranslations();
    const auto ring = makeItem(*data, "ring", R"json(,
        "implicitMods": [{"description": "+17 to maximum Energy Shield"}],
        "explicitMods": [
            {"description": "+34 to maximum Energy Shield"},
            {"description": "+48 to Intelligence"},
            {"description": "+21 to maximum Energy Shield", "flags": {"crafted": true}}
        ]
    )json");
    QCOMPARE(ring->mod_table().at("+# total maximum Energy Shield"), 72.0);

    const auto without = makeItem(*data, "without", R"json(,
        "explicitMods": [{"description": "+107 to maximum Life"}]
    )json");
    QVERIFY(!without->mod_table().contains("+# total maximum Energy Shield"));
}

// #265: a template whose own text holds a number ("Level 20", "0.5 second")
// matches a line; rewriting every number in the line to "#" never could.
void ItemTest::templateWithLiteralNumber()
{
    const auto data = realStatTranslations();

    const auto item = makeItem(*data, "literal", R"json(,
        "explicitMods": [
            {"description": "25% chance to Trigger Level 20 Animate Weapon on Kill"},
            {"description": "50% chance to Trigger Socketed Spell on Kill, with a 0.5 second Cooldown"}
        ]
    )json");
    const ModTable &table = item->mod_table();
    QVERIFY(table.contains("#% chance to Trigger Level 20 Animate Weapon on Kill"));
    QCOMPARE(table.at("#% chance to Trigger Level 20 Animate Weapon on Kill"), 25.0);
    QVERIFY(
        table.contains("#% chance to Trigger Socketed Spell on Kill, with a 0.5 second Cooldown"));
    QCOMPARE(table.at("#% chance to Trigger Socketed Spell on Kill, with a 0.5 second Cooldown"),
             50.0);

    // The literal number must match: another level is not this mod.
    const auto other = makeItem(*data, "literal-other", R"json(,
        "explicitMods": [{"description": "25% chance to Trigger Level 19 Animate Weapon on Kill"}]
    )json");
    QVERIFY(!other->mod_table().contains("#% chance to Trigger Level 20 Animate Weapon on Kill"));
}

// #265: a negative roll of a "+#" mod is that mod with a negative value, and
// it reduces the resistance totals it feeds.
void ItemTest::negativeRollReducesResistanceTotals()
{
    const auto data = realStatTranslations();

    const auto item = makeItem(*data, "negative", R"json(,
        "explicitMods": [
            {"description": "+13% to Fire and Cold Resistances"},
            {"description": "-22% to Lightning Resistance"}
        ]
    )json");
    const ModTable &table = item->mod_table();
    QVERIFY(table.contains("+#% to Lightning Resistance"));
    QCOMPARE(table.at("+#% to Lightning Resistance"), -22.0);
    QCOMPARE(table.at("+#% total to Lightning Resistance"), -22.0);
    QCOMPARE(table.at("+#% total to Fire Resistance"), 13.0);
    QCOMPARE(table.at("+#% total Elemental Resistance"), 4.0);
    QCOMPARE(table.at("+#% total Resistance"), 4.0);
}

// #780: a line the game writes the other way round below zero is also the
// stat the trade site names, with the site's sign. Its own name stays.
void ItemTest::aNegatedLineIsAlsoTheSitesStatBelowZero()
{
    const auto data = realStatTranslations();

    const auto tab = json::readStash(readScene("stash-in-folder.json"));
    QVERIFY(tab);
    Items items;
    AppendWireItems(*data, *tab, makeTestStashLocation(), items);
    const auto named = [&items](const QString &name) {
        const auto item = std::ranges::find(items, name, [](const auto &it) { return it->name(); });
        return item != items.end() ? (*item)->mod_table() : ModTable{};
    };
    const ModTable helmet = named("Foulborn Rime Gaze");
    QVERIFY(helmet.contains("#% increased Energy Shield Recharge Rate"));
    QCOMPARE(helmet.at("#% increased Energy Shield Recharge Rate"), -50.0);
    QCOMPARE(helmet.at("#% reduced Energy Shield Recharge Rate"), 50.0);
    const ModTable gloves = named("Replica Volkuur's Guidance");
    QVERIFY(gloves.contains("#% more Ignite Duration"));
    QCOMPARE(gloves.at("#% more Ignite Duration"), -50.0);
    QCOMPARE(gloves.at("#% less Ignite Duration"), 50.0);

    // The site's text of this stat is the *reduced* one, so the *increased*
    // line is the one below zero.
    const ModTable ring = readSceneItem("character-wickerman.json", "Topaz Ring", *data)->mod_table();
    QCOMPARE(ring.at("#% reduced Effect of Curses on you"), 60.0);
    QVERIFY(!ring.contains("#% increased Effect of Curses on you"));
    const auto cursed = makeItem(*data, "cursed", R"json(,
        "explicitMods": [{"description": "20% increased Effect of Curses on you"}]
    )json");
    QVERIFY(cursed->mod_table().contains("#% reduced Effect of Curses on you"));
    QCOMPARE(cursed->mod_table().at("#% reduced Effect of Curses on you"), -20.0);
}

// #780: the two forms of one stat on an item add up under the site's name,
// and a pseudo-mod counts the negated line below zero, as the site's does.
void ItemTest::aNegatedLineAddsToTheSameStatAndItsTotals()
{
    const auto item = makeItem(*realStatTranslations(), "both-forms", R"json(,
        "implicitMods": [{"description": "15% increased Attack Speed"}],
        "explicitMods": [{"description": "10% reduced Attack Speed"}]
    )json");
    const ModTable &table = item->mod_table();
    QCOMPARE(table.at("#% increased Attack Speed"), 5.0);
    QCOMPARE(table.at("#% reduced Attack Speed"), 10.0);
    QCOMPARE(table.at("+#% total Attack Speed"), 5.0);
}

// The value of each of `names` in the item's mod table; the names it lacks
// are left out.
static std::map<QString, double> valuesOf(const Item &item, const QStringList &names)
{
    std::map<QString, double> values;
    for (const QString &name : names) {
        if (const auto stat = item.mod_table().find(name); stat != item.mod_table().end()) {
            values[name] = stat->second;
        }
    }
    return values;
}

// The names a stat can have: its own, and one for each source.
static QStringList withEverySource(const QString &name)
{
    return {name,
            "explicit " + name,
            "implicit " + name,
            "crafted " + name,
            "fractured " + name,
            "enchant " + name};
}

// A line is filed under its mod name, whatever its source, and under that
// name with each of its sources before it. The game's own lines.
void ItemTest::aLineIsAlsoFiledUnderItsSources()
{
    using Values = std::map<QString, double>;
    const auto data = realStatTranslations();
    const QString life = "+# to maximum Life";

    const auto mask = readSceneItem("character-guardian.json", "Deicide Mask", *data);
    QCOMPARE(valuesOf(*mask, withEverySource(life)),
             (Values{{life, 135}, {"explicit " + life, 135}, {"fractured " + life, 135}}));
    const auto boots = readSceneItem("character-guardian.json", "Assassin's Boots", *data);
    QCOMPARE(valuesOf(*boots, withEverySource(life)),
             (Values{{life, 70}, {"explicit " + life, 70}, {"crafted " + life, 70}}));
    const QString speed = "#% increased Movement Speed";
    QCOMPARE(valuesOf(*boots, withEverySource(speed)),
             (Values{{speed, 30}, {"explicit " + speed, 30}}));

    // A line the game data has no name for, filed under its own text.
    const QString notable = "Allocates Death Attunement";
    const auto amulet = readSceneItem("character-guardian.json", "Onyx Amulet", *data);
    QCOMPARE(valuesOf(*amulet, withEverySource(notable)),
             (Values{{notable, 0}, {"enchant " + notable, 0}}));

    // A rune's line has no source of the trade site's five.
    const QString fire = "+#% to Fire Resistance";
    const auto sandals = readSceneItem("poe2-character-null-override.json",
                                       "Wrapped Sandals",
                                       *data);
    QCOMPARE(valuesOf(*sandals, withEverySource(fire)), (Values{{fire, 10}}));
}

// As on the trade site: explicit is every line among the item's explicit
// mods, the crafted, fractured and mutated ones too, and a line that is both
// fractured and crafted has all three sources. A vestigial line is implicit.
// Pseudo-mods sum every line and have no source.
void ItemTest::aSourceSumsItsOwnLines()
{
    const auto item = makeItem(*realStatTranslations(), "sources", R"json(,
        "enchantMods": ["+1% to Fire Resistance"],
        "implicitMods": [
            {"description": "+2% to Fire Resistance"},
            {"description": "+4% to Fire Resistance", "flags": {"vestigial": true}}
        ],
        "explicitMods": [
            {"description": "+8% to Fire Resistance"},
            {"description": "+16% to Fire Resistance", "flags": {"crafted": true}},
            {"description": "+32% to Fire Resistance", "flags": {"fractured": true}},
            {"description": "+64% to Fire Resistance",
             "flags": {"fractured": true, "crafted": true}},
            {"description": "+128% to Fire Resistance", "flags": {"mutated": true}}
        ]
    )json");
    const QString fire = "+#% to Fire Resistance";
    QCOMPARE(valuesOf(*item, withEverySource(fire)),
             (std::map<QString, double>{{fire, 255},
                                        {"explicit " + fire, 8 + 16 + 32 + 64 + 128},
                                        {"implicit " + fire, 2 + 4},
                                        {"crafted " + fire, 16 + 64},
                                        {"fractured " + fire, 32 + 64},
                                        {"enchant " + fire, 1}}));
    const QString total = "+#% total to Fire Resistance";
    QCOMPARE(valuesOf(*item, withEverySource(total)), (std::map<QString, double>{{total, 255}}));
}

// #780: the site's name of a negated line has the line's sources too, with
// the site's sign.
void ItemTest::aNegatedLineKeepsItsSourceUnderBothNames()
{
    const auto item = makeItem(*realStatTranslations(), "both-forms", R"json(,
        "implicitMods": [{"description": "15% increased Attack Speed"}],
        "explicitMods": [{"description": "10% reduced Attack Speed"}]
    )json");
    const ModTable expected{
        {"#% increased Attack Speed", 5},
        {"implicit #% increased Attack Speed", 15},
        {"explicit #% increased Attack Speed", -10},
        {"#% reduced Attack Speed", 10},
        {"explicit #% reduced Attack Speed", 10},
        {"+#% total Attack Speed", 5},
    };
    QCOMPARE(item->mod_table(), expected);
}

// A hundred thousand items have the same few thousand mod names, so their mod
// tables hold one string for a name of the game data, not one for each line:
// whether the line is the name with its numbers written "#", or
// has a number that is part of the name.
void ItemTest::itemsShareTheGameDatasNames()
{
    const auto data = realStatTranslations();
    const auto item = [&data](const QString &id) {
        return makeItem(*data, id, R"json(,
            "explicitMods": [
                {"description": "+80 to maximum Life"},
                {"description": "25% chance to Trigger Level 20 Animate Weapon on Kill"}
            ]
        )json");
    };
    const auto one = item("one");
    const auto other = item("other");
    for (const QString &name : {QString("+# to maximum Life"),
                                QString("#% chance to Trigger Level 20 Animate Weapon on Kill")}) {
        const auto held = one->mod_table().find(name);
        const auto same = other->mod_table().find(name);
        QVERIFY2(held != one->mod_table().end(), qPrintable(name));
        QVERIFY2(same != other->mod_table().end(), qPrintable(name));
        QVERIFY2(held->first.constData() == same->first.constData(), qPrintable(name));
    }
}

// A line with two numbers is filed under its template with their mean.
void ItemTest::rangeIsAveraged()
{
    const auto data = realStatTranslations();

    const auto item = makeItem(*data, "range", R"json(,
        "explicitMods": [{"description": "Adds 10 to 21 Fire Damage"}]
    )json");
    QCOMPARE(item->mod_table().at("Adds # to # Fire Damage"), 15.5);
}

// A cluster jewel notable has a literal "1" and no value; it is present
// under its own text. The line as the game sends it, markup included (#391).
void ItemTest::clusterNotableIsPresent()
{
    const auto data = realStatTranslations();

    const auto item = makeItem(*data, "cluster", R"json(,
        "explicitMods": [{"description":
            "1 Added Passive Skill is [affliction_notable_bodyguards|Bodyguards]"}]
    )json");
    QVERIFY(item->mod_table().contains("1 Added Passive Skill is Bodyguards"));
    QCOMPARE(item->mod_table().at("1 Added Passive Skill is Bodyguards"), 0.0);
}

// Three lines the game sent, one in each array of mods: the item holds
// their text, which is what the tooltip and the Path of Building export show.
void ItemTest::markupInAModLineIsReadAsItsText()
{
    const auto item = makeItem("markup", R"json(,
        "enchantMods": ["Allocates [additional_spectre278|Death Attunement]"],
        "implicitMods": [{"description": "+14% to [PlayerItemRarity|Item Rarity]"}],
        "explicitMods": [{"description":
            "Socketed Gems are Supported by Level 20 [SupportSpellTotem::20|Spell Totem Support]"}]
    )json");
    QCOMPARE(item->text_mods().at("enchantMods"), ItemMods{"Allocates Death Attunement"});
    QCOMPARE(item->text_mods().at("implicitMods"), ItemMods{"+14% to Item Rarity"});
    QCOMPARE(item->text_mods().at("explicitMods"),
             ItemMods{"Socketed Gems are Supported by Level 20 Spell Totem Support"});
}

void ItemTest::markupInAPropertyNameIsReadAsItsText()
{
    const auto item = makeItem("markup-property", R"json(,
        "properties": [
            {"displayMode": 0, "name": "[AtlasDropScaling|Atlas Drops]", "type": 108,
             "values": [["+52%", 1]]}
        ]
    )json");
    QVERIFY(item->properties().contains("Atlas Drops"));
    QCOMPARE(item->properties().at("Atlas Drops"), QString("+52%"));
    QCOMPARE(item->numeric_properties().at("Atlas Drops"), 52.0);
    QCOMPARE(item->text_properties().at(0).name, QString("Atlas Drops"));
}

// A stat translation that carries the markup itself: the mod's name is its
// text, in the mod table and in the list the mods filter offers.
void ItemTest::markupInAModNameIsReadAsItsText()
{
    const auto data = realStatTranslations();

    const auto item = makeItem(*data, "markup-name", R"json(,
        "explicitMods": [{"description":
            "Rare Monsters have [ElementalThorns|Elemental Thorns] reflecting 18 Elemental Damage"}]
    )json");
    const QString name = "Rare Monsters have Elemental Thorns reflecting # Elemental Damage";
    QVERIFY(item->mod_table().contains(name));
    QCOMPARE(item->mod_table().at(name), 18.0);
    QVERIFY(data->mod_names().contains(name));
    for (const QString &offered : data->mod_names()) {
        QVERIFY2(!offered.contains("|"), qPrintable(offered));
    }
}

// #420: a bracket without the bar is the game's markup too ("[Onslaught]";
// 159 mod names of game data 3.30.0.2.2 carry one, and replies send it in
// mod lines). It is read as its word in a mod name and in a mod line alike,
// so the two still agree. "[DNT]", which 68 mod names begin with, is not
// markup and stays.
void ItemTest::bareBracketsAreReadAsTheirWord()
{
    // The string is one #420 quotes from game data 3.30.0.2.2.
    const auto data = statTranslations(R"json([
        {"English":[{"format":["#"],"string":"You gain [Onslaught] for {0} seconds on Kill"}]}
    ])json");

    // The second line is a real reply's (a crucible node's stat on a bow in
    // a unique tab).
    const auto item = makeItem(*data, "brackets", R"json(,
        "explicitMods": [
            {"description": "You gain [Onslaught] for 4 seconds on Kill"},
            {"description": "20% reduced Effect of [Onslaught] on you"}
        ]
    )json");
    QCOMPARE(item->text_mods().at("explicitMods"),
             (ItemMods{"You gain Onslaught for 4 seconds on Kill",
                       "20% reduced Effect of Onslaught on you"}));
    const QString name = "You gain Onslaught for # seconds on Kill";
    QVERIFY(item->mod_table().contains(name));
    QCOMPARE(item->mod_table().at(name), 4.0);
    QVERIFY(data->mod_names().contains(name));
    for (const QString &offered : data->mod_names()) {
        QVERIFY2(!offered.contains("[Onslaught]"), qPrintable(offered));
    }

    QCOMPARE(Util::WithoutMarkup("[DNT] You gain [Onslaught] for {0} seconds on Kill"),
             QString("[DNT] You gain Onslaught for {0} seconds on Kill"));
    // No line seen so far has both kinds, so this one is put together from
    // two that were: the bar's markup goes and "[DNT]" stays.
    QCOMPARE(Util::WithoutMarkup("[DNT] Allocates [additional_spectre278|Death Attunement]"),
             QString("[DNT] Allocates Death Attunement"));
    // Two in one line, and one whose id has colons in it.
    QCOMPARE(Util::WithoutMarkup("[ThreadInfoBreach|Threads] of [FeastOfFlesh::15|Feast of Flesh]"),
             QString("Threads of Feast of Flesh"));
}

// A minimal wire item of one frame type, with extra JSON appended.
static std::shared_ptr<Item> makeItemOfFrame(const GameData &gameData,
                                             const QString &id,
                                             poe::FrameType frame,
                                             const QString &extraJson)
{
    const QByteArray json = QString(R"json({
        "baseType": "Test Item",
        "frameType": %2,
        "h": 1,
        "icon": "https://web.poecdn.com/image/test.png",
        "id": "%1",
        "identified": true,
        "ilvl": 84,
        "name": "",
        "typeLine": "Test Item",
        "verified": false,
        "w": 1,
        "x": 0,
        "y": 0%3
    })json")
                                .arg(id)
                                .arg(static_cast<unsigned>(frame))
                                .arg(extraJson)
                                .toUtf8();
    return std::make_shared<Item>(makeTestItem(gameData, json.constData(), makeTestStashLocation()));
}

// #429: four lines the game sent that fit no mod name of game data
// 3.30.0.4, each for another reason: a passive's name where the game data
// has a placeholder, a mod's text inside another's, a wording the game had
// before 3.30, and a string in a file the application does not load. Each
// is in the mod table under its own text, its numbers written "#", and a
// sign stays in the text. A line that does fit a mod name is filed under
// that name and not under its text. Each has its source's name as well.
void ItemTest::lineWithoutAModNameIsFiledUnderItsText()
{
    const auto data = realStatTranslations();

    const auto item = makeItem(*data, "unnamed", R"json(,
        "enchantMods": [
            "Allocates [totem_ranged_notable2670|Watchtowers]",
            "Added Small Passive Skills grant: 12% increased Totem Damage"
        ],
        "implicitMods": [{"description": "9% increased Rarity of Items found"}],
        "explicitMods": [
            {"description": "Players have -9% to all maximum Resistances"},
            {"description": "+14% to [PlayerItemRarity|Item Rarity]"}
        ]
    )json");
    const ModTable &table = item->mod_table();
    const std::vector<std::pair<QString, double>> expected = {
        {"Allocates Watchtowers", 0.0},
        {"Added Small Passive Skills grant: #% increased Totem Damage", 12.0},
        {"#% increased Rarity of Items found", 9.0},
        {"Players have -#% to all maximum Resistances", 9.0},
        {"+#% to Item Rarity", 14.0},
        {"enchant Allocates Watchtowers", 0.0},
        {"enchant Added Small Passive Skills grant: #% increased Totem Damage", 12.0},
        {"implicit #% increased Rarity of Items found", 9.0},
        {"explicit Players have -#% to all maximum Resistances", 9.0},
        {"explicit +#% to Item Rarity", 14.0},
        // The one total that two of these lines feed.
        {"pseudo #% increased Rarity of Items found", 23.0},
    };
    for (const auto &[name, value] : expected) {
        QVERIFY2(table.contains(name), qPrintable(name));
        QCOMPARE(table.at(name), value);
    }
    QCOMPARE(table.size(), expected.size());

    // Two numbers: their mean, as for a line with a mod name. The line is
    // a gem's in the corpus, so it is given to the function, not to an item.
    ModTable two;
    AddModToTable(*data,
                  "Minions' Attacks deal 126 to 184 additional Physical Damage",
                  two,
                  UnnamedLine::FiledUnderItsText);
    QCOMPARE(two.at("Minions' Attacks deal # to # additional Physical Damage"), 155.0);
}

// #429: on a gem, a currency item and a divination card the lines describe
// the item. They are shown and are not in the mod table. One line the game
// sent for each.
void ItemTest::describingLinesAreNotFiled()
{
    const auto data = realStatTranslations();

    const auto gem = makeItemOfFrame(*data, "gem", poe::FrameType::Gem, R"json(,
        "explicitMods": [{"description": "Supported Skills deal 39% more Spell Damage"}]
    )json");
    QCOMPARE(gem->text_mods().at("explicitMods"),
             ItemMods{"Supported Skills deal 39% more Spell Damage"});
    QVERIFY(gem->mod_table().empty());

    const auto currency = makeItemOfFrame(*data, "currency", poe::FrameType::Currency, R"json(,
        "explicitMods": [{"description": "Creates a portal to town"}]
    )json");
    QVERIFY(currency->mod_table().empty());

    const auto card = makeItemOfFrame(*data, "card", poe::FrameType::DivinationCard, R"json(,
        "explicitMods": [{"description": "<currencyitem>{20x Orb of Fusing}"}]
    )json");
    QVERIFY(card->mod_table().empty());

    // The same line on an item of another frame is filed.
    const auto other = makeItemOfFrame(*data, "other", poe::FrameType::Normal, R"json(,
        "explicitMods": [{"description": "Creates a portal to town"}]
    )json");
    QVERIFY(other->mod_table().contains("Creates a portal to town"));
}

// #859: a divination card's reward has the game's colour tag around it. The
// lines are those of The Tower and The Wilted Rose.
void ItemTest::aCardsRewardIsReadWithoutItsTag()
{
    const auto data = realStatTranslations();

    const auto tower = makeItemOfFrame(*data, "tower", poe::FrameType::DivinationCard, R"json(,
        "explicitMods": [{"description": "<uniqueitem>{Staff}"}]
    )json");
    QCOMPARE(tower->text_mods().at("explicitMods"), ItemMods{"Staff"});

    const auto rose = makeItemOfFrame(*data, "rose", poe::FrameType::DivinationCard, R"json(,
        "explicitMods": [{"description": "<gemitem>{Level 21 Aura Gem}\r\n<corrupted>{Corrupted}"}]
    )json");
    QCOMPARE(rose->text_mods().at("explicitMods"), ItemMods{"Level 21 Aura Gem\r\nCorrupted"});

    // Put together, not seen in a reply: a tag with a number, one in another,
    // and text outside them.
    QCOMPARE(Util::WithoutTags("<size:27>{<uniqueitem>{Staff}}"), QString("Staff"));
    QCOMPARE(Util::WithoutTags("<default>{Item Level:} <normal>{100}"), QString("Item Level: 100"));
    // Braces without a tag, and a tag without its end, stay as they are.
    QCOMPARE(Util::WithoutTags("Level {0}"), QString("Level {0}"));
    QCOMPARE(Util::WithoutTags("<uniqueitem>{Staff"), QString("<uniqueitem>{Staff"));
}

// #429: two essences in the payload corpus carry a mod line with no text.
// Such a line has no name to be filed under.
void ItemTest::aLineWithoutTextHasNoName()
{
    const auto data = realStatTranslations();

    ModTable table;
    AddModToTable(*data, "", table, UnnamedLine::FiledUnderItsText);
    AddModToTable(*data, " ", table, UnnamedLine::FiledUnderItsText);
    QVERIFY(table.empty());
}

// The item of lineWithoutAModNameIsFiledUnderItsText: four lines filed under
// their own text and one under a mod name.
static std::shared_ptr<Item> makeItemWithUnnamedLines(const GameData &gameData, const QString &id)
{
    return makeItem(gameData, id, R"json(,
        "enchantMods": [
            "Allocates [totem_ranged_notable2670|Watchtowers]",
            "Added Small Passive Skills grant: 12% increased Totem Damage"
        ],
        "implicitMods": [{"description": "9% increased Rarity of Items found"}],
        "explicitMods": [
            {"description": "Players have -9% to all maximum Resistances"},
            {"description": "+14% to [PlayerItemRarity|Item Rarity]"}
        ]
    )json");
}

static const QStringList kOwnTextNames = {
    "#% increased Rarity of Items found",
    "Added Small Passive Skills grant: #% increased Totem Damage",
    "Allocates Watchtowers",
    "Players have -#% to all maximum Resistances",
};

// The names the same five lines have with their source.
static const QStringList kSourcedNames = {
    "enchant Added Small Passive Skills grant: #% increased Totem Damage",
    "enchant Allocates Watchtowers",
    "explicit +#% to Item Rarity",
    "explicit Players have -#% to all maximum Resistances",
    "implicit #% increased Rarity of Items found",
};

// #429: the item says which names in its mod table the game data does not
// have: a line's own text, and a name with a source. A mod name of the game
// data is not one, and a gem has none.
void ItemTest::ownTextNamesAreKnownToTheItem()
{
    const auto data = realStatTranslations();

    const auto item = makeItemWithUnnamedLines(*data, "own-text");
    QStringList names(item->own_text_mods().begin(), item->own_text_mods().end());
    names.sort();
    QCOMPARE(names, kOwnTextNames + kSourcedNames);

    const auto gem = makeItemOfFrame(*data, "own-text-gem", poe::FrameType::Gem, R"json(,
        "explicitMods": [{"description": "Supported Skills deal 39% more Spell Damage"}]
    )json");
    QVERIFY(gem->own_text_mods().empty());
}

// #429: the Mods filter's list of names takes the own-text names of the
// items it is given, and the names with a source, each once. Loading the game data again starts the list
// over.
void ItemTest::ownTextNamesJoinTheModList()
{
    const auto data = realStatTranslations();
    ModNameList names;
    names.SetGameData(*data);
    const qsizetype before = names.size();
    QCOMPARE(before, data->mod_names().size());
    QVERIFY(names.contains("+#% to Item Rarity"));
    for (const QString &name : kOwnTextNames) {
        QVERIFY2(!names.contains(name), qPrintable(name));
    }

    const auto item = makeItemWithUnnamedLines(*data, "joins");
    names.AddOwnTextNames({item});
    QCOMPARE(names.size(), before + kOwnTextNames.size() + kSourcedNames.size());
    for (const QString &name : kOwnTextNames) {
        QVERIFY2(names.contains(name), qPrintable(name));
    }

    // The same names again, from the same item and from another: nothing new.
    names.AddOwnTextNames({item, makeItemWithUnnamedLines(*data, "joins-again")});
    QCOMPARE(names.size(), before + kOwnTextNames.size() + kSourcedNames.size());

    names.SetGameData(*data);
    QCOMPARE(names.size(), before);
    for (const QString &name : kOwnTextNames) {
        QVERIFY2(!names.contains(name), qPrintable(name));
    }
}

// #296: each list holds its own names. One that is given the game data and
// an item's own-text names leaves another, of other game data, as it was.
void ItemTest::modNameListsAreTheirOwn()
{
    const auto real = realStatTranslations();
    const auto other = statTranslations(R"json([
        {"English":[{"format":["+#"],"index_handlers":[[]],"string":"{0} to maximum Life"}]}
    ])json");
    ModNameList first;
    ModNameList second;
    first.SetGameData(*real);
    second.SetGameData(*other);
    const qsizetype secondBefore = second.size();
    QVERIFY(second.contains("+# to maximum Life"));
    QVERIFY(!second.contains("+#% to Item Rarity"));

    first.AddOwnTextNames({makeItemWithUnnamedLines(*real, "first-only")});
    const qsizetype firstAfter = first.size();
    QVERIFY(first.contains("+#% to Item Rarity"));
    for (const QString &name : kOwnTextNames) {
        QVERIFY2(first.contains(name), qPrintable(name));
        QVERIFY2(!second.contains(name), qPrintable(name));
    }
    QCOMPARE(second.size(), secondBefore);

    // And the other way round: the second list's own-text name stays its own.
    second.AddOwnTextNames({makeItem(*other, "second-only", R"json(,
        "explicitMods": [{"description": "9% reduced Hiring Fee"}]
    )json")});
    QVERIFY(second.contains("#% reduced Hiring Fee"));
    QVERIFY(!first.contains("#% reduced Hiring Fee"));
    QCOMPARE(first.size(), firstAfter);
}

// Names with a source are offered after all those without, however many items
// have them, so that they take no place from one; a source's word brings
// them up. One of the game's mods begins with such a word itself, and is a
// plain name.
void ItemTest::sourcedNamesComeAfterPlainOnes()
{
    const auto data = realStatTranslations();
    const auto item = [&data](const QString &id) {
        return makeItem(*data, id, R"json(,
            "implicitMods": [{"description": "+30 to maximum Life"},
                             {"description": "Implicit Modifiers Cannot Be Changed"}],
            "explicitMods": [{"description": "+80 to maximum Life"}]
        )json");
    };
    const Items items{item("one"), item("two")};
    ModNameList names;
    names.SetNames(
        {"+# to maximum Life", "#% increased maximum Life", "Implicit Modifiers Cannot Be Changed"});
    names.AddOwnTextNames(items);
    names.CountItems(items);

    QCOMPARE(names.Matches("maximum life", 50),
             QStringList({"+# to maximum Life",
                          "#% increased maximum Life",
                          "explicit +# to maximum Life",
                          "implicit +# to maximum Life"}));
    QCOMPARE(names.Matches("~impl max life", 50), QStringList({"implicit +# to maximum Life"}));
    QCOMPARE(names.Matches("implicit", 50),
             QStringList({"Implicit Modifiers Cannot Be Changed",
                          "implicit +# to maximum Life",
                          "implicit Implicit Modifiers Cannot Be Changed"}));
}

// A name with a source is a stat's name when the name after it is, also when
// no item has it: a search can come from elsewhere.
void ItemTest::aSourcedNameIsKnownByItsPlainName()
{
    ModNameList names;
    names.SetNames({"+# to maximum Life", "Implicit Modifiers Cannot Be Changed"});
    for (const QString &name : withEverySource("+# to maximum Life")) {
        QVERIFY2(names.contains(name), qPrintable(name));
    }
    QVERIFY(names.contains("Implicit +# To Maximum Life")); // whatever the case (#541)
    QVERIFY(names.contains("Implicit Modifiers Cannot Be Changed"));

    QVERIFY(!names.contains("Modifiers Cannot Be Changed"));
    QVERIFY(!names.contains("implicit Modifiers"));
    QVERIFY(!names.contains("implicit"));
    QVERIFY(!names.contains("implicit "));
    QVERIFY(!names.contains("scourge +# to maximum Life"));
    QVERIFY(!names.contains("implicit+# to maximum Life"));

    // A pseudo-mod has no source, and a name has one source, also when the
    // list holds the name with it.
    const auto data = realStatTranslations();
    names.SetGameData(*data);
    names.AddOwnTextNames({makeItem(*data, "life", R"json(,
        "explicitMods": [{"description": "+80 to maximum Life"}]
    )json")});
    QVERIFY(names.contains("+#% total to Fire Resistance"));
    QVERIFY(!names.contains("explicit +#% total to Fire Resistance"));
    QVERIFY(names.contains("explicit +# to maximum Life"));
    QVERIFY(!names.contains("crafted explicit +# to maximum Life"));
}

// #800: a name is offered when it holds the typed text whole, whatever its
// case. After a "~" the text is words, and a name is offered when it holds
// each of them, in any order; a word may be part of a longer one (#541). No
// text, and a "~" without words, offer nothing. Names of the game data.
void ItemTest::modNameMatchesHoldTheTextOrItsWords()
{
    ModNameList names;
    names.SetNames({"+# to maximum Life",
                    "#% increased maximum Life",
                    "#% less Life",
                    "+# to maximum Mana",
                    "#% increased Lifeforce"});

    const QStringList maximumLife = {"+# to maximum Life", "#% increased maximum Life"};
    QCOMPARE(names.Matches(" maximum LIFE ", 50), maximumLife);
    QCOMPARE(names.Matches("ifefor", 50), QStringList({"#% increased Lifeforce"}));
    QCOMPARE(names.Matches("max life", 50), QStringList());
    QCOMPARE(names.Matches("life maximum", 50), QStringList());
    QCOMPARE(names.Matches("maximum  life", 50), QStringList());

    QCOMPARE(names.Matches("~max LIFE", 50), maximumLife);
    QCOMPARE(names.Matches("~life max", 50), maximumLife);
    QCOMPARE(names.Matches("  ~ maximum   mana ", 50), QStringList({"+# to maximum Mana"}));
    QCOMPARE(names.Matches("~max  life", 50), maximumLife); // an empty term asks nothing
    QCOMPARE(names.Matches("~max energy", 50), QStringList());

    for (const char *none : {"", "   ", "~", " ~  "}) {
        QCOMPARE(names.Matches(none, 50), QStringList());
    }
}

// #800: a pseudo-mod is found by the word "pseudo" whether or not its name
// has it, and is offered under its name. The word is no part of the name.
void ItemTest::pseudoModsAreFoundByTheirKind()
{
    const auto data = realStatTranslations();
    const auto item = makeItem(*data, "life", R"json(,
        "implicitMods": [{"description": "+30 to maximum Life"}]
    )json");
    ModNameList names;
    names.SetGameData(*data);
    names.AddOwnTextNames({item});
    const QString total = "+# total maximum Life";
    QCOMPARE(names.Matches("~pseu max life", 50), QStringList({total}));
    QVERIFY(names.Matches("~max life", 50).contains(total));
    QVERIFY(names.contains(total));
    QVERIFY(!names.contains("pseudo " + total));

    const QStringList all = names.Matches("pseudo", names.size());
    for (const auto &[name, pseudo] : PseudoModManager::SUMMING_MODS) {
        QVERIFY2(all.contains(name), qPrintable(name));
    }
    // A name that has the word has it once.
    QVERIFY(names.contains("pseudo #% increased Fire Damage"));
    QCOMPARE(names.Matches("pseudo pseudo", 50), QStringList());
}

// #541: names whose every typed word starts a word of theirs come first,
// then shorter names, then by name, case ignored. A word
// starts after any character that is not a letter or a digit, so "+#" and
// "#%" are no part of one. The limit keeps the first names of that order.
// Names of the game data; "Minions are Aggressive" holds "res" inside a
// word, and is shorter than "#% increased Fire Resistance".
void ItemTest::modNameMatchesRankWordStartsThenShortNames()
{
    ModNameList names;
    names.SetNames({"#% increased Fire Resistance",
                    "Minions are Aggressive",
                    "+#% to Fire Resistance",
                    "#% more Armour",
                    "#% less Armour",
                    "+# to Armour",
                    "#% increased Lifeforce",
                    "+# to maximum Life",
                    "#% less Life",
                    "Cannot Leech Life"});

    QCOMPARE(names.Matches("res", 50),
             QStringList({"+#% to Fire Resistance",
                          "#% increased Fire Resistance",
                          "Minions are Aggressive"}));
    QCOMPARE(names.Matches("armour", 50),
             QStringList({"+# to Armour", "#% less Armour", "#% more Armour"}));
    QCOMPARE(names.Matches("life", 50),
             QStringList({"#% less Life",
                          "Cannot Leech Life",
                          "+# to maximum Life",
                          "#% increased Lifeforce"}));
    QCOMPARE(names.Matches("life", 2), QStringList({"#% less Life", "Cannot Leech Life"}));
    QCOMPARE(names.Matches("life", 0), QStringList());
}

// #541, ruled 2026-12-07: names that more of the counted items have come
// first, ahead of the rank by word starts and length, which still orders the
// names that as many items have. A name no item has is offered after those
// some item has. An item counts once for a name, in however many places it
// has it: counted by line, "+# to maximum Life" would have three here and,
// as the shorter of two names with three, come before "Regenerate # Life
// per second". A new count takes the place of the last, and starting the
// list over drops it. Names and lines of the game.
void ItemTest::modNameMatchesRankNamesOfMoreItemsFirst()
{
    const auto data = statTranslations(R"json([
        {"English":[{"format":["+#"],"index_handlers":[[]],"string":"{0} to maximum Life"}]},
        {"English":[{"format":["#"],"index_handlers":[[]],"string":"{0}% increased maximum Life"}]},
        {"English":[{"format":["#"],"index_handlers":[["per_minute_to_per_second"]],
                     "string":"Regenerate {0} Life per second"}]},
        {"English":[{"format":["ignore"],"index_handlers":[[]],"string":"Cannot Leech Life"}]},
        {"English":[{"format":["+#"],"index_handlers":[[]],"string":"{0} to maximum Mana"}]}
    ])json");
    const QStringList given = {"+# to maximum Life",
                               "#% increased maximum Life",
                               "Regenerate # Life per second",
                               "Cannot Leech Life",
                               "+# to maximum Mana"};
    for (const QString &name : given) {
        QVERIFY2(data->mod_names().contains(name), qPrintable(name));
    }
    ModNameList names;
    names.SetNames(given);
    // No item counted: the rank by word starts and length alone.
    const QStringList uncounted = {"Cannot Leech Life",
                                   "+# to maximum Life",
                                   "#% increased maximum Life",
                                   "Regenerate # Life per second"};
    QCOMPARE(names.Matches("life", 50), uncounted);

    const auto regenAndLife = makeItem(*data, "regen-and-life", R"json(,
        "explicitMods": [{"description": "+92 to maximum Life"},
                         {"description": "Regenerate 12.5 Life per second"}]
    )json");
    const auto lifeTwice = makeItem(*data, "life-twice", R"json(,
        "implicitMods": [{"description": "+40 to maximum Life"}],
        "explicitMods": [{"description": "+75 to maximum Life"},
                         {"description": "8% increased maximum Life"},
                         {"description": "+61 to maximum Mana"}]
    )json");
    const auto regen = makeItem(*data, "regen", R"json(,
        "explicitMods": [{"description": "Regenerate 30 Life per second"}]
    )json");
    const auto regenToo = makeItem(*data, "regen-too", R"json(,
        "explicitMods": [{"description": "Regenerate 7.2 Life per second"}]
    )json");
    QCOMPARE(lifeTwice->mod_table().at("+# to maximum Life"), 115.0);
    QVERIFY(regenToo->mod_table().contains("Regenerate # Life per second"));

    names.CountItems({regenAndLife, lifeTwice, regen, regenToo});
    QCOMPARE(names.Matches("life", 50),
             QStringList({"Regenerate # Life per second",
                          "+# to maximum Life",
                          "#% increased maximum Life",
                          "Cannot Leech Life"}));
    // The limit keeps the first names of that order.
    QCOMPARE(names.Matches("life", 2),
             QStringList({"Regenerate # Life per second", "+# to maximum Life"}));
    // Every typed word still has to be in the name.
    QCOMPARE(names.Matches("max", 50),
             QStringList({"+# to maximum Life", "+# to maximum Mana", "#% increased maximum Life"}));

    // Counted again, the items of the last count no longer count.
    names.CountItems({regen});
    QCOMPARE(names.Matches("life", 50),
             QStringList({"Regenerate # Life per second",
                          "Cannot Leech Life",
                          "+# to maximum Life",
                          "#% increased maximum Life"}));
    names.CountItems({});
    QCOMPARE(names.Matches("life", 50), uncounted);

    names.CountItems({regenAndLife, lifeTwice, regen, regenToo});
    names.SetNames(given);
    QCOMPARE(names.Matches("life", 50), uncounted);
}

// #541: an item counts for a name whatever the case its line spells it in,
// as its mod table holds the two spellings as one mod. Three items have the
// one name here, two of them spelling it one way and one the other; the
// shorter name, which two items have, would stay first if each spelling
// were counted by itself. The game data's two entries, of two stats.
void ItemTest::modNameCountTakesCaseTwinsAsOneName()
{
    const QString upper = "+#% Chance to Block Spell Damage while holding a Shield";
    const QString shorter = "#% Chance to Block Spell Damage";
    const auto data = GameData::Build({.stat_translations = {R"json([
        {"English":[{"condition":[{}],"format":["+#"],"index_handlers":[[]],
                     "string":"{0}% Chance to Block Spell Damage while holding a Shield"}],
         "ids":["shield_spell_block_%"]},
        {"English":[{"condition":[{}],"format":["+#"],"index_handlers":[[]],
                     "string":"{0}% chance to Block Spell Damage while holding a Shield"}],
         "ids":["block_spells_chance_%_while_holding_shield"]},
        {"English":[{"condition":[{}],"format":["#"],"index_handlers":[[]],
                     "string":"{0}% Chance to Block Spell Damage"}],
         "ids":["base_spell_block_%"]}
    ])json"}});
    ModNameList names;
    names.SetGameData(*data);
    QCOMPARE(names.Matches("block spell", 50), QStringList({shorter, upper}));

    const auto shield = [&data](const QString &id, const QString &lines) {
        return makeItem(*data, id, QString(R"json(, "explicitMods": [%1])json").arg(lines));
    };
    const QString upperLine
        = R"json({"description": "+7% Chance to Block Spell Damage while holding a Shield"})json";
    const QString lowerLine
        = R"json({"description": "+5% chance to Block Spell Damage while holding a Shield"})json";
    names.CountItems({
        shield("upper", upperLine),
        shield("lower", lowerLine),
        shield("both", upperLine + "," + lowerLine),
        shield("shorter", R"json({"description": "12% Chance to Block Spell Damage"})json"),
        shield("shorter-too", R"json({"description": "15% Chance to Block Spell Damage"})json"),
    });
    QCOMPARE(names.Matches("block spell", 50), QStringList({upper, shorter}));
}

// #541: names that differ only in case are one name, offered once whatever
// order they come in, spelled as the first of them in code-point order.
// Names of the game data, of two stats.
void ItemTest::modNameListHoldsCaseTwinsOnce()
{
    const QString upper = "+#% Chance to Block Spell Damage while holding a Shield";
    const QString lower = "+#% chance to Block Spell Damage while holding a Shield";
    for (const QStringList &given : {QStringList{upper, lower, "+# to maximum Life"},
                                     QStringList{"+# to maximum Life", lower, upper}}) {
        ModNameList names;
        names.SetNames(given);
        QCOMPARE(names.size(), 2);
        QVERIFY(names.contains(upper));
        QVERIFY(names.contains(lower));
        QCOMPARE(names.Matches("~block spell shield", 50), QStringList({upper}));
    }
}

// #541: lines whose names differ only in case are one mod of the item, its
// value their sum, as for one name met twice (#262), and found under either
// spelling.
void ItemTest::caseTwinLinesAreOneMod()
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
    const auto item = makeItem(*data, "shield-twins", R"json(,
        "explicitMods": [
            {"description": "+7% Chance to Block Spell Damage while holding a Shield"},
            {"description": "+5% chance to Block Spell Damage while holding a Shield"}
        ]
    )json");
    const ModTable &table = item->mod_table();
    QCOMPARE(table.size(), size_t(2)); // the mod, and the explicit mod
    QCOMPARE(table.at("+#% Chance to Block Spell Damage while holding a Shield"), 12.0);
    QCOMPARE(table.at("+#% chance to Block Spell Damage while holding a Shield"), 12.0);
}

// One rule in place of #419's list (#430, ruling 7): a stat translation
// whose displayed placeholder has an index handler that stands for a name
// (a passive, a support gem, ...) gives no mod name. The name would have a
// number where the game prints a name, and no line could reach it. The
// lines are filed under their own text instead (#429), and each of these
// four, as a reply sent it, is found with the value it had under #419.
void ItemTest::placeholderForANameGivesNoModName()
{
    // Strings and index handlers of game data 3.30.0.4, as #429 and #419
    // quote them, beside one whose placeholder is a number.
    const auto data = statTranslations(R"json([
        {"English":[{"format":["#"],"index_handlers":[["passive_hash"]],
                     "string":"Allocates {0}"}]},
        {"English":[{"format":["#"],"index_handlers":[["passive_hash"]],
                     "string":"Allocates {0} if you have the matching modifier on Forbidden Flesh"}]},
        {"English":[{"format":["#","#"],"index_handlers":[[],["display_indexable_support"]],
                     "string":"Socketed Gems are Supported by Level {0} {1}"}]},
        {"English":[{"format":["+#"],"index_handlers":[[]],"string":"{0} to maximum Life"}]}
    ])json");
    ModNameList names;
    names.SetGameData(*data);

    const QStringList &named = data->mod_names();
    QVERIFY(named.contains("+# to maximum Life"));
    for (const QString &name : {QString("Allocates #"),
                                QString("Allocates # if you have the matching modifier on "
                                        "Forbidden Flesh"),
                                QString("Socketed Gems are Supported by Level # #")}) {
        QVERIFY2(!named.contains(name), qPrintable(name));
    }

    const auto item = makeItem(*data, "names", R"json(,
        "enchantMods": [
            "Allocates [additional_spectre278|Death Attunement]",
            "Allocates [totem_ranged_notable2670|Watchtowers]"
        ],
        "explicitMods": [
            {"description": "Allocates [AscendancyAscendant38|Elementalist] if you have the matching modifier on Forbidden Flesh"},
            {"description": "Socketed Gems are Supported by Level 20 [SupportSpellTotem::20|Spell Totem Support]"}
        ]
    )json");
    const std::vector<std::pair<QString, double>> expected = {
        {"Allocates Death Attunement", 0.0},
        {"Allocates Watchtowers", 0.0},
        {"Allocates Elementalist if you have the matching modifier on Forbidden Flesh", 0.0},
        {"Socketed Gems are Supported by Level # Spell Totem Support", 20.0},
    };
    const ModTable &table = item->mod_table();
    QCOMPARE(table.size(), 2 * expected.size()); // each with its source as well
    names.AddOwnTextNames({item});
    for (const auto &[name, value] : expected) {
        QVERIFY2(table.contains(name), qPrintable(name));
        QCOMPARE(table.at(name), value);
        QVERIFY2(names.contains(name), qPrintable(name));
    }

    // The drop-down no longer offers a support gem that no loaded item has:
    // the base items, Spell Totem Support among them, give no names.
    const QByteArray base_items = readRepoeFixture("base_items.json");
    QVERIFY(base_items.contains(R"("name":"Spell Totem Support")"));
    const auto whole = GameData::Build({
        .item_classes = readRepoeFixture("item_classes.min.json"),
        .base_items = base_items,
        .stat_translations = {readRepoeFixture("stat_translations.json")},
    });
    for (const QString &name : whole->mod_names()) {
        QVERIFY2(!name.startsWith("Socketed Gems are Supported by Level #"), qPrintable(name));
    }
}

// RePoE writes some negative values as their own entry with a literal sign
// ("-{0} to ..." beside "+{0} to ..."). A line with a minus goes to that
// entry, with the number as written, as it does for templates without a
// literal number.
void ItemTest::literalSignWinsOverSignedPlaceholder()
{
    const auto data = realStatTranslations();

    const auto item = makeItem(*data, "accuracy", R"json(,
        "explicitMods": [
            {"description": "-5 to Accuracy Rating per 10 Dexterity on Unallocated Passives in Radius"}
        ]
    )json");
    const ModTable &table = item->mod_table();
    QCOMPARE(table.size(), size_t(4)); // two names, each with its source as well
    QCOMPARE(table.at("-# to Accuracy Rating per 10 Dexterity on Unallocated Passives in Radius"),
             5.0);
    // And, as the negated form of it, to the site's stat (#780).
    QCOMPARE(table.at("+# to Accuracy Rating per 10 Dexterity on Unallocated Passives in Radius"),
             -5.0);
}

static std::shared_ptr<Item> makeItemOfBase(const GameData &gameData,
                                            const QString &baseType,
                                            int frameType,
                                            const QString &realm = "pc")
{
    const QByteArray json = QString(R"json({
        "baseType": "%1",
        "frameType": %2,
        "frameTypeId": "Rare",
        "h": 1,
        "icon": "https://web.poecdn.com/image/test.png",
        "id": "base-%1",
        "identified": true,
        "ilvl": 84,
        "name": "",
        "typeLine": "%1",
        "verified": false,
        "w": 1,
        "x": 0,
        "y": 0
    })json")
                                .arg(baseType)
                                .arg(frameType)
                                .toUtf8();
    poe::StashTab stash;
    stash.id = "stash-1234";
    stash.name = "Tab";
    stash.type = "PremiumStash";
    return std::make_shared<Item>(
        makeTestItem(gameData, json.constData(), ItemLocation(stash, realm)));
}

static std::shared_ptr<const GameData> realItemClasses()
{
    return GameData::Build({
        .item_classes = readRepoeFixture("item_classes.min.json"),
        .base_items = readRepoeFixture("base_items.json"),
    });
}

// #264: gear, flasks and jewels can be copied for Path of Building; other
// items cannot. Real class and base names from RePoE.
void ItemTest::pathOfBuildingTakesGearFlasksAndJewels()
{
    const auto data = realItemClasses();

    for (const char *base : {"Gold Ring",
                             "Iron Hat",
                             "Rusted Sword",
                             "Small Life Flask",
                             "Cobalt Jewel",
                             "Hypnotic Eye Jewel"}) {
        QVERIFY2(makeItemOfBase(*data, base, 2)->Wearable(), base);
    }
    QVERIFY(!makeItemOfBase(*data, "Chaos Orb", 5)->Wearable());
    QVERIFY(!makeItemOfBase(*data, "Map (Tier 16)", 2)->Wearable());
    QVERIFY(!makeItemOfBase(*data, "The Doctor", 6)->Wearable());
}

// Ruled in #644. The game data alone would offer Path of Exile 2's flasks: its
// export calls their class what Path of Exile 1's does.
void ItemTest::pathOfBuildingTakesNoItemOfPathOfExile2()
{
    const auto data = realItemClasses();
    for (const char *base : {"Gold Ring", "Small Life Flask", "Cobalt Jewel"}) {
        for (const char *realm : {"pc", "sony", "xbox"}) {
            QVERIFY2(makeItemOfBase(*data, base, 2, realm)->Wearable(), base);
        }
        QVERIFY2(!makeItemOfBase(*data, base, 2, "poe2")->Wearable(), base);
    }
}

// A real gem, as the stash API sent it: the Frenzy socketed in the helmet
// of a scene.
static poe::Item realGem()
{
    const SceneTab tab = readSceneTab("stash-one-helmet.json", emptyGameData());
    for (const poe::Item &gem : tab.wire.front().socketedItems.value()) {
        if (gem.baseType == "Frenzy") {
            return gem;
        }
    }
    qFatal("realGem: the scene holds no Frenzy");
}

// #562: the game data names a skill gem and two swords "Energy Blade". An
// item of the name says by its frame which it is, and a gem is a gem: of
// the skill gems, and not an item Path of Building takes.
void ItemTest::aGemNamedLikeTwoSwordsIsAGem()
{
    const auto data = realItemClasses();
    poe::Item gem = realGem();
    // The reply is the scene's; the name is #562's.
    gem.baseType = gem.typeLine = "Energy Blade";
    const Item item(*data, gem, makeTestStashLocation());
    QCOMPARE(item.category(), QString("skill gems"));
    QVERIFY(!item.Wearable());
}

// #561: a transfigured gem is named after its gem, and is found by the name
// before the last " of " in its own: a gem's own name can hold an " of ",
// and the transfigured suffix always comes last. The cut is tried only when
// the whole name names nothing.
void ItemTest::aTransfiguredGemIsFoundByTheNameBeforeItsLastOf()
{
    const auto data = realItemClasses();
    poe::Item gem = realGem();
    // The reply is the scene's; the names are a real gem's and #561's.
    for (const char *name : {"Eye of Winter", "Eye of Winter of Transience"}) {
        gem.baseType = gem.typeLine = name;
        const Item item(*data, gem, makeTestStashLocation());
        QCOMPARE(item.category(), QString("skill gems"));
        QVERIFY(!item.Wearable());
    }
}

// #561: the game names a blighted map "Blighted Map (Tier 1)" and a greater
// part for the Wickerman "Greater Justicar's Helm", and the game data has
// neither name: only "Map (Tier 1)" and "Justicar's Helm". A name that names
// nothing is looked up again without a leading "Blighted ", "Blight-ravaged "
// or "Greater ", and no other word.
void ItemTest::blightedMapsAndGreaterVisceraAreFoundWithoutTheirPrefix()
{
    const auto data = realItemClasses();

    const SceneTab maps = readSceneTab("stash-blighted-maps.json", *data);
    QCOMPARE(maps.items.size(), size_t{2});
    for (const auto &item : maps.items) {
        QVERIFY2(item->typeLine().startsWith("Blighted Map (Tier "), qPrintable(item->typeLine()));
        QCOMPARE(item->category(), QString("maps"));
        QVERIFY(!item->Wearable());
    }

    const SceneTab viscera = readSceneTab("stash-viscera.json", *data);
    const auto greater = std::ranges::find_if(viscera.items, [](const auto &item) {
        return item->typeLine() == "Greater Justicar's Helm";
    });
    QVERIFY(greater != viscera.items.end());
    QCOMPARE((*greater)->category(), QString("viscera"));
    QVERIFY(!(*greater)->Wearable());

    // The scene's maps are blighted; a blight-ravaged one is named the same
    // way. The reply is the scene's; the name is #561's.
    poe::Item map = maps.wire.front();
    map.baseType = map.typeLine = "Blight-ravaged Map (Tier 16)";
    QCOMPARE(Item(*data, map, makeTestStashLocation()).category(), QString("maps"));

    // The name is a real map's with a prefix the game does not use: it is
    // not looked up again.
    map.baseType = map.typeLine = "Blessed Map (Tier 1)";
    QCOMPARE(Item(*data, map, makeTestStashLocation()).category(), QString());
}

// #669: a map carries no "Map Tier" property; its tier is in its base type,
// "Map (Tier 16)" (#229). A blighted map is named after its map with a word
// before it, "Blighted Map (Tier 11)", and has the tier that name holds,
// whatever game data is loaded. The words are the two that find such a map
// its class (#561), and no other.
void ItemTest::aBlightedMapHasTheTierInItsName()
{
    // An item's map tier; 0 when it has none.
    const auto tier = [](const Item &item) {
        const auto &numeric = item.numeric_properties();
        const auto found = numeric.find(QStringLiteral("Map Tier"));
        return found == numeric.end() ? 0.0 : found->second;
    };

    const auto data = realItemClasses();
    for (const GameData *game_data : {data.get(), &emptyGameData()}) {
        const SceneTab maps = readSceneTab("stash-blighted-maps.json", *game_data);
        // The scene's two maps, by their type lines.
        std::map<QString, double> tiers;
        for (const auto &item : maps.items) {
            tiers[item->typeLine()] = tier(*item);
        }
        QCOMPARE(tiers.size(), size_t{2});
        QCOMPARE(tiers["Blighted Map (Tier 1)"], 1.0);
        QCOMPARE(tiers["Blighted Map (Tier 11)"], 11.0);
    }

    // The reply is the scene's, and the names are the game's: #561's
    // blight-ravaged map, and the two maps the game names without a tier,
    // which have none. The last is a real map's name after a word the game
    // does not use.
    poe::Item map = readSceneTab("stash-blighted-maps.json", *data).wire.front();
    const std::pair<const char *, double> names[] = {
        {"Blight-ravaged Map (Tier 16)", 16.0},
        {"Nightmare Map", 0.0},
        {"Valdo Map", 0.0},
        {"Blessed Map (Tier 1)", 0.0},
    };
    for (const auto &[name, expected] : names) {
        map.baseType = map.typeLine = name;
        QVERIFY2(tier(Item(*data, map, makeTestStashLocation())) == expected, name);
    }
}

// #561: the game data marks Blade Trap unreleased, and players have it in
// their stashes, as Blade Trap and as the transfigured Blade Trap of
// Greatswords. An item in a stash has been released, whatever the entry
// says.
void ItemTest::aGemTheGameDataCallsUnreleasedIsAGem()
{
    const auto data = realItemClasses();
    poe::Item gem = realGem();
    // The reply is the scene's; the names are #561's.
    for (const char *name : {"Blade Trap", "Blade Trap of Greatswords"}) {
        gem.baseType = gem.typeLine = name;
        const Item item(*data, gem, makeTestStashLocation());
        QCOMPARE(item.category(), QString("skill gems"));
        QVERIFY(!item.Wearable());
    }
}

// #561: a captured beast is named after its monster ("Farric Lynx Alpha"),
// and the game data has no item class for beasts. The application gives
// them one of its own, known by the "Genus" property every beast carries,
// whatever game data was loaded.
void ItemTest::aCapturedBeastIsOfTheApplicationsOwnClass()
{
    const auto data = realItemClasses();
    for (const GameData *game_data : {data.get(), &emptyGameData()}) {
        const SceneTab tab = readSceneTab("stash-captured-beast.json", *game_data);
        QCOMPARE(tab.items.size(), size_t{1});
        const Item &beast = *tab.items.front();
        QCOMPARE(beast.typeLine(), QString("Farric Lynx Alpha"));
        QCOMPARE(beast.category(), QString("captured beasts"));
        QVERIFY(!beast.Wearable());
    }

    // The same reply without the property is no beast.
    poe::Item wire = readSceneTab("stash-captured-beast.json", *data).wire.front();
    std::erase_if(*wire.properties,
                  [](const poe::ItemProperty &property) { return property.name == "Genus"; });
    QCOMPARE(Item(*data, wire, makeTestStashLocation()).category(), QString());
}

// The copied text is the one the game itself copies with Ctrl+Alt+C, so
// Path of Building and Awakened PoE Trade both read it. The item is a real
// belt: its record as the stash API sent it, and the text the game copied
// for it. The game names each mod's affix and tier, and its rolls'
// ranges; the API sends none of them, so each mod has a header that only
// says where it sits. A veiled mod is the side the API names, under the
// game's one name for it, which Awakened PoE Trade cannot do without.
void ItemTest::copiedTextIsTheGamesOwnFormat()
{
    const auto data = realItemClasses();
    const QByteArray json = R"json({
        "verified": false, "w": 2, "h": 1,
        "icon": "https://web.poecdn.com/gen/image/WzI1LDE0LHsiZiI6IjJESXRlbXMvQmVsdHMvQmVsdDYiLCJ3IjoyLCJoIjoxLCJzY2FsZSI6MX1d/7ae25523b2/Belt6.png",
        "league": "Standard",
        "id": "7840131a80c5e3c9aa4e76c2a15b69809679d074168f1d635814006304ba0bf4",
        "name": "Wrath Bind",
        "typeLine": "Studded Belt",
        "baseType": "Studded Belt",
        "rarity": "Rare",
        "ilvl": 78,
        "identified": true,
        "requirements": [{"name": "Level", "values": [["60", 0]], "displayMode": 0, "type": 62}],
        "implicitMods": [{"description": "26% increased Stun Duration on Enemies"}],
        "explicitMods": [
            {"description": "+25 to maximum Energy Shield"},
            {"description": "Regenerate 38 Life per second"},
            {"description": "+68 to maximum Mana"},
            {"description": "31% increased Flask Charges gained"},
            {"description": "20% increased Flask Life Recovery rate"}
        ],
        "veiledMods": [
            {"description": "Veiled Suffix", "image": "Suffix05", "flags": {"veiled": true}}
        ],
        "veiled": true,
        "frameType": 2,
        "frameTypeId": "Rare",
        "x": 0, "y": 3,
        "inventoryId": "Stash1"
    })json";
    const auto belt = std::make_shared<Item>(
        makeTestItem(*data, json.constData(), makeTestStashLocation()));

    QCOMPARE(belt->GameText(),
             QString("Item Class: Belts\n"
                     "Rarity: Rare\n"
                     "Wrath Bind\n"
                     "Studded Belt\n"
                     "--------\n"
                     "Requirements:\n"
                     "Level: 60\n"
                     "--------\n"
                     "Item Level: 78\n"
                     "--------\n"
                     "{ Implicit Modifier }\n"
                     "26% increased Stun Duration on Enemies\n"
                     "--------\n"
                     "{ Explicit Modifier }\n"
                     "+25 to maximum Energy Shield\n"
                     "{ Explicit Modifier }\n"
                     "Regenerate 38 Life per second\n"
                     "{ Explicit Modifier }\n"
                     "+68 to maximum Mana\n"
                     "{ Explicit Modifier }\n"
                     "31% increased Flask Charges gained\n"
                     "{ Explicit Modifier }\n"
                     "20% increased Flask Life Recovery rate\n"
                     "{ Suffix Modifier \"of the Veil\" }\n"
                     "Veiled Suffix"));
}

// The item's properties are a section of their own, as the game writes
// them: a weapon's starts with its kind of weapon, and Awakened PoE Trade
// reads the weapon's damage, crit and speed from it to search. A real bow,
// as the stash API sent it, and the text the game copied for it, but for
// the affix names and tiers, the reminder line and the roll range the API
// does not send. The game ends the sockets line with a space.
void ItemTest::copiedTextHasTheItemsProperties()
{
    const auto data = realItemClasses();
    const QByteArray json = R"json({
        "verified": false, "w": 2, "h": 4,
        "icon": "https://web.poecdn.com/gen/image/WzI1LDE0LHsiZiI6IjJESXRlbXMvV2VhcG9ucy9Ud29IYW5kV2VhcG9ucy9Cb3dzL0JvdzYiLCJ3IjoyLCJoIjo0LCJzY2FsZSI6MX1d/6642f8922a/Bow6.png",
        "league": "Standard",
        "id": "29a94859e08e917c6a635f8b8a3d2a5f192d366f786ba84c57d743c0e0a14407",
        "sockets": [
            {"group": 0, "attr": "I", "sColour": "B"},
            {"group": 1, "attr": "D", "sColour": "G"}
        ],
        "name": "Storm Thunder",
        "typeLine": "Spine Bow",
        "baseType": "Spine Bow",
        "rarity": "Rare",
        "ilvl": 79,
        "identified": true,
        "properties": [
            {"name": "Bow", "values": [], "displayMode": 0},
            {"name": "Physical Damage", "values": [["38-115", 0]], "displayMode": 0, "type": 9},
            {"name": "Critical Strike Chance", "values": [["6.50%", 0]], "displayMode": 0, "type": 12},
            {"name": "Attacks per Second", "values": [["1.40", 0]], "displayMode": 0, "type": 13}
        ],
        "requirements": [
            {"name": "Level", "values": [["64", 0]], "displayMode": 0, "type": 62},
            {"name": "Dex", "values": [["212", 0]], "displayMode": 1, "type": 64}
        ],
        "explicitMods": [
            {"description": "+1 to Level of Socketed Bow Gems"},
            {"description": "Attacks have 20% chance to cause Bleeding"},
            {"description": "27% increased Damage with Bleeding"}
        ],
        "veiledMods": [
            {"description": "Veiled Prefix", "image": "Prefix04", "flags": {"veiled": true}},
            {"description": "Veiled Suffix", "image": "Suffix05", "flags": {"veiled": true}}
        ],
        "veiled": true,
        "frameType": 2,
        "frameTypeId": "Rare",
        "x": 8, "y": 17,
        "inventoryId": "Stash1",
        "socketedItems": []
    })json";
    const auto bow = std::make_shared<Item>(
        makeTestItem(*data, json.constData(), makeTestStashLocation()));

    QCOMPARE(bow->GameText(),
             QString("Item Class: Bows\n"
                     "Rarity: Rare\n"
                     "Storm Thunder\n"
                     "Spine Bow\n"
                     "--------\n"
                     "Bow\n"
                     "Physical Damage: 38-115\n"
                     "Critical Strike Chance: 6.50%\n"
                     "Attacks per Second: 1.40\n"
                     "--------\n"
                     "Requirements:\n"
                     "Level: 64\n"
                     "Dex: 212\n"
                     "--------\n"
                     "Sockets: B G \n"
                     "--------\n"
                     "Item Level: 79\n"
                     "--------\n"
                     "{ Explicit Modifier }\n"
                     "+1 to Level of Socketed Bow Gems\n"
                     "{ Explicit Modifier }\n"
                     "Attacks have 20% chance to cause Bleeding\n"
                     "{ Explicit Modifier }\n"
                     "27% increased Damage with Bleeding\n"
                     "{ Prefix Modifier \"Veiled\" }\n"
                     "Veiled Prefix\n"
                     "{ Suffix Modifier \"of the Veil\" }\n"
                     "Veiled Suffix"));
}

// A property's values as the game writes them: one the game shows blue
// (type 1) is followed by " (augmented)", also where the property's name
// is a pattern the values are put into ("Lasts 7.20 (augmented) Seconds"
// in a flask the game copied, in Path of Building's tests), and so is an
// elemental damage value, which the game shows in its element's colour
// ("Elemental Damage: 38-71 (augmented), 57-108 (augmented)" in a rune
// dagger the game copied). The properties of a real flask
// (the scene character-guardian.json) and a real rune dagger (a quad tab's).
void ItemTest::copiedTextWritesAugmentedAndPatternedValues()
{
    const auto flask = makeItem("flask", R"json(,
        "properties": [
            {"name": "Quality", "values": [["+28%", 1]], "displayMode": 0, "type": 6},
            {"name": "Recovers {0} Life over {1} Seconds", "values": [["3674", 1], ["2", 0]], "displayMode": 3},
            {"name": "Consumes {0} of {1} Charges on use", "values": [["15", 0], ["45", 0]], "displayMode": 3},
            {"name": "Currently has {0} Charges", "values": [["45", 0]], "displayMode": 3}
        ]
    )json");
    QVERIFY2(flask->GameText().contains("--------\n"
                                        "Quality: +28% (augmented)\n"
                                        "Recovers 3674 (augmented) Life over 2 Seconds\n"
                                        "Consumes 15 of 45 Charges on use\n"
                                        "Currently has 45 Charges\n"
                                        "--------\n"),
             qPrintable(flask->GameText()));

    const auto dagger = makeItem("dagger", R"json(,
        "properties": [
            {"name": "Rune Dagger", "values": [], "displayMode": 0},
            {"name": "Physical Damage", "values": [["10-86", 0]], "displayMode": 0, "type": 9},
            {"name": "Elemental Damage", "values": [["55-123", 5]], "displayMode": 0, "type": 10},
            {"name": "Critical Strike Chance", "values": [["8.50%", 0]], "displayMode": 0, "type": 12},
            {"name": "Attacks per Second", "values": [["1.40", 0]], "displayMode": 0, "type": 13},
            {"name": "Weapon Range: {0} metre", "values": [["1", 0]], "displayMode": 3, "type": 14}
        ]
    )json");
    QVERIFY2(dagger->GameText().contains("--------\n"
                                         "Rune Dagger\n"
                                         "Physical Damage: 10-86\n"
                                         "Elemental Damage: 55-123 (augmented)\n"
                                         "Critical Strike Chance: 8.50%\n"
                                         "Attacks per Second: 1.40\n"
                                         "Weapon Range: 1 metre\n"
                                         "--------\n"),
             qPrintable(dagger->GameText()));
}

// #667: a requirement a mod on the item has changed is sent with the value
// type of a property the game shows blue (type 1), and the game follows it
// with " (augmented)" as it does the property. The requirements of a real
// staff that has "40% increased Strength Requirement", as the stash API
// sends them, and the section the game copied for such a staff. The number
// the filters and columns read is the value alone, as before.
void ItemTest::copiedTextMarksARequirementAModHasChanged()
{
    const auto staff = makeItem("staff", R"json(,
        "requirements": [
            {"name": "Level", "values": [["66", 0]], "displayMode": 0, "type": 62},
            {"name": "Str", "values": [["158", 1]], "displayMode": 1, "type": 63},
            {"name": "Int", "values": [["113", 0]], "displayMode": 1, "type": 65}
        ],
        "explicitMods": [{"description": "40% increased Strength Requirement"}]
    )json");
    QVERIFY2(staff->GameText().contains("--------\n"
                                        "Requirements:\n"
                                        "Level: 66\n"
                                        "Str: 158 (augmented)\n"
                                        "Int: 113\n"
                                        "--------\n"),
             qPrintable(staff->GameText()));

    const auto &requirements = staff->requirements();
    QCOMPARE(requirements.size(), size_t(3));
    QCOMPARE(requirements.at("Level"), 66);
    QCOMPARE(requirements.at("Str"), 158);
    QCOMPARE(requirements.at("Int"), 113);
}

// Where the game puts an item's influence lines, which Awakened PoE Trade
// relies on: Shaper, Elder and the conquerors share a section, and the
// eldritch lines are appended to the last section. A section of eldritch
// lines alone is left empty once they are read, and that stops the reader.
// The flags are as the API sends them (the boots in the scene
// character-guardian.json carry searing, tangled and fractured).
void ItemTest::copiedTextPlacesInfluencesAsTheGameDoes()
{
    const auto item = makeItem("influenced", R"json(,
        "explicitMods": [{"description": "+55 to maximum Life"}],
        "influences": {"shaper": true, "hunter": true},
        "searing": true,
        "tangled": true,
        "fractured": true,
        "synthesised": true,
        "corrupted": true
    )json");
    const QString copied = item->GameText();
    QVERIFY2(copied.endsWith("--------\n"
                             "Corrupted\n"
                             "--------\n"
                             "Shaper Item\n"
                             "Hunter Item\n"
                             "--------\n"
                             "Synthesised Item\n"
                             "--------\n"
                             "Fractured Item\n"
                             "Searing Exarch Item\n"
                             "Eater of Worlds Item"),
             qPrintable(copied));
}

// #550: the fields below are a real item's as the stash API sent them, and
// the lines expected are those the game copied for the same item.

// A mirrored ring with a note: "Mirrored" is a section after the mods, and
// the note is the last section.
void ItemTest::copiedTextWritesMirroredAndTheNote()
{
    const auto ring = makeItem("mirrored", R"json(,
        "explicitMods": [
            {"description": "Adds 7 to 12 Physical Damage to Attacks against you"},
            {"description": "-633 to Accuracy Rating"},
            {"description": "+60 to maximum Energy Shield"},
            {"description": "+64% to Cold Resistance"}
        ],
        "duplicated": true,
        "note": "~price 5 chaos"
    )json");
    const QString copied = ring->GameText();
    QVERIFY2(copied.endsWith("{ Explicit Modifier }\n"
                             "+64% to Cold Resistance\n"
                             "--------\n"
                             "Mirrored\n"
                             "--------\n"
                             "Note: ~price 5 chaos"),
             qPrintable(copied));
}

// A twice-corrupted unique shield: the game writes "Twice Corrupted" where
// it writes "Corrupted" for an item corrupted once, and not "Corrupted".
void ItemTest::copiedTextWritesTwiceCorrupted()
{
    const auto shield = makeItemOfFrame(emptyGameData(), "twice", poe::FrameType::Unique, R"json(,
        "explicitMods": [{"description": "You take 20% of Damage from Blocked Hits"}],
        "corrupted": true,
        "doubleCorrupted": true
    )json");
    const QString copied = shield->GameText();
    QVERIFY2(copied.endsWith("{ Unique Modifier }\n"
                             "You take 20% of Damage from Blocked Hits\n"
                             "--------\n"
                             "Twice Corrupted"),
             qPrintable(copied));
    QVERIFY2(!copied.contains("\nCorrupted"), qPrintable(copied));
    QVERIFY(shield->corrupted());
}

// A foil unique: "Foil Unique" and the variation's name, the names Path of
// Building's account import gives foilVariation 1 to 12, as the last
// section but for the note. A foil the API names no variation for is
// "Foil Unique" alone, the line Awakened PoE Trade reads.
void ItemTest::copiedTextWritesTheFoil()
{
    const auto belt = makeItemOfFrame(emptyGameData(), "foil", poe::FrameType::SupporterFoil, R"json(,
        "explicitMods": [{"description": "-2 Physical Damage taken from Attack Hits"}],
        "foilVariation": 7,
        "isRelic": true
    )json");
    QVERIFY2(belt->GameText().endsWith("{ Unique Modifier }\n"
                                       "-2 Physical Damage taken from Attack Hits\n"
                                       "--------\n"
                                       "Foil Unique (Celestial Quartz)"),
             qPrintable(belt->GameText()));

    const auto plain = makeItemOfFrame(emptyGameData(), "relic", poe::FrameType::Foil, R"json(,
        "explicitMods": [{"description": "-2 Physical Damage taken from Attack Hits"}],
        "note": "~price 1 divine"
    )json");
    QVERIFY2(plain->GameText().endsWith("--------\n"
                                        "Foil Unique\n"
                                        "--------\n"
                                        "Note: ~price 1 divine"),
             qPrintable(plain->GameText()));

    const auto twelfth = makeItemOfFrame(emptyGameData(),
                                         "amethyst",
                                         poe::FrameType::SupporterFoil,
                                         R"json(,
        "foilVariation": 12,
        "explicitMods": [{"description": "+30 to all Attributes"}]
    )json");
    QVERIFY2(twelfth->GameText().endsWith("--------\nFoil Unique (Celestial Amethyst)"),
             qPrintable(twelfth->GameText()));
}

// A utility flask's own mod ends the property section, after the charges.
void ItemTest::copiedTextWritesAFlasksUtilityMods()
{
    const auto flask = makeItemOfFrame(emptyGameData(), "granite", poe::FrameType::Magic, R"json(,
        "properties": [
            {"name": "Quality", "values": [["+24%", 1]], "displayMode": 0, "type": 6},
            {"name": "Lasts {0} Seconds", "values": [["7.40", 1]], "displayMode": 3},
            {"name": "Consumes {0} of {1} Charges on use", "values": [["23", 1], ["60", 0]], "displayMode": 3},
            {"name": "Currently has {0} Charges", "values": [["0", 0]], "displayMode": 3}
        ],
        "utilityMods": ["+1500 to Armour"],
        "enchantMods": ["Used when Charges reach full"]
    )json");
    QVERIFY2(flask->GameText().contains("--------\n"
                                        "Quality: +24% (augmented)\n"
                                        "Lasts 7.40 (augmented) Seconds\n"
                                        "Consumes 23 (augmented) of 60 Charges on use\n"
                                        "Currently has 0 Charges\n"
                                        "+1500 to Armour\n"
                                        "--------\n"),
             qPrintable(flask->GameText()));
}

// Scourged boots: each scourge mod ends " (scourge)", in a section of their
// own after the item level, and "Scourged" is the last section, after
// "Corrupted". The game also writes a scourge mod's reminder text, which
// the API does not send.
void ItemTest::copiedTextWritesScourgeLines()
{
    const auto boots = makeItem("scourged", R"json(,
        "explicitMods": [{"description": "+12 to Intelligence"}],
        "scourgeMods": [
            "+1 to maximum number of Raised Zombies",
            "53% reduced Effect of Non-Damaging Ailments"
        ],
        "scourged": {"tier": 3},
        "corrupted": true
    )json");
    const QString copied = boots->GameText();
    QVERIFY2(copied.contains("Item Level: 84\n"
                             "--------\n"
                             "+1 to maximum number of Raised Zombies (scourge)\n"
                             "53% reduced Effect of Non-Damaging Ailments (scourge)\n"
                             "--------\n"
                             "{ Explicit Modifier }\n"),
             qPrintable(copied));
    QVERIFY2(copied.endsWith("+12 to Intelligence\n"
                             "--------\n"
                             "Corrupted\n"
                             "--------\n"
                             "Scourged"),
             qPrintable(copied));
}

// #797: the trade site counts a scourge line in its pseudo totals (T48), and
// so does the item here: beside an explicit resistance it adds to it, by
// itself it gives the item the total, and a negative one lowers it. The
// line is in the table under the mod's plain name and under no source.
void ItemTest::scourgeLinesFeedThePseudoMods()
{
    const auto data = realStatTranslations();
    const auto both = makeItem(*data, "both", R"json(,
        "explicitMods": [{"description": "+30% to Fire Resistance"}],
        "scourgeMods": ["+20% to Fire Resistance"],
        "scourged": {"tier": 1}
    )json");
    const ModTable expected{{"+#% to Fire Resistance", 50.0},
                            {"explicit +#% to Fire Resistance", 30.0},
                            {"+#% total to Fire Resistance", 50.0},
                            {"+#% total Elemental Resistance", 50.0},
                            {"+#% total Resistance", 50.0}};
    QCOMPARE(both->mod_table(), expected);

    const auto alone = makeItem(*data, "alone", R"json(,
        "scourgeMods": ["-27% to Fire Resistance"],
        "scourged": {"tier": 1}
    )json");
    QVERIFY(alone->mod_table().contains("+#% total to Fire Resistance"));
    QCOMPARE(alone->mod_table().at("+#% total to Fire Resistance"), -27.0);
}

// Real game data with the affixes (tests/fixtures/repoe): the mods beside
// the classes, the base items and the stat translations.
static std::shared_ptr<const GameData> realAffixes()
{
    return GameData::Build({
        .item_classes = readRepoeFixture("item_classes.min.json"),
        .base_items = readRepoeFixture("base_items.json"),
        .stat_translations = {readRepoeFixture("stat_translations.json")},
        .mods = readRepoeFixture("mods.json"),
    });
}

// A rare item of this base type with these explicit mods, as the API sends
// them.
static Item makeRareItem(const GameData &game_data,
                         const char *base_type,
                         const char *explicit_mods,
                         const char *extra = "")
{
    const QByteArray json = QString(R"json({
        "verified": false, "w": 1, "h": 1,
        "icon": "https://web.poecdn.com/image/test.png",
        "league": "Standard",
        "id": "rare",
        "name": "Test Item",
        "typeLine": "%1",
        "baseType": "%1",
        "rarity": "Rare",
        "ilvl": 84,
        "identified": true,
        "explicitMods": %2,
        "frameType": 2,
        "frameTypeId": "Rare",
        "x": 0, "y": 0,
        "inventoryId": "Stash1"%3
    })json")
                                .arg(base_type, explicit_mods, extra)
                                .toUtf8();
    return makeTestItem(game_data, json.constData(), makeTestStashLocation());
}

// The section of the copied text that holds this line.
static QString sectionWith(const Item &item, const QString &line)
{
    for (const QString &section : item.GameText().split("\n--------\n")) {
        if (section.split('\n').contains(line)) {
            return section;
        }
    }
    return QString("no section holds '%1'").arg(line);
}

// #551: the game names the affix side in a mod's header, and Awakened PoE
// Trade tells a crafted or a fractured mod from an ordinary one by it. The
// API sends no side; the game data gives it where every mod that can show
// the line takes the same one. The ring is the one of #551: its fractured
// and its crafted line as the API sends them, each a Suffix in the text the
// game copied for it (the issue does not say the ring's base, so it is a
// Gold Ring here, and the line between the two is not the ring's).
// Intelligence is a suffix wherever it is, and has its side. Lightning
// resistance has none: the game data keeps one prefix that shows the line
// (DelveArmourLightningResistance1), and no side is guessed. The lines stay
// in the order they had before: the side does not sort them.
void ItemTest::copiedTextNamesTheSideOfAFracturedAndACraftedMod()
{
    const auto data = realAffixes();
    QVERIFY2(data->errors().isEmpty(), qPrintable(data->errors().join('\n')));
    const Item ring = makeRareItem(*data,
                                   "Gold Ring",
                                   R"json([
            {"description": "+21 to Intelligence", "flags": {"crafted": true}},
            {"description": "+38 to maximum Life"},
            {"description": "+20% to Lightning Resistance", "flags": {"fractured": true}}
        ])json",
                                   R"json(, "fractured": true)json");

    QCOMPARE(sectionWith(ring, "+21 to Intelligence"),
             QString("{ Fractured Modifier }\n"
                     "+20% to Lightning Resistance\n"
                     "{ Explicit Modifier }\n"
                     "+38 to maximum Life\n"
                     "{ Master Crafted Suffix Modifier }\n"
                     "+21 to Intelligence"));
    QVERIFY(ring.GameText().endsWith("--------\nFractured Item"));

    // The side is the header's only change: the lines are filed as before.
    QCOMPARE(ring.text_mods().at("fracturedMods"), ItemMods{"+20% to Lightning Resistance"});
    QCOMPARE(ring.text_mods().at("explicitMods"), ItemMods{"+38 to maximum Life"});
    QCOMPARE(ring.text_mods().at("craftedMods"), ItemMods{"+21 to Intelligence"});

    // A fractured line that has a side is written with it.
    const Item helmet = makeRareItem(*data,
                                     "Iron Hat",
                                     R"json([
            {"description": "+21 to Intelligence", "flags": {"fractured": true}}
        ])json");
    QCOMPARE(sectionWith(helmet, "+21 to Intelligence"),
             QString("{ Fractured Suffix Modifier }\n"
                     "+21 to Intelligence"));
}

// Real items, as the API sent them: a fractured ring (the scene
// stash-in-folder.json), a wand with a fractured mod and the bench's trigger
// craft (character-guardian.json), and a rare map with a rare-only mod
// (character-wickerman.json). A rare-only mod is an explicit mod whose
// header names the side after "Rare-only"; the map's other mods are not
// asked for a side. The ring's fractured line is lightning resistance, which
// has no side.
void ItemTest::copiedTextNamesTheSidesOfRealItems()
{
    const auto data = realAffixes();
    const auto named = [](const Items &items, const QString &name) -> const Item & {
        for (const auto &item : items) {
            if (item->name() == name) {
                return *item;
            }
        }
        qFatal("no item is named %s", qPrintable(name));
    };

    const SceneTab tab = readSceneTab("stash-in-folder.json", *data);
    QCOMPARE(sectionWith(named(tab.items, "Fate Finger"), "+43% to Lightning Resistance"),
             QString("{ Fractured Modifier }\n"
                     "+43% to Lightning Resistance\n"
                     "{ Explicit Modifier }\n"
                     "Adds 2 to 43 Lightning Damage to Attacks\n"
                     "{ Explicit Modifier }\n"
                     "+35% to Fire Resistance\n"
                     "{ Explicit Modifier }\n"
                     "Minions have 18% increased maximum Life"));

    const auto character = [&data](const char *scene) {
        const auto wire = json::readCharacter(readScene(scene));
        if (!wire) {
            qFatal("cannot read %s", scene);
        }
        Items items;
        AppendWireItems(*data, *wire, ItemLocation(*wire), items);
        return items;
    };

    const Items guardian = character("character-guardian.json");
    const QString wand = sectionWith(named(guardian, "Morbid Call"),
                                     "Minions have +37% to Critical Strike Multiplier");
    QVERIFY2(wand.startsWith("{ Fractured Suffix Modifier }\n"
                             "Minions have +37% to Critical Strike Multiplier\n"
                             "{ Explicit Modifier }\n"
                             "+1 to Level of all Spell Skill Gems\n"),
             qPrintable(wand));
    QVERIFY2(wand.endsWith(
                 "{ Explicit Modifier }\n"
                 "Minions have 20% increased Cast Speed\n"
                 "{ Master Crafted Suffix Modifier }\n"
                 "Trigger a Socketed Spell when you Use a Skill, with a 8 second Cooldown\n"
                 "Spells Triggered this way have 150% more Cost"),
             qPrintable(wand));

    const Items wickerman = character("character-wickerman.json");
    const QString map = sectionWith(named(wickerman, "Pain Abyss"),
                                    "Area contains the Viridian Wildwood");
    QCOMPARE(map,
             QString("{ Explicit Modifier }\n"
                     "Players are Cursed with Elemental Weakness\n"
                     "{ Explicit Modifier }\n"
                     "20% more Monster Life\n"
                     "{ Explicit Modifier }\n"
                     "Monsters cannot be Stunned\n"
                     "{ Explicit Modifier }\n"
                     "Players have 30% less Cooldown Recovery Rate\n"
                     "{ Rare-only Suffix Modifier }\n"
                     "Area contains the Viridian Wildwood"));
}

// A side is written only when the game data gives exactly one: Path of
// Building scales a catalyst's quality by the side it reads. Item Rarity
// rolls as a prefix and as a suffix, with the same line, and lightning
// resistance is a suffix but for one prefix a fossil once gave: a fractured
// and a crafted line of either keeps the header it had. A line beside them
// that has a side gets it: Intelligence, and the bench's trigger craft. With
// game data that has no mods (an installation whose download has not
// succeeded yet) every header is as it was, the real map's rare-only line
// included (character-wickerman.json).
void ItemTest::copiedTextNamesNoSideItCannotDecide()
{
    const char *mods = R"json([
        {"description": "+11% to Item Rarity", "flags": {"fractured": true}},
        {"description": "+21 to Intelligence", "flags": {"fractured": true}},
        {"description": "Trigger a Socketed Spell when you Use a Skill, with a 8 second Cooldown\nSpells Triggered this way have 150% more Cost", "flags": {"crafted": true}},
        {"description": "+30% to Lightning Resistance", "flags": {"crafted": true}}
    ])json";
    const QString trigger = "Trigger a Socketed Spell when you Use a Skill, with a 8 second "
                            "Cooldown\nSpells Triggered this way have 150% more Cost\n";

    const auto data = realAffixes();
    for (const char *base_type : {"Iron Hat", "Iron Greaves", "Gold Ring"}) {
        QCOMPARE(sectionWith(makeRareItem(*data, base_type, mods), "+21 to Intelligence"),
                 QString("{ Fractured Modifier }\n"
                         "+11% to Item Rarity\n"
                         "{ Fractured Suffix Modifier }\n"
                         "+21 to Intelligence\n"
                         "{ Master Crafted Suffix Modifier }\n")
                     + trigger
                     + "{ Master Crafted Modifier }\n"
                       "+30% to Lightning Resistance");
    }

    const auto without_mods = GameData::Build({
        .item_classes = readRepoeFixture("item_classes.min.json"),
        .base_items = readRepoeFixture("base_items.json"),
        .stat_translations = {readRepoeFixture("stat_translations.json")},
    });
    QCOMPARE(sectionWith(makeRareItem(*without_mods, "Iron Hat", mods), "+21 to Intelligence"),
             QString("{ Fractured Modifier }\n"
                     "+11% to Item Rarity\n"
                     "{ Fractured Modifier }\n"
                     "+21 to Intelligence\n"
                     "{ Master Crafted Modifier }\n")
                 + trigger
                 + "{ Master Crafted Modifier }\n"
                   "+30% to Lightning Resistance");

    const auto character = json::readCharacter(readScene("character-wickerman.json"));
    QVERIFY(character);
    Items items;
    AppendWireItems(*without_mods, *character, ItemLocation(*character), items);
    const auto map = std::ranges::find_if(items, [](const auto &item) {
        return item->name() == "Pain Abyss";
    });
    QVERIFY(map != items.end());
    const QString section = sectionWith(**map, "Area contains the Viridian Wildwood");
    QVERIFY2(section.endsWith("{ Explicit Modifier }\n"
                              "Area contains the Viridian Wildwood"),
             qPrintable(section));
}

// #668: a line the game flags both crafted and fractured. The game's own
// copy of an item that has one (a rare Thicket Bow, on the issue) heads the
// line
//
//     { Fractured Master Crafted Suffix Modifier "of Craft" (Rank: 2) — Attribute }
//
// which is both kinds, then the side, and after them the name, the rank and
// the tags, which the API does not send. The line stands first among the
// explicit lines, where a fractured line stands, though the wand's other
// line is sent before it; and it is filed as a fractured line: only its
// header says more. Nothing is logged of it, since the pair is one the game
// sends.
//
// Its side does not depend on which flag is read: every mod that can show
// the line is asked, the bench's among them, so the line has with both flags
// the side it has under "Master Crafted" alone. The bench's trigger craft,
// which a real wand carries with both flags, is a suffix either way.
void ItemTest::copiedTextNamesBothKindsOfALineCraftedAndFractured()
{
    const auto data = realAffixes();
    const QString trigger = "Trigger a Socketed Spell when you Use a Skill, with a 8 second "
                            "Cooldown\nSpells Triggered this way have 150% more Cost";
    const auto wand = [&data](const char *flags, const char *extra = "") {
        const QByteArray mods = QByteArray(R"json([
            {"description": "+38 to maximum Life"},
            {"description": "Trigger a Socketed Spell when you Use a Skill, with a 8 second Cooldown\nSpells Triggered this way have 150% more Cost", "flags": )json")
                                + flags + "}]";
        return makeRareItem(*data, "Convoking Wand", mods.constData(), extra);
    };

    LogCapture log(spdlog::level::warn);
    const Item both = wand(R"json({"crafted": true, "fractured": true})json",
                           R"json(, "fractured": true)json");
    const QStringList logged = LogCapture::withLevels(log.take());
    QCOMPARE(both.text_mods().at("fracturedMods"), ItemMods{trigger});
    QVERIFY(both.text_mods().at("craftedMods").empty());
    QCOMPARE(sectionWith(both, "Spells Triggered this way have 150% more Cost"),
             "{ Fractured Master Crafted Suffix Modifier }\n" + trigger
                 + "\n{ Explicit Modifier }\n"
                   "+38 to maximum Life");
    QVERIFY2(both.GameText().endsWith("--------\nFractured Item"), qPrintable(both.GameText()));
    QCOMPARE(logged, QStringList());

    const Item crafted = wand(R"json({"crafted": true})json");
    QCOMPARE(sectionWith(crafted, "Spells Triggered this way have 150% more Cost"),
             "{ Explicit Modifier }\n"
             "+38 to maximum Life\n"
             "{ Master Crafted Suffix Modifier }\n"
                 + trigger);
}

// #680: an item with a line the game calls Master Crafted is crafted, also
// where the line is fractured as well: the game still calls it so (the
// header above). The bow is the one of #668 as the API sends it: its bench
// craft has been fractured, so the line has both flags, the item is flagged
// fractured, and no other line of it is crafted. The line is filed as a
// fractured one, and the item is crafted and fractured both. With the
// fractured flag alone the line is no craft, and the item is not crafted.
void ItemTest::anItemIsCraftedByALineThatIsFracturedAsWell()
{
    const auto bow = [](const char *flags) {
        const QByteArray mods = QByteArray(R"json([
            {"description": "+25 to Strength", "flags": )json")
                                + flags + R"json(},
            {"description": "+35% to Damage over Time Multiplier"},
            {"description": "+36% to Lightning Resistance"}
        ])json";
        return makeRareItem(emptyGameData(),
                            "Thicket Bow",
                            mods.constData(),
                            R"json(, "fractured": true)json");
    };

    const Item both = bow(R"json({"fractured": true, "crafted": true})json");
    QCOMPARE(both.text_mods().at("fracturedMods"), ItemMods{"+25 to Strength"});
    QVERIFY(both.text_mods().at("craftedMods").empty());
    QVERIFY(both.crafted());
    QVERIFY(both.fractured());

    const Item fractured = bow(R"json({"fractured": true})json");
    QCOMPARE(fractured.text_mods().at("fracturedMods"), ItemMods{"+25 to Strength"});
    QVERIFY(!fractured.crafted());
    QVERIFY(fractured.fractured());
}

// A line with both flags is given no side by the mods an item rolls alone.
// Boots take "chance to Avoid being Frozen" from the bench as a prefix
// (JunMaster2AvoidFreeze2_) and roll it as a suffix: with both flags the
// line is the bench's prefix, and its header must not call it a suffix. It
// has no side, with both flags as with either, and with both its header
// still names both kinds (#668).
void ItemTest::copiedTextGivesACraftedAndFracturedLineNoWrongSide()
{
    const auto data = realAffixes();
    const auto boots = [&data](const char *flags) {
        const QByteArray mods
            = QByteArray(R"json([{"description": "80% chance to Avoid being Frozen", "flags": )json")
              + flags + "}]";
        return makeRareItem(*data, "Iron Greaves", mods.constData());
    };
    LogCapture log(spdlog::level::warn);
    const Item both = boots(R"json({"crafted": true, "fractured": true})json");
    const QStringList logged = LogCapture::withLevels(log.take());
    QCOMPARE(sectionWith(both, "80% chance to Avoid being Frozen"),
             QString("{ Fractured Master Crafted Modifier }\n"
                     "80% chance to Avoid being Frozen"));
    QCOMPARE(logged, QStringList());
    QCOMPARE(sectionWith(boots(R"json({"fractured": true})json"),
                         "80% chance to Avoid being Frozen"),
             QString("{ Fractured Modifier }\n"
                     "80% chance to Avoid being Frozen"));
    QCOMPARE(sectionWith(boots(R"json({"crafted": true})json"), "80% chance to Avoid being Frozen"),
             QString("{ Master Crafted Modifier }\n"
                     "80% chance to Avoid being Frozen"));
}

// One of these records with fields of the item added or replaced, as the
// API names them.
static Item withFields(const char *record, const QJsonObject &fields)
{
    QJsonObject item = QJsonDocument::fromJson(record).object();
    for (auto field = fields.begin(); field != fields.end(); ++field) {
        item.insert(field.key(), field.value());
    }
    return makeTestItem(emptyGameData(),
                        QJsonDocument(item).toJson().constData(),
                        makeTestStashLocation());
}

// One of these records with other nodes of its tree allocated than the game
// sent: these, in whatever order they are named, and no others.
// `without_tier` names nodes to take the tier from, and `fields` are fields
// of the item to add or replace. Nothing else of the record changes: unless
// `fields` names it, `crucibleMods` still lists the lines of the nodes the
// real item has allocated. A node's stat lines are written from the node,
// and only a node that has none takes a line of that list. The item is
// built from `game_data`.
static Item withCrucibleNodesAllocated(const char *record,
                                       const QStringList &allocated,
                                       const QStringList &without_tier = {},
                                       const QJsonObject &fields = {},
                                       const GameData &game_data = emptyGameData())
{
    QJsonObject item = QJsonDocument::fromJson(record).object();
    for (auto field = fields.begin(); field != fields.end(); ++field) {
        item.insert(field.key(), field.value());
    }
    QJsonObject crucible = item.value("crucible").toObject();
    QJsonObject nodes = crucible.value("nodes").toObject();
    for (const QString &key : nodes.keys()) {
        QJsonObject node = nodes.value(key).toObject();
        node.remove("allocated");
        if (allocated.contains(key)) {
            node.insert("allocated", true);
        }
        if (without_tier.contains(key)) {
            node.remove("tier");
        }
        nodes.insert(key, node);
    }
    crucible.insert("nodes", nodes);
    item.insert("crucible", crucible);
    return makeTestItem(game_data,
                        QJsonDocument(item).toJson().constData(),
                        makeTestStashLocation());
}

// #666: the game's copy of an item ends with the allocated nodes of its
// crucible tree, in a section of their own: each node under a header that
// names its tier, with all of the node's stat lines. Both texts are the
// game's own for the item, less what the API does not send (a header's tags,
// a roll's range) and less the first line, the item's class, which needs
// the game data. The wand's two unique mods stand in the API's order, the
// reverse of the game's, and its flavour text, which the game writes between
// the mods and the crucible section, is not written.
//
// The maul's tree has ten nodes and one of them allocated: the others add
// nothing. The wand's `crucibleMods` lists the four lines of its two nodes
// in an order that takes them apart (first, third, second, fourth), so the
// section is written from the nodes, which keep each node's lines together.
void ItemTest::copiedTextWritesTheAllocatedCrucibleNodes()
{
    const Item maul = makeTestItem(emptyGameData(), kCrucibleMaul, makeTestStashLocation());
    QCOMPARE(maul.GameText(),
             QString("Rarity: Normal\n"
                     "Spiny Maul\n"
                     "--------\n"
                     "Two Handed Mace\n"
                     "Physical Damage: 55-103\n"
                     "Elemental Damage: 1-29 (augmented)\n"
                     "Critical Strike Chance: 5.00%\n"
                     "Attacks per Second: 1.25\n"
                     "Weapon Range: 1.3 metres\n"
                     "--------\n"
                     "Requirements:\n"
                     "Level: 48\n"
                     "Str: 155\n"
                     "--------\n"
                     "Sockets: R-R-R R-R R \n"
                     "--------\n"
                     "Item Level: 83\n"
                     "--------\n"
                     "{ Implicit Modifier }\n"
                     "30% increased Stun Duration on Enemies\n"
                     "--------\n"
                     "{ Allocated Crucible Passive Skill (Tier: 2) }\n"
                     "Adds 1 to 29 Lightning Damage"));

    const Item wand = makeTestItem(emptyGameData(), kCrucibleWand, makeTestStashLocation());
    QCOMPARE(wand.GameText(),
             QString("Rarity: Unique\n"
                     "Obliteration\n"
                     "Imbued Wand\n"
                     "--------\n"
                     "Wand\n"
                     "Physical Damage: 27-50\n"
                     "Critical Strike Chance: 8.00%\n"
                     "Attacks per Second: 1.60\n"
                     "--------\n"
                     "Requirements:\n"
                     "Level: 59\n"
                     "Int: 188\n"
                     "--------\n"
                     "Sockets: B-B \n"
                     "--------\n"
                     "Item Level: 84\n"
                     "--------\n"
                     "{ Implicit Modifier }\n"
                     "33% increased Spell Damage\n"
                     "--------\n"
                     "{ Unique Modifier }\n"
                     "Gain 40% of Physical Damage as Extra Chaos Damage\n"
                     "{ Unique Modifier }\n"
                     "Enemies you Kill have a 20% chance to Explode, dealing a quarter of their "
                     "maximum Life as Chaos Damage\n"
                     "--------\n"
                     "{ Allocated Crucible Passive Skill (Tier: 3) }\n"
                     "13% increased Spell Damage\n"
                     "10% increased maximum Mana\n"
                     "{ Allocated Crucible Passive Skill (Tier: 2) }\n"
                     "+50% to Critical Strike Multiplier for Spell Damage\n"
                     "-2% to Spell Critical Strike Chance"));
}

// The API sends a tree's nodes as a dictionary, which has no order, under
// the nodes' numbers. The wand's two allocated nodes are 0 and 2, and the
// game writes them in that order; so the nodes are written by their number,
// as numbers: 10 comes after 6, not after 1. (A node's number grows with its
// `orbit`, the column it stands in, in every tree seen, so the wand does not
// say which of the two the game goes by.) The maul with a whole path through
// its tree allocated, the path its nodes' `out` lists give: 0, 1, 3, 6, 10.
void ItemTest::copiedTextOrdersCrucibleNodesByTheirNumber()
{
    const Item maul = withCrucibleNodesAllocated(kCrucibleMaul, {"10", "6", "3", "1", "0"});
    QCOMPARE(sectionWith(maul, "Adds 1 to 29 Lightning Damage"),
             QString("{ Allocated Crucible Passive Skill (Tier: 2) }\n"
                     "Adds 1 to 29 Lightning Damage\n"
                     "{ Allocated Crucible Passive Skill (Tier: 2) }\n"
                     "9% increased Attack Speed\n"
                     "{ Allocated Crucible Passive Skill (Tier: 2) }\n"
                     "50% increased Bleeding Duration\n"
                     "40% increased Bleed Duration on you\n"
                     "{ Allocated Crucible Passive Skill (Tier: 2) }\n"
                     "+120 to Intelligence\n"
                     "Gain no inherent bonuses from Intelligence\n"
                     "{ Allocated Crucible Passive Skill (Tier: 1) }\n"
                     "Knockback direction is reversed with Cyclone and Holy Sweep\n"
                     "Knock Enemies Back on hit with Cyclone and Holy Sweep"));
}

// The bow's crucible section as the game copied it, less what the API does
// not send: the words "— Unscalable Value" after the support gem's line, and
// the reminder line in brackets under the third node.
static const char *const kCrucibleBowSection
    = "{ Allocated Crucible Passive Skill (Tier: 3) }\n"
      "Adds 7 to 16 Physical Damage\n"
      "{ Allocated Crucible Passive Skill (Tier: 2) }\n"
      "+12% to Quality\n"
      "{ Allocated Crucible Passive Skill (Tier: 2) }\n"
      "30% reduced Attribute Requirements\n"
      "{ Allocated Crucible Passive Skill (Tier: 1) }\n"
      "Socketed Gems are Supported by Level 10 Iron Grip Support";

// A node that gives a support gem is written like any other: its own header
// with its tier, and its line under it. The API sends such a node with no
// stat lines (`"stats": []`) and its line in `crucibleMods`, where it is the
// one that no allocated node's stat lines account for, with the game's
// markup in it. The bow's `crucibleMods` has that line first and the node
// that gives it is the last of four, so the line is found by what the other
// nodes leave over, not by its place. The bow has no flavour text, and the
// section follows its mods.
void ItemTest::copiedTextWritesACrucibleSupportNodeWithItsLine()
{
    const Item bow = makeTestItem(emptyGameData(), kCrucibleBow, makeTestStashLocation());
    QVERIFY2(bow.GameText().endsWith(QString("{ Explicit Modifier }\n"
                                             "53% increased Elemental Damage with Attack Skills\n"
                                             "--------\n")
                                     + kCrucibleBowSection),
             qPrintable(bow.GameText()));
}

// The staff's only allocated node is one that gives a support gem, so its
// `crucibleMods` is that node's line alone. Three more nodes of its tree
// give one and are not allocated: they take no line and have no header. The
// end of the game's copy, less "— Unscalable Value" and less the staff's
// flavour text, which the game writes between the mods and this section.
void ItemTest::copiedTextWritesATreeWhoseOnlyNodeIsASupportNode()
{
    const Item staff = makeTestItem(emptyGameData(), kCrucibleStaff, makeTestStashLocation());
    QVERIFY2(staff.GameText().endsWith(
                 "{ Unique Modifier }\n"
                 "Has a Crucible Passive Skill Tree with only Support Passive Skills\n"
                 "Crucible Passive Skill Tree is removed if this Modifier is removed\n"
                 "--------\n"
                 "{ Allocated Crucible Passive Skill (Tier: 1) }\n"
                 "Socketed Gems are Supported by Level 30 Unleash Support"),
             qPrintable(staff.GameText()));
    QCOMPARE(staff.GameText().count("Allocated Crucible Passive Skill"), 1);
}

// No copy shows an item with two such nodes allocated, and no item read has
// them, so what is written then is a guess: the nodes without stat lines,
// in the order of their numbers, take the lines that no node accounts for,
// in the order `crucibleMods` has them, one each. The staff's tree with its
// first two nodes allocated, which both give a support gem, and the two
// support gem lines seen.
void ItemTest::copiedTextPairsCrucibleSupportNodesAndLinesInOrder()
{
    const QString unleash
        = "Socketed Gems are Supported by Level 30 [SupportUnleash::30|Unleash Support]";
    const QString iron_grip
        = "Socketed Gems are Supported by Level 10 [SupportIronGrip::10|Iron Grip Support]";
    const auto section = [](const QStringList &allocated, const QStringList &crucible_mods) {
        const Item staff = withCrucibleNodesAllocated(kCrucibleStaff,
                                                      allocated,
                                                      {},
                                                      {{"crucibleMods",
                                                        QJsonArray::fromStringList(crucible_mods)}});
        return staff.GameText().split("\n--------\n").last();
    };
    QCOMPARE(section({"1", "0"}, {unleash, iron_grip}),
             QString("{ Allocated Crucible Passive Skill (Tier: 1) }\n"
                     "Socketed Gems are Supported by Level 30 Unleash Support\n"
                     "{ Allocated Crucible Passive Skill (Tier: 1) }\n"
                     "Socketed Gems are Supported by Level 10 Iron Grip Support"));
    QCOMPARE(section({"1", "0"}, {iron_grip, unleash}),
             QString("{ Allocated Crucible Passive Skill (Tier: 1) }\n"
                     "Socketed Gems are Supported by Level 10 Iron Grip Support\n"
                     "{ Allocated Crucible Passive Skill (Tier: 1) }\n"
                     "Socketed Gems are Supported by Level 30 Unleash Support"));

    // A node no line is left for has no header, since nothing would stand
    // under it; a line no node is left for is not written, since nothing
    // says whose it is.
    QCOMPARE(section({"1", "0"}, {unleash}),
             QString("{ Allocated Crucible Passive Skill (Tier: 1) }\n"
                     "Socketed Gems are Supported by Level 30 Unleash Support"));
    QCOMPARE(section({"0"}, {unleash, iron_grip}),
             QString("{ Allocated Crucible Passive Skill (Tier: 1) }\n"
                     "Socketed Gems are Supported by Level 30 Unleash Support"));
}

// Nothing is written for a node that is not allocated, and no header stands
// over nothing. A tree none of whose nodes is allocated adds no section. A
// node that gives a support gem has no stat lines in the tree (the maul's
// node 8): allocated on an item whose `crucibleMods` has no line left for
// it, it is left out, and the nodes before it are written. And a line of
// `crucibleMods` that no allocated node accounts for is not written where
// no such node takes it, since nothing says whose it is: the wand's list
// with only its first node allocated still has the two lines of the other.
void ItemTest::copiedTextWritesNoCrucibleNodeWithoutLines()
{
    const Item none = withCrucibleNodesAllocated(kCrucibleMaul, {});
    QVERIFY2(none.GameText().endsWith("--------\n"
                                      "{ Implicit Modifier }\n"
                                      "30% increased Stun Duration on Enemies"),
             qPrintable(none.GameText()));
    QVERIFY2(!none.GameText().contains("Crucible"), qPrintable(none.GameText()));

    const Item support = withCrucibleNodesAllocated(kCrucibleMaul, {"0", "1", "4", "8"});
    QCOMPARE(sectionWith(support, "Adds 1 to 29 Lightning Damage"),
             QString("{ Allocated Crucible Passive Skill (Tier: 2) }\n"
                     "Adds 1 to 29 Lightning Damage\n"
                     "{ Allocated Crucible Passive Skill (Tier: 2) }\n"
                     "9% increased Attack Speed\n"
                     "{ Allocated Crucible Passive Skill (Tier: 1) }\n"
                     "15% reduced Enemy Stun Threshold with this Weapon\n"
                     "20% chance to gain an Endurance Charge when you Stun an Enemy with a Melee "
                     "Hit"));
    QVERIFY2(support.GameText().endsWith("with a Melee Hit"), qPrintable(support.GameText()));

    const Item first = withCrucibleNodesAllocated(kCrucibleWand, {"0"});
    QVERIFY2(first.GameText().endsWith("--------\n"
                                       "{ Allocated Crucible Passive Skill (Tier: 3) }\n"
                                       "13% increased Spell Damage\n"
                                       "10% increased maximum Mana"),
             qPrintable(first.GameText()));
}

// A node's stat line can carry the game's markup, as any mod line can (#391,
// #420): node 6 of the wand's tree names [Onslaught]. The line is written as
// the game shows it.
void ItemTest::copiedTextReadsMarkupInACrucibleLine()
{
    const Item wand = withCrucibleNodesAllocated(kCrucibleWand, {"0", "1", "3", "6"});
    QCOMPARE(sectionWith(wand, "13% increased Spell Damage"),
             QString("{ Allocated Crucible Passive Skill (Tier: 3) }\n"
                     "13% increased Spell Damage\n"
                     "10% increased maximum Mana\n"
                     "{ Allocated Crucible Passive Skill (Tier: 2) }\n"
                     "+12% to Quality\n"
                     "{ Allocated Crucible Passive Skill (Tier: 1) }\n"
                     "25% increased Projectile Speed\n"
                     "15% reduced Projectile Damage\n"
                     "{ Allocated Crucible Passive Skill (Tier: 1) }\n"
                     "20% increased Effect of Onslaught on you\n"
                     "Buffs on you expire 10% faster"));
}

// The API's reference makes a node's tier optional (`?uint`). Every node
// seen has one. A header says nothing the API did not send, so a node
// without a tier would have the header without one, which Path of Building
// reads as it reads the other: by its first words.
void ItemTest::copiedTextNamesNoTierTheApiDoesNotSend()
{
    const Item wand = withCrucibleNodesAllocated(kCrucibleWand, {"0", "2"}, {"2"});
    QCOMPARE(sectionWith(wand, "13% increased Spell Damage"),
             QString("{ Allocated Crucible Passive Skill (Tier: 3) }\n"
                     "13% increased Spell Damage\n"
                     "10% increased maximum Mana\n"
                     "{ Allocated Crucible Passive Skill }\n"
                     "+50% to Critical Strike Multiplier for Spell Damage\n"
                     "-2% to Spell Critical Strike Chance"));
}

// The crucible section is the last: an influence line stands before it, in
// a section of its own as on any item. The end of the game's copy of the
// axe, less the reminder line in brackets under its third node, which the
// API does not send. The mod above the influence line is the last the API
// sends; the game's copy has the axe's mods in another order (#551).
void ItemTest::copiedTextWritesTheCrucibleSectionAfterAnInfluence()
{
    const Item axe = makeTestItem(emptyGameData(), kCrucibleAxe, makeTestStashLocation());
    QVERIFY2(axe.GameText().endsWith("{ Master Crafted Modifier }\n"
                                     "20% chance to Impale Enemies on Hit with Attacks\n"
                                     "--------\n"
                                     "Redeemer Item\n"
                                     "--------\n"
                                     "{ Allocated Crucible Passive Skill (Tier: 3) }\n"
                                     "Adds 3 to 58 Lightning Damage\n"
                                     "{ Allocated Crucible Passive Skill (Tier: 3) }\n"
                                     "+0.8% to Critical Strike Chance\n"
                                     "{ Allocated Crucible Passive Skill (Tier: 1) }\n"
                                     "+0.2 metres to Weapon Range"),
             qPrintable(axe.GameText()));
}

// What no copy shows: the section beside the other lines an item can end
// with. It is taken to be the last there too, after "Mirrored", "Corrupted",
// "Fractured Item" and a foil's line, and the note is the last thing
// written, as on any item. An eldritch influence line has no section of its
// own: it is appended to the last section written before it
// (copiedTextPlacesInfluencesAsTheGameDoes), which is never the crucible
// section, so the line stands where it does on an item without a tree. The
// items are the bow and the staff with fields added, as the API names them;
// neither exists like that.
void ItemTest::copiedTextWritesTheCrucibleSectionLastButForTheNote()
{
    const Item searing = withFields(kCrucibleBow, {{"searing", true}});
    QVERIFY2(searing.GameText().endsWith(
                 QString("{ Explicit Modifier }\n"
                         "53% increased Elemental Damage with Attack Skills\n"
                         "Searing Exarch Item\n"
                         "--------\n")
                 + kCrucibleBowSection),
             qPrintable(searing.GameText()));

    const Item ended = withFields(kCrucibleBow,
                                  {{"duplicated", true},
                                   {"corrupted", true},
                                   {"fractured", true},
                                   {"tangled", true},
                                   {"note", "~price 5 chaos"}});
    QVERIFY2(ended.GameText().endsWith(QString("{ Explicit Modifier }\n"
                                               "53% increased Elemental Damage with Attack Skills\n"
                                               "--------\n"
                                               "Mirrored\n"
                                               "--------\n"
                                               "Corrupted\n"
                                               "--------\n"
                                               "Fractured Item\n"
                                               "Eater of Worlds Item\n"
                                               "--------\n")
                                       + kCrucibleBowSection
                                       + "\n"
                                         "--------\n"
                                         "Note: ~price 5 chaos"),
             qPrintable(ended.GameText()));

    const Item foil = withFields(kCrucibleStaff,
                                 {{"frameType", 10},
                                  {"frameTypeId", "SupporterFoil"},
                                  {"foilVariation", 7},
                                  {"isRelic", true}});
    QVERIFY2(foil.GameText().endsWith("--------\n"
                                      "Foil Unique (Celestial Quartz)\n"
                                      "--------\n"
                                      "{ Allocated Crucible Passive Skill (Tier: 1) }\n"
                                      "Socketed Gems are Supported by Level 30 Unleash Support"),
             qPrintable(foil.GameText()));
}

// The lines of an item's crucible section, in their order.
static QStringList crucibleLines(const Item &item)
{
    const auto section = item.text_mods().find("crucibleMods");
    if (section == item.text_mods().end()) {
        return {"the item has no crucible section"};
    }
    return QStringList(section->second.begin(), section->second.end());
}

// The game data's entries for the lines these tests name, each whole as
// stat_translations.min.json has it (game version 3.30.0.6), but for the
// reminder texts.
static std::shared_ptr<const GameData> crucibleStatTranslations()
{
    return statTranslations(R"json([
        {"English":[{"condition":[{"min":1}],"format":["#"],"index_handlers":[[]],
                     "string":"{0}% increased Spell Damage"},
                    {"condition":[{"max":-1}],"format":["#"],"index_handlers":[["negate"]],
                     "string":"{0}% reduced Spell Damage"}],
         "ids":["spell_damage_+%"]},
        {"English":[{"condition":[{"min":1}],"format":["#"],"index_handlers":[[]],
                     "string":"{0}% increased maximum Mana"},
                    {"condition":[{"max":-1}],"format":["#"],"index_handlers":[["negate"]],
                     "string":"{0}% reduced maximum Mana"}],
         "ids":["maximum_mana_+%"]},
        {"English":[{"condition":[{}],"format":["+#"],"index_handlers":[[]],
                     "string":"{0}% to Critical Strike Multiplier for Spell Damage"}],
         "ids":["base_spell_critical_strike_multiplier_+"]},
        {"English":[{"condition":[{}],"format":["+#"],"index_handlers":[["divide_by_one_hundred"]],
                     "string":"{0}% to Spell Critical Strike Chance"}],
         "ids":["spell_additional_critical_strike_chance_permyriad"]},
        {"English":[{"condition":[{}],"format":["+#"],"index_handlers":[[]],
                     "string":"{0}% to Quality"}],
         "ids":["local_item_quality_+"]},
        {"English":[{"condition":[{"min":1}],"format":["#"],"index_handlers":[[]],
                     "string":"{0}% increased Attack Speed"},
                    {"condition":[{"max":-1}],"format":["#"],"index_handlers":[["negate"]],
                     "string":"{0}% reduced Attack Speed"}],
         "ids":["local_attack_speed_+%"]}
    ])json");
}

// #675: the lines of the allocated nodes of a crucible tree are one of the
// sections of the item's mod lines, "crucibleMods", beside the implicit, the
// explicit and the others: the tooltip shows a section, and the mod table is
// made of the lines of all of them. They stand in the order of the nodes,
// each node's lines together, as the game's copy of the item has them
// (#666); the API's `crucibleMods` has the wand's four in another order and
// the bow's support line first. The line of a node that gives a support gem
// is one of them, with the game's markup read as text.
//
// Nothing is there of a node that is not allocated: the maul's tree has ten
// nodes and the item one line, the staff's has four nodes that give a
// support gem and the item one such line. An item without a tree has the
// section with no line, as it has every section, and so has a tree none of
// whose nodes is allocated.
void ItemTest::allocatedCrucibleLinesAreASectionOfTheItem()
{
    const Item bow = makeTestItem(emptyGameData(), kCrucibleBow, makeTestStashLocation());
    QCOMPARE(crucibleLines(bow),
             QStringList({"Adds 7 to 16 Physical Damage",
                          "+12% to Quality",
                          "30% reduced Attribute Requirements",
                          "Socketed Gems are Supported by Level 10 Iron Grip Support"}));
    // They are the bow's lines once: its four explicit mods are as they were.
    QCOMPARE(bow.text_mods().at("explicitMods"),
             ItemMods({"75% increased Physical Damage",
                       "+8% to Fire Resistance",
                       "Grants 5 Life per Enemy Hit",
                       "53% increased Elemental Damage with Attack Skills"}));

    const Item staff = makeTestItem(emptyGameData(), kCrucibleStaff, makeTestStashLocation());
    QCOMPARE(crucibleLines(staff),
             QStringList({"Socketed Gems are Supported by Level 30 Unleash Support"}));

    const Item wand = makeTestItem(emptyGameData(), kCrucibleWand, makeTestStashLocation());
    QCOMPARE(crucibleLines(wand),
             QStringList({"13% increased Spell Damage",
                          "10% increased maximum Mana",
                          "+50% to Critical Strike Multiplier for Spell Damage",
                          "-2% to Spell Critical Strike Chance"}));

    const Item maul = makeTestItem(emptyGameData(), kCrucibleMaul, makeTestStashLocation());
    QCOMPARE(crucibleLines(maul), QStringList({"Adds 1 to 29 Lightning Damage"}));

    QCOMPARE(crucibleLines(withCrucibleNodesAllocated(kCrucibleMaul, {})), QStringList());
    QCOMPARE(crucibleLines(*makeItem("no-tree", "")), QStringList());

    // The copied text still writes each node's lines under its header: the
    // wand's two nodes of two lines each, the second without a tier.
    QCOMPARE(sectionWith(withCrucibleNodesAllocated(kCrucibleWand, {"0", "2"}, {"2"}),
                         "13% increased Spell Damage"),
             QString("{ Allocated Crucible Passive Skill (Tier: 3) }\n"
                     "13% increased Spell Damage\n"
                     "10% increased maximum Mana\n"
                     "{ Allocated Crucible Passive Skill }\n"
                     "+50% to Critical Strike Multiplier for Spell Damage\n"
                     "-2% to Spell Critical Strike Chance"));
}

// #675: a crucible line is in the mod table under its mod name, as a line of
// any other section is, and the same mod in another section adds to it
// (#262): the wand has `33% increased Spell Damage` as its implicit and
// `13% increased Spell Damage` on an allocated node, and its value for that
// mod is 46. A negative line keeps its sign. The line of a node that is not
// allocated is not in the table: the wand's node 1, `+12% to Quality`.
void ItemTest::aCrucibleLineIsSummedWithTheSameModElsewhere()
{
    const auto data = crucibleStatTranslations();
    const Item wand = makeTestItem(*data, kCrucibleWand, makeTestStashLocation());
    const ModTable &table = wand.mod_table();

    QVERIFY(table.contains("#% increased Spell Damage"));
    QCOMPARE(table.at("#% increased Spell Damage"), 46.0);
    QVERIFY(table.contains("#% increased maximum Mana"));
    QCOMPARE(table.at("#% increased maximum Mana"), 10.0);
    QVERIFY(table.contains("+#% to Critical Strike Multiplier for Spell Damage"));
    QCOMPARE(table.at("+#% to Critical Strike Multiplier for Spell Damage"), 50.0);
    QVERIFY(table.contains("+#% to Spell Critical Strike Chance"));
    QCOMPARE(table.at("+#% to Spell Critical Strike Chance"), -2.0);
    QVERIFY(!table.contains("+#% to Quality"));

    // With node 1 allocated in place of node 2, the line is there.
    const Item quality = withCrucibleNodesAllocated(kCrucibleWand, {"0", "1"}, {}, {}, *data);
    QVERIFY(quality.mod_table().contains("+#% to Quality"));
    QCOMPARE(quality.mod_table().at("+#% to Quality"), 12.0);
    QVERIFY(!quality.mod_table().contains("+#% to Spell Critical Strike Chance"));
}

// #675: a pseudo-mod sums the lines of every section (pseudomods.h), and a
// crucible line is one of them. No allocated node of the five items feeds a
// pseudo-mod, so the axe's tree has its node 2 allocated here in place of
// nodes 1 and 3: `30% increased Attack Speed`, beside the axe's own explicit
// `19% increased Attack Speed`. As the game sent it, the axe's total is 19.
void ItemTest::crucibleLinesFeedThePseudoMods()
{
    const auto data = crucibleStatTranslations();
    const Item axe = makeTestItem(*data, kCrucibleAxe, makeTestStashLocation());
    QCOMPARE(axe.mod_table().at("#% increased Attack Speed"), 19.0);
    QCOMPARE(axe.mod_table().at("+#% total Attack Speed"), 19.0);

    const Item faster = withCrucibleNodesAllocated(kCrucibleAxe, {"0", "2"}, {}, {}, *data);
    QCOMPARE(crucibleLines(faster),
             QStringList({"Adds 3 to 58 Lightning Damage",
                          "30% increased Attack Speed",
                          "20% less Global Damage"}));
    QCOMPARE(faster.mod_table().at("#% increased Attack Speed"), 49.0);
    QCOMPARE(faster.mod_table().at("+#% total Attack Speed"), 49.0);
}

// #675: the Mods filter's list offers the name of a crucible line as it
// offers any other line's. A line the game data has no name for is offered
// under its own text (#429): the support line of the bow's fourth node, for
// which the game data has only a placeholder where the gem is named (#430).
// And an item counts for the names of its crucible lines, which orders the
// list (#541): the maul with its node 1 allocated has
// `9% increased Attack Speed` from that node alone, and brings that name
// before the shorter one that no item has. It counts for the pseudo-mod the
// line feeds as well, which is the shortest of the three and stays first.
void ItemTest::theModsFilterOffersTheNameOfACrucibleLine()
{
    const auto data = crucibleStatTranslations();
    const QString support = "Socketed Gems are Supported by Level # Iron Grip Support";
    const auto bow = std::make_shared<Item>(
        makeTestItem(*data, kCrucibleBow, makeTestStashLocation()));
    QVERIFY(bow->mod_table().contains(support));
    QCOMPARE(bow->mod_table().at(support), 10.0);
    QVERIFY(std::ranges::contains(bow->own_text_mods(), support));

    ModNameList names;
    names.SetGameData(*data);
    QVERIFY(!names.contains(support));
    names.AddOwnTextNames({bow});
    QVERIFY(names.contains(support));
    QCOMPARE(names.Matches("iron grip", 50), QStringList({support}));

    const QStringList uncounted = {"+#% total Attack Speed",
                                   "#% reduced Attack Speed",
                                   "#% increased Attack Speed"};
    QCOMPARE(names.Matches("attack speed", 50), uncounted);
    const auto maul = std::make_shared<Item>(
        withCrucibleNodesAllocated(kCrucibleMaul, {"0", "1"}, {}, {}, *data));
    names.CountItems({bow, maul});
    QCOMPARE(names.Matches("attack speed", 50),
             QStringList({"+#% total Attack Speed",
                          "#% increased Attack Speed",
                          "#% reduced Attack Speed"}));
}

// #264: the rule's two parts against the game's own class list, so a
// renamed or added class fails here instead of silently changing what can
// be copied: every listed flask and jewel id exists, the classes with
// influence tags are exactly the gear measured for 3.29.3.6, and nothing
// else is accepted.
void ItemTest::pathOfBuildingClassesMatchGameData()
{
    const auto data = realItemClasses();

    const QJsonObject classes = QJsonDocument::fromJson(readRepoeFixture("item_classes.min.json"))
                                    .object();
    QVERIFY(!classes.isEmpty());

    for (const QString &id : PathOfBuildingNonGearClassIds()) {
        QVERIFY2(classes.contains(id), qPrintable(id));
    }

    const QSet<QString> gear{"Amulet",
                             "Belt",
                             "Body Armour",
                             "Boots",
                             "Bow",
                             "Claw",
                             "Dagger",
                             "Gloves",
                             "Helmet",
                             "One Hand Axe",
                             "One Hand Mace",
                             "One Hand Sword",
                             "Quiver",
                             "Ring",
                             "Rune Dagger",
                             "Sceptre",
                             "Shield",
                             "Staff",
                             "Thrusting One Hand Sword",
                             "Two Hand Axe",
                             "Two Hand Mace",
                             "Two Hand Sword",
                             "Wand",
                             "Warstaff"};
    QSet<QString> withInfluenceTags;
    for (auto it = classes.begin(); it != classes.end(); ++it) {
        if (it.value().toObject().contains("influence_tags")) {
            withInfluenceTags.insert(it.key());
        }
        const bool expected = gear.contains(it.key())
                              || PathOfBuildingNonGearClassIds().contains(it.key());
        QVERIFY2(data->IsPathOfBuildingItemClass(it.key()) == expected, qPrintable(it.key()));
    }
    QCOMPARE(withInfluenceTags, gear);
}

// #265: a line that matches no template but whose rewritten text is a
// pseudo-mod source feeds that pseudo-mod only if a value can be read from
// it. A pseudo-mod must not become present with a value of 0 because the
// read failed. The catalogue here holds no translations, so the source is
// not a template name; the line's literal "#" makes the read fail.
void ItemTest::pseudoModNeedsAValue()
{
    const auto data = GameData::Build({});

    ModTable table;
    AddModToTable(*data, "+#% to Cold Resistance", table);
    QVERIFY(!table.contains("+#% total to Cold Resistance"));

    // The same source with a number still feeds the pseudo-mod.
    AddModToTable(*data, "+15% to Cold Resistance", table);
    QCOMPARE(table.at("+#% total to Cold Resistance"), 15.0);
}

// An item whose one explicit mod carries `flags`, as the API writes them. A
// line of more than one kind is something the code assumes the game does not
// send, and building the item reports it (probe_flags, item.cpp). The one
// pair it knows the game to send is fractured with crafted (#668).
static void buildItemWithFlags(const QString &flags)
{
    makeItem("flagged",
             QString(R"json(,
        "explicitMods": [{"description": "+30 to maximum Life", "flags": {%1}}]
    )json")
                 .arg(flags));
}

// What building items said about their modifiers since the last take, one
// report on a line.
static QString modifierReports(LogCapture &log)
{
    return LogCapture::withLevels(log.take()).filter("Modifier on ").join('\n');
}

// #560: a report that can repeat for every item of an account is made at
// warning the first time in the process and at debug afterwards. The process
// here is the suite's, so this test and the next each give their items flags
// that no other test of the suite does.
void ItemTest::aRepeatedReportIsAtWarningOnceAndThenAtDebug()
{
    const QString said = "Modifier on Test Item is explicit mutated+crafted: +30 to maximum Life";
    LogCapture log(spdlog::level::debug);
    const char *flags = R"("mutated": true, "crafted": true)";

    buildItemWithFlags(flags);
    QCOMPARE(modifierReports(log), "[warning] " + said + " (further occurrences at debug)");
    buildItemWithFlags(flags);
    buildItemWithFlags(flags);
    QCOMPARE(modifierReports(log), "[debug] " + said + "\n[debug] " + said);
}

// #560: while an Item::ReportEveryOccurrence lives, every item says at
// warning what is reported about it, and says nothing of later occurrences.
// What is reported meanwhile is not counted: once none lives, the next
// report is the process's first.
void ItemTest::everyOccurrenceIsAtWarningWhileAskedFor()
{
    const QString said = "Modifier on Test Item is explicit fractured+mutated: +30 to maximum Life";
    LogCapture log(spdlog::level::debug);
    const char *flags = R"("fractured": true, "mutated": true)";
    {
        const Item::ReportEveryOccurrence every_occurrence;
        buildItemWithFlags(flags);
        buildItemWithFlags(flags);
        QCOMPARE(modifierReports(log), "[warning] " + said + "\n[warning] " + said);
        {
            const Item::ReportEveryOccurrence another;
            buildItemWithFlags(flags);
        }
        // One of the two has gone, and one lives.
        buildItemWithFlags(flags);
        QCOMPARE(modifierReports(log), "[warning] " + said + "\n[warning] " + said);
    }
    buildItemWithFlags(flags);
    buildItemWithFlags(flags);
    QCOMPARE(modifierReports(log),
             "[warning] " + said + " (further occurrences at debug)\n[debug] " + said);
}

// #668: an explicit line that is fractured and crafted, and nothing else, is
// a pair the game sends, and building the item says nothing of it. With a
// third kind the line is reported as any line of several kinds is, and so is
// an implicit line with the two: an implicit is not expected to be either.
// Every report is asked for, so that none here is the process's first.
void ItemTest::aLineCraftedAndFracturedIsReportedOnlyWithMore()
{
    const Item::ReportEveryOccurrence every_occurrence;
    LogCapture log(spdlog::level::debug);

    buildItemWithFlags(R"("fractured": true, "crafted": true)");
    QCOMPARE(modifierReports(log), QString());

    buildItemWithFlags(R"("fractured": true, "crafted": true, "desecrated": true)");
    QCOMPARE(modifierReports(log),
             QString("[warning] Modifier on Test Item is explicit fractured+crafted+desecrated: "
                     "+30 to maximum Life"));

    makeItem("flagged", R"json(,
        "implicitMods": [
            {"description": "+30 to maximum Life", "flags": {"fractured": true, "crafted": true}}
        ]
    )json");
    QCOMPARE(modifierReports(log),
             QString("[warning] Modifier on Test Item is implicit fractured+crafted: "
                     "+30 to maximum Life"));
}

ACQ_TEST_GUILESS_MAIN(ItemTest)

#include "tst_item.moc"
