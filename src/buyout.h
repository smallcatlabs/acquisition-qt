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
// editor shows for several rows, and the price that copies of one item take
// (ApplyBuyout). Buyout's own comparison is for "has the price changed",
// and calls values within a millionth of each other equal.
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

    typedef std::map<BuyoutType, QString> BuyoutTypeMap;
    typedef std::map<BuyoutSource, QString> BuyoutSourceMap;

    Buyout() = default;
    Buyout(double m_value, BuyoutType m_type, Currency m_currency, QDateTime m_last_update)
        : value(m_value)
        , type(m_type)
        , currency(m_currency)
        , last_update(m_last_update)
    {}

    double value{0.0};
    BuyoutType type{BuyoutType::BUYOUT_TYPE_INHERIT};
    BuyoutSource source{BUYOUT_SOURCE_MANUAL};
    Currency currency{CurrencyType::CURRENCY_NONE};
    QDateTime last_update;
    bool inherited{false};

    bool operator==(const Buyout &o) const;
    bool operator!=(const Buyout &o) const;
    bool IsNull() const
    {
        return (value == 0.0) && !m_lot && (type == BuyoutType::BUYOUT_TYPE_INHERIT)
               && (source == BUYOUT_SOURCE_MANUAL) && (currency == CurrencyType::CURRENCY_NONE)
               && last_update.isNull() && (inherited == false);
    };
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
    // The same price, to the number: equal as operator== has it, which
    // looks at everything but the date and lets the amount be a millionth
    // off, and with the same amount exactly (PriceAmount). It is the
    // question wherever a price is to be stored or shown as one: a price is
    // written unless it is exactly the one stored (BuyoutManager::Set,
    // SetTab), and copies of an item take one price when the prices
    // composed for them are exactly one (PlanPriceEdit).
    bool IsExactly(const Buyout &o) const { return (*this == o) && (Amount() == o.Amount()); }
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

using BuyoutType = Buyout::BuyoutType;
using BuyoutSource = Buyout::BuyoutSource;
