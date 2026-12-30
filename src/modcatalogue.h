// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2014 Ilya Zhuravlev

#pragma once

#include <QHashFunctions> // Needed for std::unordered_map<QString, ...>
#include <QString>
#include <QStringView>
#include <QVarLengthArray>

#include <cstddef>
#include <optional>
#include <set>
#include <unordered_map>
#include <unordered_set>
#include <vector>

// The numbers of a mod line, in the order they stand in it. Nearly every line
// has one or two, which are kept in place.
using ModNumbers = QVarLengthArray<double, 4>;

// The value of a mod line: the mean of its numbers, added up in their order,
// or 0 when it has none (#265).
double MeanOf(const ModNumbers &numbers);

// The mod names a line can be filed under, built once from the stat
// translations and not changed afterwards (GameData holds one).
//
// A line is first rewritten the way it always was, every run of digits
// and points to "#", and looked up by that name; every line that
// matched before matches the same way. A line that does not is matched
// through its shape, every number and every placeholder (each with any
// sign before it) read as "#", and then checked against each template
// of that shape piece by piece: the template's own numbers must be in
// the line as written ("Level 20"), and a "+#" placeholder takes the
// line's number with its sign (#265).
class ModCatalogue
{
public:
    struct Match
    {
        QString name; // the catalogue's own string, which the items share
        // Those at the name's placeholders. A number the name itself holds
        // ("Level 20") is not one of them.
        ModNumbers numbers;
    };

    ModCatalogue() = default;
    explicit ModCatalogue(const std::set<QString> &names);

    // The rewrite the lookup has always used.
    static QString generic(const QString &line);

    // The numbers a mod line that fits a template has at its "#":
    // MatchMod("+# to Life", "+12.3 to Life") is 12.3 alone. Nothing when the
    // line does not fit.
    static std::optional<ModNumbers> MatchMod(QStringView match, QStringView mod);

    bool contains(const QString &name) const { return m_names.contains(name); }

    std::optional<Match> match(const QString &line, const QString &generic_line) const;

private:
    enum class Kind { Literal, Number, SignedNumber };

    struct Token
    {
        Kind kind;
        QString literal;
    };

    struct Template
    {
        QString name;
        std::vector<Token> tokens;
    };

    static QString shape(const QString &text);
    static Template tokenize(const QString &name);
    // The line's numbers at the placeholders if it is this template, read in
    // the C locale.
    static std::optional<ModNumbers> verify(const Template &templ, const QString &line);

    std::unordered_set<QString> m_names;
    std::vector<Template> m_templates;
    std::unordered_map<QString, std::vector<size_t>> m_by_shape;
};
