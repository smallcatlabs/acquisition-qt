// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "ui/fittedcombobox.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QFontMetrics>
#include <QScrollBar>
#include <QStyle>
#include <QStyleOptionComboBox>
#include <QStyledItemDelegate>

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
