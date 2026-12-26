// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz
// Decisions: M2

#pragma once

#include <variant>
#include <vector>

#include "fetchsourcekey.h"
#include "ratelimit/fetcherror.h"

// The typed terminal vocabulary (D4): a sum type so that invalid states, such
// as an error on a completion or skips on a failure, cannot be represented.
// Emitted exactly once per accepted Update() via
// ItemsManagerWorker::RefreshFinished (forwarded by ItemsManager), after every
// delta of the update; nothing of that update follows it.
struct SkippedSource
{
    FetchSourceKey source;       // same key as the deltas (D3)
    RateLimit::FetchError error; // the deterministic failure (D5)
};

struct CompletedRefresh
{
    std::vector<SkippedSource> skipped; // empty on a clean completion
};

struct FailedRefresh
{
    RateLimit::FetchError error; // the FIRST terminal error
};

using RefreshOutcome = std::variant<CompletedRefresh, FailedRefresh>;
