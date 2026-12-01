// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <functional>
#include <memory>
#include <vector>

#include <QMetaObject>

#include "ui/searchform.h"

class ModNameList;
class QGridLayout;
class QLayout;
class QPushButton;
class QWidget;

class ModsFilterForm final : public FilterFormAdapter
{
public:
    using StateChangedCallback = std::function<void()>;

    // How many names a row's list shows at most: the best of those that
    // match what is typed.
    static constexpr qsizetype OFFERED_NAMES = 50;

    // A row offers the names in `modNames`, which outlives the form.
    ModsFilterForm(QLayout *parent,
                   const ModNameList &modNames,
                   const FilterCallbacks &callbacks,
                   RefreshMode mode,
                   StateChangedCallback stateChanged);
    ~ModsFilterForm() override;

    void saveTo(FilterState &state) const override;
    void loadFrom(const FilterState &state) override;
    void reset() override;

private:
    class Row;

    void addRow(const ModRow &state);
    void addNewRow();
    void deleteRow(Row &row);
    void clearRows();
    void repackRows();
    void onRowsChanged();
    void updateRowContainerVisibility();

    const ModNameList &m_modNames;
    const FilterCallbacks m_callbacks;
    const RefreshMode m_mode;
    const StateChangedCallback m_stateChanged;
    QGridLayout *m_rowsLayout = nullptr;
    QWidget *m_rowsContainer = nullptr;
    QPushButton *m_addButton = nullptr;
    QMetaObject::Connection m_addButtonConnection;
    std::vector<std::unique_ptr<Row>> m_rows;
};
