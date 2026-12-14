// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QString>
#include <QVariant>

#include "buyout.h"

class MenuChoiceButton;
class QLineEdit;
class QWidget;

// The price editor's controls, driven the way a user drives them (#638):
// a type or a currency is chosen in its button's menu, an amount is typed.
// A test that sets a control (showEntry, setText) has entered nothing, and
// the editor sends nothing of it.

// Chooses the entry of `button` that carries `data` in its menu: the
// entry's action is triggered, which is what choosing it in the open menu
// does, by a click or by a key the menu chooses its highlighted entry for
// (BuyoutPanelTest shows a click and Enter on the open menu). Fatal
// when the button has no such entry, or is disabled: the menu of a
// disabled button cannot be opened.
void chooseEntry(MenuChoiceButton *button, const QVariant &data);

// The three controls of the price editor in `parent`: the panel, or a
// window that holds it. Fatal when one is missing.
struct PriceEditorControls
{
    explicit PriceEditorControls(const QWidget &parent);

    MenuChoiceButton *type{nullptr};
    MenuChoiceButton *currency{nullptr};
    QLineEdit *value{nullptr};
};

// Types `text` over whatever the value box holds. Nothing is sent by it.
void typeAmount(QLineEdit *value, const QString &text);

// The grey text the value box shows in place of an amount ("(mixed)",
// #638), as the box draws it at the width it has: whole, or cut short and
// ended with an ellipsis where the box has less room than the text needs.
QString placeholderAsDrawn(const QLineEdit &value);

// Enters one price for the rows the editor in `parent` shows, field by
// field: the type and then the currency (by its tag) are chosen from their
// menus, each only where its button does not show it already; then, for a type
// that asks an amount, `amount` is typed where the box does not read it, and
// Enter is pressed. What the editor sends, and how often, is the editor's
// affair: a field it shows already is not entered again.
void enterPrice(const QWidget &parent,
                Buyout::BuyoutType type,
                const QString &currency_tag = QString(),
                const QString &amount = QString());
