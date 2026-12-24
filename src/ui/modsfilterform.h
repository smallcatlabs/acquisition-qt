// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <functional>
#include <memory>
#include <vector>

#include <QMetaObject>

#include "ui/searchform.h"

class ModNameList;
class QLayout;
class QPushButton;
class QVBoxLayout;

// The Stat Filters: groups of rows, each group with a type.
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
    void modNamesChanged() override;

private:
    class Row;
    class Group;

    // Shows `state` in place of what the form shows.
    void show(const ModsState &state);
    void addGroup(const StatGroup &state);
    void deleteGroup(Group &group);
    // Puts the Tab key's order right after a widget was added: Qt has it
    // last in the window.
    void orderTabs();
    void onEdited();

    const ModNameList &m_modNames;
    const FilterCallbacks m_callbacks;
    const RefreshMode m_mode;
    const StateChangedCallback m_stateChanged;
    QVBoxLayout *m_groupsLayout = nullptr;
    QPushButton *m_addButton = nullptr;
    QMetaObject::Connection m_addButtonConnection;
    std::vector<std::unique_ptr<Group>> m_groups;
};
