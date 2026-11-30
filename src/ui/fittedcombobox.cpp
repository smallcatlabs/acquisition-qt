// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "ui/fittedcombobox.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QScrollBar>
#include <QStyledItemDelegate>

FittedComboBox::FittedComboBox(QWidget *parent)
    : QComboBox(parent)
{}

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
