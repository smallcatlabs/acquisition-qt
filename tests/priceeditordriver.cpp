// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "priceeditordriver.h"

#include <QAbstractItemView>
#include <QComboBox>
#include <QLineEdit>
#include <QTest>

#include "applybuyout.h"

void chooseEntry(QComboBox *box, const QVariant &data)
{
    const int entry = box->findData(data);
    if (entry < 0) {
        qFatal("chooseEntry: %s has no entry for '%s'",
               qPrintable(box->objectName()),
               qPrintable(data.toString()));
    }
    // Through the open list, the only way the editor hears a choice: the
    // list is opened, the entry highlighted, and Enter pressed on it.
    box->showPopup();
    QAbstractItemView *list = box->view();
    if (!list->isVisible()) {
        qFatal("chooseEntry: the list of %s did not open", qPrintable(box->objectName()));
    }
    list->setCurrentIndex(box->model()->index(entry, box->modelColumn(), box->rootModelIndex()));
    QTest::keyClick(list, Qt::Key_Return);
}

PriceEditorControls::PriceEditorControls(const QWidget &parent)
    : type(parent.findChild<QComboBox *>("buyoutTypeComboBox"))
    , currency(parent.findChild<QComboBox *>("buyoutCurrencyComboBox"))
    , value(parent.findChild<QLineEdit *>("buyoutValueLineEdit"))
{
    if (!type || !currency || !value) {
        qFatal("PriceEditorControls: a control of the price editor is missing");
    }
}

void typeAmount(QLineEdit *value, const QString &text)
{
    value->selectAll();
    if (text.isEmpty()) {
        QTest::keyClick(value, Qt::Key_Delete);
    } else {
        QTest::keyClicks(value, text);
    }
}

void enterPrice(const QWidget &parent,
                Buyout::BuyoutType type,
                const QString &currency_tag,
                const QString &amount)
{
    const PriceEditorControls editor(parent);
    if ((editor.type->currentIndex() < 0) || (editor.type->currentData().toInt() != type)) {
        chooseEntry(editor.type, type);
    }
    if (!AsksAnAmount(type)) {
        return;
    }
    if ((editor.currency->currentIndex() < 0)
        || (editor.currency->currentData().toString() != currency_tag)) {
        chooseEntry(editor.currency, currency_tag);
    }
    if (editor.value->text() != amount) {
        typeAmount(editor.value, amount);
    }
    QTest::keyClick(editor.value, Qt::Key_Return);
}
