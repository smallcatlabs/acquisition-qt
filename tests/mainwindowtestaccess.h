// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2027 Tom Holz

#pragma once

#include "ui/mainwindow.h"

// The test seam into MainWindow, on the pattern of WorkerTestAccess:
// MainWindow only names this class a friend, and it is defined here.
class MainWindowTestAccess
{
public:
    explicit MainWindowTestAccess(MainWindow &window)
        : m_window(window)
    {}

    // What the window does once a legacy import has given the buyout manager
    // its prices, without the import's dialogs.
    void onLegacyBuyoutsImported() const { m_window.onLegacyBuyoutsImported(); }

private:
    MainWindow &m_window;
};
