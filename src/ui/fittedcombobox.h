// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QComboBox>

class QStyledItemDelegate;

// A combo box whose open list is wide enough for its entries. A plain
// QComboBox opens its list as wide as the box. Under the Dark and Light
// themes its menu-style list also draws its entries some 30 px in without
// asking for the room, so a long entry ("Current Offer", "Cartographer's
// Chisel") was cut off.
class FittedComboBox : public QComboBox
{
    Q_OBJECT

public:
    explicit FittedComboBox(QWidget *parent = nullptr);

    // Measured each time the list opens, so it follows a change of theme.
    // Under a theme the list is a plain one from its first opening on, and
    // stays plain if the theme is changed back to the default in the same
    // session.
    void showPopup() override;

private:
    QStyledItemDelegate *m_plain{nullptr};
};
