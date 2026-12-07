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
    void withoutTheModsNoLineHasASide();
    void aModsFileThatStopsHalfwayGivesNoSide();
    void aStatTranslationFileThatFailsLeavesNoSide();
    void withoutTheBaseItemsNoLineHasASide();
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
    // The item classes, the base items and the mods. No stat translation
    // file was given, so none failed.
    QCOMPARE(data->errors().size(), 3);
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

    // A line that fits no mod name, and an item the game data does not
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
            "stats":[{"id":"base_maximum_life","max":40,"min":31}]},
        "OnFlasks":{"domain":"flask","generation_type":"suffix","is_essence_only":false,
            "spawn_weights":[{"tag":"default","weight":1000}],
            "stats":[{"id":"base_maximum_life","max":40,"min":31}]},
        "OnRelics":{"domain":"sanctum_relic","generation_type":"suffix","is_essence_only":false,
            "spawn_weights":[{"tag":"default","weight":1000}],
            "stats":[{"id":"base_maximum_life","max":40,"min":31}]},
        "AUniquesMod":{"domain":"item","generation_type":"unique","is_essence_only":false,
            "spawn_weights":[{"tag":"default","weight":1000}],
            "stats":[{"id":"base_maximum_mana","max":40,"min":31}]}})json");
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
            "stats":[{"id":"base_maximum_life","max":40,"min":31}]})json";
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
                "stats":[{"id":"base_maximum_life","max":40,"min":31}]}})json");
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
            "stats":[{"id":"base_maximum_life","max":40,"min":31}]})json";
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
                "stats":[{"id":"base_maximum_life","max":40,"min":31}]}})json");
        QVERIFY2(life(*data, "Gold Ring") == AffixSide::Undecided, spawn_weights.constData());
        QVERIFY2(life(*data, "Coral Amulet") == AffixSide::Undecided, spawn_weights.constData());
    }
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
            "stats":[{"id":"base_maximum_life","max":40,"min":31}]})json";
    const QByteArray other_ring_life = R"json(
        "OtherRingLife":{"domain":"crafted","generation_type":"suffix",
            "is_essence_only":false,"spawn_weights":[],
            "stats":[{"id":"base_maximum_life","max":40,"min":31}]})json";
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

// The mods are filed under the mod names of their stats, which the stat
// translations give. With one of those files unread, a mod whose stat it
// names is filed nowhere, and a line could get the side of the others: no
// line has a side.
void GameDataTest::aStatTranslationFileThatFailsLeavesNoSide()
{
    GameDataFiles files = affixFiles(R"json({
        "OnRings":{"domain":"item","generation_type":"suffix","is_essence_only":false,
            "spawn_weights":[{"tag":"ring","weight":1000},{"tag":"default","weight":0}],
            "stats":[{"id":"base_maximum_life","max":40,"min":31}]}})json");
    QCOMPARE(sideOn(*GameData::Build(files), "Gold Ring", "+35 to maximum Life"), AffixSide::Suffix);

    files.stat_translations.push_back("[{\"English\":[");
    const auto data = GameData::Build(files);
    QCOMPARE(data->errors().size(), 1);
    QVERIFY(data->IsModName("+# to maximum Life"));
    QCOMPARE(sideOn(*data, "Gold Ring", "+35 to maximum Life"), AffixSide::Undecided);
}

// The base items say which domains are a base item's. When they cannot be
// read no item is known, and none has a side: a mod is not asked on an item
// of no domain, whatever it would be asked on.
void GameDataTest::withoutTheBaseItemsNoLineHasASide()
{
    GameDataFiles files = affixFiles(R"json({
        "Craft":{"domain":"crafted","generation_type":"suffix","is_essence_only":false,
            "spawn_weights":[],
            "stats":[{"id":"base_maximum_life","max":40,"min":31}]}})json");
    QCOMPARE(sideOn(*GameData::Build(files), "Gold Ring", "+35 to maximum Life"), AffixSide::Suffix);

    files.base_items.chop(40);
    const auto data = GameData::Build(files);
    QCOMPARE(data->errors().size(), 1);
    QVERIFY2(data->errors().at(0).startsWith("Error parsing RePoE base items: "),
             qPrintable(data->errors().at(0)));
    QCOMPARE(sideOn(*data, "Gold Ring", "+35 to maximum Life"), AffixSide::Undecided);
}

ACQ_TEST_GUILESS_MAIN(GameDataTest)

#include "tst_gamedata.moc"
