// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "itemlegacy/rules.h"

#include <algorithm>
#include <array>
#include <utility>

#include "affixtable.h"
#include "gamedata.h"
#include "item.h"
#include "legacyreference.h"
#include "poe/types/item.h"

// Patch notes say of a modifier that it "can no longer roll" on a kind of
// item: resistances on weapons (3.26.0), Item Quantity on any equipment
// (3.25.0). The items that had the line kept it, so the line on that kind
// of item says the item is older than the note (#846). The legacy reference
// dataset lists those lines, each with the item classes, the sections of an
// item and the note (LegacyReference::RetiredMod), and only the ones that
// nothing else gives the class today: an essence, the crafting bench or a
// corruption often still gives what a note took from the ordinary pool
// (tools/legacy_dataset/check_retired_mods.py).
//
// A line is compared as an affix's is (AffixTable::KeyOf), with the item's
// class and the section the reply sent it in. What is left alone:
//
// - A unique, whose lines are its own design's. Its older forms are a kind
//   of their own (#842).
// - The sections an entry does not name. An enchantment, a scourge mod and
//   a crucible passive have sources of their own.
// - For an entry of synthesised implicits, an item that is not synthesised,
//   and one that is corrupted: a corruption can replace the implicits.
// - An item of a base the game data does not know, which has no class.
//
// The first such line is the reason, in the order the game shows the
// sections.
std::optional<QString> RetiredModLegacy(const LegacySubject &subject)
{
    const LegacyReference &reference = subject.game_data.legacy_reference();
    const QString &category = subject.item.category();
    if (reference.retired_mods().empty() || category.isEmpty()) {
        return std::nullopt;
    }
    const poe::Item &reply = subject.reply;
    using poe::FrameType;
    const bool plain = reply.frameType
                       && ((*reply.frameType == FrameType::Normal)
                           || (*reply.frameType == FrameType::Magic)
                           || (*reply.frameType == FrameType::Rare));
    if (!plain) {
        return std::nullopt;
    }
    const bool synthesis_kept = reply.synthesised.value_or(false) && !subject.item.corrupted();

    // The reply's section, and the dataset's name for it.
    static const std::array<std::pair<QString, QString>, 4> sections{{
        {QStringLiteral("implicitMods"), QStringLiteral("implicit")},
        {QStringLiteral("fracturedMods"), QStringLiteral("fractured")},
        {QStringLiteral("explicitMods"), QStringLiteral("explicit")},
        {QStringLiteral("craftedMods"), QStringLiteral("crafted")},
    }};
    for (const auto &[member, section] : sections) {
        const auto lines = subject.item.text_mods().find(member);
        if (lines == subject.item.text_mods().end()) {
            continue;
        }
        for (const QString &text : lines->second) {
            // A mod of two lines can arrive as one string.
            for (const QString &line : text.split(u'\n', Qt::SkipEmptyParts)) {
                const auto entries = reference.RetiredModsFor(AffixTable::KeyOf(line),
                                                              category,
                                                              section);
                for (const LegacyReference::RetiredMod *entry : entries) {
                    if (entry->synthesised && !synthesis_kept) {
                        continue;
                    }
                    const auto item_class
                        = std::ranges::find_if(entry->item_classes, [&](const QString &name) {
                              return name.compare(category, Qt::CaseInsensitive) == 0;
                          });
                    return QStringLiteral(
                               "has \"%1\", which can no longer be added to %2 (since %3)")
                        .arg(line.simplified(), *item_class, entry->since);
                }
            }
        }
    }
    return std::nullopt;
}
