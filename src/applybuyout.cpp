// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "applybuyout.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QStringList>

#include <algorithm>
#include <unordered_map>

#include "buyout.h"
#include "buyoutmanager.h"
#include "item.h"
#include "itemsmanager.h"
#include "locationinventory.h"
#include "util/spdlog_qt.h" // IWYU pragma: keep

namespace {

    // A target's identity: an item's id, or a location's type and id.
    using TargetKey = std::pair<bool, std::pair<ItemLocationType, QString>>;

    // One row's value of a field joins what the rows before it hold.
    template<typename T>
    void join(Held<T> &held, bool first, const std::optional<T> &value)
    {
        if (first) {
            if (value) {
                held = *value;
            }
            return;
        }
        const T *same = std::get_if<T>(&held);
        const bool agrees = value ? (same && (*same == *value))
                                  : std::holds_alternative<std::monostate>(held);
        if (!agrees) {
            held = RowsDiffer{};
        }
    }

    std::vector<TargetKey> sortedKeys(const PriceTargets &targets)
    {
        std::vector<TargetKey> keys;
        keys.reserve(targets.rows.size());
        for (const PriceTarget &row : targets.rows) {
            keys.push_back(row.isItem()
                               ? TargetKey{true, {ItemLocationType::STASH, row.item->id()}}
                               : TargetKey{false, LocationInventory::KeyFor(row.location)});
        }
        std::sort(keys.begin(), keys.end());
        return keys;
    }

} // namespace

PriceTarget PriceTarget::ForItem(std::shared_ptr<const Item> item)
{
    const ItemLocation location = item->location();
    return PriceTarget{.item = std::move(item), .location = location};
}

PriceTarget PriceTarget::ForLocation(const ItemLocation &location)
{
    return PriceTarget{.item = nullptr, .location = location};
}

bool PriceTargets::operator==(const PriceTargets &other) const
{
    return (rows.size() == other.rows.size()) && (sortedKeys(*this) == sortedKeys(other));
}

bool AsksAnAmount(Buyout::BuyoutType type)
{
    return (type == Buyout::BUYOUT_TYPE_BUYOUT) || (type == Buyout::BUYOUT_TYPE_FIXED);
}

bool LacksAField(PriceRefusal refusal)
{
    return (refusal == PriceRefusal::NoType) || (refusal == PriceRefusal::NoAmount)
           || (refusal == PriceRefusal::NoCurrency);
}

std::expected<Buyout, PriceRefusal> ComposePrice(const EffectivePrice &row, const PriceEdit &edit)
{
    if (row.CannotBeListed()) {
        return std::unexpected(PriceRefusal::CannotBeListed);
    }
    if (!row.Editable()) {
        return std::unexpected(PriceRefusal::PricedInGame);
    }
    const Buyout &own = row.buyout;

    // The type: the edit's, or the row's own if a price can still be given
    // it. The retired type is written by no route.
    std::optional<Buyout::BuyoutType> type = edit.type;
    if (!type && AsksAnAmount(own.type)) {
        type = own.type;
    }
    if (!type || (*type == Buyout::BUYOUT_TYPE_CURRENT_OFFER)) {
        return std::unexpected(PriceRefusal::NoType);
    }
    if (!AsksAnAmount(*type)) {
        return Buyout(0.0, *type, Currency(), QDateTime());
    }

    std::optional<double> amount = edit.amount;
    if (!amount && own.IsPriced() && !own.IsRatio()) {
        amount = own.value;
    }
    if (!amount || !(*amount > 0.0)) {
        return std::unexpected(PriceRefusal::NoAmount);
    }

    std::optional<Currency> currency = edit.currency;
    if (!currency && own.IsPriced()) {
        currency = own.currency;
    }
    const CurrencyInfo *info = currency ? currency->Info() : nullptr;
    if (!info || !info->IsOffered()) {
        return std::unexpected(PriceRefusal::NoCurrency);
    }

    return Buyout(*amount, *type, *currency, QDateTime());
}

HeldPrice ReadHeldPrice(const std::vector<EffectivePrice> &rows)
{
    HeldPrice held;
    held.editable = std::ranges::any_of(rows, &EffectivePrice::Editable);
    bool first = true;
    for (const EffectivePrice &row : rows) {
        if (held.editable && !row.Editable()) {
            continue;
        }
        const Buyout &price = row.buyout;
        const bool priced = price.IsPriced();
        join(held.type, first, std::optional(price.type));
        join(held.currency, first, priced ? std::optional(price.currency) : std::nullopt);
        join(held.amount, first, priced ? std::optional(price.AmountAsText()) : std::nullopt);
        held.asks_an_amount = held.asks_an_amount || (held.editable && AsksAnAmount(price.type));
        first = false;
    }
    return held;
}

ResolvedTargets ResolvePriceTargets(const PriceTargets &targets,
                                    const std::vector<std::shared_ptr<Item>> &items,
                                    const LocationInventory &locations)
{
    // One pass over the published items for the ids wanted: the copy at the
    // location each was shown in, and the first copy anywhere.
    struct Found
    {
        LocationInventory::Key shown;
        const Item *there{nullptr};
        const Item *anywhere{nullptr};
    };
    std::unordered_map<QString, Found> found;
    for (const PriceTarget &row : targets.rows) {
        if (row.isItem()) {
            found.emplace(row.item->id(),
                          Found{.shown = LocationInventory::KeyFor(row.location),
                                .there = nullptr,
                                .anywhere = nullptr});
        }
    }
    if (!found.empty()) {
        for (const auto &item : items) {
            const auto it = found.find(item->id());
            if (it == found.end()) {
                continue;
            }
            if (it->second.anywhere == nullptr) {
                it->second.anywhere = item.get();
            }
            if ((it->second.there == nullptr)
                && (LocationInventory::KeyFor(item->location()) == it->second.shown)) {
                it->second.there = item.get();
            }
        }
    }

    ResolvedTargets resolved;
    const auto &known = locations.entries();
    for (const PriceTarget &row : targets.rows) {
        if (row.isItem()) {
            // A named id: at() returns a reference, and GCC's
            // -Wdangling-reference flags one taken from a call whose
            // argument is a temporary (Item::id() returns by value).
            const QString id = row.item->id();
            const Found &f = found.at(id);
            if (const Item *item = f.there ? f.there : f.anywhere) {
                resolved.targets.items.push_back(item);
            } else {
                ++resolved.missing;
            }
        } else if (known.contains(LocationInventory::KeyFor(row.location))) {
            resolved.targets.tabs.push_back(row.location);
        } else {
            ++resolved.missing;
        }
    }
    return resolved;
}

ApplyBuyoutResult ApplyBuyout(BuyoutManager &buyouts,
                              ItemsManager &items,
                              const BuyoutTargets &targets,
                              const PriceEdit &edit)
{
    ApplyBuyoutResult result;
    const QDateTime now = QDateTime::currentDateTime();
    // The price a target takes, or nothing, with the reason counted. Only
    // the price in force decides: an item's own price wins over its tab's
    // name (T12, #365), and a note wins over both (PriceSource).
    const auto compose = [&](const EffectivePrice &in_force,
                             const char *kind,
                             const QString &id) -> std::optional<Buyout> {
        std::expected<Buyout, PriceRefusal> price = ComposePrice(in_force, edit);
        if (price) {
            price->last_update = now;
            return *price;
        }
        switch (price.error()) {
        case PriceRefusal::PricedInGame:
            spdlog::trace("ApplyBuyout: {} {} is priced in the game", kind, id);
            ++result.locked;
            break;
        case PriceRefusal::CannotBeListed:
            spdlog::trace("ApplyBuyout: {} {} cannot be listed", kind, id);
            ++result.unlistable;
            break;
        case PriceRefusal::NoType:
        case PriceRefusal::NoAmount:
        case PriceRefusal::NoCurrency:
            spdlog::trace("ApplyBuyout: {} {} lacks a field the edit does not supply", kind, id);
            ++result.skipped;
            break;
        }
        return std::nullopt;
    };

    // Every price is composed before any is written, so that an item which
    // shows its tab's price keeps the fields the tab had before this edit,
    // whichever of the two is written first.
    std::vector<std::pair<const ItemLocation *, Buyout>> tab_prices;
    std::vector<std::pair<const Item *, Buyout>> item_prices;
    for (const ItemLocation &tab : targets.tabs) {
        if (const auto price = compose(buyouts.EffectiveTab(tab), "tab", tab.id())) {
            tab_prices.emplace_back(&tab, *price);
        }
    }
    for (const Item *item : targets.items) {
        if (const auto price = compose(buyouts.Effective(*item), "item", item->id())) {
            item_prices.emplace_back(item, *price);
        }
    }

    const auto count = [&result](bool saved) {
        if (saved) {
            ++result.applied;
        } else {
            ++result.not_saved;
        }
    };
    // One command, one batch: the edits and the trailing propagation pass
    // reach the model as one update. The pass's own boundary nests inside
    // this one and emits nothing (M3 R3-3).
    const BuyoutBatch batch(buyouts);
    for (const auto &[tab, price] : tab_prices) {
        count(buyouts.SetTab(*tab, price));
    }
    for (const auto &[item, price] : item_prices) {
        count(buyouts.Set(*item, price));
    }
    items.PropagateTabBuyouts();
    if (result.skipped > 0) {
        spdlog::warn("A price edit left {} row(s) as they were: each needs a type, a currency or "
                     "an amount that was not entered and that the row does not have.",
                     result.skipped);
    }
    return result;
}

QString ApplyBuyoutNotice(const ApplyBuyoutResult &result, bool buyouts_loaded)
{
    const auto tr = [](const char *text) {
        return QCoreApplication::translate("ApplyBuyout", text);
    };
    QStringList parts;
    if (result.not_saved > 0) {
        // Only a rejection by the database is logged per edit (as an
        // error), so only then does the notice point at the log; a session
        // whose buyouts did not load refuses every edit and logs that once.
        parts.append((buyouts_loaded ? tr("Price not saved for %1 row(s). Check the log file "
                                          "for details.")
                                     : tr("Price not saved for %1 row(s): prices cannot be "
                                          "saved in this session."))
                         .arg(result.not_saved));
    }
    if (result.missing > 0) {
        parts.append(
            tr("%1 row(s) the price was typed for are no longer there.").arg(result.missing));
    }
    if (result.locked > 0) {
        parts.append(tr("%1 row(s) are priced in the game and were not changed; change their "
                        "price in the game.")
                         .arg(result.locked));
    }
    if (result.unlistable > 0) {
        parts.append(tr("%1 item(s) on a guardian or the Wickerman cannot be listed for sale "
                        "there and were not changed.")
                         .arg(result.unlistable));
    }
    if (result.skipped > 0) {
        parts.append(tr("%1 row(s) need a type, a currency or an amount that was not entered, "
                        "and were not changed.")
                         .arg(result.skipped));
    }
    if (parts.isEmpty()) {
        return QString();
    }
    if (result.applied > 0) {
        parts.prepend(tr("Price saved for %1 row(s).").arg(result.applied));
    }
    return parts.join(' ');
}
