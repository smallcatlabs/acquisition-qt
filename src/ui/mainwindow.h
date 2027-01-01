// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2014 Ilya Zhuravlev
// Decisions: M3

#pragma once

#include <QCloseEvent>
#include <QDir>
#include <QItemSelectionModel>
#include <QLabel>
#include <QMainWindow>
#include <QMenu>
#include <QPushButton>
#include <QStringList>
#include <QTimer>

#include <expected>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <vector>

#include <spdlog/spdlog.h>

// The whole type, not a declaration: moc records OnBuyoutsChanged()'s metatype
// only for a type it sees complete.
#include "buyoutmanager.h"
#include "fetchsourcekey.h"
#include "filters/filterspec.h"
#include "item.h"
#include "itemlocation.h"
#include "locationinventory.h"
#include "modnamelist.h"
#include "refreshoutcome.h"
#include "sessionidentity.h"
#include "ui/treeviewcontroller.h"
#include "util/oauthmanager.h"
#include "util/programstate.h"

class QLabel;
class QVBoxLayout;

class AppSettings;
class BuyoutManager;
class CharacterRepo;
class CurrencyDialog;
class ShopHistoryDialog;
class CurrencyManager;
class FittedComboBox;
class GameArtwork;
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
class SearchRepo;
class Shop;
class StashRepo;
class UpdateChecker;

struct ApplyBuyoutResult;
struct PricePlan;
struct LegacyImportContext;
struct PriceEdit;
struct SearchFilters;
struct PriceTargets;
struct TradeLink;
struct TradeSearch;

namespace Ui {
    class MainWindow;
}

class MainWindow : public QMainWindow
{
    Q_OBJECT
public:
    explicit MainWindow(AppSettings &settings,
                        const SessionIdentity &identity,
                        NetworkManager &network_manager,
                        RateLimiter &rate_limiter,
                        ItemsManager &items_manager,
                        BuyoutManager &buyout_manager,
                        StashRepo &stash_repo,
                        CharacterRepo &character_repo,
                        SearchRepo &search_repo,
                        CurrencyManager &currency_manager,
                        Shop &shop,
                        ImageCache &image_cache,
                        const QDir &app_data_dir);
    ~MainWindow();
    void LoadSettings();
    // The game data has arrived, before or after the window was built: the
    // search form's category list (#386) and the Mods filter's names are
    // taken from it.
    void OnGameDataLoaded(std::shared_ptr<const GameData> game_data);
    // Newer game data waits for the next start (#644): a note at the right
    // of the status bar says so until then.
    void OnGameDataUpdateInstalled();
    // The Settings menu downloads and removes the game's own artwork (#982).
    void OfferGameArtwork(GameArtwork &game_artwork);
    // Shows `line`, which says how much space the backups use after this
    // start made one (#292, OpenGlobalStore), at the right of the status
    // bar, where what the status bar says meanwhile does not cover it. A
    // click opens the backups folder, and the line goes.
    void ShowBackupNotice(const QString &line);
    // The leagues a trade site link can be made for, besides the session's,
    // which is the one chosen (#798).
    void OfferTradeLeagues(const QStringList &leagues);
    // What the status bar says of the program: its state, and after a colon
    // what it is doing ("Busy: ..."). For the local control's `status`.
    QString StatusLine() const;
    // A search on the window's filters and its tabs' names, over no items
    // yet. It is no search tab of the window: nothing shows it, keeps it up
    // to date or stores it unless the window adds it to its own (NewSearch,
    // RestoreSearches). The local control builds one for a call and drops
    // it, so what it reads is what a search tab would show.
    std::unique_ptr<Search> MakeSearch(const QString &caption = {}) const;
    // The window's search tabs, in their order in the tab bar, and the one
    // of them the window shows. For reading: the local control lists them,
    // and copies the filters of one to a search of its own. A tab's place
    // here is what OpenSearch and OnDeleteTabClicked know it by.
    std::vector<const Search *> SearchTabs() const;
    const Search *ShownSearchTab() const { return CurrentSearch(); }
    // What a search asks that is written in the form one is stored in, its
    // `filters` and `off` (ReadFilters, searchjson.h), read with the window's
    // filters and the mod names its search form offers. The error is one
    // sentence that says what of it is not understood and names what there
    // is, or that the game data has not loaded: until then the Type list has
    // no choices and no modifier has a name. For the local control, which
    // puts it on a search of its own (Search::setFilters).
    std::expected<SearchFilters, QString> ReadSearchFilters(const QString &json) const;
    // What ReadSearchFilters reads, said for a caller: every filter of the
    // window with its id, its kind and its choices (DescribeFilters,
    // searchjson.h). The error is the sentence that the game data has not
    // loaded, without which the Type list has no choices to name.
    std::expected<QString, QString> DescribeSearchFilters() const;
    // What a search link of the trade site asks (ReadTradeLink, tradelink.h),
    // read with the window's filters and the game data. The error is one
    // sentence that says why there is no search, also while the game data
    // has not loaded. Search::setFilters puts it on a search: the window's
    // button does that with a new search tab (OnTradeLink), the local
    // control with a search of its own.
    std::expected<TradeSearch, QString> ReadTradeSearch(const QString &link) const;
    // What `search` asks as a link of the trade site (WriteTradeLink,
    // tradelink.h), for the league chosen beside the button that copies one
    // (OnExportTradeLink). The error is one sentence that says why there is
    // no link: the session is not of Path of Exile 1, or the game data has
    // not loaded.
    std::expected<TradeLink, QString> TradeLinkTo(const Search &search) const;
    // The local control (src/control, #930) listens now, or does not, or a
    // tool of it was called: the menu entry is checked while it listens, and
    // a note at the right of the status bar says so and names the tool
    // called last. Where it could not listen, the status bar says for a
    // while why (`problem`).
    void ShowLocalControl(bool listening, const QString &last_tool, const QString &problem);

    // Applies an edit the price editor sent to the rows it was entered
    // for, says in the status line what was not applied, and returns what
    // became of the rows: the editor's writer. `last_used` is the currency
    // last used in the editor (PlanPriceEdit).
    ApplyBuyoutResult OnBuyoutCommitted(const PriceTargets &targets,
                                        const PriceEdit &edit,
                                        const Currency &last_used = Currency());
    // What OnBuyoutCommitted() would do with this edit, and nothing done.
    PricePlan PlanBuyoutEdit(const PriceTargets &targets,
                             const PriceEdit &edit,
                             const Currency &last_used) const;

signals:
    void UpdateCheckRequested();
    void SetSessionId(const QString &poesessid);
    void SetTheme(const QString &theme);
    // The user allows the local control, or no longer does.
    void SetLocalControl(bool allowed);
    // The item details panel wants an image from the image cache.
    void GetImage(const QString &url);

public:
    // Streamed-delta consumers (D3/D4): the active search applies each delta
    // immediately and stays clean — bucket-scoped row operations in By-Tab, the
    // flat sorted merge in By-Item; every other search is marked items-dirty
    // and refilters when it is next shown. Aggregate reconciliations apply as
    // row removals scoped to the parent's rows.
    void OnTabRefreshed(const ItemLocation &location, const Items &items);
    void OnChildrenReconciled(const ItemLocation &parent,
                              const std::vector<FetchSourceKey> &expected);
    // The typed terminal event (M2 D4): closes the selection-intent
    // window on every outcome, terminal failure included (D3).
    void OnRefreshFinished(const RefreshOutcome &outcome);
    // An update was accepted (RefreshWorker::RefreshStarted). From here to
    // OnRefreshFinished the entries that start a refresh are off: the three
    // of the Tabs menu and Refresh Selected (#930). One refresh runs at a
    // time, and an entry that is off says so before it is chosen, where the
    // worker's refusal said it after, in a box.
    void OnRefreshStarted();

    void OnSearchFormChange();
    void OnDelayedSearchFormChange();
    // Empties every filter of the current search and filters it again at
    // once. The search keeps its name, its view and its tab.
    void OnClearSearchForm();
    // Asks for a trade site link and opens its search as a new one (#766).
    void OnTradeLink();
    // Gives a search tab `filters`, shows it filtered, and stores the
    // searches: the one way a search tab comes to hold filters the search
    // form did not write. They go through the form, which shows them and
    // would otherwise write its own state over them at the next change.
    // The window's handler (OnTradeLink) and the control of #985
    // (`open_search`) both call it.
    //
    // `tab` is the tab that takes them, by its place in SearchTabs(): it
    // keeps its name, its place and its view, and is shown as a click on
    // it shows it. A place that is none of SearchTabs() is no tab, and
    // nothing is done. Without `tab` a new tab takes them, made as a click
    // on "+" makes one and named `caption`; with no caption it keeps the
    // name it was made under, as Search 2.
    //
    // An edit of the search form that still waits to be applied
    // (UiDelays::search_form) is the edit of the tab it was made in. Where
    // another tab comes to be shown, it is applied to its own tab first, as
    // at every change of tab. Where the filters of the tab it was made in
    // are replaced, it is replaced with them, as Clear drops it
    // (OnClearSearchForm): nothing is applied later.
    void OpenSearch(const SearchFilters &filters,
                    const QString &caption = {},
                    std::optional<int> tab = std::nullopt);
    // Copies the current search as a trade site link for the league chosen
    // beside the button (#798).
    void OnExportTradeLink();
    void OnTabChange(int index);
    // Passes a fetched image on to the item details panel.
    void OnImageFetched(const QString &url);
    // The final snapshot (M2 D8 signal): background searches are flagged
    // items-dirty and refilter on their own next activation; the active search
    // performs the authoritative row reconciliation (D3), with row operations
    // only, never a reset. Initial population is a reset (D6: nothing to
    // preserve).
    void OnItemsRefreshed(bool initial_refresh = false);
    void OnStatusUpdate(ProgramState state, const QString &status);
    void OnNotifyUser(const QString &message);
    void OnShopWarning(const QString &message);
    // What the login's state means for the user (#500): a note in the status
    // bar whenever it is not Active, and a message when it has ended.
    void OnLoginStateChanged(OAuthManager::LoginState state);
    // The buyout batch response: one per outer batch boundary
    // (BuyoutManager::BuyoutsChanged).
    void OnBuyoutsChanged(const BuyoutChangeSet &changes);
    void ResizeTreeColumns();
    void ScheduleResizeTreeColumns();
    // For the delta path: a non-resetting single-shot debounce, so a refresh
    // burst pays one column resize per interval instead of one per applied
    // delta. Any immediate resize supersedes a pending debounced one
    // (ResizeTreeColumns stops the timer).
    void ScheduleDeltaResizeTreeColumns();
    void OnExpandAll();
    void OnCollapseAll();
    // The context menu's Copy for PoB: the current item, which a
    // right-click makes the clicked row.
    void OnCopyForPathOfBuilding();
    void OnCheckAll();
    void OnUncheckAll();
    void OnCheckSelected() { CheckSelected(true); }
    void OnUncheckSelected() { CheckSelected(false); }
    void OnRenameTabClicked(int index);
    // Closes the search tab at `index`, a place in SearchTabs(), for good
    // and without a question: its search is stored no more. Where it was
    // the one shown, the tab before it is shown. The window is never
    // without a search tab: closing the last one makes a new one first, as
    // a click on "+" makes one. The tab's menu, a middle click on the tab
    // and the control of #985 (`close_search`) all call it.
    void OnDeleteTabClicked(int index);
    void OnRefreshSelected();
    void OnUpdateAvailable(bool available);
    // Refreshes the places given, as one update of the selected kind; none
    // given, nothing is started. The window's handler (OnRefreshSelected)
    // and the control of #930 both call it.
    void RefreshTabs(const std::vector<ItemLocation> &locations);
    // Fetches the list of the stash tabs and the list of the characters,
    // and no place's items. The window's entry Tabs > Fetch tabs list and
    // the control of #985 (`refresh` with `lists_only`) both call it.
    void OnFetchTabsList();
    // Refreshes every stash tab and character: both lists, and the items
    // of every place they name, also of one that was not known. The
    // window's entry Tabs > Refresh all tabs and the control of #985
    // (`refresh` of every place) both call it.
    void OnRefreshAllTabs();
    // Writes the refresh checkbox of each place given, where the store
    // takes it, and redraws the checkboxes. The window's handlers
    // (OnCheckAll, OnUncheckAll, CheckSelected) and the control of #930
    // all call it.
    void SetTabsChecked(const std::vector<ItemLocation> &locations, bool value);

private: // reactions to the menus' signals
    // Tabs menu actions
    void OnRefreshCheckedTabs();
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

private slots: // called by name: tests use QMetaObject::invokeMethod
    // Buyouts menu actions
#ifdef ACQ_LEGACY_IMPORT
    void OnImportLegacyBuyouts();
    void OnImportLegacyBuyoutPlan();
#endif
    void OnLegacyBuyoutsImported();

private: // reactions to the menus' signals
    // Theme submenu actions
    void OnSetDarkTheme(bool toggle);
    void OnSetLightTheme(bool toggle);
    void OnSetDefaultTheme(bool toggle);

    // Logging submenu actions
    void OnSetLogging(spdlog::level::level_enum level);

private:
    // Opens the backups folder in the system's file manager, making it
    // first if there is none yet (#292).
    void OpenBackupsFolder();
    // The window's part of what follows a delta: the caption renders the
    // maintained count, and `model_changed` (any model operation, not just item
    // rows) gates the column resize, so a metadata-only delta or a new empty
    // bucket resizes too.
    void OnDeltaApplied(bool model_changed);

    // The entries that start a refresh: OnRefreshStarted, OnRefreshFinished.
    void SetRefreshEntriesEnabled(bool enabled);

    // The current search refilters and is shown (M3 D6), in a
    // ResetSearchModel.
    void ModelViewRefresh();
    // Every reset of the shown search's model: prices are saved, and the
    // tree resets the model as TreeViewController::ResetModel says.
    void ResetSearchModel(TreeViewController::LostScrollAnchor lost_anchor,
                          const std::function<void()> &reset);
    // ModelViewRefresh's reset: refilter, show the model, its sort and mode.
    void RefilterCurrentSearch();
    // The active search re-decides every published item against its
    // filters, as row operations (D3): at the final snapshot, and after a
    // price change with a price-dependent filter active (#268).
    void ReconcileWithPublishedItems();
    // After a price change marked the active search (#268), once the
    // command or pass that changed the price has returned. While a mouse
    // press is open on the rows it waits for the press to end (#639), and
    // the tree has it called again then; while a refresh runs, the
    // refresh's end does it instead.
    void ReconcileAfterPriceChange();
    void FlushPendingSearchFormChange();
    // Shows the price editor the selected rows.
    void UpdateCurrentBuyout();
    // The selected rows that can take a price.
    PriceTargets SelectedPriceTargets() const;
    void NewSearch();
    // The last tab becomes one of `caption`, and a new "+" follows it.
    void AddSearchTab(const QString &caption);
    // Shows a search that has its tab already, filtered if it needs it.
    void ActivateSearch(Search &search);
    // The tabs of the last session in this realm, the first of them shown;
    // one new search when there are none.
    void RestoreSearches();
    // Stores every tab's search as it now is. Called when a tab was added,
    // left, renamed or closed, when the view changed, and when the window
    // closes; what is typed in between is stored by the next of these.
    void SaveSearches();
    void InitializeRateLimitDialog();
    void InitializeLogging();
    void InitializeSearchForm();
    void InitializeUi();
    // For a session whose realm serves no stashes (poe::RealmServes, #643):
    // takes away what acts on stash tabs, prices or the forum shop, and says
    // so in the status bar.
    void HideWhatNeedsStashes();
    bool eventFilter(QObject *o, QEvent *e) override;
    void UpdateShopMenu();
    void closeEvent(QCloseEvent *event) override;
    void CheckSelected(bool value);
#ifdef ACQ_LEGACY_IMPORT
    LegacyImportContext MakeLegacyImportContext();
#endif

    AppSettings &m_settings;
    // Who the session runs as, decided at login (#299).
    const SessionIdentity m_identity;
    NetworkManager &m_network_manager;
    RateLimiter &m_rate_limiter;
    ItemsManager &m_items_manager;
    BuyoutManager &m_buyout_manager;
    StashRepo &m_stash_repo;
    CharacterRepo &m_character_repo;
    SearchRepo &m_search_repo;
    CurrencyManager &m_currency_manager;
    Shop &m_shop;
    ImageCache &m_image_cache;
    const QDir m_app_data_dir;

    // Null until it has loaded.
    std::shared_ptr<const GameData> m_game_data;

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

    std::vector<std::unique_ptr<Search>> m_searches;
    // The stored searches this build cannot read, which every save keeps
    // behind the tabs: only closing a tab deletes a search (#292). Empty
    // when the stored searches could not be asked for; then nothing is saved
    // over them.
    std::optional<QStringList> m_unread_searches;
    // The tree's place, and the search it shows.
    TreeViewController *m_tree{nullptr};
    // What the item list says in place of rows while the session knows no
    // stash tab and no character (#971): after a first login, until the
    // first of either arrives. Hidden until the stored items are loaded.
    QLabel *m_empty_list_hint{nullptr};
    void ShowEmptyListHint();
    // The search the tree shows; null only while a shown search is being
    // deleted.
    Search *CurrentSearch() const { return m_tree->search(); }
    QTabBar *m_tab_bar;
    LogPanel *m_log_panel;
    std::unique_ptr<SearchForm> m_search_form;
    int m_search_count;

    FittedComboBox *m_trade_league;
    QLabel *m_status_bar_label;
    QVBoxLayout *m_search_form_layout;
    QMenu m_context_menu;
    QAction *m_copy_for_pob{nullptr};     // in m_context_menu
    QAction *m_refresh_selected{nullptr}; // in m_context_menu
    QPushButton *m_update_button{nullptr};
    QPushButton *m_backup_notice{nullptr};
    QLabel *m_login_label{nullptr};
    QLabel *m_local_control_label{nullptr};
    QLabel *m_game_data_label{nullptr};
    QTimer m_delayed_search_form_change;
    QTimer m_delayed_resize_columns;
    QTimer m_delta_resize_debounce;
    // A price change during a refresh waits for its end (#268): owed until
    // the terminal event, which can come after the final snapshot has
    // closed the tree's intent window (TreeViewController::refreshOpen).
    // The two close on different events, so every combination of the two
    // occurs, and they stay two.
    bool m_price_reconcile_deferred{false};
    RateLimitDialog *m_rate_limit_dialog;
    bool m_quitting;
};
