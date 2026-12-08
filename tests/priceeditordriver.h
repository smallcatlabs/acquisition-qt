// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QString>
#include <QVariant>

#include "buyout.h"

class QComboBox;
class QLineEdit;
class QWidget;

// The price editor's controls, driven the way a user drives them (#638):
// a type or a currency is chosen in its open list, an amount is typed. A
// test that sets a control (setCurrentIndex, setText) has entered nothing,
// and the editor sends nothing of it.

// Chooses the entry of `box` that carries `data` in its open list: the list
// is opened, and Enter is pressed on the entry. Fatal when the box has no
// such entry or its list does not open.
void chooseEntry(QComboBox *box, const QVariant &data);

// The three controls of the price editor in `parent`: the panel, or a
// window that holds it. Fatal when one is missing.
struct PriceEditorControls
{
    explicit PriceEditorControls(const QWidget &parent);

    QComboBox *type{nullptr};
    QComboBox *currency{nullptr};
    QLineEdit *value{nullptr};
};

// Types `text` over whatever the value box holds. Nothing is sent by it.
void typeAmount(QLineEdit *value, const QString &text);

// Enters one price for the rows the editor in `parent` shows, field by
// field: the type and then the currency (by its tag) are chosen from their
// lists, each only where its box does not read it already; then, for a type
// that asks an amount, `amount` is typed where the box does not read it, and
// Enter is pressed. What the editor sends, and how often, is the editor's
// affair: a field it shows already is not entered again.
void enterPrice(const QWidget &parent,
                Buyout::BuyoutType type,
                const QString &currency_tag = QString(),
                const QString &amount = QString());
