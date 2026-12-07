// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "affixtable.h"

#include <algorithm>

AffixTable::AffixTable(std::set<QString> item_domains)
    : m_item_domains(std::move(item_domains))
{}

void AffixTable::Add(const QString &mod_name, const QString &mod_domain, AffixSide side)
{
    auto &affixes = m_by_name[mod_name];
    const std::pair affix{mod_domain, side};
    if (std::ranges::find(affixes, affix) == affixes.end()) {
        affixes.push_back(affix);
    }
}

AffixSide AffixTable::SideOf(const QString &mod_name, const QString &item_domain) const
{
    if (item_domain.isEmpty()) {
        return AffixSide::Undecided;
    }
    const auto found = m_by_name.find(mod_name);
    if (found == m_by_name.end()) {
        return AffixSide::Undecided;
    }
    bool prefix = false;
    bool suffix = false;
    for (const auto &[mod_domain, side] : found->second) {
        if ((mod_domain == item_domain) || !m_item_domains.contains(mod_domain)) {
            prefix |= (side == AffixSide::Prefix);
            suffix |= (side == AffixSide::Suffix);
        }
    }
    if (prefix == suffix) {
        return AffixSide::Undecided; // no mod, or mods of both sides
    }
    return prefix ? AffixSide::Prefix : AffixSide::Suffix;
}
