// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "itemlegacy/rules.h"

#include "poe/types/frametype.h"
#include "poe/types/item.h"

// Some uniques dropped fractured in the Synthesis league (3.6). When its
// uniques came back in 3.8.0, GGG's notes said that "you cannot obtain
// Fractured items" (forum thread 2627574), and what fractures an item today
// takes no unique (#844).
//
// The flag alone decides it. The dataset marks a fractured line on six
// uniques only, and others were fractured too: a Perepiteia is not of the six.
std::optional<QString> FracturedUniqueLegacy(const LegacySubject &subject)
{
    if ((subject.reply.frameType != poe::FrameType::Unique)
        || !subject.reply.fractured.value_or(false)) {
        return std::nullopt;
    }
    return QStringLiteral("is unique, and fractured");
}
