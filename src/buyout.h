// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2014 Ilya Zhuravlev

#pragma once

#include <QDateTime>
#include <QObject>
#include <QString>

#include <map>
#include <optional>

#include "currency.h"

// The amount of a price: its value and, for a ratio, the lot it prices.
// Two of them are equal when they are the same numbers, exactly. That is
// the comparison wherever two prices have to be one: the amount a price
// editor shows for several rows, and whether two prices are the same
// (Buyout::operator==).
struct PriceAmount
{
    double value{0.0};
    std::optional<double> lot{};

    bool operator==(const PriceAmount &) const = default;
    // As it is written: "5", "1.5", or a ratio, "22/10".
    QString AsText() const;
};

struct Buyout
{
    Q_GADGET
public:
    enum BuyoutType {
        BUYOUT_TYPE_IGNORE,
        BUYOUT_TYPE_BUYOUT,
        BUYOUT_TYPE_FIXED,
        // Retired (#568): the price editor never writes it and the game's
        // "~c/o" is no price (ParseGamePrice). A price stored with it by an
        // earlier version is still read, shown and posted, so that nothing
        // the user set is dropped.
        BUYOUT_TYPE_CURRENT_OFFER,
        BUYOUT_TYPE_NO_PRICE,
        BUYOUT_TYPE_INHERIT,
    };
    Q_ENUM(BuyoutType)

    enum BuyoutSource {
        BUYOUT_SOURCE_NONE,
        BUYOUT_SOURCE_MANUAL,
        BUYOUT_SOURCE_GAME,
        BUYOUT_SOURCE_AUTO,
    };
    Q_ENUM(BuyoutSource)

    using BuyoutTypeMap = std::map<BuyoutType, QString>;
    using BuyoutSourceMap = std::map<BuyoutSource, QString>;

    Buyout() = default;
    Buyout(double in_value, BuyoutType in_type, Currency in_currency, QDateTime in_last_update)
        : value(in_value)
        , type(in_type)
        , currency(in_currency)
        , last_update(in_last_update)
    {}

    double value{0.0};
    BuyoutType type{BuyoutType::BUYOUT_TYPE_INHERIT};
    BuyoutSource source{BUYOUT_SOURCE_MANUAL};
    Currency currency{CurrencyType::CURRENCY_NONE};
    QDateTime last_update;
    bool inherited{false};

    // The same price, to the number: everything but the date, the amount
    // exactly (PriceAmount). A price is written unless it is the one stored
    // (BuyoutManager::Set, SetTab), and a tab's name gives a new price
    // unless it is the one the name gave before (SetStashTabLocations).
    // Amounts within a millionth of each other were once called equal
    // (#672).
    bool operator==(const Buyout &o) const;
    bool operator!=(const Buyout &o) const;
    bool IsNull() const
    {
        return (value == 0.0) && !m_lot && (type == BuyoutType::BUYOUT_TYPE_INHERIT)
               && (source == BUYOUT_SOURCE_MANUAL) && (currency == CurrencyType::CURRENCY_NONE)
               && last_update.isNull() && (inherited == false);
    }
    bool IsValid() const;
    bool IsActive() const;
    bool IsInherited() const { return inherited || type == BuyoutType::BUYOUT_TYPE_INHERIT; }
    bool IsPostable() const;
    bool IsPriced() const;
    bool IsGameSet() const;
    bool RequiresRefresh() const;

    static BuyoutType TagAsBuyoutType(QString tag);
    static BuyoutSource TagAsBuyoutSource(QString tag);

    QString AsText() const;
    PriceAmount Amount() const { return PriceAmount{.value = value, .lot = m_lot}; }
    // The amount as it is written: "5", "1.5", or a ratio, "22/10".
    QString AmountAsText() const { return Amount().AsText(); }
    // What one item costs: the value, or for a ratio the value over its lot.
    double UnitValue() const;
    // The price is a ratio, for a lot of the item. Such a price is one only
    // of an item that stacks (Item::Stacks).
    bool IsRatio() const { return m_lot.has_value(); }
    const QString &BuyoutTypeAsTag() const;
    const QString &BuyoutTypeAsPrefix() const;
    const QString &BuyoutSourceAsTag() const;
    const QString &CurrencyAsTag() const;
    const QString &CurrencyAsWord() const;

private:
    // The lot a ratio prices: "~price 22/10 chaos" asks 22 chaos (value) for
    // 10 of the item, and is kept as the game wrote it, never reduced
    // (trade-ground-truth T2). Only the game writes one (ParseGamePrice); a
    // price set in Acquisition is for one item and has none (#25).
    std::optional<double> m_lot;
    friend Buyout ParseGamePrice(const QString &text);

    static const QString m_buyout_type_error;
    static const BuyoutTypeMap m_buyout_type_as_tag;
    static const BuyoutTypeMap m_buyout_type_as_prefix;
    static const BuyoutSourceMap m_buyout_source_as_tag;
};

// The price a game note or a tab's name sets: "~b/o 5 chaos", "~price 1.5
// divine", or a ratio, "~price 22/10 chaos", anything before or after it
// tolerated. An active buyout with the game's source, and no date (the game
// does not say when it was set); an inactive, null buyout when the text
// names no price this build can read. "~c/o", which the trade site ignores
// (trade-ground-truth T18), and an amount of zero are no price either, and
// each is an error in the log (#568).
Buyout ParseGamePrice(const QString &text);

// What an item's note sets: a price (ParseGamePrice), or for "~skip", which
// the game writes for "Do not index" (trade-ground-truth T10), an [Ignore]
// with the game's source (#663). It is known only as an item's note, so a
// tab's name is not read for it.
Buyout ParseItemNote(const QString &note);

using BuyoutType = Buyout::BuyoutType;
using BuyoutSource = Buyout::BuyoutSource;
