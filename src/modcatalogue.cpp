// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2014 Ilya Zhuravlev

#include "modcatalogue.h"

#include <QRegularExpression>
#include <QRegularExpressionMatch>

#include <algorithm>
#include <utility>

namespace {

    // A number as the game prints it in a mod line, with its sign if any.
    const QRegularExpression &number_pattern()
    {
        static const QRegularExpression re(R"([+-]?[0-9]+(?:\.[0-9]+)?)");
        return re;
    }

} // namespace

double MeanOf(std::span<const double> numbers)
{
    double sum = 0.0;
    for (const double number : numbers) {
        sum += number;
    }
    // A mod with no number has no value to average (#265).
    return numbers.empty() ? 0.0 : sum / static_cast<double>(numbers.size());
}

ModCatalogue::ModCatalogue(const std::set<QString> &names)
    : m_names(names.begin(), names.end())
{
    for (const QString &name : names) {
        const size_t index = m_templates.size();
        m_templates.push_back(tokenize(name));
        m_by_shape[shape(name)].push_back(index);
    }
    // Where templates of one shape differ only in which numbers are
    // placeholders, a line goes to the one with the most
    // placeholders, as the rewrite above has always done; then to
    // one that writes the line's sign as text ("-# to ...", which
    // RePoE uses for negative values) over one that reads it.
    for (auto &[key, indices] : m_by_shape) {
        std::ranges::stable_sort(indices, {}, [this](size_t index) {
            int placeholders = 0;
            int signed_placeholders = 0;
            for (const Token &token : m_templates[index].tokens) {
                placeholders += (token.kind != Kind::Literal) ? 1 : 0;
                signed_placeholders += (token.kind == Kind::SignedNumber) ? 1 : 0;
            }
            return std::pair{-placeholders, signed_placeholders};
        });
    }
}

QString ModCatalogue::generic(const QString &line)
{
    static const QRegularExpression digits("[0-9.]+");
    QString result = line;
    result.replace(digits, "#");
    return result;
}

std::optional<ModNumbers> ModCatalogue::MatchMod(QStringView match, QStringView mod)
{
    ModNumbers numbers;
    qsizetype pos = 0;
    for (const QChar c : match) {
        if (pos == mod.size()) {
            return std::nullopt;
        }
        if (c == u'#') {
            const qsizetype start = pos;
            while (pos < mod.size()
                   && ((mod[pos] >= u'0' && mod[pos] <= u'9') || mod[pos] == u'.')) {
                ++pos;
            }
            // Read in the C locale whatever the process locale is: the
            // game always writes a decimal point (#132).
            numbers.push_back(mod.sliced(start, pos - start).toDouble());
        } else if (c == mod[pos]) {
            ++pos;
        } else {
            return std::nullopt;
        }
    }
    if (pos != mod.size()) {
        return std::nullopt;
    }
    return numbers;
}

std::optional<ModCatalogue::Match> ModCatalogue::match(const QString &line,
                                                       const QString &generic_line) const
{
    if (const auto name = m_names.find(generic_line); name != m_names.end()) {
        if (auto numbers = MatchMod(generic_line, line)) {
            return Match{*name, std::move(*numbers)};
        }
    }
    const auto bucket = m_by_shape.find(shape(line));
    if (bucket == m_by_shape.end()) {
        return std::nullopt;
    }
    for (const size_t index : bucket->second) {
        if (auto numbers = verify(m_templates[index], line)) {
            return Match{m_templates[index].name, std::move(*numbers)};
        }
    }
    return std::nullopt;
}

QString ModCatalogue::shape(const QString &text)
{
    static const QRegularExpression placeholder(R"([+-]?#)");
    QString result = text;
    result.replace(placeholder, "#");
    result.replace(number_pattern(), "#");
    return result;
}

ModCatalogue::Template ModCatalogue::tokenize(const QString &name)
{
    Template result{name, {}};
    QString literal;
    for (qsizetype i = 0; i < name.size(); ++i) {
        if (name[i] != '#') {
            literal.append(name[i]);
            continue;
        }
        Kind kind = Kind::Number;
        if (literal.endsWith('+')) {
            literal.chop(1);
            kind = Kind::SignedNumber;
        }
        if (!literal.isEmpty()) {
            result.tokens.push_back({Kind::Literal, literal});
            literal.clear();
        }
        result.tokens.push_back({kind, {}});
    }
    if (!literal.isEmpty()) {
        result.tokens.push_back({Kind::Literal, literal});
    }
    return result;
}

std::optional<ModNumbers> ModCatalogue::verify(const Template &templ, const QString &line)
{
    ModNumbers numbers;
    qsizetype pos = 0;
    for (const Token &token : templ.tokens) {
        if (token.kind == Kind::Literal) {
            if (!QStringView(line).sliced(pos).startsWith(token.literal)) {
                return std::nullopt;
            }
            pos += token.literal.size();
            continue;
        }
        const QRegularExpressionMatch number
            = number_pattern().matchView(QStringView(line),
                                         pos,
                                         QRegularExpression::NormalMatch,
                                         QRegularExpression::AnchorAtOffsetMatchOption);
        if (!number.hasMatch()) {
            return std::nullopt;
        }
        const QStringView text = number.capturedView(0);
        const bool has_sign = (text.front() == '+') || (text.front() == '-');
        if (has_sign != (token.kind == Kind::SignedNumber)) {
            return std::nullopt;
        }
        numbers.push_back(text.toDouble());
        pos += text.size();
    }
    if (pos != line.size()) {
        return std::nullopt;
    }
    return numbers;
}
