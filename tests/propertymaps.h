// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QString>

#include <map>

#include "item.h"

// What an item answers of its properties and requirements, by every name it
// answers to: what the golden files print. The application asks by one name
// at a time (Item::property_text, property_number, requirement), and these
// ask it the same way.

inline std::map<QString, QString> propertyTextsOf(const Item &item)
{
    std::map<QString, QString> texts;
    for (const PropertyLine *line : item.property_lines()) {
        if (line->kind != PropertyKind::Requirement && line->key) {
            texts[*line->key] = item.property_text(*line->key).value();
        }
    }
    return texts;
}

// With the two that need no property of their name.
inline std::map<QString, double> propertyNumbersOf(const Item &item)
{
    std::map<QString, double> numbers;
    const auto ask = [&](const QString &name) {
        if (const auto number = item.property_number(name)) {
            numbers[name] = *number;
        }
    };
    ask("Map Tier");
    ask("Quality");
    for (const auto &[name, text] : propertyTextsOf(item)) {
        ask(name);
    }
    return numbers;
}

inline std::map<QString, int> requirementsOf(const Item &item)
{
    std::map<QString, int> requirements;
    for (const PropertyLine *line : item.property_lines()) {
        if (line->kind != PropertyKind::Requirement || !line->key) {
            continue;
        }
        if (const auto number = item.requirement(*line->key)) {
            requirements[*line->key] = *number;
        }
    }
    return requirements;
}
