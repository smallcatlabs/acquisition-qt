// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include <QFile>
#include <QTest>

#include <memory>
#include <sstream>

#include <spdlog/sinks/ostream_sink.h>
#include <spdlog/spdlog.h>

#include "gamedata.h"
#include "item.h"
#include "pseudomods.h"
#include "testfixtures.h"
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
    void aDefaultValueHoldsOnlyThePseudoMods();
    void aFailedStatTranslationFileIsNamedByItsPlace();
    void itemsBuiltFromFilesThatFailedLogNothing();
    void theFrameChoosesAmongTheClassesOfAName();
};

namespace {

    // What the default logger writes at warn and above while in scope; the
    // previous default logger is restored after. Tests only: production
    // sinks go through the main logger's hub (F42).
    class ScopedLogCapture
    {
    public:
        ScopedLogCapture()
            : m_previous(spdlog::default_logger())
        {
            auto sink = std::make_shared<spdlog::sinks::ostream_sink_mt>(m_stream);
            sink->set_pattern("%v");
            auto logger = std::make_shared<spdlog::logger>("gamedata-capture", sink);
            logger->set_level(spdlog::level::warn);
            spdlog::set_default_logger(logger);
        }
        ~ScopedLogCapture() { spdlog::set_default_logger(m_previous); }
        ScopedLogCapture(const ScopedLogCapture &) = delete;
        ScopedLogCapture &operator=(const ScopedLogCapture &) = delete;

        QString text() const { return QString::fromStdString(m_stream.str()); }

    private:
        std::shared_ptr<spdlog::logger> m_previous;
        std::ostringstream m_stream;
    };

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

    // Real game data: whole entries cut from RePoE's files
    // (tests/fixtures/repoe/README.md).
    GameDataFiles realFiles()
    {
        const auto read = [](const char *name) {
            QFile file(QFINDTESTDATA(QString("fixtures/repoe/%1").arg(name)));
            if (!file.open(QIODevice::ReadOnly)) {
                qFatal("missing RePoE fixture %s", name);
            }
            return file.readAll();
        };
        return {.item_classes = read("item_classes.min.json"),
                .base_items = read("base_items.json")};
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

    QCOMPARE(rings->ClassOf("Gold Ring", poe::FrameType::Rare, std::nullopt).category(),
             QString("rings"));
    QCOMPARE(amulets->ClassOf("Gold Ring", poe::FrameType::Rare, std::nullopt).category(),
             QString("amulets"));
    // Captured Beasts is the application's own class (#561).
    QCOMPARE(rings->item_categories(), QStringList({"Captured Beasts", "Life Flasks", "Rings"}));
    QCOMPARE(amulets->item_categories(), QStringList({"Amulets", "Captured Beasts"}));
    QCOMPARE(rings->BaseTypesOfClass("Ring"), QStringList({"Gold Ring"}));
    QVERIFY(amulets->BaseTypesOfClass("Ring").isEmpty());

    QVERIFY(rings->ClassOf("Gold Ring", poe::FrameType::Rare, std::nullopt).path_of_building);
    QVERIFY(
        rings->ClassOf("Small Life Flask", poe::FrameType::Normal, std::nullopt).path_of_building);
    QVERIFY(!amulets->ClassOf("Gold Ring", poe::FrameType::Rare, std::nullopt).path_of_building);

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
    QVERIFY(data->errors().at(1).startsWith("Unable to parse RePoE stat translations (file "));

    // No class names: nothing the game data names has a category, though
    // the base items loaded. The application's own class is still there.
    QCOMPARE(data->item_categories(), QStringList({"Captured Beasts"}));
    QCOMPARE(data->ClassOf("Gold Ring", poe::FrameType::Rare, std::nullopt).category(), QString());
    QCOMPARE(data->BaseTypesOfClass("Ring"), QStringList({"Gold Ring"}));
    // Gear is known by its influence tags, which went with the classes; the
    // flasks are named in the code.
    QVERIFY(!data->ClassOf("Gold Ring", poe::FrameType::Rare, std::nullopt).path_of_building);
    QVERIFY(
        data->ClassOf("Small Life Flask", poe::FrameType::Normal, std::nullopt).path_of_building);

    // The stat translation file that parsed still gives its names.
    QVERIFY(data->IsModName("#% increased Rarity of Items found"));
    QVERIFY(data->IsModName(aPseudoMod()));
}

void GameDataTest::noFilesGiveOnlyThePseudoMods()
{
    const auto data = GameData::Build({});
    QCOMPARE(data->errors().size(), 2); // the item classes and the base items
    QCOMPARE(data->item_categories(), QStringList({"Captured Beasts"}));
    QCOMPARE(data->ClassOf("Gold Ring", poe::FrameType::Rare, std::nullopt).category(), QString());
    QCOMPARE(data->mod_names().size(), qsizetype(PseudoModManager::SUMMING_MODS.size()));
    QVERIFY(data->IsModName(aPseudoMod()));
}

void GameDataTest::aDefaultValueHoldsOnlyThePseudoMods()
{
    // The pseudo-mods are compiled in, and an item's lines feed them
    // whatever was loaded, so every value names them: otherwise an item
    // built from a value without files would take its own pseudo totals for
    // lines of its own text.
    const GameData data;
    QVERIFY(data.errors().isEmpty());
    QCOMPARE(data.item_categories(), QStringList({"Captured Beasts"}));
    QCOMPARE(data.mod_names().size(), qsizetype(PseudoModManager::SUMMING_MODS.size()));
    QVERIFY(data.IsModName(aPseudoMod()));
    QCOMPARE(data.ClassOf("Gold Ring", poe::FrameType::Rare, std::nullopt).category(), QString());
    QVERIFY(!data.ClassOf("Gold Ring", poe::FrameType::Rare, std::nullopt).path_of_building);

    const Item item = makeTestItem(data,
                                   R"json({
        "baseType": "Gold Ring",
        "frameType": 2,
        "frameTypeId": "Rare",
        "h": 1,
        "icon": "https://web.poecdn.com/image/test.png",
        "id": "a",
        "identified": true,
        "ilvl": 84,
        "name": "Test Item",
        "typeLine": "Gold Ring",
        "verified": false,
        "w": 1,
        "x": 0,
        "y": 0,
        "explicitMods": [{"description": "+15% to Cold Resistance"}]
    })json",
                                   makeTestStashLocation());
    QCOMPARE(item.mod_table().at("+#% total to Cold Resistance"), 15.0);
    // The line itself is filed under its own text; the total it feeds is not.
    QCOMPARE(item.own_text_mods(), std::vector<QString>{"+#% to Cold Resistance"});
}

void GameDataTest::aFailedStatTranslationFileIsNamedByItsPlace()
{
    GameDataFiles files = ringsFiles();
    files.stat_translations.push_back("[");
    const auto data = GameData::Build(files);
    QCOMPARE(data->errors().size(), 1);
    const QString place = QString::number(files.stat_translations.size());
    QVERIFY2(data->errors().at(0).startsWith("Unable to parse RePoE stat translations (file "
                                             + place + "): "),
             qPrintable(data->errors().at(0)));
}

// A session runs on whatever game data loaded, even none (RePoE logs each
// file that failed once, from errors()). The items of every refresh are built
// from it, so a lookup that logged its empty tables wrote a line or two for
// every item: tens of thousands in the log panel.
void GameDataTest::itemsBuiltFromFilesThatFailedLogNothing()
{
    const auto data = GameData::Build({});
    QCOMPARE(data->errors().size(), 2);

    const ScopedLogCapture log;
    const SceneTab tab = readSceneTab("stash-two-items.json", *data);
    QCOMPARE(tab.items.size(), size_t(2));
    QCOMPARE(tab.items.front()->category(), QString());
    QCOMPARE(log.text(), QString());
}

// #562: the game data names a skill gem and two swords "Energy Blade". The
// frame chooses among them: a gem's takes the gem's class, any other frame a
// sword's. Among the entries it leaves, or where it chooses nothing, the one
// whose key comes last wins (#390): the two hand sword.
void GameDataTest::theFrameChoosesAmongTheClassesOfAName()
{
    const auto data = GameData::Build(realFiles());
    QVERIFY(data->errors().isEmpty());

    const GameData::ItemClass gem = data->ClassOf("Energy Blade", poe::FrameType::Gem, std::nullopt);
    QCOMPARE(gem.base_name, QString("Energy Blade"));
    QCOMPARE(gem.name, QString("Skill Gems"));
    QCOMPARE(gem.category(), QString("skill gems"));
    QVERIFY(!gem.path_of_building);

    const GameData::ItemClass sword = data->ClassOf("Energy Blade",
                                                    poe::FrameType::Unique,
                                                    std::nullopt);
    QCOMPARE(sword.name, QString("Two Hand Swords"));
    QVERIFY(sword.path_of_building);
    QCOMPARE(data->ClassOf("Energy Blade", std::nullopt, std::nullopt).name,
             QString("Two Hand Swords"));

    // A frame that fits none of a name's entries chooses nothing.
    QCOMPARE(data->ClassOf("Gold Ring", poe::FrameType::Gem, std::nullopt).name, QString("Rings"));
}

ACQ_TEST_GUILESS_MAIN(GameDataTest)

#include "tst_gamedata.moc"
