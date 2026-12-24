// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

// Pins for the poe:: wire types against GGG's API reference: fields GGG adds
// are read, and the meaning Acquisition gives them where an Item is built.
//
// Fixtures follow the shapes in GGG's reference (developer/docs/reference,
// 3.30.0). Where Acquisition deliberately models a field differently from the
// documented value type, the fixture uses the modeled shape and says so.

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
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
#include "strictread.h"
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
    void veiledModsAreRead();
    void runeModsAreReadAsTextAndAsMods();
    void listsOfModLinesAreReadAsMods_data();
    void listsOfModLinesAreReadAsMods();
    void aMadeUpNullInAModListIsSkipped_data();
    void aMadeUpNullInAModListIsSkipped();
    void aMadeUpNullInAHybridGemsModsIsSkipped();
    void rareOnlyAloneDoesNotMoveAnExplicitMod();
    void rareOnlyDoesNotOverrideCrafted();
    void doubleCorruptedCountsAsCorrupted();
    void characterWickermanIsRead();
    void guardianAndWickermanItemsAreWalked_data();
    void guardianAndWickermanItemsAreWalked();
    void skillsAreWalkedEachOnce_data();
    void skillsAreWalkedEachOnce();
    void aSkillWithoutAnIdAndWithoutACopyIsShown();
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
    void aTabsItemWithoutAnIdIsNamedInTheLog();
    void aCharactersItemWithoutAnIdIsNamedInTheLog();
};

namespace {

    // The production readers' options (util/json_readers.cpp): unknown keys
    // are tolerated, so a field Acquisition does not model is skipped rather
    // than failing the parse. Used for types that have no production reader
    // and no item in them. This file does not have the JSON library make a
    // reader for the whole of poe::Item, which is the expensive one: an item
    // is read by the production reader itself (readItem below), and a league
    // account, which holds items, by the tests' one strict reader
    // (readLeagueAccount).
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
    // must start with a comma. It is read as the application reads an item:
    // as the one item of a stash's reply, by the production reader.
    std::optional<poe::Item> readItem(const QString &extraJson)
    {
        const QByteArray json
            = QString(R"json({"id": "0000000000", "name": "Tab", "type": "PremiumStash", "items": [{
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
        }]})json")
                  .arg(extraJson)
                  .toUtf8();
        const auto stash = json::readStash(json);
        if (!stash || !stash->items || (stash->items->size() != 1)) {
            return std::nullopt;
        }
        return stash->items->front();
    }

    std::optional<Item> buildItem(const QString &extraJson)
    {
        const auto item = readItem(extraJson);
        if (!item) {
            return std::nullopt;
        }
        return Item(emptyGameData(), *item, makeTestStashLocation());
    }

    // The application reads no league account, so no reader of its is there
    // to ask; the strict read (strictread.h) also refuses a key the type
    // does not name.
    std::optional<poe::LeagueAccount> readLeagueAccount(const char *json)
    {
        poe::LeagueAccount account{};
        if (const auto refused = strictread::refusal(json, account)) {
            qWarning("readLeagueAccount: %s", refused->message.c_str());
            return std::nullopt;
        }
        return account;
    }

    const std::vector<QString> &textMods(const Item &item, const QString &section)
    {
        return item.text_mods().at(section);
    }

    // The walk over the items of a stash's reply or a character's: how many
    // it built, and what it logged at warning and above. The refresh
    // (ItemsManagerWorker) and the load of stored replies at start
    // (LoadCachedItems) both build a reply's items with this call, so what
    // it logs here it logs in both.
    struct Walk
    {
        size_t items;
        QStringList said;
    };

    template<typename Wire>
    Walk walk(const Wire &wire)
    {
        Items items;
        const LogCapture log(spdlog::level::warn);
        AppendWireItems(emptyGameData(), wire, ItemLocation(wire), items);
        return {items.size(), LogCapture::withLevels(log.lines())};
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

// The game sends each veiled mod as an object since December 18, 2026, where
// it sent an identifier alone (N58). The ring has one, a suffix, beside three
// mods that are not veiled, and is shown to have it.
void WireTypesTest::veiledModsAreRead()
{
    const auto stash = json::readStash(readScene("stash-veiled-suffix.json"));
    QVERIFY(stash && stash->items);
    QCOMPARE(stash->items->size(), size_t(1));
    const poe::Item &wire = stash->items->front();
    QVERIFY(wire.veiledMods);
    QCOMPARE(wire.veiledMods->size(), size_t(1));
    QCOMPARE(wire.veiledMods->front().description, QString("Veiled Suffix"));
    QCOMPARE(wire.veiledMods->front().image, std::optional<QString>("Suffix02"));

    const Item ring(emptyGameData(), wire, makeTestStashLocation());
    QCOMPARE(textMods(ring, "explicitMods").size(), size_t(3));
    const QString text = ring.GameText();
    QVERIFY2(text.endsWith("{ Suffix Modifier \"of the Veil\" }\nVeiled Suffix"), qPrintable(text));
    QVERIFY2(!text.contains("Veiled Prefix"), qPrintable(text));
}

// #645: `runeMods` are strings in every reply seen, as `veiledMods` were
// until the game made them objects and every reply with one was refused
// (N58). Rune mods sent as objects are read as well.
void WireTypesTest::runeModsAreReadAsTextAndAsMods()
{
    const auto item = buildItem(R"json(, "runeMods": [
        "+10% to [Resistances|Fire Resistance]",
        {"description": "+20 to maximum Life", "flags": []},
        {"description": "+20 to maximum Mana", "flags": {"crafted": true}}
    ])json");
    QVERIFY(item);
    QVERIFY(item->text_mods().contains("runeMods"));
    QCOMPARE(textMods(*item, "runeMods"),
             std::vector<QString>(
                 {"+10% to Fire Resistance", "+20 to maximum Life", "+20 to maximum Mana"}));
}

// #645: the other lists the game sends as strings, sent as objects as
// `runeMods` may be. The item is the same whichever shape a line came in.
void WireTypesTest::listsOfModLinesAreReadAsMods_data()
{
    QTest::addColumn<QString>("fields");

    QTest::newRow("utilityMods") << R"json(, "utilityMods": [%1])json";
    QTest::newRow("enchantMods") << R"json(, "enchantMods": [%1])json";
    QTest::newRow("scourgeMods") << R"json(, "scourgeMods": [%1])json";
    // A node without stat lines takes its line from `crucibleMods`.
    QTest::newRow("crucibleMods") << R"json(, "crucibleMods": [%1], "crucible": {
        "layout": "https://web.poecdn.com/image/test.png",
        "nodes": {"0": {"allocated": true, "stats": []}}
    })json";
}

void WireTypesTest::listsOfModLinesAreReadAsMods()
{
    QFETCH(QString, fields);

    const auto as_text = buildItem(fields.arg(R"json("+10% to [Resistances|Fire Resistance]")json"));
    QVERIFY(as_text);
    QVERIFY2(as_text->GameText().contains("+10% to Fire Resistance"),
             qPrintable(as_text->GameText()));
    const auto as_mod = buildItem(fields.arg(
        R"json({"description": "+10% to [Resistances|Fire Resistance]", "flags": []})json"));
    QVERIFY(as_mod);
    QCOMPARE(as_mod->GameText(), as_text->GameText());
    QCOMPARE(as_mod->text_mods(), as_text->text_mods());
}

// #645: one entry that is null does not cost the user the character. No reply
// seen has one: the null is made up, and put before what the list of a real
// Path of Exile 2 item has.
void WireTypesTest::aMadeUpNullInAModListIsSkipped_data()
{
    QTest::addColumn<QString>("list");

    for (const char *list : {"utilityMods",
                             "enchantMods",
                             "scourgeMods",
                             "implicitMods",
                             "explicitMods",
                             "runeMods",
                             "crucibleMods",
                             "veiledMods"}) {
        QTest::newRow(list) << list;
    }
}

void WireTypesTest::aMadeUpNullInAModListIsSkipped()
{
    QFETCH(QString, list);

    const QJsonObject character
        = QJsonDocument::fromJson(readScene("poe2-character-null-override.json")).object();
    const auto build = [](const QJsonObject &json) -> std::optional<Item> {
        const auto read = json::readCharacter(QJsonDocument(json).toJson());
        if (!read || !read->equipment) {
            return std::nullopt;
        }
        const auto &worn = *read->equipment;
        const auto sandals = std::ranges::find(worn, "Wrapped Sandals", &poe::Item::typeLine);
        if (sandals == worn.end()) {
            return std::nullopt;
        }
        return Item(emptyGameData(), *sandals, makeTestStashLocation());
    };
    const auto as_sent = build(character);
    QVERIFY(as_sent);

    QJsonArray equipment = character["equipment"].toArray();
    for (QJsonValueRef worn : equipment) {
        QJsonObject item = worn.toObject();
        QJsonArray mods = item[list].toArray();
        mods.prepend(QJsonValue::Null);
        item[list] = mods;
        worn = item;
    }
    QJsonObject with_null = character;
    with_null["equipment"] = equipment;
    const auto item = build(with_null);
    QVERIFY(item);
    QCOMPARE(item->text_mods(), as_sent->text_mods());
    QCOMPARE(item->GameText(), as_sent->GameText());
    QCOMPARE(item->hash_v4(), as_sent->hash_v4());
}

// The same for the mods of the second skill of a gem that has two.
void WireTypesTest::aMadeUpNullInAHybridGemsModsIsSkipped()
{
    const auto gem = readItem(R"json(, "hybrid": {
        "baseTypeName": "Fireball", "explicitMods": [null, "Deals 9 to 14 Fire Damage"]
    })json");
    QVERIFY(gem && gem->hybrid && gem->hybrid->explicitMods);
    QCOMPARE(gem->hybrid->explicitMods->size(), size_t(1));
    QCOMPARE(gem->hybrid->explicitMods->front().mod.description,
             QString("Deals 9 to 14 Fire Damage"));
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

void WireTypesTest::skillsAreWalkedEachOnce_data()
{
    QTest::addColumn<QString>("file");
    QTest::addColumn<QString>("granted");
    QTest::addColumn<QStringList>("skills");
    QTest::newRow("level one") << "poe2-character-level-one.json" << QString() << QStringList{};
    QTest::newRow("shield") << "poe2-character-granted-skill.json" << "Raise Shield"
                            << QStringList{"Boneshatter", "Rolling Slam"};
    QTest::newRow("wand") << "poe2-character-null-override.json" << "Chaos Bolt"
                          << QStringList{"Bonestorm",
                                         "Burgeon I",
                                         "Ravenous Swarm",
                                         "Corrosion",
                                         "Contagion",
                                         "Magnified Area I",
                                         "Unleash",
                                         "Essence Drain",
                                         "Chain II",
                                         "Swift Affliction I"};
    QTest::newRow("sceptre") << "poe2-character-supported-granted-skill.json"
                             << "Skeletal Warrior"
                             << QStringList{"Elemental Weakness",
                                            "Flame Wall",
                                            "Fortress I",
                                            "Rapid Casting I",
                                            "Vulnerability",
                                            "Prolonged Duration I",
                                            "Magnified Area I",
                                            "Skeletal Arsonist",
                                            "Multishot I",
                                            "Rapid Attacks I",
                                            "Pain Offering",
                                            "Unearth",
                                            "Brutality I",
                                            "Raging Spirits",
                                            "Fire Attunement",
                                            "Last Gasp"};
}

// #643: a Path of Exile 2 character's skill gems, each followed by its
// supports, are items of the character that cannot be listed. The skill a
// weapon or shield grants is sent in that item and again in `skills` (N44):
// it is built once, in the item, and nothing is logged of it.
void WireTypesTest::skillsAreWalkedEachOnce()
{
    QFETCH(QString, file);
    QFETCH(QString, granted);
    QFETCH(QStringList, skills);
    const auto character = json::readCharacter(readScene(file));
    QVERIFY(character);
    QCOMPARE(walk(*character).said, QStringList{});

    const ItemLocation base(*character);
    Items items;
    AppendWireItems(emptyGameData(), *character, base, items);
    QStringList walked;
    int copies = 0;
    for (const auto &item : items) {
        QVERIFY(item->location() == base);
        if (item->typeLine() == granted) {
            ++copies;
            QVERIFY(item->location().container() == ItemLocation::Container::None);
        }
        if (item->location().container() == ItemLocation::Container::Skills) {
            QVERIFY(!item->location().CanBeListed());
            walked.append(item->typeLine());
        }
    }
    QCOMPARE(walked, skills);
    QCOMPARE(copies, granted.isEmpty() ? 0 : 1);
}

// Made up: no reply seen has a skill with no id that no item grants. It is
// shown and named in the log, as any other item without an id is (#655).
void WireTypesTest::aSkillWithoutAnIdAndWithoutACopyIsShown()
{
    auto character = json::readCharacter(readScene("poe2-character-granted-skill.json"));
    QVERIFY(character && character->skills && character->skills->size() == 3);
    const size_t as_sent = walk(*character).items;
    character->skills->at(1).id.reset();

    const Walk walked = walk(*character);
    QCOMPARE(walked.items, as_sent);
    QCOMPARE(walked.said,
             QStringList{"[error] Boneshatter in ExampleCharacter7 (Skills) has no id, so prices "
                         "and the selection cannot tell it from other items without one"});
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
    const auto account = readLeagueAccount(R"json({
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
    const auto account = readLeagueAccount(R"json({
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
// Exile 2 sends without an id as a matter of course (N44). No reply in the
// scenes holds an item without an id, so the id is taken out of one that was
// read.
void WireTypesTest::aTabsItemWithoutAnIdIsNamedInTheLog()
{
    // A helmet with four gems socketed in it.
    const auto scene = json::readStash(readScene("stash-one-helmet.json"));
    QVERIFY(scene && scene->items && (scene->items->size() == 1));
    QVERIFY(scene->items->front().socketedItems);
    const Walk as_sent = walk(*scene);
    QCOMPARE(as_sent.items, size_t(5));
    QCOMPARE(as_sent.said, QStringList{});

    const QString names_the_helmet
        = "[error] Glyph Corona Divine Crown in #27, \"3.28 KF Totems (Remove-only)\" has no id, "
          "so prices and the selection cannot tell it from other items without one";

    poe::StashTab tab = *scene;
    tab.items->front().id.reset();
    QCOMPARE(walk(tab).said, QStringList{names_the_helmet});

    // A gem in a helmet that has an id.
    tab = *scene;
    tab.items->front().socketedItems->at(1).id.reset();
    QCOMPARE(walk(tab).said, QStringList{});

    // With neither id, the helmet is named and the gem is not.
    tab.items->front().id.reset();
    const Walk neither = walk(tab);
    QCOMPARE(neither.said, QStringList{names_the_helmet});
    QCOMPARE(neither.items, as_sent.items);
}

// The same on a character, where an item is named with the character, and
// one on its guardian as the item panel says where it is.
void WireTypesTest::aCharactersItemWithoutAnIdIsNamedInTheLog()
{
    const auto scene = json::readCharacter(readScene("character-guardian.json"));
    QVERIFY(scene && scene->equipment && scene->guardian);
    const Walk as_sent = walk(*scene);
    QCOMPARE(as_sent.said, QStringList{});

    // The wand and the gems socketed in it, and the guardian's mask.
    poe::Character character = *scene;
    const auto wand = std::ranges::find(*character.equipment,
                                        QString("Morbid Call"),
                                        &poe::Item::name);
    QVERIFY(wand != character.equipment->end());
    QVERIFY(wand->socketedItems && !wand->socketedItems->empty());
    wand->id.reset();
    for (poe::Item &gem : *wand->socketedItems) {
        gem.id.reset();
    }
    const auto mask = std::ranges::find(*character.guardian,
                                        QString("Festival Mask"),
                                        &poe::Item::typeLine);
    QVERIFY(mask != character.guardian->end());
    mask->id.reset();

    const Walk walked = walk(character);
    const QStringList names_the_wand_and_the_mask{
        "[error] Morbid Call Convoking Wand in ExampleCharacter2 has no id, so prices and the "
        "selection cannot tell it from other items without one",
        "[error] Leer Cast Festival Mask in ExampleCharacter2 (Guardian) has no id, so prices "
        "and the selection cannot tell it from other items without one",
    };
    QCOMPARE(walked.said, names_the_wand_and_the_mask);
    QCOMPARE(walked.items, as_sent.items);
}

ACQ_TEST_GUILESS_MAIN(WireTypesTest)
#include "tst_wiretypes.moc"
