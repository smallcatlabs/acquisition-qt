// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QString>

#include <expected>
#include <memory>
#include <optional>
#include <variant>
#include <vector>

#include "buyout.h"
#include "buyoutmanager.h"
#include "itemlocation.h"

class Item;
class ItemsManager;
class LocationInventory;

// One row a price editor shows a price for: an item where it is shown (the
// copy shown, and its location, which says what it was fetched from) or a
// tab or character (its location). An item's id alone is no target: until
// a refresh has read the tab an item left, the item is listed in that tab
// and in the one it went to, and its two rows are two targets. So are its
// rows in two children of one Map or Unique tab, which show under one tab.
struct PriceTarget
{
    std::shared_ptr<const Item> item;
    ItemLocation location;

    static PriceTarget ForItem(std::shared_ptr<const Item> item);
    static PriceTarget ForLocation(const ItemLocation &location);
    bool isItem() const { return item != nullptr; }
};

// The rows a price editor shows a price for, and the only rows a price
// typed there can be written to. They are compared by identity that
// survives a refresh: an item by its id and the fetch source it is in, the
// tab, child of a tab or character one reply replaces (M2 D2; a reply that
// replaces it there with the same id leaves it the same target), a tab or
// character by type and id.
// They are in no order: the editor shows what all of them have. Rows that
// cannot be priced (folders, the By-Item header) are left out by the caller.
struct PriceTargets
{
    std::vector<PriceTarget> rows;

    bool empty() const { return rows.empty(); }
    // The same rows, in any order.
    bool operator==(const PriceTargets &other) const;
};

// One edit made in a price editor: the fields the user entered, and no
// other. A field the edit lacks is not changed by it: each row keeps its own
// (ComposePrice). So one edit cannot write one row's type, currency or
// amount over another's (#638).
struct PriceEdit
{
    // Each with an initializer, so that an edit can name the fields it has.
    std::optional<Buyout::BuyoutType> type{};
    std::optional<Currency> currency{};
    std::optional<double> amount{};

    bool empty() const { return !type && !currency && !amount; }
    bool operator==(const PriceEdit &other) const = default;
};

// A type that asks a currency and an amount, and that a price can still be
// given: Buyout or Fixed price. The retired Current Offer (#568) asks them
// too, and is never written.
bool AsksAnAmount(Buyout::BuyoutType type);

// Why a row takes no price from an edit.
enum class PriceRefusal {
    // The row is not priced in Acquisition at all (EffectivePrice::Editable):
    // the game priced it, or it cannot be listed for sale where it is.
    PricedInGame,
    CannotBeListed,
    // The row can be priced, and the price lacks a field: the edit does not
    // supply it and the row has none of its own to keep. In the order they
    // are looked for.
    NoType,
    NoAmount,
    NoCurrency,
};
// The row can be priced, and the edit made no price for it.
bool LacksAField(PriceRefusal refusal);

// The price `edit` gives a row whose price in force is `row`, or why the
// row takes none. Each field is the edit's, or else the row's own, which is
// the field of its price in force: an item that shows its tab's price keeps
// that price's other fields, and so gets a price of its own.
//
// - No price, [Ignore] and [Inherit] are a type and nothing else: such a
//   price has no currency and no amount, whatever the row had.
// - Buyout and Fixed price need an amount and a currency. A row keeps its
//   own only from a price that has them (Buyout::IsPriced): an amount only
//   if it is not a ratio, and a currency only if it can still be chosen
//   (CurrencyInfo::IsOffered).
// - A row keeps its own type only if it is Buyout or Fixed price: an edit
//   of a currency or an amount alone gives no price to a row that has none,
//   and none to a row on the retired Current Offer.
//
// The price is built from the three fields and never copied from the row's:
// it is one set in Acquisition, for one item, whatever the row showed. It
// has no date; the writer gives it one (ApplyBuyout).
std::expected<Buyout, PriceRefusal> ComposePrice(const EffectivePrice &row, const PriceEdit &edit);

// What a price editor shows of one field over its rows: no row has it
// (std::monostate), every row has it and the same (the value), or the rows
// differ, a row that has none beside one that has included.
struct RowsDiffer
{
    bool operator==(const RowsDiffer &) const = default;
};
template<typename T>
using Held = std::variant<std::monostate, T, RowsDiffer>;

// The price a price editor shows over its rows, field by field.
struct HeldPrice
{
    Held<Buyout::BuyoutType> type;
    // These two exist only in a price that has them (Buyout::IsPriced).
    Held<Currency> currency;
    // The number, or the game's ratio: rows hold one amount when theirs are
    // exactly equal (PriceAmount), as the writer compares the prices of
    // copies. It is shown as it is written (PriceAmount::AsText), and two
    // amounts can be written alike.
    Held<PriceAmount> amount;
    // Some row can be priced in Acquisition. The fields are then those of
    // the rows that can be, and of no other.
    bool editable{false};
    // Some row that can be priced is on Buyout or Fixed price.
    bool asks_an_amount{false};

    bool operator==(const HeldPrice &) const = default;
};

// Reads what an editor shows over `rows`, each the price in force of one
// row. The rows that can be priced in Acquisition decide: a row the game
// priced, or one that cannot be listed, is left out. When no row can be
// priced, every row is read, and nothing of it is edited.
HeldPrice ReadHeldPrice(const std::vector<EffectivePrice> &rows);

// What one price edit applies to, resolved to the current objects.
struct BuyoutTargets
{
    std::vector<ItemLocation> tabs;
    std::vector<const Item *> items;
};

// Resolves targets against the current items and locations. An item
// resolves to the item with its id in the fetch source its row showed it
// in, and to nothing else: two rows of one id, in two tabs or in two
// children of one, each resolve to their own copy, and a row whose item is
// by now only in another tab resolves to none. What was entered for a row is about the price that row
// showed, which is its tab's where the item has none of its own; the item
// as it is elsewhere is another row. Targets no longer there are left out
// and counted in `missing`.
struct ResolvedTargets
{
    BuyoutTargets targets;
    int missing{0};
};
ResolvedTargets ResolvePriceTargets(const PriceTargets &targets,
                                    const std::vector<std::shared_ptr<Item>> &items,
                                    const LocationInventory &locations);

// One row an edit is planned for: its price in force and, for an item, its
// id. A tab or character has none. An item's price is stored by its id, so
// the rows of one id are one item (its copies, where a refresh has read
// only one of two places since it moved) and are planned together.
struct PriceRow
{
    EffectivePrice price;
    std::optional<QString> item_id;
};

// What an edit does to one row.
enum class RowPlan {
    // It takes the price composed for it (ComposePrice).
    Write,
    // It is left as it is. No edit changes it here: the game priced it, or
    // it cannot be listed for sale where it is.
    PricedInGame,
    CannotBeListed,
    // It can be priced, and lacks a type, a currency or an amount that the
    // edit does not supply. More of a price has it take it.
    LacksAField,
    // It is a copy of an item, and the copies would take different prices,
    // each from its own price in force. An item has one price; an edit of
    // all three fields gives them one.
    CopiesDiffer,
    // It is a copy of an item of which one copy, and not every copy, cannot
    // be priced in Acquisition: the game prices that copy, or else it is
    // where it cannot be listed. No edit gives the copies one price; a
    // refresh of the tab or character the item left leaves one copy.
    CopyPricedInGame,
    CopyCannotBeListed,
};

// What an edit does to a set of rows, worked out before anything is
// written and without writing anything. There is one of these, and both
// the writer and a price editor go by it: ApplyBuyout makes the plan and
// writes it, and the editor asks for the same plan to know whether to send
// what was entered and whether to keep it. Neither classifies a row itself.
struct PricePlan
{
    struct Row
    {
        RowPlan plan{RowPlan::Write};
        // The price it takes, for RowPlan::Write. It has no date; the
        // writer gives it one.
        Buyout price{};
    };
    // One for each row planned, in their order.
    std::vector<Row> rows{};
    // The first field lacking over the rows that lack one, in the order
    // ComposePrice looks for them.
    std::optional<PriceRefusal> lack{};
    // Targets that were no longer there to be planned (ResolvePriceTargets).
    // PlanPriceEdit never sets it.
    int missing{0};

    int count(RowPlan plan) const;
    // The edit is a first step: a row lacks a field, and nothing else would
    // happen. No row would be written, and no copies of an item would be
    // refused as copies, which is to be said (ApplyBuyoutNotice). More is
    // to be entered before there is something to send.
    bool NothingToSendYet() const;
    // Sent, the edit leaves a row that more of a price would have it take:
    // one that lacks a field (ruling 3 of #638), or copies that would take
    // different prices, which take one once the type, the currency and the
    // amount are all entered. What was entered is kept for it, to go again
    // with what is entered next. No other row left is one that more of a
    // price changes.
    bool LeavesRowsToComplete() const;
};

// Plans `edit` for `rows`. Each row's price is composed from the edit and
// the row's own (ComposePrice). The rows of one item come to one thing
// together, whatever their order: where they all take one price it is that
// price, and where they do not none of them is written.
PricePlan PlanPriceEdit(const std::vector<PriceRow> &rows, const PriceEdit &edit);

struct ApplyBuyoutResult
{
    // Targets that took the edit: the price composed for each is stored.
    int applied{0};
    // Targets priced in the game, which are changed only there: a tab whose
    // name holds a price, and an item whose note holds one. They are left
    // alone. An item that only shows its tab's name price is given its own
    // (#459).
    int locked{0};
    // Items that cannot be listed for sale where they are (on a guardian or
    // the Wickerman): they have no price. Left alone.
    int unlistable{0};
    // Targets that can be priced and lack a type, a currency or an amount
    // that the edit does not supply (ComposePrice). Left alone.
    int skipped{0};
    // Item rows that are copies of one item (until a refresh has read the
    // place an item left, its id is listed in two), of which one cannot be
    // priced in Acquisition and not every one for that reason. Left alone,
    // all of them. They are not `locked` or `unlistable`: one of the rows
    // can be priced, and what helps is a refresh of the tab or character
    // the item left, which leaves one copy. They are not `conflicting`: no
    // edit gives them one price. Counted by why the one copy cannot be.
    struct UnpriceableCopy
    {
        // The game prices it: its note has a price.
        int priced_in_game{0};
        // It is on a guardian or the Wickerman, and the game prices no copy.
        int unlistable{0};
    };
    UnpriceableCopy unpriceable_copy{};
    // Item rows that are copies of one item and that the edit would give
    // different prices, each from its own price in force. An item has one
    // price: left alone, all of them. An edit of all three fields gives
    // them one.
    int conflicting{0};
    // Targets the manager did not save (see BuyoutManager::Set): the
    // buyouts did not load, or the database refused the write.
    int not_saved{0};
    // Targets no longer there when the price was committed: an item that
    // is no longer in the tab its row showed it in, or a tab that is gone
    // (see ResolvePriceTargets). ApplyBuyout never sets it.
    int missing{0};
};

// The plan of `edit` for the targets as the manager prices them now: the
// tabs' rows, then the items', each with its price in force.
PricePlan PlanBuyout(const BuyoutManager &buyouts,
                     const BuyoutTargets &targets,
                     const PriceEdit &edit);

// Applies one price edit to its targets as one user command: one buyout
// batch (M3 R2-5) that also encloses the recomputed refresh locks
// (ItemsManager::PropagateTabBuyouts). It makes the plan (PlanBuyout) and
// writes it: every price is composed before any is written, so a tab and an
// item that shows its price, edited together, are each composed from what
// they had. The prices carry one date. An item's price is stored by its id:
// the rows of one item that take a price take one, written once and counted
// for each row. The rows left as they are are counted by the reason, and
// those a refresh or more of a price would change are logged, one warning a
// reason.
ApplyBuyoutResult ApplyBuyout(BuyoutManager &buyouts,
                              ItemsManager &items,
                              const BuyoutTargets &targets,
                              const PriceEdit &edit);

// What the status line says after an edit: every reason some targets kept
// their price, with how many, or an empty string when every target took
// it and any earlier notice should go.
// `buyouts_loaded` is BuyoutManager::BuyoutsLoaded().
QString ApplyBuyoutNotice(const ApplyBuyoutResult &result, bool buyouts_loaded);
