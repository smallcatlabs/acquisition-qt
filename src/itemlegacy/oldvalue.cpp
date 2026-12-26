// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "itemlegacy/rules.h"

#include <algorithm>
#include <array>
#include <vector>

#include "affixtable.h"
#include "gamedata.h"
#include "item.h"
#include "itemlegacy/catalyst.h"
#include "poe/types/item.h"

// When the game changes the values of a modifier, the items that exist keep
// theirs until a Divine Orb rolls them again: "Gain 1 Mana per Enemy
// Killed", which starts at 4 since 3.26.0, or a flask's "39% additional
// Elemental Resistances during Effect", which ends at 20 since 3.24.0. So a
// value no modifier gives the line today says the item is older than the
// change (#845).
//
// The modifiers asked are the prefixes and suffixes of the game data that
// show the line on an item of this domain (GameData::AffixesOf). They are
// too many: the game data keeps tiers the game took out of the pool, and
// does not say so. That errs one way only. An old value one of them has is
// not found, and no value of today is missing.
//
// The game adds up the modifiers of one stat and shows one line, apart from
// a crafted or a fractured one, whose line is its own. 44% increased Stun
// and Block Recovery is two modifiers of today, each of at most 34%. An item
// has one modifier of a group at most, so:
//
// - where every modifier of the line is of the same groups, the value is one
//   modifier's, and has to be within the range of one;
// - otherwise the value can be a sum, and only one below the least any of
//   them gives is told.
//
// A line is left alone when a sum could be less than its parts: a modifier
// of the line has a value below zero, or another modifier shows the stat the
// other way round ("reduced" for "increased").
//
// Left alone too, since something but a modifier's own range set the value:
//
// - A ring or an amulet the game calls mirrored. A Reflecting Mist enhances
//   and inverts values at random, and no game data says how far.
// - An item with a line about modifier magnitudes, such as the implicit of a
//   Cogwork Ring, and one with a crucible tree, which can have one.
// - A catalyst's quality raises values: each range is widened by it.
// - A unique, whose older forms are a kind of their own (#842).
// - What is not gear, a flask or a jewel. The mods of maps, contracts and
//   tinctures were not looked at.
namespace {

    using Affixes = std::vector<AffixTable::Affix>;

    // Whether an item of the class has the values of its lines from modifiers
    // that are rolled as the game data says.
    bool RollsPlainly(const LegacySubject &subject, const GameData::ItemClass &item_class)
    {
        static const std::array<QString, 5> domains{QStringLiteral("item"),
                                                    QStringLiteral("flask"),
                                                    QStringLiteral("jewel"),
                                                    QStringLiteral("abyss_jewel"),
                                                    QStringLiteral("affliction_jewel")};
        if (std::ranges::find(domains, item_class.domain) == domains.end()) {
            return false;
        }
        const QString category = item_class.category();
        if (subject.item.mirrored()
            && ((category == QStringLiteral("rings")) || (category == QStringLiteral("amulets")))) {
            return false;
        }
        if (subject.reply.crucible) {
            return false;
        }
        return std::ranges::none_of(subject.item.text_mods(), [](const auto &section) {
            return std::ranges::any_of(section.second, [](const QString &line) {
                return line.contains(QStringLiteral("modifier magnitudes"), Qt::CaseInsensitive);
            });
        });
    }

    // Whether another modifier shows the line's stat the other way round.
    bool HasOpposite(const LegacySubject &subject,
                     const GameData::ItemClass &item_class,
                     const QString &key)
    {
        return std::ranges::any_of(AffixTable::OppositesOf(key), [&](const QString &opposite) {
            return !subject.game_data.AffixesOf(item_class, opposite).empty();
        });
    }

    // Whether no modifier or sum of modifiers of today can give the values.
    bool IsOutside(const std::vector<std::pair<double, double>> &values,
                   const Affixes &affixes,
                   double quality)
    {
        constexpr double slack = 1e-9;
        const double scale = 1 + (quality / 100);
        const auto fits = [&](const AffixTable::Affix &affix) {
            return std::ranges::equal(values,
                                      affix.values,
                                      [&](const auto &shown, const auto &range) {
                                          return (shown.first >= range.first - slack)
                                                 && (shown.first <= (range.second * scale) + slack);
                                      });
        };
        if (std::ranges::any_of(affixes, fits)) {
            return false;
        }
        const bool one_group = std::ranges::all_of(affixes, [&](const AffixTable::Affix &affix) {
            return affix.groups == affixes.front().groups;
        });
        if (one_group) {
            return true;
        }
        for (size_t i = 0; i < values.size(); ++i) {
            const bool below = std::ranges::all_of(affixes, [&](const AffixTable::Affix &affix) {
                return values[i].first < affix.values[i].first - slack;
            });
            if (below) {
                return true;
            }
        }
        return false;
    }

} // namespace

std::optional<QString> OldValueLegacy(const LegacySubject &subject)
{
    const poe::Item &reply = subject.reply;
    using poe::FrameType;
    const bool rolled = reply.frameType
                        && ((*reply.frameType == FrameType::Magic)
                            || (*reply.frameType == FrameType::Rare));
    // An item of a base the game data does not know has no category.
    if (!rolled || subject.item.category().isEmpty()) {
        return std::nullopt;
    }
    const GameData::ItemClass item_class = subject.game_data.ClassOf(subject.item.baseType(),
                                                                     reply.frameType,
                                                                     reply.properties);
    if (!RollsPlainly(subject, item_class)) {
        return std::nullopt;
    }
    const double quality = CatalystQuality(reply);

    static const std::array<QString, 3> sections{QStringLiteral("fracturedMods"),
                                                 QStringLiteral("explicitMods"),
                                                 QStringLiteral("craftedMods")};
    for (const QString &section : sections) {
        const auto lines = subject.item.text_mods().find(section);
        if (lines == subject.item.text_mods().end()) {
            continue;
        }
        for (const QString &line : lines->second) {
            const AffixTable::Reading reading = AffixTable::Read(line);
            const Affixes affixes = subject.game_data.AffixesOf(item_class, reading.key);
            if (reading.values.empty() || affixes.empty()) {
                continue;
            }
            const bool below_zero = std::ranges::any_of(affixes, [](const auto &affix) {
                return std::ranges::any_of(affix.values,
                                           [](const auto &range) { return range.first < 0; });
            });
            if (below_zero || !IsOutside(reading.values, affixes, quality)
                || HasOpposite(subject, item_class, reading.key)) {
                continue;
            }
            return QStringLiteral("has \"%1\", a value no modifier gives it today")
                .arg(QString(line).replace(u'\n', QStringLiteral(" / ")));
        }
    }
    return std::nullopt;
}
