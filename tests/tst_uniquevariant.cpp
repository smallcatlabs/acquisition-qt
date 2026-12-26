// SPDX-License-Identifier: GPL-3.0-or-later

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStringList>
#include <QTest>

#include <memory>
#include <vector>

#include "gamedata.h"
#include "item.h"
#include "itemlegacy/itemlegacy.h"
#include "itemlegacy/modline.h"
#include "itemlocation.h"
#include "legacyreference.h"
#include "testfixtures.h"
#include "testsuite.h"

// The legacy kind "Old variant" (#842): a unique whose lines are those of a
// form Path of Building says it had before some version, and not of the
// form of today. Judged line by line, since a Divine Orb gives an old copy
// the values of today and leaves it its lines (ruled 2026-12-24).
//
// The uniques are the ones the application's dataset has, and the items are
// written by hand in the shapes the stash API sends: the store exported for
// tests holds nothing older than 3.10 and no unique tab.
class UniqueVariantTest : public QObject
{
    Q_OBJECT

private slots:
    void aModLineIsItsWordsAndItsNumbers_data();
    void aModLineIsItsWordsAndItsNumbers();
    void aLineOnlyAnOldFormHasMakesAnOldVariant();
    void aValueOnlyAnOldFormHasMakesAnOldVariant();
    void aValueTheFormOfTodayCanHaveSaysNothing();
    void aCopyOfTodayIsNoOldVariant_data();
    void aCopyOfTodayIsNoOldVariant();
    void aCopyWithoutALineOfTodayIsAnOldVariant();
    void aUniqueThatNowDropsCorruptedIsToldByItsFlag();
    void aLineTheDatasetDoesNotHaveSaysNothing();
    void aLineWhoseChangeReachedExistingCopiesSaysNothing();
    void aRangeAcrossZeroIsReadInBothDirections();
    void catalystQualityTakesTheValuesOutOfTheJudgement();
    void anOldImplicitMakesAnOldVariant();
    void anImplicitACorruptionCanHaveGivenSaysNothing();
    void anOldImplicitOfTheBaseMakesAnOldVariant();
    void anImplicitThatIsTheUniquesOwnIsNotHeldAgainstTheBase();
    void aLineOnlyThePatchNotesKnowMakesAnOldVariant_data();
    void aLineOnlyThePatchNotesKnowMakesAnOldVariant();
    void aUniquePathOfBuildingComputesIsJudgedByItsLines_data();
    void aUniquePathOfBuildingComputesIsJudgedByItsLines();
    void aBaseTypeOnlyAnOldFormHasMakesAnOldVariant();
    void aNameOnSeveralBaseTypesIsJudgedAsTheOneItIsOn();
    void aFoilIsNotJudged();
    void onlyAnIdentifiedUniqueIsJudged();
    void anOldVariantOfAChallengeLeagueIsNoLegacyItem();
    void noUniqueOfTheSampleMadeInThisLeagueIsAnOldVariant();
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

    const GameData &referenceData()
    {
        static const std::shared_ptr<const GameData> data = GameData::Build(
            {.legacy_reference = readFile(LegacyReference::BundledPath())});
        return *data;
    }

    // The dataset beside ten base items and the mods that are their
    // implicits, as the game data of 3.30 has them.
    const GameData &dataWithBases()
    {
        static const std::shared_ptr<const GameData> data = GameData::Build({
            .item_classes = readRepoe("item_classes.min.json"),
            .base_items = readRepoe("implicits_base_items.json"),
            .mods = readRepoe("implicits_mods.json"),
            .legacy_reference = readFile(LegacyReference::BundledPath()),
        });
        return *data;
    }

    // A unique as the stash API sends one, as far as the rule reads it.
    struct Copy
    {
        QString name;
        QString base_type;
        QStringList explicits;
        QStringList implicits{};
        int frame{3};
        QString league{"Standard"};
        bool identified{true};
        // Members after the others, each with its comma: `,"corrupted": true`.
        QString more{};
    };

    QJsonArray mods(const QStringList &lines)
    {
        QJsonArray array;
        for (const QString &line : lines) {
            array.append(QJsonObject{{"description", line}});
        }
        return array;
    }

    QByteArray asJson(const Copy &copy)
    {
        QJsonObject item{
            {"verified", false},
            {"w", 2},
            {"h", 2},
            {"icon", "https://web.poecdn.com/image/test.png"},
            {"league", copy.league},
            {"id", "2b3c4d5e6f708192a3b4c5d6e7f8091a2b3c4d5e6f708192a3b4c5d6e7f8091a"},
            {"name", copy.identified ? copy.name : QString()},
            {"typeLine", copy.base_type},
            {"baseType", copy.base_type},
            {"rarity", "Unique"},
            {"identified", copy.identified},
            {"ilvl", 84},
            {"frameType", copy.frame},
            {"x", 0},
            {"y", 0},
        };
        if (!copy.explicits.isEmpty()) {
            item.insert("explicitMods", mods(copy.explicits));
        }
        if (!copy.implicits.isEmpty()) {
            item.insert("implicitMods", mods(copy.implicits));
        }
        QByteArray text = QJsonDocument(item).toJson(QJsonDocument::Compact);
        text.chop(1);
        return text + copy.more.toUtf8() + "}";
    }

    Item looked(const QByteArray &item, const GameData &data = referenceData())
    {
        return makeTestItem(data, item.constData(), makeTestStashLocation());
    }

    Item looked(const Copy &copy)
    {
        return looked(asJson(copy));
    }

    // Why the item is an old variant, or nothing when it is not one.
    QString oldVariant(const Item &item)
    {
        for (const ItemLegacy &entry : item.legacy()) {
            if (entry.kind == LegacyKind::UniqueVariant) {
                return entry.reason;
            }
        }
        return {};
    }

    QString oldVariant(const Copy &copy)
    {
        return oldVariant(looked(copy));
    }

    // The same with the game data's base items beside the dataset.
    QString oldVariantOnItsBase(const Copy &copy)
    {
        return oldVariant(looked(asJson(copy), dataWithBases()));
    }

    // Kaom's Heart had "+500 to maximum Life" and "(20-40)% increased Fire
    // Damage" from 1.0.0 to 3.25.0, and "+1000 to maximum Life" alone
    // before and since.
    Copy kaomsHeart(const QStringList &lines)
    {
        return {.name = "Kaom's Heart", .base_type = "Glorious Plate", .explicits = lines};
    }

    // Berek's Grip had "(10-15)% increased Cold Damage" before 2.6.0 and
    // has "(25-30)%" since.
    Copy bereksGrip(const QString &cold, const QString &more = {})
    {
        return {.name = "Berek's Grip",
                .base_type = "Two-Stone Ring",
                .explicits = {cold,
                              "Adds 1 to 61 Lightning Damage to Spells and Attacks",
                              "+34 to maximum Life",
                              "1% of Damage Leeched as Life against Shocked Enemies",
                              "1% of Damage Leeched as Energy Shield against Frozen Enemies"},
                .implicits = {"+14% to Cold and Lightning Resistances"},
                .more = more};
    }

    const QString kResistanceCatalyst = R"json(,"properties": [
        {"name": "Quality (Resistance Modifiers)", "values": [["+20%", 1]], "displayMode": 0,
         "type": 6}])json";

    void collectItems(const QJsonValue &value, std::vector<QJsonObject> &items)
    {
        if (value.isArray()) {
            for (const QJsonValue &entry : value.toArray()) {
                collectItems(entry, items);
            }
        } else if (value.isObject()) {
            const QJsonObject object = value.toObject();
            if (object.contains("frameType") && object.contains("baseType")) {
                items.push_back(object);
            }
            for (const QJsonValue &member : object) {
                collectItems(member, items);
            }
        }
    }

} // namespace

void UniqueVariantTest::aModLineIsItsWordsAndItsNumbers_data()
{
    QTest::addColumn<QString>("on_item");
    QTest::addColumn<QString>("in_dataset");
    QTest::addColumn<bool>("same_words");
    QTest::addColumn<bool>("fits");

    const auto row = [](const char *item, const char *dataset, bool words, bool fits) {
        QTest::addRow("%s | %s", item, dataset) << item << dataset << words << fits;
    };
    row("+34 to maximum Life", "+(30-40) to maximum Life", true, true);
    row("+41 to maximum Life", "+(30-40) to maximum Life", true, false);
    row("+500 to maximum Life", "+500 to maximum Life", true, true);
    row("+500 to maximum Life", "+1000 to maximum Life", true, false);
    row("+34 to maximum Mana", "+(30-40) to maximum Life", false, false);
    row("Adds 1 to 61 Lightning Damage to Attacks",
        "Adds 1 to (50-70) Lightning Damage to Attacks",
        true,
        true);
    row("Adds 2 to 61 Lightning Damage to Attacks",
        "Adds 1 to (50-70) Lightning Damage to Attacks",
        true,
        false);
    row("0.5% of Physical Attack Damage Leeched as Life",
        "(0.4-0.6)% of Physical Attack Damage Leeched as Life",
        true,
        true);
    // A penalty: Oskarm's "-(20-10)% to Chaos Resistance".
    row("-15% to Chaos Resistance", "-(20-10)% to Chaos Resistance", true, true);
    row("-9% to Chaos Resistance", "-(20-10)% to Chaos Resistance", true, false);
    row("+15% to Chaos Resistance", "-(20-10)% to Chaos Resistance", true, false);
    // A range across zero: Ventor's Gamble. The game writes what is under
    // zero with a minus, or as "reduced" where the line reads "increased".
    row("-12% to Fire Resistance", "+(-25-50)% to Fire Resistance", true, true);
    row("+47% to Fire Resistance", "+(-25-50)% to Fire Resistance", true, true);
    row("-26% to Fire Resistance", "+(-25-50)% to Fire Resistance", true, false);
    row("8% increased Quantity of Items found",
        "(-10-10)% reduced Quantity of Items found",
        true,
        true);
    row("8% reduced Quantity of Items found",
        "(-10-10)% reduced Quantity of Items found",
        true,
        true);
    row("25% reduced Ignite Duration on Enemies",
        "25% reduced Ignite Duration on Enemies",
        true,
        true);
    row("25% increased Ignite Duration on Enemies",
        "25% reduced Ignite Duration on Enemies",
        true,
        false);
    row("12% less Damage", "(10-15)% more Damage", true, false);
    // Path of Building does not always write a word as the game does.
    row("+34 to Maximum Life", "+(30-40) to maximum Life", true, true);
    row("Has no Sockets", "Has no Sockets", true, true);
    row("Has no Sockets", "Has 1 Socket", false, false);
    // A `#` that is in the line itself stands for no number (#915). Neither
    // the game nor the dataset writes one; a line read from a store can
    // hold anything.
    row("#% reduced Mana Cost of Skills", "#% reduced Mana Cost of Skills", true, true);
    row("#% reduced Mana Cost, 5% reduced Damage",
        "#% reduced Mana Cost, 5% reduced Damage",
        true,
        true);
    row("#% reduced Mana Cost, 6% reduced Damage",
        "#% reduced Mana Cost, 5% reduced Damage",
        true,
        false);
}

void UniqueVariantTest::aModLineIsItsWordsAndItsNumbers()
{
    QFETCH(QString, on_item);
    QFETCH(QString, in_dataset);
    QFETCH(bool, same_words);
    QFETCH(bool, fits);

    const ModLine item = ModLine::Read(on_item);
    const ModLine dataset = ModLine::Read(in_dataset);
    QCOMPARE(item.words == dataset.words, same_words);
    QCOMPARE(item.FitsWithin(dataset), fits);
}

void UniqueVariantTest::aLineOnlyAnOldFormHasMakesAnOldVariant()
{
    const Item item = looked(
        kaomsHeart({"Has no Sockets", "+1000 to maximum Life", "31% increased Fire Damage"}));
    QCOMPARE(item.legacy(),
             (std::vector<ItemLegacy>{
                 {LegacyKind::UniqueVariant,
                  "has the line \"31% increased Fire Damage\", which the unique had before "
                  "3.25.0"}}));

    // An old line with a value its old form did not have either is still a
    // line the unique no longer has.
    QCOMPARE(oldVariant(kaomsHeart({"Has no Sockets", "55% increased Fire Damage"})),
             QString("has the line \"55% increased Fire Damage\", which the unique had before "
                     "3.25.0"));
}

void UniqueVariantTest::aValueOnlyAnOldFormHasMakesAnOldVariant()
{
    QCOMPARE(oldVariant(bereksGrip("12% increased Cold Damage")),
             QString("has \"12% increased Cold Damage\", a value the unique had before 2.6.0"));

    // Each line is judged, the first is named and the others are counted.
    QCOMPARE(oldVariant(kaomsHeart(
                 {"Has no Sockets", "+500 to maximum Life", "31% increased Fire Damage"})),
             QString("has \"+500 to maximum Life\", a value the unique had before 3.25.0, and 1 "
                     "more such line"));
}

// "A value inside the overlap of the old and the current range is the same
// item either way" (#842): Atziri's Step had +(21-24)% chance to Suppress
// Spell Damage before 3.16.0 and has +(20-26)% since.
void UniqueVariantTest::aValueTheFormOfTodayCanHaveSaysNothing()
{
    const auto step = [](const QString &suppress) {
        return Copy{.name = "Atziri's Step",
                    .base_type = "Slink Boots",
                    .explicits = {suppress,
                                  "180% increased Evasion Rating",
                                  "+61 to maximum Life",
                                  "30% increased Movement Speed"}};
    };
    QVERIFY(looked(step("+22% chance to Suppress Spell Damage")).legacy().empty());
    QVERIFY(looked(step("+26% chance to Suppress Spell Damage")).legacy().empty());
    // A value no form has is not known to be old.
    QVERIFY(looked(step("+31% chance to Suppress Spell Damage")).legacy().empty());
}

void UniqueVariantTest::aCopyOfTodayIsNoOldVariant_data()
{
    QTest::addColumn<QByteArray>("item");

    QTest::newRow("Kaom's Heart") << asJson(kaomsHeart({"Has no Sockets", "+1000 to maximum Life"}));
    QTest::newRow("Berek's Grip") << asJson(bereksGrip("27% increased Cold Damage"));
    QTest::newRow("Arn's Anguish") << asJson(
        {.name = "Arn's Anguish",
         .base_type = "Cloth Belt",
         .explicits = {"+655 to Armour",
                       "13% increased maximum Life",
                       "+52% to Fire Resistance",
                       "+1 to Maximum Endurance Charges",
                       "Modifiers to Minimum Endurance Charges instead apply to Minimum Brutal "
                       "Charges",
                       "Maximum Brutal Charges is equal to Maximum Endurance Charges",
                       "Gain Brutal Charges instead of Endurance Charges"},
         .implicits = {"19% increased Stun and Block Recovery"}});
    // A unique with no retired form at all.
    QTest::newRow("Abberath's Hooves")
        << asJson({.name = "Abberath's Hooves",
                   .base_type = "Goathide Boots",
                   .explicits = {"Triggers Level 7 Abberath's Fury when Equipped",
                                 "+25 to Strength",
                                 "15% increased Movement Speed",
                                 "8% chance to Ignite",
                                 "When you Kill an Ignited Enemy, inflict an equivalent Ignite on "
                                 "each Enemy within 2 metres",
                                 "1% increased Fire Damage per 20 Strength",
                                 "Burning Hoofprints"}});
    // A copy with no lines read at all.
    QTest::newRow("no lines") << asJson(kaomsHeart({}));
}

void UniqueVariantTest::aCopyOfTodayIsNoOldVariant()
{
    QFETCH(QByteArray, item);
    QVERIFY(looked(item).legacy().empty());
}

// Arn's Anguish has had "+1 to Maximum Endurance Charges" since 3.17.0, and
// no line of the form before it is gone: an old copy is told by the line it
// lacks, whatever a Divine Orb made of its values.
void UniqueVariantTest::aCopyWithoutALineOfTodayIsAnOldVariant()
{
    Copy belt{.name = "Arn's Anguish",
              .base_type = "Cloth Belt",
              .explicits
              = {"+655 to Armour",
                 "13% increased maximum Life",
                 "+52% to Fire Resistance",
                 "Modifiers to Minimum Endurance Charges instead apply to Minimum Brutal Charges",
                 "Maximum Brutal Charges is equal to Maximum Endurance Charges",
                 "Gain Brutal Charges instead of Endurance Charges"},
              .implicits = {"19% increased Stun and Block Recovery"}};
    QCOMPARE(oldVariant(belt),
             QString("lacks the line \"+1 to Maximum Endurance Charges\", as the unique did "
                     "before 3.17.0"));

    // With a line the dataset does not have, the copy is not one the
    // dataset describes whole, and a line it lacks says nothing: the line
    // may be there in other words.
    belt.explicits.append("+1 to Maximum Brutal Charges");
    QVERIFY(looked(belt).legacy().empty());

    // A line of the old form missing as well: no form is whole.
    belt.explicits.removeLast();
    belt.explicits.removeFirst();
    QVERIFY(looked(belt).legacy().empty());
}

// Path of Building writes "Corrupted" as a line of the jewels that drop
// corrupted since 3.20.0. The game sends no such line: the item is flagged
// corrupted. A corrupted copy has the line, then, and an uncorrupted one is
// from before.
void UniqueVariantTest::aUniqueThatNowDropsCorruptedIsToldByItsFlag()
{
    Copy jewel{.name = "Energised Armour",
               .base_type = "Crimson Jewel",
               .explicits = {"18% increased Armour",
                             "Increases and Reductions to Energy Shield in Radius are "
                             "Transformed to apply to Armour at 200% of their value"}};
    QCOMPARE(oldVariant(jewel), QString("is not corrupted, as the unique was not before 3.20.0"));

    jewel.implicits = {"Corrupted Blood cannot be inflicted on you"};
    jewel.more = R"(,"corrupted": true)";
    QVERIFY(looked(jewel).legacy().empty());
    // Twice corrupted is corrupted, also when the game says only that
    // (WireTypesTest::doubleCorruptedCountsAsCorrupted, #915).
    jewel.more = R"(,"doubleCorrupted": true)";
    QVERIFY(looked(jewel).legacy().empty());
}

void UniqueVariantTest::aLineTheDatasetDoesNotHaveSaysNothing()
{
    QVERIFY(
        looked(kaomsHeart(
                   {"Has no Sockets", "+1000 to maximum Life", "Nearby Enemies are Intimidated"}))
            .legacy()
            .empty());
    // And takes nothing from a line that does say something.
    QVERIFY(!oldVariant(
                 kaomsHeart(
                     {"Has no Sockets", "+500 to maximum Life", "Nearby Enemies are Intimidated"}))
                 .isEmpty());
}

// Where the patch notes say a change reached the copies there were, a copy
// that still shows the old text is the item of today: "The Law of the Wilds
// unique claw now has a 20% chance to Trigger Level 25 Summon Spectral Wolf
// (previously Level 20). Existing items will be updated to the new value"
// (3.14.0). The patch notes win over Path of Building's forms (#842).
void UniqueVariantTest::aLineWhoseChangeReachedExistingCopiesSaysNothing()
{
    const auto claw = [](int level) {
        return Copy{.name = "Law of the Wilds",
                    .base_type = "Hellion's Paw",
                    .explicits
                    = {QString("20% chance to Trigger Level %1 Summon Spectral Wolf on Critical "
                               "Strike with this Weapon")
                           .arg(level),
                       "17% increased Attack Speed",
                       "25% increased Critical Strike Chance",
                       "+20% to Global Critical Strike Multiplier"}};
    };
    QVERIFY(looked(claw(25)).legacy().empty());
    QVERIFY(looked(claw(20)).legacy().empty());

    // A mod over two lines: Steelworm counts 8 Steel Shards since 3.26.0,
    // "This change automatically affects existing items". Its Impale line
    // came in 3.30.0, and a copy that shows the old count is not judged by
    // the line it lacks.
    const Copy quiver{.name = "Steelworm",
                      .base_type = "Broadhead Arrow Quiver",
                      .explicits = {"Grants Call of Steel",
                                    "45% increased Evasion Rating and Armour",
                                    "Deal no Non-Physical Damage",
                                    "Attacks that Fire Projectiles Consume up to 1 additional "
                                    "Steel Shard",
                                    "Skills Fire 3 additional Projectiles for 4 seconds after\n"
                                    "you consume a total of 12 Steel Shards"},
                      .implicits = {"9% increased Attack Speed"}};
    QVERIFY(looked(quiver).legacy().empty());
}

// Ventor's Gamble rolls each of its lines to either side of zero, and had a
// Quantity line before 3.25.0.
void UniqueVariantTest::aRangeAcrossZeroIsReadInBothDirections()
{
    const auto ring = [](const QStringList &more) {
        return Copy{.name = "Ventor's Gamble",
                    .base_type = "Gold Ring",
                    .explicits = QStringList{"+12 to maximum Life",
                                             "-31% to Item Rarity",
                                             "-12% to Fire Resistance",
                                             "+47% to Cold Resistance",
                                             "+3% to Lightning Resistance"}
                                 + more,
                    .implicits = {"+11% to Item Rarity"}};
    };
    QVERIFY(looked(ring({"9% reduced Mana Reservation Efficiency of Skills"})).legacy().empty());
    QVERIFY(looked(ring({"14% increased Mana Reservation Efficiency of Skills"})).legacy().empty());
    for (const char *quantity :
         {"7% increased Quantity of Items found", "4% reduced Quantity of Items found"}) {
        QCOMPARE(oldVariant(ring({quantity})),
                 QString("has the line \"%1\", which the unique had before 3.25.0").arg(quantity));
    }
}

// A catalyst raises the values of a ring's, an amulet's or a belt's lines,
// so a value outside today's range is not known to be an old one. A line
// is a line whatever its value.
void UniqueVariantTest::catalystQualityTakesTheValuesOutOfTheJudgement()
{
    QVERIFY(!oldVariant(bereksGrip("12% increased Cold Damage")).isEmpty());
    QVERIFY(looked(bereksGrip("12% increased Cold Damage", kResistanceCatalyst)).legacy().empty());

    Copy old = bereksGrip("27% increased Cold Damage", kResistanceCatalyst);
    old.explicits[4] = "1% of Damage Leeched as Mana against Frozen Enemies";
    QCOMPARE(oldVariant(old),
             QString("has the line \"1% of Damage Leeched as Mana against Frozen Enemies\", "
                     "which the unique had before 3.8.0"));
}

// A change to a base type's implicit does not reach the items there are
// (2.6.0, 3.7.0), and a unique's implicit is not always its base type's, so
// it is judged against the unique's own forms (#838 leaves it to #842).
// Abberath's Horn had "(10-14)% increased Spell Damage" before 3.21.0.
void UniqueVariantTest::anOldImplicitMakesAnOldVariant()
{
    const auto horn = [](const QString &implicit, const QString &more = {}) {
        return Copy{.name = "Abberath's Horn",
                    .base_type = "Goat's Horn",
                    .explicits = {"+41% to Damage over Time Multiplier for Ignite from Critical "
                                  "Strikes",
                                  "Adds 5 to 10 Fire Damage to Spells",
                                  "97% increased Global Critical Strike Chance",
                                  "Gain 10 Life per Ignited Enemy Killed",
                                  "25% reduced Ignite Duration on Enemies"},
                    .implicits = {implicit},
                    .more = more};
    };
    QVERIFY(looked(horn("Adds 2 to 4 Fire Damage to Spells and Attacks")).legacy().empty());
    // Hyrri's Bite moved from one Sharktooth Arrow Quiver to another in
    // 3.17.0. Two base types have the name, so only the patch notes tell
    // which implicit is the old one.
    const auto quiver = [](const QString &implicit) {
        return Copy{.name = "Hyrri's Bite",
                    .base_type = "Sharktooth Arrow Quiver",
                    .explicits = {"Gain 2 Life per Enemy Hit with Attacks"},
                    .implicits = {implicit}};
    };
    QCOMPARE(oldVariant(quiver("Gain 4 Life per Enemy Hit with Attacks")),
             QString("has the implicit \"Gain 4 Life per Enemy Hit with Attacks\", which the "
                     "unique had before 3.17.0"));
    QVERIFY(looked(quiver("Gain 7 Life per Enemy Hit with Attacks")).legacy().empty());
    QCOMPARE(oldVariant(horn("13% increased Spell Damage")),
             QString("has the implicit \"13% increased Spell Damage\", which the unique had "
                     "before 3.21.0"));
}

// A corruption puts an implicit of its own in the place of the unique's,
// and a synthesised unique has others: one of those can read as an implicit
// the unique once had.
void UniqueVariantTest::anImplicitACorruptionCanHaveGivenSaysNothing()
{
    Copy horn{.name = "Abberath's Horn",
              .base_type = "Goat's Horn",
              .explicits = {"Adds 5 to 10 Fire Damage to Spells"},
              .implicits = {"13% increased Spell Damage"}};
    QVERIFY(!oldVariant(horn).isEmpty());
    horn.more = R"(,"corrupted": true)";
    QVERIFY(looked(horn).legacy().empty());
    horn.more = R"(,"doubleCorrupted": true)";
    QVERIFY(looked(horn).legacy().empty());
    horn.more = R"(,"synthesised": true)";
    QVERIFY(looked(horn).legacy().empty());

    // Its other lines are judged as ever.
    horn.more = R"(,"corrupted": true)";
    horn.explicits.append("25% increased Fire Damage");
    QCOMPARE(oldVariant(horn),
             QString("has the line \"25% increased Fire Damage\", which the unique had before "
                     "3.29.0"));
}

// 3.30.0 gave the Moonstone Ring Cast Speed in the place of maximum Energy
// Shield, and "existing items are unaffected". Path of Building has the
// Heartbound Loop of today alone, whose implicit is its base's: a copy with
// another implicit has the base's old one, as a rare ring would. The lines
// are those of a real copy.
void UniqueVariantTest::anOldImplicitOfTheBaseMakesAnOldVariant()
{
    const auto loop = [](const QString &implicit, const QString &more = {}) {
        return Copy{.name = "Heartbound Loop",
                    .base_type = "Moonstone Ring",
                    .explicits = {"Regenerate 11.7 Life per second",
                                  "34% increased Mana Regeneration Rate",
                                  "Minions have 15% increased maximum Life",
                                  "Minions have 10% increased Area of Effect",
                                  "350 Physical Damage taken on Minion Death"},
                    .implicits = {implicit},
                    .more = more};
    };
    QCOMPARE(oldVariantOnItsBase(loop("+15 to maximum Energy Shield")),
             QString("has the implicit \"+15 to maximum Energy Shield\"; Moonstone Ring now has "
                     "\"(7-10)% increased Cast Speed\""));
    QCOMPARE(oldVariantOnItsBase(loop("9% increased Cast Speed")), QString());
    // An implicit the item may have from a corruption or a synthesis.
    QCOMPARE(oldVariantOnItsBase(loop("+15 to maximum Energy Shield", R"(,"corrupted": true)")),
             QString());
    QCOMPARE(oldVariantOnItsBase(loop("+15 to maximum Energy Shield", R"(,"synthesised": true)")),
             QString());
    // Without the game data's base items nothing is known of the base.
    QCOMPARE(oldVariant(loop("+15 to maximum Energy Shield")), QString());

    // The same line at a value the base no longer has.
    const auto rapier = [](const QString &implicit) {
        return Copy{.name = "Paradoxica",
                    .base_type = "Vaal Rapier",
                    .explicits = {"Attacks with this Weapon deal Double Damage"},
                    .implicits = {implicit}};
    };
    QCOMPARE(oldVariantOnItsBase(rapier("+30% to Global Critical Strike Multiplier")),
             QString("has the implicit \"+30% to Global Critical Strike Multiplier\"; Vaal Rapier "
                     "now has \"+25% to Global Critical Strike Multiplier\""));
    QCOMPARE(oldVariantOnItsBase(rapier("+25% to Global Critical Strike Multiplier")), QString());
}

// Path of Building gives the Timetwist of today maximum Energy Shield, which
// its base no longer has: the base says nothing of such a unique.
void UniqueVariantTest::anImplicitThatIsTheUniquesOwnIsNotHeldAgainstTheBase()
{
    for (const char *implicit : {"+18 to maximum Energy Shield", "+40 to maximum Energy Shield"}) {
        QCOMPARE(oldVariantOnItsBase({.name = "Timetwist",
                                      .base_type = "Moonstone Ring",
                                      .explicits = {},
                                      .implicits = {implicit}}),
                 QString());
    }
}

// Path of Building lists some uniques with their line of today and does not
// say it was another. The patch notes do, and the dataset has the old line
// from them (`retired_lines`). Each old copy here is a real one.
void UniqueVariantTest::aLineOnlyThePatchNotesKnowMakesAnOldVariant_data()
{
    QTest::addColumn<Copy>("old");
    QTest::addColumn<QString>("today");
    QTest::addColumn<QString>("reason");

    QTest::newRow("a value")
        << Copy{.name = "Victario's Influence",
                .base_type = "Lacquered Garb",
                .explicits = {"Socketed Gems have 30% increased Reservation Efficiency",
                              "Socketed Gems are Supported by Level 30 Generosity Support",
                              "+1 to Level of Socketed Aura Gems",
                              "125% increased Evasion and Energy Shield",
                              "33% increased Area of Effect of Aura Skills",
                              "15% increased effect of Non-Curse Auras from your Skills"}}
        << "Socketed Gems have 45% increased Reservation Efficiency"
        << "has \"Socketed Gems have 30% increased Reservation Efficiency\", a "
           "value the unique had before 3.16.0";
    QTest::newRow("another value")
        << Copy{.name = "Prism Guardian",
                .base_type = "Archon Kite Shield",
                .explicits = {"Socketed Gems have 25% increased Reservation "
                              "Efficiency",
                              "+2 to Level of Socketed Aura Gems",
                              "Socketed Gems Cost and Reserve Life instead of Mana",
                              "+21 to Dexterity",
                              "+25% to all Elemental Resistances"},
                .implicits = {"+12% to all Elemental Resistances"}}
        << "Socketed Gems have 30% increased Reservation Efficiency"
        << "has \"Socketed Gems have 25% increased Reservation "
           "Efficiency\", a value the unique had before 3.16.0";
    QTest::newRow("a line that is gone")
        << Copy{.name = "The Queen's Hunger",
                .base_type = "Vaal Regalia",
                .explicits = {"6% increased Cast Speed",
                              "127% increased Energy Shield",
                              "8% increased maximum Life"}}
        << "Offering Skills Triggered this way also affect you"
        << "has the line \"6% increased Cast Speed\", which the unique had before 3.26.0";
}

void UniqueVariantTest::aLineOnlyThePatchNotesKnowMakesAnOldVariant()
{
    QFETCH(Copy, old);
    QFETCH(QString, today);
    QFETCH(QString, reason);
    QCOMPARE(oldVariant(old), reason);
    old.explicits[0] = today;
    QCOMPARE(oldVariant(old), QString());
}

// The uniques a program of Path of Building's writes, with lines of which a
// copy has some: the dataset has those of their lines that changed
// (`added_uniques`), and says nothing of the others.
void UniqueVariantTest::aUniquePathOfBuildingComputesIsJudgedByItsLines_data()
{
    QTest::addColumn<QString>("name");
    QTest::addColumn<QString>("base_type");
    QTest::addColumn<QStringList>("lines");
    QTest::addColumn<QString>("reason");

    const auto eye = [](const char *row, const QString &line, const QString &reason) {
        QTest::newRow(row) << "Watcher's Eye" << "Prismatic Jewel"
                           << QStringList{"4% increased maximum Energy Shield",
                                          "6% increased maximum Life",
                                          "6% increased maximum Mana",
                                          "Unaffected by Shocked Ground while affected by Purity "
                                          "of Lightning",
                                          line}
                           << reason;
    };
    // A real copy, bought for this.
    eye("a value from before 3.12.0",
        "24% increased Mana Recovery Rate while affected by Clarity",
        "has \"24% increased Mana Recovery Rate while affected by Clarity\", a value the unique "
        "had "
        "before 3.12.0");
    eye("the same line today", "13% increased Mana Recovery Rate while affected by Clarity", "");
    eye("a line from before 3.12.0",
        "Regenerate 121 Life per Second while affected by Vitality",
        "has the line \"Regenerate 121 Life per Second while affected by Vitality\", which the "
        "unique had before 3.12.0");
    eye("a line from before 3.25.0",
        "9% of Physical Damage from Hits taken as Cold Damage while affected by Purity of Elements",
        "has the line \"9% of Physical Damage from Hits taken as Cold Damage while affected by "
        "Purity of Elements\", which the unique had before 3.25.0");
    eye("a line from before 3.8.0",
        "-7 to Total Mana Cost of Skills while affected by Clarity",
        "has the line \"-7 to Total Mana Cost of Skills while affected by Clarity\", which the "
        "unique had before 3.8.0");
    eye("the line in its place",
        "Non-Channelling Skills have -7 to Total Mana Cost while affected by Clarity",
        "");
    // 3.8.0 gave every copy this line in the place of two others.
    eye("a line every copy was given",
        "+40% to Damage over Time Multiplier while affected by Malevolence",
        "");
    eye("a line that is not in the dataset",
        "Adds 59 to 102 Cold Damage while affected by Hatred",
        "");

    const auto flight = [](const char *row, int value, const QString &reason) {
        QTest::newRow(row)
            << "Replica Dragonfang's Flight" << "Onyx Amulet"
            << QStringList{"+3 to Level of all Chain Hook Gems",
                           QString("+%1% to all Elemental Resistances").arg(value),
                           QString("%1% increased Reservation Efficiency of Skills").arg(value),
                           QString("Items and Gems have %1% reduced Attribute Requirements")
                               .arg(value)}
            << reason;
    };
    flight("values from before 3.23.0",
           12,
           "has \"+12% to all Elemental Resistances\", a value the unique had before 3.23.0, and 2 "
           "more such lines");
    // Both ranges have 10.
    flight("values both forms can have", 10, "");
    flight("values of today", 6, "");

    const auto robe = [](const char *row, int level, const QString &reason) {
        QTest::newRow(row) << "Skin of the Lords" << "Simple Robe"
                           << QStringList{"Sockets cannot be modified",
                                          QString("+%1 to Level of Socketed Gems").arg(level),
                                          "100% increased Global Defences",
                                          "You can only Socket Corrupted Gems in this item",
                                          "Supreme Ego"}
                           << reason;
    };
    robe("the level from before 3.16.0",
         1,
         "has \"+1 to Level of Socketed Gems\", a value the unique had before 3.16.0");
    robe("the level of today", 2, "");
}

void UniqueVariantTest::aUniquePathOfBuildingComputesIsJudgedByItsLines()
{
    QFETCH(QString, name);
    QFETCH(QString, base_type);
    QFETCH(QStringList, lines);
    QFETCH(QString, reason);
    QCOMPARE(oldVariant({.name = name, .base_type = base_type, .explicits = lines}), reason);
}

// Allelopathy was on Sorcerer Gloves before 3.19.0 and is on Satin Gloves
// since. Both base types still drop, so the copy is not discontinued.
void UniqueVariantTest::aBaseTypeOnlyAnOldFormHasMakesAnOldVariant()
{
    const auto gloves = [](const QString &base_type) {
        return Copy{.name = "Allelopathy", .base_type = base_type, .explicits = {}};
    };
    QCOMPARE(looked(gloves("Sorcerer Gloves")).legacy(),
             (std::vector<ItemLegacy>{
                 {LegacyKind::UniqueVariant,
                  "is on the base type Sorcerer Gloves, which the unique had before 3.19.0"}}));
    QVERIFY(looked(gloves("Satin Gloves")).legacy().empty());
    // A base type the dataset does not have the unique on says nothing.
    QVERIFY(looked(gloves("Conjurer Gloves")).legacy().empty());
}

// Grand Spectrum is a unique on each of three jewel base types, each with
// lines of its own.
void UniqueVariantTest::aNameOnSeveralBaseTypesIsJudgedAsTheOneItIsOn()
{
    const auto jewel = [](const QString &base_type, const QString &line) {
        return Copy{.name = "Grand Spectrum", .base_type = base_type, .explicits = {line}};
    };
    QVERIFY(looked(jewel("Viridian Jewel", "15% increased Elemental Damage per Grand Spectrum"))
                .legacy()
                .empty());
    QCOMPARE(oldVariant(
                 jewel("Viridian Jewel", "12% increased Elemental Damage per Grand Spectrum")),
             QString("has \"12% increased Elemental Damage per Grand Spectrum\", a value the "
                     "unique had before 3.10.0"));
    QCOMPARE(oldVariant(jewel("Cobalt Jewel", "Gain 30 Mana per Grand Spectrum")),
             QString("has the line \"Gain 30 Mana per Grand Spectrum\", which the unique had "
                     "before 3.10.0"));
    // The Cobalt Jewel never had the Viridian Jewel's line.
    QVERIFY(looked(jewel("Cobalt Jewel", "12% increased Elemental Damage per Grand Spectrum"))
                .legacy()
                .empty());
}

// A relic holds the values the unique first had, by design (2.6.0), and a
// foil of today is the item of today: the frame does not say which, so a
// foil is not judged.
void UniqueVariantTest::aFoilIsNotJudged()
{
    Copy heart = kaomsHeart({"Has no Sockets", "+500 to maximum Life"});
    QVERIFY(!oldVariant(heart).isEmpty());
    heart.frame = 9;
    QVERIFY(looked(heart).legacy().empty());
    heart.frame = 10;
    QVERIFY(looked(heart).legacy().empty());
    heart.frame = 3;
    heart.more = R"(,"isRelic": true)";
    QVERIFY(looked(heart).legacy().empty());
}

void UniqueVariantTest::onlyAnIdentifiedUniqueIsJudged()
{
    Copy heart = kaomsHeart({"Has no Sockets", "+500 to maximum Life"});
    heart.identified = false;
    QVERIFY(looked(heart).legacy().empty());

    // A rare item with the words of the unique's name.
    QJsonObject rare = QJsonDocument::fromJson(asJson(kaomsHeart({"+500 to maximum Life"}))).object();
    rare.insert("frameType", 2);
    rare.insert("rarity", "Rare");
    QVERIFY(looked(QJsonDocument(rare).toJson()).legacy().empty());

    // Without the dataset nothing is known of any unique.
    const QByteArray old = asJson(kaomsHeart({"Has no Sockets", "+500 to maximum Life"}));
    QVERIFY(makeTestItem(old.constData(), makeTestStashLocation()).legacy().empty());
}

void UniqueVariantTest::anOldVariantOfAChallengeLeagueIsNoLegacyItem()
{
    Copy heart = kaomsHeart({"Has no Sockets", "+500 to maximum Life"});
    heart.league = "Hardcore";
    QVERIFY(looked(heart).IsLegacy(LegacyKind::UniqueVariant));
    heart.league = "Covens";
    QVERIFY(looked(heart).legacy().empty());
}

// What a challenge league holds was made in this version of the game, so
// none of its uniques is an old variant, whatever Path of Building writes
// in other words than the game. The uniques of the sample's challenge
// leagues are judged here as if they lay in Standard.
void UniqueVariantTest::noUniqueOfTheSampleMadeInThisLeagueIsAnOldVariant()
{
    const QDir payloads(QFINDTESTDATA("fixtures/payloads"));
    QVERIFY(payloads.exists());

    int judged = 0;
    QStringList wrong;
    QDirIterator files(payloads.path(), {"*.json"}, QDir::Files);
    while (files.hasNext()) {
        QFile file(files.next());
        QVERIFY(file.open(QIODevice::ReadOnly));
        std::vector<QJsonObject> items;
        collectItems(QJsonDocument::fromJson(file.readAll()).object(), items);
        for (QJsonObject &object : items) {
            const QString league = object.value("league").toString();
            if ((object.value("frameType").toInt() != 3) || league.isEmpty()
                || IsPermanentLeague(league)) {
                continue;
            }
            const auto named = referenceData().legacy_reference().UniquesNamed(
                object.value("name").toString());
            if (named.empty()) {
                continue;
            }
            object.insert("league", "Standard");
            object.remove("socketedItems");
            const Item item = looked(QJsonDocument(object).toJson());
            ++judged;
            if (const QString reason = oldVariant(item); !reason.isEmpty()) {
                wrong.append(QString("%1 %2").arg(item.name(), reason));
            }
        }
    }
    QVERIFY2(wrong.isEmpty(), qPrintable(wrong.join("\n")));
    // The sample had 17 such uniques when this was written.
    QVERIFY2(judged >= 10, qPrintable(QString::number(judged)));
}

ACQ_TEST_GUILESS_MAIN(UniqueVariantTest)
#include "tst_uniquevariant.moc"
