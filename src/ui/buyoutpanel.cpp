// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "ui/buyoutpanel.h"

#include <QComboBox>
#include <QHBoxLayout>
#include <QLineEdit>

#include <optional>
#include <variant>
#include <vector>

#include "buyout.h"
#include "currency.h"
#include "ui/fieldvalidity.h"
#include "ui/fittedcombobox.h"
#include "ui/mainwindowhelpers.h"
#include "ui/widgetutil.h"
#include "util/util.h"

namespace {

    // The currency list has an entry for it: a price can be set in it.
    bool isOffered(const Currency &currency)
    {
        const CurrencyInfo *info = currency.Info();
        return info && info->IsOffered();
    }

    // Makes `entry` the current one of `box`; with none (-1), the box reads
    // `unlisted` in its place.
    void showEntry(QComboBox &box, int entry, const QString &unlisted)
    {
        if ((box.currentIndex() == entry) && (box.placeholderText() == unlisted)) {
            return;
        }
        // First an entry, then the text: a QComboBox that loses its
        // placeholder text with no entry current makes its first one current.
        box.setCurrentIndex(qMax(entry, 0));
        box.setPlaceholderText(unlisted);
        box.setCurrentIndex(entry);
    }

} // namespace

BuyoutPanel::BuyoutPanel(QWidget *parent)
    : QWidget(parent)
    , m_type(new FittedComboBox(this))
    , m_currency(new FittedComboBox(this))
    , m_value(new QLineEdit(this))
{
    // The object names are the ones the controls had in mainwindow.ui.
    m_type->setObjectName("buyoutTypeComboBox");
    m_currency->setObjectName("buyoutCurrencyComboBox");
    m_value->setObjectName("buyoutValueLineEdit");

    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(m_type);
    layout->addWidget(m_currency);
    layout->addWidget(m_value);

    Util::PopulateBuyoutTypeComboBox(m_type);
    Util::PopulateBuyoutCurrencyComboBox(m_currency);
    // A retired currency (#590) has no entry, and the box reads its name
    // while a price stored in it is shown (render).
    QStringList retired;
    for (const CurrencyInfo &currency : CurrencyTable::Default().rows()) {
        if (currency.IsRetired()) {
            retired.append(currency.name);
        }
    }
    m_currency->setUnlistedTexts(retired);

    // What the user enters is held until a commit takes it. A choice of
    // type or currency commits at once, with whatever else is entered;
    // Enter commits too. When a commit cannot be made, what was entered
    // stays, and (unless it is only a choice made before typing a value)
    // the status line says why. Each of these signals is emitted for the
    // user only, never for what render() sets.
    connect(m_value, &QLineEdit::textEdited, this, [this](const QString &text) {
        m_entered.text = text;
        render();
    });
    connect(m_type, &QComboBox::activated, this, [this](int entry) {
        m_entered.type = static_cast<Buyout::BuyoutType>(m_type->itemData(entry).toInt());
        commit(Trigger::Choice);
        render();
    });
    connect(m_currency, &QComboBox::activated, this, [this](int entry) {
        m_entered.currency = Currency::FromTag(m_currency->itemData(entry).toString());
        m_last_currency = *m_entered.currency;
        commit(Trigger::Choice);
        render();
    });
    connect(m_value, &QLineEdit::returnPressed, this, [this] {
        if (!m_entered.empty()) {
            commit(Trigger::Enter);
            render();
        }
    });

    render();
}

void BuyoutPanel::setPriceLookup(PriceLookup lookup)
{
    m_lookup = std::move(lookup);
}

void BuyoutPanel::showTargets(const PriceTargets &targets)
{
    if (!(targets == m_targets)) {
        // The rows it was entered for are going: what is entered is
        // committed to them, and what cannot be is dropped (commit() said
        // why). The same rows again leave what is entered as it is.
        if (!m_entered.empty()) {
            commit(Trigger::Finish);
        }
        m_entered = Entered();
    }
    // The same rows may come in another order, and the first is the one
    // shown.
    m_targets = targets;
    readHeld();
    render();
}

void BuyoutPanel::finishEditing()
{
    if (!m_entered.empty()) {
        commit(Trigger::Finish);
        render();
    }
}

void BuyoutPanel::readHeld()
{
    // Read only now, after any commit: what the panel shows is a stored
    // price of its targets, never a price read before a commit. It is that
    // of the first target that can be priced in Acquisition: a row is left
    // out when the game set its price, and when it is an item that cannot
    // be listed for sale where it is (#418), which has no price at all.
    // With no row that can be priced the first target's is shown, and
    // nothing of it is edited (ruling 2 of #638).
    std::vector<EffectivePrice> rows;
    if (m_lookup) {
        for (const PriceTarget &target : m_targets.rows) {
            const EffectivePrice price = m_lookup(target);
            if (price.Editable()) {
                rows = {price};
                break;
            }
            if (rows.empty()) {
                rows = {price};
            }
        }
    }
    m_held = ReadHeldPrice(rows);

    // A row with no price keeps the currency the box last read by an entry,
    // for the next price. A currency the list does not offer has no entry,
    // and with nothing selected the box reads none.
    if (rows.empty()) {
        m_last_currency = Currency();
    } else if (const Currency *own = std::get_if<Currency>(&m_held.currency)) {
        m_last_currency = isOffered(*own) ? *own : Currency();
    }
}

std::optional<Buyout::BuyoutType> BuyoutPanel::shownType() const
{
    if (m_entered.type) {
        return m_entered.type;
    }
    // A type the list does not offer (the retired Current Offer, #568) has
    // no entry. The box then reads its name, and the price is shown but not
    // edited: choosing a type replaces it, with its amount and currency. So
    // the panel never commits a type that is not offered.
    const Buyout::BuyoutType *own = std::get_if<Buyout::BuyoutType>(&m_held.type);
    const Buyout::BuyoutType type = own ? *own : Buyout::BUYOUT_TYPE_INHERIT;
    return (m_type->findData(static_cast<int>(type)) >= 0) ? std::optional(type) : std::nullopt;
}

Currency BuyoutPanel::shownCurrency() const
{
    if (m_entered.currency) {
        return *m_entered.currency;
    }
    if (const Currency *own = std::get_if<Currency>(&m_held.currency)) {
        return *own;
    }
    return m_last_currency;
}

QString BuyoutPanel::shownText() const
{
    if (m_entered.text) {
        return *m_entered.text;
    }
    const QString *own = std::get_if<QString>(&m_held.amount);
    return own ? *own : QString();
}

void BuyoutPanel::render()
{
    const std::optional<Buyout::BuyoutType> type = shownType();
    m_type->setCurrentIndex(type ? m_type->findData(static_cast<int>(*type)) : -1);

    // A currency the list does not offer has no entry. For a retired one
    // (#590) the box then reads its name, and the price is shown with its
    // amount not edited: choosing a currency replaces it, with its type and
    // amount. So the panel never commits a currency that is not offered.
    // (The other kind, named only by notes, comes in a price the game set;
    // for it the box stays blank.)
    const Currency currency = shownCurrency();
    const CurrencyInfo *info = currency.Info();
    const int currency_entry = m_currency->findData(currency.AsTag());
    showEntry(*m_currency, currency_entry, (info && info->IsRetired()) ? info->name : QString());

    // Text the user is typing is left alone, with its cursor.
    const QString text = shownText();
    if (!m_entered.text || (m_value->text() != text)) {
        m_value->setText(text);
    }
    // Only typed text is marked when it is not a price: what the panel
    // shows of itself is a price, one the game wrote included, which can be
    // written in a way the user may not type ("22/10", #563).
    ShowFieldValidity(*m_value,
                      m_entered.text && !m_entered.text->isEmpty()
                          && !ParseBuyoutValue(*m_entered.text),
                      tr("Not a price: type a number greater than zero, such as 5 or 2.5."));

    // The currency and the amount are for a type that asks them. Beside a
    // currency the list does not offer (the box has no entry current), the
    // amount is shown and not edited: an edit would have to write that
    // currency again, to every row of the selection.
    const bool asks_an_amount = m_held.editable && type && AsksAnAmount(*type);
    m_type->setEnabled(m_held.editable);
    m_currency->setEnabled(asks_an_amount);
    m_value->setEnabled(asks_an_amount && (currency_entry >= 0));
}

bool BuyoutPanel::commit(Trigger trigger)
{
    const std::optional<Buyout::BuyoutType> type = shownType();
    if (!type) {
        return false; // a type that is not offered is shown: nothing to commit
    }
    const QString text = shownText();
    const std::optional<double> value = ParseBuyoutValue(text);
    const Currency shown = shownCurrency();
    const Currency currency = isOffered(shown) ? shown : Currency();

    // A type that asks no amount is all of its price (ruling 4 of #638): no
    // currency and no amount go with it, whatever the boxes read.
    PriceEdit edit{.type = *type};
    if (AsksAnAmount(*type)) {
        if (text.trimmed().isEmpty()) {
            // A priced type chosen before a value is typed is a first step,
            // not an error.
            if ((trigger == Trigger::Enter) || m_entered.text) {
                emit notice(tr("No price typed, so nothing was applied: type a number greater than "
                               "zero, such as 5 or 2.5."));
            }
            return false;
        }
        if (!value) {
            emit notice(tr("\"%1\" is not a price, and was not applied: type a number greater "
                           "than zero, such as 5 or 2.5.")
                            .arg(text));
            return false;
        }
        if (currency.IsNone()) {
            // A retired currency is shown by its name, and never committed.
            const CurrencyInfo *info = shown.Info();
            if (info && info->IsRetired()) {
                emit notice(tr("%1 can no longer be chosen, so the price was not applied: "
                               "choose another currency.")
                                .arg(info->name));
            } else {
                emit notice(tr("No currency chosen, so the price was not applied: choose a "
                               "currency."));
            }
            return false;
        }
        edit.currency = currency;
        edit.amount = value;
    }
    emit committed(m_targets, edit);
    m_entered = Entered();
    readHeld();
    render();
    return true;
}
