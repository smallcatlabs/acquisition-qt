// SPDX-License-Identifier: GPL-3.0-or-later

#include <QMetaEnum>
#include <QTest>

#include "buyout.h"
#include "column.h"
#include "testsuite.h"

#include <array>

class BuyoutTest : public QObject
{
    Q_OBJECT

private slots:
    void nullSemantics();
    void statePredicates();
    void pricesLessThanAMillionthApartAreNotEqual();
    void aPriceIsWrittenWithItsCurrencysWord();
    void typesKeepTheirTagsAndPrefixes();
    void sourcesKeepTheirTags();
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

// The tags are stored in both price tables, and the prefixes are in every
// forum shop post: neither may ever change. An empty tag is not a null one,
// which SQLite would refuse in a NOT NULL column. A tag this build does not
// know reads as a price inherited.
void BuyoutTest::typesKeepTheirTagsAndPrefixes()
{
    struct Row
    {
        BuyoutType type;
        const char *tag;
        const char *prefix;
    };
    constexpr std::array rows{
        Row{Buyout::BUYOUT_TYPE_IGNORE, "[ignore]", ""},
        Row{Buyout::BUYOUT_TYPE_BUYOUT, "b/o", " ~b/o "},
        Row{Buyout::BUYOUT_TYPE_FIXED, "price", " ~price "},
        Row{Buyout::BUYOUT_TYPE_CURRENT_OFFER, "c/o", " ~c/o "},
        Row{Buyout::BUYOUT_TYPE_NO_PRICE, "no price", ""},
        Row{Buyout::BUYOUT_TYPE_INHERIT, "", ""},
    };
    QCOMPARE(int(rows.size()), QMetaEnum::fromType<BuyoutType>().keyCount());
    for (const Row &row : rows) {
        Buyout buyout;
        buyout.type = row.type;
        QCOMPARE(buyout.BuyoutTypeAsTag(), QString(row.tag));
        QVERIFY(!buyout.BuyoutTypeAsTag().isNull());
        QCOMPARE(buyout.BuyoutTypeAsPrefix(), QString(row.prefix));
        QCOMPARE(Buyout::TagAsBuyoutType(row.tag), row.type);
    }
    QCOMPARE(Buyout::TagAsBuyoutType("bid"), Buyout::BUYOUT_TYPE_INHERIT);
    QCOMPARE(Buyout::TagAsBuyoutType("B/O"), Buyout::BUYOUT_TYPE_INHERIT);
    QCOMPARE(Buyout::TagAsBuyoutType(QString()), Buyout::BUYOUT_TYPE_INHERIT);
}

// The sources' tags are stored beside the types' and keep the same rules; one
// this build does not know reads as no source.
void BuyoutTest::sourcesKeepTheirTags()
{
    struct Row
    {
        BuyoutSource source;
        const char *tag;
    };
    constexpr std::array rows{
        Row{Buyout::BUYOUT_SOURCE_NONE, ""},
        Row{Buyout::BUYOUT_SOURCE_MANUAL, "manual"},
        Row{Buyout::BUYOUT_SOURCE_GAME, "game"},
        Row{Buyout::BUYOUT_SOURCE_AUTO, "auto"},
    };
    QCOMPARE(int(rows.size()), QMetaEnum::fromType<BuyoutSource>().keyCount());
    for (const Row &row : rows) {
        Buyout buyout;
        buyout.source = row.source;
        QCOMPARE(buyout.BuyoutSourceAsTag(), QString(row.tag));
        QVERIFY(!buyout.BuyoutSourceAsTag().isNull());
        QCOMPARE(Buyout::TagAsBuyoutSource(row.tag), row.source);
    }
    QCOMPARE(Buyout::TagAsBuyoutSource("import"), Buyout::BUYOUT_SOURCE_NONE);
    QCOMPARE(Buyout::TagAsBuyoutSource("Manual"), Buyout::BUYOUT_SOURCE_NONE);
    QCOMPARE(Buyout::TagAsBuyoutSource(QString()), Buyout::BUYOUT_SOURCE_NONE);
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
