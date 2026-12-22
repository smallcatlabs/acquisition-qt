// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2014 Ilya Zhuravlev

#include "buyout.h"
#include "util/spdlog_qt.h"

#include <QRegularExpression>

const QString Buyout::m_buyout_type_error;

const Buyout::BuyoutTypeMap Buyout::m_buyout_type_as_tag = {{BUYOUT_TYPE_IGNORE, "[ignore]"},
                                                            {BUYOUT_TYPE_BUYOUT, "b/o"},
                                                            {BUYOUT_TYPE_FIXED, "price"},
                                                            {BUYOUT_TYPE_NO_PRICE, "no price"},
                                                            {BUYOUT_TYPE_CURRENT_OFFER, "c/o"},
                                                            {BUYOUT_TYPE_INHERIT, ""}};

const Buyout::BuyoutTypeMap Buyout::m_buyout_type_as_prefix = {{BUYOUT_TYPE_IGNORE, ""},
                                                               {BUYOUT_TYPE_BUYOUT, " ~b/o "},
                                                               {BUYOUT_TYPE_FIXED, " ~price "},
                                                               {BUYOUT_TYPE_CURRENT_OFFER, " ~c/o "},
                                                               {BUYOUT_TYPE_NO_PRICE, ""},
                                                               {BUYOUT_TYPE_INHERIT, ""}};

const Buyout::BuyoutSourceMap Buyout::m_buyout_source_as_tag = {{BUYOUT_SOURCE_NONE, ""},
                                                                {BUYOUT_SOURCE_MANUAL, "manual"},
                                                                {BUYOUT_SOURCE_GAME, "game"},
                                                                {BUYOUT_SOURCE_AUTO, "auto"}};

bool Buyout::IsValid() const
{
    switch (type) {
    case BUYOUT_TYPE_IGNORE:
    case BUYOUT_TYPE_INHERIT:
    case BUYOUT_TYPE_NO_PRICE:
        return true;
    case BUYOUT_TYPE_BUYOUT:
    case BUYOUT_TYPE_FIXED:
    case BUYOUT_TYPE_CURRENT_OFFER:
        return (currency != Currency::CURRENCY_NONE) && (source != BUYOUT_SOURCE_NONE);
    default:
        spdlog::error("Invalid buyout type: {}", static_cast<int>(type));
        return false;
    }
}

bool Buyout::IsActive() const
{
    return IsValid() && type != BUYOUT_TYPE_INHERIT;
}

bool Buyout::IsPostable() const
{
    // A price needs a currency the forum post can name: a stored tag this
    // build does not know is shown as it is but never posted.
    return (source != BUYOUT_SOURCE_GAME)
           && ((IsPriced() && !currency.IsNone()) || (type == BUYOUT_TYPE_NO_PRICE));
}

bool Buyout::IsPriced() const
{
    return (type == BUYOUT_TYPE_BUYOUT || type == BUYOUT_TYPE_FIXED
            || type == BUYOUT_TYPE_CURRENT_OFFER);
}

bool Buyout::IsGameSet() const
{
    return (source == BUYOUT_SOURCE_GAME);
}

bool Buyout::RequiresRefresh() const
{
    return !(type == BUYOUT_TYPE_IGNORE || type == BUYOUT_TYPE_INHERIT);
}

BuyoutSource Buyout::TagAsBuyoutSource(QString tag)
{
    auto &m = m_buyout_source_as_tag;
    auto const &it = std::find_if(m.begin(), m.end(), [&](BuyoutSourceMap::value_type const &x) {
        return x.second == tag;
    });
    return (it != m.end()) ? it->first : BUYOUT_SOURCE_NONE;
}

BuyoutType Buyout::TagAsBuyoutType(QString tag)
{
    auto &m = m_buyout_type_as_tag;
    auto const &it = std::find_if(m.begin(), m.end(), [&](BuyoutTypeMap::value_type const &x) {
        return x.second == tag;
    });
    return (it != m.end()) ? it->first : BUYOUT_TYPE_INHERIT;
}

QString Buyout::AsText() const
{
    if (IsPriced()) {
        return BuyoutTypeAsTag() + " " + AmountAsText() + " " + CurrencyAsWord();
    } else {
        return BuyoutTypeAsTag();
    }
}

QString PriceAmount::AsText() const
{
    // 'g' with wide precision: QString::number(double) defaults to six
    // significant digits, turning large prices into scientific notation.
    const auto number = [](double n) { return QString::number(n, 'g', 15); };
    return lot ? number(value) + "/" + number(*lot) : number(value);
}

double Buyout::UnitValue() const
{
    return m_lot ? value / *m_lot : value;
}

const QString &Buyout::BuyoutTypeAsTag() const
{
    auto const &it = m_buyout_type_as_tag.find(type);
    if (it != m_buyout_type_as_tag.end()) {
        return it->second;
    } else {
        spdlog::warn(
            "No mapping from buyout type: {} to tag. This should never happen - please report.",
            type);
        return m_buyout_type_error;
    }
}

const QString &Buyout::BuyoutTypeAsPrefix() const
{
    auto const &it = m_buyout_type_as_prefix.find(type);
    if (it != m_buyout_type_as_prefix.end()) {
        return it->second;
    } else {
        spdlog::warn(
            "No mapping from buyout type: {} to prefix. This should never happen - please report.",
            type);
        return m_buyout_type_error;
    }
}

const QString &Buyout::BuyoutSourceAsTag() const
{
    auto const &it = m_buyout_source_as_tag.find(source);
    if (it != m_buyout_source_as_tag.end()) {
        return it->second;
    } else {
        spdlog::warn(
            "No mapping from buyout source: {} to tag. This should never happen - please report.",
            source);
        return m_buyout_type_error;
    }
}

const QString &Buyout::CurrencyAsTag() const
{
    return currency.AsTag();
}

const QString &Buyout::CurrencyAsWord() const
{
    return currency.AsWord();
}

bool Buyout::operator==(const Buyout &o) const
{
    return o.Amount() == Amount() && o.type == type && o.currency == currency
           && o.inherited == inherited && o.source == source;
}

bool Buyout::operator!=(const Buyout &o) const
{
    return !(o == *this);
}

Buyout ParseGamePrice(const QString &text)
{
    // The amount may be a ratio, "22/10" (#563). The currency word may be
    // hyphenated (offer-gift) and is read through the currency table, in any
    // case (#273).
    static const QRegularExpression exp(
        "(~\\S+)\\s+(\\d+\\.?\\d*)(?:/(\\d+\\.?\\d*))?\\s+([\\w-]+)");
    static const std::map<QString, Buyout::BuyoutType> types = {
        {"~gb/o", Buyout::BUYOUT_TYPE_BUYOUT},
        {"~b/o", Buyout::BUYOUT_TYPE_BUYOUT},
        {"~price", Buyout::BUYOUT_TYPE_FIXED},
    };
    if (text.isEmpty()) {
        return Buyout();
    }
    const QRegularExpressionMatch m = exp.match(text);
    if (!m.hasMatch()) {
        return Buyout();
    }
    // Text written as a price that is none (#568), said in the log so that
    // the note or the name can be found and corrected in the game.
    const auto refused = [&m](const char *why) {
        spdlog::error("The game's price text '{}' is not read as a price: {}", m.captured(0), why);
        return Buyout();
    };
    if (m.captured(1) == "~c/o") {
        return refused("the trade site ignores '~c/o' (current offer)");
    }
    // Any other word is not a price's tag, and its text not a price.
    const auto type = types.find(m.captured(1));
    if (type == types.end()) {
        return Buyout();
    }
    if ((m.captured(2).toDouble() <= 0) || (m.hasCaptured(3) && (m.captured(3).toDouble() <= 0))) {
        return refused("an amount of zero asks nothing");
    }
    Buyout parsed;
    parsed.type = type->second;
    parsed.value = m.captured(2).toDouble();
    if (m.hasCaptured(3)) {
        parsed.m_lot = m.captured(3).toDouble();
    }
    parsed.currency = Currency::FromWord(m.captured(4));
    parsed.source = Buyout::BUYOUT_SOURCE_GAME;
    return parsed.IsActive() ? parsed : Buyout();
}

Buyout ParseItemNote(const QString &note)
{
    // The game writes "~skip ", with a space. Text around it has not been
    // seen; the item is kept out all the same.
    static const QRegularExpression skip("(?:^|\\s)~skip(?:\\s|$)");
    Buyout parsed = ParseGamePrice(note);
    if (!parsed.IsActive() && skip.match(note).hasMatch()) {
        parsed.type = Buyout::BUYOUT_TYPE_IGNORE;
        parsed.source = Buyout::BUYOUT_SOURCE_GAME;
    }
    return parsed;
}
