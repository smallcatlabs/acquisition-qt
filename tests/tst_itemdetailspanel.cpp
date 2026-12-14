// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include <QTest>

#include <QLabel>
#include <QSettings>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTabWidget>
#include <QTemporaryDir>

#include <memory>

#include "cruciblerecords.h"
#include "imagecache.h"
#include "itemlocation.h"
#include "itemsfromwire.h"
#include "locationinventory.h"
#include "poe/types/character.h"
#include "testfixtures.h"
#include "testsuite.h"
#include "ui/itemdetailspanel.h"
#include "util/json_readers.h"
#include "util/networkmanager.h"
#include "viewtranscript.h"

// The item details panel on its own (#298): it draws what it was last told,
// and a run of deferred items draws only the last. What it shows in the
// window is pinned in tst_mainwindow.
//
// A deferred item is drawn from the panel's 100 ms timer. A test that expects
// the draw waits for it (QTRY_COMPARE). A test that expects none waits a
// fixed time, past the timer were it running, and then looks: a slow machine
// can only let that check pass (#633).
class ItemDetailsPanelTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void deferredItemsDrawOnlyTheLast();
    void clearDropsADeferredItem();
    void shownItemSupersedesADeferredOne();
    void theItemAlreadyShownIsNotDrawnAgain();
    void fetchedImageOfAnotherItemIsIgnored();
    void allocatedCrucibleLinesAreShown();

private:
    // The items of the real reply character-guardian.json, by their names.
    std::shared_ptr<Item> item(const QString &pretty_name) const;

    Items m_items;
    ItemLocation m_location;
};

namespace {

    // A panel over a temporary settings file and image cache, offline.
    struct Panel
    {
        explicit Panel(const ItemLocation &location)
        {
            inventory.ResetTo({location});
            panel.initialize(settings, network, cache, inventory);
            name = panel.findChild<QLabel *>("nameLabel");
            image = panel.findChild<QLabel *>("imageLabel");
            secondLine = panel.findChild<QLabel *>("itemNameSecondLine");
        }

        QTemporaryDir dir;
        QSettings settings{dir.filePath("settings.ini"), QSettings::IniFormat};
        NetworkManager network;
        ImageCache cache{network, dir.filePath("cache")};
        LocationInventory inventory;
        ItemDetailsPanel panel;
        QSignalSpy requested{&panel, &ItemDetailsPanel::imageRequested};
        QLabel *name{nullptr};
        QLabel *image{nullptr};
        QLabel *secondLine{nullptr};
    };

} // namespace

void ItemDetailsPanelTest::initTestCase()
{
    // Keep any QStandardPaths lookup in Qt's test sandbox.
    QStandardPaths::setTestModeEnabled(true);
    const auto character = json::readCharacter(readScene("character-guardian.json"));
    QVERIFY(character);
    m_location = ItemLocation(*character);
    AppendWireItems(emptyGameData(), *character, m_location, m_items);
}

std::shared_ptr<Item> ItemDetailsPanelTest::item(const QString &pretty_name) const
{
    for (const auto &item : m_items) {
        if (item->PrettyName() == pretty_name) {
            return item;
        }
    }
    qFatal("ItemDetailsPanelTest: no %s", qPrintable(pretty_name));
}

void ItemDetailsPanelTest::deferredItemsDrawOnlyTheLast()
{
    Panel p(m_location);
    QVERIFY(p.name && p.image && p.secondLine);
    const auto belt = item("Darkness Enthroned Stygian Vise");
    const auto map = item("Map of Venom (Tier 16)");

    p.panel.showItemLater(belt);
    p.panel.showItemLater(map);
    QCOMPARE(p.requested.count(), 0);
    QTRY_COMPARE_WITH_TIMEOUT(p.requested.count(), 1, 1000);
    QCOMPARE(p.secondLine->text(), map->typeLine());
    QVERIFY(p.name->isHidden());
    QTest::qWait(200);
    QCOMPARE(p.requested.count(), 1);
}

// A later show wins: an item shown at once replaces one deferred before it,
// which is then not drawn as well (#298).
// Asked to show, later, the item it shows already, the panel has nothing to
// draw; after it was cleared, it has.
void ItemDetailsPanelTest::theItemAlreadyShownIsNotDrawnAgain()
{
    Panel p(m_location);
    const auto belt = item("Darkness Enthroned Stygian Vise");

    p.panel.showItem(belt);
    QCOMPARE(p.requested.count(), 1);
    p.panel.showItemLater(belt);
    QTest::qWait(200);
    QCOMPARE(p.requested.count(), 1);

    p.panel.clear();
    p.panel.showItemLater(belt);
    QTRY_COMPARE_WITH_TIMEOUT(p.requested.count(), 2, 1000);
}

void ItemDetailsPanelTest::shownItemSupersedesADeferredOne()
{
    Panel p(m_location);
    QVERIFY(p.secondLine);
    const auto belt = item("Darkness Enthroned Stygian Vise");
    const auto map = item("Map of Venom (Tier 16)");

    p.panel.showItemLater(belt);
    p.panel.showItem(map);
    QCOMPARE(p.requested.count(), 1);
    QCOMPARE(p.secondLine->text(), map->typeLine());
    QTest::qWait(200);
    QCOMPARE(p.requested.count(), 1);
    QCOMPARE(p.secondLine->text(), map->typeLine());
}

void ItemDetailsPanelTest::clearDropsADeferredItem()
{
    Panel p(m_location);
    p.panel.showItemLater(item("Darkness Enthroned Stygian Vise"));
    p.panel.clear();
    QTest::qWait(300);
    QCOMPARE(p.requested.count(), 0);
    QCOMPARE(p.name->text(), QString("Select an item"));
    QVERIFY(!p.name->isHidden());
}

void ItemDetailsPanelTest::fetchedImageOfAnotherItemIsIgnored()
{
    Panel p(m_location);
    p.panel.showItem(item("Darkness Enthroned Stygian Vise"));
    QCOMPARE(p.requested.count(), 1);
    const QString url = p.requested.at(0).at(0).toString();
    QCOMPARE(p.image->text(), QString("Loading..."));

    p.panel.onImageFetched(url + "?another");
    QCOMPARE(p.image->text(), QString("Loading..."));
    // Nothing is cached for the item's own url: the fetch failed.
    p.panel.onImageFetched(url);
    QCOMPARE(p.image->text(), QString("No image"));

    // Once nothing is shown, the item's image is not drawn.
    p.panel.showItem(item("Darkness Enthroned Stygian Vise"));
    QCOMPARE(p.image->text(), QString("Loading..."));
    p.panel.clear();
    p.panel.onImageFetched(url);
    QCOMPARE(p.image->text(), QString("Loading..."));
}

// #675: the panel shows the lines of the allocated nodes of an item's
// crucible tree on both of its tabs, the tooltip and the text, in the game's
// orange, and no line of a node that is not allocated. The bow as the stash
// API sent it; what the two tabs hold for any item is pinned in
// tst_mainwindow, and the text itself in tst_itemtooltiptext.
void ItemDetailsPanelTest::allocatedCrucibleLinesAreShown()
{
    const ItemLocation location = makeTestStashLocation();
    Panel p(location);
    auto *tabs = p.panel.findChild<QTabWidget *>("itemInfoTypeTabs");
    auto *tooltip = p.panel.findChild<QLabel *>("propertiesLabel");
    auto *text = p.panel.findChild<QLabel *>("itemTextTooltip");
    QVERIFY(tabs && tooltip && text);

    p.panel.showItem(std::make_shared<Item>(makeTestItem(kCrucibleBow, location)));
    const QString crucible = "<font color='#ff7339'>Adds 7 to 16 Physical Damage<br>"
                             "+12% to Quality<br>"
                             "30% reduced Attribute Requirements<br>"
                             "Socketed Gems are Supported by Level 10 Iron Grip Support</font>";
    QVERIFY2(tooltip->text().contains(crucible), qPrintable(tooltip->text()));
    QVERIFY2(text->text().contains(crucible), qPrintable(text->text()));
    // Node 1 of the bow's tree, which is not allocated.
    QVERIFY(!tooltip->text().contains("+0.6% to Critical Strike Chance"));
    QVERIFY(!text->text().contains("+0.6% to Critical Strike Chance"));
    tabs->setCurrentWidget(tabs->widget(0));
    saveTestScreenshot(p.panel, "bow-tooltip");
    tabs->setCurrentWidget(tabs->widget(1));
    saveTestScreenshot(p.panel, "bow-text");
}

ACQ_TEST_MAIN(ItemDetailsPanelTest)

#include "tst_itemdetailspanel.moc"
