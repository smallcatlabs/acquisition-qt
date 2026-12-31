// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz
// Decisions: M3

#pragma once

#include <QString>

// What a column orders an item by (D1 as amended): the first of these in which
// two items differ. Items alike in all three are ordered by name and then id
// (Item::operator<), in every column.
struct SortKey
{
    double number{0.0};
    QString text{};
    double second{0.0};
};
