// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "itemlegacy/rules.h"

#include "item.h"
#include "poe/types/frametype.h"
#include "poe/types/item.h"

// Items were synthesised in the Synthesis league (3.6) and later by a craft
// of Harvest's. GGG's notes for 3.29.0 (forum thread 3985332): "Non-Unique
// Synthesised Items can no longer be obtained, except through Corrupting
// Synthesis Unique Items to be Rare items."
//
// So a corrupted rare item says nothing here. Its base type would tell the
// old ones, those on a base no Synthesis unique has, but no source lists
// those uniques.
std::optional<QString> SynthesisedLegacy(const LegacySubject &subject)
{
    using enum poe::FrameType;
    const poe::Item &reply = subject.reply;
    if (!reply.synthesised.value_or(false)) {
        return std::nullopt;
    }
    const auto frame = reply.frameType;
    const bool made_by_corruption = (frame == Rare) && subject.item.corrupted();
    if (((frame != Normal) && (frame != Magic) && (frame != Rare)) || made_by_corruption) {
        return std::nullopt;
    }
    return QStringLiteral("is synthesised, and not unique");
}
