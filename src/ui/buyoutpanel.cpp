// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "ui/buyoutpanel.h"

#include <QComboBox>
#include <QDateTime>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QScopedValueRollback>

#include <optional>

#include "buyout.h"
#include "currency.h"
#include "ui/fieldvalidity.h"
#include "ui/fittedcombobox.h"
#include "ui/mainwindowhelpers.h"
#include "ui/widgetutil.h"
#include "util/spdlog_qt.h" // IWYU pragma: keep
#include "util/util.h"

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
    // while a price stored in it is shown (showCurrency).
    QStringList retired;
    for (const CurrencyInfo &currency : CurrencyTable::Default().rows()) {
        if (currency.IsRetired()) {
            retired.append(currency.name);
        }
    }
    m_currency->setUnlistedTexts(retired);

    // What the user enters is pending until a commit is emitted. A choice
    // of type or currency commits at once, with the value the box holds;
    // Enter commits too. When a commit cannot be made, what was entered
    // stays, pending, and (unless it is only a choice made before typing a
    // value) the status line says why.
    // Only typed text is marked when it is not a price: what the panel
    // shows itself is a price (redraw), one the game wrote included, which
    // can be written in a way the user may not type ("22/10", #563).
    connect(m_value, &QLineEdit::textEdited, this, [this] {
        m_pending = true;
        m_typed = true;
        showValueValidity();
    });
    const auto choose = [this] {
        if (!m_updating) {
            m_pending = true;
            commit(Trigger::Choice);
        }
    };
    connect(m_type, &QComboBox::activated, this, choose);
    connect(m_currency, &QComboBox::activated, this, choose);
    connect(m_value, &QLineEdit::returnPressed, this, [this] {
        if (!m_updating && m_pending) {
            commit(Trigger::Enter);
        }
    });

    m_type->setEnabled(false);
    setPricedControlsEnabled(false);
}

void BuyoutPanel::setPriceLookup(PriceLookup lookup)
{
    m_lookup = std::move(lookup);
}

void BuyoutPanel::showTargets(const PriceTargets &targets)
{
    if (targets == m_targets) {
        if (m_pending) {
            return; // the same rows again: what is being entered stays
        }
    } else if (m_pending && !commit(Trigger::Finish)) {
        // The rows it was entered for are going: what cannot be committed
        // is dropped (commit() said why).
        m_pending = false;
        m_typed = false;
    }
    m_targets = targets;
    showStoredPrice();
}

void BuyoutPanel::showStoredPrice()
{
    // Read only now, after any commit: what the panel shows is the stored
    // price of its first target, never a price read before a commit.
    if (m_targets.empty() || !m_lookup) {
        redraw(Buyout(), false);
        const QScopedValueRollback updating(m_updating, true);
        showCurrency(Currency());
        return;
    }
    // Not editable when the game set the price, nor for an item that cannot
    // be listed for sale where it is (#418), which has no price at all.
    const EffectivePrice shown = m_lookup(m_targets.rows.front());
    redraw(shown.buyout, shown.Editable());
}

void BuyoutPanel::finishEditing()
{
    if (m_pending) {
        commit(Trigger::Finish);
    }
}

void BuyoutPanel::redraw(const Buyout &buyout, bool editable)
{
    const QScopedValueRollback updating(m_updating, true);
    // A type the box does not offer (the retired Current Offer, #568) has
    // no entry. The box then reads its name, and the price is shown but not
    // edited: choosing a type replaces it, with the amount and currency
    // shown. So the panel never commits a type that is not offered.
    const int entry = m_type->findData(static_cast<int>(buyout.type));
    m_type->setCurrentIndex(entry);
    m_type->setEnabled(editable);
    if (buyout.IsPriced()) {
        showCurrency(buyout.currency);
        m_value->setText(buyout.AmountAsText());
    } else {
        // A row with no price keeps the currency box as it was, for the
        // next price, unless it read a currency it does not offer.
        if (m_currency->currentIndex() < 0) {
            showCurrency(Currency());
        }
        m_value->setText("");
    }
    ShowFieldValidity(*m_value, false, QString());
    setPricedControlsEnabled(editable && (entry >= 0) && buyout.IsPriced());
}

void BuyoutPanel::showCurrency(const Currency &currency)
{
    // A currency the box does not offer has no entry. For a retired one
    // (#590) the box then reads its name, and the price is shown with its
    // amount not edited: choosing a currency replaces it, with the type and
    // amount shown. So the panel never commits a currency that is not
    // offered. (The other kind, named only by notes, comes in a price the
    // game set, of which nothing is edited; for it the box stays blank, as
    // it was.)
    const CurrencyInfo *info = currency.Info();
    const int entry = m_currency->findData(currency.AsTag());
    // First an entry, then the text: a QComboBox that loses its placeholder
    // text with no entry current makes its first one current.
    m_currency->setCurrentIndex(qMax(entry, 0));
    m_currency->setPlaceholderText((info && info->IsRetired()) ? info->name : QString());
    m_currency->setCurrentIndex(entry);
}

bool BuyoutPanel::commit(Trigger trigger)
{
    if (m_type->currentIndex() < 0) {
        return false; // a type that is not offered is shown: nothing to commit
    }
    const QString text = m_value->text();
    const std::optional<double> value = ParseBuyoutValue(text);
    Buyout bo;
    bo.type = static_cast<Buyout::BuyoutType>(m_type->currentData().toInt());
    bo.currency = Currency::FromTag(m_currency->currentData().toString());
    bo.value = value.value_or(0.0);
    bo.last_update = QDateTime::currentDateTime();

    {
        const QScopedValueRollback updating(m_updating, true);
        setPricedControlsEnabled(bo.IsPriced());
    }

    if (bo.IsPriced()) {
        if (text.trimmed().isEmpty()) {
            // A priced type chosen before a value is typed is a first step,
            // not an error.
            if ((trigger == Trigger::Enter) || m_typed) {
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
        if (bo.currency == Currency::CURRENCY_NONE) {
            // With no entry current the box reads the name of a retired
            // currency (showCurrency), which is never committed.
            const QString retired = (m_currency->currentIndex() < 0) ? m_currency->placeholderText()
                                                                     : QString();
            if (retired.isEmpty()) {
                emit notice(tr("No currency chosen, so the price was not applied: choose a "
                               "currency."));
            } else {
                emit notice(tr("%1 can no longer be chosen, so the price was not applied: "
                               "choose another currency.")
                                .arg(retired));
            }
            return false;
        }
    }
    if (!bo.IsValid()) {
        spdlog::trace("BuyoutPanel: the buyout is invalid");
        return false;
    }
    emit committed(m_targets, bo);
    m_pending = false;
    m_typed = false;
    showStoredPrice();
    return true;
}

void BuyoutPanel::showValueValidity()
{
    const QString text = m_value->text();
    ShowFieldValidity(*m_value,
                      !text.isEmpty() && !ParseBuyoutValue(text),
                      tr("Not a price: type a number greater than zero, such as 5 or 2.5."));
}

void BuyoutPanel::setPricedControlsEnabled(bool enabled)
{
    m_currency->setEnabled(enabled);
    // Beside a currency the box does not offer (it has no entry current),
    // the amount is shown and not edited: an edit would have to write that
    // currency again, to every row of the selection.
    m_value->setEnabled(enabled && (m_currency->currentIndex() >= 0));
}
