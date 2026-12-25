// SPDX-License-Identifier: GPL-3.0-or-later

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QTest>

#include <vector>

#include "cruciblerecords.h"
#include "gamedata.h"
#include "item.h"
#include "itemlegacy/itemlegacy.h"
#include "itemlocation.h"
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
    QCOMPARE(LegacyKindName(LegacyKind::LabyrinthEnchantment), "Labyrinth enchantment");
    QCOMPARE(LegacyKindName(LegacyKind::Incubated), "Incubated");
    QCOMPARE(LegacyKindName(LegacyKind::HarvestFlaskEnchantment), "Harvest flask enchantment");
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

ACQ_TEST_GUILESS_MAIN(ItemLegacyTest)
#include "tst_itemlegacy.moc"
