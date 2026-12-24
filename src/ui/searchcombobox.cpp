// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2024 Tom Holz

#include "ui/searchcombobox.h"

#include <QAbstractItemModel>
#include <QAbstractItemView>
#include <QLineEdit>
#include <QScreen>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QWheelEvent>

#include <algorithm>

#include "ui/uidelays.h"

// The list is as wide as its widest option, not as wide as the box: a mod
// name is often wider than the filter panel (#424). It stops at the edge of
// the screen the box is on.
//
// Only the first MEASURED_ROWS options are measured: measuring takes some 15
// microseconds a name in a debug build. No list shown today comes near the
// bound: a Mods row offers at most ModsFilterForm::OFFERED_NAMES names, and
// the Type box the item classes and their sets.
void SearchComboCompleter::complete(const QRect &rect)
{
    QAbstractItemView *list = popup();
    if (list == nullptr) {
        return;
    }
    int width = 0;
    const QAbstractItemModel *options = list->model();
    const int measured = options ? std::min(options->rowCount(), MEASURED_ROWS) : 0;
    for (int row = 0; row < measured; ++row) {
        width = std::max(width, list->sizeHintForIndex(options->index(row, 0)).width());
    }
    if (measured > 0) {
        // The frame around the options, and the scroll bar of a long list.
        width += (2 * list->frameWidth()) + list->verticalScrollBar()->sizeHint().width();
    }
    if (const QWidget *box = widget()) {
        // The list opens at the box's left edge.
        const int left = box->mapToGlobal(QPoint(0, 0)).x();
        const QRect screen = box->screen()->availableGeometry();
        width = std::min(width, screen.right() - left + 1);
    }
    list->setMinimumWidth(std::max(width, 0));
    QCompleter::complete(rect);
}

// Return a custom shortened dalay for the combox box hover tooltip
int SearchComboStyle::styleHint(StyleHint hint,
                                const QStyleOption *option,
                                const QWidget *widget,
                                QStyleHintReturn *returnData) const
{
    if (hint == QStyle::SH_ToolTip_WakeUpDelay) {
        return TOOLTIP_DELAY_MSEC;
    } else {
        return QProxyStyle::styleHint(hint, option, widget, returnData);
    }
}

SearchComboBox::SearchComboBox(QAbstractItemModel *model, const QString &value, QWidget *parent)
    : QComboBox(parent)
    , m_completer(model, this)
{
    setEditable(true);
    setModel(model);
    if (!value.isEmpty()) {
        setCurrentText(value);
    }
    setCompleter(nullptr);
    setInsertPolicy(QComboBox::NoInsert);
    // The style is this box's to delete (#795). It is not given style(), the
    // application's own, which it would take over and delete with itself: with
    // none given it makes one of the same kind.
    auto *combo_style = new SearchComboStyle;
    combo_style->setParent(this);
    setStyle(combo_style);

    view()->setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Fixed);

    m_completer.setCompletionMode(QCompleter::PopupCompletion);
    m_completer.setFilterMode(Qt::MatchContains);
    m_completer.setCaseSensitivity(Qt::CaseInsensitive);
    m_completer.setWidget(this);

    connect(this, &QComboBox::editTextChanged, this, &SearchComboBox::OnTextEdited);

    // A chosen name longer than the box shows its start.
    connect(this, &QComboBox::currentIndexChanged, this, [this] {
        lineEdit()->setCursorPosition(0);
    });

    m_edit_timer.setInterval(UiDelays::instance().combo_edit);
    connect(&m_edit_timer, &QTimer::timeout, this, &SearchComboBox::OnEditTimeout);

    connect(&m_completer,
            QOverload<const QString &>::of(&QCompleter::activated),
            this,
            &SearchComboBox::OnCompleterActivated);
}

void SearchComboBox::showText(const QString &text)
{
    const QSignalBlocker blocker(this);
    setCurrentIndex(-1);
    setEditText(text);
    m_edit_timer.stop();
    m_skip_completer = false;
}

void SearchComboBox::wheelEvent(QWheelEvent *event)
{
    event->ignore();
}

void SearchComboBox::OnTextEdited()
{
    m_edit_timer.start();
}

void SearchComboBox::OnEditTimeout()
{
    m_edit_timer.stop();
    const QString &text = lineEdit()->text();
    if (text.isEmpty()) {
        return;
    }
    if (m_skip_completer) {
        setCurrentText(text);
        m_skip_completer = false;
        return;
    }
    m_completer.setCompletionPrefix(text);
    if (m_completer.setCurrentRow(1)) {
        // Trigger completion if there are 2 or more results.
        m_completer.complete();
    } else if (m_completer.setCurrentRow(0)) {
        // If there is only one compleition result, check to see
        // if it's just a partial completion.
        if (text != m_completer.currentCompletion()) {
            m_completer.complete();
        } else {
            setCurrentText(text);
        }
    }
}

void SearchComboBox::OnCompleterActivated(const QString &text)
{
    m_skip_completer = true;
    setCurrentText(text);
    lineEdit()->setCursorPosition(0);
    setToolTip(text);
}
