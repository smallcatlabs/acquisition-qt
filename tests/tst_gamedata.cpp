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
    void aLineHasTheSideOfTheAffixesThatCanBeOnTheItem();
    void aLineWhoseAffixesTakeBothSidesHasNone();
    void aCraftedLineIsLookedUpAmongTheBenchsModsForTheItemClass();
    void aCraftTheBenchDoesNotOfferIsStillAsked();
    void anItemWithNoneOfAModsTagsIsNotOneOfItsItems();
    void aWeightOfZeroDoesNotKeepAModOffAnItem();
    void fossilUnveiledMercenaryAndEssenceModsCanBeOnGear();
    void withoutTheModsNoLineHasASide();
    void aModsFileThatStopsHalfwayGivesNoSide();
    void aBenchFileThatStopsHalfwayIsNotUsed();
    void aStatTranslationFileThatFailsLeavesNoSide();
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
            .crafting_bench_options = "[]",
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
            .crafting_bench_options = "[]",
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
                .mods = read("mods.json"),
                .crafting_bench_options = read("crafting_bench_options.json")};
    }

    // Game data shaped as RePoE writes it, cut to what the affix lookup
    // reads: a ring, an amulet and a flask, two stats shown by one line
    // each, and the mods and crafting bench options given.
    GameDataFiles affixFiles(const QByteArray &mods, const QByteArray &bench = "[]")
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
            .crafting_bench_options = bench,
        };
    }

    std::shared_ptr<const GameData> affixData(const QByteArray &mods, const QByteArray &bench = "[]")
    {
        const auto data = GameData::Build(affixFiles(mods, bench));
        if (!data->errors().isEmpty()) {
            qFatal("affixData: %s", qPrintable(data->errors().join('\n')));
        }
        return data;
    }

    // The side of a line on a rare item of this base type.
    AffixSide sideOn(const GameData &data,
                     const char *base_type,
                     AffixOrigin origin,
                     const char *line)
    {
        return data.SideOf(data.ClassOf(base_type, poe::FrameType::Rare, std::nullopt),
                           origin,
                           line);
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
    // The item classes, the base items, the mods and the crafting bench
    // options. No stat translation file was given, so none failed.
    QCOMPARE(data->errors().size(), 4);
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
    QCOMPARE(data->errors().size(), 4);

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
// fractured and a rare-only mod by it. The side is that of the mods of the
// game data that show the line and can be on the item. Real game data
// (tests/fixtures/repoe), and lines of real items: a fractured ring's and a
// wand's (the scenes stash-in-folder.json and character-guardian.json), a
// rare map's rare-only line (character-wickerman.json), and the two of the
// ring of #551, whose sides the game's copy gave as Suffix.
void GameDataTest::aLineHasTheSideOfTheAffixesThatCanBeOnTheItem()
{
    const auto data = GameData::Build(realFiles());
    QVERIFY2(data->errors().isEmpty(), qPrintable(data->errors().join('\n')));

    QCOMPARE(sideOn(*data, "Bone Ring", AffixOrigin::Rolled, "+43% to Lightning Resistance"),
             AffixSide::Suffix);
    QCOMPARE(sideOn(*data,
                    "Convoking Wand",
                    AffixOrigin::Rolled,
                    "Minions have +37% to Critical Strike Multiplier"),
             AffixSide::Suffix);
    QCOMPARE(sideOn(*data,
                    "Map (Tier 6)",
                    AffixOrigin::Rolled,
                    "Area contains the Viridian Wildwood"),
             AffixSide::Suffix);
    QCOMPARE(sideOn(*data, "Gold Ring", AffixOrigin::Rolled, "+20% to Lightning Resistance"),
             AffixSide::Suffix);
    QCOMPARE(sideOn(*data, "Gold Ring", AffixOrigin::Crafted, "+21 to Intelligence"),
             AffixSide::Suffix);

    // A line that fits no mod name, and an item the game data does not
    // know.
    QCOMPARE(sideOn(*data, "Gold Ring", AffixOrigin::Rolled, "Has no name"), AffixSide::Undecided);
    QCOMPARE(sideOn(*data, "No Such Ring", AffixOrigin::Rolled, "+20% to Lightning Resistance"),
             AffixSide::Undecided);
    // No mod puts lightning resistance on a map.
    QCOMPARE(sideOn(*data, "Map (Tier 6)", AffixOrigin::Rolled, "+20% to Lightning Resistance"),
             AffixSide::Undecided);

    // The game data keeps a prefix for lightning resistance that no item
    // rolls today, DelveArmourLightningResistance1: every weight is zero,
    // under quiver, shield, body_armour, boots and gloves. Boots made while
    // a fossil gave it can still carry it, fractured too, so on boots the
    // line has no side. It names no tag a ring or a helmet has.
    QCOMPARE(sideOn(*data, "Iron Greaves", AffixOrigin::Rolled, "+30% to Lightning Resistance"),
             AffixSide::Undecided);
    QCOMPARE(sideOn(*data, "Iron Hat", AffixOrigin::Rolled, "+30% to Lightning Resistance"),
             AffixSide::Suffix);
}

// Item Rarity is a prefix and a suffix on a helmet (the game data's
// ItemFoundRarityIncrease and ItemFoundRarityIncreasePrefix), and the line
// is the same. No side is guessed: Path of Building scales a catalyst's
// quality by the side it is told.
void GameDataTest::aLineWhoseAffixesTakeBothSidesHasNone()
{
    const auto data = GameData::Build(realFiles());
    QCOMPARE(sideOn(*data, "Iron Hat", AffixOrigin::Rolled, "+11% to Item Rarity"),
             AffixSide::Undecided);
    QCOMPARE(sideOn(*data, "Gold Ring", AffixOrigin::Rolled, "+11% to Item Rarity"),
             AffixSide::Undecided);
    // The same helmet's lightning resistance has one side, as on any gear.
    QCOMPARE(sideOn(*data, "Iron Hat", AffixOrigin::Rolled, "+30% to Lightning Resistance"),
             AffixSide::Suffix);
}

// A crafted line is looked up among the mods the crafting bench adds to
// items of the class, and nowhere else: the real trigger craft is a suffix
// the bench adds to a wand, no item rolls it, and the bench adds it to no
// ring.
void GameDataTest::aCraftedLineIsLookedUpAmongTheBenchsModsForTheItemClass()
{
    const auto real = GameData::Build(realFiles());
    const char *trigger
        = "Trigger a Socketed Spell when you Use a Skill, with a 8 second Cooldown\n"
          "Spells Triggered this way have 150% more Cost";
    QCOMPARE(sideOn(*real, "Convoking Wand", AffixOrigin::Crafted, trigger), AffixSide::Suffix);
    QCOMPARE(sideOn(*real, "Convoking Wand", AffixOrigin::Rolled, trigger), AffixSide::Undecided);
    QCOMPARE(sideOn(*real, "Gold Ring", AffixOrigin::Crafted, trigger), AffixSide::Undecided);

    // Two crafted mods show one line, as the local and the global form of
    // a stat do: the bench adds the prefix to rings and the suffix to
    // amulets.
    const auto data = affixData(
        R"json({
            "RingLife":{"domain":"crafted","generation_type":"prefix","is_essence_only":false,
                "spawn_weights":[{"tag":"default","weight":0}],
                "stats":[{"id":"base_maximum_life","max":40,"min":31}]},
            "AmuletLife":{"domain":"crafted","generation_type":"suffix","is_essence_only":false,
                "spawn_weights":[{"tag":"default","weight":0}],
                "stats":[{"id":"base_maximum_life","max":40,"min":31}]}})json",
        R"json([
            {"actions":{"add_explicit_mod":"RingLife"},"item_classes":["Ring"]},
            {"actions":{"add_explicit_mod":"AmuletLife"},"item_classes":["Amulet"]},
            {"actions":{"change_socket_count":2},"item_classes":["Ring","Amulet"]}])json");
    QCOMPARE(sideOn(*data, "Gold Ring", AffixOrigin::Crafted, "+35 to maximum Life"),
             AffixSide::Prefix);
    QCOMPARE(sideOn(*data, "Coral Amulet", AffixOrigin::Crafted, "+35 to maximum Life"),
             AffixSide::Suffix);
    QCOMPARE(sideOn(*data, "Small Life Flask", AffixOrigin::Crafted, "+35 to maximum Life"),
             AffixSide::Undecided);
    // A crafted mod is not one an item rolls.
    QCOMPARE(sideOn(*data, "Gold Ring", AffixOrigin::Rolled, "+35 to maximum Life"),
             AffixSide::Undecided);
}

// The bench of today is not the bench an item was crafted at: the game data
// keeps 869 crafted prefixes and suffixes no option of the bench adds. Such a
// craft is asked wherever its spawn weights do not rule it out, like any mod
// (anItemWithNoneOfAModsTagsIsNotOneOfItsItems). The real one that shows
// "increased Armour" beside the bench's prefixes is a suffix that names no
// tag, StrIntMasterCraftedArmourRating.
void GameDataTest::aCraftTheBenchDoesNotOfferIsStillAsked()
{
    const QByteArray ring_life = R"json(
        "RingLife":{"domain":"crafted","generation_type":"prefix","is_essence_only":false,
            "spawn_weights":[],
            "stats":[{"id":"base_maximum_life","max":40,"min":31}]})json";
    const QByteArray bench = R"json([
        {"actions":{"add_explicit_mod":"RingLife"},"item_classes":["Ring"]}])json";
    const auto life = [](const GameData &data, const char *base_type) {
        return sideOn(data, base_type, AffixOrigin::Crafted, "+35 to maximum Life");
    };

    // It names the amulet's tag, with the zero every crafted mod has: it
    // can be on an amulet, and a ring has none of its tags.
    const auto tagged = affixData("{" + ring_life + R"json(,
        "OldAmuletLife":{"domain":"crafted","generation_type":"suffix","is_essence_only":false,
            "spawn_weights":[{"tag":"amulet","weight":0},{"tag":"default","weight":0}],
            "stats":[{"id":"base_maximum_life","max":40,"min":31}]}})json",
                                  bench);
    QCOMPARE(life(*tagged, "Gold Ring"), AffixSide::Prefix);
    QCOMPARE(life(*tagged, "Coral Amulet"), AffixSide::Suffix);

    // It names no tag, so nothing says where it was: it is asked on every
    // item, and on a ring the line has no side.
    const auto anywhere = affixData("{" + ring_life + R"json(,
        "OldLife":{"domain":"crafted","generation_type":"suffix","is_essence_only":false,
            "spawn_weights":[{"tag":"default","weight":0}],
            "stats":[{"id":"base_maximum_life","max":40,"min":31}]}})json",
                                    bench);
    QCOMPARE(life(*anywhere, "Gold Ring"), AffixSide::Undecided);
    QCOMPARE(life(*anywhere, "Coral Amulet"), AffixSide::Suffix);
    // An item the game data does not know has no side, whatever is asked
    // everywhere.
    QCOMPARE(life(*anywhere, "No Such Ring"), AffixSide::Undecided);
    // It is a craft, not a mod an item rolls.
    QCOMPARE(sideOn(*anywhere, "Coral Amulet", AffixOrigin::Rolled, "+35 to maximum Life"),
             AffixSide::Undecided);
}

// A mod's spawn weights name the kinds of item it is about. An item with
// none of the tags a mod names, where the mod gives "default" no weight, is
// not one of its items. A mod of another domain is on no item of this one.
void GameDataTest::anItemWithNoneOfAModsTagsIsNotOneOfItsItems()
{
    const auto data = affixData(R"json({
        "OnAmulets":{"domain":"item","generation_type":"prefix","is_essence_only":false,
            "spawn_weights":[{"tag":"amulet","weight":1000},{"tag":"default","weight":0}],
            "stats":[{"id":"base_maximum_life","max":40,"min":31}]},
        "OnRings":{"domain":"item","generation_type":"suffix","is_essence_only":false,
            "spawn_weights":[{"tag":"ring","weight":1000},{"tag":"default","weight":0}],
            "stats":[{"id":"base_maximum_life","max":40,"min":31}]},
        "OnFlasks":{"domain":"flask","generation_type":"suffix","is_essence_only":false,
            "spawn_weights":[{"tag":"default","weight":1000}],
            "stats":[{"id":"base_maximum_mana","max":40,"min":31}]},
        "AUniquesMod":{"domain":"item","generation_type":"unique","is_essence_only":false,
            "spawn_weights":[{"tag":"default","weight":1000}],
            "stats":[{"id":"base_maximum_mana","max":40,"min":31}]}})json");
    QCOMPARE(sideOn(*data, "Gold Ring", AffixOrigin::Rolled, "+35 to maximum Life"),
             AffixSide::Suffix);
    QCOMPARE(sideOn(*data, "Coral Amulet", AffixOrigin::Rolled, "+35 to maximum Life"),
             AffixSide::Prefix);
    QCOMPARE(sideOn(*data, "Small Life Flask", AffixOrigin::Rolled, "+35 to maximum Life"),
             AffixSide::Undecided);
    QCOMPARE(sideOn(*data, "Small Life Flask", AffixOrigin::Rolled, "+35 to maximum Mana"),
             AffixSide::Suffix);
    // A mod that is neither a prefix nor a suffix has no side to give.
    QCOMPARE(sideOn(*data, "Gold Ring", AffixOrigin::Rolled, "+35 to maximum Mana"),
             AffixSide::Undecided);
}

// A weight of zero under a tag the item has says the mod does not roll there
// today. It does not say the mod is not on an item that exists: the game
// data writes a mod taken out of the pool, and one taken off one kind of
// item, with its tags kept and their weights zero. Such a mod is still
// asked, so a line it shows from the other side has no side (#551: no side
// is guessed).
void GameDataTest::aWeightOfZeroDoesNotKeepAModOffAnItem()
{
    const QByteArray rolls = R"json(
        "Rolls":{"domain":"item","generation_type":"suffix","is_essence_only":false,
            "spawn_weights":[{"tag":"ring","weight":1000},{"tag":"amulet","weight":1000},
                             {"tag":"default","weight":0}],
            "stats":[{"id":"base_maximum_life","max":40,"min":31}]})json";
    const auto life = [](const GameData &data, const char *base_type) {
        return sideOn(data, base_type, AffixOrigin::Rolled, "+35 to maximum Life");
    };
    QCOMPARE(life(*affixData("{" + rolls + "}"), "Gold Ring"), AffixSide::Suffix);

    // Taken out of the pool: every weight is zero, as the real
    // DelveArmourLightningResistance1 has them.
    const auto retired = affixData("{" + rolls + R"json(,
        "Retired":{"domain":"item","generation_type":"prefix","is_essence_only":false,
            "spawn_weights":[{"tag":"ring","weight":0},{"tag":"default","weight":0}],
            "stats":[{"id":"base_maximum_life","max":40,"min":31}]}})json");
    QCOMPARE(life(*retired, "Gold Ring"), AffixSide::Undecided);
    // It names no tag an amulet has.
    QCOMPARE(life(*retired, "Coral Amulet"), AffixSide::Suffix);

    // Taken off rings and still rolled on amulets.
    const auto moved = affixData("{" + rolls + R"json(,
        "Moved":{"domain":"item","generation_type":"prefix","is_essence_only":false,
            "spawn_weights":[{"tag":"ring","weight":0},{"tag":"amulet","weight":1000},
                             {"tag":"default","weight":0}],
            "stats":[{"id":"base_maximum_life","max":40,"min":31}]}})json");
    QCOMPARE(life(*moved, "Gold Ring"), AffixSide::Undecided);
    QCOMPARE(life(*moved, "Coral Amulet"), AffixSide::Undecided);

    // Kept off rings by name and rolled on everything else, as the real
    // IncreasedLife mods are kept off weapons.
    const auto all_but = affixData("{" + rolls + R"json(,
        "AllBut":{"domain":"item","generation_type":"prefix","is_essence_only":false,
            "spawn_weights":[{"tag":"ring","weight":0},{"tag":"default","weight":1000}],
            "stats":[{"id":"base_maximum_life","max":40,"min":31}]}})json");
    QCOMPARE(life(*all_but, "Gold Ring"), AffixSide::Undecided);
    QCOMPARE(life(*all_but, "Coral Amulet"), AffixSide::Undecided);
    // Still a mod for gear, not for a flask.
    QCOMPARE(life(*all_but, "Small Life Flask"), AffixSide::Undecided);
}

// A mod reaches gear in other ways than by being rolled: from a fossil (the
// game data's domain "delve"), from an unveiling ("unveiled"), from a
// mercenary's gear ("mercenary"), and from an essence, whose mods name no
// tag at all. Such a mod can be the one a fractured line shows, so it is
// asked too, and a line it shows from the other side has no side.
void GameDataTest::fossilUnveiledMercenaryAndEssenceModsCanBeOnGear()
{
    const QByteArray rolled_prefix = R"json(
        "Rolled":{"domain":"item","generation_type":"prefix","is_essence_only":false,
            "spawn_weights":[{"tag":"ring","weight":1000},{"tag":"default","weight":0}],
            "stats":[{"id":"base_maximum_life","max":40,"min":31}]})json";
    const auto with = [&rolled_prefix](const QByteArray &other) {
        return affixData("{" + rolled_prefix + "," + other + "}");
    };
    const auto life = [](const GameData &data, const char *base_type) {
        return sideOn(data, base_type, AffixOrigin::Rolled, "+35 to maximum Life");
    };

    QCOMPARE(life(*affixData("{" + rolled_prefix + "}"), "Gold Ring"), AffixSide::Prefix);

    for (const QByteArray domain : {"delve", "unveiled", "mercenary"}) {
        const auto data = with(R"json(
            "Other":{"domain":")json"
                               + domain + R"json(","generation_type":"suffix",
                "is_essence_only":false,
                "spawn_weights":[{"tag":"ring","weight":500},{"tag":"default","weight":0}],
                "stats":[{"id":"base_maximum_life","max":40,"min":31}]})json");
        QCOMPARE(life(*data, "Gold Ring"), AffixSide::Undecided);
        // Narrowed by its tags as a rolled mod is: it is not on an amulet,
        // and nor is the rolled one.
        QCOMPARE(life(*data, "Coral Amulet"), AffixSide::Undecided);
        // It is a mod for gear, not for a flask.
        QCOMPARE(life(*data, "Small Life Flask"), AffixSide::Undecided);
    }

    const auto essence = with(R"json(
        "Essence":{"domain":"item","generation_type":"suffix","is_essence_only":true,
            "spawn_weights":[{"tag":"default","weight":0}],
            "stats":[{"id":"base_maximum_life","max":40,"min":31}]})json");
    QCOMPARE(life(*essence, "Gold Ring"), AffixSide::Undecided);
    // Its spawn weights name no tag, so nothing says which items the
    // essence works on: alone on an amulet, it gives its side. Whether an
    // essence gives it is not what decides: a mod that names no tag and is
    // no essence's is asked everywhere too.
    QCOMPARE(life(*essence, "Coral Amulet"), AffixSide::Suffix);
    const auto unnamed = with(R"json(
        "Unnamed":{"domain":"item","generation_type":"suffix","is_essence_only":false,
            "spawn_weights":[{"tag":"default","weight":0}],
            "stats":[{"id":"base_maximum_life","max":40,"min":31}]})json");
    QCOMPARE(life(*unnamed, "Gold Ring"), AffixSide::Undecided);
    QCOMPARE(life(*unnamed, "Coral Amulet"), AffixSide::Suffix);
    QCOMPARE(life(*unnamed, "Small Life Flask"), AffixSide::Undecided);
}

// The mods file is the one an installation from before #551 does not have
// until its next download. Without it no line has a side, errors() names the
// file, and everything else is as it was. Without the crafting bench's
// options nothing says which classes a craft is for: every craft is asked as
// one the bench does not offer, so a line has the side all crafts that show
// it agree on, as Intelligence has, and no side where they do not.
void GameDataTest::withoutTheModsNoLineHasASide()
{
    GameDataFiles files = realFiles();
    files.mods.clear();
    const auto no_mods = GameData::Build(files);
    QCOMPARE(no_mods->errors().size(), 1);
    QVERIFY2(no_mods->errors().at(0).startsWith("Error parsing RePoE mods: "),
             qPrintable(no_mods->errors().at(0)));
    QCOMPARE(sideOn(*no_mods, "Bone Ring", AffixOrigin::Rolled, "+43% to Lightning Resistance"),
             AffixSide::Undecided);
    QCOMPARE(sideOn(*no_mods, "Gold Ring", AffixOrigin::Crafted, "+21 to Intelligence"),
             AffixSide::Undecided);
    QCOMPARE(no_mods->ClassOf("Bone Ring", poe::FrameType::Rare, std::nullopt).name,
             QString("Rings"));
    QVERIFY(no_mods->IsModName("+#% to Lightning Resistance"));

    files = realFiles();
    files.crafting_bench_options = "{not json";
    const auto no_bench = GameData::Build(files);
    QCOMPARE(no_bench->errors().size(), 1);
    QVERIFY2(no_bench->errors().at(0).startsWith("Error parsing RePoE crafting bench options: "),
             qPrintable(no_bench->errors().at(0)));
    QCOMPARE(sideOn(*no_bench, "Bone Ring", AffixOrigin::Rolled, "+43% to Lightning Resistance"),
             AffixSide::Suffix);
    QCOMPARE(sideOn(*no_bench, "Gold Ring", AffixOrigin::Crafted, "+21 to Intelligence"),
             AffixSide::Suffix);
}

// A download cut short leaves a mods file that stops in the middle. What
// was read before the break is not a table to answer from: a line would get
// the side of the mods that happened to come first. Here the entry read is
// one the bench adds to rings, and the one lost is the suffix that shows the
// same line there.
void GameDataTest::aModsFileThatStopsHalfwayGivesNoSide()
{
    const QByteArray ring_life = R"json(
        "RingLife":{"domain":"crafted","generation_type":"prefix","is_essence_only":false,
            "spawn_weights":[],
            "stats":[{"id":"base_maximum_life","max":40,"min":31}]})json";
    const QByteArray other_ring_life = R"json(
        "OtherRingLife":{"domain":"crafted","generation_type":"suffix",
            "is_essence_only":false,"spawn_weights":[],
            "stats":[{"id":"base_maximum_life","max":40,"min":31}]})json";
    const QByteArray bench = R"json([
        {"actions":{"add_explicit_mod":"RingLife"},"item_classes":["Ring"]},
        {"actions":{"add_explicit_mod":"OtherRingLife"},"item_classes":["Ring"]}])json";
    const auto life = [](const GameData &data, AffixOrigin origin) {
        return sideOn(data, "Gold Ring", origin, "+35 to maximum Life");
    };

    // Whole, the two disagree; and the first alone is a prefix.
    QCOMPARE(life(*affixData("{" + ring_life + "," + other_ring_life + "}", bench),
                  AffixOrigin::Crafted),
             AffixSide::Undecided);
    QCOMPARE(life(*affixData("{" + ring_life + "}", bench), AffixOrigin::Crafted),
             AffixSide::Prefix);

    const QByteArray cut = "{" + ring_life + R"json(,
        "OtherRingLife":{"domain":"crafted","generation_ty)json";
    const auto data = GameData::Build(affixFiles(cut, bench));
    QCOMPARE(data->errors().size(), 1);
    QVERIFY2(data->errors().at(0).startsWith("Error parsing RePoE mods: "),
             qPrintable(data->errors().at(0)));
    QCOMPARE(life(*data, AffixOrigin::Crafted), AffixSide::Undecided);

    // The same for a mod an item rolls.
    const QByteArray rolled_cut = R"json({
        "OnRings":{"domain":"item","generation_type":"prefix","is_essence_only":false,
            "spawn_weights":[{"tag":"ring","weight":1000},{"tag":"default","weight":0}],
            "stats":[{"id":"base_maximum_life","max":40,"min":31}]},
        "AlsoOnRings":{"domain":"item","generation_ty)json";
    const auto rolled = GameData::Build(affixFiles(rolled_cut));
    QCOMPARE(rolled->errors().size(), 1);
    QCOMPARE(life(*rolled, AffixOrigin::Rolled), AffixSide::Undecided);
}

// The bench's options cut short are not used either: what was read would
// say a craft is for the classes that came before the break and no other.
// Without the bench nothing says which classes a craft is for, so every
// craft is asked wherever its spawn weights do not rule it out.
void GameDataTest::aBenchFileThatStopsHalfwayIsNotUsed()
{
    const QByteArray mods = R"json({
        "Life":{"domain":"crafted","generation_type":"prefix","is_essence_only":false,
            "spawn_weights":[],
            "stats":[{"id":"base_maximum_life","max":40,"min":31}]},
        "AmuletLife":{"domain":"crafted","generation_type":"suffix","is_essence_only":false,
            "spawn_weights":[],
            "stats":[{"id":"base_maximum_life","max":40,"min":31}]}})json";
    const QByteArray whole = R"json([
        {"actions":{"add_explicit_mod":"Life"},"item_classes":["Ring"]},
        {"actions":{"add_explicit_mod":"AmuletLife"},"item_classes":["Amulet"]},
        {"actions":{"add_explicit_mod":"Life"},"item_classes":["Amulet"]}])json";
    const QByteArray cut = R"json([
        {"actions":{"add_explicit_mod":"Life"},"item_classes":["Ring"]},
        {"actions":{"add_explicit_mod":"AmuletLife"},"item_classes":["Amulet"]},
        {"actions":{"add_explicit_mod":"Life"},"item_cla)json";
    const auto life = [](const GameData &data, const char *base_type) {
        return sideOn(data, base_type, AffixOrigin::Crafted, "+35 to maximum Life");
    };

    QCOMPARE(life(*affixData(mods, whole), "Coral Amulet"), AffixSide::Undecided);
    QCOMPARE(life(*affixData(mods, whole), "Gold Ring"), AffixSide::Prefix);

    const auto data = GameData::Build(affixFiles(mods, cut));
    QCOMPARE(data->errors().size(), 1);
    QVERIFY2(data->errors().at(0).startsWith("Error parsing RePoE crafting bench options: "),
             qPrintable(data->errors().at(0)));
    // Read as far as it went, the amulet's line would be a suffix.
    QCOMPARE(life(*data, "Coral Amulet"), AffixSide::Undecided);
    QCOMPARE(life(*data, "Gold Ring"), AffixSide::Undecided);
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
    QCOMPARE(sideOn(*GameData::Build(files), "Gold Ring", AffixOrigin::Rolled, "+35 to maximum Life"),
             AffixSide::Suffix);

    files.stat_translations.push_back("[{\"English\":[");
    const auto data = GameData::Build(files);
    QCOMPARE(data->errors().size(), 1);
    QVERIFY(data->IsModName("+# to maximum Life"));
    QCOMPARE(sideOn(*data, "Gold Ring", AffixOrigin::Rolled, "+35 to maximum Life"),
             AffixSide::Undecided);
}

ACQ_TEST_GUILESS_MAIN(GameDataTest)

#include "tst_gamedata.moc"
