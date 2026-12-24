// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "ui/modsfilterform.h"

#include <QAbstractItemView>
#include <QCheckBox>
#include <QComboBox>
#include <QFocusEvent>
#include <QFrame>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QPushButton>
#include <QStringListModel>
#include <QVBoxLayout>
#include <QWidget>

#include <optional>
#include <utility>

#include "filters/fieldnumber.h"
#include "modnamelist.h"
#include "ui/fieldvalidity.h"
#include "ui/searchcombobox.h"
#include "ui/widgetutil.h"
#include "util/util.h"

namespace {

    // Text that is not a number is no bound (#270), never a bound of 0.
    std::optional<double> parse(const QLineEdit *textbox)
    {
        return ParseFieldNumber(textbox->text());
    }

    // A box for a number, which holds `value`.
    QLineEdit *numberBox(const char *name,
                         const QString &placeholder,
                         const std::optional<double> &value)
    {
        auto *box = new QLineEdit;
        box->setObjectName(name);
        box->setPlaceholderText(placeholder);
        MarkWhenNotANumber(*box);
        // A theme's boxes ask for more than the column has for three of them.
        box->setMinimumWidth(Util::TextWidth(TextWidthId::WIDTH_RGB));
        box->setText(FieldNumberText(value));
        return box;
    }

    // Gives a number box its tool tip, unless its text is not a number: it
    // then has the one that says so (MarkWhenNotANumber).
    void showTip(QLineEdit *box, const QString &tip)
    {
        if (box->text().trimmed().isEmpty() || parse(box)) {
            box->setToolTip(tip);
        }
    }

    // A stat's name, which can be longer than the box: its start is shown
    // when it is not being edited. Its row gives it its tool tip.
    class NameBox final : public QLineEdit
    {
    public:
        void showName(const QString &name)
        {
            setText(name);
            setCursorPosition(0);
        }

    protected:
        void focusOutEvent(QFocusEvent *event) override
        {
            QLineEdit::focusOutEvent(event);
            // The list of names and another window are not the end of an edit.
            if ((event->reason() != Qt::PopupFocusReason)
                && (event->reason() != Qt::ActiveWindowFocusReason)) {
                setCursorPosition(0);
            }
        }
    };

    QPushButton *deleteButton(const char *name, const QString &toolTip)
    {
        auto *button = new QPushButton("X");
        button->setObjectName(name);
        button->setToolTip(toolTip);
        // Square: a push button's own width is most of a line of the column.
        button->setFixedWidth(button->sizeHint().height());
        return button;
    }

    // Takes `entry` out of `entries`, if it is there.
    template<typename Entry>
    void erase(std::vector<std::unique_ptr<Entry>> &entries, const Entry &entry)
    {
        std::erase_if(entries, [&entry](const auto &held) { return held.get() == &entry; });
    }

} // namespace

// A row's box offers, under it, the names that match what is typed
// (ModNameList::Matches). The row changes the search only when the user
// edits it; filling it from a saved search is no edit.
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
        , m_widget(new QWidget)
        , m_enabled(new QCheckBox)
        , m_modText(new NameBox)
        , m_weightText(numberBox("modsRowWeight", "wt", state.weight))
        , m_minText(numberBox("modsRowMin", "min", state.min))
        , m_maxText(numberBox("modsRowMax", "max", state.max))
        , m_completer(new SearchComboCompleter(m_modText))
        , m_offered(new QStringListModel(m_completer))
    {
        m_widget->setObjectName("modsRow");
        m_enabled->setObjectName("modsRowEnabled");
        m_enabled->setToolTip("Use this filter");
        m_modText->setObjectName("modsRowName");
        m_modText->setPlaceholderText("stat");
        QObject::connect(m_modText, &QLineEdit::textChanged, m_modText, [this] { checkName(); });
        m_modText->showName(state.mod);
        checkName(); // no name is no change of the text, and has a tool tip
        m_delete = deleteButton("modsRowDelete", "Remove this filter");

        auto *layout = new QVBoxLayout(m_widget.get());
        layout->setContentsMargins(0, 0, 0, 0);
        auto *nameLine = new QHBoxLayout;
        nameLine->addWidget(m_enabled);
        nameLine->addWidget(m_modText);
        layout->addLayout(nameLine);
        auto *numberLine = new QHBoxLayout;
        numberLine->setSpacing(4); // three boxes and a button in the column
        numberLine->addWidget(m_weightText);
        numberLine->addWidget(m_minText);
        numberLine->addWidget(m_maxText);
        numberLine->addWidget(m_delete);
        layout->addLayout(numberLine);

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
                             m_modText->showName(name);
                             m_onChanged();
                         });
        // A row that is off looks it, and only its check box and its remove
        // button work.
        QObject::connect(m_enabled, &QCheckBox::toggled, m_enabled, [this](bool on) {
            for (QLineEdit *box :
                 std::initializer_list<QLineEdit *>{m_modText, m_weightText, m_minText, m_maxText}) {
                box->setEnabled(on);
            }
        });
        m_enabled->setChecked(true); // so that off is a change, and is shown
        m_enabled->setChecked(state.enabled);
        QObject::connect(m_enabled, &QCheckBox::clicked, m_enabled, [this] { m_onChanged(); });
        const auto showWeightTip = [this] {
            showTip(m_weightText, "Weight: what a match adds is its value times this; 1 when empty");
        };
        QObject::connect(m_weightText, &QLineEdit::textChanged, m_weightText, showWeightTip);
        showWeightTip();
        for (QLineEdit *box : {m_weightText, m_minText, m_maxText}) {
            QObject::connect(box, &QLineEdit::textEdited, box, [this] { m_onChanged(); });
        }
        QObject::connect(m_delete, &QPushButton::clicked, m_delete, [this] { m_onDeleted(*this); });
    }

    QWidget *widget() const { return m_widget.get(); }

    std::vector<QWidget *> tabStops() const
    {
        return {m_enabled, m_modText, m_weightText, m_minText, m_maxText, m_delete};
    }

    void showWeight(bool shown) { m_weightText->setVisible(shown); }

    // Shows whether the text is a mod's name (#778): text that is not finds
    // nothing. Before the game data loads there are no names, and nothing is
    // marked. The tool tip of a name has it whole, as the box may not; that of
    // an empty box says what can be typed (ModNameList::Matches).
    void checkName()
    {
        const QString name = m_modText->text().trimmed();
        const bool invalid = !name.isEmpty() && (m_modNames.size() > 0)
                             && !m_modNames.contains(name);
        ShowFieldValidity(
            *m_modText,
            invalid,
            "Not a stat's name: type part of one, or ~ and words of it, and choose it from the "
            "list.");
        if (!invalid) {
            m_modText->setToolTip(
                name.isEmpty()
                    ? "Part of a stat's name, or ~ and words of it in any order: ~max life"
                    : m_modText->text());
        }
    }

    ModRow state() const
    {
        // Surrounding whitespace is not part of a mod name: text that is
        // only whitespace chooses no mod (#271).
        return {m_modText->text().trimmed(),
                parse(m_minText),
                parse(m_maxText),
                parse(m_weightText),
                m_enabled->isChecked()};
    }

private:
    const ModNameList &m_modNames;
    std::function<void()> m_onChanged;
    std::function<void(Row &)> m_onDeleted;
    std::unique_ptr<QWidget> m_widget; // holds the others
    QCheckBox *m_enabled = nullptr;
    NameBox *m_modText = nullptr;
    QLineEdit *m_weightText = nullptr;
    QLineEdit *m_minText = nullptr;
    QLineEdit *m_maxText = nullptr;
    QPushButton *m_delete = nullptr;
    SearchComboCompleter *m_completer = nullptr;
    QStringListModel *m_offered = nullptr;
};

// A frame around the group's type, its bounds, its rows and the button that
// adds one. A group that is off is only its first line, which holds the box to
// switch it on again (#784).
class ModsFilterForm::Group
{
public:
    Group(ModsFilterForm &form, const StatGroup &state)
        : m_form(form)
        , m_frame(new QFrame)
        , m_type(new FormComboBox)
        , m_enabled(new QCheckBox)
        , m_body(new QWidget)
        , m_minText(numberBox("modsGroupMin", "min", state.min))
        , m_maxText(numberBox("modsGroupMax", "max", state.max))
        , m_rowsLayout(new QVBoxLayout)
        , m_addButton(new QPushButton("+ Add Stat Filter"))
    {
        m_frame->setObjectName("modsGroup");
        m_frame->setFrameShape(QFrame::StyledPanel);
        m_type->setObjectName("modsGroupType");
        // In the order of StatGroupType.
        m_type->addItems({"And", "Not", "If", "Count", "Weighted Sum v2"});
        m_type->setCurrentIndex(static_cast<int>(state.type));
        // It gives way to the two beside it: with them, the longest name can
        // ask for more than the column has.
        m_type->setMinimumWidth(Util::TextWidth(TextWidthId::WIDTH_LABEL));
        m_enabled->setObjectName("modsGroupEnabled");
        m_enabled->setToolTip("Use the filters of this group");
        m_delete = deleteButton("modsGroupDelete", "Remove this group");
        m_addButton->setObjectName("modsAddButton");

        auto *layout = new QVBoxLayout(m_frame.get());
        layout->setContentsMargins(4, 4, 4, 4);
        auto *header = new QHBoxLayout;
        header->setSpacing(4); // as in the lines of numbers
        header->addWidget(m_type, 1);
        header->addWidget(m_enabled);
        header->addWidget(m_delete);
        layout->addLayout(header);
        layout->addWidget(m_body);
        auto *body = new QVBoxLayout(m_body);
        body->setContentsMargins(0, 0, 0, 0);
        auto *bounds = new QHBoxLayout;
        bounds->addWidget(m_minText);
        bounds->addWidget(m_maxText);
        body->addLayout(bounds);
        body->addLayout(m_rowsLayout);
        body->addWidget(m_addButton);
        for (const ModRow &row : state.rows) {
            addRow(row);
        }
        showFieldsOfType();

        QObject::connect(m_enabled, &QCheckBox::toggled, m_enabled, [this](bool on) {
            m_type->setEnabled(on);
            m_body->setVisible(on);
        });
        m_enabled->setChecked(true); // so that off is a change, and is shown
        m_enabled->setChecked(state.enabled);
        QObject::connect(m_enabled, &QCheckBox::clicked, m_enabled, [this] { m_form.onEdited(); });
        QObject::connect(m_type, &QComboBox::currentIndexChanged, m_type, [this] {
            showFieldsOfType();
            m_form.onEdited();
        });
        for (QLineEdit *box : {m_minText, m_maxText}) {
            QObject::connect(box, &QLineEdit::textChanged, box, [this] { showBoundTips(); });
            QObject::connect(box, &QLineEdit::textEdited, box, [this] { m_form.onEdited(); });
        }
        QObject::connect(m_delete, &QPushButton::clicked, m_delete, [this] {
            m_form.deleteGroup(*this);
        });
        QObject::connect(m_addButton, &QPushButton::clicked, m_addButton, [this] {
            addRow({});
            showFieldsOfType();
            m_form.orderTabs();
            m_form.onEdited();
        });
    }

    QWidget *widget() const { return m_frame.get(); }

    std::vector<QWidget *> tabStops() const
    {
        std::vector<QWidget *> stops{m_type, m_enabled, m_delete, m_minText, m_maxText};
        for (const auto &row : m_rows) {
            const auto ofRow = row->tabStops();
            stops.insert(stops.end(), ofRow.begin(), ofRow.end());
        }
        stops.push_back(m_addButton);
        return stops;
    }

    void checkNames()
    {
        for (const auto &row : m_rows) {
            row->checkName();
        }
    }

    StatGroup state() const
    {
        StatGroup state{type(), {}, parse(m_minText), parse(m_maxText), m_enabled->isChecked()};
        for (const auto &row : m_rows) {
            state.rows.push_back(row->state());
        }
        return state;
    }

private:
    StatGroupType type() const { return static_cast<StatGroupType>(m_type->currentIndex()); }

    void addRow(const ModRow &state)
    {
        m_rows.push_back(std::make_unique<Row>(
            m_form.m_modNames,
            state,
            [this] { m_form.onEdited(); },
            [this](Row &row) { deleteRow(row); }));
        m_rowsLayout->addWidget(m_rows.back()->widget());
    }

    void deleteRow(const Row &row)
    {
        erase(m_rows, row);
        m_form.onEdited();
    }

    // Only a Count and a Weighted Sum have bounds, and only a Weighted Sum
    // has weights. What a hidden box holds is kept.
    void showFieldsOfType()
    {
        const bool weighted = type() == StatGroupType::WeightedSum;
        const bool bounded = weighted || type() == StatGroupType::Count;
        m_minText->setVisible(bounded);
        m_maxText->setVisible(bounded);
        showBoundTips();
        for (const auto &row : m_rows) {
            row->showWeight(weighted);
        }
    }

    void showBoundTips()
    {
        const bool weighted = type() == StatGroupType::WeightedSum;
        showTip(m_minText,
                weighted ? "The weighted sum must be at least this"
                         : "At least this many of the group's stats must match");
        showTip(m_maxText,
                weighted ? "The weighted sum must be at most this"
                         : "At most this many of the group's stats must match");
    }

    ModsFilterForm &m_form;
    std::unique_ptr<QFrame> m_frame; // holds the others, and the rows
    QComboBox *m_type = nullptr;
    QCheckBox *m_enabled = nullptr;
    QWidget *m_body = nullptr; // all but the type and the two beside it
    QLineEdit *m_minText = nullptr;
    QLineEdit *m_maxText = nullptr;
    QPushButton *m_delete = nullptr;
    QVBoxLayout *m_rowsLayout = nullptr;
    QPushButton *m_addButton = nullptr;
    std::vector<std::unique_ptr<Row>> m_rows;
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
    , m_addButton(new QPushButton("+ Add Stat Group"))
{
    auto *groups = new QWidget;
    m_groupsLayout = new QVBoxLayout(groups);
    m_groupsLayout->setContentsMargins(0, 0, 0, 0);
    parent->addWidget(groups);
    m_addButton->setObjectName("modsAddGroupButton");
    parent->addWidget(m_addButton);
    show({});

    m_addButtonConnection = QObject::connect(m_addButton, &QPushButton::clicked, m_addButton, [this] {
        addGroup({});
        orderTabs();
        onEdited();
    });
}

ModsFilterForm::~ModsFilterForm()
{
    QObject::disconnect(m_addButtonConnection);
}

void ModsFilterForm::saveTo(FilterState &state) const
{
    auto *modsState = std::get_if<ModsState>(&state);
    Q_ASSERT(modsState);
    if (!modsState) {
        return;
    }

    modsState->groups.clear();
    for (const auto &group : m_groups) {
        modsState->groups.push_back(group->state());
    }
}

void ModsFilterForm::loadFrom(const FilterState &state)
{
    const auto *modsState = std::get_if<ModsState>(&state);
    Q_ASSERT(modsState);
    if (modsState) {
        show(*modsState);
    }
}

void ModsFilterForm::reset()
{
    show({});
}

void ModsFilterForm::modNamesChanged()
{
    for (const auto &group : m_groups) {
        group->checkNames();
    }
}

void ModsFilterForm::show(const ModsState &state)
{
    m_groups.clear();
    for (const StatGroup &group : state.groups) {
        addGroup(group);
    }
    orderTabs();
}

void ModsFilterForm::addGroup(const StatGroup &state)
{
    m_groups.push_back(std::make_unique<Group>(*this, state));
    m_groupsLayout->addWidget(m_groups.back()->widget());
}

void ModsFilterForm::orderTabs()
{
    // They go between the button below them and what is before it.
    const QWidget *groups = m_groupsLayout->parentWidget();
    QWidget *previous = m_addButton->previousInFocusChain();
    while (groups->isAncestorOf(previous) || (previous->focusPolicy() == Qt::NoFocus)) {
        previous = previous->previousInFocusChain();
    }
    for (const auto &group : m_groups) {
        for (QWidget *stop : group->tabStops()) {
            QWidget::setTabOrder(previous, stop);
            previous = stop;
        }
    }
}

void ModsFilterForm::deleteGroup(Group &group)
{
    erase(m_groups, group);
    onEdited();
}

void ModsFilterForm::onEdited()
{
    if (m_stateChanged) {
        m_stateChanged();
    }
    const auto &onChanged = m_callbacks.forMode(m_mode);
    if (onChanged) {
        onChanged();
    }
}
