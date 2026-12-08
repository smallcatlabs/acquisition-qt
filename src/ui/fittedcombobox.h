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

// A fitted combo box whose entry is chosen only in its open list (ruling 7
// of #638): a choice in it is written at once, to every selected row.
//
// It shows the entry its owner has it show (showEntry), and no other. When
// the user chooses an entry in the open list, by a click or Enter, it says
// so (chosenInList) and goes on showing what it showed: the owner decides
// what the choice makes of it.
//
// A plain QComboBox, closed, goes to another entry on Up, Down, Page Up,
// Page Down, Home, End, a typed character, text an input method commits
// and, where the style allows it, a turn of the wheel, and emits
// activated() for each as for a choice in the list. That signal cannot say
// which it was, and nothing here listens to it. Whatever makes another
// entry current, by those routes, by one not listed or from code, is undone
// at once: the box is put back to what it shows. So the rule does not rest
// on every route into QComboBox being known and closed.
//
// The keys that changed a closed box open its list instead, which is the
// ruled behaviour and no part of the guard. The box opens the list itself,
// so it makes no difference what a platform's QComboBox does with an arrow
// key (whether Qt opens the list for it on macOS was not confirmed, #638).
class ListChoiceComboBox : public FittedComboBox
{
    Q_OBJECT

public:
    explicit ListChoiceComboBox(QWidget *parent = nullptr);

    // Makes `entry` the one shown; with none (-1), the closed box reads
    // `unlisted` in its place.
    void showEntry(int entry, const QString &unlisted = QString());

signals:
    // The user chose this entry in the open list. The box still shows what
    // it showed.
    void chosenInList(int entry);

protected:
    void keyPressEvent(QKeyEvent *event) override;

private slots:
    // The list's own word that an entry was chosen in it.
    void listChose(const QModelIndex &entry);

private:
    // Makes the box read what it shows, if it reads anything else.
    void putBack();

    // What the box shows: the entry, and the text in its place with none.
    int m_entry{-1};
    QString m_text;
};
