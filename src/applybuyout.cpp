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
    // id can be listed twice: once in each of two sources. The worker holds
    // an id in one (M2 D6 as amended, #653), and the published copy can
    // hold it in two until the next final snapshot, when the source the
    // item left was deleted in the game (M2 D6, "What is left"). A reply
    // is one reading of one tab, child or character, and the game lists an
    // item once in it; each item of a reply is taken once
    // (AppendWireItems), and a source holds one reply
    // (SourceKeyedItems::ReplaceSource; the cache loads one row a source).
    // The display tab is too coarse: the children of a Map or Unique tab
    // share it (ItemLocation::id()).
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
            return "it is priced, or marked \"Do not index\", in the game";
        case RowPlan::CannotBeListed:
            return "it cannot be listed where it is";
        case RowPlan::LacksAField:
            return "it lacks a field the edit does not supply";
        case RowPlan::Copy:
            return "another row of the item is selected with it";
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

std::expected<Buyout, PriceRefusal> ComposePrice(const EffectivePrice &row,
                                                 const PriceEdit &edit,
                                                 const Currency &last_used)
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
    if (!currency) {
        currency = own.IsPriced() ? own.currency : last_used;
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
           && (count(RowPlan::Copy) == 0) && (missing == 0);
}

bool PricePlan::LeavesRowsToComplete() const
{
    return count(RowPlan::LacksAField) > 0;
}

PricePlan PlanPriceEdit(const std::vector<PriceRow> &rows,
                        const PriceEdit &edit,
                        const Currency &last_used)
{
    // The currency last used is shown, and used, where no row that can be
    // priced has a currency: it is no row's, and the user chose none.
    const bool a_row_has_one = std::ranges::any_of(rows, [](const PriceRow &row) {
        return row.price.Editable() && row.price.buyout.IsPriced();
    });
    const Currency fallback = a_row_has_one ? Currency() : last_used;

    // An item has one stored price, by its id, and the rows of one id are
    // one item: until a refresh has read the place it left it is listed in
    // two. Which of them is the item as it is now is not known here, so
    // none of them is written, whatever the edit would give each.
    std::unordered_map<QString, int> rows_of;
    for (const PriceRow &row : rows) {
        if (row.item_id) {
            ++rows_of[*row.item_id];
        }
    }

    PricePlan plan;
    plan.rows.resize(rows.size());
    for (size_t i = 0; i < rows.size(); ++i) {
        PricePlan::Row &planned = plan.rows[i];
        if (rows[i].item_id && (rows_of.at(*rows[i].item_id) > 1)) {
            planned.plan = RowPlan::Copy;
            continue;
        }
        // Only the price in force decides: an item's own price wins over
        // its tab's name (T12, #365), and a note wins over both
        // (PriceSource).
        const std::expected<Buyout, PriceRefusal> price = ComposePrice(rows[i].price,
                                                                       edit,
                                                                       fallback);
        if (price) {
            planned.plan = RowPlan::Write;
            planned.price = *price;
        } else if (price.error() == PriceRefusal::PricedInGame) {
            planned.plan = RowPlan::PricedInGame;
        } else if (price.error() == PriceRefusal::CannotBeListed) {
            planned.plan = RowPlan::CannotBeListed;
        } else {
            planned.plan = RowPlan::LacksAField;
            if (!plan.lack || (price.error() < *plan.lack)) {
                plan.lack = price.error();
                plan.lacking = rows[i].price.buyout;
            }
        }
    }
    return plan;
}

PricePlan PlanBuyout(const BuyoutManager &buyouts,
                     const BuyoutTargets &targets,
                     const PriceEdit &edit,
                     const Currency &last_used)
{
    std::vector<PriceRow> rows;
    rows.reserve(targets.tabs.size() + targets.items.size());
    for (const ItemLocation &tab : targets.tabs) {
        rows.push_back(PriceRow{.price = buyouts.EffectiveTab(tab), .item_id = std::nullopt});
    }
    for (const Item *item : targets.items) {
        rows.push_back(PriceRow{.price = buyouts.Effective(*item), .item_id = item->id()});
    }
    return PlanPriceEdit(rows, edit, last_used);
}

ApplyBuyoutResult ApplyBuyout(BuyoutManager &buyouts,
                              ItemsManager &items,
                              const BuyoutTargets &targets,
                              const PriceEdit &edit,
                              const Currency &last_used)
{
    // The plan is whole before anything is written, so that an item which
    // shows its tab's price keeps the fields the tab had before this edit,
    // whichever of the two is written first.
    const PricePlan plan = PlanBuyout(buyouts, targets, edit, last_used);

    ApplyBuyoutResult result;
    result.locked = plan.count(RowPlan::PricedInGame);
    result.unlistable = plan.count(RowPlan::CannotBeListed);
    result.skipped = plan.count(RowPlan::LacksAField);
    result.copies = plan.count(RowPlan::Copy);

    const QDateTime now = QDateTime::currentDateTime();
    const auto write = [&](const PricePlan::Row &planned, const auto &save, const QString &id) {
        if (planned.plan != RowPlan::Write) {
            spdlog::trace("ApplyBuyout: {} takes no price: {}", id, reasonFor(planned.plan));
            return;
        }
        Buyout price = planned.price;
        price.last_update = now;
        if (save(price)) {
            ++result.applied;
        } else {
            ++result.not_saved;
        }
    };
    // One command, one batch: the edits and the trailing propagation pass
    // reach the model as one update. The pass's own boundary nests inside
    // this one and emits nothing (M3 R3-3).
    const BuyoutBatch batch(buyouts);
    // The plan's rows are the tabs and then the items (PlanBuyout). An item
    // that is written is the only row of its id.
    size_t row = 0;
    for (const ItemLocation &tab : targets.tabs) {
        write(
            plan.rows[row++],
            [&](const Buyout &price) { return buyouts.SetTab(tab, price); },
            tab.id());
    }
    for (const Item *item : targets.items) {
        write(
            plan.rows[row++],
            [&](const Buyout &price) { return buyouts.Set(*item, price); },
            item->id());
    }
    // The refresh locks follow the prices in force: nothing written, and
    // they are as they were.
    if (result.applied > 0) {
        items.PropagateTabBuyouts();
    }
    if (result.skipped > 0) {
        spdlog::warn("A price edit left {} row(s) as they were: each needs a type, a currency or "
                     "an amount that was not entered and that the row does not have.",
                     result.skipped);
    }
    if (result.copies > 0) {
        spdlog::warn("A price edit left {} row(s) as they were: they are copies of one item, "
                     "which is shown in two places until a refresh has read the tab or "
                     "character it left.",
                     result.copies);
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
        parts.append(tr("%1 row(s) are priced in the game, or marked \"Do not index\" there, "
                        "and were not changed; change that in the game.")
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
    if (result.copies > 0) {
        parts.append(tr("%1 row(s) are copies of one item shown in two places, and were not "
                        "changed. Refresh the tab or character the item left.")
                         .arg(result.copies));
    }
    if (parts.isEmpty()) {
        return QString();
    }
    if (result.applied > 0) {
        parts.prepend(tr("Price saved for %1 row(s).").arg(result.applied));
    }
    return parts.join(' ');
}
