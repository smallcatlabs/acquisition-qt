// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2014 Ilya Zhuravlev

#pragma once

#include <QString>

#include <utility>
#include <vector>

#include "buyout.h"
#include "util/util.h"

// The helpers of Util for widgets, kept out of the core library (#299).
namespace Util {
    // The entries of the price editor's two menus, in order: the name an
    // entry reads, and what it is. The types a price can be given, each
    // with its type; and a blank entry for no currency, then the
    // currencies a price can be set in, each with its tag.
    std::vector<std::pair<QString, Buyout::BuyoutType>> BuyoutTypeEntries();
    std::vector<std::pair<QString, QString>> BuyoutCurrencyEntries();

    // The width of the text a search-form field of this kind holds.
    int TextWidth(TextWidthId id);
} // namespace Util
