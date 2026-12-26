// SPDX-License-Identifier: GPL-3.0-or-later

#include <QFile>
#include <QTest>

#include <memory>
#include <vector>

#include "gamedata.h"
#include "item.h"
#include "itemlegacy/itemlegacy.h"
#include "itemlocation.h"
#include "legacyreference.h"
#include "testfixtures.h"
#include "testsuite.h"

// A modifier that can no longer roll on this kind of item (#846): a patch
// note says so, the items that had the line kept it, and nothing gives the
// same line in the same place on that kind of item today. The lines are
// those of the dataset the application carries, read here as it reads them.
class LegacyRetiredModTest : public QObject
{
    Q_OBJECT

private slots:
    void aResistanceOnAWeaponIsLegacy_data();
    void aResistanceOnAWeaponIsLegacy();
    void aLineOfAClosedLeagueOrAWithdrawnCraftIsLegacy_data();
    void aLineOfAClosedLeagueOrAWithdrawnCraftIsLegacy();
    void theSameLineFromASourceOfTodayIsNot_data();
    void theSameLineFromASourceOfTodayIsNot();
    void theSameLineWhereItStillRollsIsNot_data();
    void theSameLineWhereItStillRollsIsNot();
    void theLineCountsOnlyInTheSectionsItWasTakenFrom();
    void aSynthesisedImplicitCountsOnlyOnASynthesisedItem();
    void itemQuantityIsLegacyHoweverItCameOntoTheItem_data();
    void itemQuantityIsLegacyHoweverItCameOntoTheItem();
    void aFlaskWithTheOldSurgeonsPrefixIsLegacy();
    void aModSentAsOneStringOfTwoLinesIsReadLineByLine();
    void theFirstRetiredLineIsTheReason();
    void aUniqueIsLeftAlone();
    void anItemOfAnUnknownBaseIsLeftAlone();
    void nothingIsFoundWithoutTheDataset();
    void onlyAnItemOfAPermanentLeagueIsJudged();
};

namespace {

    QByteArray readFile(const QString &path)
    {
        QFile file(path);
        if (path.isEmpty() || !file.open(QIODevice::ReadOnly)) {
            qFatal("cannot read %s", qPrintable(path));
        }
        return file.readAll();
    }

    QByteArray readRepoe(const char *name)
    {
        return readFile(QFINDTESTDATA(QString("fixtures/repoe/%1").arg(name)));
    }

    // Real RePoE item classes and base items, whole entries cut from its
    // files (tests/fixtures/repoe/README.md), and with them the dataset
    // the application carries, or none.
    const GameData &gameData(bool with_dataset = true)
    {
        static const auto build = [](const QByteArray &dataset) {
            return GameData::Build({
                .item_classes = readRepoe("item_classes.min.json"),
                .base_items = readRepoe("base_items.json"),
                .legacy_reference = dataset,
            });
        };
        static const std::shared_ptr<const GameData> with = build(
            readFile(LegacyReference::BundledPath()));
        static const std::shared_ptr<const GameData> without = build({});
        return with_dataset ? *with : *without;
    }

    // A line the game calls crafted or fractured is an explicit mod with
    // that flag: the flag's name after a tab, for section() to write.
    QString flagged(const QString &line, const char *flag)
    {
        return line + u'\t' + QLatin1StringView(flag);
    }

    // A section of mods as the reply sends one.
    QString section(const char *name, const QStringList &lines)
    {
        QStringList mods;
        for (const QString &line : lines) {
            const QStringList parts = line.split(u'\t');
            mods.append(parts.size() == 1
                            ? QString(R"({"description": "%1"})").arg(line)
                            : QString(R"({"description": "%1", "flags": {"%2": true}})")
                                  .arg(parts.at(0), parts.at(1)));
        }
        return QString(R"("%1": [%2],)").arg(name, mods.join(", "));
    }

    // An item as the stash API sends one: its base, its frame, `sections`
    // (section() of each) and `members` after them.
    QByteArray gear(const QString &base_type,
                    const QString &sections,
                    const QString &members = {},
                    const QString &league = "Standard",
                    int frame = 2)
    {
        static const QStringList rarities{"Normal", "Magic", "Rare", "Unique"};
        return QString(R"json({
            "verified": false,
            "w": 1,
            "h": 3,
            "icon": "https://web.poecdn.com/image/test.png",
            "league": "%1",
            "id": "0f1e2d3c4b5a69788796a5b4c3d2e1f00f1e2d3c4b5a69788796a5b4c3d2e1f0",
            "name": "Rune Bite",
            "typeLine": "%2",
            "baseType": "%2",
            "rarity": "%3",
            "identified": true,
            "ilvl": 78,
            %4
            "frameType": %5,
            "frameTypeId": "%3",
            "x": 0,
            "y": 0%6
        })json")
            .arg(league, base_type, rarities.at(frame), sections, QString::number(frame), members)
            .toUtf8();
    }

    std::vector<ItemLegacy> legacyOf(const QByteArray &json, const GameData &data = gameData())
    {
        return makeTestItem(data, json.constData(), makeTestStashLocation()).legacy();
    }

    std::vector<ItemLegacy> retired(const QString &reason)
    {
        return {{LegacyKind::RetiredMod, reason}};
    }

    const QString kLife = QStringLiteral("+71 to maximum Life");

} // namespace

// Resistance modifiers can no longer roll or be crafted on weapons (3.26.0).
void LegacyRetiredModTest::aResistanceOnAWeaponIsLegacy_data()
{
    QTest::addColumn<QString>("base_type");
    QTest::addColumn<QString>("sections");
    QTest::addColumn<QString>("members");
    QTest::addColumn<QString>("reason");

    QTest::newRow("rolled on a sword")
        << "Rusted Sword" << section("explicitMods", {kLife, "+32% to Fire Resistance"}) << ""
        << R"(has "+32% to Fire Resistance", which can no longer be added to One Hand Swords (since 3.26.0))";
    QTest::newRow("crafted on a bow")
        << "Spine Bow"
        << section("explicitMods", {kLife, flagged("+28% to Cold Resistance", "crafted")}) << ""
        << R"(has "+28% to Cold Resistance", which can no longer be added to Bows (since 3.26.0))";
    QTest::newRow("fractured on a wand")
        << "Convoking Wand"
        << section("explicitMods", {flagged("+23% to Chaos Resistance", "fractured"), kLife})
        << R"(, "fractured": true)"
        << R"(has "+23% to Chaos Resistance", which can no longer be added to Wands (since 3.26.0))";
    QTest::newRow("a negative value")
        << "Rusted Sword" << section("explicitMods", {"-12% to all Elemental Resistances"}) << ""
        << R"(has "-12% to all Elemental Resistances", which can no longer be added to One Hand Swords (since 3.26.0))";
}

void LegacyRetiredModTest::aResistanceOnAWeaponIsLegacy()
{
    QFETCH(QString, base_type);
    QFETCH(QString, sections);
    QFETCH(QString, members);
    QFETCH(QString, reason);
    QCOMPARE(legacyOf(gear(base_type, sections, members)), retired(reason));
}

// The Haunted modifiers were the Necropolis league's, which did not stay, and
// the crafting bench lost some of its crafts (#845).
void LegacyRetiredModTest::aLineOfAClosedLeagueOrAWithdrawnCraftIsLegacy_data()
{
    QTest::addColumn<QString>("base_type");
    QTest::addColumn<QString>("line");
    QTest::addColumn<QString>("flag");
    QTest::addColumn<QString>("where");

    const auto row =
        [](const char *base_type, const char *line, const char *flag, const char *where) {
            QTest::addRow("%s on %s", line, base_type) << base_type << line << flag << where;
        };
    row("Iron Hat", "Your Warcries open Chests", "", "Helmets (since 3.25.0)");
    row("Iron Hat", "+1 to maximum Mana per 2 Intelligence", "", "Helmets (since 3.25.0)");
    row("Iron Gauntlets",
        "21% chance to Unnerve Enemies for 4 seconds on Hit with Spells",
        "",
        "Gloves (since 3.25.0)");
    row("Iron Gauntlets", "+1 to Level of Socketed AoE Gems", "crafted", "Gloves (since 3.26.0)");
    row("Gold Ring", "5% reduced Mana Cost of Skills", "crafted", "Rings (since 3.29.0)");
    row("Gold Ring",
        "15% faster start of Energy Shield Recharge",
        "crafted",
        "Rings (since 3.16.0)");
    row("Rusted Sword", "+10% to Quality", "crafted", "One Hand Swords (since 3.16.0)");
    // Modifiers the ordinary pool of a kind of item lost, on real items.
    row("Convoking Wand", "34% increased Stun Duration on Enemies", "", "Wands (since 3.29.0)");
    row("Rusted Sword",
        "Attacks have 20% chance to cause Bleeding",
        "",
        "One Hand Swords (since 3.25.0)");
    row("Rusted Sword",
        "Attacks have 25% chance to cause Bleeding",
        "fractured",
        "One Hand Swords (since 3.25.0)");
    row("Small Life Flask",
        "22% increased Movement Speed during Effect",
        "",
        "Life Flasks (since 3.16.0)");
    row("Iron Gauntlets",
        "17% increased Effect of Non-Curse Auras from your Skills on Enemies",
        "",
        "Gloves (since 3.10.0)");
    row("Gold Ring",
        "Curse Skills have 29% increased Skill Effect Duration",
        "",
        "Rings (since 3.27.0)");
    row("Iron Gauntlets", "+2 to Level of Socketed AoE Gems", "", "Gloves (since 3.26.0)");
    // Only a recombinator of the Sentinel league added it.
    row("Iron Hat", "Your Cold Damage can Ignite", "", "Helmets (since 3.19.0)");
}

void LegacyRetiredModTest::aLineOfAClosedLeagueOrAWithdrawnCraftIsLegacy()
{
    QFETCH(QString, base_type);
    QFETCH(QString, line);
    QFETCH(QString, flag);
    QFETCH(QString, where);
    const QString mod = flag.isEmpty() ? line : line + u'\t' + flag;
    QCOMPARE(legacyOf(gear(base_type, section("explicitMods", {kLife, mod}))),
             retired(QString(R"(has "%1", which can no longer be added to %2)").arg(line, where)));
}

// A craft is gone from the bench while something else still gives the line:
// only the crafted one is told. And a family of modifiers that stayed: the
// Infamous ones are on what an Infamous Mercenary carries, in the core game
// since 3.29.0.
void LegacyRetiredModTest::theSameLineFromASourceOfTodayIsNot_data()
{
    QTest::addColumn<QString>("base_type");
    QTest::addColumn<QString>("mod");

    QTest::newRow("a ring's mana cost from a fossil")
        << "Gold Ring" << "5% reduced Mana Cost of Skills";
    QTest::newRow("a helmet's gem level, still crafted")
        << "Iron Hat" << flagged("+1 to Level of Socketed AoE Gems", "crafted");
    QTest::newRow("a glove's area of effect, still crafted")
        << "Iron Gauntlets" << flagged("9% increased Area of Effect", "crafted");
    QTest::newRow("an Infamous modifier")
        << "Iron Gauntlets" << "Minions convert 100% of Fire Damage to Chaos Damage";
    QTest::newRow("another Infamous modifier")
        << "Iron Hat" << "Your Skills that throw Mines reserve Life instead of Mana";
}

void LegacyRetiredModTest::theSameLineFromASourceOfTodayIsNot()
{
    QFETCH(QString, base_type);
    QFETCH(QString, mod);
    // The base is one the game data knows, or nothing would be judged.
    QVERIFY(!makeTestItem(gameData(),
                          gear(base_type, section("explicitMods", {mod})).constData(),
                          makeTestStashLocation())
                 .category()
                 .isEmpty());
    QVERIFY(legacyOf(gear(base_type, section("explicitMods", {mod}))).empty());
}

void LegacyRetiredModTest::theSameLineWhereItStillRollsIsNot_data()
{
    QTest::addColumn<QString>("base_type");
    QTest::addColumn<QString>("line");

    QTest::newRow("a resistance on a ring") << "Gold Ring" << "+32% to Fire Resistance";
    QTest::newRow("a resistance on a helmet") << "Iron Hat" << "+32% to Fire Resistance";
    QTest::newRow("a resistance on a belt")
        << "Studded Belt" << "+12% to all Elemental Resistances";
    QTest::newRow("life on a sword") << "Rusted Sword" << "+71 to maximum Life";
    QTest::newRow("the Surgeon's prefix of today")
        << "Small Life Flask"
        << "25% chance to gain a Flask Charge when you deal a Critical Strike";
    QTest::newRow("stun duration on a sword")
        << "Rusted Sword" << "34% increased Stun Duration on Enemies";
    QTest::newRow("an immunity a life flask gives")
        << "Small Life Flask" << "Grants Immunity to Shock for 14 seconds if used while Shocked";
    QTest::newRow("a line that only reads alike")
        << "Rusted Sword" << "+32% to Fire Resistance while on Low Life";
}

void LegacyRetiredModTest::theSameLineWhereItStillRollsIsNot()
{
    QFETCH(QString, base_type);
    QFETCH(QString, line);
    QVERIFY(legacyOf(gear(base_type, section("explicitMods", {line}))).empty());
}

// An enchantment, a scourge mod or a crucible passive that reads like a
// retired line is none: those sections have sources of their own.
void LegacyRetiredModTest::theLineCountsOnlyInTheSectionsItWasTakenFrom()
{
    const QString line = "+32% to Fire Resistance";
    QVERIFY(legacyOf(gear("Rusted Sword", section("enchantMods", {line}))).empty());
    // A weapon's own implicit is not a modifier that rolled, and an item
    // that is not synthesised has no synthesised implicit.
    QVERIFY(legacyOf(gear("Rusted Sword", section("implicitMods", {line}))).empty());
}

// Synthesised implicit resistance modifiers no longer roll on weapons
// (3.26.0). A corruption can replace the implicits of a synthesised item,
// so a corrupted one is left alone.
void LegacyRetiredModTest::aSynthesisedImplicitCountsOnlyOnASynthesisedItem()
{
    const QString implicit = section("implicitMods", {"+17% to Lightning Resistance"});
    // The item itself can no longer be made either.
    const ItemLegacy synthesised{LegacyKind::Synthesised, "is synthesised, and not unique"};
    std::vector<ItemLegacy> both = retired(
        R"(has "+17% to Lightning Resistance", which can no longer be added to One Hand Swords (since 3.26.0))");
    both.insert(both.begin(), synthesised);
    QCOMPARE(legacyOf(gear("Rusted Sword", implicit, R"(, "synthesised": true)")), both);
    QVERIFY(legacyOf(gear("Rusted Sword", implicit)).empty());
    QVERIFY(legacyOf(gear("Rusted Sword", implicit, R"(, "synthesised": true, "corrupted": true)"))
                .empty());
    QCOMPARE(legacyOf(gear("Gold Ring", implicit, R"(, "synthesised": true)")),
             std::vector<ItemLegacy>{synthesised});
}

// Item Quantity was taken from every piece of equipment (3.25.0): the
// suffix a rare once rolled, the influenced one and the corrupted implicit.
void LegacyRetiredModTest::itemQuantityIsLegacyHoweverItCameOntoTheItem_data()
{
    QTest::addColumn<QString>("base_type");
    QTest::addColumn<QString>("sections");
    QTest::addColumn<QString>("members");
    QTest::addColumn<QString>("class_name");

    const QString line = "7% increased Quantity of Items found";
    QTest::newRow("rolled on a ring") << "Gold Ring" << section("explicitMods", {line}) << ""
                                      << "Rings";
    QTest::newRow("a corrupted implicit")
        << "Studded Belt" << section("implicitMods", {line}) << R"(, "corrupted": true)" << "Belts";
    QTest::newRow("rolled on boots")
        << "Iron Greaves" << section("explicitMods", {kLife, line}) << "" << "Boots";
}

void LegacyRetiredModTest::itemQuantityIsLegacyHoweverItCameOntoTheItem()
{
    QFETCH(QString, base_type);
    QFETCH(QString, sections);
    QFETCH(QString, members);
    QFETCH(QString, class_name);
    QCOMPARE(legacyOf(gear(base_type, sections, members)),
             retired(QString(R"(has "7% increased Quantity of Items found", which can no longer be )"
                             "added to %1 (since 3.25.0)")
                         .arg(class_name)));
}

// "Surgeon's Flasks now have a chance to gain a charge on critical strike,
// rather than being unconditional. Old flasks are unmodified." (2.1.0)
void LegacyRetiredModTest::aFlaskWithTheOldSurgeonsPrefixIsLegacy()
{
    const QByteArray flask = gear("Small Life Flask",
                                  section("explicitMods",
                                          {"Recharges 1 Charge when you deal a Critical Strike"}),
                                  {},
                                  "Standard",
                                  1);
    QCOMPARE(
        legacyOf(flask),
        retired(
            R"(has "Recharges 1 Charge when you deal a Critical Strike", which can no longer be added to Life Flasks (since 2.1.0))"));
}

// A mod of two lines can arrive as one string with a line break in it.
void LegacyRetiredModTest::aModSentAsOneStringOfTwoLinesIsReadLineByLine()
{
    const QByteArray sword = gear("Rusted Sword",
                                  section("explicitMods",
                                          {R"(Adds 3 to 7 Fire Damage\n+14% to Fire Resistance)"}));
    QCOMPARE(
        legacyOf(sword),
        retired(
            R"(has "+14% to Fire Resistance", which can no longer be added to One Hand Swords (since 3.26.0))"));
}

// An item is of the kind once, and shows the first such line it has, in
// the order the game shows its sections: a crafted line comes last.
void LegacyRetiredModTest::theFirstRetiredLineIsTheReason()
{
    const QByteArray sword = gear("Rusted Sword",
                                  section("explicitMods",
                                          {flagged("+28% to Cold Resistance", "crafted"),
                                           "+32% to Fire Resistance",
                                           "9% increased Quantity of Items found"}));
    QCOMPARE(
        legacyOf(sword),
        retired(
            R"(has "+32% to Fire Resistance", which can no longer be added to One Hand Swords (since 3.26.0))"));
}

// A unique's lines are its own design's: its older forms are a kind of
// their own (#842).
void LegacyRetiredModTest::aUniqueIsLeftAlone()
{
    const QString lines = section("explicitMods", {"+32% to Fire Resistance"});
    QVERIFY(legacyOf(gear("Rusted Sword", lines, {}, "Standard", 3)).empty());
    QVERIFY(!legacyOf(gear("Rusted Sword", lines, {}, "Standard", 1)).empty());
}

void LegacyRetiredModTest::anItemOfAnUnknownBaseIsLeftAlone()
{
    QVERIFY(legacyOf(gear("Sword of Tomorrow", section("explicitMods", {"+32% to Fire Resistance"})))
                .empty());
}

void LegacyRetiredModTest::nothingIsFoundWithoutTheDataset()
{
    QVERIFY(legacyOf(gear("Rusted Sword", section("explicitMods", {"+32% to Fire Resistance"})),
                     gameData(false))
                .empty());
}

void LegacyRetiredModTest::onlyAnItemOfAPermanentLeagueIsJudged()
{
    const QString lines = section("explicitMods", {"+32% to Fire Resistance"});
    QVERIFY(!legacyOf(gear("Rusted Sword", lines, {}, "Hardcore")).empty());
    QVERIFY(legacyOf(gear("Rusted Sword", lines, {}, "Covens")).empty());
}

ACQ_TEST_GUILESS_MAIN(LegacyRetiredModTest)
#include "tst_legacyretiredmod.moc"
