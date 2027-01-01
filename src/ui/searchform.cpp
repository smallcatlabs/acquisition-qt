// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "ui/searchform.h"

#include <QAbstractItemModel>
#include <QCheckBox>
#include <QComboBox>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QSignalBlocker>
#include <QStringListModel>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <QWidget>

#include <algorithm>
#include <array>
#include <optional>
#include <set>
#include <utility>
#include <vector>

#include "filters/fieldnumber.h"
#include "search.h"
#include "ui/fieldvalidity.h"
#include "ui/fittedcombobox.h"
#include "ui/flowlayout.h"
#include "ui/modsfilterform.h"
#include "ui/searchcombobox.h"

constexpr std::array width_strings = {"max#", "Map Tier", "R##"};

int textWidth(TextWidthId id)
{
    static bool calculated = false;
    static std::vector<int> result;

    if (!calculated) {
        calculated = true;
        result.resize(width_strings.size());
        QLineEdit textbox;
        QFontMetrics fm(textbox.fontMetrics());
        for (size_t i = 0; i < width_strings.size(); ++i) {
            result[i] = fm.horizontalAdvance(width_strings[i]);
        }
    }
    return result[static_cast<int>(id)];
}

namespace {

    // Makes the cell that `cell` lays out `cellWidth` wide by giving its
    // label the room the boxes leave, and no less than a label of the top
    // row has. A caption too long for the label is cut short with an
    // ellipsis, as the trade site cuts it, and is then whole in the tool tip.
    void fitCaption(QLabel &label, const QString &caption, const QLayout &cell, int cellWidth)
    {
        label.setFixedWidth(0);
        const int width = std::max(cellWidth - cell.minimumSize().width(),
                                   textWidth(TextWidthId::WIDTH_LABEL));
        label.setFixedWidth(width);
        // A theme pads a label, which leaves the text less than the width.
        label.ensurePolished();
        label.setText(
            label.fontMetrics().elidedText(caption, Qt::ElideRight, label.contentsRect().width()));
        if (label.text() != caption) {
            label.setToolTip(caption);
        }
    }

    class TextFilterForm final : public FilterFormAdapter
    {
    public:
        TextFilterForm(QLayout *parent,
                       const QString &caption,
                       const FilterCallbacks &callbacks,
                       RefreshMode mode)
        {
            auto *group = new QWidget;
            auto *layout = new QHBoxLayout;
            layout->setContentsMargins(0, 0, 0, 0);
            auto *label = new QLabel(caption);
            label->setFixedWidth(textWidth(TextWidthId::WIDTH_LABEL));
            label->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
            m_textbox = new QLineEdit;
            layout->addWidget(label);
            layout->addWidget(m_textbox);
            group->setLayout(layout);
            parent->addWidget(group);

            QObject::connect(m_textbox,
                             &QLineEdit::textEdited,
                             callbacks.receiver,
                             callbacks.forMode(mode));
        }

        void saveTo(FilterState &state) const override
        {
            auto *textState = std::get_if<TextState>(&state);
            Q_ASSERT(textState);
            if (textState) {
                textState->query = m_textbox->text();
            }
        }

        void loadFrom(const FilterState &state) override
        {
            const auto *textState = std::get_if<TextState>(&state);
            Q_ASSERT(textState);
            if (textState) {
                m_textbox->setText(textState->query);
            }
        }

        void reset() override { m_textbox->setText(""); }

    private:
        QLineEdit *m_textbox = nullptr;
    };

    class ComboFilterForm final : public FilterFormAdapter
    {
    public:
        ComboFilterForm(QLayout *parent,
                        const QString &caption,
                        const ComboPayload &payload,
                        QStringListModel *model,
                        const FilterCallbacks &callbacks,
                        RefreshMode mode)
            : m_matchKind(payload.matchKind)
            , m_anySentinel(payload.anySentinel)
            , m_model(model)
        {
            auto *group = new QWidget;
            auto *layout = new QHBoxLayout;
            layout->setContentsMargins(0, 0, 0, 0);
            const QString labelText = m_matchKind == ComboMatchKind::CategoryContains ? "Type"
                                                                                      : caption;
            auto *label = new QLabel(labelText);
            label->setFixedWidth(textWidth(TextWidthId::WIDTH_LABEL));
            label->setAlignment(Qt::AlignRight | Qt::AlignVCenter);

            switch (m_matchKind) {
            case ComboMatchKind::CategoryContains:
                m_combobox = new SearchComboBox(model, "", group);
                break;
            case ComboMatchKind::Rarity:
            case ComboMatchKind::Legacy:
                m_combobox = new FormComboBox;
                m_combobox->setModel(model);
                m_combobox->setEditable(false);
                m_combobox->setInsertPolicy(QComboBox::NoInsert);
                break;
            }

            layout->addWidget(label);
            layout->addWidget(m_combobox);
            group->setLayout(layout);
            parent->addWidget(group);
            // Text typed into a list, or taken from the choices it offers for
            // it, is no change of the entry.
            if (m_combobox->isEditable()) {
                QObject::connect(m_combobox,
                                 &QComboBox::editTextChanged,
                                 callbacks.receiver,
                                 callbacks.forMode(mode));
            } else {
                QObject::connect(m_combobox,
                                 &QComboBox::currentIndexChanged,
                                 callbacks.receiver,
                                 callbacks.forMode(mode));
            }
        }

        void saveTo(FilterState &state) const override
        {
            auto *comboState = std::get_if<ComboState>(&state);
            Q_ASSERT(comboState);
            if (comboState) {
                QString value = m_combobox->currentText();
                if (m_matchKind == ComboMatchKind::CategoryContains) {
                    value = value.toLower();
                }
                comboState->value = value == m_anySentinel ? QString{} : value;
            }
        }

        void loadFrom(const FilterState &state) override
        {
            const auto *comboState = std::get_if<ComboState>(&state);
            Q_ASSERT(comboState);
            if (comboState) {
                show(comboState->value);
            }
        }

        // The entry, and not only the text shown: a list the user can type
        // in would keep its entry chosen under the new text, and choosing
        // that entry again would be no change.
        void reset() override
        {
            m_combobox->setCurrentIndex(
                std::max(0, m_combobox->findText(m_anySentinel, Qt::MatchFixedString)));
        }

        void setChoices(const QStringList &choices) override
        {
            if (m_model->stringList() == choices) {
                return;
            }
            // The choice stays what it was, so nothing is to be filtered
            // again: the list's own signals are held back while it changes.
            const QSignalBlocker blocker(m_combobox);
            const QString chosen = m_combobox->currentText();
            m_model->setStringList(choices);
            show(chosen);
        }

    private:
        // Shows the entry `value` names. Text that is no entry is shown as it
        // is in a list the user can type in, and is the first entry in
        // another (#777).
        void show(const QString &value)
        {
            const int index = m_combobox->findText(value, Qt::MatchFixedString);
            auto *typedIn = qobject_cast<SearchComboBox *>(m_combobox);
            if (typedIn && (index < 0) && !value.isEmpty()) {
                typedIn->showText(value);
            } else {
                m_combobox->setCurrentIndex(std::max(0, index));
            }
        }

        ComboMatchKind m_matchKind;
        QString m_anySentinel;
        QStringListModel *m_model = nullptr;
        QComboBox *m_combobox = nullptr;
    };

    class BoolFilterForm final : public FilterFormAdapter
    {
    public:
        BoolFilterForm(QLayout *parent,
                       const QString &caption,
                       int cellWidth,
                       const FilterCallbacks &callbacks,
                       RefreshMode mode)
        {
            auto *group = new QWidget;
            auto *layout = new QHBoxLayout;
            layout->setContentsMargins(0, 0, 0, 0);
            auto *label = new QLabel;
            label->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
            m_combobox = new FormComboBox;
            m_combobox->addItems({"Any", "Yes", "No"});
            layout->addWidget(label);
            layout->addWidget(m_combobox);
            group->setLayout(layout);
            parent->addWidget(group);
            // As wide as the two boxes of a number filter and the space
            // between them, so that the two line up. A style with no one
            // spacing for every widget says -1.
            m_combobox->setFixedWidth((2 * textWidth(TextWidthId::WIDTH_MIN_MAX))
                                      + std::max(0, layout->spacing()));
            fitCaption(*label, caption, *layout, cellWidth);

            // The user's pick, and not every change of the entry: this one
            // filters at once, and loading a search must not filter by a
            // form that is half loaded.
            QObject::connect(m_combobox,
                             &QComboBox::activated,
                             callbacks.receiver,
                             callbacks.forMode(mode));
        }

        void saveTo(FilterState &state) const override
        {
            auto *boolState = std::get_if<BoolState>(&state);
            Q_ASSERT(boolState);
            if (boolState) {
                const int index = m_combobox->currentIndex();
                boolState->choice = index == ANY ? std::nullopt : std::optional(index == YES);
            }
        }

        void loadFrom(const FilterState &state) override
        {
            const auto *boolState = std::get_if<BoolState>(&state);
            Q_ASSERT(boolState);
            if (boolState) {
                const auto &choice = boolState->choice;
                m_combobox->setCurrentIndex(!choice.has_value() ? ANY : (*choice ? YES : NO));
            }
        }

        void reset() override { m_combobox->setCurrentIndex(ANY); }

    private:
        // The places of the entries in the list.
        static constexpr int ANY = 0;
        static constexpr int YES = 1;
        static constexpr int NO = 2;

        QComboBox *m_combobox = nullptr;
    };

    // A list of a filter's own choices in a cell of a group: the Legacy
    // filter (#836).
    class ChoiceFilterForm final : public FilterFormAdapter
    {
    public:
        ChoiceFilterForm(QLayout *parent,
                         const QString &caption,
                         const ComboPayload &payload,
                         int cellWidth,
                         const FilterCallbacks &callbacks,
                         RefreshMode mode)
            : m_anySentinel(payload.anySentinel)
        {
            auto *group = new QWidget;
            auto *layout = new QHBoxLayout;
            layout->setContentsMargins(0, 0, 0, 0);
            auto *label = new QLabel;
            label->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
            m_combobox = new FormList;
            m_combobox->addItems(payload.choices);
            layout->addWidget(label);
            layout->addWidget(m_combobox);
            group->setLayout(layout);
            parent->addWidget(group);
            // As wide as its longest entry needs, no narrower than a flag's
            // list (BoolFilterForm), under which it stands, and no wider
            // than the cell has beside the least a label gets: a wider box
            // would widen the form when the group opens (#761). The open
            // list is as wide as its entries whatever the box is
            // (FittedComboBox), and a choice the closed box cuts short is
            // whole in its tool tip (#837).
            const int spacing = std::max(0, layout->spacing());
            const int narrowest = (2 * textWidth(TextWidthId::WIDTH_MIN_MAX)) + spacing;
            const int widest = cellWidth - textWidth(TextWidthId::WIDTH_LABEL) - spacing;
            m_combobox->setFixedWidth(
                std::max(narrowest, std::min(m_combobox->sizeHint().width(), widest)));
            fitCaption(*label, caption, *layout, cellWidth);
            QObject::connect(m_combobox,
                             &QComboBox::currentTextChanged,
                             m_combobox,
                             &QWidget::setToolTip);
            m_combobox->setToolTip(m_combobox->currentText());

            // The user's pick, as for a flag.
            QObject::connect(m_combobox,
                             &QComboBox::activated,
                             callbacks.receiver,
                             callbacks.forMode(mode));
        }

        void saveTo(FilterState &state) const override
        {
            auto *comboState = std::get_if<ComboState>(&state);
            Q_ASSERT(comboState);
            if (comboState) {
                const QString value = m_combobox->currentText();
                comboState->value = value == m_anySentinel ? QString{} : value;
            }
        }

        // A choice the list does not have, as a search stored by a later
        // version can hold, is shown as the first entry.
        void loadFrom(const FilterState &state) override
        {
            const auto *comboState = std::get_if<ComboState>(&state);
            Q_ASSERT(comboState);
            if (comboState) {
                m_combobox->setCurrentIndex(
                    std::max(0, m_combobox->findText(comboState->value, Qt::MatchFixedString)));
            }
        }

        void reset() override
        {
            m_combobox->setCurrentIndex(
                std::max(0, m_combobox->findText(m_anySentinel, Qt::MatchFixedString)));
        }

    private:
        // A fitted list that leaves the mouse wheel to the form, as
        // FormComboBox does.
        class FormList final : public FittedComboBox
        {
        public:
            using FittedComboBox::FittedComboBox;

        protected:
            void wheelEvent(QWheelEvent *event) override { event->ignore(); }
        };

        QString m_anySentinel;
        QComboBox *m_combobox = nullptr;
    };

    class MinMaxFilterForm final : public FilterFormAdapter
    {
    public:
        MinMaxFilterForm(QLayout *parent,
                         const QString &caption,
                         int cellWidth,
                         const FilterCallbacks &callbacks,
                         RefreshMode mode)
        {
            auto *group = new QWidget;
            auto *layout = new QHBoxLayout;
            layout->setContentsMargins(0, 0, 0, 0);
            auto *label = new QLabel;
            label->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
            m_textboxMin = new QLineEdit;
            m_textboxMax = new QLineEdit;
            layout->addWidget(label);
            layout->addWidget(m_textboxMin);
            layout->addWidget(m_textboxMax);
            group->setLayout(layout);
            parent->addWidget(group);
            m_textboxMin->setPlaceholderText("min");
            m_textboxMax->setPlaceholderText("max");
            markWhenNotANumber(*m_textboxMin);
            markWhenNotANumber(*m_textboxMax);
            m_textboxMin->setFixedWidth(textWidth(TextWidthId::WIDTH_MIN_MAX));
            m_textboxMax->setFixedWidth(textWidth(TextWidthId::WIDTH_MIN_MAX));
            fitCaption(*label, caption, *layout, cellWidth);

            QObject::connect(m_textboxMin,
                             &QLineEdit::textEdited,
                             callbacks.receiver,
                             callbacks.forMode(mode));
            QObject::connect(m_textboxMax,
                             &QLineEdit::textEdited,
                             callbacks.receiver,
                             callbacks.forMode(mode));
        }

        void saveTo(FilterState &state) const override
        {
            auto *minMaxState = std::get_if<MinMaxState>(&state);
            Q_ASSERT(minMaxState);
            if (minMaxState) {
                minMaxState->min = parse(m_textboxMin);
                minMaxState->max = parse(m_textboxMax);
            }
        }

        void loadFrom(const FilterState &state) override
        {
            const auto *minMaxState = std::get_if<MinMaxState>(&state);
            Q_ASSERT(minMaxState);
            if (minMaxState) {
                m_textboxMin->setText(fieldNumberText(minMaxState->min));
                m_textboxMax->setText(fieldNumberText(minMaxState->max));
            }
        }

        void reset() override
        {
            m_textboxMin->setText("");
            m_textboxMax->setText("");
        }

    private:
        // Text that is not a number is no bound (#270), never a bound of 0.
        static std::optional<double> parse(const QLineEdit *textbox)
        {
            return parseFieldNumber(textbox->text());
        }

        QLineEdit *m_textboxMin = nullptr;
        QLineEdit *m_textboxMax = nullptr;
    };

    // Two lines, since the column has no room for a label and six boxes on
    // one: a line like a number filter's, and the colours under it. Beside
    // four boxes the longer caption would not be whole.
    class SocketsFilterForm final : public FilterFormAdapter
    {
    public:
        SocketsFilterForm(QLayout *parent,
                          const QString &caption,
                          SocketsScope scope,
                          int cellWidth,
                          const FilterCallbacks &callbacks,
                          RefreshMode mode)
        {
            auto *group = new QWidget;
            auto *lines = new QVBoxLayout(group);
            lines->setContentsMargins(0, 0, 0, 0);
            auto *bounds = new QHBoxLayout;
            auto *colors = new QHBoxLayout;
            lines->addLayout(bounds);
            lines->addLayout(colors);
            auto *label = new QLabel;
            label->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
            bounds->addWidget(label);
            colors->addStretch();

            const auto addBox = [&](QHBoxLayout *line, const QString &placeholder) {
                auto *box = new QLineEdit;
                box->setPlaceholderText(placeholder);
                box->setFixedWidth(textWidth(TextWidthId::WIDTH_MIN_MAX));
                line->addWidget(box);
                QObject::connect(box,
                                 &QLineEdit::textEdited,
                                 callbacks.receiver,
                                 callbacks.forMode(mode));
                return box;
            };
            m_textboxMin = addBox(bounds, "min");
            m_textboxMax = addBox(bounds, "max");
            m_textboxR = addBox(colors, "R");
            m_textboxG = addBox(colors, "G");
            m_textboxB = addBox(colors, "B");
            m_textboxW = addBox(colors, "W");
            // A filled box no longer shows its letter.
            const QString where = scope == SocketsScope::LinkGroup ? " in one link group" : "";
            markWhenNotAWholeNumber(*m_textboxR, "Red sockets, at least" + where);
            markWhenNotAWholeNumber(*m_textboxG, "Green sockets, at least" + where);
            markWhenNotAWholeNumber(*m_textboxB, "Blue sockets, at least" + where);
            markWhenNotAWholeNumber(*m_textboxW, "White sockets, at least" + where);
            markWhenNotANumber(*m_textboxMin);
            markWhenNotANumber(*m_textboxMax);
            parent->addWidget(group);
            fitCaption(*label, caption, *bounds, cellWidth);
        }

        // Text that is not a number is no count and no bound (#270), never 0.
        void saveTo(FilterState &state) const override
        {
            auto *socketsState = std::get_if<SocketsState>(&state);
            Q_ASSERT(socketsState);
            if (socketsState) {
                socketsState->r = parseFieldInteger(m_textboxR->text());
                socketsState->g = parseFieldInteger(m_textboxG->text());
                socketsState->b = parseFieldInteger(m_textboxB->text());
                socketsState->w = parseFieldInteger(m_textboxW->text());
                socketsState->min = parseFieldNumber(m_textboxMin->text());
                socketsState->max = parseFieldNumber(m_textboxMax->text());
            }
        }

        void loadFrom(const FilterState &state) override
        {
            const auto *socketsState = std::get_if<SocketsState>(&state);
            Q_ASSERT(socketsState);
            if (socketsState) {
                show(*socketsState);
            }
        }

        void reset() override { show(SocketsState{}); }

    private:
        void show(const SocketsState &state)
        {
            m_textboxR->setText(fieldNumberText(state.r));
            m_textboxG->setText(fieldNumberText(state.g));
            m_textboxB->setText(fieldNumberText(state.b));
            m_textboxW->setText(fieldNumberText(state.w));
            m_textboxMin->setText(fieldNumberText(state.min));
            m_textboxMax->setText(fieldNumberText(state.max));
        }

        QLineEdit *m_textboxR = nullptr;
        QLineEdit *m_textboxG = nullptr;
        QLineEdit *m_textboxB = nullptr;
        QLineEdit *m_textboxW = nullptr;
        QLineEdit *m_textboxMin = nullptr;
        QLineEdit *m_textboxMax = nullptr;
    };

} // namespace

SearchForm::SearchForm(QVBoxLayout &layout,
                       const FilterCatalog &catalog,
                       const ModNameList &modNames,
                       const FilterCallbacks &callbacks)
    : m_layout(layout)
    , m_catalog(catalog)
{
    m_adapters.reserve(static_cast<size_t>(m_catalog.size()));
    const auto addText = [this](QLayout *parent,
                                const FilterSpec &spec,
                                const FilterCallbacks &formCallbacks) {
        m_adapters.emplace_back(
            std::make_unique<TextFilterForm>(parent, spec.caption, formCallbacks, spec.refreshMode));
    };
    const auto addCombo = [this](QLayout *parent,
                                 const FilterSpec &spec,
                                 const ComboPayload &payload,
                                 const FilterCallbacks &formCallbacks) {
        auto model = std::make_unique<QStringListModel>(payload.choices);
        auto *const modelPtr = model.get();
        m_models.push_back(std::move(model));
        m_adapters.emplace_back(std::make_unique<ComboFilterForm>(parent,
                                                                  spec.caption,
                                                                  payload,
                                                                  modelPtr,
                                                                  formCallbacks,
                                                                  spec.refreshMode));
    };
    const auto addMods = [this, &modNames](QLayout *parent,
                                           const FilterSpec &spec,
                                           qsizetype index,
                                           const FilterCallbacks &formCallbacks) {
        m_adapters.emplace_back(
            std::make_unique<ModsFilterForm>(parent,
                                             modNames,
                                             formCallbacks,
                                             spec.refreshMode,
                                             [this, index] { saveBoundState(index); }));
    };

    Q_ASSERT(m_catalog.size() >= 4);
    for (qsizetype index = 0; index < 4; ++index) {
        const auto &spec = m_catalog[index];
        Q_ASSERT(spec.group == FilterGroup::TopForm);
        if (std::holds_alternative<TextPayload>(spec.payload)) {
            addText(&m_layout, spec, callbacks);
        } else if (const auto *payload = std::get_if<ComboPayload>(&spec.payload)) {
            addCombo(&m_layout, spec, *payload, callbacks);
        } else {
            Q_ASSERT(false);
        }
    }

    // The form's column is as wide as the form asks at the least
    // (VerticalScrollArea), and until a group is opened only the top row
    // asks. A number filter or a flag below it is made that wide and no
    // wider, so that opening a group does not widen the column.
    int cellWidth = 0;
    for (int row = 0; row < m_layout.count(); ++row) {
        cellWidth = std::max(cellWidth, m_layout.itemAt(row)->minimumSize().width());
    }
    const auto addBoolean = [this, cellWidth](QLayout *parent,
                                              const FilterSpec &spec,
                                              const FilterCallbacks &formCallbacks) {
        m_adapters.emplace_back(std::make_unique<BoolFilterForm>(parent,
                                                                 spec.caption,
                                                                 cellWidth,
                                                                 formCallbacks,
                                                                 spec.refreshMode));
    };
    const auto addMinMax = [this, cellWidth](QLayout *parent,
                                             const FilterSpec &spec,
                                             const FilterCallbacks &formCallbacks) {
        m_adapters.emplace_back(std::make_unique<MinMaxFilterForm>(parent,
                                                                   spec.caption,
                                                                   cellWidth,
                                                                   formCallbacks,
                                                                   spec.refreshMode));
    };
    const auto addSockets = [this, cellWidth](QLayout *parent,
                                              const FilterSpec &spec,
                                              SocketsScope scope,
                                              const FilterCallbacks &formCallbacks) {
        m_adapters.emplace_back(std::make_unique<SocketsFilterForm>(parent,
                                                                    spec.caption,
                                                                    scope,
                                                                    cellWidth,
                                                                    formCallbacks,
                                                                    spec.refreshMode));
    };

    auto *weaponLayout = new FlowLayout;
    auto *armourLayout = new FlowLayout;
    auto *socketsLayout = new FlowLayout;
    auto *requirementsLayout = new FlowLayout;
    auto *mapLayout = new FlowLayout;
    auto *miscLayout = new FlowLayout;
    auto *modsLayout = new QVBoxLayout;

    addSearchGroup(FilterGroup::Weapon, weaponLayout, "Weapon Filters", callbacks.onChanged);
    addSearchGroup(FilterGroup::Armour, armourLayout, "Armour Filters", callbacks.onChanged);
    addSearchGroup(FilterGroup::Sockets, socketsLayout, "Socket Filters", callbacks.onChanged);
    addSearchGroup(FilterGroup::Requirements,
                   requirementsLayout,
                   "Requirements",
                   callbacks.onChanged);
    addSearchGroup(FilterGroup::Map, mapLayout, "Map Filters", callbacks.onChanged);
    addSearchGroup(FilterGroup::Misc, miscLayout, "Miscellaneous", callbacks.onChanged);
    addSearchGroup(FilterGroup::Mods, modsLayout, "Stat Filters", callbacks.onChanged);
    // The filters used most are in sight from the start. The user can close
    // them, as any group.
    m_groups.back().opened = true;

    for (qsizetype index = 4; index < m_catalog.size(); ++index) {
        const auto &spec = m_catalog[index];
        if (std::holds_alternative<BoolPayload>(spec.payload)) {
            Q_ASSERT(spec.group == FilterGroup::Misc);
            addBoolean(miscLayout, spec, callbacks);
            continue;
        }
        if (std::holds_alternative<MinMaxPayload>(spec.payload)) {
            switch (spec.group) {
            case FilterGroup::Weapon:
                addMinMax(weaponLayout, spec, callbacks);
                break;
            case FilterGroup::Armour:
                addMinMax(armourLayout, spec, callbacks);
                break;
            case FilterGroup::Requirements:
                addMinMax(requirementsLayout, spec, callbacks);
                break;
            case FilterGroup::Map:
                addMinMax(mapLayout, spec, callbacks);
                break;
            case FilterGroup::Misc:
                addMinMax(miscLayout, spec, callbacks);
                break;
            default:
                Q_ASSERT(false);
                break;
            }
            continue;
        }
        if (const auto *payload = std::get_if<SocketsPayload>(&spec.payload)) {
            Q_ASSERT(spec.group == FilterGroup::Sockets);
            addSockets(socketsLayout, spec, payload->scope, callbacks);
            continue;
        }
        if (const auto *payload = std::get_if<ComboPayload>(&spec.payload)) {
            Q_ASSERT(spec.group == FilterGroup::Misc);
            m_adapters.emplace_back(std::make_unique<ChoiceFilterForm>(miscLayout,
                                                                       spec.caption,
                                                                       *payload,
                                                                       cellWidth,
                                                                       callbacks,
                                                                       spec.refreshMode));
            continue;
        }
        if (std::holds_alternative<ModsPayload>(spec.payload)) {
            Q_ASSERT(spec.group == FilterGroup::Mods);
            addMods(modsLayout, spec, index, callbacks);
            continue;
        }
        Q_ASSERT(false);
    }

    Q_ASSERT(m_adapters.size() == static_cast<size_t>(m_catalog.size()));
    showGroups();
}

SearchForm::~SearchForm() = default;

void SearchForm::addSearchGroup(FilterGroup group,
                                QLayout *layout,
                                const QString &name,
                                const std::function<void()> &onSwitched)
{
    auto *heading = new QToolButton;
    heading->setText(name);
    heading->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    heading->setAutoRaise(true);
    QFont font = heading->font();
    font.setBold(true);
    heading->setFont(font);
    auto *body = new QWidget;
    layout->setContentsMargins(0, 0, 0, 0);
    body->setLayout(layout);
    auto *line = new QWidget;
    auto *lineLayout = new QHBoxLayout(line);
    lineLayout->setContentsMargins(0, 0, 0, 0);
    lineLayout->addWidget(heading);
    lineLayout->addStretch();
    QCheckBox *enabled = nullptr;
    if (group != FilterGroup::Mods) {
        enabled = new QCheckBox;
        enabled->setObjectName("searchGroupEnabled");
        enabled->setToolTip("Use the filters of this group");
        enabled->setChecked(true);
        lineLayout->addWidget(enabled);
        QObject::connect(enabled,
                         &QCheckBox::clicked,
                         enabled,
                         [this, index = m_groups.size(), onSwitched](bool on) {
                             if (!on) {
                                 m_groups[index].opened = false;
                             }
                             showGroups();
                             onSwitched();
                         });
    }
    m_layout.addWidget(line);
    m_layout.addWidget(body);
    // A click asks for the other of what is shown. A group that a value
    // holds open stays open, and closes when the value goes.
    QObject::connect(heading, &QToolButton::clicked, heading, [this, index = m_groups.size()] {
        Group &clicked = m_groups[index];
        clicked.opened = clicked.body->isHidden();
        showGroups();
    });
    m_groups.push_back({heading, enabled, body, group, false});
}

void SearchForm::showGroups()
{
    for (Group &group : m_groups) {
        const bool on = !group.enabled || group.enabled->isChecked();
        bool open = group.opened;
        for (qsizetype index = 0; on && !open && (index < m_catalog.size()); ++index) {
            const FilterSpec &spec = m_catalog[index];
            if (spec.group == group.filters) {
                // What the form shows, not what a search holds: a heading
                // can be clicked while an edit still waits to be applied,
                // and the value just typed must not be hidden.
                FilterState state = makeDefaultState(spec);
                m_adapters.at(static_cast<size_t>(index))->saveTo(state);
                open = isActive(state);
            }
        }
        group.body->setVisible(open);
        group.heading->setArrowType(open ? Qt::DownArrow : Qt::RightArrow);
        group.heading->setStyleSheet(on ? QString() : QStringLiteral("color: gray;"));
    }
}

void SearchForm::saveTo(Search &search)
{
    m_boundSearch = &search;
    // Adapters and states are only aligned if both were built from this catalog:
    // each adapter is created from its spec's payload, and Search asserts every
    // state against its spec. A different catalog would silently misapply state.
    Q_ASSERT(&search.catalog() == &m_catalog);
    Q_ASSERT(search.filterStateCount() == m_catalog.size());
    Q_ASSERT(m_adapters.size() == static_cast<size_t>(m_catalog.size()));
    for (qsizetype index = 0; index < m_catalog.size(); ++index) {
        const auto &adapter = m_adapters.at(static_cast<size_t>(index));
        Q_ASSERT(adapter);
        FilterState state = search.filterStateAt(index);
        adapter->saveTo(state);
        search.setFilterState(index, std::move(state));
    }
    std::set<FilterGroup> off;
    for (const Group &group : m_groups) {
        if (group.enabled && !group.enabled->isChecked()) {
            off.insert(group.filters);
        }
    }
    search.setGroupsOff(std::move(off));
}

void SearchForm::loadFrom(Search &search)
{
    m_boundSearch = &search;
    Q_ASSERT(&search.catalog() == &m_catalog);
    Q_ASSERT(search.filterStateCount() == m_catalog.size());
    Q_ASSERT(m_adapters.size() == static_cast<size_t>(m_catalog.size()));
    for (qsizetype index = 0; index < m_catalog.size(); ++index) {
        auto &adapter = m_adapters.at(static_cast<size_t>(index));
        Q_ASSERT(adapter);
        adapter->loadFrom(search.filterStateAt(index));
    }
    for (const Group &group : m_groups) {
        if (group.enabled) {
            group.enabled->setChecked(!search.groupsOff().contains(group.filters));
        }
    }
    showGroups();
}

void SearchForm::unbind(Search &search)
{
    if (m_boundSearch == &search) {
        m_boundSearch = nullptr;
    }
}

void SearchForm::reset()
{
    m_boundSearch = nullptr;
    for (const auto &adapter : m_adapters) {
        Q_ASSERT(adapter);
        adapter->reset();
    }
    for (const Group &group : m_groups) {
        if (group.enabled) {
            group.enabled->setChecked(true);
        }
    }
    showGroups();
}

void SearchForm::refreshChoices()
{
    for (qsizetype index = 0; index < m_catalog.size(); ++index) {
        if (const auto *payload = std::get_if<ComboPayload>(&m_catalog[index].payload)) {
            m_adapters[static_cast<size_t>(index)]->setChoices(payload->choices);
        }
    }
}

void SearchForm::modNamesChanged()
{
    for (const auto &adapter : m_adapters) {
        adapter->modNamesChanged();
    }
}

void SearchForm::saveBoundState(qsizetype index)
{
    if (!m_boundSearch) {
        return;
    }

    Q_ASSERT(m_boundSearch->filterStateCount() == m_catalog.size());
    const auto &adapter = m_adapters.at(static_cast<size_t>(index));
    Q_ASSERT(adapter);
    if (adapter) {
        FilterState state = m_boundSearch->filterStateAt(index);
        adapter->saveTo(state);
        m_boundSearch->setFilterState(index, std::move(state));
    }
}
