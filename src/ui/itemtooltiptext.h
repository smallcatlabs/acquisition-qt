// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QString>

#include <vector>

class Item;
enum class ModSection : unsigned char; // item.h
struct ItemProperty;
struct ItemPropertyValue;

QString colorPropertyValue(const ItemPropertyValue &value);
QString formatProperty(const ItemProperty &prop);
QString generateRequirements(const Item &item);
QString getTextMods(const Item &item, ModSection section, const char *modColor);
std::vector<QString> generateMods(const Item &item);
QString generateItemInfo(const Item &item, const QString &key, bool fancy);
