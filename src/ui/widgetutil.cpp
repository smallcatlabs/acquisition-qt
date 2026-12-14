// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2014 Ilya Zhuravlev

#include "ui/widgetutil.h"

#include <QFontMetrics>
#include <QLineEdit>
#include <QString>
#include <QStringList>

#include <array>
#include <utility>
#include <vector>

#include "buyout.h"
#include "currency.h"

std::vector<std::pair<QString, Buyout::BuyoutType>> Util::BuyoutTypeEntries()
{
    // Select an entry by its type, never by its position. Current Offer is
    // retired (#568) and has no entry: it cannot be chosen. The price
    // editor shows a price stored with it by the type's name (BuyoutPanel).
    return {
        {"[Ignore]", Buyout::BUYOUT_TYPE_IGNORE},
        {"Buyout", Buyout::BUYOUT_TYPE_BUYOUT},
        {"Fixed price", Buyout::BUYOUT_TYPE_FIXED},
        {"No price", Buyout::BUYOUT_TYPE_NO_PRICE},
        {"[Inherit]", Buyout::BUYOUT_TYPE_INHERIT},
    };
}

std::vector<std::pair<QString, QString>> Util::BuyoutCurrencyEntries()
{
    // The currencies a price can be set in, in table order; select an
    // entry by its tag, never by its position. A retired currency (#590)
    // has no entry: it cannot be chosen. The price editor shows a price
    // stored in one by the currency's name (BuyoutPanel). No currency has
    // no entry either: it is nothing to choose (#638), and the editor shows
    // it by a button that reads nothing.
    std::vector<std::pair<QString, QString>> entries;
    for (const CurrencyInfo &currency : CurrencyTable::Default().rows()) {
        if (currency.IsOffered()) {
            entries.emplace_back(currency.name, currency.tag);
        }
    }
    return entries;
}

constexpr std::array width_strings = {"max#", "Map Tier", "R##", "Defense", "Master-crafted"};

int Util::TextWidth(TextWidthId id)
{
    static bool calculated = false;
    static std::vector<int> result;

    if (!calculated) {
        calculated = true;
        result.resize(width_strings.size());
        QLineEdit textbox;
        QFontMetrics fm(textbox.fontMetrics());
        for (size_t i = 0; i < width_strings.size(); ++i) {
            result[i] = fm.horizontalAdvance(width_strings[i]);
        }
    }
    return result[static_cast<int>(id)];
}
