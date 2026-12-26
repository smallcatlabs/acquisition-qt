// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "itemlegacy/itemlegacy.h"

#include <algorithm>
#include <array>

#include <QList>
#include <QtGlobal>

#include <utility>

#include "itemlegacy/rules.h"
#include "poe/realm.h"

namespace {

    struct KindRow
    {
        LegacyKind kind;
        QString name;
        LegacyRule rule;
    };

    // The table of kinds: a line for each, in the order of the enum.
    const std::vector<KindRow> &Table()
    {
        static const std::vector<KindRow> table{
            {LegacyKind::Crucible, QStringLiteral("Crucible"), &CrucibleLegacy},
            {LegacyKind::Scourged, QStringLiteral("Scourged"), &ScourgedLegacy},
            {LegacyKind::Synthesised, QStringLiteral("Synthesised"), &SynthesisedLegacy},
            {LegacyKind::FracturedUnique,
             QStringLiteral("Fractured unique"),
             &FracturedUniqueLegacy},
            {LegacyKind::LabyrinthEnchantment,
             QStringLiteral("Labyrinth enchantment"),
             &LabyrinthEnchantmentLegacy},
            {LegacyKind::Incubated, QStringLiteral("Incubated"), &IncubatedLegacy},
            {LegacyKind::HarvestFlaskEnchantment,
             QStringLiteral("Harvest flask enchantment"),
             &HarvestFlaskEnchantmentLegacy},
            {LegacyKind::Discontinued, QStringLiteral("Discontinued"), &DiscontinuedLegacy},
            {LegacyKind::RenamedUnique, QStringLiteral("Renamed"), &RenamedUniqueLegacy},
            {LegacyKind::UniqueVariant, QStringLiteral("Old variant"), &UniqueVariantLegacy},
            {LegacyKind::RetiredMod, QStringLiteral("Retired modifier"), &RetiredModLegacy},
            {LegacyKind::OldValue, QStringLiteral("Old modifier value"), &OldValueLegacy},
            {LegacyKind::BaseImplicit, QStringLiteral("Base implicit"), &BaseImplicitLegacy},
        };
        return table;
    }

    const KindRow &RowOf(LegacyKind kind)
    {
        const auto &table = Table();
        const auto row = std::ranges::find(table, kind, &KindRow::kind);
        Q_ASSERT(row != table.end());
        return *row;
    }

} // namespace

std::span<const LegacyKind> LegacyKinds()
{
    static const std::vector<LegacyKind> kinds = [] {
        std::vector<LegacyKind> all;
        for (const KindRow &row : Table()) {
            all.push_back(row.kind);
        }
        return all;
    }();
    return kinds;
}

const QString &LegacyKindName(LegacyKind kind)
{
    return RowOf(kind).name;
}

bool IsPermanentLeague(QStringView league)
{
    static constexpr std::array<QStringView, 8>
        words{u"Standard", u"Hardcore", u"HC", u"SSF", u"Solo", u"Self-Found", u"Ruthless", u"R"};
    const auto parts = league.split(u' ', Qt::SkipEmptyParts);
    return !parts.isEmpty() && std::ranges::all_of(parts, [](QStringView part) {
        return std::ranges::find(words, part) != words.end();
    });
}

bool LegacyGate(QStringView realm, QStringView league)
{
    return (poe::GameOfRealm(realm) != poe::Game::PathOfExile2) && IsPermanentLeague(league);
}

std::vector<ItemLegacy> LegacyOf(const LegacySubject &subject)
{
    std::vector<ItemLegacy> legacy;
    for (const KindRow &row : Table()) {
        if (auto reason = row.rule(subject)) {
            legacy.push_back({row.kind, std::move(*reason)});
        }
    }
    return legacy;
}
