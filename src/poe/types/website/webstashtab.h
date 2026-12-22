// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2024 Tom Holz

#pragma once

#include <QString>

#include <optional>
#include <vector>

namespace poe {

    // Only what the shop reads of the website's stash index. The reply also
    // carries the items of the first tab, tab colours and layouts; a member
    // for any of them would refuse the whole tab list when its shape changes
    // (#703).

    struct WebStashTab
    {
        unsigned i;
        QString id;
    };

    struct WebStashListWrapper
    {
        std::optional<std::vector<poe::WebStashTab>> tabs;
    };

} // namespace poe
