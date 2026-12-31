// SPDX-License-Identifier: GPL-3.0-or-later

#include <QFile>
#include <QTest>

#include <memory>
#include <vector>

#include "gamedata.h"
#include "item.h"
#include "itemlegacy/itemlegacy.h"
#include "itemlocation.h"
#include "testfixtures.h"
#include "testsuite.h"

// A magic or rare item with a line at a value no modifier gives it today
// (#845). The game data says what each modifier gives today; the game adds
// up the modifiers of one stat into one line, so a value above every
// modifier's own range proves nothing where several can be on the item.
class LegacyOldValueTest : public QObject
{
    Q_OBJECT

private slots:
    void aValueNoModifierGivesIsLegacy_data();
    void aValueNoModifierGivesIsLegacy();
    void aValueOfTodayIsNot_data();
    void aValueOfTodayIsNot();
    void aCraftedOrFracturedLineIsJudgedToo();
    void aCatalystRaisesWhatAModifierCanReach();
    void anItemWhoseValuesAreNotItsModifiersOwnIsLeftAlone_data();
    void anItemWhoseValuesAreNotItsModifiersOwnIsLeftAlone();
    void nothingIsFoundWithoutTheMods();
    void onlyAnItemOfAPermanentLeagueIsJudged();
};

namespace {

    QByteArray readRepoe(const char *name)
    {
        const QString path = QFINDTESTDATA(QString("fixtures/repoe/%1").arg(name));
        QFile file(path);
        if (path.isEmpty() || !file.open(QIODevice::ReadOnly)) {
            qFatal("missing RePoE fixture %s", name);
        }
        return file.readAll();
    }

    // Real RePoE game data, whole entries cut from its files: the mods are
    // every prefix and suffix that shows one of five lines
    // (tests/fixtures/repoe/README.md).
    const GameData &gameData(bool with_mods = true)
    {
        static const auto build = [](const QByteArray &mods) {
            return GameData::Build({
                .item_classes = readRepoe("item_classes.min.json"),
                .base_items = readRepoe("base_items.json"),
                .mods = mods,
            });
        };
        static const std::shared_ptr<const GameData> with = build(readRepoe("old_value_mods.json"));
        static const std::shared_ptr<const GameData> without = build({});
        return with_mods ? *with : *without;
    }

    // An item as the stash API sends one: its base, its frame, one explicit
    // line, and `members` after them.
    QByteArray gear(const QString &base_type,
                    const QString &line,
                    const QString &members = {},
                    const QString &flags = {},
                    const QString &league = "Standard",
                    int frame = 2)
    {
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
            "explicitMods": [{"description": "%4"%5}],
            "frameType": %6,
            "frameTypeId": "%3",
            "x": 0,
            "y": 0%7
        })json")
            .arg(league,
                 base_type,
                 rarities.at(frame),
                 line,
                 flags.isEmpty() ? QString() : QString(R"(, "flags": {"%1": true})").arg(flags),
                 QString::number(frame),
                 members)
            .toUtf8();
    }

    std::vector<ItemLegacy> legacyOf(const QByteArray &json, bool with_mods = true)
    {
        return makeTestItem(gameData(with_mods), json.constData(), makeTestStashLocation()).legacy();
    }

    std::vector<ItemLegacy> oldValue(const QString &line)
    {
        return {{LegacyKind::OldValue,
                 QString(R"(has "%1", a value no modifier gives it today)").arg(line)}};
    }

    const char *const kOldLine = "Gain 3 Mana per Enemy Killed";

} // namespace

void LegacyOldValueTest::aValueNoModifierGivesIsLegacy_data()
{
    QTest::addColumn<QString>("base_type");
    QTest::addColumn<QString>("line");

    // From 4 to 50 since 3.26.0, from 1 before.
    QTest::newRow("below every tier") << "Gold Ring" << kOldLine;
    // At most 20 since 3.24.0, 40 before. One group of modifiers gives it.
    QTest::newRow("above every tier")
        << "Ruby Flask" << "39% additional Elemental Resistances during Effect";
    // A plain and a hybrid modifier can give this one together, and
    // neither gives less than 6.
    QTest::newRow("below what a sum starts at")
        << "Iron Greaves" << "5% increased Stun and Block Recovery";
}

void LegacyOldValueTest::aValueNoModifierGivesIsLegacy()
{
    QFETCH(QString, base_type);
    QFETCH(QString, line);
    QCOMPARE(legacyOf(gear(base_type, line)), oldValue(line));
}

void LegacyOldValueTest::aValueOfTodayIsNot_data()
{
    QTest::addColumn<QString>("base_type");
    QTest::addColumn<QString>("line");

    QTest::newRow("the least") << "Gold Ring" << "Gain 4 Mana per Enemy Killed";
    QTest::newRow("the most") << "Gold Ring" << "Gain 50 Mana per Enemy Killed";
    // Two modifiers of today, of at most 34% and 17%, on boots of the
    // current league.
    QTest::newRow("a sum of two") << "Iron Greaves" << "44% increased Stun and Block Recovery";
    // One modifier makes a flask use more charges and another fewer.
    QTest::newRow("a stat shown both ways") << "Ruby Flask" << "3% reduced Charges per use";
    QTest::newRow("a line no modifier here shows") << "Gold Ring" << "+900 to Dexterity";
    // A modifier of jewels is on no ring, and one of rings on no jewel.
    QTest::newRow("a line of another domain") << "Cobalt Jewel" << kOldLine;
}

void LegacyOldValueTest::aValueOfTodayIsNot()
{
    QFETCH(QString, base_type);
    QFETCH(QString, line);
    QCOMPARE(legacyOf(gear(base_type, line)), std::vector<ItemLegacy>{});
}

void LegacyOldValueTest::aCraftedOrFracturedLineIsJudgedToo()
{
    QCOMPARE(legacyOf(gear("Gold Ring", kOldLine, {}, "crafted")), oldValue(kOldLine));
    QCOMPARE(legacyOf(gear("Gold Ring", kOldLine, R"(, "fractured": true)", "fractured")),
             oldValue(kOldLine));
}

void LegacyOldValueTest::aCatalystRaisesWhatAModifierCanReach()
{
    const QString line = "Gain 60 Mana per Enemy Killed";
    const QString catalyst = R"json(, "properties": [{
        "name": "Quality (Life and Mana Modifiers)",
        "values": [["+20%", 1]],
        "displayMode": 0,
        "type": 6
    }])json";
    QCOMPARE(legacyOf(gear("Gold Ring", line)), oldValue(line));
    QCOMPARE(legacyOf(gear("Gold Ring", line, catalyst)), std::vector<ItemLegacy>{});
    QCOMPARE(legacyOf(gear("Gold Ring", kOldLine, catalyst)), oldValue(kOldLine));
}

void LegacyOldValueTest::anItemWhoseValuesAreNotItsModifiersOwnIsLeftAlone_data()
{
    QTest::addColumn<QString>("members");
    QTest::addColumn<int>("frame");

    // What a Reflecting Mist leaves.
    QTest::newRow("a mirrored ring") << R"(, "duplicated": true)" << 2;
    QTest::newRow("an implicit about magnitudes")
        << R"(, "implicitMods": [{"description": "25% increased Suffix Modifier Magnitudes"}])"
        << 2;
    QTest::newRow("a unique") << "" << 3;
}

void LegacyOldValueTest::anItemWhoseValuesAreNotItsModifiersOwnIsLeftAlone()
{
    QFETCH(QString, members);
    QFETCH(int, frame);
    QCOMPARE(legacyOf(gear("Gold Ring", kOldLine, members, {}, "Standard", frame)),
             std::vector<ItemLegacy>{});
}

void LegacyOldValueTest::nothingIsFoundWithoutTheMods()
{
    QCOMPARE(legacyOf(gear("Gold Ring", kOldLine), false), std::vector<ItemLegacy>{});
}

void LegacyOldValueTest::onlyAnItemOfAPermanentLeagueIsJudged()
{
    QCOMPARE(legacyOf(gear("Gold Ring", kOldLine, {}, {}, "Hardcore")), oldValue(kOldLine));
    QCOMPARE(legacyOf(gear("Gold Ring", kOldLine, {}, {}, "Covens")), std::vector<ItemLegacy>{});
}

ACQ_TEST_GUILESS_MAIN(LegacyOldValueTest)
#include "tst_legacyoldvalue.moc"
