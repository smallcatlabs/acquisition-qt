// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "ui/modsfilterform.h"

#include <QAbstractItemView>
#include <QGridLayout>
#include <QLineEdit>
#include <QPushButton>
#include <QStringListModel>
#include <QWidget>

#include <algorithm>
#include <optional>
#include <utility>

#include "filters/fieldnumber.h"
#include "modnamelist.h"
#include "ui/fieldvalidity.h"
#include "ui/searchcombobox.h"

namespace {

    // Text that is not a number is no bound (#270), never a bound of 0.
    std::optional<double> parse(const QLineEdit *textbox)
    {
        return ParseFieldNumber(textbox->text());
    }

} // namespace

// A row's box offers, under it, the names that match what is typed
// (ModNameList::Matches). The row changes the search only when the user
// types or chooses a name; filling it from a saved search is neither.
class ModsFilterForm::Row
{
public:
    Row(const ModNameList &modNames,
        const ModRow &state,
        std::function<void()> onChanged,
        std::function<void(Row &)> onDeleted)
        : m_modNames(modNames)
        , m_onChanged(std::move(onChanged))
        , m_onDeleted(std::move(onDeleted))
        , m_modText(new QLineEdit)
        , m_minText(new QLineEdit)
        , m_maxText(new QLineEdit)
        , m_deleteButton(new QPushButton("X"))
        , m_completer(new SearchComboCompleter(m_modText))
        , m_offered(new QStringListModel(m_completer))
    {
        m_modText->setObjectName("modsRowName");
        m_modText->setPlaceholderText("mod");
        MarkWhenNotANumber(*m_minText);
        MarkWhenNotANumber(*m_maxText);
        restore(state);

        // The completer shows the offered names as they are. It is given the
        // box with setWidget, not QLineEdit::setCompleter: the box would then
        // hand it what is typed, which it matches as the start of a name,
        // making its own pick among the names, and would show each name the
        // user moves to in place of what was typed.
        m_completer->setModel(m_offered);
        m_completer->setCompletionMode(QCompleter::UnfilteredPopupCompletion);
        m_completer->setWidget(m_modText);

        QObject::connect(m_modText, &QLineEdit::textEdited, m_modText, [this](const QString &text) {
            m_offered->setStringList(m_modNames.Matches(text, OFFERED_NAMES));
            m_completer->complete(); // closes the list when it is empty
            // The first name is what Return takes, and is shown highlighted.
            QAbstractItemView *list = m_completer->popup();
            list->setCurrentIndex(list->model()->index(0, 0));
            m_onChanged();
        });
        QObject::connect(m_completer,
                         qOverload<const QString &>(&QCompleter::activated),
                         m_modText,
                         [this](const QString &name) {
                             m_modText->setText(name);
                             m_onChanged();
                         });
        QObject::connect(m_minText, &QLineEdit::textEdited, m_minText, [this] { m_onChanged(); });
        QObject::connect(m_maxText, &QLineEdit::textEdited, m_maxText, [this] { m_onChanged(); });
        QObject::connect(m_deleteButton, &QPushButton::clicked, m_deleteButton, [this] {
            m_onDeleted(*this);
        });
    }

    void addToLayout(QGridLayout *layout, int row)
    {
        layout->addWidget(m_modText, row, 0, 1, kColumnCount);
        layout->addWidget(m_minText, row + 1, kMinField);
        layout->addWidget(m_maxText, row + 1, kMaxField);
        layout->addWidget(m_deleteButton, row + 1, kDeleteButton);
    }

    void destroyWidgets(QGridLayout *layout)
    {
        layout->removeWidget(m_modText);
        layout->removeWidget(m_minText);
        layout->removeWidget(m_maxText);
        layout->removeWidget(m_deleteButton);

        delete std::exchange(m_modText, nullptr);
        delete std::exchange(m_minText, nullptr);
        delete std::exchange(m_maxText, nullptr);
        delete std::exchange(m_deleteButton, nullptr);
    }

    ModRow state() const
    {
        // Surrounding whitespace is not part of a mod name: text that is
        // only whitespace chooses no mod (#271).
        return {m_modText->text().trimmed(), parse(m_minText), parse(m_maxText)};
    }

private:
    void restore(const ModRow &state)
    {
        m_modText->setText(state.mod);
        if (state.min.has_value()) {
            m_minText->setText(QString::number(*state.min));
        }
        if (state.max.has_value()) {
            m_maxText->setText(QString::number(*state.max));
        }
    }

    enum LayoutColumn { kMinField, kMaxField, kDeleteButton, kColumnCount };

    const ModNameList &m_modNames;
    std::function<void()> m_onChanged;
    std::function<void(Row &)> m_onDeleted;
    QLineEdit *m_modText = nullptr;
    QLineEdit *m_minText = nullptr;
    QLineEdit *m_maxText = nullptr;
    QPushButton *m_deleteButton = nullptr;
    SearchComboCompleter *m_completer = nullptr;
    QStringListModel *m_offered = nullptr;
};

ModsFilterForm::ModsFilterForm(QLayout *parent,
                               const ModNameList &modNames,
                               const FilterCallbacks &callbacks,
                               RefreshMode mode,
                               StateChangedCallback stateChanged)
    : m_modNames(modNames)
    , m_callbacks(callbacks)
    , m_mode(mode)
    , m_stateChanged(std::move(stateChanged))
    , m_rowsLayout(new QGridLayout)
    , m_rowsContainer(new QWidget)
    , m_addButton(new QPushButton("Add mod"))
{
    m_rowsContainer->setObjectName("modsRowsContainer");
    m_rowsContainer->setContentsMargins(0, 0, 0, 0);
    m_rowsContainer->setLayout(m_rowsLayout);
    parent->addWidget(m_rowsContainer);
    m_addButton->setObjectName("modsAddButton");
    parent->addWidget(m_addButton);
    m_rowsContainer->hide();

    m_addButtonConnection = QObject::connect(m_addButton,
                                             &QPushButton::clicked,
                                             m_addButton,
                                             [this] { addNewRow(); });
}

ModsFilterForm::~ModsFilterForm()
{
    QObject::disconnect(m_addButtonConnection);
    clearRows();
}

void ModsFilterForm::saveTo(FilterState &state) const
{
    auto *modsState = std::get_if<ModsState>(&state);
    Q_ASSERT(modsState);
    if (!modsState) {
        return;
    }

    *modsState = {};
    for (const auto &row : m_rows) {
        modsState->groups.front().rows.push_back(row->state());
    }
}

void ModsFilterForm::loadFrom(const FilterState &state)
{
    const auto *modsState = std::get_if<ModsState>(&state);
    Q_ASSERT(modsState);
    if (!modsState) {
        return;
    }

    clearRows();
    for (const auto &group : modsState->groups) {
        for (const auto &row : group.rows) {
            addRow(row);
        }
    }
    repackRows();
    updateRowContainerVisibility();
}

void ModsFilterForm::reset()
{
    clearRows();
}

void ModsFilterForm::addRow(const ModRow &state)
{
    auto row = std::make_unique<Row>(
        m_modNames,
        state,
        [this] { onRowsChanged(); },
        [this](Row &deletedRow) { deleteRow(deletedRow); });
    m_rows.push_back(std::move(row));
}

void ModsFilterForm::addNewRow()
{
    addRow({});
    repackRows();
    updateRowContainerVisibility();
    onRowsChanged();
}

void ModsFilterForm::deleteRow(Row &row)
{
    const auto found = std::find_if(m_rows.begin(), m_rows.end(), [&row](const auto &candidate) {
        return candidate.get() == &row;
    });
    if (found == m_rows.end()) {
        return;
    }

    (*found)->destroyWidgets(m_rowsLayout);
    m_rows.erase(found);
    repackRows();
    updateRowContainerVisibility();
    onRowsChanged();
}

void ModsFilterForm::clearRows()
{
    for (const auto &row : m_rows) {
        row->destroyWidgets(m_rowsLayout);
    }
    m_rows.clear();
    repackRows();
    updateRowContainerVisibility();
}

void ModsFilterForm::repackRows()
{
    delete m_rowsLayout;
    m_rowsLayout = new QGridLayout;
    m_rowsContainer->setLayout(m_rowsLayout);
    for (qsizetype index = 0; index < static_cast<qsizetype>(m_rows.size()); ++index) {
        m_rows.at(static_cast<size_t>(index))->addToLayout(m_rowsLayout, static_cast<int>(index * 2));
    }
}

void ModsFilterForm::onRowsChanged()
{
    if (m_stateChanged) {
        m_stateChanged();
    }
    const auto &onChanged = m_callbacks.forMode(m_mode);
    if (onChanged) {
        onChanged();
    }
}

void ModsFilterForm::updateRowContainerVisibility()
{
    m_rowsContainer->setVisible(!m_rows.empty());
}
