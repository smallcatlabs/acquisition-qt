// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QPushButton>
#include <QString>
#include <QStringList>
#include <QVariant>

#include <vector>

class QAction;
class QActionGroup;

// A button that shows one entry of a list and opens a menu of the entries:
// the control for a choice that is written the moment it is made (the type
// and the currency of a price, ruling 7 of #638).
//
// Its only output is chosen(): the user chose an entry in the open menu.
// What chooses one there is the menu's own to say, and chosen() is its
// QAction::triggered: a click on the entry, and the keys with which the
// platform's style activates the highlighted entry of a menu, which is
// Enter, and Space as well under a style that has it so
// (QStyle::SH_Menu_SpaceActivatesItem). No key is taken from the open menu
// and none is added to it. A closed button changes nothing: it has no entry
// to move to, so the wheel, a typed character and text from an input method
// do nothing to it. A menu closed without a choice, by Escape or by a click
// elsewhere, triggers nothing. A QComboBox was not kept to this: closed, it
// goes to another entry for keys, the wheel and input-method text, and its
// open list also commits the highlighted entry when F4 or Alt+Down closes
// it.
//
// What it shows, its owner has it show (showEntry): an entry's text, or
// another text in its place (one that the rows differ, say), or nothing. A
// choice changes nothing of that by itself. The menu, when it opens, marks
// the entry shown, and none when none is.
//
// Up, Down, Space and Enter on the focused button open the menu, on every
// platform, and from those keys the menu opens with the entry shown
// highlighted. No other key does anything. Closed, the button is as wide
// as the widest text it may read needs, so its width does not follow what
// it shows; the menu is as wide as its entries, and as the button at
// least.
class MenuChoiceButton : public QPushButton
{
    Q_OBJECT

public:
    explicit MenuChoiceButton(QWidget *parent = nullptr);

    // Adds an entry at the end: its text, and what the owner knows it by.
    void addEntry(const QString &text, const QVariant &value);
    int count() const;
    // The text and the data of an entry; empty and invalid for none (-1).
    QString entryText(int entry) const;
    QVariant entryData(int entry) const;
    // The first entry that carries `value`, or -1.
    int findData(const QVariant &value) const;

    // The texts the button may read that are no entry's (showEntry). It
    // asks for room for the widest of them and of its entries.
    void setUnlistedTexts(const QStringList &texts);

    // Makes `entry` the one shown; with none (-1), the button reads
    // `unlisted` in its place.
    void showEntry(int entry, const QString &unlisted = QString());
    // The entry shown, or -1, and its data.
    int shownEntry() const;
    QVariant shownData() const;

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

signals:
    // The user chose this entry in the open menu. The button still shows
    // what it showed.
    void chosen(int entry);

protected:
    void keyPressEvent(QKeyEvent *event) override;

private:
    struct Entry
    {
        QString text;
        QVariant data;
        QAction *action;
    };

    std::vector<Entry> m_entries;
    QActionGroup *m_marks;
    QStringList m_unlisted;
    // The entry shown, or -1: the button's text is its text, or with none
    // the text given in its place.
    int m_entry{-1};
};
