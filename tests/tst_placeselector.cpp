// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include <QJsonDocument>
#include <QJsonObject>
#include <QTest>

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

    ItemLocation Tab(const QString &id,
                     const QString &name,
                     const QString &type,
                     unsigned index,
                     const QString &folder = {},
                     const QString &colour = {})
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
        return ItemLocation(stash, "pc");
    }

    ItemLocation Character(const QString &name)
    {
        poe::Character character;
        character.id = name.toLower();
        character.name = name;
        return ItemLocation(character, "pc");
    }

    // An account's places: a folder of two tabs, a folder of none, a tab in
    // no folder, a tab whose folder the list does not hold, and two
    // characters, of which one has the name of a tab.
    LocationInventory Places()
    {
        LocationInventory inventory;
        inventory.ResetTo({
            Tab("f000000001", "Sale", "Folder", 0),
            Tab("a000000001", "Sale 1", "PremiumStash", 1, "f000000001", "7c5436"),
            Tab("a000000002", "Sale 2", "QuadStash", 2, "f000000001"),
            Tab("a000000003", "Maps", "MapStash", 3),
            Tab("f000000002", "Old", "Folder", 4),
            Tab("a000000004", "Lost", "PremiumStash", 5, "f000000009"),
            Character("Maps"),
            Character("Zed"),
        });
        return inventory;
    }

    // What is known of the places besides what they hold. Every place's
    // refresh checkbox is checked but that of "Sale 2"; a price keeps "Maps",
    // the tab and the character, refreshed; a place holds as many items as
    // its name has letters; and the items of "Sale 1" and of "Zed" were
    // fetched, at a time the store wrote two hours east of UTC.
    PlaceFacts Facts(const LocationInventory &inventory)
    {
        return {.inventory = inventory,
                .checked = [](const ItemLocation &place) { return place.tab_label() != "Sale 2"; },
                .locked = [](const ItemLocation &place) { return PlaceName(place) == "Maps"; },
                .items = [](const ItemLocation &place) { return int(PlaceName(place).size()); },
                .fetched =
                    [](const ItemLocation &place) {
                        const QString name = PlaceName(place);
                        return ((name == "Sale 1") || (name == "Zed"))
                                   ? QDateTime::fromString("2026-12-30T01:02:03.456+02:00",
                                                           Qt::ISODateWithMs)
                                   : QDateTime();
                    }};
    }

    // A place as the cases below write it: its name, and its type or, for a
    // character, which has none, its kind.
    QString Shown(const QJsonObject &row)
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
           "Maps (character), Zed (character)"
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
        << "Maps (MapStash), Lost (PremiumStash), Maps (character), Zed (character)"
        << R"({})";
    QTest::newRow("a flag of a tab and of a character alike")
        << R"({"locked": true})"
        << "Maps (MapStash), Maps (character)"
        << R"({})";
    QTest::newRow("keys of three kinds narrow each other")
        << R"({"kind": "stash", "locked": false, "index": {"max": 2}})"
        << "Sale 1 (PremiumStash), Sale 2 (QuadStash)"
        << R"({})";
    // clang-format on
}

void PlaceSelectorTest::aFolderMeansItsTabsAndIsNeverAPlace()
{
    QFETCH(QString, argument);
    QFETCH(QString, places);
    QFETCH(QString, matched_nothing);

    const LocationInventory inventory = Places();
    const PlaceFacts facts = Facts(inventory);
    const auto selected = SelectPlaces(QJsonDocument::fromJson(argument.toUtf8()).object(), facts);
    QVERIFY2(selected.has_value(), qPrintable(selected.error_or(QString())));

    QStringList shown;
    for (const ItemLocation &place : selected->places) {
        QVERIFY(!place.IsFolder());
        shown << Shown(PlaceRow(place, facts));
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

    std::vector<ItemLocation> listed{Tab("a000000000", "First", "PremiumStash", 0)};
    QStringList expected{"a000000000"};
    for (int n = 1; n <= tabs; ++n) {
        const QString id = QString("b%1").arg(n, 9, 10, QChar('0'));
        listed.push_back(Tab(id, "Twin", "PremiumStash", 7));
        expected << id;
    }
    listed.push_back(Tab("a000000009", "Last", "PremiumStash", 9));
    expected << "a000000009";
    LocationInventory inventory;
    inventory.ResetTo(listed);

    const auto selected = SelectPlaces(QJsonValue(), Facts(inventory));
    QVERIFY2(selected.has_value(), qPrintable(selected.error_or(QString())));
    QStringList ids;
    for (const ItemLocation &place : selected->places) {
        ids << place.id();
    }
    QCOMPARE(ids, expected);
}

// A row has a key for each thing that is said of the place, and no key for
// what says nothing of it: a tab in no folder, or in one the list does not
// hold, has no `folder`, and a character has nothing of what is a stash
// tab's alone.
void PlaceSelectorTest::aRowLeavesOutWhatSaysNothingOfThePlace_data()
{
    QTest::addColumn<QString>("id");
    QTest::addColumn<QString>("row");

    // clang-format off
    QTest::newRow("a tab in a folder: the folder by its name, the colour as the game sends it, the time in UTC")
        << "a000000001"
        << R"({"checked":true,"colour":"7c5436","fetched":"2026-12-29T23:02:03Z","folder":"Sale","id":"a000000001","index":1,"items":6,"kind":"stash","locked":false,"name":"Sale 1","type":"PremiumStash"})";
    QTest::newRow("a tab in no folder, of which the game sends no colour, never fetched")
        << "a000000003"
        << R"({"checked":true,"colour":"000000","id":"a000000003","index":3,"items":4,"kind":"stash","locked":true,"name":"Maps","type":"MapStash"})";
    QTest::newRow("a tab whose folder the list does not hold")
        << "a000000004"
        << R"({"checked":true,"colour":"000000","id":"a000000004","index":5,"items":4,"kind":"stash","locked":false,"name":"Lost","type":"PremiumStash"})";
    QTest::newRow("a character")
        << "zed"
        << R"({"checked":true,"fetched":"2026-12-29T23:02:03Z","id":"zed","items":3,"kind":"character","locked":false,"name":"Zed"})";
    // clang-format on
}

void PlaceSelectorTest::aRowLeavesOutWhatSaysNothingOfThePlace()
{
    QFETCH(QString, id);
    QFETCH(QString, row);

    const LocationInventory inventory = Places();
    const PlaceFacts facts = Facts(inventory);
    const auto selected = SelectPlaces(QJsonObject{{"id", id}}, facts);
    QVERIFY2(selected.has_value(), qPrintable(selected.error_or(QString())));
    QCOMPARE(selected->places.size(), size_t(1));
    QCOMPARE(QString::fromUtf8(QJsonDocument(PlaceRow(selected->places.front(), facts))
                                   .toJson(QJsonDocument::Compact)),
             row);
}

// The row, the selector and what is said of the argument are printed from
// one table of fields (placeselector.cpp). So every key that a row has is
// said by `help`, and is one the argument takes: asked for what the row
// says, it means that place among others, and its own id then means it
// alone. The list of the tools names it too, with the keys of its kind. The
// one key that is answered and not asked is a time, and is refused in a
// sentence that says so.
void PlaceSelectorTest::everyKeyOfARowIsAKeyOfTheArgument()
{
    const LocationInventory inventory = Places();
    const PlaceFacts facts = Facts(inventory);
    const ControlArgument &argument = PlacesArgument();
    const QString listed = argument.schema.value("description").toString();

    const auto every = SelectPlaces(QJsonValue(), facts);
    QVERIFY2(every.has_value(), qPrintable(every.error_or(QString())));
    QStringList keys;
    QStringList never_asked;
    for (const ItemLocation &place : every->places) {
        const QJsonObject row = PlaceRow(place, facts);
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
            const auto selected = SelectPlaces(QJsonObject{{key, asked}, {"id", place.id()}}, facts);
            if (!selected && selected.error().contains("is a time, which a row says")) {
                never_asked << key;
                continue;
            }
            QVERIFY2(selected.has_value(), qPrintable(selected.error_or(QString())));
            QCOMPARE(selected->places.size(), size_t(1));
            QCOMPARE(selected->places.front().id(), place.id());
        }
    }
    never_asked.removeDuplicates();
    QCOMPARE(never_asked, QStringList{"fetched"});
    // The places hold a tab in a folder and a character, so no key was left
    // untried.
    keys.removeDuplicates();
    keys.sort();
    QCOMPARE(keys.join(' '), "checked colour fetched folder id index items kind locked name type");
}

ACQ_TEST_GUILESS_MAIN(PlaceSelectorTest)

#include "tst_placeselector.moc"
