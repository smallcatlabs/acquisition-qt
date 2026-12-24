// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <chrono>

// How long the window waits before it acts on what comes in bursts: typing,
// a selection on the move, the replies of a refresh. Each wait is a timer
// that fires once, so what it puts off still happens from the event loop,
// after what was asked before it, however short the wait is.
//
// The waits are named in one place so that they can be set: a widget reads
// its wait when it is built. The application never sets one. The tests run
// with all of them at zero (tests/testrunner.cpp), so that no test waits on
// the clock for one, and a test about a wait sets its own.
struct UiDelays
{
    // The details pane draws the current item once the selection rests.
    std::chrono::milliseconds details_pane{100};
    // An edit of the search form is applied once the typing pauses.
    std::chrono::milliseconds search_form{350};
    // The delta-path column-resize debounce (S7 review round 1): each
    // ResizeTreeColumns pass costs ~10 ms regardless of scale, so a
    // refresh burst pays at most one per interval instead of one per
    // applied delta. Non-resetting, so a sustained burst still resizes
    // this often (bounded staleness AND bounded work).
    std::chrono::milliseconds delta_resize{250};
    // A list of a search form offers its choices once the typing pauses.
    std::chrono::milliseconds combo_edit{350};

    static UiDelays &instance()
    {
        static UiDelays delays;
        return delays;
    }
};
