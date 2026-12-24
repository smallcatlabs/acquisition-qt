// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "filters/itemcategories.h"

#include <QHash>

const std::vector<ItemCategory> &ItemCategories()
{
    // The ids, their order and the names of the sets are those of the site's
    // category list; its "Flask" and "Map" are "Any Flask" and "Any Map" here,
    // beside the classes. The classes are joined to the ids as in
    // search/repoe/data/class-to-trade-category.csv of
    // smallcatlabs/acquisition, with the application's own Captured Beasts.
    //
    // A category that is part of a class (cluster jewels, awakened gems,
    // scarabs) is left out. The site keeps cluster jewels out of "jewel.base"
    // and awakened gems out of "gem.supportgem"; the class has them.
    static const QStringList one_hand_melee{"Claws",
                                            "Daggers",
                                            "Rune Daggers",
                                            "One Hand Axes",
                                            "One Hand Swords",
                                            "Thrusting One Hand Swords",
                                            "One Hand Maces",
                                            "Sceptres"};
    static const QStringList two_hand_melee{"Staves",
                                            "Warstaves",
                                            "Two Hand Axes",
                                            "Two Hand Maces",
                                            "Two Hand Swords"};
    static const std::vector<ItemCategory> categories{
        {"weapon",
         "Any Weapon",
         one_hand_melee + two_hand_melee + QStringList{"Bows", "Wands", "Fishing Rods"}},
        {"weapon.one", "One-Handed Weapon", one_hand_melee + QStringList{"Wands"}},
        {"weapon.onemelee", "One-Handed Melee Weapon", one_hand_melee},
        {"weapon.twomelee", "Two-Handed Melee Weapon", two_hand_melee},
        {"weapon.bow", "Bows"},
        {"weapon.claw", "Claws"},
        {"weapon.dagger", "Any Dagger", {"Daggers", "Rune Daggers"}},
        {"weapon.basedagger", "Daggers"},
        {"weapon.runedagger", "Rune Daggers"},
        {"weapon.oneaxe", "One Hand Axes"},
        {"weapon.onesword",
         "Any One-Handed Sword",
         {"One Hand Swords", "Thrusting One Hand Swords"}},
        {"weapon.basesword", "One Hand Swords"},
        {"weapon.rapier", "Thrusting One Hand Swords"},
        {"weapon.onemace", "Any One-Handed Mace", {"One Hand Maces", "Sceptres"}},
        {"weapon.basemace", "One Hand Maces"},
        {"weapon.sceptre", "Sceptres"},
        {"weapon.staff", "Any Staff", {"Staves", "Warstaves"}},
        {"weapon.basestaff", "Staves"},
        {"weapon.warstaff", "Warstaves"},
        {"weapon.twoaxe", "Two Hand Axes"},
        {"weapon.twomace", "Two Hand Maces"},
        {"weapon.twosword", "Two Hand Swords"},
        {"weapon.wand", "Wands"},
        {"weapon.rod", "Fishing Rods"},
        {"armour",
         "Any Armour",
         {"Body Armours", "Boots", "Gloves", "Helmets", "Shields", "Quivers"}},
        {"armour.chest", "Body Armours"},
        {"armour.boots", "Boots"},
        {"armour.gloves", "Gloves"},
        {"armour.helmet", "Helmets"},
        {"armour.shield", "Shields"},
        {"armour.quiver", "Quivers"},
        {"accessory", "Any Accessory", {"Amulets", "Belts", "Rings", "Trinkets"}},
        {"accessory.amulet", "Amulets"},
        {"accessory.belt", "Belts"},
        {"accessory.ring", "Rings"},
        {"accessory.trinket", "Trinkets"},
        {"gem", "Any Gem", {"Skill Gems", "Support Gems"}},
        {"gem.activegem", "Skill Gems"},
        {"gem.supportgem", "Support Gems"},
        {"jewel", "Any Jewel", {"Jewels", "Abyss Jewels"}},
        {"jewel.base", "Jewels"},
        {"jewel.abyss", "Abyss Jewels"},
        {"flask", "Any Flask", {"Life Flasks", "Mana Flasks", "Hybrid Flasks", "Utility Flasks"}},
        {"map",
         "Any Map",
         {"Maps",
          "Map Fragments",
          "Labyrinth Map Items",
          "Misc Map Items",
          "Breachstones",
          "Instance Local Items",
          "Vault Keys"}},
        {"map.breachstone", "Breachstones"},
        {"leaguestone", "Leaguestones"},
        {"memoryline", "Memories"},
        {"card", "Divination Cards"},
        {"monster.beast", "Captured Beasts"},
        {"heistequipment",
         "Any Heist Equipment",
         {"Heist Gear", "Heist Tools", "Heist Cloaks", "Heist Brooches"}},
        {"heistequipment.heistweapon", "Heist Gear"},
        {"heistequipment.heisttool", "Heist Tools"},
        {"heistequipment.heistutility", "Heist Cloaks"},
        {"heistequipment.heistreward", "Heist Brooches"},
        {"heistmission", "Any Heist Mission", {"Contracts", "Blueprints"}},
        {"heistmission.contract", "Contracts"},
        {"heistmission.blueprint", "Blueprints"},
        {"logbook", "Expedition Logbooks"},
        {"sanctum.research", "Sanctum Research"},
        {"sanctum.relic", "Sanctum Relic", {"Relics", "Sanctified Relics"}},
        {"tincture", "Tinctures"},
        {"corpse", "Corpses"},
        {"idol", "Idols"},
        {"wombgift", "Wombgifts"},
        {"enshrouded", "Enshrouded Items"},
        {"chart", "Chart"},
        {"viscera", "Viscera"},
        {"currency",
         "Any Currency",
         {"Currency",
          "Stackable Currency",
          "Gold",
          "Pieces",
          "Delve Socketable Currency",
          "Delve Stackable Socketable Currency",
          "Incubators",
          "Heist Targets"}},
        {"currency.piece", "Pieces"},
        {"currency.resonator",
         "Resonator",
         {"Delve Socketable Currency", "Delve Stackable Socketable Currency"}},
        {"currency.incubator", "Incubators"},
        {"currency.heistobjective", "Heist Targets"},
    };
    return categories;
}

const QSet<QString> *ClassesOfSet(const QString &name)
{
    static const QHash<QString, QSet<QString>> sets = [] {
        QHash<QString, QSet<QString>> by_name;
        for (const ItemCategory &category : ItemCategories()) {
            for (const QString &item_class : category.classes) {
                by_name[category.name.toLower()].insert(item_class.toLower());
            }
        }
        return by_name;
    }();
    const auto found = sets.constFind(name);
    return found == sets.cend() ? nullptr : &*found;
}
