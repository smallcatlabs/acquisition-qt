// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "affixtable.h"

#include <algorithm>

namespace {

    // The domain of gear, and the two whose mods gear takes besides its own.
    constexpr QLatin1StringView kItemDomain{"item"};
    constexpr QLatin1StringView kFossilDomain{"delve"};
    constexpr QLatin1StringView kUnveiledDomain{"unveiled"};

    // The sides seen so far, as the one side they agree on.
    class Sides
    {
    public:
        void add(AffixSide side)
        {
            m_prefix |= (side == AffixSide::Prefix);
            m_suffix |= (side == AffixSide::Suffix);
        }
        AffixSide agreed() const
        {
            if (m_prefix == m_suffix) {
                return AffixSide::Undecided; // none, or both
            }
            return m_prefix ? AffixSide::Prefix : AffixSide::Suffix;
        }

    private:
        bool m_prefix{false};
        bool m_suffix{false};
    };

} // namespace

void AffixTable::AddRolled(const QString &mod_name, const Rolled &affix)
{
    auto &rolled = m_by_name[mod_name].rolled;
    if (std::ranges::find(rolled, affix) == rolled.end()) {
        rolled.push_back(affix);
    }
}

void AffixTable::AddCrafted(const QString &mod_name, const QString &item_class, AffixSide side)
{
    auto &crafted = m_by_name[mod_name].crafted;
    const std::pair entry{item_class, side};
    if (std::ranges::find(crafted, entry) == crafted.end()) {
        crafted.push_back(entry);
    }
}

bool AffixTable::CanBeOn(const Rolled &affix, const QString &domain, const QStringList &tags)
{
    const bool of_the_domain = (affix.domain == domain)
                               || ((domain == kItemDomain)
                                   && ((affix.domain == kFossilDomain)
                                       || (affix.domain == kUnveiledDomain)));
    if (!of_the_domain) {
        return false;
    }
    if (affix.essence_only) {
        return true;
    }
    for (const auto &[tag, spawns] : affix.spawn_weights) {
        if (tags.contains(tag)) {
            return spawns;
        }
    }
    return false;
}

AffixSide AffixTable::SideOf(const QString &mod_name,
                             AffixOrigin origin,
                             const QString &item_class,
                             const QString &domain,
                             const QStringList &tags) const
{
    const auto found = m_by_name.find(mod_name);
    if (found == m_by_name.end()) {
        return AffixSide::Undecided;
    }
    Sides sides;
    switch (origin) {
    case AffixOrigin::Rolled:
        for (const Rolled &affix : found->second.rolled) {
            if (CanBeOn(affix, domain, tags)) {
                sides.add(affix.side);
            }
        }
        break;
    case AffixOrigin::Crafted:
        for (const auto &[crafted_on, side] : found->second.crafted) {
            if (crafted_on == item_class) {
                sides.add(side);
            }
        }
        break;
    }
    return sides.agreed();
}
