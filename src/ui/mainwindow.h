// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2014 Ilya Zhuravlev

#pragma once

#include <QCloseEvent>
#include <QDir>
#include <QItemSelectionModel>
#include <QLabel>
#include <QMainWindow>
#include <QMenu>
#include <QPushButton>
#include <QTimer>

#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <vector>

#include <spdlog/spdlog.h>

// The whole type, not a declaration: moc records OnBuyoutsChanged()'s
// metatype only for a type it sees complete (#299 split the moc unit that
// used to see it).
#include "buyoutmanager.h"
#include "currentrow.h"
#include "fetchsourcekey.h"
#include "filters/filterspec.h"
#include "item.h"
#include "itemlocation.h"
#include "locationinventory.h"
#include "modnamelist.h"
#include "refreshoutcome.h"
#include "sessionidentity.h"
#include "util/oauthmanager.h"
#include "util/programstate.h"

class QSettings;
class QVBoxLayout;

class BuyoutManager;
class CharacterRepo;
class CurrencyDialog;
class ShopHistoryDialog;
class CurrencyManager;
class GameData;
class ImageCache;
class Item;
class ItemLocation;
class ItemsManager;
class LogPanel;
class NetworkManager;
class RateLimiter;
class RateLimitDialog;
class Search;
class SearchForm;
class Shop;
class StashRepo;
class UpdateChecker;

struct Buyout;
struct LegacyImportContext;
struct PriceTargets;

namespace Ui {
    class MainWindow;
}

class MainWindow : public QMainWindow
{
    Q_OBJECT
public:
    explicit MainWindow(QSettings &m_settings,
                        const SessionIdentity &identity,
                        NetworkManager &network_manager,
                        RateLimiter &rate_limiter,
                        ItemsManager &items_mangaer,
                        BuyoutManager &buyout_manager,
                        StashRepo &stash_repo,
                        CharacterRepo &character_repo,
                        CurrencyManager &currency_manager,
                        Shop &shop,
                        ImageCache &image_cache,
                        const QDir &app_data_dir);
    ~MainWindow();
    void LoadSettings();
    // The game data has arrived, before or after the window was built: the
    // search form's category list (#386) and the Mods filter's names are
    // taken from it.
    void OnGameDataLoaded(const GameData &game_data);

signals:
    void UpdateCheckRequested();
    void SetSessionId(const QString &poesessid);
    void SetTheme(const QString &theme);
    // The item details panel wants an image from the image cache.
    void GetImage(const QString &url);
public slots:
    // Streamed-delta consumers (items-pipeline M3, D3/D4): the active
    // search applies each delta immediately and stays clean (R1-7) —
    // bucket-scoped row operations in By-Tab, the flat sorted merge in
    // By-Item (S5); background searches keep M2 D9 rule 1 verbatim.
    // Aggregate reconciliations apply as row removals scoped to the
    // parent's rows.
    void OnTabRefreshed(const ItemLocation &location, const Items &items);
    void OnChildrenReconciled(const ItemLocation &parent,
                              const std::vector<FetchSourceKey> &expected);
    // The typed terminal event (M2 D4): closes the selection-intent
    // window on every outcome, terminal failure included (R1-3/R2-1).
    void OnRefreshFinished(const RefreshOutcome &outcome);

    void OnCurrentItemChanged(const QModelIndex &current, const QModelIndex &previous);
    void OnSearchFormChange();
    void OnDelayedSearchFormChange();
    void OnTabChange(int index);
    // Passes a fetched image on to the item details panel.
    void OnImageFetched(const QString &url);
    // The final snapshot (M2 D8 signal, M3 S6 semantics): background
    // searches are flagged items-dirty and refilter on their own next
    // activation (rule 1); the active search performs the R1-2
    // authoritative row reconciliation — row operations only, never a
    // reset. Initial population keeps its reset (D6: nothing to
    // preserve).
    void OnItemsRefreshed(bool initial_refresh = false);
    void OnStatusUpdate(ProgramState state, const QString &status);
    void OnNotifyUser(const QString &message);
    void OnShopWarning(const QString &message);
    // What the login's state means for the user (#500): a note in the status
    // bar whenever it is not Active, and a message when it has ended.
    void OnLoginStateChanged(OAuthManager::LoginState state);
    // Applies a price the editor committed to the current selection.
    // Applies a price the editor committed to the rows it was typed for.
    void OnBuyoutCommitted(const PriceTargets &targets, const Buyout &bo);
    // The M3 S2 buyout batch response: one per outer batch boundary
    // (BuyoutManager::BuyoutsChanged).
    void OnBuyoutsChanged(const BuyoutChangeSet &changes);
    void ResizeTreeColumns();
    void ScheduleResizeTreeColumns();
    // The delta-path arming (S7 review round 1): a non-resetting
    // single-shot debounce, so a refresh burst pays one column resize
    // per interval instead of one per applied delta. Any immediate
    // resize supersedes a pending debounced one (ResizeTreeColumns
    // stops the timer).
    void ScheduleDeltaResizeTreeColumns();
    void OnExpandAll();
    void OnCollapseAll();
    void OnCheckAll();
    void OnUncheckAll();
    void OnCheckSelected() { CheckSelected(true); }
    void OnUncheckSelected() { CheckSelected(false); }
    void OnRenameTabClicked(int index);
    void OnDeleteTabClicked(int index);
    void OnRefreshSelected();
    void OnUpdateAvailable(bool available);

private slots:
    // Tabs menu actions
    void OnFetchTabsList();
    void OnRefreshCheckedTabs();
    void OnRefreshAllTabs();
    void OnSetAutomaticTabRefresh();
    void OnSetTabRefreshInterval();

    // Shop menu actions
    void OnSetShopThreads();
    void OnEditShopTemplate();
    void OnCopyShopToClipboard();
    void OnUpdateShops();
    void OnShopUpdateHistory();
    void OnSetAutomaticShopUpdate();
    void OnShowPOESESSID();

    // Currency menu actions
    void OnListCurrency();
    void OnExportCurrency();

    // Buyouts menu actions
#ifdef ACQ_LEGACY_IMPORT
    void OnImportLegacyBuyouts();
    void OnImportLegacyBuyoutPlan();
#endif
    void OnLegacyBuyoutsImported();

    // Theme submenu actions
    void OnSetDarkTheme(bool toggle);
    void OnSetLightTheme(bool toggle);
    void OnSetDefaultTheme(bool toggle);

    // Logging submenu actions
    void OnSetLogging(spdlog::level::level_enum level);

private:
    // S4 delta-application tail: dirty-flag adjudication (R1-7), view-side
    // default-expansion of an inserted bucket, caption refresh, and the
    // selection-intent pass. `model_changed` (any model operation, not
    // just item rows — S6 review round 1) gates the column resize, so a
    // metadata-only delta or a new empty bucket resizes too.
    // The view's expanded/collapsed signals (folder-tree D9): the
    // materialization hooks for bucket headers, and the user-collapsed
    // folder set of the current search.
    void OnTreeExpansionChanged(const QModelIndex &index, bool expanded);
    // The view-side tail for buckets a delta or the snapshot inserted:
    // folders by the user-collapsed set, tabs by the default-expanded rule.
    void ExpandInsertedBuckets(const std::vector<int> &bucket_rows);
    // One delta's view of the selection (M3 R1-3 as amended, #282). The
    // current item follows R1-3's intent (below). Every other selected row
    // stays selected across a refresh while its item stays in its tab; an
    // item that leaves its tab loses its selection. Nothing is kept for
    // those rows from one delta to the next.
    struct SelectionCapture
    {
        // The bucket the delta touches, walked to restore the selection;
        // nullopt (the final snapshot) for every bucket.
        std::optional<LocationInventory::Key> bucket;
        // Each selected item in that bucket, by stable id and the tab it
        // came from.
        std::set<std::pair<QString, LocationInventory::Key>> items;
        // Whether the current row was selected.
        bool current_selected{false};
    };
    SelectionCapture CaptureSelection(std::optional<LocationInventory::Key> bucket) const;
    // The bucket a delta for `location` touches: its tab's in By-Tab, the
    // flat bucket in By-Item.
    LocationInventory::Key TouchedBucket(const ItemLocation &location) const;
    // Selects again, by one walk of the captured bucket, the captured
    // items it still holds from the same tab.
    void RestoreSelection(const SelectionCapture &capture);
    void FinishDeltaApplication(bool processed,
                                bool model_changed,
                                const std::vector<int> &inserted_bucket_rows,
                                const SelectionCapture &capture);
    // R1-3: reconciles the current row with the stable-id intent after
    // row operations — a removed current row lapses but keeps the intent;
    // a visible item with the intent's id re-adopts the current row
    // through the global identity index. It never clears or replaces the
    // rest of the selection, and selects the row only if it was selected
    // (as `capture` records for a delta) (#282).
    void ReconcileSelectionIntent(const SelectionCapture *capture = nullptr);
    // R2-1's absence check, at either end of a refresh: an intent whose
    // item is not shown is forgotten.
    void CloseSelectionIntent();
    // Leaves the view no current index, as the window's own move.
    void ClearViewCurrentIndex();
    // Settles the current row (ReconcileSelectionIntent) and, after a
    // delta or the final snapshot, the selection (RestoreSelection), then
    // shows the price editor the result once. The only caller of both.
    void SettleSelection(const SelectionCapture *capture);
    // Records whether the current row is selected, while it is present.
    void NoteCurrentRowSelection();
    // How the details pane is shown a change of what is current.
    enum class Draw {
        // A selection that may still move (the user's, or a reselection
        // made for the user): an item is drawn once the selection settles,
        // so a run of selections draws only the last.
        WhenSettled,
        // At once: a search switch, once its reset has settled.
        Now,
        // Only the current item's location line, from its tab's canonical
        // metadata, which a delta can rename without replacing the item.
        LocationLine,
        // Not drawn now: what the pane shows does not change (a selection
        // recorded, a lapsed intent closed), or the caller draws it once a
        // reset has settled (a search switch).
        None,
    };
    // The one place what is current changes (#298). Everything the details
    // pane shows about what is current is drawn from the result
    // (DrawCurrentRow), never by the caller.
    void SetCurrentRow(CurrentRow next, Draw draw);
    // Shows the details pane what is current.
    void DrawCurrentRow(Draw draw);
    // Makes `index` the current row, applying `flags` to the selection,
    // without the view expanding its collapsed ancestors: a reselection
    // made for the user never undoes the user's collapse (folder-tree D9).
    void SelectWithoutExpanding(const QModelIndex &index, QItemSelectionModel::SelectionFlags flags);

    // The current search refilters and is shown (M3 D6), in a
    // ResetSearchModel.
    void ModelViewRefresh();
    // Every reset of the shown search's model goes through this: a
    // refilter, a search switch and a view-mode switch (M3 D6). Expansion,
    // scroll and the current row's selection are captured, `reset` runs,
    // and then expansion is restored, the current row is made current and
    // selected again, scroll is restored and the selection settled.
    // `lost_anchor` says what happens when the scroll position's top row
    // is not found after the reset.
    enum class LostScrollAnchor {
        // The scroll bar's old value (M2 R6-3, kept by M3 D6): a refilter.
        RestoreRawScrollValue,
        // The old value, then the current row, if it was on screen, brought
        // back on screen: a view-mode switch, whose anchor never resolves.
        BringCurrentRowIntoView,
    };
    void ResetSearchModel(LostScrollAnchor lost_anchor, const std::function<void()> &reset);
    // ModelViewRefresh's reset: refilter, show the model, its sort and mode.
    void RefilterCurrentSearch();
    // Whether the tree's current row is laid out inside the viewport.
    bool CurrentRowOnScreen() const;
    // Whether the tree shows the current search's model. False only in the
    // middle of a search switch, before the view is given the incoming
    // search's model (F41).
    bool ViewShowsCurrentSearch() const;
    // The active search re-decides every published item against its
    // filters, as row operations (R1-2): at the final snapshot, and after a
    // price change with a price-dependent filter active (#268).
    void ReconcileWithPublishedItems();
    // After a price change marked the active search (#268), once the
    // command or pass that changed the price has returned; while a refresh
    // runs, its end does it instead.
    void ReconcileAfterPriceChange();
    void ReselectCurrentItem();
    void ReselectCurrentBucket(const ItemLocation &location);
    void FlushPendingSearchFormChange();
    void SaveViewExpansion(Search &search);
    void RestoreViewExpansion(Search &search);
    // R6-3 scroll preservation: a top-row anchor (bucket stable key +
    // item stable id) with the raw scrollbar value as the fallback when
    // the anchored row no longer exists after the reset. Restoring returns
    // whether the anchor was found.
    void SaveViewScroll(Search &search);
    bool RestoreViewScroll(Search &search);
    // Shows the price editor the selected rows, in the Idle phase only.
    void UpdateCurrentBuyout();
    void OnSelectionChanged();
    // Connects the two slots to the view's selection model, after the view
    // was given a model and with it a new selection model.
    void ConnectSelectionModel();
    // The selected rows that can take a price.
    PriceTargets SelectedPriceTargets() const;
    void NewSearch();
    void InitializeRateLimitDialog();
    void InitializeLogging();
    void InitializeSearchForm();
    void InitializeUi();
    bool eventFilter(QObject *o, QEvent *e);
    void UpdateShopMenu();
    void closeEvent(QCloseEvent *event);
    void CheckSelected(bool value);
#ifdef ACQ_LEGACY_IMPORT
    LegacyImportContext MakeLegacyImportContext();
#endif

    QSettings &m_settings;
    // Who the session runs as, decided at login (#299).
    const SessionIdentity m_identity;
    NetworkManager &m_network_manager;
    RateLimiter &m_rate_limiter;
    ItemsManager &m_items_manager;
    BuyoutManager &m_buyout_manager;
    StashRepo &m_stash_repo;
    CharacterRepo &m_character_repo;
    CurrencyManager &m_currency_manager;
    Shop &m_shop;
    ImageCache &m_image_cache;
    const QDir m_app_data_dir;

    // The names the Mods filter offers: the game data's, and the own-text
    // names of the items each refresh brings (#429). Declared ahead of the
    // search form, whose rows read it.
    ModNameList m_mod_names;

    // Application owns BuyoutManager and outlives MainWindow. Keep m_searches
    // declared after m_filter_catalog so reverse destruction destroys searches
    // before the catalog they reference.
    FilterCatalog m_filter_catalog;

    Ui::MainWindow *ui;
    CurrencyDialog *m_currency_dialog;
    ShopHistoryDialog *m_shop_history_dialog{nullptr};

    // What is current in the tree, including the selection intent (M3 R1-3):
    // the lapsed item's stable id, held independently of row existence.
    // During an active refresh (first delta to the terminal outcome) a
    // removal keeps it and a later insertion re-adopts it; every
    // RefreshFinished outcome closes the window (R2-1). A user selection
    // overwrites it at any time. Changed only by SetCurrentRow, and the
    // current item's recorded selection by NoteCurrentRowSelection.
    CurrentRow m_current_row;
    // The selection intent's window (R1-3): opened by the first delta,
    // closed by the final snapshot or the terminal event, whichever comes
    // first. A lapsed item is re-adopted only while it is open.
    bool m_refresh_active{false};
    // What the tree view's current-row and selection signals mean (#298).
    // Entered for a span by a QScopedValueRollback, which restores the
    // phase it interrupted.
    enum class TreePhase {
        // They are the user's, or a reselection made for the user: the
        // current row follows them (OnCurrentItemChanged), and the price
        // editor is shown the selection.
        Idle,
        // The window is moving rows (a delta, the final snapshot, a model
        // reset, or clearing the view's current index when the current row
        // lapses). Qt moves the current index off removed rows and empties
        // the selection on a reset; those are not selections, and both
        // slots ignore them, so they cannot overwrite the intent or reach
        // the price editor.
        MovingRows,
        // The current row and the selection are settled after rows moved
        // (SettleSelection): the current row follows the view as in Idle,
        // since a re-adoption is made current through the view, and the
        // price editor is shown the result once, at the end, so a refresh
        // that ends on the same rows leaves a price being typed alone.
        Settling,
    };
    TreePhase m_tree_phase{TreePhase::Idle};
    std::vector<std::unique_ptr<Search>> m_searches;
    Search *m_current_search;
    QTabBar *m_tab_bar;
    LogPanel *m_log_panel;
    std::unique_ptr<SearchForm> m_search_form;
    int m_search_count;

    QLabel *m_status_bar_label;
    QVBoxLayout *m_search_form_layout;
    QMenu m_context_menu;
    QPushButton m_update_button;
    QLabel m_login_label;
    QTimer m_delayed_search_form_change;
    QTimer m_delayed_resize_columns;
    QTimer m_delta_resize_debounce;
    // The two slots' connections to the view's selection model, which the
    // view replaces when it is given another search's model.
    QMetaObject::Connection m_current_item_conn;
    QMetaObject::Connection m_selection_conn;
    // A price change during a refresh waits for its end (#268): owed until
    // the terminal event, which can come after the final snapshot has
    // closed the intent's window. The two close on different events, so
    // every combination of the two flags occurs, and they stay two.
    bool m_price_reconcile_deferred{false};
    RateLimitDialog *m_rate_limit_dialog;
    bool m_quitting;
};
