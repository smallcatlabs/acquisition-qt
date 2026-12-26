// SPDX-License-Identifier: GPL-3.0-or-later

#include <QJsonDocument>
#include <QJsonObject>
#include <QTest>

#include "cruciblerecords.h"
#include "testfixtures.h"
#include "testsuite.h"
#include "ui/itemtooltiptext.h"

class ItemTooltipTextTest : public QObject
{
    Q_OBJECT

private slots:
    void rareWithImplicitAndExplicitMods();
    void corruptedUnidentifiedItem();
    void displayMode3Property();
    void displayMode3Requirement();
    void talismanRequirements();
    void requirementsWithMarkup();
    void runeModsAreShown();
    void grantedSkillsAreShown();
    void aFlasksEffectIsShown();
    void aCharmsEffectIsShown();
    void valuesWithMarkup();
    void vestigialAndDesecratedModsAreShown();
    void allocatedCrucibleLinesAreShownInTheirColour();
    void scourgeLinesAndTierAreShownWhereTheGameHasThem();
    void legacyKindsAreTheLastSection();
    void aBreakTheGameSentIsANewLine();
};

void ItemTooltipTextTest::rareWithImplicitAndExplicitMods()
{
    const Item item = makeTestItem(R"json({
        "baseType": "Stygian Vise",
        "explicitMods": [
            {"description": "+8 to Strength"},
            {"description": "+26 to maximum Energy Shield"},
            {"description": "+98 to maximum Life"},
            {"description": "+26 to maximum Mana"},
            {"description": "+48% to Lightning Resistance"},
            {"description": "+19% to Fire and Cold Resistances", "flags": {"crafted": true}}
        ],
        "frameType": 2,
        "frameTypeId": "Rare",
        "h": 1,
        "icon": "https://web.poecdn.com/image/test.png",
        "id": "rare-implicit-explicit",
        "identified": true,
        "ilvl": 83,
        "implicitMods": [{"description": "Has 1 Abyssal Socket"}],
        "inventoryId": "Belt",
        "name": "Kraken Shackle",
        "properties": [
            {
                "displayMode": 0,
                "name": "Quality (Attribute Modifiers)",
                "type": 6,
                "values": [["+5%", 1]]
            }
        ],
        "requirements": [
            {
                "displayMode": 0,
                "name": "Level",
                "type": 62,
                "values": [["67", 0]]
            }
        ],
        "typeLine": "Stygian Vise",
        "verified": false,
        "w": 2,
        "x": 0,
        "y": 0
    })json",
                                   makeTestStashLocation());

    const QString expected = "<center>"
                             "Quality (Attribute Modifiers): <font color='#88f'>+5%</font>"
                             "<br><img src=':/separators/SeparatorRare.png'><br>"
                             "Requires Level <font color='#fff'>67</font>"
                             "<br><img src=':/separators/SeparatorRare.png'><br>"
                             "<font color='#88f'>Has 1 Abyssal Socket</font>"
                             "<br><img src=':/separators/SeparatorRare.png'><br>"
                             "<font color='#88f'>+8 to Strength<br>"
                             "+26 to maximum Energy Shield<br>"
                             "+98 to maximum Life<br>"
                             "+26 to maximum Mana<br>"
                             "+48% to Lightning Resistance</font><br>"
                             "<font color='#b4b4ff'>+19% to Fire and Cold Resistances</font>"
                             "</center>";
    QCOMPARE(GenerateItemInfo(item, "Rare", true), expected);
}

void ItemTooltipTextTest::corruptedUnidentifiedItem()
{
    const Item item = makeTestItem(R"json({
        "baseType": "Breach Ring",
        "corrupted": true,
        "frameType": 2,
        "frameTypeId": "Rare",
        "h": 1,
        "icon": "https://web.poecdn.com/image/test.png",
        "id": "corrupted-unidentified",
        "identified": false,
        "ilvl": 82,
        "implicitMods": [{"description": "Properties are doubled while in a Breach"}],
        "inventoryId": "Stash1",
        "name": "",
        "typeLine": "Breach Ring",
        "verified": false,
        "w": 1,
        "x": 0,
        "y": 6
    })json",
                                   makeTestStashLocation());

    const QString expected = "<center>"
                             "<font color='#88f'>Properties are doubled while in a Breach</font>"
                             "<br><img src=':/separators/SeparatorRare.png'><br>"
                             "<font color='#d20000'>Unidentified<br>Corrupted</font>"
                             "</center>";
    QCOMPARE(GenerateItemInfo(item, "Rare", true), expected);
}

void ItemTooltipTextTest::displayMode3Property()
{
    const Item item = makeTestItem(R"json({
        "baseType": "Facetor's Lens",
        "descrText": "Right click this item then left click a gem to apply it.",
        "explicitMods": [{"description": "Adds stored experience to a gem, up to its maximum level"}],
        "frameType": 5,
        "frameTypeId": "Currency",
        "h": 1,
        "icon": "https://web.poecdn.com/image/test.png",
        "id": "display-mode-3-property",
        "identified": true,
        "ilvl": 0,
        "inventoryId": "Stash1",
        "name": "",
        "properties": [
            {
                "displayMode": 3,
                "name": "Stored Experience: {0}",
                "type": 31,
                "values": [["350000000", 0]]
            }
        ],
        "typeLine": "Facetor's Lens",
        "verified": false,
        "w": 1,
        "x": 40,
        "y": 0
    })json",
                                   makeTestStashLocation());

    const QString expected = "<center>"
                             "Stored Experience: <font color='#fff'>350000000</font>"
                             "<br><img src=':/separators/SeparatorCurrency.png'><br>"
                             "<font color='#88f'>Adds stored experience to a gem, up to its "
                             "maximum level</font>"
                             "</center>";
    QCOMPARE(GenerateItemInfo(item, "Currency", true), expected);
}

// #677: a heist item's requirement has a pattern for a name and a value for
// each of its places: a level, and the job it is a level in. The values go
// in their places, each in its colour, as those of a property of the same
// display mode do: "Requires Level 4 in Any Job". The brooch as the stash
// API sends it.
//
// The number the filters read is as it was: the first value, under the name
// as sent. It is a level in a job and not the level a character needs, so it
// is not under "Level", where the Level filter of Requirements would find it.
void ItemTooltipTextTest::displayMode3Requirement()
{
    const Item item = makeTestItem(R"json({
        "baseType": "Enamel Brooch",
        "descrText": "Can only be equipped to Heist members.",
        "explicitMods": [
            {"description": "Heist Chests have a 7% chance to Duplicate contained Essences"},
            {"description": "8% increased Job Experience gain"}
        ],
        "frameType": 2,
        "frameTypeId": "Rare",
        "h": 1,
        "icon": "https://web.poecdn.com/image/test.png",
        "id": "display-mode-3-requirement",
        "identified": true,
        "ilvl": 81,
        "implicitMods": [{"description": "21% increased Rarity of Items dropped in Heists"}],
        "inventoryId": "Stash1",
        "name": "Armageddon Collar",
        "properties": [
            {
                "displayMode": 3,
                "name": "Any Heist member can equip this item.",
                "values": [["", 0]]
            }
        ],
        "requirements": [
            {
                "displayMode": 3,
                "name": "Level {0} in {1}",
                "values": [["4", 0], ["Any Job", 0]]
            }
        ],
        "typeLine": "Enamel Brooch",
        "verified": false,
        "w": 1,
        "x": 6,
        "y": 0
    })json",
                                   makeTestStashLocation());

    const QString expected = "<center>"
                             "Any Heist member can equip this item."
                             "<br><img src=':/separators/SeparatorRare.png'><br>"
                             "Requires Level <font color='#fff'>4</font> in "
                             "<font color='#fff'>Any Job</font>"
                             "<br><img src=':/separators/SeparatorRare.png'><br>"
                             "<font color='#88f'>21% increased Rarity of Items dropped in "
                             "Heists</font>"
                             "<br><img src=':/separators/SeparatorRare.png'><br>"
                             "<font color='#88f'>Heist Chests have a 7% chance to Duplicate "
                             "contained Essences<br>"
                             "8% increased Job Experience gain</font>"
                             "</center>";
    QCOMPARE(GenerateItemInfo(item, "Rare", true), expected);

    const auto &requirements = item.requirements();
    QCOMPARE(requirements.size(), size_t(1));
    QCOMPARE(requirements.at("Level {0} in {1}"), 4);
}

// #645: a Path of Exile 2 item, whose requirement is sent as
// "[Intelligence|Int]".
void ItemTooltipTextTest::requirementsWithMarkup()
{
    const auto sandals = readSceneItem("poe2-character-null-override.json", "Wrapped Sandals");
    const QString text = GenerateItemInfo(*sandals, "Rare", true);
    QVERIFY2(text.contains("Requires Level <font color='#fff'>17</font>, "
                           "Int <font color='#fff'>17</font><br>"),
             qPrintable(text));
}

// #645: what the rune in a Path of Exile 2 item gives it.
void ItemTooltipTextTest::runeModsAreShown()
{
    const auto sandals = readSceneItem("poe2-character-null-override.json", "Wrapped Sandals");
    const QString text = GenerateItemInfo(*sandals, "Rare", false);
    QVERIFY2(text.contains("<hr><font color='#b4b4ff'>+10% to Fire Resistance<br>"
                           "Bonded: +20 to maximum Life<br>"
                           "Bonded: +20 to maximum Mana</font><br><hr>"),
             qPrintable(text));
}

// #645: what a utility flask does ends its properties, after the charges, as
// in the game's own copy of one (#550).
void ItemTooltipTextTest::aFlasksEffectIsShown()
{
    const auto flask = readSceneItem("character-guardian.json", "Ruby Flask");
    const QString text = GenerateItemInfo(*flask, "Normal", false);
    QVERIFY2(text.contains("Currently has <font color='#fff'>50</font> Charges<br>"
                           "<font color='#88f'>+5% to maximum Fire Resistance<br>"
                           "+40% to Fire Resistance</font><br><hr>"
                           "Requires Level"),
             qPrintable(text));
}

// #645: what a Path of Exile 2 charm does.
void ItemTooltipTextTest::aCharmsEffectIsShown()
{
    const auto charm = readSceneItem("poe2-character-null-override.json", "Sapphire Charm");
    const QString text = GenerateItemInfo(*charm, "Normal", false);
    QVERIFY2(text.contains("Currently has <font color='#fff'>40</font> Charges<br>"
                           "<font color='#88f'>+25% to Cold Resistance</font><br><hr>"
                           "Requires Level"),
             qPrintable(text));
}

// #645: the skill a Path of Exile 2 item grants, after the requirements and
// before the mods.
void ItemTooltipTextTest::grantedSkillsAreShown()
{
    const auto shield = readSceneItem("poe2-character-granted-skill.json",
                                      "Splintered Tower Shield");
    const QString text = GenerateItemInfo(*shield, "Normal", false);
    QVERIFY2(text.endsWith("Armour: <font color='#fff'>18</font><br><hr>"
                           "Grants Skill: <font color='#fff'>Level 1 Raise Shield</font></center>"),
             qPrintable(text));

    const auto wand = readSceneItem("poe2-character-null-override.json",
                                    "Ruinous Withered Wand of Talent");
    const QString with_mods = GenerateItemInfo(*wand, "Magic", false);
    QVERIFY2(with_mods.contains("Requires Level <font color='#fff'>9</font><br><hr>"
                                "Grants Skill: <font color='#fff'>Level 5 Chaos Bolt</font>"
                                "<br><hr><font color='#a29162'>+2 to Level of all"),
             qPrintable(with_mods));
}

// #645: the skill a Path of Exile 2 sceptre grants, whose reservation is sent
// as "27 [Spirit]". The other two values are made up: no reply seen has markup
// in the value of a granted skill or of a requirement.
void ItemTooltipTextTest::valuesWithMarkup()
{
    const auto skill = readSceneItem("poe2-character-supported-granted-skill.json",
                                     "Skeletal Warrior");
    const QString text = GenerateItemInfo(*skill, "Gem", false);
    QVERIFY2(text.contains("Reservation: <font color='#fff'>27 Spirit</font>"), qPrintable(text));
    QCOMPARE(skill->properties().at("Reservation"), "27 Spirit");

    const Item made_up = makeTestItem(R"json({
        "verified": false, "w": 1, "h": 1, "icon": "", "name": "", "typeLine": "Test",
        "baseType": "Test", "identified": true, "ilvl": 1, "frameType": 0, "frameTypeId": "Normal",
        "requirements": [{"name": "Level {0} in {1}", "displayMode": 3,
                          "values": [["4", 0], ["[Any|Any Job]", 0]]}],
        "grantedSkills": [{"name": "Grants Skill", "displayMode": 0,
                           "values": [["Level 5 [ChaosBolt|Chaos Bolt]", 25]]}]
    })json",
                                      makeTestStashLocation());
    const QString made_up_text = GenerateItemInfo(made_up, "Normal", false);
    QVERIFY2(made_up_text.contains("Level <font color='#fff'>4</font> in "
                                   "<font color='#fff'>Any Job</font>"),
             qPrintable(made_up_text));
    QVERIFY2(made_up_text.contains("Grants Skill: <font color='#fff'>Level 5 Chaos Bolt</font>"),
             qPrintable(made_up_text));
}

// #858: the text is rich text, where a line break is a space, so a break the
// game sends in a text has to be written as one. It sends "\r\n" and "\n", in
// mod lines, in the names of properties and in their values: the lines of a
// Serrated Fossil and of a Blighted Map, a property of a Blood-filled Vessel
// and one of a Voltaxic Flashpowder.
void ItemTooltipTextTest::aBreakTheGameSentIsANewLine()
{
    const Item item = makeTestItem(R"json({
        "verified": false, "w": 1, "h": 1, "icon": "", "name": "", "typeLine": "Test",
        "baseType": "Test", "identified": true, "ilvl": 1, "frameType": 0, "frameTypeId": "Normal",
        "properties": [
            {"name": "Monsters:\n{0}", "displayMode": 3, "type": 106, "values": [["Warmonger", 10]]},
            {"name": "This item can be equipped by:\n{0}", "displayMode": 3,
             "values": [["Huck, the Soldier\nTibbs, the Giant", 0]]}],
        "implicitMods": [
            {"description": "Area is infested with Fungal Growths\nCan be Anointed up to 3 times"}],
        "explicitMods": [{"description": "More Attack modifiers\r\nFewer Caster modifiers"}]
    })json",
                                   makeTestStashLocation());

    // Both tabs of the item panel.
    for (const bool fancy : {true, false}) {
        const QString text = GenerateItemInfo(item, "Normal", fancy);
        QVERIFY2(text.contains("Monsters:<br><font color='#fff'>Warmonger</font>"),
                 qPrintable(text));
        QVERIFY2(text.contains("This item can be equipped by:<br>"
                               "<font color='#fff'>Huck, the Soldier<br>Tibbs, the Giant</font>"),
                 qPrintable(text));
        QVERIFY2(text.contains("Area is infested with Fungal Growths<br>"
                               "Can be Anointed up to 3 times"),
                 qPrintable(text));
        QVERIFY2(text.contains("More Attack modifiers<br>Fewer Caster modifiers"), qPrintable(text));
    }
}

void ItemTooltipTextTest::talismanRequirements()
{
    const Item item = makeTestItem(R"json({
        "baseType": "Deep One Talisman",
        "corrupted": true,
        "enchantMods": ["Allocates Crackling Speed"],
        "explicitMods": [
            {"description": "Adds 18 to 28 Fire Damage to Attacks"},
            {"description": "27% increased Global Critical Strike Chance"},
            {"description": "+23 to maximum Energy Shield"},
            {"description": "+54 to maximum Life"},
            {"description": "+16% to all Elemental Resistances"},
            {"description": "+11% to Chaos Resistance"}
        ],
        "frameType": 2,
        "frameTypeId": "Rare",
        "h": 1,
        "icon": "https://web.poecdn.com/image/test.png",
        "id": "talisman",
        "identified": true,
        "ilvl": 71,
        "implicitMods": [{"description": "28% increased Cold Damage"}],
        "inventoryId": "Stash1",
        "name": "Doom Idol",
        "requirements": [
            {
                "displayMode": 0,
                "name": "Level",
                "type": 62,
                "values": [["48", 0]]
            }
        ],
        "typeLine": "Deep One Talisman",
        "verified": false,
        "w": 1,
        "x": 2,
        "y": 3
    })json",
                                   makeTestStashLocation());

    const QString expected = "<center>"
                             "Requires Level <font color='#fff'>48</font>"
                             "<br><img src=':/separators/SeparatorRare.png'><br>"
                             "<font color='#b4b4ff'>Allocates Crackling Speed</font>"
                             "<br><img src=':/separators/SeparatorRare.png'><br>"
                             "<font color='#88f'>28% increased Cold Damage</font>"
                             "<br><img src=':/separators/SeparatorRare.png'><br>"
                             "<font color='#88f'>Adds 18 to 28 Fire Damage to Attacks<br>"
                             "27% increased Global Critical Strike Chance<br>"
                             "+23 to maximum Energy Shield<br>"
                             "+54 to maximum Life<br>"
                             "+16% to all Elemental Resistances<br>"
                             "+11% to Chaos Resistance</font>"
                             "<br><img src=':/separators/SeparatorRare.png'><br>"
                             "<font color='#d20000'>Corrupted</font>"
                             "</center>";
    QCOMPARE(GenerateItemInfo(item, "Rare", true), expected);
}

// #266: a desecrated mod is shown in the section it arrived in; a vestigial
// mod in a section of its own after the implicits. Neither has styling of
// its own.
void ItemTooltipTextTest::vestigialAndDesecratedModsAreShown()
{
    const Item item = makeTestItem(R"json({
        "baseType": "Leather Belt",
        "explicitMods": [
            {"description": "+80 to maximum Life", "flags": {"desecrated": true}},
            {"description": "+48% to Lightning Resistance"}
        ],
        "frameType": 2,
        "frameTypeId": "Rare",
        "h": 1,
        "icon": "https://web.poecdn.com/image/test.png",
        "id": "flagged",
        "identified": true,
        "ilvl": 83,
        "implicitMods": [
            {"description": "Has 1 Abyssal Socket"},
            {"description": "+30 to maximum Life", "flags": {"vestigial": true}}
        ],
        "inventoryId": "Belt",
        "name": "Kraken Shackle",
        "typeLine": "Leather Belt",
        "verified": false,
        "w": 2,
        "x": 0,
        "y": 0
    })json",
                                   makeTestStashLocation());

    const QString expected = "<center>"
                             "<font color='#88f'>Has 1 Abyssal Socket</font>"
                             "<br><img src=':/separators/SeparatorRare.png'><br>"
                             "<font color='#88f'>+30 to maximum Life</font>"
                             "<br><img src=':/separators/SeparatorRare.png'><br>"
                             "<font color='#88f'>+80 to maximum Life<br>"
                             "+48% to Lightning Resistance</font>"
                             "</center>";
    QCOMPARE(GenerateItemInfo(item, "Rare", true), expected);
}

// #675: the lines of the allocated nodes of an item's crucible tree are
// shown in a section of their own after the item's explicit mods, where the
// game's own tooltip has them, in the colour the game gives them,
// rgb(255, 115, 57). They stand in the nodes' order, without the header and
// the tier the copied text writes over each node. A node that gives a support
// gem has its line there, the game's markup read as text. No line of a node
// that is not allocated is shown: the bow's tree has two such nodes, with a
// line each. The bow and the staff as the stash API sent them.
void ItemTooltipTextTest::allocatedCrucibleLinesAreShownInTheirColour()
{
    const Item bow = makeTestItem(kCrucibleBow, makeTestStashLocation());
    const QString fancy = GenerateItemInfo(bow, "Rare", true);
    QCOMPARE(fancy,
             QString("<center>"
                     "Bow<br>"
                     "Quality: <font color='#88f'>+12%</font><br>"
                     "Physical Damage: <font color='#88f'>76-220</font><br>"
                     "Critical Strike Chance: <font color='#fff'>5.00%</font><br>"
                     "Attacks per Second: <font color='#fff'>1.50</font>"
                     "<br><img src=':/separators/SeparatorRare.png'><br>"
                     "Requires Level <font color='#fff'>56</font>, "
                     "Dex <font color='#88f'>125</font>"
                     "<br><img src=':/separators/SeparatorRare.png'><br>"
                     "<font color='#88f'>75% increased Physical Damage<br>"
                     "+8% to Fire Resistance<br>"
                     "Grants 5 Life per Enemy Hit<br>"
                     "53% increased Elemental Damage with Attack Skills</font>"
                     "<br><img src=':/separators/SeparatorRare.png'><br>"
                     "<font color='#ff7339'>Adds 7 to 16 Physical Damage<br>"
                     "+12% to Quality<br>"
                     "30% reduced Attribute Requirements<br>"
                     "Socketed Gems are Supported by Level 10 Iron Grip Support</font>"
                     "<br><img src=':/separators/SeparatorRare.png'><br>"
                     "<font color='#7f7f7f'>"
                     "Legacy (Crucible): has a crucible passive skill tree</font>"
                     "</center>"));
    // Nodes 1 and 7 of the bow's tree, which are not allocated.
    QVERIFY(!fancy.contains("+0.6% to Critical Strike Chance"));
    QVERIFY(!fancy.contains("32% increased Area of Effect if Intelligence is below 100"));

    // The plain text has the same section, after a rule.
    const QString plain = GenerateItemInfo(bow, "Rare", false);
    QVERIFY2(plain.endsWith("53% increased Elemental Damage with Attack Skills</font>"
                            "<br><hr>"
                            "<font color='#ff7339'>Adds 7 to 16 Physical Damage<br>"
                            "+12% to Quality<br>"
                            "30% reduced Attribute Requirements<br>"
                            "Socketed Gems are Supported by Level 10 Iron Grip Support</font>"
                            "<br><hr>"
                            "<font color='#7f7f7f'>"
                            "Legacy (Crucible): has a crucible passive skill tree</font>"
                            "</center>"),
             qPrintable(plain));
    QVERIFY(!plain.contains("+0.6% to Critical Strike Chance"));

    // The staff's one allocated node is one that gives a support gem; three
    // more nodes of its tree give one and are not allocated.
    const Item staff = makeTestItem(kCrucibleStaff, makeTestStashLocation());
    const QString unique = GenerateItemInfo(staff, "Unique", true);
    QVERIFY2(unique.endsWith(
                 "Has a Crucible Passive Skill Tree with only Support Passive Skills<br>"
                 "Crucible Passive Skill Tree is removed if this Modifier is removed</font>"
                 "<br><img src=':/separators/SeparatorUnique.png'><br>"
                 "<font color='#ff7339'>"
                 "Socketed Gems are Supported by Level 30 Unleash Support</font>"
                 "<br><img src=':/separators/SeparatorUnique.png'><br>"
                 "<font color='#7f7f7f'>"
                 "Legacy (Crucible): has a crucible passive skill tree</font>"
                 "</center>"),
             qPrintable(unique));
    QCOMPARE(unique.count("#ff7339"), 1);
    QCOMPARE(unique.count("Socketed Gems are Supported"), 1);

    // "Corrupted" stays the game's last section, after the crucible lines;
    // what makes the item a legacy one comes after all of them (#836). The
    // staff is not corrupted: the field is added to its record here.
    QJsonObject record = QJsonDocument::fromJson(kCrucibleStaff).object();
    record.insert("corrupted", true);
    const Item corrupted = makeTestItem(QJsonDocument(record).toJson().constData(),
                                        makeTestStashLocation());
    const QString ended = GenerateItemInfo(corrupted, "Unique", true);
    QVERIFY2(ended.endsWith("<font color='#ff7339'>"
                            "Socketed Gems are Supported by Level 30 Unleash Support</font>"
                            "<br><img src=':/separators/SeparatorUnique.png'><br>"
                            "<font color='#d20000'>Corrupted</font>"
                            "<br><img src=':/separators/SeparatorUnique.png'><br>"
                            "<font color='#7f7f7f'>"
                            "Legacy (Crucible): has a crucible passive skill tree</font>"
                            "</center>"),
             qPrintable(ended));
}

// #836: the kinds of legacy item an item is of, a line for each with what
// decided it, as the last section. An item of no kind has no such section.
void ItemTooltipTextTest::legacyKindsAreTheLastSection()
{
    QJsonObject record = QJsonDocument::fromJson(kCrucibleMaul).object();
    record.insert("scourged", QJsonObject{{"tier", 2}});
    const Item both = makeTestItem(QJsonDocument(record).toJson().constData(),
                                   makeTestStashLocation());
    const QString text = GenerateItemInfo(both, "Normal", false);
    QVERIFY2(text.endsWith("<br><hr>"
                           "<font color='#7f7f7f'>"
                           "Legacy (Crucible): has a crucible passive skill tree<br>"
                           "Legacy (Scourged): is scourged (tier 2)</font>"
                           "</center>"),
             qPrintable(text));

    // The same item in a challenge league is of no kind.
    record.insert("league", "Covens");
    const Item current = makeTestItem(QJsonDocument(record).toJson().constData(),
                                      makeTestStashLocation());
    QVERIFY(!GenerateItemInfo(current, "Normal", false).contains("Legacy"));
    QVERIFY(!GenerateItemInfo(current, "Normal", true).contains("Legacy"));
}

// The scourge lines are a section between the enchantments and the implicits,
// and the scourge tier one after "Corrupted", in the game's orange. The lines
// are those the game's own tooltip shows of a Shavronne's Wrappings; it has
// the flavour text before the tier, which this text does not show.
void ItemTooltipTextTest::scourgeLinesAndTierAreShownWhereTheGameHasThem()
{
    QJsonObject record = QJsonDocument::fromJson(R"json({
        "verified": false, "w": 2, "h": 3, "icon": "", "name": "Shavronne's Wrappings",
        "typeLine": "Occultist's Vestment", "baseType": "Occultist's Vestment",
        "identified": true, "ilvl": 86, "frameType": 3, "frameTypeId": "Unique",
        "league": "Standard",
        "enchantMods": [{"description": "Grants +1 to Intelligence per 2% Quality"}],
        "scourgeMods": ["+24 to maximum Energy Shield", "-30% to Lightning Resistance"],
        "implicitMods": [{"description": "+2 to Level of Socketed Warcry Gems"}],
        "explicitMods": [{"description": "+33% to Lightning Resistance"}],
        "corrupted": true, "scourged": {"tier": 3}
    })json")
                             .object();
    const auto shown = [&record] {
        const Item item = makeTestItem(QJsonDocument(record).toJson().constData(),
                                       makeTestStashLocation());
        return GenerateItemInfo(item, "Unique", false);
    };
    const QString text = shown();
    QVERIFY2(text.contains("Grants +1 to Intelligence per 2% Quality</font><br><hr>"
                           "<font color='#ff6e25'>+24 to maximum Energy Shield<br>"
                           "-30% to Lightning Resistance</font><br><hr>"
                           "<font color='#88f'>+2 to Level of Socketed Warcry Gems</font>"),
             qPrintable(text));
    QVERIFY2(text.contains("<font color='#d20000'>Corrupted</font><br><hr>"
                           "<font color='#ff6e25'>Scourged (Tier 3)</font><br><hr>"
                           "<font color='#7f7f7f'>Legacy (Scourged)"),
             qPrintable(text));

    // A scourged map has the tier alone, and most items have neither.
    record.remove("scourgeMods");
    QCOMPARE(shown().count("#ff6e25"), 1);
    record.remove("scourged");
    QVERIFY(!shown().contains("#ff6e25"));
}

ACQ_TEST_GUILESS_MAIN(ItemTooltipTextTest)

#include "tst_itemtooltiptext.moc"
