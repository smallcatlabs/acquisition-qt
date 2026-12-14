// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

// Pins for the poe:: wire types against GGG's API reference: fields GGG adds
// are read, and the meaning Acquisition gives them where an Item is built.
//
// Fixtures follow the shapes in GGG's reference (developer/docs/reference,
// 3.30.0). Where Acquisition deliberately models a field differently from the
// documented value type, the fixture uses the modeled shape and says so.

#include <QStringList>
#include <QTest>

#include <algorithm>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "item.h"
#include "itemlocation.h"
#include "itemsfromwire.h"
#include "logcapture.h"
#include "poe/types/character.h"
#include "poe/types/item.h"
#include "poe/types/itemmod.h"
#include "poe/types/itemproperty.h"
#include "poe/types/ladderentry.h"
#include "poe/types/league.h"
#include "poe/types/leagueaccount.h"
#include "poe/types/passivenode.h"
#include "poe/types/stashtab.h"
#include "testfixtures.h"
#include "testsuite.h"
#include "util/json_glaze.h"
#include "util/json_readers.h"
#include "util/json_writers.h"

class WireTypesTest : public QObject
{
    Q_OBJECT

private slots:
    // 3.30.0
    void itemModRareOnlyFlagIsRead();
    void rareOnlyAloneDoesNotMoveAnExplicitMod();
    void rareOnlyDoesNotOverrideCrafted();
    void doubleCorruptedCountsAsCorrupted();
    void characterWickermanIsRead();
    void guardianAndWickermanItemsAreWalked_data();
    void guardianAndWickermanItemsAreWalked();
    void passiveNodeVariantFieldsAreRead();
    void passiveNodeConnectionsAreRead();
    void characterWithNumericConnectionTargetIsRead();
    void leagueAccountVariantsAreRead();
    void unreadFieldsDoNotRefuseATab_data();
    void unreadFieldsDoNotRefuseATab();
    void unreadFieldsDoNotRefuseACharacter_data();
    void unreadFieldsDoNotRefuseACharacter();

    // Earlier reference changes the headers had not caught up with.
    void characterSpecialisationsAreRead();
    void itemPropertyIconIsRead();
    void leagueGoalIsRead();
    void leagueAccountMercenaryIndexIsRead();
    void ladderEntryProgressIsRead();
    void rawJsonIsWrittenAsItWasRead();

    // What the walk over a reply's items says in the log.
    void anItemWithoutAnIdIsNamedInTheLog_data();
    void anItemWithoutAnIdIsNamedInTheLog();
};

namespace {

    // The production readers' options (util/json_readers.cpp): unknown keys
    // are tolerated, so a field Acquisition does not model is skipped rather
    // than failing the parse. Used for types that have no production reader.
    template<typename T>
    std::optional<T> readTolerant(std::string_view json)
    {
        static constexpr glz::opts opts{.error_on_unknown_keys = false};
        T value{};
        const auto err = glz::read<opts>(value, json);
        if (err) {
            qWarning("readTolerant: %s", glz::format_error(err, json).c_str());
            return std::nullopt;
        }
        return value;
    }

    // A minimal PoE1 item; extraJson is spliced in after the last member and
    // must start with a comma.
    std::optional<poe::Item> readItem(const QString &extraJson)
    {
        const QByteArray json = QString(R"json({
            "verified": false,
            "w": 1,
            "h": 1,
            "icon": "https://web.poecdn.com/image/test.png",
            "id": "0000000000000000000000000000000000000000000000000000000000000001",
            "name": "Doom Bite",
            "typeLine": "Imperial Claw",
            "baseType": "Imperial Claw",
            "rarity": "Rare",
            "identified": true,
            "ilvl": 84,
            "frameType": 2,
            "frameTypeId": "Rare",
            "x": 0,
            "y": 0%1
        })json")
                                    .arg(extraJson)
                                    .toUtf8();
        return readTolerant<poe::Item>(std::string_view(json.constData(), size_t(json.size())));
    }

    std::optional<Item> buildItem(const QString &extraJson)
    {
        const auto item = readItem(extraJson);
        if (!item) {
            return std::nullopt;
        }
        return Item(emptyGameData(), *item, makeTestStashLocation());
    }

    const std::vector<QString> &textMods(const Item &item, const QString &section)
    {
        return item.text_mods().at(section);
    }

    // The "id" member of an item, or nothing when `id` is empty: the
    // reference has it optional (`?string`).
    QString idMember(const QString &id)
    {
        return id.isEmpty() ? QString() : QString(R"("id": "%1",)").arg(id);
    }

    // A skill gem as the game sends one. `placed` is the members that say
    // where it is: a cell of a tab, or the socket of the item holding it.
    QString gemJson(const QString &id, const QString &placed)
    {
        return QString(R"json({
            "verified": false,
            "w": 1,
            "h": 1,
            "icon": "https://web.poecdn.com/gen/image/gem.png",
            "support": false,
            "league": "Standard",
            %1
            "name": "",
            "typeLine": "Desecrate",
            "baseType": "Desecrate",
            "ilvl": 0,
            "identified": true,
            "properties": [
                {"name": "Spell, AoE, Duration, Chaos", "values": [], "displayMode": 0},
                {"name": "Level", "values": [["20 (Max)", 0]], "displayMode": 0, "type": 5},
                {"name": "Quality", "values": [["+20%", 1]], "displayMode": 0, "type": 6}
            ],
            "requirements": [
                {"name": "Level", "values": [["70", 0]], "displayMode": 0, "type": 62},
                {"name": "Dex", "values": [["111", 0]], "displayMode": 1, "type": 64},
                {"name": "Int", "values": [["75", 0]], "displayMode": 1, "type": 65}
            ],
            "frameType": 4,
            "frameTypeId": "Gem",
            %2
        })json")
            .arg(idMember(id), placed);
    }

    // A rare wand holding `gem` in its one socket.
    QString wandJson(const QString &id, const QString &placed, const QString &gem)
    {
        return QString(R"json({
            "verified": false,
            "w": 1,
            "h": 3,
            "icon": "https://web.poecdn.com/gen/image/wand.png",
            "league": "Standard",
            %1
            "sockets": [{"group": 0, "attr": "I", "sColour": "B"}],
            "name": "Gale Song",
            "typeLine": "Imbued Wand",
            "baseType": "Imbued Wand",
            "rarity": "Rare",
            "ilvl": 84,
            "identified": true,
            "properties": [
                {"name": "Wand", "values": [], "displayMode": 0},
                {"name": "Physical Damage", "values": [["29-53", 0]], "displayMode": 0, "type": 9},
                {"name": "Critical Strike Chance", "values": [["7.00%", 0]], "displayMode": 0, "type": 12},
                {"name": "Attacks per Second", "values": [["1.50", 0]], "displayMode": 0, "type": 13}
            ],
            "requirements": [
                {"name": "Level", "values": [["70", 0]], "displayMode": 0, "type": 62},
                {"name": "Dex", "values": [["111", 0]], "displayMode": 1, "type": 64, "suffix": "(gem)"},
                {"name": "Int", "values": [["188", 0]], "displayMode": 1, "type": 65}
            ],
            "frameType": 2,
            "frameTypeId": "Rare",
            %2,
            "socketedItems": [%3]
        })json")
            .arg(idMember(id), placed, gem);
    }

} // namespace

void WireTypesTest::itemModRareOnlyFlagIsRead()
{
    const auto mod = readTolerant<poe::ItemMod>(
        R"json({"description": "+52 to maximum Life", "flags": {"rareonly": true}})json");
    QVERIFY(mod);
    QVERIFY(mod->flags);
    QCOMPARE(mod->flags->rareonly, std::optional<bool>(true));

    // Not a routing flag (see Flags::any()). Item::LoadModifiers would still
    // put a rareonly-only mod in explicitMods if any() counted it, via its
    // "no recognized flag" fallback, so the routing pins below cannot catch
    // that on their own.
    QVERIFY(!mod->flags->any());
}

void WireTypesTest::rareOnlyAloneDoesNotMoveAnExplicitMod()
{
    // rareonly says which items a mod can roll on, not what kind of mod it
    // is, so it must not route the mod out of explicitMods (Tom's ruling,
    // 2026-11-12).
    const auto item = buildItem(
        R"json(, "explicitMods": [{"description": "+52 to maximum Life", "flags": {"rareonly": true}}])json");
    QVERIFY(item);
    QCOMPARE(textMods(*item, "explicitMods"), std::vector<QString>{"+52 to maximum Life"});
    QVERIFY(textMods(*item, "craftedMods").empty());
    QVERIFY(!item->crafted());
}

void WireTypesTest::rareOnlyDoesNotOverrideCrafted()
{
    const auto item = buildItem(
        R"json(, "explicitMods": [{"description": "+25% to Fire Resistance", "flags": {"crafted": true, "rareonly": true}}])json");
    QVERIFY(item);
    QCOMPARE(textMods(*item, "craftedMods"), std::vector<QString>{"+25% to Fire Resistance"});
    QVERIFY(textMods(*item, "explicitMods").empty());
    QVERIFY(item->crafted());
}

void WireTypesTest::doubleCorruptedCountsAsCorrupted()
{
    // Tom's ruling, 2026-11-12: a double-corrupted item is corrupted for
    // every purpose that reads Item::corrupted() (the Corrupted search
    // filter among them). The fixture deliberately omits "corrupted": the
    // reference does not say whether GGG sends both flags together, so
    // Acquisition must not depend on it.
    const auto item = buildItem(R"json(, "doubleCorrupted": true)json");
    QVERIFY(item);
    QVERIFY(item->corrupted());

    const auto plain = buildItem("");
    QVERIFY(plain);
    QVERIFY(!plain->corrupted());
}

void WireTypesTest::characterWickermanIsRead()
{
    const auto character = json::readCharacter(R"json({
        "id": "0000000000000000000000000000000000000000000000000000000000000002",
        "name": "TestWitch",
        "realm": "pc",
        "class": "Witch",
        "league": "Standard",
        "level": 90,
        "experience": 1000,
        "wickerman": [{
            "verified": false,
            "w": 1,
            "h": 1,
            "icon": "https://web.poecdn.com/image/test.png",
            "id": "0000000000000000000000000000000000000000000000000000000000000003",
            "name": "",
            "typeLine": "Test Item",
            "baseType": "Test Item",
            "identified": true,
            "ilvl": 1,
            "frameTypeId": "Normal",
            "inventoryId": "Wickerman"
        }]
    })json");
    QVERIFY(character);
    QVERIFY(character->wickerman);
    QCOMPARE(character->wickerman->size(), size_t(1));
    QCOMPARE(character->wickerman->front().typeLine, QString("Test Item"));
}

// #418, F63: real replies with a guardian (character-2) and a Wickerman
// (character-1). Their items are walked after the character's own, under the
// character's location, and cannot be listed; the character's own can.
void WireTypesTest::guardianAndWickermanItemsAreWalked_data()
{
    QTest::addColumn<QString>("file");
    QTest::addColumn<QString>("container");
    QTest::addColumn<int>("count");
    QTest::addColumn<QString>("typeLine");
    QTest::newRow("guardian") << "character-guardian.json" << "guardian" << 5 << "Festival Mask";
    QTest::newRow("wickerman") << "character-wickerman.json" << "wickerman" << 2
                               << "Flaming Furnace";
}

void WireTypesTest::guardianAndWickermanItemsAreWalked()
{
    QFETCH(QString, file);
    QFETCH(QString, container);
    QFETCH(int, count);
    QFETCH(QString, typeLine);
    const auto character = json::readCharacter(readScene(file));
    QVERIFY(character);

    poe::Character own = *character;
    own.guardian.reset();
    own.wickerman.reset();
    const ItemLocation base(*character);
    Items without;
    AppendWireItems(emptyGameData(), own, base, without);

    Items items;
    std::vector<QString> visited;
    AppendWireItems(emptyGameData(), *character, base, items, [&](const char *name, size_t) {
        visited.emplace_back(name);
    });
    QCOMPARE(visited.back(), container);
    QCOMPARE(items.size(), without.size() + size_t(count));

    bool named = false;
    for (size_t i = without.size(); i < items.size(); ++i) {
        const ItemLocation &location = items[i]->location();
        QVERIFY(location == base);
        QCOMPARE(location.fetch_id(), base.fetch_id());
        QVERIFY(!location.CanBeListed());
        named = named || (items[i]->typeLine() == typeLine);
    }
    QVERIFY(named);
    for (size_t i = 0; i < without.size(); ++i) {
        QVERIFY(items[i]->location().CanBeListed());
    }
}

void WireTypesTest::passiveNodeVariantFieldsAreRead()
{
    // "skill" is modeled as a string (see the note on PassiveNode::skill).
    const auto node = readTolerant<poe::PassiveNode>(R"json({
        "skill": "12345",
        "name": "Variant Notable",
        "isNotable": true,
        "isMultipleChoiceVariant": true,
        "variantEffects": [{
            "effect": 67890,
            "stats": ["10% increased Damage"],
            "reminderText": ["(Reminder)"]
        }],
        "out": [],
        "in": []
    })json");
    QVERIFY(node);
    QCOMPARE(node->isMultipleChoiceVariant, std::optional<bool>(true));
    QVERIFY(node->variantEffects);
    QCOMPARE(node->variantEffects->size(), size_t(1));
    const auto &effect = node->variantEffects->front();
    QCOMPARE(effect.effect, 67890u);
    QCOMPARE(effect.stats, std::vector<QString>{"10% increased Damage"});
    QVERIFY(effect.reminderText);
}

void WireTypesTest::passiveNodeConnectionsAreRead()
{
    // GGG documents connections[].to as "uint; skill hash". It is modeled as
    // a string, following PoE's other node identifiers and PassiveNode::skill
    // (Tom's ruling, 2026-11-12); this fixture sends a string, and the next
    // test sends the documented number. GUESS: no 3.30 reply has been seen
    // yet.
    const auto node = readTolerant<poe::PassiveNode>(R"json({
        "skill": "12345",
        "out": ["222"],
        "in": [],
        "connections": [
            {"to": "222", "orbit": 0},
            {"to": "333", "orbit": 2, "orbitX": 1.5, "orbitY": -2.25}
        ]
    })json");
    QVERIFY(node);
    QVERIFY(node->connections);
    QCOMPARE(node->connections->size(), size_t(2));
    const auto &straight = node->connections->at(0);
    QCOMPARE(straight.to, QString("222"));
    QCOMPARE(straight.orbit, 0u);
    QVERIFY(!straight.orbitX);
    QVERIFY(!straight.orbitY);
    const auto &curve = node->connections->at(1);
    QCOMPARE(curve.to, QString("333"));
    QCOMPARE(curve.orbit, 2u);
    QCOMPARE(curve.orbitX, std::optional<float>(1.5f));
    QCOMPARE(curve.orbitY, std::optional<float>(-2.25f));
}

void WireTypesTest::characterWithNumericConnectionTargetIsRead()
{
    // connections[].to in the shape GGG's reference documents ("uint; skill
    // hash"), on a cluster jewel's subgraph node in a character reply. Either
    // shape is read into the same string, so a reply in the documented shape
    // does not fail the whole character fetch.
    const auto payload = json::readCharacterPayload(R"json({"character": {
        "id": "0000000000000000000000000000000000000000000000000000000000000001",
        "name": "TestCharacter",
        "realm": "pc",
        "class": "Necromancer",
        "league": "Standard",
        "level": 90,
        "experience": 1000000,
        "passives": {
            "hashes": [1, 2],
            "hashes_ex": [],
            "mastery_effects": {},
            "skill_overrides": {},
            "jewel_data": {
                "13": {
                    "type": "JewelPassiveTreeExpansionLarge",
                    "subgraph": {
                        "groups": {
                            "expansion_0": {
                                "x": 1.5, "y": -2.25, "orbits": [3], "nodes": ["65536", "65537"]
                            }
                        },
                        "nodes": {
                            "65536": {
                                "skill": "65536",
                                "name": "Small Passive",
                                "group": "expansion_0",
                                "orbit": 3,
                                "orbitIndex": 0,
                                "out": ["65537"],
                                "in": [],
                                "connections": [{"to": 65537, "orbit": 3, "orbitX": 1.5, "orbitY": -2.25}]
                            },
                            "65537": {
                                "skill": "65537",
                                "name": "Small Passive",
                                "group": "expansion_0",
                                "orbit": 3,
                                "orbitIndex": 2,
                                "out": [],
                                "in": ["65536"],
                                "connections": [{"to": "65536", "orbit": 0}]
                            }
                        }
                    }
                }
            }
        }
    }})json");
    QVERIFY(payload);
    QVERIFY(payload->character.passives);
    const auto &jewel = payload->character.passives->jewel_data.at("13");
    QVERIFY(jewel.subgraph);
    const auto &numeric = jewel.subgraph->nodes.at("65536");
    QVERIFY(numeric.connections);
    QCOMPARE(numeric.connections->size(), size_t(1));
    QCOMPARE(numeric.connections->front().to, QString("65537"));
    QCOMPARE(numeric.connections->front().orbit, 3u);
    const auto &string = jewel.subgraph->nodes.at("65537");
    QVERIFY(string.connections);
    QCOMPARE(string.connections->front().to, QString("65536"));

    // Written back in the modeled shape, a string.
    const QByteArray written = json::writeCharacter(payload->character);
    QVERIFY(written.contains(R"("to":"65537")"));
    QVERIFY(!written.contains(R"("to":65537)"));
}

void WireTypesTest::leagueAccountVariantsAreRead()
{
    const auto account = readTolerant<poe::LeagueAccount>(R"json({
        "atlas_passive_trees": [{
            "name": "Tree 1",
            "hashes": [1, 2, 3],
            "variants": {"12345": 67890}
        }],
        "mercenaries": []
    })json");
    QVERIFY(account);
    QCOMPARE(account->atlas_passive_trees.size(), size_t(1));
    const auto &variants = account->atlas_passive_trees.front().variants;
    QCOMPARE(variants.size(), size_t(1));
    QCOMPARE(variants.at("12345"), 67890);
}

// #422: a field nothing reads is not modeled, and its key is skipped
// whatever its shape. The reference gives flavourTextNote and prophecyText as
// strings, and no reply in the corpus carries either, so the shape the game
// sends is not known. A real stash reply with such keys added to its first
// item is read with all its items: those two in either shape, and three
// others in shapes their types refused when they were modeled.
void WireTypesTest::unreadFieldsDoNotRefuseATab_data()
{
    QTest::addColumn<QByteArray>("field");
    QTest::newRow("flavourTextNote as a string") << QByteArray(R"("flavourTextNote": "note",)");
    QTest::newRow("flavourTextNote as an array") << QByteArray(R"("flavourTextNote": ["note"],)");
    QTest::newRow("prophecyText as a string") << QByteArray(R"("prophecyText": "text",)");
    QTest::newRow("prophecyText as an array") << QByteArray(R"("prophecyText": ["text"],)");
    QTest::newRow("three others in other shapes")
        << QByteArray(R"("notableProperties": "text", "extended": [], "foreseeing": "yes",)");
}

void WireTypesTest::unreadFieldsDoNotRefuseATab()
{
    QFETCH(QByteArray, field);
    const QByteArray stash = readScene("stash-two-items.json");
    const auto plain = json::readStashPayload("{\"stash\": " + stash + "}");
    QVERIFY(plain && plain->stash.items);

    QByteArray edited = stash;
    const qsizetype items = edited.indexOf("\"items\": [");
    QVERIFY(items >= 0);
    edited.insert(edited.indexOf('{', items) + 1, field);

    const auto payload = json::readStashPayload("{\"stash\": " + edited + "}");
    QVERIFY(payload);
    QVERIFY(payload->stash.items);
    QCOMPARE(payload->stash.items->size(), plain->stash.items->size());
}

// #422: the same on a real character reply, with a skipped key of each type
// below Character, in a shape its type refused when it was modeled, put into
// the first object after its anchor (for a dictionary, its first entry). The
// item's flavourText, a member that shares its key with one skipped on
// PassiveNode, is still read.
void WireTypesTest::unreadFieldsDoNotRefuseACharacter_data()
{
    QTest::addColumn<QByteArray>("anchor");
    QTest::addColumn<QByteArray>("field");
    QTest::newRow("Character") << QByteArray()
                               << QByteArray(R"("active_mercenary_index": "none",)");
    QTest::newRow("Character::Passives")
        << QByteArray(R"("passives":)") << QByteArray(R"("alternate_ascendancy": ["x"],)");
    QTest::newRow("ItemJewelData")
        << QByteArray(R"("jewel_data": {)") << QByteArray(R"("radiusMin": "small",)");
    QTest::newRow("PassiveGroup") << QByteArray(R"("groups": {)")
                                  << QByteArray(R"("isProxy": "yes",)");
    QTest::newRow("PassiveNode") << QByteArray(R"("nodes": {)")
                                 << QByteArray(R"("isKeystone": "yes",)");
}

void WireTypesTest::unreadFieldsDoNotRefuseACharacter()
{
    QFETCH(QByteArray, anchor);
    QFETCH(QByteArray, field);
    const QByteArray character = readScene("character-wickerman.json");
    const auto plain = json::readCharacterPayload("{\"character\": " + character + "}");
    QVERIFY(plain);

    QByteArray edited = character;
    const qsizetype at = edited.indexOf(anchor);
    QVERIFY(at >= 0);
    edited.insert(edited.indexOf('{', at + anchor.size()) + 1, field);

    const auto payload = json::readCharacterPayload("{\"character\": " + edited + "}");
    QVERIFY(payload);
    const poe::Character &read = payload->character;
    QVERIFY(read.equipment && read.jewels && read.passives);
    QCOMPARE(read.equipment->size(), plain->character.equipment->size());
    QCOMPARE(read.jewels->size(), plain->character.jewels->size());
    QCOMPARE(read.passives->jewel_data.size(), plain->character.passives->jewel_data.size());

    const auto cane = std::ranges::find(*read.equipment,
                                        QString("The Black Cane"),
                                        &poe::Item::name);
    QVERIFY(cane != read.equipment->end());
    QVERIFY(cane->flavourText);
    QCOMPARE(cane->flavourText->front(), QString("Lead the army of the damned from the front."));
}

void WireTypesTest::characterSpecialisationsAreRead()
{
    // GGG spells the key "specialisations"; the member was spelled
    // "specializations", so the key was skipped as unknown.
    const auto character = json::readCharacter(R"json({
        "id": "0000000000000000000000000000000000000000000000000000000000000004",
        "name": "TestMonk",
        "realm": "pc",
        "class": "Monk",
        "level": 70,
        "experience": 1000,
        "passives": {
            "hashes": [1, 2],
            "hashes_ex": [],
            "specialisations": {"set1": [10, 11], "set2": [], "set3": [12]},
            "skill_overrides": {},
            "jewel_data": {}
        }
    })json");
    QVERIFY(character);
    QVERIFY(character->passives);
    const auto &specialisations = character->passives->specialisations;
    QVERIFY(specialisations);
    QCOMPARE(specialisations->size(), size_t(3));
    QCOMPARE(specialisations->at("set1"), (std::vector<int>{10, 11}));
    QCOMPARE(specialisations->at("set3"), std::vector<int>{12});
}

void WireTypesTest::itemPropertyIconIsRead()
{
    const auto item = readItem(R"json(, "properties": [{
        "name": "Quality",
        "values": [["+20%", 1]],
        "displayMode": 0,
        "type": 6,
        "icon": "https://web.poecdn.com/image/quality.png"
    }])json");
    QVERIFY(item);
    QVERIFY(item->properties);
    QCOMPARE(item->properties->size(), size_t(1));
    QCOMPARE(item->properties->front().icon,
             std::optional<QString>("https://web.poecdn.com/image/quality.png"));
}

void WireTypesTest::leagueGoalIsRead()
{
    const auto leagues = json::readLeagueList(R"json([{
        "id": "Standard",
        "realm": "pc",
        "goal": "Reach level 100"
    }])json");
    QVERIFY(leagues);
    QCOMPARE(leagues->size(), size_t(1));
    QCOMPARE(leagues->front().goal, std::optional<QString>("Reach level 100"));
}

void WireTypesTest::leagueAccountMercenaryIndexIsRead()
{
    const auto account = readTolerant<poe::LeagueAccount>(R"json({
        "atlas_passive_trees": [],
        "mercenaries": [{
            "index": 2,
            "name": "Mercenary",
            "level": 68,
            "build": "Archer",
            "build_hash": 12345,
            "skills": [],
            "items": []
        }]
    })json");
    QVERIFY(account);
    QCOMPARE(account->mercenaries.size(), size_t(1));
    QCOMPARE(account->mercenaries.front().index, 2u);
}

void WireTypesTest::ladderEntryProgressIsRead()
{
    // "the values of this depend on the league objective": kept as the raw
    // object, since the reference gives no shape for it.
    const auto entry = readTolerant<poe::LadderEntry>(R"json({
        "rank": 1,
        "character": {
            "id": "0000000000000000000000000000000000000000000000000000000000000005",
            "name": "TestRanger",
            "level": 100,
            "class": "Ranger",
            "progress": {"objective": 3}
        }
    })json");
    QVERIFY(entry);
    QVERIFY(entry->character.progress);
    QCOMPARE(QString::fromStdString(entry->character.progress->str),
             QString(R"json({"objective": 3})json"));
}

void WireTypesTest::rawJsonIsWrittenAsItWasRead()
{
    // poe::RawJson stands in for glaze's raw_json in the wire types' headers
    // (poe/types/glaze_meta.h): a value is its text, read and written as it
    // is, and never an object with a "str" member. A map holds the values
    // here, since a struct of this file's own could not be reflected from an
    // anonymous namespace (BUILD.md, "Adding a test").
    const std::string_view input = R"json({"layout": {"sections": [1, 2]}, "map": 7})json";
    std::map<std::string, poe::RawJson> values;
    const auto error = glz::read_json(values, input);
    QVERIFY2(!error, glz::format_error(error, input).c_str());
    QCOMPARE(values.size(), size_t(2));
    QCOMPARE(QString::fromStdString(values["layout"].str),
             QString(R"json({"sections": [1, 2]})json"));
    QCOMPARE(QString::fromStdString(values["map"].str), QString("7"));

    const auto written = glz::write_json(values);
    QVERIFY(written);
    QCOMPARE(QString::fromStdString(*written),
             QString(R"json({"layout":{"sections": [1, 2]},"map":7})json"));
}

// #655: an item the game sends without an id is built like any other, and
// the log names it at error each time its reply is read. That is an item of
// a tab's or a character's own, never one socketed in another, which Path of
// Exile 2 sends without an id as a matter of course (N44). Nothing else is
// logged at warning or above. No scene holds an item without an id, so these
// are written by hand.
//
// The refresh (ItemsManagerWorker) and the load of stored replies at start
// (LoadCachedItems) both build a reply's items with the two calls made here,
// so what holds here holds for both.
void WireTypesTest::anItemWithoutAnIdIsNamedInTheLog_data()
{
    QTest::addColumn<QString>("container");
    QTest::addColumn<QString>("item");
    QTest::addColumn<int>("built");
    QTest::addColumn<QStringList>("logged");

    const QString gem_id = "00000000000000000000000000000000000000000000000000000000000000a1";
    const QString wand_id = "00000000000000000000000000000000000000000000000000000000000000a2";
    const QString in_tab = R"("x": 3, "y": 5, "inventoryId": "Stash5")";
    const QString in_hand = R"("x": 0, "y": 0, "inventoryId": "Weapon")";
    const QString in_socket = R"("socket": 0, "colour": "D")";

    QTest::newRow("in a tab")
        << "items" << gemJson({}, in_tab) << 1
        << QStringList{"[error] Desecrate in #5, \"Gems\" has no id, so prices and the selection "
                       "cannot tell it from other items without one"};
    QTest::newRow("socketed in an item that has an id")
        << "items" << wandJson(wand_id, in_tab, gemJson({}, in_socket)) << 2 << QStringList{};
    QTest::newRow("with an id") << "items" << gemJson(gem_id, in_tab) << 1 << QStringList{};
    // The wand is named, by its name and its type line, and the gem in it
    // is not.
    QTest::newRow("on a character, holding a gem without an id")
        << "equipment" << wandJson({}, in_hand, gemJson({}, in_socket)) << 2
        << QStringList{"[error] Gale Song Imbued Wand in TestWitch has no id, so prices and the "
                       "selection cannot tell it from other items without one"};
    QTest::newRow("on a guardian")
        << "guardian" << wandJson({}, in_hand, gemJson(gem_id, in_socket)) << 2
        << QStringList{"[error] Gale Song Imbued Wand in TestWitch (Guardian) has no id, so "
                       "prices and the selection cannot tell it from other items without one"};
}

void WireTypesTest::anItemWithoutAnIdIsNamedInTheLog()
{
    QFETCH(QString, container);
    QFETCH(QString, item);
    QFETCH(int, built);
    QFETCH(QStringList, logged);

    Items items;
    QStringList said;
    if (container == "items") {
        const auto stash = json::readStash(QString(R"json({
            "id": "0a1b2c3d4e",
            "name": "Gems",
            "type": "PremiumStash",
            "index": 4,
            "metadata": {"colour": "638000"},
            "items": [%1]
        })json")
                                               .arg(item)
                                               .toUtf8());
        QVERIFY(stash);
        const LogCapture log(spdlog::level::warn);
        AppendWireItems(emptyGameData(), *stash, ItemLocation(*stash), items);
        said = LogCapture::withLevels(log.lines());
    } else {
        const auto character = json::readCharacter(QString(R"json({
            "id": "00000000000000000000000000000000000000000000000000000000000000a3",
            "name": "TestWitch",
            "realm": "pc",
            "class": "Witch",
            "league": "Standard",
            "level": 90,
            "experience": 1000,
            "%1": [%2]
        })json")
                                                       .arg(container, item)
                                                       .toUtf8());
        QVERIFY(character);
        const LogCapture log(spdlog::level::warn);
        AppendWireItems(emptyGameData(), *character, ItemLocation(*character), items);
        said = LogCapture::withLevels(log.lines());
    }
    QCOMPARE(said, logged);
    QCOMPARE(items.size(), size_t(built));
}

ACQ_TEST_GUILESS_MAIN(WireTypesTest)
#include "tst_wiretypes.moc"
