// SPDX-License-Identifier: GPL-3.0-or-later

#include "cruciblerecords.h"

// #666: two items the maintainer copied in the game, each as the stash API
// sent it. A normal Spiny Maul with one node of its crucible tree allocated,
// and a unique wand with two.

const char *const kCrucibleMaul = R"json({
    "verified": false, "w": 2, "h": 4,
    "icon": "https://web.poecdn.com/gen/image/WzI1LDE0LHsiZiI6IjJESXRlbXMvV2VhcG9ucy9Ud29IYW5kV2VhcG9ucy9Ud29IYW5kTWFjZXMvVHdvSGFuZE1hY2U1IiwidyI6MiwiaCI6NCwic2NhbGUiOjF9XQ/88d16a9600/TwoHandMace5.png",
    "league": "Standard",
    "id": "5fe296b97ff501bb7b4fe42f9a73ebd954e7a31b6e2b94753f8b0d51985192b7",
    "sockets": [
        {"group": 0, "attr": "S", "sColour": "R"}, {"group": 0, "attr": "S", "sColour": "R"},
        {"group": 0, "attr": "S", "sColour": "R"}, {"group": 1, "attr": "S", "sColour": "R"},
        {"group": 1, "attr": "S", "sColour": "R"}, {"group": 2, "attr": "S", "sColour": "R"}
    ],
    "name": "", "typeLine": "Spiny Maul", "baseType": "Spiny Maul", "rarity": "Normal",
    "ilvl": 83, "identified": true,
    "properties": [
        {"name": "Two Handed Mace", "values": [], "displayMode": 0},
        {"name": "Physical Damage", "values": [["55-103", 0]], "displayMode": 0, "type": 9},
        {"name": "Elemental Damage", "values": [["1-29", 6]], "displayMode": 0, "type": 10},
        {"name": "Critical Strike Chance", "values": [["5.00%", 0]], "displayMode": 0, "type": 12},
        {"name": "Attacks per Second", "values": [["1.25", 0]], "displayMode": 0, "type": 13},
        {"name": "Weapon Range: {0} metres", "values": [["1.3", 0]], "displayMode": 3, "type": 14}
    ],
    "requirements": [
        {"name": "Level", "values": [["48", 0]], "displayMode": 0, "type": 62},
        {"name": "Str", "values": [["155", 0]], "displayMode": 1, "type": 63}
    ],
    "implicitMods": [{"description": "30% increased Stun Duration on Enemies"}],
    "crucibleMods": ["Adds 1 to 29 Lightning Damage"],
    "frameType": 0, "frameTypeId": "Normal",
    "x": 2, "y": 0, "inventoryId": "Stash1", "socketedItems": [],
    "crucible": {
        "layout": "https://web.poecdn.com/gen/image/WzI5LDE0LHsiYiI6MzU1MSwiYSI6MSwibCI6MzE2NjgsInIiOjEzNzg2fV0/687c391d46/WeaponTree.png",
        "nodes": {
            "0": {"orbit": 0, "orbitIndex": 0, "icon": "Art/2DArt/SkillIcons/passives/sparkingattacks.png", "allocated": true, "stats": ["Adds 1 to 29 Lightning Damage"], "in": [], "out": ["1", "2"], "skill": 50331, "tier": 2},
            "1": {"orbit": 1, "orbitIndex": 0, "icon": "Art/2DArt/SkillIcons/passives/newnewattackspeed.png", "stats": ["9% increased Attack Speed"], "in": ["0"], "out": ["3", "4"], "skill": 58373, "tier": 2},
            "2": {"orbit": 1, "orbitIndex": 1, "icon": "Art/2DArt/SkillIcons/passives/TrueStriker.png", "stats": ["15% reduced Attack Speed", "+1.2% to Critical Strike Chance"], "in": ["0"], "out": ["4"], "skill": 62113, "tier": 2},
            "3": {"orbit": 2, "orbitIndex": 0, "icon": "Art/2DArt/SkillIcons/passives/Blood2.png", "stats": ["50% increased Bleeding Duration", "40% increased Bleed Duration on you"], "in": ["1"], "out": ["6", "7"], "skill": 51336, "tier": 2},
            "4": {"orbit": 2, "orbitIndex": 1, "icon": "Art/2DArt/SkillIcons/passives/StunMastery.png", "stats": ["15% reduced Enemy Stun Threshold with this Weapon", "20% chance to gain an Endurance Charge when you Stun an Enemy with a Melee Hit"], "in": ["1", "2"], "out": ["7", "8"], "skill": 26708, "tier": 1},
            "6": {"orbit": 3, "orbitIndex": 0, "icon": "Art/2DArt/SkillIcons/passives/plusintelligence.png", "stats": ["+120 to Intelligence", "Gain no inherent bonuses from Intelligence"], "in": ["3"], "out": ["10", "11"], "skill": 48986, "tier": 2},
            "7": {"orbit": 3, "orbitIndex": 1, "icon": "Art/2DArt/SkillIcons/passives/plusintelligencedexterity.png", "stats": ["10% increased Dexterity", "10% increased Intelligence"], "in": ["3", "4"], "out": [], "skill": 40721, "tier": 2},
            "8": {"orbit": 3, "orbitIndex": 2, "icon": "Art/2DArt/SkillIcons/CruciblePassives/CrucibleSupportGemGreen.png", "stats": [], "in": ["4"], "out": [], "skill": 36845, "tier": 1},
            "10": {"orbit": 4, "orbitIndex": 0, "icon": "Art/2DArt/SkillIcons/CruciblePassives/CruciblePassiveIcon3Active.png", "isNotable": true, "stats": ["Knockback direction is reversed with Cyclone and Holy Sweep", "Knock Enemies Back on hit with Cyclone and Holy Sweep"], "in": ["6"], "out": [], "skill": 21178, "tier": 1},
            "11": {"orbit": 4, "orbitIndex": 1, "icon": "Art/2DArt/SkillIcons/CruciblePassives/CruciblePassiveIcon5Active.png", "isNotable": true, "stats": ["Enemies Frozen by Ice Crash or Glacial Hammer become Covered in Frost for 4 seconds as they Unfreeze"], "in": ["6"], "out": [], "skill": 1345, "tier": 1}
        }
    }
})json";

const char *const kCrucibleWand = R"json({
    "verified": false, "w": 1, "h": 3,
    "icon": "https://web.poecdn.com/gen/image/WzI1LDE0LHsiZiI6IjJESXRlbXMvV2VhcG9ucy9PbmVIYW5kV2VhcG9ucy9XYW5kcy9NYWxlZGljdCIsInciOjEsImgiOjMsInNjYWxlIjoxfV0/2ddc131782/Maledict.png",
    "league": "Standard",
    "id": "f1c971617bf246edd16cf26301136d7170532827615cd800ea88ac8667b062e6",
    "sockets": [{"group": 0, "attr": "I", "sColour": "B"}, {"group": 0, "attr": "I", "sColour": "B"}],
    "name": "Obliteration", "typeLine": "Imbued Wand", "baseType": "Imbued Wand", "rarity": "Unique",
    "ilvl": 84, "identified": true,
    "properties": [
        {"name": "Wand", "values": [], "displayMode": 0},
        {"name": "Physical Damage", "values": [["27-50", 0]], "displayMode": 0, "type": 9},
        {"name": "Critical Strike Chance", "values": [["8.00%", 0]], "displayMode": 0, "type": 12},
        {"name": "Attacks per Second", "values": [["1.60", 0]], "displayMode": 0, "type": 13}
    ],
    "requirements": [
        {"name": "Level", "values": [["59", 0]], "displayMode": 0, "type": 62},
        {"name": "Int", "values": [["188", 0]], "displayMode": 1, "type": 65}
    ],
    "implicitMods": [{"description": "33% increased Spell Damage"}],
    "explicitMods": [
        {"description": "Gain 40% of Physical Damage as Extra Chaos Damage"},
        {"description": "Enemies you Kill have a 20% chance to Explode, dealing a quarter of their maximum Life as Chaos Damage"}
    ],
    "crucibleMods": [
        "13% increased Spell Damage",
        "+50% to Critical Strike Multiplier for Spell Damage",
        "10% increased maximum Mana",
        "-2% to Spell Critical Strike Chance"
    ],
    "flavourText": [
        "We forge order from the world around us\r",
        "Wielding anarchy and destruction as our tools of genesis."
    ],
    "frameType": 3, "frameTypeId": "Unique",
    "x": 11, "y": 0, "inventoryId": "Stash1", "socketedItems": [],
    "crucible": {
        "layout": "https://web.poecdn.com/gen/image/WzI5LDE0LHsiYiI6NDMxOSwiYSI6NSwibCI6MzE2NjgsInIiOjE1ODM0fV0/43223c654a/WeaponTree.png",
        "nodes": {
            "0": {"orbit": 0, "orbitIndex": 0, "icon": "Art/2DArt/SkillIcons/passives/SavantPath.png", "allocated": true, "stats": ["13% increased Spell Damage", "10% increased maximum Mana"], "in": [], "out": ["1", "2"], "skill": 39067, "tier": 3},
            "1": {"orbit": 1, "orbitIndex": 0, "icon": "Art/2DArt/SkillIcons/passives/strongarm.png", "stats": ["+12% to Quality"], "in": ["0"], "out": ["3", "4"], "skill": 36830, "tier": 2},
            "2": {"orbit": 1, "orbitIndex": 1, "icon": "Art/2DArt/SkillIcons/passives/doomcast.png", "allocated": true, "stats": ["+50% to Critical Strike Multiplier for Spell Damage", "-2% to Spell Critical Strike Chance"], "in": ["0"], "out": ["4"], "skill": 34073, "tier": 2},
            "3": {"orbit": 2, "orbitIndex": 0, "icon": "Art/2DArt/SkillIcons/passives/BarragingProjectilesNotable.png", "stats": ["25% increased Projectile Speed", "15% reduced Projectile Damage"], "in": ["1"], "out": ["6", "7"], "skill": 56727, "tier": 1},
            "4": {"orbit": 2, "orbitIndex": 1, "icon": "Art/2DArt/SkillIcons/passives/EvasionAndPhasingNotable.png", "stats": ["10% chance to gain Phasing for 4 seconds on Kill", "Buffs on you expire 10% faster"], "in": ["1", "2"], "out": ["7"], "skill": 38951, "tier": 1},
            "6": {"orbit": 3, "orbitIndex": 0, "icon": "Art/2DArt/SkillIcons/passives/AttackDamangeAndEvasionNotableIcon.png", "stats": ["20% increased Effect of [Onslaught] on you", "Buffs on you expire 10% faster"], "in": ["3"], "out": [], "skill": 48120, "tier": 1},
            "7": {"orbit": 3, "orbitIndex": 1, "icon": "Art/2DArt/SkillIcons/passives/FlaskNotableFlasksLastLonger.png", "stats": ["Flasks applied to you have 10% reduced Effect", "40% chance to gain a Flask Charge when you deal a Critical Strike"], "in": ["3", "4"], "out": ["12"], "skill": 18557, "tier": 1},
            "12": {"orbit": 4, "orbitIndex": 2, "icon": "Art/2DArt/SkillIcons/CruciblePassives/CruciblePassiveIcon1Active.png", "isNotable": true, "stats": ["Enemies inflicted with Bane or Contagion are Chilled"], "in": ["7"], "out": [], "skill": 27307, "tier": 1}
        }
    }
})json";

// #666: three more items the maintainer copied in the game, each as the
// stash API sent it. The issue has the end of each copy beside the parts of
// the record it is written from.
//
// A unique staff whose tree has four nodes that give a support gem, the
// first of them allocated and no other node: such a node arrives with no
// stat lines, and its line is in `crucibleMods` alone.
const char *const kCrucibleStaff = R"json({
    "verified": false, "w": 2, "h": 4,
    "icon": "https://web.poecdn.com/gen/image/WzI1LDE0LHsiZiI6IjJESXRlbXMvV2VhcG9ucy9Ud29IYW5kV2VhcG9ucy9TdGF2ZXMvQ3J1Y2libGVTdGFmZiIsInciOjIsImgiOjQsInNjYWxlIjoxfV0/3eb87338bc/CrucibleStaff.png",
    "league": "Standard",
    "id": "2ab412f8c9d51d5c277089a4824e3720e2aa31c168e33d66b6d8fe42c65d578a",
    "sockets": [{"group": 0, "attr": "I", "sColour": "B"}],
    "name": "The Geomantic Gyre", "typeLine": "Highborn Staff", "baseType": "Highborn Staff", "rarity": "Unique",
    "ilvl": 57, "identified": true,
    "properties": [
        {"name": "Staff", "values": [], "displayMode": 0},
        {"name": "Physical Damage", "values": [["48-145", 0]], "displayMode": 0, "type": 9},
        {"name": "Critical Strike Chance", "values": [["8.25%", 0]], "displayMode": 0, "type": 12},
        {"name": "Attacks per Second", "values": [["1.15", 0]], "displayMode": 0, "type": 13},
        {"name": "Weapon Range: {0} metres", "values": [["1.3", 0]], "displayMode": 3, "type": 14}
    ],
    "requirements": [
        {"name": "Level", "values": [["52", 0]], "displayMode": 0, "type": 62},
        {"name": "Str", "values": [["89", 0]], "displayMode": 1, "type": 63},
        {"name": "Int", "values": [["89", 0]], "displayMode": 1, "type": 65}
    ],
    "implicitMods": [{"description": "+18% Chance to Block Attack Damage"}],
    "explicitMods": [
        {"description": "Has 1 Socket"},
        {"description": "174% increased Spell Damage"},
        {"description": "93% increased Spell Critical Strike Chance"},
        {"description": "+170 to maximum Mana"},
        {"description": "Gain 150 Life per Enemy Killed"},
        {"description": "Has a Crucible Passive Skill Tree with only Support Passive Skills\nCrucible Passive Skill Tree is removed if this Modifier is removed"}
    ],
    "crucibleMods": ["Socketed Gems are Supported by Level 30 [SupportUnleash::30|Unleash Support]"],
    "flavourText": [
        "For their mortal allies, the last Titans forged a mighty staff,\r",
        "one that could safely hold the first unearthed virtue gem."
    ],
    "frameType": 3, "frameTypeId": "Unique",
    "x": 19, "y": 14, "inventoryId": "Stash1", "socketedItems": [],
    "crucible": {
        "layout": "https://web.poecdn.com/gen/image/WzI5LDE0LHsiYiI6MzAzLCJhIjoxLCJsIjozMTY2OCwiciI6MTU4MzR9XQ/0771a2a42f/WeaponTree.png",
        "nodes": {
            "0": {"orbit": 0, "orbitIndex": 0, "icon": "Art/2DArt/SkillIcons/CruciblePassives/CrucibleSupportGemBlue.png", "allocated": true, "stats": [], "in": [], "out": ["1", "2"], "skill": 12731, "tier": 1},
            "1": {"orbit": 1, "orbitIndex": 0, "icon": "Art/2DArt/SkillIcons/CruciblePassives/CrucibleSupportGemBlue.png", "stats": [], "in": ["0"], "out": ["3"], "skill": 1810, "tier": 1},
            "2": {"orbit": 1, "orbitIndex": 1, "icon": "Art/2DArt/SkillIcons/CruciblePassives/CrucibleSupportGemGreen.png", "stats": [], "in": ["0"], "out": ["5"], "skill": 63124, "tier": 1},
            "3": {"orbit": 2, "orbitIndex": 0, "icon": "Art/2DArt/SkillIcons/CruciblePassives/CrucibleSupportGemBlue.png", "stats": [], "in": ["1"], "out": [], "skill": 49734, "tier": 1},
            "5": {"orbit": 2, "orbitIndex": 2, "icon": "Art/2DArt/SkillIcons/passives/ChaosDamage2.png", "stats": ["20% chance to gain Unholy Might for 4 seconds on Kill", "Buffs on you expire 20% faster"], "in": ["2"], "out": ["8"], "skill": 53459, "tier": 1},
            "8": {"orbit": 3, "orbitIndex": 2, "icon": "Art/2DArt/SkillIcons/CruciblePassives/CrucibleSellPriceMagmaticOre.png", "isReward": true, "stats": ["Item sells for an additional Magmatic Ore"], "in": ["5"], "out": [], "skill": 47181, "tier": 1}
        }
    }
})json";

// A rare bow with four nodes allocated, the last of them a node that gives a
// support gem. `crucibleMods` has that node's line first, and the lines of
// the three others in another order than the nodes'.
const char *const kCrucibleBow = R"json({
    "verified": false, "w": 2, "h": 3,
    "icon": "https://web.poecdn.com/gen/image/WzI1LDE0LHsiZiI6IjJESXRlbXMvV2VhcG9ucy9Ud29IYW5kV2VhcG9ucy9Cb3dzL0JvdzIiLCJ3IjoyLCJoIjozLCJzY2FsZSI6MX1d/0fcc51afcd/Bow2.png",
    "league": "Standard",
    "id": "3328ce336a2f2ca71d47b18e3a275e25856c2465c556331e0572fcbf02a9c5b4",
    "sockets": [{"group": 0, "attr": "D", "sColour": "G"}, {"group": 0, "attr": "D", "sColour": "G"}],
    "name": "Hypnotic Siege", "typeLine": "Thicket Bow", "baseType": "Thicket Bow", "rarity": "Rare",
    "ilvl": 56, "identified": true,
    "properties": [
        {"name": "Bow", "values": [], "displayMode": 0},
        {"name": "Quality", "values": [["+12%", 1]], "displayMode": 0, "type": 6},
        {"name": "Physical Damage", "values": [["76-220", 1]], "displayMode": 0, "type": 9},
        {"name": "Critical Strike Chance", "values": [["5.00%", 0]], "displayMode": 0, "type": 12},
        {"name": "Attacks per Second", "values": [["1.50", 0]], "displayMode": 0, "type": 13}
    ],
    "requirements": [
        {"name": "Level", "values": [["56", 0]], "displayMode": 0, "type": 62},
        {"name": "Dex", "values": [["125", 1]], "displayMode": 1, "type": 64}
    ],
    "explicitMods": [
        {"description": "75% increased Physical Damage"},
        {"description": "+8% to Fire Resistance"},
        {"description": "Grants 5 Life per Enemy Hit"},
        {"description": "53% increased Elemental Damage with Attack Skills"}
    ],
    "crucibleMods": [
        "Socketed Gems are Supported by Level 10 [SupportIronGrip::10|Iron Grip Support]",
        "30% reduced Attribute Requirements",
        "Adds 7 to 16 Physical Damage",
        "+12% to Quality"
    ],
    "frameType": 2, "frameTypeId": "Rare",
    "x": 2, "y": 17, "inventoryId": "Stash1", "socketedItems": [],
    "crucible": {
        "layout": "https://web.poecdn.com/gen/image/WzI5LDE0LHsiYiI6NDA3LCJhIjoyNzcsImwiOjMxNjUyLCJyIjoxNTgzNH1d/c01cce5c30/WeaponTree.png",
        "nodes": {
            "0": {"orbit": 0, "orbitIndex": 0, "icon": "Art/2DArt/SkillIcons/passives/ByTheBlade.png", "allocated": true, "stats": ["Adds 7 to 16 Physical Damage"], "in": [], "out": ["1", "2"], "skill": 37668, "tier": 3},
            "1": {"orbit": 1, "orbitIndex": 0, "icon": "Art/2DArt/SkillIcons/passives/TrueStriker.png", "stats": ["+0.6% to Critical Strike Chance"], "in": ["0"], "out": [], "skill": 49170, "tier": 2},
            "2": {"orbit": 1, "orbitIndex": 1, "icon": "Art/2DArt/SkillIcons/passives/strongarm.png", "allocated": true, "stats": ["+12% to Quality"], "in": ["0"], "out": ["4"], "skill": 36830, "tier": 2},
            "4": {"orbit": 2, "orbitIndex": 1, "icon": "Art/2DArt/SkillIcons/passives/Ascendants/SkillPoint.png", "allocated": true, "stats": ["30% reduced Attribute Requirements"], "in": ["2"], "out": ["7", "8"], "skill": 13152, "tier": 2},
            "7": {"orbit": 3, "orbitIndex": 1, "icon": "Art/2DArt/SkillIcons/passives/blastradius.png", "stats": ["32% increased Area of Effect if Intelligence is below 100"], "in": ["4"], "out": [], "skill": 54589, "tier": 2},
            "8": {"orbit": 3, "orbitIndex": 2, "icon": "Art/2DArt/SkillIcons/CruciblePassives/CrucibleSupportGemRed.png", "allocated": true, "stats": [], "in": ["4"], "out": [], "skill": 24540, "tier": 1}
        }
    }
})json";

// A rare axe with the Redeemer's influence and three nodes allocated. The
// five gems in its sockets are left out of the record.
const char *const kCrucibleAxe = R"json({
    "verified": false, "w": 2, "h": 4,
    "icon": "https://web.poecdn.com/gen/image/WzI1LDE0LHsiZiI6IjJESXRlbXMvV2VhcG9ucy9Ud29IYW5kV2VhcG9ucy9Ud29IYW5kQXhlcy9Ud29IYW5kQXhlNiIsInciOjIsImgiOjQsInNjYWxlIjoxfV0/e2c34a0fb2/TwoHandAxe6.png",
    "league": "Standard",
    "id": "2de2aec31ff348667b808b14fbf74fbb65ceb73556dcda68e94d77647a8f94d0",
    "influences": {"redeemer": true},
    "sockets": [
        {"group": 0, "attr": "D", "sColour": "G"}, {"group": 0, "attr": "S", "sColour": "R"},
        {"group": 0, "attr": "S", "sColour": "R"}, {"group": 0, "attr": "S", "sColour": "R"},
        {"group": 1, "attr": "S", "sColour": "R"}, {"group": 2, "attr": "S", "sColour": "R"}
    ],
    "name": "Damnation Etcher", "typeLine": "Despot Axe", "baseType": "Despot Axe", "rarity": "Rare",
    "ilvl": 85, "identified": true,
    "properties": [
        {"name": "Two Handed Axe", "values": [], "displayMode": 0},
        {"name": "Quality", "values": [["+20%", 1]], "displayMode": 0, "type": 6},
        {"name": "Physical Damage", "values": [["278-439", 1]], "displayMode": 0, "type": 9},
        {"name": "Elemental Damage", "values": [["64-145", 4], ["3-58", 6]], "displayMode": 0, "type": 10},
        {"name": "Critical Strike Chance", "values": [["5.80%", 1]], "displayMode": 0, "type": 12},
        {"name": "Attacks per Second", "values": [["1.67", 1]], "displayMode": 0, "type": 13},
        {"name": "Weapon Range: {0} metres", "values": [["1.5", 1]], "displayMode": 3, "type": 14}
    ],
    "requirements": [
        {"name": "Level", "values": [["67", 0]], "displayMode": 0, "type": 62, "suffix": "(gem)"},
        {"name": "Str", "values": [["148", 0]], "displayMode": 1, "type": 63, "suffix": "(gem)"},
        {"name": "Dex", "values": [["113", 0]], "displayMode": 1, "type": 64, "suffix": "(gem)"},
        {"name": "Int", "values": [["34", 0]], "displayMode": 1, "type": 65, "suffix": "(gem)"}
    ],
    "explicitMods": [
        {"description": "Adds 26 to 61 Physical Damage"},
        {"description": "Adds 64 to 145 Fire Damage"},
        {"description": "19% increased Attack Speed"},
        {"description": "Gain 4 Mana per Enemy Killed"},
        {"description": "21% chance to [Blind] Enemies on Hit with Attacks"},
        {"description": "100% increased Physical Damage", "flags": {"crafted": true}},
        {"description": "20% chance to Impale Enemies on Hit with Attacks", "flags": {"crafted": true}}
    ],
    "crucibleMods": [
        "Adds 3 to 58 Lightning Damage",
        "+0.8% to Critical Strike Chance",
        "+0.2 metres to Weapon Range"
    ],
    "frameType": 2, "frameTypeId": "Rare",
    "x": 3, "y": 2, "inventoryId": "Stash1", "socketedItems": [],
    "crucible": {
        "layout": "https://web.poecdn.com/gen/image/WzI5LDE0LHsiYiI6MjQ5NSwiYSI6MTEsImwiOjMxNDEyLCJyIjoxNTcwNn1d/b987296b74/WeaponTree.png",
        "nodes": {
            "0": {"orbit": 0, "orbitIndex": 0, "icon": "Art/2DArt/SkillIcons/passives/sparkingattacks.png", "allocated": true, "stats": ["Adds 3 to 58 Lightning Damage"], "in": [], "out": ["1", "2"], "skill": 24278, "tier": 3},
            "1": {"orbit": 1, "orbitIndex": 0, "icon": "Art/2DArt/SkillIcons/passives/TrueStriker.png", "allocated": true, "stats": ["+0.8% to Critical Strike Chance"], "in": ["0"], "out": ["3", "4"], "skill": 35417, "tier": 3},
            "2": {"orbit": 1, "orbitIndex": 1, "icon": "Art/2DArt/SkillIcons/passives/newnewattackspeed.png", "stats": ["30% increased Attack Speed", "20% less Global Damage"], "in": ["0"], "out": ["4", "5"], "skill": 32823, "tier": 1},
            "3": {"orbit": 2, "orbitIndex": 0, "icon": "Art/2DArt/SkillIcons/passives/MeleeRange2.png", "allocated": true, "stats": ["+0.2 metres to Weapon Range"], "in": ["1"], "out": ["7"], "skill": 62540, "tier": 1},
            "4": {"orbit": 2, "orbitIndex": 1, "icon": "Art/2DArt/SkillIcons/passives/Poison.png", "stats": ["18% increased Poison Duration", "30% increased Poison Duration on you"], "in": ["1", "2"], "out": [], "skill": 22538, "tier": 1},
            "5": {"orbit": 2, "orbitIndex": 2, "icon": "Art/2DArt/SkillIcons/passives/Survivalist.png", "stats": ["10% increased Explicit Speed Modifier magnitudes"], "in": ["2"], "out": ["8"], "skill": 46633, "tier": 1},
            "7": {"orbit": 3, "orbitIndex": 1, "icon": "Art/2DArt/SkillIcons/passives/plusintelligencedexterity.png", "stats": ["10% increased Dexterity", "10% increased Intelligence"], "in": ["3"], "out": ["11"], "skill": 40721, "tier": 2},
            "8": {"orbit": 3, "orbitIndex": 2, "icon": "Art/2DArt/SkillIcons/passives/plusstrengthintelligence.png", "stats": ["10% increased Strength", "10% increased Intelligence"], "in": ["5"], "out": [], "skill": 24748, "tier": 2},
            "11": {"orbit": 4, "orbitIndex": 1, "icon": "Art/2DArt/SkillIcons/CruciblePassives/CruciblePassiveIcon3Active.png", "isNotable": true, "stats": ["Knockback direction is reversed with Cyclone and Holy Sweep", "Knock Enemies Back on hit with Cyclone and Holy Sweep"], "in": ["7"], "out": [], "skill": 21178, "tier": 1}
        }
    }
})json";
