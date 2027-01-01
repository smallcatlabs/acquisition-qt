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

// The affected scope of one outer buyout batch (D1 rule 4): stable ids whose
// buyout lookup results changed. Item ids render in Price/Date cells and sort
// keys; tab ids render in bucket headers.
struct BuyoutChangeSet
{
    std::set<QString> item_ids;
    std::set<QString> tab_ids;
    // reloadBuyouts() rewrites the whole lookup state; consumers treat
    // every visible row as affected.
    bool everything{false};
    // Tabs locked or unlocked for refresh (#148) by the batch: their
    // checkboxes, and their folders' derived ones, change though no price
    // of theirs did.
    std::set<QString> refresh_lock_ids;

    bool pricesChanged() const { return everything || !item_ids.empty() || !tab_ids.empty(); }
    bool isEmpty() const { return !pricesChanged() && refresh_lock_ids.empty(); }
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
// sale (ItemLocation::canBeListed), so it has no price from any source.
enum class PriceSource { None, Note, ManualItem, TabName, ManualTab, Unlistable };

class PostablePrice;

// A price and where it comes from. Whether it can be posted to the forum
// or edited in Acquisition is decided from where it comes from: a price
// the game set (a note or a tab name) is never posted, and cannot be edited
// on the row it is set on (Editable). The buyout's own source
// agrees: it is BUYOUT_SOURCE_GAME exactly when the game set the price.
struct EffectivePrice
{
    Buyout buyout;
    PriceSource source{PriceSource::None};

    bool isGameSet() const
    {
        return (source == PriceSource::Note) || (source == PriceSource::TabName);
    }
    // The item sits where it cannot be listed for sale: no price is in
    // force, an edit is refused, nothing is posted.
    bool cannotBeListed() const { return source == PriceSource::Unlistable; }
    // A price may be set in Acquisition: the one edit rule, for the price
    // editor and for an edit made through applyBuyout. A price the game set
    // on this row locks it (an item's note; a tab's name, for the tab). A
    // tab's price shown on an item does not: a price of the item's own wins
    // over its tab's name (T12, #365, #459).
    bool editable() const { return !cannotBeListed() && !(isGameSet() && !buyout.inherited); }
    // The forum may carry it: set in Acquisition, on the item or on its tab,
    // and a price in a currency the post can name, or "no price"
    // (Buyout::isPostable). The sources that are posted are named, so that
    // another source is not posted until it is added here.
    bool isPostable() const
    {
        return ((source == PriceSource::ManualItem) || (source == PriceSource::ManualTab))
               && buyout.isPostable();
    }
    // The price as the forum shop takes it, when it may be posted. This is
    // the one place a PostablePrice is made.
    std::optional<PostablePrice> postable() const;
};

// A price the forum shop may post: one set in Acquisition, never one the
// game set (AGENTS.md, "Pricing and shop"). Only EffectivePrice::postable
// makes one, so what the shop renders has passed EffectivePrice::isPostable:
// a Buyout from anywhere else is not accepted where this is asked for.
class PostablePrice
{
public:
    const Buyout &buyout() const { return m_buyout; }

private:
    explicit PostablePrice(const Buyout &buyout)
        : m_buyout(buyout)
    {}
    friend std::optional<PostablePrice> EffectivePrice::postable() const;

    Buyout m_buyout;
};

inline std::optional<PostablePrice> EffectivePrice::postable() const
{
    if (!isPostable()) {
        return std::nullopt;
    }
    return PostablePrice(buyout);
}

// An item published in more than one source. The worker holds an item in one
// (#653), so this is what M2 D6 leaves ("What is left"): the tab or character
// the item left was deleted in the game, and no final snapshot has followed.
// Nothing published says which copy is the old one.
struct ItemInTwoTabs
{
    std::shared_ptr<Item> item;
    std::vector<ItemLocation> locations;
};

// What BuyoutManager::importBuyouts did with a batch of imported prices.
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
    // at login, and saved there by save().
    explicit BuyoutManager(LeagueSettings &league_settings, BuyoutRepo &repo);
    ~BuyoutManager();

    // Batches nest, and only the outermost endBatch emits buyoutsChanged: a
    // pass or command boundary reached inside an enclosing batch emits nothing
    // of its own (D1). A mutation outside any batch emits immediately as its
    // own batch. Prefer the scoped BuyoutBatch guard to calling these directly.
    void beginBatch();
    void endBatch();

    // True when the stored price now equals `buyout`. False when nothing
    // was written: the buyouts are not loaded (see buyoutsLoaded()) or the
    // database refused the write. The lookup state then keeps its old value
    // and no change is recorded.
    bool set(const Item &item, const Buyout &buyout);
    bool setTab(const ItemLocation &location, const Buyout &buyout);

    // Writes an import's prices (the legacy importer's), as one transaction
    // with the write-time guard for manual prices (BuyoutRepo::
    // saveImportBatch). Refused, with nothing written, while the buyouts
    // are not loaded. On return the lookup state holds every price that was
    // saved, reported as one batch; after a refusal or a failure it is
    // unchanged. Every price is stored as the user's own: an inherited mark
    // on a write is dropped.
    BuyoutImportResult importBuyouts(std::vector<ItemBuyoutWrite> items,
                                     std::vector<LocationBuyoutWrite> locations);

    Buyout get(const Item &item) const;
    Buyout getTab(const ItemLocation &location) const;
    // The stored prices, as an import plans against them; nullopt while
    // the buyouts are not loaded.
    std::optional<StoredBuyouts> stored() const;

    // The price in force for an item, or a tab, and where it comes from.
    // Every reader of a price reads it here.
    EffectivePrice effective(const Item &item) const;
    EffectivePrice effectiveTab(const ItemLocation &location) const;
    // The price an item would have without its note: what is in force again
    // once the note is removed in the game.
    EffectivePrice withoutNote(const Item &item) const;
    // The note marks the item "Do not index" (#663) over a price the forum
    // shop would post without it.
    bool noteWithholds(const Item &item) const;
    // The forum shop's input: each item whose price in force may be posted,
    // with that price, by value (M2 D8). No copy of an id is posted while two
    // are published (#653); `held_back`, when given, takes each such item
    // that has a copy with a postable price.
    std::vector<std::pair<std::shared_ptr<Item>, PostablePrice>> postablePrices(
        const Items &items, std::vector<ItemInTwoTabs> *held_back = nullptr) const;

    // Stores whether Refresh Checked fetches `tab`. An invalid location
    // (the By-Item header row) and a refresh-locked tab are refused and
    // nothing is stored. True when the flag was stored.
    bool setRefreshChecked(const ItemLocation &tab, bool value);
    bool getRefreshChecked(const ItemLocation &tab) const;

    // The tabs a refresh must fetch because a price in force needs them
    // (#148), by tab id: derived state, set whole by the final pricing pass
    // and only added to by the per-delta one. Each call reports the tabs
    // whose lock it changed (BuyoutChangeSet::refresh_lock_ids) as one
    // batch, or within the caller's.
    bool getRefreshLocked(const ItemLocation &tab) const;
    void setRefreshLocks(std::set<QString> tab_ids);
    void addRefreshLocks(const std::set<QString> &tab_ids);

    void setStashTabLocations(const std::vector<ItemLocation> &tabs);
    const std::vector<ItemLocation> &getStashTabLocations() const;

    // Saves the Refresh Checked boxes when they changed since the last
    // save. A save that fails is tried again by the next one (#458); the
    // settings log why.
    void save();
    void reloadBuyouts();

    // Did the buyouts load? False when either read of the buyout tables
    // failed (#250): the maps then do not reflect the user's prices,
    // nothing may post them to the forum, and set()/setTab() write nothing
    // (#257).
    bool buyoutsLoaded() const { return m_loaded; }

signals:
    // One emission per outer batch boundary with a non-empty scope (M3 D1
    // rule 4): the model layer's cue to repaint affected Price/Date cells
    // and, when a buyout-dependent column sorts the view, reorder once.
    void buyoutsChanged(const BuyoutChangeSet &changes);

private:
    // The tab's price for one of its items: `by_the_lot` says the item
    // stacks, so a name that is a ratio prices it.
    EffectivePrice effectiveTab(const ItemLocation &location, bool by_the_lot) const;
    // The single choke point (D1 rule 4): every mutation of the buyout lookup
    // state (m_buyouts / m_tab_prices) reports here — item and tab
    // set-and-clear, the tab-name prices of a snapshot's tab list, and a
    // reload. Refresh-check state is not buyout lookup state and does not
    // report.
    enum class ChangeScope { Item, Tab, Everything, RefreshLock };
    void recordChange(ChangeScope scope, const QString &id);
    // Construction-time only (no model exists yet, nothing to notify); private
    // so that no public function changes the lookup state without reporting it
    // (D1 rule 4).
    void load();
    // Reads both buyout tables into the maps; returns whether both reads
    // succeeded. A failed read leaves its map as is.
    bool loadBuyouts();
    void emitPendingChanges();

    QString serialize(const std::unordered_map<QString, bool> &obj);
    void deserialize(const QString &data, std::unordered_map<QString, bool> &obj);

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
    // load() and written in save() (see F22).
    std::unordered_map<QString, bool> m_refresh_checked;
    std::set<QString> m_refresh_locked;
    bool m_save_needed;
    bool m_loaded{false};
    std::vector<ItemLocation> m_tabs;

    int m_batch_depth{0};
    BuyoutChangeSet m_pending_changes;
};

// Scoped batch boundary: user commands and pricing passes hold one across their
// mutations; nested guards coalesce into the outermost.
class BuyoutBatch
{
public:
    explicit BuyoutBatch(BuyoutManager &manager)
        : m_manager(manager)
    {
        m_manager.beginBatch();
    }
    ~BuyoutBatch() { m_manager.endBatch(); }
    BuyoutBatch(const BuyoutBatch &) = delete;
    BuyoutBatch &operator=(const BuyoutBatch &) = delete;

private:
    BuyoutManager &m_manager;
};
