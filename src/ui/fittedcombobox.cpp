// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "ui/fittedcombobox.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QFontMetrics>
#include <QKeyEvent>
#include <QScrollBar>
#include <QStyle>
#include <QStyleOptionComboBox>
#include <QStyledItemDelegate>
#include <QWheelEvent>

FittedComboBox::FittedComboBox(QWidget *parent)
    : QComboBox(parent)
{}

void FittedComboBox::setUnlistedTexts(const QStringList &texts)
{
    m_unlisted = texts;
    updateGeometry();
}

QSize FittedComboBox::sizeHint() const
{
    return withRoomForUnlistedTexts(QComboBox::sizeHint());
}

QSize FittedComboBox::minimumSizeHint() const
{
    return withRoomForUnlistedTexts(QComboBox::minimumSizeHint());
}

QSize FittedComboBox::withRoomForUnlistedTexts(QSize hint) const
{
    // As wide as QComboBox takes a text to be for its own hint, and as it
    // is drawn.
    const QFontMetrics metrics = fontMetrics();
    int text = 0;
    for (const QString &unlisted : m_unlisted) {
        text = qMax(text, metrics.horizontalAdvance(unlisted));
        text = qMax(text, metrics.boundingRect(unlisted).width());
    }
    if (text == 0) {
        return hint;
    }
    // The width the style gives a closed box whose text is that wide, as
    // QComboBox works out its own hint from its widest entry.
    QStyleOptionComboBox option;
    initStyleOption(&option);
    const QSize needed = style()->sizeFromContents(QStyle::CT_ComboBox,
                                                   &option,
                                                   QSize(text, metrics.height()),
                                                   this);
    return QSize(qMax(hint.width(), needed.width()), hint.height());
}

void FittedComboBox::showPopup()
{
    // Under a style sheet Qt's menu-style list draws its entries some 30 px
    // in and leaves that out of the width it asks for, so it is replaced by
    // a plain list, which asks for the width it draws in. Without one the
    // style's own list is kept.
    if (!qApp->styleSheet().isEmpty() && !m_plain) {
        m_plain = new QStyledItemDelegate(this);
        setItemDelegate(m_plain);
    }
    QAbstractItemView *list = view();
    int width = list->sizeHintForColumn(0) + 2 * list->frameWidth();
    if (count() > maxVisibleItems()) {
        width += list->verticalScrollBar()->sizeHint().width();
    }
    list->setMinimumWidth(width);
    QComboBox::showPopup();
}

ListChoiceComboBox::ListChoiceComboBox(QWidget *parent)
    : FittedComboBox(parent)
{}

void ListChoiceComboBox::keyPressEvent(QKeyEvent *event)
{
    // What QComboBox does with a key, sorted by what it does to the entry.
    enum class Key { Opens, Harmless, Dropped };
    Key key = Key::Dropped;
    switch (event->key()) {
    case Qt::Key_Up:
    case Qt::Key_Down:
    case Qt::Key_PageUp:
    case Qt::Key_PageDown:
    case Qt::Key_Home:
    case Qt::Key_End:
        // QComboBox goes to another entry.
        key = Key::Opens;
        break;
    case Qt::Key_Enter:
    case Qt::Key_Return:
    case Qt::Key_Escape:
    case Qt::Key_F4:
        // QComboBox leaves these to the window, or opens the list.
        key = Key::Harmless;
        break;
    default: {
        const QString text = event->text();
        if (text.isEmpty()) {
            // A key that types nothing (a modifier, Left, F1): QComboBox
            // opens the list for the platform's press keys and ignores the
            // rest.
            key = Key::Harmless;
        } else if (text.front().isPrint()
                   && !(event->modifiers() & (Qt::ControlModifier | Qt::MetaModifier))) {
            // A character typed: QComboBox searches the entries for it.
            key = Key::Opens;
        }
        // Anything else that makes text (Ctrl+C) would be searched for
        // too, and is dropped.
        break;
    }
    }

    switch (key) {
    case Key::Opens:
        if (!view()->isVisible()) {
            showPopup();
        }
        event->accept();
        break;
    case Key::Harmless:
        FittedComboBox::keyPressEvent(event);
        break;
    case Key::Dropped:
        event->ignore();
        break;
    }
}

void ListChoiceComboBox::wheelEvent(QWheelEvent *event)
{
    // Not QComboBox's, which goes to the next entry where the style allows
    // it. Ignored, so that what the box is in may scroll.
    event->ignore();
}
