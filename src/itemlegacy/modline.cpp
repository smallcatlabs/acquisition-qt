// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "itemlegacy/modline.h"

#include <QRegularExpression>

#include <algorithm>

ModLine ModLine::Read(QStringView text)
{
    // A range with the sign before it, "+(30-40)" or "-(20-10)", whose ends
    // can be under zero, "(-25-50)"; or one number with its sign.
    static const QRegularExpression number(
        QStringLiteral(R"(([+-]?)\((-?\d+(?:\.\d+)?)-(-?\d+(?:\.\d+)?)\)|([+-]?)(\d+(?:\.\d+)?))"));
    // The number a "reduced" or a "less" is said of.
    static const QRegularExpression downward(QStringLiteral(R"(#(%?) (reduced|less)\b)"));

    ModLine line;
    const QString whole = text.toString();
    qsizetype from = 0;
    auto matches = number.globalMatch(whole);
    while (matches.hasNext()) {
        const auto match = matches.next();
        line.words += QStringView(whole).mid(from, match.capturedStart() - from);
        line.words += u'#';
        from = match.capturedEnd();
        double least = 0;
        double most = 0;
        bool negative = false;
        if (match.hasCaptured(2)) {
            least = match.captured(2).toDouble();
            most = match.captured(3).toDouble();
            negative = (match.capturedView(1) == u"-");
        } else {
            least = most = match.captured(5).toDouble();
            negative = (match.capturedView(4) == u"-");
        }
        if (negative) {
            least = -least;
            most = -most;
        }
        line.numbers.emplace_back(std::min(least, most), std::max(least, most));
    }
    line.words += QStringView(whole).mid(from);
    line.words = line.words.simplified().toLower();

    // The nth `#` is the nth number only when every `#` was written above.
    // A line that held one of its own is left as it reads (#915).
    if (line.words.count(u'#') != qsizetype(line.numbers.size())) {
        return line;
    }
    for (auto match = downward.match(line.words); match.hasMatch();
         match = downward.match(line.words)) {
        const auto index = size_t(line.words.left(match.capturedStart()).count(u'#'));
        auto &[least, most] = line.numbers[index];
        const double was_least = least;
        least = -most;
        most = -was_least;
        const QString upward = (match.capturedView(2) == u"less") ? QStringLiteral("more")
                                                                  : QStringLiteral("increased");
        line.words.replace(match.capturedStart(2), match.capturedLength(2), upward);
    }
    return line;
}

bool ModLine::FitsWithin(const ModLine &range) const
{
    // The game shows a roll to two places at most.
    constexpr double slack = 1e-6;
    if ((words != range.words) || (numbers.size() != range.numbers.size())) {
        return false;
    }
    for (size_t i = 0; i < numbers.size(); ++i) {
        if ((numbers[i].first < range.numbers[i].first - slack)
            || (numbers[i].second > range.numbers[i].second + slack)) {
            return false;
        }
    }
    return true;
}
