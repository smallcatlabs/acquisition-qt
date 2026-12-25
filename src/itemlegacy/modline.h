// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QString>
#include <QStringView>

#include <utility>
#include <vector>

// A mod line as its words and its numbers, so that a line of an item
// ("+34 to maximum Life") can be held against a line of the legacy
// reference dataset, which has its rolls as ranges ("+(30-40) to maximum
// Life") (#842).
//
// The words are the line with a `#` for each number, without the sign
// before one, in lower case: Path of Building does not always write a word
// as the game does. A number is a range, of one value on an item. Its sign
// is part of it: "-(20-10)%" is from -20 to -10. "reduced" and "less" are
// read as "increased" and "more" of a number under zero, as the game writes
// a roll under zero of a range across it: "(-10-10)% reduced Quantity of
// Items found" can show as "7% increased" and as "4% reduced".
struct ModLine
{
    QString words;
    // The least and the most of each number, in the line's order.
    std::vector<std::pair<double, double>> numbers;

    static ModLine Read(QStringView text);

    // Whether this line has the words of `range` and each of its numbers
    // within the range there.
    bool FitsWithin(const ModLine &range) const;
};
