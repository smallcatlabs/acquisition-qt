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
    const std::vector<KindRow> &table()
    {
        static const std::vector<KindRow> table{
            {LegacyKind::Crucible, QStringLiteral("Crucible"), &crucibleLegacy},
            {LegacyKind::Scourged, QStringLiteral("Scourged"), &scourgedLegacy},
            {LegacyKind::Synthesised, QStringLiteral("Synthesised"), &synthesisedLegacy},
            {LegacyKind::FracturedUnique,
             QStringLiteral("Fractured unique"),
             &fracturedUniqueLegacy},
            {LegacyKind::LabyrinthEnchantment,
             QStringLiteral("Labyrinth enchantment"),
             &labyrinthEnchantmentLegacy},
            {LegacyKind::Incubated, QStringLiteral("Incubated"), &incubatedLegacy},
            {LegacyKind::HarvestFlaskEnchantment,
             QStringLiteral("Harvest flask enchantment"),
             &harvestFlaskEnchantmentLegacy},
            {LegacyKind::Discontinued, QStringLiteral("Discontinued"), &discontinuedLegacy},
            {LegacyKind::RenamedUnique, QStringLiteral("Renamed"), &renamedUniqueLegacy},
            {LegacyKind::UniqueVariant, QStringLiteral("Old variant"), &uniqueVariantLegacy},
            {LegacyKind::RetiredMod, QStringLiteral("Retired modifier"), &retiredModLegacy},
            {LegacyKind::OldValue, QStringLiteral("Old modifier value"), &oldValueLegacy},
            {LegacyKind::BaseImplicit, QStringLiteral("Base implicit"), &baseImplicitLegacy},
        };
        return table;
    }

    const KindRow &rowOf(LegacyKind kind)
    {
        const auto &table = ::table();
        const auto row = std::ranges::find(table, kind, &KindRow::kind);
        Q_ASSERT(row != table.end());
        return *row;
    }

} // namespace

std::span<const LegacyKind> legacyKinds()
{
    static const std::vector<LegacyKind> kinds = [] {
        std::vector<LegacyKind> all;
        for (const KindRow &row : table()) {
            all.push_back(row.kind);
        }
        return all;
    }();
    return kinds;
}

const QString &legacyKindName(LegacyKind kind)
{
    return rowOf(kind).name;
}

bool isPermanentLeague(QStringView league)
{
    static constexpr std::array<QStringView, 8>
        words{u"Standard", u"Hardcore", u"HC", u"SSF", u"Solo", u"Self-Found", u"Ruthless", u"R"};
    const auto parts = league.split(u' ', Qt::SkipEmptyParts);
    return !parts.isEmpty() && std::ranges::all_of(parts, [](QStringView part) {
        return std::ranges::find(words, part) != words.end();
    });
}

bool legacyGate(QStringView realm, QStringView league)
{
    return (poe::gameOfRealm(realm) != poe::Game::PathOfExile2) && isPermanentLeague(league);
}

std::vector<ItemLegacy> legacyOf(const LegacySubject &subject)
{
    std::vector<ItemLegacy> legacy;
    for (const KindRow &row : table()) {
        if (auto reason = row.rule(subject)) {
            legacy.push_back({row.kind, std::move(*reason)});
        }
    }
    return legacy;
}
