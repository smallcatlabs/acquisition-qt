// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "ui/fieldvalidity.h"

#include <QCoreApplication>
#include <QLineEdit>
#include <QString>

#include "filters/fieldnumber.h"

void showFieldValidity(QLineEdit &field, bool invalid, const QString &tip)
{
    field.setToolTip(invalid ? tip : QString());
    field.setStyleSheet(invalid ? QStringLiteral("QLineEdit { color: #e05050; }") : QString());
}

void markWhenNotANumber(QLineEdit &field)
{
    QObject::connect(&field, &QLineEdit::textChanged, &field, [&field](const QString &text) {
        showFieldValidity(field,
                          !text.trimmed().isEmpty() && !parseFieldNumber(text),
                          QCoreApplication::translate("FieldValidity",
                                                      "Not a number: type a number such as 5, "
                                                      "2.5 or 2,5."));
    });
}

void markWhenNotAWholeNumber(QLineEdit &field, const QString &tip)
{
    field.setToolTip(tip);
    QObject::connect(&field, &QLineEdit::textChanged, &field, [&field, tip](const QString &text) {
        const bool invalid = !text.trimmed().isEmpty() && !parseFieldInteger(text);
        showFieldValidity(field,
                          invalid,
                          QCoreApplication::translate("FieldValidity",
                                                      "Not a whole number: type a number such "
                                                      "as 3."));
        if (!invalid) {
            field.setToolTip(tip);
        }
    });
}
