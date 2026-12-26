// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz
// Decisions: M2

#pragma once

#include <QString>

#include <tuple>

#include "itemlocation.h"

// The key that delta replacements are applied by, used identically on both
// sides of the presentation-lane signals (D3): the worker's per-reply erase and
// the published copy's erase share this one predicate, so they can never
// diverge on a cross-type id collision. ItemLocation equality deliberately
// ignores fetch_id, so location equality must never stand in for this key. It
// governs only the replacement erases and the child reconciliation; the stores
// that key by a bare id are recorded in F66.
struct FetchSourceKey
{
    ItemLocationType type;
    QString fetch_id;

    static FetchSourceKey ForLocation(const ItemLocation &location)
    {
        return {location.type(), location.fetch_id()};
    }

    bool operator==(const FetchSourceKey &other) const = default;
    bool operator<(const FetchSourceKey &other) const
    {
        return std::tie(type, fetch_id) < std::tie(other.type, other.fetch_id);
    }
};
