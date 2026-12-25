// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2014 Ilya Zhuravlev
// Decisions: M3

#pragma once

#include "item.h"

#include <QDateTime>
#include <QObject>
#include <QString>

#include <optional>
#include <set>
#include <unordered_map>

#include "buyout.h"
#include "datastore/buyoutrepo.h"

class Item;
class ItemLocation;
class LeagueSettings;

// The affected scope of one outer buyout batch (M3 D1
// rule 4 / R1-6): stable ids whose buyout lookup results changed. Item ids
// render in Price/Date cells and sort keys; tab ids render in bucket
// headers.
struct BuyoutChangeSet
{
    std::set<QString> item_ids;
    std::set<QString> tab_ids;
    // ReloadBuyouts() rewrites the whole lookup state; consumers treat
    // every visible row as affected.
    bool everything{false};
    // Tabs locked or unlocked for refresh (#148) by the batch: their
    // checkboxes, and their folders' derived ones, change though no price
    // of theirs did.
    std::set<QString> refresh_lock_ids;

    bool PricesChanged() const { return everything || !item_ids.empty() || !tab_ids.empty(); }
    bool IsEmpty() const { return !PricesChanged() && refresh_lock_ids.empty(); }
};

// Where an item's or a tab's price comes from, in order of precedence: an
// item's note, then a price set on the item in Acquisition, then its tab's
// name, then a price set on the tab in Acquisition. Two of these steps are
// the trade site's (trade-ground-truth): a note beats its tab's name (T29),
// and a price posted for the item beats its tab's name (T12). The rest is
// Acquisition's rule that a price the game set is never posted over: a note
// beats a price set on the item (on the site that is still open, Q2), and a
// tab's name beats a price set on the tab.
//
// Unlistable is none of these: the item sits where it cannot be listed for
// sale (ItemLocation::CanBeListed), so it has no price from any source.
enum class PriceSource { None, Note, ManualItem, TabName, ManualTab, Unlistable };

// A price and where it comes from. Whether it can be posted to the forum
// or edited in Acquisition is decided from where it comes from: a price
// the game set (a note or a tab name) is never posted, and cannot be edited
// on the row it is set on (Editable). The buyout's own source
// agrees: it is BUYOUT_SOURCE_GAME exactly when the game set the price.
struct EffectivePrice
{
    Buyout buyout;
    PriceSource source{PriceSource::None};

    bool IsGameSet() const
    {
        return (source == PriceSource::Note) || (source == PriceSource::TabName);
    }
    // The item sits where it cannot be listed for sale: no price is in
    // force, an edit is refused, nothing is posted.
    bool CannotBeListed() const { return source == PriceSource::Unlistable; }
    // A price may be set in Acquisition: the one edit rule, for the price
    // editor and for an edit made through ApplyBuyout. A price the game set
    // on this row locks it (an item's note; a tab's name, for the tab). A
    // tab's price shown on an item does not: a price of the item's own wins
    // over its tab's name (T12, #365, #459).
    bool Editable() const { return !CannotBeListed() && !(IsGameSet() && !buyout.inherited); }
    // The forum may carry it: set in Acquisition, and a price in a currency
    // the post can name, or "no price" (Buyout::IsPostable).
    bool IsPostable() const { return !IsGameSet() && buyout.IsPostable(); }
};

// An item published in more than one source. The worker holds an item in one
// (#653), so this is what M2 D6 leaves ("What is left"): the tab or character
// the item left was deleted in the game, and no final snapshot has followed.
// Nothing published says which copy is the old one.
struct ItemInTwoTabs
{
    std::shared_ptr<Item> item;
    std::vector<ItemLocation> locations;
};

// What BuyoutManager::Import did with a batch of imported prices.
struct BuyoutImportResult
{
    enum class Status {
        // The batch was written in one transaction; the results say, per
        // write and in order, whether it was saved, already present, or
        // refused to protect a manual price (BuyoutRepo::saveImportBatch).
        Imported,
        // Nothing was written: the buyouts are not loaded (#257).
        NotLoaded,
        // Nothing was written: the transaction rolled back. `error` says why.
        Failed,
    };
    Status status{Status::Failed};
    std::vector<BuyoutSaveResult> item_results;
    std::vector<BuyoutSaveResult> location_results;
    QString error;
};

// The prices set in Acquisition, as stored: by item id, and by tab or
// character id.
struct StoredBuyouts
{
    std::unordered_map<QString, Buyout> items;
    std::unordered_map<QString, Buyout> locations;
};

class BuyoutManager : public QObject
{
    Q_OBJECT
public:
    // The Refresh Checked boxes are read from `league_settings`, as they were
    // at login, and saved there by Save().
    explicit BuyoutManager(LeagueSettings &league_settings, BuyoutRepo &repo);
    ~BuyoutManager();

    // M3 S2 batching (the five R1-6 rules): batches nest, and only the
    // outermost EndBatch emits BuyoutsChanged — a pass or command boundary
    // reached inside an enclosing batch emits nothing of its own (R3-3).
    // A mutation outside any batch emits immediately as its own batch.
    // Prefer the scoped BuyoutBatch guard to calling these directly.
    void BeginBatch();
    void EndBatch();

    // True when the stored price now equals `buyout`. False when nothing
    // was written: the buyouts are not loaded (see BuyoutsLoaded()) or the
    // database refused the write. The lookup state then keeps its old value
    // and no change is recorded.
    bool Set(const Item &item, const Buyout &buyout);
    bool SetTab(const ItemLocation &location, const Buyout &buyout);

    // Writes an import's prices (the legacy importer's), as one transaction
    // with the write-time guard for manual prices (BuyoutRepo::
    // saveImportBatch). Refused, with nothing written, while the buyouts
    // are not loaded. On return the lookup state holds every price that was
    // saved, reported as one batch; after a refusal or a failure it is
    // unchanged. Every price is stored as the user's own: an inherited mark
    // on a write is dropped.
    BuyoutImportResult Import(std::vector<ItemBuyoutWrite> items,
                              std::vector<LocationBuyoutWrite> locations);

    Buyout Get(const Item &item) const;
    Buyout GetTab(const ItemLocation &location) const;
    // The stored prices, as an import plans against them; nullopt while
    // the buyouts are not loaded.
    std::optional<StoredBuyouts> Stored() const;

    // The price in force for an item, or a tab, and where it comes from.
    // Every reader of a price reads it here.
    EffectivePrice Effective(const Item &item) const;
    EffectivePrice EffectiveTab(const ItemLocation &location) const;
    // The price an item would have without its note: what is in force again
    // once the note is removed in the game.
    EffectivePrice WithoutNote(const Item &item) const;
    // The note marks the item "Do not index" (#663) over a price the forum
    // shop would post without it.
    bool NoteWithholds(const Item &item) const;
    // The forum shop's input: each item whose price in force may be posted,
    // with that price, by value (M2 D8). No copy of an id is posted while two
    // are published (#653); `held_back`, when given, takes each such item
    // that has a copy with a postable price.
    std::vector<std::pair<std::shared_ptr<Item>, Buyout>> PostablePrices(
        const Items &items, std::vector<ItemInTwoTabs> *held_back = nullptr) const;

    // Stores whether Refresh Checked fetches `tab`. An invalid location
    // (the By-Item header row) and a refresh-locked tab are refused and
    // nothing is stored. True when the flag was stored.
    bool SetRefreshChecked(const ItemLocation &tab, bool value);
    bool GetRefreshChecked(const ItemLocation &tab) const;

    // The tabs a refresh must fetch because a price in force needs them
    // (#148), by tab id: derived state, set whole by the final pricing pass
    // and only added to by the per-delta one. Each call reports the tabs
    // whose lock it changed (BuyoutChangeSet::refresh_lock_ids) as one
    // batch, or within the caller's.
    bool GetRefreshLocked(const ItemLocation &tab) const;
    void SetRefreshLocks(std::set<QString> tab_ids);
    void AddRefreshLocks(const std::set<QString> &tab_ids);

    void SetStashTabLocations(const std::vector<ItemLocation> &tabs);
    const std::vector<ItemLocation> &GetStashTabLocations() const;

    // Saves the Refresh Checked boxes when they changed since the last
    // save. A save that fails is tried again by the next one (#458); the
    // settings log why.
    void Save();
    void ReloadBuyouts();

    // Did the buyouts load? False when either read of the buyout tables
    // failed (#250): the maps then do not reflect the user's prices,
    // nothing may post them to the forum, and Set()/SetTab() write nothing
    // (#257).
    bool BuyoutsLoaded() const { return m_loaded; }

signals:
    // One emission per outer batch boundary with a non-empty scope (M3 D1
    // rule 4): the model layer's cue to repaint affected Price/Date cells
    // and, when a buyout-dependent column sorts the view, reorder once.
    void BuyoutsChanged(const BuyoutChangeSet &changes);

private:
    // The tab's price for one of its items: `by_the_lot` says the item
    // stacks, so a name that is a ratio prices it.
    EffectivePrice EffectiveTab(const ItemLocation &location, bool by_the_lot) const;
    // The single M3 choke point (D1 rule 4, R1-6): every mutation of the
    // buyout lookup state (m_buyouts / m_tab_prices) reports here — item
    // and tab set-and-clear, the tab-name prices of a snapshot's tab list,
    // and a reload. Refresh-check state is not buyout lookup state and
    // does not report.
    enum class ChangeScope { Item, Tab, Everything, RefreshLock };
    void RecordChange(ChangeScope scope, const QString &id);
    // Construction-time only (no model exists yet, nothing to notify);
    // private so the D1 rule 4 enumeration has no public non-reporting
    // mutation of the lookup state (M3 S8 design review).
    void Load();
    // Reads both buyout tables into the maps; returns whether both reads
    // succeeded. A failed read leaves its map as is.
    bool LoadBuyouts();
    void EmitPendingChanges();

    QString Serialize(const std::unordered_map<QString, bool> &obj);
    void Deserialize(const QString &data, std::unordered_map<QString, bool> &obj);

    LeagueSettings &m_league_settings;
    BuyoutRepo &m_repo;

    std::unordered_map<QString, Buyout> m_buyouts;
    // A tab's prices by tab id (#293): the price its name gives, from the
    // tab list the final pass publishes (M2 D7), and the price set on it in
    // Acquisition, as stored. One entry holds both, so a read of the tab's
    // price is one lookup; an entry holding neither is erased.
    struct TabPrices
    {
        std::optional<Buyout> named;
        std::optional<Buyout> manual;
    };
    std::unordered_map<QString, TabPrices> m_tab_prices;
    // Buyouts persist through direct BuyoutRepo calls, made only here; the
    // refresh check state is one JSON value of the league settings, read in
    // Load() and written in Save() (see F22).
    std::unordered_map<QString, bool> m_refresh_checked;
    std::set<QString> m_refresh_locked;
    bool m_save_needed;
    bool m_loaded{false};
    std::vector<ItemLocation> m_tabs;

    int m_batch_depth{0};
    BuyoutChangeSet m_pending_changes;
};

// Scoped batch boundary (M3 S2): user commands and pricing passes hold one
// across their mutations; nested guards coalesce into the outermost.
class BuyoutBatch
{
public:
    explicit BuyoutBatch(BuyoutManager &manager)
        : m_manager(manager)
    {
        m_manager.BeginBatch();
    }
    ~BuyoutBatch() { m_manager.EndBatch(); }
    BuyoutBatch(const BuyoutBatch &) = delete;
    BuyoutBatch &operator=(const BuyoutBatch &) = delete;

private:
    BuyoutManager &m_manager;
};
