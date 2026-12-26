// SPDX-License-Identifier: GPL-3.0-or-later

#include <QTest>

#include "buyout.h"
#include "column.h"
#include "testsuite.h"

class BuyoutTest : public QObject
{
    Q_OBJECT

private slots:
    void nullSemantics();
    void statePredicates();
    void pricesLessThanAMillionthApartAreNotEqual();
    void aPriceIsWrittenWithItsCurrencysWord();
    void lastUpdateCountsWholeUnits_data();
    void lastUpdateCountsWholeUnits();
};

void BuyoutTest::nullSemantics()
{
    const Buyout nullBuyout;
    QVERIFY(nullBuyout.IsNull());

    Buyout changedValue;
    changedValue.value = 1.0;
    QVERIFY(!changedValue.IsNull());

    Buyout changedType;
    changedType.type = Buyout::BUYOUT_TYPE_BUYOUT;
    QVERIFY(!changedType.IsNull());

    Buyout changedSource;
    changedSource.source = Buyout::BUYOUT_SOURCE_GAME;
    QVERIFY(!changedSource.IsNull());

    Buyout changedCurrency;
    changedCurrency.currency = Currency::CURRENCY_CHAOS_ORB;
    QVERIFY(!changedCurrency.IsNull());

    Buyout changedLastUpdate;
    changedLastUpdate.last_update = QDateTime::fromSecsSinceEpoch(1);
    QVERIFY(!changedLastUpdate.IsNull());

    Buyout changedInherited;
    changedInherited.inherited = true;
    QVERIFY(!changedInherited.IsNull());
}

void BuyoutTest::statePredicates()
{
    const Buyout nullBuyout;
    QVERIFY(nullBuyout.IsInherited());
    QVERIFY(!nullBuyout.IsActive());
    QVERIFY(!nullBuyout.RequiresRefresh());

    Buyout inheritedPrice(5.0,
                          Buyout::BUYOUT_TYPE_BUYOUT,
                          Currency::CURRENCY_CHAOS_ORB,
                          QDateTime::fromSecsSinceEpoch(1));
    inheritedPrice.inherited = true;
    QVERIFY(inheritedPrice.IsInherited());
    QVERIFY(inheritedPrice.IsActive());
    QVERIFY(inheritedPrice.RequiresRefresh());

    Buyout priced(5.0,
                  Buyout::BUYOUT_TYPE_BUYOUT,
                  Currency::CURRENCY_CHAOS_ORB,
                  QDateTime::fromSecsSinceEpoch(1));
    QVERIFY(!priced.IsInherited());
    QVERIFY(priced.IsActive());
    QVERIFY(priced.RequiresRefresh());

    Buyout ignored;
    ignored.type = Buyout::BUYOUT_TYPE_IGNORE;
    QVERIFY(!ignored.IsInherited());
    QVERIFY(ignored.IsActive());
    QVERIFY(!ignored.RequiresRefresh());

    Buyout noPrice;
    noPrice.type = Buyout::BUYOUT_TYPE_NO_PRICE;
    QVERIFY(!noPrice.IsInherited());
    QVERIFY(noPrice.IsActive());
    QVERIFY(noPrice.RequiresRefresh());
}

// #672. Two prices are equal when they are the same price, to the number.
// The comparison called amounts within a millionth of each other equal
// (since 2015, for a copying of tab prices that is gone), so 1 chaos was
// 1.0000005 chaos. The date is no part of a price's identity, as before.
void BuyoutTest::pricesLessThanAMillionthApartAreNotEqual()
{
    const QDateTime when = QDateTime::fromSecsSinceEpoch(1);
    const Buyout one(1.0, Buyout::BUYOUT_TYPE_BUYOUT, Currency::CURRENCY_CHAOS_ORB, when);
    const Buyout nearly(1.0000005, Buyout::BUYOUT_TYPE_BUYOUT, Currency::CURRENCY_CHAOS_ORB, when);
    QVERIFY(!(one == nearly));
    QVERIFY(one != nearly);

    Buyout later = one;
    later.last_update = QDateTime::fromSecsSinceEpoch(2);
    QVERIFY(one == later);
    QVERIFY(!(one != later));
}

// #426. The text of a price, as the Price column and a priced tab's title
// show it.
void BuyoutTest::aPriceIsWrittenWithItsCurrencysWord()
{
    const QDateTime when = QDateTime::fromSecsSinceEpoch(1);
    const Buyout jewellers(5, Buyout::BUYOUT_TYPE_BUYOUT, Currency::CURRENCY_JEWELLERS_ORB, when);
    QCOMPARE(jewellers.AsText(), QString("b/o 5 jewellers"));
    QCOMPARE(jewellers.CurrencyAsTag(), QString("jew"));

    const Buyout chaos(5, Buyout::BUYOUT_TYPE_FIXED, Currency::CURRENCY_CHAOS_ORB, when);
    QCOMPARE(chaos.AsText(), QString("price 5 chaos"));
}

// The Last Update column's text: the largest unit of which at least one
// whole one has passed, counted whole.
void BuyoutTest::lastUpdateCountsWholeUnits_data()
{
    QTest::addColumn<qint64>("secondsAgo");
    QTest::addColumn<QString>("text");

    constexpr qint64 minute = 60;
    constexpr qint64 hour = 60 * minute;
    constexpr qint64 day = 24 * hour;

    QTest::newRow("a time to come") << -hour << "just now";
    QTest::newRow("four seconds") << qint64(4) << "just now";
    QTest::newRow("five seconds") << qint64(5) << "5 seconds ago";
    QTest::newRow("a minute") << minute << "1 minute ago";
    QTest::newRow("an hour and a half") << hour + 30 * minute << "1 hour ago";
    QTest::newRow("a day and 23 hours") << day + 23 * hour << "1 day ago";
    QTest::newRow("30 days") << 30 * day << "1 month ago";
    QTest::newRow("60 days") << 60 * day << "2 months ago";
    QTest::newRow("100 days") << 100 * day << "3 months ago";
    QTest::newRow("364 days") << 364 * day << "12 months ago";
    QTest::newRow("365 days") << 365 * day << "1 year ago";
    QTest::newRow("366 days") << 366 * day << "1 year ago";
    QTest::newRow("800 days") << 800 * day << "2 years ago";
}

void BuyoutTest::lastUpdateCountsWholeUnits()
{
    QFETCH(qint64, secondsAgo);
    QFETCH(QString, text);

    const QDateTime now = QDateTime::fromSecsSinceEpoch(1'700'000'000);
    QCOMPARE(DateColumn::TimeAgoInWords(now.addSecs(-secondsAgo), now), text);
}

ACQ_TEST_GUILESS_MAIN(BuyoutTest)

#include "tst_buyout.moc"
