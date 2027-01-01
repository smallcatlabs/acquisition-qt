// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QString>

#include <optional>

#include "itemlegacy/itemlegacy.h"

// The rules, one for each LegacyKind and each in a file of its own. A rule
// says why the item is of its kind, or nothing when it is not. It is asked
// only of an item that passed the gate (LegacyGate), so it does not look at
// the league or the realm.
//
// A new kind is a name in LegacyKind, a file here with its rule, a
// declaration below, and a line of the table in itemlegacy.cpp.
using LegacyRule = std::optional<QString> (*)(const LegacySubject &subject);

std::optional<QString> baseImplicitLegacy(const LegacySubject &subject);
std::optional<QString> crucibleLegacy(const LegacySubject &subject);
std::optional<QString> oldValueLegacy(const LegacySubject &subject);
std::optional<QString> retiredModLegacy(const LegacySubject &subject);
std::optional<QString> scourgedLegacy(const LegacySubject &subject);
std::optional<QString> synthesisedLegacy(const LegacySubject &subject);
std::optional<QString> fracturedUniqueLegacy(const LegacySubject &subject);
std::optional<QString> labyrinthEnchantmentLegacy(const LegacySubject &subject);
std::optional<QString> incubatedLegacy(const LegacySubject &subject);
std::optional<QString> harvestFlaskEnchantmentLegacy(const LegacySubject &subject);
std::optional<QString> discontinuedLegacy(const LegacySubject &subject);
std::optional<QString> renamedUniqueLegacy(const LegacySubject &subject);
std::optional<QString> uniqueVariantLegacy(const LegacySubject &subject);
