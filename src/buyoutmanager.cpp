// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2014 Ilya Zhuravlev
// Decisions: M2

#include "buyoutmanager.h"

#include <QStringList>
#include <QVariant>

#include <algorithm>
#include <iterator>
#include <utility>

#include "currency.h"
#include "datastore/buyoutrepo.h"
#include "datastore/leaguesettings.h"
#include "item.h"
#include "itemlocation.h"
#include "util/json_glaze.h"
#include "util/spdlog_qt.h" // IWYU pragma: keep

BuyoutManager::BuyoutManager(LeagueSettings &league_settings, BuyoutRepo &repo)
    : m_league_settings(league_settings)
    , m_repo(repo)
    , m_save_needed(false)
{
    Load();
}

BuyoutManager::~BuyoutManager()
{
    Save();
}

void BuyoutManager::BeginBatch()
{
    ++m_batch_depth;
}

void BuyoutManager::EndBatch()
{
    if (m_batch_depth <= 0) {
        spdlog::error("BuyoutManager: EndBatch() without a matching BeginBatch()");
        m_batch_depth = 0;
        return;
    }
    // Only the outermost boundary emits (R3-3): an inner pass or command
    // boundary leaves its accumulated scope for the enclosing batch.
    if (--m_batch_depth == 0) {
        EmitPendingChanges();
    }
}

void BuyoutManager::RecordChange(ChangeScope scope, const QString &id)
{
    switch (scope) {
    case ChangeScope::Item:
        m_pending_changes.item_ids.insert(id);
        break;
    case ChangeScope::Tab:
        m_pending_changes.tab_ids.insert(id);
        break;
    case ChangeScope::Everything:
        m_pending_changes.everything = true;
        break;
    case ChangeScope::RefreshLock:
        m_pending_changes.refresh_lock_ids.insert(id);
        break;
    }
    // A mutation with no batch open is its own outer boundary: immediacy
    // is the default; batching is opted into by commands and passes.
    if (m_batch_depth == 0) {
        EmitPendingChanges();
    }
}

void BuyoutManager::EmitPendingChanges()
{
    if (m_pending_changes.IsEmpty()) {
        return;
    }
    const BuyoutChangeSet changes = std::exchange(m_pending_changes, {});
    emit BuyoutsChanged(changes);
}

bool BuyoutManager::Set(const Item &item, const Buyout &buyout)
{
    // Nothing is written while the buyouts are not loaded (#257): the map
    // then lacks the user's prices, and a pricing pass that saw "no price"
    // would overwrite one it could not read.
    if (!m_loaded) {
        spdlog::debug("BuyoutManager: not saving a buyout for {}: buyouts are not loaded",
                      item.id());
        return false;
    }

    const auto it = m_buyouts.find(item.id());
    // "Inherit" is no price of its own: the row goes, as a cleared one does
    // (the pricing passes used to delete an item's inherit row; a tab's
    // stayed, unread).
    if (buyout.IsNull() || (buyout.type == Buyout::BUYOUT_TYPE_INHERIT)) {
        // Only touch the database when the manager holds an entry to clear:
        // clearing the price of items that have none of their own would
        // otherwise issue one no-op DELETE per item (F52).
        if (it == m_buyouts.end()) {
            return true;
        }
        // The map entry is erased only after a successful delete so that a
        // failed delete is retried the next time this entry is cleared,
        // instead of leaving the row to resurrect at the next Load().
        if (!m_repo.removeItemBuyout(item)) {
            return false;
        }
        m_buyouts.erase(it);
        RecordChange(ChangeScope::Item, item.id());
        return true;
    }

    // The price stored already, to the number (Buyout::operator==), is not
    // written again and keeps its date. One a millionth off is another
    // price: the user entered it, and it is stored.
    if ((it != m_buyouts.end()) && (it->second == buyout)) {
        return true;
    }
    // Likewise the map takes the new price only once the row is saved, so
    // it never shows a price the database does not hold.
    if (!m_repo.saveItemBuyout(buyout, item)) {
        return false;
    }
    m_buyouts[item.id()] = buyout;
    RecordChange(ChangeScope::Item, item.id());
    return true;
}

Buyout BuyoutManager::Get(const Item &item) const
{
    const auto &it = m_buyouts.find(item.id());
    return (it != m_buyouts.end()) ? it->second : Buyout();
}

namespace {

    // Where a stored row's price comes from. The map holds no row the game
    // set: the repository stores none, and does not load those an older
    // build stored (#293). Were one there, it would be the game's whatever
    // its type, so the editor and the price-edit lock would agree in
    // refusing it.
    PriceSource sourceOf(const Buyout &stored, bool item_row)
    {
        if (stored.IsGameSet()) {
            return (stored.inherited || !item_row) ? PriceSource::TabName : PriceSource::Note;
        }
        if (stored.IsNull() || (stored.type == Buyout::BUYOUT_TYPE_INHERIT)) {
            return PriceSource::None;
        }
        if (stored.inherited || !item_row) {
            return PriceSource::ManualTab;
        }
        return PriceSource::ManualItem;
    }

} // namespace

EffectivePrice BuyoutManager::Effective(const Item &item) const
{
    // On a guardian or the Wickerman the item cannot be listed for sale: it
    // has no price, whatever its note, a price set on it or its character's
    // says (#418). A stored price stays stored, and is in force again once
    // the item is taken out.
    if (!item.location().CanBeListed()) {
        return EffectivePrice{.buyout = Buyout(), .source = PriceSource::Unlistable};
    }
    if (item.HasNotePrice()) {
        return EffectivePrice{.buyout = item.note_price(), .source = PriceSource::Note};
    }
    return WithoutNote(item);
}

EffectivePrice BuyoutManager::WithoutNote(const Item &item) const
{
    // The price set on the item in Acquisition; else its tab's, read now by
    // the tab's id, which marks it inherited and keeps the tab price's
    // source and date.
    EffectivePrice price{.buyout = Get(item), .source = PriceSource::None};
    price.source = sourceOf(price.buyout, true);
    if (price.source != PriceSource::None) {
        return price;
    }
    EffectivePrice tab = EffectiveTab(item.location(), item.Stacks());
    if (tab.buyout.IsActive()) {
        tab.buyout.inherited = true;
        return tab;
    }
    return price;
}

bool BuyoutManager::NoteWithholds(const Item &item) const
{
    const EffectivePrice price = Effective(item);
    return (price.source == PriceSource::Note) && (price.buyout.type == Buyout::BUYOUT_TYPE_IGNORE)
           && WithoutNote(item).IsPostable();
}

EffectivePrice BuyoutManager::EffectiveTab(const ItemLocation &location) const
{
    return EffectiveTab(location, true);
}

EffectivePrice BuyoutManager::EffectiveTab(const ItemLocation &location, bool by_the_lot) const
{
    // The tab name's price; else the price set on the tab in Acquisition.
    // A name that is a ratio prices the tab, and of its items those sold by
    // the lot (Item::Stacks); for the others it is no price.
    const auto it = m_tab_prices.find(location.id());
    if (it == m_tab_prices.end()) {
        return EffectivePrice{};
    }
    const TabPrices &prices = it->second;
    if (prices.named && (by_the_lot || !prices.named->IsRatio())) {
        return EffectivePrice{.buyout = *prices.named, .source = PriceSource::TabName};
    }
    if (!prices.manual) {
        return EffectivePrice{};
    }
    return EffectivePrice{.buyout = *prices.manual, .source = sourceOf(*prices.manual, false)};
}

std::vector<std::pair<std::shared_ptr<Item>, Buyout>> BuyoutManager::PostablePrices(
    const Items &items, std::vector<ItemInTwoTabs> *held_back) const
{
    // By id: one id can have two published copies, when the tab or
    // character the item left was deleted in the game and no final snapshot
    // has followed (D6, "What is left"; otherwise an item is published
    // once, #653). A link to the old copy names a place that is gone, which
    // the forum refuses. So no copy is posted, whatever prices the other: a
    // note, or a place where it cannot be listed (#418), among them.
    std::vector<std::pair<std::shared_ptr<Item>, Buyout>> postable;
    std::unordered_map<QString, ItemInTwoTabs> copies;
    for (const auto &item : items) {
        EffectivePrice price = Effective(*item);
        if (price.IsPostable()) {
            // Items without an id (#655) are not copies of each other.
            if (!item->id().isEmpty()) {
                copies[item->id()].item = item;
            }
            postable.emplace_back(item, std::move(price.buyout));
        }
    }
    for (const auto &item : items) {
        if (const auto it = copies.find(item->id()); it != copies.end()) {
            it->second.locations.push_back(item->location());
        }
    }
    std::erase_if(copies, [](const auto &entry) { return entry.second.locations.size() < 2; });
    if (copies.empty()) {
        return postable;
    }
    std::erase_if(postable,
                  [&copies](const auto &entry) { return copies.contains(entry.first->id()); });
    if (held_back) {
        for (auto &[id, copy] : copies) {
            held_back->push_back(std::move(copy));
        }
    }
    return postable;
}

Buyout BuyoutManager::GetTab(const ItemLocation &location) const
{
    const auto it = m_tab_prices.find(location.id());
    return ((it != m_tab_prices.end()) && it->second.manual) ? *it->second.manual : Buyout();
}

bool BuyoutManager::SetTab(const ItemLocation &location, const Buyout &buyout)
{
    // Same rules as Set(): no writes unless loaded (#257), no no-op deletes
    // (F52), and the map changes only after the database did.
    if (!m_loaded) {
        spdlog::debug("BuyoutManager: not saving a tab buyout for {}: buyouts are not loaded",
                      location.id());
        return false;
    }

    const auto it = m_tab_prices.find(location.id());
    const bool stored = (it != m_tab_prices.end()) && it->second.manual.has_value();
    // "Inherit" is no price of its own: the row goes, as a cleared one does
    // (the pricing passes used to delete an item's inherit row; a tab's
    // stayed, unread).
    if (buyout.IsNull() || (buyout.type == Buyout::BUYOUT_TYPE_INHERIT)) {
        if (!stored) {
            return true;
        }
        if (!m_repo.removeLocationBuyout(location)) {
            return false;
        }
        it->second.manual.reset();
        if (!it->second.named) {
            m_tab_prices.erase(it);
        }
        RecordChange(ChangeScope::Tab, location.id());
        return true;
    }

    if (stored && (*it->second.manual == buyout)) {
        return true;
    }
    if (!m_repo.saveLocationBuyout(buyout, location)) {
        return false;
    }
    m_tab_prices[location.id()].manual = buyout;
    RecordChange(ChangeScope::Tab, location.id());
    return true;
}

BuyoutImportResult BuyoutManager::Import(std::vector<ItemBuyoutWrite> items,
                                         std::vector<LocationBuyoutWrite> locations)
{
    // An imported price is the user's own. One marked inherited would be
    // written and shown, then left out by the next read of the stored
    // prices, which takes only authored rows.
    for (ItemBuyoutWrite &write : items) {
        write.buyout.inherited = false;
    }
    for (LocationBuyoutWrite &write : locations) {
        write.buyout.inherited = false;
    }
    // The same rule as Set() (#257): an import planned against prices that
    // could not be read would overwrite them.
    if (!m_loaded) {
        spdlog::error("BuyoutManager: not importing buyouts: buyouts are not loaded");
        BuyoutImportResult refused;
        refused.status = BuyoutImportResult::Status::NotLoaded;
        return refused;
    }
    BuyoutBatchSaveResult saved = m_repo.saveImportBatch(items, locations);
    BuyoutImportResult result;
    if (!saved.success) {
        result.status = BuyoutImportResult::Status::Failed;
        result.error = std::move(saved.error);
        return result;
    }
    // The lookup state takes each saved row, in the order written, so a
    // later write to the same id wins here as it did in the table. A row
    // already present or protected is unchanged in both.
    const BuyoutBatch batch(*this);
    for (std::size_t index = 0; index < items.size(); ++index) {
        if (saved.item_results.at(index) == BuyoutSaveResult::Saved) {
            const ItemBuyoutWrite &write = items.at(index);
            m_buyouts[write.item_id] = write.buyout;
            RecordChange(ChangeScope::Item, write.item_id);
        }
    }
    for (std::size_t index = 0; index < locations.size(); ++index) {
        if (saved.location_results.at(index) == BuyoutSaveResult::Saved) {
            const LocationBuyoutWrite &write = locations.at(index);
            m_tab_prices[write.location_id].manual = write.buyout;
            RecordChange(ChangeScope::Tab, write.location_id);
        }
    }
    result.status = BuyoutImportResult::Status::Imported;
    result.item_results = std::move(saved.item_results);
    result.location_results = std::move(saved.location_results);
    return result;
}

std::optional<StoredBuyouts> BuyoutManager::Stored() const
{
    if (!m_loaded) {
        return std::nullopt;
    }
    StoredBuyouts stored{.items = m_buyouts, .locations = {}};
    for (const auto &[id, prices] : m_tab_prices) {
        if (prices.manual) {
            stored.locations.emplace(id, *prices.manual);
        }
    }
    return stored;
}

bool BuyoutManager::SetRefreshChecked(const ItemLocation &loc, bool value)
{
    if (!loc.IsValid() || GetRefreshLocked(loc)) {
        return false;
    }
    m_save_needed = true;
    m_refresh_checked[loc.id()] = value;
    return true;
}

bool BuyoutManager::GetRefreshChecked(const ItemLocation &loc) const
{
    auto it = m_refresh_checked.find(loc.id());
    bool refresh_checked = (it != m_refresh_checked.end()) ? it->second : true;
    return (refresh_checked || GetRefreshLocked(loc));
}

bool BuyoutManager::GetRefreshLocked(const ItemLocation &loc) const
{
    return m_refresh_locked.contains(loc.id());
}

void BuyoutManager::SetRefreshLocks(std::set<QString> tab_ids)
{
    // The change is the symmetric difference of the old set and the new.
    const BuyoutBatch batch(*this);
    std::vector<QString> changed;
    std::ranges::set_symmetric_difference(m_refresh_locked, tab_ids, std::back_inserter(changed));
    m_refresh_locked = std::move(tab_ids);
    for (const QString &id : changed) {
        RecordChange(ChangeScope::RefreshLock, id);
    }
}

void BuyoutManager::AddRefreshLocks(const std::set<QString> &tab_ids)
{
    const BuyoutBatch batch(*this);
    for (const QString &id : tab_ids) {
        if (m_refresh_locked.insert(id).second) {
            RecordChange(ChangeScope::RefreshLock, id);
        }
    }
}

QString BuyoutManager::Serialize(const std::unordered_map<QString, bool> &obj)
{
    const auto result = glz::write_json(obj);
    if (!result) {
        const auto msg = glz::format_error(result.error());
        spdlog::error("Error serializing boolean buyout map: {}", msg);
        return QString();
    }
    return QString::fromStdString(*result);
}

void BuyoutManager::Deserialize(const QString &data, std::unordered_map<QString, bool> &obj)
{
    obj.clear();

    // if data is empty (on first use) we shouldn't make user panic by showing ERROR messages
    if (data.isEmpty()) {
        return;
    }

    const QByteArray bytes{data.toUtf8()};
    const std::string_view sv{bytes.constData(), size_t(bytes.size())};
    const auto result = glz::read_json<std::unordered_map<QString, bool>>(sv);
    if (!result) {
        const auto msg = glz::format_error(result.error());
        spdlog::error("Error deserializing boolean buyout map: {}", msg);
        return;
    }

    for (const auto &[key, value] : *result) {
        obj[key] = value;
    }
}

void BuyoutManager::Save()
{
    // A write that failed is tried again by the next save (#458).
    if (m_save_needed && m_league_settings.setRefreshChecked(Serialize(m_refresh_checked))) {
        m_save_needed = false;
    }
}

void BuyoutManager::Load()
{
    m_loaded = LoadBuyouts();
    Deserialize(m_league_settings.refreshChecked(), m_refresh_checked);
}

void BuyoutManager::ReloadBuyouts()
{
    m_loaded = LoadBuyouts();
    RecordChange(ChangeScope::Everything, {});
}

bool BuyoutManager::LoadBuyouts()
{
    auto items = m_repo.loadItemBuyouts();
    auto tabs = m_repo.loadLocationBuyouts();
    if (items) {
        m_buyouts = std::move(*items);
    }
    if (tabs) {
        for (auto it = m_tab_prices.begin(); it != m_tab_prices.end();) {
            it->second.manual.reset();
            it = it->second.named ? std::next(it) : m_tab_prices.erase(it);
        }
        for (auto &[id, buyout] : *tabs) {
            m_tab_prices[id].manual = std::move(buyout);
        }
    }
    if (!(items && tabs)) {
        spdlog::error("BuyoutManager: buyouts did not load (item read: {}, tab read: {}); the "
                      "forum shop will not be updated",
                      items.has_value(),
                      tabs.has_value());
        return false;
    }
    // Current Offer (#568) and three currencies (#590) are retired: the
    // price editor never writes them, and a price stored with one stays in
    // force. Said here, once for a load that read both tables, never where
    // a price is read.
    const auto count = [this](const auto &retired) {
        const auto on_items = std::ranges::count_if(m_buyouts, [&retired](const auto &entry) {
            return retired(entry.second);
        });
        const auto on_tabs = std::ranges::count_if(m_tab_prices, [&retired](const auto &entry) {
            return entry.second.manual && retired(*entry.second.manual);
        });
        return std::pair(on_items, on_tabs);
    };
    const auto [offers_on_items, offers_on_tabs] = count(
        [](const Buyout &buyout) { return buyout.type == Buyout::BUYOUT_TYPE_CURRENT_OFFER; });
    if ((offers_on_items > 0) || (offers_on_tabs > 0)) {
        spdlog::warn("BuyoutManager: the store holds prices of the retired type 'Current Offer' "
                     "({} on items, {} on tabs or characters). They stay in force and are posted "
                     "as before, but the trade site probably lists such an item with no price; "
                     "choose Buyout or Fixed price for one to replace it.",
                     offers_on_items,
                     offers_on_tabs);
    }
    QStringList names;
    const auto [coins_on_items, coins_on_tabs] = count([&names](const Buyout &buyout) {
        const CurrencyInfo *info = buyout.currency.Info();
        if (!buyout.IsPriced() || !info || !info->IsRetired()) {
            return false;
        }
        if (!names.contains(info->name)) {
            names.append(info->name);
        }
        return true;
    });
    if ((coins_on_items > 0) || (coins_on_tabs > 0)) {
        names.sort();
        spdlog::warn("BuyoutManager: the store holds prices in currencies no longer in the game "
                     "({}; {} on items, {} on tabs or characters). They stay in force and are "
                     "posted as before; choose another currency for one to replace it.",
                     names.join(", "),
                     coins_on_items,
                     coins_on_tabs);
    }
    return true;
}

void BuyoutManager::SetStashTabLocations(const std::vector<ItemLocation> &tabs)
{
    m_tabs = tabs;
    // The tab-name prices of the tab list the final pass publishes: only
    // here (D7), and keyed by tab id, so an item carrying a stale label is
    // priced by its tab's current name.
    std::unordered_map<QString, Buyout> prices;
    for (const ItemLocation &tab : m_tabs) {
        Buyout parsed = ParseGamePrice(tab.tab_label());
        if (parsed.IsActive()) {
            prices.emplace(tab.id(), std::move(parsed));
        }
    }
    const BuyoutBatch batch(*this);
    for (auto it = m_tab_prices.begin(); it != m_tab_prices.end();) {
        if (it->second.named && !prices.contains(it->first)) {
            RecordChange(ChangeScope::Tab, it->first);
            it->second.named.reset();
            if (!it->second.manual) {
                it = m_tab_prices.erase(it);
                continue;
            }
        }
        ++it;
    }
    for (auto &[id, price] : prices) {
        std::optional<Buyout> &named = m_tab_prices[id].named;
        if (!named || (*named != price)) {
            RecordChange(ChangeScope::Tab, id);
            named = std::move(price);
        }
    }
}

const std::vector<ItemLocation> &BuyoutManager::GetStashTabLocations() const
{
    return m_tabs;
}
