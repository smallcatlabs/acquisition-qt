// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2014 Ilya Zhuravlev

#pragma once

#include <QString>

#include <map>

enum ElementalDamageType {
    ED_FIRE = 4,
    ED_COLD = 5,
    ED_LIGHTNING = 6,
};

constexpr int PIXELS_PER_SLOT = 47;
constexpr int INVENTORY_SLOTS = 12;
constexpr int PIXELS_PER_MINIMAP_SLOT = 10;
constexpr int MINIMAP_SIZE = INVENTORY_SLOTS * PIXELS_PER_MINIMAP_SLOT;

struct position
{
    double x;
    double y;
};

const std::map<QString, position> &POS_MAP();
