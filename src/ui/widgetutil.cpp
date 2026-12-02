// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2014 Ilya Zhuravlev

#include "ui/widgetutil.h"

#include <QComboBox>
#include <QFontMetrics>
#include <QLineEdit>
#include <QListView>
#include <QStandardItemModel>
#include <QString>
#include <QStringList>

#include <array>
#include <vector>

#include "buyout.h"
#include "currency.h"

void Util::PopulateBuyoutTypeComboBox(QComboBox *combobox)
{
    // In the order of Buyout::BuyoutType: an entry's index is its type.
    combobox->addItems(QStringList(
        {"[Ignore]", "Buyout", "Fixed price", "Current Offer", "No price", "[Inherit]"}));
    // Current Offer is retired (#568). Its entry stays, so that a price
    // stored with it is shown as what it is; it is not listed, and cannot
    // be chosen.
    const int retired = Buyout::BUYOUT_TYPE_CURRENT_OFFER;
    if (auto *entries = qobject_cast<QStandardItemModel *>(combobox->model())) {
        entries->item(retired)->setEnabled(false);
    }
    if (auto *list = qobject_cast<QListView *>(combobox->view())) {
        list->setRowHidden(retired, true);
    }
    combobox->setCurrentIndex(Buyout::BUYOUT_TYPE_INHERIT);
}

void Util::PopulateBuyoutCurrencyComboBox(QComboBox *combobox)
{
    // A blank entry for no currency, then the currencies a price can be set
    // in, in table order,
    // each carrying its tag: select an entry by tag (findData), never by
    // position.
    combobox->addItem(QString(), QString());
    for (const CurrencyInfo &currency : CurrencyTable::Default().rows()) {
        if (currency.choosable) {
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
