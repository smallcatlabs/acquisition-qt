// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include <QTest>

#include "gamedata.h"
#include "pseudomods.h"
#include "testsuite.h"

// #296: the game data is a value built from the files' bytes alone, so two
// can be held at once and each answers from its own files; a file that
// cannot be read leaves its own tables empty and is named in errors().
class GameDataTest : public QObject
{
    Q_OBJECT

private slots:
    void twoValuesFromDifferentFilesAnswerDifferently();
    void aFileThatCannotBeParsedLeavesOnlyItsOwnTablesEmpty();
    void noFilesGiveOnlyThePseudoMods();
    void aDefaultValueHoldsNothing();
};

namespace {

    // Shaped as RePoE writes them (tests/fixtures/repoe), cut to one entry
    // or two.
    GameDataFiles ringsFiles()
    {
        return {
            .item_classes = R"json({
                "Ring":{"category":"Ring","category_id":"Ring","name":"Rings",
                        "influence_tags":["shaper"]},
                "LifeFlask":{"category":"Flask","category_id":"Flask","name":"Life Flasks"}})json",
            .base_items = R"json({
                "Metadata/Items/Rings/Ring4":{"item_class":"Ring","name":"Gold Ring",
                                              "release_state":"released"},
                "Metadata/Items/Flasks/FlaskLife1":{"item_class":"LifeFlask",
                                                   "name":"Small Life Flask",
                                                   "release_state":"released"}})json",
            .stat_translations = {R"json([
                {"English":[{"condition":[{}],"format":["#"],"index_handlers":[[]],
                             "string":"{0}% increased Rarity of Items found"}],
                 "ids":["item_found_rarity_+%"]}])json"},
        };
    }

    GameDataFiles amuletsFiles()
    {
        return {
            .item_classes = R"json({
                "Amulet":{"category":"Amulet","category_id":"Amulet","name":"Amulets"}})json",
            .base_items = R"json({
                "Metadata/Items/Amulets/Amulet1":{"item_class":"Amulet","name":"Coral Amulet",
                                                  "release_state":"released"},
                "Metadata/Items/Rings/Ring4":{"item_class":"Amulet","name":"Gold Ring",
                                              "release_state":"released"}})json",
            .stat_translations = {R"json([
                {"English":[{"condition":[{}],"format":["+#"],"index_handlers":[[]],
                             "string":"{0} to maximum Life"}],
                 "ids":["base_maximum_life"]}])json"},
        };
    }

    QString aPseudoMod()
    {
        return PseudoModManager::SUMMING_MODS.begin()->first;
    }

} // namespace

void GameDataTest::twoValuesFromDifferentFilesAnswerDifferently()
{
    const auto rings = GameData::Build(ringsFiles());
    const auto amulets = GameData::Build(amuletsFiles());
    QVERIFY(rings->errors().isEmpty());
    QVERIFY(amulets->errors().isEmpty());

    QCOMPARE(rings->ItemCategory("Gold Ring"), QString("rings"));
    QCOMPARE(amulets->ItemCategory("Gold Ring"), QString("amulets"));
    QCOMPARE(rings->item_categories(), QStringList({"Life Flasks", "Rings"}));
    QCOMPARE(amulets->item_categories(), QStringList({"Amulets"}));
    QCOMPARE(rings->BaseTypesOfClass("Ring"), QStringList({"Gold Ring"}));
    QVERIFY(amulets->BaseTypesOfClass("Ring").isEmpty());

    QVERIFY(rings->IsPathOfBuildingBaseType("Gold Ring"));
    QVERIFY(rings->IsPathOfBuildingBaseType("Small Life Flask"));
    QVERIFY(!amulets->IsPathOfBuildingBaseType("Gold Ring"));

    QVERIFY(rings->IsModName("#% increased Rarity of Items found"));
    QVERIFY(!rings->IsModName("+# to maximum Life"));
    QVERIFY(amulets->IsModName("+# to maximum Life"));
    QVERIFY(!amulets->IsModName("#% increased Rarity of Items found"));
    QVERIFY(rings->mod_names().contains("#% increased Rarity of Items found"));
    QVERIFY(!amulets->mod_names().contains("#% increased Rarity of Items found"));

    const QString line = "+52 to maximum Life";
    QVERIFY(!rings->mods().match(line, ModCatalogue::generic(line)));
    const auto match = amulets->mods().match(line, ModCatalogue::generic(line));
    QVERIFY(match);
    QCOMPARE(match->name, QString("+# to maximum Life"));
    QCOMPARE(match->value, 52.0);
}

void GameDataTest::aFileThatCannotBeParsedLeavesOnlyItsOwnTablesEmpty()
{
    GameDataFiles files = ringsFiles();
    files.item_classes = "{not json";
    files.stat_translations.push_back("[");
    const auto data = GameData::Build(files);

    QCOMPARE(data->errors().size(), 2);
    QVERIFY(data->errors().at(0).startsWith("Error parsing RePoE item classes: "));
    QVERIFY(data->errors().at(1).startsWith("Unable to parse RePoE stat translations: "));

    // No class names: nothing has a category, though the base items loaded.
    QVERIFY(data->item_categories().isEmpty());
    QCOMPARE(data->ItemCategory("Gold Ring"), QString());
    QCOMPARE(data->BaseTypesOfClass("Ring"), QStringList({"Gold Ring"}));
    // Gear is known by its influence tags, which went with the classes; the
    // flasks are named in the code.
    QVERIFY(!data->IsPathOfBuildingBaseType("Gold Ring"));
    QVERIFY(data->IsPathOfBuildingBaseType("Small Life Flask"));

    // The stat translation file that parsed still gives its names.
    QVERIFY(data->IsModName("#% increased Rarity of Items found"));
    QVERIFY(data->IsModName(aPseudoMod()));
}

void GameDataTest::noFilesGiveOnlyThePseudoMods()
{
    const auto data = GameData::Build({});
    QCOMPARE(data->errors().size(), 2); // the item classes and the base items
    QVERIFY(data->item_categories().isEmpty());
    QCOMPARE(data->ItemCategory("Gold Ring"), QString());
    QCOMPARE(data->mod_names().size(), qsizetype(PseudoModManager::SUMMING_MODS.size()));
    QVERIFY(data->IsModName(aPseudoMod()));
}

void GameDataTest::aDefaultValueHoldsNothing()
{
    const GameData data;
    QVERIFY(data.errors().isEmpty());
    QVERIFY(data.item_categories().isEmpty());
    QVERIFY(data.mod_names().isEmpty());
    QVERIFY(!data.IsModName(aPseudoMod()));
    QCOMPARE(data.ItemCategory("Gold Ring"), QString());
    QVERIFY(!data.IsPathOfBuildingBaseType("Gold Ring"));
}

ACQ_TEST_GUILESS_MAIN(GameDataTest)

#include "tst_gamedata.moc"
