// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "priceeditordriver.h"

#include <QAction>
#include <QLineEdit>
#include <QMenu>
#include <QStyle>
#include <QStyleOptionFrame>
#include <QTest>

#include "applybuyout.h"
#include "ui/menuchoicebutton.h"

void chooseEntry(MenuChoiceButton *button, const QVariant &data)
{
    const int entry = button->findData(data);
    if (entry < 0) {
        qFatal("chooseEntry: %s has no entry for '%s'",
               qPrintable(button->objectName()),
               qPrintable(data.toString()));
    }
    if (!button->isEnabled()) {
        qFatal("chooseEntry: %s is disabled, and its menu cannot be opened",
               qPrintable(button->objectName()));
    }
    button->menu()->actions().at(entry)->trigger();
}

PriceEditorControls::PriceEditorControls(const QWidget &parent)
    : type(parent.findChild<MenuChoiceButton *>("buyoutTypeButton"))
    , currency(parent.findChild<MenuChoiceButton *>("buyoutCurrencyButton"))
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

QString placeholderAsDrawn(const QLineEdit &value)
{
    // The room as QLineEdit::paintEvent() works it out, from the option
    // QLineEdit::initStyleOption() fills in: what the style leaves inside
    // the frame, less the text margins and the two pixels QLineEdit keeps
    // on either side of its text (QLineEditPrivate::horizontalMargin). It
    // then draws the placeholder elided to that room, at the right.
    QStyleOptionFrame option;
    option.initFrom(&value);
    option.rect = value.contentsRect();
    option.lineWidth = value.hasFrame() ? value.style()->pixelMetric(QStyle::PM_DefaultFrameWidth,
                                                                     &option,
                                                                     &value)
                                        : 0;
    option.midLineWidth = 0;
    option.state |= QStyle::State_Sunken;
    option.features = QStyleOptionFrame::None;
    const QRect contents = value.style()
                               ->subElementRect(QStyle::SE_LineEditContents, &option, &value)
                               .marginsRemoved(value.textMargins());
    const int room = contents.width() - (2 * 2);
    return value.fontMetrics().elidedText(value.placeholderText(), Qt::ElideRight, room);
}

void enterPrice(const QWidget &parent,
                Buyout::BuyoutType type,
                const QString &currency_tag,
                const QString &amount)
{
    const PriceEditorControls editor(parent);
    if ((editor.type->shownEntry() < 0) || (editor.type->shownData().toInt() != type)) {
        chooseEntry(editor.type, type);
    }
    if (!AsksAnAmount(type)) {
        return;
    }
    if ((editor.currency->shownEntry() < 0)
        || (editor.currency->shownData().toString() != currency_tag)) {
        chooseEntry(editor.currency, currency_tag);
    }
    if (editor.value->text() != amount) {
        typeAmount(editor.value, amount);
    }
    QTest::keyClick(editor.value, Qt::Key_Return);
}
