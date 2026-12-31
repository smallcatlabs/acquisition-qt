// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "propertytable.h"

#include <QHashFunctions>
#include <QStringList>

#include <utility>

namespace {

    // Path of Exile 1 sends the damage of every element as the values of one
    // property; Path of Exile 2 sends a property for each element (#645).
    bool IsElementalDamage(const QString &name)
    {
        return name == "Elemental Damage" || name == "Fire Damage" || name == "Cold Damage"
               || name == "Lightning Damage";
    }

    // The name a property's value is kept under: Path of Exile 1's, where
    // Path of Exile 2 has another for the same thing (#645).
    QString PropertyKey(const QString &name)
    {
        if (name == "Critical Hit Chance") {
            return QStringLiteral("Critical Strike Chance");
        }
        if (name == "Block chance") {
            return QStringLiteral("Chance to Block");
        }
        // "Quality (Attribute Modifiers)", a catalyst's, and "Quality
        // (Quantity)", a map's. An item has one kind of quality at most, and
        // it is its quality, as on the trade site (#1002).
        if (name.startsWith("Quality (")) {
            return QStringLiteral("Quality");
        }
        return name;
    }

    // The game spells stat requirements both ways ("Int" and
    // "Intelligence"); they are looked up by the short form.
    QString RequirementKey(const QString &name)
    {
        if (name == "Strength") {
            return QStringLiteral("Str");
        }
        if (name == "Dexterity") {
            return QStringLiteral("Dex");
        }
        if (name == "Intelligence") {
            return QStringLiteral("Int");
        }
        return name;
    }

    double AverageDamage(const QString &s)
    {
        const QStringList parts = s.split("-");
        if (parts.size() < 2) {
            return s.toDouble();
        } else {
            return (parts[0].toDouble() + parts[1].toDouble()) / 2;
        }
    }

    void ReadRequirement(PropertyLine &line)
    {
        line.key = RequirementKey(line.shown.name);
        line.text = line.shown.values.front().str;
        // A requirement whose value is a text is shown and is not a number:
        // Forbidden Flame's class, sent as "Class:" and "Witch" (#914).
        bool is_number = false;
        const int number = line.text.toInt(&is_number);
        if (is_number) {
            line.number = number;
        }
    }

    void ReadProperty(PropertyLine &line)
    {
        const QString &name = line.shown.name;
        if (IsElementalDamage(name)) {
            line.elemental = true;
            for (const ItemPropertyValue &value : line.shown.values) {
                line.damage += AverageDamage(value.str);
            }
            return;
        }
        if (line.shown.values.empty()) {
            return;
        }
        line.key = PropertyKey(name);
        QString text = line.shown.values.front().str;
        if (line.key == "Quality") {
            // Quality is sent like "+23%" but we want to use "23".
            if (text.startsWith("+")) {
                text.removeFirst();
            }
            if (text.endsWith("%")) {
                text.chop(1);
            }
        } else if (name == "Level") {
            // Some items like gems at max level have the text "(Max)" after the
            // level number. This needs to be removed so the search field can be
            // matched.
            if (text.endsWith("(Max)")) {
                // Remove "(Max)" and the space before it.
                text.chop(6);
            }
        }
        line.text = text;
        line.damage = AverageDamage(text);

        // The filters need numbers, but values arrive in display form:
        // "8.00%", "+20%". The number is of a value that is a single one.
        QString numeric = text.trimmed();
        if (numeric.startsWith("+")) {
            numeric.removeFirst();
        }
        if (numeric.endsWith("%")) {
            numeric.chop(1);
        }
        bool ok = false;
        const double number = numeric.toDouble(&ok);
        if (ok) {
            line.number = number;
        }
    }

    PropertyLine ReadLine(PropertyKind kind, ItemProperty shown)
    {
        PropertyLine line{.kind = kind, .shown = std::move(shown)};
        switch (kind) {
        case PropertyKind::Property:
            ReadProperty(line);
            break;
        case PropertyKind::Requirement:
            ReadRequirement(line);
            break;
        case PropertyKind::StackSize:
            line.key = line.shown.name;
            line.text = line.shown.values.front().str;
            break;
        }
        return line;
    }

} // namespace

size_t PropertyTable::Hash::operator()(const Asked &asked) const
{
    size_t seed = qHashMulti(0,
                             static_cast<int>(asked.kind),
                             asked.shown.name,
                             static_cast<unsigned>(asked.shown.display_mode));
    for (const ItemPropertyValue &value : asked.shown.values) {
        seed = qHashMulti(seed, value.str, value.type);
    }
    return seed;
}

const PropertyLine *PropertyTable::lineOf(PropertyKind kind, ItemProperty shown)
{
    const std::scoped_lock lock(m_mutex);
    if (const auto found = m_lines.find(Asked{kind, shown}); found != m_lines.end()) {
        return &*found;
    }
    return &*m_lines.insert(ReadLine(kind, std::move(shown))).first;
}

size_t PropertyTable::lineCount() const
{
    const std::scoped_lock lock(m_mutex);
    return m_lines.size();
}
