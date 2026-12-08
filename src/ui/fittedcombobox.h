// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QComboBox>
#include <QStringList>

class QStyledItemDelegate;

// A combo box whose open list is wide enough for its entries. A plain
// QComboBox opens its list as wide as the box. Under the Dark and Light
// themes its menu-style list also draws its entries some 30 px in without
// asking for the room, so a long entry ("Current Offer", "Cartographer's
// Chisel") was cut off.
//
// Closed, it also has room for the texts it is told it may read with no
// entry current (setUnlistedTexts).
class FittedComboBox : public QComboBox
{
    Q_OBJECT

public:
    explicit FittedComboBox(QWidget *parent = nullptr);

    // The texts the closed box may read with no entry current: what its
    // placeholder text is at one time or another. The box asks for room for
    // the widest of them whichever it reads, so its width does not follow
    // what is shown. A plain QComboBox asks for room for its placeholder
    // text of the moment its size was last worked out, which for a box that
    // has been shown is its first showing.
    void setUnlistedTexts(const QStringList &texts);

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

    // Measured each time the list opens, so it follows a change of theme.
    // Under a theme the list is a plain one from its first opening on, and
    // stays plain if the theme is changed back to the default in the same
    // session.
    void showPopup() override;

private:
    // `hint`, no narrower than the closed box needs for the unlisted texts.
    QSize withRoomForUnlistedTexts(QSize hint) const;

    QStyledItemDelegate *m_plain{nullptr};
    QStringList m_unlisted;
};

// A fitted combo box whose entry changes only through its open list
// (ruling 7 of #638): a choice in it is written at once, to every selected
// row, so nothing that reaches the closed box may make one.
//
// A plain QComboBox, closed, goes to another entry on Up, Down, Page Up,
// Page Down, Home, End, a typed character (the next entry that begins with
// it) and, where the style allows it, a turn of the wheel, and emits
// activated() for it as for a choice. Here each of those keys opens the
// list and changes nothing, and the wheel does nothing. In the open list a
// click or Enter chooses and Escape closes it, as in any combo box: those
// go to the list, not to the box.
//
// Those keys never reach QComboBox: the box opens the list itself, so it
// makes no difference what a platform's QComboBox does with an arrow key
// (whether Qt opens the list for it on macOS was not confirmed, #638).
// QComboBox is given only Enter, Return, Escape, F4 and the keys that type
// nothing, with which it opens the list or does nothing.
class ListChoiceComboBox : public FittedComboBox
{
    Q_OBJECT

public:
    explicit ListChoiceComboBox(QWidget *parent = nullptr);

protected:
    void keyPressEvent(QKeyEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
};
