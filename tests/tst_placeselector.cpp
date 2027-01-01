// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include <QJsonDocument>
#include <QJsonObject>
#include <QStringList>
#include <QTest>

#include <algorithm>
#include <vector>

#include "control/placeselector.h"
#include "itemlocation.h"
#include "locationinventory.h"
#include "poe/types/character.h"
#include "poe/types/stashtab.h"
#include "testsuite.h"

// The places the control's tools select and the row they answer of one
// (src/control/placeselector.h, #930, #985), for what the scenario files of
// `check control places` cannot say: the scenes a scenario is served hold no
// folder, no account with both stash tabs and characters, and no two places
// of one name. Every other rule of the selector is a line of
// tests/scenarios/regular/local-control-*.scenario.
class PlaceSelectorTest : public QObject
{
    Q_OBJECT

private slots:
    void aFolderMeansItsTabsAndIsNeverAPlace_data();
    void aFolderMeansItsTabsAndIsNeverAPlace();

    void tabsAtOnePositionComeByTheirIds_data();
    void tabsAtOnePositionComeByTheirIds();

    void aRowLeavesOutWhatSaysNothingOfThePlace_data();
    void aRowLeavesOutWhatSaysNothingOfThePlace();
    void everyKeyOfARowIsAKeyOfTheArgument();
};

namespace {

    // A tab as the stash list has it. The game sends `public` only for a tab
    // that is, and a colour for most tabs: six digits, or for an old tab two
    // or four.
    ItemLocation tab(const QString &id,
                     const QString &name,
                     const QString &type,
                     unsigned index,
                     const QString &folder = {},
                     const QString &colour = {},
                     bool is_public = false)
    {
        poe::StashTab stash;
        stash.id = id;
        stash.name = name;
        stash.type = type;
        stash.index = index;
        if (!folder.isEmpty()) {
            stash.folder = folder;
        }
        if (!colour.isEmpty()) {
            stash.metadata.colour = colour;
        }
        if (is_public) {
            stash.metadata.public_ = true;
        }
        return ItemLocation(stash, "pc");
    }

    // The ids of two characters, as the game sends one: 64 hexadecimal
    // digits (those of the scenes `character-guardian.json` and
    // `character-wickerman.json`).
    const QString kMaps = "7721635a97e27f4834b70cbd54fd6d0c0e058a46be8096dc86161acbb0e2738b";
    const QString kGone = "380692c638675c67bd16c769f671a2ab2b1531e4183e119cd5527cf74aacf1bf";

    // A character as a store has it that a version before schema 6 wrote,
    // and whose list was not fetched since: its id and name, and nothing of
    // what the character list says besides (CharacterRepo::getCharacterList).
    ItemLocation character(const QString &name)
    {
        poe::Character character;
        character.id = name.toLower();
        character.name = name;
        return ItemLocation(character, "pc");
    }

    // A character as the character list has it. The flags are those the
    // entry has, each `true`.
    ItemLocation character(const QString &id,
                           const QString &name,
                           const QString &character_class,
                           unsigned level,
                           const QStringList &flags = {})
    {
        poe::Character character;
        character.id = id;
        character.name = name;
        character.realm = "pc";
        character.class_ = character_class;
        character.league = "Standard";
        character.level = level;
        character.current = flags.contains("current");
        character.ruthless = flags.contains("ruthless");
        character.expired = flags.contains("expired");
        character.deleted = flags.contains("deleted");
        return ItemLocation(character, "pc");
    }

    // An account's places: a folder of two tabs, a folder of none, a tab in
    // no folder, a tab whose folder the list does not hold, and three
    // characters, of which one has the name of a tab, one is flagged as a
    // character that is gone, and of one the list's fields are not known.
    LocationInventory places()
    {
        LocationInventory inventory;
        inventory.resetTo({
            tab("f000000001", "Sale", "Folder", 0),
            tab("a000000001", "Sale 1", "PremiumStash", 1, "f000000001", "7c5436", true),
            tab("a000000002", "Sale 2", "QuadStash", 2, "f000000001"),
            tab("a000000003", "Maps", "MapStash", 3),
            tab("f000000002", "Old", "Folder", 4),
            tab("a000000004", "Lost", "PremiumStash", 5, "f000000009", "ff00"),
            character(kMaps, "Maps", "Necromancer", 94, {"current"}),
            character(kGone, "Gone", "Scion", 3, {"ruthless", "expired", "deleted"}),
            character("Zed"),
        });
        return inventory;
    }

    // What is known of the places besides what they hold. Every place's
    // refresh checkbox is checked but that of "Sale 2"; a price keeps "Maps",
    // the tab and the character, refreshed; a place holds as many items as
    // its name has letters; and the items of "Sale 1" and of "Zed" were
    // fetched, at a time the store wrote two hours east of UTC.
    PlaceFacts facts(const LocationInventory &inventory)
    {
        return {.inventory = inventory,
                .checked = [](const ItemLocation &place) { return place.tabLabel() != "Sale 2"; },
                .locked = [](const ItemLocation &place) { return placeName(place) == "Maps"; },
                .items = [](const ItemLocation &place) { return int(placeName(place).size()); },
                .fetched =
                    [](const ItemLocation &place) {
                        const QString name = placeName(place);
                        return ((name == "Sale 1") || (name == "Zed"))
                                   ? QDateTime::fromString("2026-12-30T01:02:03.456+02:00",
                                                           Qt::ISODateWithMs)
                                   : QDateTime();
                    }};
    }

    // A place as the cases below write it: its name, and its type or, for a
    // character, which has none, its kind.
    QString shown(const QJsonObject &row)
    {
        return QString("%1 (%2)").arg(row.value("name").toString(),
                                      row.value(row.contains("type") ? "type" : "kind").toString());
    }

} // namespace

void PlaceSelectorTest::aFolderMeansItsTabsAndIsNeverAPlace_data()
{
    QTest::addColumn<QString>("argument");
    QTest::addColumn<QString>("places");
    QTest::addColumn<QString>("matched_nothing");

    // clang-format off
    QTest::newRow("every place: no folder among them, tabs before characters")
        << R"({})"
        << "Sale 1 (PremiumStash), Sale 2 (QuadStash), Maps (MapStash), Lost (PremiumStash), "
           "Gone (character), Maps (character), Zed (character)"
        << R"({})";
    QTest::newRow("a folder's tabs are meant by its name, under `folder`")
        << R"({"folder": "Sale"})"
        << "Sale 1 (PremiumStash), Sale 2 (QuadStash)"
        << R"({})";
    QTest::newRow("a folder's name is no tab's name")
        << R"({"name": "Sale"})"
        << ""
        << R"({"name": ["Sale"]})";
    QTest::newRow("the type Folder is no tab's type")
        << R"({"type": "Folder"})"
        << ""
        << R"({"type": ["Folder"]})";
    QTest::newRow("a folder's id is no place's id")
        << R"({"id": ["f000000001", "zed", "b000000000"]})"
        << "Zed (character)"
        << R"({"id": ["f000000001", "b000000000"]})";
    QTest::newRow("a folder that holds no tab matches nothing")
        << R"({"folder": ["Old", "Sale"]})"
        << "Sale 1 (PremiumStash), Sale 2 (QuadStash)"
        << R"({"folder": ["Old"]})";
    QTest::newRow("a folder that the list does not hold is no tab's folder")
        << R"({"folder": "f000000009"})"
        << ""
        << R"({"folder": ["f000000009"]})";
    QTest::newRow("a folder's tabs are narrowed by type as other tabs are")
        << R"({"folder": "Sale", "type": "QuadStash"})"
        << "Sale 2 (QuadStash)"
        << R"({})";
    QTest::newRow("and by the checkbox, which is each tab's own")
        << R"({"folder": "Sale", "checked": true})"
        << "Sale 1 (PremiumStash)"
        << R"({})";
    QTest::newRow("a tab and a character of one name are both meant")
        << R"({"name": "Maps"})"
        << "Maps (MapStash), Maps (character)"
        << R"({})";
    QTest::newRow("the kind tells them apart")
        << R"({"name": "Maps", "kind": "character"})"
        << "Maps (character)"
        << R"({})";
    QTest::newRow("every stash tab, without the characters")
        << R"({"kind": "stash"})"
        << "Sale 1 (PremiumStash), Sale 2 (QuadStash), Maps (MapStash), Lost (PremiumStash)"
        << R"({})";
    QTest::newRow("the texts of a key are alternatives")
        << R"({"type": ["QuadStash", "MapStash", "Character"]})"
        << "Sale 2 (QuadStash), Maps (MapStash)"
        << R"({"type": ["Character"]})";
    QTest::newRow("of two places of one name, an id means one")
        << R"({"name": "Maps", "id": "a000000003"})"
        << "Maps (MapStash)"
        << R"({})";
    QTest::newRow("a number within both bounds, which are of the range")
        << R"({"index": {"min": 2, "max": 3}})"
        << "Sale 2 (QuadStash), Maps (MapStash)"
        << R"({})";
    QTest::newRow("a number with one bound")
        << R"({"index": {"min": 3}})"
        << "Maps (MapStash), Lost (PremiumStash)"
        << R"({})";
    QTest::newRow("a character has no index, and matches no bound")
        << R"({"index": {"max": 100}})"
        << "Sale 1 (PremiumStash), Sale 2 (QuadStash), Maps (MapStash), Lost (PremiumStash)"
        << R"({})";
    QTest::newRow("bounds that hold no number mean no place")
        << R"({"index": {"min": 3, "max": 2}})"
        << ""
        << R"({})";
    QTest::newRow("a number of a tab and of a character alike")
        << R"({"items": {"max": 4}})"
        << "Maps (MapStash), Lost (PremiumStash), Gone (character), Maps (character), "
           "Zed (character)"
        << R"({})";
    QTest::newRow("a flag of a tab and of a character alike")
        << R"({"locked": true})"
        << "Maps (MapStash), Maps (character)"
        << R"({})";
    QTest::newRow("keys of three kinds narrow each other")
        << R"({"kind": "stash", "locked": false, "index": {"max": 2}})"
        << "Sale 1 (PremiumStash), Sale 2 (QuadStash)"
        << R"({})";
    // What the lists say of a place besides its name (#985).
    QTest::newRow("a tab that is public in the game")
        << R"({"public": true})"
        << "Sale 1 (PremiumStash)"
        << R"({})";
    // False asks whether a row does not say the key (#995): a character's
    // row says no `public`, as that of a tab that is not public says false.
    QTest::newRow("the places whose row does not say public: the other tabs, and every character")
        << R"({"public": false})"
        << "Sale 2 (QuadStash), Maps (MapStash), Lost (PremiumStash), Gone (character), "
           "Maps (character), Zed (character)"
        << R"({})";
    QTest::newRow("the tabs that are not public")
        << R"({"public": false, "kind": "stash"})"
        << "Sale 2 (QuadStash), Maps (MapStash), Lost (PremiumStash)"
        << R"({})";
    QTest::newRow("a colour as the game sent it; a tab it sent none of has none")
        << R"({"colour": ["7c5436", "ff00", "00ff00", "000000"]})"
        << "Sale 1 (PremiumStash), Lost (PremiumStash)"
        << R"({"colour": ["00ff00", "000000"]})";
    QTest::newRow("a class is the game's name for it, and the classes are alternatives")
        << R"({"class": ["Necromancer", "Witch"]})"
        << "Maps (character)"
        << R"({"class": ["Witch"]})";
    QTest::newRow("a level within bounds; a tab has none")
        << R"({"level": {"min": 3, "max": 93}})"
        << "Gone (character)"
        << R"({})";
    QTest::newRow("a flag the entry has is true")
        << R"({"deleted": true})"
        << "Gone (character)"
        << R"({})";
    QTest::newRow("false of a flag: every place whose row does not say it")
        << R"({"deleted": false})"
        << "Sale 1 (PremiumStash), Sale 2 (QuadStash), Maps (MapStash), Lost (PremiumStash), "
           "Maps (character), Zed (character)"
        << R"({})";
    QTest::newRow("a flag the entry has not is false, and the character is known not to be deleted")
        << R"({"deleted": false, "class": true})"
        << "Maps (character)"
        << R"({})";
    QTest::newRow("each flag is its own")
        << R"({"current": true, "ruthless": false, "expired": false})"
        << "Maps (character)"
        << R"({})";
    QTest::newRow("a character of whom the list's fields are not known says none of them")
        << R"({"name": "Zed", "current": false})"
        << "Zed (character)"
        << R"({})";
    QTest::newRow("and is found by that")
        << R"({"kind": "character", "class": false})"
        << "Zed (character)"
        << R"({})";
    // Any key takes true or false, a time too, which is asked in no other
    // way (#995).
    QTest::newRow("the places whose items were never fetched, or nobody knows when")
        << R"({"fetched": false})"
        << "Sale 2 (QuadStash), Maps (MapStash), Lost (PremiumStash), Gone (character), "
           "Maps (character)"
        << R"({})";
    QTest::newRow("the places whose items were fetched")
        << R"({"fetched": true})"
        << "Sale 1 (PremiumStash), Zed (character)"
        << R"({})";
    QTest::newRow("the tabs in a folder that the list holds")
        << R"({"folder": true})"
        << "Sale 1 (PremiumStash), Sale 2 (QuadStash)"
        << R"({})";
    QTest::newRow("the tabs in none")
        << R"({"folder": false, "kind": "stash"})"
        << "Maps (MapStash), Lost (PremiumStash)"
        << R"({})";
    QTest::newRow("the tabs the game sent a colour of")
        << R"({"colour": true})"
        << "Sale 1 (PremiumStash), Lost (PremiumStash)"
        << R"({})";
    // clang-format on
}

void PlaceSelectorTest::aFolderMeansItsTabsAndIsNeverAPlace()
{
    QFETCH(QString, argument);
    QFETCH(QString, places);
    QFETCH(QString, matched_nothing);

    const LocationInventory inventory = ::places();
    const PlaceFacts facts = ::facts(inventory);
    const auto selected = selectPlaces(QJsonDocument::fromJson(argument.toUtf8()).object(), facts);
    QVERIFY2(selected.has_value(), qPrintable(selected.error_or(QString())));

    QStringList shown;
    for (const ItemLocation &place : selected->places) {
        QVERIFY(!place.isFolder());
        shown << ::shown(placeRow(place, facts));
    }
    QCOMPARE(shown.join(", "), places);
    QCOMPARE(selected->matched_nothing, QJsonDocument::fromJson(matched_nothing.toUtf8()).object());
}

// While a refresh runs two tabs can hold one position. The places come in
// one order all the same, so that a `limit` cuts the same rows at every call:
// of tabs at one position, the one of the lesser id first.
void PlaceSelectorTest::tabsAtOnePositionComeByTheirIds_data()
{
    QTest::addColumn<int>("tabs");

    QTest::newRow("two tabs") << 2;
    // More than a sort that keeps short ranges as they were leaves alone.
    QTest::newRow("forty tabs") << 40;
}

void PlaceSelectorTest::tabsAtOnePositionComeByTheirIds()
{
    QFETCH(int, tabs);

    std::vector<ItemLocation> listed{tab("a000000000", "First", "PremiumStash", 0)};
    QStringList expected{"a000000000"};
    for (int n = 1; n <= tabs; ++n) {
        const QString id = QString("b%1").arg(n, 9, 10, QChar('0'));
        listed.push_back(tab(id, "Twin", "PremiumStash", 7));
        expected << id;
    }
    listed.push_back(tab("a000000009", "Last", "PremiumStash", 9));
    expected << "a000000009";
    LocationInventory inventory;
    inventory.resetTo(listed);

    const auto selected = selectPlaces(QJsonValue(), facts(inventory));
    QVERIFY2(selected.has_value(), qPrintable(selected.error_or(QString())));
    QStringList ids;
    for (const ItemLocation &place : selected->places) {
        ids << place.id();
    }
    QCOMPARE(ids, expected);
}

// A row has a key for each thing that is said of the place, and no key for
// what says nothing of it: a tab in no folder, or in one the list does not
// hold, has no `folder`, a tab the game sent no colour of has no `colour`,
// and a character has nothing of what is a stash tab's alone, as a tab has
// nothing of a character's. A flag of the lists is another matter: the game
// sends one only where it is true, so a place whose entry has none is said
// to be false. What is not known at all is what the character list says of
// a character that a version before schema 6 stored.
void PlaceSelectorTest::aRowLeavesOutWhatSaysNothingOfThePlace_data()
{
    QTest::addColumn<QString>("id");
    QTest::addColumn<QString>("row");

    // clang-format off
    QTest::newRow("a public tab in a folder: the folder by its name, the colour as the game sends it, the time in UTC")
        << "a000000001"
        << R"({"checked":true,"colour":"7c5436","fetched":"2026-12-29T23:02:03Z","folder":"Sale","id":"a000000001","index":1,"items":6,"kind":"stash","locked":false,"name":"Sale 1","public":true,"type":"PremiumStash"})";
    QTest::newRow("a tab in no folder, of which the game sends no colour, never fetched")
        << "a000000003"
        << R"({"checked":true,"id":"a000000003","index":3,"items":4,"kind":"stash","locked":true,"name":"Maps","public":false,"type":"MapStash"})";
    QTest::newRow("a tab whose folder the list does not hold, with a colour of four digits, as sent")
        << "a000000004"
        << R"({"checked":true,"colour":"ff00","id":"a000000004","index":5,"items":4,"kind":"stash","locked":false,"name":"Lost","public":false,"type":"PremiumStash"})";
    QTest::newRow("a character: what the list says of it, and each flag the entry has not as false")
        << kMaps
        << R"({"checked":true,"class":"Necromancer","current":true,"deleted":false,"expired":false,"id":"7721635a97e27f4834b70cbd54fd6d0c0e058a46be8096dc86161acbb0e2738b","items":4,"kind":"character","level":94,"locked":true,"name":"Maps","ruthless":false})";
    QTest::newRow("a character the list flags as gone")
        << kGone
        << R"({"checked":true,"class":"Scion","current":false,"deleted":true,"expired":true,"id":"380692c638675c67bd16c769f671a2ab2b1531e4183e119cd5527cf74aacf1bf","items":4,"kind":"character","level":3,"locked":false,"name":"Gone","ruthless":true})";
    QTest::newRow("a character an earlier version stored: nothing of what the list says")
        << "zed"
        << R"({"checked":true,"fetched":"2026-12-29T23:02:03Z","id":"zed","items":3,"kind":"character","locked":false,"name":"Zed"})";
    // clang-format on
}

void PlaceSelectorTest::aRowLeavesOutWhatSaysNothingOfThePlace()
{
    QFETCH(QString, id);
    QFETCH(QString, row);

    const LocationInventory inventory = places();
    const PlaceFacts facts = ::facts(inventory);
    const auto selected = selectPlaces(QJsonObject{{"id", id}}, facts);
    QVERIFY2(selected.has_value(), qPrintable(selected.error_or(QString())));
    QCOMPARE(selected->places.size(), size_t(1));
    QCOMPARE(QString::fromUtf8(QJsonDocument(placeRow(selected->places.front(), facts))
                                   .toJson(QJsonDocument::Compact)),
             row);
}

// The row, the selector and what is said of the argument are printed from
// one table of fields (placeselector.cpp). So every key that a row has is
// said by `help`, and is one the argument takes: asked for what the row
// says, it means that place among others, and its own id then means it
// alone. The list of the tools names it too, with the keys of its kind, and
// says what a `kind` is, which nobody is to guess. The one key that cannot
// be asked for what the row says is a time: it is asked by true, as any key
// can be, and that means the place too wherever its row says the key.
void PlaceSelectorTest::everyKeyOfARowIsAKeyOfTheArgument()
{
    const LocationInventory inventory = places();
    const PlaceFacts facts = ::facts(inventory);
    const ControlArgument &argument = placesArgument();
    const QString listed = argument.schema.value("description").toString();

    const auto every = selectPlaces(QJsonValue(), facts);
    QVERIFY2(every.has_value(), qPrintable(every.error_or(QString())));
    QStringList keys;
    QStringList asked_by_true_alone;
    for (const ItemLocation &place : every->places) {
        const QJsonObject row = placeRow(place, facts);
        const QString kind = QString("`%1`").arg(row.value("kind").toString());
        QVERIFY2(listed.contains(kind), qPrintable(kind));
        for (auto said = row.begin(); said != row.end(); ++said) {
            const QString key = said.key();
            keys << key;
            QVERIFY2(argument.detail.contains(QString(" `%1` (").arg(key)), qPrintable(key));
            QVERIFY2(listed.contains(QString("`%1`").arg(key)), qPrintable(key));

            // A number is asked by bounds, and anything else by itself.
            const QJsonValue asked = said.value().isDouble()
                                         ? QJsonValue(QJsonObject{{"min", said.value()},
                                                                  {"max", said.value()}})
                                         : said.value();
            const auto selected = selectPlaces(QJsonObject{{key, asked}, {"id", place.id()}}, facts);
            if (!selected && selected.error().contains("is neither true nor false")) {
                asked_by_true_alone << key;
            } else {
                QVERIFY2(selected.has_value(), qPrintable(selected.error_or(QString())));
                QCOMPARE(selected->places.size(), size_t(1));
                QCOMPARE(selected->places.front().id(), place.id());
            }

            // Whether the row says the key: it does, unless it says false.
            // The place is among those asked for the one, and not among
            // those asked for the other.
            const bool says = said.value() != QJsonValue(false);
            for (const bool whether : {true, false}) {
                const auto by_whether = selectPlaces(QJsonObject{{key, whether}}, facts);
                QVERIFY2(by_whether.has_value(), qPrintable(by_whether.error_or(QString())));
                QCOMPARE(std::ranges::contains(by_whether->places, place.id(), &ItemLocation::id),
                         whether == says);
            }
        }
    }
    asked_by_true_alone.removeDuplicates();
    QCOMPARE(asked_by_true_alone, QStringList{"fetched"});
    // The places hold a tab in a folder with a colour and a character the
    // list says something of, so no key was left untried.
    keys.removeDuplicates();
    keys.sort();
    QCOMPARE(
        keys.join(' '),
        "checked class colour current deleted expired fetched folder id index items kind level "
        "locked name public ruthless type");
}

ACQ_TEST_GUILESS_MAIN(PlaceSelectorTest)

#include "tst_placeselector.moc"
