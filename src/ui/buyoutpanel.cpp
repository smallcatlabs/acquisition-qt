// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "ui/buyoutpanel.h"

#include <QHBoxLayout>
#include <QLineEdit>

#include <optional>
#include <variant>
#include <vector>

#include "buyout.h"
#include "currency.h"
#include "ui/fieldvalidity.h"
#include "ui/mainwindowhelpers.h"
#include "ui/menuchoicebutton.h"
#include "ui/widgetutil.h"
#include "util/util.h"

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
        const CurrencyInfo *info = currency.Info();
        return info && info->IsOffered();
    }

} // namespace

BuyoutPanel::BuyoutPanel(QWidget *parent)
    : QWidget(parent)
    , m_type(new MenuChoiceButton(this))
    , m_currency(new MenuChoiceButton(this))
    , m_value(new QLineEdit(this))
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

    for (const auto &[name, type] : Util::BuyoutTypeEntries()) {
        m_type->addEntry(name, static_cast<int>(type));
    }
    for (const auto &[name, tag] : Util::BuyoutCurrencyEntries()) {
        m_currency->addEntry(name, tag);
    }
    // What a button reads when it shows no entry (render): that the rows
    // differ, the retired type (#568), a retired currency (#590).
    m_type->setUnlistedTexts({mixedText(), currentOfferText()});
    QStringList unlisted{mixedText()};
    for (const CurrencyInfo &currency : CurrencyTable::Default().rows()) {
        if (currency.IsRetired()) {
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
        m_entered.currency = Currency::FromTag(m_currency->entryData(entry).toString());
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

void BuyoutPanel::setPriceWriter(PriceWriter writer)
{
    m_writer = std::move(writer);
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
    m_held = ReadHeldPrice(rows);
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
    // show the currency last used (ruling 6 of #638).
    int currency_entry = -1;
    QString currency_text;
    const Currency *own_currency = m_entered.currency ? nullptr
                                                      : std::get_if<Currency>(&m_held.currency);
    if (m_entered.currency) {
        currency_entry = m_currency->findData(m_entered.currency->AsTag());
    } else if (own_currency) {
        const CurrencyInfo *info = own_currency->Info();
        currency_entry = m_currency->findData(own_currency->AsTag());
        if (info && info->IsRetired()) {
            currency_text = info->name;
        }
    } else if (std::holds_alternative<RowsDiffer>(m_held.currency)) {
        currency_text = mixedText();
    } else {
        currency_entry = m_currency->findData(currencyLastUsed().AsTag());
    }
    m_currency->showEntry(currency_entry, currency_text);

    // Text the user is typing is left alone, with its cursor.
    QString text;
    QString value_placeholder;
    if (m_entered.text) {
        text = *m_entered.text;
    } else if (const PriceAmount *own = std::get_if<PriceAmount>(&m_held.amount)) {
        text = own->AsText();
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
    ShowFieldValidity(*m_value,
                      m_entered.text && !m_entered.text->isEmpty()
                          && !ParseBuyoutValue(*m_entered.text),
                      tr("Not a price: type a number greater than zero, such as 5 or 2.5."));

    // The type takes an edit when a row can be priced. The currency and the
    // amount are for a type that asks them: the one entered, or one a row
    // has. Beside a currency the menu does not offer, the amount is shown
    // and not edited: an edit of it would leave the row in that currency.
    const bool asks_an_amount = m_held.editable
                                && ((m_entered.type && AsksAnAmount(*m_entered.type))
                                    || m_held.asks_an_amount);
    m_type->setEnabled(m_held.editable);
    m_currency->setEnabled(asks_an_amount);
    m_value->setEnabled(asks_an_amount && !(own_currency && (currency_entry < 0)));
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
    const std::vector<EffectivePrice> rows = readHeld();

    // The edit is what was entered, and nothing the controls show of the rows.
    // A type that asks no amount is all of its price (ruling 4 of #638).
    PriceEdit edit{.type = m_entered.type};
    if (!edit.type || AsksAnAmount(*edit.type)) {
        if (m_entered.text) {
            if (m_entered.text->trimmed().isEmpty()) {
                emit notice(tr("No price typed, so nothing was applied: type a number greater than "
                               "zero, such as 5 or 2.5."));
                return;
            }
            edit.amount = ParseBuyoutValue(*m_entered.text);
            if (!edit.amount) {
                emit notice(tr("\"%1\" is not a price, and was not applied: type a number greater "
                               "than zero, such as 5 or 2.5.")
                                .arg(*m_entered.text));
                return;
            }
        }
        edit.currency = m_entered.currency;
        // Rows with no currency at all show the one last used, and a price
        // made for them is in it: it replaces no row's currency.
        if (!edit.currency && std::holds_alternative<std::monostate>(m_held.currency)
            && !currencyLastUsed().IsNone()) {
            edit.currency = currencyLastUsed();
        }
    }

    // Who takes it (the writer composes each row's price the same way), and
    // the first field missing over the rows that lack one.
    bool taken = false;
    std::optional<PriceRefusal> lack;
    for (const EffectivePrice &row : rows) {
        const std::expected<Buyout, PriceRefusal> price = ComposePrice(row, edit);
        if (price) {
            taken = true;
        } else if (LacksAField(price.error()) && (!lack || (price.error() < *lack))) {
            lack = price.error();
        }
    }
    if (!taken && lack) {
        // Nothing to write, and something to enter first.
        sayWhatIsMissing(*lack, trigger);
        return;
    }

    const ApplyBuyoutResult written = m_writer ? m_writer(m_targets, edit) : ApplyBuyoutResult{};
    emit committed(m_targets, edit);
    // Before what was entered is dropped: the currency last used may be it.
    readHeld();
    // While the writer left a row that more of a price would have it take
    // (the window says how many), what was entered stays, to go again with
    // what is entered next: a row that lacks a field the edit did not
    // supply (ruling 3 of #638), and the copies of one item that would
    // take different prices, which take one price once the type, the
    // currency and the amount are all entered. It has gone as it is. No
    // other refusal is one that more of a price changes (copies of which
    // one cannot be priced, among them), and for those nothing stays.
    if ((written.skipped > 0) || (written.conflicting > 0)) {
        m_sent = m_entered;
    } else {
        dropEntered();
    }
}

void BuyoutPanel::sayWhatIsMissing(PriceRefusal lack, Trigger trigger)
{
    switch (lack) {
    case PriceRefusal::NoType:
        emit notice(tr("No type chosen, so the price was not applied: choose Buyout or Fixed "
                       "price."));
        break;
    case PriceRefusal::NoAmount:
        if (const PriceAmount *shown = std::get_if<PriceAmount>(&m_held.amount)) {
            // An amount is shown that no row keeps: the game's ratio.
            emit notice(tr("\"%1\" is not a price, and was not applied: type a number greater "
                           "than zero, such as 5 or 2.5.")
                            .arg(shown->AsText()));
        } else if (trigger == Trigger::Enter) {
            emit notice(tr("No price typed, so nothing was applied: type a number greater than "
                           "zero, such as 5 or 2.5."));
        }
        // Otherwise a type or currency was chosen before an amount is
        // typed: a first step, not an error.
        break;
    case PriceRefusal::NoCurrency: {
        // A retired currency is shown by its name, and never written again.
        const Currency *own = m_entered.currency ? nullptr
                                                 : std::get_if<Currency>(&m_held.currency);
        const CurrencyInfo *info = own ? own->Info() : nullptr;
        if (info && info->IsRetired()) {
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
