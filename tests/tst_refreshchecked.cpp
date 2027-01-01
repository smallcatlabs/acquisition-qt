// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include <QTest>

#include "buyoutmanager.h"
#include "itemlocation.h"
#include "testfixtures.h"
#include "testsuite.h"

// #282: the rule lives in BuyoutManager::setRefreshChecked, so no caller
// can store a flag under the empty id of the By-Item header row, or for a
// refresh-locked tab (the checkbox click already refused those).

class RefreshCheckedTest : public QObject
{
    Q_OBJECT

private slots:
    void storesTabFlags();
    void refusesInvalidLocation();
    void refusesLockedTab();
};

void RefreshCheckedTest::storesTabFlags()
{
    BuyoutManagerFixture fixture;
    auto &manager = *fixture.manager;
    const ItemLocation tab = makeTestStashLocation("stash-alpha", "Alpha", 0);

    QVERIFY(manager.getRefreshChecked(tab)); // checked by default
    QVERIFY(manager.setRefreshChecked(tab, false));
    QVERIFY(!manager.getRefreshChecked(tab));
    QVERIFY(manager.setRefreshChecked(tab, true));
    QVERIFY(manager.getRefreshChecked(tab));
}

void RefreshCheckedTest::refusesInvalidLocation()
{
    BuyoutManagerFixture fixture;
    auto &manager = *fixture.manager;

    QVERIFY(!manager.setRefreshChecked(ItemLocation(), false));
    QVERIFY(manager.getRefreshChecked(ItemLocation()));
}

void RefreshCheckedTest::refusesLockedTab()
{
    BuyoutManagerFixture fixture;
    auto &manager = *fixture.manager;
    const ItemLocation tab = makeTestStashLocation("stash-priced", "Priced", 2);

    manager.addRefreshLocks({tab.id()});
    QVERIFY(!manager.setRefreshChecked(tab, false));
    // Once the lock lifts, the tab is back to its stored (default) flag:
    // the unchecking made while it was locked was never stored.
    manager.setRefreshLocks({});
    QVERIFY(manager.getRefreshChecked(tab));
}

ACQ_TEST_GUILESS_MAIN(RefreshCheckedTest)

#include "tst_refreshchecked.moc"
