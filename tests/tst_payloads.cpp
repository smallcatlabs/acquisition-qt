// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

// The poe:: wire types against real replies (#246). tests/fixtures/payloads
// holds the `stash` and `character` objects of replies the API actually
// sent, a sample read whole, and tests/fixtures/scenes the ones
// other tests assert on (#557). The application reads replies tolerantly, so
// a key GGG sends that the types do not name is silently dropped; here every
// reply of both is read strictly, and such a key fails the test and is named.
//
// The scenes also hold replies of Path of Exile 2 (#640), under names that
// say the realm first. They are read strictly by patterns of their own, and
// the last tests here pin what those replies showed when they were captured:
// what docs/design/network-ground-truth.md says of them, N48 to N55.
//
// One scene is a reply of the website, not of the API: its list of stash tabs,
// which the forum shop reads (#630). It has a pattern of its own too.

#include <QTest>

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>

#include <algorithm>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "poe/types/character.h"
#include "poe/types/stashtab.h"
#include "poe/types/website/webstashtab.h"
#include "testfixtures.h"
#include "testsuite.h"
#include "util/json_glaze.h"
#include "util/json_readers.h"

// The whole of the website's tab list as it was sent on December 22, 2026.
// The application's own type names only what the shop uses (#703), so a strict
// read needs this one. Of the parts that depend on the first tab's type, it
// names those a quad tab has.
namespace website_reply {

    struct Colour
    {
        unsigned r;
        unsigned g;
        unsigned b;
    };

    struct Tab
    {
        QString n;
        unsigned i;
        QString id;
        QString type;
        bool selected;
        Colour colour;
        QString srcL;
        QString srcC;
        QString srcR;
    };

    struct StashIndex
    {
        unsigned numTabs;
        std::vector<Tab> tabs;
        bool quadLayout;
        std::vector<poe::Item> items;
    };

} // namespace website_reply

namespace {

    // The real replies named like `pattern`, each as its path below
    // tests/fixtures: the sample's, then the scenes'.
    QStringList replies(const QString &pattern)
    {
        QStringList found;
        for (const QString &dir : {QStringLiteral("payloads"), QStringLiteral("scenes")}) {
            const QDir files(QFINDTESTDATA("fixtures/" + dir));
            for (const QString &name : files.entryList({pattern}, QDir::Files, QDir::Name)) {
                found << dir + "/" + name;
            }
        }
        return found;
    }

    // What each strict read below takes. The test that every scene is read
    // strictly asks these same four, so a pattern taken out of one of them
    // fails it.
    QStringList stashReplies()
    {
        return replies("stash-*.json");
    }

    // A Path of Exile 2 character is read with the same types; its scene is
    // found by a pattern of its own (#640).
    QStringList characterReplies()
    {
        return replies("character-*.json") + replies("poe2-character-*.json");
    }

    QStringList characterListReplies()
    {
        return replies("poe2-characters-*.json");
    }

    QStringList websiteStashIndexReplies()
    {
        return replies("website-stash-index*.json");
    }

    QByteArray readFile(const QString &path)
    {
        QFile file(QFINDTESTDATA("fixtures/" + path));
        if (!file.open(QIODevice::ReadOnly)) {
            qFatal("cannot read reply %s", qPrintable(path));
        }
        return file.readAll();
    }

    // Empty when `json` reads as a T with no unknown key; otherwise glaze's
    // message, which shows the place.
    template<typename T>
    std::string strictReadError(const QByteArray &json)
    {
        static constexpr glz::opts strict{.error_on_unknown_keys = true};
        T value;
        const std::string text = json.toStdString();
        const auto error = glz::read<strict>(value, text);
        return error ? glz::format_error(error, text) : std::string();
    }

    // The Path of Exile 2 scenes: one account's character list, and four of
    // the eight characters it names (tests/fixtures/scenes/README.md).
    const char *const kPoe2List = "poe2-characters-two-leagues.json";
    const char *const kPoe2LevelOne = "poe2-character-level-one.json";
    const char *const kPoe2NullOverride = "poe2-character-null-override.json";
    const char *const kPoe2GrantedSkill = "poe2-character-granted-skill.json";
    const char *const kPoe2SupportedSkill = "poe2-character-supported-granted-skill.json";

    // A character scene as the application reads a stored reply, with the
    // three lists a Path of Exile 2 character has (N43), which the tests below
    // read without asking again. Nothing when the scene does not read so: a
    // test says that as its failure.
    std::optional<poe::Character> sceneCharacter(const QString &scene)
    {
        auto character = json::readCharacter(readScene(scene));
        if (!character || !character->equipment || !character->skills || !character->jewels) {
            return std::nullopt;
        }
        return character;
    }
    const char *const kNoCharacter
        = "the scene does not read as a character with equipment, skills and jewels";

    // A scene as JSON, for the keys the wire types skip.
    QJsonObject sceneObject(const QString &scene)
    {
        return QJsonDocument::fromJson(readScene(scene)).object();
    }

    void collect(const poe::Item &item, std::vector<const poe::Item *> &into)
    {
        into.push_back(&item);
        if (item.socketedItems) {
            for (const poe::Item &socketed : *item.socketedItems) {
                collect(socketed, into);
            }
        }
    }

    // Every item of a Path of Exile 2 character: its equipment, skills and
    // jewels, each followed by what is socketed in it.
    std::vector<const poe::Item *> itemsOf(const poe::Character &character)
    {
        std::vector<const poe::Item *> items;
        for (const auto *list : {&character.equipment, &character.skills, &character.jewels}) {
            if (*list) {
                for (const poe::Item &item : **list) {
                    collect(item, items);
                }
            }
        }
        return items;
    }

    // The one item of `items` with this typeLine; null when there is not
    // exactly one.
    const poe::Item *itemOfType(const std::vector<poe::Item> &items, const QString &type_line)
    {
        const poe::Item *found = nullptr;
        for (const poe::Item &item : items) {
            if (item.typeLine == type_line) {
                if (found) {
                    return nullptr;
                }
                found = &item;
            }
        }
        return found;
    }

    // The same of a list as JSON; an empty object when there is not exactly
    // one.
    QJsonObject itemOfType(const QJsonArray &items, const QString &type_line)
    {
        QJsonObject found;
        for (const QJsonValue &item : items) {
            if (item["typeLine"].toString() == type_line) {
                if (!found.isEmpty()) {
                    return {};
                }
                found = item.toObject();
            }
        }
        return found;
    }

    // The four character scenes: each with its place in the list, its level,
    // how many items its equipment and its skills hold, how many it holds in
    // all, the socketed ones counted, and how many passives it has allocated.
    void addPoe2Characters()
    {
        QTest::addColumn<QString>("scene");
        QTest::addColumn<int>("place");
        QTest::addColumn<int>("level");
        QTest::addColumn<int>("equipment");
        QTest::addColumn<int>("skills");
        QTest::addColumn<int>("items");
        QTest::addColumn<int>("allocated");
        QTest::newRow("level one") << kPoe2LevelOne << 1 << 1 << 2 << 0 << 2 << 0;
        QTest::newRow("null override") << kPoe2NullOverride << 5 << 26 << 13 << 5 << 26 << 34;
        QTest::newRow("granted skill") << kPoe2GrantedSkill << 7 << 4 << 9 << 3 << 13 << 3;
        QTest::newRow("supported granted skill")
            << kPoe2SupportedSkill << 8 << 33 << 13 << 8 << 34 << 38;
    }

} // namespace

class PayloadsTest : public QObject
{
    Q_OBJECT

private slots:
    void bothDirectoriesHoldStashesAndCharacters();

    void stashPayloadHasNoUnmodelledKey_data();
    void stashPayloadHasNoUnmodelledKey();
    void characterPayloadHasNoUnmodelledKey_data();
    void characterPayloadHasNoUnmodelledKey();

    // The strict read above is only worth something if it can fail.
    void strictReadRejectsAnUnmodelledKey();
    void strictReadRejectsAnUnmodelledKeyInsideAnItem();
    void applicationReadToleratesAnUnmodelledKey();
    // A key left out of the types on purpose is not unmodelled (#422).
    void strictReadAcceptsAKeyLeftOutOnPurpose();

    // Path of Exile 2 (#640): replies captured on December 13, 2026.
    void everySceneIsReadStrictly();
    void poe2CharacterListHasNoUnmodelledKey_data();
    void poe2CharacterListHasNoUnmodelledKey();
    void poe2CharacterWithANullSkillOverrideIsRead();
    void poe2CharacterWithASquireIsRead();
    void poe2ListNamesEachCharactersRealmAndLeague();
    void poe2CharacterIsItsEntryOfTheList_data();
    void poe2CharacterIsItsEntryOfTheList();
    void poe2CharacterHasEquipmentSkillsAndJewelsAndNoInventory_data();
    void poe2CharacterHasEquipmentSkillsAndJewelsAndNoInventory();
    void poe2GrantedSkillHasNoIdAndIsSentTwice_data();
    void poe2GrantedSkillHasNoIdAndIsSentTwice();
    void poe2SupportOfAGrantedSkillHasNoIdEither();
    void poe2RuneSitsInASocketOfItsOwnType_data();
    void poe2RuneSitsInASocketOfItsOwnType();
    void poe2ForgemarkedIsOnTheItemAndOnItsFirstExplicitMod();
    void poe2SkillsNameTheWeaponsTheyNeed();

    // The website's tab list (#630): a reply captured on December 22, 2026.
    void websiteStashIndexHasNoUnmodelledKey_data();
    void websiteStashIndexHasNoUnmodelledKey();
    void websiteStashIndexNumbersItsTabsFromZeroWithNoFolder();
};

void PayloadsTest::bothDirectoriesHoldStashesAndCharacters()
{
    for (const char *dir : {"payloads/", "scenes/"}) {
        QVERIFY2(!replies("stash-*.json").filter(dir).isEmpty(), dir);
        QVERIFY2(!replies("character-*.json").filter(dir).isEmpty(), dir);
    }
}

void PayloadsTest::stashPayloadHasNoUnmodelledKey_data()
{
    QTest::addColumn<QString>("file");
    for (const QString &name : stashReplies()) {
        QTest::newRow(qPrintable(name)) << name;
    }
}

void PayloadsTest::stashPayloadHasNoUnmodelledKey()
{
    QFETCH(QString, file);
    const QByteArray json = readFile(file);
    const std::string error = strictReadError<poe::StashTab>(json);
    QVERIFY2(error.empty(), error.c_str());
    // And the reader the application uses for a stored reply accepts it.
    QVERIFY(json::readStash(json).has_value());
}

void PayloadsTest::characterPayloadHasNoUnmodelledKey_data()
{
    QTest::addColumn<QString>("file");
    for (const QString &name : characterReplies()) {
        QTest::newRow(qPrintable(name)) << name;
    }
}

void PayloadsTest::characterPayloadHasNoUnmodelledKey()
{
    QFETCH(QString, file);
    const QByteArray json = readFile(file);
    const std::string error = strictReadError<poe::Character>(json);
    QVERIFY2(error.empty(), error.c_str());
    QVERIFY(json::readCharacter(json).has_value());
}

// A real stash payload with one key added to it that no type names.
static QByteArray payloadWithAnUnmodelledKey()
{
    QByteArray json = readFile(replies("stash-*.json").first());
    const qsizetype brace = json.indexOf('{');
    json.insert(brace + 1, R"("notInTheModel": 1,)");
    return json;
}

void PayloadsTest::strictReadRejectsAnUnmodelledKey()
{
    const std::string error = strictReadError<poe::StashTab>(payloadWithAnUnmodelledKey());
    QVERIFY(!error.empty());
    QVERIFY2(error.find("notInTheModel") != std::string::npos, error.c_str());
}

void PayloadsTest::strictReadRejectsAnUnmodelledKeyInsideAnItem()
{
    // The strictness has to reach the nested types, where most keys live.
    for (const QString &name : replies("stash-*.json")) {
        QByteArray json = readFile(name);
        const qsizetype items = json.indexOf("\"items\": [");
        const qsizetype brace = (items < 0) ? -1 : json.indexOf('{', items);
        if (brace < 0) {
            continue; // a tab with no items
        }
        json.insert(brace + 1, R"("notInTheModel": 1,)");
        const std::string error = strictReadError<poe::StashTab>(json);
        QVERIFY2(error.find("notInTheModel") != std::string::npos, error.c_str());
        return;
    }
    QFAIL("no stash payload has an item");
}

void PayloadsTest::applicationReadToleratesAnUnmodelledKey()
{
    QVERIFY(json::readStash(payloadWithAnUnmodelledKey()).has_value());
}

void PayloadsTest::strictReadAcceptsAKeyLeftOutOnPurpose()
{
    // Two keys the types name as skipped (nothing reads them), in shapes
    // their types refused when they were modeled, in a real stash's first
    // item. A key on no list beside them still fails the strict read.
    const QByteArray skipped = R"("foreseeing": "yes", "notableProperties": "text",)";
    for (const QString &name : replies("stash-*.json")) {
        QByteArray json = readFile(name);
        const qsizetype items = json.indexOf("\"items\": [");
        const qsizetype brace = (items < 0) ? -1 : json.indexOf('{', items);
        if (brace < 0) {
            continue; // a tab with no items
        }
        QByteArray unmodelled = json;
        json.insert(brace + 1, skipped);
        const std::string error = strictReadError<poe::StashTab>(json);
        QVERIFY2(error.empty(), error.c_str());

        unmodelled.insert(brace + 1, skipped + R"("notInTheModel": 1,)");
        const std::string unknown = strictReadError<poe::StashTab>(unmodelled);
        QVERIFY2(unknown.find("notInTheModel") != std::string::npos, unknown.c_str());
        return;
    }
    QFAIL("no stash payload has an item");
}

// The strict reads find a scene by its name. One that no pattern took would
// be read strictly by nothing, so each is taken by one of the four reads.
void PayloadsTest::everySceneIsReadStrictly()
{
    QStringList taken = (stashReplies() + characterReplies() + characterListReplies()
                         + websiteStashIndexReplies())
                            .filter("scenes/");
    taken.sort();

    QStringList scenes;
    const QDir files(QFINDTESTDATA("fixtures/scenes"));
    for (const QString &name : files.entryList({"*.json"}, QDir::Files, QDir::Name)) {
        scenes << "scenes/" + name;
    }
    scenes.sort();
    QCOMPARE(taken, scenes);

    // And the Path of Exile 2 scenes are among what two of them take.
    QVERIFY(!characterReplies().filter("scenes/poe2-character-").isEmpty());
    QVERIFY(!characterListReplies().isEmpty());
}

void PayloadsTest::poe2CharacterListHasNoUnmodelledKey_data()
{
    QTest::addColumn<QString>("file");
    for (const QString &name : characterListReplies()) {
        QTest::newRow(qPrintable(name)) << name;
    }
}

void PayloadsTest::poe2CharacterListHasNoUnmodelledKey()
{
    QFETCH(QString, file);
    const QByteArray json = readFile(file);
    const std::string error = strictReadError<poe::CharacterListWrapper>(json);
    QVERIFY2(error.empty(), error.c_str());
    QVERIFY(json::readCharacterListWrapper(json).has_value());
}

// Made up: the reference lists `squire`, an array of items, for a Path of
// Exile 2 character since December 18, 2026, and no reply seen has one. The
// key is put into a real reply, holding that reply's own shield. Nothing
// reads it (#645), and the character is read whole beside it.
void PayloadsTest::poe2CharacterWithASquireIsRead()
{
    QJsonObject reply = sceneObject(kPoe2GrantedSkill);
    QVERIFY(!reply.contains("squire"));
    const QJsonObject shield = itemOfType(reply["equipment"].toArray(), "Splintered Tower Shield");
    QVERIFY(!shield.isEmpty());
    reply["squire"] = QJsonArray{shield};
    const QByteArray json = QJsonDocument(reply).toJson();

    const std::string error = strictReadError<poe::Character>(json);
    QVERIFY2(error.empty(), error.c_str());
    const auto character = json::readCharacter(json);
    QVERIFY(character && character->equipment && character->skills);
    QCOMPARE(character->equipment->size(), size_t(9));
    QCOMPARE(character->skills->size(), size_t(3));
}

// #678, N55: one of this character's nine skill overrides is null. The reply
// is read all the same, and the key is kept as it was sent, with no node.
void PayloadsTest::poe2CharacterWithANullSkillOverrideIsRead()
{
    const QByteArray scene = readScene("poe2-character-null-override.json");

    // As the store holds it, and as a fetch reads it out of the reply.
    const auto stored = json::readCharacter(scene);
    QVERIFY(stored);
    const auto fetched = json::readCharacterPayload("{\"character\":" + scene + "}");
    QVERIFY(fetched);

    for (const poe::Character &character : {*stored, fetched->character}) {
        QVERIFY(character.passives);
        const auto &overrides = character.passives->skill_overrides;
        QCOMPARE(overrides.size(), size_t(9));
        QVERIFY(overrides.contains("22820"));
        QVERIFY(!overrides.at("22820"));
        const auto nodes = std::ranges::count_if(overrides, [](const auto &entry) {
            return entry.second.has_value();
        });
        QCOMPARE(nodes, 8);
        // One that has a node, to see that the others are read as before.
        QVERIFY(overrides.contains("8616") && overrides.at("8616"));
        QCOMPARE(overrides.at("8616")->name, std::optional<QString>("Dexterity"));
    }
}

// N50, N51: the list names each character's realm and league, and one class
// is sent as "Witch3". The names are the scenes' own: the account's are
// replaced, here and in each character's scene alike.
void PayloadsTest::poe2ListNamesEachCharactersRealmAndLeague()
{
    const auto list = json::readCharacterListWrapper(readScene(kPoe2List));
    QVERIFY(list);
    QCOMPARE(list->characters.size(), size_t(8));

    QStringList names;
    QStringList leagues;
    QStringList classes;
    QStringList current;
    for (const poe::Character &entry : list->characters) {
        QCOMPARE(entry.realm, QString("poe2"));
        QCOMPARE(entry.id.size(), 64);
        QVERIFY(entry.league);
        names << entry.name;
        leagues << *entry.league;
        classes << entry.class_;
        if (entry.current) {
            current << entry.name;
        }
        QVERIFY(!entry.expired && !entry.deleted && !entry.ruthless);
        // An entry is not a character's reply.
        QVERIFY(!entry.equipment && !entry.skills && !entry.jewels);
        QVERIFY(!entry.passives && !entry.metadata);
    }
    QCOMPARE(names,
             QStringList({"ExampleCharacter1",
                          "ExampleCharacter2",
                          "ExampleCharacter3",
                          "ExampleCharacter4",
                          "ExampleCharacter5",
                          "ExampleCharacter6",
                          "ExampleCharacter7",
                          "ExampleCharacter8"}));
    QCOMPARE(leagues,
             QStringList({"Early Access",
                          "Early Access",
                          "Early Access",
                          "Conquerors of Wraeclast",
                          "Conquerors of Wraeclast",
                          "Early Access",
                          "Early Access",
                          "Early Access"}));
    QCOMPARE(classes,
             QStringList(
                 {"Witch", "Witch", "Witch", "Warrior", "Witch3", "Ranger", "Warrior", "Witch"}));
    QCOMPARE(current, QStringList({"ExampleCharacter4"}));
}

void PayloadsTest::poe2CharacterIsItsEntryOfTheList_data()
{
    addPoe2Characters();
}

// A character's reply repeats what the list says of it (N50), and its name is
// replaced by the same one in both scenes.
void PayloadsTest::poe2CharacterIsItsEntryOfTheList()
{
    QFETCH(QString, scene);
    QFETCH(int, place);
    QFETCH(int, level);

    const auto list = json::readCharacterListWrapper(readScene(kPoe2List));
    QVERIFY(list && list->characters.size() == 8);
    const poe::Character &entry = list->characters.at(size_t(place - 1));
    const std::optional<poe::Character> read = sceneCharacter(scene);
    QVERIFY2(read, kNoCharacter);
    const poe::Character &character = *read;

    QCOMPARE(character.name, QString("ExampleCharacter%1").arg(place));
    QCOMPARE(character.name, entry.name);
    QCOMPARE(character.id, entry.id);
    QCOMPARE(character.realm, entry.realm);
    QCOMPARE(character.class_, entry.class_);
    QCOMPARE(character.league, entry.league);
    QCOMPARE(character.level, entry.level);
    QCOMPARE(character.level, unsigned(level));
    QCOMPARE(character.experience, entry.experience);
}

void PayloadsTest::poe2CharacterHasEquipmentSkillsAndJewelsAndNoInventory_data()
{
    addPoe2Characters();
}

// N43, N49, N52: what a Path of Exile 2 character's reply holds, and what
// every item of it carries.
void PayloadsTest::poe2CharacterHasEquipmentSkillsAndJewelsAndNoInventory()
{
    QFETCH(QString, scene);
    QFETCH(int, equipment);
    QFETCH(int, skills);
    QFETCH(int, items);
    QFETCH(int, allocated);

    const std::optional<poe::Character> read = sceneCharacter(scene);
    QVERIFY2(read, kNoCharacter);
    const poe::Character &character = *read;
    QCOMPARE(character.realm, QString("poe2"));

    QVERIFY(character.equipment && character.skills && character.jewels);
    QCOMPARE(character.equipment->size(), size_t(equipment));
    QCOMPARE(character.skills->size(), size_t(skills));
    QVERIFY(character.jewels->empty());
    QVERIFY(!character.inventory && !character.rucksack);
    QVERIFY(!character.guardian && !character.wickerman);

    QVERIFY(character.metadata);
    QCOMPARE(character.metadata->version, std::optional<QString>("1.0.0"));
    QVERIFY(character.passives);
    QCOMPARE(character.passives->hashes.size(), size_t(allocated));
    QVERIFY(character.passives->jewel_data.empty());
    // An override replaces a passive the character has allocated (N55).
    for (const auto &[node, replacement] : character.passives->skill_overrides) {
        QVERIFY2(std::ranges::contains(character.passives->hashes, node.toUInt()), qPrintable(node));
    }

    const std::vector<const poe::Item *> all = itemsOf(character);
    QCOMPARE(all.size(), size_t(items));
    for (const poe::Item *item : all) {
        QCOMPARE(item->realm, std::optional<QString>("poe2"));
        QCOMPARE(item->league, character.league);
        QVERIFY(item->frameType && !item->frameTypeId.isEmpty());
    }
    // An item at the top of a list has an id, or it is a granted skill (the
    // test below); every piece of equipment has one.
    for (const poe::Item &item : *character.equipment) {
        QVERIFY2(item.id && item.inventoryId, qPrintable(item.typeLine));
    }
}

void PayloadsTest::poe2GrantedSkillHasNoIdAndIsSentTwice_data()
{
    QTest::addColumn<QString>("scene");
    QTest::addColumn<QString>("host");
    QTest::addColumn<QString>("skill");
    QTest::newRow("wand") << kPoe2NullOverride << "Ruinous Withered Wand of Talent"
                          << "Chaos Bolt";
    QTest::newRow("shield") << kPoe2GrantedSkill << "Splintered Tower Shield"
                            << "Raise Shield";
    QTest::newRow("sceptre") << kPoe2SupportedSkill << "Rattling Sceptre"
                             << "Skeletal Warrior";
}

// N44: the skill a weapon or shield grants is the first of `skills`, with no
// id and no place, and is sent again in the item that grants it.
void PayloadsTest::poe2GrantedSkillHasNoIdAndIsSentTwice()
{
    QFETCH(QString, scene);
    QFETCH(QString, host);
    QFETCH(QString, skill);

    const std::optional<poe::Character> read = sceneCharacter(scene);
    QVERIFY2(read, kNoCharacter);
    const poe::Character &character = *read;
    const std::vector<poe::Item> &skills = *character.skills;
    QVERIFY(!skills.empty());
    const poe::Item &granted = skills.front();
    QCOMPARE(granted.typeLine, skill);
    QCOMPARE(granted.frameTypeId, QString("Gem"));
    QVERIFY(!granted.id);
    QVERIFY(!granted.x && !granted.y && !granted.inventoryId);
    // Every other skill is a gem of the character's own, with an id.
    for (size_t i = 1; i < skills.size(); ++i) {
        QVERIFY2(skills[i].id, qPrintable(skills[i].typeLine));
        QCOMPARE(skills[i].inventoryId, std::optional<QString>("SkillSlots"));
    }

    const poe::Item *grants = itemOfType(*character.equipment, host);
    QVERIFY(grants && grants->id);
    QVERIFY(grants->sockets && grants->sockets->empty());
    QVERIFY(grants->socketedItems);
    QCOMPARE(grants->socketedItems->size(), size_t(1));
    const poe::Item &socketed = grants->socketedItems->front();
    QCOMPARE(socketed.typeLine, skill);
    QVERIFY(!socketed.id && !socketed.socket);

    // What the types cannot tell apart: the copy in `skills` carries `x`,
    // `y` and `inventoryId` as null, the copy in the item does not carry
    // them, and nothing else differs. The item says what it grants.
    const QJsonObject reply = sceneObject(scene);
    QJsonObject first = reply["skills"].toArray().first().toObject();
    const QJsonObject item = itemOfType(reply["equipment"].toArray(), host);
    const QJsonObject copy = item["socketedItems"].toArray().first().toObject();
    QVERIFY(!copy.isEmpty());
    for (const char *key : {"x", "y", "inventoryId"}) {
        QVERIFY2(first.contains(key) && first.value(key).isNull(), key);
        QVERIFY2(!copy.contains(key), key);
        first.remove(key);
    }
    QCOMPARE(first, copy);
    QCOMPARE(item["grantedSkills"].toArray().size(), 1);
}

// N44: a support socketed in a granted skill has no id, in either copy. The
// supports of the character's own gems have one.
void PayloadsTest::poe2SupportOfAGrantedSkillHasNoIdEither()
{
    const std::optional<poe::Character> read = sceneCharacter(kPoe2SupportedSkill);
    QVERIFY2(read, kNoCharacter);
    const poe::Character &character = *read;
    const std::vector<poe::Item> &skills = *character.skills;
    QVERIFY(!skills.empty());

    const auto supportOf = [](const poe::Item &skill) -> const poe::Item * {
        const bool one = skill.socketedItems && skill.socketedItems->size() == 1;
        return one ? &skill.socketedItems->front() : nullptr;
    };
    const poe::Item *sceptre = itemOfType(*character.equipment, "Rattling Sceptre");
    QVERIFY(sceptre && sceptre->socketedItems && sceptre->socketedItems->size() == 1);
    for (const poe::Item *granted : {&skills.front(), &sceptre->socketedItems->front()}) {
        const poe::Item *support = supportOf(*granted);
        QVERIFY(support);
        QCOMPARE(support->typeLine, QString("Meat Shield I"));
        QCOMPARE(support->support, std::optional<bool>(true));
        QCOMPARE(support->socket, std::optional<unsigned>(0));
        QVERIFY(!support->id && !support->inventoryId);
    }

    int supports = 0;
    for (size_t i = 1; i < skills.size(); ++i) {
        QVERIFY(skills[i].socketedItems);
        for (const poe::Item &support : *skills[i].socketedItems) {
            QVERIFY2(support.id && support.socket, qPrintable(support.typeLine));
            QVERIFY(!support.inventoryId);
            ++supports;
        }
    }
    QCOMPARE(supports, 9);

    // The granted skill and its support, each twice, and no other item.
    const std::vector<const poe::Item *> all = itemsOf(character);
    QCOMPARE(std::ranges::count_if(all, [](const poe::Item *item) { return !item->id; }), 4);
}

void PayloadsTest::poe2RuneSitsInASocketOfItsOwnType_data()
{
    QTest::addColumn<QString>("scene");
    QTest::addColumn<QString>("host");
    QTest::addColumn<QString>("rune");
    QTest::newRow("boots") << kPoe2NullOverride << "Wrapped Sandals"
                           << "Lesser Desert Rune";
    QTest::newRow("focus") << kPoe2SupportedSkill << "Beryl Woven Focus of the Mage"
                           << "Desert Rune";
}

// N53: a socket is its group and its type, "rune" or "gem". A rune is an
// item with an id, socketed in the item whose mods it changes.
void PayloadsTest::poe2RuneSitsInASocketOfItsOwnType()
{
    QFETCH(QString, scene);
    QFETCH(QString, host);
    QFETCH(QString, rune);

    const std::optional<poe::Character> read = sceneCharacter(scene);
    QVERIFY2(read, kNoCharacter);
    const poe::Character &character = *read;
    const poe::Item *holder = itemOfType(*character.equipment, host);
    QVERIFY(holder && holder->sockets && holder->socketedItems);
    QCOMPARE(holder->sockets->size(), size_t(1));
    QCOMPARE(holder->sockets->front().group, 0u);
    QCOMPARE(holder->sockets->front().type, std::optional<QString>("rune"));
    QCOMPARE(holder->socketedItems->size(), size_t(1));
    const poe::Item &socketed = holder->socketedItems->front();
    QCOMPARE(socketed.typeLine, rune);
    QCOMPARE(socketed.frameTypeId, QString("Currency"));
    QVERIFY(socketed.id);
    QCOMPARE(socketed.socket, std::optional<unsigned>(0));

    // Every socket of the character is a rune's or a gem's, and has nothing
    // of a Path of Exile 1 socket; a gem's two are where its supports go.
    int runes = 0;
    int gems = 0;
    for (const poe::Item *item : itemsOf(character)) {
        if (!item->sockets) {
            continue;
        }
        for (const poe::ItemSocket &socket : *item->sockets) {
            QVERIFY(!socket.attr && !socket.sColour && !socket.item);
            QVERIFY(socket.type);
            if (*socket.type == "rune") {
                ++runes;
            } else {
                QCOMPARE(*socket.type, QString("gem"));
                QCOMPARE(item->frameTypeId, QString("Gem"));
                ++gems;
            }
        }
    }
    QCOMPARE(runes, 1);
    QVERIFY(gems > 0 && gems % 2 == 0);

    // The item's mods from the rune are strings (the types take an object
    // too), and the types skip two keys of the rune, one of them its own
    // list of what it gives each kind of item.
    const QJsonObject item = itemOfType(sceneObject(scene)["equipment"].toArray(), host);
    QVERIFY(item["runeMods"].toArray().first().isString());
    const QJsonObject socketed_rune = item["socketedItems"].toArray().first().toObject();
    QVERIFY(socketed_rune["bondedMods"].toArray().first().isString());
    QVERIFY(socketed_rune["socketedIcon"].isString());
}

// N54: `forgemarked` is a key of three items and a flag of the first explicit
// mod of each, beside `fractured` both times, and of nothing else.
void PayloadsTest::poe2ForgemarkedIsOnTheItemAndOnItsFirstExplicitMod()
{
    const QJsonArray equipment = sceneObject(kPoe2NullOverride)["equipment"].toArray();
    QStringList marked;
    for (const QJsonValue &item : equipment) {
        const QJsonArray mods = item["explicitMods"].toArray();
        if (!item.toObject().contains("forgemarked")) {
            QVERIFY(!item.toObject().contains("fractured"));
            for (const QJsonValue &mod : mods) {
                QVERIFY(!mod.toObject().contains("flags"));
            }
            continue;
        }
        marked << item["typeLine"].toString();
        QCOMPARE(item["forgemarked"], QJsonValue(true));
        QCOMPARE(item["fractured"], QJsonValue(true));
        QVERIFY(!mods.isEmpty());
        QCOMPARE(mods.first()["flags"].toObject(),
                 QJsonObject({{"fractured", true}, {"forgemarked", true}}));
        for (qsizetype i = 1; i < mods.size(); ++i) {
            QVERIFY(!mods[i].toObject().contains("flags"));
        }
    }
    QCOMPARE(marked,
             QStringList({"Wrapped Sandals", "Ruinous Withered Wand of Talent", "Silk Robe"}));

    // The application knows the line as a fractured one and no more.
    const std::optional<poe::Character> read = sceneCharacter(kPoe2NullOverride);
    QVERIFY2(read, kNoCharacter);
    const poe::Character &character = *read;
    const poe::Item *boots = itemOfType(*character.equipment, "Wrapped Sandals");
    QVERIFY(boots && boots->explicitMods && !boots->explicitMods->empty());
    QCOMPARE(boots->fractured, std::optional<bool>(true));
    const auto &flags = boots->explicitMods->front().flags;
    QVERIFY(flags);
    QCOMPARE(flags->fractured, std::optional<bool>(true));
}

// N52: a skill that needs a weapon says which, in `weaponRequirements`, a key
// the types skip. The granted skill says it in both of its copies.
void PayloadsTest::poe2SkillsNameTheWeaponsTheyNeed()
{
    const QJsonObject reply = sceneObject(kPoe2GrantedSkill);
    const QJsonArray skills = reply["skills"].toArray();
    QCOMPARE(skills.size(), 3);
    QStringList needs;
    for (const QJsonValue &skill : skills) {
        QStringList weapons;
        for (const QJsonValue &requirement : skill["weaponRequirements"].toArray()) {
            QCOMPARE(requirement["name"], QJsonValue(""));
            weapons << requirement["values"][0][0].toString();
        }
        needs << skill["typeLine"].toString() + ": " + weapons.join(", ");
    }
    QCOMPARE(needs,
             QStringList({"Raise Shield: [ArmouredShield|Armoured Shield]",
                          "Boneshatter: [Mace|One Hand Mace], [Mace|Two Hand Mace]",
                          "Rolling Slam: [Mace|One Hand Mace], [Mace|Two Hand Mace]"}));

    const QJsonObject shield = itemOfType(reply["equipment"].toArray(), "Splintered Tower Shield");
    const QJsonValue copy = shield["socketedItems"][0];
    QCOMPARE(copy["weaponRequirements"], skills[0]["weaponRequirements"]);
    QVERIFY(copy["weaponRequirements"].isArray());
}

void PayloadsTest::websiteStashIndexHasNoUnmodelledKey_data()
{
    QTest::addColumn<QString>("file");
    for (const QString &name : websiteStashIndexReplies()) {
        QTest::newRow(qPrintable(name)) << name;
    }
}

void PayloadsTest::websiteStashIndexHasNoUnmodelledKey()
{
    QFETCH(QString, file);
    const QByteArray json = readFile(file);
    const std::string error = strictReadError<website_reply::StashIndex>(json);
    QVERIFY2(error.empty(), error.c_str());
    QVERIFY(json::readWebStashListWrapper(json).has_value());
}

// T24: the website numbers the tabs it lists from 0, without a gap, and lists
// no folder.
void PayloadsTest::websiteStashIndexNumbersItsTabsFromZeroWithNoFolder()
{
    const QByteArray scene = readScene("website-stash-index.json");

    const auto index = json::readWebStashListWrapper(scene);
    QVERIFY(index && index->tabs);
    QCOMPARE(index->tabs->size(), size_t(48));
    for (unsigned place = 0; place < index->tabs->size(); ++place) {
        QCOMPARE(index->tabs->at(place).i, place);
        QCOMPARE(index->tabs->at(place).id.size(), 64);
    }

    const QJsonObject sent = QJsonDocument::fromJson(scene).object();
    QCOMPARE(sent["numTabs"].toInt(), 48);
    for (const QJsonValue &tab : sent["tabs"].toArray()) {
        QVERIFY(tab["type"].isString());
        QVERIFY(tab["type"].toString() != "Folder");
    }
}

ACQ_TEST_GUILESS_MAIN(PayloadsTest)
#include "tst_payloads.moc"
