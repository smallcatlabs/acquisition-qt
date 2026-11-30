// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "ui/fittedcombobox.h"

#include <QAbstractItemView>
#include <QScrollBar>

FittedComboBox::FittedComboBox(QWidget *parent)
    : QComboBox(parent)
{}

void FittedComboBox::showPopup()
{
    QAbstractItemView *list = view();
    int width = list->sizeHintForColumn(0) + 2 * list->frameWidth();
    if (count() > maxVisibleItems()) {
        width += list->verticalScrollBar()->sizeHint().width();
    }
    list->setMinimumWidth(width);
    QComboBox::showPopup();
}
