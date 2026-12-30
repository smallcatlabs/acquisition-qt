// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include <QFile>
#include <QSet>
#include <QTest>

#include <memory>
#include <sstream>

#include <spdlog/sinks/ostream_sink.h>
#include <spdlog/spdlog.h>

#include "gamedata.h"
#include "item.h"
#include "modnamelist.h"
#include "modtable.h"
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
    void aStatThatShowsANameGivesNoModName_data();
    void aStatThatShowsANameGivesNoModName();
    void noSiteStatHasAnEmptyName();
    void itemsBuiltFromFilesThatFailedLogNothing();
    void theFrameChoosesAmongTheClassesOfAName();
    // #551: the side of the affix behind a mod line.
    void aLineHasTheSideEveryModThatCanShowItTakes();
    void aLineWhoseModsTakeBothSidesHasNone();
    void aModNoItemRollsTodayIsStillAsked();
    void aFossilsModIsAskedOnAJewel();
    void aCraftIsAskedForEveryLine();
    void aClusterJewelsNotableHasItsSide();
    void aModOfABaseItemsDomainIsOnItemsOfThatDomainOnly();
    void aModOfNoBaseItemsDomainIsAskedEverywhere();
    void spawnWeightsLeaveNoModOut();
    void aLineIsAskedOfEveryModWhoseTextShowsIt();
    void aModsTextIsReadWithoutItsMarkup();
    void aModWithoutTextShowsNoLine();
    void theSignOfANumberIsNoPartOfALine();
    void aTradeStatIsTheModNameTheSiteWrites();
    void withoutTheModsNoLineHasASide();
    void aModsFileThatStopsHalfwayGivesNoSide();
    void aStatTranslationFileThatFailsLeavesTheSides();
    void withoutTheBaseItemsNoLineHasASide();
    void anEnchantmentsSourceIsReadFromTheMods();
    void anEnchantmentsSourceNeedsTheModsWhole();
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
            .mods = "{}",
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
            .mods = "{}",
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
                .base_items = read("base_items.json"),
                .stat_translations = {read("stat_translations.json")},
                .mods = read("mods.json")};
    }

    // Game data shaped as RePoE writes it, cut to what the affix lookup
    // reads: a ring, an amulet and a flask, two stats shown by one line
    // each, and the mods given.
    GameDataFiles affixFiles(const QByteArray &mods)
    {
        return {
            .item_classes = R"json({
                "Ring":{"category":"Ring","category_id":"Ring","name":"Rings"},
                "Amulet":{"category":"Amulet","category_id":"Amulet","name":"Amulets"},
                "LifeFlask":{"category":"Flask","category_id":"Flask","name":"Life Flasks"}})json",
            .base_items = R"json({
                "Metadata/Items/Rings/Ring4":{"domain":"item","item_class":"Ring",
                    "name":"Gold Ring","release_state":"released","tags":["ring","default"]},
                "Metadata/Items/Amulets/Amulet1":{"domain":"item","item_class":"Amulet",
                    "name":"Coral Amulet","release_state":"released",
                    "tags":["amulet","default"]},
                "Metadata/Items/Flasks/FlaskLife1":{"domain":"flask","item_class":"LifeFlask",
                    "name":"Small Life Flask","release_state":"released",
                    "tags":["life_flask","flask","default"]}})json",
            .stat_translations = {R"json([
                {"English":[{"condition":[{}],"format":["+#"],"index_handlers":[[]],
                             "string":"{0} to maximum Life"}],
                 "ids":["base_maximum_life"]},
                {"English":[{"condition":[{}],"format":["+#"],"index_handlers":[[]],
                             "string":"{0} to maximum Mana"}],
                 "ids":["base_maximum_mana"]}])json"},
            .mods = mods,
        };
    }

    std::shared_ptr<const GameData> affixData(const QByteArray &mods)
    {
        const auto data = GameData::Build(affixFiles(mods));
        if (!data->errors().isEmpty()) {
            qFatal("affixData: %s", qPrintable(data->errors().join('\n')));
        }
        return data;
    }

    // The side of a line on a rare item of this base type.
    AffixSide sideOn(const GameData &data, const char *base_type, const char *line)
    {
        return data.SideOf(data.ClassOf(base_type, poe::FrameType::Rare, std::nullopt), line);
    }

    QString aPseudoMod()
    {
        return PseudoMods().begin()->first;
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
    QCOMPARE(match->numbers, ModNumbers{52.0});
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
    // The item classes, the base items and the mods. No stat translation
    // file was given, so none failed.
    QCOMPARE(data->errors().size(), 3);
    QCOMPARE(data->item_categories(), QStringList({"Captured Beasts"}));
    QCOMPARE(data->ClassOf("Gold Ring", poe::FrameType::Rare, std::nullopt).category(), QString());
    QCOMPARE(data->mod_names().size(), qsizetype(PseudoMods().size()));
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
    QCOMPARE(data.mod_names().size(), qsizetype(PseudoMods().size()));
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
    QCOMPARE(modTableOf(item).at("+#% total to Cold Resistance"), 15.0);
    // The line itself is filed under its own text; the total it feeds is not.
    ModNameList own;
    own.AddOwnTextNames({std::make_shared<Item>(item)});
    QCOMPARE(own.Matches("resistance", 50),
             QStringList({"+#% to Cold Resistance", "explicit +#% to Cold Resistance"}));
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

// #644: a stat whose text shows a name where the game data has an index
// gives no mod name, which no line could reach. The strings and the handlers
// are the Path of Exile 2 export's, version 1.0.0.5.3.
void GameDataTest::aStatThatShowsANameGivesNoModName_data()
{
    QTest::addColumn<QString>("handler");
    QTest::addColumn<QString>("string");
    QTest::addColumn<bool>("named");
    const auto add = [](const char *handler, const char *string, bool named) {
        QTest::newRow(handler) << handler << string << named;
    };
    add("conquerors_reforge_currency_hash_index", "{0}", false);
    add("greater_affinity", "Grants {0}", false);
    add("headhunter_indexable_monster_mod_name",
        "When stealing {0}, instead gain a random [Shrine] buff for 20 seconds",
        false);
    add("lesser_affinity", "Grants {0}", false);
    add("mages_legacy_index", "Legacy of {0}", false);
    add("medium_affinity", "Grants {0}", false);
    add("passive_keystone_index", "{0}", false);
    add("soul_entrapment_soul_name",
        "Currently [SoulTempering|Tempered] with the Soulflame of {0}",
        false);
    add("specific_skill", "Level of all {0} Skills", false);
    add("ultimatum_wager_type_hash",
        "Sacrifice up to {0} to receive double on Trial completion",
        false);
    // A number, by a handler that says as little about itself.
    add("canonical_stat", "{0}% chance to Freeze", true);
}

void GameDataTest::aStatThatShowsANameGivesNoModName()
{
    QFETCH(QString, handler);
    QFETCH(QString, string);
    QFETCH(bool, named);
    const auto data = GameData::Build({.stat_translations = {QString(R"json([
        {"English":[{"condition":[{}],"format":["#"],"index_handlers":[["%1"]],
                     "string":"%2"}],
         "ids":["a_stat"]}])json")
                                                                 .arg(handler, string)
                                                                 .toUtf8()}});
    QCOMPARE(data->NamesMods(), named);
}

// The site has stats this application has no mod for, as a stat that shows a
// name gives no mod name. They are not the stats of an empty name: Export
// Trade Link asked for one of them when a stat row held a source and nothing
// after it (#798). The entry is the game data's, version 3.30.0.9.2.
void GameDataTest::noSiteStatHasAnEmptyName()
{
    const auto data = GameData::Build({.stat_translations = {QByteArray(R"json([
        {"English":[{"condition":[{},{}],"format":["#","#"],"index_handlers":[[],["mod_value_to_item_class"]],"string":"Unique Boss drops {0} additional Rare {1}"}],"ids":["unique_map_boss_number_of_rare_items_to_drop","unique_map_boss_class_of_rare_items_to_drop"],"trade_stats":[{"id":"explicit.stat_2343216207","text":"Unique Boss drops # additional Rare #","type":"explicit"}]}])json")}});
    const GameData::TradeStat stat = data->TradeStatOf("explicit.stat_2343216207");
    QCOMPARE(stat.text, QString("Unique Boss drops # additional Rare #"));
    QCOMPARE(stat.mod_name, QString());
    QCOMPARE(data->TradeIdsOf(QString()), QStringList());
}

// A session runs on whatever game data loaded, even none (RePoE logs each
// file that failed once, from errors()). The items of every refresh are built
// from it, so a lookup that logged its empty tables wrote a line or two for
// every item: tens of thousands in the log panel.
void GameDataTest::itemsBuiltFromFilesThatFailedLogNothing()
{
    const auto data = GameData::Build({});
    QCOMPARE(data->errors().size(), 3);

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

// #551: the game's reply gives a mod's text and no side; the game's own copy
// of the item names the side, and Awakened PoE Trade reads a crafted, a
// fractured and a rare-only mod by it. The side is the one every mod of the
// game data that can show the line on the item takes. Real game data
// (tests/fixtures/repoe), and lines of real items: a wand's fractured line
// and its trigger craft (the scene character-guardian.json), a rare map's
// rare-only line (character-wickerman.json), and the crafted line of the
// ring of #551, a Suffix by the game's copy.
void GameDataTest::aLineHasTheSideEveryModThatCanShowItTakes()
{
    const auto data = GameData::Build(realFiles());
    QVERIFY2(data->errors().isEmpty(), qPrintable(data->errors().join('\n')));

    QCOMPARE(sideOn(*data, "Convoking Wand", "Minions have +37% to Critical Strike Multiplier"),
             AffixSide::Suffix);
    QCOMPARE(sideOn(*data, "Map (Tier 6)", "Area contains the Viridian Wildwood"),
             AffixSide::Suffix);
    QCOMPARE(sideOn(*data, "Gold Ring", "+21 to Intelligence"), AffixSide::Suffix);
    // The bench's trigger craft, a text of two lines, is a suffix and
    // nothing else shows it.
    QCOMPARE(sideOn(*data,
                    "Convoking Wand",
                    "Trigger a Socketed Spell when you Use a Skill, with a 8 second Cooldown\n"
                    "Spells Triggered this way have 150% more Cost"),
             AffixSide::Suffix);

    // A line no mod shows, and an item the game data does not
    // know.
    QCOMPARE(sideOn(*data, "Gold Ring", "Has no name"), AffixSide::Undecided);
    QCOMPARE(sideOn(*data, "No Such Ring", "+21 to Intelligence"), AffixSide::Undecided);
    // The Wildwood is a map's mod, and a ring is no map: no mod shows the
    // line there.
    QCOMPARE(sideOn(*data, "Gold Ring", "Area contains the Viridian Wildwood"),
             AffixSide::Undecided);
}

// Item Rarity is a prefix and a suffix on gear (the game data's
// ItemFoundRarityIncrease and ItemFoundRarityIncreasePrefix), and the line
// is the same. No side is guessed: Path of Building scales a catalyst's
// quality by the side it is told.
void GameDataTest::aLineWhoseModsTakeBothSidesHasNone()
{
    const auto data = GameData::Build(realFiles());
    QCOMPARE(sideOn(*data, "Iron Hat", "+11% to Item Rarity"), AffixSide::Undecided);
    QCOMPARE(sideOn(*data, "Gold Ring", "+11% to Item Rarity"), AffixSide::Undecided);
    // Another line of the same helmet has one.
    QCOMPARE(sideOn(*data, "Iron Hat", "+21 to Intelligence"), AffixSide::Suffix);
}

// The game data keeps a prefix for lightning resistance that no item rolls
// today, DelveArmourLightningResistance1: every spawn weight of it is zero,
// under quiver, shield, body_armour, boots and gloves. An item made while a
// fossil gave it can still carry it, so it is asked like any mod, and
// nothing it says of where it rolls is read: the line has no side on boots,
// and none on a ring either, the ring of #551 included.
void GameDataTest::aModNoItemRollsTodayIsStillAsked()
{
    const auto data = GameData::Build(realFiles());
    for (const char *base_type : {"Iron Greaves", "Iron Hat", "Bone Ring", "Gold Ring"}) {
        QCOMPARE(sideOn(*data, base_type, "+30% to Lightning Resistance"), AffixSide::Undecided);
    }
}

// A fossil gives a jewel mods too. Chaos damage is a jewel's prefix
// (ChaosDamageJewel) and a fossil's suffix on a jewel
// (DelveJewelChaosDamage1, of the domain "delve", which is no base item's):
// the fossil's mod is asked on the jewel, and the line has no side.
void GameDataTest::aFossilsModIsAskedOnAJewel()
{
    const auto data = GameData::Build(realFiles());
    QCOMPARE(sideOn(*data, "Viridian Jewel", "13% increased Chaos Damage"), AffixSide::Undecided);
}

// The crafting bench's mods are asked for every line, whatever the game
// flags it. Boots take "chance to Avoid being Frozen" from the bench as a
// prefix (JunMaster2AvoidFreeze2_) and roll it as a suffix: no side.
void GameDataTest::aCraftIsAskedForEveryLine()
{
    const auto data = GameData::Build(realFiles());
    QCOMPARE(sideOn(*data, "Iron Greaves", "80% chance to Avoid being Frozen"),
             AffixSide::Undecided);
}

// A cluster jewel's notable is a prefix, AfflictionNotableBodyguards. Its
// spawn weights name a tag no base item has, affliction_minion_life, which
// the jewel gets from its enchantment: no tag is read, and the line has its
// side. The mod is of the cluster jewels' own domain, so no other jewel and
// no ring is asked it.
void GameDataTest::aClusterJewelsNotableHasItsSide()
{
    const auto data = GameData::Build(realFiles());
    const char *bodyguards = "1 Added Passive Skill is Bodyguards";
    QCOMPARE(sideOn(*data, "Large Cluster Jewel", bodyguards), AffixSide::Prefix);
    QCOMPARE(sideOn(*data, "Viridian Jewel", bodyguards), AffixSide::Undecided);
    QCOMPARE(sideOn(*data, "Gold Ring", bodyguards), AffixSide::Undecided);
}

// The one thing that leaves a mod out: its domain, when that is a base
// item's. A mod for gear is on no flask and a flask's mod on no ring. A
// domain counts as a base item's whatever the base item is: here one no
// item is found by. A mod that is neither a prefix nor a suffix has no side
// to give.
void GameDataTest::aModOfABaseItemsDomainIsOnItemsOfThatDomainOnly()
{
    GameDataFiles files = affixFiles(R"json({
        "OnGear":{"domain":"item","generation_type":"prefix","is_essence_only":false,
            "spawn_weights":[{"tag":"ring","weight":1000},{"tag":"default","weight":0}],
            "stats":[{"id":"base_maximum_life","max":40,"min":31}],
            "text":"+(31-40) to maximum Life"},
        "OnFlasks":{"domain":"flask","generation_type":"suffix","is_essence_only":false,
            "spawn_weights":[{"tag":"default","weight":1000}],
            "stats":[{"id":"base_maximum_life","max":40,"min":31}],
            "text":"+(31-40) to maximum Life"},
        "OnRelics":{"domain":"sanctum_relic","generation_type":"suffix","is_essence_only":false,
            "spawn_weights":[{"tag":"default","weight":1000}],
            "stats":[{"id":"base_maximum_life","max":40,"min":31}],
            "text":"+(31-40) to maximum Life"},
        "AUniquesMod":{"domain":"item","generation_type":"unique","is_essence_only":false,
            "spawn_weights":[{"tag":"default","weight":1000}],
            "stats":[{"id":"base_maximum_mana","max":40,"min":31}],
            "text":"+(31-40) to maximum Mana"}})json");
    const auto life = [](const GameData &data, const char *base_type) {
        return sideOn(data, base_type, "+35 to maximum Life");
    };

    // No base item is of the relics' domain: their mod is asked everywhere,
    // and gear has no side for the line.
    const auto without_relics = GameData::Build(files);
    QVERIFY2(without_relics->errors().isEmpty(), qPrintable(without_relics->errors().join('\n')));
    QCOMPARE(life(*without_relics, "Gold Ring"), AffixSide::Undecided);
    QCOMPARE(life(*without_relics, "Small Life Flask"), AffixSide::Suffix);

    files.base_items.chop(1);
    files.base_items += R"json(,
        "Metadata/Items/Relics/Unused":{"domain":"sanctum_relic","item_class":"Relic",
            "name":"[UNUSED] Relic","release_state":"unreleased","tags":["default"]}})json";
    const auto data = GameData::Build(files);
    QVERIFY2(data->errors().isEmpty(), qPrintable(data->errors().join('\n')));
    QCOMPARE(life(*data, "Gold Ring"), AffixSide::Prefix);
    QCOMPARE(life(*data, "Coral Amulet"), AffixSide::Prefix);
    QCOMPARE(life(*data, "Small Life Flask"), AffixSide::Suffix);
    QCOMPARE(sideOn(*data, "Gold Ring", "+35 to maximum Mana"), AffixSide::Undecided);
}

// A mod whose domain is no base item's is asked on every item: the domain
// names how the mod comes onto an item (the bench, a fossil, an unveiling, a
// mercenary's gear), not which items it is on. No list says which those
// domains are, so one a later league adds is asked everywhere too.
void GameDataTest::aModOfNoBaseItemsDomainIsAskedEverywhere()
{
    const QByteArray on_gear = R"json(
        "OnGear":{"domain":"item","generation_type":"prefix","is_essence_only":false,
            "spawn_weights":[{"tag":"ring","weight":1000},{"tag":"default","weight":0}],
            "stats":[{"id":"base_maximum_life","max":40,"min":31}],
            "text":"+(31-40) to maximum Life"})json";
    const auto life = [](const GameData &data, const char *base_type) {
        return sideOn(data, base_type, "+35 to maximum Life");
    };
    QCOMPARE(life(*affixData("{" + on_gear + "}"), "Gold Ring"), AffixSide::Prefix);
    QCOMPARE(life(*affixData("{" + on_gear + "}"), "Small Life Flask"), AffixSide::Undecided);

    for (const QByteArray domain :
         {"crafted", "delve", "unveiled", "mercenary", "a_later_leagues"}) {
        const auto data = affixData("{" + on_gear + R"json(,
            "Other":{"domain":")json"
                                    + domain + R"json(","generation_type":"suffix",
                "is_essence_only":false,
                "spawn_weights":[{"tag":"amulet","weight":500},{"tag":"default","weight":0}],
                "stats":[{"id":"base_maximum_life","max":40,"min":31}],
                "text":"+(31-40) to maximum Life"}})json");
        QCOMPARE(life(*data, "Gold Ring"), AffixSide::Undecided);
        QCOMPARE(life(*data, "Coral Amulet"), AffixSide::Undecided);
        // On a flask it is the only mod that shows the line.
        QCOMPARE(life(*data, "Small Life Flask"), AffixSide::Suffix);
    }
}

// Nothing else leaves a mod out. The spawn weights say where a mod rolls
// today and with what chance, and an item that exists may have been made
// under other rules: whatever tags they name, and whatever the weights, the
// mod is asked on every item of its domain.
void GameDataTest::spawnWeightsLeaveNoModOut()
{
    const QByteArray rolls = R"json(
        "Rolls":{"domain":"item","generation_type":"suffix","is_essence_only":false,
            "spawn_weights":[{"tag":"ring","weight":1000},{"tag":"amulet","weight":1000},
                             {"tag":"default","weight":0}],
            "stats":[{"id":"base_maximum_life","max":40,"min":31}],
            "text":"+(31-40) to maximum Life"})json";
    const auto life = [](const GameData &data, const char *base_type) {
        return sideOn(data, base_type, "+35 to maximum Life");
    };
    QCOMPARE(life(*affixData("{" + rolls + "}"), "Gold Ring"), AffixSide::Suffix);

    const QByteArrayList weights{
        // Rolled on amulets and nowhere else.
        R"json([{"tag":"amulet","weight":1000},{"tag":"default","weight":0}])json",
        // Taken out of the pool, its tags kept.
        R"json([{"tag":"amulet","weight":0},{"tag":"default","weight":0}])json",
        // Kept off rings by name and rolled on everything else.
        R"json([{"tag":"ring","weight":0},{"tag":"default","weight":1000}])json",
        // An essence's mod, which names no tag.
        R"json([{"tag":"default","weight":0}])json",
        // A tag no base item has.
        R"json([{"tag":"affliction_minion_life","weight":716},{"tag":"default","weight":0}])json",
        "[]",
    };
    for (const QByteArray &spawn_weights : weights) {
        const auto data = affixData("{" + rolls + R"json(,
            "Other":{"domain":"item","generation_type":"prefix","is_essence_only":false,
                "spawn_weights":)json"
                                    + spawn_weights + R"json(,
                "stats":[{"id":"base_maximum_life","max":40,"min":31}],
                "text":"+(31-40) to maximum Life"}})json");
        QVERIFY2(life(*data, "Gold Ring") == AffixSide::Undecided, spawn_weights.constData());
        QVERIFY2(life(*data, "Coral Amulet") == AffixSide::Undecided, spawn_weights.constData());
    }
}

// A mod is asked for the lines of its own text, the numbers taken out, and
// a number the game wrote into the wording is a number like any other. The
// game data has the flask's shock immunity twice: FlaskRemovesShock1, whose
// text says "4 seconds" (its stat has no value to show), and
// FlaskShockImmunity1 and its tiers, whose text has a range. The stat
// translations name the two apart, with the 4 and with a number, so one name
// reaches only one of them. Both entries are the game data's own; the second
// is made a prefix here, since the game data has them on one side.
void GameDataTest::aLineIsAskedOfEveryModWhoseTextShowsIt()
{
    const QByteArray fixed = R"json(
        "FlaskRemovesShock1":{"domain":"flask","generation_type":"suffix",
            "groups":["FlaskRemovesShock"],"is_essence_only":false,
            "spawn_weights":[{"tag":"default","weight":0}],
            "stats":[{"id":"local_flask_shock_immunity_if_shocked","max":1,"min":1}],
            "text":"Grants Immunity to Shock for 4 seconds if used while Shocked"})json";
    const QByteArray ranged = R"json(
        "FlaskShockImmunity1":{"domain":"flask","generation_type":"prefix",
            "groups":["FlaskRemovesShock"],"is_essence_only":false,
            "spawn_weights":[{"tag":"utility_flask","weight":0},{"tag":"default","weight":750}],
            "stats":[{"id":"local_flask_shock_immunity_if_shocked_s","max":8,"min":6}],
            "text":"Grants Immunity to Shock for (6-8) seconds if used while Shocked"})json";
    const auto build = [](const QByteArray &mods) {
        GameDataFiles files = affixFiles(mods);
        files.stat_translations.push_back(R"json([
            {"English":[{"condition":[{}],"format":["ignore"],"index_handlers":[[]],
                "string":"Grants Immunity to Shock for 4 seconds if used while Shocked"}],
             "ids":["local_flask_shock_immunity_if_shocked"]},
            {"English":[{"condition":[{}],"format":["#"],"index_handlers":[[]],
                "string":"Grants Immunity to Shock for {0} seconds if used while Shocked"}],
             "ids":["local_flask_shock_immunity_if_shocked_s"]}])json");
        const auto data = GameData::Build(files);
        if (!data->errors().isEmpty()) {
            qFatal("%s", qPrintable(data->errors().join('\n')));
        }
        return data;
    };
    const auto shock = [](const GameData &data, int seconds) {
        const QString line
            = QString("Grants Immunity to Shock for %1 seconds if used while Shocked").arg(seconds);
        return sideOn(data, "Small Life Flask", qPrintable(line));
    };

    // Each alone shows the line, at four seconds and at any other number.
    QCOMPARE(shock(*build("{" + fixed + "}"), 4), AffixSide::Suffix);
    QCOMPARE(shock(*build("{" + fixed + "}"), 7), AffixSide::Suffix);
    QCOMPARE(shock(*build("{" + ranged + "}"), 4), AffixSide::Prefix);
    QCOMPARE(shock(*build("{" + ranged + "}"), 7), AffixSide::Prefix);

    // Together they disagree, whatever the number.
    const auto both = build("{" + fixed + "," + ranged + "}");
    QCOMPARE(shock(*both, 4), AffixSide::Undecided);
    QCOMPARE(shock(*both, 7), AffixSide::Undecided);
}

// The game data writes a mod's text with the game's markup, and the item
// holds its lines without it. IncreasedAttackSpeedUber1 is the game data's:
// its first line comes from the support it grants, which no stat translation
// names, and its second has a range.
void GameDataTest::aModsTextIsReadWithoutItsMarkup()
{
    const auto data = affixData(R"json({
        "IncreasedAttackSpeedUber1":{"domain":"item","generation_type":"suffix",
            "grants_effects":[{"granted_effect_id":"SupportFasterAttacks","level":16}],
            "groups":["IncreasedAttackSpeed"],"is_essence_only":false,
            "spawn_weights":[{"tag":"gloves_elder","weight":800},{"tag":"default","weight":0}],
            "stats":[{"id":"attack_speed_+%","max":9,"min":7},
                     {"id":"local_display_socketed_gems_get_faster_attacks_level","max":0,"min":0}],
            "text":"Socketed Gems are Supported by Level 16 [SupportFasterAttacks::16|Faster Attacks Support]\n(7-9)% increased Attack Speed"}})json");
    QCOMPARE(sideOn(*data,
                    "Gold Ring",
                    "Socketed Gems are Supported by Level 16 Faster Attacks Support"),
             AffixSide::Suffix);
    QCOMPARE(sideOn(*data, "Gold Ring", "8% increased Attack Speed"), AffixSide::Suffix);
    // The two lines as one, as the game sends a text of two lines.
    QCOMPARE(sideOn(*data,
                    "Gold Ring",
                    "Socketed Gems are Supported by Level 16 Faster Attacks Support\n"
                    "8% increased Attack Speed"),
             AffixSide::Suffix);
    QCOMPARE(sideOn(*data, "Gold Ring", "8% increased Cast Speed"), AffixSide::Undecided);
}

// A mod the game data gives no text shows no line, and is asked for none.
// A monster's mods are such: MonsterModAbberathTouched has the stat that
// gear shows as "to all Elemental Resistances" and no text, being a
// monster's, and it is a prefix. The line on a ring is AllResistances1's, a
// suffix. Both entries are the game data's own.
void GameDataTest::aModWithoutTextShowsNoLine()
{
    GameDataFiles files = affixFiles(R"json({
        "AllResistances1":{"domain":"item","generation_type":"suffix",
            "groups":["AllResistances"],"is_essence_only":false,
            "spawn_weights":[{"tag":"ring","weight":1000},{"tag":"default","weight":0}],
            "stats":[{"id":"base_resist_all_elements_%","max":5,"min":3}],
            "text":"+(3-5)% to all Elemental Resistances"},
        "MonsterModAbberathTouched":{"domain":"monster","generation_type":"prefix",
            "groups":["MonsterModAbberathTouched"],"is_essence_only":false,
            "spawn_weights":[{"tag":"default","weight":60}],
            "stats":[{"id":"damage_+%","max":50,"min":50},
                     {"id":"base_resist_all_elements_%","max":30,"min":30}]},
        "ANullText":{"domain":"crafted","generation_type":"prefix","is_essence_only":false,
            "spawn_weights":[],
            "stats":[{"id":"base_resist_all_elements_%","max":30,"min":30}],"text":null}})json");
    files.stat_translations.push_back(R"json([
        {"English":[{"condition":[{}],"format":["+#"],"index_handlers":[[]],
            "string":"{0}% to all Elemental Resistances"}],
         "ids":["base_resist_all_elements_%"]}])json");
    const auto data = GameData::Build(files);
    QVERIFY2(data->errors().isEmpty(), qPrintable(data->errors().join('\n')));
    QCOMPARE(sideOn(*data, "Gold Ring", "+4% to all Elemental Resistances"), AffixSide::Suffix);
}

// A sign before a number is taken out with the number: what sign an item
// shows can depend on the value, and a line that reached one mod fewer
// could get a side the missing one contradicts. The cost is a line or two
// that differ by the sign alone. "+8% Chance to Block Attack Damage" is a
// staff's suffix (StaffAttackBlockPercentage1) and "5% Chance to Block
// Attack Damage", of another stat, a craft's prefix (JunMasterBlockPercent1):
// the two are asked together, and neither line has a side.
void GameDataTest::theSignOfANumberIsNoPartOfALine()
{
    const QByteArray staffs = R"json(
        "StaffAttackBlockPercentage1":{"domain":"item","generation_type":"suffix",
            "groups":["AdditionalBlock"],"is_essence_only":false,
            "spawn_weights":[{"tag":"staff","weight":500},{"tag":"default","weight":0}],
            "stats":[{"id":"additional_block_%","max":9,"min":8}],
            "text":"+(8-9)% Chance to Block Attack Damage"})json";
    const QByteArray craft = R"json(
        "JunMasterBlockPercent1":{"domain":"crafted","generation_type":"prefix",
            "groups":["BlockPercent"],"is_essence_only":false,
            "spawn_weights":[{"tag":"body_armour","weight":0},{"tag":"default","weight":0}],
            "stats":[{"id":"monster_base_block_%","max":7,"min":5}],
            "text":"(5-7)% Chance to Block Attack Damage"})json";
    const auto build = [](const QByteArray &mods) {
        GameDataFiles files = affixFiles(mods);
        files.stat_translations.push_back(R"json([
            {"English":[{"condition":[{}],"format":["+#"],"index_handlers":[[]],
                "string":"{0}% Chance to Block Attack Damage"}],
             "ids":["additional_block_%"]},
            {"English":[{"condition":[{}],"format":["#"],"index_handlers":[[]],
                "string":"{0}% Chance to Block Attack Damage"}],
             "ids":["monster_base_block_%"]}])json");
        return GameData::Build(files);
    };
    QCOMPARE(sideOn(*build("{" + staffs + "}"), "Gold Ring", "+8% Chance to Block Attack Damage"),
             AffixSide::Suffix);
    QCOMPARE(sideOn(*build("{" + craft + "}"), "Gold Ring", "5% Chance to Block Attack Damage"),
             AffixSide::Prefix);

    const auto data = build("{" + staffs + "," + craft + "}");
    QCOMPARE(sideOn(*data, "Gold Ring", "+8% Chance to Block Attack Damage"), AffixSide::Undecided);
    QCOMPARE(sideOn(*data, "Gold Ring", "5% Chance to Block Attack Damage"), AffixSide::Undecided);
}

// #766: a stat of the trade site's searches is the mod name that is the
// site's text for it, whichever of the site's categories the id is of. What
// the site adds to tell a weapon's or an armour's own stat apart is left out.
void GameDataTest::aTradeStatIsTheModNameTheSiteWrites()
{
    GameDataFiles files = ringsFiles();
    files.stat_translations = {R"json([
        {"English":[{"condition":[{"min":1}],"format":["#"],"index_handlers":[[]],
                     "string":"{0}% increased Armour"},
                    {"condition":[{"max":-1}],"format":["#"],"index_handlers":[["negate"]],
                     "string":"{0}% reduced Armour"}],
         "ids":["local_physical_damage_reduction_rating_+%"],
         "trade_stats":[{"id":"crafted.stat_1062208444","text":"#% increased Armour (Local)",
                         "type":"crafted"},
                        {"id":"explicit.stat_1062208444","text":"#% increased Armour (Local)",
                         "type":"explicit"}]},
        {"English":[{"condition":[{"min":100}],"format":["ignore"],"index_handlers":[[]],
                     "string":"Always Poison on Hit"}],
         "ids":["always_poison"],
         "trade_stats":[{"id":"explicit.stat_3885634897",
                         "text":"#% chance to Poison on Hit (Local)","type":"explicit"}]}])json"};
    const auto data = GameData::Build(files);
    QCOMPARE(data->errors(), QStringList());
    for (const char *id : {"crafted.stat_1062208444", "explicit.stat_1062208444"}) {
        QCOMPARE(data->TradeStatOf(id).mod_name, QString("#% increased Armour"));
        QCOMPARE(data->TradeStatOf(id).text, QString("#% increased Armour (Local)"));
    }
    // Known to the site, and no mod name here.
    QCOMPARE(data->TradeStatOf("explicit.stat_3885634897").mod_name, QString());
    QCOMPARE(data->TradeStatOf("explicit.stat_3885634897").text,
             QString("#% chance to Poison on Hit (Local)"));
    QCOMPARE(data->TradeStatOf("explicit.stat_1").text, QString());
}

// The mods file is the one an installation from before #551 does not have
// until its next download. Without it no line has a side, errors() names the
// file, and everything else is as it was.
void GameDataTest::withoutTheModsNoLineHasASide()
{
    GameDataFiles files = realFiles();
    files.mods.clear();
    const auto no_mods = GameData::Build(files);
    QCOMPARE(no_mods->errors().size(), 1);
    QVERIFY2(no_mods->errors().at(0).startsWith("Error parsing RePoE mods: "),
             qPrintable(no_mods->errors().at(0)));
    QCOMPARE(sideOn(*no_mods, "Gold Ring", "+21 to Intelligence"), AffixSide::Undecided);
    QCOMPARE(sideOn(*no_mods, "Map (Tier 6)", "Area contains the Viridian Wildwood"),
             AffixSide::Undecided);
    QCOMPARE(no_mods->ClassOf("Bone Ring", poe::FrameType::Rare, std::nullopt).name,
             QString("Rings"));
    QVERIFY(no_mods->IsModName("+#% to Lightning Resistance"));
}

// A download cut short leaves a mods file that stops in the middle. What
// was read before the break is not a table to answer from: a line would get
// the side of the mods that happened to come first. Here the entry read is a
// prefix, and the one lost is the suffix that shows the same line.
void GameDataTest::aModsFileThatStopsHalfwayGivesNoSide()
{
    const QByteArray ring_life = R"json(
        "RingLife":{"domain":"item","generation_type":"prefix","is_essence_only":false,
            "spawn_weights":[{"tag":"ring","weight":1000},{"tag":"default","weight":0}],
            "stats":[{"id":"base_maximum_life","max":40,"min":31}],
            "text":"+(31-40) to maximum Life"})json";
    const QByteArray other_ring_life = R"json(
        "OtherRingLife":{"domain":"crafted","generation_type":"suffix",
            "is_essence_only":false,"spawn_weights":[],
            "stats":[{"id":"base_maximum_life","max":40,"min":31}],
            "text":"+(31-40) to maximum Life"})json";
    const auto life = [](const GameData &data) {
        return sideOn(data, "Gold Ring", "+35 to maximum Life");
    };

    // Whole, the two disagree; and the first alone is a prefix.
    QCOMPARE(life(*affixData("{" + ring_life + "," + other_ring_life + "}")), AffixSide::Undecided);
    QCOMPARE(life(*affixData("{" + ring_life + "}")), AffixSide::Prefix);

    const QByteArray cut = "{" + ring_life + R"json(,
        "OtherRingLife":{"domain":"crafted","generation_ty)json";
    const auto data = GameData::Build(affixFiles(cut));
    QCOMPARE(data->errors().size(), 1);
    QVERIFY2(data->errors().at(0).startsWith("Error parsing RePoE mods: "),
             qPrintable(data->errors().at(0)));
    QCOMPARE(life(*data), AffixSide::Undecided);
}

// The sides are read from the mods and the base items, and from nothing
// else: a mod is filed under its own text, not under the mod names the stat
// translations give its stats. A stat translation file that fails takes mod
// names with it and no side.
void GameDataTest::aStatTranslationFileThatFailsLeavesTheSides()
{
    GameDataFiles files = affixFiles(R"json({
        "OnRings":{"domain":"item","generation_type":"suffix","is_essence_only":false,
            "spawn_weights":[{"tag":"ring","weight":1000},{"tag":"default","weight":0}],
            "stats":[{"id":"base_maximum_life","max":40,"min":31}],
            "text":"+(31-40) to maximum Life"}})json");
    QCOMPARE(sideOn(*GameData::Build(files), "Gold Ring", "+35 to maximum Life"), AffixSide::Suffix);

    files.stat_translations = {"[{\"English\":["};
    const auto data = GameData::Build(files);
    QCOMPARE(data->errors().size(), 1);
    QVERIFY(!data->IsModName("+# to maximum Life"));
    QCOMPARE(sideOn(*data, "Gold Ring", "+35 to maximum Life"), AffixSide::Suffix);
}

// The base items say which domains are a base item's. When they cannot be
// read no item is known, and none has a side: a mod is not asked on an item
// of no domain, whatever it would be asked on.
void GameDataTest::withoutTheBaseItemsNoLineHasASide()
{
    GameDataFiles files = affixFiles(R"json({
        "Craft":{"domain":"crafted","generation_type":"suffix","is_essence_only":false,
            "spawn_weights":[],
            "stats":[{"id":"base_maximum_life","max":40,"min":31}],
            "text":"+(31-40) to maximum Life"}})json");
    QCOMPARE(sideOn(*GameData::Build(files), "Gold Ring", "+35 to maximum Life"), AffixSide::Suffix);

    files.base_items.chop(40);
    const auto data = GameData::Build(files);
    QCOMPARE(data->errors().size(), 1);
    QVERIFY2(data->errors().at(0).startsWith("Error parsing RePoE base items: "),
             qPrintable(data->errors().at(0)));
    QCOMPARE(sideOn(*data, "Gold Ring", "+35 to maximum Life"), AffixSide::Undecided);
}

// #837. The game's reply gives an enchantment as a line, and the mods say
// which lines the Labyrinth's font gave and which the Horticrafting Bench
// gave a flask. The entries are real ones (tests/fixtures/repoe/README.md).
void GameDataTest::anEnchantmentsSourceIsReadFromTheMods()
{
    const auto data = GameData::Build(realFiles());
    QVERIFY2(data->errors().isEmpty(), qPrintable(data->errors().join("; ")));
    const auto source = [&data](const char *line) { return data->EnchantmentSourceOf(line); };

    // A mod of the generation type "enchantment", at a value it gives...
    QCOMPARE(source("24% increased Firestorm explosion Area of Effect"),
             EnchantmentSource::Labyrinth);
    // ...and at one it does not: the mods give 16% and 24%.
    QCOMPARE(source("12% increased Firestorm explosion Area of Effect"),
             EnchantmentSource::Labyrinth);
    // The game data writes "[EnchantmentOfBladesOnHit::1|Word of Blades]".
    QCOMPARE(source("Trigger Word of Blades on Hit"), EnchantmentSource::Labyrinth);
    // One with every spawn weight zero.
    QCOMPARE(source("40% increased Ice Spear Damage"), EnchantmentSource::Labyrinth);
    // One the game data writes on two lines, as one line and as two.
    QCOMPARE(source("+5% chance to Suppress Spell Damage if you've\ntaken Spell Damage Recently"),
             EnchantmentSource::Labyrinth);
    QCOMPARE(source("+5% chance to Suppress Spell Damage if you've"), EnchantmentSource::Labyrinth);

    // The four whose key begins "HarvestFlaskEnchantment".
    QCOMPARE(source("63% increased Duration. -1% to this value when used"),
             EnchantmentSource::HarvestFlask);
    QCOMPARE(source("+88 to Maximum Charges. -1 to this value when used"),
             EnchantmentSource::HarvestFlask);

    // An affix of the mods, and lines no mod here shows: an orb's
    // enchantment on a flask, an anointment.
    QCOMPARE(source("+21 to Intelligence"), EnchantmentSource::Other);
    QCOMPARE(source("Used when Charges reach full"), EnchantmentSource::Other);
    QCOMPARE(source("Allocates Watchtowers"), EnchantmentSource::Other);
    QCOMPARE(source(""), EnchantmentSource::Other);
}

// As for the sides: a mods file that is missing or stops halfway says
// nothing, and errors() names it.
void GameDataTest::anEnchantmentsSourceNeedsTheModsWhole()
{
    const char *line = "24% increased Firestorm explosion Area of Effect";
    const QByteArray firestorm = R"json(
        "EnchantmentFirestormExplosionAreaOfEffect2":{"domain":"item",
            "generation_type":"enchantment","is_essence_only":false,
            "spawn_weights":[{"tag":"helmet","weight":100},{"tag":"default","weight":0}],
            "stats":[{"id":"firestorm_explosion_area_of_effect_+%","max":24,"min":24}],
            "text":"24% increased Firestorm explosion Area of Effect"})json";
    QCOMPARE(affixData("{" + firestorm + "}")->EnchantmentSourceOf(line),
             EnchantmentSource::Labyrinth);

    const auto cut = GameData::Build(affixFiles("{" + firestorm + R"json(,
        "Another":{"domain":"item","generation_ty)json"));
    QCOMPARE(cut->errors().size(), 1);
    QCOMPARE(cut->EnchantmentSourceOf(line), EnchantmentSource::Other);

    GameDataFiles files = realFiles();
    files.mods.clear();
    QCOMPARE(GameData::Build(files)->EnchantmentSourceOf(line), EnchantmentSource::Other);
    QCOMPARE(GameData().EnchantmentSourceOf(line), EnchantmentSource::Other);
}

ACQ_TEST_GUILESS_MAIN(GameDataTest)

#include "tst_gamedata.moc"
