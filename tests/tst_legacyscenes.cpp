// SPDX-License-Identifier: GPL-3.0-or-later

#include <QFile>
#include <QStringList>
#include <QTest>

#include <map>
#include <memory>
#include <vector>

#include "gamedata.h"
#include "item.h"
#include "itemlegacy/itemlegacy.h"
#include "legacyreference.h"
#include "testfixtures.h"
#include "testsuite.h"

// What the legacy rules (#835) say of real items: 72 items of one Standard
// stash, cut from the replies of a refresh of December 24, 2026 (#844;
// tests/fixtures/scenes/README.md, "The legacy scenes"). Each rule has a
// suite of its own with items written by hand; this one holds them all to
// what the game sent, with the bundled dataset and the game data of 3.30.
// Some items are here because a rule says nothing of them, and should not.
// A 53rd scene is a tab of 17 items bought for these tests on December 25,
// 2026.
class LegacyScenesTest : public QObject
{
    Q_OBJECT

private slots:
    void anItemOfTheStashIsOfTheKindsTheRulesGive_data();
    void anItemOfTheStashIsOfTheKindsTheRulesGive();
    void everyItemOfALegacySceneIsListed();
};

namespace {

    // An item of a scene, by the name the item tree shows, and each kind it
    // is of with the rule's reason: "Crucible: has a crucible passive skill
    // tree".
    struct Judged
    {
        const char *scene;
        const char *item;
        QStringList kinds;
    };

    const std::vector<Judged> &judged()
    {
        static const std::vector<Judged> items = {
            {"stash-legacy-orb-of-binding.json",
             "Orb of Binding",
             {R"(Discontinued: is of a type that can no longer be obtained since 3.30.0 (Orb of Binding))"}},
            {"stash-legacy-perandus-coin.json",
             "Perandus Coin",
             {R"(Discontinued: is of a type that can no longer be obtained since 3.16.0 (Perandus Coin))"}},
            {"stash-legacy-perandus-coin.json",
             "Cartographer's Chisel",
             {R"(Discontinued: is of a type that can no longer be obtained since 3.28.0 (Cartographer's Chisel))"}},
            {"stash-legacy-scouting-report.json",
             "Influenced Scouting Report",
             {R"(Discontinued: is of a type that can no longer be obtained since 3.28.0 (Influenced Scouting Report))"}},
            // Enchanted by an Enkindling Orb, which is still to be had: not the Sacred Grove's.
            {"stash-legacy-flasks.json", "Endless Gold Flask of the Lynx", {}},
            {"stash-legacy-flasks.json",
             "Taste of Hate Sapphire Flask",
             {R"(Old variant: has the line "15% of Physical Damage from Hits taken as Cold Damage during Effect", which the unique had before 3.25.0)"}},
            {"stash-legacy-flasks.json",
             "Dabbler's Topaz Flask of the Dove",
             {R"(Retired modifier: has "17% increased Attack Speed during Effect", which can no longer be added to Utility Flasks (since 3.25.0))"}},
            {"stash-legacy-flasks.json",
             "Bismuth Flask of the Hummingbird",
             {R"(Retired modifier: has "14% increased Cast Speed during Effect", which can no longer be added to Utility Flasks (since 3.25.0))"}},
            {"stash-legacy-divination-distillate.json",
             "Divination Distillate Large Hybrid Flask",
             {R"(Old variant: has the line "12% increased Quantity of Items found during Effect", which the unique had before 3.25.0, and 2 more such lines)"}},
            {"stash-legacy-forbidden-taste.json",
             "Forbidden Taste Quartz Flask",
             {R"(Old variant: has "8% of Maximum Life taken as Chaos Damage per second", a value the unique had before 3.15.0)"}},
            // No statement that a breachstone can no longer be obtained was found (#841).
            {"stash-legacy-fragments.json", "Esh's Breachstone", {}},
            {"stash-legacy-fragments.json",
             "Sacrifice at Midnight",
             {R"(Discontinued: is of a type that can no longer be obtained since 3.30.0 (Sacrifice at Midnight))"}},
            {"stash-legacy-awakened-gem.json",
             "Awakened Controlled Destruction Support",
             {R"(Discontinued: is of a type that can no longer be obtained since 3.28.0 (Awakened Controlled Destruction Support))"}},
            // A map of an old series is a converted item: it is a Map (Tier N) like
            // today's, and only its icon keeps the old series (13 here). Not counted
            // (ruled 2026-12-25, #837).
            {"stash-legacy-map-series-thirteen.json", "Forsaken Haven Map (Tier 10)", {}},
            // Series 14.
            {"stash-legacy-map-series-fourteen.json", "Hate Trap Map (Tier 7)", {}},
            // Series 24, today's.
            {"stash-legacy-map-series-twenty-four.json", "Map (Tier 16)", {}},
            {"stash-legacy-the-beachhead.json",
             "The Beachhead Map (Tier 15)",
             {R"(Discontinued: is a unique that can no longer be obtained since 3.28.0)"}},
            {"stash-legacy-moonstone-ring.json",
             "Piscator's Vigil Imbued Wand",
             {R"(Discontinued: is of a type that can no longer be obtained since 3.27.0 (Imbued Wand))",
              R"(Old variant: has the implicit "37% increased Spell Damage", which the unique had before 3.27.0, and 1 more such line)"}},
            {"stash-legacy-moonstone-ring.json",
             "Ralakesh's Impatience Riveted Boots",
             {R"(Old variant: lacks the line "-1 to Maximum Frenzy Charges", as the unique did before 3.30.0)"}},
            {"stash-legacy-moonstone-ring.json",
             "Plague Grasp Moonstone Ring",
             {R"(Base implicit: has the implicit "+18 to maximum Energy Shield"; Moonstone Ring now has "(7-10)% increased Cast Speed")"}},
            // A Foulborn unique, which the dataset does not have: nothing is said of it.
            {"stash-legacy-foulborn-unique.json", "Foulborn Rime Gaze Mind Cage", {}},
            {"stash-legacy-inward-eye.json",
             "Crown of the Inward Eye Prophet Crown",
             {R"(Labyrinth enchantment: has the Labyrinth enchantment "+1 to Maximum number of Bladestorms at a time")"}},
            {"stash-legacy-inward-eye.json",
             "Diviner's Incubator",
             {R"(Discontinued: is of a type that can no longer be obtained since 3.29.0 (Diviner's Incubator))"}},
            {"stash-legacy-inward-eye.json",
             "Viper Breeze Synthesised Assassin Bow",
             {R"(Synthesised: is synthesised, and not unique)",
              R"(Retired modifier: has "+30% to Fire Resistance", which can no longer be added to Bows (since 3.26.0))",
              R"(Old modifier value: has "Gain 4 Life per Enemy Killed", a value no modifier gives it today)"}},
            {"stash-legacy-amethyst-ring.json",
             "Carrion Gyre Amethyst Ring",
             {R"(Base implicit: has the implicit "+20% to Chaos Resistance"; Amethyst Ring now has "+(13-19)% to Chaos Resistance")"}},
            {"stash-legacy-enchanted-helmet-and-boots.json",
             "Pain Hoof Shagreen Boots",
             {R"(Labyrinth enchantment: has the Labyrinth enchantment "10% increased Movement Speed if you haven't been Hit Recently")"}},
            {"stash-legacy-enchanted-helmet-and-boots.json",
             "Dire Ward Deicide Mask",
             {R"(Labyrinth enchantment: has the Labyrinth enchantment "Pestilent Strike has 24% increased Area of Effect")"}},
            {"stash-legacy-enchanted-helmet-and-boots.json",
             "Frigid Carved Wand of Craft",
             {R"(Discontinued: is of a type that can no longer be obtained since 3.27.0 (Carved Wand))",
              R"(Retired modifier: has "+16% to Cold Resistance", which can no longer be added to Wands (since 3.26.0))"}},
            {"stash-legacy-scourged-helmet.json",
             "Gloom Ward Eternal Burgonet",
             {R"(Labyrinth enchantment: has the Labyrinth enchantment "30% increased Corrupting Fever Duration")",
              R"(Retired modifier: has "+3 to Level of Socketed Minion Gems", which can no longer be added to Helmets (since 3.19.0))"}},
            {"stash-legacy-scourged-helmet.json",
             "Hypnotic Crown Mind Cage",
             {R"(Scourged: is scourged (tier 0))",
              R"(Labyrinth enchantment: has the Labyrinth enchantment "Divine Ire deals 25% increased Damage")"}},
            {"stash-legacy-corrupted-jewels.json",
             "Fortress Covenant Cobalt Jewel",
             {R"(Old variant: is not corrupted, as the unique was not before 3.20.0)"}},
            // Corrupted, as the unique drops today; the jewel beside it is not.
            {"stash-legacy-corrupted-jewels.json", "Energised Armour Crimson Jewel", {}},
            {"stash-legacy-clutching-talisman.json",
             "Death Gorget Clutching Talisman",
             {R"(Discontinued: is of a type that can no longer be obtained since 3.29.0 (Clutching Talisman))"}},
            {"stash-legacy-enchanted-gloves.json",
             "Call of the Brotherhood Two-Stone Ring",
             {R"(Incubated: is incubating "valuable Currency Shards or Harbinger Item")"}},
            {"stash-legacy-enchanted-gloves.json",
             "Survival Instincts Viridian Jewel",
             {R"(Discontinued: is a unique that can no longer be obtained)",
              R"(Old variant: has the line "+20 to Dexterity", which the unique had before 3.16.0, and 1 more such line)"}},
            {"stash-legacy-enchanted-gloves.json",
             "Maligaro's Virtuosity Deerskin Gloves",
             {R"(Labyrinth enchantment: has the Labyrinth enchantment "Trigger Word of Blades on Hit")"}},
            {"stash-legacy-convoking-wand.json",
             "Beast Cry Convoking Wand",
             {R"(Base implicit: has the implicit "Can roll Minion Modifiers"; Convoking Wand now has "Minions deal (26-30)% increased Damage")"}},
            // A unique the dataset does not have.
            {"stash-legacy-forbidden-flame.json", "Forbidden Flame Crimson Jewel", {}},
            {"stash-legacy-abyss-jewel-minion-speed.json",
             "Whispering Globe Ghastly Eye Jewel",
             {R"(Retired modifier: has "Minions have +97 to Accuracy Rating", which can no longer be added to Abyss Jewels (since 3.27.0))",
              R"(Old modifier value: has "Minions deal 5 to 8 additional Chaos Damage", a value no modifier gives it today)"}},
            {"stash-legacy-abyss-jewel-curse-effect.json",
             "Hollow Glare Hypnotic Eye Jewel",
             {R"(Retired modifier: has "2% increased Effect of your Curses", which can no longer be added to Abyss Jewels (since 3.20.0))"}},
            {"stash-legacy-two-life-lines.json",
             "Rift Visage Eternal Burgonet",
             {R"(Labyrinth enchantment: has the Labyrinth enchantment "Explosive Arrow deals 40% increased Damage")"}},
            {"stash-legacy-bow-poison.json",
             "Vortex Reach Maraketh Bow",
             {R"(Retired modifier: has "35% increased Damage with Poison", which can no longer be added to Bows (since 3.25.0))"}},
            {"stash-legacy-mace-bleeding.json",
             "Rune Smasher Wyrm Mace",
             {R"(Retired modifier: has "Attacks have 25% chance to cause Bleeding", which can no longer be added to One Hand Maces (since 3.25.0))"}},
            {"stash-legacy-claw-poison.json",
             "Damnation Hunger Eagle Claw",
             {R"(Retired modifier: has "42% increased Damage with Poison", which can no longer be added to Claws (since 3.25.0))"}},
            // Its implicit, "Item sells for much more to vendors", is no base's: the
            // base has none and the item is not judged by it.
            {"stash-legacy-syndicates-garb.json", "Sol Shell Syndicate's Garb", {}},
            {"stash-legacy-rustic-sash.json",
             "Sorrow Clasp Rustic Sash",
             {R"(Retired modifier: has "10% chance for Flasks you use to not consume Charges", which can no longer be added to Belts (since 3.21.0))"}},
            {"stash-legacy-imbued-wand.json",
             "Soul Branch Imbued Wand",
             {R"(Discontinued: is of a type that can no longer be obtained since 3.27.0 (Imbued Wand))"}},
            {"stash-legacy-imbued-wand.json",
             "Honour Desire Cobalt Jewel",
             {R"(Retired modifier: has "15% reduced Effect of Chill and Shock on you", which can no longer be added to Jewels (since 3.20.0))"}},
            {"stash-legacy-imbued-wand.json",
             "Honour Breaker Brass Maul",
             {R"(Retired modifier: has "Attacks have 25% chance to cause Bleeding", which can no longer be added to Two Hand Maces (since 3.25.0))",
              R"(Old modifier value: has "5% increased Light Radius", a value no modifier gives it today)"}},
            {"stash-legacy-two-toned-boots.json",
             "Sol Stride Two-Toned Boots",
             {R"(Base implicit: has the implicit "+11% to Cold and Lightning Resistances"; Two-Toned Boots now has "+(16-20)% to Cold and Lightning Resistances")"}},
            {"stash-legacy-catalysed-ring.json",
             "Rapture Wrap Vaal Regalia",
             {R"(Retired modifier: has "Enemies you Kill Explode, dealing 3% of their Life as Physical Damage", which can no longer be added to Body Armours (since 3.14.0))"}},
            {"stash-legacy-catalysed-ring.json",
             "Pain Turn Amethyst Ring",
             {R"(Retired modifier: has "15% faster start of Energy Shield Recharge", which can no longer be added to Rings (since 3.16.0))",
              R"(Base implicit: has the implicit "+9% to Chaos Resistance"; Amethyst Ring now has "+(13-19)% to Chaos Resistance")"}},
            {"stash-legacy-signal-fire.json",
             "The Signal Fire Fire Arrow Quiver",
             {R"(Discontinued: is a unique that can no longer be obtained)",
              R"(Old variant: is on the base type Fire Arrow Quiver, which the unique had before 3.17.0)"}},
            {"stash-legacy-war-buckler.json",
             "Empyrean Sanctuary War Buckler",
             {R"(Retired modifier: has "+4% Chance to Block", which can no longer be added to Shields (since 3.25.0))"}},
            {"stash-legacy-talisman-quantity.json",
             "Grim Heart Spinefuse Talisman",
             {R"(Discontinued: is of a type that can no longer be obtained since 3.29.0 (Spinefuse Talisman))",
              R"(Retired modifier: has "6% increased Quantity of Items found", which can no longer be added to Amulets (since 3.25.0))"}},
            {"stash-legacy-fiend-dagger.json",
             "Chimeric Skewer Fiend Dagger",
             {R"(Retired modifier: has "+44% to Fire Resistance", which can no longer be added to Rune Daggers (since 3.26.0))",
              R"(Base implicit: has the implicit "40% increased Global Critical Strike Chance"; Fiend Dagger now has "(50-55)% increased Global Critical Strike Chance")"}},
            {"stash-legacy-demons-horn.json",
             "Demon's Horn",
             {R"(Base implicit: has the implicit "Adds 28 to 53 Fire Damage to Spells and Attacks"; Demon's Horn now has "(30-34)% increased Spell Damage")"}},
            // The old Black Maw Talisman shares its name with today's, so the name
            // does not tell them apart (#841).
            {"stash-legacy-black-maw-talisman.json", "Sol Choker Black Maw Talisman", {}},
            {"stash-legacy-spiked-gloves.json",
             "Corpse Grip Spiked Gloves",
             {R"(Base implicit: has the implicit "18% increased Melee Damage"; Spiked Gloves now has "(24-30)% increased Melee Damage")"}},
            {"stash-legacy-jewel-mana-cost.json",
             "Pandemonium Heart Crimson Jewel",
             {R"(Retired modifier: has "3% reduced Mana Cost of Skills", which can no longer be added to Jewels (since 3.24.0))",
              R"(Old modifier value: has "+3% to Fire Damage over Time Multiplier", a value no modifier gives it today)"}},
            {"stash-legacy-jewel-mana-cost.json",
             "Havoc Butcher Siege Axe",
             {R"(Retired modifier: has "Attacks have 30% chance to cause Bleeding", which can no longer be added to One Hand Axes (since 3.25.0))",
              R"(Old modifier value: has "Gain 1 Mana per Enemy Killed", a value no modifier gives it today)"}},
            {"stash-legacy-abyss-jewel-damage-reduction.json",
             "Morbid Orb Ghastly Eye Jewel",
             {R"(Retired modifier: has "2% additional Physical Damage Reduction if you weren't Damaged by a Hit Recently", which can no longer be added to Abyss Jewels (since 3.29.0))",
              R"(Old modifier value: has "Minions deal 3 to 16 additional Lightning Damage", a value no modifier gives it today)"}},
            {"stash-legacy-bloodboil.json",
             "Bloodboil Coral Ring",
             {R"(Renamed: has the name it had before 3.17.0; the unique is now Winterweave)"}},
            {"stash-legacy-bow-bleeding.json",
             "Vengeance Wing Imperial Bow",
             {R"(Retired modifier: has "Attacks have 20% chance to cause Bleeding", which can no longer be added to Bows (since 3.25.0))"}},
            {"stash-legacy-axe-bleeding.json",
             "Viper Thirst Sundering Axe",
             {R"(Retired modifier: has "Attacks have 20% chance to cause Bleeding", which can no longer be added to Two Hand Axes (since 3.25.0))"}},
            {"stash-legacy-crucible-maul.json",
             "Spiny Maul",
             {R"(Crucible: has a crucible passive skill tree)"}},
            {"stash-legacy-sword-bleeding.json",
             "Blasting Elder Sword of Bloodletting",
             {R"(Retired modifier: has "Attacks have 20% chance to cause Bleeding", which can no longer be added to One Hand Swords (since 3.25.0))"}},
            {"stash-legacy-primordial-staff.json",
             "Wrath Goad Primordial Staff",
             {R"(Base implicit: has the implicit "+18% Chance to Block Attack Damage"; Primordial Staff now has "+25% Chance to Block Spell Damage")"}},
            {"stash-legacy-two-hand-sword-bleeding.json",
             "Smoking Footman Sword of Haemophilia",
             {R"(Crucible: has a crucible passive skill tree)",
              R"(Retired modifier: has "Attacks have 25% chance to cause Bleeding", which can no longer be added to Two Hand Swords (since 3.25.0))"}},
            {"stash-legacy-spirit-shield.json",
             "Empyrean Call Fossilised Spirit Shield",
             {R"(Base implicit: has the implicit "15% increased Spell Damage"; Fossilised Spirit Shield now has "Minions deal (5-10)% increased Damage")"}},
            {"stash-legacy-abyss-jewel-and-ring.json",
             "Foul Bane Synthesised Murderous Eye Jewel",
             {R"(Synthesised: is synthesised, and not unique)",
              R"(Retired modifier: has "35% increased Damage with Hits and Ailments against Abyssal Monsters", which can no longer be added to Abyss Jewels (since 3.29.0))"}},
            {"stash-legacy-abyss-jewel-and-ring.json",
             "Skull Gyre Iron Ring",
             {R"(Retired modifier: has "Trigger Level 12 Warlord's Mark when you Hit a Rare or Unique Enemy and have no Mark", which can no longer be added to Rings (since 3.17.0))"}},
            // Bought in Standard on December 25, 2026, one for each kind the stash
            // had no item of, and for what no rule finds yet.
            {"stash-legacy-bought-items.json",
             "Soul Catcher Quartz Flask",
             {R"(Harvest flask enchantment: has the Harvest enchantment "100% increased Duration. -1% to this value when used")"}},
            // Only a recombinator of the Sentinel league added the line (#845).
            {"stash-legacy-bought-items.json",
             "Victory Glance Lich's Circlet",
             {R"(Retired modifier: has "Your Cold Damage can Ignite", which can no longer be added to Helmets (since 3.19.0))"}},
            {"stash-legacy-bought-items.json",
             "Anarchy Leaguestone",
             {R"(Discontinued: is of a type that can no longer be obtained since 3.0.0 (Anarchy Leaguestone))"}},
            {"stash-legacy-bought-items.json",
             "Carrion Collar Turquoise Amulet",
             {R"(Retired modifier: has "7% increased Quantity of Items found", which can no longer be added to Amulets (since 3.25.0))"}},
            {"stash-legacy-bought-items.json",
             "Iron Heart Crusader Plate",
             {R"(Renamed: has the name it had before 3.17.0; the unique is now The Iron Fortress)"}},
            // Unidentified and unique: no unique is on this type today.
            {"stash-legacy-bought-items.json",
             "Carved Wand",
             {R"(Discontinued: is of a type that can no longer be obtained since 3.27.0 (Carved Wand))"}},
            {"stash-legacy-bought-items.json",
             "Eagle Trail Dragonscale Boots",
             {R"(Retired modifier: has "Movement Speed cannot be modified to below Base Value", which can no longer be added to Boots (since 3.25.0))"}},
            {"stash-legacy-bought-items.json",
             "Chayula's Grasping Mail of Haunting",
             {R"(Retired modifier: has "+13% to All Resistances", which can no longer be added to Body Armours (since 3.25.0))"}},
            {"stash-legacy-bought-items.json",
             "Eagle Wound Medium Cluster Jewel",
             {R"(Discontinued: is of a type that can no longer be obtained since 3.16.0 (Medium Cluster Jewel with "Added Small Passive Skills grant: 3% increased effect of Non-Curse Auras from your Skills"))"}},
            // Unidentified, of the relic frame: a unique of today's league is on this
            // type, so the type alone says nothing.
            {"stash-legacy-bought-items.json", "Superior Imbued Wand", {}},
            // Its fractured line is one the unique does not otherwise have.
            {"stash-legacy-bought-items.json",
             "Perepiteia Ezomyte Spiked Shield",
             {R"(Fractured unique: is unique, and fractured)"}},
            {"stash-legacy-bought-items.json",
             "Circle of Regret Topaz Ring",
             {R"(Fractured unique: is unique, and fractured)"}},
            // Three uniques bought for values they had before a change. Path of
            // Building computes all three, so what the dataset has of them is
            // from curated.json. The last also happens to hold an incubator.
            {"stash-legacy-bought-items.json",
             "Watcher's Eye Prismatic Jewel",
             {R"(Old variant: has "24% increased Mana Recovery Rate while affected by Clarity", a value the unique had before 3.12.0)"}},
            {"stash-legacy-bought-items.json",
             "Replica Dragonfang's Flight Onyx Amulet",
             {R"(Old variant: has "+12% to all Elemental Resistances", a value the unique had before 3.23.0, and 2 more such lines)"}},
            {"stash-legacy-bought-items.json",
             "Skin of the Lords Simple Robe",
             {R"(Incubated: is incubating "[Thread] Item")",
              R"(Old variant: has "+1 to Level of Socketed Gems", a value the unique had before 3.16.0)"}},
            {"stash-legacy-bought-items.json",
             "Blight Knot Ruby Ring",
             {R"(Old modifier value: has "Gain 3 Mana per Enemy Killed", a value no modifier gives it today)"}},
            {"stash-legacy-bought-items.json",
             "Brood Glimmer Medium Cluster Jewel",
             {R"(Discontinued: is of a type that can no longer be obtained since 3.16.0 (Medium Cluster Jewel with "Added Small Passive Skills grant: 2% increased Effect of your Curses"))"}},
        };
        return items;
    }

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

    // The base items of the scenes' items, the mods that are those bases'
    // implicits and the items' Labyrinth enchantments
    // (tests/fixtures/repoe/README.md), and the dataset a release bundles.
    const GameData &gameData()
    {
        static const std::shared_ptr<const GameData> data = GameData::Build({
            .item_classes = readRepoe("item_classes.min.json"),
            .base_items = readRepoe("legacy_scenes_base_items.json"),
            .mods = readRepoe("legacy_scenes_mods.json"),
            .legacy_reference = readFile(LegacyReference::BundledPath()),
        });
        return *data;
    }

    // The items of a scene, each read once.
    const Items &itemsOf(const QString &scene)
    {
        static std::map<QString, Items> scenes;
        auto it = scenes.find(scene);
        if (it == scenes.end()) {
            it = scenes.emplace(scene, readSceneTab(scene, gameData()).items).first;
        }
        return it->second;
    }

    QStringList kindsOf(const Item &item)
    {
        QStringList kinds;
        for (const ItemLegacy &entry : item.legacy()) {
            kinds << LegacyKindName(entry.kind) + ": " + entry.reason;
        }
        return kinds;
    }

} // namespace

void LegacyScenesTest::anItemOfTheStashIsOfTheKindsTheRulesGive_data()
{
    QTest::addColumn<QString>("scene");
    QTest::addColumn<QString>("name");
    QTest::addColumn<QStringList>("kinds");

    for (const Judged &entry : judged()) {
        QTest::addRow("%s: %s", entry.scene, entry.item)
            << entry.scene << entry.item << entry.kinds;
    }
}

void LegacyScenesTest::anItemOfTheStashIsOfTheKindsTheRulesGive()
{
    QFETCH(QString, scene);
    QFETCH(QString, name);
    QFETCH(QStringList, kinds);

    QVERIFY(!gameData().legacy_reference().uniques().empty());

    std::vector<std::shared_ptr<Item>> named;
    for (const auto &item : itemsOf(scene)) {
        if (item->PrettyName() == name) {
            named.push_back(item);
        }
    }
    QCOMPARE(named.size(), size_t(1));
    QCOMPARE(kindsOf(*named.front()), kinds);
}

// A scene holds only the items the table names, so none of them goes
// unjudged.
void LegacyScenesTest::everyItemOfALegacySceneIsListed()
{
    std::map<QString, QStringList> listed;
    for (const Judged &entry : judged()) {
        listed[entry.scene] << entry.item;
    }
    QCOMPARE(listed.size(), size_t(53));
    for (auto &[scene, names] : listed) {
        QStringList held;
        for (const auto &item : itemsOf(scene)) {
            held << item->PrettyName();
        }
        held.sort();
        names.sort();
        QCOMPARE(held, names);
    }
}

ACQ_TEST_GUILESS_MAIN(LegacyScenesTest)
#include "tst_legacyscenes.moc"
