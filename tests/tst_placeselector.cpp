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

// The places the control's tools select (src/control/placeselector.h, #930),
// for what the scenario files of `check control tabs` cannot say: the scenes
// a scenario is served hold no folder, no account with both stash tabs and
// characters, and no two places of one name. Every other rule of the
// selector is a line of tests/scenarios/regular/local-control-*.scenario.
class PlaceSelectorTest : public QObject
{
    Q_OBJECT

private slots:
    void aFolderMeansItsTabsAndIsNeverAPlace_data();
    void aFolderMeansItsTabsAndIsNeverAPlace();

    void tabsAtOnePositionComeByTheirIds_data();
    void tabsAtOnePositionComeByTheirIds();
};

namespace {

    ItemLocation Tab(const QString &id,
                     const QString &name,
                     const QString &type,
                     unsigned index,
                     const QString &folder = {})
    {
        poe::StashTab stash;
        stash.id = id;
        stash.name = name;
        stash.type = type;
        stash.index = index;
        if (!folder.isEmpty()) {
            stash.folder = folder;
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
            Tab("a000000001", "Sale 1", "PremiumStash", 1, "f000000001"),
            Tab("a000000002", "Sale 2", "QuadStash", 2, "f000000001"),
            Tab("a000000003", "Maps", "MapStash", 3),
            Tab("f000000002", "Old", "Folder", 4),
            Tab("a000000004", "Lost", "PremiumStash", 5, "f000000009"),
            Character("Maps"),
            Character("Zed"),
        });
        return inventory;
    }

    // Every tab's refresh checkbox is checked but that of "Sale 2".
    bool Checked(const ItemLocation &place)
    {
        return place.tab_label() != "Sale 2";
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
           "Maps (Character), Zed (Character)"
        << R"({})";
    QTest::newRow("a folder's name means the tabs in it")
        << R"({"names": ["Sale"]})"
        << "Sale 1 (PremiumStash), Sale 2 (QuadStash)"
        << R"({})";
    QTest::newRow("the type Folder means the tabs in the folders that are known")
        << R"({"types": ["Folder"]})"
        << "Sale 1 (PremiumStash), Sale 2 (QuadStash)"
        << R"({})";
    QTest::newRow("a folder that holds no tab matches nothing")
        << R"({"names": ["Old", "Sale 1"]})"
        << "Sale 1 (PremiumStash)"
        << R"({"names": ["Old"]})";
    QTest::newRow("a folder's tabs are narrowed by type as other tabs are")
        << R"({"names": ["Sale"], "types": ["QuadStash"]})"
        << "Sale 2 (QuadStash)"
        << R"({})";
    QTest::newRow("and by the checkbox, which is each tab's own")
        << R"({"names": ["Sale"], "checked": true})"
        << "Sale 1 (PremiumStash)"
        << R"({})";
    QTest::newRow("a tab and a character of one name are both meant")
        << R"({"names": ["Maps"]})"
        << "Maps (MapStash), Maps (Character)"
        << R"({})";
    QTest::newRow("the type tells them apart")
        << R"({"names": ["Maps"], "types": ["Character"]})"
        << "Maps (Character)"
        << R"({})";
    QTest::newRow("types are alternatives: the tabs in folders, and the characters")
        << R"({"types": ["Folder", "Character"]})"
        << "Sale 1 (PremiumStash), Sale 2 (QuadStash), Maps (Character), Zed (Character)"
        << R"({})";
    QTest::newRow("of two places of one name, an id means one")
        << R"({"names": ["Maps"], "ids": ["a000000003"]})"
        << "Maps (MapStash)"
        << R"({})";
    QTest::newRow("a folder's id means the tabs in it, as its name does")
        << R"({"ids": ["f000000001", "zed", "b000000000"]})"
        << "Sale 1 (PremiumStash), Sale 2 (QuadStash), Zed (Character)"
        << R"({"ids": ["b000000000"]})";
    // clang-format on
}

void PlaceSelectorTest::aFolderMeansItsTabsAndIsNeverAPlace()
{
    QFETCH(QString, argument);
    QFETCH(QString, places);
    QFETCH(QString, matched_nothing);

    const LocationInventory inventory = Places();
    const auto selected = SelectPlaces(QJsonDocument::fromJson(argument.toUtf8()).object(),
                                       inventory,
                                       &Checked);
    QVERIFY2(selected.has_value(), qPrintable(selected.error_or(QString())));

    QStringList shown;
    for (const ItemLocation &place : selected->places) {
        QVERIFY(!place.IsFolder());
        shown << QString("%1 (%2)").arg(PlaceName(place), PlaceType(place));
    }
    QCOMPARE(shown.join(", "), places);
    QCOMPARE(selected->matched_nothing, QJsonDocument::fromJson(matched_nothing.toUtf8()).object());

    // The folder a row names is the one the tab is in, where it is known.
    for (const ItemLocation &place : selected->places) {
        const ItemLocation *folder = PlaceFolder(place, inventory);
        QCOMPARE(folder ? PlaceName(*folder) : QString(),
                 place.tab_label().startsWith("Sale ") ? QString("Sale") : QString());
    }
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

    const auto selected = SelectPlaces(QJsonValue(), inventory, &Checked);
    QVERIFY2(selected.has_value(), qPrintable(selected.error_or(QString())));
    QStringList ids;
    for (const ItemLocation &place : selected->places) {
        ids << place.id();
    }
    QCOMPARE(ids, expected);
}

ACQ_TEST_GUILESS_MAIN(PlaceSelectorTest)

#include "tst_placeselector.moc"
