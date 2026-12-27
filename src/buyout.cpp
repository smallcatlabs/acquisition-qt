// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2014 Ilya Zhuravlev

#include "buyout.h"
#include "util/spdlog_qt.h"

#include <QRegularExpression>

#include <algorithm>
#include <array>
#include <map>

using namespace Qt::StringLiterals;

namespace {

    // One buyout type, in one place.
    struct TypeInfo
    {
        BuyoutType type;
        // The persistence key in both price tables and in the legacy
        // importer, and the word a price is shown with. Never changed.
        QLatin1StringView tag;
        // What a price's title in the forum shop starts with. Changing one
        // posts every thread that holds such a price again.
        QLatin1StringView prefix;
    };

    struct SourceInfo
    {
        BuyoutSource source;
        // The persistence key, as a type's tag is.
        QLatin1StringView tag;
    };

    // An empty text is written "", never left out: a view of nothing gives a
    // null string, which the NOT NULL columns of the price tables refuse.
    constexpr std::array kTypes{
        TypeInfo{Buyout::BUYOUT_TYPE_IGNORE, "[ignore]"_L1, ""_L1},
        TypeInfo{Buyout::BUYOUT_TYPE_BUYOUT, "b/o"_L1, " ~b/o "_L1},
        TypeInfo{Buyout::BUYOUT_TYPE_FIXED, "price"_L1, " ~price "_L1},
        TypeInfo{Buyout::BUYOUT_TYPE_CURRENT_OFFER, "c/o"_L1, " ~c/o "_L1},
        TypeInfo{Buyout::BUYOUT_TYPE_NO_PRICE, "no price"_L1, ""_L1},
        TypeInfo{Buyout::BUYOUT_TYPE_INHERIT, ""_L1, ""_L1},
    };

    constexpr std::array kSources{
        SourceInfo{Buyout::BUYOUT_SOURCE_NONE, ""_L1},
        SourceInfo{Buyout::BUYOUT_SOURCE_MANUAL, "manual"_L1},
        SourceInfo{Buyout::BUYOUT_SOURCE_GAME, "game"_L1},
        SourceInfo{Buyout::BUYOUT_SOURCE_AUTO, "auto"_L1},
    };

    // The row of a type. Every type has one (the typesKeepTheirTagsAndPrefixes
    // test); without one its texts are null, which no price table stores.
    TypeInfo InfoOf(BuyoutType type)
    {
        const auto row = std::ranges::find(kTypes, type, &TypeInfo::type);
        if (row == kTypes.end()) {
            spdlog::warn("No text for buyout type {}. Please report this.", type);
            return {};
        }
        return *row;
    }

    SourceInfo InfoOf(BuyoutSource source)
    {
        const auto row = std::ranges::find(kSources, source, &SourceInfo::source);
        if (row == kSources.end()) {
            spdlog::warn("No text for buyout source {}. Please report this.", source);
            return {};
        }
        return *row;
    }

} // namespace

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

BuyoutSource Buyout::TagAsBuyoutSource(const QString &tag)
{
    const auto row = std::ranges::find(kSources, tag, &SourceInfo::tag);
    return (row != kSources.end()) ? row->source : BUYOUT_SOURCE_NONE;
}

BuyoutType Buyout::TagAsBuyoutType(const QString &tag)
{
    const auto row = std::ranges::find(kTypes, tag, &TypeInfo::tag);
    return (row != kTypes.end()) ? row->type : BUYOUT_TYPE_INHERIT;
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

QString Buyout::BuyoutTypeAsTag() const
{
    return InfoOf(type).tag;
}

QString Buyout::BuyoutTypeAsPrefix() const
{
    return InfoOf(type).prefix;
}

QString Buyout::BuyoutSourceAsTag() const
{
    return InfoOf(source).tag;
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
