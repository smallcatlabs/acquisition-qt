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

std::optional<QString> BaseImplicitLegacy(const LegacySubject &subject);
std::optional<QString> CrucibleLegacy(const LegacySubject &subject);
std::optional<QString> OldValueLegacy(const LegacySubject &subject);
std::optional<QString> RetiredModLegacy(const LegacySubject &subject);
std::optional<QString> ScourgedLegacy(const LegacySubject &subject);
std::optional<QString> SynthesisedLegacy(const LegacySubject &subject);
std::optional<QString> FracturedUniqueLegacy(const LegacySubject &subject);
std::optional<QString> LabyrinthEnchantmentLegacy(const LegacySubject &subject);
std::optional<QString> IncubatedLegacy(const LegacySubject &subject);
std::optional<QString> HarvestFlaskEnchantmentLegacy(const LegacySubject &subject);
std::optional<QString> DiscontinuedLegacy(const LegacySubject &subject);
std::optional<QString> RenamedUniqueLegacy(const LegacySubject &subject);
std::optional<QString> UniqueVariantLegacy(const LegacySubject &subject);
