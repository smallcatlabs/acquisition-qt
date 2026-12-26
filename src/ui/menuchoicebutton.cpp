// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "ui/menuchoicebutton.h"

#include <QAction>
#include <QActionGroup>
#include <QFontMetrics>
#include <QKeyEvent>
#include <QMenu>
#include <QStyle>
#include <QStyleOptionButton>

namespace {

    // A text as a button and a menu take it: they read "&" as the mark of
    // a shortcut letter.
    QString literal(QString text)
    {
        return text.replace(QLatin1Char('&'), QLatin1String("&&"));
    }

} // namespace

MenuChoiceButton::MenuChoiceButton(QWidget *parent)
    : QPushButton(parent)
    , m_marks(new QActionGroup(this))
{
    auto *menu = new QMenu(this);
    setMenu(menu);
    // Said here, and not left to the platform: the button is reached by
    // Tab and by a click, and is nobody's default button.
    setFocusPolicy(Qt::StrongFocus);
    setAutoDefault(false);
    // One mark at most, and none when no entry is shown.
    m_marks->setExclusionPolicy(QActionGroup::ExclusionPolicy::ExclusiveOptional);
    // The marks are set when the menu opens, from the entry shown. A
    // triggered action checks itself, which says nothing of what is shown.
    connect(menu, &QMenu::aboutToShow, this, [this, menu] {
        for (int entry = 0; entry < count(); ++entry) {
            m_entries[static_cast<size_t>(entry)].action->setChecked(entry == m_entry);
        }
        menu->setMinimumWidth(width());
    });
}

void MenuChoiceButton::addEntry(const QString &text, const QVariant &value)
{
    const int entry = count();
    QAction *action = menu()->addAction(literal(text));
    action->setCheckable(true);
    m_marks->addAction(action);
    connect(action, &QAction::triggered, this, [this, entry] { emit chosen(entry); });
    m_entries.push_back(Entry{.text = text, .data = value, .action = action});
    updateGeometry();
}

int MenuChoiceButton::count() const
{
    return static_cast<int>(m_entries.size());
}

QString MenuChoiceButton::entryText(int entry) const
{
    return ((entry >= 0) && (entry < count())) ? m_entries[static_cast<size_t>(entry)].text
                                               : QString();
}

QVariant MenuChoiceButton::entryData(int entry) const
{
    return ((entry >= 0) && (entry < count())) ? m_entries[static_cast<size_t>(entry)].data
                                               : QVariant();
}

int MenuChoiceButton::findData(const QVariant &value) const
{
    for (int entry = 0; entry < count(); ++entry) {
        if (m_entries[static_cast<size_t>(entry)].data == value) {
            return entry;
        }
    }
    return -1;
}

void MenuChoiceButton::setUnlistedTexts(const QStringList &texts)
{
    m_unlisted = texts;
    updateGeometry();
}

void MenuChoiceButton::showEntry(int entry, const QString &unlisted)
{
    m_entry = ((entry >= 0) && (entry < count())) ? entry : -1;
    setText(literal(m_entry >= 0 ? entryText(m_entry) : unlisted));
}

int MenuChoiceButton::shownEntry() const
{
    return m_entry;
}

QVariant MenuChoiceButton::shownData() const
{
    return entryData(m_entry);
}

QSize MenuChoiceButton::sizeHint() const
{
    // As QPushButton::sizeHint() works it out for the text a button reads,
    // for the widest text this one may read. Not QPushButton's hint with
    // the difference in text widths added: a style has other terms in it
    // (Fusion makes a button that reads any text 80 pixels wide at least).
    ensurePolished();
    const QFontMetrics metrics = fontMetrics();
    QString widest;
    QSize contents;
    const auto consider = [&](const QString &text) {
        const QSize size = metrics.size(Qt::TextShowMnemonic, text);
        if (size.width() > contents.width()) {
            widest = text;
            contents = size;
        }
    };
    for (const Entry &entry : m_entries) {
        consider(literal(entry.text));
    }
    for (const QString &unlisted : m_unlisted) {
        consider(literal(unlisted));
    }
    if (widest.isEmpty()) {
        // No text at all: the room QPushButton gives a button with none.
        contents = metrics.size(Qt::TextShowMnemonic, QStringLiteral("XXXX"));
    }
    QStyleOptionButton option;
    initStyleOption(&option);
    option.text = widest;
    option.rect.setSize(contents); // the indicator's size depends on the height
    contents.rwidth() += style()->pixelMetric(QStyle::PM_MenuButtonIndicator, &option, this);
    return style()->sizeFromContents(QStyle::CT_PushButton, &option, contents, this);
}

QSize MenuChoiceButton::minimumSizeHint() const
{
    return sizeHint();
}

void MenuChoiceButton::keyPressEvent(QKeyEvent *event)
{
    // None of this is left to QPushButton, which takes the keys that press
    // a button from the platform's theme (Space everywhere, Enter on some),
    // and moves the focus to the next control for an arrow key.
    switch (event->key()) {
    case Qt::Key_Up:
    case Qt::Key_Down:
    case Qt::Key_Space:
    case Qt::Key_Select:
    case Qt::Key_Return:
    case Qt::Key_Enter:
        showMenu();
        // The keys start from the entry shown. Where none is shown none is
        // highlighted, and there is nothing for a key to choose until one
        // has moved to an entry.
        if (menu()->isVisible() && (m_entry >= 0)) {
            menu()->setActiveAction(m_entries[static_cast<size_t>(m_entry)].action);
        }
        break;
    default:
        // No other key is the button's: a typed character least of all.
        event->ignore();
        break;
    }
}
