// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QComboBox>
#include <QStringList>
#include <QWheelEvent>

#include <functional>
#include <memory>
#include <vector>

#include "filters/filterspec.h"
#include "filters/filterstate.h"

class ModNameList;
class QAbstractItemModel;
class QCheckBox;
class QLayout;
class QObject;
class QToolButton;
class QVBoxLayout;
class QWidget;
class Search;

enum class TextWidthId {
    WIDTH_MIN_MAX,
    WIDTH_LABEL,
    WIDTH_RGB,
};

// The width of the text a search-form field of this kind holds.
int textWidth(TextWidthId id);

struct FilterCallbacks
{
    QObject *receiver = nullptr;
    std::function<void()> onChanged;
    std::function<void()> onChangedDelayed;

    // Which path a widget signal takes is the spec's business: resolving it
    // here keeps the catalog the single source of truth for the debounce
    // mapping, instead of every adapter hardcoding a path that can drift from
    // the mode it claims.
    const std::function<void()> &forMode(RefreshMode mode) const
    {
        return (mode == RefreshMode::Immediate) ? onChanged : onChangedDelayed;
    }
};

// A list that leaves the mouse wheel to the form, which it scrolls: a plain
// one goes to its next entry, and the form filters by it.
class FormComboBox final : public QComboBox
{
public:
    using QComboBox::QComboBox;

protected:
    void wheelEvent(QWheelEvent *event) override { event->ignore(); }
};

class FilterFormAdapter
{
public:
    virtual ~FilterFormAdapter() = default;

    virtual void saveTo(FilterState &state) const = 0;
    virtual void loadFrom(const FilterState &state) = 0;
    virtual void reset() = 0;
    // Replaces the choices a list offers, keeping the one chosen. Only a
    // list has any.
    virtual void setChoices(const QStringList &) {}
    // The names the Mods filter offers are others now. Only that filter
    // shows whether it has a name of them.
    virtual void modNamesChanged() {}
};

// The top row, then the trade site's groups, each under a heading that is a
// button. A group is shown open when the user has opened it or when a filter
// in it is active in what the form shows, so that a filter in force is never
// hidden; otherwise it is closed (#761). The form starts with the Stat Filters
// opened (#765) and the others not.
//
// The box beside a heading switches the group's filters on and off (#784),
// which is the search's, as their values are. Switching a group off closes it,
// and what it holds does not open it while it is off: it is in force no more.
//
// That is decided when the form is built, when a search is loaded into it,
// at a reset and at a click on a heading or its box. An edit decides nothing:
// it can only be made in a group that is shown, so it could only close the
// group under the cursor. Between those moments an open group stays open.
class SearchForm
{
public:
    // The Mods filter's rows offer the names in `modNames`, which outlives
    // the form.
    SearchForm(QVBoxLayout &layout,
               const FilterCatalog &catalog,
               const ModNameList &modNames,
               const FilterCallbacks &callbacks);
    ~SearchForm();

    SearchForm(const SearchForm &) = delete;
    SearchForm &operator=(const SearchForm &) = delete;

    void saveTo(Search &search);
    void loadFrom(Search &search);
    void unbind(Search &search);
    // Empties every filter and switches every group on.
    void reset();
    // Asks the catalog again for the choices each list offers. The category
    // list comes from the game data, which can arrive after the form was
    // built (#386, FilterCatalog::setGameData).
    void refreshChoices();
    // To be called when the form's `modNames` has gained or lost names.
    void modNamesChanged();

private:
    struct Group
    {
        QToolButton *heading = nullptr;
        // Null for the Stat Filters, whose groups have a box each.
        QCheckBox *enabled = nullptr;
        QWidget *body = nullptr;
        // The catalogue's group whose filters are under the heading.
        FilterGroup filters;
        // The user opened it, or it starts opened. This is the form's: it is
        // not a search's, and it is not saved.
        bool opened = false;
    };

    // Adds the filters of `group`, which `layout` lays out, to the form under
    // the heading `name`. `onSwitched` is called when the user switches the
    // group on or off.
    void addSearchGroup(FilterGroup group,
                        QLayout *layout,
                        const QString &name,
                        const std::function<void()> &onSwitched);
    // Shows each group open or closed, as the rule above says, at the
    // moments it names.
    void showGroups();
    void saveBoundState(qsizetype index);

    QVBoxLayout &m_layout;
    const FilterCatalog &m_catalog;
    std::vector<Group> m_groups;
    std::vector<std::unique_ptr<QAbstractItemModel>> m_models;
    std::vector<std::unique_ptr<FilterFormAdapter>> m_adapters;
    // The search currently represented by the form. Dynamic rows save into it
    // before the delayed refresh runs, so an immediate tab switch cannot drop them.
    Search *m_boundSearch = nullptr;
};
