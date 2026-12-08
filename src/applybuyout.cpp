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

    // Why a row of a plan takes no price, for the log.
    const char *reasonFor(RowPlan plan)
    {
        switch (plan) {
        case RowPlan::Write:
            return "it takes one";
        case RowPlan::PricedInGame:
            return "it is priced in the game";
        case RowPlan::CannotBeListed:
            return "it cannot be listed where it is";
        case RowPlan::LacksAField:
            return "it lacks a field the edit does not supply";
        case RowPlan::CopiesDiffer:
            return "the copies of the item would take different prices";
        case RowPlan::CopyPricedInGame:
            return "one copy of the item is priced in the game";
        case RowPlan::CopyCannotBeListed:
            return "one copy of the item cannot be listed where it is";
        }
        return "";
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

int PricePlan::count(RowPlan plan) const
{
    return static_cast<int>(std::ranges::count(rows, plan, &Row::plan));
}

bool PricePlan::NothingToSendYet() const
{
    return (count(RowPlan::LacksAField) > 0) && (count(RowPlan::Write) == 0)
           && (count(RowPlan::CopiesDiffer) == 0) && (count(RowPlan::CopyPricedInGame) == 0)
           && (count(RowPlan::CopyCannotBeListed) == 0);
}

bool PricePlan::LeavesRowsToComplete() const
{
    return (count(RowPlan::LacksAField) > 0) || (count(RowPlan::CopiesDiffer) > 0);
}

PricePlan PlanPriceEdit(const std::vector<PriceRow> &rows, const PriceEdit &edit)
{
    // The price a row takes, or why it takes none. Only the price in force
    // decides: an item's own price wins over its tab's name (T12, #365),
    // and a note wins over both (PriceSource).
    using Outcome = std::expected<Buyout, PriceRefusal>;
    std::vector<Outcome> outcomes;
    outcomes.reserve(rows.size());
    for (const PriceRow &row : rows) {
        outcomes.push_back(ComposePrice(row.price, edit));
    }

    // An item has one stored price, by its id, and the rows of one id are
    // one item: until a refresh has read the place it left it is listed in
    // two, each copy showing the price in force where it is. They are
    // planned together, in the order of the rows; a tab or character is
    // planned alone.
    std::vector<std::vector<size_t>> together;
    std::unordered_map<QString, size_t> by_id;
    for (size_t i = 0; i < rows.size(); ++i) {
        if (!rows[i].item_id) {
            together.push_back({i});
            continue;
        }
        const auto [it, first] = by_id.try_emplace(*rows[i].item_id, together.size());
        if (first) {
            together.emplace_back();
        }
        together[it->second].push_back(i);
    }

    // What the rows of one item come to, which is what becomes of each of
    // them. For one row it is what becomes of that row. In this order:
    const auto planFor = [&outcomes](const std::vector<size_t> &group) {
        const auto every = [&](const auto &is) {
            return std::ranges::all_of(group, [&](size_t i) { return is(outcomes[i]); });
        };
        const auto some = [&](const auto &is) {
            return std::ranges::any_of(group, [&](size_t i) { return is(outcomes[i]); });
        };
        const auto refusedAs = [](PriceRefusal why) {
            return [why](const Outcome &o) { return !o && (o.error() == why); };
        };
        // No row can be priced in Acquisition, all for the one reason.
        if (every(refusedAs(PriceRefusal::PricedInGame))) {
            return RowPlan::PricedInGame;
        }
        if (every(refusedAs(PriceRefusal::CannotBeListed))) {
            return RowPlan::CannotBeListed;
        }
        // One copy cannot be, and not every copy for that reason: the game
        // prices it (a note written, or taken off, since the item left the
        // place that still lists it), or it is where it cannot be listed
        // (put on a guardian or the Wickerman, or taken off, since). No
        // edit gives the copies one price. The game's price is named first.
        if (some(refusedAs(PriceRefusal::PricedInGame))) {
            return RowPlan::CopyPricedInGame;
        }
        if (some(refusedAs(PriceRefusal::CannotBeListed))) {
            return RowPlan::CopyCannotBeListed;
        }
        // Every row lacks a field, the same one or not: more of a price
        // has them take it.
        if (every([](const Outcome &o) { return !o && LacksAField(o.error()); })) {
            return RowPlan::LacksAField;
        }
        // Every row takes a price, and the same in every field, with the
        // amounts exactly equal (PriceAmount, as a price editor compares
        // the amounts it shows). Buyout's own comparison calls amounts
        // within a millionth of each other equal, and the item would be
        // given that of the row that came first.
        const Outcome &first = outcomes[group.front()];
        if (every([&first](const Outcome &o) {
                return first && o && (*first == *o) && (first->Amount() == o->Amount());
            })) {
            return RowPlan::Write;
        }
        // Different prices, or a price beside a row that lacks a field: an
        // edit of all three fields gives them one.
        return RowPlan::CopiesDiffer;
    };

    PricePlan plan;
    plan.rows.resize(rows.size());
    for (const std::vector<size_t> &group : together) {
        const RowPlan what = planFor(group);
        for (const size_t i : group) {
            plan.rows[i].plan = what;
            if (what == RowPlan::Write) {
                plan.rows[i].price = *outcomes[i];
            } else if (what == RowPlan::LacksAField) {
                const PriceRefusal lack = outcomes[i].error();
                if (!plan.lack || (lack < *plan.lack)) {
                    plan.lack = lack;
                }
            }
        }
    }
    return plan;
}

PricePlan PlanBuyout(const BuyoutManager &buyouts,
                     const BuyoutTargets &targets,
                     const PriceEdit &edit)
{
    std::vector<PriceRow> rows;
    rows.reserve(targets.tabs.size() + targets.items.size());
    for (const ItemLocation &tab : targets.tabs) {
        rows.push_back(PriceRow{.price = buyouts.EffectiveTab(tab), .item_id = std::nullopt});
    }
    for (const Item *item : targets.items) {
        rows.push_back(PriceRow{.price = buyouts.Effective(*item), .item_id = item->id()});
    }
    return PlanPriceEdit(rows, edit);
}

ApplyBuyoutResult ApplyBuyout(BuyoutManager &buyouts,
                              ItemsManager &items,
                              const BuyoutTargets &targets,
                              const PriceEdit &edit)
{
    // The plan is whole before anything is written, so that an item which
    // shows its tab's price keeps the fields the tab had before this edit,
    // whichever of the two is written first.
    const PricePlan plan = PlanBuyout(buyouts, targets, edit);

    ApplyBuyoutResult result;
    result.locked = plan.count(RowPlan::PricedInGame);
    result.unlistable = plan.count(RowPlan::CannotBeListed);
    result.skipped = plan.count(RowPlan::LacksAField);
    result.unpriceable_copy.priced_in_game = plan.count(RowPlan::CopyPricedInGame);
    result.unpriceable_copy.unlistable = plan.count(RowPlan::CopyCannotBeListed);
    result.conflicting = plan.count(RowPlan::CopiesDiffer);

    const QDateTime now = QDateTime::currentDateTime();
    const auto dated = [&now](Buyout price) {
        price.last_update = now;
        return price;
    };
    const auto count = [&result](bool saved) {
        if (saved) {
            ++result.applied;
        } else {
            ++result.not_saved;
        }
    };
    const auto left = [](const char *kind, const QString &id, RowPlan why) {
        spdlog::trace("ApplyBuyout: {} {} takes no price: {}", kind, id, reasonFor(why));
    };
    // One command, one batch: the edits and the trailing propagation pass
    // reach the model as one update. The pass's own boundary nests inside
    // this one and emits nothing (M3 R3-3).
    const BuyoutBatch batch(buyouts);
    // The plan's rows are the tabs and then the items (PlanBuyout).
    size_t row = 0;
    for (const ItemLocation &tab : targets.tabs) {
        const PricePlan::Row &planned = plan.rows[row++];
        if (planned.plan == RowPlan::Write) {
            count(buyouts.SetTab(tab, dated(planned.price)));
        } else {
            left("tab", tab.id(), planned.plan);
        }
    }
    // The rows of one item take one price, which is written once and
    // counted for each of them.
    std::unordered_map<QString, bool> saved;
    for (const Item *item : targets.items) {
        const PricePlan::Row &planned = plan.rows[row++];
        if (planned.plan != RowPlan::Write) {
            left("item", item->id(), planned.plan);
            continue;
        }
        const auto [it, first] = saved.try_emplace(item->id(), false);
        if (first) {
            it->second = buyouts.Set(*item, dated(planned.price));
        }
        count(it->second);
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
