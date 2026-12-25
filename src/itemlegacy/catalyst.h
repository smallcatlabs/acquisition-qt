// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

namespace poe {

    struct Item;

}

// The quality a catalyst gave the item, in percent: 20 of "Quality (Life
// and Mana Modifiers)" with the value "+20%", and 0 without one. It raises
// the values of the mods it is for. The quality of a weapon or an armour is
// named "Quality" alone and changes no mod.
double CatalystQuality(const poe::Item &reply);
