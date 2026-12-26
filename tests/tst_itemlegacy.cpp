// SPDX-License-Identifier: GPL-3.0-or-later

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QTest>

#include <memory>
#include <vector>

#include "cruciblerecords.h"
#include "gamedata.h"
#include "item.h"
#include "itemlegacy/itemlegacy.h"
#include "itemlocation.h"
#include "legacyreference.h"
#include "poe/types/stashtab.h"
#include "testfixtures.h"
#include "testsuite.h"

// The kinds of legacy item an Item is of (#836): worked out once when it is
// built, each kind by a rule of its own, and none for an item outside a
// permanent league of Path of Exile 1.
class ItemLegacyTest : public QObject
{
    Q_OBJECT

private slots:
    void everyKindHasANameOfItsOwn();
    void aLeagueNamedWithTheStandingWordsAloneIsPermanent_data();
    void aLeagueNamedWithTheStandingWordsAloneIsPermanent();
    void anOrdinaryItemIsOfNoKind();
    void anItemWithACrucibleTreeIsCrucible();
    void aTreeWithNoNodeAllocatedIsEnough();
    void aScourgedItemIsScourged_data();
    void aScourgedItemIsScourged();
    void aSynthesisedItemIsSynthesisedUnlessItCanStillBeMade_data();
    void aSynthesisedItemIsSynthesisedUnlessItCanStillBeMade();
    void aFracturedUniqueIsFracturedUnique_data();
    void aFracturedUniqueIsFracturedUnique();
    void anItemCanBeOfTwoKinds();
    void aHelmetEnchantedInTheLabyrinthIsLabyrinthEnchanted();
    void anEnchantmentTheLabyrinthGaveIsOne_data();
    void anEnchantmentTheLabyrinthGaveIsOne();
    void anEnchantmentOfAnotherSourceIsNotTheLabyrinths();
    void aLabyrinthEnchantmentIsOnAHelmetGlovesBootsOrABelt();
    void withoutGameDataNoEnchantmentIsKnown();
    void anItemWithAnIncubatorIsIncubated();
    void aFlaskEnchantedInTheSacredGroveIsHarvestEnchanted_data();
    void aFlaskEnchantedInTheSacredGroveIsHarvestEnchanted();
    void aFlaskEnchantedByAnOrbIsNotHarvestEnchanted();
    void onlyAnItemOfAPermanentLeagueHasKinds_data();
    void onlyAnItemOfAPermanentLeagueHasKinds();
    void anItemOfPathOfExile2HasNoKinds();
    void anItemOfATypeThatCanNoLongerBeObtainedIsDiscontinued_data();
    void anItemOfATypeThatCanNoLongerBeObtainedIsDiscontinued();
    void aUniqueThatCanNoLongerBeObtainedIsDiscontinued_data();
    void aUniqueThatCanNoLongerBeObtainedIsDiscontinued();
    void aUniqueOnABaseTypeItNoLongerDropsOnIsDiscontinued();
    void anUnidentifiedUniqueThatCanBeOneOfTodayIsLeftAlone();
    void anUnidentifiedUniqueThatCanOnlyBeAnOldOneIsDiscontinued();
    void aMediumClusterJewelOfATypeNowOnSmallOnesIsDiscontinued_data();
    void aMediumClusterJewelOfATypeNowOnSmallOnesIsDiscontinued();
    void onlyAUniqueIsLookedUpByItsName();
    void aUniqueUnderANameNewCopiesDoNotHaveIsARenamedUnique();
    void aDiscontinuedItemOfAChallengeLeagueIsNoLegacyItem();
    void withoutTheDatasetNothingIsLookedUpByName();
};

namespace {

    // A rare belt as the stash API sends one, in `league`, with `members`
    // after its own. No league at all when `league` is null.
    QByteArray belt(const QString &league, const QString &members = {})
    {
        return QString(R"json({
            "verified": false,
            "w": 2,
            "h": 1,
            "icon": "https://web.poecdn.com/image/test.png",
            %1
            "id": "0f1e2d3c4b5a69788796a5b4c3d2e1f00f1e2d3c4b5a69788796a5b4c3d2e1f0",
            "name": "Rune Clasp",
            "typeLine": "Leather Belt",
            "baseType": "Leather Belt",
            "rarity": "Rare",
            "identified": true,
            "ilvl": 84,
            "explicitMods": [{"description": "+12 to Intelligence"}],
            "frameType": 2,
            "x": 0,
            "y": 0%2
        })json")
            .arg(league.isNull() ? QString() : QString(R"("league": "%1",)").arg(league), members)
            .toUtf8();
    }

    Item build(const QByteArray &json, const ItemLocation &location = makeTestStashLocation())
    {
        return makeTestItem(json.constData(), location);
    }

    // `record` with its league replaced.
    QByteArray inLeague(const char *record, const QString &league)
    {
        QJsonObject item = QJsonDocument::fromJson(record).object();
        item.insert("league", league);
        return QJsonDocument(item).toJson();
    }

    std::vector<LegacyKind> kindsOf(const Item &item)
    {
        std::vector<LegacyKind> kinds;
        for (const ItemLegacy &entry : item.legacy()) {
            kinds.push_back(entry.kind);
        }
        return kinds;
    }

    // Real game data (tests/fixtures/repoe/README.md): the base items name
    // an item's class, and the mods say which enchantments were the
    // Labyrinth's and which the Sacred Grove's.
    const GameData &realGameData()
    {
        static const std::shared_ptr<const GameData> data = [] {
            const auto read = [](const char *name) {
                QFile file(QFINDTESTDATA(QString("fixtures/repoe/%1").arg(name)));
                if (!file.open(QIODevice::ReadOnly)) {
                    qFatal("missing RePoE fixture %s", name);
                }
                return file.readAll();
            };
            return GameData::Build({.item_classes = read("item_classes.min.json"),
                                    .base_items = read("base_items.json"),
                                    .mods = read("mods.json")});
        }();
        return *data;
    }

    // An item of the base type `base` as the stash API sends one, in
    // Standard, with these enchantment lines.
    QByteArray enchanted(const QString &base, const QStringList &lines)
    {
        QJsonObject item = QJsonDocument::fromJson(belt("Standard")).object();
        item.insert("typeLine", base);
        item.insert("baseType", base);
        item.insert("enchantMods", QJsonArray::fromStringList(lines));
        return QJsonDocument(item).toJson();
    }

    Item buildReal(const QByteArray &json)
    {
        return makeTestItem(realGameData(), json.constData(), makeTestStashLocation());
    }

    // The game data of Path of Exile 1 as far as these kinds read it: the
    // legacy reference dataset the application carries (#840).
    const GameData &referenceData()
    {
        static const std::shared_ptr<const GameData> data = [] {
            QFile file(LegacyReference::BundledPath());
            if (!file.open(QIODevice::ReadOnly)) {
                qFatal("the legacy reference dataset is not in the resources");
            }
            return GameData::Build({.legacy_reference = file.readAll()});
        }();
        return *data;
    }

    // An item as the stash API sends one, as far as a lookup by name reads
    // it: its frame, its rarity where it has one, and its three names. A
    // magic item's type line has its affixes and its base type does not.
    QByteArray named(int frame,
                     const QString &rarity,
                     const QString &name,
                     const QString &type_line,
                     const QString &base_type,
                     const QString &league = "Standard",
                     bool identified = true)
    {
        return QString(R"json({
            "verified": false,
            "w": 1,
            "h": 1,
            "icon": "https://web.poecdn.com/image/test.png",
            "league": "%1",
            "id": "1a2b3c4d5e6f708192a3b4c5d6e7f8091a2b3c4d5e6f708192a3b4c5d6e7f809",
            "name": "%2",
            "typeLine": "%3",
            "baseType": "%4",
            %5
            "identified": %6,
            "ilvl": 0,
            "frameType": %7,
            "x": 0,
            "y": 0
        })json")
            .arg(league,
                 name,
                 type_line,
                 base_type,
                 rarity.isEmpty() ? QString() : QString(R"("rarity": "%1",)").arg(rarity),
                 identified ? "true" : "false")
            .arg(frame)
            .toUtf8();
    }

    QByteArray unique(const QString &name, const QString &base_type, int frame = 3)
    {
        return named(frame, "Unique", name, base_type, base_type);
    }

    Item looked(const QByteArray &json)
    {
        return makeTestItem(referenceData(), json.constData(), makeTestStashLocation());
    }

    const QString kScourged = R"json(,
        "scourgeMods": [
            "+1 to maximum number of Raised Zombies",
            "53% reduced Effect of Non-Damaging Ailments"
        ],
        "scourged": {"tier": 3},
        "corrupted": true)json";

} // namespace

void ItemLegacyTest::everyKindHasANameOfItsOwn()
{
    QSet<QString> names;
    for (const LegacyKind kind : LegacyKinds()) {
        QVERIFY(!LegacyKindName(kind).isEmpty());
        names.insert(LegacyKindName(kind));
    }
    QCOMPARE(names.size(), qsizetype(LegacyKinds().size()));
    QCOMPARE(LegacyKindName(LegacyKind::Crucible), "Crucible");
    QCOMPARE(LegacyKindName(LegacyKind::Scourged), "Scourged");
    QCOMPARE(LegacyKindName(LegacyKind::Synthesised), "Synthesised");
    QCOMPARE(LegacyKindName(LegacyKind::FracturedUnique), "Fractured unique");
    QCOMPARE(LegacyKindName(LegacyKind::LabyrinthEnchantment), "Labyrinth enchantment");
    QCOMPARE(LegacyKindName(LegacyKind::Incubated), "Incubated");
    QCOMPARE(LegacyKindName(LegacyKind::HarvestFlaskEnchantment), "Harvest flask enchantment");
    QCOMPARE(LegacyKindName(LegacyKind::Discontinued), "Discontinued");
    QCOMPARE(LegacyKindName(LegacyKind::RenamedUnique), "Renamed");
    QCOMPARE(LegacyKindName(LegacyKind::BaseImplicit), "Base implicit");
}

void ItemLegacyTest::aLeagueNamedWithTheStandingWordsAloneIsPermanent_data()
{
    QTest::addColumn<QString>("league");
    QTest::addColumn<bool>("permanent");
    // As the stash API names them in the repository's sample.
    QTest::newRow("Standard") << "Standard" << true;
    QTest::newRow("Hardcore") << "Hardcore" << true;
    QTest::newRow("Solo Self-Found") << "Solo Self-Found" << true;
    // The other spellings of the permanent leagues.
    QTest::newRow("Hardcore SSF") << "Hardcore SSF" << true;
    QTest::newRow("SSF Standard") << "SSF Standard" << true;
    QTest::newRow("SSF Hardcore") << "SSF Hardcore" << true;
    QTest::newRow("Ruthless") << "Ruthless" << true;
    QTest::newRow("Hardcore Ruthless") << "Hardcore Ruthless" << true;
    QTest::newRow("SSF Ruthless") << "SSF Ruthless" << true;
    QTest::newRow("Hardcore SSF Ruthless") << "Hardcore SSF Ruthless" << true;
    // A challenge league and its forms, an event, a private league.
    QTest::newRow("Covens") << "Covens" << false;
    QTest::newRow("Hardcore Covens") << "Hardcore Covens" << false;
    QTest::newRow("SSF Covens") << "SSF Covens" << false;
    QTest::newRow("Ruthless Covens") << "Ruthless Covens" << false;
    QTest::newRow("Conquerors of Wraeclast") << "Conquerors of Wraeclast" << false;
    QTest::newRow("a private league") << "Covens (PL12345)" << false;
    QTest::newRow("a private league of Standard") << "Standard (PL12345)" << false;
    QTest::newRow("no name") << "" << false;
    QTest::newRow("spaces") << "  " << false;
    QTest::newRow("another case") << "standard" << false;
}

void ItemLegacyTest::aLeagueNamedWithTheStandingWordsAloneIsPermanent()
{
    QFETCH(QString, league);
    QFETCH(bool, permanent);
    QCOMPARE(IsPermanentLeague(league), permanent);
}

void ItemLegacyTest::anOrdinaryItemIsOfNoKind()
{
    const Item item = build(belt("Standard"));
    QVERIFY(item.legacy().empty());
    for (const LegacyKind kind : LegacyKinds()) {
        QVERIFY(!item.IsLegacy(kind));
    }
}

// The five records are items of Standard, as the stash API sent them.
void ItemLegacyTest::anItemWithACrucibleTreeIsCrucible()
{
    for (const char *record :
         {kCrucibleMaul, kCrucibleWand, kCrucibleStaff, kCrucibleBow, kCrucibleAxe}) {
        const Item item = makeTestItem(record, makeTestStashLocation());
        QCOMPARE(item.legacy(),
                 (std::vector<ItemLegacy>{
                     {LegacyKind::Crucible, "has a crucible passive skill tree"}}));
        QVERIFY(item.IsLegacy(LegacyKind::Crucible));
        QVERIFY(!item.IsLegacy(LegacyKind::Scourged));
    }
}

// The tree is what cannot be made any more, not what was allocated in it.
void ItemLegacyTest::aTreeWithNoNodeAllocatedIsEnough()
{
    QJsonObject maul = QJsonDocument::fromJson(kCrucibleMaul).object();
    QJsonObject crucible = maul.value("crucible").toObject();
    QJsonObject nodes = crucible.value("nodes").toObject();
    int allocated = 0;
    for (const QString &key : nodes.keys()) {
        QJsonObject node = nodes.value(key).toObject();
        allocated += node.contains("allocated") ? 1 : 0;
        node.remove("allocated");
        nodes.insert(key, node);
    }
    QVERIFY(allocated > 0);
    crucible.insert("nodes", nodes);
    maul.insert("crucible", crucible);
    maul.remove("crucibleMods");

    const Item item = build(QJsonDocument(maul).toJson());
    QVERIFY(item.text_mods().at("crucibleMods").empty());
    QCOMPARE(kindsOf(item), std::vector{LegacyKind::Crucible});
}

void ItemLegacyTest::aScourgedItemIsScourged_data()
{
    QTest::addColumn<QString>("members");
    QTest::addColumn<QString>("reason");
    // Scourged gear has the tier and the mods the scourging gave it.
    QTest::newRow("tier and mods") << kScourged << "is scourged (tier 3)";
    // A scourged map has the tier alone.
    QTest::newRow("tier alone") << R"json(, "scourged": {"tier": 10})json"
                                << "is scourged (tier 10)";
    QTest::newRow("mods alone") << R"json(,
        "scourgeMods": ["+1 to maximum number of Raised Zombies"])json"
                                << "has a scourge mod";
}

void ItemLegacyTest::aScourgedItemIsScourged()
{
    QFETCH(QString, members);
    QFETCH(QString, reason);
    const Item item = build(belt("Standard", members));
    QCOMPARE(item.legacy(), (std::vector<ItemLegacy>{{LegacyKind::Scourged, reason}}));
    QVERIFY(item.IsLegacy(LegacyKind::Scourged));
    QVERIFY(!item.IsLegacy(LegacyKind::Crucible));
}

// In the order of LegacyKinds(), whatever the order of the item's members.
// Since 3.29.0 an item that is not unique is synthesised only by corrupting
// a Synthesis unique into a rare item.
void ItemLegacyTest::aSynthesisedItemIsSynthesisedUnlessItCanStillBeMade_data()
{
    QTest::addColumn<QString>("rarity");
    QTest::addColumn<bool>("synthesised");
    QTest::addColumn<bool>("corrupted");
    QTest::addColumn<bool>("legacy");
    QTest::newRow("normal") << "Normal" << true << false << true;
    QTest::newRow("magic") << "Magic" << true << false << true;
    QTest::newRow("rare") << "Rare" << true << false << true;
    QTest::newRow("unique") << "Unique" << true << false << false;
    QTest::newRow("corrupted normal") << "Normal" << true << true << true;
    QTest::newRow("corrupted magic") << "Magic" << true << true << true;
    QTest::newRow("corrupted rare") << "Rare" << true << true << false;
    QTest::newRow("corrupted unique") << "Unique" << true << true << false;
    QTest::newRow("rare, not synthesised") << "Rare" << false << false << false;
}

void ItemLegacyTest::aSynthesisedItemIsSynthesisedUnlessItCanStillBeMade()
{
    QFETCH(QString, rarity);
    QFETCH(bool, synthesised);
    QFETCH(bool, corrupted);
    QFETCH(bool, legacy);
    QJsonObject json = QJsonDocument::fromJson(belt("Standard")).object();
    json.insert("rarity", rarity);
    json.insert("frameType", QStringList{"Normal", "Magic", "Rare", "Unique"}.indexOf(rarity));
    if (synthesised) {
        json.insert("synthesised", true);
    }
    if (corrupted) {
        json.insert("corrupted", true);
    }
    const Item item = build(QJsonDocument(json).toJson());
    QCOMPARE(item.legacy(),
             legacy ? (std::vector<ItemLegacy>{
                          {LegacyKind::Synthesised, "is synthesised, and not unique"}})
                    : std::vector<ItemLegacy>{});
}

// The game flags the item and the line, as the two real fractured uniques
// seen were (#844). No unique can be fractured today; any other item can.
void ItemLegacyTest::aFracturedUniqueIsFracturedUnique_data()
{
    QTest::addColumn<QString>("rarity");
    QTest::addColumn<QString>("league");
    QTest::addColumn<bool>("fractured");
    QTest::addColumn<bool>("corrupted");
    QTest::addColumn<bool>("legacy");
    QTest::newRow("unique") << "Unique" << "Standard" << true << false << true;
    QTest::newRow("corrupted unique") << "Unique" << "Standard" << true << true << true;
    QTest::newRow("unique, not fractured") << "Unique" << "Standard" << false << false << false;
    QTest::newRow("magic") << "Magic" << "Standard" << true << false << false;
    QTest::newRow("rare") << "Rare" << "Standard" << true << false << false;
    QTest::newRow("unique of a challenge league") << "Unique" << "Covens" << true << false << false;
}

void ItemLegacyTest::aFracturedUniqueIsFracturedUnique()
{
    QFETCH(QString, rarity);
    QFETCH(QString, league);
    QFETCH(bool, fractured);
    QFETCH(bool, corrupted);
    QFETCH(bool, legacy);
    QJsonObject json = QJsonDocument::fromJson(belt(league)).object();
    json.insert("rarity", rarity);
    json.insert("frameType", QStringList{"Normal", "Magic", "Rare", "Unique"}.indexOf(rarity));
    QJsonObject line{{"description", "+26 to Intelligence"}};
    if (fractured) {
        json.insert("fractured", true);
        line.insert("flags", QJsonObject{{"fractured", true}});
    }
    if (corrupted) {
        json.insert("corrupted", true);
    }
    json.insert("explicitMods", QJsonArray{line});
    const Item item = build(QJsonDocument(json).toJson());
    QCOMPARE(item.legacy(),
             legacy ? (std::vector<ItemLegacy>{
                          {LegacyKind::FracturedUnique, "is unique, and fractured"}})
                    : std::vector<ItemLegacy>{});
}

void ItemLegacyTest::anItemCanBeOfTwoKinds()
{
    QJsonObject maul = QJsonDocument::fromJson(kCrucibleMaul).object();
    maul.insert("scourged", QJsonObject{{"tier", 1}});
    const Item item = build(QJsonDocument(maul).toJson());
    QCOMPARE(kindsOf(item), (std::vector{LegacyKind::Crucible, LegacyKind::Scourged}));
}

// #837. The Labyrinth's font has enchanted nothing since 3.23. The helmet is
// a real one, in Hardcore (stash-priced-by-note.json).
void ItemLegacyTest::aHelmetEnchantedInTheLabyrinthIsLabyrinthEnchanted()
{
    const SceneTab tab = readSceneTab("stash-priced-by-note.json", realGameData());
    QCOMPARE(tab.items.size(), size_t(1));
    const Item &helmet = *tab.items.front();
    QCOMPARE(helmet.typeLine(), "Close Helmet");
    QCOMPARE(helmet.legacy(),
             (std::vector<ItemLegacy>{
                 {LegacyKind::LabyrinthEnchantment,
                  "has the Labyrinth enchantment \"24% increased Firestorm explosion Area of "
                  "Effect\""}}));
}

void ItemLegacyTest::anEnchantmentTheLabyrinthGaveIsOne_data()
{
    QTest::addColumn<QString>("base");
    QTest::addColumn<QStringList>("lines");
    QTest::addColumn<QString>("named");
    // The game data writes the skill with markup; the item holds its name.
    QTest::newRow("gloves") << "Iron Gauntlets" << QStringList{"Trigger Word of Blades on Hit"}
                            << "Trigger Word of Blades on Hit";
    // The game retired Ice Spear's while the font still enchanted: every
    // spawn weight of it is zero.
    QTest::newRow("retired before the font")
        << "Iron Hat" << QStringList{"40% increased Ice Spear Damage"}
        << "40% increased Ice Spear Damage";
    // A value the font no longer gave: the mods give 16% and 24%.
    QTest::newRow("an older value")
        << "Iron Hat" << QStringList{"12% increased Firestorm explosion Area of Effect"}
        << "12% increased Firestorm explosion Area of Effect";
    // The game data writes this one on two lines; whether the game sends it
    // as one line or as two is not known, and either is found.
    QTest::newRow("two lines in one")
        << "Iron Greaves"
        << QStringList{"+5% chance to Suppress Spell Damage if you've\n"
                       "taken Spell Damage Recently"}
        << "+5% chance to Suppress Spell Damage if you've taken Spell Damage Recently";
    QTest::newRow("two lines apart") << "Iron Greaves"
                                     << QStringList{"+5% chance to Suppress Spell Damage if you've",
                                                    "taken Spell Damage Recently"}
                                     << "+5% chance to Suppress Spell Damage if you've";
    QTest::newRow("a belt") << "Cord Belt" << QStringList{"40% increased Ice Spear Damage"}
                            << "40% increased Ice Spear Damage";
}

void ItemLegacyTest::anEnchantmentTheLabyrinthGaveIsOne()
{
    QFETCH(QString, base);
    QFETCH(QStringList, lines);
    QFETCH(QString, named);
    const Item item = buildReal(enchanted(base, lines));
    QCOMPARE(item.legacy(),
             (std::vector<ItemLegacy>{
                 {LegacyKind::LabyrinthEnchantment,
                  QString("has the Labyrinth enchantment \"%1\"").arg(named)}}));
}

// An anointed belt (stash-one-belt.json) and a flask an Instilling Orb
// enchanted (character-guardian.json), both real and both in Standard: each
// has an enchantment, and none of them is the Labyrinth's.
void ItemLegacyTest::anEnchantmentOfAnotherSourceIsNotTheLabyrinths()
{
    const SceneTab tab = readSceneTab("stash-one-belt.json", realGameData());
    QCOMPARE(tab.items.size(), size_t(1));
    const Item &belt = *tab.items.front();
    QCOMPARE(belt.category(), "belts");
    QVERIFY(belt.enchanted());
    QVERIFY(belt.legacy().empty());

    const auto flask = readSceneItem("character-guardian.json", "Ruby Flask", realGameData());
    QVERIFY(flask->enchanted());
    QVERIFY(flask->legacy().empty());
}

// The font enchanted those four and nothing else, so the same words on
// another item are another source's.
void ItemLegacyTest::aLabyrinthEnchantmentIsOnAHelmetGlovesBootsOrABelt()
{
    const QStringList lines{"40% increased Ice Spear Damage"};
    QVERIFY(buildReal(enchanted("Iron Hat", lines)).IsLegacy(LegacyKind::LabyrinthEnchantment));
    for (const QString base : {"Gold Ring", "Rusted Sword", "Small Life Flask"}) {
        const Item item = buildReal(enchanted(base, lines));
        QVERIFY2(!item.category().isEmpty(), qPrintable(base));
        QVERIFY2(item.legacy().empty(), qPrintable(base));
    }
}

// What an enchantment is, is read from the game data: with none loaded the
// rule says nothing, and the item is found again once it is.
void ItemLegacyTest::withoutGameDataNoEnchantmentIsKnown()
{
    const SceneTab tab = readSceneTab("stash-priced-by-note.json", emptyGameData());
    QVERIFY(tab.items.front()->enchanted());
    QVERIFY(tab.items.front()->legacy().empty());
}

// #837. Incubators can no longer be obtained (3.29); the helmet is a real
// one with an incubator on it (stash-one-helmet.json).
void ItemLegacyTest::anItemWithAnIncubatorIsIncubated()
{
    const SceneTab tab = readSceneTab("stash-one-helmet.json", emptyGameData());
    QCOMPARE(tab.items.size(), size_t(1));
    QCOMPARE(tab.items.front()->legacy(),
             (std::vector<ItemLegacy>{
                 {LegacyKind::Incubated, "is incubating \"Soul Core or Gold\""}}));
    QVERIFY(build(belt("Standard")).legacy().empty());
}

// #837. The Horticrafting Bench no longer enchants flasks (3.28). The lines
// are the four the game data has, at values a flask shows after some use:
// the first number falls by the second each time.
void ItemLegacyTest::aFlaskEnchantedInTheSacredGroveIsHarvestEnchanted_data()
{
    QTest::addColumn<QString>("line");
    QTest::newRow("duration") << "63% increased Duration. -1% to this value when used";
    QTest::newRow("effect") << "50% increased effect. -1% to this value when used";
    QTest::newRow("charges") << "+88 to Maximum Charges. -1 to this value when used";
    QTest::newRow("charges used") << "41% reduced Charges per use. -1% to this value when used";
}

void ItemLegacyTest::aFlaskEnchantedInTheSacredGroveIsHarvestEnchanted()
{
    QFETCH(QString, line);
    const Item flask = buildReal(enchanted("Small Life Flask", {line}));
    QCOMPARE(flask.category(), "life flasks");
    QCOMPARE(flask.legacy(),
             (std::vector<ItemLegacy>{{LegacyKind::HarvestFlaskEnchantment,
                                       QString("has the Harvest enchantment \"%1\"").arg(line)}}));
    // The words on anything but a flask are not the bench's.
    QVERIFY(buildReal(enchanted("Iron Hat", {line})).legacy().empty());
}

// An Instilling Orb's enchantment, which the orb still gives: on a real
// flask (character-guardian.json), and beside the bench's on one flask.
void ItemLegacyTest::aFlaskEnchantedByAnOrbIsNotHarvestEnchanted()
{
    const auto flask = readSceneItem("character-guardian.json", "Ruby Flask", realGameData());
    QCOMPARE(flask->text_mods().at("enchantMods"), (ItemMods{"Used when Charges reach full"}));
    QVERIFY(!flask->IsLegacy(LegacyKind::HarvestFlaskEnchantment));

    const Item life = buildReal(enchanted("Small Life Flask", {"Used when Charges reach full"}));
    QVERIFY(life.legacy().empty());
}

void ItemLegacyTest::onlyAnItemOfAPermanentLeagueHasKinds_data()
{
    QTest::addColumn<QString>("league");
    QTest::addColumn<bool>("legacy");
    QTest::newRow("Standard") << "Standard" << true;
    QTest::newRow("Hardcore") << "Hardcore" << true;
    QTest::newRow("Solo Self-Found") << "Solo Self-Found" << true;
    QTest::newRow("a challenge league") << "Covens" << false;
    QTest::newRow("its hardcore form") << "Hardcore Covens" << false;
    // The API's `league` is optional.
    QTest::newRow("no league") << QString() << false;
}

void ItemLegacyTest::onlyAnItemOfAPermanentLeagueHasKinds()
{
    QFETCH(QString, league);
    QFETCH(bool, legacy);
    const Item scourged = build(belt(league, kScourged));
    QCOMPARE(!scourged.legacy().empty(), legacy);
    QCOMPARE(scourged.IsLegacy(LegacyKind::Scourged), legacy);
    if (!league.isNull()) {
        const Item crucible = build(inLeague(kCrucibleWand, league));
        QCOMPARE(crucible.IsLegacy(LegacyKind::Crucible), legacy);
    }
}

// Path of Exile 2 has a Standard league of its own, and no legacy kinds for
// now. The realm is the location's, as for everything that follows the game.
void ItemLegacyTest::anItemOfPathOfExile2HasNoKinds()
{
    poe::StashTab tab;
    tab.id = "stash00001";
    tab.name = "Test Tab";
    tab.type = "PremiumStash";
    const QByteArray json = belt("Standard", kScourged);
    QVERIFY(!build(json, ItemLocation(tab, "pc")).legacy().empty());
    QVERIFY(!build(json, ItemLocation(tab, "sony")).legacy().empty());
    QVERIFY(build(json, ItemLocation(tab, "poe2")).legacy().empty());
}

// #841: an item type the patch notes say can no longer be obtained, by the
// item's base type. The types are the dataset's; each row is one of another
// frame, with the version its note is of.
void ItemLegacyTest::anItemOfATypeThatCanNoLongerBeObtainedIsDiscontinued_data()
{
    QTest::addColumn<QByteArray>("json");
    QTest::addColumn<QString>("reason");

    const QString gone = "is of a type that can no longer be obtained since %1 (%2)";
    QTest::newRow("a currency item") << named(5, "", "", "Perandus Coin", "Perandus Coin")
                                     << gone.arg("3.16.0", "Perandus Coin");
    QTest::newRow("an incubator") << named(5,
                                           "",
                                           "",
                                           "Cartographer's Incubator",
                                           "Cartographer's Incubator")
                                  << gone.arg("3.29.0", "Cartographer's Incubator");
    QTest::newRow("an Awakened gem") << named(4,
                                              "",
                                              "",
                                              "Awakened Added Chaos Damage Support",
                                              "Awakened Added Chaos Damage Support")
                                     << gone.arg("3.28.0", "Awakened Added Chaos Damage Support");
    // "Temporarily disabled": nothing gives the card today.
    QTest::newRow("a divination card")
        << named(6, "", "", "The Puzzle", "The Puzzle") << gone.arg("3.28.0", "The Puzzle");
    QTest::newRow("a Delirium Orb only a conversion gave")
        << named(5, "", "", "Challenging Delirium Orb", "Challenging Delirium Orb")
        << gone.arg("3.23.0", "Challenging Delirium Orb");
    QTest::newRow("a map item of a league that ended")
        << named(2, "Rare", "", "Coral Reef Chart", "Coral Reef Chart")
        << gone.arg("3.30.0", "Coral Reef Chart");
    QTest::newRow("a rare wand") << named(2, "Rare", "Rune Song", "Carved Wand", "Carved Wand")
                                 << gone.arg("3.27.0", "Carved Wand");
    // The type line of a magic item has its affixes; the base type is looked up.
    QTest::newRow("a magic leaguestone")
        << named(1, "Magic", "", "Plentiful Ambush Leaguestone of Fragments", "Ambush Leaguestone")
        << gone.arg("3.0.0", "Ambush Leaguestone");
    QTest::newRow("a rare talisman of an old base type")
        << named(2, "Rare", "Dire Charm", "Wereclaw Talisman", "Wereclaw Talisman")
        << gone.arg("3.29.0", "Wereclaw Talisman");
    QTest::newRow("an experimented base type")
        << named(0, "Normal", "", "Hollowpoint Dagger", "Hollowpoint Dagger")
        << gone.arg("3.23.0", "Hollowpoint Dagger");

    // What can still be obtained: a currency item, the Awakened gems the
    // note of 3.28.0 leaves, a Talisman name the new base types kept, a
    // wand of today.
    QTest::newRow("Chaos Orb") << named(5, "", "", "Chaos Orb", "Chaos Orb") << QString();
    // Withdrawn in 3.24.0, and back since 3.26.0.
    QTest::newRow("a divination card that came back")
        << named(6, "", "", "Monochrome", "Monochrome") << QString();
    QTest::newRow("Awakened Empower")
        << named(4, "", "", "Awakened Empower Support", "Awakened Empower Support") << QString();
    QTest::newRow("Black Maw Talisman")
        << named(2, "Rare", "Dire Charm", "Black Maw Talisman", "Black Maw Talisman") << QString();
    QTest::newRow("a rare wand of today")
        << named(2, "Rare", "Rune Song", "Opal Wand", "Opal Wand") << QString();
}

void ItemLegacyTest::anItemOfATypeThatCanNoLongerBeObtainedIsDiscontinued()
{
    QFETCH(QByteArray, json);
    QFETCH(QString, reason);
    const Item item = looked(json);
    if (reason.isEmpty()) {
        QVERIFY(item.legacy().empty());
    } else {
        QCOMPARE(item.legacy(), (std::vector<ItemLegacy>{{LegacyKind::Discontinued, reason}}));
        QVERIFY(item.IsLegacy(LegacyKind::Discontinued));
    }
}

// A unique that can no longer be obtained, by its name: one Path of
// Building marks so, or one a note of the dataset names, which then says
// since when.
void ItemLegacyTest::aUniqueThatCanNoLongerBeObtainedIsDiscontinued_data()
{
    QTest::addColumn<QByteArray>("json");
    QTest::addColumn<QString>("reason");

    const QString gone = "is a unique that can no longer be obtained";
    // Path of Building: a fated unique, and a threshold jewel.
    QTest::newRow("Kaltensoul") << unique("Kaltensoul", "Painted Buckler") << gone;
    QTest::newRow("First Snow") << unique("First Snow", "Cobalt Jewel") << gone;
    // The same unique as a foil.
    QTest::newRow("a foil") << unique("Kaltensoul", "Painted Buckler", 9) << gone;
    // The notes: uniques Path of Building's lists do not have, and one it
    // has and does not mark.
    QTest::newRow("a unique map") << unique("The Beachhead", "Harbour Map")
                                  << gone + " since 3.28.0";
    QTest::newRow("a Harbinger piece")
        << unique("First Piece of Storms", "Callous Mask Piece") << gone + " since 3.28.0";
    // The note calls it "First Piece of Arcane".
    QTest::newRow("a Harbinger piece the note names otherwise")
        << unique("First Piece of the Arcane", "Legion Sword Piece") << gone + " since 3.28.0";
    QTest::newRow("The Enmity Divine")
        << unique("The Enmity Divine", "Imperial Staff") << gone + " since 3.28.0";

    QTest::newRow("a unique of today") << unique("Kaom's Heart", "Glorious Plate") << QString();
    // A name Path of Building does not have says nothing.
    QTest::newRow("a unique not in the dataset")
        << unique("Of No List", "Glorious Plate") << QString();
}

void ItemLegacyTest::aUniqueThatCanNoLongerBeObtainedIsDiscontinued()
{
    QFETCH(QByteArray, json);
    QFETCH(QString, reason);
    const Item item = looked(json);
    if (reason.isEmpty()) {
        QVERIFY(item.legacy().empty());
    } else {
        QCOMPARE(item.legacy(), (std::vector<ItemLegacy>{{LegacyKind::Discontinued, reason}}));
    }
}

// The three old wand base types can no longer be obtained, and the uniques
// that were on them moved to others (3.27.0): a copy on the old one is from
// before. A unique the dataset still has on such a base type is left alone.
void ItemLegacyTest::aUniqueOnABaseTypeItNoLongerDropsOnIsDiscontinued()
{
    const auto &reference = referenceData().legacy_reference();
    const auto moonsorrow = reference.UniquesNamed("Moonsorrow");
    QCOMPARE(moonsorrow.size(), size_t(1));
    QVERIFY(moonsorrow.front()->obtainable);

    const Item old = looked(unique("Moonsorrow", "Imbued Wand"));
    // And an old variant of the unique (#842), which is no longer on it.
    QCOMPARE(old.legacy(),
             (std::vector<ItemLegacy>{
                 {LegacyKind::Discontinued,
                  "is of a type that can no longer be obtained since 3.27.0 (Imbued Wand)"},
                 {LegacyKind::UniqueVariant,
                  "is on the base type Imbued Wand, which the unique had before 3.27.0"}}));
    // The base type Path of Building has it on today.
    const QString now = moonsorrow.front()->bases.back().name;
    QVERIFY(now != "Imbued Wand");
    QVERIFY(looked(unique("Moonsorrow", now)).legacy().empty());

    // Path of Building has Corpse Rose on the Imbued Wand in its one form.
    const auto rose = reference.UniquesNamed("Corpse Rose");
    QCOMPARE(rose.size(), size_t(1));
    QCOMPARE(rose.front()->bases.front().name, QString("Imbued Wand"));
    QVERIFY(looked(unique("Corpse Rose", "Imbued Wand")).legacy().empty());
}

// An unidentified unique has no name, and Corpse Rose is on the Imbued Wand
// today (above), so a unique Imbued Wand may be one (#874).
void ItemLegacyTest::anUnidentifiedUniqueThatCanBeOneOfTodayIsLeftAlone()
{
    const auto wand = [](int frame, const QString &rarity) {
        return named(frame, rarity, "", "Imbued Wand", "Imbued Wand", "Standard", false);
    };
    QVERIFY(looked(wand(3, "Unique")).legacy().empty());
    // No rare item is on the base type today, identified or not.
    QCOMPARE(kindsOf(looked(wand(2, "Rare"))), std::vector{LegacyKind::Discontinued});
}

// Every unique the dataset has on the Carved Wand moved to another base type
// or can no longer be obtained, so an unidentified one is from before,
// whichever it is.
void ItemLegacyTest::anUnidentifiedUniqueThatCanOnlyBeAnOldOneIsDiscontinued()
{
    const Item wand = looked(
        named(3, "Unique", "", "Carved Wand", "Carved Wand", "Standard", false));
    QCOMPARE(wand.legacy(),
             (std::vector<ItemLegacy>{
                 {LegacyKind::Discontinued,
                  "is of a type that can no longer be obtained since 3.27.0 (Carved Wand)"}}));
}

// #841: the notes of 3.16.0 moved the aura and the curse type of cluster
// jewel from Medium to Small ones, "This change does not affect existing
// Medium Cluster Jewels". The type is the jewel's enchantment, here as the
// game data (RePoE's cluster_jewels.json) words it.
void ItemLegacyTest::aMediumClusterJewelOfATypeNowOnSmallOnesIsDiscontinued_data()
{
    QTest::addColumn<QString>("base");
    QTest::addColumn<QString>("grant");
    QTest::addColumn<bool>("discontinued");

    const QString medium = "Medium Cluster Jewel";
    const QString small = "Small Cluster Jewel";
    const QString aura = "3% increased effect of Non-Curse Auras from your Skills";
    const QString curse = "2% increased Effect of your Curses";
    QTest::newRow("Medium, aura") << medium << aura << true;
    QTest::newRow("Medium, curse") << medium << curse << true;
    // The value the curse type had before 3.20.0.
    QTest::newRow("Medium, curse, 3%") << medium << "3% increased Effect of your Curses" << true;
    QTest::newRow("Medium, totem") << medium << "12% increased Totem Damage" << false;
    QTest::newRow("Small, curse") << small << curse << false;
    QTest::newRow("Small, reservation")
        << small << "6% increased Mana Reservation Efficiency of Skills" << false;
}

void ItemLegacyTest::aMediumClusterJewelOfATypeNowOnSmallOnesIsDiscontinued()
{
    QFETCH(QString, base);
    QFETCH(QString, grant);
    QFETCH(bool, discontinued);
    const QString line = "Added Small Passive Skills grant: " + grant;
    const Item jewel = looked(enchanted(base, {"Adds 4 Passive Skills", line}));
    if (discontinued) {
        QCOMPARE(jewel.legacy(),
                 (std::vector<ItemLegacy>{
                     {LegacyKind::Discontinued,
                      QString("is of a type that can no longer be obtained since 3.16.0 "
                              "(Medium Cluster Jewel with \"%1\")")
                          .arg(line)}}));
    } else {
        QVERIFY(jewel.legacy().empty());
    }
}

// A rare item can have the name of a unique, and an unidentified unique has
// no name.
void ItemLegacyTest::onlyAUniqueIsLookedUpByItsName()
{
    QVERIFY(looked(named(2, "Rare", "Kaltensoul", "Painted Buckler", "Painted Buckler"))
                .legacy()
                .empty());
    QVERIFY(looked(named(2, "Rare", "Bloodboil", "Coral Ring", "Coral Ring")).legacy().empty());
    QVERIFY(looked(named(3, "Unique", "", "Painted Buckler", "Painted Buckler", "Standard", false))
                .legacy()
                .empty());
}

// The notes of 3.17.0 rename Bloodboil and Iron Heart, "existing items are
// unaffected": a copy with the old name is from before. It is of this kind
// alone, though Path of Building lists the old name as no longer obtainable.
void ItemLegacyTest::aUniqueUnderANameNewCopiesDoNotHaveIsARenamedUnique()
{
    const Item bloodboil = looked(unique("Bloodboil", "Coral Ring"));
    QCOMPARE(bloodboil.legacy(),
             (std::vector<ItemLegacy>{
                 {LegacyKind::RenamedUnique,
                  "has the name it had before 3.17.0; the unique is now Winterweave"}}));
    QVERIFY(!bloodboil.IsLegacy(LegacyKind::Discontinued));

    const Item heart = looked(unique("Iron Heart", "Crusader Plate"));
    QCOMPARE(heart.legacy(),
             (std::vector<ItemLegacy>{
                 {LegacyKind::RenamedUnique,
                  "has the name it had before 3.17.0; the unique is now The Iron Fortress"}}));

    // The names of today.
    QVERIFY(looked(unique("Winterweave", "Coral Ring")).legacy().empty());
    QVERIFY(looked(unique("The Iron Fortress", "Crusader Plate")).legacy().empty());
}

void ItemLegacyTest::aDiscontinuedItemOfAChallengeLeagueIsNoLegacyItem()
{
    const auto coin = [](const QString &league) {
        return named(5, "", "", "Perandus Coin", "Perandus Coin", league);
    };
    QVERIFY(looked(coin("Hardcore")).IsLegacy(LegacyKind::Discontinued));
    QVERIFY(looked(coin("Covens")).legacy().empty());
}

// Game data without the dataset (Path of Exile 2's, or a file that could
// not be read): no item is of these kinds.
void ItemLegacyTest::withoutTheDatasetNothingIsLookedUpByName()
{
    QVERIFY(build(named(5, "", "", "Perandus Coin", "Perandus Coin")).legacy().empty());
    QVERIFY(build(unique("Kaltensoul", "Painted Buckler")).legacy().empty());
    QVERIFY(build(unique("Bloodboil", "Coral Ring")).legacy().empty());
}

ACQ_TEST_GUILESS_MAIN(ItemLegacyTest)
#include "tst_itemlegacy.moc"
