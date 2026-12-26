// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "itemlegacy/rules.h"

#include <algorithm>

#include "affixtable.h"
#include "gamedata.h"
#include "item.h"
#include "itemlegacy/names.h"
#include "legacyreference.h"
#include "poe/types/frametype.h"
#include "poe/types/item.h"

namespace {

    bool IsUnique(const LegacySubject &subject)
    {
        using enum poe::FrameType;
        const auto frame = subject.reply.frameType;
        return frame && ((*frame == Unique) || (*frame == Foil) || (*frame == SupporterFoil));
    }

} // namespace

QString UniqueNameOf(const LegacySubject &subject)
{
    return (IsUnique(subject) && subject.reply.identified) ? subject.item.name() : QString();
}

QString SinceVersion(const QString &version)
{
    return version.isEmpty() ? QString() : QStringLiteral(" since %1").arg(version);
}

namespace {

    using Unique = LegacyReference::Unique;

    // Whether the dataset has the unique on this base type in a form that
    // is not retired: a base type is of some of the unique's variants, or
    // of all of them.
    bool StillOn(const Unique &unique, const QString &base_type)
    {
        return std::ranges::any_of(unique.bases, [&](const LegacyReference::Base &base) {
            if (base.name != base_type) {
                return false;
            }
            return base.variants.empty() || std::ranges::any_of(base.variants, [&](int variant) {
                       return unique.variants[size_t(variant)].retired_in.isEmpty();
                   });
        });
    }

    // The item's first enchantment line that `type` names, or nothing.
    std::optional<QString> EnchantmentOf(const LegacyReference::ItemType &type, const Item &item)
    {
        const auto lines = item.text_mods().find(QStringLiteral("enchantMods"));
        if (lines == item.text_mods().end()) {
            return std::nullopt;
        }
        for (const QString &line : lines->second) {
            if (std::ranges::find(type.enchantments, AffixTable::KeyOf(line))
                != type.enchantments.end()) {
                return line.simplified();
            }
        }
        return std::nullopt;
    }

    // Whether a unique nobody has identified may be one of today: any unique
    // that can be obtained and is still on the base type.
    bool AnyStillOn(const LegacyReference &reference, const QString &base_type)
    {
        return std::ranges::any_of(reference.uniques(), [&](const Unique &unique) {
            return unique.obtainable && StillOn(unique, base_type);
        });
    }

} // namespace

// The game still knows the item and no longer gives it: a type of item that
// no longer drops (a Perandus Coin, a leaguestone, an Awakened gem, a wand
// base type), or a unique that can no longer be obtained (a fated unique, a
// Harbinger piece). The game data does not say so, and the item has no line
// that does. The legacy reference dataset names them: the item types and
// some uniques from the patch notes, the other uniques from Path of
// Building. Counted as legacy, as a kind of its own (ruled 2026-12-24,
// #841).
std::optional<QString> DiscontinuedLegacy(const LegacySubject &subject)
{
    const LegacyReference &reference = subject.game_data.legacy_reference();
    const QString &base_type = subject.reply.baseType;

    const QString name = UniqueNameOf(subject);
    const auto uniques = name.isEmpty() ? std::vector<const Unique *>{}
                                        : reference.UniquesNamed(name);
    if (const auto *note = name.isEmpty() ? nullptr : reference.UniqueNoteNamed(name)) {
        // A unique under a name it no longer has is a kind of its own
        // (renamedunique.cpp), whatever else is known of the old name.
        if (!note->renamed_to.isEmpty()) {
            return std::nullopt;
        }
        if (!note->obtainable) {
            return QStringLiteral("is a unique that can no longer be obtained%1")
                .arg(SinceVersion(note->since));
        }
    }
    // A name on several base types is several uniques (Grand Spectrum).
    if (!uniques.empty() && std::ranges::none_of(uniques, &Unique::obtainable)) {
        return QStringLiteral("is a unique that can no longer be obtained");
    }

    // By its base type: a magic item's type line has its affixes. A unique
    // can stay on a base type that no longer drops by itself, so one the
    // dataset has there in a form of today is left alone.
    const auto *type = reference.ItemTypeNamed(base_type);
    if (!type || type->drops) {
        return std::nullopt;
    }
    if (std::ranges::any_of(uniques,
                            [&](const Unique *unique) { return StillOn(*unique, base_type); })) {
        return std::nullopt;
    }
    // An unidentified unique has no name to look up, and may be any the
    // dataset has on the base type (#874).
    if (IsUnique(subject) && !subject.reply.identified && AnyStillOn(reference, base_type)) {
        return std::nullopt;
    }
    QString what = type->name;
    if (!type->enchantments.empty()) {
        // Some items of the type can still be obtained: the enchantment
        // says which cannot (a Medium Cluster Jewel of the aura type).
        const auto enchantment = EnchantmentOf(*type, subject.item);
        if (!enchantment) {
            return std::nullopt;
        }
        what += QStringLiteral(" with \"%1\"").arg(*enchantment);
    }
    return QStringLiteral("is of a type that can no longer be obtained%1 (%2)")
        .arg(SinceVersion(type->since), what);
}
