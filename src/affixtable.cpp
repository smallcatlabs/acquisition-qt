// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "affixtable.h"

#include <QStringList>
#include <QStringView>

#include <algorithm>

namespace {

    // The digits the game data and the game write numbers with.
    bool IsDigit(QChar c)
    {
        return (c >= u'0') && (c <= u'9');
    }

    // Where the number that starts at `at` ends: digits, and decimals after
    // a point. `at` when no number starts there. A point with no digit after
    // it ends a sentence and is left.
    qsizetype NumberEnd(QStringView text, qsizetype at)
    {
        qsizetype end = at;
        while ((end < text.size()) && IsDigit(text[end])) {
            ++end;
        }
        if ((end > at) && (end + 1 < text.size()) && (text[end] == u'.') && IsDigit(text[end + 1])) {
            ++end;
            while ((end < text.size()) && IsDigit(text[end])) {
                ++end;
            }
        }
        return end;
    }

    // Where the range that starts at `at` ends: "(20-35)", "(0.2-0.4)". A
    // minus directly before either number is read as part of it; the game
    // data of 3.30 writes no such range. `at` when no range starts there.
    // The two numbers are given as written, the first and the second.
    qsizetype RangeEnd(QStringView text, qsizetype at, double &first, double &second)
    {
        if ((at >= text.size()) || (text[at] != u'(')) {
            return at;
        }
        qsizetype i = at + 1;
        const auto number = [&text, &i](double &value) {
            const qsizetype from = i;
            const qsizetype start = ((i < text.size()) && (text[i] == u'-')) ? i + 1 : i;
            const qsizetype end = NumberEnd(text, start);
            if (end == start) {
                return false;
            }
            value = text.sliced(from, end - from).toDouble();
            i = end;
            return true;
        };
        if (!number(first) || (i >= text.size()) || (text[i] != u'-')) {
            return at;
        }
        ++i;
        if (!number(second) || (i >= text.size()) || (text[i] != u')')) {
            return at;
        }
        return i + 1;
    }

} // namespace

AffixTable::AffixTable(std::set<QString> item_domains)
    : m_item_domains(std::move(item_domains))
{}

QString AffixTable::KeyOf(const QString &line)
{
    return Read(line).key;
}

AffixTable::Reading AffixTable::Read(const QString &line)
{
    const QStringView text{line};
    Reading reading;
    QString key;
    key.reserve(text.size());
    qsizetype i = 0;
    while (i < text.size()) {
        // A sign counts only with the number or the range directly after
        // it; any other "+" or "-" is the line's wording.
        const bool sign = (text[i] == u'+') || (text[i] == u'-');
        const qsizetype start = sign ? i + 1 : i;
        double first = 0;
        double second = 0;
        qsizetype end = RangeEnd(text, start, first, second);
        if (end == start) {
            end = NumberEnd(text, start);
            first = second = text.sliced(start, end - start).toDouble();
        }
        if (end > start) {
            if (text[i] == u'-') {
                first = -first;
                second = -second;
            }
            reading.values.emplace_back(std::min(first, second), std::max(first, second));
            key += u'#';
            i = end;
        } else {
            key += text[i];
            ++i;
        }
    }
    reading.key = key.simplified();
    return reading;
}

QStringList AffixTable::KeysOf(const QString &mod_text)
{
    QStringList lines;
    for (const QString &line : mod_text.split(u'\n')) {
        const QString key = KeyOf(line);
        if (!key.isEmpty()) {
            lines.push_back(key);
        }
    }
    QStringList keys;
    for (qsizetype first = 0; first < lines.size(); ++first) {
        // The key of several lines is their keys with a space between: a
        // line break is white space to KeyOf.
        QString run;
        for (qsizetype last = first; last < lines.size(); ++last) {
            if (last > first) {
                run += u' ';
            }
            run += lines[last];
            keys.push_back(run);
        }
    }
    return keys;
}

void AffixTable::Add(const QString &mod_text, const QString &mod_domain, AffixSide side)
{
    const std::pair affix{mod_domain, side};
    for (const QString &key : KeysOf(mod_text)) {
        auto &affixes = m_by_line[key];
        if (std::ranges::find(affixes, affix) == affixes.end()) {
            affixes.push_back(affix);
        }
    }
}

AffixSide AffixTable::SideOf(const QString &line, const QString &item_domain) const
{
    if (item_domain.isEmpty()) {
        return AffixSide::Undecided;
    }
    const auto found = m_by_line.find(KeyOf(line));
    if (found == m_by_line.end()) {
        return AffixSide::Undecided;
    }
    bool prefix = false;
    bool suffix = false;
    for (const auto &[mod_domain, side] : found->second) {
        if ((mod_domain == item_domain) || !m_item_domains.contains(mod_domain)) {
            prefix |= (side == AffixSide::Prefix);
            suffix |= (side == AffixSide::Suffix);
        }
    }
    if (prefix == suffix) {
        return AffixSide::Undecided; // no mod, or mods of both sides
    }
    return prefix ? AffixSide::Prefix : AffixSide::Suffix;
}
