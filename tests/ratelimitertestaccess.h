// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2027 Tom Holz

#pragma once

#include "ratelimit/ratelimiter.h"

// The test seam into RateLimiter, on the pattern of WorkerTestAccess:
// RateLimiter only names this class a friend, and it is defined here.
class RateLimiterTestAccess
{
public:
    explicit RateLimiterTestAccess(RateLimiter &limiter)
        : m_limiter(limiter)
    {}

    // What the once-a-second status timer does when it fires: a test decides
    // the moment, so the values come from its clock.
    void sendStatusUpdate() const { m_limiter.sendStatusUpdate(); }

    // Whether that timer runs.
    bool statusTimerRunning() const { return m_limiter.m_update_timer.isActive(); }

private:
    RateLimiter &m_limiter;
};
