// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "ui/buyoutpanel.h"

#include <QFontMetricsF>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QMargins>
#include <QRect>
#include <QSize>
#include <QStyle>
#include <QStyleOptionFrame>

#include <cmath>
#include <optional>
#include <utility>
#include <variant>
#include <vector>

#include "buyout.h"
#include "currency.h"
#include "ui/fieldvalidity.h"
#include "ui/mainwindowhelpers.h"
#include "ui/menuchoicebutton.h"

namespace {

    // What a control reads where the selected rows differ (ruling 1 of #638).
    QString mixedText()
    {
        return BuyoutPanel::tr("(mixed)");
    }

    // The name of the retired type (#568), which the type menu has no entry
    // for.
    QString currentOfferText()
    {
        return BuyoutPanel::tr("Current Offer");
    }

    // The currency menu has an entry for it: a price can be set in it.
    bool isOffered(const Currency &currency)
    {
        const CurrencyInfo *info = currency.info();
        return info && info->isOffered();
    }

    // The entries of the type menu, in order: the name an entry reads, and
    // the type it is.
    std::vector<std::pair<QString, Buyout::BuyoutType>> buyoutTypeEntries()
    {
        // Select an entry by its type, never by its position. Current Offer is
        // retired (#568) and has no entry: it cannot be chosen. The price
        // editor shows a price stored with it by the type's name (BuyoutPanel).
        return {
            {"[Ignore]", Buyout::BUYOUT_TYPE_IGNORE},
            {"Buyout", Buyout::BUYOUT_TYPE_BUYOUT},
            {"Fixed price", Buyout::BUYOUT_TYPE_FIXED},
            {"No price", Buyout::BUYOUT_TYPE_NO_PRICE},
            {"[Inherit]", Buyout::BUYOUT_TYPE_INHERIT},
        };
    }

    // The value box. It asks, at the least, for the room "(mixed)" needs:
    // where the amounts differ the box reads it, and the window gives the
    // editor no more than the least it asks for when the list above it is
    // narrow. A QLineEdit asks for the room of one character there, and the
    // box read "(mix".
    class ValueBox : public QLineEdit
    {
    public:
        using QLineEdit::QLineEdit;

        QSize minimumSizeHint() const override
        {
            // The least width at which the box draws the text whole, worked
            // out as QLineEdit::paintEvent() works out the room: what the
            // style leaves of the box's width inside the frame
            // (SE_LineEditContents), less the text margins and the two
            // pixels QLineEdit keeps on either side of its text
            // (QLineEditPrivate::horizontalMargin). What the style keeps
            // of a width is asked of it, for a box wider than any frame.
            // Not the size the style gives for contents (CT_LineEdit), by
            // which QLineEdit::minimumSizeHint() goes: a style may keep
            // more than that size allows for. Qt's Windows 11 style keeps
            // four pixels on either side, and its size for contents adds
            // the width of the frame's line alone. The text's width is
            // rounded up: the box cuts a text short for a part of a pixel.
            QSize hint = QLineEdit::minimumSizeHint();
            QStyleOptionFrame option;
            initStyleOption(&option);
            option.rect = QRect(0, 0, 1000, hint.height());
            const int kept
                = option.rect.width()
                  - style()->subElementRect(QStyle::SE_LineEditContents, &option, this).width();
            const QMargins text = textMargins();
            const QMargins outer = contentsMargins();
            const int width = static_cast<int>(
                                  std::ceil(QFontMetricsF(font()).horizontalAdvance(mixedText())))
                              + (2 * 2) + text.left() + text.right() + kept + outer.left()
                              + outer.right();
            hint.setWidth(qMax(hint.width(), width));
            return hint;
        }
    };

} // namespace

std::vector<std::pair<QString, QString>> BuyoutPanel::currencyEntries()
{
    // The currencies a price can be set in, in table order; select an
    // entry by its tag, never by its position. A retired currency (#590)
    // has no entry: it cannot be chosen. The price editor shows a price
    // stored in one by the currency's name (BuyoutPanel). No currency has
    // no entry either: it is nothing to choose (#638), and the editor shows
    // it by a button that reads nothing.
    std::vector<std::pair<QString, QString>> entries;
    for (const CurrencyInfo &currency : CurrencyTable::defaultTable().rows()) {
        if (currency.isOffered()) {
            entries.emplace_back(currency.name, currency.tag);
        }
    }
    return entries;
}

BuyoutPanel::BuyoutPanel(QWidget *parent)
    : QWidget(parent)
    , m_type(new MenuChoiceButton(this))
    , m_currency(new MenuChoiceButton(this))
    , m_value(new ValueBox(this))
{
    m_type->setObjectName("buyoutTypeButton");
    m_currency->setObjectName("buyoutCurrencyButton");
    // The name the box had in mainwindow.ui.
    m_value->setObjectName("buyoutValueLineEdit");
    // A button's name, to a screen reader, is its text: the entry shown.
    // What it is a choice of is said beside it.
    m_type->setAccessibleDescription(tr("Buyout type"));
    m_currency->setAccessibleDescription(tr("Currency"));

    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(m_type);
    layout->addWidget(m_currency);
    layout->addWidget(m_value);

    for (const auto &[name, type] : buyoutTypeEntries()) {
        m_type->addEntry(name, static_cast<int>(type));
    }
    for (const auto &[name, tag] : currencyEntries()) {
        m_currency->addEntry(name, tag);
    }
    // What a button reads when it shows no entry (render): that the rows
    // differ, the retired type (#568), a retired currency (#590).
    m_type->setUnlistedTexts({mixedText(), currentOfferText()});
    QStringList unlisted{mixedText()};
    for (const CurrencyInfo &currency : CurrencyTable::defaultTable().rows()) {
        if (currency.isRetired()) {
            unlisted.append(currency.name);
        }
    }
    m_currency->setUnlistedTexts(unlisted);

    // What the user enters is held until it is sent. A choice of type or
    // currency sends at once, with whatever else is entered; Enter sends
    // too. Each of these signals is emitted for the user only, never for
    // what render() sets.
    connect(m_value, &QLineEdit::textEdited, this, [this](const QString &text) {
        m_entered.text = text;
        render();
    });
    connect(m_type, &MenuChoiceButton::chosen, this, [this](int entry) {
        m_entered.type = static_cast<Buyout::BuyoutType>(m_type->entryData(entry).toInt());
        commit(Trigger::Choice);
        render();
    });
    connect(m_currency, &MenuChoiceButton::chosen, this, [this](int entry) {
        m_entered.currency = Currency::fromTag(m_currency->entryData(entry).toString());
        commit(Trigger::Choice);
        render();
    });
    connect(m_value, &QLineEdit::returnPressed, this, [this] {
        commit(Trigger::Enter);
        render();
    });

    render();
}

void BuyoutPanel::setPriceLookup(PriceLookup lookup)
{
    m_lookup = std::move(lookup);
}

void BuyoutPanel::setPricePlanner(PricePlanner planner)
{
    m_planner = std::move(planner);
}

void BuyoutPanel::showTargets(const PriceTargets &targets)
{
    // The same rows again leave what is entered as it is. Other rows: the
    // rows it was entered for are going, so what is entered and not sent yet
    // is sent to them, and all of it is dropped, whether or not it could be
    // sent (commit() said why not).
    const bool others = !(targets == m_targets);
    if (others) {
        commit(Trigger::Finish);
    }
    // The same rows may be other objects: a refresh replaces an item by one
    // with its id, and a price is read from the item shown.
    m_targets = targets;
    // Before what was entered is dropped: the currency last used may be it.
    readHeld();
    if (others) {
        dropEntered();
    }
    render();
}

void BuyoutPanel::finishEditing()
{
    commit(Trigger::Finish);
    render();
}

std::vector<EffectivePrice> BuyoutPanel::targetPrices() const
{
    std::vector<EffectivePrice> rows;
    if (m_lookup) {
        rows.reserve(m_targets.rows.size());
        for (const PriceTarget &target : m_targets.rows) {
            rows.push_back(m_lookup(target));
        }
    }
    return rows;
}

Currency BuyoutPanel::currencyLastUsed() const
{
    if (m_entered.currency) {
        return *m_entered.currency;
    }
    if (const Currency *own = std::get_if<Currency>(&m_held.currency)) {
        // One the menu does not offer has no entry, and is not used again.
        return isOffered(*own) ? *own : Currency();
    }
    return m_last_currency;
}

void BuyoutPanel::dropEntered()
{
    m_entered = Entered();
    m_sent = Entered();
}

std::vector<EffectivePrice> BuyoutPanel::readHeld()
{
    // What the held price is about to stop saying is kept first: the
    // currency last used, which the rows read next may not have.
    m_last_currency = currencyLastUsed();

    // Read only now, after anything was sent: what the panel shows is what
    // its targets have, never a price read before an edit. The rows that
    // can be priced in Acquisition decide (ruling 2 of #638).
    std::vector<EffectivePrice> rows = targetPrices();
    m_held = readHeldPrice(rows);
    // With nothing selected the button reads no currency, and none is kept.
    if (rows.empty()) {
        m_last_currency = Currency();
    }
    return rows;
}

void BuyoutPanel::render()
{
    // Each control reads what was entered in it; else what the rows have:
    // the value they all have, nothing where no row has one, and that they
    // differ where they do, which is no row's value (ruling 1 of #638).

    // A type the menu does not offer (the retired Current Offer, #568) has
    // no entry. The button then reads its name, and the price is shown but not
    // edited: choosing a type replaces it, and the row keeps its amount and
    // currency. So the panel never sends a type that is not offered.
    int type_entry = -1;
    QString type_text;
    if (m_entered.type) {
        type_entry = m_type->findData(static_cast<int>(*m_entered.type));
    } else if (const Buyout::BuyoutType *own = std::get_if<Buyout::BuyoutType>(&m_held.type)) {
        type_entry = m_type->findData(static_cast<int>(*own));
        if (type_entry < 0) {
            type_text = currentOfferText();
        }
    } else if (std::holds_alternative<RowsDiffer>(m_held.type)) {
        type_text = mixedText();
    }
    m_type->showEntry(type_entry, type_text);

    // A currency the menu does not offer has no entry either. For a retired
    // one (#590) the button reads its name, and the price is shown with its
    // amount not edited: choosing a currency replaces it, and the row keeps
    // its type and amount. (The other kind, named only by notes, comes in a
    // price the game set; for it the button stays blank.) Rows with no price
    // show the currency last used (ruling 6 of #638). No currency has no
    // entry: the button reads nothing where none was used yet, and for a
    // price stored in a currency this build does not know.
    int currency_entry = -1;
    QString currency_text;
    const Currency *own_currency = m_entered.currency ? nullptr
                                                      : std::get_if<Currency>(&m_held.currency);
    if (m_entered.currency) {
        currency_entry = m_currency->findData(m_entered.currency->asTag());
    } else if (own_currency) {
        const CurrencyInfo *info = own_currency->info();
        currency_entry = m_currency->findData(own_currency->asTag());
        if (info && info->isRetired()) {
            currency_text = info->name;
        }
    } else if (std::holds_alternative<RowsDiffer>(m_held.currency)) {
        currency_text = mixedText();
    } else {
        currency_entry = m_currency->findData(currencyLastUsed().asTag());
    }
    m_currency->showEntry(currency_entry, currency_text);

    // Text the user is typing is left alone, with its cursor.
    QString text;
    QString value_placeholder;
    if (m_entered.text) {
        text = *m_entered.text;
    } else if (const PriceAmount *own = std::get_if<PriceAmount>(&m_held.amount)) {
        text = own->asText();
    } else if (std::holds_alternative<RowsDiffer>(m_held.amount)) {
        value_placeholder = mixedText();
    }
    if (!m_entered.text || (m_value->text() != text)) {
        m_value->setText(text);
    }
    m_value->setPlaceholderText(value_placeholder);
    // Only typed text is marked when it is not a price: what the panel
    // shows of itself is a price, one the game wrote included, which can be
    // written in a way the user may not type ("22/10", #563).
    showFieldValidity(*m_value,
                      m_entered.text && !m_entered.text->isEmpty()
                          && !parseBuyoutValue(*m_entered.text),
                      tr("Not a price: type a number greater than zero, such as 5 or 2.5."));

    // The type takes an edit when a row can be priced. The currency and the
    // amount are for a type that asks them: the one entered, or one a row
    // has. Beside a currency the menu does not offer, the amount is shown
    // and not edited: an edit of it would leave the row in that currency.
    // No currency is none to be left in: the amount takes an edit, which
    // is answered that a currency is to be chosen.
    const bool asks_an_amount = m_held.editable
                                && ((m_entered.type && asksAnAmount(*m_entered.type))
                                    || m_held.asks_an_amount);
    const bool not_offered = own_currency && !own_currency->isNone() && (currency_entry < 0);
    m_type->setEnabled(m_held.editable);
    m_currency->setEnabled(asks_an_amount);
    m_value->setEnabled(asks_an_amount && !not_offered);
}

void BuyoutPanel::commit(Trigger trigger)
{
    if (m_entered.empty()) {
        return;
    }
    // What stayed entered after it was sent, for a row that lacks a field,
    // goes again when the user enters more or presses Enter: that is what
    // can make the row take it. Being finished is neither, and what has
    // gone as it is does not go again for it.
    if ((trigger == Trigger::Finish) && (m_entered == m_sent)) {
        return;
    }

    // The edit is what was entered, and nothing the controls show of the rows.
    // A type that asks no amount is all of its price (ruling 4 of #638).
    PriceEdit edit{.type = m_entered.type};
    if (!edit.type || asksAnAmount(*edit.type)) {
        if (m_entered.text) {
            if (m_entered.text->trimmed().isEmpty()) {
                emit notice(tr("No price typed, so nothing was applied: type a number greater than "
                               "zero, such as 5 or 2.5."));
                return;
            }
            edit.amount = parseBuyoutValue(*m_entered.text);
            if (!edit.amount) {
                emit notice(tr("\"%1\" is not a price, and was not applied: type a number greater "
                               "than zero, such as 5 or 2.5.")
                                .arg(*m_entered.text));
                return;
            }
        }
        edit.currency = m_entered.currency;
    }

    // What the edit would do to the targets is the writer's to say, and it
    // says it here as it will when it writes: one plan, made for the
    // targets as they are now. The panel composes no row's price and sorts
    // no row itself, and the currency last used goes beside the edit, for
    // the plan to give to the rows that have none.
    const PricePlan plan = m_planner ? m_planner(m_targets, edit, m_last_currency) : PricePlan{};
    if (plan.nothingToSendYet()) {
        sayWhatIsMissing(plan, trigger);
        return;
    }

    emit committed(m_targets, edit, m_last_currency);
    // Before what was entered is dropped: the currency last used may be it.
    readHeld();
    // What was entered stays, to go again with what is entered next, while
    // the plan leaves a row that more of a price would have it take (the
    // window says how many). It has gone as it is.
    if (plan.leavesRowsToComplete()) {
        m_sent = m_entered;
    } else {
        dropEntered();
    }
}

void BuyoutPanel::sayWhatIsMissing(const PricePlan &plan, Trigger trigger)
{
    const Buyout &row = plan.lacking;
    switch (*plan.lack) {
    case PriceRefusal::NoType:
        emit notice(tr("No type chosen, so the price was not applied: choose Buyout or Fixed "
                       "price."));
        break;
    case PriceRefusal::NoAmount:
        if (row.isPriced() && row.isRatio()) {
            // The row shows an amount it does not keep: the game's ratio.
            emit notice(tr("\"%1\" is not a price, and was not applied: type a number greater "
                           "than zero, such as 5 or 2.5.")
                            .arg(row.amountAsText()));
        } else if (trigger == Trigger::Enter) {
            emit notice(tr("No price typed, so nothing was applied: type a number greater than "
                           "zero, such as 5 or 2.5."));
        }
        // Otherwise a type or currency was chosen before an amount is
        // typed: a first step, not an error.
        break;
    case PriceRefusal::NoCurrency: {
        // A retired currency is shown by its name, and never written again.
        const CurrencyInfo *info = row.isPriced() ? row.currency.info() : nullptr;
        if (info && info->isRetired()) {
            emit notice(tr("%1 can no longer be chosen, so the price was not applied: choose "
                           "another currency.")
                            .arg(info->name));
        } else {
            emit notice(tr("No currency chosen, so the price was not applied: choose a "
                           "currency."));
        }
        break;
    }
    case PriceRefusal::PricedInGame:
    case PriceRefusal::CannotBeListed:
        break; // no field is missing: the row takes no edit at all
    }
}
