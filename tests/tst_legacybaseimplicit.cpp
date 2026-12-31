// SPDX-License-Identifier: GPL-3.0-or-later

#include <QFile>
#include <QTest>

#include <algorithm>
#include <memory>
#include <utility>
#include <vector>

#include "affixtable.h"
#include "gamedata.h"
#include "item.h"
#include "itemlegacy/itemlegacy.h"
#include "itemlocation.h"
#include "testfixtures.h"
#include "testsuite.h"

// A legacy base by its implicit (#838): an item keeps the implicit its base
// had when it dropped, so an implicit line the base does not have today, or
// a value outside the range it has today, says the item is older than the
// change. The game data says what a base has today.
class LegacyBaseImplicitTest : public QObject
{
    Q_OBJECT

private slots:
    void aLineIsReadIntoItsKeyAndItsNumbers_data();
    void aLineIsReadIntoItsKeyAndItsNumbers();
    void theGameDataKeepsABasesImplicits();
    void basesOfOneNameGiveTheImplicitsOfEach();
    void aBaseWithoutAnImplicitHasNone();
    void nothingIsKnownOfABaseTheGameDataDoesNotHave();
    void nothingIsKnownWithoutTheMods();
    void nothingIsKnownOfABaseWhoseImplicitTheModsLack();
    void anItemWithItsBasesImplicitIsNotLegacy_data();
    void anItemWithItsBasesImplicitIsNotLegacy();
    void aLineTheBaseDoesNotHaveTodayIsLegacy();
    void aLineOnABaseWithNoImplicitTodayIsLegacy();
    void aValueOutsideTodaysRangeIsLegacy_data();
    void aValueOutsideTodaysRangeIsLegacy();
    void aCatalystRaisesWhatAnImplicitCanReach();
    void anImplicitThatIsNotTheBasesOwnIsLeftAlone_data();
    void anEldritchImplicitIsNotTheBases();
    void anImplicitThatIsNotTheBasesOwnIsLeftAlone();
    void aLineTheGameAddsToAnyBaseIsNoBasesOwn();
    void anItemOfAnUnknownBaseIsLeftAlone();
    void onlyAnItemOfAPermanentLeagueIsJudged();
};

namespace {

    // Real RePoE game data, whole entries cut from its files (see
    // tests/fixtures/repoe/README.md).
    QByteArray readRepoe(const char *name)
    {
        const QString path = QFINDTESTDATA(QString("fixtures/repoe/%1").arg(name));
        QFile file(path);
        if (path.isEmpty() || !file.open(QIODevice::ReadOnly)) {
            qFatal("missing RePoE fixture %s", name);
        }
        return file.readAll();
    }

    // Ten base items and the mods that are their implicits, as the game
    // data of 3.30 has them.
    const GameData &implicits()
    {
        static const std::shared_ptr<const GameData> data = GameData::Build({
            .item_classes = readRepoe("item_classes.min.json"),
            .base_items = readRepoe("implicits_base_items.json"),
            .mods = readRepoe("implicits_mods.json"),
        });
        return *data;
    }

    QStringList baseImplicits(const GameData &data, const QString &base_type)
    {
        const auto known = data.BaseImplicitsOf(data.ClassOf(base_type, {}, {}));
        return known ? *known : QStringList{"(not known)"};
    }

    // A piece of gear as the stash API sends one: its base, its frame, its
    // implicit lines, and `members` after them.
    QByteArray gear(const QString &base_type,
                    const QStringList &implicit_lines,
                    const QString &members = {},
                    const QString &league = "Standard",
                    int frame = 2)
    {
        QStringList mods;
        for (const QString &line : implicit_lines) {
            mods.append(QString(R"({"description": "%1"})").arg(line));
        }
        static const QStringList rarities{"Normal", "Magic", "Rare", "Unique"};
        return QString(R"json({
            "verified": false,
            "w": 1,
            "h": 1,
            "icon": "https://web.poecdn.com/image/test.png",
            "league": "%1",
            "id": "0f1e2d3c4b5a69788796a5b4c3d2e1f00f1e2d3c4b5a69788796a5b4c3d2e1f0",
            "name": "Hypnotic Finger",
            "typeLine": "%2",
            "baseType": "%2",
            "rarity": "%3",
            "identified": true,
            "ilvl": 78,
            "implicitMods": [%4],
            "explicitMods": [{"description": "+16% to Global Critical Strike Multiplier"}],
            "frameType": %5,
            "frameTypeId": "%3",
            "x": 0,
            "y": 0%6
        })json")
            .arg(league,
                 base_type,
                 rarities.at(frame),
                 mods.join(", "),
                 QString::number(frame),
                 members)
            .toUtf8();
    }

    std::vector<ItemLegacy> legacyOf(const QByteArray &json)
    {
        return makeTestItem(implicits(), json.constData(), makeTestStashLocation()).legacy();
    }

    std::vector<ItemLegacy> baseImplicit(const QString &reason)
    {
        return {{LegacyKind::BaseImplicit, reason}};
    }

    using Values = std::vector<std::pair<double, double>>;

} // namespace

void LegacyBaseImplicitTest::aLineIsReadIntoItsKeyAndItsNumbers_data()
{
    QTest::addColumn<QString>("line");
    QTest::addColumn<QString>("key");
    QTest::addColumn<Values>("values");
    // An item's line: each number once, as both ends.
    QTest::newRow("a number") << "+25% to Global Critical Strike Multiplier"
                              << "#% to Global Critical Strike Multiplier" << Values{{25, 25}};
    QTest::newRow("decimals") << "Regenerate 1.5% of Life per second"
                              << "Regenerate #% of Life per second" << Values{{1.5, 1.5}};
    QTest::newRow("below zero") << "-10% to Fire Resistance"
                                << "#% to Fire Resistance" << Values{{-10, -10}};
    QTest::newRow("no number") << "Has no Sockets"
                               << "Has no Sockets" << Values{};
    // The game data's text: a value that is rolled is its range.
    QTest::newRow("a range") << "+(20-30) to Dexterity"
                             << "# to Dexterity" << Values{{20, 30}};
    QTest::newRow("a range of decimals") << "(0.2-0.4)% of Damage Leeched as Life"
                                         << "#% of Damage Leeched as Life" << Values{{0.2, 0.4}};
    QTest::newRow("a range below zero") << "-(20-10)% to Fire Resistance"
                                        << "#% to Fire Resistance" << Values{{-20, -10}};
    QTest::newRow("a range across zero") << "+(-5-5)% to Fire Resistance"
                                         << "#% to Fire Resistance" << Values{{-5, 5}};
    QTest::newRow("a number and a range")
        << "1 to (5-6) Added Attack Lightning Damage per 200 Accuracy Rating"
        << "# to # Added Attack Lightning Damage per # Accuracy Rating"
        << Values{{1, 1}, {5, 6}, {200, 200}};
    QTest::newRow("two lines") << "25% less Accuracy Rating\n1 to 5 Added Attack Lightning Damage"
                               << "#% less Accuracy Rating # to # Added Attack Lightning Damage"
                               << Values{{25, 25}, {1, 1}, {5, 5}};
}

void LegacyBaseImplicitTest::aLineIsReadIntoItsKeyAndItsNumbers()
{
    QFETCH(QString, line);
    QFETCH(QString, key);
    QFETCH(Values, values);
    const AffixTable::Reading reading = AffixTable::Read(line);
    QCOMPARE(reading.key, key);
    QCOMPARE(reading.values, values);
    QCOMPARE(AffixTable::KeyOf(line), key);
}

void LegacyBaseImplicitTest::theGameDataKeepsABasesImplicits()
{
    QCOMPARE(baseImplicits(implicits(), "Jade Amulet"), QStringList{"+(20-30) to Dexterity"});
    QCOMPARE(baseImplicits(implicits(), "Moonstone Ring"),
             QStringList{"(7-10)% increased Cast Speed"});
    // A mod of two lines is one implicit.
    QCOMPARE(baseImplicits(implicits(), "Cloudwhisper Boots"),
             QStringList{"25% less Accuracy Rating\n"
                         "1 to (5-6) Added Attack Lightning Damage per 200 Accuracy Rating"});
}

// Three base items are named Two-Stone Ring, and a reply says only the name.
void LegacyBaseImplicitTest::basesOfOneNameGiveTheImplicitsOfEach()
{
    QCOMPARE(baseImplicits(implicits(), "Two-Stone Ring"),
             (QStringList{"+(12-16)% to Fire and Lightning Resistances",
                          "+(12-16)% to Cold and Lightning Resistances",
                          "+(12-16)% to Fire and Cold Resistances"}));
}

void LegacyBaseImplicitTest::aBaseWithoutAnImplicitHasNone()
{
    QCOMPARE(baseImplicits(implicits(), "Spine Bow"), QStringList());
}

void LegacyBaseImplicitTest::nothingIsKnownOfABaseTheGameDataDoesNotHave()
{
    QCOMPARE(baseImplicits(implicits(), "Leather Belt"), QStringList{"(not known)"});
    QCOMPARE(baseImplicits(emptyGameData(), "Jade Amulet"), QStringList{"(not known)"});
}

// A base with no implicit and a base whose implicits were not read are not
// the same thing: the second says nothing about an item.
void LegacyBaseImplicitTest::nothingIsKnownWithoutTheMods()
{
    const auto no_mods = GameData::Build({
        .item_classes = readRepoe("item_classes.min.json"),
        .base_items = readRepoe("implicits_base_items.json"),
    });
    QCOMPARE(baseImplicits(*no_mods, "Jade Amulet"), QStringList{"(not known)"});
    QCOMPARE(baseImplicits(*no_mods, "Spine Bow"), QStringList{"(not known)"});
}

void LegacyBaseImplicitTest::nothingIsKnownOfABaseWhoseImplicitTheModsLack()
{
    // The affixes of tests/fixtures/repoe: no implicit is among them.
    const auto other_mods = GameData::Build({
        .item_classes = readRepoe("item_classes.min.json"),
        .base_items = readRepoe("implicits_base_items.json"),
        .mods = readRepoe("mods.json"),
    });
    QCOMPARE(baseImplicits(*other_mods, "Jade Amulet"), QStringList{"(not known)"});
    QCOMPARE(baseImplicits(*other_mods, "Spine Bow"), QStringList());
}

void LegacyBaseImplicitTest::anItemWithItsBasesImplicitIsNotLegacy_data()
{
    QTest::addColumn<QString>("base_type");
    QTest::addColumn<QStringList>("lines");
    QTest::newRow("within the range") << "Jade Amulet" << QStringList{"+24 to Dexterity"};
    QTest::newRow("the least") << "Jade Amulet" << QStringList{"+20 to Dexterity"};
    QTest::newRow("the most") << "Jade Amulet" << QStringList{"+30 to Dexterity"};
    QTest::newRow("a fixed value")
        << "Vaal Rapier" << QStringList{"+25% to Global Critical Strike Multiplier"};
    QTest::newRow("one base of three of the name")
        << "Two-Stone Ring" << QStringList{"+14% to Cold and Lightning Resistances"};
    QTest::newRow("two lines as one")
        << "Cloudwhisper Boots"
        << QStringList{"25% less Accuracy Rating\\n"
                       "1 to 5 Added Attack Lightning Damage per 200 Accuracy Rating"};
    QTest::newRow("two lines as two")
        << "Cloudwhisper Boots"
        << QStringList{"25% less Accuracy Rating",
                       "1 to 6 Added Attack Lightning Damage per 200 Accuracy Rating"};
    // The game's markup is not part of a line.
    QTest::newRow("markup") << "Jade Amulet" << QStringList{"+24 to [Dexterity|Dexterity]"};
    QTest::newRow("no implicit, and none on the base") << "Spine Bow" << QStringList();
    // An implicit the item lacks is not looked for: the rule reads lines.
    QTest::newRow("no implicit") << "Jade Amulet" << QStringList();
}

void LegacyBaseImplicitTest::anItemWithItsBasesImplicitIsNotLegacy()
{
    QFETCH(QString, base_type);
    QFETCH(QStringList, lines);
    QCOMPARE(legacyOf(gear(base_type, lines)), std::vector<ItemLegacy>());
}

// The elder ring of the scene stash-priced-by-name.json, a Moonstone Ring of
// Hardcore, has the base's implicit of before 3.30.
void LegacyBaseImplicitTest::aLineTheBaseDoesNotHaveTodayIsLegacy()
{
    const std::vector<ItemLegacy> legacy = legacyOf(
        gear("Moonstone Ring", {"+15 to maximum Energy Shield"}, {}, "Hardcore"));
    QCOMPARE(legacy,
             baseImplicit("has the implicit \"+15 to maximum Energy Shield\"; Moonstone Ring "
                          "now has \"(7-10)% increased Cast Speed\""));

    // The other resistances are another base of the name; these are none.
    QCOMPARE(legacyOf(gear("Two-Stone Ring", {"+14% to Fire and Chaos Resistances"})),
             baseImplicit("has the implicit \"+14% to Fire and Chaos Resistances\"; Two-Stone "
                          "Ring now has \"+(12-16)% to Fire and Lightning Resistances\", "
                          "\"+(12-16)% to Cold and Lightning Resistances\" or "
                          "\"+(12-16)% to Fire and Cold Resistances\""));

    // One line of two is enough.
    QCOMPARE(legacyOf(
                 gear("Cloudwhisper Boots", {"25% less Accuracy Rating", "+30 to maximum Life"})),
             baseImplicit(
                 "has the implicit \"+30 to maximum Life\"; Cloudwhisper Boots now has \"25% "
                 "less Accuracy Rating / 1 to (5-6) Added Attack Lightning Damage per 200 "
                 "Accuracy Rating\""));
}

void LegacyBaseImplicitTest::aLineOnABaseWithNoImplicitTodayIsLegacy()
{
    QCOMPARE(legacyOf(gear("Spine Bow", {"6% increased Movement Speed"})),
             baseImplicit("has the implicit \"6% increased Movement Speed\"; Spine Bow now "
                          "has no implicit"));
}

void LegacyBaseImplicitTest::aValueOutsideTodaysRangeIsLegacy_data()
{
    QTest::addColumn<QString>("base_type");
    QTest::addColumn<QStringList>("lines");
    QTest::addColumn<QString>("reason");
    QTest::newRow("below")
        << "Jade Amulet" << QStringList{"+16 to Dexterity"}
        << "has the implicit \"+16 to Dexterity\"; Jade Amulet now has \"+(20-30) to "
           "Dexterity\"";
    QTest::newRow("above")
        << "Jade Amulet" << QStringList{"+31 to Dexterity"}
        << "has the implicit \"+31 to Dexterity\"; Jade Amulet now has \"+(20-30) to "
           "Dexterity\"";
    // Vaal Rapier has had +20% and +30% (#838).
    QTest::newRow("another fixed value")
        << "Vaal Rapier" << QStringList{"+30% to Global Critical Strike Multiplier"}
        << "has the implicit \"+30% to Global Critical Strike Multiplier\"; Vaal Rapier now "
           "has \"+25% to Global Critical Strike Multiplier\"";
    // Only the base of the name that has the line is named.
    QTest::newRow("one base of three")
        << "Two-Stone Ring" << QStringList{"+10% to Fire and Cold Resistances"}
        << "has the implicit \"+10% to Fire and Cold Resistances\"; Two-Stone Ring now has "
           "\"+(12-16)% to Fire and Cold Resistances\"";
    QTest::newRow("the second number of the second line")
        << "Cloudwhisper Boots"
        << QStringList{"25% less Accuracy Rating",
                       "1 to 9 Added Attack Lightning Damage per 200 Accuracy Rating"}
        << "has the implicit \"1 to 9 Added Attack Lightning Damage per 200 Accuracy "
           "Rating\"; Cloudwhisper Boots now has \"25% less Accuracy Rating / 1 to (5-6) "
           "Added Attack Lightning Damage per 200 Accuracy Rating\"";
}

void LegacyBaseImplicitTest::aValueOutsideTodaysRangeIsLegacy()
{
    QFETCH(QString, base_type);
    QFETCH(QStringList, lines);
    QFETCH(QString, reason);
    QCOMPARE(legacyOf(gear(base_type, lines)), baseImplicit(reason));
}

// A catalyst's quality raises the values of the mods it is for, an implicit
// among them: a Coral Ring of 20% reaches 36 Life, of a range that ends at
// 30. The quality's kind is not asked: more is allowed, never less.
void LegacyBaseImplicitTest::aCatalystRaisesWhatAnImplicitCanReach()
{
    const QString quality = R"json(,
        "properties": [{
            "name": "Quality (Life and Mana Modifiers)",
            "values": [["+20%", 1]],
            "displayMode": 0,
            "type": 6
        }])json";
    QVERIFY(legacyOf(gear("Coral Ring", {"+36 to maximum Life"}, quality)).empty());
    QVERIFY(legacyOf(gear("Coral Ring", {"+24 to maximum Life"}, quality)).empty());
    QCOMPARE(legacyOf(gear("Coral Ring", {"+37 to maximum Life"}, quality)).size(), size_t(1));
    QCOMPARE(legacyOf(gear("Coral Ring", {"+19 to maximum Life"}, quality)).size(), size_t(1));
    // Without the quality 36 is out of the range.
    QCOMPARE(legacyOf(gear("Coral Ring", {"+36 to maximum Life"})).size(), size_t(1));
}

// What can put another implicit on an item, or change the one it has, in
// the game of today: such an item says nothing about its base.
void LegacyBaseImplicitTest::anImplicitThatIsNotTheBasesOwnIsLeftAlone_data()
{
    QTest::addColumn<QString>("members");
    QTest::addColumn<int>("frame");
    QTest::newRow("corrupted") << R"(, "corrupted": true)" << 2;
    QTest::newRow("twice corrupted") << R"(, "corrupted": true, "doubleCorrupted": true)" << 2;
    QTest::newRow("synthesised") << R"(, "synthesised": true)" << 2;
    // A unique has the implicit its own design gives it (String of
    // Servitude, Starforge), and its older forms are another kind (#842).
    QTest::newRow("a unique") << "" << 3;
}

void LegacyBaseImplicitTest::anEldritchImplicitIsNotTheBases()
{
    const QStringList lines{"25% less Accuracy Rating", "+30 to maximum Life"};
    QVERIFY(!legacyOf(gear("Cloudwhisper Boots", lines)).empty());
    for (const QString &influence : {R"(, "searing": true)", R"(, "tangled": true)"}) {
        QCOMPARE(legacyOf(gear("Cloudwhisper Boots", lines, influence)), std::vector<ItemLegacy>());
    }
}

void LegacyBaseImplicitTest::anImplicitThatIsNotTheBasesOwnIsLeftAlone()
{
    QFETCH(QString, members);
    QFETCH(int, frame);
    const QStringList lines{"+15 to maximum Energy Shield"};
    QVERIFY(!legacyOf(gear("Moonstone Ring", lines)).empty());
    // It can be of another kind: a synthesised one is Synthesised.
    const auto legacy = legacyOf(gear("Moonstone Ring", lines, members, "Standard", frame));
    QVERIFY(!std::ranges::contains(legacy, LegacyKind::BaseImplicit, &ItemLegacy::kind));
}

// An item of more than 20% quality can carry "Item sells for much more to
// vendors" among its implicit lines, on any base: four such items of a real
// Standard stash had it (#838). It says nothing of the base, and the lines
// beside it are still compared.
void LegacyBaseImplicitTest::aLineTheGameAddsToAnyBaseIsNoBasesOwn()
{
    const QString sells = "Item sells for much more to vendors";
    QVERIFY(legacyOf(gear("Spine Bow", {sells})).empty());
    QVERIFY(legacyOf(gear("Jade Amulet", {"+24 to Dexterity", sells})).empty());
    QCOMPARE(legacyOf(gear("Jade Amulet", {sells, "+16 to Dexterity"})),
             baseImplicit("has the implicit \"+16 to Dexterity\"; Jade Amulet now has "
                          "\"+(20-30) to Dexterity\""));
}

void LegacyBaseImplicitTest::anItemOfAnUnknownBaseIsLeftAlone()
{
    // No base item of the name.
    QVERIFY(legacyOf(gear("Leather Belt", {"+15 to maximum Energy Shield"})).empty());
    // Not gear: a brooch for a rogue is of a domain of its own, and what
    // its implicit can be has not been looked into.
    QVERIFY(legacyOf(gear("Enamel Brooch", {"21% increased Rarity of Items dropped in Heists"}))
                .empty());
    // The base's implicits were not read.
    const Item item
        = makeTestItem(gear("Moonstone Ring", {"+15 to maximum Energy Shield"}).constData(),
                       makeTestStashLocation());
    QVERIFY(item.legacy().empty());
}

void LegacyBaseImplicitTest::onlyAnItemOfAPermanentLeagueIsJudged()
{
    const QStringList lines{"+15 to maximum Energy Shield"};
    QVERIFY(!legacyOf(gear("Moonstone Ring", lines, {}, "Standard")).empty());
    QVERIFY(legacyOf(gear("Moonstone Ring", lines, {}, "Covens")).empty());
}

ACQ_TEST_GUILESS_MAIN(LegacyBaseImplicitTest)
#include "tst_legacybaseimplicit.moc"
