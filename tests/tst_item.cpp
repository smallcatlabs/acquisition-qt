// SPDX-License-Identifier: GPL-3.0-or-later

#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QTest>

#include <algorithm>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <thread>

#include "cruciblerecords.h"
#include "gamedata.h"
#include "item.h"
#include "itemsfromwire.h"
#include "logcapture.h"
#include "modcatalogue.h"
#include "modlinetable.h"
#include "modlist.h"
#include "modnamelist.h"
#include "modtable.h"
#include "pseudomods.h"
#include "testfixtures.h"
#include "testsuite.h"
#include "util/json_readers.h"
#include "util/text.h"

// Item is built once from a wire item; these tests pin what its constructor
// derives from the game's own formats.
class ItemTest : public QObject
{
    Q_OBJECT

private slots:
    void matchModGivesNothingOnMismatch();
    // #1003: what a line says, apart from the item it is on.
    void aModLineIsReadForWhatItSays_data();
    void aModLineIsReadForWhatItSays();
    // #1003: what many items have in common is held once: their texts, and
    // in a table of their own their mod lines.
    void aTextThatItemsRepeatIsHeldOnce();
    void aPropertyLineIsHeldOnce();
    void aStacksCountIsTheItemsOwn();
    void aCountThatWouldNotReadBackStaysAsSent();
    void aModLineIsHeldOnce();
    void aLineWhoseReadingsDisagreeKeepsBoth();
    void aNameIsOneKeyWhateverItsCaseOrItsSource();
    void twoThreadsGiveTheItemsOneThreadGives();
    void anItemOutlivesItsGameData();
    void md5OfATextNeverChanges_data();
    void md5OfATextNeverChanges();
    void ignoredFirstFormatStillSubstitutesTheRest();
    void vestigialAndDesecratedModsAreKept();
    void itemsShareTheirLines();
    void pathOfBuildingTakesNoItemOfPathOfExile2();
    void aWordTheGameDoesNotUseStaysInTheName();
    // #669: the tier of such a map.
    void aBlightedMapHasTheTierInItsName();
    void aCapturedBeastIsOfTheApplicationsOwnClass();
    void pathOfBuildingClassesMatchGameData();
    // #551: the affix side of a rare-only mod, and no side without the mods.
    void copiedTextNamesTheSideOfARareOnlyMod();
    void copiedTextNamesNoSideWithoutTheMods();
    void copiedTextHasNoRarityForAFrameWithoutOne();
    // #675: the lines of a crucible tree's allocated nodes.
    void scourgeLinesFeedThePseudoMods();
    void theModsFilterOffersTheNameOfACrucibleLine();
    void pseudoModNeedsAValue();
    // #391: the game's [id|text] markup.
    void markupInAModNameIsReadAsItsText();
    // #420: the bare [word] form.
    void bareBracketsAreReadAsTheirWord();
    void aCardsRewardIsReadWithoutItsTag();
    // #429: lines that fit no mod name of the game data.
    void aLineWithoutTextHasNoName();
    void ownTextNamesAreKnownToTheItem();
    void ownTextNamesJoinTheModList();
    void modNameListsAreTheirOwn();
    void sourcedNamesComeAfterPlainOnes();
    void aSourcedNameIsKnownByItsPlainName();
    // #541: what the Mods filter offers for what is typed.
    void modNameMatchesHoldTheTextOrItsWords();
    void pseudoModsAreFoundByTheirKind();
    void modNameMatchesRankWordStartsThenShortNames();
    void modNameMatchesRankNamesOfMoreItemsFirst();
    void modNameCountTakesCaseTwinsAsOneName();
    void modNameListHoldsCaseTwinsOnce();
    void caseTwinLinesAreOneMod();
    // #430, ruling 7, in place of #419's list.
    void placeholderForANameGivesNoModName();
    // #560: a report that can repeat for every item.
    void aRepeatedReportIsAtWarningOnceAndThenAtDebug();
    void everyOccurrenceIsAtWarningWhileAskedFor();
    // #668: fractured and crafted together are not reported.
    void aLineCraftedAndFracturedIsReportedOnlyWithMore();
};

// Real RePoE game data, whole entries cut from its files (see
// tests/fixtures/repoe/README.md). The excerpt cut for the sample of replies
// is cut again with the sample, so a test that needs an entry reads it here
// (the payloads_boundary test).
static QByteArray readRepoeFixture(const char *name)
{
    const QString path = QFINDTESTDATA(QString("fixtures/repoe/%1").arg(name));
    QFile file(path);
    if (path.isEmpty() || !file.open(QIODevice::ReadOnly)) {
        qFatal("missing RePoE fixture %s", name);
    }
    return file.readAll();
}

static std::shared_ptr<const GameData> realStatTranslations()
{
    return GameData::Build({.stat_translations = {readRepoeFixture("stat_translations.json")}});
}

// Game data of these stat translations alone.
static std::shared_ptr<const GameData> statTranslations(const char *json)
{
    return GameData::Build({.stat_translations = {json}});
}

// The fixture shape of tst_filters.cpp's makeFilterItem: a minimal wire item
// with extra JSON appended, built from `gameData`.
static std::shared_ptr<Item> makeItem(const GameData &gameData,
                                      const QString &id,
                                      const QString &extraJson)
{
    const QByteArray json = QString(R"json({
        "baseType": "Leather Belt",
        "frameType": 2,
        "frameTypeId": "Rare",
        "h": 1,
        "icon": "https://web.poecdn.com/image/test.png",
        "id": "%1",
        "identified": true,
        "ilvl": 84,
        "name": "Test Item",
        "typeLine": "Leather Belt",
        "verified": false,
        "w": 2,
        "x": 0,
        "y": 0%2
    })json")
                                .arg(id, extraJson)
                                .toUtf8();
    return std::make_shared<Item>(makeTestItem(gameData, json.constData(), makeTestStashLocation()));
}

// The same, built from no game data.
static std::shared_ptr<Item> makeItem(const QString &id, const QString &extraJson)
{
    return makeItem(emptyGameData(), id, extraJson);
}

// #229: a line that does not fit the template has no value, not a partial one.
void ItemTest::matchModGivesNothingOnMismatch()
{
    QCOMPARE(ModCatalogue::MatchMod(u"+#% to Fire Resistance", u"+12% to Cold Resistance"),
             std::nullopt);
    // It fits up to the template's end and then runs on.
    QCOMPARE(ModCatalogue::MatchMod(u"+# to maximum Life", u"+80 to maximum Life and Mana"),
             std::nullopt);
    // It ends before the template does.
    QCOMPARE(ModCatalogue::MatchMod(u"+# to maximum Life", u"+80 to maximum"), std::nullopt);

    // #265: a mod with no number has no value to average, and has 0, not the
    // NaN of a division by a zero count.
    QCOMPARE(ModCatalogue::MatchMod(u"Cannot be Frozen", u"Cannot be Frozen"), ModNumbers{});
    QCOMPARE(MeanOf({}), 0.0);
}

// #1003: a line is read into the mod it is of and the numbers it has, and all
// it adds to a mod table follows from that. The lines are written as the
// samples of replies have them; which of them the game data does not know is
// a matter of the excerpt read here.
void ItemTest::aModLineIsReadForWhatItSays_data()
{
    QTest::addColumn<QString>("line");
    QTest::addColumn<bool>("filed");  // whether the item files a line the game data does not know
    QTest::addColumn<QString>("mod"); // null for none
    QTest::addColumn<bool>("known");
    QTest::addColumn<ModNumbers>("numbers");
    QTest::addColumn<QString>("summed"); // null for none
    QTest::addColumn<ModTable>("table");

    const QString none;
    QTest::newRow("one number, which feeds totals")
        << "-22% to Lightning Resistance" << true << "+#% to Lightning Resistance" << true
        << ModNumbers{-22.0} << none
        << ModTable{{"+#% to Lightning Resistance", -22.0},
                    {"+#% total to Lightning Resistance", -22.0},
                    {"+#% total Elemental Resistance", -22.0},
                    {"+#% total Resistance", -22.0}};
    QTest::newRow("a range") << "Adds 10 to 21 Fire Damage" << true << "Adds # to # Fire Damage"
                             << true << ModNumbers{10.0, 21.0} << none
                             << ModTable{{"Adds # to # Fire Damage", 15.5},
                                         {"pseudo Adds # to # Fire Damage to Attacks", 15.5},
                                         {"Adds # to # Elemental Damage to Attacks", 15.5},
                                         {"Adds # to # Damage to Attacks", 15.5}};
    QTest::newRow("no number") << "Cannot be Frozen" << true << "Cannot be Frozen" << true
                               << ModNumbers{} << none << ModTable{{"Cannot be Frozen", 0.0}};
    QTest::newRow("a number of the mod's own")
        << "50% chance to Trigger Socketed Spell on Kill, with a 0.5 second Cooldown" << true
        << "#% chance to Trigger Socketed Spell on Kill, with a 0.5 second Cooldown" << true
        << ModNumbers{50.0} << none
        << ModTable{
               {"#% chance to Trigger Socketed Spell on Kill, with a 0.5 second Cooldown", 50.0}};
    // The line is read as it is written; that its mod is another one below
    // zero is known of the mod (GameData::NegatedNameOf).
    QTest::newRow("a negated form") << "15% reduced Attack Speed" << true
                                    << "#% reduced Attack Speed" << true << ModNumbers{15.0} << none
                                    << ModTable{{"#% reduced Attack Speed", 15.0},
                                                {"#% increased Attack Speed", -15.0},
                                                {"+#% total Attack Speed", -15.0}};

    const QString unknown = "Players have -10% to all maximum Resistances";
    const QString own_text = "Players have -#% to all maximum Resistances";
    QTest::newRow("unknown, and filed") << unknown << true << own_text << false << ModNumbers{10.0}
                                        << none << ModTable{{own_text, 10.0}};
    QTest::newRow("unknown, and dropped")
        << unknown << false << none << false << ModNumbers{} << none << ModTable{};

    // A pseudo-mod sums this one, whether or not it has a name of its own.
    const QString rarity = "#% increased Rarity of Items found";
    QTest::newRow("unknown, filed, and feeds a total")
        << "9% increased Rarity of Items found" << true << rarity << false << ModNumbers{9.0}
        << rarity << ModTable{{rarity, 9.0}, {"pseudo #% increased Rarity of Items found", 9.0}};
    QTest::newRow("unknown, dropped, and feeds a total")
        << "9% increased Rarity of Items found" << false << none << false << ModNumbers{} << rarity
        << ModTable{{"pseudo #% increased Rarity of Items found", 9.0}};
}

void ItemTest::aModLineIsReadForWhatItSays()
{
    QFETCH(QString, line);
    QFETCH(bool, filed);
    QFETCH(QString, mod);
    QFETCH(ModNumbers, numbers);
    QFETCH(QString, summed);
    const auto data = realStatTranslations();
    const UnnamedLine unnamed = filed ? UnnamedLine::FiledUnderItsText : UnnamedLine::Dropped;

    const ModReading reading = ReadModLine(*data, line, unnamed);
    QCOMPARE(reading.mod.has_value(), !mod.isNull());
    if (reading.mod) {
        QCOMPARE(reading.mod->name, mod);
        QCOMPARE(reading.mod->numbers, numbers);
    }
    QTEST(reading.is_known, "known");
    QCOMPARE(reading.summed.has_value(), !summed.isNull());
    if (reading.summed) {
        QCOMPARE(reading.summed->name, summed);
        QCOMPARE(reading.summed->numbers, ModNumbers{9.0});
    }

    ModTable table;
    AddModToTable(*data, line, table, unnamed);
    QTEST(table, "table");

    // The table of all lines says the same of it.
    const ModLineTable::LineId id = data->mod_lines()->idOf(*data, line, unnamed);
    QTEST(modTableOf(*data->mod_lines(), id), "table");
    QCOMPARE(data->mod_lines()->text(id), line);
}

// A line has one record however often it is seen. One the game data does not
// know has two: for the items that file it under its own text, and for those
// that do not. Its text stays where it is while the table grows.
void ItemTest::aModLineIsHeldOnce()
{
    constexpr UnnamedLine filed = UnnamedLine::FiledUnderItsText;
    constexpr UnnamedLine dropped = UnnamedLine::Dropped;
    const auto data = realStatTranslations();
    ModLineTable &lines = *data->mod_lines();

    const auto known = lines.idOf(*data, "+52 to maximum Life", filed);
    QCOMPARE(lines.idOf(*data, "+52 to maximum Life", filed), known);
    QCOMPARE(lines.idOf(*data, "+52 to maximum Life", dropped), known);
    const auto unknown = lines.idOf(*data, "9% reduced Hiring Fee", filed);
    QCOMPARE(lines.idOf(*data, "9% reduced Hiring Fee", filed), unknown);
    QVERIFY(lines.idOf(*data, "9% reduced Hiring Fee", dropped) != unknown);
    QCOMPARE(lines.read().lineCount(), size_t(3));

    const QString *text = &lines.text(known);
    for (int value = 0; value < 5000; ++value) {
        const QString line = QString("+%1 to maximum Mana").arg(value);
        QCOMPARE(lines.text(lines.idOf(*data, line, filed)), line);
    }
    QCOMPARE(&lines.text(known), text);
    QCOMPARE(*text, QString("+52 to maximum Life"));
    QCOMPARE(lines.read().lineCount(), size_t(5003));
    // Five thousand lines of one mod have one template.
    QVERIFY(lines.read().templateCount() < 10);
}

// The rule for a line's own text and the rule for the totals read this line's
// number differently, and each keeps its own.
void ItemTest::aLineWhoseReadingsDisagreeKeepsBoth()
{
    const auto data = GameData::Build({});
    const QString line = "+.5% to Cold Resistance";
    ModLineTable &lines = *data->mod_lines();

    const ModTable totals = {{"+#% total to Cold Resistance", 0.5},
                             {"+#% total Elemental Resistance", 0.5},
                             {"+#% total Resistance", 0.5}};
    ModTable filed = totals;
    filed.emplace("+.#% to Cold Resistance", 5.0);
    QCOMPARE(modTableOf(lines, lines.idOf(*data, line, UnnamedLine::FiledUnderItsText)), filed);
    QCOMPARE(modTableOf(lines, lines.idOf(*data, line, UnnamedLine::Dropped)), totals);
}

// Two spellings of a name are one key, and so are a name that begins with
// the word of a source and the rest of it under that source. A name no line
// adds to has none.
void ItemTest::aNameIsOneKeyWhateverItsCaseOrItsSource()
{
    const auto data = GameData::Build({});
    ModLineTable &lines = *data->mod_lines();
    const auto key_of = [&lines](const QString &name) {
        const auto asked = lines.read().find(name);
        return asked ? std::optional(asked->key) : std::nullopt;
    };
    lines.idOf(*data, "9% reduced Hiring Fee", UnnamedLine::FiledUnderItsText);
    lines.idOf(*data, "9% Reduced hiring fee", UnnamedLine::FiledUnderItsText);
    lines.idOf(*data, "Implicit Nonsense of Hats", UnnamedLine::FiledUnderItsText);

    QVERIFY(key_of("#% reduced Hiring Fee").has_value());
    QCOMPARE(key_of("#% REDUCED Hiring Fee"), key_of("#% reduced Hiring Fee"));
    QVERIFY(key_of("explicit #% reduced Hiring Fee").has_value());
    QVERIFY(key_of("explicit #% reduced Hiring Fee") != key_of("#% reduced Hiring Fee"));
    QVERIFY(key_of("crafted #% reduced Hiring Fee") != key_of("explicit #% reduced Hiring Fee"));
    QVERIFY(key_of("Implicit Nonsense of Hats").has_value());
    QVERIFY(key_of("Implicit Nonsense of Hats") != key_of("Nonsense of Hats"));
    const auto sourced = key_of("Implicit Nonsense of Hats");
    QCOMPARE(lines.read().foldedText(*sourced), QString("implicit nonsense of hats"));
    QCOMPARE(key_of("#% increased Hiring Fee"), std::nullopt);
    QCOMPARE(key_of("scourge #% reduced Hiring Fee"), std::nullopt);
    QCOMPARE(key_of(""), std::nullopt);
}

// The start-up load and a refresh can build items at once, of one game data.
// The items are those one thread builds: the same lines with the same
// sources, each adding the same. The ids are not, since they are the order
// the lines were first seen in.
void ItemTest::twoThreadsGiveTheItemsOneThreadGives()
{
    constexpr int kItems = 400;
    // Lines the game data knows and does not know, some on every item and
    // some on a few, so that each thread meets lines the other put in.
    const auto build = [](const GameData &data) {
        Items items;
        for (int n = 0; n < kItems; ++n) {
            items.push_back(makeItem(data,
                                     QString("item-%1").arg(n),
                                     QString(R"json(,
                "implicitMods": [{"description": "+%1 to maximum Life"}],
                "explicitMods": [{"description": "Adds %1 to %2 Fire Damage"},
                                 {"description": "%1% increased Rarity of Items found"},
                                 {"description": "%3% reduced Attack Speed"},
                                 {"description": "%3% reduced Hiring Fee",
                                  "flags": {"crafted": true}}]
            )json")
                                         .arg(n)
                                         .arg(n + 7)
                                         .arg(n % 11)));
        }
        return items;
    };
    const auto said_of = [](const Items &items) {
        QStringList said;
        for (const auto &item : items) {
            for (const ItemModLine &line : item->mod_lines()) {
                said << item->mod_line_table()->text(line.id)
                            + QString(" | %1 %2").arg(int(line.section)).arg(line.sources);
                const ModTable added = modTableOf(*item->mod_line_table(), line.id);
                for (const auto &[name, value] : std::map(added.begin(), added.end())) {
                    said << QString("  %1 = %2").arg(name).arg(value, 0, 'g', 17);
                }
            }
        }
        return said;
    };
    const auto alone = realStatTranslations();
    const QStringList expected = said_of(build(*alone));
    QCOMPARE(expected.filter(" | ").size(), kItems * 5);

    const auto shared = realStatTranslations();
    Items one;
    Items other;
    {
        const std::jthread first([&] { one = build(*shared); });
        const std::jthread second([&] { other = build(*shared); });
    }
    QCOMPARE(said_of(one), expected);
    QCOMPARE(said_of(other), expected);
    QCOMPARE(shared->mod_lines()->read().lineCount(), alone->mod_lines()->read().lineCount());
}

// An item shares the table its lines are in, so its texts are there when the
// game data it was built from is not.
void ItemTest::anItemOutlivesItsGameData()
{
    auto data = realStatTranslations();
    const auto item = makeItem(*data, "survivor", R"json(,
        "explicitMods": [{"description": "+80 to maximum Life"}]
    )json");
    data.reset();
    QCOMPARE(textsOf(item->text_mods(ModSection::Explicit)),
             std::vector<QString>{"+80 to maximum Life"});
}

// The hash names the files of the image cache and is stored for the shop last
// posted, so for one text it is the same in every version.
void ItemTest::md5OfATextNeverChanges_data()
{
    QTest::addColumn<QString>("text");
    QTest::addColumn<QString>("hash");
    QTest::newRow("null") << QString() << "d41d8cd98f00b204e9800998ecf8427e";
    QTest::newRow("empty") << "" << "d41d8cd98f00b204e9800998ecf8427e";
    QTest::newRow("ascii") << "|" << "b99834bc19bbad24580b3adfa04fb947";
    QTest::newRow("two bytes") << "é" << "66ddcd97cfdeabb2f6fb8a999b4bc76f";
    QTest::newRow("up to four bytes") << "Größe ñ 日本 😀" << "adf7ecdbe105b8a0a4df2fcd7b0128b6";
    // Read up to the NUL: the hash of "a".
    QTest::newRow("embedded NUL") << QString::fromUtf8("a\0b", 3)
                                  << "0cc175b9c0f1b6a831c399e269772661";
}

void ItemTest::md5OfATextNeverChanges()
{
    QFETCH(QString, text);
    QTEST(Util::Md5(text), "hash");
}

// #265: a translation whose first stat is not displayed ("ignore") still
// shows the others. Their placeholders become "#" like any other; they were
// left as a literal "{1}", which no item line can match. The line that
// reaches the name is an item case (tests/fixtures/items).
void ItemTest::ignoredFirstFormatStillSubstitutesTheRest()
{
    const auto data = realStatTranslations();

    const QStringList &names = data->mod_names();
    QVERIFY(names.contains("Projectiles have #% chance to Return to you"));
    QVERIFY(!names.contains("Projectiles have {1}% chance to Return to you"));
    QVERIFY(names.contains("Projectiles Return to you"));
}

// #266: a mod flagged desecrated stays in the section of the array it
// arrived in, and is searchable there. A mod flagged vestigial is kept in a
// section of its own. Both were dropped.
// #360: a vestigial line applies to the item, so it counts like any other
// line (trade-ground-truth T35). The lines here are written by hand: no
// captured stash reply has one.
void ItemTest::vestigialAndDesecratedModsAreKept()
{
    const auto data = realStatTranslations();

    const auto item = makeItem(*data, "flagged", R"json(,
        "implicitMods": [
            {"description": "+30 to maximum Life", "flags": {"vestigial": true}},
            {"description": "+12 to maximum Life", "flags": {"desecrated": true}}
        ],
        "explicitMods": [
            {"description": "+80 to maximum Life", "flags": {"desecrated": true}},
            {"description": "+5 to maximum Life", "flags": {"vestigial": true}},
            {"description": "0.26% of Physical Attack Damage Leeched as Life"}
        ]
    )json");

    // Vestigial lines are shown in a section of their own and counted.
    QCOMPARE(textsOf(item->text_mods(ModSection::Implicit)),
             (std::vector<QString>{"+12 to maximum Life"}));
    QCOMPARE(textsOf(item->text_mods(ModSection::Explicit)),
             (std::vector<QString>{"+80 to maximum Life",
                                   "0.26% of Physical Attack Damage Leeched as Life"}));
    QCOMPARE(textsOf(item->text_mods(ModSection::Vestigial)),
             (std::vector<QString>{"+30 to maximum Life", "+5 to maximum Life"}));
    QCOMPARE(modTableOf(*item).at("+# to maximum Life"), 127.0);

    const QString copied = item->GameText();
    // The lines go with the implicits, where the game documents the flag,
    // under the game's header for them.
    QVERIFY2(copied.contains("\n--------\n"
                             "{ Implicit Modifier }\n+12 to maximum Life\n"
                             "{ Vestigial Implicit Modifier }\n+30 to maximum Life\n"
                             "{ Vestigial Implicit Modifier }\n+5 to maximum Life\n"
                             "--------\n"
                             "{ Explicit Modifier }\n+80 to maximum Life\n"
                             "{ Explicit Modifier }\n0.26% of Physical"),
             qPrintable(copied));
}

// The names a stat can have: its own, and one for each source.
static QStringList withEverySource(const QString &name)
{
    return {name,
            "explicit " + name,
            "implicit " + name,
            "crafted " + name,
            "fractured " + name,
            "enchant " + name};
}

// A hundred thousand items have the same few thousand lines, so two items
// with one line hold the same id of it, and its text is one string.
void ItemTest::itemsShareTheirLines()
{
    const auto data = realStatTranslations();
    const auto item = [&data](const QString &id) {
        return makeItem(*data, id, R"json(,
            "explicitMods": [
                {"description": "+80 to maximum Life"},
                {"description": "25% chance to Trigger Level 20 Animate Weapon on Kill"}
            ]
        )json");
    };
    const auto one = item("one");
    const auto other = item("other");
    QCOMPARE(one->mod_lines().size(), size_t(2));
    QCOMPARE(other->mod_lines().size(), size_t(2));
    for (size_t n = 0; n < 2; ++n) {
        QCOMPARE(other->mod_lines()[n].id, one->mod_lines()[n].id);
        QCOMPARE(&other->text_mods(ModSection::Explicit)[n],
                 &one->text_mods(ModSection::Explicit)[n]);
    }
    QVERIFY(one->mod_lines()[0].id != one->mod_lines()[1].id);
}

// #391: a stat translation that carries the game's [id|text] markup itself.
// The mod's name is its text in the list the mods filter offers; the line
// that reaches the name, and markup in a mod line and in a property's name,
// are item cases (tests/fixtures/items).
void ItemTest::markupInAModNameIsReadAsItsText()
{
    const auto data = realStatTranslations();

    QVERIFY(data->mod_names().contains(
        "Rare Monsters have Elemental Thorns reflecting # Elemental Damage"));
    for (const QString &offered : data->mod_names()) {
        QVERIFY2(!offered.contains("|"), qPrintable(offered));
    }
}

// #420: a bracket without the bar is the game's markup too ("[Onslaught]";
// 159 mod names of game data 3.30.0.2.2 carry one, and replies send it in
// mod lines). It is read as its word in a mod name and in a mod line alike,
// so the two still agree; two such lines are an item case
// (tests/fixtures/items). "[DNT]", which 68 mod names begin with, is not
// markup and stays.
void ItemTest::bareBracketsAreReadAsTheirWord()
{
    // The string is one #420 quotes from game data 3.30.0.2.2.
    const auto data = statTranslations(R"json([
        {"English":[{"format":["#"],"string":"You gain [Onslaught] for {0} seconds on Kill"}]}
    ])json");

    QVERIFY(data->mod_names().contains("You gain Onslaught for # seconds on Kill"));
    for (const QString &offered : data->mod_names()) {
        QVERIFY2(!offered.contains("[Onslaught]"), qPrintable(offered));
    }

    QCOMPARE(Util::WithoutMarkup("[DNT] You gain [Onslaught] for {0} seconds on Kill"),
             QString("[DNT] You gain Onslaught for {0} seconds on Kill"));
    // No line seen so far has both kinds, so this one is put together from
    // two that were: the bar's markup goes and "[DNT]" stays.
    QCOMPARE(Util::WithoutMarkup("[DNT] Allocates [additional_spectre278|Death Attunement]"),
             QString("[DNT] Allocates Death Attunement"));
    // Two in one line, and one whose id has colons in it.
    QCOMPARE(Util::WithoutMarkup("[ThreadInfoBreach|Threads] of [FeastOfFlesh::15|Feast of Flesh]"),
             QString("Threads of Feast of Flesh"));
}

// A minimal wire item of one frame type, with extra JSON appended.
static std::shared_ptr<Item> makeItemOfFrame(const GameData &gameData,
                                             const QString &id,
                                             poe::FrameType frame,
                                             const QString &extraJson)
{
    const QByteArray json = QString(R"json({
        "baseType": "Test Item",
        "frameType": %2,
        "h": 1,
        "icon": "https://web.poecdn.com/image/test.png",
        "id": "%1",
        "identified": true,
        "ilvl": 84,
        "name": "",
        "typeLine": "Test Item",
        "verified": false,
        "w": 1,
        "x": 0,
        "y": 0%3
    })json")
                                .arg(id)
                                .arg(static_cast<unsigned>(frame))
                                .arg(extraJson)
                                .toUtf8();
    return std::make_shared<Item>(makeTestItem(gameData, json.constData(), makeTestStashLocation()));
}

// #859: a divination card's reward has the game's colour tag around it. The
// lines are those of The Tower and The Wilted Rose.
void ItemTest::aCardsRewardIsReadWithoutItsTag()
{
    const auto data = realStatTranslations();

    const auto tower = makeItemOfFrame(*data, "tower", poe::FrameType::DivinationCard, R"json(,
        "explicitMods": [{"description": "<uniqueitem>{Staff}"}]
    )json");
    QCOMPARE(textsOf(tower->text_mods(ModSection::Explicit)), std::vector<QString>{"Staff"});

    const auto rose = makeItemOfFrame(*data, "rose", poe::FrameType::DivinationCard, R"json(,
        "explicitMods": [{"description": "<gemitem>{Level 21 Aura Gem}\r\n<corrupted>{Corrupted}"}]
    )json");
    QCOMPARE(textsOf(rose->text_mods(ModSection::Explicit)),
             std::vector<QString>{"Level 21 Aura Gem\r\nCorrupted"});

    // Put together, not seen in a reply: a tag with a number, one in another,
    // and text outside them.
    QCOMPARE(Util::WithoutTags("<size:27>{<uniqueitem>{Staff}}"), QString("Staff"));
    QCOMPARE(Util::WithoutTags("<default>{Item Level:} <normal>{100}"), QString("Item Level: 100"));
    // Braces without a tag, and a tag without its end, stay as they are.
    QCOMPARE(Util::WithoutTags("Level {0}"), QString("Level {0}"));
    QCOMPARE(Util::WithoutTags("<uniqueitem>{Staff"), QString("<uniqueitem>{Staff"));
}

// #429: two essences in the payload corpus carry a mod line with no text.
// Such a line has no name to be filed under.
void ItemTest::aLineWithoutTextHasNoName()
{
    const auto data = realStatTranslations();

    ModTable table;
    AddModToTable(*data, "", table, UnnamedLine::FiledUnderItsText);
    AddModToTable(*data, " ", table, UnnamedLine::FiledUnderItsText);
    QVERIFY(table.empty());
}

// The item of the case lines-no-mod-name-fits.json (tests/fixtures/items):
// four lines filed under their own text and one under a mod name.
static std::shared_ptr<Item> makeItemWithUnnamedLines(const GameData &gameData, const QString &id)
{
    return makeItem(gameData, id, R"json(,
        "enchantMods": [
            "Allocates [totem_ranged_notable2670|Watchtowers]",
            "Added Small Passive Skills grant: 12% increased Totem Damage"
        ],
        "implicitMods": [{"description": "9% increased Rarity of Items found"}],
        "explicitMods": [
            {"description": "Players have -9% to all maximum Resistances"},
            {"description": "+14% to [PlayerItemRarity|Item Rarity]"}
        ]
    )json");
}

static const QStringList kOwnTextNames = {
    "#% increased Rarity of Items found",
    "Added Small Passive Skills grant: #% increased Totem Damage",
    "Allocates Watchtowers",
    "Players have -#% to all maximum Resistances",
};

// The names the same five lines have with their source.
static const QStringList kSourcedNames = {
    "enchant Added Small Passive Skills grant: #% increased Totem Damage",
    "enchant Allocates Watchtowers",
    "explicit +#% to Item Rarity",
    "explicit Players have -#% to all maximum Resistances",
    "implicit #% increased Rarity of Items found",
};

// The names an item gives a list that has none, sorted. Each name the tests
// ask of has an "e".
static QStringList ownNamesOf(const std::shared_ptr<Item> &item)
{
    ModNameList names;
    names.AddOwnTextNames({item});
    QStringList own = names.Matches("e", 1000);
    own.sort();
    return own;
}

// #429: an item gives the list of names those its lines add to that the game
// data does not have: a line's own text, and a name with a source. A mod
// name of the game data is not one, and a gem has none.
void ItemTest::ownTextNamesAreKnownToTheItem()
{
    const auto data = realStatTranslations();

    const auto item = makeItemWithUnnamedLines(*data, "own-text");
    QCOMPARE(ownNamesOf(item), kOwnTextNames + kSourcedNames);

    const auto gem = makeItemOfFrame(*data, "own-text-gem", poe::FrameType::Gem, R"json(,
        "explicitMods": [{"description": "Supported Skills deal 39% more Spell Damage"}]
    )json");
    QVERIFY(ownNamesOf(gem).isEmpty());
}

// #429: the Mods filter's list of names takes the own-text names of the
// items it is given, and the names with a source, each once. Loading the game data again starts the list
// over.
void ItemTest::ownTextNamesJoinTheModList()
{
    const auto data = realStatTranslations();
    ModNameList names;
    names.SetGameData(*data);
    const qsizetype before = names.size();
    QCOMPARE(before, data->mod_names().size());
    QVERIFY(names.contains("+#% to Item Rarity"));
    for (const QString &name : kOwnTextNames) {
        QVERIFY2(!names.contains(name), qPrintable(name));
    }

    const auto item = makeItemWithUnnamedLines(*data, "joins");
    names.AddOwnTextNames({item});
    QCOMPARE(names.size(), before + kOwnTextNames.size() + kSourcedNames.size());
    for (const QString &name : kOwnTextNames) {
        QVERIFY2(names.contains(name), qPrintable(name));
    }

    // The same names again, from the same item and from another: nothing new.
    names.AddOwnTextNames({item, makeItemWithUnnamedLines(*data, "joins-again")});
    QCOMPARE(names.size(), before + kOwnTextNames.size() + kSourcedNames.size());

    names.SetGameData(*data);
    QCOMPARE(names.size(), before);
    for (const QString &name : kOwnTextNames) {
        QVERIFY2(!names.contains(name), qPrintable(name));
    }
}

// #296: each list holds its own names. One that is given the game data and
// an item's own-text names leaves another, of other game data, as it was.
void ItemTest::modNameListsAreTheirOwn()
{
    const auto real = realStatTranslations();
    const auto other = statTranslations(R"json([
        {"English":[{"format":["+#"],"index_handlers":[[]],"string":"{0} to maximum Life"}]}
    ])json");
    ModNameList first;
    ModNameList second;
    first.SetGameData(*real);
    second.SetGameData(*other);
    const qsizetype secondBefore = second.size();
    QVERIFY(second.contains("+# to maximum Life"));
    QVERIFY(!second.contains("+#% to Item Rarity"));

    first.AddOwnTextNames({makeItemWithUnnamedLines(*real, "first-only")});
    const qsizetype firstAfter = first.size();
    QVERIFY(first.contains("+#% to Item Rarity"));
    for (const QString &name : kOwnTextNames) {
        QVERIFY2(first.contains(name), qPrintable(name));
        QVERIFY2(!second.contains(name), qPrintable(name));
    }
    QCOMPARE(second.size(), secondBefore);

    // And the other way round: the second list's own-text name stays its own.
    second.AddOwnTextNames({makeItem(*other, "second-only", R"json(,
        "explicitMods": [{"description": "9% reduced Hiring Fee"}]
    )json")});
    QVERIFY(second.contains("#% reduced Hiring Fee"));
    QVERIFY(!first.contains("#% reduced Hiring Fee"));
    QCOMPARE(first.size(), firstAfter);
}

// Names with a source are offered after all those without, however many items
// have them, so that they take no place from one; a source's word brings
// them up. One of the game's mods begins with such a word itself, and is a
// plain name.
void ItemTest::sourcedNamesComeAfterPlainOnes()
{
    const auto data = realStatTranslations();
    const auto item = [&data](const QString &id) {
        return makeItem(*data, id, R"json(,
            "implicitMods": [{"description": "+30 to maximum Life"},
                             {"description": "Implicit Modifiers Cannot Be Changed"}],
            "explicitMods": [{"description": "+80 to maximum Life"}]
        )json");
    };
    const Items items{item("one"), item("two")};
    ModNameList names;
    names.SetNames(
        {"+# to maximum Life", "#% increased maximum Life", "Implicit Modifiers Cannot Be Changed"});
    names.AddOwnTextNames(items);
    names.CountItems(items);

    QCOMPARE(names.Matches("maximum life", 50),
             QStringList({"+# to maximum Life",
                          "#% increased maximum Life",
                          "explicit +# to maximum Life",
                          "implicit +# to maximum Life"}));
    QCOMPARE(names.Matches("~impl max life", 50), QStringList({"implicit +# to maximum Life"}));
    QCOMPARE(names.Matches("implicit", 50),
             QStringList({"Implicit Modifiers Cannot Be Changed",
                          "implicit +# to maximum Life",
                          "implicit Implicit Modifiers Cannot Be Changed"}));
}

// A name with a source is a stat's name when the name after it is, also when
// no item has it: a search can come from elsewhere.
void ItemTest::aSourcedNameIsKnownByItsPlainName()
{
    ModNameList names;
    names.SetNames({"+# to maximum Life", "Implicit Modifiers Cannot Be Changed"});
    for (const QString &name : withEverySource("+# to maximum Life")) {
        QVERIFY2(names.contains(name), qPrintable(name));
    }
    QVERIFY(names.contains("Implicit +# To Maximum Life")); // whatever the case (#541)
    QVERIFY(names.contains("Implicit Modifiers Cannot Be Changed"));

    QVERIFY(!names.contains("Modifiers Cannot Be Changed"));
    QVERIFY(!names.contains("implicit Modifiers"));
    QVERIFY(!names.contains("implicit"));
    QVERIFY(!names.contains("implicit "));
    QVERIFY(!names.contains("scourge +# to maximum Life"));
    QVERIFY(!names.contains("implicit+# to maximum Life"));

    // A pseudo-mod has no source, and a name has one source, also when the
    // list holds the name with it.
    const auto data = realStatTranslations();
    names.SetGameData(*data);
    names.AddOwnTextNames({makeItem(*data, "life", R"json(,
        "explicitMods": [{"description": "+80 to maximum Life"}]
    )json")});
    QVERIFY(names.contains("+#% total to Fire Resistance"));
    QVERIFY(!names.contains("explicit +#% total to Fire Resistance"));
    QVERIFY(names.contains("explicit +# to maximum Life"));
    QVERIFY(!names.contains("crafted explicit +# to maximum Life"));
}

// #800: a name is offered when it holds the typed text whole, whatever its
// case. After a "~" the text is words, and a name is offered when it holds
// each of them, in any order; a word may be part of a longer one (#541). No
// text, and a "~" without words, offer nothing. Names of the game data.
void ItemTest::modNameMatchesHoldTheTextOrItsWords()
{
    ModNameList names;
    names.SetNames({"+# to maximum Life",
                    "#% increased maximum Life",
                    "#% less Life",
                    "+# to maximum Mana",
                    "#% increased Lifeforce"});

    const QStringList maximumLife = {"+# to maximum Life", "#% increased maximum Life"};
    QCOMPARE(names.Matches(" maximum LIFE ", 50), maximumLife);
    QCOMPARE(names.Matches("ifefor", 50), QStringList({"#% increased Lifeforce"}));
    QCOMPARE(names.Matches("max life", 50), QStringList());
    QCOMPARE(names.Matches("life maximum", 50), QStringList());
    QCOMPARE(names.Matches("maximum  life", 50), QStringList());

    QCOMPARE(names.Matches("~max LIFE", 50), maximumLife);
    QCOMPARE(names.Matches("~life max", 50), maximumLife);
    QCOMPARE(names.Matches("  ~ maximum   mana ", 50), QStringList({"+# to maximum Mana"}));
    QCOMPARE(names.Matches("~max  life", 50), maximumLife); // an empty term asks nothing
    QCOMPARE(names.Matches("~max energy", 50), QStringList());

    for (const char *none : {"", "   ", "~", " ~  "}) {
        QCOMPARE(names.Matches(none, 50), QStringList());
    }
}

// #800: a pseudo-mod is found by the word "pseudo" whether or not its name
// has it, and is offered under its name. The word is no part of the name.
void ItemTest::pseudoModsAreFoundByTheirKind()
{
    const auto data = realStatTranslations();
    const auto item = makeItem(*data, "life", R"json(,
        "implicitMods": [{"description": "+30 to maximum Life"}]
    )json");
    ModNameList names;
    names.SetGameData(*data);
    names.AddOwnTextNames({item});
    const QString total = "+# total maximum Life";
    QCOMPARE(names.Matches("~pseu max life", 50), QStringList({total}));
    QVERIFY(names.Matches("~max life", 50).contains(total));
    QVERIFY(names.contains(total));
    QVERIFY(!names.contains("pseudo " + total));

    const QStringList all = names.Matches("pseudo", names.size());
    for (const auto &[name, pseudo] : PseudoMods()) {
        QVERIFY2(all.contains(name), qPrintable(name));
    }
    // A name that has the word has it once.
    QVERIFY(names.contains("pseudo #% increased Fire Damage"));
    QCOMPARE(names.Matches("pseudo pseudo", 50), QStringList());
}

// #541: names whose every typed word starts a word of theirs come first,
// then shorter names, then by name, case ignored. A word
// starts after any character that is not a letter or a digit, so "+#" and
// "#%" are no part of one. The limit keeps the first names of that order.
// Names of the game data; "Minions are Aggressive" holds "res" inside a
// word, and is shorter than "#% increased Fire Resistance".
void ItemTest::modNameMatchesRankWordStartsThenShortNames()
{
    ModNameList names;
    names.SetNames({"#% increased Fire Resistance",
                    "Minions are Aggressive",
                    "+#% to Fire Resistance",
                    "#% more Armour",
                    "#% less Armour",
                    "+# to Armour",
                    "#% increased Lifeforce",
                    "+# to maximum Life",
                    "#% less Life",
                    "Cannot Leech Life"});

    QCOMPARE(names.Matches("res", 50),
             QStringList({"+#% to Fire Resistance",
                          "#% increased Fire Resistance",
                          "Minions are Aggressive"}));
    QCOMPARE(names.Matches("armour", 50),
             QStringList({"+# to Armour", "#% less Armour", "#% more Armour"}));
    QCOMPARE(names.Matches("life", 50),
             QStringList({"#% less Life",
                          "Cannot Leech Life",
                          "+# to maximum Life",
                          "#% increased Lifeforce"}));
    QCOMPARE(names.Matches("life", 2), QStringList({"#% less Life", "Cannot Leech Life"}));
    QCOMPARE(names.Matches("life", 0), QStringList());
}

// #541, ruled 2026-12-07: names that more of the counted items have come
// first, ahead of the rank by word starts and length, which still orders the
// names that as many items have. A name no item has is offered after those
// some item has. An item counts once for a name, in however many places it
// has it: counted by line, "+# to maximum Life" would have three here and,
// as the shorter of two names with three, come before "Regenerate # Life
// per second". A new count takes the place of the last, and starting the
// list over drops it. Names and lines of the game.
void ItemTest::modNameMatchesRankNamesOfMoreItemsFirst()
{
    const auto data = statTranslations(R"json([
        {"English":[{"format":["+#"],"index_handlers":[[]],"string":"{0} to maximum Life"}]},
        {"English":[{"format":["#"],"index_handlers":[[]],"string":"{0}% increased maximum Life"}]},
        {"English":[{"format":["#"],"index_handlers":[["per_minute_to_per_second"]],
                     "string":"Regenerate {0} Life per second"}]},
        {"English":[{"format":["ignore"],"index_handlers":[[]],"string":"Cannot Leech Life"}]},
        {"English":[{"format":["+#"],"index_handlers":[[]],"string":"{0} to maximum Mana"}]}
    ])json");
    const QStringList given = {"+# to maximum Life",
                               "#% increased maximum Life",
                               "Regenerate # Life per second",
                               "Cannot Leech Life",
                               "+# to maximum Mana"};
    for (const QString &name : given) {
        QVERIFY2(data->mod_names().contains(name), qPrintable(name));
    }
    ModNameList names;
    names.SetNames(given);
    // No item counted: the rank by word starts and length alone.
    const QStringList uncounted = {"Cannot Leech Life",
                                   "+# to maximum Life",
                                   "#% increased maximum Life",
                                   "Regenerate # Life per second"};
    QCOMPARE(names.Matches("life", 50), uncounted);

    const auto regenAndLife = makeItem(*data, "regen-and-life", R"json(,
        "explicitMods": [{"description": "+92 to maximum Life"},
                         {"description": "Regenerate 12.5 Life per second"}]
    )json");
    const auto lifeTwice = makeItem(*data, "life-twice", R"json(,
        "implicitMods": [{"description": "+40 to maximum Life"}],
        "explicitMods": [{"description": "+75 to maximum Life"},
                         {"description": "8% increased maximum Life"},
                         {"description": "+61 to maximum Mana"}]
    )json");
    const auto regen = makeItem(*data, "regen", R"json(,
        "explicitMods": [{"description": "Regenerate 30 Life per second"}]
    )json");
    const auto regenToo = makeItem(*data, "regen-too", R"json(,
        "explicitMods": [{"description": "Regenerate 7.2 Life per second"}]
    )json");
    QCOMPARE(modTableOf(*lifeTwice).at("+# to maximum Life"), 115.0);
    QVERIFY(modTableOf(*regenToo).contains("Regenerate # Life per second"));

    names.CountItems({regenAndLife, lifeTwice, regen, regenToo});
    QCOMPARE(names.Matches("life", 50),
             QStringList({"Regenerate # Life per second",
                          "+# to maximum Life",
                          "#% increased maximum Life",
                          "Cannot Leech Life"}));
    // The limit keeps the first names of that order.
    QCOMPARE(names.Matches("life", 2),
             QStringList({"Regenerate # Life per second", "+# to maximum Life"}));
    // Every typed word still has to be in the name.
    QCOMPARE(names.Matches("max", 50),
             QStringList({"+# to maximum Life", "+# to maximum Mana", "#% increased maximum Life"}));

    // Counted again, the items of the last count no longer count.
    names.CountItems({regen});
    QCOMPARE(names.Matches("life", 50),
             QStringList({"Regenerate # Life per second",
                          "Cannot Leech Life",
                          "+# to maximum Life",
                          "#% increased maximum Life"}));
    names.CountItems({});
    QCOMPARE(names.Matches("life", 50), uncounted);

    names.CountItems({regenAndLife, lifeTwice, regen, regenToo});
    names.SetNames(given);
    QCOMPARE(names.Matches("life", 50), uncounted);
}

// #541: an item counts for a name whatever the case its line spells it in,
// as its mod table holds the two spellings as one mod. Three items have the
// one name here, two of them spelling it one way and one the other; the
// shorter name, which two items have, would stay first if each spelling
// were counted by itself. The game data's two entries, of two stats.
void ItemTest::modNameCountTakesCaseTwinsAsOneName()
{
    const QString upper = "+#% Chance to Block Spell Damage while holding a Shield";
    const QString shorter = "#% Chance to Block Spell Damage";
    const auto data = GameData::Build({.stat_translations = {R"json([
        {"English":[{"condition":[{}],"format":["+#"],"index_handlers":[[]],
                     "string":"{0}% Chance to Block Spell Damage while holding a Shield"}],
         "ids":["shield_spell_block_%"]},
        {"English":[{"condition":[{}],"format":["+#"],"index_handlers":[[]],
                     "string":"{0}% chance to Block Spell Damage while holding a Shield"}],
         "ids":["block_spells_chance_%_while_holding_shield"]},
        {"English":[{"condition":[{}],"format":["#"],"index_handlers":[[]],
                     "string":"{0}% Chance to Block Spell Damage"}],
         "ids":["base_spell_block_%"]}
    ])json"}});
    ModNameList names;
    names.SetGameData(*data);
    QCOMPARE(names.Matches("block spell", 50), QStringList({shorter, upper}));

    const auto shield = [&data](const QString &id, const QString &lines) {
        return makeItem(*data, id, QString(R"json(, "explicitMods": [%1])json").arg(lines));
    };
    const QString upperLine
        = R"json({"description": "+7% Chance to Block Spell Damage while holding a Shield"})json";
    const QString lowerLine
        = R"json({"description": "+5% chance to Block Spell Damage while holding a Shield"})json";
    names.CountItems({
        shield("upper", upperLine),
        shield("lower", lowerLine),
        shield("both", upperLine + "," + lowerLine),
        shield("shorter", R"json({"description": "12% Chance to Block Spell Damage"})json"),
        shield("shorter-too", R"json({"description": "15% Chance to Block Spell Damage"})json"),
    });
    QCOMPARE(names.Matches("block spell", 50), QStringList({upper, shorter}));
}

// #541: names that differ only in case are one name, offered once whatever
// order they come in, spelled as the first of them in code-point order.
// Names of the game data, of two stats.
void ItemTest::modNameListHoldsCaseTwinsOnce()
{
    const QString upper = "+#% Chance to Block Spell Damage while holding a Shield";
    const QString lower = "+#% chance to Block Spell Damage while holding a Shield";
    for (const QStringList &given : {QStringList{upper, lower, "+# to maximum Life"},
                                     QStringList{"+# to maximum Life", lower, upper}}) {
        ModNameList names;
        names.SetNames(given);
        QCOMPARE(names.size(), 2);
        QVERIFY(names.contains(upper));
        QVERIFY(names.contains(lower));
        QCOMPARE(names.Matches("~block spell shield", 50), QStringList({upper}));
    }
}

// #541: lines whose names differ only in case are one mod of the item, its
// value their sum, as for one name met twice (#262), and found under either
// spelling.
void ItemTest::caseTwinLinesAreOneMod()
{
    // The game data's two entries, of two stats, whose names differ only in
    // case.
    const auto data = GameData::Build({.stat_translations = {R"json([
        {"English":[{"condition":[{}],"format":["+#"],"index_handlers":[[]],
                     "string":"{0}% Chance to Block Spell Damage while holding a Shield"}],
         "ids":["shield_spell_block_%"]},
        {"English":[{"condition":[{}],"format":["+#"],"index_handlers":[[]],
                     "string":"{0}% chance to Block Spell Damage while holding a Shield"}],
         "ids":["block_spells_chance_%_while_holding_shield"]}
    ])json"}});
    const auto item = makeItem(*data, "shield-twins", R"json(,
        "explicitMods": [
            {"description": "+7% Chance to Block Spell Damage while holding a Shield"},
            {"description": "+5% chance to Block Spell Damage while holding a Shield"}
        ]
    )json");
    const ModTable table = modTableOf(*item);
    QCOMPARE(table.size(), size_t(2)); // the mod, and the explicit mod
    QCOMPARE(table.at("+#% Chance to Block Spell Damage while holding a Shield"), 12.0);
    QCOMPARE(table.at("+#% chance to Block Spell Damage while holding a Shield"), 12.0);
}

// One rule in place of #419's list (#430, ruling 7): a stat translation
// whose displayed placeholder has an index handler that stands for a name
// (a passive, a support gem, ...) gives no mod name. The name would have a
// number where the game prints a name, and no line could reach it. The
// lines are filed under their own text instead (#429): four of them, as
// replies sent them, are an item case (tests/fixtures/items).
void ItemTest::placeholderForANameGivesNoModName()
{
    // Strings and index handlers of game data 3.30.0.4, as #429 and #419
    // quote them, beside one whose placeholder is a number.
    const auto data = statTranslations(R"json([
        {"English":[{"format":["#"],"index_handlers":[["passive_hash"]],
                     "string":"Allocates {0}"}]},
        {"English":[{"format":["#"],"index_handlers":[["passive_hash"]],
                     "string":"Allocates {0} if you have the matching modifier on Forbidden Flesh"}]},
        {"English":[{"format":["#","#"],"index_handlers":[[],["display_indexable_support"]],
                     "string":"Socketed Gems are Supported by Level {0} {1}"}]},
        {"English":[{"format":["+#"],"index_handlers":[[]],"string":"{0} to maximum Life"}]}
    ])json");
    const QStringList &named = data->mod_names();
    QVERIFY(named.contains("+# to maximum Life"));
    for (const QString &name : {QString("Allocates #"),
                                QString("Allocates # if you have the matching modifier on "
                                        "Forbidden Flesh"),
                                QString("Socketed Gems are Supported by Level # #")}) {
        QVERIFY2(!named.contains(name), qPrintable(name));
    }

    // The drop-down no longer offers a support gem that no loaded item has:
    // the base items, Spell Totem Support among them, give no names.
    const QByteArray base_items = readRepoeFixture("base_items.json");
    QVERIFY(base_items.contains(R"("name":"Spell Totem Support")"));
    const auto whole = GameData::Build({
        .item_classes = readRepoeFixture("item_classes.min.json"),
        .base_items = base_items,
        .stat_translations = {readRepoeFixture("stat_translations.json")},
    });
    for (const QString &name : whole->mod_names()) {
        QVERIFY2(!name.startsWith("Socketed Gems are Supported by Level #"), qPrintable(name));
    }
}

static std::shared_ptr<Item> makeItemOfBase(const GameData &gameData,
                                            const QString &baseType,
                                            int frameType,
                                            const QString &realm = "pc")
{
    const QByteArray json = QString(R"json({
        "baseType": "%1",
        "frameType": %2,
        "frameTypeId": "Rare",
        "h": 1,
        "icon": "https://web.poecdn.com/image/test.png",
        "id": "base-%1",
        "identified": true,
        "ilvl": 84,
        "name": "",
        "typeLine": "%1",
        "verified": false,
        "w": 1,
        "x": 0,
        "y": 0
    })json")
                                .arg(baseType)
                                .arg(frameType)
                                .toUtf8();
    poe::StashTab stash;
    stash.id = "stash-1234";
    stash.name = "Tab";
    stash.type = "PremiumStash";
    return std::make_shared<Item>(
        makeTestItem(gameData, json.constData(), ItemLocation(stash, realm)));
}

static std::shared_ptr<const GameData> realItemClasses()
{
    return GameData::Build({
        .item_classes = readRepoeFixture("item_classes.min.json"),
        .base_items = readRepoeFixture("base_items.json"),
    });
}

// Two items that say the same have the same characters, not equal ones. The
// reply is read twice, as two replies are.
void ItemTest::aTextThatItemsRepeatIsHeldOnce()
{
    const auto data = realItemClasses();
    const auto first = readSceneTab("stash-one-belt.json", *data);
    const auto second = readSceneTab("stash-one-belt.json", *data);
    const Item one(*data, first.wire.front(), first.location);
    const Item other(*data, second.wire.front(), second.location);

    for (const auto text :
         {&Item::name, &Item::typeLine, &Item::baseType, &Item::icon, &Item::category}) {
        QVERIFY(!(one.*text)().isEmpty());
        QCOMPARE((other.*text)(), (one.*text)());
        QCOMPARE((other.*text)().constData(), (one.*text)().constData());
    }
}

// Two items with the same properties and requirements point at the same lines,
// and a line is one of its kind: a gem's level is no requirement.
void ItemTest::aPropertyLineIsHeldOnce()
{
    const auto data = emptyGameData().property_lines();
    const char *json = R"json(,
        "properties": [{"name": "Level", "values": [["20 (Max)", 0]], "displayMode": 0},
                       {"name": "Armour", "values": [["504", 1]], "displayMode": 0}],
        "requirements": [{"name": "Level", "values": [["20", 0]], "displayMode": 0},
                         {"name": "Strength", "values": [["98", 0]], "displayMode": 1}]
    )json";
    const auto one = makeItem(emptyGameData(), "one", json);
    const size_t lines = data->lineCount();
    const auto other = makeItem(emptyGameData(), "other", json);
    QCOMPARE(data->lineCount(), lines);
    QCOMPARE(one->property_lines().size(), size_t{4});
    QCOMPARE(other->property_lines(), one->property_lines());

    QCOMPARE(one->property_text("Level"), QString("20"));
    QCOMPARE(one->property_number("Armour"), 504.0);
    QCOMPARE(one->requirement("Level"), 20);
    QCOMPARE(one->requirement("Str"), 98);
    QVERIFY(!one->has_property("Str"));
    QVERIFY(!one->requirement("Armour"));
}

static QString stackOf(const QString &size)
{
    return QString(R"json(,
        "properties": [{"name": "Stack Size", "values": [["%1", 0]], "displayMode": 0}]
    )json")
        .arg(size);
}

// A count differs from stack to stack and from refresh to refresh, so the
// table, which does not shrink, has none.
void ItemTest::aStacksCountIsTheItemsOwn()
{
    const auto few = makeItem(emptyGameData(), "few", stackOf("7/50000"));
    const size_t lines = emptyGameData().property_lines()->lineCount();
    const auto many = makeItem(emptyGameData(), "many", stackOf("13355/50000"));
    QCOMPARE(emptyGameData().property_lines()->lineCount(), lines);

    QCOMPARE(few->count(), 7);
    QCOMPARE(few->property_text("Stack Size"), QString("7/50000"));
    QCOMPARE(many->count(), 13355);
    QCOMPARE(many->property_text("Stack Size"), QString("13355/50000"));
    QCOMPARE(many->text_properties().front().values.front().str, QString("13355/50000"));
}

// No such count has been seen. It is shown as sent all the same.
void ItemTest::aCountThatWouldNotReadBackStaysAsSent()
{
    for (const char *size : {"1,234/5000", "007/10", "12"}) {
        const auto stack = makeItem(emptyGameData(), "stack", stackOf(size));
        QCOMPARE(stack->property_text("Stack Size"), QString(size));
        QCOMPARE(stack->text_properties().front().values.front().str, QString(size));
    }
}

// Ruled in #644. The game data alone would offer Path of Exile 2's flasks: its
// export calls their class what Path of Exile 1's does.
void ItemTest::pathOfBuildingTakesNoItemOfPathOfExile2()
{
    const auto data = realItemClasses();
    for (const char *base : {"Gold Ring", "Small Life Flask", "Cobalt Jewel"}) {
        for (const char *realm : {"pc", "sony", "xbox"}) {
            QVERIFY2(makeItemOfBase(*data, base, 2, realm)->Wearable(), base);
        }
        QVERIFY2(!makeItemOfBase(*data, base, 2, "poe2")->Wearable(), base);
    }
}

// #561: a name that names nothing in the game data is looked up again without
// a leading "Blighted ", "Blight-ravaged " or "Greater ", and no other word:
// this name is a real map's after a word the game does not use. What the three
// words find is in the golden files: two blighted maps and a greater part for
// the Wickerman ("Greater Justicar's Helm") among the scenes, and a
// blight-ravaged map among the item cases (tests/fixtures/items).
void ItemTest::aWordTheGameDoesNotUseStaysInTheName()
{
    const auto data = realItemClasses();
    poe::Item map = readSceneTab("stash-blighted-maps.json", *data).wire.front();
    map.baseType = map.typeLine = "Blessed Map (Tier 1)";
    QCOMPARE(Item(*data, map, makeTestStashLocation()).category(), QString());
}

// #669: a blighted map has the tier its name holds whatever game data is
// loaded: here none, and with game data the golden files have the same two
// maps. The words are the two that find such a map its class (#561), and no
// other: the last name is a real map's after a word the game does not use, and
// the map is without the monster level that would give it a tier (#920).
void ItemTest::aBlightedMapHasTheTierInItsName()
{
    // An item's map tier; 0 when it has none.
    const auto tier = [](const Item &item) {
        return item.property_number(QStringLiteral("Map Tier")).value_or(0.0);
    };

    const SceneTab maps = readSceneTab("stash-blighted-maps.json", emptyGameData());
    // The scene's two maps, by their type lines.
    std::map<QString, double> tiers;
    for (const auto &item : maps.items) {
        tiers[item->typeLine()] = tier(*item);
    }
    QCOMPARE(tiers.size(), size_t{2});
    QCOMPARE(tiers["Blighted Map (Tier 1)"], 1.0);
    QCOMPARE(tiers["Blighted Map (Tier 11)"], 11.0);

    poe::Item map = maps.wire.front();
    map.baseType = map.typeLine = "Blessed Map (Tier 1)";
    map.monsterLevel.reset();
    QCOMPARE(tier(Item(*realItemClasses(), map, makeTestStashLocation())), 0.0);
}

// #561: a captured beast is named after its monster ("Farric Lynx Alpha"),
// and the game data has no item class for beasts. The application gives
// them one of its own, known by the "Genus" property every beast carries,
// whatever game data was loaded: here none, and with game data the golden
// file of the scene has the same beast.
void ItemTest::aCapturedBeastIsOfTheApplicationsOwnClass()
{
    const SceneTab tab = readSceneTab("stash-captured-beast.json", emptyGameData());
    QCOMPARE(tab.items.size(), size_t{1});
    const Item &beast = *tab.items.front();
    QCOMPARE(beast.typeLine(), QString("Farric Lynx Alpha"));
    QCOMPARE(beast.category(), QString("captured beasts"));
    QVERIFY(!beast.Wearable());

    // The same reply without the property is no beast.
    const auto data = realItemClasses();
    poe::Item wire = tab.wire.front();
    std::erase_if(*wire.properties,
                  [](const poe::ItemProperty &property) { return property.name == "Genus"; });
    QCOMPARE(Item(*data, wire, makeTestStashLocation()).category(), QString());
}

// #550: the fields below are a real item's as the stash API sent them, and
// the lines expected are those the game copied for the same item.

// #797: the trade site counts a scourge line in its pseudo totals (T48), and
// so does the item here: beside an explicit resistance it adds to it, by
// itself it gives the item the total, and a negative one lowers it. The
// line is in the table under the mod's plain name and under no source.
void ItemTest::scourgeLinesFeedThePseudoMods()
{
    const auto data = realStatTranslations();
    const auto both = makeItem(*data, "both", R"json(,
        "explicitMods": [{"description": "+30% to Fire Resistance"}],
        "scourgeMods": ["+20% to Fire Resistance"],
        "scourged": {"tier": 1}
    )json");
    const ModTable expected{{"+#% to Fire Resistance", 50.0},
                            {"explicit +#% to Fire Resistance", 30.0},
                            {"+#% total to Fire Resistance", 50.0},
                            {"+#% total Elemental Resistance", 50.0},
                            {"+#% total Resistance", 50.0}};
    QCOMPARE(modTableOf(*both), expected);

    const auto alone = makeItem(*data, "alone", R"json(,
        "scourgeMods": ["-27% to Fire Resistance"],
        "scourged": {"tier": 1}
    )json");
    QVERIFY(modTableOf(*alone).contains("+#% total to Fire Resistance"));
    QCOMPARE(modTableOf(*alone).at("+#% total to Fire Resistance"), -27.0);
}

// Real game data with the affixes (tests/fixtures/repoe): the mods beside
// the classes, the base items and the stat translations.
static std::shared_ptr<const GameData> realAffixes()
{
    return GameData::Build({
        .item_classes = readRepoeFixture("item_classes.min.json"),
        .base_items = readRepoeFixture("base_items.json"),
        .stat_translations = {readRepoeFixture("stat_translations.json")},
        .mods = readRepoeFixture("mods.json"),
    });
}

// A rare item of this base type with these explicit mods, as the API sends
// them.
static Item makeRareItem(const GameData &game_data,
                         const char *base_type,
                         const char *explicit_mods,
                         const char *extra = "")
{
    const QByteArray json = QString(R"json({
        "verified": false, "w": 1, "h": 1,
        "icon": "https://web.poecdn.com/image/test.png",
        "league": "Standard",
        "id": "rare",
        "name": "Test Item",
        "typeLine": "%1",
        "baseType": "%1",
        "rarity": "Rare",
        "ilvl": 84,
        "identified": true,
        "explicitMods": %2,
        "frameType": 2,
        "frameTypeId": "Rare",
        "x": 0, "y": 0,
        "inventoryId": "Stash1"%3
    })json")
                                .arg(base_type, explicit_mods, extra)
                                .toUtf8();
    return makeTestItem(game_data, json.constData(), makeTestStashLocation());
}

// The section of the copied text that holds this line.
static QString sectionWith(const Item &item, const QString &line)
{
    for (const QString &section : item.GameText().split("\n--------\n")) {
        if (section.split('\n').contains(line)) {
            return section;
        }
    }
    return QString("no section holds '%1'").arg(line);
}

// #551: a rare-only mod is an explicit mod whose header names the side after
// "Rare-only"; the map's other mods are not asked for a side. A real rare
// map, as the API sent it (the scene character-wickerman.json). A map is no
// item Path of Building takes, so no golden file has its copied text; the
// sides of a real fractured ring and of a real wand with the bench's craft
// are in the golden files of their scenes.
void ItemTest::copiedTextNamesTheSideOfARareOnlyMod()
{
    const auto data = realAffixes();
    const auto wire = json::readCharacter(readScene("character-wickerman.json"));
    QVERIFY(wire);
    Items items;
    AppendWireItems(*data, *wire, ItemLocation(*wire), items);
    const auto map = std::ranges::find_if(items, [](const auto &item) {
        return item->name() == "Pain Abyss";
    });
    QVERIFY(map != items.end());
    QCOMPARE(sectionWith(**map, "Area contains the Viridian Wildwood"),
             QString("{ Explicit Modifier }\n"
                     "Players are Cursed with Elemental Weakness\n"
                     "{ Explicit Modifier }\n"
                     "20% more Monster Life\n"
                     "{ Explicit Modifier }\n"
                     "Monsters cannot be Stunned\n"
                     "{ Explicit Modifier }\n"
                     "Players have 30% less Cooldown Recovery Rate\n"
                     "{ Rare-only Suffix Modifier }\n"
                     "Area contains the Viridian Wildwood"));
}

// #551: with game data that has no mods (an installation whose download has
// not succeeded yet) every header is as it was before the sides, the real
// map's rare-only line included (character-wickerman.json). The same four
// lines with the mods loaded are item cases (tests/fixtures/items): a side
// is written only where the game data gives exactly one.
void ItemTest::copiedTextNamesNoSideWithoutTheMods()
{
    const char *mods = R"json([
        {"description": "+11% to Item Rarity", "flags": {"fractured": true}},
        {"description": "+21 to Intelligence", "flags": {"fractured": true}},
        {"description": "Trigger a Socketed Spell when you Use a Skill, with a 8 second Cooldown\nSpells Triggered this way have 150% more Cost", "flags": {"crafted": true}},
        {"description": "+30% to Lightning Resistance", "flags": {"crafted": true}}
    ])json";
    const QString trigger = "Trigger a Socketed Spell when you Use a Skill, with a 8 second "
                            "Cooldown\nSpells Triggered this way have 150% more Cost\n";

    const auto without_mods = GameData::Build({
        .item_classes = readRepoeFixture("item_classes.min.json"),
        .base_items = readRepoeFixture("base_items.json"),
        .stat_translations = {readRepoeFixture("stat_translations.json")},
    });
    QCOMPARE(sectionWith(makeRareItem(*without_mods, "Iron Hat", mods), "+21 to Intelligence"),
             QString("{ Fractured Modifier }\n"
                     "+11% to Item Rarity\n"
                     "{ Fractured Modifier }\n"
                     "+21 to Intelligence\n"
                     "{ Master Crafted Modifier }\n")
                 + trigger
                 + "{ Master Crafted Modifier }\n"
                   "+30% to Lightning Resistance");

    const auto character = json::readCharacter(readScene("character-wickerman.json"));
    QVERIFY(character);
    Items items;
    AppendWireItems(*without_mods, *character, ItemLocation(*character), items);
    const auto map = std::ranges::find_if(items, [](const auto &item) {
        return item->name() == "Pain Abyss";
    });
    QVERIFY(map != items.end());
    const QString section = sectionWith(**map, "Area contains the Viridian Wildwood");
    QVERIFY2(section.endsWith("{ Explicit Modifier }\n"
                              "Area contains the Viridian Wildwood"),
             qPrintable(section));
}

// One of these records with other nodes of its tree allocated than the game
// sent: these, in whatever order they are named, and no others.
// `without_tier` names nodes to take the tier from, and `fields` are fields
// of the item to add or replace. Nothing else of the record changes: unless
// `fields` names it, `crucibleMods` still lists the lines of the nodes the
// real item has allocated. A node's stat lines are written from the node,
// and only a node that has none takes a line of that list. The item is
// built from `game_data`.
static Item withCrucibleNodesAllocated(const char *record,
                                       const QStringList &allocated,
                                       const QStringList &without_tier = {},
                                       const QJsonObject &fields = {},
                                       const GameData &game_data = emptyGameData())
{
    QJsonObject item = QJsonDocument::fromJson(record).object();
    for (auto field = fields.begin(); field != fields.end(); ++field) {
        item.insert(field.key(), field.value());
    }
    QJsonObject crucible = item.value("crucible").toObject();
    QJsonObject nodes = crucible.value("nodes").toObject();
    for (const QString &key : nodes.keys()) {
        QJsonObject node = nodes.value(key).toObject();
        node.remove("allocated");
        if (allocated.contains(key)) {
            node.insert("allocated", true);
        }
        if (without_tier.contains(key)) {
            node.remove("tier");
        }
        nodes.insert(key, node);
    }
    crucible.insert("nodes", nodes);
    item.insert("crucible", crucible);
    return makeTestItem(game_data,
                        QJsonDocument(item).toJson().constData(),
                        makeTestStashLocation());
}

// The game data's entries for the lines these tests name, each whole as
// stat_translations.min.json has it (game version 3.30.0.6), but for the
// reminder texts.
static std::shared_ptr<const GameData> crucibleStatTranslations()
{
    return statTranslations(R"json([
        {"English":[{"condition":[{"min":1}],"format":["#"],"index_handlers":[[]],
                     "string":"{0}% increased Spell Damage"},
                    {"condition":[{"max":-1}],"format":["#"],"index_handlers":[["negate"]],
                     "string":"{0}% reduced Spell Damage"}],
         "ids":["spell_damage_+%"]},
        {"English":[{"condition":[{"min":1}],"format":["#"],"index_handlers":[[]],
                     "string":"{0}% increased maximum Mana"},
                    {"condition":[{"max":-1}],"format":["#"],"index_handlers":[["negate"]],
                     "string":"{0}% reduced maximum Mana"}],
         "ids":["maximum_mana_+%"]},
        {"English":[{"condition":[{}],"format":["+#"],"index_handlers":[[]],
                     "string":"{0}% to Critical Strike Multiplier for Spell Damage"}],
         "ids":["base_spell_critical_strike_multiplier_+"]},
        {"English":[{"condition":[{}],"format":["+#"],"index_handlers":[["divide_by_one_hundred"]],
                     "string":"{0}% to Spell Critical Strike Chance"}],
         "ids":["spell_additional_critical_strike_chance_permyriad"]},
        {"English":[{"condition":[{}],"format":["+#"],"index_handlers":[[]],
                     "string":"{0}% to Quality"}],
         "ids":["local_item_quality_+"]},
        {"English":[{"condition":[{"min":1}],"format":["#"],"index_handlers":[[]],
                     "string":"{0}% increased Attack Speed"},
                    {"condition":[{"max":-1}],"format":["#"],"index_handlers":[["negate"]],
                     "string":"{0}% reduced Attack Speed"}],
         "ids":["local_attack_speed_+%"]}
    ])json");
}

// #675: the Mods filter's list offers the name of a crucible line as it
// offers any other line's. A line the game data has no name for is offered
// under its own text (#429): the support line of the bow's fourth node, for
// which the game data has only a placeholder where the gem is named (#430).
// And an item counts for the names of its crucible lines, which orders the
// list (#541): the maul with its node 1 allocated has
// `9% increased Attack Speed` from that node alone, and brings that name
// before the shorter one that no item has. It counts for the pseudo-mod the
// line feeds as well, which is the shortest of the three and stays first.
void ItemTest::theModsFilterOffersTheNameOfACrucibleLine()
{
    const auto data = crucibleStatTranslations();
    const QString support = "Socketed Gems are Supported by Level # Iron Grip Support";
    const auto bow = std::make_shared<Item>(
        makeTestItem(*data, kCrucibleBow, makeTestStashLocation()));
    QVERIFY(modTableOf(*bow).contains(support));
    QCOMPARE(modTableOf(*bow).at(support), 10.0);
    QVERIFY(ownNamesOf(bow).contains(support));

    ModNameList names;
    names.SetGameData(*data);
    QVERIFY(!names.contains(support));
    names.AddOwnTextNames({bow});
    QVERIFY(names.contains(support));
    QCOMPARE(names.Matches("iron grip", 50), QStringList({support}));

    const QStringList uncounted = {"+#% total Attack Speed",
                                   "#% reduced Attack Speed",
                                   "#% increased Attack Speed"};
    QCOMPARE(names.Matches("attack speed", 50), uncounted);
    const auto maul = std::make_shared<Item>(
        withCrucibleNodesAllocated(kCrucibleMaul, {"0", "1"}, {}, {}, *data));
    names.CountItems({bow, maul});
    QCOMPARE(names.Matches("attack speed", 50),
             QStringList({"+#% total Attack Speed",
                          "#% increased Attack Speed",
                          "#% reduced Attack Speed"}));
}

// #264: the rule's two parts against the game's own class list, so a
// renamed or added class fails here instead of silently changing what can
// be copied: every listed flask and jewel id exists, the classes with
// influence tags are exactly the gear measured for 3.29.3.6, and nothing
// else is accepted.
void ItemTest::pathOfBuildingClassesMatchGameData()
{
    const auto data = realItemClasses();

    const QJsonObject classes = QJsonDocument::fromJson(readRepoeFixture("item_classes.min.json"))
                                    .object();
    QVERIFY(!classes.isEmpty());

    for (const QString &id : PathOfBuildingNonGearClassIds()) {
        QVERIFY2(classes.contains(id), qPrintable(id));
    }

    const QSet<QString> gear{"Amulet",
                             "Belt",
                             "Body Armour",
                             "Boots",
                             "Bow",
                             "Claw",
                             "Dagger",
                             "Gloves",
                             "Helmet",
                             "One Hand Axe",
                             "One Hand Mace",
                             "One Hand Sword",
                             "Quiver",
                             "Ring",
                             "Rune Dagger",
                             "Sceptre",
                             "Shield",
                             "Staff",
                             "Thrusting One Hand Sword",
                             "Two Hand Axe",
                             "Two Hand Mace",
                             "Two Hand Sword",
                             "Wand",
                             "Warstaff"};
    QSet<QString> withInfluenceTags;
    for (auto it = classes.begin(); it != classes.end(); ++it) {
        if (it.value().toObject().contains("influence_tags")) {
            withInfluenceTags.insert(it.key());
        }
        const bool expected = gear.contains(it.key())
                              || PathOfBuildingNonGearClassIds().contains(it.key());
        QVERIFY2(data->IsPathOfBuildingItemClass(it.key()) == expected, qPrintable(it.key()));
    }
    QCOMPARE(withInfluenceTags, gear);
}

// #265: a line that matches no template but whose rewritten text is a
// pseudo-mod source feeds that pseudo-mod only if a value can be read from
// it. A pseudo-mod must not become present with a value of 0 because the
// read failed. The catalogue here holds no translations, so the source is
// not a template name; the line's literal "#" makes the read fail.
void ItemTest::pseudoModNeedsAValue()
{
    const auto data = GameData::Build({});

    ModTable table;
    AddModToTable(*data, "+#% to Cold Resistance", table);
    QVERIFY(!table.contains("+#% total to Cold Resistance"));

    // The same source with a number still feeds the pseudo-mod.
    AddModToTable(*data, "+15% to Cold Resistance", table);
    QCOMPARE(table.at("+#% total to Cold Resistance"), 15.0);
}

// An item whose one explicit mod carries `flags`, as the API writes them. A
// line of more than one kind is something the code assumes the game does not
// send, and building the item reports it (probe_flags, item.cpp). The one
// pair it knows the game to send is fractured with crafted (#668).
static void buildItemWithFlags(const QString &flags)
{
    makeItem("flagged",
             QString(R"json(,
        "explicitMods": [{"description": "+30 to maximum Life", "flags": {%1}}]
    )json")
                 .arg(flags));
}

// What building items said about their modifiers since the last take, one
// report on a line.
static QString modifierReports(LogCapture &log)
{
    return LogCapture::withLevels(log.take()).filter("Modifier on ").join('\n');
}

// #560: a report that can repeat for every item of an account is made at
// warning the first time in the process and at debug afterwards. The process
// here is the suite's, so this test and the next each give their items flags
// that no other test of the suite does.
void ItemTest::aRepeatedReportIsAtWarningOnceAndThenAtDebug()
{
    const QString said = "Modifier on Test Item is explicit mutated+crafted: +30 to maximum Life";
    LogCapture log(spdlog::level::debug);
    const char *flags = R"("mutated": true, "crafted": true)";

    buildItemWithFlags(flags);
    QCOMPARE(modifierReports(log), "[warning] " + said + " (further occurrences at debug)");
    buildItemWithFlags(flags);
    buildItemWithFlags(flags);
    QCOMPARE(modifierReports(log), "[debug] " + said + "\n[debug] " + said);
}

// #560: while an Item::ReportEveryOccurrence lives, every item says at
// warning what is reported about it, and says nothing of later occurrences.
// What is reported meanwhile is not counted: once none lives, the next
// report is the process's first.
void ItemTest::everyOccurrenceIsAtWarningWhileAskedFor()
{
    const QString said = "Modifier on Test Item is explicit fractured+mutated: +30 to maximum Life";
    LogCapture log(spdlog::level::debug);
    const char *flags = R"("fractured": true, "mutated": true)";
    {
        const Item::ReportEveryOccurrence every_occurrence;
        buildItemWithFlags(flags);
        buildItemWithFlags(flags);
        QCOMPARE(modifierReports(log), "[warning] " + said + "\n[warning] " + said);
        {
            const Item::ReportEveryOccurrence another;
            buildItemWithFlags(flags);
        }
        // One of the two has gone, and one lives.
        buildItemWithFlags(flags);
        QCOMPARE(modifierReports(log), "[warning] " + said + "\n[warning] " + said);
    }
    buildItemWithFlags(flags);
    buildItemWithFlags(flags);
    QCOMPARE(modifierReports(log),
             "[warning] " + said + " (further occurrences at debug)\n[debug] " + said);
}

// #668: an explicit line that is fractured and crafted, and nothing else, is
// a pair the game sends, and building the item says nothing of it. With a
// third kind the line is reported as any line of several kinds is, and so is
// an implicit line with the two: an implicit is not expected to be either.
// Every report is asked for, so that none here is the process's first.
void ItemTest::aLineCraftedAndFracturedIsReportedOnlyWithMore()
{
    const Item::ReportEveryOccurrence every_occurrence;
    LogCapture log(spdlog::level::debug);

    buildItemWithFlags(R"("fractured": true, "crafted": true)");
    QCOMPARE(modifierReports(log), QString());

    buildItemWithFlags(R"("fractured": true, "crafted": true, "desecrated": true)");
    QCOMPARE(modifierReports(log),
             QString("[warning] Modifier on Test Item is explicit fractured+crafted+desecrated: "
                     "+30 to maximum Life"));

    makeItem("flagged", R"json(,
        "implicitMods": [
            {"description": "+30 to maximum Life", "flags": {"fractured": true, "crafted": true}}
        ]
    )json");
    QCOMPARE(modifierReports(log),
             QString("[warning] Modifier on Test Item is implicit fractured+crafted: "
                     "+30 to maximum Life"));
}

// A frame the application does not know, and none at all: the text goes
// without its rarity line, and the log says why.
void ItemTest::copiedTextHasNoRarityForAFrameWithoutOne()
{
    LogCapture log(spdlog::level::err);
    poe::Item wire = makeTestWireItemWithId("frame");
    const auto copied = [&wire] {
        return Item(emptyGameData(), wire, makeTestStashLocation()).GameText();
    };

    wire.frameType = poe::FrameType::Normal;
    const QString with_rarity = copied();
    QVERIFY2(with_rarity.startsWith("Rarity: Normal\n"), qPrintable(with_rarity));
    QVERIFY(log.take().empty());
    const QString without = with_rarity.sliced(QString("Rarity: Normal\n").size());

    wire.frameType = static_cast<poe::FrameType>(99);
    QCOMPARE(copied(), without);
    QStringList logged = LogCapture::withLevels(log.take());
    QCOMPARE(logged.size(), 1);
    QVERIFY2(logged.front().endsWith("frameType: 99"), qPrintable(logged.front()));

    wire.frameType.reset();
    QCOMPARE(copied(), without);
    logged = LogCapture::withLevels(log.take());
    QCOMPARE(logged.size(), 1);
    QVERIFY2(logged.front().endsWith("frameType: -1"), qPrintable(logged.front()));
}

ACQ_TEST_GUILESS_MAIN(ItemTest)

#include "tst_item.moc"
