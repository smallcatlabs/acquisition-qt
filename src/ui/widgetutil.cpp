// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2014 Ilya Zhuravlev

#include "ui/widgetutil.h"

#include <QComboBox>
#include <QFontMetrics>
#include <QLineEdit>
#include <QString>
#include <QStringList>

#include <array>
#include <utility>
#include <vector>

#include "buyout.h"
#include "currency.h"

void Util::PopulateBuyoutTypeComboBox(QComboBox *combobox)
{
    // The types a price can be given, each entry carrying its type: select
    // an entry by type (findData), never by position.
    const std::array<std::pair<const char *, Buyout::BuyoutType>, 5> offered = {{
        {"[Ignore]", Buyout::BUYOUT_TYPE_IGNORE},
        {"Buyout", Buyout::BUYOUT_TYPE_BUYOUT},
        {"Fixed price", Buyout::BUYOUT_TYPE_FIXED},
        {"No price", Buyout::BUYOUT_TYPE_NO_PRICE},
        {"[Inherit]", Buyout::BUYOUT_TYPE_INHERIT},
    }};
    for (const auto &[name, type] : offered) {
        combobox->addItem(name, static_cast<int>(type));
    }
    // Current Offer is retired (#568) and has no entry: it cannot be chosen.
    // A price stored with it leaves the box with no entry current, and the
    // box then reads its name.
    combobox->setPlaceholderText("Current Offer");
    combobox->setCurrentIndex(combobox->findData(static_cast<int>(Buyout::BUYOUT_TYPE_INHERIT)));
}

void Util::PopulateBuyoutCurrencyComboBox(QComboBox *combobox)
{
    // A blank entry for no currency, then the currencies a price can be set
    // in, in table order, each carrying its tag: select an entry by tag
    // (findData), never by position. A retired currency (#590) has no entry:
    // it cannot be chosen. The price editor shows a price stored in one by
    // the currency's name (BuyoutPanel).
    combobox->addItem(QString(), QString());
    for (const CurrencyInfo &currency : CurrencyTable::Default().rows()) {
        if (currency.IsOffered()) {
            combobox->addItem(currency.name, currency.tag);
        }
    }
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
