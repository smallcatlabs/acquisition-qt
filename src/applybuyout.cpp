// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "applybuyout.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QStringList>

#include <algorithm>
#include <expected>
#include <map>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <vector>

#include "buyout.h"
#include "buyoutmanager.h"
#include "fetchsourcekey.h"
#include "item.h"
#include "itemsmanager.h"
#include "locationinventory.h"
#include "util/spdlog_qt.h" // IWYU pragma: keep

namespace {

    // Where a row shows an item: the item's id in the fetch source it is in
    // (M2 D2), the unit one reply replaces. That is the grain at which an
    // id can be listed twice: once in each of two sources, of which a
    // refresh has read one since the item moved. A reply is one reading of
    // one tab, child or character, and the game lists an item once in it;
    // each item of a reply is taken once (AppendWireItems), and a source
    // holds one reply (SourceKeyedItems::ReplaceSource; the cache loads one
    // row a source). The display tab is too coarse: the children of a Map
    // or Unique tab share it (ItemLocation::id()).
    using Shown = std::pair<FetchSourceKey, QString>;
    Shown shownAt(const ItemLocation &location, const Item &item)
    {
        return {FetchSourceKey::ForLocation(location), item.id()};
    }

    // A target's identity: an item where it is shown (its source's type
    // and id, and its own id), or the type and id of a tab or character,
    // which has no item id. A tuple and no variant of the two keys: GCC 16
    // warns of an uninitialized read in a sort of variants, optimised.
    using TargetKey = std::tuple<bool, ItemLocationType, QString, QString>;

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
            if (row.isItem()) {
                const Shown shown = shownAt(row.location, *row.item);
                keys.emplace_back(true, shown.first.type, shown.first.fetch_id, shown.second);
            } else {
                const LocationInventory::Key tab = LocationInventory::KeyFor(row.location);
                keys.emplace_back(false, tab.first, tab.second, QString());
            }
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
        join(held.amount, first, priced ? std::optional(price.Amount()) : std::nullopt);
        held.asks_an_amount = held.asks_an_amount || (held.editable && AsksAnAmount(price.type));
        first = false;
    }
    return held;
}

ResolvedTargets ResolvePriceTargets(const PriceTargets &targets,
                                    const std::vector<std::shared_ptr<Item>> &items,
                                    const LocationInventory &locations)
{
    // One pass over the published items for the rows wanted: the item with
    // a row's id in the fetch source the row showed it in. Two rows of one
    // id, shown in two tabs or in two children of one tab, each find their
    // own, and a row whose item is only somewhere else finds none.
    std::map<Shown, const Item *> found;
    for (const PriceTarget &row : targets.rows) {
        if (row.isItem()) {
            found.emplace(shownAt(row.location, *row.item), nullptr);
        }
    }
    if (!found.empty()) {
        for (const auto &item : items) {
            const auto it = found.find(shownAt(item->location(), *item));
            if ((it != found.end()) && (it->second == nullptr)) {
                it->second = item.get();
            }
        }
    }

    ResolvedTargets resolved;
    const auto &known = locations.entries();
    for (const PriceTarget &row : targets.rows) {
        if (row.isItem()) {
            if (const Item *item = found.at(shownAt(row.location, *row.item))) {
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
    // The price a target takes, or why it takes none. Only the price in
    // force decides: an item's own price wins over its tab's name (T12,
    // #365), and a note wins over both (PriceSource).
    using Outcome = std::expected<Buyout, PriceRefusal>;
    // Counts `rows` targets that took no price, by the reason.
    const auto refused = [&result](PriceRefusal why, int rows, const char *kind, const QString &id) {
        switch (why) {
        case PriceRefusal::PricedInGame:
            spdlog::trace("ApplyBuyout: {} {} is priced in the game", kind, id);
            result.locked += rows;
            break;
        case PriceRefusal::CannotBeListed:
            spdlog::trace("ApplyBuyout: {} {} cannot be listed", kind, id);
            result.unlistable += rows;
            break;
        case PriceRefusal::NoType:
        case PriceRefusal::NoAmount:
        case PriceRefusal::NoCurrency:
            spdlog::trace("ApplyBuyout: {} {} lacks a field the edit does not supply", kind, id);
            result.skipped += rows;
            break;
        }
    };

    // Every price is composed before any is written, so that an item which
    // shows its tab's price keeps the fields the tab had before this edit,
    // whichever of the two is written first.
    std::vector<std::pair<const ItemLocation *, Buyout>> tab_prices;
    for (const ItemLocation &tab : targets.tabs) {
        if (const Outcome price = ComposePrice(buyouts.EffectiveTab(tab), edit)) {
            tab_prices.emplace_back(&tab, *price);
        } else {
            refused(price.error(), 1, "tab", tab.id());
        }
    }

    // An item has one stored price, by its id, and the rows of one id are
    // one item: until a refresh has read the tab it left it is in two
    // tabs, each copy showing its own tab's price. Each row is composed
    // from its own price in force. What they all come to is done once;
    // where they come to different things nothing is, so that no order of
    // rows chooses the price.
    struct ItemRows
    {
        const Item *item;
        // One for each row of the id, in the order of the rows.
        std::vector<Outcome> outcomes;
    };
    // What the rows of one item come to, together.
    enum class Copies {
        // One thing: a price, or a reason for none.
        Agree,
        // One copy cannot be priced in Acquisition, and not every copy for
        // that reason: the game prices it (a note written, or taken off,
        // since the item left the place that still lists it), or it is
        // where it cannot be listed (put on a guardian or the Wickerman,
        // or taken off, since). No edit gives them one price.
        OneCannotBePriced,
        // Different things otherwise: an edit of all three fields would
        // give them one price.
        Differ,
    };
    // Whether two rows of one item come to one thing: the same refusal, or
    // the same price in every field, with the amounts exactly equal
    // (PriceAmount, as a price editor compares the amounts it shows).
    // Buyout's own comparison calls amounts within a millionth of each
    // other equal, and the item would be given that of the row that came
    // first.
    const auto same = [](const Outcome &a, const Outcome &b) {
        if (!a || !b) {
            return !a && !b && (a.error() == b.error());
        }
        return (*a == *b) && (a->Amount() == b->Amount());
    };
    const auto anyRefused = [](const std::vector<Outcome> &outcomes, PriceRefusal why) {
        return std::ranges::any_of(outcomes,
                                   [why](const Outcome &o) { return !o && (o.error() == why); });
    };
    const auto together = [&same, &anyRefused](const std::vector<Outcome> &outcomes) {
        const Outcome &first = outcomes.front();
        if (std::ranges::all_of(outcomes, [&](const Outcome &o) { return same(first, o); })) {
            return Copies::Agree;
        }
        const bool one_cannot = anyRefused(outcomes, PriceRefusal::PricedInGame)
                                || anyRefused(outcomes, PriceRefusal::CannotBeListed);
        return one_cannot ? Copies::OneCannotBePriced : Copies::Differ;
    };
    std::vector<ItemRows> item_rows;
    std::unordered_map<QString, size_t> by_id;
    for (const Item *item : targets.items) {
        const auto [it, first] = by_id.try_emplace(item->id(), item_rows.size());
        if (first) {
            item_rows.push_back(ItemRows{.item = item, .outcomes = {}});
        }
        item_rows[it->second].outcomes.push_back(ComposePrice(buyouts.Effective(*item), edit));
    }

    const auto count = [&result](bool saved, int rows) {
        if (saved) {
            result.applied += rows;
        } else {
            result.not_saved += rows;
        }
    };
    // One command, one batch: the edits and the trailing propagation pass
    // reach the model as one update. The pass's own boundary nests inside
    // this one and emits nothing (M3 R3-3).
    const BuyoutBatch batch(buyouts);
    for (auto &[tab, price] : tab_prices) {
        price.last_update = now;
        count(buyouts.SetTab(*tab, price), 1);
    }
    for (ItemRows &item : item_rows) {
        const int rows = static_cast<int>(item.outcomes.size());
        switch (together(item.outcomes)) {
        case Copies::Agree:
            if (Outcome &outcome = item.outcomes.front()) {
                outcome->last_update = now;
                count(buyouts.Set(*item.item, *outcome), rows);
            } else {
                refused(outcome.error(), rows, "item", item.item->id());
            }
            break;
        case Copies::OneCannotBePriced:
            spdlog::trace("ApplyBuyout: of the {} copies of item {} one cannot be priced",
                          rows,
                          item.item->id());
            // Said by the reason; the game's price first where both are.
            if (anyRefused(item.outcomes, PriceRefusal::PricedInGame)) {
                result.unpriceable_copy.priced_in_game += rows;
            } else {
                result.unpriceable_copy.unlistable += rows;
            }
            break;
        case Copies::Differ:
            spdlog::trace("ApplyBuyout: the {} copies of item {} would take different prices",
                          rows,
                          item.item->id());
            result.conflicting += rows;
            break;
        }
    }
    items.PropagateTabBuyouts();
    if (result.skipped > 0) {
        spdlog::warn("A price edit left {} row(s) as they were: each needs a type, a currency or "
                     "an amount that was not entered and that the row does not have.",
                     result.skipped);
    }
    if (result.unpriceable_copy.priced_in_game > 0) {
        spdlog::warn("A price edit left {} row(s) as they were: they are copies of one item that "
                     "is listed in two places until a refresh has read both, and one copy is "
                     "priced in the game. Refreshing the tab or character the item left leaves "
                     "one.",
                     result.unpriceable_copy.priced_in_game);
    }
    if (result.unpriceable_copy.unlistable > 0) {
        spdlog::warn("A price edit left {} row(s) as they were: they are copies of one item that "
                     "is listed in two places until a refresh has read both, and one copy is on "
                     "a guardian or the Wickerman, where it cannot be listed for sale. "
                     "Refreshing the tab or character the item left leaves one.",
                     result.unpriceable_copy.unlistable);
    }
    if (result.conflicting > 0) {
        spdlog::warn("A price edit left {} row(s) as they were: they are copies of one item that "
                     "is in two tabs until a refresh has read both, and the edit would give them "
                     "different prices. An item has one price.",
                     result.conflicting);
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
        parts.append(tr("%1 row(s) the price was typed for are no longer there, and nothing was "
                        "saved for them: an item is no longer in that tab, or the tab is gone.")
                         .arg(result.missing));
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
    if (result.unpriceable_copy.priced_in_game > 0) {
        parts.append(tr("%1 row(s) are copies of one item listed in two places, and one copy is "
                        "priced in the game: they were not changed. Refresh the tab or "
                        "character the item left.")
                         .arg(result.unpriceable_copy.priced_in_game));
    }
    if (result.unpriceable_copy.unlistable > 0) {
        parts.append(tr("%1 row(s) are copies of one item listed in two places, and one copy is "
                        "on a guardian or the Wickerman, where it cannot be listed for sale: "
                        "they were not changed. Refresh the tab or character the item left.")
                         .arg(result.unpriceable_copy.unlistable));
    }
    if (result.conflicting > 0) {
        parts.append(tr("%1 row(s) are copies of one item in two tabs, which a refresh has not "
                        "read both of, and would take different prices: they were not changed. "
                        "Enter the type, the currency and the amount, or refresh first.")
                         .arg(result.conflicting));
    }
    if (parts.isEmpty()) {
        return QString();
    }
    if (result.applied > 0) {
        parts.prepend(tr("Price saved for %1 row(s).").arg(result.applied));
    }
    return parts.join(' ');
}
