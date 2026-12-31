// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2014 Ilya Zhuravlev
// Decisions: M3

#include "ui/mainwindow.h"
#include "appsettings.h"
#include "ui_mainwindow.h"

#include <QActionGroup>
#include <QApplication>
#include <QClipboard>
#include <QDesktopServices>
#include <QDir>
#include <QEvent>
#include <QFileDialog>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QImageReader>
#include <QInputDialog>
#include <QItemSelection>
#include <QItemSelectionModel>
#include <QLayout>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QScopedValueRollback>
#include <QScrollArea>
#include <QScrollBar>
#include <QStatusBar>
#include <QString>
#include <QStringList>
#include <QTabBar>
#include <QVersionNumber>

#include <algorithm>
#include <set>
#include <utility>
#include <variant>
#include <vector>

#include "applybuyout.h"
#include "buyoutmanager.h"
#include "currencymanager.h"
#include "datastore/characterrepo.h"
#include "datastore/searchrepo.h"
#include "datastore/stashrepo.h"
#include "gameartwork.h"
#include "gamedata.h"
#include "imagecache.h"
#include "item.h"
#include "itemlocation.h"
#include "items_model.h"
#include "itemsmanager.h"
#ifdef ACQ_LEGACY_IMPORT
#include "legacy/legacyimportflow.h"
#endif
#include "modelprobes.h"
#include "poe/realm.h"
#include "ratelimit/ratelimit.h"
#include "ratelimit/ratelimitdialog.h"
#include "ratelimit/ratelimiter.h"
#include "search.h"
#include "searchjson.h"
#include "shop.h"
#include "tradelink.h"
#include "ui/buyoutpanel.h"
#include "ui/currencydialog.h"
#include "ui/fittedcombobox.h"
#include "ui/itemdetailspanel.h"
#include "ui/logpanel.h"
#include "ui/mainwindowhelpers.h"
#include "ui/searchform.h"
#include "ui/shophistorydialog.h"
#include "ui/treeviewcontroller.h"
#include "ui/uidelays.h"
#include "ui/verticalscrollarea.h"
#include "util/databackup.h"
#include "util/logging.h"
#include "util/networkmanager.h"
#include "util/spdlog_qt.h"
#include "util/updatechecker.h"
#include "version_defines.h"

// How long a "Price not saved" notice covers the status line (#257).
constexpr int PRICE_NOT_SAVED_TIMEOUT_MS = 10000;
constexpr int TRADE_LINK_COPIED_TIMEOUT_MS = 10000;
constexpr int ARTWORK_RESULT_TIMEOUT_MS = 30000;
constexpr int LOCAL_CONTROL_PROBLEM_TIMEOUT_MS = 30000;

namespace {

    const QString NO_GAME_DATA = QStringLiteral(
        "The game data has not loaded yet. Try again in a moment.");

    // The button that copies a trade link is switched off for any other
    // game, with this as its tooltip.
    const QString NOT_THE_TRADE_SITES_GAME = QStringLiteral(
        "The link is for the Path of Exile 1 trade site");

    void TellOfLink(QWidget *window, const QString &title, const QString &text)
    {
        auto *box = new QMessageBox(QMessageBox::Information, title, text, QMessageBox::Ok, window);
        // What a link or a search holds is not to be read as HTML.
        box->setTextFormat(Qt::PlainText);
        box->setAttribute(Qt::WA_DeleteOnClose);
        box->open();
    }

    // The notes of a link that was read or written, to end a message with.
    QString ListOfNotes(const QStringList &notes)
    {
        // A box taller than the screen could not be closed with the mouse.
        constexpr qsizetype MOST = 20;
        QStringList lines = notes.first(std::min(MOST, notes.size()));
        if (notes.size() > MOST) {
            lines.append(QString("%1 more").arg(notes.size() - MOST));
        }
        return "\n\n- " + lines.join("\n- ");
    }

} // namespace

MainWindow::MainWindow(AppSettings &settings,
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
                       const QDir &app_data_dir)
    : m_settings(settings)
    , m_identity(identity)
    , m_network_manager(network_manager)
    , m_rate_limiter(rate_limiter)
    , m_items_manager(items_manager)
    , m_buyout_manager(buyout_manager)
    , m_stash_repo(stash_repo)
    , m_character_repo(character_repo)
    , m_search_repo(search_repo)
    , m_currency_manager(currency_manager)
    , m_shop(shop)
    , m_image_cache(image_cache)
    , m_app_data_dir(app_data_dir)
    , m_filter_catalog(BuildFilterCatalog(buyout_manager, GameData{}))
    , ui(new Ui::MainWindow)
    , m_currency_dialog(nullptr)
    , m_log_panel(nullptr)
    , m_search_count(0)
    , m_rate_limit_dialog(nullptr)
    , m_quitting(false)
{
    connect(qApp, &QCoreApplication::aboutToQuit, this, [this]() { m_quitting = true; });

    InitializeUi();
    InitializeRateLimitDialog();
    InitializeLogging();
    InitializeSearchForm();

    const QString title = QString("Acquisition [%1] - %2 League [%3]")
                              .arg(QString(APP_VERSION_STRING),
                                   m_identity.league(),
                                   m_identity.account());
    setWindowTitle(title);
    setWindowIcon(QIcon(":/icons/icon.svg"));

    m_delayed_search_form_change.setInterval(UiDelays::instance().search_form);
    m_delayed_search_form_change.setSingleShot(true);
    connect(&m_delayed_search_form_change, &QTimer::timeout, this, &MainWindow::OnSearchFormChange);

    m_delayed_resize_columns.setInterval(0);
    m_delayed_resize_columns.setSingleShot(true);
    connect(&m_delayed_resize_columns, &QTimer::timeout, this, &MainWindow::ResizeTreeColumns);

    m_delta_resize_debounce.setInterval(UiDelays::instance().delta_resize);
    m_delta_resize_debounce.setSingleShot(true);
    connect(&m_delta_resize_debounce, &QTimer::timeout, this, &MainWindow::ResizeTreeColumns);

    // One model update per outer buyout batch boundary, delivered synchronously
    // at the emitting mutation's end (D1 rule 4).
    connect(&m_buyout_manager, &BuyoutManager::BuyoutsChanged, this, &MainWindow::OnBuyoutsChanged);

    LoadSettings();
    RestoreSearches();

    // A session that starts without its prices says so once (#257). Posted,
    // so the box opens over the shown window rather than before it.
    if (!m_buyout_manager.BuyoutsLoaded()) {
        QTimer::singleShot(0, this, [this] {
            auto *box = new QMessageBox(QMessageBox::Warning,
                                        tr("Acquisition"),
                                        tr("Acquisition cannot save prices in this session."),
                                        QMessageBox::Ok,
                                        this);
            box->setInformativeText(
                tr("Its price database could not be fully used; the log file says why. Prices "
                   "may still be shown, but changes are not saved and the forum shop will not "
                   "be updated.\n\nThe log file is:\n%1")
                    .arg(QDir::toNativeSeparators(m_app_data_dir.filePath("log.txt"))));
            box->setAttribute(Qt::WA_DeleteOnClose);
            box->open();
        });
    }
}

MainWindow::~MainWindow()
{
    // Destroying the widgets moves focus off the price editor; nothing it
    // sends or emits then may reach this half-destroyed window.
    ui->buyoutPanel->setPricePlanner({});
    disconnect(ui->buyoutPanel, nullptr, this, nullptr);
    // Detach the log panel's sinks while its widgets are still alive: child
    // cleanup destroys the panel's QTextEdit before ~LogPanel would run, and
    // a worker thread logging in that window would write to a dead widget
    // (F42).
    if (m_log_panel) {
        m_log_panel->DetachSinks();
    }
    m_search_form.reset();
    delete ui;
}

void MainWindow::InitializeRateLimitDialog()
{
    m_rate_limit_dialog = new RateLimitDialog(this, &m_rate_limiter);
    auto *const button = new QPushButton(this);
    button->setFlat(false);
    button->setText("Rate Limit Status");
    connect(button, &QPushButton::clicked, m_rate_limit_dialog, &RateLimitDialog::show);
    // The limiter reports 0 once when the last pause ends (#284).
    connect(&m_rate_limiter, &RateLimiter::Paused, this, [button](int pause) {
        if (pause > 0) {
            button->setText("Rate limited for " + QString::number(pause) + " seconds");
            button->setStyleSheet("font-weight: bold; color: red");
        } else {
            button->setText("Rate Limit Status");
            button->setStyleSheet("");
        }
    });
    statusBar()->addPermanentWidget(button);
}

void MainWindow::InitializeLogging()
{
    m_log_panel = new LogPanel(this, ui);
#if defined(_DEBUG)
    // display warnings here so it's more visible
    spdlog::warn("Maintainer: This is a debug build");
#endif
}

void MainWindow::InitializeUi()
{
    ui->setupUi(this);

    m_status_bar_label = new QLabel("Ready");
    statusBar()->addWidget(m_status_bar_label);

    m_tab_bar = new QTabBar;
    m_tab_bar->installEventFilter(this);
    m_tab_bar->setExpanding(false);
    m_tab_bar->addTab("+");
    m_tab_bar->setSelectionBehaviorOnRemove(QTabBar::SelectLeftTab);
    connect(m_tab_bar, &QTabBar::currentChanged, this, &MainWindow::OnTabChange);
    ui->mainLayout->insertWidget(0, m_tab_bar);

    ui->buyoutPanel->setPriceLookup([this](const PriceTarget &target) {
        // The price in force. Its source is the game's exactly when the
        // game set it, which is what makes the editor refuse it.
        return target.isItem() ? m_buyout_manager.Effective(*target.item)
                               : m_buyout_manager.EffectiveTab(target.location);
    });
    ui->buyoutPanel->setPricePlanner(
        [this](const PriceTargets &targets, const PriceEdit &edit, const Currency &last_used) {
            return PlanBuyoutEdit(targets, edit, last_used);
        });
    connect(ui->buyoutPanel, &BuyoutPanel::committed, this, &MainWindow::OnBuyoutCommitted);
    connect(ui->buyoutPanel, &BuyoutPanel::notice, this, [this](const QString &text) {
        statusBar()->showMessage(text, PRICE_NOT_SAVED_TIMEOUT_MS);
    });

    ui->viewComboBox->addItems({"By Tab", "By Item"});
    connect(ui->viewComboBox, &QComboBox::activated, this, [this](int n) {
        // activated() also fires when the user re-selects the current mode;
        // save/restore must not run then (restore would force-expand rows the
        // user collapsed under a filtered or By Item view).
        const auto mode = static_cast<Search::ViewMode>(n);
        if (mode != CurrentSearch()->GetViewMode()) {
            // The switch resets the model (D6), so it is captured and
            // restored as a refilter is: the current row stays current.
            ResetSearchModel(TreeViewController::LostScrollAnchor::BringCurrentRowIntoView,
                             [this, mode] {
                                 CurrentSearch()->SetViewMode(mode);
                                 if (CurrentSearch()->itemsDirty()) {
                                     // Fail-safe: a search left items-dirty (application was
                                     // skipped) refilters NOW so the arriving mode never renders
                                     // un-applied state. Not reached in normal operation: the
                                     // delta path applies immediately in both view modes.
                                     CurrentSearch()->SetRefreshReason(
                                         Search::RefreshReason::ItemsChanged);
                                     RefilterCurrentSearch();
                                 }
                             });
            SaveSearches();
        }
        // Restoring expansion schedules a resize via the expanded/collapsed
        // signals. Also schedule one here because column contents change
        // between modes even when the expansion state does not.
        ScheduleResizeTreeColumns();
    });

    m_search_form_layout = new QVBoxLayout;
    m_search_form_layout->setAlignment(Qt::AlignTop);
    m_search_form_layout->setContentsMargins(0, 0, 0, 0);

    auto search_form_container = new QWidget;
    search_form_container->setLayout(m_search_form_layout);

    auto scroll_area = new VerticalScrollArea;
    scroll_area->setFrameShape(QFrame::NoFrame);
    scroll_area->setWidgetResizable(true);
    scroll_area->setWidget(search_form_container);
    scroll_area->setMinimumWidth(150); // TODO(xyz): remove magic numbers
    scroll_area->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

    ui->scrollArea->setFrameShape(QFrame::NoFrame);
    ui->scrollArea->setWidgetResizable(true);

    // Clear is below the form and outside the part that scrolls (#761).
    auto *clear_button = new QPushButton("Clear");
    clear_button->setObjectName("clearSearchButton");
    clear_button->setToolTip("Empty every filter of this search");
    connect(clear_button, &QPushButton::clicked, this, &MainWindow::OnClearSearchForm);
    // A style's least width for a button is more than this word needs, and
    // the button beside it needs the room.
    clear_button->setMinimumWidth(clear_button->fontMetrics().horizontalAdvance("Clear") + 24);
    auto *trade_link_button = new QPushButton("Import Trade Link");
    trade_link_button->setObjectName("tradeLinkButton");
    trade_link_button->setToolTip("Open a search of the Path of Exile trade site as a new search");
    connect(trade_link_button, &QPushButton::clicked, this, &MainWindow::OnTradeLink);

    auto *export_button = new QPushButton("Export Trade Link");
    export_button->setObjectName("exportTradeLinkButton");
    connect(export_button, &QPushButton::clicked, this, &MainWindow::OnExportTradeLink);
    m_trade_league = new FittedComboBox;
    m_trade_league->setObjectName("tradeLeagueComboBox");
    // The list takes the room the button leaves, whatever its leagues need:
    // open, it is as wide as they are.
    m_trade_league->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    OfferTradeLeagues({});
    if (poe::GameOfRealm(m_identity.realm()) == poe::Game::PathOfExile1) {
        export_button->setToolTip("Copy this search as a link of the Path of Exile trade site");
        m_trade_league->setToolTip("The league the trade link is for");
    } else {
        for (QWidget *widget :
             {static_cast<QWidget *>(export_button), static_cast<QWidget *>(m_trade_league)}) {
            widget->setEnabled(false);
            widget->setToolTip(NOT_THE_TRADE_SITES_GAME);
        }
    }

    auto *search_column = new QWidget;
    auto *search_column_layout = new QVBoxLayout(search_column);
    search_column_layout->setContentsMargins(0, 0, 0, 0);
    search_column_layout->addWidget(scroll_area);
    auto *form_buttons = new QHBoxLayout;
    form_buttons->addWidget(clear_button);
    form_buttons->addWidget(trade_link_button);
    search_column_layout->addLayout(form_buttons);
    auto *export_row = new QHBoxLayout;
    export_row->addWidget(export_button);
    export_row->addWidget(m_trade_league, 1);
    search_column_layout->addLayout(export_row);

    ui->horizontalLayout_2->insertWidget(0, search_column);
    search_form_container->show();

    ui->horizontalLayout_2->setStretchFactor(0, 2);
    ui->horizontalLayout_2->setStretchFactor(1, 5);
    ui->horizontalLayout_2->setStretchFactor(2, 0);
    // How the window's first width is shared out (#972): the item panel
    // opens wide enough for a tooltip of up to 500 pixels, which most gear
    // is, with the panel's margins and a scroll bar beside it. Left to its
    // size hint it opened narrower than any tooltip's header. The search
    // form keeps the width it had, and the list has the rest. The sizes are
    // shares of the width the window has when it is shown.
    ui->horizontalLayout_2->setSizes({205, 505, 550});

    ui->treeView->setContextMenuPolicy(Qt::CustomContextMenu);
    ui->treeView->setSelectionMode(QAbstractItemView::ExtendedSelection);
    ui->treeView->setSortingEnabled(true);

    m_context_menu.setObjectName("itemListMenu");
    m_refresh_selected = m_context_menu.addAction("Refresh Selected",
                                                  this,
                                                  &MainWindow::OnRefreshSelected);
    m_context_menu.addAction("Check Selected", this, &MainWindow::OnCheckSelected);
    m_context_menu.addAction("Uncheck Selected", this, &MainWindow::OnUncheckSelected);
    m_context_menu.addSeparator();
    m_context_menu.addAction("Check All", this, &MainWindow::OnCheckAll);
    m_context_menu.addAction("Uncheck All", this, &MainWindow::OnUncheckAll);
    m_context_menu.addSeparator();
    m_context_menu.addAction("Expand All", this, &MainWindow::OnExpandAll);
    m_context_menu.addAction("Collapse All", this, &MainWindow::OnCollapseAll);
    m_context_menu.addSeparator();
    m_copy_for_pob = m_context_menu.addAction("Copy for PoB",
                                              this,
                                              &MainWindow::OnCopyForPathOfBuilding);
    m_copy_for_pob->setEnabled(false);

    connect(ui->treeView, &QTreeView::customContextMenuRequested, this, [this](const QPoint &pos) {
        m_context_menu.popup(ui->treeView->viewport()->mapToGlobal(pos));
    });

    // The session starts with its login Active, which needs no note.
    m_login_label = new QLabel(this);
    m_login_label->setObjectName("loginStateLabel");
    m_login_label->setStyleSheet("font-weight: bold;");
    m_login_label->hide();
    statusBar()->addPermanentWidget(m_login_label);

    // Shown while the local control listens (ShowLocalControl).
    m_local_control_label = new QLabel(this);
    m_local_control_label->setObjectName("localControlLabel");
    m_local_control_label->setToolTip(
        "A command line or an agent's client on this computer can look at and drive this "
        "window. Settings > Allow local control switches it off.");
    m_local_control_label->hide();
    statusBar()->addPermanentWidget(m_local_control_label);
    // The entry is checked again by whoever listens (ShowLocalControl).
    connect(ui->actionAllowLocalControl, &QAction::triggered, this, &MainWindow::SetLocalControl);

    m_game_data_label = new QLabel(this);
    m_game_data_label->setObjectName("gameDataLabel");
    m_game_data_label->setText("New game data: restart to use it");
    m_game_data_label->setToolTip("Newer game data was downloaded. After a restart, new items get "
                                  "their category and mod names.");
    m_game_data_label->hide();
    statusBar()->addPermanentWidget(m_game_data_label);

    m_update_button = new QPushButton(this);
    m_update_button->setText("Update available");
    m_update_button->setStyleSheet("color: blue; font-weight: bold;");
    m_update_button->setFlat(true);
    m_update_button->hide();
    statusBar()->addPermanentWidget(m_update_button);
    connect(m_update_button, &QPushButton::clicked, this, [this]() { emit UpdateCheckRequested(); });

    // Shown only when a backup was made at this start (ShowBackupNotice).
    m_backup_notice = new QPushButton(this);
    m_backup_notice->setObjectName("backupNotice");
    m_backup_notice->setFlat(true);
    m_backup_notice->setToolTip(
        QString("A backup of your data was made at this start. Open the backups folder:\n%1")
            .arg(QDir::toNativeSeparators(BackupsFolder(m_app_data_dir))));
    m_backup_notice->hide();
    statusBar()->addPermanentWidget(m_backup_notice);
    connect(m_backup_notice, &QPushButton::clicked, this, [this]() {
        m_backup_notice->hide();
        OpenBackupsFolder();
    });
    // For the user who wants the folder after the notice has gone (#292).
    connect(ui->actionOpenBackupsFolder, &QAction::triggered, this, &MainWindow::OpenBackupsFolder);

    // How the tree keeps its place: expansion (and with it the D2
    // materialization hooks), scroll, and the selection. Made before the
    // resize below connects to the same signals, so it hears them first.
    m_tree = new TreeViewController(*ui->treeView, this);
    // Laid over the list, which it leaves the mouse to.
    m_empty_list_hint = new QLabel(
        "Nothing is downloaded yet. Choose Tabs > Refresh all tabs to download your items.",
        ui->treeView->viewport());
    m_empty_list_hint->setObjectName("emptyListHint");
    m_empty_list_hint->setAlignment(Qt::AlignCenter);
    m_empty_list_hint->setWordWrap(true);
    m_empty_list_hint->setAttribute(Qt::WA_TransparentForMouseEvents);
    m_empty_list_hint->hide();
    (new QVBoxLayout(ui->treeView->viewport()))->addWidget(m_empty_list_hint);
    // The details pane draws what is current; the price editor is shown
    // the selection once it is the user's; prices are saved when the
    // current row moves.
    connect(m_tree,
            &TreeViewController::currentRowChanged,
            ui->itemDetailsPanel,
            &ItemDetailsPanel::showCurrentRow);
    connect(m_tree, &TreeViewController::currentRowChanged, this, [this](const CurrentRow &row) {
        const auto *current = std::get_if<CurrentItem>(&row);
        m_copy_for_pob->setEnabled(current && current->item->Wearable());
    });
    connect(m_tree, &TreeViewController::selectionSettled, this, &MainWindow::UpdateCurrentBuyout);
    // A price reconciliation that waited for a mouse press on the rows to
    // end (#639) is asked for again.
    connect(m_tree,
            &TreeViewController::priceReconciliationDue,
            this,
            &MainWindow::ReconcileAfterPriceChange);
    connect(m_tree, &TreeViewController::viewCurrentChanged, this, [this] {
        m_buyout_manager.Save();
    });

    // Resize columns when a tab is expanded/collapsed. Programmatic expansion
    // (e.g. RestoreViewExpansion after a model reset) emits these signals once
    // per index, so coalesce them into a single deferred resize.
    connect(ui->treeView, &QTreeView::collapsed, this, &MainWindow::ScheduleResizeTreeColumns);
    connect(ui->treeView, &QTreeView::expanded, this, &MainWindow::ScheduleResizeTreeColumns);
    connect(m_tree,
            &TreeViewController::expansionRestored,
            this,
            &MainWindow::ScheduleResizeTreeColumns);

    // The details panel draws what the window tells it is current.
    ui->itemDetailsPanel->initialize(m_settings.tooltipTab,
                                     m_network_manager,
                                     m_image_cache,
                                     m_items_manager.locationInventory());
    connect(ui->itemDetailsPanel, &ItemDetailsPanel::imageRequested, this, &MainWindow::GetImage);

    // Connect the Tabs menu.
    connect(ui->actionFetchTabsList, &QAction::triggered, this, &MainWindow::OnFetchTabsList);
    connect(ui->actionRefreshCheckedTabs,
            &QAction::triggered,
            this,
            &MainWindow::OnRefreshCheckedTabs);
    connect(ui->actionRefreshAllTabs, &QAction::triggered, this, &MainWindow::OnRefreshAllTabs);
    connect(ui->actionSetAutomaticTabRefresh,
            &QAction::triggered,
            this,
            &MainWindow::OnSetAutomaticTabRefresh);
    connect(ui->actionSetTabRefreshInterval,
            &QAction::triggered,
            this,
            &MainWindow::OnSetTabRefreshInterval);

    connect(ui->actionGetMapStashes, &QAction::triggered, this, [this](bool checked) {
        m_settings.getMapStashes.set(checked);
    });
    connect(ui->actionGetUniqueStashes, &QAction::triggered, this, [this](bool checked) {
        m_settings.getUniqueStashes.set(checked);
    });

    // Connect the Shop menu.
    connect(ui->actionSetShopThreads, &QAction::triggered, this, &MainWindow::OnSetShopThreads);
    connect(ui->actionEditShopTemplate, &QAction::triggered, this, &MainWindow::OnEditShopTemplate);
    connect(ui->actionCopyShopToClipboard,
            &QAction::triggered,
            this,
            &MainWindow::OnCopyShopToClipboard);
    connect(ui->actionUpdateShopPOESESSID, &QAction::triggered, this, &MainWindow::OnShowPOESESSID);
    connect(ui->actionUpdateShops, &QAction::triggered, this, &MainWindow::OnUpdateShops);
    connect(ui->actionShopUpdateHistory,
            &QAction::triggered,
            this,
            &MainWindow::OnShopUpdateHistory);
    connect(ui->actionSetAutomaticallyShopUpdate,
            &QAction::triggered,
            this,
            &MainWindow::OnSetAutomaticShopUpdate);
    // The shop can turn automatic updates off itself (a rejected
    // POESESSID); the menu item follows the setting, not the last click.
    connect(&m_shop,
            &Shop::AutoUpdateChanged,
            ui->actionSetAutomaticallyShopUpdate,
            &QAction::setChecked);

    // Connect the Theme submenu. The group keeps exactly one theme checked:
    // clicking the active theme leaves it checked.
    auto *const theme_group = new QActionGroup(this);
    theme_group->setExclusionPolicy(QActionGroup::ExclusionPolicy::Exclusive);
    theme_group->addAction(ui->actionSetDarkTheme);
    theme_group->addAction(ui->actionSetLightTheme);
    theme_group->addAction(ui->actionSetDefaultTheme);
    connect(ui->actionSetDarkTheme, &QAction::triggered, this, &MainWindow::OnSetDarkTheme);
    connect(ui->actionSetLightTheme, &QAction::triggered, this, &MainWindow::OnSetLightTheme);
    connect(ui->actionSetDefaultTheme, &QAction::triggered, this, &MainWindow::OnSetDefaultTheme);

    // The Logging submenu offers the levels logging::LEVELS names, and shows
    // the one in force. That can be the one --log-level gave for this start,
    // so only a choice from the menu is stored (#908).
    auto *const logging_group = new QActionGroup(this);
    logging_group->setExclusionPolicy(QActionGroup::ExclusionPolicy::Exclusive);
    for (const logging::LevelName &entry : logging::LEVELS) {
        QAction *const action = ui->menuLogging->addAction(entry.name);
        action->setObjectName(QStringLiteral("actionLogging") + entry.name);
        action->setCheckable(true);
        logging_group->addAction(action);
        action->setChecked(entry.level == spdlog::get_level());
        connect(action, &QAction::triggered, this, [this, level = entry.level] {
            OnSetLogging(level);
        });
    }

    // Connect the POESESSID submenu.
    connect(ui->actionShowPOESESSID, &QAction::triggered, this, &MainWindow::OnShowPOESESSID);

    // Help menu
    connect(ui->actionOpenUserGuide, &QAction::triggered, this, [] {
        QDesktopServices::openUrl(
            QUrl("https://github.com/smallcatlabs/acquisition-qt/blob/master/docs/user/README.md"));
    });
    connect(ui->actionReportIssue, &QAction::triggered, this, [] {
        QDesktopServices::openUrl(QUrl("https://github.com/smallcatlabs/acquisition-qt/issues"));
    });

    // Connect the currency actions.
    connect(ui->actionListCurrency, &QAction::triggered, this, &MainWindow::OnListCurrency);
    connect(ui->actionExportCurrency, &QAction::triggered, this, &MainWindow::OnExportCurrency);

    // Connect the Buyouts menu. Its only actions are the legacy imports, so
    // a build without them (#302) has no Buyouts menu.
#ifdef ACQ_LEGACY_IMPORT
    connect(ui->actionImportLegacyBuyouts,
            &QAction::triggered,
            this,
            &MainWindow::OnImportLegacyBuyouts);
    connect(ui->actionImportLegacyBuyoutPlan,
            &QAction::triggered,
            this,
            &MainWindow::OnImportLegacyBuyoutPlan);
#else
    ui->menuBuyouts->menuAction()->setVisible(false);
#endif

    if (!poe::RealmServes(m_identity.realm(), poe::RealmService::Stashes)) {
        HideWhatNeedsStashes();
    }
}

void MainWindow::HideWhatNeedsStashes()
{
    for (const QMenu *menu : {ui->menuShop, ui->menuBuyouts, ui->menuCurrency}) {
        menu->menuAction()->setVisible(false);
    }
    // Hidden and not unchecked: every session shares these two settings.
    ui->actionGetMapStashes->setVisible(false);
    ui->actionGetUniqueStashes->setVisible(false);
    // The one place where a price is entered.
    ui->buyoutPanel->hide();

    auto *const label = new QLabel(
        tr("Path of Exile 2: characters only, without stash tabs, prices or a forum shop"), this);
    label->setToolTip(tr("Path of Exile does not give applications Path of Exile 2 stashes yet."));
    statusBar()->addPermanentWidget(label);
}

void MainWindow::LoadSettings()
{
    // Make sure the theme button is checked.
    const QString theme = m_settings.theme.get().toLower();
    ui->actionSetDarkTheme->setChecked(theme == "dark");
    ui->actionSetLightTheme->setChecked(theme == "light");
    ui->actionSetDefaultTheme->setChecked(theme == "default");
    ui->actionGetMapStashes->setChecked(m_settings.getMapStashes.get());
    ui->actionGetUniqueStashes->setChecked(m_settings.getUniqueStashes.get());
    ui->actionSetAutomaticTabRefresh->setChecked(m_settings.autoupdate.get());
    UpdateShopMenu();

    ui->itemDetailsPanel->loadSettings();
}

void MainWindow::OnExpandAll()
{
    // The expanded() signals emitted during this operation coalesce into a
    // single deferred column resize.
    setCursor(Qt::WaitCursor);
    m_tree->ExpandAll();
    ScheduleResizeTreeColumns();
    unsetCursor();
}

void MainWindow::OnCopyForPathOfBuilding()
{
    if (const auto *current = std::get_if<CurrentItem>(&m_tree->currentRow())) {
        CopyForPathOfBuilding(*current->item);
    }
}

void MainWindow::OnCollapseAll()
{
    // The collapsed() signals emitted during the loop coalesce into a
    // single deferred column resize.
    setCursor(Qt::WaitCursor);
    m_tree->CollapseAll();
    ScheduleResizeTreeColumns();
    unsetCursor();
}

void MainWindow::OnCheckAll()
{
    // Every bucket shown except folders: a folder id is never written
    // (folder-tree D10). The store refuses the By-Item view's header row and
    // refresh-locked tabs.
    std::vector<ItemLocation> locations;
    for (auto const &bucket : CurrentSearch()->buckets()) {
        if (!bucket.location().IsFolder()) {
            locations.push_back(bucket.location());
        }
    }
    SetTabsChecked(locations, true);
}

void MainWindow::OnUncheckAll()
{
    std::vector<ItemLocation> locations;
    for (auto const &bucket : CurrentSearch()->buckets()) {
        if (!bucket.location().IsFolder()) {
            locations.push_back(bucket.location());
        }
    }
    SetTabsChecked(locations, false);
}

void MainWindow::OnRefreshSelected()
{
    spdlog::trace("MainWindow::OnRefreshSelected()");
    // Get names of tabs to refresh
    std::vector<ItemLocation> locations;
    const ItemsModel &model = CurrentSearch()->model();
    const auto &selected_rows = ui->treeView->selectionModel()->selectedRows();
    for (auto const &index : selected_rows) {
        // The By-Item header row names no tab.
        if (const ItemLocation location = CurrentSearch()->GetTabLocation(index);
            location.IsValid()) {
            locations.push_back(location);
        }
        // Folder-tree R6 / A1: a folder row sends the folder (R9) and its
        // members present in this search whose refresh state is checked.
        const ItemsModel::RowRef ref = model.Locate(index);
        if (ref.isBucket() && CurrentSearch()->isFolderBucket(ref.bucket_row)) {
            for (int n = 0; n < CurrentSearch()->childBucketCount(ref.bucket_row); ++n) {
                const int member_row = CurrentSearch()->childBucketRow(ref.bucket_row, n);
                const ItemLocation &member = CurrentSearch()->bucket(member_row).location();
                if (m_buyout_manager.GetRefreshChecked(member)) {
                    locations.push_back(member);
                }
            }
        }
    }
    RefreshTabs(locations);
}

void MainWindow::RefreshTabs(const std::vector<ItemLocation> &locations)
{
    // Nothing to fetch: an update would only run to a clean completed
    // refresh, which an automatic shop submission waits for.
    if (locations.empty()) {
        return;
    }
    m_items_manager.Update(TabSelection::Selected, locations);
}

void MainWindow::CheckSelected(bool value)
{
    ItemsModel &model = CurrentSearch()->model();
    std::vector<ItemLocation> locations;
    const auto &selected_rows = ui->treeView->selectionModel()->selectedRows();
    for (auto const &index : selected_rows) {
        // A folder row behaves as a click on its checkbox (folder-tree D10):
        // the model writes its members, so it names no place here.
        const ItemsModel::RowRef ref = model.Locate(index);
        if (ref.isBucket() && CurrentSearch()->isFolderBucket(ref.bucket_row)) {
            model.setData(model.BucketIndex(ref.bucket_row),
                          value ? Qt::Checked : Qt::Unchecked,
                          Qt::CheckStateRole);
            continue;
        }
        locations.push_back(CurrentSearch()->GetTabLocation(index));
    }
    SetTabsChecked(locations, value);
}

void MainWindow::SetTabsChecked(const std::vector<ItemLocation> &locations, bool value)
{
    // The store refuses a location that names no tab and a refresh-locked
    // tab.
    for (const ItemLocation &location : locations) {
        m_buyout_manager.SetRefreshChecked(location, value);
    }
    static_cast<ItemsModel *>(ui->treeView->model())->refreshCheckStates();
}

void MainWindow::ResizeTreeColumns()
{
    // Any actual resize supersedes a pending debounced one — the widths
    // it would have refreshed are refreshed now.
    m_delta_resize_debounce.stop();
    auto &probes = ModelProbes::instance();
    if (probes.enabled) {
        ++probes.column_resizes;
    }
    for (int i = 0; i < ui->treeView->header()->count(); ++i) {
        ui->treeView->resizeColumnToContents(i);
    }
}

void MainWindow::ScheduleResizeTreeColumns()
{
    // Supersede at scheduling time, not only when the resize runs: an
    // already-expired debounce timeout can be queued ahead of the 0 ms
    // timer and would otherwise fire first — two passes.
    m_delta_resize_debounce.stop();
    m_delayed_resize_columns.start();
}

void MainWindow::ScheduleDeltaResizeTreeColumns()
{
    // Non-resetting: an armed timer keeps its deadline, so a burst
    // arriving faster than the interval cannot starve the resize.
    if (!m_delta_resize_debounce.isActive()) {
        m_delta_resize_debounce.start();
    }
}

PriceTargets MainWindow::SelectedPriceTargets() const
{
    // The selection, as targets: folders take no buyout and nothing
    // cascades to their members (folder-tree D11); the By-Item header row has no
    // location to price. They are in no order: the editor shows what all
    // of them have, and no row's price before another's (#638).
    PriceTargets targets;
    if (!CurrentSearch() || !ui->treeView->selectionModel()) {
        return targets;
    }
    const QItemSelectionModel &selection = *ui->treeView->selectionModel();
    for (const auto &index : selection.selectedRows()) {
        const ItemsModel::RowRef ref = CurrentSearch()->model().Locate(index);
        std::optional<PriceTarget> row;
        if (ref.isItem()) {
            const Bucket &bucket = CurrentSearch()->bucket(ref.bucket_row);
            if (bucket.has_item(ref.item_row)) {
                row = PriceTarget::ForItem(bucket.item(ref.item_row));
            }
        } else if (ref.isBucket() && !CurrentSearch()->isFolderBucket(ref.bucket_row)) {
            const ItemLocation location = CurrentSearch()->GetTabLocation(index);
            if (location.IsValid()) {
                row = PriceTarget::ForLocation(location);
            }
        }
        if (row) {
            targets.rows.push_back(*row);
        }
    }
    return targets;
}

PricePlan MainWindow::PlanBuyoutEdit(const PriceTargets &targets,
                                     const PriceEdit &edit,
                                     const Currency &last_used) const
{
    // As OnBuyoutCommitted() goes about it, and nothing is written: the
    // rows as they are now, and the plan ApplyBuyout makes for them.
    const ResolvedTargets resolved = ResolvePriceTargets(targets,
                                                         m_items_manager.items(),
                                                         m_items_manager.locationInventory());
    PricePlan plan = PlanBuyout(m_buyout_manager, resolved.targets, edit, last_used);
    plan.missing = resolved.missing;
    return plan;
}

ApplyBuyoutResult MainWindow::OnBuyoutCommitted(const PriceTargets &targets,
                                                const PriceEdit &edit,
                                                const Currency &last_used)
{
    // Only the rows the editor was showing when the value was typed, as
    // they are now; rows a refresh removed meanwhile are counted.
    const ResolvedTargets resolved = ResolvePriceTargets(targets,
                                                         m_items_manager.items(),
                                                         m_items_manager.locationInventory());

    // A refused edit must not look applied, and a price whose rows went away
    // before it was committed is not dropped in silence. The notice is a
    // temporary status message, so it never replaces refresh progress for
    // long, and the next edit that every row takes clears it.
    ApplyBuyoutResult result = ApplyBuyout(m_buyout_manager,
                                           m_items_manager,
                                           resolved.targets,
                                           edit,
                                           last_used);
    // What follows a price is for a price that was written. An edit no row
    // took has changed nothing the shop would post: a capture waiting
    // behind a running submission is a newer clean refresh, and stays.
    if (result.applied > 0) {
        m_shop.DropWaitingCapture();
        ScheduleResizeTreeColumns();
    }
    result.missing = resolved.missing;
    if (result.missing > 0) {
        spdlog::warn("A price edit saved nothing for {} row(s) that are no longer there: an "
                     "item is no longer in the tab its row showed it in, or the tab is gone.",
                     result.missing);
    }
    const QString notice = ApplyBuyoutNotice(result, m_buyout_manager.BuyoutsLoaded());
    if (notice.isEmpty()) {
        statusBar()->clearMessage();
    } else {
        statusBar()->showMessage(notice, PRICE_NOT_SAVED_TIMEOUT_MS);
    }
    return result;
}

void MainWindow::OnBuyoutsChanged(const BuyoutChangeSet &changes)
{
    // A tab locked or unlocked for refresh (#148) repaints its checkbox and
    // its folder's derived one (folder-tree D10), and no other. Background searches
    // read the state when they are shown.
    if (!changes.refresh_lock_ids.empty() && CurrentSearch()) {
        CurrentSearch()->model().RepaintCheckStates(changes.refresh_lock_ids);
    }
    if (!changes.PricesChanged()) {
        return;
    }
    // A filter that follows the prices (#268): every search where one is
    // active is marked, so it re-filters before it is shown again; the
    // active one is reconciled, as row operations, once the command or
    // pass that changed the prices has returned (never inside it: the
    // price editor is still emitting its commit, or the selection model
    // its change), and not while a mouse press is open on the rows (#639).
    for (const auto &search : m_searches) {
        if (search->UsesBuyoutDependentFilter()) {
            search->setItemsDirty(true);
            if (search.get() == CurrentSearch()) {
                QMetaObject::invokeMethod(this,
                                          &MainWindow::ReconcileAfterPriceChange,
                                          Qt::QueuedConnection);
            }
        }
    }
    // The batch response (D1 rule 4), column-gated at the batch boundary:
    // affected Price/Date cells repaint under any sort column; with Price or
    // Date active, the affected items' entries in every resident key vector
    // rebuild BEFORE the batch's one reorder, so a re-sort never runs on stale
    // resident keys, and the per-bucket flags scope that reorder to the
    // affected materialized buckets alone. The reorder is the tree's to do: it
    // waits while a mouse press is open on the rows (#639).
    for (const auto &search : m_searches) {
        ItemsModel &model = search->model();
        const int sort_column = model.GetSortColumn();
        const Column *sorted_by = search->columnAt(sort_column);
        const bool buyout_ordered = sorted_by && sorted_by->buyoutDependent();
        std::vector<int> resort_rows;
        if (buyout_ordered) {
            // Rebuild resident entries and clear affected flags — for a
            // background search this touches flags only (its keys were
            // evicted at deactivation). The returned rows are the
            // affected materialized buckets: the exact reorder scope.
            resort_rows = search->InvalidateBuyoutOrder(changes, sort_column);
        }
        if (search.get() == CurrentSearch()) {
            if (auto &probes = ModelProbes::instance(); probes.enabled) {
                ++probes.model_updates;
            }
            model.RepaintBuyoutCells(changes);
            // No affected materialized bucket: no reorder, no layout
            // signals, no persistent-index walk (a scoped pricing pass
            // touching only collapsed buckets rides the delta path for
            // free). Otherwise the tree sorts them, in the scope they have
            // (TreeViewController::SortAfterPriceChange).
            if (buyout_ordered) {
                m_tree->SortAfterPriceChange(resort_rows);
            }
        } else if (buyout_ordered && !resort_rows.empty()) {
            // A background search pays nothing now: its next activation's
            // indicator pass re-sorts exactly the invalidated buckets.
            // Its cells always render fresh (they read the manager), so
            // only the order can go stale — and only when a materialized
            // bucket was actually affected; collapsed buckets' cleared
            // flags already defer their sort to expansion.
            model.SetSorted(false);
        }
    }
}

void MainWindow::OnStatusUpdate(ProgramState state, const QString &message)
{
    QString status;
    switch (state) {
    case ProgramState::Initializing:
        status = "Initializing";
        break;
    case ProgramState::Ready:
        status = "Ready";
        break;
    case ProgramState::Busy:
        status = "Busy";
        break;
    case ProgramState::Waiting:
        status = "Waiting";
        break;
    case ProgramState::Unknown:
        status = "Unknown State";
        break;
    }
    if (!message.isEmpty()) {
        status += ": " + message;
    }
    m_status_bar_label->setText(status);
    m_status_bar_label->update();
}

QString MainWindow::StatusLine() const
{
    return m_status_bar_label->text();
}

void MainWindow::ShowLocalControl(bool listening, const QString &last_tool, const QString &problem)
{
    ui->actionAllowLocalControl->setChecked(listening);
    if (!problem.isEmpty()) {
        statusBar()->showMessage("Local control could not be started: " + problem,
                                 LOCAL_CONTROL_PROBLEM_TIMEOUT_MS);
    }
    m_local_control_label->setText(
        last_tool.isEmpty() ? QString("Local control on")
                            : QString("Local control on (last call: %1)").arg(last_tool));
    m_local_control_label->setVisible(listening);
}

void MainWindow::OnNotifyUser(const QString &message)
{
    QMessageBox::information(this, "Acquisition", message);
}

void MainWindow::OnLoginStateChanged(OAuthManager::LoginState state)
{
    QString note;
    switch (state) {
    case OAuthManager::LoginState::Active:
        break;
    case OAuthManager::LoginState::Renewing:
        note = "Renewing the login...";
        break;
    case OAuthManager::LoginState::Retrying:
        note = "Cannot reach Path of Exile to renew the login; trying again";
        break;
    case OAuthManager::LoginState::None:
    case OAuthManager::LoginState::Ended:
        note = "Logged out: restart Acquisition to log in again";
        break;
    }
    m_login_label->setText(note);
    m_login_label->setVisible(!note.isEmpty());
    // An ended login does not come back in this session, so this is said
    // once. Posted, so the box opens over the window rather than inside the
    // signal that ended the login.
    if (state == OAuthManager::LoginState::Ended) {
        QTimer::singleShot(0, this, [this] {
            auto *box = new QMessageBox(QMessageBox::Warning,
                                        tr("Acquisition"),
                                        tr("Path of Exile has ended your login."),
                                        QMessageBox::Ok,
                                        this);
            box->setInformativeText(
                tr("Automatic updates have stopped. Updates you start yourself may work for a "
                   "while, until the last access Path of Exile gave runs out.\n\nRestart "
                   "Acquisition and log in again to continue."));
            box->setAttribute(Qt::WA_DeleteOnClose);
            box->open();
        });
    }
}

void MainWindow::OnGameDataLoaded(std::shared_ptr<const GameData> game_data)
{
    m_game_data = std::move(game_data);
    m_filter_catalog.SetGameData(*m_game_data);
    m_mod_names.SetGameData(*m_game_data);
    if (m_search_form) {
        m_search_form->refreshChoices();
        m_search_form->modNamesChanged();
    }
}

void MainWindow::OnGameDataUpdateInstalled()
{
    m_game_data_label->show();
}

void MainWindow::OnShopWarning(const QString &message)
{
    QMessageBox::warning(this, "Acquisition Shop Manager", message);
}

void MainWindow::OnListCurrency()
{
    if (m_currency_dialog == nullptr) {
        m_currency_dialog = new CurrencyDialog(m_settings, m_currency_manager, this);
        connect(&m_currency_manager,
                &CurrencyManager::Updated,
                m_currency_dialog,
                &CurrencyDialog::Update);
    }
    m_currency_dialog->show();
    m_currency_dialog->raise();
    m_currency_dialog->activateWindow();
}

void MainWindow::OnExportCurrency()
{
    const QString file_name = QFileDialog::getSaveFileName(
        this,
        tr("Save Export file"),
        QDir::toNativeSeparators(QDir::homePath() + "/" + "acquisition_export_currency.csv"));
    if (file_name.isEmpty()) {
        return;
    }
    if (const auto exported = m_currency_manager.ExportCurrency(file_name); !exported) {
        QMessageBox::warning(this, "Acquisition", exported.error());
    }
}

#ifdef ACQ_LEGACY_IMPORT
LegacyImportContext MainWindow::MakeLegacyImportContext()
{
    return LegacyImportContext{.parent = this,
                               .buyout_manager = m_buyout_manager,
                               .stash_repo = m_stash_repo,
                               .character_repo = m_character_repo,
                               .realm = m_identity.realm(),
                               .league = m_identity.league(),
                               .data_dir = m_app_data_dir,
                               .imported = [this] { OnLegacyBuyoutsImported(); }};
}

void MainWindow::OnImportLegacyBuyouts()
{
    RecoverLegacyBuyouts(MakeLegacyImportContext());
}

void MainWindow::OnImportLegacyBuyoutPlan()
{
    ImportLegacyBuyoutPlan(MakeLegacyImportContext());
}
#endif

void MainWindow::OnLegacyBuyoutsImported()
{
    // The manager already holds the imported prices (#295); what is
    // derived from them is recomputed.
    m_items_manager.RecomputeRefreshLocks();
    m_shop.DropWaitingCapture();
    ScheduleResizeTreeColumns();
}

bool MainWindow::eventFilter(QObject *o, QEvent *e)
{
    if ((o == m_tab_bar) && (e->type() == QEvent::MouseButtonPress)) {
        QMouseEvent *mouse_event = static_cast<QMouseEvent *>(e);
        int index = m_tab_bar->tabAt(mouse_event->pos());
        if ((index >= 0) && (index < m_tab_bar->count() - 1)) {
            if (mouse_event->button() == Qt::MiddleButton) {
                OnDeleteTabClicked(index);
                return true;
            } else if (mouse_event->button() == Qt::RightButton) {
                QMenu menu;
                menu.addAction("Rename Tab", this, [this, index]() { OnRenameTabClicked(index); });
                menu.addAction("Delete Tab", this, [this, index]() { OnDeleteTabClicked(index); });
                menu.exec(QCursor::pos());
            }
        }
    }
    return QMainWindow::eventFilter(o, e);
}

void MainWindow::OnRenameTabClicked(int index)
{
    bool ok;
    QString name
        = QInputDialog::getText(this, "Rename Tab", "Rename Tab here", QLineEdit::Normal, "", &ok);

    if (ok && !name.isEmpty()) {
        m_searches[index]->RenameCaption(name);
        m_tab_bar->setTabText(index, m_searches[index]->GetCaption());
        SaveSearches();
    }
}

void MainWindow::OnDeleteTabClicked(int index)
{
    // If the user is deleting the last search, create a new
    // one to replace it, because the UI breaks without at
    // least one search.
    if (m_searches.size() == 1) {
        NewSearch();
    }

    // Delete the search.
    auto &search = m_searches[index];
    m_search_form->unbind(*search);
    if (CurrentSearch() == search.get()) {
        m_tree->ForgetSearch();
    }
    m_searches.erase(m_searches.begin() + index);

    // removeTab emits currentChanged synchronously, re-entering OnTabChange.
    // When the deleted search was current, FlushPendingSearchFormChange is a
    // no-op because CurrentSearch() is null, and the view receives its new
    // model before repaint can touch the destroyed search.
    m_tab_bar->removeTab(index);
    SaveSearches();
}

void MainWindow::OnTabRefreshed(const ItemLocation &location, const Items &items)
{
    // The Mods filter offers the names these items' lines are filed under
    // where the game data has none (#429), before anything shows them.
    m_mod_names.AddOwnTextNames(items);
    m_search_form->modNamesChanged();
    ShowEmptyListHint();
    // Every delta marks the background searches items-dirty, and their next
    // activation refilters (D3).
    for (const auto &search : m_searches) {
        if (search.get() != CurrentSearch()) {
            search->setItemsDirty(true);
        }
    }
    if (!CurrentSearch()) {
        return;
    }
    // The active search applies the delta at once: bucket-scoped row operations
    // in By-Tab (D3), the flat sorted merge in By-Item (D4).
    const auto result = m_tree->ApplyTabDelta(location, items, [this](bool model_changed) {
        OnDeltaApplied(model_changed);
    });
    if (!result.processed) {
        // Fail-safe direction: a skipped application leaves the flag dirty; the
        // next activation or the final snapshot pays.
        CurrentSearch()->setItemsDirty(true);
    }
}

void MainWindow::OnChildrenReconciled(const ItemLocation &parent,
                                      const std::vector<FetchSourceKey> &expected)
{
    // Aggregate reconciliations are deltas too (D3): background searches are
    // marked items-dirty, and the active By-Tab search applies the erase as row
    // removals scoped to the parent's bucket.
    for (const auto &search : m_searches) {
        if (search.get() != CurrentSearch()) {
            search->setItemsDirty(true);
        }
    }
    if (!CurrentSearch()) {
        return;
    }
    const auto result = m_tree->ApplyChildReconciliation(parent,
                                                         expected,
                                                         [this](bool model_changed) {
                                                             OnDeltaApplied(model_changed);
                                                         });
    if (!result.processed) {
        CurrentSearch()->setItemsDirty(true);
    }
}

void MainWindow::OnDeltaApplied(bool model_changed)
{
    // The caption renders the maintained count.
    for (size_t i = 0; i < m_searches.size(); ++i) {
        if (m_searches[i].get() == CurrentSearch()) {
            m_tab_bar->setTabText(static_cast<int>(i), CurrentSearch()->GetCaption());
            break;
        }
    }
    if (model_changed) {
        // Debounced, not immediate: per-delta width refresh is redundant for
        // most replacements and costs ~10 ms.
        ScheduleDeltaResizeTreeColumns();
    }
}

void MainWindow::SetRefreshEntriesEnabled(bool enabled)
{
    for (QAction *entry : {ui->actionFetchTabsList,
                           ui->actionRefreshCheckedTabs,
                           ui->actionRefreshAllTabs,
                           m_refresh_selected}) {
        entry->setEnabled(enabled);
    }
}

void MainWindow::OnRefreshStarted()
{
    SetRefreshEntriesEnabled(false);
}

void MainWindow::OnRefreshFinished(const RefreshOutcome &outcome)
{
    // The worker takes the next update once this event has gone out, which
    // is before anybody can choose an entry.
    SetRefreshEntriesEnabled(true);
    // The Mods filter's list is in the order of the loaded items (#541). A
    // completed refresh's final snapshot has counted them; one that failed
    // emits none, so the published items its deltas left are counted here.
    if (std::holds_alternative<FailedRefresh>(outcome)) {
        m_mod_names.CountItems(m_items_manager.items());
    }
    // Every terminal outcome closes the intent window (D3). On success the
    // final snapshot's row reconciliation has already reselected or cleared; on
    // failure, which emits no final snapshot, an item still lapsed is forgotten
    // here, so a stale intent can never survive one refresh and reselect an
    // item in a later one. The delta path keeps the current search's indexes
    // fresh, so an item the last delta did not make current again is not shown.
    m_tree->EndRefresh();
    // A price change made during the refresh waited for its end (#268). A
    // completed refresh's final snapshot has reconciled already; one that
    // ended without it reconciles now, against the published items the
    // applied deltas left, so the mark is honoured at once (or, with a
    // mouse press open on the rows, when that has ended, #639).
    if (std::exchange(m_price_reconcile_deferred, false)) {
        ReconcileAfterPriceChange();
    }
}

void MainWindow::OnSearchFormChange()
{
    // ModelViewRefresh captures expansion and scroll itself: the view is
    // showing this search's model on the form-change path.
    CurrentSearch()->SetRefreshReason(Search::RefreshReason::SearchFormChanged);
    ModelViewRefresh();
}

void MainWindow::ModelViewRefresh()
{
    ResetSearchModel(TreeViewController::LostScrollAnchor::RestoreRawScrollValue,
                     [this] { RefilterCurrentSearch(); });
}

void MainWindow::ResetSearchModel(TreeViewController::LostScrollAnchor lost_anchor,
                                  const std::function<void()> &reset)
{
    m_buyout_manager.Save();
    m_tree->ResetModel(lost_anchor, reset);
}

void MainWindow::RefilterCurrentSearch()
{
    spdlog::trace("MainWindow::RefilterCurrentSearch() activating current search");
    m_search_form->saveTo(*CurrentSearch());
    CurrentSearch()->FilterItems(m_items_manager.items());
    m_tree->ShowModel();
    // Dirtiness is decided by here: a dirty search refiltered above and the
    // indicator pass's sort supplied its keys; a clean By-Item search hydrates
    // the flat bucket's keys here, so no delta ever meets a keyless flat bucket
    // (D4 rule 1). No-op in By-Tab mode and when keys are resident.
    CurrentSearch()->HydrateFlatBucketKeys();

    ui->viewComboBox->setCurrentIndex(static_cast<int>(CurrentSearch()->GetViewMode()));

    // During a tab-switch flush the tab bar already points at the destination
    // tab while CurrentSearch() is still the outgoing search, so resolve the
    // caption's tab from the search list rather than the bar (F41).
    for (size_t i = 0; i < m_searches.size(); ++i) {
        if (m_searches[i].get() == CurrentSearch()) {
            m_tab_bar->setTabText(static_cast<int>(i), CurrentSearch()->GetCaption());
            break;
        }
    }
}

void MainWindow::ReconcileAfterPriceChange()
{
    // The mark is what coalesces: an earlier queued call, or the final
    // snapshot's reconciliation, decides every row and clears it, and a
    // later call then finds nothing to do.
    if (!CurrentSearch() || !CurrentSearch()->itemsDirty()) {
        return;
    }
    // While a mouse press is open on the rows they do not move for a price
    // (#639): the tree has this called again when the press has ended. The
    // search stays marked meanwhile.
    if (m_tree->HoldPriceReconciliation()) {
        return;
    }
    // While a refresh runs, its end decides: the final snapshot re-decides
    // every item, and a refresh that ends without one reconciles in
    // OnRefreshFinished. The search stays marked meanwhile.
    if (m_tree->refreshOpen()) {
        m_price_reconcile_deferred = true;
        return;
    }
    ReconcileWithPublishedItems();
}

void MainWindow::OnDelayedSearchFormChange()
{
    m_delayed_search_form_change.start();
}

void MainWindow::OnClearSearchForm()
{
    if (!CurrentSearch()) {
        return;
    }
    m_search_form->reset();
    // Nothing is left to apply later: not an edit that was still waiting,
    // and not the lists the reset has just set back.
    m_delayed_search_form_change.stop();
    OnSearchFormChange();
}

void MainWindow::OnTradeLink()
{
    bool ok;
    const QString link = QInputDialog::getText(this,
                                               "Import Trade Link",
                                               "Paste a search link of the trade site",
                                               QLineEdit::Normal,
                                               "",
                                               &ok);
    if (!ok || link.isEmpty()) {
        return;
    }
    const auto tell = [this](const QString &text) { TellOfLink(this, "Import Trade Link", text); };
    const auto trade_search = ReadTradeSearch(link);
    if (!trade_search) {
        tell(trade_search.error());
        return;
    }

    OpenSearch({.states = trade_search->states, .groups_off = trade_search->groups_off});

    if (!trade_search->notes.isEmpty()) {
        tell("Some of the link is left out of the new search, or is read differently:"
             + ListOfNotes(trade_search->notes));
    }
}

void MainWindow::OpenSearch(const SearchFilters &filters,
                            const QString &caption,
                            std::optional<int> tab)
{
    if (tab && ((*tab < 0) || (static_cast<size_t>(*tab) >= m_searches.size()))) {
        return;
    }
    // The tab is shown first. Either line is a change of tab as a click
    // makes it (OnTabChange), which applies an edit that still waits to the
    // tab that is left; the first does nothing where the tab is the one
    // shown.
    if (tab) {
        m_tab_bar->setCurrentIndex(*tab);
    } else {
        // A new search, made as a click on "+" makes one. Its name is
        // written on its tab with its count, below.
        m_tab_bar->setCurrentIndex(m_tab_bar->count() - 1);
        if (!caption.isEmpty()) {
            CurrentSearch()->RenameCaption(caption);
        }
    }
    // Then its filters, through the search form. An edit of this tab that
    // still waited is replaced with what it edited: the form holds the new
    // filters, and nothing is applied later.
    CurrentSearch()->setFilters(filters.states, filters.groups_off);
    m_search_form->loadFrom(*CurrentSearch());
    m_delayed_search_form_change.stop();
    OnSearchFormChange();
    SaveSearches();
}

std::expected<SearchFilters, QString> MainWindow::ReadSearchFilters(const QString &json) const
{
    if (!m_game_data) {
        return std::unexpected(NO_GAME_DATA);
    }
    return ReadFilters(json, m_filter_catalog, m_mod_names);
}

std::expected<QString, QString> MainWindow::DescribeSearchFilters() const
{
    if (!m_game_data) {
        return std::unexpected(NO_GAME_DATA);
    }
    return DescribeFilters(m_filter_catalog);
}

std::expected<TradeSearch, QString> MainWindow::ReadTradeSearch(const QString &link) const
{
    if (!m_game_data) {
        return std::unexpected(NO_GAME_DATA);
    }
    return ReadTradeLink(link, m_filter_catalog, *m_game_data);
}

std::expected<TradeLink, QString> MainWindow::TradeLinkTo(const Search &search) const
{
    if (poe::GameOfRealm(m_identity.realm()) != poe::Game::PathOfExile1) {
        return std::unexpected(NOT_THE_TRADE_SITES_GAME);
    }
    if (!m_game_data) {
        return std::unexpected(NO_GAME_DATA);
    }
    return WriteTradeLink({.states = search.filterStates(),
                           .groups_off = search.groupsOff(),
                           .notes = {},
                           .unread = {}},
                          m_filter_catalog,
                          *m_game_data,
                          m_identity.realm(),
                          m_trade_league->currentText());
}

void MainWindow::OfferTradeLeagues(const QStringList &leagues)
{
    m_trade_league->clear();
    m_trade_league->addItems(leagues);
    // A private league is on no list.
    if (!leagues.contains(m_identity.league())) {
        m_trade_league->insertItem(0, m_identity.league());
    }
    m_trade_league->setCurrentText(m_identity.league());
}

void MainWindow::OnExportTradeLink()
{
    // An edit just made is part of the search.
    FlushPendingSearchFormChange();
    const auto written = TradeLinkTo(*CurrentSearch());
    if (!written) {
        TellOfLink(this, "Export Trade Link", written.error());
        return;
    }
    QGuiApplication::clipboard()->setText(written->link);

    const QString copied = QString("The trade link for %1 is on the clipboard.")
                               .arg(m_trade_league->currentText());
    statusBar()->showMessage(copied, TRADE_LINK_COPIED_TIMEOUT_MS);
    if (!written->notes.isEmpty()) {
        TellOfLink(this,
                   "Export Trade Link",
                   copied + " Some of the search is left out of it, or is read differently there:"
                       + ListOfNotes(written->notes));
    }
}

void MainWindow::FlushPendingSearchFormChange()
{
    // A debounced form change belongs to the search that was current when the
    // edit was made. Apply it before the form is rebound, or the timer fires
    // against the wrong search and the edited one is left with stale buckets
    // and caption.
    if (CurrentSearch() && m_delayed_search_form_change.isActive()) {
        m_delayed_search_form_change.stop();
        OnSearchFormChange();
    }
}

void MainWindow::OnTabChange(int index)
{
    FlushPendingSearchFormChange();
    if (CurrentSearch()) {
        m_tree->LeaveSearch();
    }
    if (static_cast<size_t>(index) == m_searches.size()) {
        // "+" clicked
        NewSearch();
    } else {
        ActivateSearch(*m_searches[index]);
    }
    SaveSearches();
}

void MainWindow::ActivateSearch(Search &search)
{
    m_tree->ShowSearch(search, [this] {
        CurrentSearch()->SetRefreshReason(Search::RefreshReason::TabChanged);
        m_search_form->loadFrom(*CurrentSearch());
        ModelViewRefresh();
    });
}

void MainWindow::InitializeSearchForm()
{
    const FilterCallbacks callbacks{
        this,
        [this] { OnSearchFormChange(); },
        [this] { OnDelayedSearchFormChange(); },
    };
    m_search_form = std::make_unique<SearchForm>(*m_search_form_layout,
                                                 m_filter_catalog,
                                                 m_mod_names,
                                                 callbacks);
}

std::unique_ptr<Search> MainWindow::MakeSearch(const QString &caption) const
{
    return std::make_unique<Search>(m_buyout_manager,
                                    caption,
                                    m_filter_catalog,
                                    &m_items_manager.locationInventory());
}

std::vector<const Search *> MainWindow::SearchTabs() const
{
    std::vector<const Search *> tabs;
    for (const auto &search : m_searches) {
        tabs.push_back(search.get());
    }
    return tabs;
}

void MainWindow::NewSearch()
{
    // A search of an earlier session may have the next name.
    QString caption;
    do {
        caption = QString("Search %1").arg(++m_search_count);
    } while (std::ranges::any_of(m_searches, [&caption](const auto &search) {
        return search->caption() == caption;
    }));

    spdlog::trace("MainWindow::NewSearch() adding tab");
    AddSearchTab(caption);

    spdlog::trace("MainWindow::NewSearch() setting current search: {}", caption);
    auto search = MakeSearch(caption);
    Search &shown = *search;
    // Nothing is current in a new search: the outgoing search's item is
    // cleared once the reset has shown the price editor the empty
    // selection.
    m_tree->ShowSearch(shown, [this, &search] {
        CurrentSearch()->SetRefreshReason(Search::RefreshReason::TabCreated);

        // this can't be done in ctor because it'll call OnSearchFormChange slot
        // and remove all previous search data
        spdlog::trace("MainWindow::NewSearch() resetting search form and adding the search");
        m_search_form->reset();
        m_searches.push_back(std::move(search));

        spdlog::trace("MainWindow::NewSearch() triggering model view refresh");
        ModelViewRefresh();
    });
}

void MainWindow::AddSearchTab(const QString &caption)
{
    m_tab_bar->setTabText(m_tab_bar->count() - 1, caption);
    m_tab_bar->addTab("+");
}

void MainWindow::RestoreSearches()
{
    if (const auto stored = m_search_repo.load(m_identity.realm())) {
        m_unread_searches.emplace();
        for (const QString &json : *stored) {
            auto search = MakeSearch();
            // It is filtered when it is first shown.
            search->setItemsDirty(true);
            if (const auto read = ReadSearch(json, *search); !read) {
                spdlog::error("MainWindow: a stored search is not shown, and is kept: {}",
                              read.error());
                m_unread_searches->append(json);
                continue;
            }
            AddSearchTab(search->GetCaption());
            m_searches.push_back(std::move(search));
        }
    } else {
        spdlog::error("MainWindow: the searches could not be read, and none is saved: {}",
                      stored.error());
    }
    if (m_searches.empty()) {
        NewSearch();
    } else {
        ActivateSearch(*m_searches.front());
    }
}

void MainWindow::SaveSearches()
{
    if (!m_unread_searches) {
        return;
    }
    // An edit can still be waiting to be applied.
    if (CurrentSearch()) {
        m_search_form->saveTo(*CurrentSearch());
    }
    QStringList searches;
    for (const auto &search : m_searches) {
        searches.append(WriteSearch(*search));
    }
    m_search_repo.save(m_identity.realm(), searches + *m_unread_searches);
}

void MainWindow::OnImageFetched(const QString &url)
{
    ui->itemDetailsPanel->onImageFetched(url);
}

void MainWindow::UpdateCurrentBuyout()
{
    // The editor is shown the selected rows, and reads their price itself.
    ui->buyoutPanel->showTargets(SelectedPriceTargets());
}

void MainWindow::ReconcileWithPublishedItems()
{
    m_tree->ReconcileFinalSnapshot(m_items_manager.items(), [this](bool model_changed) {
        for (size_t i = 0; i < m_searches.size(); ++i) {
            if (m_searches[i].get() == CurrentSearch()) {
                m_tab_bar->setTabText(static_cast<int>(i), CurrentSearch()->GetCaption());
                break;
            }
        }
        if (model_changed) {
            ScheduleResizeTreeColumns();
        }
    });
}

// Asked when the known stash tabs and characters may have changed: at a
// snapshot, the stored items' among them, and at a delta.
void MainWindow::ShowEmptyListHint()
{
    m_empty_list_hint->setVisible(m_items_manager.locationInventory().entries().empty());
}

void MainWindow::OnItemsRefreshed(bool initial_refresh)
{
    // As a delta's (OnTabRefreshed), the snapshot's own-text names join the
    // Mods filter's list first. The manager's items are this snapshot's,
    // in the order it was given them. The list is then in the order of
    // these items (#541): the names more of them have come first. A delta
    // counts nothing; the order holds until the refresh ends, here or, for
    // one that fails, in OnRefreshFinished.
    m_mod_names.AddOwnTextNames(m_items_manager.items());
    m_search_form->modNamesChanged();
    m_mod_names.CountItems(m_items_manager.items());
    ShowEmptyListHint();
    // The snapshot mutates published state no delta expressed (deleted tabs,
    // new listings, the location rebase), so every background search is flagged
    // here and its own next activation refilters (D3), never an eager
    // background refilter here.
    for (const auto &search : m_searches) {
        if (search.get() != CurrentSearch()) {
            search->setItemsDirty(true);
        }
    }
    if (!CurrentSearch()) {
        m_tree->EndRefresh();
        return;
    }
    if (initial_refresh) {
        // Initial population (D6): nothing to preserve — this is the one
        // refresh boundary where the reset path stays legitimate.
        CurrentSearch()->SetRefreshReason(Search::RefreshReason::ItemsChanged);
        ModelViewRefresh();
        m_tree->EndRefresh();
        return;
    }

    // The active search performs one authoritative row reconciliation against
    // the post-snapshot published state (D3): row operations only, never a
    // reset (noModelResetDuringRefresh).
    ReconcileWithPublishedItems();
    // The refresh succeeded, so its intent closes (D3): the intent pass above
    // adopted an id that reappeared only in the final snapshot; one whose id is
    // absent is cleared so it cannot reselect in a later refresh.
    m_tree->EndRefresh();
}

void MainWindow::OnSetShopThreads()
{
    bool ok;
    QString thread = QInputDialog::getText(
        this,
        "Shop thread",
        "Enter thread number. You can enter multiple shops by separating them with a comma. More "
        "than one shop may be needed if you have a lot of items.",
        QLineEdit::Normal,
        m_shop.threads().join(","),
        &ok);
    // A confirmed empty input clears the threads; SkipEmptyParts keeps
    // stray commas or a blank box from storing an empty thread id (F45).
    if (ok) {
        static const auto spaces = QRegularExpression("\\s+");
        m_shop.SetThread(thread.remove(spaces).split(',', Qt::SkipEmptyParts));
    }
    UpdateShopMenu();
}

void MainWindow::OnShowPOESESSID()
{
    // The session id is a credential: a local dialog takes it, and whatever
    // was typed, away with it.
    QInputDialog dialog(this);
    dialog.setWindowTitle("Path of Exile - Session ID");
    dialog.setLabelText("POESESSID:");
    dialog.setInputMode(QInputDialog::TextInput);
    auto lineEdit = dialog.findChild<QLineEdit *>();
    if (lineEdit) {
        // Use a fixed width font for the input, and set it to be exactly
        // as wide as a POESESSID cookie.
        const QFont font = QFontDatabase::systemFont(QFontDatabase::FixedFont);
        const QFontMetrics metric(font);
        const int w = metric.horizontalAdvance("00000000000000000000000000000000");
        lineEdit->setFont(font);
        lineEdit->setMinimumWidth(w);
    }

    // Load the session_id if it exists.
    dialog.setTextValue(m_settings.sessionId.get());

    // Get the user input and set the session cookie.
    int code = dialog.exec();
    if (code == QDialog::DialogCode::Accepted) {
        const QString poesessid = dialog.textValue();
        emit SetSessionId(poesessid);
    }
}

void MainWindow::UpdateShopMenu()
{
    QString title = "Forum shop thread...";
    if (!m_shop.threads().empty()) {
        title += " [" + m_shop.threads().join(",") + "]";
    }
    ui->actionSetShopThreads->setText(title);
    ui->actionSetAutomaticallyShopUpdate->setChecked(m_shop.auto_update());
}

void MainWindow::OnUpdateAvailable(bool available)
{
    m_update_button->setVisible(available);
}

void MainWindow::OnCopyShopToClipboard()
{
    // A price still being typed is part of the shop being copied.
    ui->buyoutPanel->finishEditing();
    m_shop.CopyToClipboard();
}

void MainWindow::OnSetTabRefreshInterval()
{
    // The maximum is a day, raised to the current value if that is larger so
    // that accepting the dialog unchanged never lowers it.
    constexpr int kMaximumMinutes = 24 * 60;
    const int current = m_items_manager.AutoUpdateInterval();
    bool ok = false;
    const int interval = QInputDialog::getInt(this,
                                              "Auto refresh items",
                                              "Refresh items every X minutes",
                                              current,
                                              1,
                                              std::max(kMaximumMinutes, current),
                                              1,
                                              &ok);
    if (ok) {
        m_items_manager.SetAutoUpdateInterval(interval);
    }
}

void MainWindow::OnFetchTabsList()
{
    m_items_manager.Update(TabSelection::TabsOnly);
}

void MainWindow::OnRefreshAllTabs()
{
    m_items_manager.Update(TabSelection::All);
}

void MainWindow::OnRefreshCheckedTabs()
{
    m_items_manager.Update(TabSelection::Checked);
}

void MainWindow::OnSetAutomaticTabRefresh()
{
    m_items_manager.SetAutoUpdate(ui->actionSetAutomaticTabRefresh->isChecked());
}

void MainWindow::OnUpdateShops()
{
    // A price still being typed is part of what the user is publishing.
    ui->buyoutPanel->finishEditing();
    m_shop.SubmitShopToForum(true);
}

void MainWindow::OnShopUpdateHistory()
{
    if (m_shop_history_dialog == nullptr) {
        m_shop_history_dialog = new ShopHistoryDialog(m_shop, this);
    }
    m_shop_history_dialog->show();
    m_shop_history_dialog->raise();
    m_shop_history_dialog->activateWindow();
}

void MainWindow::OnEditShopTemplate()
{
    bool ok;
    QString text = QInputDialog::getMultiLineText(
        this,
        "Shop template",
        "Enter shop template. [items] will be replaced with the list of items you marked for sale.",
        m_shop.shop_template(),
        &ok);
    if (ok && !text.isEmpty()) {
        m_shop.SetShopTemplate(text);
    }
}

void MainWindow::OnSetAutomaticShopUpdate()
{
    m_shop.SetAutoUpdate(ui->actionSetAutomaticallyShopUpdate->isChecked());
}

void MainWindow::OnSetDarkTheme(bool toggle)
{
    if (toggle) {
        emit SetTheme("dark");
        m_settings.theme.set("dark");
    }
}

void MainWindow::OnSetLightTheme(bool toggle)
{
    if (toggle) {
        emit SetTheme("light");
        m_settings.theme.set("light");
    }
}

void MainWindow::OnSetDefaultTheme(bool toggle)
{
    if (toggle) {
        emit SetTheme("default");
        m_settings.theme.set("default");
    }
}

void MainWindow::OnSetLogging(spdlog::level::level_enum level)
{
    spdlog::set_level(level);
    const QString level_name = to_qstring(level);
    spdlog::info("Logging level set to {}", level_name);
    m_settings.logLevel.set(level_name);
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    if (m_quitting) {
        ui->buyoutPanel->finishEditing(); // a price still being typed is kept
        SaveSearches();
        event->accept();
        return;
    }

    QMessageBox msgbox(this);
    msgbox.setWindowTitle("Acquisition");
    msgbox.setText(tr("Are you sure you want to quit?"));
    msgbox.setStandardButtons(QMessageBox::No | QMessageBox::Yes);
    msgbox.setDefaultButton(QMessageBox::Yes);

    const auto button = msgbox.exec();
    if (button == QMessageBox::Yes) {
        ui->buyoutPanel->finishEditing(); // a price still being typed is kept
        SaveSearches();
        event->accept();
    } else {
        event->ignore();
    }
}

void MainWindow::OpenBackupsFolder()
{
    // Made when it is not there yet (no backup made since #292), so that
    // there is a folder to open.
    const QString folder = BackupsFolder(m_app_data_dir);
    QDir().mkpath(folder);
    if (!QDesktopServices::openUrl(QUrl::fromLocalFile(folder))) {
        spdlog::warn("MainWindow: could not open the backups folder '{}'", folder);
    }
}

void MainWindow::OfferGameArtwork(GameArtwork &game_artwork)
{
    // After a change of the artwork: what shows it is drawn again.
    const auto update = [this, artwork = &game_artwork] {
        ui->actionRemoveArtwork->setEnabled(artwork->installed());
        ui->itemDetailsPanel->redrawItem();
        ui->treeView->viewport()->update();
    };
    update();
    connect(ui->actionDownloadArtwork, &QAction::triggered, this, [this, artwork = &game_artwork] {
        const auto answer = QMessageBox::question(
            this,
            "Path of Exile artwork",
            "Download the game's own artwork for item tooltips? It is about 20 MB, and comes from "
            "ggpk.exposed, a community service that is not part of Acquisition or of Grinding Gear "
            "Games.");
        if (answer == QMessageBox::Yes) {
            ui->actionDownloadArtwork->setEnabled(false);
            // The download would put back what is removed while it runs.
            ui->actionRemoveArtwork->setEnabled(false);
            statusBar()->showMessage("Downloading the Path of Exile artwork...");
            artwork->download();
        }
    });
    connect(ui->actionRemoveArtwork, &QAction::triggered, this, [update, artwork = &game_artwork] {
        if (!artwork->remove()) {
            spdlog::warn("MainWindow: some of the Path of Exile artwork was not removed");
        }
        update();
    });
    connect(&game_artwork, &GameArtwork::finished, this, [this, update](const QString &problem) {
        ui->actionDownloadArtwork->setEnabled(true);
        statusBar()->showMessage(problem.isEmpty()
                                     ? QString("The Path of Exile artwork is installed")
                                     : "The Path of Exile artwork was not installed: " + problem,
                                 ARTWORK_RESULT_TIMEOUT_MS);
        update();
    });
}

void MainWindow::ShowBackupNotice(const QString &line)
{
    m_backup_notice->setText(line);
    m_backup_notice->show();
}
