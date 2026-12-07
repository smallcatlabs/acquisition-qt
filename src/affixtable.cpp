// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "affixtable.h"

#include <algorithm>

namespace {

    // The domain of gear, and those whose mods gear takes besides its own.
    constexpr QLatin1StringView kItemDomain{"item"};
    constexpr QLatin1StringView kFossilDomain{"delve"};
    constexpr QLatin1StringView kUnveiledDomain{"unveiled"};
    constexpr QLatin1StringView kMercenaryDomain{"mercenary"};

    // The tag every item has, which a spawn weight names for "any other".
    constexpr QLatin1StringView kDefaultTag{"default"};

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

    // Whether a mod of this domain can be on an item of that one.
    bool DomainFits(const QString &mod_domain, const QString &item_domain)
    {
        if (mod_domain == item_domain) {
            return true;
        }
        return (item_domain == kItemDomain)
               && ((mod_domain == kFossilDomain) || (mod_domain == kUnveiledDomain)
                   || (mod_domain == kMercenaryDomain));
    }

    // Whether the tags a mod names leave an item with these tags among the
    // mod's items: they do unless the mod names tags and the item has none
    // of them.
    bool TagsFit(const AffixTable::Tags &only_on, const QStringList &item_tags)
    {
        return !only_on || std::ranges::any_of(*only_on, [&item_tags](const QString &tag) {
            return item_tags.contains(tag);
        });
    }

} // namespace

AffixTable::Tags AffixTable::NamedTags(const std::vector<std::pair<QString, int>> &spawn_weights)
{
    std::vector<QString> named;
    for (const auto &[tag, weight] : spawn_weights) {
        if (tag != kDefaultTag) {
            named.push_back(tag);
        } else if (weight > 0) {
            return std::nullopt;
        }
    }
    if (named.empty()) {
        return std::nullopt;
    }
    return named;
}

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

void AffixTable::AddFormerCraft(const QString &mod_name, const FormerCraft &craft)
{
    auto &former = m_by_name[mod_name].former_crafts;
    if (std::ranges::find(former, craft) == former.end()) {
        former.push_back(craft);
    }
}

AffixSide AffixTable::SideOf(const QString &mod_name,
                             AffixOrigin origin,
                             const QString &item_class,
                             const QString &domain,
                             const QStringList &tags) const
{
    // A mod that names no tag is asked on every item of its domain, and a
    // former craft on every item: not on one the game data does not know.
    if (item_class.isEmpty() || domain.isEmpty()) {
        return AffixSide::Undecided;
    }
    const auto found = m_by_name.find(mod_name);
    if (found == m_by_name.end()) {
        return AffixSide::Undecided;
    }
    Sides sides;
    switch (origin) {
    case AffixOrigin::Rolled:
        for (const Rolled &affix : found->second.rolled) {
            if (DomainFits(affix.domain, domain) && TagsFit(affix.only_on, tags)) {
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
        for (const FormerCraft &craft : found->second.former_crafts) {
            if (TagsFit(craft.only_on, tags)) {
                sides.add(craft.side);
            }
        }
        break;
    }
    return sides.agreed();
}
