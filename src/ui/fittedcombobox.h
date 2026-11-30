// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QComboBox>

// A combo box whose open list is wide enough for its entries. A plain
// QComboBox opens its list as wide as the box; under the Dark and Light
// themes the list also keeps a column for a check mark, so a long entry
// ("Current Offer", "Cartographer's Chisel") was cut off.
class FittedComboBox : public QComboBox
{
    Q_OBJECT

public:
    explicit FittedComboBox(QWidget *parent = nullptr);

    // Measured each time the list opens, so it follows a change of theme.
    void showPopup() override;
};
