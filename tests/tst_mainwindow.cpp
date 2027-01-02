// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz
// Decisions: M3

#include <QSignalSpy>
#include <QTest>

#include <QAbstractItemModel>
#include <QAbstractItemModelTester>
#include <QAbstractItemView>
#include <QAction>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QCompleter>
#include <QFile>
#include <QGuiApplication>
#include <QHeaderView>
#include <QInputDialog>
#include <QItemSelectionModel>
#include <QLabel>
#include <QLayout>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QProxyStyle>
#include <QPushButton>
#include <QScopeGuard>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QSqlQuery>
#include <QStandardPaths>
#include <QStatusBar>
#include <QStyle>
#include <QStyleOptionComboBox>
#include <QStyleOptionViewItem>
#include <QStyledItemDelegate>
#include <QTabBar>
#include <QTabWidget>
#include <QTimer>
#include <QToolButton>
#include <QTreeView>
#include <QWindow>

#include <chrono>
#include <memory>
#include <optional>
#include <random>

#include <spdlog/logger.h>
#include <spdlog/sinks/dist_sink.h>
#include <spdlog/spdlog.h>

#include "buyout.h"
#include "column.h"
#include "currency.h"
#include "gameartwork.h"
#include "itemconstants.h"
#include "itemsfromwire.h"
#include "logcapture.h"
#include "mainwindowfixture.h"
#include "mainwindowtestaccess.h"
#include "modelprobes.h"
#include "priceeditordriver.h"
#include "replytimeout.h"
#include "searchjson.h"
#include "testsuite.h"
#include "tradelink.h"
#include "ui/buyoutpanel.h"
#include "ui/itemdetailspanel.h"
#include "ui/itemtooltip.h"
#include "ui/itemtooltiptext.h"
#include "ui/menuchoicebutton.h"
#include "ui/uidelays.h"
#include "util/gunzip.h"
#include "util/json_readers.h"
#include "util/text.h"
#include "viewtranscript.h"

// The themes' style sheets are resources of the static qdarkstyle library,
// which main() makes available; a test does the same.
static void initThemeResources()
{
    Q_INIT_RESOURCE(darkstyle);
    Q_INIT_RESOURCE(lightstyle);
}

class MainWindowTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void cleanupTestCase();
    void fixtureConstructsOffline();
    void legacyImportPropagationRefreshesPricingState();
    void legacyImportDropsAWaitingShopCapture();
    void onlyAPriceEditThatWritesDropsAWaitingShopCapture_data();
    void onlyAPriceEditThatWritesDropsAWaitingShopCapture();
#ifdef ACQ_LEGACY_IMPORT
    // #257: nothing writes buyouts while they are not loaded.
    void legacyImportRefusedWhenBuyoutsNotLoaded();
#endif
    void startupWarnsWhenBuyoutsNotLoaded();
    void refusedPriceEditSaysSoInStatusLine();
    void savedPriceEditClearsNotSavedNotice();
    void tabChangeActivatesSelectedSearch();
    // #761: Clear, and the form's column.
    void clearEmptiesTheFiltersOfTheShownSearch();
    void aTradeLinkOpensAsANewSearch_data();
    void aTradeLinkOpensAsANewSearch();
    // #985: the function a trade link and the local control open a search by.
    void openSearchMakesATabOrReplacesTheFiltersOfOne();
    void aGroupThatIsOffFiltersNothing_data();
    void aGroupThatIsOffFiltersNothing();
    void aTradeLinkThatIsRefusedOpensNothing();
    void aTradeLinkWaitsForTheGameData();
    void theSearchIsCopiedAsATradeLink_data();
    void theSearchIsCopiedAsATradeLink();
    void whatATradeLinkLeavesOutIsSaid();
    void theLeagueOfATradeLinkIsChosen();
    void aTradeLinkIsForTheFirstGame_data();
    void aTradeLinkIsForTheFirstGame();
    void searchTabsComeBack();
    void aStoredSearchIsShownBeforeTheGameData();
    void onlyTheTabShownIsFilteredAtStart();
    void everyChangeOfTheTabsIsSaved();
    void quittingSavesAnEditStillWaiting_data();
    void quittingSavesAnEditStillWaiting();
    void aSearchThatCannotBeReadIsKept();
    void nothingIsSavedOverSearchesThatCouldNotBeAskedFor();
    void eachRealmHasItsOwnSearches();
    void openingEveryGroupKeepsTheFormsColumn_data();
    void openingEveryGroupKeepsTheFormsColumn();
    void statGroupsFitTheFormsColumn_data();
    void statGroupsFitTheFormsColumn();
    void refreshedItemsNamesJoinTheModsList();
    void modRowIsMarkedWhileNoListHasItsName();
    void modsListIsInTheOrderOfTheLoadedItems();
    void eachSearchKeepsItsOwnSelectionModel();
    void missingItemImageShowsNoImage();
    void relativeIconShowsFetchedImage();
    void itemDetailsFollowTheCurrentRow();
    void contextMenuCopiesTheItemForPathOfBuilding();
    void itemDetailsTabIsASetting();
    void itemDetailsUploadToImgur();
    void aTooltipIsShownWholeAtTheDefaultSize();
    // A snapshot flags background searches items-dirty and their own activation
    // refilters (D3), so their items are fresh (F33) exactly where the user can
    // observe it.
    void itemsRefreshDefersBackgroundSearchesToActivation();
    void pendingEditFollowsOutgoingSearch();
    void deleteTabDance();
    void currentViewStatePins();

    // Stable-identity bucketing (M2 D6) and the delta consumers: deltas apply
    // immediately to the active search in both view modes (D3/D4).
    void bucketsKeyOnStableIdDuringRefresh();
    void backgroundDeltaLeavesModelUntouched();
    void removalOnlyDeltaIntersects();
    void childReconciliationIntersectsVisibleGhosts();

    // Expansion, selection and scroll across deltas, which reset nothing, and
    // across a user's refilter, which does (D6).
    void expansionSurvivesRenameByStableKey();
    void selectionSurvivesReplacementByStableIdentity();
    void containerItemSaysWhereItIs_data();
    void containerItemSaysWhereItIs();
    void comboBoxesFitTheirEntries_data();
    void comboBoxesFitTheirEntries();
    void scrollAndCaptureSurviveUserRefilter();

    // The capture/restore half of the probe surface.
    void probeCountersTrackCaptureRestore();

    // The buyout choke point and the batching rules (D1 rule 4).
    void priceKeysFollowBuyoutEdits();
    void multiSelectionBuyoutEditReordersOnce();
    void pricingPassYieldsSingleModelUpdate();
    void notePriceFollowsTheDelta_data();
    void notePriceFollowsTheDelta();
    void pricedFilterFollowsAPriceCommit_data();
    void pricedFilterFollowsAPriceCommit();
    void pricedNoFollowsAPriceCommit();
    void pricedFilterFollowsATabPrice();
    void priceCommitReconcilesNothingWithoutThePricedFilter();
    void pricedFilterMarksBackgroundSearches();
    void pricedFilterFollowsTheGameAndAReload();
    void priceCommitKeepsTheRemainingSelection();
    void priceCommitKeepsSelectedTabHeaders();
    void priceCommitLeavesADeselectedCurrentRowDeselected();
    void priceCommitKeepsTheViewState();
    void priceCommitWithoutMembershipChangeMovesNoRow();
    void priceCommitsCoalesceIntoOneReconciliation();
    void priceCommitDuringARefreshWaitsForItsEnd();
    void snapshotPricingSequenceEmitsOneModelBatch();
    void priceCellsRepaintUnderAnySortColumn();
    void buyoutRepaintCoversEveryVisibleOccurrence();

    // Deferred sorting (D2: per-bucket flags, the full transition table) and
    // the invalidation contract (D1).
    void collapsedBucketsDeferSorting();
    void restoredExpansionSortsRestoredBucketsOnly();
    void filteredSearchSortsAllVisibleBuckets();
    void sortedOrderSurvivesCollapse();
    void directionFlipSortsExpandedBucketOnce();
    void sortColumnSwitchResortsVisibleBucketsOnly();
    void reactivatedCleanSearchSortsNothing();
    void buyoutReorderScopedToAffectedMaterializedBuckets();

    // The rows of the tree are one height, so that a layout measures one of
    // them.
    void aSortMeasuresNoMoreCellsForMoreRows();
    void noRowIsShorterThanACellOfItAsks_data();
    void noRowIsShorterThanACellOfItAsks();

    // Bucket-scoped delta operations, the metadata half, the dirty flag, and
    // the selection intent (D3).
    void unrelatedDeltaLeavesOtherBucketsUntouched();
    void deltaReplacesExactlyItsSourceRows();
    void childDeltaPreservesSiblingSourcesInParentBucket();
    void emptyDeltaEmptiesBucketWithoutRemovingIt();
    void deltaUpdatesVisibleIndexesIncrementally();
    void bucketRepositionsByMoveOnMetadataDelta();
    void metadataDeltaAppliesWithoutItemIntersection();
    void collapsedInvalidBucketResortsOnReexpand();
    void staleOrderNeverSurvivesDelta();
    void selectionIntentSurvivesCrossTabMoveAcrossDeltas();
    void selectionIntentClearsOnTerminalFailure();
    void appliedDeltasLeaveActiveSearchClean();

    void filteredSearchDropsEmptiedBucket();
    void metadataDeltaRefreshesSelectedPresentation();

    // The flat bucket under deltas, and its eager activation (D4).
    void byItemMergeMatchesFullSort();
    void byItemTabPriceReordersItemsArrivedByDelta();
    void byItemRemovalOnlyDeltaErasesInPlace();
    void byItemSelectionSurvivesMerge();
    void byItemActivationDecidesDirtinessFirst();
    void modeSwitchRendersAppliedDeltas();
    // The buyout repaint is scoped to affected runs.
    void buyoutRepaintScopesToAffectedRuns();
    // The flat replace under the Qt model tester.
    void byItemReplaceSatisfiesModelTester();

    // The final row reconciliation (D3): the probes show that no reset ran and
    // that the reconciliation was entered.
    void noModelResetDuringRefresh();
    void finalReconciliationRemovesDeletedTabs();
    void finalReconciliationInsertsNewlyListedEmptyTabs();
    void modelTesterPassesUnderDeltaStorm();

    // The delta-path column resize is a non-resetting debounce.
    void deltaResizeDebounceCoalescesBurst();

    // UI papercuts (November 2026).
    void refreshIntervalDialogEditsCurrentValue();
    void refreshIntervalDialogCancelChangesNothing();
    void refreshIntervalBelowAMinuteIsTheDefault_data();
    void refreshIntervalBelowAMinuteIsTheDefault();
    void sessionIdDialogLeavesNothingBehind();
    void rateLimitButtonReturnsToItsLabelAfterAPause();
    void activeThemeStaysCheckedWhenClicked();
    void activeLoggingLevelStaysCheckedWhenClicked();
    void priceBoxIgnoresTextThatIsNotAPrice_data();
    void priceBoxIgnoresTextThatIsNotAPrice();
    void priceBoxAcceptsDecimalPointOrComma_data();
    void priceBoxAcceptsDecimalPointOrComma();
    void removedSelectionResetsPriceEditor();
    void byItemHeaderIsNotPriceable();
    void priceEditSkipsGamePricedRows();
    void typedPriceCommitsOnceToMultiSelection();
    void clickOnAnotherRowCommitsToTheRowsTypedFor();
    void gamePricedRowsLeftAloneAreNamedInStatusLine();
    void refreshOfSelectedItemsTabKeepsTypedPrice();
    void renameOfSelectedTabKeepsTypedPrice();
    void searchTabClickCommitsToTheRowsTypedFor();
    void newSearchClickCommitsToTheRowsTypedFor();
    void viewModeSwitchCommitsToTheRowsTypedFor();
    void closingTheSearchCommitsToTheRowsTypedFor();
    void theArtworkIsNotRemovedWhileItDownloads();
    void refreshRunsNoCommitWhileTyping();
    void typedPriceForGoneRowSaysSo();
    void refreshKeepingMultiSelectionLeavesTypedPricePending();
    void finalSnapshotKeepingMultiSelectionLeavesTypedPricePending();
    void refreshReselectingDeselectedRowPricesTheTypedRows();
    void refilterWhileTypingPricesTheTypedRow();
    void typedValueThenCurrencyCommitsOnceAcrossEventLoop();
    void invalidTextOnEnterSaysWhy();
    void invalidTextOnTargetChangeSaysWhy();
    void clickFromTabToItemShowsTheCommittedPrice();
    void refreshRemovingOneSelectedRowCommitsToTheTypedRows();
    void theCurrencyLastUsedReplacesNoCurrencyOfARefreshedRow();
    void rowsNoLongerThereAreSaidWhenTheRestLacksAField();
    void deselectedCurrentRowIsNotShown();
    void emptySelectionDisablesTheEditor();
    void numberWithoutCurrencySaysSo();
    void typeChoiceSurvivesARefresh();
    void noPriceAndIgnoreStoreNoCurrencyAndNoAmount_data();
    void noPriceAndIgnoreStoreNoCurrencyAndNoAmount();
    void noPriceStoredWithAnAmountIsStillRead();
    void currencyChoiceOverTwoPricedRowsKeepsEachAmount_data();
    void currencyChoiceOverTwoPricedRowsKeepsEachAmount();
    void aRowThatLacksAFieldIsSkippedAndSaid();
    void aRowPricedInTheGameStaysOutOfWhatTheEditorShows();
    void twoCopiesOfAMovedItemAreNotPricedByTheOrderOfTheRows_data();
    void twoCopiesOfAMovedItemAreNotPricedByTheOrderOfTheRows();
    void whatIsTypedForOneCopyIsNotCarriedToTheOther();
    void aPriceForACopyARefreshRemovedIsNotWrittenToTheOther();
    void theRowsOfAnItemInTwoChildrenOfOneTabAreTwoTargets();
    void anAmountEnteredOverTwoNearlyEqualOnesIsStoredForBoth();
    void priceButtonsHaveRoomForEveryText_data();
    void priceButtonsHaveRoomForEveryText();
    void priceReadersInTheWindow();
    void byItemViewResortsOnTabPrice();
    void headerSelectionSurvivesItemDetailsTimer();
    void byItemHeaderSelectionWritesNoRefreshState();
    void refreshSelectedWithoutTabsStartsNoUpdate();
    void multiSelectionSurvivesDeltaToItsTab();
    void multiSelectionAcrossTabsSurvivesDeltas();
    void multiSelectionKeepsSelectedHeaders();
    void moverLosesSelectionWhicheverDeltaComesFirst_data();
    void moverLosesSelectionWhicheverDeltaComesFirst();
    void currentMoverFollowsWithoutCollapsingSelection_data();
    void currentMoverFollowsWithoutCollapsingSelection();
    void emptySpaceClickIsNotUndoneByALaterDelta();
    void userInputWhileCurrentItemIsAway_data();
    void userInputWhileCurrentItemIsAway();
    void readoptionUsesSelectionAtTheLatestLapse();
    void byItemMoverArrivingFirstLosesSelection();
    void deltaElsewhereLeavesUnselectedCurrentRowUnselected();
    void deltaWorkIgnoresSelectionInOtherTabs();
    void byItemMultiSelectionSurvivesDelta();
    void currentItemLeavingKeepsOtherSelectedRows();

    // #298: what a model reset under the tree keeps, before the tree's
    // behaviour moves out of the window.
    void searchSwitchKeepsTheSelection_data();
    void searchSwitchKeepsTheSelection();
    void refilterCarriesOnlyTheCurrentRow_data();
    void refilterCarriesOnlyTheCurrentRow();
    void refilterReselectsADeselectedCurrentRow();
    void pickingTheShownViewModeChangesNothing();
    void searchSwitchKeepsEachSearchsViewSettings();
    void viewModeSwitchKeepsTheCurrentItem();
    void viewModeSwitchKeepsARowScrolledSideways();
    void viewModeSwitchDropsACurrentTabHeader();
    void viewModeSwitchCarriesOnlyTheCurrentRow_data();
    void viewModeSwitchCarriesOnlyTheCurrentRow();
    void currentRowFollowsAMoveAfterAReset_data();
    void currentRowFollowsAMoveAfterAReset();
    void refilterHidingTheTopRowsTabRestoresTheRawScrollValue();
    void returningToASearchDrawsItsItemOnce();
    void resetKeepingTheCurrentItemDoesNotDrawItAgain();
    // #298: what is current is one state, and the details pane is drawn
    // from it, at once or once the selection settles.
    void detailsPaneShowsWhatIsCurrent_data();
    void detailsPaneShowsWhatIsCurrent();
    // #298: while the window moves rows, the view's current-row and
    // selection signals are not the user's.
    void viewSignalsWhileRowsMoveAreIgnored_data();
    void viewSignalsWhileRowsMoveAreIgnored();
    // #639: while a mouse press is open on the tree's rows, a price change
    // moves no row; what it asks of the rows is done when the press has
    // ended.
    void rowPressedAfterTypingAPriceStaysUnderThePointer_data();
    void rowPressedAfterTypingAPriceStaysUnderThePointer();
    void rowsAreNotHeldPastAPressThatLosesTheFocus();
    void pressOnTheRowsStartsNoDrag();
    void refreshDeltaIsAppliedWhileAPressIsOpen();
    void rowPressedAfterTypingATabPriceStaysUnderThePointer();
    void priceReconciliationWaitsForThePressAndTheRefresh_data();
    void priceReconciliationWaitsForThePressAndTheRefresh();

private:
    std::shared_ptr<spdlog::logger> m_main_logger;
    std::shared_ptr<spdlog::sinks::dist_sink_mt> m_sink_hub;
};

static std::shared_ptr<Item> makeMainWindowItem(const QString &id,
                                                const QString &name,
                                                const QString &typeLine,
                                                const ItemLocation &location)
{
    const QByteArray json = QString(R"json({
        "baseType": "%3",
        "frameType": 2,
        "frameTypeId": "Rare",
        "h": 1,
        "icon": "https://web.poecdn.com/image/test.png",
        "id": "%1",
        "identified": true,
        "ilvl": 1,
        "name": "%2",
        "typeLine": "%3",
        "verified": false,
        "w": 1,
        "x": 0,
        "y": 0
    })json")
                                .arg(id, name, typeLine)
                                .toUtf8();
    return std::make_shared<Item>(
        makeTestItem(*mainWindowTestGameData(), json.constData(), location));
}

static std::shared_ptr<Item> makeMainWindowItemWithNote(const QString &id,
                                                        const QString &name,
                                                        const QString &typeLine,
                                                        const ItemLocation &location,
                                                        const QString &note)
{
    const QByteArray json = QString(R"json({
        "baseType": "%3",
        "frameType": 2,
        "frameTypeId": "Rare",
        "h": 1,
        "icon": "https://web.poecdn.com/image/test.png",
        "id": "%1",
        "identified": true,
        "ilvl": 1,
        "name": "%2",
        "note": "%4",
        "typeLine": "%3",
        "verified": false,
        "w": 1,
        "x": 0,
        "y": 0
    })json")
                                .arg(id, name, typeLine, note)
                                .toUtf8();
    return std::make_shared<Item>(
        makeTestItem(*mainWindowTestGameData(), json.constData(), location));
}

// The dataChanged emissions a spy saw, less the checkbox repaints: a price
// that locks its tab for refresh (#148) also repaints the check states.
static QList<QList<QVariant>> priceRepaints(const QSignalSpy &spy)
{
    QList<QList<QVariant>> repaints;
    for (const auto &arguments : spy) {
        if (arguments.at(2).value<QList<int>>() != QList<int>{Qt::CheckStateRole}) {
            repaints.append(arguments);
        }
    }
    return repaints;
}

static QTabBar *findSearchTabs(MainWindow &window)
{
    for (auto *tabs : window.findChildren<QTabBar *>()) {
        if ((tabs->count() > 0) && (tabs->tabText(tabs->count() - 1) == "+")) {
            return tabs;
        }
    }
    return nullptr;
}

static QLineEdit *findNameFilter(MainWindow &window)
{
    for (auto *label : window.findChildren<QLabel *>()) {
        if (label->text() != "Name") {
            continue;
        }
        auto *group = label->parentWidget();
        if (!group) {
            continue;
        }
        const auto edits = group->findChildren<QLineEdit *>();
        if (!edits.isEmpty()) {
            return edits.front();
        }
    }
    return nullptr;
}

static QStringList visibleItemNames(const QTreeView &view)
{
    const QAbstractItemModel *model = view.model();
    if (!model) {
        qFatal("visibleItemNames: the tree view has no model");
    }

    QStringList names;
    for (int bucketRow = 0; bucketRow < model->rowCount(); ++bucketRow) {
        const QModelIndex bucket = model->index(bucketRow, 0);
        for (int itemRow = 0; itemRow < model->rowCount(bucket); ++itemRow) {
            names.append(model->index(itemRow, 0, bucket).data().toString());
        }
    }
    return names;
}

static QModelIndex findBucket(const QAbstractItemModel &model, const QString &header)
{
    for (int row = 0; row < model.rowCount(); ++row) {
        const QModelIndex bucket = model.index(row, 0);
        if (bucket.data().toString().startsWith(header)) {
            return bucket;
        }
    }
    return QModelIndex();
}

static QStringList bucketItemNames(const QAbstractItemModel &model, const QModelIndex &bucket)
{
    QStringList names;
    for (int row = 0; row < model.rowCount(bucket); ++row) {
        names.append(model.index(row, 0, bucket).data().toString());
    }
    return names;
}

static QModelIndex findItemRow(const QAbstractItemModel &model,
                               const QModelIndex &bucket,
                               const QString &name)
{
    for (int row = 0; row < model.rowCount(bucket); ++row) {
        const QModelIndex index = model.index(row, 0, bucket);
        if (index.data().toString() == name) {
            return index;
        }
    }
    return QModelIndex();
}

// Drives the view-mode combo the way a user would, so that the By-Item pins
// exercise the flat bucket (D4) through the real mode-switch entry.
static void switchToByItemView(MainWindowFixture &fixture)
{
    auto *viewCombo = fixture.window->findChild<QComboBox *>("viewComboBox");
    if (!viewCombo) {
        qFatal("switchToByItemView: viewComboBox not found");
    }
    viewCombo->setCurrentIndex(1);
    emit viewCombo->activated(1);
}

// One price entered for whatever the tree's selection model holds, as a
// user enters it (enterPrice): the fields the editor does not show already,
// and Enter. For rows with no price, and for a type that asks no amount,
// that is one buyout command (D1).
static void applyBuyoutCommand(MainWindowFixture &fixture,
                               Buyout::BuyoutType type,
                               Currency currency,
                               const QString &value)
{
    enterPrice(*fixture.window, type, currency.asTag(), value);
}

// The list of the search form's Priced filter, found beside its caption.
static QComboBox *pricedList(MainWindowFixture &fixture)
{
    for (auto *label : fixture.window->findChildren<QLabel *>()) {
        if ((label->text() == "Priced") && label->parentWidget()) {
            if (auto *box = label->parentWidget()->findChild<QComboBox *>()) {
                return box;
            }
        }
    }
    return nullptr;
}

// Picks an entry of a list as the user does, which tells the form.
static void pick(QComboBox &list, const QString &entry)
{
    list.setCurrentText(entry);
    emit list.activated(list.currentIndex());
}

void MainWindowTest::initTestCase()
{
    QStandardPaths::setTestModeEnabled(true);
    // LogPanel attaches its sinks through the dist-sink hub that
    // logging::init installs on the main logger (F42), so the test logger
    // needs one too.
    m_main_logger = std::make_shared<spdlog::logger>("main");
    m_sink_hub = std::make_shared<spdlog::sinks::dist_sink_mt>();
    m_main_logger->sinks().push_back(m_sink_hub);
    spdlog::register_logger(m_main_logger);
}

void MainWindowTest::cleanupTestCase()
{
    QCOMPARE(static_cast<int>(m_sink_hub->sinks().size()), 0);
    spdlog::drop("main");
    m_sink_hub.reset();
    m_main_logger.reset();
}

void MainWindowTest::fixtureConstructsOffline()
{
    QCOMPARE(static_cast<int>(m_sink_hub->sinks().size()), 0);
    {
        MainWindowFixture fixture;
        QVERIFY(fixture.window);
        const auto *buyouts_menu = fixture.window->findChild<QMenu *>("menuBuyouts");
        QVERIFY(buyouts_menu);
#ifdef ACQ_LEGACY_IMPORT
        QVERIFY(buyouts_menu->menuAction()->isVisible());
        const auto *import_action = fixture.window->findChild<QAction *>(
            "actionImportLegacyBuyouts");
        QVERIFY(import_action);
        QCOMPARE(import_action->text(), QString("Recover legacy buyouts…"));
        const auto *plan_action = fixture.window->findChild<QAction *>(
            "actionImportLegacyBuyoutPlan");
        QVERIFY(plan_action);
        QCOMPARE(plan_action->text(), QString("Import buyout plan…"));
#else
        // Its only actions are the legacy imports, which this build leaves
        // out (#302).
        QVERIFY(!buyouts_menu->menuAction()->isVisible());
#endif
        QCOMPARE(static_cast<int>(m_sink_hub->sinks().size()), 2);
    }
    QCOMPARE(static_cast<int>(m_sink_hub->sinks().size()), 0);
}

void MainWindowTest::legacyImportPropagationRefreshesPricingState()
{
    MainWindowFixture fixture;
    const ItemLocation tab = makeTestStashLocation("priced-tab", "Priced", 0);
    const auto item = std::make_shared<Item>(makeTestItem(*mainWindowTestGameData(),
                                                          R"json({
        "verified":true,"w":1,"h":1,"icon":"","id":"propagated-item",
        "name":"","typeLine":"Test Sword","baseType":"Test Sword",
        "identified":true,"ilvl":1,"x":0,"y":0
    })json",
                                                          tab));
    Items items;
    items.push_back(item);
    fixture.itemsManager->onItemsRefreshed(items, {tab}, false);

    int change_count = 0;
    std::set<QString> changed_tabs;
    connect(fixture.buyoutFixture.manager.get(),
            &BuyoutManager::buyoutsChanged,
            this,
            [&](const BuyoutChangeSet &changes) {
                ++change_count;
                changed_tabs = changes.tab_ids;
            });

    // The import writes through the manager and the window follows up, in
    // the one batch the import flow holds (#295).
    {
        const BuyoutBatch batch(*fixture.buyoutFixture.manager);
        const LocationBuyoutWrite write{.buyout = makeChaosBuyout(12.0),
                                        .location_id = tab.id(),
                                        .location_type = tab.type(),
                                        .allow_manual_overwrite = false};
        QCOMPARE(fixture.buyoutFixture.manager->importBuyouts({}, {write}).status,
                 BuyoutImportResult::Status::Imported);
        MainWindowTestAccess(*fixture.window).onLegacyBuyoutsImported();
        QCOMPARE(change_count, 0);
    }

    QCOMPARE(change_count, 1);
    QCOMPARE(changed_tabs, std::set<QString>{tab.id()});
    QCOMPARE(fixture.buyoutFixture.manager->getTab(tab).value, 12.0);
    const Buyout propagated = fixture.buyoutFixture.manager->effective(*item).buyout;
    QCOMPARE(propagated.value, 12.0);
    QVERIFY(propagated.inherited);
    QVERIFY(fixture.buyoutFixture.manager->getRefreshLocked(tab));
}

// The import changes what the shop would post, so it drops an automatic
// capture waiting behind a running submission: drained, that capture would
// post the prices from before the import.
void MainWindowTest::legacyImportDropsAWaitingShopCapture()
{
    MainWindowFixture fixture(MainWindowFixture::Network::Fake);
    auto &limiter = static_cast<FakeRateLimiter &>(*fixture.rateLimiter);
    auto &network = static_cast<FakeNetworkManager &>(*fixture.networkManager);
    const auto drain = [] {
        for (int i = 0; i < 20; ++i) {
            QCoreApplication::processEvents();
            QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        }
    };
    const auto forumPage = [](const char *name) {
        QFile file(QFINDTESTDATA(QString("fixtures/forum/") + name));
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    };
    fixture.settings->setValue("session_id", "fake-poesessid");
    fixture.shop->setThread({"3445874"});
    fixture.shop->setAutoUpdate(true);
    const auto item = std::make_shared<Item>(makeTestItem("import-capture"));
    fixture.itemsManager->onItemsRefreshed({item}, {item->location()}, false);
    QVERIFY(fixture.buyoutFixture.manager->set(*item, makeChaosBuyout(1)));

    // An automatic submission goes active, and a second clean refresh's
    // capture waits behind it.
    fixture.shop->onRefreshFinished(RefreshOutcome{CompletedRefresh{}});
    QCOMPARE(limiter.futureCount(), size_t(1));
    QVERIFY(fixture.buyoutFixture.manager->set(*item, makeChaosBuyout(2)));
    fixture.shop->onRefreshFinished(RefreshOutcome{CompletedRefresh{}});
    QCOMPARE(limiter.futureCount(), size_t(1));

    MainWindowTestAccess(*fixture.window).onLegacyBuyoutsImported();

    // The running submission completes; nothing was waiting behind it.
    limiter.resolve(0, R"({"tabs":[{"n":"Test Tab","i":0,"id":"stash00001"}]})");
    drain();
    QCOMPARE(network.count(), 1);
    network.sent(0).reply->finish({}, 200, QNetworkReply::NoError, forumPage("edit-thread.html"));
    drain();
    // The shop posts after a pause, on the fixture's clock.
    QCOMPARE(network.count(), 1);
    fixture.shopScheduler.advanceBy(std::chrono::seconds{1});
    drain();
    QCOMPARE(network.count(), 2);
    network.sent(1).reply->finish({},
                                  200,
                                  QNetworkReply::NoError,
                                  forumPage("after-edit-thread.html"));
    drain();
    QCOMPARE(limiter.futureCount(), size_t(1));
}

// A price edit changes what the shop would post, and drops a capture
// waiting behind a running submission, when it writes a price. One that
// writes nothing (here the two rows of one item, which are left alone)
// leaves the capture: it is a newer clean refresh, and nothing the user did
// has made it old.
void MainWindowTest::onlyAPriceEditThatWritesDropsAWaitingShopCapture_data()
{
    QTest::addColumn<bool>("writes");
    QTest::newRow("two rows of one item: nothing is written") << false;
    QTest::newRow("one row: its price is written") << true;
}

void MainWindowTest::onlyAPriceEditThatWritesDropsAWaitingShopCapture()
{
    QFETCH(bool, writes);
    MainWindowFixture fixture(MainWindowFixture::Network::Fake);
    auto &limiter = static_cast<FakeRateLimiter &>(*fixture.rateLimiter);
    auto &network = static_cast<FakeNetworkManager &>(*fixture.networkManager);
    const auto drain = [] {
        for (int i = 0; i < 20; ++i) {
            QCoreApplication::processEvents();
            QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        }
    };
    const auto forumPage = [](const char *name) {
        QFile file(QFINDTESTDATA(QString("fixtures/forum/") + name));
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    };
    fixture.settings->setValue("session_id", "fake-poesessid");
    fixture.shop->setThread({"3445874"});
    fixture.shop->setAutoUpdate(true);
    const std::shared_ptr<Item> item = std::make_shared<Item>(makeTestItem("edit-capture"));
    const ItemLocation from = makeTestStashLocation("stash-aaaa", "Alpha", 1);
    const ItemLocation to = makeTestStashLocation("stash-bbbb", "Beta", 2);
    const auto in_from = makeMainWindowItem("item-x", "Mover", "Sword", from);
    const auto in_to = makeMainWindowItem("item-x", "Mover", "Sword", to);
    fixture.itemsManager->onItemsRefreshed({item, in_from, in_to},
                                           {item->location(), from, to},
                                           false);
    auto &manager = *fixture.buyoutFixture.manager;
    QVERIFY(manager.set(*item, makeChaosBuyout(1)));

    // An automatic submission goes active, and a second clean refresh's
    // capture waits behind it.
    fixture.shop->onRefreshFinished(RefreshOutcome{CompletedRefresh{}});
    QCOMPARE(limiter.futureCount(), size_t(1));
    QVERIFY(manager.set(*item, makeChaosBuyout(2)));
    fixture.shop->onRefreshFinished(RefreshOutcome{CompletedRefresh{}});
    QCOMPARE(limiter.futureCount(), size_t(1));

    PriceTargets targets;
    if (writes) {
        targets.rows = {PriceTarget::forItem(item)};
    } else {
        targets.rows = {PriceTarget::forItem(in_from), PriceTarget::forItem(in_to)};
    }
    const ApplyBuyoutResult result = fixture.window->onBuyoutCommitted(targets, makeChaosEdit(7.0));
    QCOMPARE(result.applied, writes ? 1 : 0);
    QCOMPARE(result.copies, writes ? 0 : 2);

    // The running submission completes. The capture that waited behind it
    // is posted next, unless the edit wrote a price.
    limiter.resolve(0, R"({"tabs":[{"n":"Test Tab","i":0,"id":"stash00001"}]})");
    drain();
    QCOMPARE(network.count(), 1);
    network.sent(0).reply->finish({}, 200, QNetworkReply::NoError, forumPage("edit-thread.html"));
    drain();
    // The shop posts after a pause, on the fixture's clock.
    QCOMPARE(network.count(), 1);
    fixture.shopScheduler.advanceBy(std::chrono::seconds{1});
    drain();
    QCOMPARE(network.count(), 2);
    network.sent(1).reply->finish({},
                                  200,
                                  QNetworkReply::NoError,
                                  forumPage("after-edit-thread.html"));
    drain();
    QCOMPARE(limiter.futureCount(), size_t(writes ? 1 : 2));
}

// Leaves the fixture's manager in the state a failed item read leaves it
// in at start-up (#257): the reload runs with the item table hidden.
static void unloadBuyouts(MainWindowFixture &fixture)
{
    QSqlQuery q(*fixture.buyoutFixture.db);
    QVERIFY(q.exec("ALTER TABLE item_buyouts RENAME TO item_buyouts_hidden"));
    fixture.buyoutFixture.manager->reloadBuyouts();
    QVERIFY(q.exec("ALTER TABLE item_buyouts_hidden RENAME TO item_buyouts"));
    QVERIFY(!fixture.buyoutFixture.manager->buyoutsLoaded());
}

#ifdef ACQ_LEGACY_IMPORT
// The text of the next modal message box, which is then closed.
static void closeNextMessageBox(QString &text)
{
    QTimer::singleShot(0, [&text] {
        auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
        if (box) {
            text = box->text();
            box->done(QMessageBox::Cancel);
        }
    });
}

// #257: both import actions write buyouts, so with the buyouts not
// loaded they refuse before asking for a file.
void MainWindowTest::legacyImportRefusedWhenBuyoutsNotLoaded()
{
    MainWindowFixture fixture;
    unloadBuyouts(fixture);

    for (const char *name : {"actionImportLegacyBuyouts", "actionImportLegacyBuyoutPlan"}) {
        auto *action = fixture.window->findChild<QAction *>(name);
        QVERIFY2(action, name);
        QString text;
        closeNextMessageBox(text);
        action->trigger();
        QVERIFY2(text.contains("cannot save prices in this session"), qPrintable(text));
    }
}
#endif

// #257: a session that starts without its prices says so once, with the
// log's location, instead of leaving the user to find out from the shop.
void MainWindowTest::startupWarnsWhenBuyoutsNotLoaded()
{
    MainWindowFixture fixture;
    QCoreApplication::processEvents();
    QVERIFY(fixture.window->findChildren<QMessageBox *>().isEmpty());

    unloadBuyouts(fixture);
    MainWindow window(*fixture.appSettings,
                      fixture.identity,
                      *fixture.networkManager,
                      *fixture.rateLimiter,
                      *fixture.itemsManager,
                      *fixture.buyoutFixture.manager,
                      *fixture.stashRepo,
                      *fixture.characterRepo,
                      *fixture.searchRepo,
                      *fixture.currencyManager,
                      *fixture.shop,
                      *fixture.imageCache,
                      QDir(fixture.tempDir.path()));
    QCoreApplication::processEvents();

    const auto boxes = window.findChildren<QMessageBox *>();
    QCOMPARE(boxes.size(), 1);
    // True however buyoutsLoaded() became false: a store written by a newer
    // build loads and shows its prices, it only cannot be written.
    QVERIFY2(boxes.front()->text().contains("cannot save prices in this session"),
             qPrintable(boxes.front()->text()));
    QVERIFY(!boxes.front()->text().contains("could not load"));
    const QString log_path = QDir::toNativeSeparators(
        QDir(fixture.tempDir.path()).filePath("log.txt"));
    QVERIFY2(boxes.front()->informativeText().contains(log_path),
             qPrintable(boxes.front()->informativeText()));
}

// One item in one tab, refreshed and selected in the tree.
static void selectOneItem(MainWindowFixture &fixture)
{
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    QVERIFY(tree);
    const ItemLocation tab = makeTestStashLocation("stash-257", "Dump", 0);
    fixture.itemsManager->onItemsRefreshed({makeMainWindowItem("item-257", "Alpha", "Sword", tab)},
                                           {tab},
                                           false);
    auto *model = tree->model();
    const QModelIndex bucket = findBucket(*model, tab.getHeader());
    QVERIFY(bucket.isValid());
    tree->expand(bucket);
    tree->selectionModel()->setCurrentIndex(findItemRow(*model, bucket, "Alpha Sword"),
                                            QItemSelectionModel::ClearAndSelect
                                                | QItemSelectionModel::Rows);
}

// Everything the status bar shows or holds: its temporary message and the
// text of its labels.
static QString statusText(MainWindowFixture &fixture)
{
    QStringList texts{fixture.window->statusBar()->currentMessage()};
    for (const QLabel *label : fixture.window->statusBar()->findChildren<QLabel *>()) {
        texts.append(label->text());
    }
    return texts.join('|');
}

// #257: a price edit the manager refused must not look as if it worked.
// The refusal itself is logged only at debug level, so the notice names
// the session-wide cause instead of pointing at the log.
void MainWindowTest::refusedPriceEditSaysSoInStatusLine()
{
    MainWindowFixture fixture;
    selectOneItem(fixture);

    unloadBuyouts(fixture);
    applyBuyoutCommand(fixture, Buyout::BUYOUT_TYPE_BUYOUT, Currency::CURRENCY_CHAOS_ORB, "7");

    const QString status = statusText(fixture);
    QVERIFY2(status.contains("Price not saved"), qPrintable(status));
    QVERIFY2(status.contains("cannot be saved in this session"), qPrintable(status));
    QVERIFY2(!status.contains("log file"), qPrintable(status));
    QVERIFY(!fixture.buyoutFixture.repo->loadItemBuyouts().value().contains("item-257"));
}

// #257: after a save the database rejected (the repo logs it as an error),
// the next edit that is saved clears the notice.
void MainWindowTest::savedPriceEditClearsNotSavedNotice()
{
    MainWindowFixture fixture;
    selectOneItem(fixture);

    QSqlQuery q(*fixture.buyoutFixture.db);
    QVERIFY(q.exec("CREATE TRIGGER block_item_insert BEFORE INSERT ON item_buyouts "
                   "BEGIN SELECT RAISE(FAIL, 'test: insert blocked'); END"));
    applyBuyoutCommand(fixture, Buyout::BUYOUT_TYPE_BUYOUT, Currency::CURRENCY_CHAOS_ORB, "7");
    QString status = statusText(fixture);
    QVERIFY2(status.contains("Price not saved"), qPrintable(status));
    QVERIFY2(status.contains("log file"), qPrintable(status));

    QVERIFY(q.exec("DROP TRIGGER block_item_insert"));
    applyBuyoutCommand(fixture, Buyout::BUYOUT_TYPE_BUYOUT, Currency::CURRENCY_CHAOS_ORB, "8");
    status = statusText(fixture);
    QVERIFY2(!status.contains("Price not saved"), qPrintable(status));
    QCOMPARE(fixture.buyoutFixture.repo->loadItemBuyouts().value().at("item-257").value, 8.0);
}

void MainWindowTest::tabChangeActivatesSelectedSearch()
{
    MainWindowFixture fixture;
    auto *tabs = findSearchTabs(*fixture.window);
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    auto *name = findNameFilter(*fixture.window);
    QVERIFY(tabs);
    QVERIFY(tree);
    QVERIFY(name);
    QCOMPARE(tabs->currentIndex(), 0);
    QSignalSpy nameEdited(name, &QLineEdit::textEdited);

    const ItemLocation alphaTab = makeTestStashLocation("stash-alpha", "Alpha Tab", 0);
    const ItemLocation betaTab = makeTestStashLocation("stash-beta", "Beta Tab", 1);
    Items items;
    items.push_back(makeMainWindowItem("alpha-item", "Alpha", "Sword", alphaTab));
    items.push_back(makeMainWindowItem("beta-item", "Beta", "Shield", betaTab));
    fixture.itemsManager->onItemsRefreshed(items, {alphaTab, betaTab}, false);

    name->setFocus();
    QTest::keyClicks(name, "alpha");
    QCOMPARE(name->text(), "alpha");
    QCOMPARE(nameEdited.count(), 5);
    // The tab switch deterministically flushes the debounced edit before the
    // form is rebound to Search 2, and the flushed caption lands on the
    // outgoing search's own tab (F41).
    tabs->setCurrentIndex(1);
    QCOMPARE(tabs->tabText(0), "Search 1 [1]");
    QCOMPARE(tabs->tabText(1), "Search 2 [2]");

    QTest::keyClicks(name, "beta");
    tabs->setCurrentIndex(0);
    QCOMPARE(tabs->tabText(0), "Search 1 [1]");
    QCOMPARE(name->text(), "alpha");
    QCOMPARE(visibleItemNames(*tree), QStringList({"Alpha Sword"}));

    tabs->setCurrentIndex(1);
    QCOMPARE(tabs->tabText(1), "Search 2 [1]");
    QCOMPARE(name->text(), "beta");
    QCOMPARE(visibleItemNames(*tree), QStringList({"Beta Shield"}));
}

// #761: Clear empties every filter of the search that is shown and filters it
// again at once, with whatever was typed and still waited to be applied. The
// search keeps its name, its view and its place, and another search keeps
// its filters.
void MainWindowTest::clearEmptiesTheFiltersOfTheShownSearch()
{
    MainWindowFixture fixture;
    auto *tabs = findSearchTabs(*fixture.window);
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    auto *viewCombo = fixture.window->findChild<QComboBox *>("viewComboBox");
    auto *name = findNameFilter(*fixture.window);
    auto *clear = fixture.window->findChild<QPushButton *>("clearSearchButton");
    QComboBox *priced = pricedList(fixture);
    QVERIFY(tabs);
    QVERIFY(tree);
    QVERIFY(viewCombo);
    QVERIFY(name);
    QVERIFY(clear);
    QVERIFY(priced);
    QCOMPARE(clear->text(), QString("Clear"));

    const ItemLocation alphaTab = makeTestStashLocation("stash-alpha", "Alpha Tab", 0);
    const ItemLocation betaTab = makeTestStashLocation("stash-beta", "Beta Tab", 1);
    Items items;
    items.push_back(makeMainWindowItem("alpha-item", "Alpha", "Sword", alphaTab));
    items.push_back(makeMainWindowItem("beta-item", "Beta", "Shield", betaTab));
    fixture.itemsManager->onItemsRefreshed(items, {alphaTab, betaTab}, false);

    QTest::keyClicks(name, "alpha");
    tabs->setCurrentIndex(1);
    QCOMPARE(tabs->tabText(0), "Search 1 [1]");
    viewCombo->setCurrentIndex(1);
    emit viewCombo->activated(1);
    QTest::keyClicks(name, "beta");
    // A flag is applied at once, and the name with it.
    pick(*priced, "Yes");
    QCOMPARE(tabs->tabText(1), "Search 2 [0]");

    auto &probes = ModelProbes::instance();
    probes.reset();
    probes.enabled = true;
    const auto stop = qScopeGuard([&probes] { probes.enabled = false; });
    clear->click();
    QCOMPARE(probes.refilters, 1);
    QCOMPARE(name->text(), QString());
    QCOMPARE(priced->currentText(), QString("Any"));
    QCOMPARE(tabs->currentIndex(), 1);
    QCOMPARE(tabs->tabText(1), "Search 2 [2]");
    QCOMPARE(viewCombo->currentIndex(), 1);
    QStringList everything = visibleItemNames(*tree);
    everything.sort();
    QCOMPARE(everything, QStringList({"Alpha Sword", "Beta Shield"}));

    // What was typed and not yet applied is cleared with the rest: nothing
    // is left to be applied later.
    QTest::keyClicks(name, "be");
    clear->click();
    QCOMPARE(name->text(), QString());
    QCOMPARE(tabs->tabText(1), "Search 2 [2]");
    const auto refilters = probes.refilters;
    settleEvents();
    QCOMPARE(probes.refilters, refilters);
    QCOMPARE(tabs->tabText(1), "Search 2 [2]");

    tabs->setCurrentIndex(0);
    QCOMPARE(name->text(), QString("alpha"));
    QCOMPARE(tabs->tabText(0), "Search 1 [1]");
    QCOMPARE(viewCombo->currentIndex(), 0);
    QCOMPARE(visibleItemNames(*tree), QStringList({"Alpha Sword"}));
}

// The excerpt of the real game data, for a link's mod names and categories.
static std::shared_ptr<const GameData> realGameData()
{
    const auto read = [](const QString &name) {
        QFile file(QFINDTESTDATA("fixtures/repoe/" + name));
        if (!file.open(QIODevice::ReadOnly)) {
            qFatal("missing fixture %s", qPrintable(name));
        }
        return file.readAll();
    };
    return GameData::build({.item_classes = read("item_classes.min.json"),
                            .base_items = read("base_items.json"),
                            .stat_translations = {read("stat_translations.json")},
                            .mods = "{}"});
}

// Presses the form's button for a trade link and answers its prompt with
// `link`, or closes it when there is none. Gives the text of the message box
// that is then open, which it closes, or nothing.
static QString openTradeLink(QWidget &window, const std::optional<QString> &link)
{
    auto *button = window.findChild<QPushButton *>("tradeLinkButton");
    if (!button) {
        return "no button";
    }
    QTimer::singleShot(0, [&link] {
        auto *prompt = qobject_cast<QInputDialog *>(QApplication::activeModalWidget());
        if (prompt && link) {
            prompt->setTextValue(*link);
            prompt->accept();
        } else if (prompt) {
            prompt->reject();
        }
    });
    button->click();
    auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
    if (!box) {
        return {};
    }
    const QString text = box->text();
    saveTestScreenshot(*box, "message");
    box->close();
    return text;
}

// Presses the form's button that copies the search as a trade link. Gives the
// text of the message box that is then open, which it closes, or nothing.
static QString exportTradeLink(QWidget &window)
{
    auto *button = window.findChild<QPushButton *>("exportTradeLinkButton");
    if (!button) {
        return "no button";
    }
    button->click();
    auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
    if (!box) {
        return {};
    }
    const QString text = box->text();
    saveTestScreenshot(*box, "message");
    box->close();
    return text;
}

// A search written by hand in the shape of the site's: an uncorrupted rare ring
// with energy shield, life and resistances. It also asks a price and a stat that
// have no counterpart here.
static const QString kTradeLink
    = "https://www.pathofexile.com/trade/search/Standard/"
      "H4sIAAAAAAAA_4VR0YrDIBD8l32WkqiN1F85SvCM7QlpDLt6NAT__TApvZReuCd1Z2dmd5yBoomJQM8Q"
      "xujDABrMMEFmC0KgP2aI0-iWegcMLr6PDlfAd6DB3cfeWx8PhdAKfjoJqSopgMG36ZMr2jc_gG6qnNnf"
      "JKH4kUsu1RtJVJlB58l89q4DHTG5p8hILnXhsB6tDWmILTryFM1gHUE-l9bH9Av8Jl_nfzeSnFcVVycu"
      "YWf8ulG1UI2QqlieN4qre7t5b67WRHcNOL2Gb60jCjgd0A_X8g9o0MfXJjToIOfM4ObJ7skHxDTGktqG"
      "ejE9PbgGbyHhDtvRMyNeLe0RTbe3yojerqGaO-gj-_WzXyZQ8cv5B1072CVtAgAA";

// #766: the search of a trade site link opens as a new search, shown and
// applied, and what of it was not taken over is said. The search that was
// shown keeps its filters. ACQ_TEST_SCREENSHOT_DIR saves what it looks like.
void MainWindowTest::aTradeLinkOpensAsANewSearch_data()
{
    QTest::addColumn<QString>("styleSheet");
    QTest::newRow("default") << QString();
    QTest::newRow("dark") << ":qdarkstyle/dark/darkstyle.qss";
}

void MainWindowTest::aTradeLinkOpensAsANewSearch()
{
    QFETCH(QString, styleSheet);
    QString style;
    if (!styleSheet.isEmpty()) {
        QFile file(styleSheet);
        QVERIFY2(file.open(QFile::ReadOnly | QFile::Text), qPrintable(styleSheet));
        style = QString::fromUtf8(file.readAll());
    }
    qApp->setStyleSheet(style);
    const auto restore = qScopeGuard([] { qApp->setStyleSheet({}); });

    MainWindowFixture fixture;
    fixture.window->onGameDataLoaded(realGameData());
    fixture.window->show();
    QVERIFY(QTest::qWaitForWindowExposed(fixture.window.get()));
    auto *tabs = findSearchTabs(*fixture.window);
    auto *name = findNameFilter(*fixture.window);
    auto *button = fixture.window->findChild<QPushButton *>("tradeLinkButton");
    auto *clear = fixture.window->findChild<QPushButton *>("clearSearchButton");
    QVERIFY(tabs);
    QVERIFY(name);
    QVERIFY(button);
    QVERIFY(clear);
    QCOMPARE(button->text(), "Import Trade Link");

    const ItemLocation tab = makeTestStashLocation("stash-alpha", "Alpha Tab", 0);
    Items items;
    items.push_back(makeMainWindowItem("alpha-item", "Alpha", "Sword", tab));
    items.push_back(makeMainWindowItem("beta-item", "Beta", "Shield", tab));
    fixture.itemsManager->onItemsRefreshed(items, {tab}, false);
    QTest::keyClicks(name, "alpha");

    // The button beside Clear makes the form's column no wider.
    settleEvents();
    const QWidget *column = clear->parentWidget();
    const int width = column->width();
    const int narrowest = column->minimumSizeHint().width();
    saveTestScreenshot(*fixture.window, "button");
    QVERIFY(button->width() >= button->sizeHint().width());
    // Clear gives way down to what its own text needs.
    QVERIFY(clear->width() >= clear->minimumWidth());
    QVERIFY(clear->minimumWidth() > clear->fontMetrics().horizontalAdvance(clear->text()));
    button->hide();
    settleEvents();
    QCOMPARE(column->width(), width);
    QCOMPARE(column->minimumSizeHint().width(), narrowest);
    button->show();

    QCOMPARE(openTradeLink(*fixture.window, kTradeLink),
             QString("Some of the link is left out of the new search, or is read differently:\n\n"
                     "- Armour, evasion, energy shield, ward and damage per second are compared as "
                     "the item shows them; the site compares them at maximum quality.\n"
                     "- \"trade_filters.price\" is about a listing on the site and has no meaning "
                     "here.\n"
                     "- The stat \"pseudo.pseudo_count_resistances\" has no counterpart here."));

    // Applied at once: neither item is a ring.
    QCOMPARE(tabs->count(), 3);
    QCOMPARE(tabs->currentIndex(), 1);
    QCOMPARE(tabs->tabText(0), QString("Search 1 [1]"));
    QCOMPARE(tabs->tabText(1), QString("Search 2 [0]"));
    QCOMPARE(name->text(), QString());
    const auto shown = [&] {
        QStringList texts;
        for (const auto *list : fixture.window->findChildren<QComboBox *>()) {
            texts << list->currentText();
        }
        for (const auto *row : fixture.window->findChildren<QLineEdit *>("modsRowName")) {
            texts << row->text();
        }
        return texts;
    };
    const QStringList texts = shown();
    for (const char *text : {"Rings",
                             "Rare",
                             "Count",
                             "explicit +# to maximum Life",
                             "explicit +#% to Fire Resistance",
                             "explicit +#% to Cold Resistance",
                             "explicit +#% to Lightning Resistance"}) {
        QVERIFY2(texts.contains(text), text);
    }
    settleEvents();
    QCOMPARE(column->width(), width);
    saveTestScreenshot(*fixture.window, "opened");
    for (QWidget *above = name; above; above = above->parentWidget()) {
        if (auto *form = qobject_cast<QScrollArea *>(above)) {
            form->verticalScrollBar()->setValue(form->verticalScrollBar()->maximum());
        }
    }
    settleEvents();
    saveTestScreenshot(*fixture.window, "opened-below");

    tabs->setCurrentIndex(0);
    QCOMPARE(name->text(), QString("alpha"));
    QCOMPARE(tabs->tabText(0), QString("Search 1 [1]"));
    QVERIFY(!shown().contains("Rare"));
    tabs->setCurrentIndex(1);
    QVERIFY(shown().contains("Rare"));

    // The maintainer's search of 2026-12-23: all of it comes across.
    QCOMPARE(openTradeLink(*fixture.window,
                           "https://www.pathofexile.com/trade/search/Covens/"
                           "H4sIAAAAAAAAEyXJwQkAIQwF0V7-"
                           "WbYAW1lERLMgiBETDyL2vqCngXkLokGHwC5w08wVFqFObHNEYN8FnY3OTzD4clHqF3KCRRM"
                           "aiZ8br6yh-Mgl-U6SRUONhO222z8AvBR9bQAAAA"),
             QString());
    QCOMPARE(tabs->currentIndex(), 2);
    QVERIFY(shown().contains("+#% total to Cold Resistance"));
    settleEvents();
    saveTestScreenshot(*fixture.window, "opened-whole");

    // Another of the same day, for a set of item classes (#779).
    QCOMPARE(openTradeLink(*fixture.window,
                           "https://www.pathofexile.com/trade/search/Covens/"
                           "H4sIAAAAAAAAE1VO2wqDMAz9l_MsMvbYXxlSMhtHWW2KiRsi_fdRfXF5yblwcrJD"
                           "jWxVuB1SLEqGA-UNtTschXvssK3woQd0mGIyXk4jBjgU5TVIfy5vYpQ8mdH49lqY"
                           "W-ZDaeXWMccMd7_VDiEqPRMHuImSch3qcLl9dvoLv8CRjF-ybH9Pf5mK5F4yz5yY"
                           "Udv8AL4ZegHfAAAA"),
             QString());
    QCOMPARE(tabs->currentIndex(), 3);
    QVERIFY(shown().contains("One-Handed Melee Weapon"));
    QVERIFY(shown().contains("+#% total Attack Speed"));
    settleEvents();
    QCOMPARE(column->width(), width);
    saveTestScreenshot(*fixture.window, "opened-set");
    for (auto *list : fixture.window->findChildren<QComboBox *>()) {
        if (list->currentText() == "One-Handed Melee Weapon") {
            list->showPopup();
            settleEvents();
            saveTestScreenshot(*list->view()->window(), "types");
            list->hidePopup();
        }
    }
}

// The searches the fixture's store holds for the realm of its session.
static QStringList storedSearches(MainWindowFixture &fixture)
{
    const auto stored = fixture.searchRepo->load(fixture.identity.realm());
    return stored ? *stored : QStringList{"not read: " + stored.error()};
}

// What the store holds for a search that asks only for a name.
static QString storedNameSearch(const QString &caption, const QString &name)
{
    return QString(R"({"version":1,"name":"%1","view":"by_tab","off":[],"filters":{)"
                   R"("acquisition.name":{"query":"%2"}}})")
        .arg(caption, name);
}

static QStringList tabTexts(MainWindow &window)
{
    QStringList texts;
    if (const auto *tabs = findSearchTabs(window)) {
        for (int index = 0; index < tabs->count(); ++index) {
            texts << tabs->tabText(index);
        }
    }
    return texts;
}

// Renames a search as the menu of its tab does.
static void renameSearch(MainWindow &window, int index, const QString &name)
{
    QTimer::singleShot(0, [&name] {
        if (auto *prompt = qobject_cast<QInputDialog *>(QApplication::activeModalWidget())) {
            prompt->setTextValue(name);
            prompt->accept();
        }
    });
    window.onRenameTabClicked(index);
}

// The search tabs of one session are those of the next: their order, names,
// views, filters and the groups that are off.
void MainWindowTest::searchTabsComeBack()
{
    MainWindowFixture fixture;
    fixture.window->onGameDataLoaded(realGameData());
    auto *tabs = findSearchTabs(*fixture.window);
    QVERIFY(tabs);
    // A Type, a Rarity and stats with their source.
    openTradeLink(*fixture.window, kTradeLink);
    QCOMPARE(tabs->currentIndex(), 1);
    renameSearch(*fixture.window, 1, "My Rings");
    switchToByItemView(fixture);
    for (auto *button : fixture.window->findChildren<QToolButton *>()) {
        if (button->text() == "Armour Filters") {
            button->parentWidget()->findChild<QCheckBox *>("searchGroupEnabled")->click();
        }
    }
    tabs->setCurrentIndex(0);
    QTest::keyClicks(findNameFilter(*fixture.window), "alpha");
    tabs->setCurrentIndex(1);

    const QStringList stored = storedSearches(fixture);
    QCOMPARE(stored.size(), 2);
    QCOMPARE(stored.at(0), storedNameSearch("Search 1", "alpha"));
    for (const char *part : {R"("name":"My Rings")",
                             R"("view":"by_item")",
                             R"("off":["armour"])",
                             R"("type_filters.category":{"value":"rings"})",
                             R"("mod":"explicit +# to maximum Life")"}) {
        QVERIFY2(stored.at(1).contains(part), qPrintable(stored.at(1)));
    }

    fixture.openWindow(fixture.identity, realGameData());
    tabs = findSearchTabs(*fixture.window);
    QVERIFY(tabs);
    QCOMPARE(tabTexts(*fixture.window), (QStringList{"Search 1 [0]", "My Rings", "+"}));
    QCOMPARE(tabs->currentIndex(), 0);
    QCOMPARE(findNameFilter(*fixture.window)->text(), QString("alpha"));
    tabs->setCurrentIndex(1);
    QCOMPARE(fixture.window->findChild<QComboBox *>("viewComboBox")->currentText(),
             QString("By Item"));
    // Each has now been in the form, which is saved back over its search.
    tabs->setCurrentIndex(0);
    QCOMPARE(storedSearches(fixture), stored);

    // The name of a new search is none of theirs.
    tabs->setCurrentIndex(2);
    QCOMPARE(tabTexts(*fixture.window),
             (QStringList{"Search 1 [0]", "My Rings [0]", "Search 2 [0]", "+"}));
}

// #985: MainWindow::openSearch is how a search tab comes to hold filters the
// search form did not write, for Import Trade Link and for the local
// control's `open_search`. Without a tab it makes one, under the name given;
// with one it replaces that tab's filters, and the tab keeps its name, its
// place and its view. Either way the tab is shown, filtered and stored.
//
// An edit of the form that still waits to be applied is the edit of the tab
// it was typed in. Where another tab is then shown, it is applied to its own
// tab, as at a click on a tab (pendingEditFollowsOutgoingSearch). Where the
// filters of the tab it was typed in are replaced, it goes with them, as at
// Clear: nothing is applied later.
void MainWindowTest::openSearchMakesATabOrReplacesTheFiltersOfOne()
{
    MainWindowFixture fixture;
    auto *tabs = findSearchTabs(*fixture.window);
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    auto *view = fixture.window->findChild<QComboBox *>("viewComboBox");
    auto *name = findNameFilter(*fixture.window);
    QVERIFY(tabs);
    QVERIFY(tree);
    QVERIFY(view);
    QVERIFY(name);

    const ItemLocation alphaTab = makeTestStashLocation("stash-alpha", "Alpha Tab", 0);
    const ItemLocation betaTab = makeTestStashLocation("stash-beta", "Beta Tab", 1);
    Items items;
    items.push_back(makeMainWindowItem("alpha-item", "Alpha", "Sword", alphaTab));
    items.push_back(makeMainWindowItem("beta-item", "Beta", "Shield", betaTab));
    fixture.itemsManager->onItemsRefreshed(items, {alphaTab, betaTab}, false);

    // A search that asks for a name, as a caller writes one.
    const auto named = [&fixture](const QString &query) {
        const auto read = fixture.window->readSearchFilters(
            QString(R"({"filters":{"acquisition.name":{"query":"%1"}}})").arg(query));
        if (!read) {
            qFatal("the search is not read: %s", qPrintable(read.error()));
        }
        return *read;
    };

    // A new tab under the name given, after the others. What was typed a
    // moment ago is applied to the tab it was typed in.
    QTest::keyClicks(name, "alpha");
    fixture.window->openSearch(named("beta"), "Shields");
    QCOMPARE(tabTexts(*fixture.window), (QStringList{"Search 1 [1]", "Shields [1]", "+"}));
    QCOMPARE(tabs->currentIndex(), 1);
    QCOMPARE(name->text(), QString("beta"));
    QCOMPARE(visibleItemNames(*tree), QStringList({"Beta Shield"}));
    QCOMPARE(storedSearches(fixture),
             (QStringList{storedNameSearch("Search 1", "alpha"),
                          storedNameSearch("Shields", "beta")}));

    // The filters of the tab that is shown are replaced, in the search form
    // too. The tab keeps its name, its place and its view. What was typed
    // into it a moment ago is replaced with the rest: nothing waits to be
    // applied, and nothing is filtered a second time.
    switchToByItemView(fixture);
    QTest::keyClicks(name, "x");
    auto &probes = ModelProbes::instance();
    probes.reset();
    probes.enabled = true;
    const auto stop = qScopeGuard([&probes] { probes.enabled = false; });
    fixture.window->openSearch(named("alpha"), {}, 1);
    QCOMPARE(probes.refilters, 1);
    QCOMPARE(tabTexts(*fixture.window), (QStringList{"Search 1 [1]", "Shields [1]", "+"}));
    QCOMPARE(tabs->currentIndex(), 1);
    QCOMPARE(name->text(), QString("alpha"));
    QCOMPARE(view->currentText(), QString("By Item"));
    QCOMPARE(visibleItemNames(*tree), QStringList({"Alpha Sword"}));
    settleEvents();
    QCOMPARE(probes.refilters, 1);
    QCOMPARE(name->text(), QString("alpha"));
    QCOMPARE(tabTexts(*fixture.window), (QStringList{"Search 1 [1]", "Shields [1]", "+"}));

    // The filters of a tab that is not shown: it is shown, as a click on it
    // shows it, so what was typed into the tab that is left is applied to
    // that one.
    QTest::keyClicks(name, "z");
    fixture.window->openSearch(named("beta"), {}, 0);
    QCOMPARE(tabTexts(*fixture.window), (QStringList{"Search 1 [1]", "Shields [0]", "+"}));
    QCOMPARE(tabs->currentIndex(), 0);
    QCOMPARE(name->text(), QString("beta"));
    QCOMPARE(view->currentText(), QString("By Tab"));
    QCOMPARE(visibleItemNames(*tree), QStringList({"Beta Shield"}));
    const QStringList stored = storedSearches(fixture);
    QCOMPARE(stored.size(), 2);
    QCOMPARE(stored.at(0), storedNameSearch("Search 1", "beta"));
    QCOMPARE(stored.at(1), storedNameSearch("Shields", "alphaz").replace("by_tab", "by_item"));

    // A tab that is not one of the window's takes nothing, and none is made.
    fixture.window->openSearch(named("alpha"), "Swords", 2);
    fixture.window->openSearch(named("alpha"), "Swords", -1);
    QCOMPARE(tabTexts(*fixture.window), (QStringList{"Search 1 [1]", "Shields [0]", "+"}));
    QCOMPARE(storedSearches(fixture), stored);

    // The next start has them.
    fixture.openWindow(fixture.identity, fixture.gameData);
    QCOMPARE(tabTexts(*fixture.window), (QStringList{"Search 1 [1]", "Shields", "+"}));
    QCOMPARE(findNameFilter(*fixture.window)->text(), QString("beta"));
}

// A login can come before the game data (#386). A Type and a stat that no
// list has yet stay as they are, however often the form is saved meanwhile.
void MainWindowTest::aStoredSearchIsShownBeforeTheGameData()
{
    MainWindowFixture fixture;
    const QStringList
        stored{R"({"version":1,"name":"A","view":"by_tab","off":[],"filters":{)"
               R"("acquisition.stats":{"groups":[{"type":"and","rows":[)"
               R"({"mod":"implicit +# to maximum Life","min":60,"enabled":true}],"enabled":true}]},)"
               R"("type_filters.category":{"value":"belts"}}})",
               storedNameSearch("B", "beta")};
    QVERIFY(fixture.searchRepo->save(fixture.identity.realm(), stored));
    fixture.openWindow(fixture.identity, nullptr);
    auto *tabs = findSearchTabs(*fixture.window);
    QVERIFY(tabs);
    QCOMPARE(tabTexts(*fixture.window), (QStringList{"A [0]", "B", "+"}));
    tabs->setCurrentIndex(1);
    tabs->setCurrentIndex(0);
    QCOMPARE(storedSearches(fixture), stored);

    fixture.window->onGameDataLoaded(fixture.gameData);
    fixture.itemsManager->onItemsRefreshed({}, {}, true);
    tabs->setCurrentIndex(1);
    QCOMPARE(storedSearches(fixture), stored);
}

void MainWindowTest::onlyTheTabShownIsFilteredAtStart()
{
    MainWindowFixture fixture;
    QVERIFY(fixture.searchRepo->save(fixture.identity.realm(),
                                     {storedNameSearch("A", "alpha"),
                                      storedNameSearch("B", "beta"),
                                      R"({"version":1,"name":"C","view":"by_item","off":[],)"
                                      R"("filters":{}})"}));
    fixture.openWindow(fixture.identity, fixture.gameData);
    const ItemLocation tab = makeTestStashLocation("stash-alpha", "Alpha Tab", 0);
    fixture.itemsManager->onItemsRefreshed({makeMainWindowItem("alpha", "Alpha", "Sword", tab),
                                            makeMainWindowItem("alpha-2", "Alpha Two", "Axe", tab),
                                            makeMainWindowItem("beta", "Beta", "Shield", tab)},
                                           {tab},
                                           true);
    // A search that has not been filtered has no count.
    QCOMPARE(tabTexts(*fixture.window), (QStringList{"A [2]", "B", "C", "+"}));
    auto *tabs = findSearchTabs(*fixture.window);
    tabs->setCurrentIndex(1);
    tabs->setCurrentIndex(2);
    QCOMPARE(tabTexts(*fixture.window), (QStringList{"A [2]", "B [1]", "C [3]", "+"}));
    // The flat list: three items, and no tab above them but one for all.
    const auto *model = fixture.window->findChild<QTreeView *>("treeView")->model();
    QCOMPARE(model->rowCount(), 1);
    QCOMPARE(model->rowCount(model->index(0, 0)), 3);
}

// What the store holds after each change, with no further one.
void MainWindowTest::everyChangeOfTheTabsIsSaved()
{
    MainWindowFixture fixture;
    auto *tabs = findSearchTabs(*fixture.window);
    QVERIFY(tabs);
    const auto names = [&fixture] {
        QStringList names;
        for (const QString &search : storedSearches(fixture)) {
            names << search.section('"', 5, 5);
        }
        return names;
    };
    // Starting stores nothing of itself.
    QCOMPARE(names(), QStringList());
    tabs->setCurrentIndex(1);
    QCOMPARE(names(), (QStringList{"Search 1", "Search 2"}));
    renameSearch(*fixture.window, 0, "Belts");
    QCOMPARE(names(), (QStringList{"Belts", "Search 2"}));
    switchToByItemView(fixture);
    QVERIFY(storedSearches(fixture).at(1).contains(R"("view":"by_item")"));
    openTradeLink(*fixture.window, kTradeLink);
    QCOMPARE(names(), (QStringList{"Belts", "Search 2", "Search 3"}));
    fixture.window->onGameDataLoaded(realGameData());

    // Closing a tab deletes its search: one that is not shown, the one that
    // is, and the last, whose place an empty one takes.
    fixture.window->onDeleteTabClicked(0);
    QCOMPARE(names(), (QStringList{"Search 2", "Search 3"}));
    fixture.window->onDeleteTabClicked(1);
    QCOMPARE(names(), QStringList{"Search 2"});
    fixture.window->onDeleteTabClicked(0);
    QCOMPARE(names(), QStringList{"Search 4"});
    fixture.openWindow(fixture.identity, fixture.gameData);
    QCOMPARE(tabTexts(*fixture.window), (QStringList{"Search 4 [0]", "+"}));
}

void MainWindowTest::quittingSavesAnEditStillWaiting_data()
{
    QTest::addColumn<int>("answer");
    QTest::addColumn<QString>("stored");
    QTest::newRow("yes") << int(QMessageBox::Yes) << storedNameSearch("Search 1", "alpha");
    QTest::newRow("no") << int(QMessageBox::No) << QString();
}

void MainWindowTest::quittingSavesAnEditStillWaiting()
{
    QFETCH(int, answer);
    QFETCH(QString, stored);
    MainWindowFixture fixture;
    QTest::keyClicks(findNameFilter(*fixture.window), "alpha");
    QTimer::singleShot(0, [answer] {
        if (auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
            box->button(QMessageBox::StandardButton(answer))->click();
        }
    });
    QCOMPARE(fixture.window->close(), answer == QMessageBox::Yes);
    QCOMPARE(storedSearches(fixture).value(0), stored);
}

// Only closing its tab deletes a search. One this build cannot read has no
// tab, is said in the log, and is there after every save.
void MainWindowTest::aSearchThatCannotBeReadIsKept()
{
    MainWindowFixture fixture;
    const QString later = R"({"version":2,"name":"Later","shape":"another"})";
    QVERIFY(fixture.searchRepo->save(fixture.identity.realm(),
                                     {later, storedNameSearch("A", "alpha"), "{"}));
    const LogCapture log(spdlog::level::warn);
    fixture.openWindow(fixture.identity, fixture.gameData);
    QCOMPARE(LogCapture::withLevels(log.lines()).filter("a stored search is not shown").size(), 2);
    QCOMPARE(tabTexts(*fixture.window), (QStringList{"A [0]", "+"}));
    fixture.window->onDeleteTabClicked(0);
    QCOMPARE(tabTexts(*fixture.window), (QStringList{"Search 1 [0]", "+"}));
    const QStringList stored = storedSearches(fixture);
    QCOMPARE(stored.size(), 3);
    QVERIFY(stored.at(0).contains("Search 1"));
    QCOMPARE(stored.sliced(1), (QStringList{later, "{"}));
}

void MainWindowTest::nothingIsSavedOverSearchesThatCouldNotBeAskedFor()
{
    MainWindowFixture fixture;
    const QStringList stored{storedNameSearch("A", "alpha")};
    QVERIFY(fixture.searchRepo->save(fixture.identity.realm(), stored));
    QSqlQuery query(*fixture.buyoutFixture.db);
    QVERIFY(query.exec("ALTER TABLE searches RENAME TO out_of_reach"));
    fixture.openWindow(fixture.identity, fixture.gameData);
    QCOMPARE(tabTexts(*fixture.window), (QStringList{"Search 1 [0]", "+"}));
    QVERIFY(query.exec("ALTER TABLE out_of_reach RENAME TO searches"));
    findSearchTabs(*fixture.window)->setCurrentIndex(1);
    QCOMPARE(storedSearches(fixture), stored);
}

void MainWindowTest::eachRealmHasItsOwnSearches()
{
    MainWindowFixture fixture;
    const QStringList stored{storedNameSearch("A", "alpha"), storedNameSearch("B", "beta")};
    QVERIFY(fixture.searchRepo->save(fixture.identity.realm(), stored));
    // Another league of the realm has the same searches.
    fixture.openWindow(makeTestIdentity("TestAccount", "pc", "Hardcore"), fixture.gameData);
    QCOMPARE(tabTexts(*fixture.window), (QStringList{"A [0]", "B", "+"}));
    fixture.openWindow(makeTestIdentity("TestAccount", "sony", "Standard"), fixture.gameData);
    QCOMPARE(tabTexts(*fixture.window), (QStringList{"Search 1 [0]", "+"}));
    findSearchTabs(*fixture.window)->setCurrentIndex(1);
    QCOMPARE(fixture.searchRepo->load("sony").value().size(), 2);
    QCOMPARE(storedSearches(fixture), stored);
}

// #784: a group switched off takes its filters out of the search at once and
// closes, and the form's column is as wide as it was. It is off when its
// search is shown again, and when a trade link has it off; Clear switches every
// group on. ACQ_TEST_SCREENSHOT_DIR saves what it looks like.
void MainWindowTest::aGroupThatIsOffFiltersNothing_data()
{
    openingEveryGroupKeepsTheFormsColumn_data();
}

void MainWindowTest::aGroupThatIsOffFiltersNothing()
{
    QFETCH(QString, styleSheet);
    QString style;
    if (!styleSheet.isEmpty()) {
        QFile file(styleSheet);
        QVERIFY2(file.open(QFile::ReadOnly | QFile::Text), qPrintable(styleSheet));
        style = QString::fromUtf8(file.readAll());
    }
    qApp->setStyleSheet(style);
    const auto restore = qScopeGuard([] { qApp->setStyleSheet({}); });

    MainWindowFixture fixture;
    fixture.window->onGameDataLoaded(realGameData());
    fixture.window->show();
    QVERIFY(QTest::qWaitForWindowExposed(fixture.window.get()));
    ScreenshotOnFailure screenshot{*fixture.window};
    auto *tabs = findSearchTabs(*fixture.window);
    auto *clear = fixture.window->findChild<QPushButton *>("clearSearchButton");
    QVERIFY(tabs && clear);
    const auto groupSwitch = [&](const QString &heading) -> QCheckBox * {
        for (auto *button : fixture.window->findChildren<QToolButton *>()) {
            if (button->text() == heading) {
                return button->parentWidget()->findChild<QCheckBox *>("searchGroupEnabled");
            }
        }
        return nullptr;
    };
    auto *misc = groupSwitch("Miscellaneous");
    auto *requirements = groupSwitch("Requirements");
    QVERIFY(misc && requirements);

    const ItemLocation tab = makeTestStashLocation("stash-alpha", "Alpha Tab", 0);
    fixture.itemsManager->onItemsRefreshed({makeMainWindowItem("alpha-item", "Alpha", "Sword", tab)},
                                           {tab},
                                           false);
    settleEvents();
    const int width = clear->parentWidget()->width();

    QComboBox *priced = pricedList(fixture);
    QVERIFY(priced);
    pick(*priced, "Yes");
    QCOMPARE(tabs->tabText(0), QString("Search 1 [0]"));
    misc->click();
    QCOMPARE(tabs->tabText(0), QString("Search 1 [1]"));
    QVERIFY(!priced->isVisible());

    // Nothing of the link is left out.
    QCOMPARE(openTradeLink(*fixture.window,
                           "H4sIAAAAAAAA_4WOUQqDMBBE7zLfoYRN2mCuUkRSTSGQqtUoiuzdixaK2EL3b3d483ZBn1"
                           "waetgFTZtCU8PC1TNYbEkPe12Q5tZv9woC9xCT795BqGDhpzaGMqTTChSKskxpI7WCwOji"
                           "4NfuR6hhjWTOWXz6ymaoEwSq0Ltb9BVs6gZ_pIj_O5WhM2nS5supJK_GH5AmkpJMRhqcc7"
                           "6TLOj8s9itxwd3URzj5nIT7EXyOi-wYTopVAEAAA"),
             QString());
    QCOMPARE(tabs->currentIndex(), 1);
    QVERIFY(misc->isChecked());
    QVERIFY(!requirements->isChecked());
    const auto groups = fixture.window->findChildren<QCheckBox *>("modsGroupEnabled");
    QCOMPARE(groups.size(), 2);
    QVERIFY(groups.at(0)->isChecked());
    QVERIFY(!groups.at(1)->isChecked());
    settleEvents();
    QCOMPARE(clear->parentWidget()->width(), width);
    saveTestScreenshot(*fixture.window, "link");

    tabs->setCurrentIndex(0);
    QVERIFY(!misc->isChecked());
    QVERIFY(requirements->isChecked());
    QCOMPARE(priced->currentText(), QString("Yes"));
    QCOMPARE(tabs->tabText(0), QString("Search 1 [1]"));
    settleEvents();
    saveTestScreenshot(*fixture.window, "off");

    clear->click();
    QVERIFY(misc->isChecked());
    QCOMPARE(priced->currentIndex(), 0);
    tabs->setCurrentIndex(1);
    tabs->setCurrentIndex(0);
    QVERIFY(misc->isChecked());
}

void MainWindowTest::aTradeLinkThatIsRefusedOpensNothing()
{
    MainWindowFixture fixture;
    auto *tabs = findSearchTabs(*fixture.window);
    QVERIFY(tabs);
    const QString answer
        = openTradeLink(*fixture.window,
                        "https://www.pathofexile.com/trade/search/Standard/Q3rKXnTn");
    QVERIFY2(answer.startsWith("This link does not hold its search."), qPrintable(answer));
    QCOMPARE(openTradeLink(*fixture.window, std::nullopt), QString());
    QCOMPARE(openTradeLink(*fixture.window, ""), QString());
    QCOMPARE(tabs->count(), 2);
    QCOMPARE(tabs->currentIndex(), 0);
}

// The game data can arrive after the window (#386).
void MainWindowTest::aTradeLinkWaitsForTheGameData()
{
    MainWindowFixture fixture;
    MainWindow window(*fixture.appSettings,
                      fixture.identity,
                      *fixture.networkManager,
                      *fixture.rateLimiter,
                      *fixture.itemsManager,
                      *fixture.buyoutFixture.manager,
                      *fixture.stashRepo,
                      *fixture.characterRepo,
                      *fixture.searchRepo,
                      *fixture.currencyManager,
                      *fixture.shop,
                      *fixture.imageCache,
                      QDir(fixture.tempDir.path()));
    auto *tabs = findSearchTabs(window);
    QVERIFY(tabs);
    const QString answer = openTradeLink(window, kTradeLink);
    QVERIFY2(answer.startsWith("The game data has not loaded yet."), qPrintable(answer));
    QCOMPARE(tabs->count(), 2);

    QGuiApplication::clipboard()->setText("before");
    const QString exported = exportTradeLink(window);
    QVERIFY2(exported.startsWith("The game data has not loaded yet."), qPrintable(exported));
    QCOMPARE(QGuiApplication::clipboard()->text(), QString("before"));
}

void MainWindowTest::theSearchIsCopiedAsATradeLink_data()
{
    openingEveryGroupKeepsTheFormsColumn_data();
}

// #798: a press copies the search as a link, for the session's league unless
// another is chosen, and the status bar says so. The button and the list are a
// row that makes the form's column no wider. ACQ_TEST_SCREENSHOT_DIR saves
// what they look like.
void MainWindowTest::theSearchIsCopiedAsATradeLink()
{
    QFETCH(QString, styleSheet);
    initThemeResources();
    QString style;
    if (!styleSheet.isEmpty()) {
        QFile file(styleSheet);
        QVERIFY2(file.open(QFile::ReadOnly | QFile::Text), qPrintable(styleSheet));
        style = QString::fromUtf8(file.readAll());
    }
    qApp->setStyleSheet(style);
    const auto restore = qScopeGuard([] { qApp->setStyleSheet({}); });

    MainWindowFixture fixture;
    fixture.window->onGameDataLoaded(realGameData());
    fixture.window->offerTradeLeagues({"Covens", "Hardcore Covens", "Standard", "Hardcore"});
    fixture.window->show();
    QVERIFY(QTest::qWaitForWindowExposed(fixture.window.get()));
    auto *button = fixture.window->findChild<QPushButton *>("exportTradeLinkButton");
    auto *leagues = fixture.window->findChild<QComboBox *>("tradeLeagueComboBox");
    auto *import_button = fixture.window->findChild<QPushButton *>("tradeLinkButton");
    QVERIFY(button);
    QVERIFY(leagues);
    QVERIFY(import_button);
    QCOMPARE(button->text(), QString("Export Trade Link"));
    QCOMPARE(leagues->currentText(), QString("Standard"));

    // The maintainer's search, opened from its link and copied again.
    const QString address = "https://www.pathofexile.com/trade/search/";
    const QString id = "H4sIAAAAAAAAEyXJwQkAIQwF0V7-"
                       "WbYAW1lERLMgiBETDyL2vqCngXkLokGHwC5w08wVFqFObHNEYN8FnY3OTzD4clHqF3KCRRM"
                       "aiZ8br6yh-Mgl-U6SRUONhO222z8AvBR9bQAAAA";
    QCOMPARE(openTradeLink(*fixture.window, address + "Covens/" + id), QString());
    QCOMPARE(exportTradeLink(*fixture.window), QString());
    const QString copied = QGuiApplication::clipboard()->text();
    QVERIFY2(copied.startsWith(address + "Standard/"), qPrintable(copied));
    const auto queryOf = [](const QString &link) {
        return Util::gunzip(QByteArray::fromBase64(link.section('/', -1).toLatin1(),
                                                   QByteArray::Base64UrlEncoding));
    };
    QVERIFY(queryOf(copied));
    QCOMPARE(queryOf(copied), queryOf(id));
    QCOMPARE(fixture.window->statusBar()->currentMessage(),
             QString("The trade link for Standard is on the clipboard."));

    settleEvents();
    saveTestScreenshot(*fixture.window, "export");
    QWidget *column = button->parentWidget();
    QVERIFY(button->width() >= button->sizeHint().width());
    QVERIFY2(leagues->width() >= 60, qPrintable(QString::number(leagues->width())));
    QCOMPARE(leagues->geometry().right(), import_button->geometry().right());
    const int width = column->width();
    const int narrowest = column->minimumSizeHint().width();
    button->hide();
    leagues->hide();
    settleEvents();
    QCOMPARE(column->width(), width);
    QCOMPARE(column->minimumSizeHint().width(), narrowest);
}

// An edit the timer still holds is in the link, and what the site cannot say
// is in a message.
void MainWindowTest::whatATradeLinkLeavesOutIsSaid()
{
    MainWindowFixture fixture;
    fixture.window->show();
    QVERIFY(QTest::qWaitForWindowExposed(fixture.window.get()));
    auto *name = findNameFilter(*fixture.window);
    QVERIFY(name);
    QTest::keyClicks(name, "alpha");
    QComboBox *priced = pricedList(fixture);
    QVERIFY(priced);
    pick(*priced, "Yes");
    QCOMPARE(exportTradeLink(*fixture.window),
             QString("The trade link for Standard is on the clipboard. Some of the search is left "
                     "out of it, or is read differently there:\n\n"
                     "- The site has no filter \"Priced\"."));
    const auto read = readTradeLink(QGuiApplication::clipboard()->text(),
                                    buildFilterCatalog(*fixture.buyoutFixture.manager,
                                                       *fixture.gameData),
                                    *fixture.gameData);
    QVERIFY(read);
    QCOMPARE(std::ranges::count_if(read->states, isActive), 1);
    QCOMPARE(std::ranges::count(read->states, FilterState(TextState{"alpha"})), 1);
}

// The session's league is chosen whether the leagues hold it or not.
void MainWindowTest::theLeagueOfATradeLinkIsChosen()
{
    MainWindowFixture fixture;
    auto *leagues = fixture.window->findChild<QComboBox *>("tradeLeagueComboBox");
    QVERIFY(leagues);
    const auto listed = [leagues] {
        QStringList texts;
        for (int index = 0; index < leagues->count(); ++index) {
            texts << leagues->itemText(index);
        }
        return texts;
    };
    QCOMPARE(listed(), QStringList{"Standard"});
    fixture.window->offerTradeLeagues({"Covens", "Standard"});
    QCOMPARE(listed(), (QStringList{"Covens", "Standard"}));
    QCOMPARE(leagues->currentText(), QString("Standard"));
    fixture.window->offerTradeLeagues({"Covens", "Hardcore Covens"});
    QCOMPARE(listed(), (QStringList{"Standard", "Covens", "Hardcore Covens"}));
    QCOMPARE(leagues->currentText(), QString("Standard"));

    leagues->setCurrentIndex(2);
    QCOMPARE(exportTradeLink(*fixture.window), QString());
    const QString link = QGuiApplication::clipboard()->text();
    QVERIFY2(link.startsWith("https://www.pathofexile.com/trade/search/Hardcore%20Covens/H4sI"),
             qPrintable(link));
}

void MainWindowTest::aTradeLinkIsForTheFirstGame_data()
{
    QTest::addColumn<QString>("realm");
    QTest::addColumn<bool>("offered");
    QTest::newRow("pc") << "pc" << true;
    QTest::newRow("sony") << "sony" << true;
    QTest::newRow("xbox") << "xbox" << true;
    QTest::newRow("poe2") << "poe2" << false;
}

void MainWindowTest::aTradeLinkIsForTheFirstGame()
{
    QFETCH(QString, realm);
    QFETCH(bool, offered);
    MainWindowFixture fixture;
    fixture.openWindow(makeTestIdentity("TestAccount", realm, "Standard"), fixture.gameData);
    for (const char *name : {"exportTradeLinkButton", "tradeLeagueComboBox"}) {
        const auto *widget = fixture.window->findChild<QWidget *>(name);
        QVERIFY2(widget, name);
        QCOMPARE(widget->isEnabled(), offered);
        QCOMPARE(widget->toolTip() == "The link is for the Path of Exile 1 trade site", !offered);
    }
}

// #761: at the window's default size the form's column is as wide with every
// group open as with every group closed, and has no horizontal scroll bar.
// Clear is below the part that scrolls, so it is in sight wherever the form
// is scrolled to. ACQ_TEST_SCREENSHOT_DIR saves what the form looks like.
void MainWindowTest::openingEveryGroupKeepsTheFormsColumn_data()
{
    QTest::addColumn<QString>("styleSheet");
    QTest::newRow("default") << QString();
    QTest::newRow("dark") << ":qdarkstyle/dark/darkstyle.qss";
    QTest::newRow("light") << ":qdarkstyle/light/lightstyle.qss";
}

void MainWindowTest::openingEveryGroupKeepsTheFormsColumn()
{
    QFETCH(QString, styleSheet);
    QString style;
    if (!styleSheet.isEmpty()) {
        QFile file(styleSheet);
        QVERIFY2(file.open(QFile::ReadOnly | QFile::Text), qPrintable(styleSheet));
        style = QString::fromUtf8(file.readAll());
    }
    qApp->setStyleSheet(style);
    const auto restore = qScopeGuard([] { qApp->setStyleSheet({}); });

    MainWindowFixture fixture;
    fixture.window->show();
    QVERIFY(QTest::qWaitForWindowExposed(fixture.window.get()));
    QCOMPARE(fixture.window->size(), QSize(1280, 720));
    ScreenshotOnFailure screenshot{*fixture.window};

    auto *name = findNameFilter(*fixture.window);
    auto *clear = fixture.window->findChild<QPushButton *>("clearSearchButton");
    QVERIFY(name);
    QVERIFY(clear);
    QScrollArea *form = nullptr;
    for (QWidget *above = name; above && !form; above = above->parentWidget()) {
        form = qobject_cast<QScrollArea *>(above);
    }
    QVERIFY(form);
    const auto heading = [&](const QString &text) -> QAbstractButton * {
        for (auto *button : form->findChildren<QAbstractButton *>()) {
            if (button->text() == text) {
                return button;
            }
        }
        return nullptr;
    };
    const auto settle = [] {
        // The scroll area follows its content in the event loop.
        settleEvents();
    };
    const QStringList headings{"Weapon Filters",
                               "Armour Filters",
                               "Socket Filters",
                               "Requirements",
                               "Map Filters",
                               "Miscellaneous",
                               "Stat Filters"};

    settle();
    const int closed = form->width();
    // The whole form is in sight, with only the Stat Filters open.
    QVERIFY(!form->verticalScrollBar()->isVisible());
    for (const QString &text : headings) {
        QVERIFY2(heading(text), qPrintable(text));
        QVERIFY2(heading(text)->isVisible(), qPrintable(text));
    }
    saveTestScreenshot(*fixture.window, "closed");

    // One group held open by a value: the other groups stay closed.
    heading("Armour Filters")->click();
    QLineEdit *armour = nullptr;
    for (auto *label : form->findChildren<QLabel *>()) {
        if (label->text() == "Armour") {
            armour = label->parentWidget()->findChild<QLineEdit *>();
        }
    }
    QVERIFY(armour);
    QTest::keyClicks(armour, "100");
    heading("Armour Filters")->click();
    settleEvents();
    QVERIFY(armour->isVisible());
    QCOMPARE(form->width(), closed);
    saveTestScreenshot(*fixture.window, "held-open");

    for (const QString &text : headings) {
        // One is held open, the other starts open.
        if ((text != "Armour Filters") && (text != "Stat Filters")) {
            heading(text)->click();
        }
    }
    settle();
    QVERIFY(form->verticalScrollBar()->isVisible());
    QVERIFY(!form->horizontalScrollBar()->isVisible());
    QCOMPARE(form->width(), closed);
    saveTestScreenshot(*fixture.window, "open");
    form->verticalScrollBar()->setValue(form->verticalScrollBar()->maximum() / 2);
    settle();
    saveTestScreenshot(*fixture.window, "open-middle");

    // #762: a flag's list stands where a number filter has its two boxes.
    QComboBox *priced = pricedList(fixture);
    QVERIFY(priced);
    pick(*priced, "No");
    const auto boxesOf = [form](const QString &caption) {
        for (const auto *label : form->findChildren<QLabel *>()) {
            if (label->text() == caption) {
                return label->parentWidget()->findChildren<QLineEdit *>();
            }
        }
        return QList<QLineEdit *>{};
    };
    const QList<QLineEdit *> quality = boxesOf("Quality");
    QCOMPARE(quality.size(), 2);
    const auto span = [form](const QWidget *first, const QWidget *last) {
        return QRect(first->mapTo(form, QPoint(0, 0)),
                     last->mapTo(form, last->rect().bottomRight()));
    };
    const QRect list = span(priced, priced);
    const QRect boxes = span(quality.front(), quality.back());
    QCOMPARE(list.right(), boxes.right());
#ifndef Q_OS_MACOS
    // The macOS style has no one spacing between widgets for the list to
    // take the place of.
    QCOMPARE(list.left(), boxes.left());
#endif
    QCOMPARE(form->width(), closed);
    form->ensureWidgetVisible(priced, 0, 80);
    settle();
    saveTestScreenshot(*fixture.window, "flag-no");

    // #763: a socket filter has min and max where every number filter has
    // them, and its colours under them. Its name is not cut short.
    for (const QString caption : {"Sockets", "Link Groups"}) {
        const QList<QLineEdit *> sockets = boxesOf(caption);
        QCOMPARE(sockets.size(), 6);
        for (qsizetype index = 0; index < sockets.size(); ++index) {
            QTest::keyClicks(sockets[index], QString::number(index));
        }
        const QRect bounds = span(sockets[0], sockets[1]);
        const QRect colours = span(sockets[2], sockets[5]);
        QCOMPARE(bounds.left(), boxes.left());
        QCOMPARE(bounds.right(), boxes.right());
        QVERIFY(bounds.bottom() < colours.top());
        QCOMPARE(colours.right(), boxes.right());
    }
    QCOMPARE(form->width(), closed);
    form->ensureWidgetVisible(boxesOf("Sockets").front(), 0, 80);
    settle();
    saveTestScreenshot(*fixture.window, "sockets");
    form->ensureWidgetVisible(priced, 0, 80);
    settle();

    // The wheel over a list scrolls the form and leaves the choice.
    const int scrolled = form->verticalScrollBar()->value();
    // Through the window, as the system sends it: only then is it passed on
    // to what the list is in.
    QTest::wheelEvent(fixture.window->windowHandle(),
                      priced->mapTo(fixture.window.get(), priced->rect().center()),
                      QPoint(0, 120));
    QCOMPARE(priced->currentText(), QString("No"));
    QVERIFY(form->verticalScrollBar()->value() < scrolled);

    // Clear is not in the part that scrolls.
    form->verticalScrollBar()->setValue(form->verticalScrollBar()->maximum());
    settle();
    QVERIFY(!form->isAncestorOf(clear));
    QVERIFY(clear->isVisible());
    QVERIFY(clear->visibleRegion().boundingRect() == clear->rect());
    saveTestScreenshot(*fixture.window, "open-scrolled");
}

// #765: the Stat Filters at the window's default size, in each theme. They
// ask for no wider a column whatever groups and rows they hold, and nothing
// in a group is cut off. ACQ_TEST_SCREENSHOT_DIR saves what they look like.
void MainWindowTest::statGroupsFitTheFormsColumn_data()
{
    openingEveryGroupKeepsTheFormsColumn_data();
}

void MainWindowTest::statGroupsFitTheFormsColumn()
{
    QFETCH(QString, styleSheet);
    QString style;
    if (!styleSheet.isEmpty()) {
        QFile file(styleSheet);
        QVERIFY2(file.open(QFile::ReadOnly | QFile::Text), qPrintable(styleSheet));
        style = QString::fromUtf8(file.readAll());
    }
    qApp->setStyleSheet(style);
    const auto restore = qScopeGuard([] { qApp->setStyleSheet({}); });

    MainWindowFixture fixture;
    fixture.window->show();
    fixture.window->activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(fixture.window.get()));
    ScreenshotOnFailure screenshot{*fixture.window};

    QScrollArea *form = nullptr;
    auto *addGroup = fixture.window->findChild<QPushButton *>("modsAddGroupButton");
    QVERIFY(addGroup);
    for (QWidget *above = addGroup; above && !form; above = above->parentWidget()) {
        form = qobject_cast<QScrollArea *>(above);
    }
    QVERIFY(form);
    // The column with the Stat Filters closed, which start open.
    QAbstractButton *heading = nullptr;
    for (auto *button : form->findChildren<QAbstractButton *>()) {
        if (button->text() == "Stat Filters") {
            heading = button;
        }
    }
    QVERIFY(heading);
    settleEvents();
    QVERIFY(addGroup->isVisible());
    // The form with one empty group is in sight whole.
    QVERIFY(!form->verticalScrollBar()->isVisible());
    saveTestScreenshot(*fixture.window, "fresh");
    heading->click();
    settleEvents();
    QVERIFY(!addGroup->isVisible());
    const int column = form->width();
    // What the four rows at the top ask for decides the column. The width it
    // has cannot tell: a form that asked for more has widened it already, and
    // it stays so.
    const auto *rows = form->widget()->layout();
    const auto asked = [rows](int count) {
        int width = 0;
        for (int index = 0; index < count; ++index) {
            width = std::max(width, rows->itemAt(index)->minimumSize().width());
        }
        return width;
    };
    const int top_rows = asked(4);
    QCOMPARE(asked(rows->count()), top_rows);
    heading->click();

    const auto check = [&](const char *step) {
        settleEvents(); // the scroll area follows its content
        form->verticalScrollBar()->setValue(form->verticalScrollBar()->maximum());
        settleEvents();
        saveTestScreenshot(*fixture.window, step);
        QCOMPARE(form->width(), column);
        QCOMPARE(asked(rows->count()), top_rows);
        QVERIFY(!form->horizontalScrollBar()->isVisible());
        for (auto *group : form->findChildren<QFrame *>("modsGroup")) {
            for (auto *child : group->findChildren<QWidget *>()) {
                if (child->isWindow() || !child->isVisible()) {
                    continue; // a name list, a box of another type
                }
                const QRect shown(child->mapTo(group, QPoint()), child->size());
                QVERIFY2(group->rect().contains(shown), qPrintable(child->objectName()));
            }
        }
    };
    const auto addRow = [&](int group, const QString &mod, const QStringList &numbers) {
        form->findChildren<QPushButton *>("modsAddButton").at(group)->click();
        auto *row = form->findChildren<QFrame *>("modsGroup")
                        .at(group)
                        ->findChildren<QWidget *>("modsRow")
                        .last();
        // The offscreen platform leaves the window inactive when a list closes.
        fixture.window->activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(fixture.window.get()));
        auto *name = row->findChild<QLineEdit *>("modsRowName");
        QCoreApplication::processEvents(); // shows the row
        name->setFocus();
        // The list of names has the keyboard while it is open.
        QWidget *list = name->findChild<QCompleter *>()->popup();
        for (const QChar character : mod) {
            QTest::keyClick(list->isVisible() ? list : name, character.toLatin1());
        }
        QTest::keyClick(list->isVisible() ? list : name, Qt::Key_Tab);
        QVERIFY(row->isAncestorOf(QApplication::focusWidget()));
        QCOMPARE(name->cursorPosition(), 0); // left, it shows the name's start
        QTest::keyClicks(row->findChild<QLineEdit *>("modsRowMin"), numbers.at(0));
        QTest::keyClicks(row->findChild<QLineEdit *>("modsRowMax"), numbers.at(1));
        QTest::keyClicks(row->findChild<QLineEdit *>("modsRowWeight"), numbers.at(2));
    };
    const auto type = [&](int group) {
        return form->findChildren<QComboBox *>("modsGroupType").at(group);
    };

    addRow(0, "+# to maximum Life", {"70", "", ""});
    addRow(0, "+#% total to Fire Resistance", {"30", "45", ""});
    form->findChildren<QCheckBox *>("modsRowEnabled").at(1)->click();
    check("and");
    if (QTest::currentTestFailed()) {
        return;
    }

    addGroup->click();
    type(1)->setCurrentText("Count");
    QTest::keyClicks(form->findChildren<QLineEdit *>("modsGroupMin").at(1), "2");
    addRow(1, "+#% to Fire Resistance", {"30", "", ""});
    addRow(1, "+#% to Cold Resistance", {"30", "", ""});
    addRow(1, "+#% to Lightning Resistance", {"30", "", ""});
    check("count");
    if (QTest::currentTestFailed()) {
        return;
    }

    addGroup->click();
    type(2)->setCurrentText("Weighted Sum v2");
    QTest::keyClicks(form->findChildren<QLineEdit *>("modsGroupMin").at(2), "120");
    addRow(2, "+# to maximum Life", {"", "", "1"});
    addRow(2, "+#% total Elemental Resistance", {"30", "100", "0.5"});
    addRow(2, "", {"", "", ""});
    check("weighted-sum");
}

// A rare belt in `tab` with these mods, as the game sends them.
static std::shared_ptr<Item> makeBeltWithMods(const GameData &gameData,
                                              const ItemLocation &tab,
                                              const QString &id,
                                              const QString &mods)
{
    const QByteArray json = QString(R"json({
        "baseType": "Leather Belt",
        "frameType": 2,
        "h": 1,
        "icon": "https://web.poecdn.com/image/test.png",
        "id": "%1",
        "identified": true,
        "ilvl": 84,
        "name": "Test Item",
        "typeLine": "Leather Belt",
        "verified": false,
        "w": 2,
        "x": 0,
        "y": 0,
        %2
    })json")
                                .arg(id, mods)
                                .toUtf8();
    return std::make_shared<Item>(makeTestItem(gameData, json.constData(), tab));
}

// #429: the Mods filter's drop-down offers the game data's names and the
// names the lines of a refresh's items are filed under where the game data has none, those of
// the snapshot and those of a tab's delta. The window's game data has no
// stat translations, so each line is its own name. A row in use keeps
// what it holds as they join; the other row is typed into to see what is
// offered.
void MainWindowTest::refreshedItemsNamesJoinTheModsList()
{
    MainWindowFixture fixture;
    auto *addButton = fixture.window->findChild<QPushButton *>("modsAddButton");
    QVERIFY(addButton);
    addButton->click();
    addButton->click();
    const auto boxes = fixture.window->findChildren<QLineEdit *>("modsRowName");
    QCOMPARE(boxes.size(), 2);
    QLineEdit *held = boxes.at(0);
    QLineEdit *probe = boxes.at(1);
    QTest::keyClicks(held, "Free typed mod");
    const auto offered = [probe](const QString &name) {
        probe->selectAll();
        QTest::keyClicks(probe, name);
        const QAbstractItemView *list = probe->findChild<QCompleter *>()->popup();
        if (!list->isVisible()) {
            return false;
        }
        for (int row = 0; row < list->model()->rowCount(); ++row) {
            if (list->model()->index(row, 0).data().toString() == name) {
                return true;
            }
        }
        return false;
    };
    // Before any refresh, what the game data names (its pseudo-mods).
    const QStringList named = fixture.gameData->modNames();
    QVERIFY(!named.isEmpty());
    QVERIFY(offered(named.front()));
    QVERIFY(offered(named.back()));
    QVERIFY(!offered("Allocates Watchtowers"));

    const ItemLocation tab = makeTestStashLocation();
    const auto belt = [&fixture, &tab](const QString &id, const QString &lines) {
        return makeBeltWithMods(*fixture.gameData, tab, id, lines);
    };
    fixture.itemsManager->onItemsRefreshed(
        {belt("whole",
              R"json("enchantMods": ["Allocates [totem_ranged_notable2670|Watchtowers]"])json")},
        {tab},
        false);
    QVERIFY(offered("Allocates Watchtowers"));
    QVERIFY(!offered("#% reduced Hiring Fee"));

    const auto delta = belt("delta",
                            R"json("explicitMods": [{"description": "9% reduced Hiring Fee"}])json");
    fixture.itemsManager->onTabRefreshed(tab, {delta});
    QVERIFY(offered("#% reduced Hiring Fee"));
    QVERIFY(offered("Allocates Watchtowers"));
    QCOMPARE(held->text(), "Free typed mod");
}

// #778: a row marked as naming no mod loses the mark when a snapshot or a
// tab's delta brings an item with that name, which the row then finds, and
// has it again when newly loaded game data starts the names over.
void MainWindowTest::modRowIsMarkedWhileNoListHasItsName()
{
    MainWindowFixture fixture;
    auto *addButton = fixture.window->findChild<QPushButton *>("modsAddButton");
    QVERIFY(addButton);
    addButton->click();
    addButton->click();
    const auto boxes = fixture.window->findChildren<QLineEdit *>("modsRowName");
    QCOMPARE(boxes.size(), 2);
    boxes.at(0)->setText("Allocates Watchtowers");
    boxes.at(1)->setText("#% reduced Hiring Fee");
    const auto marked = [&boxes] {
        QList<bool> marks;
        for (const QLineEdit *box : boxes) {
            marks << !box->styleSheet().isEmpty();
        }
        return marks;
    };
    QCOMPARE(marked(), QList<bool>({true, true}));

    const ItemLocation tab = makeTestStashLocation();
    const auto belt = [&fixture, &tab](const QString &id, const QString &lines) {
        return makeBeltWithMods(*fixture.gameData, tab, id, lines);
    };
    fixture.itemsManager
        ->onItemsRefreshed({belt("whole", R"json("enchantMods": ["Allocates Watchtowers"])json")},
                           {tab},
                           false);
    QCOMPARE(marked(), QList<bool>({false, true}));
    fixture.itemsManager->onTabRefreshed(
        tab,
        {belt("delta", R"json("explicitMods": [{"description": "9% reduced Hiring Fee"}])json")});
    QCOMPARE(marked(), QList<bool>({false, false}));

    fixture.window->onGameDataLoaded(fixture.gameData);
    QCOMPARE(marked(), QList<bool>({true, true}));
}

// #541, ruled 2026-12-07: the Mods filter's list offers the names that more
// of the loaded items have first. The items are counted when a snapshot
// arrives and when a refresh ends without one, the items its deltas left
// then; a delta by itself changes no order, so the list keeps its order
// while a refresh runs. The window's game data has no stat translations,
// so each line is filed under its own text, which is here the name the game
// data has for it. Uncounted, the three names come shortest first: "+# to
// maximum Life", "#% increased maximum Life", "Regenerate # Life per
// second".
void MainWindowTest::modsListIsInTheOrderOfTheLoadedItems()
{
    MainWindowFixture fixture;
    auto *addButton = fixture.window->findChild<QPushButton *>("modsAddButton");
    QVERIFY(addButton);
    addButton->click();
    auto *box = fixture.window->findChild<QLineEdit *>("modsRowName");
    QVERIFY(box);
    // What the list offers for "life", typed in place of what the box holds,
    // without the pseudo-mods, which are the game data's only names.
    const auto offered = [box, &fixture] {
        box->selectAll();
        QTest::keyClicks(box, "life");
        const QAbstractItemView *list = box->findChild<QCompleter *>()->popup();
        QStringList names;
        for (int row = 0; list->isVisible() && row < list->model()->rowCount(); ++row) {
            const QString name = list->model()->index(row, 0).data().toString();
            if (!fixture.gameData->isModName(name)) {
                names << name;
            }
        }
        return names;
    };
    QCOMPARE(offered(), QStringList());

    const ItemLocation tab = makeTestStashLocation();
    const auto belt = [&fixture, &tab](const QString &id, const QStringList &lines) {
        QStringList mods;
        for (const QString &line : lines) {
            mods << QString(R"json({"description": "%1"})json").arg(line);
        }
        return makeBeltWithMods(*fixture.gameData,
                                tab,
                                id,
                                QString(R"json("explicitMods": [%1])json").arg(mods.join(',')));
    };
    const QString life = "+# to maximum Life";
    const QString increased = "#% increased maximum Life";
    const QString regen = "Regenerate # Life per second";
    // The names in this order, and after them, in the same one, those of
    // the explicit mods, which all the lines are.
    const auto inOrder = [](const QStringList &names) {
        QStringList all = names;
        for (const QString &name : names) {
            all << "explicit " + name;
        }
        return all;
    };

    // The start-up snapshot: two items regenerate, one has the other two.
    fixture.itemsManager
        ->onItemsRefreshed({belt("regen-1", {"Regenerate 30 Life per second"}),
                            belt("regen-2", {"Regenerate 12.5 Life per second"}),
                            belt("life-1", {"+92 to maximum Life", "8% increased maximum Life"})},
                           {tab},
                           true);
    QCOMPARE(offered(), inOrder({regen, life, increased}));

    // A refresh's delta leaves the tab with other items. The order waits
    // for the refresh's end.
    fixture.itemsManager->onTabRefreshed(tab,
                                         {belt("increased-1", {"8% increased maximum Life"}),
                                          belt("increased-2", {"10% increased maximum Life"}),
                                          belt("life-2", {"+75 to maximum Life"})});
    QCOMPARE(offered(), inOrder({regen, life, increased}));

    // The refresh fails, so no snapshot follows: the items the delta left
    // are counted.
    fixture.window->onRefreshFinished(RefreshOutcome{FailedRefresh{RateLimit::FetchError{}}});
    QCOMPARE(offered(), inOrder({increased, life, regen}));

    // A refresh that completes ends with its snapshot.
    fixture.itemsManager->onItemsRefreshed({belt("life-3", {"+61 to maximum Life"}),
                                            belt("life-4", {"+75 to maximum Life"}),
                                            belt("regen-3", {"Regenerate 7.2 Life per second"})},
                                           {tab},
                                           false);
    fixture.window->onRefreshFinished(RefreshOutcome{CompletedRefresh{}});
    QCOMPARE(offered(), inOrder({life, regen, increased}));
}

void MainWindowTest::eachSearchKeepsItsOwnSelectionModel()
{
    // #298: each search keeps one selection model for as long as it lives,
    // and the view is given it when the search is shown. Before, every
    // switch gave the view a new one (QAbstractItemView::setModel makes
    // one and deletes none) and released the old. The view's own are still
    // released, so none piles up; a search's goes when the search does,
    // shown or not.
    MainWindowFixture fixture;
    auto *tabs = findSearchTabs(*fixture.window);
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    QVERIFY(tabs);
    QVERIFY(tree);
    QCOMPARE(tabs->currentIndex(), 0);
    const auto viewsOwn = [tree] {
        return tree->findChildren<QItemSelectionModel *>(Qt::FindDirectChildrenOnly).size();
    };

    QPointer<QItemSelectionModel> first = tree->selectionModel();
    QVERIFY(first);
    tabs->setCurrentIndex(1); // "+": Search 2
    QPointer<QItemSelectionModel> second = tree->selectionModel();
    QVERIFY(second);
    QVERIFY(second != first);
    QVERIFY(first);
    tabs->setCurrentIndex(0);
    QCOMPARE(tree->selectionModel(), first.data());
    tabs->setCurrentIndex(1);
    QCOMPARE(tree->selectionModel(), second.data());
    QTRY_COMPARE_WITH_TIMEOUT(viewsOwn(), 0, 500);

    // Search 2 is deleted while shown: Search 1 is shown with its own.
    fixture.window->onDeleteTabClicked(1);
    QVERIFY(second.isNull());
    QCOMPARE(tabs->currentIndex(), 0);
    QCOMPARE(tree->selectionModel(), first.data());

    // Search 1 is deleted from the background.
    tabs->setCurrentIndex(1); // "+": Search 3
    QPointer<QItemSelectionModel> third = tree->selectionModel();
    QVERIFY(third && (third != first));
    fixture.window->onDeleteTabClicked(0);
    QVERIFY(first.isNull());
    QCOMPARE(tree->selectionModel(), third.data());
    QTRY_COMPARE_WITH_TIMEOUT(viewsOwn(), 0, 500);
}

void MainWindowTest::missingItemImageShowsNoImage()
{
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    auto *label = fixture.window->findChild<QLabel *>("imageLabel");
    QVERIFY(tree);
    QVERIFY(label);
    QSignalSpy requested(fixture.window.get(), &MainWindow::getImage);

    const ItemLocation tab = makeTestStashLocation("stash-image", "Image Tab", 0);
    Items items;
    items.push_back(makeMainWindowItem("image-item", "Pictured", "Sword", tab));
    fixture.itemsManager->onItemsRefreshed(items, {tab}, false);
    const QModelIndex bucket = findBucket(*tree->model(), tab.getHeader());
    const QModelIndex row = findItemRow(*tree->model(), bucket, "Pictured Sword");
    QVERIFY(row.isValid());
    tree->selectionModel()->setCurrentIndex(row,
                                            QItemSelectionModel::ClearAndSelect
                                                | QItemSelectionModel::Rows);
    QTRY_COMPARE_WITH_TIMEOUT(requested.count(), 1, 1000);
    QCOMPARE(label->text(), QString("Loading..."));

    // The cache finished without an image (a failed or undecodable fetch).
    fixture.window->onImageFetched(requested.at(0).at(0).toString());
    QCOMPARE(label->text(), QString("No image"));
}

void MainWindowTest::relativeIconShowsFetchedImage()
{
    // The details panel requests a relative icon under the CDN prefix; the
    // fetched-image handler must recognise that url as the current item's.
    // Whether the game still sends relative icons is not known; the code
    // handles them, so the test covers that branch.
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    auto *label = fixture.window->findChild<QLabel *>("imageLabel");
    QVERIFY(tree);
    QVERIFY(label);
    QSignalSpy requested(fixture.window.get(), &MainWindow::getImage);

    const ItemLocation tab = makeTestStashLocation("stash-relative", "Relative Tab", 0);
    const QByteArray json = R"json({
        "baseType": "Ring",
        "frameType": 2,
        "frameTypeId": "Rare",
        "h": 1,
        "icon": "/image/Art/2DItems/Rings/Ring1.png",
        "id": "relative-item",
        "identified": true,
        "ilvl": 1,
        "name": "Relative",
        "typeLine": "Ring",
        "verified": false,
        "w": 1,
        "x": 0,
        "y": 0
    })json";
    Items items;
    items.push_back(
        std::make_shared<Item>(makeTestItem(*mainWindowTestGameData(), json.constData(), tab)));
    fixture.itemsManager->onItemsRefreshed(items, {tab}, false);
    const QModelIndex bucket = findBucket(*tree->model(), tab.getHeader());
    const QModelIndex row = findItemRow(*tree->model(), bucket, "Relative Ring");
    QVERIFY(row.isValid());
    tree->selectionModel()->setCurrentIndex(row,
                                            QItemSelectionModel::ClearAndSelect
                                                | QItemSelectionModel::Rows);
    QTRY_COMPARE_WITH_TIMEOUT(requested.count(), 1, 1000);
    const QString url = requested.at(0).at(0).toString();
    QVERIFY2(url.startsWith("http"), qPrintable(url));

    // Put the image where ImageCache keeps it, then report the fetch done.
    QImage image(47, 47, QImage::Format_ARGB32);
    image.fill(Qt::red);
    QVERIFY(image.save(fixture.tempDir.filePath("cache/" + Util::md5(url) + ".png")));
    QVERIFY(fixture.imageCache->contains(url));
    fixture.window->onImageFetched(url);
    QVERIFY(!label->pixmap().isNull());
}

// The real reply of character-guardian.json, published as one bucket: the items
// the details panel tests select from.
static Items publishGuardianCharacter(MainWindowFixture &fixture, ItemLocation &location)
{
    const auto character = json::readCharacter(readScene("character-guardian.json"));
    if (!character) {
        qFatal("publishGuardianCharacter: cannot parse character-guardian.json");
    }
    location = ItemLocation(*character, "pc");
    Items items;
    appendWireItems(*mainWindowTestGameData(), *character, location, items);
    fixture.itemsManager->onItemsRefreshed(items, {location}, false);
    return items;
}

static std::shared_ptr<Item> findPublishedItem(const Items &items, const QString &pretty_name)
{
    for (const auto &item : items) {
        if (item->prettyName() == pretty_name) {
            return item;
        }
    }
    qFatal("findPublishedItem: no %s", qPrintable(pretty_name));
}

// #298 step 3 pins the item details panel before it leaves the window: what
// it shows for the current item, for a bucket header and for nothing, and
// what its Path of Building button copies.
void MainWindowTest::itemDetailsFollowTheCurrentRow()
{
    MainWindowFixture fixture;
    auto &window = *fixture.window;
    auto *tree = window.findChild<QTreeView *>("treeView");
    auto *nameLabel = window.findChild<QLabel *>("nameLabel");
    auto *imageLabel = window.findChild<QLabel *>("imageLabel");
    auto *locationLabel = window.findChild<QLabel *>("locationLabel");
    auto *minimapLabel = window.findChild<QLabel *>("minimapLabel");
    auto *tooltip = window.findChild<QWidget *>("itemTooltipWidget");
    auto *buttons = window.findChild<QWidget *>("itemButtonsWidget");
    auto *firstLine = window.findChild<QLabel *>("itemNameFirstLine");
    auto *secondLine = window.findChild<QLabel *>("itemNameSecondLine");
    auto *properties = window.findChild<QLabel *>("propertiesLabel");
    auto *text = window.findChild<QLabel *>("itemTextTooltip");
    auto *pob = window.findChild<QPushButton *>("pobTooltipButton");
    QVERIFY(tree && nameLabel && imageLabel && locationLabel && minimapLabel);
    QVERIFY(tooltip && buttons && firstLine && secondLine && properties && text && pob);

    // Whether the panel shows an item's details, or only its name line.
    const auto showsItem = [&] {
        return nameLabel->isHidden() && !imageLabel->isHidden() && !minimapLabel->isHidden()
               && !locationLabel->isHidden() && !tooltip->isHidden() && !buttons->isHidden();
    };
    const auto showsNameOnly = [&] {
        return !nameLabel->isHidden() && imageLabel->isHidden() && minimapLabel->isHidden()
               && locationLabel->isHidden() && tooltip->isHidden() && buttons->isHidden()
               && !pob->isEnabled();
    };
    const auto infoFor = [](const Item &item, bool fancy) {
        const QString key = itemFrameStyleFor(item.frameType(), item.name().isEmpty()).separator_key;
        return generateItemInfo(item, key, fancy);
    };

    QCOMPARE(nameLabel->text(), QString("Select an item"));
    QVERIFY(showsNameOnly());

    ItemLocation location;
    const Items items = publishGuardianCharacter(fixture, location);
    const QModelIndex bucket = findBucket(*tree->model(), location.getHeader());
    QVERIFY(bucket.isValid());
    tree->expand(bucket);
    const auto select = [&](const QModelIndex &index) {
        tree->selectionModel()->setCurrentIndex(index,
                                                QItemSelectionModel::ClearAndSelect
                                                    | QItemSelectionModel::Rows);
    };

    // A unique belt, which Path of Building takes: its details follow it
    // after the selection settles.
    const auto belt = findPublishedItem(items, "Darkness Enthroned Stygian Vise");
    QVERIFY(belt->wearable());
    select(findItemRow(*tree->model(), bucket, belt->prettyName()));
    QVERIFY(!showsItem()); // deferred: a run of selections renders once
    QTRY_VERIFY_WITH_TIMEOUT(showsItem(), 1000);
    QVERIFY(!firstLine->isHidden());
    QCOMPARE(firstLine->text(), belt->name());
    QCOMPARE(secondLine->text(), belt->typeLine());
    QCOMPARE(properties->text(), infoFor(*belt, true));
    QCOMPARE(text->text(), infoFor(*belt, false));
    QCOMPARE(locationLabel->text(), location.getHeader());
    QCOMPARE(imageLabel->text(), QString("Loading..."));
    QCOMPARE(imageLabel->size(), QSize(belt->w(), belt->h()) * PIXELS_PER_SLOT);
    QVERIFY(!minimapLabel->pixmap().isNull());
    QVERIFY(pob->isEnabled());

    QApplication::clipboard()->clear();
    pob->click();
    QCOMPARE(QApplication::clipboard()->text(), belt->gameText());

    // A magic map: one name line, and nothing for Path of Building.
    const auto map = findPublishedItem(items, "Map of Venom (Tier 16)");
    QVERIFY(!map->wearable());
    select(findItemRow(*tree->model(), bucket, map->prettyName()));
    QTRY_COMPARE_WITH_TIMEOUT(secondLine->text(), map->typeLine(), 1000);
    QVERIFY(showsItem());
    QVERIFY(firstLine->isHidden());
    QCOMPARE(properties->text(), infoFor(*map, true));
    QCOMPARE(imageLabel->size(), QSize(map->w(), map->h()) * PIXELS_PER_SLOT);
    QVERIFY(!pob->isEnabled());

    // The bucket header: its name only.
    select(bucket);
    QCOMPARE(nameLabel->text(), location.getHeader());
    QVERIFY(showsNameOnly());

    // An item selected and then a header before the item's details were
    // drawn: the header stays.
    select(findItemRow(*tree->model(), bucket, belt->prettyName()));
    select(bucket);
    // Past the details pane's timer, were it running.
    settleEvents();
    QCOMPARE(nameLabel->text(), location.getHeader());
    QVERIFY(showsNameOnly());

    // The selected item leaves the results: nothing is selected.
    select(findItemRow(*tree->model(), bucket, belt->prettyName()));
    QTRY_VERIFY_WITH_TIMEOUT(showsItem(), 1000);
    auto *name = findNameFilter(window);
    QVERIFY(name);
    name->setFocus();
    QTest::keyClicks(name, "Map of Venom");
    window.onSearchFormChange();
    QCOMPARE(nameLabel->text(), QString("Select an item"));
    QVERIFY(showsNameOnly());
    // Past the details pane's timer, were it running.
    settleEvents();
    QVERIFY(showsNameOnly());
}

// The tree's context menu copies the item that was right-clicked, as the
// details pane's button does, and only an item Path of Building takes.
void MainWindowTest::contextMenuCopiesTheItemForPathOfBuilding()
{
    MainWindowFixture fixture;
    auto &window = *fixture.window;
    auto *tree = window.findChild<QTreeView *>("treeView");
    QVERIFY(tree);
    // The context menu has no parent widget; it is found as AppFixture's
    // menuAction finds it.
    QAction *found = nullptr;
    for (QWidget *widget : QApplication::allWidgets()) {
        if (const auto *menu = qobject_cast<QMenu *>(widget)) {
            for (QAction *action : menu->actions()) {
                if (action->text() == "Copy for PoB") {
                    found = action;
                }
            }
        }
    }
    QVERIFY(found);
    QAction &copy = *found;
    QVERIFY(!copy.isEnabled());

    ItemLocation location;
    const Items items = publishGuardianCharacter(fixture, location);
    const QModelIndex bucket = findBucket(*tree->model(), location.getHeader());
    QVERIFY(bucket.isValid());
    tree->expand(bucket);
    // Shown, so that the rows are where a click lands.
    window.resize(900, 500);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    const auto rightClick = [&](const QModelIndex &index) {
        tree->scrollTo(index);
        const QPoint at = tree->visualRect(index).center();
        QTest::mouseClick(tree->viewport(), Qt::RightButton, Qt::NoModifier, at);
    };

    const auto belt = findPublishedItem(items, "Darkness Enthroned Stygian Vise");
    QVERIFY(belt->wearable());
    rightClick(findItemRow(*tree->model(), bucket, belt->prettyName()));
    QVERIFY(copy.isEnabled());
    QApplication::clipboard()->clear();
    copy.trigger();
    QCOMPARE(QApplication::clipboard()->text(), belt->gameText());

    // A map: nothing for Path of Building.
    const auto map = findPublishedItem(items, "Map of Venom (Tier 16)");
    QVERIFY(!map->wearable());
    rightClick(findItemRow(*tree->model(), bucket, map->prettyName()));
    QVERIFY(!copy.isEnabled());

    // A bucket header: no item.
    rightClick(bucket);
    QVERIFY(!copy.isEnabled());
}

// The tab the details open on (Tooltip, Text or Hide) is remembered.
void MainWindowTest::itemDetailsTabIsASetting()
{
    MainWindowFixture fixture;
    auto *tabs = fixture.window->findChild<QTabWidget *>("itemInfoTypeTabs");
    QVERIFY(tabs);
    QCOMPARE(tabs->count(), 3);
    QCOMPARE(tabs->currentIndex(), 0);

    tabs->setCurrentIndex(1);
    QCOMPARE(fixture.settings->value("tooltip_tab").toInt(), 1);
    tabs->setCurrentIndex(2);
    QCOMPARE(fixture.settings->value("tooltip_tab").toInt(), 2);

    fixture.settings->setValue("tooltip_tab", 1);
    fixture.window->loadSettings();
    QCOMPARE(tabs->currentIndex(), 1);
}

// #972: at the size the window opens with, the panel on the right shows an
// item's tooltip whole. No tooltip is narrower than its header, about 390
// pixels, and the panel opened narrower than that: every tooltip was cut off
// on the right, the first one a newcomer saw among them. The panel opens wide
// enough for a tooltip of up to 500 pixels, which most gear is; a gem's
// description, and gear with a long line, runs wider and scrolls. The items
// are those of a real character.
void MainWindowTest::aTooltipIsShownWholeAtTheDefaultSize()
{
    MainWindowFixture fixture;
    auto &window = *fixture.window;
    auto *tree = window.findChild<QTreeView *>("treeView");
    auto *scroll = window.findChild<QScrollArea *>("scrollArea");
    auto *tooltip = window.findChild<QWidget *>("itemTooltipWidget");
    auto *secondLine = window.findChild<QLabel *>("itemNameSecondLine");
    QVERIFY(tree && scroll && tooltip && secondLine);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    QCOMPARE(window.size(), QSize(1280, 720));

    ItemLocation location;
    publishGuardianCharacter(fixture, location);
    const QModelIndex bucket = findBucket(*tree->model(), location.getHeader());
    tree->expand(bucket);
    int shown_whole = 0;
    for (int r = 0; r < tree->model()->rowCount(bucket); ++r) {
        const QModelIndex row = tree->model()->index(r, 0, bucket);
        const QString name = row.data().toString();
        tree->selectionModel()->setCurrentIndex(row,
                                                QItemSelectionModel::ClearAndSelect
                                                    | QItemSelectionModel::Rows);
        // The panel draws the row's item: the row's name holds its type line.
        QTRY_VERIFY2_WITH_TIMEOUT(!tooltip->isHidden() && !secondLine->text().isEmpty()
                                      && name.contains(secondLine->text()),
                                  qPrintable(name),
                                  1000);
        if (tooltip->sizeHint().width() > 500) {
            continue;
        }
        ++shown_whole;
        // The panel is laid out again for the item, and its scroll bars with
        // it, which can take a turn of the event loop after a wider item.
        QTRY_VERIFY2_WITH_TIMEOUT(scroll->horizontalScrollBar()->maximum() == 0,
                                  qPrintable(
                                      QString("%1: its tooltip is %2 wide, the panel shows %3")
                                          .arg(name)
                                          .arg(tooltip->sizeHint().width())
                                          .arg(scroll->viewport()->width())),
                                  1000);
    }
    // Most of what the character holds, the Stygian Vise among it.
    QVERIFY2(shown_whole >= 10, qPrintable(QString::number(shown_whole)));
}

// The Upload to imgur button posts the drawn tooltip and copies the link the
// reply names; the button says so while the upload runs.
void MainWindowTest::itemDetailsUploadToImgur()
{
    MainWindowFixture fixture(MainWindowFixture::Network::Fake);
    auto &network = static_cast<FakeNetworkManager &>(*fixture.networkManager);
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    auto *tooltip = fixture.window->findChild<QWidget *>("itemTooltipWidget");
    auto *upload = fixture.window->findChild<QPushButton *>("uploadTooltipButton");
    QVERIFY(tree && tooltip && upload);
    QCOMPARE(upload->text(), QString("Upload to imgur"));

    ItemLocation location;
    const Items items = publishGuardianCharacter(fixture, location);
    const QModelIndex bucket = findBucket(*tree->model(), location.getHeader());
    tree->expand(bucket);
    const QModelIndex row = findItemRow(*tree->model(), bucket, "Darkness Enthroned Stygian Vise");
    QVERIFY(row.isValid());
    tree->selectionModel()->setCurrentIndex(row,
                                            QItemSelectionModel::ClearAndSelect
                                                | QItemSelectionModel::Rows);
    QTRY_VERIFY_WITH_TIMEOUT(!tooltip->isHidden(), 1000);

    const int sent = network.count();
    upload->click();
    QCOMPARE(upload->text(), QString("Uploading..."));
    QVERIFY(!upload->isEnabled());
    QCOMPARE(network.count(), sent + 1);
    const auto &post = network.sent(size_t(sent));
    QCOMPARE(post.op, QNetworkAccessManager::PostOperation);
    QCOMPARE(post.request.url(), QUrl("https://api.imgur.com/3/upload/"));
    QCOMPARE(post.request.rawHeader("Authorization"), QByteArray("Client-ID d6d2d8a0437a90f"));
    QCOMPARE(post.request.transferTimeoutAsDuration(), kImgurUploadTimeout);
    QVERIFY(post.reply);

    // The shape of the example upload reply in Imgur's v3 API documentation.
    QApplication::clipboard()->clear();
    post.reply->finish(
        {},
        200,
        QNetworkReply::NoError,
        R"json({"data":{"id":"orunSTu","title":null,"description":null,"datetime":1495556889,"type":"image/png","animated":false,"width":1,"height":1,"size":42,"views":0,"bandwidth":0,"vote":null,"favorite":false,"nsfw":null,"section":null,"account_url":null,"account_id":0,"is_ad":false,"in_most_viral":false,"tags":[],"ad_type":0,"ad_url":"","in_gallery":false,"deletehash":"x70po4w7BVvSUzZ","name":"","link":"https://i.imgur.com/orunSTu.png"},"success":true,"status":200})json");
    QCOMPARE(upload->text(), QString("Upload to imgur"));
    QVERIFY(upload->isEnabled());
    QCOMPARE(QApplication::clipboard()->text(), QString("https://i.imgur.com/orunSTu.png"));
}

void MainWindowTest::itemsRefreshDefersBackgroundSearchesToActivation()
{
    MainWindowFixture fixture;
    auto *tabs = findSearchTabs(*fixture.window);
    auto *name = findNameFilter(*fixture.window);
    QVERIFY(tabs);
    QVERIFY(name);

    const ItemLocation alphaTab = makeTestStashLocation("stash-alpha", "Alpha Tab", 0);
    const ItemLocation betaTab = makeTestStashLocation("stash-beta", "Beta Tab", 1);
    Items initialItems;
    initialItems.push_back(makeMainWindowItem("alpha-one", "Alpha One", "Sword", alphaTab));
    initialItems.push_back(makeMainWindowItem("beta-one", "Beta One", "Shield", betaTab));
    fixture.itemsManager->onItemsRefreshed(initialItems, {alphaTab, betaTab}, false);

    name->setFocus();
    QTest::keyClicks(name, "alpha");
    tabs->setCurrentIndex(1);

    Items changedItems = initialItems;
    changedItems.push_back(makeMainWindowItem("alpha-two", "Alpha Two", "Axe", alphaTab));
    fixture.itemsManager->onItemsRefreshed(changedItems, {alphaTab, betaTab}, false);

    // The snapshot does not refilter background searches (D3): Search 1 keeps
    // its last-rendered caption while the active search reconciles.
    QCOMPARE(tabs->tabText(0), "Search 1 [1]");
    QCOMPARE(tabs->tabText(1), "Search 2 [3]");

    // F33's guarantee is preserved where the user can see it: activation
    // consumes the items-dirty flag and refilters (rule 1), so the search
    // is fresh the moment it is shown.
    tabs->setCurrentIndex(0);
    QCOMPARE(tabs->tabText(0), "Search 1 [2]");
}

void MainWindowTest::pendingEditFollowsOutgoingSearch()
{
    MainWindowFixture fixture;
    auto *tabs = findSearchTabs(*fixture.window);
    auto *name = findNameFilter(*fixture.window);
    QVERIFY(tabs);
    QVERIFY(name);

    const ItemLocation alphaTab = makeTestStashLocation("stash-alpha", "Alpha Tab", 0);
    const ItemLocation betaTab = makeTestStashLocation("stash-beta", "Beta Tab", 1);
    Items items;
    items.push_back(makeMainWindowItem("alpha-item", "Alpha", "Sword", alphaTab));
    items.push_back(makeMainWindowItem("beta-item", "Beta", "Shield", betaTab));
    fixture.itemsManager->onItemsRefreshed(items, {alphaTab, betaTab}, false);

    name->setFocus();
    QTest::keyClicks(name, "alpha");
    // No elapsed-time wait: onTabChange synchronously flushes the 350ms
    // debounce while Search 1 is still the outgoing search, and the flushed
    // caption targets Search 1's own tab (F41).
    tabs->setCurrentIndex(1);
    QCOMPARE(tabs->tabText(0), "Search 1 [1]");
    tabs->setCurrentIndex(0);

    // Re-activating renders the saved caption through the widget tree.
    QCOMPARE(tabs->tabText(0), "Search 1 [1]");
}

void MainWindowTest::deleteTabDance()
{
    {
        MainWindowFixture fixture;
        auto *tabs = findSearchTabs(*fixture.window);
        QVERIFY(tabs);
        QCOMPARE(tabs->count(), 2);

        const QRect onlySearch = tabs->tabRect(0);
        QVERIFY(onlySearch.isValid());
        QTest::mouseClick(tabs, Qt::MiddleButton, Qt::NoModifier, onlySearch.center());

        QCOMPARE(tabs->count(), 2);
        QVERIFY(tabs->tabText(0).startsWith("Search 2"));
        QCOMPARE(tabs->tabText(1), "+");
    }

    {
        MainWindowFixture fixture;
        auto *tabs = findSearchTabs(*fixture.window);
        QVERIFY(tabs);

        tabs->setCurrentIndex(1);
        tabs->setCurrentIndex(2);
        QCOMPARE(tabs->count(), 4);
        QCOMPARE(tabs->currentIndex(), 2);

        const QRect currentSearch = tabs->tabRect(2);
        QVERIFY(currentSearch.isValid());
        QTest::mouseClick(tabs, Qt::MiddleButton, Qt::NoModifier, currentSearch.center());

        QCOMPARE(tabs->count(), 3);
        QCOMPARE(tabs->currentIndex(), 1);
        QVERIFY(tabs->tabText(1).startsWith("Search 2"));
    }
}

void MainWindowTest::currentViewStatePins()
{
    {
        MainWindowFixture fixture;
        auto *tabs = findSearchTabs(*fixture.window);
        auto *tree = fixture.window->findChild<QTreeView *>("treeView");
        auto *name = findNameFilter(*fixture.window);
        QVERIFY(tabs);
        QVERIFY(tree);
        QVERIFY(name);

        const ItemLocation alphaTab = makeTestStashLocation("stash-alpha", "Alpha Tab", 0);
        const ItemLocation betaTab = makeTestStashLocation("stash-beta", "Beta Tab", 1);
        Items items;
        items.push_back(makeMainWindowItem("alpha-item", "Alpha", "Sword", alphaTab));
        items.push_back(makeMainWindowItem("beta-item", "Beta", "Shield", betaTab));
        fixture.itemsManager->onItemsRefreshed(items, {alphaTab, betaTab}, false);

        const QModelIndex bucket = findBucket(*tree->model(), alphaTab.getHeader());
        QVERIFY(bucket.isValid());
        tree->expand(bucket);
        QVERIFY(tree->isExpanded(bucket));
        const QModelIndex item = tree->model()->index(0, 0, bucket);
        QVERIFY(item.isValid());
        tree->selectionModel()->setCurrentIndex(item,
                                                QItemSelectionModel::ClearAndSelect
                                                    | QItemSelectionModel::Rows);

        tabs->setCurrentIndex(1);
        name->setFocus();
        QTest::keyClicks(name, "beta");
        tabs->setCurrentIndex(0);
        const QModelIndex restoredBucket = findBucket(*tree->model(), alphaTab.getHeader());
        QVERIFY(restoredBucket.isValid());
        QVERIFY(tree->isExpanded(restoredBucket));
        const QModelIndexList selectedRows = tree->selectionModel()->selectedRows();
        QCOMPARE(selectedRows.size(), 1);
        QCOMPARE(selectedRows.front().data().toString(), "Alpha Sword");
    }

    {
        MainWindowFixture fixture;
        auto *tabs = findSearchTabs(*fixture.window);
        auto *tree = fixture.window->findChild<QTreeView *>("treeView");
        auto *name = findNameFilter(*fixture.window);
        auto *nameLabel = fixture.window->findChild<QLabel *>("nameLabel");
        auto *buyoutType = fixture.window->findChild<MenuChoiceButton *>("buyoutTypeButton");
        auto *buyoutCurrency = fixture.window->findChild<MenuChoiceButton *>(
            "buyoutCurrencyButton");
        auto *buyoutValue = fixture.window->findChild<QLineEdit *>("buyoutValueLineEdit");
        QVERIFY(tabs);
        QVERIFY(tree);
        QVERIFY(name);
        QVERIFY(nameLabel);
        QVERIFY(buyoutType);
        QVERIFY(buyoutCurrency);
        QVERIFY(buyoutValue);

        const ItemLocation alphaTab = makeTestStashLocation("stash-alpha", "Alpha Tab", 0);
        const ItemLocation betaTab = makeTestStashLocation("stash-beta", "Beta Tab", 1);
        Items items;
        items.push_back(makeMainWindowItem("alpha-item", "Alpha", "Sword", alphaTab));
        items.push_back(makeMainWindowItem("beta-item", "Beta", "Shield", betaTab));
        fixture.itemsManager->onItemsRefreshed(items, {alphaTab, betaTab}, false);

        name->setFocus();
        QTest::keyClicks(name, "alpha");
        tabs->setCurrentIndex(1);
        QTest::keyClicks(name, "beta");
        tabs->setCurrentIndex(0);
        fixture.buyoutFixture.manager->setTab(alphaTab, makeChaosBuyout(7));

        const QModelIndex alphaBucket = findBucket(*tree->model(), alphaTab.getHeader());
        QVERIFY(alphaBucket.isValid());
        tree->selectionModel()->setCurrentIndex(alphaBucket,
                                                QItemSelectionModel::ClearAndSelect
                                                    | QItemSelectionModel::Rows);
        QCOMPARE(nameLabel->text(), alphaTab.getHeader());
        QCOMPARE(buyoutValue->text(), "7");

        tabs->setCurrentIndex(1);
        QVERIFY(!findBucket(*tree->model(), alphaTab.getHeader()).isValid());
        QVERIFY(findBucket(*tree->model(), betaTab.getHeader()).isValid());
        QCOMPARE(nameLabel->text(), "Select an item");
        // No row, no type: not [Inherit] either, which is a row's (#638).
        QCOMPARE(buyoutType->shownEntry(), -1);
        QCOMPARE(buyoutType->text(), QString());
        QCOMPARE(buyoutCurrency->shownEntry(), -1);
        QCOMPARE(buyoutCurrency->text(), QString());
        QCOMPARE(buyoutValue->text(), "");
        QVERIFY(!buyoutType->isEnabled());
        QVERIFY(!buyoutCurrency->isEnabled());
        QVERIFY(!buyoutValue->isEnabled());

        tabs->setCurrentIndex(0);
        QCOMPARE(nameLabel->text(), alphaTab.getHeader());
        QCOMPARE(buyoutValue->text(), "7");
        // The restored bucket is highlighted in the tree, not just named in
        // the panel (F43).
        const QModelIndex restoredBucket = findBucket(*tree->model(), alphaTab.getHeader());
        QVERIFY(restoredBucket.isValid());
        const QModelIndexList selectedRows = tree->selectionModel()->selectedRows();
        QCOMPARE(selectedRows.size(), 1);
        QCOMPARE(selectedRows.front(), restoredBucket);
    }

    {
        MainWindowFixture fixture;
        auto *tree = fixture.window->findChild<QTreeView *>("treeView");
        QVERIFY(tree);

        const ItemLocation alphaTab = makeTestStashLocation("stash-alpha", "Alpha Tab", 0);
        Items items;
        items.push_back(makeMainWindowItem("zulu-item", "Zulu", "Sword", alphaTab));
        items.push_back(makeMainWindowItem("alpha-item", "Alpha", "Sword", alphaTab));
        items.push_back(makeMainWindowItem("middle-item", "Middle", "Sword", alphaTab));
        fixture.itemsManager->onItemsRefreshed(items, {alphaTab}, false);

        auto *model = tree->model();
        const QModelIndex bucket = model->index(0, 0);
        const QModelIndex firstItem = model->index(0, 0, bucket);
        const QModelIndex secondItem = model->index(1, 0, bucket);
        QVERIFY(firstItem.isValid());
        QVERIFY(secondItem.isValid());

        tree->selectionModel()->setCurrentIndex(firstItem,
                                                QItemSelectionModel::ClearAndSelect
                                                    | QItemSelectionModel::Rows);
        tree->selectionModel()->select(secondItem,
                                       QItemSelectionModel::Select | QItemSelectionModel::Rows);
        QCOMPARE(tree->selectionModel()->selectedRows().size(), 2);
        QStringList initiallySelectedNames;
        for (const QModelIndex &selected : tree->selectionModel()->selectedRows()) {
            initiallySelectedNames.append(selected.data().toString());
        }
        initiallySelectedNames.sort();

        QSignalSpy layoutChanged(model, &QAbstractItemModel::layoutChanged);
        const Qt::SortOrder nextOrder = tree->header()->sortIndicatorOrder() == Qt::AscendingOrder
                                            ? Qt::DescendingOrder
                                            : Qt::AscendingOrder;
        // Drive the header's sort path without depending on geometry from an
        // unshown window.
        tree->header()->setSortIndicator(0, nextOrder);

        QCOMPARE(layoutChanged.count(), 1);
        const QModelIndexList selectedRows = tree->selectionModel()->selectedRows();
        QCOMPARE(selectedRows.size(), 2);
        QStringList selectedNames;
        for (const QModelIndex &selected : selectedRows) {
            selectedNames.append(selected.data().toString());
        }
        selectedNames.sort();
        QCOMPARE(selectedNames, initiallySelectedNames);
    }
}

// M2 D6: bucket identity is the stable (type, id) and each bucket renders the
// freshest metadata seen for that key. Mid-refresh deltas for a moved tab, a
// renamed tab, and a tab whose fresh position collides with an unrefreshed
// tab's stale position must produce exactly one bucket per stable tab id — no
// split, no stale header, no merge.
void MainWindowTest::bucketsKeyOnStableIdDuringRefresh()
{
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    QVERIFY(tree);

    const ItemLocation tabA = makeTestStashLocation("stash-aaaa", "Alpha", 0);
    const ItemLocation tabB = makeTestStashLocation("stash-bbbb", "Beta", 1);
    const ItemLocation tabC = makeTestStashLocation("stash-cccc", "Gamma", 2);
    const ItemLocation tabD = makeTestStashLocation("stash-dddd", "Delta", 3);
    Items items;
    items.push_back(makeMainWindowItem("item-a", "AlphaItem", "Sword", tabA));
    items.push_back(makeMainWindowItem("item-b", "BetaItem", "Shield", tabB));
    items.push_back(makeMainWindowItem("item-c", "GammaItem", "Axe", tabC));
    items.push_back(makeMainWindowItem("item-d", "DeltaItem", "Wand", tabD));
    fixture.itemsManager->onItemsRefreshed(items, {tabA, tabB, tabC, tabD}, false);

    // Mid-refresh deltas: A moves to position 5, B is renamed in place, and
    // C's fresh position collides with unrefreshed D's stale position 3.
    const ItemLocation movedA = makeTestStashLocation("stash-aaaa", "Alpha", 5);
    const ItemLocation renamedB = makeTestStashLocation("stash-bbbb", "Beta Renamed", 1);
    const ItemLocation collidedC = makeTestStashLocation("stash-cccc", "Gamma", 3);
    fixture.itemsManager
        ->onTabRefreshed(movedA, {makeMainWindowItem("item-a2", "AlphaItem", "Sword", movedA)});
    fixture.itemsManager
        ->onTabRefreshed(renamedB, {makeMainWindowItem("item-b2", "BetaItem", "Shield", renamedB)});
    fixture.itemsManager
        ->onTabRefreshed(collidedC, {makeMainWindowItem("item-c2", "GammaItem", "Axe", collidedC)});

    // Force a refilter of the current search mid-refresh (the delta path
    // lands separately; any refilter must bucket soundly).
    fixture.window->onSearchFormChange();

    const QAbstractItemModel *model = tree->model();
    QVERIFY(model);
    // Exactly one bucket per stable tab id: four tabs, four buckets.
    QCOMPARE(model->rowCount(), 4);
    QStringList headers;
    for (int row = 0; row < model->rowCount(); ++row) {
        headers.append(model->index(row, 0).data().toString());
    }
    // Fresh metadata renders: B under its new name, A at its new position
    // (after C and D, which collide on position 3 but never merge — the
    // stable id orders them deterministically).
    QCOMPARE(headers,
             QStringList(
                 {"#2, \"Beta Renamed\"", "#4, \"Gamma\"", "#4, \"Delta\"", "#6, \"Alpha\""}));
    // Each bucket holds exactly its tab's item: no split or merge moved an
    // item to a neighbor.
    QCOMPARE(visibleItemNames(*tree),
             QStringList({"BetaItem Shield", "GammaItem Axe", "DeltaItem Wand", "AlphaItem Sword"}));
}

// A delta not intersecting the current search performs no model operation;
// background searches are marked items-dirty, while the current search — which
// processed the delta by correctly adjudicating "no visible change" — stays
// clean, so switching away and back triggers no spurious refilter (D3).
void MainWindowTest::backgroundDeltaLeavesModelUntouched()
{
    MainWindowFixture fixture;
    auto *tabs = findSearchTabs(*fixture.window);
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    auto *name = findNameFilter(*fixture.window);
    QVERIFY(tabs && tree && name);

    const ItemLocation tabA = makeTestStashLocation("stash-aaaa", "Alpha", 0);
    const ItemLocation tabB = makeTestStashLocation("stash-bbbb", "Beta", 1);
    Items items;
    items.push_back(makeMainWindowItem("item-a", "AlphaItem", "Sword", tabA));
    items.push_back(makeMainWindowItem("item-b", "BetaItem", "Shield", tabB));
    fixture.itemsManager->onItemsRefreshed(items, {tabA, tabB}, false);

    // Search 2 unfiltered in the background; search 1 current, filtered to
    // alpha so tab B contributes nothing visible.
    tabs->setCurrentIndex(1);
    tabs->setCurrentIndex(0);
    name->setFocus();
    QTest::keyClicks(name, "alphaitem");
    // The form edit is debounced; wait for its refilter to land before
    // observing the delta path.
    QTRY_COMPARE_WITH_TIMEOUT(visibleItemNames(*tree), QStringList({"AlphaItem Sword"}), 2000);

    QAbstractItemModel *current_model = tree->model();
    QSignalSpy resets(current_model, &QAbstractItemModel::modelReset);

    // A delta for tab B: no visible source, no filter match — no model
    // operation on the current search, immediately or later.
    fixture.itemsManager
        ->onTabRefreshed(tabB, {makeMainWindowItem("item-b2", "BetaItem Two", "Shield", tabB)});
    QCOMPARE(resets.count(), 0);
    QCOMPARE(visibleItemNames(*tree), QStringList({"AlphaItem Sword"}));

    // The background search was marked dirty (rule 1 verbatim) and
    // refilters on activation...
    tabs->setCurrentIndex(1);
    QVERIFY(visibleItemNames(*tree).contains("BetaItem Two Shield"));
    // ...but the current search processed the delta and stayed clean: switching
    // back skips the refilter.
    QSignalSpy current_resets(current_model, &QAbstractItemModel::modelReset);
    tabs->setCurrentIndex(0);
    QCOMPARE(current_resets.count(), 0);
    QCOMPARE(visibleItemNames(*tree), QStringList({"AlphaItem Sword"}));
}

// An empty delta whose fetch source has visible rows removes exactly those rows
// immediately, as row operations, never a reset (D3). The metadata half rides
// the same delta: the location anchor renders even though the item half is
// empty.
void MainWindowTest::removalOnlyDeltaIntersects()
{
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    QVERIFY(tree);

    const ItemLocation tabA = makeTestStashLocation("stash-aaaa", "Alpha", 0);
    Items items;
    items.push_back(makeMainWindowItem("item-a", "AlphaItem", "Sword", tabA));
    fixture.itemsManager->onItemsRefreshed(items, {tabA}, false);
    QCOMPARE(visibleItemNames(*tree), QStringList({"AlphaItem Sword"}));

    QSignalSpy resets(tree->model(), &QAbstractItemModel::modelReset);
    QSignalSpy removals(tree->model(), &QAbstractItemModel::rowsRemoved);
    // The empty delta also carries a fresh anchor (renamed in place):
    // both halves of the intersection contract apply at once.
    fixture.itemsManager->onTabRefreshed(makeTestStashLocation("stash-aaaa", "Alpha Renamed", 0),
                                         {});

    // The rows leave now, by row operations; the bucket stays (deletion
    // is a snapshot-boundary effect) and renders the fresh name.
    QCOMPARE(resets.count(), 0);
    QCOMPARE(removals.count(), 1);
    QCOMPARE(visibleItemNames(*tree), QStringList());
    QCOMPARE(tree->model()->rowCount(), 1);
    const ItemLocation renamed = makeTestStashLocation("stash-aaaa", "Alpha Renamed", 0);
    QVERIFY(findBucket(*tree->model(), renamed.getHeader()).isValid());
}

// A childrenReconciled whose expected set excludes visible ghost children
// applies immediately as row removals scoped to the parent's bucket (D3) — no
// timer, no reset — and the applied state persists through a terminal failure
// (no final snapshot).
void MainWindowTest::childReconciliationIntersectsVisibleGhosts()
{
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    QVERIFY(tree);

    // A parent tab whose published items include one fetched from a child
    // source (a Map-style ghost candidate).
    const ItemLocation parent = makeTestStashLocation("stash-pppp", "Maps", 0);
    ItemLocation child_fetch = parent;
    child_fetch.setFetchId("child-0001");
    Items items;
    items.push_back(makeMainWindowItem("item-p", "ParentItem", "Sword", parent));
    items.push_back(makeMainWindowItem("item-m", "GhostItem", "Shield", child_fetch));
    fixture.itemsManager->onItemsRefreshed(items, {parent}, false);
    QCOMPARE(visibleItemNames(*tree).size(), 2);

    QSignalSpy resets(tree->model(), &QAbstractItemModel::modelReset);
    QSignalSpy removals(tree->model(), &QAbstractItemModel::rowsRemoved);

    // The reconciliation's expected set is the parent alone: the visible
    // ghost leaves now, by row removals scoped to the parent's bucket.
    fixture.itemsManager->onChildrenReconciled(parent,
                                               {FetchSourceKey{ItemLocationType::STASH,
                                                               "stash-pppp"}});
    QCOMPARE(resets.count(), 0);
    QCOMPARE(removals.count(), 1);
    QCOMPARE(visibleItemNames(*tree), QStringList({"ParentItem Sword"}));

    // A terminal failure follows — no final snapshot. The applied state
    // persists; nothing resurrects the ghost.
    fixture.window->onRefreshFinished(RefreshOutcome{FailedRefresh{RateLimit::FetchError{}}});
    QCOMPARE(resets.count(), 0);
    QCOMPARE(visibleItemNames(*tree), QStringList({"ParentItem Sword"}));
}

// Expansion is keyed by the stable (type, id), and a rename delta applies in
// place — dataChanged on the bucket row, no reset, no restore machinery — so
// the expanded tab keeps its expansion and renders the new name immediately
// (D3).
void MainWindowTest::expansionSurvivesRenameByStableKey()
{
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    QVERIFY(tree);

    const ItemLocation tabA = makeTestStashLocation("stash-aaaa", "Alpha", 0);
    const ItemLocation tabB = makeTestStashLocation("stash-bbbb", "Beta", 1);
    Items items;
    items.push_back(makeMainWindowItem("item-a", "AlphaItem", "Sword", tabA));
    items.push_back(makeMainWindowItem("item-b", "BetaItem", "Shield", tabB));
    fixture.itemsManager->onItemsRefreshed(items, {tabA, tabB}, false);

    const QModelIndex bucket = findBucket(*tree->model(), tabA.getHeader());
    QVERIFY(bucket.isValid());
    tree->expand(bucket);
    QVERIFY(tree->isExpanded(bucket));

    // The delta carries the same stable id under a new label.
    const ItemLocation renamed = makeTestStashLocation("stash-aaaa", "AlphaPrime", 0);
    QSignalSpy resets(tree->model(), &QAbstractItemModel::modelReset);
    auto &probes = ModelProbes::instance();
    probes.reset();
    probes.enabled = true;
    fixture.itemsManager
        ->onTabRefreshed(renamed, {makeMainWindowItem("item-a", "AlphaItem", "Sword", renamed)});

    // The bucket renders the fresh metadata immediately and is still
    // expanded; no reset ran and no restore machinery was needed (the
    // untouched state simply never moved).
    QCOMPARE(resets.count(), 0);
    QCOMPARE(probes.expansion_captures, 0);
    QCOMPARE(probes.expansion_restores, 0);
    probes.enabled = false;
    QVERIFY(!findBucket(*tree->model(), tabA.getHeader()).isValid());
    const QModelIndex renamedBucket = findBucket(*tree->model(), renamed.getHeader());
    QVERIFY(renamedBucket.isValid());
    QVERIFY(tree->isExpanded(renamedBucket));
}

// A streamed replacement swaps the selected item's object for a new one with
// the same stable id, as row operations. The selection follows the id through
// the intent machinery (D3), and the details panel adopts the replacement
// object rather than rendering the dead one.
void MainWindowTest::selectionSurvivesReplacementByStableIdentity()
{
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    auto *locationLabel = fixture.window->findChild<QLabel *>("locationLabel");
    QVERIFY(tree);
    QVERIFY(locationLabel);

    const ItemLocation tabA = makeTestStashLocation("stash-aaaa", "Alpha", 0);
    Items items;
    items.push_back(makeMainWindowItem("item-a", "AlphaItem", "Sword", tabA));
    items.push_back(makeMainWindowItem("item-z", "ZuluItem", "Sword", tabA));
    fixture.itemsManager->onItemsRefreshed(items, {tabA}, false);

    const QModelIndex bucket = findBucket(*tree->model(), tabA.getHeader());
    QVERIFY(bucket.isValid());
    tree->expand(bucket);
    QModelIndex selected;
    for (int row = 0; row < tree->model()->rowCount(bucket); ++row) {
        const QModelIndex index = tree->model()->index(row, 0, bucket);
        if (index.data().toString() == "AlphaItem Sword") {
            selected = index;
        }
    }
    QVERIFY(selected.isValid());
    tree->selectionModel()->setCurrentIndex(selected,
                                            QItemSelectionModel::ClearAndSelect
                                                | QItemSelectionModel::Rows);

    // The replacement delta: a NEW Item object with the same stable id and
    // a different rendered name, applied immediately as row operations.
    QSignalSpy resets(tree->model(), &QAbstractItemModel::modelReset);
    fixture.itemsManager
        ->onTabRefreshed(tabA,
                         {makeMainWindowItem("item-a", "AlphaItem Two", "Sword", tabA),
                          makeMainWindowItem("item-z", "ZuluItem", "Sword", tabA)});
    QCOMPARE(resets.count(), 0);

    // The selection followed the stable id to the replacement object.
    const QModelIndexList selectedRows = tree->selectionModel()->selectedRows();
    QCOMPARE(selectedRows.size(), 1);
    QCOMPARE(selectedRows.front().data().toString(), "AlphaItem Two Sword");

    // The details panel re-rendered from the adopted object (the deferred
    // update path a user selection takes).
    QTRY_COMPARE_WITH_TIMEOUT(locationLabel->text(), tabA.getHeader(), 2000);
}

// #418, #643: an item on a guardian or the Wickerman, or a skill gem, sits
// under its character's row, its row's name ends in " (Guardian)",
// " (Wickerman)" or " (Skill)", and the item panel's location line says where
// it is: "<name> (Guardian)", "<name> (Wickerman)" or "<name> (Skills)", while the character's own items read the character's name
// and their rows their own names. The line is the same through a refresh delta of the
// character and one of another tab. The replies are real ones.
void MainWindowTest::containerItemSaysWhereItIs_data()
{
    QTest::addColumn<QString>("file");
    QTest::addColumn<QString>("item");
    QTest::addColumn<QString>("line");
    QTest::addColumn<QString>("own");
    QTest::newRow("guardian") << "character-guardian.json" << "Leer Cast Festival Mask (Guardian)"
                              << "ExampleCharacter2 (Guardian)"
                              << "Darkness Enthroned Stygian Vise";
    QTest::newRow("wickerman") << "character-wickerman.json" << "Flaming Furnace (Wickerman)"
                               << "ExampleCharacter1 (Wickerman)" << "The Black Cane Royal Sceptre";
    QTest::newRow("skill") << "poe2-character-supported-granted-skill.json"
                           << "Flame Wall (Skill)" << "ExampleCharacter8 (Skills)"
                           << "Skeletal Warrior";
}

void MainWindowTest::containerItemSaysWhereItIs()
{
    QFETCH(QString, file);
    QFETCH(QString, item);
    QFETCH(QString, line);
    QFETCH(QString, own);
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    auto *locationLabel = fixture.window->findChild<QLabel *>("locationLabel");
    QVERIFY(tree);
    QVERIFY(locationLabel);

    const auto character = json::readCharacter(readScene(file));
    QVERIFY(character);
    const ItemLocation location(*character);
    Items items;
    appendWireItems(*mainWindowTestGameData(), *character, location, items);
    fixture.itemsManager->onItemsRefreshed(items, {location}, false);

    QVERIFY(findBucket(*tree->model(), location.getHeader()).isValid());
    tree->expand(findBucket(*tree->model(), location.getHeader()));
    const auto select = [&](const QString &name) {
        const QModelIndex bucket = findBucket(*tree->model(), location.getHeader());
        for (int row = 0; row < tree->model()->rowCount(bucket); ++row) {
            const QModelIndex index = tree->model()->index(row, 0, bucket);
            if (index.data().toString() == name) {
                tree->selectionModel()->setCurrentIndex(index,
                                                        QItemSelectionModel::ClearAndSelect
                                                            | QItemSelectionModel::Rows);
                return true;
            }
        }
        return false;
    };

    QVERIFY(select(item));
    QTRY_COMPARE_WITH_TIMEOUT(locationLabel->text(), line, 2000);

    // The reply again: the selection follows the replacement object.
    Items delta;
    appendWireItems(*mainWindowTestGameData(), *character, location, delta);
    fixture.itemsManager->onTabRefreshed(location, delta);
    QTRY_COMPARE_WITH_TIMEOUT(locationLabel->text(), line, 2000);
    // Another tab's delta: the selected row survives, and the line is
    // rendered again from the row's current metadata.
    fixture.itemsManager->onTabRefreshed(makeTestStashLocation("stash-418", "Other", 0), {});
    QCoreApplication::processEvents();
    QCOMPARE(locationLabel->text(), line);

    QVERIFY(select(own));
    QTRY_COMPARE_WITH_TIMEOUT(locationLabel->text(), location.getHeader(), 2000);
}

// The view box has room for its longest entry, closed and open, under each
// theme. On macOS the Dark and Light themes cut their text off
// (0.18.12-beta.1). The price editor's type and currency, which were boxes
// too, are buttons now: priceButtonsHaveRoomForEveryText.
void MainWindowTest::comboBoxesFitTheirEntries_data()
{
    QTest::addColumn<QString>("styleSheet");
    QTest::newRow("default") << QString();
    QTest::newRow("dark") << ":qdarkstyle/dark/darkstyle.qss";
    QTest::newRow("light") << ":qdarkstyle/light/lightstyle.qss";
}

void MainWindowTest::comboBoxesFitTheirEntries()
{
    QFETCH(QString, styleSheet);
    initThemeResources();
    QString style;
    if (!styleSheet.isEmpty()) {
        QFile file(styleSheet);
        QVERIFY2(file.open(QFile::ReadOnly | QFile::Text), qPrintable(styleSheet));
        style = QString::fromUtf8(file.readAll());
    }
    qApp->setStyleSheet(style);
    const auto restore = qScopeGuard([] { qApp->setStyleSheet({}); });

    MainWindowFixture fixture;
    // Inside the screen, so that no list is cut short at its bottom edge.
    const QRect screen = fixture.window->screen()->availableGeometry();
    fixture.window->setGeometry(screen.x(), screen.y(), 760, 480);
    fixture.window->show();
    QVERIFY(QTest::qWaitForWindowExposed(fixture.window.get()));

    const bool nativeMenu = QGuiApplication::platformName() == "cocoa" && style.isEmpty();
    for (const char *name : {"viewComboBox"}) {
        auto *box = fixture.window->findChild<QComboBox *>(name);
        QVERIFY2(box, name);
        QString longest;
        int needed = 0;
        for (int i = 0; i < box->count(); ++i) {
            const int width = box->fontMetrics().horizontalAdvance(box->itemText(i));
            if (width > needed) {
                needed = width;
                longest = box->itemText(i);
            }
        }
        // What the closed box reads with no entry current needs its room
        // too.
        const QStringList unlistedTexts = {box->placeholderText()};
        QString widestUnlisted;
        int unlisted = 0;
        for (const QString &text : std::as_const(unlistedTexts)) {
            const int width = box->fontMetrics().horizontalAdvance(text);
            if (width > unlisted) {
                unlisted = width;
                widestUnlisted = text;
            }
        }

        // Closed: the field the current text is drawn in.
        QStyleOptionComboBox option;
        option.initFrom(box);
        option.editable = box->isEditable();
        const int room = box->style()
                             ->subControlRect(QStyle::CC_ComboBox,
                                              &option,
                                              QStyle::SC_ComboBoxEditField,
                                              box)
                             .width();
        QVERIFY2(room >= qMax(needed, unlisted),
                 qPrintable(QString("%1: %2 px for \"%3\", which needs %4 (box %5 px wide)")
                                .arg(name)
                                .arg(room)
                                .arg(unlisted > needed ? widestUnlisted : longest)
                                .arg(qMax(needed, unlisted))
                                .arg(box->width())));

        // Open: the entries are drawn whole. Judged from the open list as
        // drawn, against the same list opened with room to spare: the
        // longest entry's drawn text must span as many pixels in both. Not
        // from Qt's estimate of the width the entries need, which is what was
        // wrong (120 px for "Cartographer's Chisel" under the Dark theme,
        // whose text alone needs 121 and is drawn some 30 px in). The span,
        // not where the text ends, so that a right-to-left layout, whose
        // text moves with the list's width, is judged the same way.
        const int row = box->findText(longest);
        const auto textSpan = [&](bool roomy) -> std::optional<int> {
            if (roomy) {
                box->view()->setMinimumWidth(box->view()->sizeHintForColumn(0) + 400);
                box->QComboBox::showPopup(); // as a plain QComboBox would
            } else {
                box->showPopup();
            }
            QAbstractItemView *view = box->view();
            // Open and laid out at the width it was given.
            const bool shown = QTest::qWaitFor(
                [&] { return view->isVisible() && view->width() >= view->minimumWidth(); }, 2000);
            if (!shown) {
                box->hidePopup();
                return std::nullopt;
            }
            view->scrollTo(box->model()->index(row, 0));
            QCoreApplication::processEvents();
            const QImage drawn = view->viewport()->grab().toImage();
            const qreal ratio = drawn.devicePixelRatio();
            const QRect rect = view->visualRect(box->model()->index(row, 0));
            box->hidePopup();
            view->setMinimumWidth(0);
            const int top = qRound(rect.top() * ratio);
            const int bottom = qRound((rect.bottom() + 1) * ratio);
            const int left = qMax(0, qRound(rect.left() * ratio));
            const int right = qMin(drawn.width(), qRound((rect.right() + 1) * ratio)) - 1;
            // The row's background, from its top line at the right edge.
            const QRgb background = drawn.pixel(right, top + 1);
            int first = -1;
            int last = -1;
            for (int x = left; x <= right; ++x) {
                for (int y = top + (bottom - top) / 4; y < top + (bottom - top) * 3 / 4; ++y) {
                    if (drawn.pixel(x, y) != background) {
                        first = first < 0 ? x : first;
                        last = x;
                        break;
                    }
                }
            }
            return first < 0 ? 0 : qRound((last - first + 1) / ratio);
        };
        // The box's own opening first: it may change how the list draws,
        // and the roomy one is then drawn the same way.
        if (nativeMenu) {
            // macOS's own platform with its own style opens a native menu,
            // which has no list to look at and can wait for the user to
            // close it: only the closed box is judged, and it is not opened.
            continue;
        }
        const std::optional<int> drawn = textSpan(false);
        QVERIFY2(drawn, qPrintable(QString("%1: the list did not open").arg(name)));
        const std::optional<int> whole = textSpan(true);
        // A pixel either way is rounding, at a fractional scale where the
        // text sits at another fraction of a pixel; text cut off loses more
        // (13 px and up in the cases this was written for).
        QVERIFY2(whole && *whole > 0 && *drawn >= *whole - 1,
                 qPrintable(QString("%1 open: \"%2\" is cut off (its text spans %3 px, and "
                                    "%4 with room)")
                                .arg(name)
                                .arg(longest)
                                .arg(*drawn)
                                .arg(whole.value_or(-1))));
    }
}

// A user's refilter resets the model (D6): capture immediately before the
// reset, restore by top-row anchor; when the anchored row does not survive the
// refilter, the raw scrollbar value is the fallback and the anchor's bucket
// header is never scrolled to the top in its place.
void MainWindowTest::scrollAndCaptureSurviveUserRefilter()
{
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    auto *name = findNameFilter(*fixture.window);
    QVERIFY(tree && name);
    fixture.window->resize(900, 500);
    fixture.window->show();

    // Enough items that the tree scrolls. Names are chosen so a "item"
    // name filter later excludes exactly the anchor row: descending name
    // order puts the Zeta block above "Middle Row" and the Alpha block
    // below it, giving scroll room on both sides.
    const ItemLocation tabA = makeTestStashLocation("stash-aaaa", "Alpha", 0);
    Items items;
    for (int n = 0; n < 20; ++n) {
        items.push_back(makeMainWindowItem(QString("item-z%1").arg(n),
                                           QString("ZetaItem %1").arg(n),
                                           "Sword",
                                           tabA));
    }
    items.push_back(makeMainWindowItem("item-mid", "Middle Row", "Sword", tabA));
    for (int n = 0; n < 40; ++n) {
        items.push_back(makeMainWindowItem(QString("item-a%1").arg(n),
                                           QString("AlphaItem %1").arg(n),
                                           "Sword",
                                           tabA));
    }
    fixture.itemsManager->onItemsRefreshed(items, {tabA}, false);
    switchToByItemView(fixture);
    QTRY_VERIFY_WITH_TIMEOUT(tree->verticalScrollBar()->maximum() > 0, 2000);

    // Scroll the anchor row to the top.
    auto *model = tree->model();
    const QModelIndex anchor = findItemRow(*model, model->index(0, 0), "Middle Row Sword");
    QVERIFY(anchor.isValid());
    tree->scrollTo(anchor, QAbstractItemView::PositionAtTop);
    const QModelIndex topBefore = tree->indexAt(QPoint(0, 0));
    QVERIFY(topBefore.isValid());
    QVERIFY(topBefore.parent().isValid());
    QCOMPARE(topBefore.data().toString(), "Middle Row Sword");

    // A user refilter that keeps every row: the same item is back on top
    // after the reset (anchor restore, not raw-value coincidence).
    QSignalSpy resets(tree->model(), &QAbstractItemModel::modelReset);
    fixture.window->onSearchFormChange();
    QCOMPARE(resets.count(), 1);
    const QModelIndex topAfter = tree->indexAt(QPoint(0, 0));
    QVERIFY(topAfter.isValid());
    QCOMPARE(topAfter.data().toString(), "Middle Row Sword");

    // A filter edit that excludes the anchored row: the fallback is the
    // raw scrollbar value, never the anchor's bucket header scrolled to
    // the top.
    const int valueBefore = tree->verticalScrollBar()->value();
    name->setFocus();
    QTest::keyClicks(name, "item");
    fixture.window->onSearchFormChange();
    QCOMPARE(resets.count(), 2);
    QVERIFY(!findItemRow(*tree->model(), tree->model()->index(0, 0), "Middle Row Sword").isValid());
    QCOMPARE(tree->verticalScrollBar()->value(), valueBefore);
    const QModelIndex topFallback = tree->indexAt(QPoint(0, 0));
    QVERIFY(topFallback.isValid());
    // Not the bucket header pinned to the top.
    QVERIFY(topFallback.parent().isValid());
}

// One snapshot refresh on a single search drives exactly one capture/restore
// cycle. Other tests read these counters to prove that the restore machinery
// does NOT run on the delta path (`unrelatedDeltaLeavesOtherBucketsUntouched`).
void MainWindowTest::probeCountersTrackCaptureRestore()
{
    MainWindowFixture fixture;

    const ItemLocation tabA = makeTestStashLocation("stash-alpha", "Alpha Tab", 0);
    Items items;
    items.push_back(makeMainWindowItem("alpha-one", "Alpha One", "Sword", tabA));

    auto &probes = ModelProbes::instance();
    probes.reset();
    probes.enabled = true;
    // Initial population (D6) is the refresh boundary that runs the
    // capture/restore reset machinery; every other snapshot reconciles.
    fixture.itemsManager->onItemsRefreshed(items, {tabA}, true);

    QCOMPARE(probes.expansion_captures, 1);
    QCOMPARE(probes.scroll_captures, 1);
    QCOMPARE(probes.expansion_restores, 1);
    QCOMPARE(probes.scroll_restores, 1);
    QCOMPARE(probes.reselects, 1);
    QCOMPARE(probes.refilters, 1);
    QCOMPARE(probes.final_reconciliations, 0);

    // A non-initial snapshot enters the row reconciliation and none of the
    // reset-path machinery.
    fixture.itemsManager->onItemsRefreshed(items, {tabA}, false);
    QCOMPARE(probes.final_reconciliations, 1);
    QCOMPARE(probes.expansion_captures, 1);
    QCOMPARE(probes.scroll_captures, 1);
    QCOMPARE(probes.refilters, 1);
    probes.enabled = false;
}

// With Price active, user buyout edits — item and tab level, set and clear —
// reorder affected rows at command end, one model update per command (D1 rule
// 4). Date is symmetric.
void MainWindowTest::priceKeysFollowBuyoutEdits()
{
    {
        MainWindowFixture fixture;
        auto *tree = fixture.window->findChild<QTreeView *>("treeView");
        QVERIFY(tree);

        const ItemLocation tabA = makeTestStashLocation("stash-alpha", "Alpha Tab", 0);
        Items items;
        items.push_back(makeMainWindowItem("item-a", "Alpha", "Sword", tabA));
        items.push_back(makeMainWindowItem("item-b", "Bravo", "Sword", tabA));
        items.push_back(makeMainWindowItem("item-c", "Charlie", "Sword", tabA));
        fixture.itemsManager->onItemsRefreshed(items, {tabA}, false);

        // Price ascending: unpriced (currency rank 0) sorts before priced.
        tree->header()->setSortIndicator(1, Qt::AscendingOrder);
        auto *model = tree->model();
        const QModelIndex bucket = findBucket(*model, tabA.getHeader());
        QVERIFY(bucket.isValid());
        tree->expand(bucket);
        QCOMPARE(bucketItemNames(*model, bucket),
                 QStringList({"Alpha Sword", "Bravo Sword", "Charlie Sword"}));

        auto &probes = ModelProbes::instance();
        probes.reset();
        probes.enabled = true;

        // Item-level set: the affected row moves at command end.
        tree->selectionModel()->setCurrentIndex(findItemRow(*model, bucket, "Alpha Sword"),
                                                QItemSelectionModel::ClearAndSelect
                                                    | QItemSelectionModel::Rows);
        probes.reset();
        applyBuyoutCommand(fixture, Buyout::BUYOUT_TYPE_BUYOUT, Currency::CURRENCY_CHAOS_ORB, "7");
        QCOMPARE(probes.model_updates, 1);
        QCOMPARE(probes.bucket_sorts, 1);
        QCOMPARE(bucketItemNames(*model, bucket),
                 QStringList({"Bravo Sword", "Charlie Sword", "Alpha Sword"}));

        // Tab-level set: the propagated inherited prices (9c on Bravo and
        // Charlie) reorder against Alpha's manual 7c, one update for the
        // whole command including the nested propagation pass.
        tree->selectionModel()->setCurrentIndex(findBucket(*model, tabA.getHeader()),
                                                QItemSelectionModel::ClearAndSelect
                                                    | QItemSelectionModel::Rows);
        probes.reset();
        applyBuyoutCommand(fixture, Buyout::BUYOUT_TYPE_BUYOUT, Currency::CURRENCY_CHAOS_ORB, "9");
        QCOMPARE(probes.model_updates, 1);
        QCOMPARE(bucketItemNames(*model, bucket),
                 QStringList({"Alpha Sword", "Bravo Sword", "Charlie Sword"}));

        // Tab-level clear: the inherited prices vanish at command end.
        tree->selectionModel()->setCurrentIndex(findBucket(*model, tabA.getHeader()),
                                                QItemSelectionModel::ClearAndSelect
                                                    | QItemSelectionModel::Rows);
        probes.reset();
        applyBuyoutCommand(fixture, Buyout::BUYOUT_TYPE_INHERIT, Currency::CURRENCY_NONE, "");
        QCOMPARE(probes.model_updates, 1);
        QCOMPARE(bucketItemNames(*model, bucket),
                 QStringList({"Bravo Sword", "Charlie Sword", "Alpha Sword"}));

        // Item-level clear: back to the unpriced tie-break order.
        tree->selectionModel()->setCurrentIndex(findItemRow(*model, bucket, "Alpha Sword"),
                                                QItemSelectionModel::ClearAndSelect
                                                    | QItemSelectionModel::Rows);
        probes.reset();
        applyBuyoutCommand(fixture, Buyout::BUYOUT_TYPE_INHERIT, Currency::CURRENCY_NONE, "");
        QCOMPARE(probes.model_updates, 1);
        QCOMPARE(bucketItemNames(*model, bucket),
                 QStringList({"Alpha Sword", "Bravo Sword", "Charlie Sword"}));

        // Date symmetric: descending puts the freshly priced item (the only
        // valid last_update) first at command end.
        tree->header()->setSortIndicator(2, Qt::DescendingOrder);
        QCOMPARE(bucketItemNames(*model, bucket),
                 QStringList({"Charlie Sword", "Bravo Sword", "Alpha Sword"}));
        tree->selectionModel()->setCurrentIndex(findItemRow(*model, bucket, "Bravo Sword"),
                                                QItemSelectionModel::ClearAndSelect
                                                    | QItemSelectionModel::Rows);
        probes.reset();
        applyBuyoutCommand(fixture, Buyout::BUYOUT_TYPE_BUYOUT, Currency::CURRENCY_CHAOS_ORB, "5");
        QCOMPARE(probes.model_updates, 1);
        QCOMPARE(bucketItemNames(*model, bucket),
                 QStringList({"Bravo Sword", "Charlie Sword", "Alpha Sword"}));
        probes.enabled = false;
    }
}

// With Price active in By-Item, one buyout command over a many-row selection
// produces exactly one reorder / model update at command end — the trailing
// recomputeRefreshLocks pass included — never one per selected row (D1 rule 4).
void MainWindowTest::multiSelectionBuyoutEditReordersOnce()
{
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    auto *viewCombo = fixture.window->findChild<QComboBox *>("viewComboBox");
    QVERIFY(tree);
    QVERIFY(viewCombo);

    const ItemLocation tabA = makeTestStashLocation("stash-alpha", "Alpha Tab", 0);
    const ItemLocation tabB = makeTestStashLocation("stash-beta", "Beta Tab", 1);
    Items items;
    items.push_back(makeMainWindowItem("item-a", "Alpha", "Sword", tabA));
    items.push_back(makeMainWindowItem("item-b", "Bravo", "Sword", tabA));
    items.push_back(makeMainWindowItem("item-c", "Charlie", "Sword", tabB));
    items.push_back(makeMainWindowItem("item-d", "Delta", "Sword", tabB));
    fixture.itemsManager->onItemsRefreshed(items, {tabA, tabB}, false);

    tree->header()->setSortIndicator(1, Qt::AscendingOrder);
    viewCombo->setCurrentIndex(1);
    emit viewCombo->activated(1);

    auto *model = tree->model();
    const QModelIndex flatBucket = model->index(0, 0);
    QVERIFY(flatBucket.isValid());
    QCOMPARE(bucketItemNames(*model, flatBucket),
             QStringList({"Alpha Sword", "Bravo Sword", "Charlie Sword", "Delta Sword"}));

    // Select the first three rows; Delta stays unpriced.
    tree->selectionModel()->setCurrentIndex(model->index(0, 0, flatBucket),
                                            QItemSelectionModel::ClearAndSelect
                                                | QItemSelectionModel::Rows);
    tree->selectionModel()->select(model->index(1, 0, flatBucket),
                                   QItemSelectionModel::Select | QItemSelectionModel::Rows);
    tree->selectionModel()->select(model->index(2, 0, flatBucket),
                                   QItemSelectionModel::Select | QItemSelectionModel::Rows);
    QCOMPARE(tree->selectionModel()->selectedRows().size(), 3);

    auto &probes = ModelProbes::instance();
    probes.reset();
    probes.enabled = true;
    QSignalSpy layouts(model, &QAbstractItemModel::layoutChanged);
    applyBuyoutCommand(fixture, Buyout::BUYOUT_TYPE_BUYOUT, Currency::CURRENCY_CHAOS_ORB, "5");
    QCOMPARE(probes.model_updates, 1);
    QCOMPARE(probes.bucket_sorts, 1);
    QCOMPARE(layouts.count(), 1);
    probes.enabled = false;

    QCOMPARE(bucketItemNames(*model, flatBucket),
             QStringList({"Delta Sword", "Alpha Sword", "Bravo Sword", "Charlie Sword"}));
}

// A scoped (per-delta) or final pricing pass touching many items produces at
// most one reorder / model update on the active search, never one per Set (D1
// rule 4).
void MainWindowTest::pricingPassYieldsSingleModelUpdate()
{
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    QVERIFY(tree);

    const ItemLocation tabA = makeTestStashLocation("stash-alpha", "Alpha Tab", 0);
    Items items;
    items.push_back(makeMainWindowItem("item-a", "Alpha", "Sword", tabA));
    items.push_back(makeMainWindowItem("item-b", "Bravo", "Sword", tabA));
    items.push_back(makeMainWindowItem("item-c", "Charlie", "Sword", tabA));
    items.push_back(makeMainWindowItem("item-d", "Delta", "Sword", tabA));
    items.push_back(makeMainWindowItem("item-e", "Echo", "Sword", tabA));
    fixture.itemsManager->onItemsRefreshed(items, {tabA}, false);
    tree->header()->setSortIndicator(1, Qt::AscendingOrder);

    auto &probes = ModelProbes::instance();
    probes.reset();
    probes.enabled = true;

    // The scoped pass: a delta whose notes price three items writes no
    // price (#293: a note's is read from the item, and the delta's rows are
    // rebuilt), so it updates nothing through the buyout batch.
    Items delta;
    delta.push_back(makeMainWindowItemWithNote("item-a", "Alpha", "Sword", tabA, "~b/o 5 chaos"));
    delta.push_back(makeMainWindowItemWithNote("item-b", "Bravo", "Sword", tabA, "~b/o 3 chaos"));
    delta.push_back(makeMainWindowItemWithNote("item-c", "Charlie", "Sword", tabA, "~b/o 9 chaos"));
    delta.push_back(makeMainWindowItem("item-d", "Delta", "Sword", tabA));
    delta.push_back(makeMainWindowItem("item-e", "Echo", "Sword", tabA));
    probes.reset();
    fixture.itemsManager->onTabRefreshed(tabA, delta);
    QCOMPARE(probes.model_updates, 0);

    // A tab price reaches the two items without their own price as one
    // change to the tab (#293: nothing is copied onto them), one batch; the
    // final pass then writes nothing and updates nothing.
    probes.reset();
    fixture.buyoutFixture.manager->setTab(tabA, makeChaosBuyout(2));
    QCOMPARE(probes.model_updates, 1);
    probes.reset();
    fixture.itemsManager->recomputeRefreshLocks();
    QCOMPARE(probes.model_updates, 0);
    probes.enabled = false;
}

// One snapshot's pricing produces at most one reorder / model update on the
// active search, never one per step (D1 rule 4). The game's prices it reads (a
// tab name, a note) are never stored (#293).
void MainWindowTest::snapshotPricingSequenceEmitsOneModelBatch()
{
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    QVERIFY(tree);

    // The tab's label prices the tab, Alpha's note prices the item, and
    // Bravo shows the tab's price: three changes in this one snapshot.
    const ItemLocation tabA = makeTestStashLocation("stash-alpha", "~b/o 10 chaos", 0);
    Items items;
    items.push_back(makeMainWindowItemWithNote("item-a", "Alpha", "Sword", tabA, "~b/o 5 chaos"));
    items.push_back(makeMainWindowItem("item-b", "Bravo", "Sword", tabA));

    tree->header()->setSortIndicator(1, Qt::AscendingOrder);
    auto &probes = ModelProbes::instance();
    probes.reset();
    probes.enabled = true;
    fixture.itemsManager->onItemsRefreshed(items, {tabA}, false);
    QCOMPARE(probes.model_updates, 1);
    probes.enabled = false;

    // The prices are in force, and none of them is stored.
    auto &manager = *fixture.buyoutFixture.manager;
    QCOMPARE(manager.effective(*items[0]).source, PriceSource::Note);
    QCOMPARE(manager.effective(*items[1]).source, PriceSource::TabName);
    QVERIFY(fixture.buyoutFixture.repo->loadItemBuyouts().value().empty());
    QVERIFY(fixture.buyoutFixture.repo->loadLocationBuyouts().value().empty());
}

// A note's price is read from the item (#293), and a refresh delta brings new
// items: the rows they replace are rebuilt, so a note added, changed or removed
// shows and sorts at once, in either view, with no separate notice that the
// price changed.
void MainWindowTest::notePriceFollowsTheDelta_data()
{
    QTest::addColumn<bool>("by_item");
    QTest::newRow("By Tab") << false;
    QTest::newRow("By Item") << true;
}

void MainWindowTest::notePriceFollowsTheDelta()
{
    QFETCH(bool, by_item);
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    auto *viewCombo = fixture.window->findChild<QComboBox *>("viewComboBox");
    QVERIFY(tree);
    QVERIFY(viewCombo);

    const ItemLocation tabA = makeTestStashLocation("stash-alpha", "Alpha Tab", 0);
    const auto withNote = [&](const char *id, const char *name, const char *note) {
        return makeMainWindowItemWithNote(id, name, "Sword", tabA, note);
    };
    Items items;
    items.push_back(withNote("item-a", "Alpha", "~b/o 1 chaos"));
    items.push_back(withNote("item-b", "Bravo", "~b/o 2 chaos"));
    items.push_back(withNote("item-c", "Charlie", "~b/o 3 chaos"));
    fixture.itemsManager->onItemsRefreshed(items, {tabA}, false);
    // Alpha also has a price of its own, set in Acquisition, under its note.
    QVERIFY(fixture.buyoutFixture.manager->set(*items[0], makeChaosBuyout(2.5)));

    tree->header()->setSortIndicator(1, Qt::AscendingOrder);
    auto *model = tree->model();
    QModelIndex bucket;
    if (by_item) {
        viewCombo->setCurrentIndex(1);
        emit viewCombo->activated(1);
        bucket = model->index(0, 0);
    } else {
        bucket = findBucket(*model, tabA.getHeader());
        tree->expand(bucket);
    }
    QVERIFY(bucket.isValid());
    QCOMPARE(bucketItemNames(*model, bucket),
             QStringList({"Alpha Sword", "Bravo Sword", "Charlie Sword"}));

    // The delta changes Alpha's note.
    Items changed;
    changed.push_back(withNote("item-a", "Alpha", "~b/o 9 chaos"));
    changed.push_back(withNote("item-b", "Bravo", "~b/o 2 chaos"));
    changed.push_back(withNote("item-c", "Charlie", "~b/o 3 chaos"));
    fixture.itemsManager->onTabRefreshed(tabA, changed);
    QCOMPARE(bucketItemNames(*model, bucket),
             QStringList({"Bravo Sword", "Charlie Sword", "Alpha Sword"}));
    QVERIFY(
        findItemRow(*model, bucket, "Alpha Sword").siblingAtColumn(1).data().toString().contains("9"));

    // The next delta removes it: Alpha's own price shows again.
    Items removed;
    removed.push_back(makeMainWindowItem("item-a", "Alpha", "Sword", tabA));
    removed.push_back(withNote("item-b", "Bravo", "~b/o 2 chaos"));
    removed.push_back(withNote("item-c", "Charlie", "~b/o 3 chaos"));
    fixture.itemsManager->onTabRefreshed(tabA, removed);
    QCOMPARE(bucketItemNames(*model, bucket),
             QStringList({"Bravo Sword", "Alpha Sword", "Charlie Sword"}));
    QVERIFY(findItemRow(*model, bucket, "Alpha Sword")
                .siblingAtColumn(1)
                .data()
                .toString()
                .contains("2.5"));
}

// The names of a bucket's rows, sorted: which rows are shown, whatever the
// view's order.
static QStringList sortedItemNames(const QAbstractItemModel &model, const QModelIndex &bucket)
{
    QStringList names = bucketItemNames(model, bucket);
    names.sort();
    return names;
}

// #268: with the Priced filter on, the active search is reconciled after a
// price commit, as row operations, so an item whose price was cleared
// leaves the view then, in either view.
void MainWindowTest::pricedFilterFollowsAPriceCommit_data()
{
    QTest::addColumn<bool>("by_item");
    QTest::newRow("By Tab") << false;
    QTest::newRow("By Item") << true;
}

void MainWindowTest::pricedFilterFollowsAPriceCommit()
{
    QFETCH(bool, by_item);
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    auto *viewCombo = fixture.window->findChild<QComboBox *>("viewComboBox");
    QVERIFY(tree);
    QVERIFY(viewCombo);
    QComboBox *priced = pricedList(fixture);
    QVERIFY(priced);

    const ItemLocation tab = makeTestStashLocation("stash-priced-commit", "Dump", 0);
    Items items;
    items.push_back(makeMainWindowItem("item-a", "Alpha", "Sword", tab));
    items.push_back(makeMainWindowItem("item-b", "Bravo", "Sword", tab));
    items.push_back(makeMainWindowItem("item-c", "Charlie", "Sword", tab));
    fixture.itemsManager->onItemsRefreshed(items, {tab}, false);
    QVERIFY(fixture.buyoutFixture.manager->set(*items[0], makeChaosBuyout(5)));
    QVERIFY(fixture.buyoutFixture.manager->set(*items[1], makeChaosBuyout(6)));
    if (by_item) {
        viewCombo->setCurrentIndex(1);
        emit viewCombo->activated(1);
    }
    pick(*priced, "Yes");

    auto *model = tree->model();
    const auto bucket = [&] {
        return by_item ? model->index(0, 0) : findBucket(*model, tab.getHeader());
    };
    QVERIFY(bucket().isValid());
    tree->expand(bucket());
    QCOMPARE(sortedItemNames(*model, bucket()), QStringList({"Alpha Sword", "Bravo Sword"}));
    tree->selectionModel()->setCurrentIndex(findItemRow(*model, bucket(), "Alpha Sword"),
                                            QItemSelectionModel::ClearAndSelect
                                                | QItemSelectionModel::Rows);

    auto &probes = ModelProbes::instance();
    probes.reset();
    probes.enabled = true;
    applyBuyoutCommand(fixture, Buyout::BUYOUT_TYPE_INHERIT, Currency::CURRENCY_NONE, "");
    QCoreApplication::processEvents();
    probes.enabled = false;
    QCOMPARE(probes.final_reconciliations, 1);
    QCOMPARE(probes.refilters, 0);
    QVERIFY(bucket().isValid());
    QCOMPARE(sortedItemNames(*model, bucket()), QStringList({"Bravo Sword"}));
    // The row that left was the selection: nothing is selected, and the
    // editor has no target.
    QVERIFY(tree->selectionModel()->selectedRows().isEmpty());
    QVERIFY(!fixture.window->findChild<MenuChoiceButton *>("buyoutTypeButton")->isEnabled());
}

// #762: Priced: No follows the prices as Yes does. An item given a price
// leaves the view at that commit, and one whose price is cleared enters it.
void MainWindowTest::pricedNoFollowsAPriceCommit()
{
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    QVERIFY(tree);
    QComboBox *priced = pricedList(fixture);
    QVERIFY(priced);
    const ItemLocation tab = makeTestStashLocation("stash-unpriced", "Dump", 0);
    Items items;
    items.push_back(makeMainWindowItem("item-a", "Alpha", "Sword", tab));
    items.push_back(makeMainWindowItem("item-b", "Bravo", "Sword", tab));
    items.push_back(makeMainWindowItem("item-c", "Charlie", "Sword", tab));
    fixture.itemsManager->onItemsRefreshed(items, {tab}, false);
    auto &manager = *fixture.buyoutFixture.manager;
    QVERIFY(manager.set(*items[0], makeChaosBuyout(5)));
    pick(*priced, "No");

    auto *model = tree->model();
    const auto bucket = [&] { return findBucket(*model, tab.getHeader()); };
    QCOMPARE(sortedItemNames(*model, bucket()), QStringList({"Bravo Sword", "Charlie Sword"}));
    tree->selectionModel()->setCurrentIndex(findItemRow(*model, bucket(), "Bravo Sword"),
                                            QItemSelectionModel::ClearAndSelect
                                                | QItemSelectionModel::Rows);
    applyBuyoutCommand(fixture, Buyout::BUYOUT_TYPE_BUYOUT, Currency::CURRENCY_CHAOS_ORB, "4");
    QCoreApplication::processEvents();
    QCOMPARE(sortedItemNames(*model, bucket()), QStringList({"Charlie Sword"}));

    // The game prices Charlie by a note, and takes it back.
    const Items noted{items[0],
                      items[1],
                      makeMainWindowItemWithNote("item-c", "Charlie", "Sword", tab, "~b/o 3 chaos")};
    fixture.itemsManager->onTabRefreshed(tab, noted);
    QCoreApplication::processEvents();
    QVERIFY(!bucket().isValid());
    fixture.itemsManager->onTabRefreshed(tab, items);
    QCoreApplication::processEvents();
    QCOMPARE(sortedItemNames(*model, bucket()), QStringList({"Charlie Sword"}));
}

// A price set on a tab reaches the items that inherit it: they enter the
// Priced view at that commit, and leave it when the tab's price is cleared.
// The rest of what the tree shows does not change (#375): the tab the user
// collapsed stays collapsed, and the selected header stays selected and
// current.
void MainWindowTest::pricedFilterFollowsATabPrice()
{
    MainWindowFixture fixture;
    ScreenshotOnFailure screenshot{*fixture.window};
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    QVERIFY(tree);
    QComboBox *priced = pricedList(fixture);
    QVERIFY(priced);

    const ItemLocation tab = makeTestStashLocation("stash-priced-tab", "Dump", 0);
    const ItemLocation other = makeTestStashLocation("stash-priced-other", "Spare", 1);
    Items items;
    items.push_back(makeMainWindowItem("item-a", "Alpha", "Sword", tab));
    items.push_back(makeMainWindowItem("item-b", "Bravo", "Sword", tab));
    items.push_back(makeMainWindowItem("item-c", "Charlie", "Sword", other));
    fixture.itemsManager->onItemsRefreshed(items, {tab, other}, false);
    QVERIFY(fixture.buyoutFixture.manager->set(*items[0], makeChaosBuyout(5)));
    QVERIFY(fixture.buyoutFixture.manager->set(*items[2], makeChaosBuyout(7)));
    pick(*priced, "Yes");

    auto *model = tree->model();
    QVERIFY(findBucket(*model, tab.getHeader()).isValid());
    QCOMPARE(sortedItemNames(*model, findBucket(*model, tab.getHeader())),
             QStringList({"Alpha Sword"}));
    tree->collapse(findBucket(*model, other.getHeader()));
    tree->selectionModel()->setCurrentIndex(findBucket(*model, tab.getHeader()),
                                            QItemSelectionModel::ClearAndSelect
                                                | QItemSelectionModel::Rows);
    const QStringList before = viewTranscript(*tree);
    saveTestScreenshot(*fixture.window, "before");

    // Bravo arrives under the priced tab; the tab's header shows the price.
    applyBuyoutCommand(fixture, Buyout::BUYOUT_TYPE_BUYOUT, Currency::CURRENCY_CHAOS_ORB, "2");
    QCoreApplication::processEvents();
    QCOMPARE(sortedItemNames(*model, findBucket(*model, tab.getHeader())),
             QStringList({"Alpha Sword", "Bravo Sword"}));
    const QStringList tabPriced = viewTranscript(*tree);
    saveTestScreenshot(*fixture.window, "tab-priced");
    QStringList changes = viewTranscriptChanges(before, tabPriced, {"\"Dump\"", "Bravo Sword"});
    QVERIFY2(changes.isEmpty(), qPrintable(changes.join('\n')));
    QCOMPARE(tabPriced.front(), QString("*>[-] #1, \"Dump\" [b/o 2 chaos]"));

    // Clearing the tab's price shows the tree as it was before.
    tree->selectionModel()->setCurrentIndex(findBucket(*model, tab.getHeader()),
                                            QItemSelectionModel::ClearAndSelect
                                                | QItemSelectionModel::Rows);
    applyBuyoutCommand(fixture, Buyout::BUYOUT_TYPE_INHERIT, Currency::CURRENCY_NONE, "");
    QCoreApplication::processEvents();
    QCOMPARE(sortedItemNames(*model, findBucket(*model, tab.getHeader())),
             QStringList({"Alpha Sword"}));
    changes = viewTranscriptChanges(before, viewTranscript(*tree), {});
    QVERIFY2(changes.isEmpty(), qPrintable(changes.join('\n')));
}

// No search uses the Priced filter: a price commit marks nothing and
// reconciles nothing, and the cleared item stays where it is.
void MainWindowTest::priceCommitReconcilesNothingWithoutThePricedFilter()
{
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    QVERIFY(tree);
    const ItemLocation tab = makeTestStashLocation("stash-unfiltered", "Dump", 0);
    Items items;
    items.push_back(makeMainWindowItem("item-a", "Alpha", "Sword", tab));
    items.push_back(makeMainWindowItem("item-b", "Bravo", "Sword", tab));
    fixture.itemsManager->onItemsRefreshed(items, {tab}, false);
    QVERIFY(fixture.buyoutFixture.manager->set(*items[0], makeChaosBuyout(5)));

    auto *model = tree->model();
    const QModelIndex bucket = findBucket(*model, tab.getHeader());
    tree->expand(bucket);
    tree->selectionModel()->setCurrentIndex(findItemRow(*model, bucket, "Alpha Sword"),
                                            QItemSelectionModel::ClearAndSelect
                                                | QItemSelectionModel::Rows);
    auto &probes = ModelProbes::instance();
    probes.reset();
    probes.enabled = true;
    QSignalSpy resets(model, &QAbstractItemModel::modelReset);
    applyBuyoutCommand(fixture, Buyout::BUYOUT_TYPE_INHERIT, Currency::CURRENCY_NONE, "");
    QCoreApplication::processEvents();
    probes.enabled = false;
    QCOMPARE(probes.final_reconciliations, 0);
    QCOMPARE(probes.refilters, 0);
    QCOMPARE(resets.count(), 0);
    QCOMPARE(sortedItemNames(*model, bucket), QStringList({"Alpha Sword", "Bravo Sword"}));
}

// A background search that uses the Priced filter is marked by a price
// change and re-filters when it is shown again; one that does not use it
// is not marked.
void MainWindowTest::pricedFilterMarksBackgroundSearches()
{
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    QVERIFY(tree);
    QComboBox *priced = pricedList(fixture);
    QVERIFY(priced);
    const ItemLocation tab = makeTestStashLocation("stash-background", "Dump", 0);
    Items items;
    items.push_back(makeMainWindowItem("item-a", "Alpha", "Sword", tab));
    items.push_back(makeMainWindowItem("item-b", "Bravo", "Sword", tab));
    fixture.itemsManager->onItemsRefreshed(items, {tab}, false);
    QVERIFY(fixture.buyoutFixture.manager->set(*items[0], makeChaosBuyout(5)));

    // Search 1 shows priced items; Search 2 shows everything.
    pick(*priced, "Yes");
    fixture.window->onTabChange(1);
    QCOMPARE(priced->currentText(), QString("Any"));

    // In Search 2, Bravo is priced; Search 1 is marked and re-filters when
    // shown again.
    auto *model = tree->model();
    tree->selectionModel()
        ->setCurrentIndex(findItemRow(*model, findBucket(*model, tab.getHeader()), "Bravo Sword"),
                          QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    auto &probes = ModelProbes::instance();
    probes.reset();
    probes.enabled = true;
    applyBuyoutCommand(fixture, Buyout::BUYOUT_TYPE_BUYOUT, Currency::CURRENCY_CHAOS_ORB, "4");
    QCoreApplication::processEvents();
    QCOMPARE(probes.final_reconciliations, 0);
    QCOMPARE(probes.refilters, 0);
    fixture.window->onTabChange(0);
    QCOMPARE(probes.refilters, 1);
    model = tree->model();
    QCOMPARE(sortedItemNames(*model, findBucket(*model, tab.getHeader())),
             QStringList({"Alpha Sword", "Bravo Sword"}));

    // A change made in Search 1 does not mark Search 2, which uses no
    // price filter: showing it again re-filters nothing.
    tree->selectionModel()
        ->setCurrentIndex(findItemRow(*model, findBucket(*model, tab.getHeader()), "Alpha Sword"),
                          QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    applyBuyoutCommand(fixture, Buyout::BUYOUT_TYPE_INHERIT, Currency::CURRENCY_NONE, "");
    QCoreApplication::processEvents();
    probes.reset();
    fixture.window->onTabChange(1);
    probes.enabled = false;
    QCOMPARE(probes.refilters, 0);
}

// The game prices an item by its note and a tab by its name: a note that
// arrives or leaves with a delta is filtered with the delta's rows; a tab
// name priced at the final pass is reconciled there; neither resets the
// model. A reload (the legacy import ends with one) is reconciled.
void MainWindowTest::pricedFilterFollowsTheGameAndAReload()
{
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    QVERIFY(tree);
    QComboBox *priced = pricedList(fixture);
    QVERIFY(priced);
    const ItemLocation tab = makeTestStashLocation("stash-game", "Dump", 0);
    const ItemLocation named = makeTestStashLocation("stash-game", "~price 2 chaos", 0);
    Items items;
    items.push_back(makeMainWindowItem("item-a", "Alpha", "Sword", tab));
    items.push_back(makeMainWindowItem("item-b", "Bravo", "Sword", tab));
    fixture.itemsManager->onItemsRefreshed(items, {tab}, false);
    QVERIFY(fixture.buyoutFixture.manager->set(*items[0], makeChaosBuyout(5)));
    pick(*priced, "Yes");
    auto *model = tree->model();
    const auto names = [&] {
        const QModelIndex bucket = findBucket(*model, tab.getHeader());
        tree->expand(bucket);
        return sortedItemNames(*model, bucket);
    };
    QCOMPARE(names(), QStringList({"Alpha Sword"}));

    QSignalSpy resets(model, &QAbstractItemModel::modelReset);
    Items noted{items[0],
                makeMainWindowItemWithNote("item-b", "Bravo", "Sword", tab, "~b/o 3 chaos")};
    fixture.itemsManager->onTabRefreshed(tab, noted);
    QCoreApplication::processEvents();
    QCOMPARE(names(), QStringList({"Alpha Sword", "Bravo Sword"}));
    fixture.itemsManager->onTabRefreshed(tab, items);
    QCoreApplication::processEvents();
    QCOMPARE(names(), QStringList({"Alpha Sword"}));

    fixture.itemsManager->onItemsRefreshed(items, {named}, false);
    QCoreApplication::processEvents();
    QCOMPARE(sortedItemNames(*model, findBucket(*model, named.getHeader())),
             QStringList({"Alpha Sword", "Bravo Sword"}));
    fixture.itemsManager->onItemsRefreshed(items, {tab}, false);
    QCoreApplication::processEvents();
    QCOMPARE(names(), QStringList({"Alpha Sword"}));
    QCOMPARE(resets.count(), 0);

    QVERIFY(fixture.buyoutFixture.repo->saveItemBuyout(makeChaosBuyout(8),
                                                       "item-b",
                                                       tab.id(),
                                                       tab.type()));
    fixture.buyoutFixture.manager->reloadBuyouts();
    QCoreApplication::processEvents();
    QCOMPARE(names(), QStringList({"Alpha Sword", "Bravo Sword"}));
}

// What the reconciliation after a commit does to the selection and the
// editor:
// the selected rows still shown stay selected, and the editor is shown
// them; rows that left are no longer selected.
void MainWindowTest::priceCommitKeepsTheRemainingSelection()
{
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    auto *viewCombo = fixture.window->findChild<QComboBox *>("viewComboBox");
    auto *value = fixture.window->findChild<QLineEdit *>("buyoutValueLineEdit");
    auto *type = fixture.window->findChild<MenuChoiceButton *>("buyoutTypeButton");
    QVERIFY(tree);
    QVERIFY(viewCombo);
    QVERIFY(value);
    QVERIFY(type);
    QComboBox *priced = pricedList(fixture);
    QVERIFY(priced);
    const ItemLocation tab = makeTestStashLocation("stash-keep-a", "Dump", 0);
    const ItemLocation named = makeTestStashLocation("stash-keep-b", "~price 2 chaos", 1);
    Items items;
    items.push_back(makeMainWindowItem("item-a", "Alpha", "Sword", tab));
    items.push_back(makeMainWindowItem("item-b", "Bravo", "Sword", tab));
    items.push_back(makeMainWindowItem("item-c", "Charlie", "Sword", named));
    fixture.itemsManager->onItemsRefreshed(items, {tab, named}, false);
    QVERIFY(fixture.buyoutFixture.manager->set(*items[0], makeChaosBuyout(5)));
    QVERIFY(fixture.buyoutFixture.manager->set(*items[1], makeChaosBuyout(6)));
    viewCombo->setCurrentIndex(1);
    emit viewCombo->activated(1);
    pick(*priced, "Yes");
    auto *model = tree->model();
    const auto flat = [&] { return model->index(0, 0); };
    QCOMPARE(sortedItemNames(*model, flat()),
             QStringList({"Alpha Sword", "Bravo Sword", "Charlie Sword"}));
    const auto select = [&](const QStringList &rows) {
        tree->selectionModel()->setCurrentIndex(findItemRow(*model, flat(), rows.front()),
                                                QItemSelectionModel::ClearAndSelect
                                                    | QItemSelectionModel::Rows);
        for (const QString &row : rows.mid(1)) {
            tree->selectionModel()->select(findItemRow(*model, flat(), row),
                                           QItemSelectionModel::Select | QItemSelectionModel::Rows);
        }
    };
    const auto selectedNames = [&] {
        QStringList names;
        for (const QModelIndex &index : tree->selectionModel()->selectedRows()) {
            names << index.data().toString();
        }
        names.sort();
        return names;
    };

    // The same rows stay: still selected, and the editor shows their new
    // price.
    select({"Alpha Sword", "Bravo Sword"});
    applyBuyoutCommand(fixture, Buyout::BUYOUT_TYPE_BUYOUT, Currency::CURRENCY_CHAOS_ORB, "3");
    QCoreApplication::processEvents();
    QCOMPARE(selectedNames(), QStringList({"Alpha Sword", "Bravo Sword"}));
    QCOMPARE(value->text(), QString("3"));

    // Alpha's price is cleared and it leaves; Charlie, priced by its tab's
    // name, stays, selected, and the editor shows that price, which it may
    // replace with its own (#459).
    select({"Alpha Sword", "Charlie Sword"});
    applyBuyoutCommand(fixture, Buyout::BUYOUT_TYPE_INHERIT, Currency::CURRENCY_NONE, "");
    QCoreApplication::processEvents();
    QCOMPARE(sortedItemNames(*model, flat()), QStringList({"Bravo Sword", "Charlie Sword"}));
    QCOMPARE(selectedNames(), QStringList({"Charlie Sword"}));
    QCOMPARE(type->shownData().toInt(), int(Buyout::BUYOUT_TYPE_FIXED));
    QVERIFY(type->isEnabled());
    QCOMPARE(value->text(), QString("2"));
}

// The step-4 review: a price change that alters what the Priced filter
// shows reaches the model as row operations, as a delta does, never as a
// reset. Rows that stay are not touched, so neither is their selection,
// the current row or the expansion.
namespace {

    struct PricedTabsFixture
    {
        PricedTabsFixture()
        {
            tree = fixture.window->findChild<QTreeView *>("treeView");
            for (int n = 0; n < 3; ++n) {
                tabs.push_back(makeTestStashLocation(QString("stash-rows-%1").arg(n),
                                                     QString("Tab %1").arg(n),
                                                     static_cast<unsigned>(n)));
            }
            for (int n = 0; n < 3; ++n) {
                items.push_back(makeMainWindowItem(QString("item-%1a").arg(n),
                                                   QString("Alpha%1").arg(n),
                                                   "Sword",
                                                   tabs[n]));
                items.push_back(makeMainWindowItem(QString("item-%1b").arg(n),
                                                   QString("Bravo%1").arg(n),
                                                   "Sword",
                                                   tabs[n]));
            }
            fixture.itemsManager->onItemsRefreshed(items, tabs, false);
            for (const auto &item : items) {
                fixture.buyoutFixture.manager->set(*item, makeChaosBuyout(5));
            }
            pick(*pricedList(fixture), "Yes");
            model = tree->model();
        }

        QModelIndex header(int n) const { return findBucket(*model, tabs[n].getHeader()); }
        QModelIndex row(int n, const char *name) const
        {
            return findItemRow(*model, header(n), QString("%1%2 Sword").arg(name).arg(n));
        }

        MainWindowFixture fixture;
        QTreeView *tree = nullptr;
        QAbstractItemModel *model = nullptr;
        std::vector<ItemLocation> tabs;
        Items items;
    };

} // namespace

// Finding 1: tab headers selected for a tab price stay selected.
void MainWindowTest::priceCommitKeepsSelectedTabHeaders()
{
    PricedTabsFixture f;
    QItemSelectionModel &selection = *f.tree->selectionModel();
    selection.setCurrentIndex(f.header(0),
                              QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    selection.setCurrentIndex(f.header(1), QItemSelectionModel::Select | QItemSelectionModel::Rows);
    selection.setCurrentIndex(f.header(2), QItemSelectionModel::Select | QItemSelectionModel::Rows);
    applyBuyoutCommand(f.fixture, Buyout::BUYOUT_TYPE_BUYOUT, Currency::CURRENCY_CHAOS_ORB, "1");
    QCoreApplication::processEvents();
    QVERIFY(selection.isRowSelected(f.header(0).row(), QModelIndex()));
    QVERIFY(selection.isRowSelected(f.header(1).row(), QModelIndex()));
    QVERIFY(selection.isRowSelected(f.header(2).row(), QModelIndex()));
    QCOMPARE(selection.selectedRows().size(), 3);
}

// Finding 2: a current row the user deselected is not selected again.
void MainWindowTest::priceCommitLeavesADeselectedCurrentRowDeselected()
{
    PricedTabsFixture f;
    f.tree->expand(f.header(0));
    QItemSelectionModel &selection = *f.tree->selectionModel();
    selection.setCurrentIndex(f.row(0, "Bravo"),
                              QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    selection.setCurrentIndex(f.row(0, "Alpha"),
                              QItemSelectionModel::Toggle | QItemSelectionModel::Rows);
    selection.setCurrentIndex(f.row(0, "Alpha"),
                              QItemSelectionModel::Toggle | QItemSelectionModel::Rows);
    QCOMPARE(selection.selectedRows().size(), 1);
    applyBuyoutCommand(f.fixture, Buyout::BUYOUT_TYPE_BUYOUT, Currency::CURRENCY_CHAOS_ORB, "7");
    QCoreApplication::processEvents();
    QCOMPARE(selection.selectedRows().size(), 1);
    QVERIFY(selection.isSelected(f.row(0, "Bravo")));
    QVERIFY(!selection.isSelected(f.row(0, "Alpha")));
}

// Findings 3a and 3b: a tab the user collapsed stays collapsed, and the
// current index survives, also when a row leaves.
void MainWindowTest::priceCommitKeepsTheViewState()
{
    PricedTabsFixture f;
    f.tree->collapse(f.header(0));
    f.tree->expand(f.header(1));
    QItemSelectionModel &selection = *f.tree->selectionModel();
    selection.setCurrentIndex(f.row(1, "Alpha"),
                              QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    QSignalSpy resets(f.model, &QAbstractItemModel::modelReset);
    applyBuyoutCommand(f.fixture, Buyout::BUYOUT_TYPE_BUYOUT, Currency::CURRENCY_CHAOS_ORB, "7");
    QCoreApplication::processEvents();
    QVERIFY(!f.tree->isExpanded(f.header(0)));
    QVERIFY(selection.currentIndex().isValid());
    QCOMPARE(selection.currentIndex().siblingAtColumn(0), f.row(1, "Alpha"));

    // Bravo1's price is cleared: it leaves, and nothing else moves.
    selection.setCurrentIndex(f.row(1, "Bravo"),
                              QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    applyBuyoutCommand(f.fixture, Buyout::BUYOUT_TYPE_INHERIT, Currency::CURRENCY_NONE, "");
    QCoreApplication::processEvents();
    QVERIFY(!f.row(1, "Bravo").isValid());
    QVERIFY(!f.tree->isExpanded(f.header(0)));
    QVERIFY(f.tree->isExpanded(f.header(1)));
    QCOMPARE(resets.count(), 0);
}

// Finding 5: a price edited from 5 to 6 changes no membership, so no row
// is inserted or removed and the model is not reset.
void MainWindowTest::priceCommitWithoutMembershipChangeMovesNoRow()
{
    PricedTabsFixture f;
    f.tree->expand(f.header(0));
    f.tree->selectionModel()->setCurrentIndex(f.row(0, "Alpha"),
                                              QItemSelectionModel::ClearAndSelect
                                                  | QItemSelectionModel::Rows);
    QSignalSpy resets(f.model, &QAbstractItemModel::modelReset);
    QSignalSpy inserted(f.model, &QAbstractItemModel::rowsInserted);
    QSignalSpy removed(f.model, &QAbstractItemModel::rowsRemoved);
    applyBuyoutCommand(f.fixture, Buyout::BUYOUT_TYPE_BUYOUT, Currency::CURRENCY_CHAOS_ORB, "6");
    QCoreApplication::processEvents();
    QCOMPARE(resets.count(), 0);
    QCOMPARE(inserted.count(), 0);
    QCOMPARE(removed.count(), 0);
}

// Two price changes before the event loop runs: one reconciliation.
void MainWindowTest::priceCommitsCoalesceIntoOneReconciliation()
{
    PricedTabsFixture f;
    f.tree->expand(f.header(0));
    QItemSelectionModel &selection = *f.tree->selectionModel();
    auto &probes = ModelProbes::instance();
    probes.reset();
    probes.enabled = true;
    selection.setCurrentIndex(f.row(0, "Alpha"),
                              QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    applyBuyoutCommand(f.fixture, Buyout::BUYOUT_TYPE_INHERIT, Currency::CURRENCY_NONE, "");
    QVERIFY(f.row(0, "Bravo").isValid());
    selection.setCurrentIndex(f.row(0, "Bravo"),
                              QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    applyBuyoutCommand(f.fixture, Buyout::BUYOUT_TYPE_INHERIT, Currency::CURRENCY_NONE, "");
    QCoreApplication::processEvents();
    probes.enabled = false;
    QCOMPARE(probes.final_reconciliations, 1);
    QCOMPARE(probes.refilters, 0);
    QVERIFY(!f.header(0).isValid());
}

// Finding 3e: a price changed while a refresh is running is reconciled
// when the refresh ends; a failed refresh reconciles it too.
void MainWindowTest::priceCommitDuringARefreshWaitsForItsEnd()
{
    PricedTabsFixture f;
    f.tree->expand(f.header(0));
    QSignalSpy resets(f.model, &QAbstractItemModel::modelReset);
    // A delta opens the refresh.
    f.fixture.itemsManager->onTabRefreshed(f.tabs[2], {f.items[4], f.items[5]});
    f.tree->selectionModel()->setCurrentIndex(f.row(0, "Alpha"),
                                              QItemSelectionModel::ClearAndSelect
                                                  | QItemSelectionModel::Rows);
    applyBuyoutCommand(f.fixture, Buyout::BUYOUT_TYPE_INHERIT, Currency::CURRENCY_NONE, "");
    QCoreApplication::processEvents();
    QVERIFY(f.row(0, "Alpha").isValid());
    QCOMPARE(resets.count(), 0);

    f.fixture.window->onRefreshFinished(RefreshOutcome{FailedRefresh{RateLimit::FetchError{}}});
    QCoreApplication::processEvents();
    QVERIFY(!f.row(0, "Alpha").isValid());
    QVERIFY(f.row(0, "Bravo").isValid());
    QCOMPARE(resets.count(), 0);
}

// With Name active, a buyout batch emits dataChanged for the affected visible
// Price/Date cells and performs no reordering: cell repaint is independent of
// the active sort column (D1 rule 4).
void MainWindowTest::priceCellsRepaintUnderAnySortColumn()
{
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    QVERIFY(tree);

    const ItemLocation tabA = makeTestStashLocation("stash-alpha", "Alpha Tab", 0);
    Items items;
    items.push_back(makeMainWindowItem("item-a", "Alpha", "Sword", tabA));
    items.push_back(makeMainWindowItem("item-b", "Bravo", "Sword", tabA));
    items.push_back(makeMainWindowItem("item-c", "Charlie", "Sword", tabA));
    fixture.itemsManager->onItemsRefreshed(items, {tabA}, false);

    // Name (column 0) stays the active sort column.
    auto *model = tree->model();
    const QModelIndex bucket = findBucket(*model, tabA.getHeader());
    QVERIFY(bucket.isValid());
    tree->expand(bucket);
    const QStringList namesBefore = bucketItemNames(*model, bucket);
    const QModelIndex target = findItemRow(*model, bucket, "Bravo Sword");
    QVERIFY(target.isValid());
    tree->selectionModel()->setCurrentIndex(target,
                                            QItemSelectionModel::ClearAndSelect
                                                | QItemSelectionModel::Rows);

    auto &probes = ModelProbes::instance();
    probes.reset();
    probes.enabled = true;
    QSignalSpy changed(model, &QAbstractItemModel::dataChanged);
    QList<QList<QVariant>> repaints;
    QSignalSpy layouts(model, &QAbstractItemModel::layoutChanged);
    applyBuyoutCommand(fixture, Buyout::BUYOUT_TYPE_BUYOUT, Currency::CURRENCY_CHAOS_ORB, "7");

    // The batch emitted once, repainted the affected Price/Date cells, and
    // reordered nothing.
    QCOMPARE(probes.model_updates, 1);
    QCOMPARE(probes.bucket_sorts, 0);
    QCOMPARE(layouts.count(), 0);
    probes.enabled = false;
    QCOMPARE(bucketItemNames(*model, bucket), namesBefore);

    repaints = priceRepaints(changed);
    QCOMPARE(repaints.count(), 1);
    const QModelIndex topLeft = repaints.at(0).at(0).toModelIndex();
    const QModelIndex bottomRight = repaints.at(0).at(1).toModelIndex();
    QCOMPARE(topLeft.parent(), bucket);
    QVERIFY(topLeft.row() <= target.row());
    QVERIFY(bottomRight.row() >= target.row());
    // The span covers the Price (1) and Date (2) columns.
    QVERIFY(topLeft.column() <= 1);
    QVERIFY(bottomRight.column() >= 2);
}

// The buyout repaint must reach EVERY visible occurrence of an affected id: the
// published copy can hold one id in two tabs (M2 D6, "What is left"), and
// id-less items share the empty one.
void MainWindowTest::buyoutRepaintCoversEveryVisibleOccurrence()
{
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    QVERIFY(tree);

    const ItemLocation tabA = makeTestStashLocation("stash-alpha", "Alpha Tab", 0);
    const ItemLocation tabB = makeTestStashLocation("stash-beta", "Beta Tab", 1);
    Items items;
    items.push_back(makeMainWindowItem("item-x", "Mover", "Sword", tabA));
    items.push_back(makeMainWindowItem("item-x", "MoverTwo", "Sword", tabB));
    items.push_back(makeMainWindowItem("", "Ghost", "Sword", tabB));
    items.push_back(makeMainWindowItem("item-d", "Delta", "Sword", tabA));
    fixture.itemsManager->onItemsRefreshed(items, {tabA, tabB}, false);

    // Name stays the active sort column: pure repaint, no reordering.
    auto *model = tree->model();
    const QModelIndex bucketA = findBucket(*model, tabA.getHeader());
    const QModelIndex bucketB = findBucket(*model, tabB.getHeader());
    QVERIFY(bucketA.isValid());
    QVERIFY(bucketB.isValid());
    tree->expand(bucketA);
    tree->expand(bucketB);

    // Editing the duplicated id through its tab-A occurrence repaints BOTH
    // occurrences — one span per affected bucket, each covering exactly
    // the affected row (the unaffected Delta and Ghost rows stay outside).
    const QModelIndex moverA = findItemRow(*model, bucketA, "Mover Sword");
    const QModelIndex moverB = findItemRow(*model, bucketB, "MoverTwo Sword");
    QVERIFY(moverA.isValid());
    QVERIFY(moverB.isValid());
    tree->selectionModel()->setCurrentIndex(moverA,
                                            QItemSelectionModel::ClearAndSelect
                                                | QItemSelectionModel::Rows);
    QSignalSpy changed(model, &QAbstractItemModel::dataChanged);
    QList<QList<QVariant>> repaints;
    applyBuyoutCommand(fixture, Buyout::BUYOUT_TYPE_BUYOUT, Currency::CURRENCY_CHAOS_ORB, "7");
    repaints = priceRepaints(changed);
    QCOMPARE(repaints.count(), 2);
    for (int n = 0; n < repaints.count(); ++n) {
        const QModelIndex topLeft = repaints.at(n).at(0).toModelIndex();
        const QModelIndex bottomRight = repaints.at(n).at(1).toModelIndex();
        const QModelIndex expected = (topLeft.parent() == bucketA) ? moverA : moverB;
        QCOMPARE(topLeft.parent(), expected.parent());
        QCOMPARE(topLeft.row(), expected.row());
        QCOMPARE(bottomRight.row(), expected.row());
    }

    // Editing the id-less item repaints its row too.
    const QModelIndex ghost = findItemRow(*model, bucketB, "Ghost Sword");
    QVERIFY(ghost.isValid());
    tree->selectionModel()->setCurrentIndex(ghost,
                                            QItemSelectionModel::ClearAndSelect
                                                | QItemSelectionModel::Rows);
    changed.clear();
    applyBuyoutCommand(fixture, Buyout::BUYOUT_TYPE_BUYOUT, Currency::CURRENCY_CHAOS_ORB, "3");
    repaints = priceRepaints(changed);
    QCOMPARE(repaints.count(), 1);
    const QModelIndex topLeft = repaints.at(0).at(0).toModelIndex();
    const QModelIndex bottomRight = repaints.at(0).at(1).toModelIndex();
    QCOMPARE(topLeft.parent(), bucketB);
    QCOMPARE(topLeft.row(), ghost.row());
    QCOMPARE(bottomRight.row(), ghost.row());
}

// D2: an unfiltered By-Tab refilter sorts no collapsed bucket; expanding one bucket sorts exactly that bucket, correctly.
// Unsorted is not unstable — a collapsed bucket keeps arrival order until
// something changes its contents.
void MainWindowTest::collapsedBucketsDeferSorting()
{
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    QVERIFY(tree);

    const ItemLocation tabA = makeTestStashLocation("stash-alpha", "Alpha Tab", 0);
    const ItemLocation tabB = makeTestStashLocation("stash-beta", "Beta Tab", 1);
    Items items;
    items.push_back(makeMainWindowItem("item-a", "Alpha", "Sword", tabA));
    items.push_back(makeMainWindowItem("item-c", "Charlie", "Sword", tabA));
    items.push_back(makeMainWindowItem("item-b", "Bravo", "Sword", tabA));
    items.push_back(makeMainWindowItem("item-e", "Echo", "Sword", tabB));
    items.push_back(makeMainWindowItem("item-d", "Delta", "Sword", tabB));
    fixture.itemsManager->onItemsRefreshed(items, {tabA, tabB}, false);

    auto &probes = ModelProbes::instance();
    probes.reset();
    probes.enabled = true;

    // The user refilter of the default-collapsed unfiltered view: the
    // whole sort toll disappears, not merely cheapens.
    fixture.window->onSearchFormChange();
    QCOMPARE(probes.refilters, 1);
    QCOMPARE(probes.bucket_sorts, 0);

    // Arrival order, deterministically, until expansion sorts.
    auto *model = tree->model();
    const QModelIndex bucketA = findBucket(*model, tabA.getHeader());
    QVERIFY(bucketA.isValid());
    QCOMPARE(bucketItemNames(*model, bucketA),
             QStringList({"Alpha Sword", "Charlie Sword", "Bravo Sword"}));

    // Expanding sorts exactly the expanded bucket (default indicator:
    // Name descending).
    tree->expand(bucketA);
    QCOMPARE(probes.bucket_sorts, 1);
    QCOMPARE(probes.bucket_sorts_by_location[LocationInventory::keyFor(tabA)], 1);
    QCOMPARE(probes.bucket_sorts_by_location[LocationInventory::keyFor(tabB)], 0);
    probes.enabled = false;
    QCOMPARE(bucketItemNames(*model, bucketA),
             QStringList({"Charlie Sword", "Bravo Sword", "Alpha Sword"}));
}

// D2: a user refilter with N saved expansions sorts exactly those N buckets on
// restore — the restore's expand signals find the fresh buckets' flags invalid
// and sort each, and nothing sorts the rest.
void MainWindowTest::restoredExpansionSortsRestoredBucketsOnly()
{
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    QVERIFY(tree);

    const ItemLocation tabA = makeTestStashLocation("stash-alpha", "Alpha Tab", 0);
    const ItemLocation tabB = makeTestStashLocation("stash-beta", "Beta Tab", 1);
    const ItemLocation tabC = makeTestStashLocation("stash-gamma", "Gamma Tab", 2);
    Items items;
    items.push_back(makeMainWindowItem("item-a", "Alpha", "Sword", tabA));
    items.push_back(makeMainWindowItem("item-b", "Bravo", "Sword", tabA));
    items.push_back(makeMainWindowItem("item-d", "Delta", "Sword", tabB));
    items.push_back(makeMainWindowItem("item-c", "Charlie", "Sword", tabB));
    items.push_back(makeMainWindowItem("item-e", "Echo", "Sword", tabC));
    items.push_back(makeMainWindowItem("item-f", "Foxtrot", "Sword", tabC));
    fixture.itemsManager->onItemsRefreshed(items, {tabA, tabB, tabC}, false);

    auto *model = tree->model();
    tree->expand(findBucket(*model, tabA.getHeader()));
    tree->expand(findBucket(*model, tabC.getHeader()));

    auto &probes = ModelProbes::instance();
    probes.reset();
    probes.enabled = true;
    fixture.window->onSearchFormChange();
    QCOMPARE(probes.refilters, 1);
    QCOMPARE(probes.bucket_sorts, 2);
    QCOMPARE(probes.bucket_sorts_by_location[LocationInventory::keyFor(tabA)], 1);
    QCOMPARE(probes.bucket_sorts_by_location[LocationInventory::keyFor(tabB)], 0);
    QCOMPARE(probes.bucket_sorts_by_location[LocationInventory::keyFor(tabC)], 1);
    probes.enabled = false;

    // The restored buckets are sorted; the collapsed one keeps arrival
    // order.
    QCOMPARE(bucketItemNames(*model, findBucket(*model, tabA.getHeader())),
             QStringList({"Bravo Sword", "Alpha Sword"}));
    QCOMPARE(bucketItemNames(*model, findBucket(*model, tabB.getHeader())),
             QStringList({"Delta Sword", "Charlie Sword"}));
}

// D2 rule 5: a filtered search is default-expanded, so every visible bucket of
// the result presents sorted — established eagerly in the refilter's one
// view-wide pass, not per expand signal.
void MainWindowTest::filteredSearchSortsAllVisibleBuckets()
{
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    auto *name = findNameFilter(*fixture.window);
    QVERIFY(tree);
    QVERIFY(name);

    const ItemLocation tabA = makeTestStashLocation("stash-alpha", "Alpha Tab", 0);
    const ItemLocation tabB = makeTestStashLocation("stash-beta", "Beta Tab", 1);
    Items items;
    items.push_back(makeMainWindowItem("item-a", "Alpha", "Sword", tabA));
    items.push_back(makeMainWindowItem("item-c", "Charlie", "Sword", tabA));
    items.push_back(makeMainWindowItem("item-z", "Zulu", "Axe", tabA));
    items.push_back(makeMainWindowItem("item-e", "Echo", "Sword", tabB));
    items.push_back(makeMainWindowItem("item-d", "Delta", "Sword", tabB));
    fixture.itemsManager->onItemsRefreshed(items, {tabA, tabB}, false);

    name->setFocus();
    QTest::keyClicks(name, "sword");
    auto &probes = ModelProbes::instance();
    probes.reset();
    probes.enabled = true;
    fixture.window->onSearchFormChange();
    QCOMPARE(probes.refilters, 1);
    QCOMPARE(probes.bucket_sorts, 2);
    probes.enabled = false;

    auto *model = tree->model();
    const QModelIndex bucketA = findBucket(*model, tabA.getHeader());
    const QModelIndex bucketB = findBucket(*model, tabB.getHeader());
    QVERIFY(bucketA.isValid());
    QVERIFY(bucketB.isValid());
    QVERIFY(tree->isExpanded(bucketA));
    QVERIFY(tree->isExpanded(bucketB));
    QCOMPARE(bucketItemNames(*model, bucketA), QStringList({"Charlie Sword", "Alpha Sword"}));
    QCOMPARE(bucketItemNames(*model, bucketB), QStringList({"Echo Sword", "Delta Sword"}));
}

// D2: expand (sort), collapse, re-expand with no intervening invalidation — no
// sort runs the second time, and the order is the sorted one.
// Arrival order is never reconstructed; collapse is a view event, not a model
// event.
void MainWindowTest::sortedOrderSurvivesCollapse()
{
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    QVERIFY(tree);

    const ItemLocation tabA = makeTestStashLocation("stash-alpha", "Alpha Tab", 0);
    Items items;
    items.push_back(makeMainWindowItem("item-a", "Alpha", "Sword", tabA));
    items.push_back(makeMainWindowItem("item-c", "Charlie", "Sword", tabA));
    items.push_back(makeMainWindowItem("item-b", "Bravo", "Sword", tabA));
    fixture.itemsManager->onItemsRefreshed(items, {tabA}, false);

    auto *model = tree->model();
    const QModelIndex bucketA = findBucket(*model, tabA.getHeader());
    QVERIFY(bucketA.isValid());
    tree->expand(bucketA);
    QCOMPARE(bucketItemNames(*model, bucketA),
             QStringList({"Charlie Sword", "Bravo Sword", "Alpha Sword"}));

    auto &probes = ModelProbes::instance();
    probes.reset();
    probes.enabled = true;
    tree->collapse(bucketA);
    tree->expand(bucketA);
    QCOMPARE(probes.bucket_sorts, 0);
    probes.enabled = false;
    QCOMPARE(bucketItemNames(*model, bucketA),
             QStringList({"Charlie Sword", "Bravo Sword", "Alpha Sword"}));
}

// D2: flipping the direction sorts an expanded bucket, once for each flip, also
// one that was collapsed and expanded again since its last sort; collapsing and
// expanding it keeps the flipped order.
void MainWindowTest::directionFlipSortsExpandedBucketOnce()
{
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    QVERIFY(tree);

    const ItemLocation tabA = makeTestStashLocation("stash-alpha", "Alpha Tab", 0);
    Items items;
    items.push_back(makeMainWindowItem("item-a", "Alpha", "Sword", tabA));
    items.push_back(makeMainWindowItem("item-c", "Charlie", "Sword", tabA));
    items.push_back(makeMainWindowItem("item-b", "Bravo", "Sword", tabA));
    fixture.itemsManager->onItemsRefreshed(items, {tabA}, false);

    auto *model = tree->model();
    const QModelIndex bucketA = findBucket(*model, tabA.getHeader());
    QVERIFY(bucketA.isValid());
    tree->expand(bucketA);

    auto &probes = ModelProbes::instance();
    probes.reset();
    probes.enabled = true;
    tree->header()->setSortIndicator(0, Qt::AscendingOrder);
    QCOMPARE(probes.bucket_sorts, 1);
    const QStringList ascending{"Alpha Sword", "Bravo Sword", "Charlie Sword"};
    QCOMPARE(bucketItemNames(*model, bucketA), ascending);

    tree->collapse(bucketA);
    tree->expand(bucketA);
    QCOMPARE(probes.bucket_sorts, 1);
    QCOMPARE(bucketItemNames(*model, bucketA), ascending);

    tree->header()->setSortIndicator(0, Qt::DescendingOrder);
    QCOMPARE(probes.bucket_sorts, 2);
    probes.enabled = false;
    QCOMPARE(bucketItemNames(*model, bucketA),
             QStringList({"Charlie Sword", "Bravo Sword", "Alpha Sword"}));
}

// D1/D2: switching the active column clears every sorted flag and re-sorts
// materialized buckets only, and so does a direction flip after the switch;
// collapsed buckets sort at their next expansion.
void MainWindowTest::sortColumnSwitchResortsVisibleBucketsOnly()
{
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    QVERIFY(tree);

    const ItemLocation tabA = makeTestStashLocation("stash-alpha", "Alpha Tab", 0);
    const ItemLocation tabB = makeTestStashLocation("stash-beta", "Beta Tab", 1);
    const ItemLocation tabC = makeTestStashLocation("stash-gamma", "Gamma Tab", 2);
    Items items;
    items.push_back(makeMainWindowItem("item-a", "Alpha", "Sword", tabA));
    items.push_back(makeMainWindowItem("item-b", "Bravo", "Sword", tabA));
    items.push_back(makeMainWindowItem("item-c", "Charlie", "Sword", tabB));
    items.push_back(makeMainWindowItem("item-d", "Delta", "Sword", tabB));
    items.push_back(makeMainWindowItem("item-f", "Foxtrot", "Sword", tabC));
    items.push_back(makeMainWindowItem("item-e", "Echo", "Sword", tabC));
    fixture.itemsManager->onItemsRefreshed(items, {tabA, tabB, tabC}, false);

    auto *model = tree->model();
    tree->expand(findBucket(*model, tabA.getHeader()));
    tree->expand(findBucket(*model, tabB.getHeader()));

    // The switch (Name -> Quality): the materialized set
    // re-sorts; the collapsed bucket is untouched.
    auto &probes = ModelProbes::instance();
    probes.reset();
    probes.enabled = true;
    tree->header()->setSortIndicator(3, Qt::AscendingOrder);
    QCOMPARE(probes.bucket_sorts, 2);
    QCOMPARE(probes.bucket_sorts_by_location[LocationInventory::keyFor(tabC)], 0);

    // The flip after the switch sorts the same buckets again.
    tree->header()->setSortIndicator(3, Qt::DescendingOrder);
    QCOMPARE(probes.bucket_sorts, 4);

    // The collapsed bucket pays at its next expansion, under the new
    // column, exactly once.
    tree->expand(findBucket(*model, tabC.getHeader()));
    QCOMPARE(probes.bucket_sorts, 5);
    QCOMPARE(probes.bucket_sorts_by_location[LocationInventory::keyFor(tabC)], 1);
    probes.enabled = false;
}

// A clean By-Tab search left and shown again keeps its expansion and its order:
// nothing filters or sorts.
void MainWindowTest::reactivatedCleanSearchSortsNothing()
{
    MainWindowFixture fixture;
    auto *tabs = findSearchTabs(*fixture.window);
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    QVERIFY(tabs && tree);

    const ItemLocation tabA = makeTestStashLocation("stash-alpha", "Alpha Tab", 0);
    Items items;
    items.push_back(makeMainWindowItem("item-a", "Alpha", "Sword", tabA));
    items.push_back(makeMainWindowItem("item-b", "Bravo", "Sword", tabA));
    fixture.itemsManager->onItemsRefreshed(items, {tabA}, false);
    tree->expand(findBucket(*tree->model(), tabA.getHeader()));
    tabs->setCurrentIndex(1);

    auto &probes = ModelProbes::instance();
    probes.reset();
    probes.enabled = true;
    tabs->setCurrentIndex(0);
    QCOMPARE(probes.refilters, 0);
    QCOMPARE(probes.bucket_sorts, 0);
    probes.enabled = false;
    const QModelIndex bucketA = findBucket(*tree->model(), tabA.getHeader());
    QVERIFY(bucketA.isValid());
    QVERIFY(tree->isExpanded(bucketA));
    QCOMPARE(bucketItemNames(*tree->model(), bucketA), QStringList({"Bravo Sword", "Alpha Sword"}));
}

// The buyout batch's layout operation matches its affected MATERIALIZED scope.
// A Price-active batch touching only a collapsed bucket performs no reorder and
// emits no layout signals — the invalidation is flag-only, and the deferred
// sort pays at expansion with the fresh buyout in the order. A batch touching
// one expanded bucket scopes the whole layout dance to that bucket and leaves
// other expanded buckets' sorts untouched.
void MainWindowTest::buyoutReorderScopedToAffectedMaterializedBuckets()
{
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    QVERIFY(tree);

    const ItemLocation tabA = makeTestStashLocation("stash-alpha", "Alpha Tab", 0);
    const ItemLocation tabB = makeTestStashLocation("stash-beta", "Beta Tab", 1);
    const auto alpha = makeMainWindowItem("item-a", "Alpha", "Sword", tabA);
    const auto delta = makeMainWindowItem("item-d", "Delta", "Sword", tabB);
    Items items;
    items.push_back(alpha);
    items.push_back(makeMainWindowItem("item-b", "Bravo", "Sword", tabA));
    items.push_back(delta);
    items.push_back(makeMainWindowItem("item-e", "Echo", "Sword", tabB));
    fixture.itemsManager->onItemsRefreshed(items, {tabA, tabB}, false);

    // Price ascending; only bucket A is materialized.
    tree->header()->setSortIndicator(1, Qt::AscendingOrder);
    auto *model = tree->model();
    const QModelIndex bucketA = findBucket(*model, tabA.getHeader());
    QVERIFY(bucketA.isValid());
    tree->expand(bucketA);
    QCOMPARE(bucketItemNames(*model, bucketA), QStringList({"Alpha Sword", "Bravo Sword"}));

    auto &probes = ModelProbes::instance();
    probes.reset();
    probes.enabled = true;
    QSignalSpy layouts(model, &QAbstractItemModel::layoutChanged);

    // A direct manager mutation (the scoped pricing pass's shape) pricing
    // an item in collapsed B: one batch, cells repaint, but nothing
    // materialized is affected — no layout operation at all.
    fixture.buyoutFixture.manager->set(*delta, makeChaosBuyout(5));
    QCOMPARE(probes.model_updates, 1);
    QCOMPARE(probes.bucket_sorts, 0);
    QCOMPARE(layouts.count(), 0);

    // The deferred sort pays at expansion, with the new price in the
    // order: Echo (unpriced, rank 0) now precedes Delta's 5c under Price
    // ascending — the tie-break order would have been Delta first.
    const QModelIndex bucketB = findBucket(*model, tabB.getHeader());
    QVERIFY(bucketB.isValid());
    tree->expand(bucketB);
    QCOMPARE(probes.bucket_sorts, 1);
    QCOMPARE(bucketItemNames(*model, bucketB), QStringList({"Echo Sword", "Delta Sword"}));

    // Pricing an item in expanded A: the layout operation scopes to A —
    // one layoutChanged naming A's subtree, one sort, and B's sort count is untouched.
    probes.reset();
    layouts.clear();
    fixture.buyoutFixture.manager->set(*alpha, makeChaosBuyout(7));
    QCOMPARE(probes.model_updates, 1);
    QCOMPARE(probes.bucket_sorts, 1);
    QCOMPARE(probes.bucket_sorts_by_location[LocationInventory::keyFor(tabA)], 1);
    QCOMPARE(probes.bucket_sorts_by_location[LocationInventory::keyFor(tabB)], 0);
    QCOMPARE(layouts.count(), 1);
    const auto layout_parents = layouts.at(0).at(0).value<QList<QPersistentModelIndex>>();
    QCOMPARE(layout_parents.size(), 1);
    QCOMPARE(QModelIndex(layout_parents.front()), bucketA);
    probes.enabled = false;
    QCOMPARE(bucketItemNames(*model, bucketA), QStringList({"Bravo Sword", "Alpha Sword"}));
}

// A style that scrolls an item view by pixel, as the macOS style does and no
// style a test runs under, and counts the cells a view has it measure.
class PixelScrollingStyle : public QProxyStyle
{
public:
    int styleHint(StyleHint hint,
                  const QStyleOption *option,
                  const QWidget *widget,
                  QStyleHintReturn *data) const override
    {
        if (hint == SH_ItemView_ScrollMode) {
            return QAbstractItemView::ScrollPerPixel;
        }
        return QProxyStyle::styleHint(hint, option, widget, data);
    }

    QSize sizeFromContents(ContentsType type,
                           const QStyleOption *option,
                           const QSize &size,
                           const QWidget *widget) const override
    {
        if (type == CT_ItemViewItem) {
            ++cells_measured;
        }
        return QProxyStyle::sizeFromContents(type, option, size, widget);
    }

    mutable qint64 cells_measured = 0;
};

// The cells the item tree measures for a change of the sort, with `rows`
// items expanded under a style that scrolls by pixel. Negative: the window
// did not come up.
static qint64 cellsMeasuredForASort(int rows)
{
    PixelScrollingStyle style;
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    if (!tree) {
        return -1;
    }
    tree->setStyle(&style);

    const ItemLocation tab = makeTestStashLocation("stash-alpha", "Alpha Tab", 0);
    Items items;
    for (int n = 0; n < rows; ++n) {
        items.push_back(
            makeMainWindowItem(QString("item-%1").arg(n), QString("Name %1").arg(n), "Sword", tab));
    }
    fixture.itemsManager->onItemsRefreshed(items, {tab}, true);
    fixture.window->show();
    if (!QTest::qWaitForWindowExposed(fixture.window.get())) {
        return -1;
    }
    const auto settle = [&style] {
        qint64 seen = -1;
        while (seen != style.cells_measured) {
            seen = style.cells_measured;
            QTest::qWait(20);
        }
    };
    tree->expandAll();
    tree->header()->setSortIndicator(0, Qt::AscendingOrder);
    settle();

    style.cells_measured = 0;
    tree->header()->setSortIndicator(0, Qt::DescendingOrder);
    settle();
    return style.cells_measured;
}

// To place a scroll bar in pixels a tree needs the height of every row, and
// asks each cell of each row for it after every change unless it knows the
// rows to be one height. On macOS, whose style scrolls by pixel, a filter, a
// sort or a refresh reply cost 1.3 s over 36,000 rows that way. What a sort
// measures must not grow with the rows: the columns are sized from a fixed
// number of them.
void MainWindowTest::aSortMeasuresNoMoreCellsForMoreRows()
{
    // The control: a tree takes the way it scrolls from this style.
    {
        PixelScrollingStyle style;
        QTreeView plain;
        plain.setStyle(&style);
        QCOMPARE(plain.verticalScrollMode(), QAbstractItemView::ScrollPerPixel);
    }

    const int fewer = 2000;
    const int more = 4000;
    const qint64 for_fewer = cellsMeasuredForASort(fewer);
    const qint64 for_more = cellsMeasuredForASort(more);
    QVERIFY(for_fewer > 0);
    QVERIFY(for_more > 0);
    // Less than one cell for each row added, where measuring every row asks
    // every column of it.
    QVERIFY2((for_more - for_fewer) < (more - fewer),
             qPrintable(QString("a sort of %1 rows measured %2 cells and one of %3 rows %4: the "
                                "tree measures each row")
                            .arg(fewer)
                            .arg(for_fewer)
                            .arg(more)
                            .arg(for_more)));
}

// The option a tree hands its delegate for a cell, which a view keeps
// protected.
class TreeOption : public QTreeView
{
public:
    static QStyleOptionViewItem of(const QTreeView &tree)
    {
        QStyleOptionViewItem option;
        (tree.*&TreeOption::initViewItemOption)(&option);
        return option;
    }
};

void MainWindowTest::noRowIsShorterThanACellOfItAsks_data()
{
    QTest::addColumn<bool>("by_item");
    QTest::addColumn<bool>("first_column_out_of_view");
    QTest::addColumn<bool>("font_shrank");

    QTest::newRow("by tab") << false << false << false;
    QTest::newRow("by item") << true << false << false;
    QTest::newRow("by tab, the first column out of view") << false << true << false;
    QTest::newRow("by item, the first column out of view") << true << true << false;
    QTest::newRow("by tab, after the font shrank") << false << false << true;
}

// The tree is told that its rows are one height, and takes that height from
// its first row, over the columns from the first in view to the last. The
// kinds of row ask for different heights: a tab's cell has a check box, an
// item's has room for an icon, the one row above the items of By Item has
// neither. So the first row must ask for what the tallest kind asks, in each
// of its cells, or the rows under it are cut.
void MainWindowTest::noRowIsShorterThanACellOfItAsks()
{
    QFETCH(bool, by_item);
    QFETCH(bool, first_column_out_of_view);
    QFETCH(bool, font_shrank);

    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    QVERIFY(tree);
    const QFont font = tree->font();
    if (font_shrank) {
        QFont large = font;
        large.setPointSizeF(font.pointSizeF() * 3);
        tree->setFont(large);
    }

    const ItemLocation tab_a = makeTestStashLocation("stash-alpha", "Alpha Tab", 0);
    const ItemLocation tab_b = makeTestStashLocation("stash-bravo", "Bravo Tab", 1);
    Items items;
    for (int n = 0; n < 3; ++n) {
        items.push_back(
            makeMainWindowItem(QString("a%1").arg(n), QString("a%1").arg(n), "Sword", tab_a));
        items.push_back(
            makeMainWindowItem(QString("b%1").arg(n), QString("b%1").arg(n), "Sword", tab_b));
    }
    fixture.itemsManager->onItemsRefreshed(items, {tab_a, tab_b}, true);
    fixture.window->show();
    QVERIFY(QTest::qWaitForWindowExposed(fixture.window.get()));
    if (by_item) {
        switchToByItemView(fixture);
    }
    tree->expandAll();
    // The columns are sized a moment after the rows are shown.
    QTest::qWait(300);

    if (font_shrank) {
        tree->setFont(font);
    }
    if (first_column_out_of_view) {
        // Each column as wide as the tree, and the tree at its last one.
        for (int column = 0; column < tree->header()->count(); ++column) {
            tree->header()->resizeSection(column, tree->viewport()->width());
        }
        tree->horizontalScrollBar()->setValue(tree->horizontalScrollBar()->maximum());
        QVERIFY(tree->header()->visualIndexAt(0) > 0);
    }
    // A new layout, as a filter, a sort or a refresh brings one.
    tree->doItemsLayout();
    QTest::qWait(50);

    const QAbstractItemModel &model = *tree->model();
    const QStyleOptionViewItem option = TreeOption::of(*tree);
    const QStyledItemDelegate stock;
    struct Row
    {
        QString name;
        int asked;
        int drawn;
    };
    std::vector<Row> rows;
    const std::function<void(const QModelIndex &)> read = [&](const QModelIndex &parent) {
        for (int row = 0; row < model.rowCount(parent); ++row) {
            const QModelIndex index = model.index(row, 0, parent);
            int asked = 0;
            for (int column = 0; column < model.columnCount(parent); ++column) {
                asked = std::max(asked,
                                 stock.sizeHint(option, model.index(row, column, parent)).height());
            }
            rows.push_back({index.data().toString(), asked, tree->visualRect(index).height()});
            read(index);
        }
    };
    read(QModelIndex());
    QCOMPARE(rows.size(), by_item ? size_t{7} : size_t{8});

    int tallest = 0;
    for (const Row &row : rows) {
        tallest = std::max(tallest, row.asked);
    }
    for (const Row &row : rows) {
        QVERIFY2(row.drawn >= row.asked,
                 qPrintable(QString("the row \"%1\" is drawn %2 pixels high and a cell of it "
                                    "asks for %3")
                                .arg(row.name)
                                .arg(row.drawn)
                                .arg(row.asked)));
        // Nor taller than the tallest row asks, where rows of each kind are
        // in the tree.
        if (!by_item) {
            QVERIFY2(row.drawn == tallest,
                     qPrintable(QString("the row \"%1\" is drawn %2 pixels high and the tallest "
                                        "row asks for %3")
                                    .arg(row.name)
                                    .arg(row.drawn)
                                    .arg(tallest)));
        }
    }
}

// D3: refresh one tab; every other bucket's expansion, selection, and
// persistent indexes are untouched, and no restore machinery runs at all.
void MainWindowTest::unrelatedDeltaLeavesOtherBucketsUntouched()
{
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    QVERIFY(tree);

    const ItemLocation tabA = makeTestStashLocation("stash-alpha", "Alpha Tab", 0);
    const ItemLocation tabB = makeTestStashLocation("stash-beta", "Beta Tab", 1);
    Items items;
    items.push_back(makeMainWindowItem("item-a1", "AlphaOne", "Sword", tabA));
    items.push_back(makeMainWindowItem("item-a2", "AlphaTwo", "Sword", tabA));
    items.push_back(makeMainWindowItem("item-b1", "BravoOne", "Sword", tabB));
    items.push_back(makeMainWindowItem("item-b2", "BravoTwo", "Sword", tabB));
    fixture.itemsManager->onItemsRefreshed(items, {tabA, tabB}, false);

    auto *model = tree->model();
    const QModelIndex bucketA = findBucket(*model, tabA.getHeader());
    const QModelIndex bucketB = findBucket(*model, tabB.getHeader());
    QVERIFY(bucketA.isValid());
    QVERIFY(bucketB.isValid());
    tree->expand(bucketA);
    tree->expand(bucketB);

    // Select a row in B and pin persistent indexes across its subtree.
    const QModelIndex selected = findItemRow(*model, bucketB, "BravoOne Sword");
    QVERIFY(selected.isValid());
    tree->selectionModel()->setCurrentIndex(selected,
                                            QItemSelectionModel::ClearAndSelect
                                                | QItemSelectionModel::Rows);
    const QPersistentModelIndex persistentBucketB(bucketB);
    const QPersistentModelIndex persistentRowB(selected);
    const QStringList namesB = bucketItemNames(*model, bucketB);

    auto &probes = ModelProbes::instance();
    probes.reset();
    probes.enabled = true;
    QSignalSpy resets(model, &QAbstractItemModel::modelReset);

    // Refresh tab A: a full replacement with fresh objects.
    fixture.itemsManager->onTabRefreshed(tabA,
                                         {makeMainWindowItem("item-a3", "AlphaThree", "Sword", tabA),
                                          makeMainWindowItem("item-a1", "AlphaOne", "Sword", tabA)});

    // Nothing outside A moved: no reset, no capture/restore/reselect
    // machinery, B's rows and persistent indexes bit-identical, and the
    // selection never lapsed.
    QCOMPARE(resets.count(), 0);
    QCOMPARE(probes.expansion_captures, 0);
    QCOMPARE(probes.expansion_restores, 0);
    QCOMPARE(probes.scroll_captures, 0);
    QCOMPARE(probes.scroll_restores, 0);
    QCOMPARE(probes.reselects, 0);
    QCOMPARE(probes.refilters, 0);
    probes.enabled = false;
    QVERIFY(tree->isExpanded(findBucket(*model, tabB.getHeader())));
    QVERIFY(persistentBucketB.isValid());
    QVERIFY(persistentRowB.isValid());
    QCOMPARE(persistentRowB.data().toString(), "BravoOne Sword");
    QCOMPARE(bucketItemNames(*model, findBucket(*model, tabB.getHeader())), namesB);
    const QModelIndexList selectedRows = tree->selectionModel()->selectedRows();
    QCOMPARE(selectedRows.size(), 1);
    QCOMPARE(selectedRows.front().data().toString(), "BravoOne Sword");
}

// D3: a content delta's row operations touch exactly the rows fetched from its
// FetchSourceKey within the affected bucket; row accounting, filtered
// membership, and keyed order are correct after application.
void MainWindowTest::deltaReplacesExactlyItsSourceRows()
{
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    auto *name = findNameFilter(*fixture.window);
    QVERIFY(tree);
    QVERIFY(name);

    const ItemLocation tabA = makeTestStashLocation("stash-alpha", "Alpha Tab", 0);
    const ItemLocation tabB = makeTestStashLocation("stash-beta", "Beta Tab", 1);
    Items items;
    items.push_back(makeMainWindowItem("item-a1", "AlphaItem One", "Sword", tabA));
    items.push_back(makeMainWindowItem("item-a2", "AlphaItem Two", "Sword", tabA));
    items.push_back(makeMainWindowItem("item-b1", "BetaItem", "Sword", tabB));
    fixture.itemsManager->onItemsRefreshed(items, {tabA, tabB}, false);

    // An active filter, so filtered membership is exercised: "item"
    // matches every seeded name (the arrivals include one it rejects).
    name->setFocus();
    QTest::keyClicks(name, "item");
    fixture.window->onSearchFormChange();
    tree->header()->setSortIndicator(0, Qt::AscendingOrder);

    auto *model = tree->model();
    // Expand A so the delta takes the visible-bucket merge path.
    tree->expand(findBucket(*model, tabA.getHeader()));
    QSignalSpy resets(model, &QAbstractItemModel::modelReset);
    QSignalSpy removals(model, &QAbstractItemModel::rowsRemoved);
    QSignalSpy insertions(model, &QAbstractItemModel::rowsInserted);

    // The delta replaces tab A: one retained id under a fresh object, one
    // new item, and one arrival the active filter rejects.
    fixture.itemsManager
        ->onTabRefreshed(tabA,
                         {makeMainWindowItem("item-a4", "AlphaItem Zed", "Sword", tabA),
                          makeMainWindowItem("item-a2", "AlphaItem Two", "Sword", tabA),
                          makeMainWindowItem("item-a5", "NomatchAxe", "Sword", tabA)});

    // No reset; A holds exactly the filtered arrivals in keyed order; B's
    // rows were never touched.
    QCOMPARE(resets.count(), 0);
    QCOMPARE(removals.count(), 1);
    QVERIFY(insertions.count() >= 1);
    const QModelIndex bucketA = findBucket(*model, tabA.getHeader());
    QVERIFY(bucketA.isValid());
    QCOMPARE(bucketItemNames(*model, bucketA),
             QStringList({"AlphaItem Two Sword", "AlphaItem Zed Sword"}));
    const QModelIndex bucketB = findBucket(*model, tabB.getHeader());
    QVERIFY(bucketB.isValid());
    QCOMPARE(bucketItemNames(*model, bucketB), QStringList({"BetaItem Sword"}));
}

// D3: with an expanded parent bucket holding parent items plus two children's
// items whose sort keys interleave, one child's delta replaces only that
// child's rows AND the resulting bucket order is globally sorted — the arrivals
// are merged into the retained rows, not appended or sorted separately. Sibling
// and parent rows' persistent indexes survive.
void MainWindowTest::childDeltaPreservesSiblingSourcesInParentBucket()
{
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    QVERIFY(tree);

    const ItemLocation parent = makeTestStashLocation("stash-pppp", "Maps", 0);
    ItemLocation child1 = parent;
    child1.setFetchId("child-0001");
    ItemLocation child2 = parent;
    child2.setFetchId("child-0002");

    // Names interleave under the Name sort across all three sources.
    Items items;
    items.push_back(makeMainWindowItem("item-p1", "Alpha", "Sword", parent));
    items.push_back(makeMainWindowItem("item-c1a", "Bravo", "Sword", child1));
    items.push_back(makeMainWindowItem("item-c2a", "Charlie", "Sword", child2));
    items.push_back(makeMainWindowItem("item-p2", "Echo", "Sword", parent));
    items.push_back(makeMainWindowItem("item-c1b", "Foxtrot", "Sword", child1));
    items.push_back(makeMainWindowItem("item-c2b", "Golf", "Sword", child2));
    fixture.itemsManager->onItemsRefreshed(items, {parent}, false);

    auto *model = tree->model();
    tree->header()->setSortIndicator(0, Qt::AscendingOrder);
    const QModelIndex bucket = findBucket(*model, parent.getHeader());
    QVERIFY(bucket.isValid());
    tree->expand(bucket);
    QCOMPARE(bucketItemNames(*model, bucket),
             QStringList({"Alpha Sword",
                          "Bravo Sword",
                          "Charlie Sword",
                          "Echo Sword",
                          "Foxtrot Sword",
                          "Golf Sword"}));

    // Pin the sibling's and parent's rows.
    const QPersistentModelIndex alphaRow(findItemRow(*model, bucket, "Alpha Sword"));
    const QPersistentModelIndex charlieRow(findItemRow(*model, bucket, "Charlie Sword"));
    const QPersistentModelIndex golfRow(findItemRow(*model, bucket, "Golf Sword"));
    QVERIFY(alphaRow.isValid() && charlieRow.isValid() && golfRow.isValid());

    QSignalSpy resets(model, &QAbstractItemModel::modelReset);
    // Child 1's delta: Bravo and Foxtrot leave; Delta and Hotel arrive,
    // interleaving with the retained rows under the sort.
    fixture.itemsManager->onTabRefreshed(child1,
                                         {makeMainWindowItem("item-c1c", "Hotel", "Sword", child1),
                                          makeMainWindowItem("item-c1d", "Delta", "Sword", child1)});

    QCOMPARE(resets.count(), 0);
    // Globally sorted: the merge interleaved the arrivals; an append or a
    // separate arrivals-only sort would leave Delta and Hotel at the end.
    QCOMPARE(bucketItemNames(*model, findBucket(*model, parent.getHeader())),
             QStringList({"Alpha Sword",
                          "Charlie Sword",
                          "Delta Sword",
                          "Echo Sword",
                          "Golf Sword",
                          "Hotel Sword"}));
    // Sibling and parent rows survived with their identities.
    QVERIFY(alphaRow.isValid());
    QVERIFY(charlieRow.isValid());
    QVERIFY(golfRow.isValid());
    QCOMPARE(alphaRow.data().toString(), "Alpha Sword");
    QCOMPARE(charlieRow.data().toString(), "Charlie Sword");
    QCOMPARE(golfRow.data().toString(), "Golf Sword");
}

// M2 D6 at the model layer: an empty replacement leaves an empty bucket row in
// an unfiltered search, never a bucket removal (deletion is a snapshot-boundary
// effect).
void MainWindowTest::emptyDeltaEmptiesBucketWithoutRemovingIt()
{
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    QVERIFY(tree);

    const ItemLocation tabA = makeTestStashLocation("stash-alpha", "Alpha Tab", 0);
    const ItemLocation tabB = makeTestStashLocation("stash-beta", "Beta Tab", 1);
    Items items;
    items.push_back(makeMainWindowItem("item-a1", "AlphaItem", "Sword", tabA));
    items.push_back(makeMainWindowItem("item-b1", "BetaItem", "Sword", tabB));
    fixture.itemsManager->onItemsRefreshed(items, {tabA, tabB}, false);

    auto *model = tree->model();
    const int top_level_rows = model->rowCount();
    QSignalSpy resets(model, &QAbstractItemModel::modelReset);

    fixture.itemsManager->onTabRefreshed(tabA, {});

    QCOMPARE(resets.count(), 0);
    QCOMPARE(model->rowCount(), top_level_rows);
    const QModelIndex bucketA = findBucket(*model, tabA.getHeader());
    QVERIFY(bucketA.isValid());
    QCOMPARE(model->rowCount(bucketA), 0);
    QCOMPARE(visibleItemNames(*tree), QStringList({"BetaItem Sword"}));
}

// After a delta, an item is found by id as if freshly refiltered, with no
// refilter: replacement adoption, cross-tab re-adoption and second-removal
// adjudication work against the maintained buckets.
void MainWindowTest::deltaUpdatesVisibleIndexesIncrementally()
{
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    QVERIFY(tree);

    const ItemLocation tabA = makeTestStashLocation("stash-alpha", "Alpha Tab", 0);
    const ItemLocation tabB = makeTestStashLocation("stash-beta", "Beta Tab", 1);
    Items items;
    items.push_back(makeMainWindowItem("item-x", "Mover", "Sword", tabA));
    items.push_back(makeMainWindowItem("item-b1", "BetaItem", "Sword", tabB));
    fixture.itemsManager->onItemsRefreshed(items, {tabA, tabB}, false);

    auto *model = tree->model();
    const QModelIndex bucketA = findBucket(*model, tabA.getHeader());
    QVERIFY(bucketA.isValid());
    tree->expand(bucketA);
    const QModelIndex mover = findItemRow(*model, bucketA, "Mover Sword");
    QVERIFY(mover.isValid());
    tree->selectionModel()->setCurrentIndex(mover,
                                            QItemSelectionModel::ClearAndSelect
                                                | QItemSelectionModel::Rows);

    auto &probes = ModelProbes::instance();
    probes.reset();
    probes.enabled = true;
    QSignalSpy resets(model, &QAbstractItemModel::modelReset);
    QSignalSpy removals(model, &QAbstractItemModel::rowsRemoved);

    // Replacement adoption: the same id under a fresh object — selection
    // follows by id to the new object.
    fixture.itemsManager->onTabRefreshed(tabA,
                                         {makeMainWindowItem("item-x", "Mover Two", "Sword", tabA)});
    QCOMPARE(tree->selectionModel()->selectedRows().size(), 1);
    QCOMPARE(tree->selectionModel()->selectedRows().front().data().toString(), "Mover Two Sword");

    // Cross-tab move: removal then insertion in another bucket; the
    // re-adoption looks the id up among the visible items.
    fixture.itemsManager->onTabRefreshed(tabA, {});
    fixture.itemsManager->onTabRefreshed(tabB,
                                         {makeMainWindowItem("item-x", "Mover Two", "Sword", tabB),
                                          makeMainWindowItem("item-b1", "BetaItem", "Sword", tabB)});
    const QModelIndex bucketB = findBucket(*model, tabB.getHeader());
    QVERIFY(bucketB.isValid());
    QCOMPARE(tree->selectionModel()->selectedRows().size(), 1);
    QCOMPARE(tree->selectionModel()->selectedRows().front().parent(), bucketB);

    // Second-removal adjudication: tab A's source no longer has visible
    // rows, so its empty delta finds nothing to remove — no row
    // operations at all. (Narrowed by the spec's July 31 amendment: the
    // M2 D9 source-index sets are deleted; source scoping is answered by
    // the items' own fetch keys during application.)
    const int removals_before = removals.count();
    fixture.itemsManager->onTabRefreshed(tabA, {});
    QCOMPARE(removals.count(), removals_before);

    // All of it without a single whole-collection rebuild or refilter.
    QCOMPARE(probes.refilters, 0);
    QCOMPARE(resets.count(), 0);
    probes.enabled = false;
}

// D3: a metadata delta that changes display ordering repositions the bucket via
// move operations; expansion and selection follow the stable (type, id) key.
void MainWindowTest::bucketRepositionsByMoveOnMetadataDelta()
{
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    QVERIFY(tree);

    const ItemLocation tabA = makeTestStashLocation("stash-aaaa", "Alpha", 0);
    const ItemLocation tabB = makeTestStashLocation("stash-bbbb", "Beta", 1);
    const ItemLocation tabC = makeTestStashLocation("stash-cccc", "Gamma", 2);
    Items items;
    items.push_back(makeMainWindowItem("item-a", "AlphaItem", "Sword", tabA));
    items.push_back(makeMainWindowItem("item-b", "BetaItem", "Sword", tabB));
    items.push_back(makeMainWindowItem("item-c", "GammaItem", "Sword", tabC));
    fixture.itemsManager->onItemsRefreshed(items, {tabA, tabB, tabC}, false);

    auto *model = tree->model();
    const QModelIndex bucketB = findBucket(*model, tabB.getHeader());
    QVERIFY(bucketB.isValid());
    tree->expand(bucketB);
    const QModelIndex selected = model->index(0, 0, bucketB);
    QVERIFY(selected.isValid());
    tree->selectionModel()->setCurrentIndex(selected,
                                            QItemSelectionModel::ClearAndSelect
                                                | QItemSelectionModel::Rows);

    QSignalSpy resets(model, &QAbstractItemModel::modelReset);
    QSignalSpy moves(model, &QAbstractItemModel::rowsMoved);

    // The delta moves B to the end of the display order, carrying the
    // tab's items under the fresh anchor (a delta replaces its source; an
    // empty one would also empty the tab).
    const ItemLocation movedB = makeTestStashLocation("stash-bbbb", "Beta", 5);
    fixture.itemsManager
        ->onTabRefreshed(movedB, {makeMainWindowItem("item-b", "BetaItem", "Sword", movedB)});

    QCOMPARE(resets.count(), 0);
    QCOMPARE(moves.count(), 1);
    QStringList headers;
    for (int row = 0; row < model->rowCount(); ++row) {
        headers.append(model->index(row, 0).data().toString());
    }
    QCOMPARE(headers, QStringList({"#1, \"Alpha\"", "#3, \"Gamma\"", "#6, \"Beta\""}));

    // Expansion and selection followed the stable key through the move.
    const QModelIndex movedBucket = findBucket(*model, movedB.getHeader());
    QVERIFY(movedBucket.isValid());
    QCOMPARE(movedBucket.row(), 2);
    QVERIFY(tree->isExpanded(movedBucket));
    const QModelIndexList selectedRows = tree->selectionModel()->selectedRows();
    QCOMPARE(selectedRows.size(), 1);
    QCOMPARE(selectedRows.front().data().toString(), "BetaItem Sword");
    QCOMPARE(selectedRows.front().parent(), movedBucket);
}

// D3: empty deltas carrying a rename, a move, and a new-empty-tab discovery
// each apply immediately — dataChanged / move / bucket insertion in an
// unfiltered search — with no final snapshot and no refilter, and the applied
// state persists after a terminal failure. (A color change rides the identical
// dataChanged path as the rename.)
void MainWindowTest::metadataDeltaAppliesWithoutItemIntersection()
{
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    QVERIFY(tree);

    const ItemLocation tabA = makeTestStashLocation("stash-aaaa", "Alpha", 0);
    const ItemLocation tabB = makeTestStashLocation("stash-bbbb", "Beta", 1);
    const ItemLocation tabC = makeTestStashLocation("stash-cccc", "Gamma", 2);
    Items items;
    items.push_back(makeMainWindowItem("item-a", "AlphaItem", "Sword", tabA));
    fixture.itemsManager->onItemsRefreshed(items, {tabA, tabB, tabC}, false);

    auto *model = tree->model();
    auto &probes = ModelProbes::instance();
    probes.reset();
    probes.enabled = true;
    QSignalSpy resets(model, &QAbstractItemModel::modelReset);
    QSignalSpy insertions(model, &QAbstractItemModel::rowsInserted);

    // Empty deltas: B renamed in place, C moved, E newly discovered
    // (never in the published tab list).
    fixture.itemsManager->onTabRefreshed(makeTestStashLocation("stash-bbbb", "Beta Renamed", 1), {});
    fixture.itemsManager->onTabRefreshed(makeTestStashLocation("stash-cccc", "Gamma", 5), {});
    fixture.itemsManager->onTabRefreshed(makeTestStashLocation("stash-eeee", "Epsilon", 4), {});

    // Everything rendered now: no reset, no refilter, no waiting for the
    // next user action or the final snapshot.
    const auto readHeaders = [&]() {
        QStringList headers;
        for (int row = 0; row < model->rowCount(); ++row) {
            headers.append(model->index(row, 0).data().toString());
        }
        return headers;
    };
    const QStringList expected(
        {"#1, \"Alpha\"", "#2, \"Beta Renamed\"", "#5, \"Epsilon\"", "#6, \"Gamma\""});
    QCOMPARE(readHeaders(), expected);
    QCOMPARE(resets.count(), 0);
    QCOMPARE(probes.refilters, 0);
    QCOMPARE(insertions.count(), 1); // Epsilon's bucket row

    // A terminal failure emits no final snapshot; the applied state
    // persists — the M2 "invisible until user action after terminal
    // failure" caveat is gone.
    fixture.window->onRefreshFinished(RefreshOutcome{FailedRefresh{RateLimit::FetchError{}}});
    QCOMPARE(readHeaders(), expected);
    QCOMPARE(resets.count(), 0);
    QCOMPARE(probes.refilters, 0);
    probes.enabled = false;
}

// D2: expand (sort), collapse, replace the bucket's contents by delta,
// re-expand — the bucket re-sorts exactly once, correctly. The delta's
// application on the collapsed bucket is arrival-ordered and sort-free; the
// deferred sort pays at expansion.
void MainWindowTest::collapsedInvalidBucketResortsOnReexpand()
{
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    QVERIFY(tree);

    const ItemLocation tabA = makeTestStashLocation("stash-alpha", "Alpha Tab", 0);
    Items items;
    items.push_back(makeMainWindowItem("item-a1", "Charlie", "Sword", tabA));
    items.push_back(makeMainWindowItem("item-a2", "Alpha", "Sword", tabA));
    fixture.itemsManager->onItemsRefreshed(items, {tabA}, false);

    auto *model = tree->model();
    tree->header()->setSortIndicator(0, Qt::AscendingOrder);
    const QModelIndex bucket = findBucket(*model, tabA.getHeader());
    QVERIFY(bucket.isValid());
    tree->expand(bucket);
    QCOMPARE(bucketItemNames(*model, bucket), QStringList({"Alpha Sword", "Charlie Sword"}));
    tree->collapse(bucket);

    // The replacement lands on the collapsed bucket: no sort runs during
    // application (probe), and the rows sit in arrival order.
    auto &probes = ModelProbes::instance();
    probes.reset();
    probes.enabled = true;
    fixture.itemsManager->onTabRefreshed(tabA,
                                         {makeMainWindowItem("item-a3", "Zulu", "Sword", tabA),
                                          makeMainWindowItem("item-a4", "Bravo", "Sword", tabA),
                                          makeMainWindowItem("item-a5", "Yankee", "Sword", tabA)});
    QCOMPARE(probes.bucket_sorts, 0);

    // Re-expansion sorts exactly that bucket, exactly once, correctly.
    tree->expand(findBucket(*model, tabA.getHeader()));
    QCOMPARE(probes.bucket_sorts, 1);
    QCOMPARE(probes.bucket_sorts_by_location[LocationInventory::keyFor(tabA)], 1);
    probes.enabled = false;
    QCOMPARE(bucketItemNames(*model, findBucket(*model, tabA.getHeader())),
             QStringList({"Bravo Sword", "Yankee Sword", "Zulu Sword"}));
}

// D3: a delta replacing a visible bucket's items yields fresh keyed order as
// part of application; stale order never persists on a visible bucket, and the
// order refresh is counted for that bucket alone.
void MainWindowTest::staleOrderNeverSurvivesDelta()
{
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    QVERIFY(tree);

    const ItemLocation tabA = makeTestStashLocation("stash-alpha", "Alpha Tab", 0);
    const ItemLocation tabB = makeTestStashLocation("stash-beta", "Beta Tab", 1);
    Items items;
    items.push_back(makeMainWindowItem("item-a1", "Charlie", "Sword", tabA));
    items.push_back(makeMainWindowItem("item-a2", "Alpha", "Sword", tabA));
    items.push_back(makeMainWindowItem("item-b1", "BetaItem", "Sword", tabB));
    fixture.itemsManager->onItemsRefreshed(items, {tabA, tabB}, false);

    auto *model = tree->model();
    tree->header()->setSortIndicator(0, Qt::AscendingOrder);
    const QModelIndex bucketA = findBucket(*model, tabA.getHeader());
    const QModelIndex bucketB = findBucket(*model, tabB.getHeader());
    QVERIFY(bucketA.isValid());
    QVERIFY(bucketB.isValid());
    tree->expand(bucketA);
    tree->expand(bucketB);

    auto &probes = ModelProbes::instance();
    probes.reset();
    probes.enabled = true;
    QSignalSpy resets(model, &QAbstractItemModel::modelReset);

    // Arrival order (Zulu, Bravo, Mike) deliberately disagrees with the
    // sort; the application must present keyed order immediately.
    fixture.itemsManager->onTabRefreshed(tabA,
                                         {makeMainWindowItem("item-a3", "Zulu", "Sword", tabA),
                                          makeMainWindowItem("item-a4", "Bravo", "Sword", tabA),
                                          makeMainWindowItem("item-a5", "Mike", "Sword", tabA)});

    QCOMPARE(resets.count(), 0);
    QCOMPARE(bucketItemNames(*model, findBucket(*model, tabA.getHeader())),
             QStringList({"Bravo Sword", "Mike Sword", "Zulu Sword"}));
    // The order refresh was counted for A alone; B's order never moved.
    QCOMPARE(probes.bucket_sorts_by_location[LocationInventory::keyFor(tabA)], 1);
    QCOMPARE(probes.bucket_sorts_by_location[LocationInventory::keyFor(tabB)], 0);
    probes.enabled = false;
    QCOMPARE(bucketItemNames(*model, findBucket(*model, tabB.getHeader())),
             QStringList({"BetaItem Sword"}));
}

// The selection intent (D3). With an item selected, one delta removes it;
// several deltas later another inserts it in a different tab — the selection
// re-adopts by stable id through the global index. If the refresh ends without
// the id reappearing, the final boundary clears the selection; a user selection
// made in between wins outright.
void MainWindowTest::selectionIntentSurvivesCrossTabMoveAcrossDeltas()
{
    // Clause 1: removal → unrelated delta → insertion re-adopts.
    {
        MainWindowFixture fixture;
        auto *tree = fixture.window->findChild<QTreeView *>("treeView");
        auto *locationLabel = fixture.window->findChild<QLabel *>("locationLabel");
        QVERIFY(tree);
        QVERIFY(locationLabel);

        const ItemLocation tabA = makeTestStashLocation("stash-aaaa", "Alpha", 0);
        const ItemLocation tabB = makeTestStashLocation("stash-bbbb", "Beta", 1);
        const ItemLocation tabC = makeTestStashLocation("stash-cccc", "Gamma", 2);
        Items items;
        items.push_back(makeMainWindowItem("item-x", "Mover", "Sword", tabA));
        items.push_back(makeMainWindowItem("item-b", "BetaItem", "Shield", tabB));
        items.push_back(makeMainWindowItem("item-c", "GammaItem", "Axe", tabC));
        fixture.itemsManager->onItemsRefreshed(items, {tabA, tabB, tabC}, false);

        auto *model = tree->model();
        const QModelIndex bucketA = findBucket(*model, tabA.getHeader());
        QVERIFY(bucketA.isValid());
        tree->expand(bucketA);
        const QModelIndex mover = model->index(0, 0, bucketA);
        QVERIFY(mover.isValid());
        QCOMPARE(mover.data().toString(), "Mover Sword");
        tree->selectionModel()->setCurrentIndex(mover,
                                                QItemSelectionModel::ClearAndSelect
                                                    | QItemSelectionModel::Rows);

        QSignalSpy resets(model, &QAbstractItemModel::modelReset);

        // The removal delta: the visual selection lapses, the intent lives.
        fixture.itemsManager->onTabRefreshed(tabA, {});
        QCOMPARE(resets.count(), 0);
        QCOMPARE(tree->selectionModel()->selectedRows().size(), 0);

        // Several deltas later — an unrelated one in between.
        fixture.itemsManager
            ->onTabRefreshed(tabC, {makeMainWindowItem("item-c", "GammaItem", "Axe", tabC)});
        QCOMPARE(tree->selectionModel()->selectedRows().size(), 0);

        // The insertion in another tab: re-adoption by stable id.
        fixture.itemsManager
            ->onTabRefreshed(tabB,
                             {makeMainWindowItem("item-x", "Mover", "Sword", tabB),
                              makeMainWindowItem("item-b", "BetaItem", "Shield", tabB)});
        QCOMPARE(resets.count(), 0);
        const QModelIndexList selectedRows = tree->selectionModel()->selectedRows();
        QCOMPARE(selectedRows.size(), 1);
        QCOMPARE(selectedRows.front().data().toString(), "Mover Sword");
        const QModelIndex bucketB = findBucket(*model, tabB.getHeader());
        QVERIFY(bucketB.isValid());
        QCOMPARE(selectedRows.front().parent(), bucketB);
        // The details panel adopted the replacement object.
        QTRY_COMPARE_WITH_TIMEOUT(locationLabel->text(), tabB.getHeader(), 2000);
    }

    // Clause 2: the refresh ends without the id reappearing — the final
    // boundary clears the selection, and a later refresh reinserting the
    // id does not resurrect it.
    {
        MainWindowFixture fixture;
        auto *tree = fixture.window->findChild<QTreeView *>("treeView");
        QVERIFY(tree);

        const ItemLocation tabA = makeTestStashLocation("stash-aaaa", "Alpha", 0);
        Items items;
        items.push_back(makeMainWindowItem("item-x", "Mover", "Sword", tabA));
        items.push_back(makeMainWindowItem("item-y", "Stayer", "Sword", tabA));
        fixture.itemsManager->onItemsRefreshed(items, {tabA}, false);

        auto *model = tree->model();
        const QModelIndex bucketA = findBucket(*model, tabA.getHeader());
        tree->expand(bucketA);
        const QModelIndex mover = findItemRow(*model, bucketA, "Mover Sword");
        QVERIFY(mover.isValid());
        tree->selectionModel()->setCurrentIndex(mover,
                                                QItemSelectionModel::ClearAndSelect
                                                    | QItemSelectionModel::Rows);

        const auto stayer = makeMainWindowItem("item-y", "Stayer", "Sword", tabA);
        fixture.itemsManager->onTabRefreshed(tabA, {stayer});
        QCOMPARE(tree->selectionModel()->selectedRows().size(), 0);

        // The refresh completes; the id never reappeared. The probes must show
        // that the row reconciliation — not a reset — performed the intent
        // clearing.
        QSignalSpy final_resets(model, &QAbstractItemModel::modelReset);
        auto &probes = ModelProbes::instance();
        probes.reset();
        probes.enabled = true;
        Items final_items;
        final_items.push_back(stayer);
        fixture.itemsManager->onItemsRefreshed(final_items, {tabA}, false);
        fixture.window->onRefreshFinished(RefreshOutcome{CompletedRefresh{}});
        QCOMPARE(final_resets.count(), 0);
        QCOMPARE(probes.final_reconciliations, 1);
        QCOMPARE(probes.refilters, 0);
        probes.enabled = false;
        QCOMPARE(tree->selectionModel()->selectedRows().size(), 0);

        // A later refresh reinserting the id must not reselect it.
        fixture.itemsManager->onTabRefreshed(tabA,
                                             {makeMainWindowItem("item-x", "Mover", "Sword", tabA),
                                              stayer});
        QCOMPARE(tree->selectionModel()->selectedRows().size(), 0);
    }

    // Clause 3: a user selection made mid-window wins outright.
    {
        MainWindowFixture fixture;
        auto *tree = fixture.window->findChild<QTreeView *>("treeView");
        QVERIFY(tree);

        const ItemLocation tabA = makeTestStashLocation("stash-aaaa", "Alpha", 0);
        const ItemLocation tabB = makeTestStashLocation("stash-bbbb", "Beta", 1);
        Items items;
        items.push_back(makeMainWindowItem("item-x", "Mover", "Sword", tabA));
        items.push_back(makeMainWindowItem("item-b", "BetaItem", "Shield", tabB));
        fixture.itemsManager->onItemsRefreshed(items, {tabA, tabB}, false);

        auto *model = tree->model();
        const QModelIndex bucketA = findBucket(*model, tabA.getHeader());
        const QModelIndex bucketB = findBucket(*model, tabB.getHeader());
        tree->expand(bucketA);
        tree->expand(bucketB);
        tree->selectionModel()->setCurrentIndex(findItemRow(*model, bucketA, "Mover Sword"),
                                                QItemSelectionModel::ClearAndSelect
                                                    | QItemSelectionModel::Rows);

        // Removal lapses the selection; the user then picks another item.
        fixture.itemsManager->onTabRefreshed(tabA, {});
        tree->selectionModel()->setCurrentIndex(findItemRow(*model,
                                                            findBucket(*model, tabB.getHeader()),
                                                            "BetaItem Shield"),
                                                QItemSelectionModel::ClearAndSelect
                                                    | QItemSelectionModel::Rows);

        // The old id reappears: the user's selection stands.
        fixture.itemsManager->onTabRefreshed(tabA,
                                             {makeMainWindowItem("item-x", "Mover", "Sword", tabA)});
        const QModelIndexList selectedRows = tree->selectionModel()->selectedRows();
        QCOMPARE(selectedRows.size(), 1);
        QCOMPARE(selectedRows.front().data().toString(), "BetaItem Shield");
    }
}

// D3: deltas remove the selected item, then the refresh fails terminally — no
// final snapshot. The intent is cleared at the terminal event, and a later
// refresh reinserting the same id does not reselect it.
void MainWindowTest::selectionIntentClearsOnTerminalFailure()
{
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    QVERIFY(tree);

    const ItemLocation tabA = makeTestStashLocation("stash-aaaa", "Alpha", 0);
    Items items;
    items.push_back(makeMainWindowItem("item-x", "Mover", "Sword", tabA));
    items.push_back(makeMainWindowItem("item-y", "Stayer", "Sword", tabA));
    fixture.itemsManager->onItemsRefreshed(items, {tabA}, false);

    auto *model = tree->model();
    const QModelIndex bucketA = findBucket(*model, tabA.getHeader());
    QVERIFY(bucketA.isValid());
    tree->expand(bucketA);
    const QModelIndex mover = findItemRow(*model, bucketA, "Mover Sword");
    QVERIFY(mover.isValid());
    tree->selectionModel()->setCurrentIndex(mover,
                                            QItemSelectionModel::ClearAndSelect
                                                | QItemSelectionModel::Rows);

    // The removal delta lapses the selection; the intent is alive.
    fixture.itemsManager->onTabRefreshed(tabA,
                                         {makeMainWindowItem("item-y", "Stayer", "Sword", tabA)});
    QCOMPARE(tree->selectionModel()->selectedRows().size(), 0);

    // Terminal failure: no final snapshot, and the intent window closes
    // with an absence check against the visible result.
    fixture.window->onRefreshFinished(RefreshOutcome{FailedRefresh{RateLimit::FetchError{}}});

    // A later refresh reinserts the id: no reselection.
    fixture.itemsManager->onTabRefreshed(tabA,
                                         {makeMainWindowItem("item-x", "Mover", "Sword", tabA),
                                          makeMainWindowItem("item-y", "Stayer", "Sword", tabA)});
    QCOMPARE(tree->selectionModel()->selectedRows().size(), 0);
}

// D3: after the active search applies (or correctly adjudicates) a series of
// deltas — in EITHER view mode — it stays clean, and switching away and back
// triggers no refilter.
void MainWindowTest::appliedDeltasLeaveActiveSearchClean()
{
    MainWindowFixture fixture;
    auto *tabs = findSearchTabs(*fixture.window);
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    QVERIFY(tabs && tree);

    const ItemLocation tabA = makeTestStashLocation("stash-aaaa", "Alpha", 0);
    const ItemLocation tabB = makeTestStashLocation("stash-bbbb", "Beta", 1);
    Items items;
    items.push_back(makeMainWindowItem("item-a", "AlphaItem", "Sword", tabA));
    items.push_back(makeMainWindowItem("item-b", "BetaItem", "Sword", tabB));
    fixture.itemsManager->onItemsRefreshed(items, {tabA, tabB}, false);
    // A second search to switch through.
    tabs->setCurrentIndex(1);
    tabs->setCurrentIndex(0);

    // The reset spy is scoped to THIS search's model: the background
    // search refilters on its own activation by design (rule 1), and that
    // must not count against the active search's cleanliness.
    QAbstractItemModel *first_model = tree->model();
    QSignalSpy first_resets(first_model, &QAbstractItemModel::modelReset);

    // A series the active By-Tab search processes: a content replacement,
    // an empty (removal) delta, and a metadata-only delta.
    fixture.itemsManager
        ->onTabRefreshed(tabA, {makeMainWindowItem("item-a2", "AlphaItem Two", "Sword", tabA)});
    fixture.itemsManager->onTabRefreshed(tabB, {});
    fixture.itemsManager->onTabRefreshed(makeTestStashLocation("stash-bbbb", "Beta Renamed", 1), {});
    QCOMPARE(first_resets.count(), 0);

    // Switching away and back triggers no refilter: the deltas left the
    // search clean (M2 rule 1 renegotiated for the active search).
    tabs->setCurrentIndex(1);
    tabs->setCurrentIndex(0);
    QCOMPARE(first_resets.count(), 0);
    QCOMPARE(visibleItemNames(*tree), QStringList({"AlphaItem Two Sword"}));

    // By-Item: the flat merge applies the delta immediately — no reset, content
    // fresh at once — and the search stays just as clean, so the switch-away
    // round trip still triggers no refilter.
    switchToByItemView(fixture);
    const int resets_after_switch = first_resets.count();
    fixture.itemsManager
        ->onTabRefreshed(tabA, {makeMainWindowItem("item-a3", "AlphaItem Three", "Sword", tabA)});
    QCOMPARE(first_resets.count(), resets_after_switch);
    QVERIFY(visibleItemNames(*tree).contains("AlphaItem Three Sword"));
    tabs->setCurrentIndex(1);
    tabs->setCurrentIndex(0);
    QCOMPARE(first_resets.count(), resets_after_switch);
    QVERIFY(visibleItemNames(*tree).contains("AlphaItem Three Sword"));

    // The final reconciliation clears the dirty flag and performs no reset
    // itself, so the post-snapshot switch-away round trip still refilters
    // nothing.
    Items final_items;
    final_items.push_back(makeMainWindowItem("item-a3", "AlphaItem Three", "Sword", tabA));
    fixture.itemsManager->onItemsRefreshed(final_items,
                                           {tabA,
                                            makeTestStashLocation("stash-bbbb", "Beta Renamed", 1)},
                                           false);
    QCOMPARE(first_resets.count(), resets_after_switch);
    tabs->setCurrentIndex(1);
    tabs->setCurrentIndex(0);
    QCOMPARE(first_resets.count(), resets_after_switch);
    QVERIFY(visibleItemNames(*tree).contains("AlphaItem Three Sword"));
}

// A filtered search hides empty buckets, so a bucket a delta empties leaves the
// view — the delta path converges to the freshly-refiltered state — and
// reappears when a delta brings matching items back. The unfiltered search
// keeps its empty row (emptyDeltaEmptiesBucketWithoutRemovingIt).
void MainWindowTest::filteredSearchDropsEmptiedBucket()
{
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    auto *name = findNameFilter(*fixture.window);
    auto *nameLabel = fixture.window->findChild<QLabel *>("nameLabel");
    QVERIFY(tree && name && nameLabel);

    const ItemLocation tabA = makeTestStashLocation("stash-aaaa", "Alpha", 0);
    const ItemLocation tabB = makeTestStashLocation("stash-bbbb", "Beta", 1);
    const ItemLocation tabC = makeTestStashLocation("stash-cccc", "Gamma", 2);
    Items items;
    items.push_back(makeMainWindowItem("item-a", "AlphaItem", "Sword", tabA));
    items.push_back(makeMainWindowItem("item-b", "BetaItem", "Sword", tabB));
    items.push_back(makeMainWindowItem("item-c", "NomatchThing", "Sword", tabC));
    fixture.itemsManager->onItemsRefreshed(items, {tabA, tabB, tabC}, false);

    // Filter "item": C's only item is rejected, so the search is filtered
    // and C's empty bucket is hidden — two buckets visible.
    name->setFocus();
    QTest::keyClicks(name, "item");
    fixture.window->onSearchFormChange();
    auto *model = tree->model();
    QCOMPARE(model->rowCount(), 2);

    // Select A's header so the drop also clears the details pane.
    const QModelIndex bucketA = findBucket(*model, tabA.getHeader());
    QVERIFY(bucketA.isValid());
    tree->selectionModel()->setCurrentIndex(bucketA,
                                            QItemSelectionModel::ClearAndSelect
                                                | QItemSelectionModel::Rows);
    QCOMPARE(nameLabel->text(), tabA.getHeader());

    QSignalSpy resets(model, &QAbstractItemModel::modelReset);
    QSignalSpy removals(model, &QAbstractItemModel::rowsRemoved);

    // The empty delta empties A: its rows leave, then its bucket row.
    fixture.itemsManager->onTabRefreshed(tabA, {});
    QCOMPARE(resets.count(), 0);
    QCOMPARE(removals.count(), 2); // the child-row run, then the bucket row
    QCOMPARE(model->rowCount(), 1);
    QVERIFY(!findBucket(*model, tabA.getHeader()).isValid());
    QCOMPARE(nameLabel->text(), "Select an item");

    // Matching arrivals bring the bucket back at its display position.
    fixture.itemsManager
        ->onTabRefreshed(tabA, {makeMainWindowItem("item-a2", "AlphaItem Two", "Sword", tabA)});
    QCOMPARE(resets.count(), 0);
    QCOMPARE(model->rowCount(), 2);
    QCOMPARE(model->index(0, 0).data().toString(), tabA.getHeader());

    // A replacement whose arrivals all fail the filter empties too.
    fixture.itemsManager
        ->onTabRefreshed(tabB, {makeMainWindowItem("item-b2", "NomatchAxe", "Sword", tabB)});
    QCOMPARE(resets.count(), 0);
    QCOMPARE(model->rowCount(), 1);
    QVERIFY(!findBucket(*model, tabB.getHeader()).isValid());

    // "Filtered" means ANY filter is active (D2 rule 5), not "something was
    // rejected", which one delta could change. An active filter that happens to
    // reject nothing still hides empty tabs, and a delta whose arrivals are
    // rejected converges the same way.
    {
        MainWindowFixture fixture2;
        auto *tree2 = fixture2.window->findChild<QTreeView *>("treeView");
        auto *name2 = findNameFilter(*fixture2.window);
        QVERIFY(tree2 && name2);

        const ItemLocation tabD = makeTestStashLocation("stash-dddd", "Delta", 0);
        const ItemLocation tabE = makeTestStashLocation("stash-eeee", "Echo", 1);
        Items all_match;
        all_match.push_back(makeMainWindowItem("item-d", "DeltaItem", "Sword", tabD));
        fixture2.itemsManager->onItemsRefreshed(all_match, {tabD, tabE}, false);

        // The filter matches every visible item: the search is filtered
        // regardless, so E's empty bucket is hidden.
        name2->setFocus();
        QTest::keyClicks(name2, "item");
        fixture2.window->onSearchFormChange();
        auto *model2 = tree2->model();
        QCOMPARE(model2->rowCount(), 1);

        // A delta whose arrivals are all rejected empties D, and the
        // emptied bucket leaves — the flag cannot be flipped by a delta.
        QSignalSpy resets2(model2, &QAbstractItemModel::modelReset);
        fixture2.itemsManager
            ->onTabRefreshed(tabD, {makeMainWindowItem("item-d2", "Nomatch", "Sword", tabD)});
        QCOMPARE(resets2.count(), 0);
        QCOMPARE(model2->rowCount(), 0);
    }
}

// D3: a metadata delta refreshes the selected presentation state — a selected
// bucket header re-renders its pane, and a RETAINED item (a sibling source's
// rows untouched by the delta) renders its tab's canonical header on the
// location line.
void MainWindowTest::metadataDeltaRefreshesSelectedPresentation()
{
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    auto *nameLabel = fixture.window->findChild<QLabel *>("nameLabel");
    auto *locationLabel = fixture.window->findChild<QLabel *>("locationLabel");
    QVERIFY(tree && nameLabel && locationLabel);

    const ItemLocation parent = makeTestStashLocation("stash-pppp", "Maps", 0);
    ItemLocation child = parent;
    child.setFetchId("child-0001");
    const ItemLocation tabB = makeTestStashLocation("stash-bbbb", "Beta", 1);
    Items items;
    items.push_back(makeMainWindowItem("item-p", "ParentItem", "Sword", parent));
    items.push_back(makeMainWindowItem("item-m", "ChildItem", "Shield", child));
    items.push_back(makeMainWindowItem("item-b", "BetaItem", "Sword", tabB));
    fixture.itemsManager->onItemsRefreshed(items, {parent, tabB}, false);

    auto *model = tree->model();

    // A selected bucket header follows a rename in place.
    const QModelIndex bucketB = findBucket(*model, tabB.getHeader());
    QVERIFY(bucketB.isValid());
    tree->selectionModel()->setCurrentIndex(bucketB,
                                            QItemSelectionModel::ClearAndSelect
                                                | QItemSelectionModel::Rows);
    QCOMPARE(nameLabel->text(), tabB.getHeader());
    const ItemLocation renamedB = makeTestStashLocation("stash-bbbb", "Beta Renamed", 1);
    fixture.itemsManager
        ->onTabRefreshed(renamedB, {makeMainWindowItem("item-b", "BetaItem", "Sword", renamedB)});
    QCOMPARE(nameLabel->text(), renamedB.getHeader());

    // A retained item renders the canonical header: the child delta
    // renames the parent's anchor without touching the parent-source
    // rows, and the selected ParentItem's location line follows.
    const QModelIndex parentBucket = findBucket(*model, parent.getHeader());
    QVERIFY(parentBucket.isValid());
    tree->expand(parentBucket);
    const QModelIndex parentItem = findItemRow(*model, parentBucket, "ParentItem Sword");
    QVERIFY(parentItem.isValid());
    tree->selectionModel()->setCurrentIndex(parentItem,
                                            QItemSelectionModel::ClearAndSelect
                                                | QItemSelectionModel::Rows);
    QTRY_COMPARE_WITH_TIMEOUT(locationLabel->text(), parent.getHeader(), 2000);

    ItemLocation renamedChild = makeTestStashLocation("stash-pppp", "Maps Renamed", 0);
    renamedChild.setFetchId("child-0001");
    fixture.itemsManager
        ->onTabRefreshed(renamedChild,
                         {makeMainWindowItem("item-m2", "ChildItem Two", "Shield", renamedChild)});
    const ItemLocation renamedParent = makeTestStashLocation("stash-pppp", "Maps Renamed", 0);
    QCOMPARE(locationLabel->text(), renamedParent.getHeader());
    // The selection never lapsed: the retained row was untouched.
    const QModelIndexList selectedRows = tree->selectionModel()->selectedRows();
    QCOMPARE(selectedRows.size(), 1);
    QCOMPARE(selectedRows.front().data().toString(), "ParentItem Sword");
}

// D4 rule 2: after any sequence of deltas — content replacements, a cross-tab
// move, a new-tab discovery, and a removal-only replacement — the flat bucket's
// order equals a from-scratch keyed sort of the same filtered collection, and
// no delta paid a reset.
void MainWindowTest::byItemMergeMatchesFullSort()
{
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    QVERIFY(tree);

    const ItemLocation tabA = makeTestStashLocation("stash-aaaa", "Alpha", 0);
    const ItemLocation tabB = makeTestStashLocation("stash-bbbb", "Beta", 1);
    Items items;
    items.push_back(makeMainWindowItem("item-a1", "Alpha One", "Sword", tabA));
    items.push_back(makeMainWindowItem("item-a2", "Mike One", "Sword", tabA));
    items.push_back(makeMainWindowItem("item-b1", "Bravo One", "Shield", tabB));
    items.push_back(makeMainWindowItem("item-b2", "Zulu One", "Shield", tabB));
    fixture.itemsManager->onItemsRefreshed(items, {tabA, tabB}, false);
    switchToByItemView(fixture);

    QSignalSpy resets(tree->model(), &QAbstractItemModel::modelReset);

    // A content replacement whose arrivals interleave with the retained
    // rows under the sort.
    fixture.itemsManager
        ->onTabRefreshed(tabA,
                         {makeMainWindowItem("item-a1", "Alpha One", "Sword", tabA),
                          makeMainWindowItem("item-a3", "November One", "Sword", tabA)});
    // A replacement that also moves an item cross-tab into this source
    // (item-a2 left tabA in the previous delta and arrives in tabB).
    fixture.itemsManager->onTabRefreshed(tabB,
                                         {makeMainWindowItem("item-b2", "Zulu One", "Shield", tabB),
                                          makeMainWindowItem("item-a2", "Mike One", "Shield", tabB)});
    // A tab discovered mid-refresh.
    const ItemLocation tabC = makeTestStashLocation("stash-cccc", "Gamma", 2);
    fixture.itemsManager->onTabRefreshed(tabC,
                                         {makeMainWindowItem("item-c1", "Quebec One", "Axe", tabC)});
    // A removal-only replacement.
    fixture.itemsManager->onTabRefreshed(tabA, {});

    QCOMPARE(resets.count(), 0);
    const QStringList merged = visibleItemNames(*tree);
    QCOMPARE(merged, QStringList({"Zulu One Shield", "Quebec One Axe", "Mike One Shield"}));

    // The from-scratch comparison: a full user refilter (D6) rebuilds and
    // keyed-sorts the same collection; the merged order must equal it.
    fixture.window->onSearchFormChange();
    QCOMPARE(visibleItemNames(*tree), merged);
}

// The items of one real stash reply, at the tab the reply names.
static Items readSceneStash(const QString &file, ItemLocation &location)
{
    const auto stash = json::readStash(readScene(file));
    if (!stash) {
        qFatal("readSceneStash: %s does not read as a stash", qPrintable(file));
    }
    location = ItemLocation(*stash);
    Items items;
    appendWireItems(*mainWindowTestGameData(), *stash, location, items);
    return items;
}

// D1 rule 4 in By-Item: a tab price set after a delta brought new items into
// that tab reorders every item the tab prices, the arrivals included. By-Item
// deltas leave the By-Tab buckets stale, so the affected items must not be read
// from them.
void MainWindowTest::byItemTabPriceReordersItemsArrivedByDelta()
{
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    QVERIFY(tree);

    ItemLocation tabA;
    ItemLocation tabB;
    const Items itemsA = readSceneStash("stash-one-helmet.json", tabA);
    const Items itemsB = readSceneStash("stash-in-folder.json", tabB);
    QVERIFY(!itemsA.empty());
    QVERIFY(itemsB.size() > 3);

    // The first snapshot sees two of B's items; the rest arrive later.
    Items items = itemsA;
    items.push_back(itemsB[0]);
    items.push_back(itemsB[1]);
    fixture.itemsManager->onItemsRefreshed(items, {tabA, tabB}, false);
    switchToByItemView(fixture);
    tree->header()->setSortIndicator(1, Qt::AscendingOrder);

    // A refresh of B in By-Item brings the rest of its items.
    fixture.itemsManager->onTabRefreshed(tabB, itemsB);
    const auto shown = static_cast<qsizetype>(itemsA.size() + itemsB.size());
    QCOMPARE(visibleItemNames(*tree).size(), shown);

    // The user prices tab B: every item in it now costs 7 chaos, and under
    // Price ascending they all follow A's unpriced items.
    fixture.buyoutFixture.manager->setTab(tabB, makeChaosBuyout(7));
    const QStringList reordered = visibleItemNames(*tree);
    QStringList unpriced;
    for (const auto &item : itemsA) {
        unpriced.append(item->prettyName());
    }
    QStringList leading = reordered.first(unpriced.size());
    leading.sort();
    unpriced.sort();
    QCOMPARE(leading, unpriced);

    // The from-scratch comparison: a full refilter keyed-sorts the same
    // collection; the reordered view must equal it.
    fixture.window->onSearchFormChange();
    QCOMPARE(reordered, visibleItemNames(*tree));
}

// D4 rule 2, the removal half: an empty replacement removes exactly the
// source's rows via contiguous row operations — no reset, no full re-sort, no
// key build — and the retained rows keep their sorted order.
void MainWindowTest::byItemRemovalOnlyDeltaErasesInPlace()
{
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    QVERIFY(tree);

    // Names interleave under the descending sort so the erased source's
    // rows form multiple contiguous runs.
    const ItemLocation tabA = makeTestStashLocation("stash-aaaa", "Alpha", 0);
    const ItemLocation tabB = makeTestStashLocation("stash-bbbb", "Beta", 1);
    Items items;
    items.push_back(makeMainWindowItem("item-a1", "Alpha One", "Sword", tabA));
    items.push_back(makeMainWindowItem("item-a2", "Golf One", "Sword", tabA));
    items.push_back(makeMainWindowItem("item-a3", "Zeta One", "Sword", tabA));
    items.push_back(makeMainWindowItem("item-b1", "Echo One", "Shield", tabB));
    items.push_back(makeMainWindowItem("item-b2", "Yankee One", "Shield", tabB));
    fixture.itemsManager->onItemsRefreshed(items, {tabA, tabB}, false);
    switchToByItemView(fixture);
    QCOMPARE(visibleItemNames(*tree),
             QStringList({"Zeta One Sword",
                          "Yankee One Shield",
                          "Golf One Sword",
                          "Echo One Shield",
                          "Alpha One Sword"}));

    auto &probes = ModelProbes::instance();
    probes.reset();
    probes.enabled = true;
    QSignalSpy resets(tree->model(), &QAbstractItemModel::modelReset);
    QSignalSpy removals(tree->model(), &QAbstractItemModel::rowsRemoved);

    fixture.itemsManager->onTabRefreshed(tabA, {});

    // Three scattered rows leave as three contiguous runs; nothing else
    // runs — the in-place erase preserved order.
    QCOMPARE(resets.count(), 0);
    QCOMPARE(removals.count(), 3);
    QCOMPARE(probes.bucket_sorts, 0);
    probes.enabled = false;
    QCOMPARE(visibleItemNames(*tree), QStringList({"Yankee One Shield", "Echo One Shield"}));
}

// D3/D4: a selected item retains selection through a merge that moves its row;
// mid-refresh absence retains the intent and a cross-tab reinsertion re-adopts
// it; an id absent at the final reconciliation clears it, so a later refresh
// cannot reselect.
void MainWindowTest::byItemSelectionSurvivesMerge()
{
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    QVERIFY(tree);

    const ItemLocation tabA = makeTestStashLocation("stash-aaaa", "Alpha", 0);
    const ItemLocation tabB = makeTestStashLocation("stash-bbbb", "Beta", 1);
    Items items;
    items.push_back(makeMainWindowItem("item-x", "Mover", "Sword", tabA));
    items.push_back(makeMainWindowItem("item-y", "Stayer", "Sword", tabA));
    items.push_back(makeMainWindowItem("item-b", "BetaItem", "Shield", tabB));
    fixture.itemsManager->onItemsRefreshed(items, {tabA, tabB}, false);
    switchToByItemView(fixture);

    auto *model = tree->model();
    const QModelIndex mover = findItemRow(*model, model->index(0, 0), "Mover Sword");
    QVERIFY(mover.isValid());
    tree->selectionModel()->setCurrentIndex(mover,
                                            QItemSelectionModel::ClearAndSelect
                                                | QItemSelectionModel::Rows);

    QSignalSpy resets(model, &QAbstractItemModel::modelReset);

    // A merge that inserts a row above the selection moves its row; the
    // selection follows.
    fixture.itemsManager->onTabRefreshed(tabB,
                                         {makeMainWindowItem("item-b", "BetaItem", "Shield", tabB),
                                          makeMainWindowItem("item-z", "Zebra", "Shield", tabB)});
    QCOMPARE(resets.count(), 0);
    QModelIndexList selectedRows = tree->selectionModel()->selectedRows();
    QCOMPARE(selectedRows.size(), 1);
    QCOMPARE(selectedRows.front().data().toString(), "Mover Sword");

    // The removal lapses the visual selection; the intent stays alive
    // mid-refresh, and a cross-tab reinsertion re-adopts by stable id.
    fixture.itemsManager->onTabRefreshed(tabA,
                                         {makeMainWindowItem("item-y", "Stayer", "Sword", tabA)});
    QCOMPARE(tree->selectionModel()->selectedRows().size(), 0);
    fixture.itemsManager->onTabRefreshed(tabB,
                                         {makeMainWindowItem("item-b", "BetaItem", "Shield", tabB),
                                          makeMainWindowItem("item-z", "Zebra", "Shield", tabB),
                                          makeMainWindowItem("item-x", "Mover", "Shield", tabB)});
    selectedRows = tree->selectionModel()->selectedRows();
    QCOMPARE(selectedRows.size(), 1);
    QCOMPARE(selectedRows.front().data().toString(), "Mover Shield");

    // Absent at the final reconciliation: the intent clears, and a later
    // refresh reinserting the id does not reselect. The probes show that the
    // reconciliation ran and that nothing was reset.
    fixture.itemsManager->onTabRefreshed(tabB,
                                         {makeMainWindowItem("item-b", "BetaItem", "Shield", tabB),
                                          makeMainWindowItem("item-z", "Zebra", "Shield", tabB)});
    QCOMPARE(tree->selectionModel()->selectedRows().size(), 0);
    auto &probes = ModelProbes::instance();
    probes.reset();
    probes.enabled = true;
    Items final_items;
    final_items.push_back(makeMainWindowItem("item-y", "Stayer", "Sword", tabA));
    final_items.push_back(makeMainWindowItem("item-b", "BetaItem", "Shield", tabB));
    final_items.push_back(makeMainWindowItem("item-z", "Zebra", "Shield", tabB));
    fixture.itemsManager->onItemsRefreshed(final_items, {tabA, tabB}, false);
    QCOMPARE(resets.count(), 0);
    QCOMPARE(probes.final_reconciliations, 1);
    QCOMPARE(probes.refilters, 0);
    probes.enabled = false;
    fixture.itemsManager->onTabRefreshed(tabB,
                                         {makeMainWindowItem("item-b", "BetaItem", "Shield", tabB),
                                          makeMainWindowItem("item-z", "Zebra", "Shield", tabB),
                                          makeMainWindowItem("item-x", "Mover", "Shield", tabB)});
    QCOMPARE(tree->selectionModel()->selectedRows().size(), 0);
}

// D4: reactivation decides dirtiness first. A clean By-Item search is shown as
// it was left, with no refilter and no sort, and the first delta merges into
// it; a dirty one refilters exactly once and sorts exactly once.
void MainWindowTest::byItemActivationDecidesDirtinessFirst()
{
    MainWindowFixture fixture;
    auto *tabs = findSearchTabs(*fixture.window);
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    QVERIFY(tabs && tree);

    const ItemLocation tabA = makeTestStashLocation("stash-aaaa", "Alpha", 0);
    Items items;
    items.push_back(makeMainWindowItem("item-a1", "Alpha One", "Sword", tabA));
    items.push_back(makeMainWindowItem("item-a2", "Bravo One", "Sword", tabA));
    fixture.itemsManager->onItemsRefreshed(items, {tabA}, false);
    switchToByItemView(fixture);
    // A second search to switch through.
    tabs->setCurrentIndex(1);

    auto &probes = ModelProbes::instance();

    // Clean reactivation: no refilter, no sort.
    probes.reset();
    probes.enabled = true;
    tabs->setCurrentIndex(0);
    QCOMPARE(probes.refilters, 0);
    QCOMPARE(probes.bucket_sorts, 0);

    // The first delta merges into the kept order, and lands immediately.
    probes.reset();
    fixture.itemsManager
        ->onTabRefreshed(tabA,
                         {makeMainWindowItem("item-a1", "Alpha One", "Sword", tabA),
                          makeMainWindowItem("item-a3", "Charlie One", "Sword", tabA)});
    QCOMPARE(probes.refilters, 0);
    QCOMPARE(visibleItemNames(*tree), QStringList({"Charlie One Sword", "Alpha One Sword"}));

    // Dirty reactivation: the background delta marked this search dirty;
    // activation refilters exactly once and sorts exactly once.
    tabs->setCurrentIndex(1);
    fixture.itemsManager->onTabRefreshed(tabA,
                                         {makeMainWindowItem("item-a1", "Alpha One", "Sword", tabA),
                                          makeMainWindowItem("item-a4", "Delta One", "Sword", tabA)});
    probes.reset();
    tabs->setCurrentIndex(0);
    QCOMPARE(probes.refilters, 1);
    QCOMPARE(probes.bucket_sorts, 1);
    probes.enabled = false;
    QCOMPARE(visibleItemNames(*tree), QStringList({"Delta One Sword", "Alpha One Sword"}));
}

// Deltas applied while By-Item is active render in By-Tab after a mode switch,
// content from the rebuilt tab buckets and metadata from the canonical
// inventory, with exactly the switch's own single reset — no refilter, even
// after a terminal failure.
void MainWindowTest::modeSwitchRendersAppliedDeltas()
{
    // Clause 1: content applied by the flat merge survives the switch.
    {
        MainWindowFixture fixture;
        auto *tree = fixture.window->findChild<QTreeView *>("treeView");
        auto *viewCombo = fixture.window->findChild<QComboBox *>("viewComboBox");
        QVERIFY(tree && viewCombo);

        const ItemLocation tabA = makeTestStashLocation("stash-aaaa", "Alpha", 0);
        Items items;
        items.push_back(makeMainWindowItem("item-a", "AlphaItem", "Sword", tabA));
        fixture.itemsManager->onItemsRefreshed(items, {tabA}, false);
        switchToByItemView(fixture);

        // The delta applies immediately (no fallback, no staleness).
        fixture.itemsManager
            ->onTabRefreshed(tabA, {makeMainWindowItem("item-a2", "AlphaItem Two", "Sword", tabA)});
        QVERIFY(visibleItemNames(*tree).contains("AlphaItem Two Sword"));
        QVERIFY(!visibleItemNames(*tree).contains("AlphaItem Sword"));

        // The switch to By-Tab rebuilds the tab buckets from the
        // maintained flat collection: one reset (the switch's own), no
        // refilter, applied content rendered.
        auto *model = tree->model();
        QSignalSpy resets(model, &QAbstractItemModel::modelReset);
        viewCombo->setCurrentIndex(0);
        emit viewCombo->activated(0);
        QCOMPARE(resets.count(), 1);
        QVERIFY(visibleItemNames(*tree).contains("AlphaItem Two Sword"));
        QVERIFY(!visibleItemNames(*tree).contains("AlphaItem Sword"));
    }

    // Clause 2: a metadata-only delta lands through the canonical
    // inventory at the rebuild, terminal failure notwithstanding.
    {
        MainWindowFixture fixture;
        auto *tree = fixture.window->findChild<QTreeView *>("treeView");
        auto *viewCombo = fixture.window->findChild<QComboBox *>("viewComboBox");
        QVERIFY(tree && viewCombo);

        const ItemLocation tabA = makeTestStashLocation("stash-aaaa", "Alpha", 0);
        const ItemLocation tabB = makeTestStashLocation("stash-bbbb", "Beta", 1);
        Items items;
        items.push_back(makeMainWindowItem("item-a", "AlphaItem", "Sword", tabA));
        fixture.itemsManager->onItemsRefreshed(items, {tabA, tabB}, false);
        switchToByItemView(fixture);

        const ItemLocation renamedB = makeTestStashLocation("stash-bbbb", "Beta Renamed", 1);
        fixture.itemsManager->onTabRefreshed(renamedB, {});
        fixture.window->onRefreshFinished(RefreshOutcome{FailedRefresh{RateLimit::FetchError{}}});

        auto *model = tree->model();
        QSignalSpy resets(model, &QAbstractItemModel::modelReset);
        viewCombo->setCurrentIndex(0);
        emit viewCombo->activated(0);
        QCOMPARE(resets.count(), 1);
        QVERIFY(findBucket(*tree->model(), renamedB.getHeader()).isValid());
        QVERIFY(!findBucket(*tree->model(), tabB.getHeader()).isValid());
    }
}

// Affected rows repaint as MAXIMAL contiguous runs — never one first-to-last
// spanning rectangle, which in the flat bucket can be the whole collection and
// costs O(collection) view-side work per priced delta. In By-Item a tab-level
// change resolves to the tab's rows by each item's location, never the whole
// flat bucket; only `everything` repaints a full bucket.
void MainWindowTest::buyoutRepaintScopesToAffectedRuns()
{
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    QVERIFY(tree);

    // Names interleave under the descending sort so tab A's rows scatter
    // through tab B's: Zeta(A) Yankee(B) Golf(A) Echo(B) Alpha(A).
    const ItemLocation tabA = makeTestStashLocation("stash-aaaa", "Alpha", 0);
    const ItemLocation tabB = makeTestStashLocation("stash-bbbb", "Beta", 1);
    const auto a1 = makeMainWindowItem("item-a1", "Alpha One", "Sword", tabA);
    const auto a2 = makeMainWindowItem("item-a2", "Golf One", "Sword", tabA);
    const auto a3 = makeMainWindowItem("item-a3", "Zeta One", "Sword", tabA);
    Items items{a1,
                a2,
                a3,
                makeMainWindowItem("item-b1", "Echo One", "Shield", tabB),
                makeMainWindowItem("item-b2", "Yankee One", "Shield", tabB)};
    fixture.itemsManager->onItemsRefreshed(items, {tabA, tabB}, false);
    switchToByItemView(fixture);

    auto *model = tree->model();
    const QModelIndex flat = model->index(0, 0);
    QCOMPARE(bucketItemNames(*model, flat),
             QStringList({"Zeta One Sword",
                          "Yankee One Shield",
                          "Golf One Sword",
                          "Echo One Shield",
                          "Alpha One Sword"}));
    QSignalSpy repaints(model, &QAbstractItemModel::dataChanged);

    const auto affectedRows = [&repaints, &flat]() {
        std::set<int> rows;
        for (int n = 0; n < repaints.count(); ++n) {
            const QModelIndex topLeft = repaints.at(n).at(0).toModelIndex();
            const QModelIndex bottomRight = repaints.at(n).at(1).toModelIndex();
            if (topLeft.parent() != flat) {
                continue;
            }
            for (int row = topLeft.row(); row <= bottomRight.row(); ++row) {
                rows.insert(row);
            }
        }
        return rows;
    };

    // Scattered item-level changes: one batch pricing tab A's three
    // scattered rows emits three single-row rectangles, not one span
    // covering the interleaved B rows.
    {
        const BuyoutBatch batch(*fixture.buyoutFixture.manager);
        fixture.buyoutFixture.manager->set(*a1, makeChaosBuyout(3));
        fixture.buyoutFixture.manager->set(*a2, makeChaosBuyout(4));
        fixture.buyoutFixture.manager->set(*a3, makeChaosBuyout(5));
    }
    QCOMPARE(repaints.count(), 3);
    for (int n = 0; n < repaints.count(); ++n) {
        QCOMPARE(repaints.at(n).at(0).toModelIndex().row(),
                 repaints.at(n).at(1).toModelIndex().row());
    }
    QCOMPARE(affectedRows(), (std::set<int>{0, 2, 4}));

    // A tab-level change resolves to the tab's rows by item location:
    // exactly tab B's two scattered rows, no whole-bucket rectangle and
    // no header emission (the flat header renders no tab buyout).
    repaints.clear();
    fixture.buyoutFixture.manager->setTab(tabB, makeChaosBuyout(7));
    QCOMPARE(repaints.count(), 2);
    for (int n = 0; n < repaints.count(); ++n) {
        QVERIFY(repaints.at(n).at(0).toModelIndex().parent() == flat);
        QVERIFY(repaints.at(n).at(0).toModelIndex().column() >= 1);
    }
    QCOMPARE(affectedRows(), (std::set<int>{1, 3}));

    // `everything` is the one shape that repaints the full bucket, as a
    // single rectangle.
    repaints.clear();
    fixture.buyoutFixture.manager->reloadBuyouts();
    QCOMPARE(repaints.count(), 1);
    QCOMPARE(repaints.at(0).at(0).toModelIndex().row(), 0);
    QCOMPARE(repaints.at(0).at(1).toModelIndex().row(), 4);
}

// Shrink, equal, grow, empty, and removal-only replacements — every one with
// removal and insertion runs interleaved through retained rows — run under
// QAbstractItemModelTester, with a live selection and a persistent index
// surviving throughout, no reset, and the end state equal to a from-scratch
// refilter.
void MainWindowTest::byItemReplaceSatisfiesModelTester()
{
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    QVERIFY(tree);

    const ItemLocation tabA = makeTestStashLocation("stash-aaaa", "Alpha", 0);
    const ItemLocation tabB = makeTestStashLocation("stash-bbbb", "Beta", 1);
    ItemLocation child_fetch = tabB;
    child_fetch.setFetchId("child-0001");
    Items items;
    items.push_back(makeMainWindowItem("item-a1", "Alpha One", "Sword", tabA));
    items.push_back(makeMainWindowItem("item-a2", "Golf One", "Sword", tabA));
    items.push_back(makeMainWindowItem("item-a3", "Zeta One", "Sword", tabA));
    items.push_back(makeMainWindowItem("item-b1", "Echo One", "Shield", tabB));
    items.push_back(makeMainWindowItem("item-b2", "Yankee One", "Shield", tabB));
    items.push_back(makeMainWindowItem("item-g", "Ghost One", "Shield", child_fetch));
    fixture.itemsManager->onItemsRefreshed(items, {tabA, tabB}, false);
    switchToByItemView(fixture);

    auto *model = tree->model();
    QAbstractItemModelTester tester(model, QAbstractItemModelTester::FailureReportingMode::QtTest);
    QSignalSpy resets(model, &QAbstractItemModel::modelReset);

    // A surviving tab-B row keeps the selection; a persistent index on
    // another tab-B row must track every shuffle.
    const QModelIndex flat = model->index(0, 0);
    const QModelIndex echo = findItemRow(*model, flat, "Echo One Shield");
    QVERIFY(echo.isValid());
    tree->selectionModel()->setCurrentIndex(echo,
                                            QItemSelectionModel::ClearAndSelect
                                                | QItemSelectionModel::Rows);
    QPersistentModelIndex yankee(findItemRow(*model, flat, "Yankee One Shield"));
    QVERIFY(yankee.isValid());

    const auto stillCoherent = [&]() -> bool {
        if (resets.count() != 0) {
            return false;
        }
        const QModelIndexList selected = tree->selectionModel()->selectedRows();
        if ((selected.size() != 1) || (selected.front().data().toString() != "Echo One Shield")) {
            return false;
        }
        return yankee.isValid() && (yankee.data().toString() == "Yankee One Shield");
    };

    // Grow: 3 -> 5, arrivals interleaving above, between, and below the
    // retained tab-B rows.
    fixture.itemsManager->onTabRefreshed(tabA,
                                         {makeMainWindowItem("item-a1", "Alpha One", "Sword", tabA),
                                          makeMainWindowItem("item-a4", "Bravo One", "Sword", tabA),
                                          makeMainWindowItem("item-a5", "Hotel One", "Sword", tabA),
                                          makeMainWindowItem("item-a6", "Xray One", "Sword", tabA),
                                          makeMainWindowItem("item-a3", "Zeta One", "Sword", tabA)});
    QVERIFY2(stillCoherent(), "grow");

    // Equal cardinality, fully different rows.
    fixture.itemsManager
        ->onTabRefreshed(tabA,
                         {makeMainWindowItem("item-a7", "Charlie One", "Sword", tabA),
                          makeMainWindowItem("item-a8", "Foxtrot One", "Sword", tabA),
                          makeMainWindowItem("item-a9", "India One", "Sword", tabA),
                          makeMainWindowItem("item-a10", "Victor One", "Sword", tabA),
                          makeMainWindowItem("item-a11", "Whiskey One", "Sword", tabA)});
    QVERIFY2(stillCoherent(), "equal");

    // Shrink: 5 -> 2.
    fixture.itemsManager
        ->onTabRefreshed(tabA,
                         {makeMainWindowItem("item-a12", "Delta One", "Sword", tabA),
                          makeMainWindowItem("item-a13", "Uniform One", "Sword", tabA)});
    QVERIFY2(stillCoherent(), "shrink");

    // Removal-only via the aggregate reconciliation: the ghost's child
    // source leaves tab B's rows in place.
    fixture.itemsManager->onChildrenReconciled(tabB,
                                               {FetchSourceKey{ItemLocationType::STASH,
                                                               "stash-bbbb"}});
    QVERIFY(!findItemRow(*model, model->index(0, 0), "Ghost One Shield").isValid());
    QVERIFY2(stillCoherent(), "reconcile");

    // Empty replacement.
    fixture.itemsManager->onTabRefreshed(tabA, {});
    QVERIFY2(stillCoherent(), "empty");
    QCOMPARE(visibleItemNames(*tree), QStringList({"Yankee One Shield", "Echo One Shield"}));

    // The end state equals a from-scratch refilter of the same
    // collection.
    const QStringList applied = visibleItemNames(*tree);
    fixture.window->onSearchFormChange();
    QCOMPARE(visibleItemNames(*tree), applied);
}

void MainWindowTest::noModelResetDuringRefresh()
{
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    QVERIFY(tree);

    const ItemLocation tabA = makeTestStashLocation("stash-aaaa", "Alpha", 0);
    const ItemLocation tabB = makeTestStashLocation("stash-bbbb", "Beta", 1);
    const ItemLocation tabC = makeTestStashLocation("stash-cccc", "Gamma", 2);
    Items items;
    items.push_back(makeMainWindowItem("item-a", "AlphaItem", "Sword", tabA));
    items.push_back(makeMainWindowItem("item-b", "BetaItem", "Shield", tabB));
    items.push_back(makeMainWindowItem("item-c", "GammaItem", "Axe", tabC));
    // Initial population takes the one legitimate refresh-boundary reset.
    fixture.itemsManager->onItemsRefreshed(items, {tabA, tabB, tabC}, true);

    auto *model = tree->model();
    tree->expand(findBucket(*model, tabA.getHeader()));

    QSignalSpy resets(model, &QAbstractItemModel::modelReset);
    QSignalSpy moves(model, &QAbstractItemModel::rowsMoved);
    auto &probes = ModelProbes::instance();
    probes.reset();
    probes.enabled = true;

    // A complete refresh with the window open: content deltas, an empty
    // delta, a metadata delta, a child reconciliation, the final
    // snapshot (which also deletes a tab — snapshot-only work), and the
    // terminal event. The delta and snapshot share Item objects, the way
    // the worker publishes them.
    const auto alpha_fresh = makeMainWindowItem("item-a2", "AlphaItem Two", "Sword", tabA);
    const auto beta_fresh = makeMainWindowItem("item-b", "BetaItem", "Shield", tabB);
    fixture.itemsManager->onTabRefreshed(tabA, {alpha_fresh});
    fixture.itemsManager->onTabRefreshed(tabB, {beta_fresh});
    fixture.itemsManager->onTabRefreshed(tabC, {});
    const ItemLocation tabB_renamed = makeTestStashLocation("stash-bbbb", "Beta Renamed", 1);
    fixture.itemsManager->onTabRefreshed(tabB_renamed, {});
    fixture.itemsManager->onChildrenReconciled(tabA, {FetchSourceKey::forLocation(tabA)});
    Items final_items;
    final_items.push_back(alpha_fresh);
    final_items.push_back(beta_fresh);
    fixture.itemsManager->onItemsRefreshed(final_items, {tabA, tabB_renamed}, false);
    fixture.window->onRefreshFinished(RefreshOutcome{CompletedRefresh{}});

    // Zero resets on the current search's model — and none anywhere in the
    // window (probes.model_resets counts every beginResetModel); the final
    // snapshot performed only the row reconciliation, no refilter. Zero moves
    // too: the tabs kept their positions, so the reconciled order pass must
    // take its is_sorted fast path, never a repositioning move.
    QCOMPARE(resets.count(), 0);
    QCOMPARE(moves.count(), 0);
    QCOMPARE(probes.model_resets, 0);
    QCOMPARE(probes.refilters, 0);
    QCOMPARE(probes.final_reconciliations, 1);
    probes.enabled = false;

    // The refresh's whole effect landed through row operations.
    QCOMPARE(visibleItemNames(*tree), QStringList({"AlphaItem Two Sword", "BetaItem Shield"}));
    QVERIFY(findBucket(*model, tabB_renamed.getHeader()).isValid());
    QVERIFY(!findBucket(*model, tabC.getHeader()).isValid());
}

void MainWindowTest::finalReconciliationRemovesDeletedTabs()
{
    MainWindowFixture fixture;
    auto *tabs = findSearchTabs(*fixture.window);
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    QVERIFY(tabs && tree);

    const ItemLocation tabA = makeTestStashLocation("stash-aaaa", "Alpha", 0);
    const ItemLocation tabB = makeTestStashLocation("stash-bbbb", "Beta", 1);
    Items items;
    items.push_back(makeMainWindowItem("item-a", "AlphaItem", "Sword", tabA));
    items.push_back(makeMainWindowItem("item-b", "BetaItem", "Shield", tabB));
    fixture.itemsManager->onItemsRefreshed(items, {tabA, tabB}, true);

    auto *model = tree->model();
    const QModelIndex bucketB = findBucket(*model, tabB.getHeader());
    tree->expand(bucketB);
    // Select the doomed tab's item, so the boundary's index answer is
    // observable through the selection contract.
    tree->selectionModel()->setCurrentIndex(findItemRow(*model, bucketB, "BetaItem Shield"),
                                            QItemSelectionModel::ClearAndSelect
                                                | QItemSelectionModel::Rows);

    QSignalSpy resets(model, &QAbstractItemModel::modelReset);
    auto &probes = ModelProbes::instance();
    probes.reset();
    probes.enabled = true;

    // The refresh fetches tab A only; no delta ever removes tab B — its
    // deletion is snapshot-boundary work (M2 D6).
    const auto alpha_fresh = makeMainWindowItem("item-a", "AlphaItem", "Sword", tabA);
    fixture.itemsManager->onTabRefreshed(tabA, {alpha_fresh});
    fixture.itemsManager->onItemsRefreshed({alpha_fresh}, {tabA}, false);
    fixture.window->onRefreshFinished(RefreshOutcome{CompletedRefresh{}});

    // The reconciliation — not a reset — removed the bucket and its rows.
    QCOMPARE(resets.count(), 0);
    QCOMPARE(probes.final_reconciliations, 1);
    probes.enabled = false;
    QVERIFY(!findBucket(*model, tabB.getHeader()).isValid());
    QCOMPARE(model->rowCount(), 1);

    // Its items left the visible result: the maintained count renders,
    // and the closed selection intent cannot resurrect the id when a
    // later refresh reinserts it.
    QCOMPARE(tabs->tabText(0), "Search 1 [1]");
    QCOMPARE(tree->selectionModel()->selectedRows().size(), 0);
    fixture.itemsManager->onTabRefreshed(tabA,
                                         {alpha_fresh,
                                          makeMainWindowItem("item-b", "BetaItem", "Shield", tabA)});
    QCOMPARE(tree->selectionModel()->selectedRows().size(), 0);
}

void MainWindowTest::finalReconciliationInsertsNewlyListedEmptyTabs()
{
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    auto *name = findNameFilter(*fixture.window);
    QVERIFY(tree);
    QVERIFY(name);

    const ItemLocation tabA = makeTestStashLocation("stash-aaaa", "Alpha", 0);
    const ItemLocation tabC = makeTestStashLocation("stash-cccc", "Gamma", 2);
    Items items;
    items.push_back(makeMainWindowItem("item-a", "AlphaItem", "Sword", tabA));
    items.push_back(makeMainWindowItem("item-c", "GammaItem", "Sword", tabC));
    fixture.itemsManager->onItemsRefreshed(items, {tabA, tabC}, true);

    auto *model = tree->model();
    QCOMPARE(model->rowCount(), 2);

    QSignalSpy resets(model, &QAbstractItemModel::modelReset);
    auto &probes = ModelProbes::instance();
    probes.reset();
    probes.enabled = true;

    // A newly discovered, never-fetched tab exists only in the final
    // snapshot's published list: the unfiltered search shows it as an
    // empty bucket at its display position.
    const ItemLocation tabB = makeTestStashLocation("stash-bbbb", "Beta", 1);
    fixture.itemsManager->onItemsRefreshed(items, {tabA, tabB, tabC}, false);
    QCOMPARE(resets.count(), 0);
    QCOMPARE(probes.final_reconciliations, 1);
    probes.enabled = false;
    QCOMPARE(model->rowCount(), 3);
    QVERIFY(model->index(1, 0).data().toString().startsWith(tabB.getHeader()));
    QCOMPARE(model->rowCount(model->index(1, 0)), 0);

    // A filtered search continues to hide empty buckets — the known
    // empty tab and a newly listed one alike.
    name->setFocus();
    QTest::keyClicks(name, "sword");
    fixture.window->onSearchFormChange();
    QVERIFY(!findBucket(*model, tabB.getHeader()).isValid());

    QSignalSpy filtered_resets(model, &QAbstractItemModel::modelReset);
    const ItemLocation tabD = makeTestStashLocation("stash-dddd", "Delta", 3);
    fixture.itemsManager->onItemsRefreshed(items, {tabA, tabB, tabC, tabD}, false);
    QCOMPARE(filtered_resets.count(), 0);
    QVERIFY(!findBucket(*model, tabB.getHeader()).isValid());
    QVERIFY(!findBucket(*model, tabD.getHeader()).isValid());
    QCOMPARE(visibleItemNames(*tree), QStringList({"AlphaItem Sword", "GammaItem Sword"}));
}

void MainWindowTest::modelTesterPassesUnderDeltaStorm()
{
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    auto *viewCombo = fixture.window->findChild<QComboBox *>("viewComboBox");
    QVERIFY(tree);
    QVERIFY(viewCombo);

    // The world is tracked at the fetch-source grain, the way
    // ItemsManager publishes it (M2 D6): each tab's entry is what the
    // last delta for that source carried, so a snapshot mid cross-tab
    // move legitimately publishes a duplicated id — the divergence the
    // index machinery exists for.
    struct TabState
    {
        QString id;
        QString label;
        int position;
        Items items;
    };
    std::vector<TabState> world;
    int tab_counter = 0;
    int item_counter = 0;
    const auto locationFor = [](const TabState &tab) {
        return makeTestStashLocation(tab.id, tab.label, tab.position);
    };
    const auto makeStormItem = [&](const QString &id, const TabState &tab) {
        return makeMainWindowItem(id, QString("Item %1").arg(id), "Sword", locationFor(tab));
    };
    const auto newTab = [&] {
        TabState tab;
        tab.id = QString("storm-%1").arg(tab_counter);
        tab.label = QString("Storm %1").arg(tab_counter);
        tab.position = tab_counter;
        ++tab_counter;
        return tab;
    };
    const auto flatten = [&] {
        Items all;
        for (const auto &tab : world) {
            all.insert(all.end(), tab.items.begin(), tab.items.end());
        }
        return all;
    };
    const auto tabList = [&] {
        std::vector<ItemLocation> tabs;
        for (const auto &tab : world) {
            tabs.push_back(locationFor(tab));
        }
        return tabs;
    };

    for (int n = 0; n < 5; ++n) {
        world.push_back(newTab());
        for (int k = 0; k < 2; ++k) {
            world.back().items.push_back(
                makeStormItem(QString("it-%1").arg(item_counter++), world.back()));
        }
    }
    fixture.itemsManager->onItemsRefreshed(flatten(), tabList(), true);

    // The tester rides the current search's model through the whole
    // storm; FailureReportingMode::QtTest turns any protocol violation
    // into a test failure at the offending operation.
    QAbstractItemModelTester tester(tree->model(),
                                    QAbstractItemModelTester::FailureReportingMode::QtTest);

    std::mt19937 rng(20260731u);
    const auto pick = [&rng](int n) { return std::uniform_int_distribution<int>(0, n - 1)(rng); };

    auto &probes = ModelProbes::instance();
    probes.reset();
    probes.enabled = true;

    for (int step = 0; step < 240; ++step) {
        switch (pick(12)) {
        case 0:
        case 1:
        case 2: {
            // Content delta — occasionally migrating an id from another
            // tab's source (the cross-tab divergence).
            TabState &tab = world[static_cast<size_t>(pick(static_cast<int>(world.size())))];
            Items fresh;
            const int count = pick(4);
            for (int n = 0; n < count; ++n) {
                fresh.push_back(makeStormItem(QString("it-%1").arg(item_counter++), tab));
            }
            if ((count > 0) && (pick(4) == 0)) {
                const TabState &other
                    = world[static_cast<size_t>(pick(static_cast<int>(world.size())))];
                if ((&other != &tab) && !other.items.empty()) {
                    fresh.push_back(makeStormItem(other.items.front()->id(), tab));
                }
            }
            tab.items = fresh;
            fixture.itemsManager->onTabRefreshed(locationFor(tab), fresh);
            break;
        }
        case 3: {
            // Empty delta: the fetch source empties, nothing else.
            TabState &tab = world[static_cast<size_t>(pick(static_cast<int>(world.size())))];
            tab.items.clear();
            fixture.itemsManager->onTabRefreshed(locationFor(tab), {});
            break;
        }
        case 4: {
            // Metadata delta: a fresh anchor (rename or move) carried by a
            // re-fetch of the tab's current content (the metadata half applies
            // before the content half).
            TabState &tab = world[static_cast<size_t>(pick(static_cast<int>(world.size())))];
            if (pick(2) == 0) {
                tab.label += QStringLiteral("~");
            } else {
                tab.position = pick(10);
            }
            fixture.itemsManager->onTabRefreshed(locationFor(tab), tab.items);
            break;
        }
        case 5: {
            // Child reconciliation: expected-set erase under the parent's
            // stable key — the no-op form and the erase-everything form.
            TabState &tab = world[static_cast<size_t>(pick(static_cast<int>(world.size())))];
            if (pick(2) == 0) {
                fixture.itemsManager->onChildrenReconciled(locationFor(tab),
                                                           {FetchSourceKey::forLocation(
                                                               locationFor(tab))});
            } else {
                tab.items.clear();
                fixture.itemsManager->onChildrenReconciled(locationFor(tab), {});
            }
            break;
        }
        case 6: {
            // New-tab discovery mid-refresh (M2 D6): an empty delta whose
            // anchor no search has seen.
            if (world.size() < 9) {
                world.push_back(newTab());
                fixture.itemsManager->onTabRefreshed(locationFor(world.back()), {});
            }
            break;
        }
        case 7:
        case 8: {
            // Final reconciliation — sometimes with a tab deletion, a
            // position rebase, or a newly listed unfetched tab, the
            // snapshot-only mutations (M2 D6).
            if ((pick(3) == 0) && (world.size() > 2)) {
                world.erase(world.begin() + pick(static_cast<int>(world.size())));
            }
            if (pick(3) == 0) {
                world[static_cast<size_t>(pick(static_cast<int>(world.size())))].position = pick(10);
            }
            if ((pick(4) == 0) && (world.size() < 9)) {
                world.push_back(newTab());
            }
            fixture.itemsManager->onItemsRefreshed(flatten(), tabList(), false);
            fixture.window->onRefreshFinished(RefreshOutcome{CompletedRefresh{}});
            break;
        }
        case 9: {
            // Expansion change.
            auto *model = tree->model();
            if (model->rowCount() > 0) {
                const QModelIndex bucket = model->index(pick(model->rowCount()), 0);
                if (tree->isExpanded(bucket)) {
                    tree->collapse(bucket);
                } else {
                    tree->expand(bucket);
                }
            }
            break;
        }
        case 10: {
            // Sort click.
            static constexpr int columns[] = {0, 1, 2, 4};
            tree->sortByColumn(columns[pick(4)],
                               (pick(2) == 0) ? Qt::AscendingOrder : Qt::DescendingOrder);
            break;
        }
        case 11: {
            // View-mode switch through the user entry (no-op re-selects
            // included).
            const int mode = pick(2);
            viewCombo->setCurrentIndex(mode);
            emit viewCombo->activated(mode);
            break;
        }
        }
    }

    // Settle deterministically in By-Tab — bucket ownership is the structural
    // claim — then check coherence: after a last snapshot, the maintained model
    // matches a from-scratch refilter of the published collection STRUCTURALLY
    // — top-level order, bucket headers (metadata), and per-bucket membership.
    // A globally sorted name list could not see an item parked in the wrong
    // bucket, a stale header, or a misordered tab. Within-bucket order for
    // collapsed buckets is deliberately lazy (D2), so each bucket compares
    // membership, not sequence.
    viewCombo->setCurrentIndex(0);
    emit viewCombo->activated(0);
    fixture.itemsManager->onItemsRefreshed(flatten(), tabList(), false);
    fixture.window->onRefreshFinished(RefreshOutcome{CompletedRefresh{}});

    const auto structuralSignature = [&tree] {
        const QAbstractItemModel *model = tree->model();
        QStringList signature;
        for (int row = 0; row < model->rowCount(); ++row) {
            const QModelIndex bucket = model->index(row, 0);
            QStringList members = bucketItemNames(*model, bucket);
            members.sort();
            signature.append(bucket.data().toString() + " | " + members.join(", "));
        }
        return signature;
    };
    const QStringList applied = structuralSignature();
    QVERIFY(!applied.isEmpty());

    // The storm actually stormed (the distribution is stdlib-dependent,
    // so floors, not exact counts) — and the delta path never once fell
    // back to a refilter: the single refilter below is the verification
    // pass itself.
    QVERIFY2(probes.final_reconciliations >= 10, "snapshot boundary underexercised");
    QCOMPARE(probes.refilters, 0);

    fixture.window->onSearchFormChange();
    QCOMPARE(probes.refilters, 1);
    probes.enabled = false;
    QCOMPARE(structuralSignature(), applied);
}

// The delta path arms a non-resetting single-shot debounce, because one
// resizeTreeColumns pass costs ~10 ms. Two clauses: a burst of applied deltas
// within the interval yields exactly ONE resize pass, and an immediate resize
// (user action or final reconciliation) supersedes a pending debounced one
// instead of being followed by a redundant second pass.
void MainWindowTest::deltaResizeDebounceCoalescesBurst()
{
    // About the wait itself, so with a real one, set before the window that
    // reads it is built (ui/uidelays.h). `past` is longer than the wait:
    // what has not happened by then was not going to.
    using namespace std::chrono_literals;
    constexpr auto wait = 150ms;
    constexpr auto past = 240ms;
    UiDelays &delays = UiDelays::instance();
    const auto restore = qScopeGuard(
        [&delays, before = delays.delta_resize] { delays.delta_resize = before; });
    delays.delta_resize = wait;

    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    QVERIFY(tree);

    const ItemLocation tabA = makeTestStashLocation("stash-aaaa", "Alpha", 0);
    const ItemLocation tabB = makeTestStashLocation("stash-bbbb", "Beta", 1);
    Items items;
    items.push_back(makeMainWindowItem("item-a", "AlphaItem", "Sword", tabA));
    items.push_back(makeMainWindowItem("item-b", "BetaItem", "Shield", tabB));
    fixture.itemsManager->onItemsRefreshed(items, {tabA, tabB}, false);
    // The seeding reconciliation schedules an immediate resize (0 ms
    // coalescer); let it fire before counting.
    settleEvents();

    auto &probes = ModelProbes::instance();
    probes.reset();
    probes.enabled = true;

    // Clause 1: two model-changing deltas in SEPARATE event-loop turns
    // (each production reply is its own turn — a same-turn pair would be
    // coalesced even by the old 0 ms arming and prove nothing). Inside
    // the interval neither has resized yet; then exactly one debounced
    // pass, and no second one after another full interval.
    fixture.itemsManager
        ->onTabRefreshed(tabA, {makeMainWindowItem("item-a2", "AlphaItem Two", "Sword", tabA)});
    settleEvents();
    fixture.itemsManager
        ->onTabRefreshed(tabB, {makeMainWindowItem("item-b2", "BetaItem Two", "Shield", tabB)});
    settleEvents();
    QCOMPARE(probes.column_resizes, 0);
    QTRY_COMPARE_WITH_TIMEOUT(probes.column_resizes, 1, 2000);
    QTest::qWait(past);
    QCOMPARE(probes.column_resizes, 1);

    // Clause 2: a delta arms the debounce, then a user refilter's
    // immediate resize runs first and supersedes it — the debounce
    // deadline passes with no third pass.
    fixture.itemsManager
        ->onTabRefreshed(tabA, {makeMainWindowItem("item-a3", "AlphaItem Three", "Sword", tabA)});
    QCOMPARE(probes.column_resizes, 1);
    fixture.window->onSearchFormChange();
    QTRY_COMPARE_WITH_TIMEOUT(probes.column_resizes, 2, 2000);
    QTest::qWait(past);
    QCOMPARE(probes.column_resizes, 2);

    // Clause 3 (the queued-timeout race): the debounce deadline expires
    // while the event loop is blocked (qSleep processes nothing), so its
    // timeout is queued when the immediate schedule happens. Supersession
    // must act at scheduling time — a stop only inside resizeTreeColumns
    // runs after the queued timeout already fired, two passes.
    fixture.itemsManager
        ->onTabRefreshed(tabA, {makeMainWindowItem("item-a4", "AlphaItem Four", "Sword", tabA)});
    QCOMPARE(probes.column_resizes, 2);
    QTest::qSleep(past); // deadline passes unprocessed
    fixture.window->scheduleResizeTreeColumns();
    settleEvents(); // both timers are due, and would fire here without the fix
    QCOMPARE(probes.column_resizes, 3);
    probes.enabled = false;
}

// Answers the next modal QInputDialog from the event loop: `answer` runs
// against it, then it is accepted or rejected. The dialog's bounds are
// reported back for the caller to check.
struct IntDialogSeen
{
    bool seen{false};
    int value{-1};
    int minimum{-1};
    int maximum{-1};
};

static void answerNextIntDialog(IntDialogSeen &seen, int new_value, bool accept)
{
    QTimer::singleShot(0, [&seen, new_value, accept] {
        auto *dialog = qobject_cast<QInputDialog *>(QApplication::activeModalWidget());
        if (!dialog) {
            return;
        }
        seen.seen = true;
        seen.value = dialog->intValue();
        seen.minimum = dialog->intMinimum();
        seen.maximum = dialog->intMaximum();
        dialog->setIntValue(new_value);
        if (accept) {
            dialog->accept();
        } else {
            dialog->reject();
        }
    });
}

// #276: the dialog opens on the current interval with 1 as its minimum, so
// the interval can be lowered as well as raised.
void MainWindowTest::refreshIntervalDialogEditsCurrentValue()
{
    MainWindowFixture fixture;
    auto *action = fixture.window->findChild<QAction *>("actionSetTabRefreshInterval");
    QVERIFY(action);
    fixture.settings->setValue("autoupdate_interval", 45);

    IntDialogSeen seen;
    answerNextIntDialog(seen, 12, true);
    action->trigger();

    QVERIFY(seen.seen);
    QCOMPARE(seen.value, 45);
    QCOMPARE(seen.minimum, 1);
    QVERIFY(seen.maximum >= 45);
    QCOMPARE(fixture.settings->value("autoupdate_interval").toInt(), 12);
}

void MainWindowTest::refreshIntervalDialogCancelChangesNothing()
{
    MainWindowFixture fixture;
    auto *action = fixture.window->findChild<QAction *>("actionSetTabRefreshInterval");
    QVERIFY(action);
    fixture.settings->setValue("autoupdate_interval", 45);

    IntDialogSeen seen;
    answerNextIntDialog(seen, 12, false);
    action->trigger();

    QVERIFY(seen.seen);
    QCOMPARE(fixture.settings->value("autoupdate_interval").toInt(), 45);
}

// Only a file edited by hand holds such an interval. A timer started with it
// would ask for a refresh at every turn of the event loop.
void MainWindowTest::refreshIntervalBelowAMinuteIsTheDefault_data()
{
    QTest::addColumn<QString>("stored");
    QTest::newRow("zero") << "0";
    QTest::newRow("negative") << "-5";
    QTest::newRow("not a number") << "soon";
}

void MainWindowTest::refreshIntervalBelowAMinuteIsTheDefault()
{
    QFETCH(QString, stored);
    MainWindowFixture fixture;
    fixture.settings->setValue("autoupdate", true);
    fixture.settings->setValue("autoupdate_interval", stored);

    ItemsManager started(*fixture.appSettings, *fixture.buyoutFixture.manager);
    QSignalSpy asked(&started, &ItemsManager::autoUpdateSignal);
    QTest::qWait(50);
    QCOMPARE(asked.count(), 0);

    IntDialogSeen seen;
    answerNextIntDialog(seen, 12, false);
    fixture.window->findChild<QAction *>("actionSetTabRefreshInterval")->trigger();
    QVERIFY(seen.seen);
    QCOMPARE(seen.value, 30);
}

// The session id is a credential: the dialog that shows it goes away with its
// text once it is answered, whether it was accepted or cancelled.
void MainWindowTest::sessionIdDialogLeavesNothingBehind()
{
    MainWindowFixture fixture;
    auto *action = fixture.window->findChild<QAction *>("actionShowPOESESSID");
    QVERIFY(action);
    fixture.settings->setValue("session_id", "stored-session-id");
    QSignalSpy changes(fixture.window.get(), &MainWindow::setSessionId);

    // Types `text` over what the dialog shows, and gives what it showed.
    const auto answer = [action](const QString &text, bool accept) {
        QString shown;
        QTimer::singleShot(0, action, [&shown, text, accept] {
            auto *dialog = qobject_cast<QInputDialog *>(QApplication::activeModalWidget());
            if (!dialog) {
                return;
            }
            shown = dialog->textValue();
            dialog->setTextValue(text);
            dialog->done(accept ? QDialog::Accepted : QDialog::Rejected);
        });
        action->trigger();
        return shown;
    };

    QCOMPARE(answer("cancelled-session-id", false), QString("stored-session-id"));
    QCOMPARE(changes.count(), 0);
    QVERIFY(fixture.window->findChildren<QInputDialog *>().isEmpty());

    QCOMPARE(answer("new-session-id", true), QString("stored-session-id"));
    QCOMPARE(changes.count(), 1);
    QCOMPARE(changes.first().first().toString(), QString("new-session-id"));
    QVERIFY(fixture.window->findChildren<QInputDialog *>().isEmpty());
}

// #284: once a pause ends, the rate-limit button reads as it did before it.
void MainWindowTest::rateLimitButtonReturnsToItsLabelAfterAPause()
{
    MainWindowFixture fixture;
    QPushButton *button = nullptr;
    for (auto *candidate : fixture.window->findChildren<QPushButton *>()) {
        if (candidate->text() == "Rate Limit Status") {
            button = candidate;
        }
    }
    QVERIFY(button);

    emit fixture.rateLimiter->paused(30, "test-request-limit");
    QCOMPARE(button->text(), QString("Rate limited for 30 seconds"));
    emit fixture.rateLimiter->paused(0, QString());
    QCOMPARE(button->text(), QString("Rate Limit Status"));
    QVERIFY(button->styleSheet().isEmpty());
}

// #284: the theme actions are exclusive; clicking the active one keeps it
// checked, and choosing another unchecks the rest.
void MainWindowTest::activeThemeStaysCheckedWhenClicked()
{
    MainWindowFixture fixture;
    auto *dark = fixture.window->findChild<QAction *>("actionSetDarkTheme");
    auto *light = fixture.window->findChild<QAction *>("actionSetLightTheme");
    auto *platform = fixture.window->findChild<QAction *>("actionSetDefaultTheme");
    QVERIFY(dark);
    QVERIFY(light);
    QVERIFY(platform);

    QVERIFY(platform->isChecked());
    platform->trigger();
    QVERIFY(platform->isChecked());
    QVERIFY(!dark->isChecked());
    QVERIFY(!light->isChecked());

    dark->trigger();
    QVERIFY(dark->isChecked());
    QVERIFY(!platform->isChecked());
    QVERIFY(!light->isChecked());
    QCOMPARE(fixture.settings->value("theme").toString(), QString("dark"));
    dark->trigger();
    QVERIFY(dark->isChecked());
    QCOMPARE(fixture.settings->value("theme").toString(), QString("dark"));
}

void MainWindowTest::activeLoggingLevelStaysCheckedWhenClicked()
{
    MainWindowFixture fixture;
    const auto level = spdlog::get_level();
    auto *warn = fixture.window->findChild<QAction *>("actionLoggingWARN");
    auto *info = fixture.window->findChild<QAction *>("actionLoggingINFO");
    QVERIFY(warn);
    QVERIFY(info);

    warn->trigger();
    QVERIFY(warn->isChecked());
    warn->trigger();
    QVERIFY(warn->isChecked());
    QVERIFY(!info->isChecked());
    info->trigger();
    QVERIFY(info->isChecked());
    QVERIFY(!warn->isChecked());
    spdlog::set_level(level);
}

// Selects the one item of a one-tab refresh and sets the buyout type and
// currency the way a user would, leaving the value box enabled and empty.
static std::shared_ptr<Item> selectItemForPricing(MainWindowFixture &fixture)
{
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    if (!tree) {
        qFatal("selectItemForPricing: treeView not found");
    }
    const ItemLocation tab = makeTestStashLocation("stash-price", "Price Tab", 0);
    auto item = makeMainWindowItem("price-item", "Priced", "Sword", tab);
    Items items;
    items.push_back(item);
    fixture.itemsManager->onItemsRefreshed(items, {tab}, false);
    const QModelIndex bucket = findBucket(*tree->model(), tab.getHeader());
    const QModelIndex row = findItemRow(*tree->model(), bucket, "Priced Sword");
    if (!row.isValid()) {
        qFatal("selectItemForPricing: the item row is missing");
    }
    tree->selectionModel()->setCurrentIndex(row,
                                            QItemSelectionModel::ClearAndSelect
                                                | QItemSelectionModel::Rows);
    auto *type = fixture.window->findChild<MenuChoiceButton *>("buyoutTypeButton");
    auto *currency = fixture.window->findChild<MenuChoiceButton *>("buyoutCurrencyButton");
    chooseEntry(type, Buyout::BUYOUT_TYPE_BUYOUT);
    chooseEntry(currency, QString("chaos"));
    return item;
}

// #252: text that is not a number greater than zero writes nothing, even
// when editing finishes.
void MainWindowTest::priceBoxIgnoresTextThatIsNotAPrice_data()
{
    QTest::addColumn<QString>("text");
    QTest::newRow("ratio") << "79/20";
    QTest::newRow("letters") << "abc";
    QTest::newRow("zero") << "0";
    QTest::newRow("thousands comma") << "1,000";
    QTest::newRow("negative") << "-3";
    QTest::newRow("lone point") << ".";
}

void MainWindowTest::priceBoxIgnoresTextThatIsNotAPrice()
{
    QFETCH(QString, text);
    MainWindowFixture fixture;
    const auto item = selectItemForPricing(fixture);
    auto *value = fixture.window->findChild<QLineEdit *>("buyoutValueLineEdit");
    QVERIFY(value);
    QVERIFY(value->isEnabled());
    QVERIFY(fixture.buyoutFixture.manager->get(*item).isNull());

    QSignalSpy changes(fixture.buyoutFixture.manager.get(), &BuyoutManager::buyoutsChanged);
    QTest::keyClicks(value, text);
    QTest::keyClick(value, Qt::Key_Return);

    QCOMPARE(value->text(), text);
    QVERIFY(fixture.buyoutFixture.manager->get(*item).isNull());
    QCOMPARE(changes.count(), 0);
}

void MainWindowTest::priceBoxAcceptsDecimalPointOrComma_data()
{
    QTest::addColumn<QString>("text");
    QTest::newRow("point") << "2.5";
    QTest::newRow("comma") << "2,5";
}

void MainWindowTest::priceBoxAcceptsDecimalPointOrComma()
{
    QFETCH(QString, text);
    MainWindowFixture fixture;
    const auto item = selectItemForPricing(fixture);
    auto *value = fixture.window->findChild<QLineEdit *>("buyoutValueLineEdit");
    QVERIFY(value);

    QTest::keyClicks(value, text);
    QTest::keyClick(value, Qt::Key_Return);

    const Buyout stored = fixture.buyoutFixture.manager->get(*item);
    QCOMPARE(stored.type, Buyout::BUYOUT_TYPE_BUYOUT);
    QCOMPARE(stored.currency.type, Currency::CURRENCY_CHAOS_ORB);
    QCOMPARE(stored.value, 2.5);
    // The box then shows the stored price, read after the commit.
    QCOMPARE(value->text(), "2.5");
}

// #282: when a refresh removes the selected item, the price editor is reset
// as it is for any lapsed selection, not left enabled on the old price.
void MainWindowTest::removedSelectionResetsPriceEditor()
{
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    auto *nameLabel = fixture.window->findChild<QLabel *>("nameLabel");
    auto *buyoutType = fixture.window->findChild<MenuChoiceButton *>("buyoutTypeButton");
    auto *buyoutValue = fixture.window->findChild<QLineEdit *>("buyoutValueLineEdit");
    QVERIFY(tree);
    QVERIFY(nameLabel);
    QVERIFY(buyoutType);
    QVERIFY(buyoutValue);

    const ItemLocation tab = makeTestStashLocation("stash-gone", "Gone", 0);
    const auto item = makeMainWindowItem("gone-item", "Gone", "Sword", tab);
    Items items;
    items.push_back(item);
    fixture.itemsManager->onItemsRefreshed(items, {tab}, false);
    fixture.buyoutFixture.manager->set(*item, makeChaosBuyout(5));

    const QModelIndex row = findItemRow(*tree->model(),
                                        findBucket(*tree->model(), tab.getHeader()),
                                        "Gone Sword");
    QVERIFY(row.isValid());
    tree->selectionModel()->setCurrentIndex(row,
                                            QItemSelectionModel::ClearAndSelect
                                                | QItemSelectionModel::Rows);
    QCOMPARE(buyoutValue->text(), "5");
    QVERIFY(buyoutValue->isEnabled());

    fixture.itemsManager->onTabRefreshed(tab, {});

    QCOMPARE(nameLabel->text(), "Select an item");
    QCOMPARE(buyoutValue->text(), "");
    QVERIFY(!buyoutValue->isEnabled());
    QVERIFY(!buyoutType->isEnabled());
}

// #282: the single header row of the By-Item view has no location
// (ItemLocation::isValid() is false; the model labels it "All Items"). It
// cannot be priced, and Check All / Uncheck All skip it, so nothing is
// stored under an empty id.
void MainWindowTest::byItemHeaderIsNotPriceable()
{
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    auto *buyoutType = fixture.window->findChild<MenuChoiceButton *>("buyoutTypeButton");
    QVERIFY(tree);
    QVERIFY(buyoutType);

    const ItemLocation tab = makeTestStashLocation("stash-flat", "Flat", 0);
    Items items;
    items.push_back(makeMainWindowItem("flat-item", "Flat", "Sword", tab));
    fixture.itemsManager->onItemsRefreshed(items, {tab}, false);
    switchToByItemView(fixture);

    const QModelIndex header = tree->model()->index(0, 0);
    QCOMPARE(header.data().toString(), "All Items");
    tree->selectionModel()->setCurrentIndex(header,
                                            QItemSelectionModel::ClearAndSelect
                                                | QItemSelectionModel::Rows);
    QVERIFY(!buyoutType->isEnabled());

    // Nobody can open the menu of a disabled button. An entry of it
    // triggered all the same, by code, prices nothing.
    buyoutType->menu()->actions().at(buyoutType->findData(Buyout::BUYOUT_TYPE_BUYOUT))->trigger();
    QVERIFY(fixture.buyoutFixture.manager->getTab(ItemLocation()).isNull());

    fixture.window->onUncheckAll();
    QVERIFY(fixture.buyoutFixture.manager->getRefreshChecked(ItemLocation()));
}

// A price edit over a selection leaves every row priced in the game alone:
// an item whose note holds a price, and a tab whose name does. The other
// rows take the price, an item in that tab among them (#459).
void MainWindowTest::priceEditSkipsGamePricedRows()
{
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    QVERIFY(tree);

    const ItemLocation dump = makeTestStashLocation("stash-dump", "Dump", 0);
    const ItemLocation priced = makeTestStashLocation("stash-priced", "~price 2 chaos", 1);
    const auto noted = makeMainWindowItemWithNote("noted", "Noted", "Sword", dump, "~b/o 5 chaos");
    const auto plain = makeMainWindowItem("plain", "Plain", "Sword", dump);
    const auto inside = makeMainWindowItem("inside", "Inside", "Sword", priced);
    fixture.itemsManager->onItemsRefreshed({noted, plain, inside}, {dump, priced}, false);

    auto *model = tree->model();
    const QModelIndex dumpBucket = findBucket(*model, dump.getHeader());
    const QModelIndex pricedBucket = findBucket(*model, priced.getHeader());
    QVERIFY(dumpBucket.isValid());
    QVERIFY(pricedBucket.isValid());
    tree->expand(dumpBucket);
    tree->expand(pricedBucket);
    auto *selection = tree->selectionModel();
    selection->setCurrentIndex(findItemRow(*model, dumpBucket, "Plain Sword"),
                               QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    for (const QModelIndex &row : {findItemRow(*model, dumpBucket, "Noted Sword"),
                                   findItemRow(*model, pricedBucket, "Inside Sword"),
                                   pricedBucket}) {
        QVERIFY(row.isValid());
        selection->select(row, QItemSelectionModel::Select | QItemSelectionModel::Rows);
    }
    QCOMPARE(selection->selectedRows().size(), 4);

    applyBuyoutCommand(fixture, Buyout::BUYOUT_TYPE_BUYOUT, Currency::CURRENCY_CHAOS_ORB, "7");

    const auto &manager = *fixture.buyoutFixture.manager;
    QCOMPARE(manager.get(*plain).value, 7.0);
    QVERIFY(!manager.get(*plain).isGameSet());
    QCOMPARE(manager.effective(*noted).buyout.value, 5.0);
    QVERIFY(manager.effective(*noted).isGameSet());
    QCOMPARE(manager.effectiveTab(priced).buyout.value, 2.0);
    QVERIFY(manager.effectiveTab(priced).isGameSet());
    // The item inside only showed its tab's name price, so it takes its
    // own (#459).
    QCOMPARE(manager.effective(*inside).buyout.value, 7.0);
    QCOMPARE(manager.effective(*inside).source, PriceSource::ManualItem);
}

// Selects two unpriced items of one tab and returns them, the value box
// enabled and empty (the type and currency chosen as a user would).
static std::pair<std::shared_ptr<Item>, std::shared_ptr<Item>> selectTwoItemsForPricing(
    MainWindowFixture &fixture)
{
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    const ItemLocation tab = makeTestStashLocation("stash-pair", "Pair", 0);
    auto first = makeMainWindowItem("pair-first", "First", "Sword", tab);
    auto second = makeMainWindowItem("pair-second", "Second", "Sword", tab);
    fixture.itemsManager->onItemsRefreshed({first, second}, {tab}, false);
    auto *model = tree->model();
    const QModelIndex bucket = findBucket(*model, tab.getHeader());
    tree->expand(bucket);
    tree->selectionModel()->setCurrentIndex(findItemRow(*model, bucket, "First Sword"),
                                            QItemSelectionModel::ClearAndSelect
                                                | QItemSelectionModel::Rows);
    tree->selectionModel()->select(findItemRow(*model, bucket, "Second Sword"),
                                   QItemSelectionModel::Select | QItemSelectionModel::Rows);
    auto *type = fixture.window->findChild<MenuChoiceButton *>("buyoutTypeButton");
    auto *currency = fixture.window->findChild<MenuChoiceButton *>("buyoutCurrencyButton");
    chooseEntry(type, Buyout::BUYOUT_TYPE_BUYOUT);
    chooseEntry(currency, QString("chaos"));
    return {first, second};
}

// #252: typing "150" over a multi-selection wrote 1, 15 and 150 to every
// selected row. Now nothing is written until editing finishes, and then
// every row takes 150 in one command.
void MainWindowTest::typedPriceCommitsOnceToMultiSelection()
{
    MainWindowFixture fixture;
    const auto [first, second] = selectTwoItemsForPricing(fixture);
    auto *value = fixture.window->findChild<QLineEdit *>("buyoutValueLineEdit");
    QVERIFY(value && value->isEnabled());
    const auto &manager = *fixture.buyoutFixture.manager;

    QSignalSpy changes(fixture.buyoutFixture.manager.get(), &BuyoutManager::buyoutsChanged);
    QTest::keyClicks(value, "150");
    QCOMPARE(changes.count(), 0);
    QVERIFY(manager.get(*first).isNull());
    QVERIFY(manager.get(*second).isNull());

    QTest::keyClick(value, Qt::Key_Return);
    QCOMPARE(changes.count(), 1);
    QCOMPARE(manager.get(*first).value, 150.0);
    QCOMPARE(manager.get(*second).value, 150.0);
}

// #252: a click on another row while a price is being typed commits the
// price to the rows that were selected while it was typed, not to the row
// clicked: the box loses focus, and finishes editing, before the click
// changes the selection.
void MainWindowTest::clickOnAnotherRowCommitsToTheRowsTypedFor()
{
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    auto *value = fixture.window->findChild<QLineEdit *>("buyoutValueLineEdit");
    QVERIFY(tree && value);
    fixture.window->resize(900, 500);
    fixture.window->show();
    QVERIFY(QTest::qWaitForWindowActive(fixture.window.get()));

    const ItemLocation tab = makeTestStashLocation("stash-click", "Click", 0);
    auto typed = makeMainWindowItem("click-typed", "Typed", "Sword", tab);
    auto clicked = makeMainWindowItem("click-clicked", "Clicked", "Sword", tab);
    fixture.itemsManager->onItemsRefreshed({typed, clicked}, {tab}, false);
    auto *model = tree->model();
    const QModelIndex bucket = findBucket(*model, tab.getHeader());
    tree->expand(bucket);
    const QModelIndex typedRow = findItemRow(*model, bucket, "Typed Sword");
    const QModelIndex clickedRow = findItemRow(*model, bucket, "Clicked Sword");
    QVERIFY(typedRow.isValid() && clickedRow.isValid());
    tree->selectionModel()->setCurrentIndex(typedRow,
                                            QItemSelectionModel::ClearAndSelect
                                                | QItemSelectionModel::Rows);
    auto *type = fixture.window->findChild<MenuChoiceButton *>("buyoutTypeButton");
    auto *currency = fixture.window->findChild<MenuChoiceButton *>("buyoutCurrencyButton");
    chooseEntry(type, Buyout::BUYOUT_TYPE_BUYOUT);
    chooseEntry(currency, QString("chaos"));

    value->setFocus();
    QTRY_VERIFY(value->hasFocus());
    QTest::keyClicks(value, "150");
    const auto &manager = *fixture.buyoutFixture.manager;
    QVERIFY(manager.get(*typed).isNull());

    const QRect rect = tree->visualRect(clickedRow);
    QVERIFY(rect.isValid());
    QTest::mouseClick(tree->viewport(), Qt::LeftButton, Qt::NoModifier, rect.center());

    QCOMPARE(tree->selectionModel()->selectedRows(), QModelIndexList({clickedRow}));
    QCOMPARE(manager.get(*typed).value, 150.0);
    QVERIFY(manager.get(*clicked).isNull());
}

// A price edit over a selection that holds a row priced in the game says
// in the status line that the row was left alone, instead of failing
// silently on it.
void MainWindowTest::gamePricedRowsLeftAloneAreNamedInStatusLine()
{
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    QVERIFY(tree);
    const ItemLocation tab = makeTestStashLocation("stash-mixed", "Mixed", 0);
    const auto noted = makeMainWindowItemWithNote("m-noted", "Noted", "Sword", tab, "~b/o 5 chaos");
    const auto plain = makeMainWindowItem("m-plain", "Plain", "Sword", tab);
    fixture.itemsManager->onItemsRefreshed({noted, plain}, {tab}, false);
    auto *model = tree->model();
    const QModelIndex bucket = findBucket(*model, tab.getHeader());
    tree->expand(bucket);
    tree->selectionModel()->setCurrentIndex(findItemRow(*model, bucket, "Plain Sword"),
                                            QItemSelectionModel::ClearAndSelect
                                                | QItemSelectionModel::Rows);
    tree->selectionModel()->select(findItemRow(*model, bucket, "Noted Sword"),
                                   QItemSelectionModel::Select | QItemSelectionModel::Rows);

    applyBuyoutCommand(fixture, Buyout::BUYOUT_TYPE_BUYOUT, Currency::CURRENCY_CHAOS_ORB, "7");

    QCOMPARE(fixture.buyoutFixture.manager->get(*plain).value, 7.0);
    QCOMPARE(fixture.buyoutFixture.manager->effective(*noted).buyout.value, 5.0);
    const QString status = statusText(fixture);
    QVERIFY2(status.contains("in the game"), qPrintable(status));
    QVERIFY2(!status.contains("Price not saved"), qPrintable(status));
}

// Shows the window and gives the price box focus, as a user typing into it
// would leave things. Nothing the editor does depends on the focus; the
// tests that use this only make sure focus moves change nothing.
static QLineEdit *focusPriceBox(MainWindowFixture &fixture)
{
    auto *value = fixture.window->findChild<QLineEdit *>("buyoutValueLineEdit");
    if (!value) {
        qFatal("focusPriceBox: the value box is missing");
    }
    fixture.window->resize(900, 500);
    fixture.window->show();
    fixture.window->activateWindow();
    value->setFocus();
    return value;
}

// A refresh delta for the selected item's tab, landing while a price is
// being typed, leaves the typed text alone, and finishing the edit then
// prices the item.
void MainWindowTest::refreshOfSelectedItemsTabKeepsTypedPrice()
{
    MainWindowFixture fixture;
    const auto item = selectItemForPricing(fixture);
    auto *value = focusPriceBox(fixture);
    QTest::keyClicks(value, "150");

    const ItemLocation tab = item->location();
    fixture.itemsManager->onTabRefreshed(tab,
                                         {makeMainWindowItem("price-item", "Priced", "Sword", tab),
                                          makeMainWindowItem("new-item", "Newer", "Sword", tab)});
    QCOMPARE(value->text(), "150");

    QTest::keyClick(value, Qt::Key_Return);
    QCOMPARE(fixture.buyoutFixture.manager->get(*item).value, 150.0);
}

// A metadata delta that renames the selected tab redraws the editor (the
// header follows its stable key); a price being typed for the tab survives
// it, and finishing the edit prices the tab.
void MainWindowTest::renameOfSelectedTabKeepsTypedPrice()
{
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    QVERIFY(tree);
    const ItemLocation tab = makeTestStashLocation("stash-rename", "Before", 0);
    fixture.itemsManager->onItemsRefreshed({makeMainWindowItem("r-item", "Kept", "Sword", tab)},
                                           {tab},
                                           false);
    const QModelIndex bucket = findBucket(*tree->model(), tab.getHeader());
    QVERIFY(bucket.isValid());
    tree->selectionModel()->setCurrentIndex(bucket,
                                            QItemSelectionModel::ClearAndSelect
                                                | QItemSelectionModel::Rows);
    auto *type = fixture.window->findChild<MenuChoiceButton *>("buyoutTypeButton");
    auto *currency = fixture.window->findChild<MenuChoiceButton *>("buyoutCurrencyButton");
    chooseEntry(type, Buyout::BUYOUT_TYPE_BUYOUT);
    chooseEntry(currency, QString("chaos"));
    auto *value = focusPriceBox(fixture);
    QTest::keyClicks(value, "150");

    const ItemLocation renamed = makeTestStashLocation("stash-rename", "After", 0);
    fixture.itemsManager->onTabRefreshed(renamed,
                                         {makeMainWindowItem("r-item", "Kept", "Sword", renamed)});
    QVERIFY(findBucket(*tree->model(), renamed.getHeader()).isValid());
    QCOMPARE(value->text(), "150");

    QTest::keyClick(value, Qt::Key_Return);
    QCOMPARE(fixture.buyoutFixture.manager->getTab(renamed).value, 150.0);
}

// Selects one row of the current search's tree.
static void selectRow(MainWindowFixture &fixture, const QString &tab_header, const QString &row)
{
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    auto *model = tree->model();
    const QModelIndex bucket = findBucket(*model, tab_header);
    QVERIFY(bucket.isValid());
    tree->expand(bucket);
    const QModelIndex index = findItemRow(*model, bucket, row);
    QVERIFY(index.isValid());
    tree->selectionModel()->setCurrentIndex(index,
                                            QItemSelectionModel::ClearAndSelect
                                                | QItemSelectionModel::Rows);
}

// Two items in one tab, each selected in its own search: Alpha in the first
// search, Bravo in the second, with the first search current.
static std::pair<std::shared_ptr<Item>, std::shared_ptr<Item>> twoSearchesTwoSelections(
    MainWindowFixture &fixture, QTabBar *&tabs)
{
    tabs = findSearchTabs(*fixture.window);
    const ItemLocation tab = makeTestStashLocation("stash-two", "Two", 0);
    auto alpha = makeMainWindowItem("two-alpha", "Alpha", "Sword", tab);
    auto bravo = makeMainWindowItem("two-bravo", "Bravo", "Sword", tab);
    fixture.itemsManager->onItemsRefreshed({alpha, bravo}, {tab}, false);
    QTest::mouseClick(tabs, Qt::LeftButton, Qt::NoModifier, tabs->tabRect(1).center()); // "+"
    selectRow(fixture, tab.getHeader(), "Bravo Sword");
    QTest::mouseClick(tabs, Qt::LeftButton, Qt::NoModifier, tabs->tabRect(0).center());
    selectRow(fixture, tab.getHeader(), "Alpha Sword");
    return {alpha, bravo};
}

// Types a chaos price into the focused value box without finishing it.
static void typePrice(MainWindowFixture &fixture, const QString &text)
{
    auto *type = fixture.window->findChild<MenuChoiceButton *>("buyoutTypeButton");
    auto *currency = fixture.window->findChild<MenuChoiceButton *>("buyoutCurrencyButton");
    chooseEntry(type, Buyout::BUYOUT_TYPE_BUYOUT);
    chooseEntry(currency, QString("chaos"));
    QTest::keyClicks(focusPriceBox(fixture), text);
}

// A click on another search's tab does not take focus from the value box,
// yet changes what is selected: the price typed for the first search's
// row is committed to it, not to the row selected in the other search.
void MainWindowTest::searchTabClickCommitsToTheRowsTypedFor()
{
    MainWindowFixture fixture;
    QTabBar *tabs = nullptr;
    const auto [alpha, bravo] = twoSearchesTwoSelections(fixture, tabs);
    typePrice(fixture, "150");

    QTest::mouseClick(tabs, Qt::LeftButton, Qt::NoModifier, tabs->tabRect(1).center());
    QCOMPARE(tabs->currentIndex(), 1);

    const auto &manager = *fixture.buyoutFixture.manager;
    QCOMPARE(manager.get(*alpha).value, 150.0);
    QVERIFY(manager.get(*bravo).isNull());
    // The editor now shows the second search's row, not the typed value.
    auto *value = fixture.window->findChild<QLineEdit *>("buyoutValueLineEdit");
    QCOMPARE(value->text(), QString());
}

// The same for "+", which opens a search with nothing selected.
void MainWindowTest::newSearchClickCommitsToTheRowsTypedFor()
{
    MainWindowFixture fixture;
    auto *tabs = findSearchTabs(*fixture.window);
    const auto item = selectItemForPricing(fixture);
    QTest::keyClicks(focusPriceBox(fixture), "150");

    QTest::mouseClick(tabs, Qt::LeftButton, Qt::NoModifier, tabs->tabRect(1).center());
    QCOMPARE(tabs->count(), 3);

    QCOMPARE(fixture.buyoutFixture.manager->get(*item).value, 150.0);
    QCOMPARE(fixture.buyoutFixture.manager->get(*item).type, Buyout::BUYOUT_TYPE_BUYOUT);
}

// Switching the view mode keeps the current item selected (#298), so a price
// being typed for it stays in the box, as through a refresh that keeps the
// selection. A tab header has no row in By Item: the switch changes what is
// selected, so a price typed for the tab is committed to it at once.
void MainWindowTest::viewModeSwitchCommitsToTheRowsTypedFor()
{
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    auto *viewCombo = fixture.window->findChild<QComboBox *>("viewComboBox");
    QVERIFY(tree);
    QVERIFY(viewCombo);
    const auto item = selectItemForPricing(fixture);
    auto *value = fixture.window->findChild<QLineEdit *>("buyoutValueLineEdit");
    QTest::keyClicks(value, "150");

    viewCombo->setCurrentIndex(1);
    emit viewCombo->activated(1);
    QVERIFY(fixture.buyoutFixture.manager->get(*item).isNull());
    QCOMPARE(value->text(), QString("150"));
    viewCombo->setCurrentIndex(0);
    emit viewCombo->activated(0);
    QCOMPARE(value->text(), QString("150"));
    QTest::keyClick(value, Qt::Key_Return);
    QCOMPARE(fixture.buyoutFixture.manager->get(*item).value, 150.0);

    const ItemLocation tab = item->location();
    tree->selectionModel()->setCurrentIndex(findBucket(*tree->model(), tab.getHeader()),
                                            QItemSelectionModel::ClearAndSelect
                                                | QItemSelectionModel::Rows);
    QVERIFY(value->text().isEmpty());
    typePrice(fixture, "40");
    viewCombo->setCurrentIndex(1);
    emit viewCombo->activated(1);
    QCOMPARE(fixture.buyoutFixture.manager->getTab(tab).value, 40.0);
    QVERIFY(!value->isModified());
}

// Closing the search whose row the price was typed for (a middle click on
// its tab) commits the price to that row before the search goes.
void MainWindowTest::closingTheSearchCommitsToTheRowsTypedFor()
{
    MainWindowFixture fixture;
    QTabBar *tabs = nullptr;
    const auto [alpha, bravo] = twoSearchesTwoSelections(fixture, tabs);
    typePrice(fixture, "150");

    QTest::mouseClick(tabs, Qt::MiddleButton, Qt::NoModifier, tabs->tabRect(0).center());
    QCOMPARE(tabs->count(), 2);

    QCOMPARE(fixture.buyoutFixture.manager->get(*alpha).value, 150.0);
    QVERIFY(fixture.buyoutFixture.manager->get(*bravo).isNull());
}

// A refresh delta landing while a price is typed commits nothing: no
// buyout batch, no commit from the editor, and the focus stays in the box.
void MainWindowTest::refreshRunsNoCommitWhileTyping()
{
    MainWindowFixture fixture;
    const auto item = selectItemForPricing(fixture);
    auto *value = focusPriceBox(fixture);
    QTest::keyClicks(value, "150");
    auto *panel = fixture.window->findChild<QObject *>("buyoutPanel");
    QVERIFY(panel);
    QSignalSpy committed(panel, SIGNAL(committed(PriceTargets, PriceEdit, Currency)));
    QVERIFY(committed.isValid());
    QSignalSpy changes(fixture.buyoutFixture.manager.get(), &BuyoutManager::buyoutsChanged);

    const ItemLocation tab = item->location();
    fixture.itemsManager->onTabRefreshed(tab,
                                         {makeMainWindowItem("price-item", "Priced", "Sword", tab)});

    QCOMPARE(committed.count(), 0);
    QCOMPARE(changes.count(), 0);
    QCOMPARE(value->text(), "150");
}

// A price typed for a row that a refresh then removes is committed when the
// editor stops showing that row: nothing takes it, and the status line
// says the row is no longer there.
void MainWindowTest::typedPriceForGoneRowSaysSo()
{
    MainWindowFixture fixture;
    const auto item = selectItemForPricing(fixture);
    auto *value = fixture.window->findChild<QLineEdit *>("buyoutValueLineEdit");
    QTest::keyClicks(value, "150");

    fixture.itemsManager->onTabRefreshed(item->location(), {});

    const QString status = statusText(fixture);
    QVERIFY2(status.contains("no longer there"), qPrintable(status));
}

// Clicks a row of the tree with the mouse, as a user does: the view makes it
// current before it changes the selection, the opposite order of
// setCurrentIndex(ClearAndSelect). The window is shown (exposed, not
// necessarily active) so the row has a place on screen.
static void clickRow(MainWindowFixture &fixture,
                     const QModelIndex &row,
                     Qt::KeyboardModifiers modifiers = Qt::NoModifier)
{
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    if (!fixture.window->isVisible()) {
        fixture.window->resize(900, 500);
        fixture.window->show();
        QVERIFY(QTest::qWaitForWindowExposed(fixture.window.get()));
    }
    QVERIFY(row.isValid());
    tree->scrollTo(row);
    const QRect rect = tree->visualRect(row);
    QVERIFY(rect.isValid());
    QTest::mouseClick(tree->viewport(), Qt::LeftButton, modifiers, rect.center());
}

// What the value box reads: its text, or with none the grey text in its
// place, which says that the selected rows differ (#638).
static QString shownValue(const QLineEdit *value)
{
    return value->text().isEmpty() ? value->placeholderText() : value->text();
}

// Three unpriced items of one tab, the tab expanded; nothing selected yet.
struct ThreeRows
{
    std::shared_ptr<Item> a, b, c;
    QModelIndex rowA, rowB, rowC;
    ItemLocation tab;
};
static ThreeRows threeRows(MainWindowFixture &fixture)
{
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    ThreeRows r;
    r.tab = makeTestStashLocation("stash-three", "Three", 0);
    r.a = makeMainWindowItem("three-a", "Alpha", "Sword", r.tab);
    r.b = makeMainWindowItem("three-b", "Bravo", "Sword", r.tab);
    r.c = makeMainWindowItem("three-c", "Charlie", "Sword", r.tab);
    fixture.itemsManager->onItemsRefreshed({r.a, r.b, r.c}, {r.tab}, false);
    auto *model = tree->model();
    const QModelIndex bucket = findBucket(*model, r.tab.getHeader());
    tree->expand(bucket);
    r.rowA = findItemRow(*model, bucket, "Alpha Sword");
    r.rowB = findItemRow(*model, bucket, "Bravo Sword");
    r.rowC = findItemRow(*model, bucket, "Charlie Sword");
    return r;
}

// The same three items again, as a refresh of their tab delivers them.
static Items threeRowsAgain(const ThreeRows &r)
{
    return {makeMainWindowItem("three-a", "Alpha", "Sword", r.tab),
            makeMainWindowItem("three-b", "Bravo", "Sword", r.tab),
            makeMainWindowItem("three-c", "Charlie", "Sword", r.tab)};
}

// Picks a chaos buyout and types a value into the price box, unfinished.
// No focus is needed: the keys go to the box itself.
static QLineEdit *typeUnfinished(MainWindowFixture &fixture, const QString &text)
{
    auto *type = fixture.window->findChild<MenuChoiceButton *>("buyoutTypeButton");
    auto *currency = fixture.window->findChild<MenuChoiceButton *>("buyoutCurrencyButton");
    auto *value = fixture.window->findChild<QLineEdit *>("buyoutValueLineEdit");
    chooseEntry(type, Buyout::BUYOUT_TYPE_BUYOUT);
    chooseEntry(currency, QString("chaos"));
    QTest::keyClicks(value, text);
    return value;
}

// #282 with the price editor: a refresh delta for the selected rows' tab,
// delivering the same items, keeps both rows selected, so the editor is
// shown the same targets and the typed value stays pending — nothing is
// committed, the text is still in the box — and Enter then prices both.
// The rows are selected with real clicks.
void MainWindowTest::refreshKeepingMultiSelectionLeavesTypedPricePending()
{
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    const ThreeRows r = threeRows(fixture);
    clickRow(fixture, r.rowA);
    clickRow(fixture, r.rowB, Qt::ControlModifier);
    auto *value = typeUnfinished(fixture, "150");
    QSignalSpy changes(fixture.buyoutFixture.manager.get(), &BuyoutManager::buyoutsChanged);

    fixture.itemsManager->onTabRefreshed(r.tab, threeRowsAgain(r));

    QCOMPARE(changes.count(), 0);
    QCOMPARE(value->text(), "150");
    QCOMPARE(tree->selectionModel()->selectedRows().size(), 2);
    QTest::keyClick(value, Qt::Key_Return);
    const auto &manager = *fixture.buyoutFixture.manager;
    QCOMPARE(manager.get(*r.a).value, 150.0);
    QCOMPARE(manager.get(*r.b).value, 150.0);
    QVERIFY(manager.get(*r.c).isNull());
}

// The same through the final snapshot's reconciliation.
void MainWindowTest::finalSnapshotKeepingMultiSelectionLeavesTypedPricePending()
{
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    const ThreeRows r = threeRows(fixture);
    clickRow(fixture, r.rowA);
    clickRow(fixture, r.rowB, Qt::ControlModifier);
    auto *value = typeUnfinished(fixture, "150");
    QSignalSpy changes(fixture.buyoutFixture.manager.get(), &BuyoutManager::buyoutsChanged);

    fixture.itemsManager->onItemsRefreshed(threeRowsAgain(r), {r.tab}, false);

    QCOMPARE(changes.count(), 0);
    QCOMPARE(value->text(), "150");
    QCOMPARE(tree->selectionModel()->selectedRows().size(), 2);
    QTest::keyClick(value, Qt::Key_Return);
    const auto &manager = *fixture.buyoutFixture.manager;
    QCOMPARE(manager.get(*r.a).value, 150.0);
    QCOMPARE(manager.get(*r.b).value, 150.0);
    QVERIFY(manager.get(*r.c).isNull());
}

// Click A, ctrl-click B and C, ctrl-click C again: C stays current but is not
// selected. A refresh of the tab keeps C current and unselected (#282); the
// price typed for A and B goes to A and B, never to C.
void MainWindowTest::refreshReselectingDeselectedRowPricesTheTypedRows()
{
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    const ThreeRows r = threeRows(fixture);
    clickRow(fixture, r.rowA);
    clickRow(fixture, r.rowB, Qt::ControlModifier);
    clickRow(fixture, r.rowC, Qt::ControlModifier);
    clickRow(fixture, r.rowC, Qt::ControlModifier);
    QCOMPARE(tree->selectionModel()->currentIndex(), r.rowC);
    QCOMPARE(tree->selectionModel()->selectedRows().size(), 2);
    auto *value = typeUnfinished(fixture, "150");

    fixture.itemsManager->onTabRefreshed(r.tab, threeRowsAgain(r));
    QCOMPARE(tree->selectionModel()->currentIndex().data().toString(), "Charlie Sword");
    QCOMPARE(tree->selectionModel()->selectedRows().size(), 2);
    QTest::keyClick(value, Qt::Key_Return);

    const auto &manager = *fixture.buyoutFixture.manager;
    QCOMPARE(manager.get(*r.a).value, 150.0);
    QCOMPARE(manager.get(*r.b).value, 150.0);
    QVERIFY(manager.get(*r.c).isNull());
}

// #639: a press on another row saves the price being typed, inside the
// press, and in a view sorted by Price or by Last Update the saved price
// changes where its row sorts. The rows do not move while the button is
// down: the row pressed stays under the pointer, a move of one pixel before
// the release (an ordinary click often has one) selects no other row, and
// the rows are sorted once the view has handled the release.
namespace {

    // Three items of one tab with no price, the tab open and the window
    // shown and active, sorted by a column that follows the prices; a price
    // is typed for Alpha and not finished.
    struct PriceSortedPress
    {
        PriceSortedPress(int column, Qt::SortOrder order)
        {
            tree = fixture.window->findChild<QTreeView *>("treeView");
            fixture.window->resize(900, 500);
            fixture.window->show();
            if (!QTest::qWaitForWindowActive(fixture.window.get())) {
                qFatal("PriceSortedPress: the window was not activated");
            }
            r = threeRows(fixture);
            tree->header()->setSortIndicator(column, order);
            clickRow(fixture, row("Alpha Sword"));
            typeUnfinished(fixture, "7");
            at = tree->visualRect(row("Bravo Sword")).center();
        }
        ~PriceSortedPress()
        {
            // QTest keeps the buttons it pressed; none stays down for the
            // next test when a check fails with the button down.
            QTest::mouseRelease(tree->viewport(), Qt::LeftButton, Qt::NoModifier, at);
        }

        QModelIndex row(const char *name) const
        {
            const QAbstractItemModel &model = *tree->model();
            return findItemRow(model, findBucket(model, r.tab.getHeader()), name);
        }
        // The tab's header, then its rows in the order given: "Alpha" for a
        // row, "*Alpha" for the row that is selected and current. Alpha has
        // its price once `priced`.
        QStringList shows(const QStringList &names, bool priced = true) const
        {
            QStringList lines{"  [-] " + r.tab.getHeader()};
            for (QString name : names) {
                const bool marked = name.startsWith('*');
                name.remove('*');
                lines << QString(marked ? "*>" : "  ") + "      " + name + " Sword"
                             + ((priced && (name == "Alpha")) ? " | b/o 7 chaos" : "");
            }
            return lines;
        }
        QStringList shown() const { return viewTranscript(*tree, 2); }
        // The button goes down on Bravo, the row under `at`.
        void press() { QTest::mousePress(tree->viewport(), Qt::LeftButton, Qt::NoModifier, at); }

        MainWindowFixture fixture;
        ScreenshotOnFailure screenshot{*fixture.window};
        QTreeView *tree = nullptr;
        ThreeRows r;
        QPoint at;
    };

} // namespace

void MainWindowTest::rowPressedAfterTypingAPriceStaysUnderThePointer_data()
{
    QTest::addColumn<int>("column");
    QTest::addColumn<Qt::SortOrder>("order");
    QTest::addColumn<QStringList>("before");
    QTest::addColumn<QStringList>("held");
    QTest::addColumn<QStringList>("settled");
    // Ascending, a row with no price sorts before a row with one.
    QTest::newRow("sorted by Price")
        << 1 << Qt::AscendingOrder << QStringList{"*Alpha", "Bravo", "Charlie"}
        << QStringList{"Alpha", "*Bravo", "Charlie"} << QStringList{"*Bravo", "Charlie", "Alpha"};
    // Descending, the row whose price was changed last comes first.
    QTest::newRow("sorted by Last Update")
        << 2 << Qt::DescendingOrder << QStringList{"Charlie", "Bravo", "*Alpha"}
        << QStringList{"Charlie", "*Bravo", "Alpha"} << QStringList{"Alpha", "Charlie", "*Bravo"};
}

void MainWindowTest::rowPressedAfterTypingAPriceStaysUnderThePointer()
{
    QFETCH(int, column);
    QFETCH(Qt::SortOrder, order);
    QFETCH(QStringList, before);
    QFETCH(QStringList, held);
    QFETCH(QStringList, settled);
    PriceSortedPress s(column, order);
    QCOMPARE(s.shown(), s.shows(before, false));

    // Press, one pixel, release: the three events of a click that moved.
    QWidget *rows = s.tree->viewport();
    s.press();
    const QStringList pressed = s.shown();
    saveTestScreenshot(*s.fixture.window, "pressed");
    QTest::mouseMove(rows, s.at + QPoint(0, 1));
    const QStringList moved = s.shown();
    QTest::mouseRelease(rows, Qt::LeftButton, Qt::NoModifier, s.at + QPoint(0, 1));
    const QStringList released = s.shown();
    QCoreApplication::processEvents();
    saveTestScreenshot(*s.fixture.window, "settled");

    // The press saved the price for the row it was typed for.
    QCOMPARE(s.fixture.buyoutFixture.manager->get(*s.r.a).value, 7.0);
    // While the button was down, and until the view had handled the
    // release, the rows stayed where they were, Alpha with its new price,
    // and the row pressed was the row selected.
    QCOMPARE(pressed, s.shows(held));
    QCOMPARE(moved, s.shows(held));
    QCOMPARE(released, s.shows(held));
    // Then the rows are sorted, and the selection goes with its row.
    QCOMPARE(s.shown(), s.shows(settled));
}

// A press does not always end with a release that reaches the tree. Here
// the focus goes elsewhere while the button is down: the rows are sorted
// then, and are not left waiting for a release that may never come.
void MainWindowTest::rowsAreNotHeldPastAPressThatLosesTheFocus()
{
    PriceSortedPress s(1, Qt::AscendingOrder);
    auto *name = findNameFilter(*s.fixture.window);
    QVERIFY(name);

    s.press();
    QVERIFY(s.tree->hasFocus());
    QCoreApplication::processEvents();
    QCOMPARE(s.shown(), s.shows({"Alpha", "*Bravo", "Charlie"}));

    name->setFocus();
    QVERIFY(name->hasFocus());
    QCoreApplication::processEvents();
    QCOMPARE(s.shown(), s.shows({"*Bravo", "Charlie", "Alpha"}));

    // A price saved now, with no press open, sorts at once, as ever.
    QVERIFY(s.fixture.buyoutFixture.manager->set(*s.r.b, makeChaosBuyout(9)));
    QStringList last = s.shows({"Charlie", "Alpha", "*Bravo"});
    last.back() += " | b/o 9 chaos";
    QCOMPARE(s.shown(), last);
}

// A drag of items would take the mouse from the tree, release included. The
// tree starts none, so the press has no way to end for one; a tree that came
// to allow drags would need one (TreeViewController::endPress).
void MainWindowTest::pressOnTheRowsStartsNoDrag()
{
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    QVERIFY(tree);
    QVERIFY(!tree->dragEnabled());
    QCOMPARE(tree->dragDropMode(), QAbstractItemView::NoDragDrop);
}

// A refresh is not held by a press: a delta that arrives while the button is
// down is applied then, as it always was, and none is put off or dropped.
// It replaces the rows of its tab, and sorts them while it does, so the sort
// that was waiting has nothing left to do when the press ends.
void MainWindowTest::refreshDeltaIsAppliedWhileAPressIsOpen()
{
    PriceSortedPress s(1, Qt::AscendingOrder);
    s.press();
    QCOMPARE(s.shown(), s.shows({"Alpha", "*Bravo", "Charlie"}));

    s.fixture.itemsManager->onTabRefreshed(s.r.tab, threeRowsAgain(s.r));
    const QStringList sorted = s.shows({"*Bravo", "Charlie", "Alpha"});
    QCOMPARE(s.shown(), sorted);

    QTest::mouseRelease(s.tree->viewport(), Qt::LeftButton, Qt::NoModifier, s.at);
    QCoreApplication::processEvents();
    QCOMPARE(s.shown(), sorted);
}

// The route through the Priced filter (#361): the price typed for a tab is
// saved by the press, the items of the tab that had no price now have the
// tab's, and the list is to show them. That reconciliation is queued, so
// it would run as soon as the event loop turns, with the button still down,
// and every row below the tab would move down. It waits for the press to
// end.
namespace {

    // Two tabs under the Priced filter, by name, the window shown: Dump
    // holds Alpha, priced, and Bravo, which has no price and is not shown;
    // Spare holds Charlie and Delta, priced. The Dump header is selected.
    struct PricedFilterPress
    {
        PricedFilterPress()
        {
            tree = fixture.window->findChild<QTreeView *>("treeView");
            items.push_back(makeMainWindowItem("item-a", "Alpha", "Sword", dump));
            items.push_back(makeMainWindowItem("item-b", "Bravo", "Sword", dump));
            items.push_back(makeMainWindowItem("item-c", "Charlie", "Sword", spare));
            items.push_back(makeMainWindowItem("item-d", "Delta", "Sword", spare));
            fixture.itemsManager->onItemsRefreshed(items, {dump, spare}, false);
            auto &manager = *fixture.buyoutFixture.manager;
            if (!manager.set(*items[0], makeChaosBuyout(5))
                || !manager.set(*items[2], makeChaosBuyout(7))
                || !manager.set(*items[3], makeChaosBuyout(8))) {
                qFatal("PricedFilterPress: a price was not set");
            }
            pick(*pricedList(fixture), "Yes");
            // By name: the order follows no price, so only the filter moves
            // a row.
            tree->header()->setSortIndicator(0, Qt::AscendingOrder);
            fixture.window->resize(900, 500);
            fixture.window->show();
            if (!QTest::qWaitForWindowExposed(fixture.window.get())) {
                qFatal("PricedFilterPress: the window was not shown");
            }
            const QAbstractItemModel &model = *tree->model();
            tree->selectionModel()->setCurrentIndex(findBucket(model, dump.getHeader()),
                                                    QItemSelectionModel::ClearAndSelect
                                                        | QItemSelectionModel::Rows);
            at = tree->visualRect(
                         findItemRow(model, findBucket(model, spare.getHeader()), "Charlie Sword"))
                     .center();
        }
        ~PricedFilterPress()
        {
            QTest::mouseRelease(tree->viewport(), Qt::LeftButton, Qt::NoModifier, at);
        }

        QStringList shown() const { return viewTranscript(*tree, 2); }
        // The button goes down on Charlie, the row under `at`.
        void press() { QTest::mousePress(tree->viewport(), Qt::LeftButton, Qt::NoModifier, at); }
        void release()
        {
            QTest::mouseRelease(tree->viewport(), Qt::LeftButton, Qt::NoModifier, at);
        }
        // A delta that brings Spare's items again, which opens a refresh.
        void openRefresh() { fixture.itemsManager->onTabRefreshed(spare, {items[2], items[3]}); }
        // The refresh ends with no final snapshot.
        void failRefresh()
        {
            fixture.window->onRefreshFinished(
                RefreshOutcome{FailedRefresh{RateLimit::FetchError{}}});
        }

        // Before the tab has its price.
        const QStringList before{"*>[-] #1, \"Dump\"",
                                 "        Alpha Sword | b/o 5 chaos",
                                 "  [-] #2, \"Spare\"",
                                 "        Charlie Sword | b/o 7 chaos",
                                 "        Delta Sword | b/o 8 chaos"};
        // The tab shows its price, Charlie was pressed, and Bravo has not
        // arrived.
        const QStringList held{"  [-] #1, \"Dump\" [b/o 2 chaos]",
                               "        Alpha Sword | b/o 5 chaos",
                               "  [-] #2, \"Spare\"",
                               "*>      Charlie Sword | b/o 7 chaos",
                               "        Delta Sword | b/o 8 chaos"};
        // Bravo is shown, with the tab's price, and nothing else changed.
        const QStringList settled{"  [-] #1, \"Dump\" [b/o 2 chaos]",
                                  "        Alpha Sword | b/o 5 chaos",
                                  "        Bravo Sword | b/o 2 chaos",
                                  "  [-] #2, \"Spare\"",
                                  "*>      Charlie Sword | b/o 7 chaos",
                                  "        Delta Sword | b/o 8 chaos"};

        MainWindowFixture fixture;
        ScreenshotOnFailure screenshot{*fixture.window};
        QTreeView *tree = nullptr;
        const ItemLocation dump = makeTestStashLocation("stash-press-dump", "Dump", 0);
        const ItemLocation spare = makeTestStashLocation("stash-press-spare", "Spare", 1);
        Items items;
        QPoint at;
    };

} // namespace

void MainWindowTest::rowPressedAfterTypingATabPriceStaysUnderThePointer()
{
    PricedFilterPress s;
    typeUnfinished(s.fixture, "2");
    QCOMPARE(s.shown(), s.before);

    // Press on Charlie, the event loop turns, one pixel, release.
    QWidget *rows = s.tree->viewport();
    s.press();
    QCoreApplication::processEvents();
    const QStringList pressed = s.shown();
    saveTestScreenshot(*s.fixture.window, "pressed");
    QTest::mouseMove(rows, s.at + QPoint(0, 1));
    const QStringList moved = s.shown();
    QTest::mouseRelease(rows, Qt::LeftButton, Qt::NoModifier, s.at + QPoint(0, 1));
    const QStringList released = s.shown();
    QCoreApplication::processEvents();
    saveTestScreenshot(*s.fixture.window, "settled");

    // The press saved the price for the tab it was typed for.
    QCOMPARE(s.fixture.buyoutFixture.manager->getTab(s.dump).value, 2.0);
    // While the button was down, and until the view had handled the
    // release, no row arrived, and the row pressed was the row selected.
    QCOMPARE(pressed, s.held);
    QCOMPARE(moved, s.held);
    QCOMPARE(released, s.held);
    QCOMPARE(s.shown(), s.settled);
}

// A refresh that is running holds the same reconciliation until it ends
// (#268). With a press open as well, it waits for both, whichever ends
// last, and is done once.
void MainWindowTest::priceReconciliationWaitsForThePressAndTheRefresh_data()
{
    QTest::addColumn<QString>("order");
    QTest::newRow("the press ends first") << "pressFirst";
    QTest::newRow("the refresh ends first") << "refreshFirst";
    QTest::newRow("the price was saved before the press") << "savedBefore";
}

void MainWindowTest::priceReconciliationWaitsForThePressAndTheRefresh()
{
    QFETCH(QString, order);
    PricedFilterPress s;
    auto &probes = ModelProbes::instance();
    probes.reset();
    probes.enabled = true;
    const auto disable = qScopeGuard([&] { probes.enabled = false; });
    s.openRefresh();
    if (order == "savedBefore") {
        // Saved with Enter, and left to the refresh's end.
        applyBuyoutCommand(s.fixture, Buyout::BUYOUT_TYPE_BUYOUT, Currency::CURRENCY_CHAOS_ORB, "2");
        QCoreApplication::processEvents();
        s.press();
    } else {
        // Saved by the press.
        typeUnfinished(s.fixture, "2");
        s.press();
        QCoreApplication::processEvents();
    }
    QCOMPARE(s.shown(), s.held);

    if (order == "pressFirst") {
        s.release();
        QCoreApplication::processEvents();
        QCOMPARE(s.shown(), s.held);
        s.failRefresh();
    } else {
        s.failRefresh();
        QCoreApplication::processEvents();
        QCOMPARE(s.shown(), s.held);
        s.release();
    }
    QCoreApplication::processEvents();
    QCOMPARE(s.shown(), s.settled);
    QCOMPARE(probes.final_reconciliations, 1);
}

// A search-form change that filters the typed-for row out changes what is
// shown; the price goes to the row it was typed for at that moment.
void MainWindowTest::refilterWhileTypingPricesTheTypedRow()
{
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    auto *name = findNameFilter(*fixture.window);
    QVERIFY(name);
    const ThreeRows r = threeRows(fixture);
    tree->selectionModel()->setCurrentIndex(r.rowA,
                                            QItemSelectionModel::ClearAndSelect
                                                | QItemSelectionModel::Rows);
    typeUnfinished(fixture, "150");

    name->setText("Bravo");
    fixture.window->onSearchFormChange();

    const auto &manager = *fixture.buyoutFixture.manager;
    QCOMPARE(manager.get(*r.a).value, 150.0);
    QVERIFY(manager.get(*r.b).isNull());
}

// A value typed, the event loop turning, then a currency chosen from its
// list: one commit, with the typed value and the chosen currency.
void MainWindowTest::typedValueThenCurrencyCommitsOnceAcrossEventLoop()
{
    MainWindowFixture fixture;
    const auto item = selectItemForPricing(fixture);
    auto *value = focusPriceBox(fixture);
    auto *currency = fixture.window->findChild<MenuChoiceButton *>("buyoutCurrencyButton");
    QTest::keyClicks(value, "150");
    QSignalSpy changes(fixture.buyoutFixture.manager.get(), &BuyoutManager::buyoutsChanged);

    QTest::mouseClick(currency, Qt::LeftButton);
    settleEvents();
    QVERIFY(currency->menu()->isVisible());
    currency->menu()->hide();
    settleEvents();
    chooseEntry(currency, QString("divine"));
    settleEvents();

    QCOMPARE(changes.count(), 1);
    const Buyout stored = fixture.buyoutFixture.manager->get(*item);
    QCOMPARE(stored.value, 150.0);
    QCOMPARE(stored.currency.type, Currency::CURRENCY_DIVINE_ORB);
}

// Enter on text that is not a price saves nothing, keeps the text, and the
// status line says why.
void MainWindowTest::invalidTextOnEnterSaysWhy()
{
    MainWindowFixture fixture;
    const auto item = selectItemForPricing(fixture);
    auto *value = typeUnfinished(fixture, "abc");
    QTest::keyClick(value, Qt::Key_Return);

    QVERIFY(fixture.buyoutFixture.manager->get(*item).isNull());
    QCOMPARE(value->text(), "abc");
    const QString status = statusText(fixture);
    QVERIFY2(status.contains("not a price"), qPrintable(status));
}

// Text that is not a price, pending when another row is clicked, is not
// applied, and the status line says so.
void MainWindowTest::invalidTextOnTargetChangeSaysWhy()
{
    MainWindowFixture fixture;
    const ThreeRows r = threeRows(fixture);
    clickRow(fixture, r.rowA);
    typeUnfinished(fixture, "abc");

    clickRow(fixture, r.rowB);

    QVERIFY(fixture.buyoutFixture.manager->get(*r.a).isNull());
    const QString status = statusText(fixture);
    QVERIFY2(status.contains("not a price"), qPrintable(status));
}

// A tab header priced 1 chaos is clicked, 5 is typed, then an item of the
// tab is clicked: the tab (and the item, which inherits it) take 5, and the
// box shows 5, the price after the commit, not the 1 read before it.
void MainWindowTest::clickFromTabToItemShowsTheCommittedPrice()
{
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    const ThreeRows r = threeRows(fixture);
    QVERIFY(fixture.buyoutFixture.manager->setTab(r.tab, makeChaosBuyout(1.0)));
    fixture.itemsManager->recomputeRefreshLocks();
    const QModelIndex header = findBucket(*tree->model(), r.tab.getHeader());
    clickRow(fixture, header);
    auto *value = fixture.window->findChild<QLineEdit *>("buyoutValueLineEdit");
    QCOMPARE(value->text(), "1");
    value->clear();
    QTest::keyClicks(value, "5");

    clickRow(fixture, r.rowA);

    const auto &manager = *fixture.buyoutFixture.manager;
    QCOMPARE(manager.getTab(r.tab).value, 5.0);
    QCOMPARE(manager.effective(*r.a).buyout.value, 5.0);
    QCOMPARE(value->text(), "5");
}

// A and B priced 1 and 2, both selected, 15 typed; a refresh delivers the
// tab without A, so the selection really changes. The typed value is
// committed to the rows it was typed for: B takes 15, and A, no longer
// there, keeps what it had while the status line says so. The box then
// shows B's stored price, 15, and a currency chosen from its list writes 15
// in that currency, not B's old 2.
void MainWindowTest::refreshRemovingOneSelectedRowCommitsToTheTypedRows()
{
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    const ThreeRows r = threeRows(fixture);
    auto &manager = *fixture.buyoutFixture.manager;
    QVERIFY(manager.set(*r.a, makeChaosBuyout(1.0)));
    QVERIFY(manager.set(*r.b, makeChaosBuyout(2.0)));
    clickRow(fixture, r.rowA);
    clickRow(fixture, r.rowB, Qt::ControlModifier);
    auto *value = fixture.window->findChild<QLineEdit *>("buyoutValueLineEdit");
    value->clear();
    QTest::keyClicks(value, "15");

    fixture.itemsManager->onTabRefreshed(r.tab,
                                         {makeMainWindowItem("three-b", "Bravo", "Sword", r.tab),
                                          makeMainWindowItem("three-c", "Charlie", "Sword", r.tab)});
    const QModelIndexList selected = tree->selectionModel()->selectedRows();
    QCOMPARE(selected.size(), 1);
    QCOMPARE(selected.front().data().toString(), "Bravo Sword");
    QCOMPARE(manager.get(*r.a).value, 1.0);
    QCOMPARE(manager.get(*r.b).value, 15.0);
    const QString status = statusText(fixture);
    QVERIFY2(status.contains("no longer there"), qPrintable(status));
    QCOMPARE(value->text(), "15");

    auto *currency = fixture.window->findChild<MenuChoiceButton *>("buyoutCurrencyButton");
    chooseEntry(currency, QString("divine"));
    QCOMPARE(manager.get(*r.b).value, 15.0);
    QCOMPARE(manager.get(*r.b).currency.type, Currency::CURRENCY_DIVINE_ORB);
}

// A is priced and B is not, both are selected, and 15 is typed: an amount
// alone, which B, with no type, cannot take. A refresh then delivers the
// tab without A. Nothing is left that takes the amount, and the row it was
// typed for that is gone is still said, in the status line and in the log,
// beside the row that lacks a type. Only the missing type was said.
void MainWindowTest::rowsNoLongerThereAreSaidWhenTheRestLacksAField()
{
    MainWindowFixture fixture;
    const ThreeRows r = threeRows(fixture);
    auto &manager = *fixture.buyoutFixture.manager;
    QVERIFY(manager.set(*r.a, makeChaosBuyout(1.0)));
    clickRow(fixture, r.rowA);
    clickRow(fixture, r.rowB, Qt::ControlModifier);
    auto *value = fixture.window->findChild<QLineEdit *>("buyoutValueLineEdit");
    typeAmount(value, "15");

    LogCapture log(spdlog::level::warn);
    fixture.itemsManager->onTabRefreshed(r.tab,
                                         {makeMainWindowItem("three-b", "Bravo", "Sword", r.tab),
                                          makeMainWindowItem("three-c", "Charlie", "Sword", r.tab)});
    const QStringList warnings = LogCapture::withLevels(log.take());

    QCOMPARE(manager.get(*r.a), makeChaosBuyout(1.0));
    QVERIFY(manager.get(*r.b).isNull());
    const QString status = statusText(fixture);
    QVERIFY2(status.contains("1 row(s) the price was typed for are no longer there"),
             qPrintable(status));
    QVERIFY2(status.contains("1 row(s) need a type"), qPrintable(status));
    QVERIFY2(!warnings.filter("no longer there").isEmpty(), qPrintable(warnings.join('\n')));
}

// The currency last used is for a row that has none, as the row is when
// the price is written. A and B are selected: A has no price, and B is
// priced in the game by its note, over a price of its own of 3 divine. The
// currency shown is the one last used, chaos. Buyout is chosen and 8 typed;
// a refresh then delivers the tab without A, and B without its note. B is
// the row left, at 3 divine: it takes 8 divine. It took 8 chaos, the
// currency last used sent as though it had been chosen.
void MainWindowTest::theCurrencyLastUsedReplacesNoCurrencyOfARefreshedRow()
{
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    const ItemLocation tab = makeTestStashLocation("stash-three", "Three", 0);
    const auto a = makeMainWindowItem("three-a", "Alpha", "Sword", tab);
    const auto b = makeMainWindowItemWithNote("three-b", "Bravo", "Sword", tab, "~b/o 5 chaos");
    const auto c = makeMainWindowItem("three-c", "Charlie", "Sword", tab);
    fixture.itemsManager->onItemsRefreshed({a, b, c}, {tab}, false);
    auto &manager = *fixture.buyoutFixture.manager;
    const Buyout divine(3.0,
                        Buyout::BUYOUT_TYPE_BUYOUT,
                        Currency::fromTag("divine"),
                        QDateTime::fromSecsSinceEpoch(1));
    QVERIFY(manager.set(*b, divine));
    QVERIFY(manager.set(*c, makeChaosBuyout(1.0)));
    auto *model = tree->model();
    const QModelIndex bucket = findBucket(*model, tab.getHeader());
    tree->expand(bucket);
    clickRow(fixture, findItemRow(*model, bucket, "Charlie Sword"));
    clickRow(fixture, findItemRow(*model, bucket, "Alpha Sword"));
    clickRow(fixture, findItemRow(*model, bucket, "Bravo Sword"), Qt::ControlModifier);
    QCOMPARE(tree->selectionModel()->selectedRows().size(), 2);
    const PriceEditorControls editor(*fixture.window);
    QCOMPARE(editor.currency->shownData().toString(), QString("chaos"));
    chooseEntry(editor.type, Buyout::BUYOUT_TYPE_BUYOUT);
    QTest::keyClicks(editor.value, "8");

    fixture.itemsManager->onTabRefreshed(tab,
                                         {makeMainWindowItem("three-b", "Bravo", "Sword", tab),
                                          makeMainWindowItem("three-c", "Charlie", "Sword", tab)});
    QCOMPARE(tree->selectionModel()->selectedRows().size(), 1);
    QCOMPARE(manager.get(*b).asText(), QString("b/o 8 divine"));
    QVERIFY(manager.get(*a).isNull());
    QVERIFY2(statusText(fixture).contains("no longer there"), qPrintable(statusText(fixture)));
}

// Click A, ctrl-click B, ctrl-click C, ctrl-click C again: the box shows
// what the selected rows have (A and B, at 3 each), and nothing of C, which
// is current but no longer selected: with C's 9 the amounts would differ.
// The details pane shows C, the current row: the two disagree, a known
// limitation (#361 item 4), pinned for #298.
void MainWindowTest::deselectedCurrentRowIsNotShown()
{
    MainWindowFixture fixture;
    const ThreeRows r = threeRows(fixture);
    auto &manager = *fixture.buyoutFixture.manager;
    QVERIFY(manager.set(*r.a, makeChaosBuyout(3.0)));
    QVERIFY(manager.set(*r.b, makeChaosBuyout(3.0)));
    QVERIFY(manager.set(*r.c, makeChaosBuyout(9.0)));
    clickRow(fixture, r.rowA);
    clickRow(fixture, r.rowB, Qt::ControlModifier);
    clickRow(fixture, r.rowC, Qt::ControlModifier);
    auto *value = fixture.window->findChild<QLineEdit *>("buyoutValueLineEdit");
    QCOMPARE(shownValue(value), QString("(mixed)"));
    clickRow(fixture, r.rowC, Qt::ControlModifier);

    QCOMPARE(shownValue(value), QString("3"));
    auto *firstLine = fixture.window->findChild<QLabel *>("itemNameFirstLine");
    QVERIFY(firstLine);
    QTRY_COMPARE_WITH_TIMEOUT(firstLine->text(), QString("Charlie"), 1000);
    // It stays on C past the details pane's timer, were it running.
    settleEvents();
    QCOMPARE(firstLine->text(), QString("Charlie"));
}

// Ctrl-clicking the only selected row leaves nothing selected (the row
// stays current): the editor has nothing to price and is disabled.
void MainWindowTest::emptySelectionDisablesTheEditor()
{
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    const ThreeRows r = threeRows(fixture);
    clickRow(fixture, r.rowA);
    clickRow(fixture, r.rowA, Qt::ControlModifier);
    QVERIFY(tree->selectionModel()->selectedRows().isEmpty());

    auto *type = fixture.window->findChild<MenuChoiceButton *>("buyoutTypeButton");
    auto *value = fixture.window->findChild<QLineEdit *>("buyoutValueLineEdit");
    QVERIFY(!type->isEnabled());
    QVERIFY(!value->isEnabled());
}

// A number typed with no currency chosen is not dropped in silence: Enter
// says a currency is needed and leaves the number in the box; choosing the
// currency from its list then saves it.
void MainWindowTest::numberWithoutCurrencySaysSo()
{
    MainWindowFixture fixture;
    const ThreeRows r = threeRows(fixture);
    clickRow(fixture, r.rowA);
    auto *type = fixture.window->findChild<MenuChoiceButton *>("buyoutTypeButton");
    auto *currency = fixture.window->findChild<MenuChoiceButton *>("buyoutCurrencyButton");
    auto *value = fixture.window->findChild<QLineEdit *>("buyoutValueLineEdit");
    chooseEntry(type, Buyout::BUYOUT_TYPE_BUYOUT);
    // No currency was used yet: the button reads nothing, and shows no
    // entry of its menu, which has none for no currency.
    QCOMPARE(currency->shownEntry(), -1);
    QCOMPARE(currency->text(), QString());
    QCOMPARE(currency->findData(QString()), -1);
    QTest::keyClicks(value, "5");

    QTest::keyClick(value, Qt::Key_Return);
    QVERIFY(fixture.buyoutFixture.manager->get(*r.a).isNull());
    QCOMPARE(value->text(), "5");
    const QString status = statusText(fixture);
    QVERIFY2(status.contains("currency"), qPrintable(status));

    chooseEntry(currency, QString("alt"));
    const Buyout stored = fixture.buyoutFixture.manager->get(*r.a);
    QCOMPARE(stored.value, 5.0);
    QCOMPARE(stored.currency.type, Currency::CURRENCY_ORB_OF_ALTERATION);
}

// Choosing b/o (and a currency) on an unpriced row before typing a value is
// an ordinary first step: no notice, and a refresh delta for the row's tab
// does not undo the choice; typing and Enter then save the price once.
void MainWindowTest::typeChoiceSurvivesARefresh()
{
    MainWindowFixture fixture;
    const ThreeRows r = threeRows(fixture);
    clickRow(fixture, r.rowA);
    auto *type = fixture.window->findChild<MenuChoiceButton *>("buyoutTypeButton");
    auto *currency = fixture.window->findChild<MenuChoiceButton *>("buyoutCurrencyButton");
    auto *value = fixture.window->findChild<QLineEdit *>("buyoutValueLineEdit");
    chooseEntry(type, Buyout::BUYOUT_TYPE_BUYOUT);
    chooseEntry(currency, QString("chaos"));
    QVERIFY2(!statusText(fixture).contains("No price"), qPrintable(statusText(fixture)));

    fixture.itemsManager->onTabRefreshed(r.tab, threeRowsAgain(r));
    QCOMPARE(type->shownData().toInt(), int(Buyout::BUYOUT_TYPE_BUYOUT));
    QVERIFY(value->isEnabled());

    QSignalSpy changes(fixture.buyoutFixture.manager.get(), &BuyoutManager::buyoutsChanged);
    QTest::keyClicks(value, "5");
    QTest::keyClick(value, Qt::Key_Return);
    QCOMPARE(changes.count(), 1);
    const Buyout stored = fixture.buyoutFixture.manager->get(*r.a);
    QCOMPARE(stored.value, 5.0);
    QCOMPARE(stored.currency.type, Currency::CURRENCY_CHAOS_ORB);
}

void MainWindowTest::noPriceAndIgnoreStoreNoCurrencyAndNoAmount_data()
{
    QTest::addColumn<int>("type");
    QTest::newRow("No price") << int(Buyout::BUYOUT_TYPE_NO_PRICE);
    QTest::newRow("[Ignore]") << int(Buyout::BUYOUT_TYPE_IGNORE);
}

// Ruling 4 of #638: No price and [Ignore] are a type and nothing else. A row
// priced 5 chaos and then given one of them stores no currency and no
// amount (it stored the 5 chaos, unseen, and the Price column sorted the
// row by them), also when read from the database again; and a priced type
// chosen for it afterwards does not bring the 5 back.
void MainWindowTest::noPriceAndIgnoreStoreNoCurrencyAndNoAmount()
{
    QFETCH(int, type);
    MainWindowFixture fixture;
    const ThreeRows r = threeRows(fixture);
    auto &manager = *fixture.buyoutFixture.manager;
    QVERIFY(manager.set(*r.a, makeChaosBuyout(5.0)));
    clickRow(fixture, r.rowA);
    const PriceEditorControls editor(*fixture.window);
    QCOMPARE(editor.value->text(), QString("5"));

    chooseEntry(editor.type, type);

    for (const bool reloaded : {false, true}) {
        if (reloaded) {
            manager.reloadBuyouts();
        }
        const Buyout stored = manager.get(*r.a);
        QCOMPARE(int(stored.type), type);
        QCOMPARE(stored.value, 0.0);
        QVERIFY2(stored.currency.isNone(), qPrintable(stored.currency.asTag()));
        QVERIFY(stored.isValid());
    }
    // The row sorts where a row with no price does.
    const PriceColumn column(manager);
    QCOMPARE(column.sortKey(*r.a).number, column.sortKey(*r.b).number);
    QCOMPARE(column.sortKey(*r.a).second, column.sortKey(*r.b).second);

    chooseEntry(editor.type, Buyout::BUYOUT_TYPE_BUYOUT);
    QCOMPARE(editor.value->text(), QString());
    QVERIFY(editor.value->isEnabled());
    QCOMPARE(int(manager.get(*r.a).type), type);
}

// A No price stored with a currency and an amount, as versions before #638
// stored it, is read as before: shown as No price with nothing beside it,
// kept as it is until it is edited, and its amount no part of a price
// chosen for the row.
// #638: with a buyout of 150 chaos and a fixed price of 12 alch selected, a
// currency chosen wrote the type and amount of the row the box showed to
// both. Each row now keeps its type and its amount, whichever was clicked
// last, and the box shows no row's amount.
void MainWindowTest::currencyChoiceOverTwoPricedRowsKeepsEachAmount_data()
{
    QTest::addColumn<bool>("reversed");
    QTest::newRow("the buyout clicked first") << false;
    QTest::newRow("the fixed price clicked first") << true;
}

void MainWindowTest::currencyChoiceOverTwoPricedRowsKeepsEachAmount()
{
    QFETCH(bool, reversed);
    MainWindowFixture fixture;
    const ThreeRows r = threeRows(fixture);
    auto &manager = *fixture.buyoutFixture.manager;
    const QDateTime set = QDateTime::fromSecsSinceEpoch(1);
    QVERIFY(manager.set(*r.a, makeChaosBuyout(150.0)));
    QVERIFY(
        manager.set(*r.b, Buyout(12.0, Buyout::BUYOUT_TYPE_FIXED, Currency::fromTag("alch"), set)));
    clickRow(fixture, reversed ? r.rowB : r.rowA);
    clickRow(fixture, reversed ? r.rowA : r.rowB, Qt::ControlModifier);

    const PriceEditorControls editor(*fixture.window);
    QVERIFY(editor.currency->isEnabled());
    chooseEntry(editor.currency, QString("divine"));

    const Buyout a = manager.get(*r.a);
    QCOMPARE(a.value, 150.0);
    QCOMPARE(a.type, Buyout::BUYOUT_TYPE_BUYOUT);
    QCOMPARE(a.currency.type, Currency::CURRENCY_DIVINE_ORB);
    const Buyout b = manager.get(*r.b);
    QCOMPARE(b.value, 12.0);
    QCOMPARE(b.type, Buyout::BUYOUT_TYPE_FIXED);
    QCOMPARE(b.currency.type, Currency::CURRENCY_DIVINE_ORB);
    // The rows now agree in their currency, and in nothing else.
    QCOMPARE(editor.currency->shownData().toString(), QString("divine"));
    QCOMPARE(editor.type->shownEntry(), -1);
    QCOMPARE(editor.type->text(), QString("(mixed)"));
    QCOMPARE(shownValue(editor.value), QString("(mixed)"));
    QVERIFY(editor.value->isEnabled());
    // Both rows took it: the status line has nothing to say.
    const QString status = statusText(fixture);
    QVERIFY2(!status.contains("row(s)"), qPrintable(status));
}

// Ruling 3 of #638: an amount typed over a row at 5 chaos and a row with no
// price is the first row's new amount. The second has no type and no
// currency to go with it: it is left as it was, the status line says that
// one row was, and the log has a warning. What was typed stays in the box
// and goes again with the type and the currency chosen next, which price
// the second row too.
void MainWindowTest::aRowThatLacksAFieldIsSkippedAndSaid()
{
    MainWindowFixture fixture;
    const ThreeRows r = threeRows(fixture);
    auto &manager = *fixture.buyoutFixture.manager;
    QVERIFY(manager.set(*r.a, makeChaosBuyout(5.0)));
    clickRow(fixture, r.rowB);
    clickRow(fixture, r.rowA, Qt::ControlModifier);

    const PriceEditorControls editor(*fixture.window);
    QVERIFY(editor.value->isEnabled());
    QCOMPARE(shownValue(editor.value), QString("(mixed)"));
    QTest::keyClicks(editor.value, "7");
    QStringList warnings;
    {
        LogCapture log(spdlog::level::warn);
        QTest::keyClick(editor.value, Qt::Key_Return);
        warnings = LogCapture::withLevels(log.take());
    }

    QCOMPARE(manager.get(*r.a), makeChaosBuyout(7.0));
    QVERIFY(manager.get(*r.b).isNull());
    QString status = statusText(fixture);
    QVERIFY2(status.contains("Price saved for 1 row(s)"), qPrintable(status));
    QVERIFY2(status.contains("1 row(s) need a type, a currency or an amount that was not entered"),
             qPrintable(status));
    QCOMPARE(warnings.filter("[warning] A price edit left 1 row(s) as they were").size(), 1);
    QCOMPARE(editor.value->text(), QString("7"));

    chooseEntry(editor.type, Buyout::BUYOUT_TYPE_BUYOUT);
    QVERIFY(manager.get(*r.b).isNull());
    chooseEntry(editor.currency, QString("chaos"));
    QCOMPARE(manager.get(*r.a), makeChaosBuyout(7.0));
    QCOMPARE(manager.get(*r.b), makeChaosBuyout(7.0));
    status = statusText(fixture);
    QVERIFY2(!status.contains("need a type"), qPrintable(status));
}

// Ruling 2 of #638, in the window: an item whose note prices it, clicked
// last, is the current row, and is no part of what the editor shows. The
// editor shows the row beside it, enabled, and a price entered leaves the
// note's alone, which the status line says.
void MainWindowTest::aRowPricedInTheGameStaysOutOfWhatTheEditorShows()
{
    MainWindowFixture fixture;
    const ItemLocation tab = makeTestStashLocation("stash-three", "Three", 0);
    auto plain = makeMainWindowItem("three-a", "Alpha", "Sword", tab);
    auto noted = makeMainWindowItemWithNote("three-b", "Bravo", "Sword", tab, "~b/o 9 divine");
    fixture.itemsManager->onItemsRefreshed({plain, noted}, {tab}, false);
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    const QModelIndex bucket = findBucket(*tree->model(), tab.getHeader());
    tree->expand(bucket);
    auto &manager = *fixture.buyoutFixture.manager;
    QVERIFY(manager.set(*plain, makeChaosBuyout(5.0)));
    QVERIFY(!manager.effective(*noted).editable());

    clickRow(fixture, findItemRow(*tree->model(), bucket, "Alpha Sword"));
    clickRow(fixture, findItemRow(*tree->model(), bucket, "Bravo Sword"), Qt::ControlModifier);

    const PriceEditorControls editor(*fixture.window);
    QVERIFY(editor.type->isEnabled());
    QVERIFY(editor.value->isEnabled());
    QCOMPARE(editor.value->text(), QString("5"));
    QCOMPARE(editor.currency->shownData().toString(), QString("chaos"));

    typeAmount(editor.value, "7");
    QTest::keyClick(editor.value, Qt::Key_Return);
    QCOMPARE(manager.get(*plain), makeChaosBuyout(7.0));
    QCOMPARE(manager.effective(*noted).buyout.value, 9.0);
    const QString status = statusText(fixture);
    QVERIFY2(status.contains("1 row(s) are priced in the game"), qPrintable(status));
}

// An item moved to another tab is in both while a refresh has read only the
// tab it went to: the tab it left still lists it. With both rows selected,
// one showing its tab's 3 chaos and the other its tab's 9 chaos, a currency
// chosen gave the item the amount of whichever row came first. Two rows of
// one item are not priced together: neither is changed, whatever is entered,
// the status line says to refresh, and nothing stays entered.
void MainWindowTest::twoCopiesOfAMovedItemAreNotPricedByTheOrderOfTheRows_data()
{
    QTest::addColumn<bool>("reversed");
    QTest::newRow("the copy it left clicked first") << false;
    QTest::newRow("the copy it went to clicked first") << true;
}

void MainWindowTest::twoCopiesOfAMovedItemAreNotPricedByTheOrderOfTheRows()
{
    QFETCH(bool, reversed);
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    const ItemLocation from = makeTestStashLocation("stash-aaaa", "Alpha", 0);
    const ItemLocation to = makeTestStashLocation("stash-bbbb", "Beta", 1);
    const auto left = makeMainWindowItem("item-x", "Mover", "Sword", from);
    fixture.itemsManager->onItemsRefreshed({left,
                                            makeMainWindowItem("item-b", "Stayer", "Shield", to)},
                                           {from, to},
                                           false);
    auto &manager = *fixture.buyoutFixture.manager;
    QVERIFY(manager.setTab(from, makeChaosBuyout(3.0)));
    QVERIFY(manager.setTab(to, makeChaosBuyout(9.0)));

    // The refresh reads the tab the item went to, and not yet the other.
    fixture.itemsManager->onTabRefreshed(to,
                                         {makeMainWindowItem("item-x", "Mover", "Sword", to),
                                          makeMainWindowItem("item-b", "Stayer", "Shield", to)});
    auto *model = tree->model();
    const QModelIndex bucketFrom = findBucket(*model, from.getHeader());
    const QModelIndex bucketTo = findBucket(*model, to.getHeader());
    tree->expand(bucketFrom);
    tree->expand(bucketTo);
    const QModelIndex rowFrom = findItemRow(*model, bucketFrom, "Mover Sword");
    const QModelIndex rowTo = findItemRow(*model, bucketTo, "Mover Sword");
    QVERIFY(rowFrom.isValid());
    QVERIFY(rowTo.isValid());

    clickRow(fixture, reversed ? rowTo : rowFrom);
    clickRow(fixture, reversed ? rowFrom : rowTo, Qt::ControlModifier);
    QCOMPARE(tree->selectionModel()->selectedRows().size(), 2);
    const PriceEditorControls editor(*fixture.window);
    QCOMPARE(shownValue(editor.value), QString("(mixed)"));
    QCOMPARE(editor.currency->shownData().toString(), QString("chaos"));

    chooseEntry(editor.currency, QString("divine"));

    QVERIFY2(manager.get(*left).isNull(), qPrintable(manager.get(*left).asText()));
    QCOMPARE(manager.getTab(from), makeChaosBuyout(3.0));
    QCOMPARE(manager.getTab(to), makeChaosBuyout(9.0));
    const QString refusal = "2 row(s) are copies of one item shown in two places";
    QVERIFY2(statusText(fixture).contains(refusal), qPrintable(statusText(fixture)));
    QVERIFY2(statusText(fixture).contains("Refresh the tab or character the item left"),
             qPrintable(statusText(fixture)));
    QCOMPARE(shownValue(editor.value), QString("(mixed)"));
    QCOMPARE(editor.currency->shownData().toString(), QString("chaos"));

    // A whole price is no different: it would be one price, and the rows
    // are still two of one item.
    enterPrice(*fixture.window, Buyout::BUYOUT_TYPE_FIXED, "divine", "5");
    QVERIFY2(manager.get(*left).isNull(), qPrintable(manager.get(*left).asText()));
    QVERIFY2(statusText(fixture).contains(refusal), qPrintable(statusText(fixture)));
    QCOMPARE(editor.currency->shownData().toString(), QString("chaos"));
    QCOMPARE(editor.type->shownData().toInt(), int(Buyout::BUYOUT_TYPE_BUYOUT));
}

// The two rows of an item that is in two tabs are two targets. An amount
// typed with the row in one tab selected stayed in the box when the row in
// the other was clicked, because the editor took the two for the same
// target (they have one id), and Enter then wrote it there, in that tab's
// currency: 7, typed beside *Chaos Orb*, became a buyout of 7 divine. Going
// to the other row is now a change of rows like any other: what was typed
// is saved to the row it was typed for.
void MainWindowTest::whatIsTypedForOneCopyIsNotCarriedToTheOther()
{
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    const ItemLocation from = makeTestStashLocation("stash-aaaa", "Alpha", 0);
    const ItemLocation to = makeTestStashLocation("stash-bbbb", "Beta", 1);
    const auto left = makeMainWindowItem("item-x", "Mover", "Sword", from);
    fixture.itemsManager->onItemsRefreshed({left,
                                            makeMainWindowItem("item-b", "Stayer", "Shield", to)},
                                           {from, to},
                                           false);
    auto &manager = *fixture.buyoutFixture.manager;
    const Buyout divine(9.0,
                        Buyout::BUYOUT_TYPE_BUYOUT,
                        Currency::fromTag("divine"),
                        QDateTime::fromSecsSinceEpoch(1));
    QVERIFY(manager.setTab(from, makeChaosBuyout(3.0)));
    QVERIFY(manager.setTab(to, divine));
    fixture.itemsManager->onTabRefreshed(to,
                                         {makeMainWindowItem("item-x", "Mover", "Sword", to),
                                          makeMainWindowItem("item-b", "Stayer", "Shield", to)});
    auto *model = tree->model();
    const QModelIndex bucketFrom = findBucket(*model, from.getHeader());
    const QModelIndex bucketTo = findBucket(*model, to.getHeader());
    tree->expand(bucketFrom);
    tree->expand(bucketTo);
    const QModelIndex rowFrom = findItemRow(*model, bucketFrom, "Mover Sword");
    const QModelIndex rowTo = findItemRow(*model, bucketTo, "Mover Sword");
    QVERIFY(rowFrom.isValid());
    QVERIFY(rowTo.isValid());
    const PriceEditorControls editor(*fixture.window);

    clickRow(fixture, rowFrom);
    QCOMPARE(editor.currency->shownData().toString(), QString("chaos"));
    typeAmount(editor.value, "7");
    QVERIFY(manager.get(*left).isNull());

    clickRow(fixture, rowTo);
    QTest::keyClick(editor.value, Qt::Key_Return);

    QCOMPARE(manager.get(*left).asText(), QString("b/o 7 chaos"));
    QCOMPARE(manager.getTab(to), divine);
    // Nothing typed is left in the box: it shows the item's price.
    QCOMPARE(editor.value->text(), QString("7"));
    QCOMPARE(editor.currency->shownData().toString(), QString("chaos"));
}

// A price is being entered for the copy of an item in the tab it left,
// which has no price: a type, an amount, and the currency last used, chaos.
// A refresh then reads that tab, and the copy is gone. The item is still in
// the tab it went to, whose price is in divine, and the entry was written
// there, as 7 chaos, because the row resolved to any copy of the id. The
// row is gone: nothing is written, and the status line and the log say so.
void MainWindowTest::aPriceForACopyARefreshRemovedIsNotWrittenToTheOther()
{
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    const ItemLocation from = makeTestStashLocation("stash-aaaa", "Alpha", 0);
    const ItemLocation to = makeTestStashLocation("stash-bbbb", "Beta", 1);
    const auto left = makeMainWindowItem("item-x", "Mover", "Sword", from);
    const auto keeper = makeMainWindowItem("item-c", "Keeper", "Axe", from);
    fixture.itemsManager->onItemsRefreshed({left,
                                            keeper,
                                            makeMainWindowItem("item-b", "Stayer", "Shield", to)},
                                           {from, to},
                                           false);
    auto &manager = *fixture.buyoutFixture.manager;
    const Buyout divine(9.0,
                        Buyout::BUYOUT_TYPE_BUYOUT,
                        Currency::fromTag("divine"),
                        QDateTime::fromSecsSinceEpoch(1));
    QVERIFY(manager.set(*keeper, makeChaosBuyout(2.0)));
    QVERIFY(manager.setTab(to, divine));
    fixture.itemsManager->onTabRefreshed(to,
                                         {makeMainWindowItem("item-x", "Mover", "Sword", to),
                                          makeMainWindowItem("item-b", "Stayer", "Shield", to)});
    auto *model = tree->model();
    const QModelIndex bucketFrom = findBucket(*model, from.getHeader());
    tree->expand(bucketFrom);
    const QModelIndex rowKeeper = findItemRow(*model, bucketFrom, "Keeper Axe");
    const QModelIndex rowFrom = findItemRow(*model, bucketFrom, "Mover Sword");
    QVERIFY(rowKeeper.isValid());
    QVERIFY(rowFrom.isValid());
    const PriceEditorControls editor(*fixture.window);

    // Chaos is the currency last used, and the row that has none shows it.
    clickRow(fixture, rowKeeper);
    clickRow(fixture, rowFrom);
    QCOMPARE(editor.currency->shownData().toString(), QString("chaos"));
    chooseEntry(editor.type, Buyout::BUYOUT_TYPE_BUYOUT);
    typeAmount(editor.value, "7");
    QVERIFY(manager.get(*left).isNull());

    LogCapture log(spdlog::level::warn);
    fixture.itemsManager->onTabRefreshed(from,
                                         {makeMainWindowItem("item-c", "Keeper", "Axe", from)});

    QVERIFY2(manager.get(*left).isNull(), qPrintable(manager.get(*left).asText()));
    QCOMPARE(manager.getTab(to), divine);
    const QString status = statusText(fixture);
    QVERIFY2(status.contains("1 row(s)") && status.contains("no longer in that tab"),
             qPrintable(status));
    const QStringList warnings = LogCapture::withLevels(log.take());
    QCOMPARE(warnings.size(), 1);
    QVERIFY2(warnings.front().startsWith("[warning]") && warnings.front().contains("1 row(s)"),
             qPrintable(warnings.front()));
}

// An item moved between two children of a Map tab is listed twice under
// that one tab until the child it left is read again. Its two rows are two
// targets, as in two tabs: clicking the second finishes what was typed for
// the first, which is saved without Enter. Taken for one target, the amount
// stayed in the box, waiting.
void MainWindowTest::theRowsOfAnItemInTwoChildrenOfOneTabAreTwoTargets()
{
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    const ItemLocation maps = makeTestStashLocation("stash-mmmm", "Maps", 0);
    ItemLocation left = maps;
    left.setFetchId("child-left");
    ItemLocation went = maps;
    went.setFetchId("child-went");
    const auto in_left = makeMainWindowItem("item-x", "Mover", "Sword", left);
    fixture.itemsManager->onItemsRefreshed({in_left}, {maps}, false);
    auto &manager = *fixture.buyoutFixture.manager;
    QVERIFY(manager.setTab(maps, makeChaosBuyout(3.0)));
    fixture.itemsManager->onTabRefreshed(went,
                                         {makeMainWindowItem("item-x", "Mover", "Sword", went)});
    auto *model = tree->model();
    const QModelIndex bucket = findBucket(*model, maps.getHeader());
    tree->expand(bucket);
    QCOMPARE(model->rowCount(bucket), 2);
    const PriceEditorControls editor(*fixture.window);

    clickRow(fixture, model->index(0, 0, bucket));
    typeAmount(editor.value, "7");
    QVERIFY(manager.get(*in_left).isNull());
    clickRow(fixture, model->index(1, 0, bucket));

    QCOMPARE(manager.get(*in_left).asText(), QString("b/o 7 chaos"));
}

// Two rows at 1 chaos and 1.0000005 chaos show (mixed): they are two
// amounts. 1, entered to make them one, was not stored for the second row:
// the manager took a price within a millionth of the stored one for no
// change and answered that it was saved. The row was counted as taking the
// price, the entry was dropped, and the box still read (mixed).
void MainWindowTest::anAmountEnteredOverTwoNearlyEqualOnesIsStoredForBoth()
{
    MainWindowFixture fixture;
    const ThreeRows r = threeRows(fixture);
    auto &manager = *fixture.buyoutFixture.manager;
    QVERIFY(manager.set(*r.a, makeChaosBuyout(1.0)));
    QVERIFY(manager.set(*r.b, makeChaosBuyout(1.0000005)));
    clickRow(fixture, r.rowA);
    clickRow(fixture, r.rowB, Qt::ControlModifier);
    const PriceEditorControls editor(*fixture.window);
    QCOMPARE(shownValue(editor.value), QString("(mixed)"));

    typeAmount(editor.value, "1");
    QTest::keyClick(editor.value, Qt::Key_Return);

    QVERIFY2(manager.get(*r.a).value == 1.0, qPrintable(manager.get(*r.a).amountAsText()));
    QVERIFY2(manager.get(*r.b).value == 1.0, qPrintable(manager.get(*r.b).amountAsText()));
    QCOMPARE(shownValue(editor.value), QString("1"));
}

// The two buttons of the price editor are as wide as the widest text they
// may read needs, under each theme: an entry, that the selected rows differ
// (#638), the retired Current Offer (#568), the name of a currency that is
// no longer offered (#590). A button as wide as the text it reads now would
// change its width with the selection, and the editor with it. Judged
// against a plain button with a menu that reads the text, which Qt gives
// the width the style needs for it.
//
// With ACQ_TEST_SCREENSHOT_DIR set (BUILD.md) it saves what the editor looks
// like: closed, each menu open, and over rows that differ.
void MainWindowTest::priceButtonsHaveRoomForEveryText_data()
{
    QTest::addColumn<QString>("styleSheet");
    QTest::newRow("default") << QString();
    QTest::newRow("dark") << ":qdarkstyle/dark/darkstyle.qss";
    QTest::newRow("light") << ":qdarkstyle/light/lightstyle.qss";
}

void MainWindowTest::priceButtonsHaveRoomForEveryText()
{
    QFETCH(QString, styleSheet);
    initThemeResources();
    QString style;
    if (!styleSheet.isEmpty()) {
        QFile file(styleSheet);
        QVERIFY2(file.open(QFile::ReadOnly | QFile::Text), qPrintable(styleSheet));
        style = QString::fromUtf8(file.readAll());
    }
    qApp->setStyleSheet(style);
    const auto restore = qScopeGuard([] { qApp->setStyleSheet({}); });

    MainWindowFixture fixture;
    const QRect screen = fixture.window->screen()->availableGeometry();
    fixture.window->setGeometry(screen.x(), screen.y(), 760, 480);
    fixture.window->show();
    QVERIFY(QTest::qWaitForWindowExposed(fixture.window.get()));
    const ThreeRows r = threeRows(fixture);
    auto &manager = *fixture.buyoutFixture.manager;
    QVERIFY(manager.set(*r.a, makeChaosBuyout(5.0)));
    QVERIFY(manager.set(*r.b,
                        Buyout(12.0,
                               Buyout::BUYOUT_TYPE_FIXED,
                               Currency::fromTag("divine"),
                               QDateTime::fromSecsSinceEpoch(1))));
    clickRow(fixture, r.rowA);
    auto *panel = fixture.window->findChild<BuyoutPanel *>();
    QVERIFY(panel);
    const PriceEditorControls editor(*fixture.window);
    QCOMPARE(editor.type->text(), QString("Buyout"));
    QCOMPARE(editor.currency->text(), QString("Chaos Orb"));
    // The window is as wide as its layout asks at the least, where that is
    // more than the 760 pixels above. Qt holds a window to that when the
    // event loop next runs, and a theme changes what is asked as the window
    // is shown: until then the window can be narrower, the list's pane is
    // squeezed, and the editor's controls with it. Under a wide enough font
    // the themes ask for more than 760 pixels, now that the value box asks
    // for room for "(mixed)": the CI runner's is one, and the currency
    // button was 3 pixels short there. No user has the window so.
    fixture.window->resize(qMax(fixture.window->width(), fixture.window->minimumSizeHint().width()),
                           fixture.window->height());
    QVERIFY2(panel->width() >= panel->minimumSizeHint().width(),
             qPrintable(QString("the editor is %1 px wide, and asks for %2 at the least")
                            .arg(panel->width())
                            .arg(panel->minimumSizeHint().width())));

    const auto texts = [](const MenuChoiceButton *button, QStringList unlisted) {
        for (int entry = 0; entry < button->count(); ++entry) {
            unlisted.append(button->entryText(entry));
        }
        return unlisted;
    };
    const std::vector<std::pair<MenuChoiceButton *, QStringList>> buttons = {
        {editor.type, texts(editor.type, {"(mixed)", "Current Offer"})},
        {editor.currency,
         texts(editor.currency,
               {"(mixed)", "Cartographer's Chisel", "Perandus Coin", "Silver Coin"})},
    };
    // The width each button asks for: what its widest text needs, and
    // the same whatever it shows.
    std::map<MenuChoiceButton *, int> asked;
    for (const auto &[button, may_read] : buttons) {
        QPushButton plain(button->parentWidget());
        QMenu menu;
        plain.setMenu(&menu);
        int needed = 0;
        for (const QString &text : may_read) {
            plain.setText(text);
            needed = qMax(needed, plain.sizeHint().width());
            QVERIFY2(plain.sizeHint().width() <= button->width(),
                     qPrintable(QString("%1 is %2 px wide, and \"%3\" needs %4")
                                    .arg(button->objectName())
                                    .arg(button->width())
                                    .arg(text)
                                    .arg(plain.sizeHint().width())));
        }
        QCOMPARE(button->sizeHint().width(), needed);
        QCOMPARE(button->minimumSizeHint().width(), needed);
        asked[button] = needed;
    }

    saveTestScreenshot(*panel, "closed");
    saveTestScreenshot(*fixture.window, "window");
    for (MenuChoiceButton *button : {editor.type, editor.currency}) {
        button->showMenu();
        QVERIFY2(button->menu()->isVisible(), qPrintable(button->objectName()));
        // The menu is in the window's screen whole, and at least as wide
        // as its button.
        QVERIFY(screen.contains(button->menu()->geometry()));
        QVERIFY(button->menu()->width() >= button->width());
        saveTestScreenshot(*button->menu(), button == editor.type ? "type-menu" : "currency-menu");
        button->menu()->hide();
    }
    clickRow(fixture, r.rowB, Qt::ControlModifier);
    QCOMPARE(editor.type->text(), QString("(mixed)"));
    QCOMPARE(editor.currency->text(), QString("(mixed)"));
    QCOMPARE(editor.type->sizeHint().width(), asked.at(editor.type));
    QCOMPARE(editor.currency->sizeHint().width(), asked.at(editor.currency));
    saveTestScreenshot(*panel, "mixed");
    // The value box reads it whole too, in the little room a window this
    // narrow leaves it: it read "(mix".
    QCOMPARE(shownValue(editor.value), QString("(mixed)"));
    QCOMPARE(placeholderAsDrawn(*editor.value), QString("(mixed)"));

    // Nothing selected: the buttons read nothing, and are as wide.
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    QVERIFY(tree);
    tree->selectionModel()->clear();
    QCOMPARE(editor.type->text(), QString());
    QVERIFY(!editor.type->isEnabled());
    QCOMPARE(editor.type->sizeHint().width(), asked.at(editor.type));
    QCOMPARE(editor.currency->sizeHint().width(), asked.at(editor.currency));
    saveTestScreenshot(*panel, "nothing-selected");
}

void MainWindowTest::noPriceStoredWithAnAmountIsStillRead()
{
    MainWindowFixture fixture;
    const ThreeRows r = threeRows(fixture);
    auto &manager = *fixture.buyoutFixture.manager;
    Buyout old = makeChaosBuyout(5.0);
    old.type = Buyout::BUYOUT_TYPE_NO_PRICE;
    QVERIFY(manager.set(*r.a, old));
    manager.reloadBuyouts();
    QCOMPARE(manager.get(*r.a), old);
    QCOMPARE(manager.get(*r.a).value, 5.0);

    clickRow(fixture, r.rowA);
    const PriceEditorControls editor(*fixture.window);
    QCOMPARE(editor.type->shownData().toInt(), int(Buyout::BUYOUT_TYPE_NO_PRICE));
    QCOMPARE(editor.value->text(), QString());
    QVERIFY(!editor.value->isEnabled());
    QVERIFY(manager.effective(*r.a).isPostable());

    chooseEntry(editor.type, Buyout::BUYOUT_TYPE_BUYOUT);
    QCOMPARE(editor.value->text(), QString());
    QCOMPARE(manager.get(*r.a), old);
    // A first step, as on any row with no amount: nothing is said.
    QCOMPARE(fixture.window->statusBar()->currentMessage(), QString());
}

// #293 step 1 pin: what the window shows of a price, for each way a row
// comes by one: the tab header's suffix, and the price editor's value and
// whether it can be edited. Recorded from the code before the effective
// price was introduced.
void MainWindowTest::priceReadersInTheWindow()
{
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    auto *value = fixture.window->findChild<QLineEdit *>("buyoutValueLineEdit");
    auto *type = fixture.window->findChild<MenuChoiceButton *>("buyoutTypeButton");
    const ItemLocation named = makeTestStashLocation("stash-named", "~price 2 chaos", 0);
    const ItemLocation manual_tab = makeTestStashLocation("stash-manual", "Manual", 1);
    const ItemLocation plain = makeTestStashLocation("stash-plain", "Plain", 2);
    const auto in_named = makeMainWindowItem("w-in-named", "Named", "Sword", named);
    const auto in_manual = makeMainWindowItem("w-in-manual", "Inherits", "Sword", manual_tab);
    const auto noted = makeMainWindowItemWithNote("w-noted", "Noted", "Sword", plain, "~b/o 5 chaos");
    const auto own = makeMainWindowItem("w-own", "Own", "Sword", plain);
    const auto own_in_named = makeMainWindowItem("w-own-named", "Owned", "Sword", named);
    auto &manager = *fixture.buyoutFixture.manager;
    QVERIFY(manager.setTab(manual_tab, makeChaosBuyout(3.0)));
    const Items items{in_named, in_manual, noted, own, own_in_named};
    fixture.itemsManager->onItemsRefreshed(items, {named, manual_tab, plain}, false);
    QVERIFY(manager.set(*own, makeChaosBuyout(7.0)));
    QVERIFY(manager.set(*own_in_named, makeChaosBuyout(8.0)));
    fixture.itemsManager->onItemsRefreshed(items, {named, manual_tab, plain}, false);

    auto *model = tree->model();
    QCOMPARE(findBucket(*model, named.getHeader()).data().toString(),
             named.getHeader() + " [price 2 chaos]");
    QCOMPARE(findBucket(*model, manual_tab.getHeader()).data().toString(),
             manual_tab.getHeader() + " [b/o 3 chaos]");
    QCOMPARE(findBucket(*model, plain.getHeader()).data().toString(), plain.getHeader());

    const struct
    {
        const ItemLocation &tab;
        const char *row;
        const char *shown;
        bool editable;
    } rows[] = {// A tab's name prices it, but it may be given its own (#459).
                {named, "Named Sword", "2", true},
                {manual_tab, "Inherits Sword", "3", true},
                {plain, "Noted Sword", "5", false},
                {plain, "Own Sword", "7", true},
                // Its own price wins over its tab's name (#365).
                {named, "Owned Sword", "8", true}};
    for (const auto &row : rows) {
        selectRow(fixture, row.tab.getHeader(), row.row);
        QCOMPARE(value->text(), QString(row.shown));
        QCOMPARE(type->isEnabled(), row.editable);
    }
}

// #293 step 2: in the By-Item view, a tab's price reaches the items that
// show it as one change to the tab; the flat list re-sorts on it, under a
// Price sort and under a Date sort.
void MainWindowTest::byItemViewResortsOnTabPrice()
{
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    const ItemLocation tabA = makeTestStashLocation("stash-flat-a", "Flat A", 0);
    const ItemLocation tabB = makeTestStashLocation("stash-flat-b", "Flat B", 1);
    const auto alpha = makeMainWindowItem("flat-alpha", "Alpha", "Sword", tabA);
    const auto bravo = makeMainWindowItem("flat-bravo", "Bravo", "Sword", tabB);
    const auto charlie = makeMainWindowItem("flat-charlie", "Charlie", "Sword", tabA);
    fixture.itemsManager->onItemsRefreshed({alpha, bravo, charlie}, {tabA, tabB}, false);
    auto &manager = *fixture.buyoutFixture.manager;
    QVERIFY(manager.set(*alpha, makeChaosBuyout(5.0)));
    QVERIFY(manager.set(*charlie, makeChaosBuyout(9.0)));
    switchToByItemView(fixture);
    auto *model = tree->model();
    const QModelIndex flat = model->index(0, 0);

    // Price ascending: Bravo, unpriced, first.
    tree->header()->setSortIndicator(1, Qt::AscendingOrder);
    QCOMPARE(bucketItemNames(*model, flat),
             QStringList({"Bravo Sword", "Alpha Sword", "Charlie Sword"}));
    // Bravo's tab is priced at 7: Bravo moves between Alpha (5) and Charlie (9).
    QVERIFY(manager.setTab(tabB, makeChaosBuyout(7.0)));
    QCOMPARE(bucketItemNames(*model, flat),
             QStringList({"Alpha Sword", "Bravo Sword", "Charlie Sword"}));

    // Date descending: the tab price's date (1000 s) is the latest of the
    // three (the items' prices are dated 1 s); then the tab price goes and
    // Bravo, now undated, sorts last.
    // (A new value: a price equal but for its date is not a change.)
    QVERIFY(manager.setTab(tabB,
                           Buyout(8.0,
                                  Buyout::BUYOUT_TYPE_BUYOUT,
                                  Currency::CURRENCY_CHAOS_ORB,
                                  QDateTime::fromSecsSinceEpoch(1000))));
    tree->header()->setSortIndicator(2, Qt::DescendingOrder);
    QCOMPARE(bucketItemNames(*model, flat).front(), QString("Bravo Sword"));
    QVERIFY(manager.setTab(tabB, Buyout()));
    QCOMPARE(bucketItemNames(*model, flat).back(), QString("Bravo Sword"));
}

// #282: selecting a tab header after an item stops the item's pending
// details update, which would otherwise replace the header's details.
void MainWindowTest::headerSelectionSurvivesItemDetailsTimer()
{
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    auto *nameLabel = fixture.window->findChild<QLabel *>("nameLabel");
    QVERIFY(tree);
    QVERIFY(nameLabel);

    const ItemLocation tab = makeTestStashLocation("stash-head", "Head", 0);
    Items items;
    items.push_back(makeMainWindowItem("head-item", "Head", "Sword", tab));
    fixture.itemsManager->onItemsRefreshed(items, {tab}, false);

    const QModelIndex bucket = findBucket(*tree->model(), tab.getHeader());
    const QModelIndex row = findItemRow(*tree->model(), bucket, "Head Sword");
    QVERIFY(row.isValid());
    tree->selectionModel()->setCurrentIndex(row,
                                            QItemSelectionModel::ClearAndSelect
                                                | QItemSelectionModel::Rows);
    tree->selectionModel()->setCurrentIndex(bucket,
                                            QItemSelectionModel::ClearAndSelect
                                                | QItemSelectionModel::Rows);
    QCOMPARE(nameLabel->text(), tab.getHeader());

    // Past the details pane's timer, were it running.
    settleEvents();
    QCOMPARE(nameLabel->text(), tab.getHeader());
}

// #282: Check Selected and Uncheck Selected on the By-Item header row store
// nothing — the row has no tab, so there is no id to store a flag under.
void MainWindowTest::byItemHeaderSelectionWritesNoRefreshState()
{
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    QVERIFY(tree);

    const ItemLocation tab = makeTestStashLocation("stash-flat", "Flat", 0);
    Items items;
    items.push_back(makeMainWindowItem("flat-item", "Flat", "Sword", tab));
    fixture.itemsManager->onItemsRefreshed(items, {tab}, false);
    switchToByItemView(fixture);

    const QModelIndex header = tree->model()->index(0, 0);
    QCOMPARE(header.data().toString(), "All Items");
    tree->selectionModel()->setCurrentIndex(header,
                                            QItemSelectionModel::ClearAndSelect
                                                | QItemSelectionModel::Rows);

    fixture.window->onUncheckSelected();
    QVERIFY(fixture.buyoutFixture.manager->getRefreshChecked(ItemLocation()));
    QVERIFY(fixture.buyoutFixture.manager->getRefreshChecked(tab));
}

// #282: Refresh Selected sends only real tabs, and starts no update when
// none is selected. An update with nothing to fetch would otherwise run to
// a clean completed refresh, which is what an automatic shop submission
// waits for.
void MainWindowTest::refreshSelectedWithoutTabsStartsNoUpdate()
{
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    QVERIFY(tree);

    const ItemLocation tab = makeTestStashLocation("stash-flat", "Flat", 0);
    Items items;
    items.push_back(makeMainWindowItem("flat-item", "Flat", "Sword", tab));
    fixture.itemsManager->onItemsRefreshed(items, {tab}, false);
    switchToByItemView(fixture);

    std::vector<std::vector<ItemLocation>> updates;
    QObject::connect(fixture.itemsManager.get(),
                     &ItemsManager::updateSignal,
                     fixture.itemsManager.get(),
                     [&updates](TabSelection, const std::vector<ItemLocation> &tabs) {
                         updates.push_back(tabs);
                     });

    // Nothing selected.
    tree->selectionModel()->clearSelection();
    fixture.window->onRefreshSelected();
    QCOMPARE(updates.size(), size_t(0));

    // Only the By-Item header, which names no tab.
    const QModelIndex header = tree->model()->index(0, 0);
    tree->selectionModel()->setCurrentIndex(header,
                                            QItemSelectionModel::ClearAndSelect
                                                | QItemSelectionModel::Rows);
    fixture.window->onRefreshSelected();
    QCOMPARE(updates.size(), size_t(0));

    // The header and an item: the item's tab alone is sent.
    const QModelIndex item = tree->model()->index(0, 0, header);
    tree->selectionModel()->select(item, QItemSelectionModel::Select | QItemSelectionModel::Rows);
    fixture.window->onRefreshSelected();
    QCOMPARE(updates.size(), size_t(1));
    QCOMPARE(updates.front().size(), size_t(1));
    QCOMPARE(updates.front().front().id(), tab.id());
}

static QStringList selectedNames(const QTreeView &tree)
{
    QStringList names;
    for (const QModelIndex &row : tree.selectionModel()->selectedRows()) {
        names.append(row.data().toString());
    }
    names.sort();
    return names;
}

// #282: a delta that replaces the rows of a tab holding several selected
// items keeps every one of them selected, not just the current item, so
// the next price edit still applies to the whole selection.
void MainWindowTest::multiSelectionSurvivesDeltaToItsTab()
{
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    QVERIFY(tree);

    const ItemLocation tabA = makeTestStashLocation("stash-aaaa", "Alpha", 0);
    Items items;
    items.push_back(makeMainWindowItem("item-a1", "First", "Sword", tabA));
    items.push_back(makeMainWindowItem("item-a2", "Second", "Sword", tabA));
    items.push_back(makeMainWindowItem("item-a3", "Third", "Sword", tabA));
    fixture.itemsManager->onItemsRefreshed(items, {tabA}, false);

    auto *model = tree->model();
    const QModelIndex bucketA = findBucket(*model, tabA.getHeader());
    QVERIFY(bucketA.isValid());
    tree->expand(bucketA);
    tree->selectionModel()->setCurrentIndex(findItemRow(*model, bucketA, "First Sword"),
                                            QItemSelectionModel::ClearAndSelect
                                                | QItemSelectionModel::Rows);
    tree->selectionModel()->select(findItemRow(*model, bucketA, "Second Sword"),
                                   QItemSelectionModel::Select | QItemSelectionModel::Rows);
    QCOMPARE(selectedNames(*tree), QStringList({"First Sword", "Second Sword"}));

    QSignalSpy resets(model, &QAbstractItemModel::modelReset);
    fixture.itemsManager->onTabRefreshed(tabA,
                                         {makeMainWindowItem("item-a1", "First", "Sword", tabA),
                                          makeMainWindowItem("item-a2", "Second", "Sword", tabA),
                                          makeMainWindowItem("item-a3", "Third", "Sword", tabA)});
    QCOMPARE(resets.count(), 0);
    QCOMPARE(selectedNames(*tree), QStringList({"First Sword", "Second Sword"}));
    QCOMPARE(tree->selectionModel()->currentIndex().data().toString(), "First Sword");
}

// #282: the current item in one tab and another selected item in a second
// tab both stay selected whichever tab a delta replaces.
void MainWindowTest::multiSelectionAcrossTabsSurvivesDeltas()
{
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    QVERIFY(tree);

    const ItemLocation tabA = makeTestStashLocation("stash-aaaa", "Alpha", 0);
    const ItemLocation tabB = makeTestStashLocation("stash-bbbb", "Beta", 1);
    Items items;
    items.push_back(makeMainWindowItem("item-a1", "First", "Sword", tabA));
    items.push_back(makeMainWindowItem("item-b1", "Other", "Shield", tabB));
    fixture.itemsManager->onItemsRefreshed(items, {tabA, tabB}, false);

    auto *model = tree->model();
    const QModelIndex bucketA = findBucket(*model, tabA.getHeader());
    const QModelIndex bucketB = findBucket(*model, tabB.getHeader());
    QVERIFY(bucketA.isValid());
    QVERIFY(bucketB.isValid());
    tree->expand(bucketA);
    tree->expand(bucketB);
    tree->selectionModel()->setCurrentIndex(findItemRow(*model, bucketA, "First Sword"),
                                            QItemSelectionModel::ClearAndSelect
                                                | QItemSelectionModel::Rows);
    tree->selectionModel()->select(findItemRow(*model, bucketB, "Other Shield"),
                                   QItemSelectionModel::Select | QItemSelectionModel::Rows);
    const QStringList both({"First Sword", "Other Shield"});
    QCOMPARE(selectedNames(*tree), both);

    QSignalSpy resets(model, &QAbstractItemModel::modelReset);
    // The other tab's rows are replaced.
    fixture.itemsManager->onTabRefreshed(tabB,
                                         {makeMainWindowItem("item-b1", "Other", "Shield", tabB)});
    QCOMPARE(selectedNames(*tree), both);
    // The current item's rows are replaced.
    fixture.itemsManager->onTabRefreshed(tabA,
                                         {makeMainWindowItem("item-a1", "First", "Sword", tabA)});
    QCOMPARE(selectedNames(*tree), both);
    QCOMPARE(tree->selectionModel()->currentIndex().data().toString(), "First Sword");
    QCOMPARE(resets.count(), 0);
}

// #282: a selected tab header stays selected with the items when a delta
// replaces the current item's row.
void MainWindowTest::multiSelectionKeepsSelectedHeaders()
{
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    QVERIFY(tree);

    const ItemLocation tabA = makeTestStashLocation("stash-aaaa", "Alpha", 0);
    const ItemLocation tabB = makeTestStashLocation("stash-bbbb", "Beta", 1);
    Items items;
    items.push_back(makeMainWindowItem("item-a1", "First", "Sword", tabA));
    items.push_back(makeMainWindowItem("item-b1", "Other", "Shield", tabB));
    fixture.itemsManager->onItemsRefreshed(items, {tabA, tabB}, false);

    auto *model = tree->model();
    const QModelIndex bucketA = findBucket(*model, tabA.getHeader());
    const QModelIndex bucketB = findBucket(*model, tabB.getHeader());
    tree->expand(bucketA);
    tree->selectionModel()->setCurrentIndex(findItemRow(*model, bucketA, "First Sword"),
                                            QItemSelectionModel::ClearAndSelect
                                                | QItemSelectionModel::Rows);
    tree->selectionModel()->select(bucketB, QItemSelectionModel::Select | QItemSelectionModel::Rows);
    const QStringList selected = selectedNames(*tree);
    QCOMPARE(selected.size(), 2);

    // The current item's row is replaced: the view's selection is cleared
    // and rebuilt around the re-adopted item.
    fixture.itemsManager->onTabRefreshed(tabA,
                                         {makeMainWindowItem("item-a1", "First", "Sword", tabA)});
    QCOMPARE(selectedNames(*tree), selected);
}

// #282: a selected item other than the current one that leaves its tab — here
// it moves to another tab — loses its selection, whichever of the two tabs'
// deltas arrives first. The current item and its selection stay.
void MainWindowTest::moverLosesSelectionWhicheverDeltaComesFirst_data()
{
    QTest::addColumn<bool>("newTabFirst");
    QTest::newRow("old tab first") << false;
    QTest::newRow("new tab first") << true;
}

void MainWindowTest::moverLosesSelectionWhicheverDeltaComesFirst()
{
    QFETCH(bool, newTabFirst);
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    QVERIFY(tree);

    const ItemLocation tabA = makeTestStashLocation("stash-aaaa", "Alpha", 0);
    const ItemLocation tabB = makeTestStashLocation("stash-bbbb", "Beta", 1);
    const ItemLocation tabC = makeTestStashLocation("stash-cccc", "Gamma", 2);
    Items items;
    items.push_back(makeMainWindowItem("item-a1", "First", "Sword", tabA));
    items.push_back(makeMainWindowItem("item-m", "Mover", "Shield", tabB));
    fixture.itemsManager->onItemsRefreshed(items, {tabA, tabB, tabC}, false);

    auto *model = tree->model();
    const QModelIndex bucketA = findBucket(*model, tabA.getHeader());
    const QModelIndex bucketB = findBucket(*model, tabB.getHeader());
    tree->expand(bucketA);
    tree->expand(bucketB);
    tree->expand(findBucket(*model, tabC.getHeader()));
    tree->selectionModel()->setCurrentIndex(findItemRow(*model, bucketA, "First Sword"),
                                            QItemSelectionModel::ClearAndSelect
                                                | QItemSelectionModel::Rows);
    tree->selectionModel()->select(findItemRow(*model, bucketB, "Mover Shield"),
                                   QItemSelectionModel::Select | QItemSelectionModel::Rows);
    QCOMPARE(selectedNames(*tree), QStringList({"First Sword", "Mover Shield"}));

    QSignalSpy resets(model, &QAbstractItemModel::modelReset);
    const auto leaveOldTab = [&] { fixture.itemsManager->onTabRefreshed(tabB, {}); };
    const auto arriveInNewTab = [&] {
        fixture.itemsManager
            ->onTabRefreshed(tabC, {makeMainWindowItem("item-m", "Mover", "Shield", tabC)});
    };
    if (newTabFirst) {
        arriveInNewTab();
        leaveOldTab();
    } else {
        leaveOldTab();
        arriveInNewTab();
    }

    QCOMPARE(resets.count(), 0);
    QCOMPARE(selectedNames(*tree), QStringList({"First Sword"}));
    QCOMPARE(tree->selectionModel()->currentIndex().data().toString(), "First Sword");
}

// #282: the current item that moves to another tab is re-adopted as the current
// row and stays selected, whichever tab's delta arrives first, and the
// re-adoption leaves the rest of the selection as it was.
void MainWindowTest::currentMoverFollowsWithoutCollapsingSelection_data()
{
    QTest::addColumn<bool>("newTabFirst");
    QTest::newRow("old tab first") << false;
    QTest::newRow("new tab first") << true;
}

void MainWindowTest::currentMoverFollowsWithoutCollapsingSelection()
{
    QFETCH(bool, newTabFirst);
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    QVERIFY(tree);

    const ItemLocation tabA = makeTestStashLocation("stash-aaaa", "Alpha", 0);
    const ItemLocation tabB = makeTestStashLocation("stash-bbbb", "Beta", 1);
    const ItemLocation tabC = makeTestStashLocation("stash-cccc", "Gamma", 2);
    Items items;
    items.push_back(makeMainWindowItem("item-a1", "First", "Sword", tabA));
    items.push_back(makeMainWindowItem("item-m", "Mover", "Shield", tabB));
    fixture.itemsManager->onItemsRefreshed(items, {tabA, tabB, tabC}, false);

    auto *model = tree->model();
    const QModelIndex bucketA = findBucket(*model, tabA.getHeader());
    const QModelIndex bucketB = findBucket(*model, tabB.getHeader());
    tree->expand(bucketA);
    tree->expand(bucketB);
    tree->expand(findBucket(*model, tabC.getHeader()));
    tree->selectionModel()->setCurrentIndex(findItemRow(*model, bucketB, "Mover Shield"),
                                            QItemSelectionModel::ClearAndSelect
                                                | QItemSelectionModel::Rows);
    tree->selectionModel()->select(findItemRow(*model, bucketA, "First Sword"),
                                   QItemSelectionModel::Select | QItemSelectionModel::Rows);

    QSignalSpy resets(model, &QAbstractItemModel::modelReset);
    const auto leaveOldTab = [&] { fixture.itemsManager->onTabRefreshed(tabB, {}); };
    const auto arriveInNewTab = [&] {
        fixture.itemsManager
            ->onTabRefreshed(tabC, {makeMainWindowItem("item-m", "Mover", "Shield", tabC)});
    };
    if (newTabFirst) {
        arriveInNewTab();
        leaveOldTab();
    } else {
        leaveOldTab();
        arriveInNewTab();
    }

    QCOMPARE(resets.count(), 0);
    QCOMPARE(selectedNames(*tree), QStringList({"First Sword", "Mover Shield"}));
    const QModelIndex current = tree->selectionModel()->currentIndex();
    QCOMPARE(current.data().toString(), "Mover Shield");
    QCOMPARE(current.parent(), findBucket(*model, tabC.getHeader()));
}

// #282: a click on empty space clears the selection, and a later delta does not
// bring back a selected item that moved tabs in between.
void MainWindowTest::emptySpaceClickIsNotUndoneByALaterDelta()
{
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    QVERIFY(tree);

    const ItemLocation tabA = makeTestStashLocation("stash-aaaa", "Alpha", 0);
    const ItemLocation tabB = makeTestStashLocation("stash-bbbb", "Beta", 1);
    Items items;
    items.push_back(makeMainWindowItem("item-a1", "First", "Sword", tabA));
    items.push_back(makeMainWindowItem("item-m", "Mover", "Shield", tabB));
    fixture.itemsManager->onItemsRefreshed(items, {tabA, tabB}, false);

    auto *model = tree->model();
    const QModelIndex bucketA = findBucket(*model, tabA.getHeader());
    const QModelIndex bucketB = findBucket(*model, tabB.getHeader());
    tree->expand(bucketA);
    tree->expand(bucketB);
    tree->selectionModel()->setCurrentIndex(findItemRow(*model, bucketA, "First Sword"),
                                            QItemSelectionModel::ClearAndSelect
                                                | QItemSelectionModel::Rows);
    tree->selectionModel()->select(findItemRow(*model, bucketB, "Mover Shield"),
                                   QItemSelectionModel::Select | QItemSelectionModel::Rows);

    // The mover leaves Beta.
    fixture.itemsManager->onTabRefreshed(tabB, {});
    QCOMPARE(selectedNames(*tree), QStringList({"First Sword"}));

    // The user clicks empty space below the rows.
    fixture.window->show();
    QVERIFY(QTest::qWaitForWindowExposed(fixture.window.get()));
    QTest::mouseClick(tree->viewport(),
                      Qt::LeftButton,
                      Qt::NoModifier,
                      QPoint(10, tree->viewport()->height() - 5));
    QCOMPARE(selectedNames(*tree), QStringList());

    // The mover arrives in Alpha, whose delta also replaces the current
    // item: nothing comes back selected.
    fixture.itemsManager->onTabRefreshed(tabA,
                                         {makeMainWindowItem("item-a1", "First", "Sword", tabA),
                                          makeMainWindowItem("item-m", "Mover", "Shield", tabA)});
    QCOMPARE(selectedNames(*tree), QStringList());
}

// A user selection overwrites the intent at any time (D3), here for input made
// while the current item is away (removed by one delta, not yet shown again by
// another). Focus entering the tree makes its first row current, which is a
// selection: the intent is dropped and the item is not re-adopted. A click on
// empty space while the tree already has focus changes neither the selection
// nor the current row, so it cannot be told from no input at all: the intent
// survives and the item is re-adopted (recorded, not a defect).
void MainWindowTest::userInputWhileCurrentItemIsAway_data()
{
    QTest::addColumn<QString>("input");
    QTest::addColumn<bool>("readopted");
    QTest::newRow("focus enters the tree") << "focusIn" << false;
    QTest::newRow("click on empty space, tree focused") << "emptyClick" << true;
}

void MainWindowTest::userInputWhileCurrentItemIsAway()
{
    QFETCH(QString, input);
    QFETCH(bool, readopted);
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    auto *name = findNameFilter(*fixture.window);
    QVERIFY(tree && name);

    const ItemLocation tabA = makeTestStashLocation("stash-aaaa", "Alpha", 0);
    const ItemLocation tabB = makeTestStashLocation("stash-bbbb", "Beta", 1);
    Items items;
    items.push_back(makeMainWindowItem("item-m", "Mover", "Shield", tabA));
    items.push_back(makeMainWindowItem("item-b1", "Other", "Sword", tabB));
    fixture.itemsManager->onItemsRefreshed(items, {tabA, tabB}, false);

    auto *model = tree->model();
    tree->expand(findBucket(*model, tabA.getHeader()));
    tree->expand(findBucket(*model, tabB.getHeader()));
    fixture.window->show();
    QVERIFY(QTest::qWaitForWindowActive(fixture.window.get()));
    tree->setFocus();
    QTRY_VERIFY(tree->hasFocus());
    tree->selectionModel()
        ->setCurrentIndex(findItemRow(*model, findBucket(*model, tabA.getHeader()), "Mover Shield"),
                          QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    if (input == "focusIn") {
        name->setFocus(); // focus leaves the tree before the item does
        QTRY_VERIFY(!tree->hasFocus());
    }

    // The current item leaves its tab.
    fixture.itemsManager->onTabRefreshed(tabA, {});
    QVERIFY(!tree->selectionModel()->currentIndex().isValid());

    if (input == "focusIn") {
        tree->setFocus();
        QTRY_VERIFY(tree->hasFocus());
        QVERIFY(tree->selectionModel()->currentIndex().isValid());
    } else {
        QTest::mouseClick(tree->viewport(),
                          Qt::LeftButton,
                          Qt::NoModifier,
                          QPoint(10, tree->viewport()->height() - 5));
    }

    // The item arrives in Beta.
    fixture.itemsManager->onTabRefreshed(tabB,
                                         {makeMainWindowItem("item-m", "Mover", "Shield", tabB),
                                          makeMainWindowItem("item-b1", "Other", "Sword", tabB)});
    const bool moverCurrent = (tree->selectionModel()->currentIndex().data().toString()
                               == "Mover Shield");
    QCOMPARE(moverCurrent, readopted);
}

// #282: a re-adopted current row is selected only if it was selected when it
// last left. Refresh 1 re-adopts it unselected; the user then selects it; in
// refresh 2 a filter removes it and brings it back, and it must come back
// selected.
void MainWindowTest::readoptionUsesSelectionAtTheLatestLapse()
{
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    auto *name = findNameFilter(*fixture.window);
    QVERIFY(tree && name);

    const ItemLocation tabA = makeTestStashLocation("stash-aaaa", "Alpha", 0);
    const ItemLocation tabB = makeTestStashLocation("stash-bbbb", "Beta", 1);
    Items items;
    items.push_back(makeMainWindowItem("item-a1", "First", "Sword", tabA));
    items.push_back(makeMainWindowItem("item-b1", "Other", "Shield", tabB));
    fixture.itemsManager->onItemsRefreshed(items, {tabA, tabB}, false);

    auto *model = tree->model();
    tree->expand(findBucket(*model, tabA.getHeader()));
    const QModelIndex first = findItemRow(*model,
                                          findBucket(*model, tabA.getHeader()),
                                          "First Sword");
    tree->selectionModel()->setCurrentIndex(first,
                                            QItemSelectionModel::ClearAndSelect
                                                | QItemSelectionModel::Rows);
    tree->selectionModel()->select(first, QItemSelectionModel::Toggle | QItemSelectionModel::Rows);
    QCOMPARE(selectedNames(*tree), QStringList());

    // Refresh 1 replaces the unselected current row: re-adopted, unselected.
    fixture.itemsManager->onTabRefreshed(tabA,
                                         {makeMainWindowItem("item-a1", "First", "Sword", tabA)});
    fixture.window->onRefreshFinished(RefreshOutcome{CompletedRefresh{}});
    QCOMPARE(tree->selectionModel()->currentIndex().data().toString(), "First Sword");
    QCOMPARE(selectedNames(*tree), QStringList());

    // The user selects the current row (no current-row change).
    tree->selectionModel()->select(tree->selectionModel()->currentIndex(),
                                   QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    QCOMPARE(selectedNames(*tree), QStringList({"First Sword"}));

    // Refresh 2 opens; the user filters the row out and back in.
    fixture.itemsManager->onTabRefreshed(tabB,
                                         {makeMainWindowItem("item-b1", "Other", "Shield", tabB)});
    name->setFocus();
    QTest::keyClicks(name, "Other");
    fixture.window->onSearchFormChange();
    QVERIFY(!findItemRow(*tree->model(), findBucket(*tree->model(), tabA.getHeader()), "First Sword")
                 .isValid());
    name->clear();
    fixture.window->onSearchFormChange();

    QCOMPARE(tree->selectionModel()->currentIndex().data().toString(), "First Sword");
    QCOMPARE(selectedNames(*tree), QStringList({"First Sword"}));
}

// #282, By-Item: a selected item that moves tabs loses its selection even when
// the delta for its new tab arrives first and both objects sit in the flat list
// for a moment. The restore matches by stable id and tab, not by id alone.
void MainWindowTest::byItemMoverArrivingFirstLosesSelection()
{
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    QVERIFY(tree);

    const ItemLocation tabA = makeTestStashLocation("stash-aaaa", "Alpha", 0);
    const ItemLocation tabB = makeTestStashLocation("stash-bbbb", "Beta", 1);
    const ItemLocation tabC = makeTestStashLocation("stash-cccc", "Gamma", 2);
    Items items;
    items.push_back(makeMainWindowItem("item-a1", "First", "Sword", tabA));
    items.push_back(makeMainWindowItem("item-m", "Mover", "Shield", tabB));
    fixture.itemsManager->onItemsRefreshed(items, {tabA, tabB, tabC}, false);
    switchToByItemView(fixture);

    auto *model = tree->model();
    const QModelIndex header = model->index(0, 0);
    tree->selectionModel()->setCurrentIndex(findItemRow(*model, header, "First Sword"),
                                            QItemSelectionModel::ClearAndSelect
                                                | QItemSelectionModel::Rows);
    tree->selectionModel()->select(findItemRow(*model, header, "Mover Shield"),
                                   QItemSelectionModel::Select | QItemSelectionModel::Rows);

    fixture.itemsManager->onTabRefreshed(tabC,
                                         {makeMainWindowItem("item-m", "Mover", "Shield", tabC)});
    fixture.itemsManager->onTabRefreshed(tabB, {});
    QCOMPARE(selectedNames(*tree), QStringList({"First Sword"}));
}

// #282: a delta to another tab does not select a current row the user had
// deselected.
void MainWindowTest::deltaElsewhereLeavesUnselectedCurrentRowUnselected()
{
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    QVERIFY(tree);

    const ItemLocation tabA = makeTestStashLocation("stash-aaaa", "Alpha", 0);
    const ItemLocation tabB = makeTestStashLocation("stash-bbbb", "Beta", 1);
    Items items;
    items.push_back(makeMainWindowItem("item-a1", "First", "Sword", tabA));
    items.push_back(makeMainWindowItem("item-b1", "Other", "Shield", tabB));
    fixture.itemsManager->onItemsRefreshed(items, {tabA, tabB}, false);

    auto *model = tree->model();
    const QModelIndex bucketA = findBucket(*model, tabA.getHeader());
    const QModelIndex bucketB = findBucket(*model, tabB.getHeader());
    tree->expand(bucketA);
    tree->expand(bucketB);
    const QModelIndex first = findItemRow(*model, bucketA, "First Sword");
    tree->selectionModel()->setCurrentIndex(first,
                                            QItemSelectionModel::ClearAndSelect
                                                | QItemSelectionModel::Rows);
    tree->selectionModel()->select(findItemRow(*model, bucketB, "Other Shield"),
                                   QItemSelectionModel::Select | QItemSelectionModel::Rows);
    tree->selectionModel()->select(first, QItemSelectionModel::Deselect | QItemSelectionModel::Rows);
    QCOMPARE(selectedNames(*tree), QStringList({"Other Shield"}));

    fixture.itemsManager->onTabRefreshed(tabB,
                                         {makeMainWindowItem("item-b1", "Other", "Shield", tabB)});
    QCOMPARE(tree->selectionModel()->currentIndex().data().toString(), "First Sword");
    QCOMPARE(selectedNames(*tree), QStringList({"Other Shield"}));
}

// M3 D3: carrying the selection through a delta to one tab reads no row
// selected in another tab (rows read and walked, counted by the probe).
// The selection's range list is still scanned once, which this count
// does not see: QItemSelectionModel keeps only that list.
void MainWindowTest::deltaWorkIgnoresSelectionInOtherTabs()
{
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    QVERIFY(tree);

    const ItemLocation tabA = makeTestStashLocation("stash-aaaa", "Alpha", 0);
    const ItemLocation tabB = makeTestStashLocation("stash-bbbb", "Beta", 1);
    constexpr int kOther = 40;
    Items items;
    items.push_back(makeMainWindowItem("item-a1", "First", "Sword", tabA));
    for (int n = 0; n < kOther; ++n) {
        items.push_back(makeMainWindowItem(QString("item-b%1").arg(n),
                                           QString("Other %1").arg(n, 2, 10, QChar('0')),
                                           "Shield",
                                           tabB));
    }
    fixture.itemsManager->onItemsRefreshed(items, {tabA, tabB}, false);

    auto *model = tree->model();
    const QModelIndex bucketA = findBucket(*model, tabA.getHeader());
    const QModelIndex bucketB = findBucket(*model, tabB.getHeader());
    tree->expand(bucketA);
    tree->expand(bucketB);
    QCOMPARE(model->rowCount(bucketB), kOther);
    tree->selectionModel()->setCurrentIndex(model->index(0, 0, bucketB),
                                            QItemSelectionModel::ClearAndSelect
                                                | QItemSelectionModel::Rows);
    tree->selectionModel()->select(QItemSelection(model->index(0, 0, bucketB),
                                                  model->index(kOther - 1, 0, bucketB)),
                                   QItemSelectionModel::Select | QItemSelectionModel::Rows);
    QCOMPARE(tree->selectionModel()->selectedRows().size(), kOther);

    auto &probes = ModelProbes::instance();
    probes.reset();
    probes.enabled = true;
    fixture.itemsManager->onTabRefreshed(tabA,
                                         {makeMainWindowItem("item-a1", "First", "Sword", tabA)});
    probes.enabled = false;

    QCOMPARE(tree->selectionModel()->selectedRows().size(), kOther);
    // Alpha holds one row; Beta's selected rows are not examined.
    QVERIFY2(probes.selection_restore_steps <= 2,
             qPrintable(QString::number(probes.selection_restore_steps)));
    probes.reset();
}

// #282 in By-Item: a delta replacing the selected rows keeps every one of
// them selected in the flat list.
void MainWindowTest::byItemMultiSelectionSurvivesDelta()
{
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    QVERIFY(tree);

    const ItemLocation tabA = makeTestStashLocation("stash-aaaa", "Alpha", 0);
    Items items;
    items.push_back(makeMainWindowItem("item-a1", "First", "Sword", tabA));
    items.push_back(makeMainWindowItem("item-a2", "Second", "Sword", tabA));
    items.push_back(makeMainWindowItem("item-a3", "Third", "Sword", tabA));
    fixture.itemsManager->onItemsRefreshed(items, {tabA}, false);
    switchToByItemView(fixture);

    auto *model = tree->model();
    const QModelIndex header = model->index(0, 0);
    QCOMPARE(header.data().toString(), "All Items");
    tree->selectionModel()->setCurrentIndex(findItemRow(*model, header, "First Sword"),
                                            QItemSelectionModel::ClearAndSelect
                                                | QItemSelectionModel::Rows);
    tree->selectionModel()->select(findItemRow(*model, header, "Third Sword"),
                                   QItemSelectionModel::Select | QItemSelectionModel::Rows);

    QSignalSpy resets(model, &QAbstractItemModel::modelReset);
    fixture.itemsManager->onTabRefreshed(tabA,
                                         {makeMainWindowItem("item-a1", "First", "Sword", tabA),
                                          makeMainWindowItem("item-a2", "Second", "Sword", tabA),
                                          makeMainWindowItem("item-a3", "Third", "Sword", tabA)});
    QCOMPARE(resets.count(), 0);
    QCOMPARE(selectedNames(*tree), QStringList({"First Sword", "Third Sword"}));
    QCOMPARE(tree->selectionModel()->currentIndex().data().toString(), "First Sword");
}

// #282: when a delta removes the current item but not the other selected
// rows, those rows stay selected, in its tab and in another.
void MainWindowTest::currentItemLeavingKeepsOtherSelectedRows()
{
    MainWindowFixture fixture;
    auto *tree = fixture.window->findChild<QTreeView *>("treeView");
    QVERIFY(tree);

    const ItemLocation tabA = makeTestStashLocation("stash-aaaa", "Alpha", 0);
    const ItemLocation tabB = makeTestStashLocation("stash-bbbb", "Beta", 1);
    Items items;
    items.push_back(makeMainWindowItem("item-a1", "First", "Sword", tabA));
    items.push_back(makeMainWindowItem("item-a2", "Second", "Sword", tabA));
    items.push_back(makeMainWindowItem("item-b1", "Other", "Shield", tabB));
    fixture.itemsManager->onItemsRefreshed(items, {tabA, tabB}, false);

    auto *model = tree->model();
    const QModelIndex bucketA = findBucket(*model, tabA.getHeader());
    const QModelIndex bucketB = findBucket(*model, tabB.getHeader());
    tree->expand(bucketA);
    tree->expand(bucketB);
    tree->selectionModel()->setCurrentIndex(findItemRow(*model, bucketA, "First Sword"),
                                            QItemSelectionModel::ClearAndSelect
                                                | QItemSelectionModel::Rows);
    tree->selectionModel()->select(findItemRow(*model, bucketA, "Second Sword"),
                                   QItemSelectionModel::Select | QItemSelectionModel::Rows);
    tree->selectionModel()->select(findItemRow(*model, bucketB, "Other Shield"),
                                   QItemSelectionModel::Select | QItemSelectionModel::Rows);

    fixture.itemsManager->onTabRefreshed(tabA,
                                         {makeMainWindowItem("item-a2", "Second", "Sword", tabA)});
    QCOMPARE(selectedNames(*tree), QStringList({"Other Shield", "Second Sword"}));
}

namespace {

    // #298: what the tree, the details pane and the price editor show when
    // the model is reset under them (a view-mode switch, a refilter, a
    // search-tab switch). Alpha holds the even-numbered items, swords, and
    // is open; Beta the odd-numbered, shields, and is closed: forty each,
    // enough that the tree scrolls, and By Item interleaves them, so a row's
    // place on screen differs between the two modes. The window is shown, so
    // the view lays rows out and scrolls. Items 34 and 02 are priced.
    struct ResetScene
    {
        ResetScene()
        {
            tree = fixture.window->findChild<QTreeView *>("treeView");
            viewCombo = fixture.window->findChild<QComboBox *>("viewComboBox");
            tabs = findSearchTabs(*fixture.window);
            name = findNameFilter(*fixture.window);
            nameLabel = fixture.window->findChild<QLabel *>("nameLabel");
            firstLine = fixture.window->findChild<QLabel *>("itemNameFirstLine");
            value = fixture.window->findChild<QLineEdit *>("buyoutValueLineEdit");
            if (!tree || !viewCombo || !tabs || !name || !nameLabel || !firstLine || !value) {
                qFatal("ResetScene: a widget of the window was not found");
            }
            fixture.window->resize(900, 500);
            fixture.window->show();
            items = alphaItems(QString());
            const Items shields = betaItems();
            items.insert(items.end(), shields.begin(), shields.end());
            fixture.itemsManager->onItemsRefreshed(items, {alpha, beta}, false);
            auto &buyouts = *fixture.buyoutFixture.manager;
            if (!buyouts.set(*item("item-34"), makeChaosBuyout(5))
                || !buyouts.set(*item("item-02"), makeChaosBuyout(2))) {
                qFatal("ResetScene: the prices were not stored");
            }
            tree->header()->setSortIndicator(0, Qt::AscendingOrder);
            tree->expand(header(alpha));
        }

        // Alpha's items, as a refresh of the tab delivers them; `renamed34`,
        // when given, is item 34's new name.
        Items alphaItems(const QString &renamed34) const
        {
            Items made;
            for (int n = 0; n < 80; n += 2) {
                const QString number = QString("%1").arg(n, 2, 10, QChar('0'));
                const QString title = ((n == 34) && !renamed34.isEmpty()) ? renamed34
                                                                          : "Item " + number;
                made.push_back(makeMainWindowItem("item-" + number, title, "Sword", alpha));
            }
            return made;
        }
        // Beta's items, as a refresh of the tab delivers them.
        Items betaItems() const
        {
            Items made;
            for (int n = 1; n < 80; n += 2) {
                const QString number = QString("%1").arg(n, 2, 10, QChar('0'));
                made.push_back(
                    makeMainWindowItem("item-" + number, "Item " + number, "Shield", beta));
            }
            return made;
        }
        QModelIndex header(const ItemLocation &tab) const
        {
            return findBucket(*tree->model(), tab.getHeader());
        }
        // The row of the item named `text`, in whichever bucket holds it.
        QModelIndex row(const QString &text) const
        {
            const QAbstractItemModel &model = *tree->model();
            for (int bucket = 0; bucket < model.rowCount(); ++bucket) {
                const QModelIndex found = findItemRow(model, model.index(bucket, 0), text);
                if (found.isValid()) {
                    return found;
                }
            }
            return QModelIndex();
        }
        std::shared_ptr<Item> item(const QString &id) const
        {
            for (const auto &candidate : items) {
                if (candidate->id() == id) {
                    return candidate;
                }
            }
            return nullptr;
        }
        // Makes `index` current and the only selected row, scrolled to.
        void select(const QModelIndex &index)
        {
            tree->scrollTo(index);
            tree->selectionModel()->setCurrentIndex(index,
                                                    QItemSelectionModel::ClearAndSelect
                                                        | QItemSelectionModel::Rows);
        }
        void alsoSelect(const QModelIndex &index)
        {
            tree->selectionModel()->select(index,
                                           QItemSelectionModel::Select | QItemSelectionModel::Rows);
        }
        // A Ctrl-click on the current row: it stays current, unselected.
        void deselectCurrent()
        {
            tree->selectionModel()->select(tree->selectionModel()->currentIndex(),
                                           QItemSelectionModel::Deselect
                                               | QItemSelectionModel::Rows);
        }
        // The mode picked from the view selector, as a user picks it.
        void pickMode(int mode)
        {
            viewCombo->setCurrentIndex(mode);
            emit viewCombo->activated(mode);
        }
        // A search-form change: the Name filter set to `text`.
        void filterByName(const QString &text)
        {
            name->setText(text);
            fixture.window->onSearchFormChange();
        }
        // The tree's current row, by its text; empty when there is none.
        QString current() const { return tree->selectionModel()->currentIndex().data().toString(); }
        // Whether `index` is laid out inside the viewport, top to bottom.
        bool onScreen(const QModelIndex &index) const
        {
            const QRect rect = tree->visualRect(index);
            return rect.isValid() && (rect.top() >= 0)
                   && (rect.bottom() < tree->viewport()->height());
        }
        QString topRow() const { return tree->indexAt(QPoint(0, 0)).data().toString(); }

        MainWindowFixture fixture;
        const ItemLocation alpha = makeTestStashLocation("stash-reset-a", "Alpha", 0);
        const ItemLocation beta = makeTestStashLocation("stash-reset-b", "Beta", 1);
        Items items;
        QTreeView *tree = nullptr;
        QComboBox *viewCombo = nullptr;
        QTabBar *tabs = nullptr;
        QLineEdit *name = nullptr;
        QLabel *nameLabel = nullptr;
        QLabel *firstLine = nullptr;
        QLineEdit *value = nullptr;
    };

} // namespace

// #298 (one selection model per search): a search-tab switch and back restores
// what was selected and which row was current, a current row the user
// deselected still deselected, and the details pane and the price editor show
// it. A search made items-dirty in the background refilters when it is shown
// again: the rows that were selected and are still shown in the same tab are
// selected again, and the current row follows its item, here its replacement
// (D3).
void MainWindowTest::searchSwitchKeepsTheSelection_data()
{
    QTest::addColumn<bool>("dirty");
    QTest::addColumn<bool>("deselected");
    QTest::newRow("clean") << false << false;
    QTest::newRow("items dirty") << true << false;
    QTest::newRow("current row deselected") << false << true;
    QTest::newRow("items dirty, current row deselected") << true << true;
}

void MainWindowTest::searchSwitchKeepsTheSelection()
{
    QFETCH(bool, dirty);
    QFETCH(bool, deselected);
    ResetScene s;
    ScreenshotOnFailure screenshot{*s.fixture.window};
    s.select(s.row("Item 34 Sword"));
    s.alsoSelect(s.row("Item 02 Sword"));
    if (deselected) {
        s.deselectCurrent();
    }
    QTRY_COMPARE_WITH_TIMEOUT(s.firstLine->text(), QString("Item 34"), 1000);
    QCOMPARE(shownValue(s.value), deselected ? QString("2") : QString("(mixed)"));
    const QStringList before = viewTranscript(*s.tree, 1);

    s.tabs->setCurrentIndex(1); // "+": Search 2
    QCOMPARE(s.tabs->currentIndex(), 1);
    if (dirty) {
        s.fixture.itemsManager->onTabRefreshed(s.alpha, s.alphaItems("Item 34b"));
        s.fixture.window->onRefreshFinished(RefreshOutcome{CompletedRefresh{}});
    }
    s.tabs->setCurrentIndex(0);

    const QString item34 = dirty ? QString("Item 34b") : QString("Item 34");
    QStringList selected{"Item 02 Sword"};
    if (!deselected) {
        selected.append(item34 + " Sword");
    }
    QCOMPARE(selectedNames(*s.tree), selected);
    QCOMPARE(s.current(), item34 + " Sword");
    QStringList allowed;
    if (dirty) {
        allowed.append("Item 34");
    }
    const QStringList changes = viewTranscriptChanges(before, viewTranscript(*s.tree, 1), allowed);
    QVERIFY2(changes.isEmpty(), qPrintable(changes.join('\n')));
    QTRY_COMPARE_WITH_TIMEOUT(s.firstLine->text(), item34, 1000);
    QVERIFY(s.nameLabel->isHidden());
    // The editor shows the first selected row: the current row when it is
    // selected (item 34, priced 5), else item 02 (priced 2).
    QCOMPARE(shownValue(s.value), deselected ? QString("2") : QString("(mixed)"));
}

// #298: a refilter carries the current row alone (M3 D6). Preserved: the
// current row stays selected and shown in the details pane and the price
// editor when the filter keeps it, and all three are cleared when the filter
// drops it. Today's behaviour, pinned so that a change to it is seen: the
// other selected rows are dropped even when the filter keeps them. The kept
// current row is the tree's current row again (#298).
void MainWindowTest::refilterCarriesOnlyTheCurrentRow_data()
{
    QTest::addColumn<QString>("filter");
    QTest::addColumn<bool>("currentKept");
    QTest::newRow("keeps both rows") << "Item" << true;
    QTest::newRow("filters out the other row") << "Item 3" << true;
    QTest::newRow("filters out the current row") << "Item 0" << false;
}

void MainWindowTest::refilterCarriesOnlyTheCurrentRow()
{
    QFETCH(QString, filter);
    QFETCH(bool, currentKept);
    ResetScene s;
    ScreenshotOnFailure screenshot{*s.fixture.window};
    s.select(s.row("Item 34 Sword"));
    s.alsoSelect(s.row("Item 02 Sword"));
    QTRY_COMPARE_WITH_TIMEOUT(s.firstLine->text(), QString("Item 34"), 1000);

    s.filterByName(filter);
    QCOMPARE(s.row("Item 02 Sword").isValid(), filter != "Item 3");
    QCOMPARE(s.row("Item 34 Sword").isValid(), currentKept);
    QCOMPARE(s.current(), currentKept ? QString("Item 34 Sword") : QString());
    if (currentKept) {
        QCOMPARE(selectedNames(*s.tree), QStringList({"Item 34 Sword"}));
        // Past the details pane's timer, were it running.
        settleEvents();
        QCOMPARE(s.firstLine->text(), QString("Item 34"));
        QVERIFY(s.nameLabel->isHidden());
        QCOMPARE(s.value->text(), QString("5"));
        QVERIFY(s.value->isEnabled());
    } else {
        QCOMPARE(selectedNames(*s.tree), QStringList());
        QVERIFY(!s.nameLabel->isHidden());
        QCOMPARE(s.nameLabel->text(), QString("Select an item"));
        QVERIFY(!s.value->isEnabled());
    }
}

// #298, a known limitation (#361 item 5): a refilter selects again a
// current row the user had deselected, and drops the rows that were
// selected; the price editor then shows the current row's price.
void MainWindowTest::refilterReselectsADeselectedCurrentRow()
{
    ResetScene s;
    s.select(s.row("Item 34 Sword"));
    s.alsoSelect(s.row("Item 02 Sword"));
    s.deselectCurrent();
    QCOMPARE(selectedNames(*s.tree), QStringList({"Item 02 Sword"}));
    QCOMPARE(s.value->text(), QString("2"));

    s.filterByName("Item");
    QCOMPARE(selectedNames(*s.tree), QStringList({"Item 34 Sword"}));
    QCOMPARE(s.current(), QString("Item 34 Sword"));
    QCOMPARE(s.value->text(), QString("5"));
}

// #298, preserved: picking the view mode already shown (activated() fires
// for it too) runs no reset and no restore, so a header the user collapsed
// in By Item, where every header starts open, stays collapsed, and the
// current row and the selection stay as they are.
void MainWindowTest::pickingTheShownViewModeChangesNothing()
{
    ResetScene s;
    s.pickMode(1);
    s.select(s.row("Item 34 Sword"));
    s.tree->collapse(s.tree->model()->index(0, 0));
    QVERIFY(!s.tree->isExpanded(s.tree->model()->index(0, 0)));
    const QStringList before = viewTranscript(*s.tree, 1);
    QSignalSpy resets(s.tree->model(), &QAbstractItemModel::modelReset);

    s.pickMode(1);
    QCOMPARE(resets.count(), 0);
    QCOMPARE(viewTranscript(*s.tree, 1), before);
    QCOMPARE(s.current(), QString("Item 34 Sword"));
    QCOMPARE(selectedNames(*s.tree), QStringList({"Item 34 Sword"}));
}

// #298, preserved: each search keeps its view mode, its sort and its scroll
// position through a switch to another search and back: the view selector,
// the header's sort indicator and the top row follow the search shown.
void MainWindowTest::searchSwitchKeepsEachSearchsViewSettings()
{
    ResetScene s;
    QTRY_VERIFY_WITH_TIMEOUT(s.tree->verticalScrollBar()->maximum() > 0, 2000);
    s.tree->scrollTo(s.row("Item 20 Sword"), QAbstractItemView::PositionAtTop);
    QCOMPARE(s.topRow(), QString("Item 20 Sword"));

    s.tabs->setCurrentIndex(1); // "+": Search 2
    s.pickMode(1);
    s.tree->header()->setSortIndicator(0, Qt::DescendingOrder);
    QCOMPARE(s.viewCombo->currentIndex(), 1);

    s.tabs->setCurrentIndex(0);
    QCOMPARE(s.viewCombo->currentIndex(), 0);
    QCOMPARE(s.tree->header()->sortIndicatorSection(), 0);
    QCOMPARE(s.tree->header()->sortIndicatorOrder(), Qt::AscendingOrder);
    QCOMPARE(s.topRow(), QString("Item 20 Sword"));

    s.tabs->setCurrentIndex(1);
    QCOMPARE(s.viewCombo->currentIndex(), 1);
    QCOMPARE(s.tree->header()->sortIndicatorOrder(), Qt::DescendingOrder);
}

// #298: switching the view mode keeps the current item. It is the tree's
// current row and selected, on screen, the details pane shows it and the
// price editor shows its price, in By Item and back in By Tab, where the
// tree is as it was. Item 70 is far down Alpha, and further down By Item.
void MainWindowTest::viewModeSwitchKeepsTheCurrentItem()
{
    ResetScene s;
    ScreenshotOnFailure screenshot{*s.fixture.window};
    QVERIFY(s.fixture.buyoutFixture.manager->set(*s.item("item-70"), makeChaosBuyout(7)));
    QTRY_VERIFY_WITH_TIMEOUT(s.tree->verticalScrollBar()->maximum() > 0, 2000);
    s.select(s.row("Item 70 Sword"));
    QVERIFY(s.onScreen(s.row("Item 70 Sword")));
    QTRY_COMPARE_WITH_TIMEOUT(s.firstLine->text(), QString("Item 70"), 1000);
    QCOMPARE(s.value->text(), QString("7"));
    const QStringList before = viewTranscript(*s.tree, 1);

    for (const int mode : {1, 0}) {
        s.pickMode(mode);
        QCOMPARE(s.current(), QString("Item 70 Sword"));
        QCOMPARE(selectedNames(*s.tree), QStringList({"Item 70 Sword"}));
        QVERIFY(s.onScreen(s.row("Item 70 Sword")));
        // Past the details pane's timer, were it running.
        settleEvents();
        QCOMPARE(s.firstLine->text(), QString("Item 70"));
        QVERIFY(s.nameLabel->isHidden());
        QCOMPARE(s.value->text(), QString("7"));
        QVERIFY(s.value->isEnabled());
    }
    const QStringList changes = viewTranscriptChanges(before, viewTranscript(*s.tree, 1), {});
    QVERIFY2(changes.isEmpty(), qPrintable(changes.join('\n')));
}

// #298: a row is on screen by where it is top to bottom. Scrolled sideways,
// so that the current cell is off the left edge, the row is still in view
// and is brought back into view after a switch.
void MainWindowTest::viewModeSwitchKeepsARowScrolledSideways()
{
    ResetScene s;
    ScreenshotOnFailure screenshot{*s.fixture.window};
    QTRY_VERIFY_WITH_TIMEOUT(s.tree->verticalScrollBar()->maximum() > 0, 2000);
    s.select(s.row("Item 70 Sword"));
    QVERIFY(s.onScreen(s.row("Item 70 Sword")));
    settleEvents(); // past the column resize the selection scheduled

    // The last column wider than the viewport, so that scrolled fully right
    // the first column has left it, however wide the others are drawn (the
    // fonts, the style and the window's size set them).
    QHeaderView *header = s.tree->header();
    header->setStretchLastSection(false);
    header->setSectionResizeMode(QHeaderView::Fixed);
    header->resizeSection(header->logicalIndex(header->count() - 1),
                          s.tree->viewport()->width() * 2);
    QTRY_VERIFY_WITH_TIMEOUT(s.tree->horizontalScrollBar()->maximum() > 0, 2000);
    s.tree->horizontalScrollBar()->setValue(s.tree->horizontalScrollBar()->maximum());
    const QModelIndex current = s.tree->selectionModel()->currentIndex();
    QVERIFY(!s.tree->visualRect(current).intersects(s.tree->viewport()->rect()));

    s.pickMode(1);
    QCOMPARE(s.current(), QString("Item 70 Sword"));
    QVERIFY(s.onScreen(s.row("Item 70 Sword")));
}

// #298: By Item has no tab headers, so a current tab header is gone after
// a switch to it, as after a refilter that hides the tab
// (reselectCurrentBucket): nothing is current or selected, the details
// pane and the price editor are cleared, and nothing comes back in By Tab.
void MainWindowTest::viewModeSwitchDropsACurrentTabHeader()
{
    ResetScene s;
    s.select(s.header(s.alpha));
    QCOMPARE(s.nameLabel->text(), s.alpha.getHeader());
    const QStringList before = viewTranscript(*s.tree, 1);

    s.pickMode(1);
    QCOMPARE(s.current(), QString());
    QCOMPARE(selectedNames(*s.tree), QStringList());
    QVERIFY(!s.nameLabel->isHidden());
    QCOMPARE(s.nameLabel->text(), QString("Select an item"));
    QVERIFY(!s.value->isEnabled());

    s.pickMode(0);
    QCOMPARE(s.current(), QString());
    QCOMPARE(selectedNames(*s.tree), QStringList());
    QCOMPARE(s.nameLabel->text(), QString("Select an item"));
    const QStringList changes = viewTranscriptChanges(before,
                                                      viewTranscript(*s.tree, 1),
                                                      {"\"Alpha\""});
    QVERIFY2(changes.isEmpty(), qPrintable(changes.join('\n')));
}

// #298: a view-mode switch carries the current row alone, as a refilter
// does (M3 D6; refilterCarriesOnlyTheCurrentRow): the other selected rows
// are dropped, and a current row the user deselected is selected again,
// the known limitation #361 item 5 of a refilter.
void MainWindowTest::viewModeSwitchCarriesOnlyTheCurrentRow_data()
{
    QTest::addColumn<bool>("deselected");
    QTest::newRow("multi-selection") << false;
    QTest::newRow("current row deselected") << true;
}

void MainWindowTest::viewModeSwitchCarriesOnlyTheCurrentRow()
{
    QFETCH(bool, deselected);
    ResetScene s;
    s.select(s.row("Item 34 Sword"));
    s.alsoSelect(s.row("Item 02 Sword"));
    if (deselected) {
        s.deselectCurrent();
    }
    QCOMPARE(shownValue(s.value), deselected ? QString("2") : QString("(mixed)"));
    const QStringList before = viewTranscript(*s.tree, 1);

    for (const int mode : {1, 0}) {
        s.pickMode(mode);
        QCOMPARE(s.current(), QString("Item 34 Sword"));
        QCOMPARE(selectedNames(*s.tree), QStringList({"Item 34 Sword"}));
        QCOMPARE(s.value->text(), QString("5"));
    }
    const QStringList changes = viewTranscriptChanges(before,
                                                      viewTranscript(*s.tree, 1),
                                                      {"Item 34 Sword", "Item 02 Sword"});
    QVERIFY2(changes.isEmpty(), qPrintable(changes.join('\n')));
}

// #298: after a reset the tree's current row is the current item, so the
// selection it has when a refresh then moves it to another tab is read from
// it (D3): the item is followed and comes back selected.
void MainWindowTest::currentRowFollowsAMoveAfterAReset_data()
{
    QTest::addColumn<QString>("reset");
    QTest::newRow("refilter") << "refilter";
    QTest::newRow("view mode and back") << "view mode";
    QTest::newRow("search switch and back") << "search switch";
}

void MainWindowTest::currentRowFollowsAMoveAfterAReset()
{
    QFETCH(QString, reset);
    ResetScene s;
    s.select(s.row("Item 34 Sword"));
    if (reset == "refilter") {
        s.filterByName("Item");
    } else if (reset == "view mode") {
        s.pickMode(1);
        s.pickMode(0);
    } else {
        s.tabs->setCurrentIndex(1); // "+": Search 2
        s.tabs->setCurrentIndex(0);
    }
    QCOMPARE(selectedNames(*s.tree), QStringList({"Item 34 Sword"}));

    // Item 34 leaves Alpha and arrives in Beta.
    Items alpha = s.alphaItems(QString());
    std::erase_if(alpha, [](const auto &item) { return item->id() == "item-34"; });
    s.fixture.itemsManager->onTabRefreshed(s.alpha, alpha);
    Items beta = s.betaItems();
    beta.push_back(makeMainWindowItem("item-34", "Item 34", "Shield", s.beta));
    s.fixture.itemsManager->onTabRefreshed(s.beta, beta);

    QCOMPARE(s.current(), QString("Item 34 Shield"));
    QCOMPARE(selectedNames(*s.tree), QStringList({"Item 34 Shield"}));
}

// D6: when a refilter hides the tab of the top row the scroll position was kept
// by, the scroll bar's old value is restored, even when that leaves the current
// row, on screen before, off screen; the view does not chase it (only a
// view-mode switch does, viewModeSwitchKeepsTheCurrentItem). Unlike
// scrollAndCaptureSurviveUserRefilter's fallback (the anchored item filtered
// out of a tab that stays, no current row), the anchor's tab itself is gone
// here, and a current row is on screen.
void MainWindowTest::refilterHidingTheTopRowsTabRestoresTheRawScrollValue()
{
    ResetScene s;
    ScreenshotOnFailure screenshot{*s.fixture.window};
    s.tree->expand(s.header(s.beta));
    QTRY_VERIFY_WITH_TIMEOUT(s.tree->verticalScrollBar()->maximum() > 0, 2000);
    s.select(s.row("Item 05 Shield"));
    s.tree->scrollTo(s.row("Item 76 Sword"), QAbstractItemView::PositionAtTop);
    QCOMPARE(s.topRow(), QString("Item 76 Sword"));
    QVERIFY(s.onScreen(s.row("Item 05 Shield")));
    const int valueBefore = s.tree->verticalScrollBar()->value();

    s.filterByName("Shield");
    QVERIFY(!s.header(s.alpha).isValid());
    QCOMPARE(s.current(), QString("Item 05 Shield"));
    QCOMPARE(s.tree->verticalScrollBar()->value(),
             qMin(valueBefore, s.tree->verticalScrollBar()->maximum()));
    QVERIFY(!s.onScreen(s.row("Item 05 Shield")));
}

// #298: returning to a search whose current row is an item draws the item
// in the details pane once, at once, so its image is requested once.
void MainWindowTest::returningToASearchDrawsItsItemOnce()
{
    ResetScene s;
    auto *panel = s.fixture.window->findChild<ItemDetailsPanel *>("itemDetailsPanel");
    QVERIFY(panel);
    s.select(s.row("Item 34 Sword"));
    QTRY_COMPARE_WITH_TIMEOUT(s.firstLine->text(), QString("Item 34"), 1000);
    s.tabs->setCurrentIndex(1); // "+": Search 2
    QVERIFY(!s.nameLabel->isHidden());

    QSignalSpy requested(panel, &ItemDetailsPanel::imageRequested);
    s.tabs->setCurrentIndex(0);
    QCOMPARE(s.firstLine->text(), QString("Item 34"));
    QVERIFY(s.nameLabel->isHidden());
    // Past the details pane's timer, were it running.
    settleEvents();
    QCOMPARE(requested.count(), 1);
    QCOMPARE(s.firstLine->text(), QString("Item 34"));
}

// #298: a refilter or a view-mode switch that keeps the current item makes
// its row current again, which is not a new item to show: the details pane
// is not drawn again and its image is not requested again.
void MainWindowTest::resetKeepingTheCurrentItemDoesNotDrawItAgain()
{
    ResetScene s;
    auto *panel = s.fixture.window->findChild<ItemDetailsPanel *>("itemDetailsPanel");
    QVERIFY(panel);
    s.select(s.row("Item 34 Sword"));
    QTRY_COMPARE_WITH_TIMEOUT(s.firstLine->text(), QString("Item 34"), 1000);

    QSignalSpy requested(panel, &ItemDetailsPanel::imageRequested);
    s.filterByName("Item 3");
    QCOMPARE(s.current(), QString("Item 34 Sword"));
    s.pickMode(1);
    QCOMPARE(s.current(), QString("Item 34 Sword"));
    // Past the details pane's timer, were it running.
    settleEvents();
    QCOMPARE(requested.count(), 0);
    QCOMPARE(s.firstLine->text(), QString("Item 34"));
    QVERIFY(s.nameLabel->isHidden());
}

// #298: what is current in the tree is one state (nothing, a bucket header,
// an item, or an item that left mid-refresh and is remembered by id), and
// the details pane is drawn from it alone. Each row is one kind of change
// of that state; the pane must then show exactly what is current: an item's
// name and location, a header's name, or "Select an item" for nothing and
// for an item that left. `interim` is what the pane shows when the change
// returns: the same ({final}) when it is drawn at once; what it showed
// before ({before}) when the item is drawn only once the selection
// settles; nothing when the current item lapsed on the way. In the
// expected text, {alpha}, {beta} and {renamed} stand for the tabs' headers.
void MainWindowTest::detailsPaneShowsWhatIsCurrent_data()
{
    QTest::addColumn<QString>("transition");
    QTest::addColumn<QString>("pane");
    QTest::addColumn<QString>("current");
    QTest::addColumn<QString>("interim");
    const QString nothing = "name: Select an item";
    QTest::newRow("an item clicked") << "itemClicked" << "item: Item 34 @ {alpha}"
                                     << "Item 34 Sword" << "{before}";
    QTest::newRow("a header clicked") << "headerClicked" << "name: {alpha}" << "{alpha row}"
                                      << "{final}";
    QTest::newRow("the item leaves mid-refresh") << "itemLeaves" << nothing << "" << "{final}";
    QTest::newRow("the item comes back elsewhere") << "itemReturns" << "item: Item 34 @ {beta}"
                                                   << "Item 34 Sword" << "{before}";
    QTest::newRow("the refresh ends without it") << "intentCloses" << nothing << "" << "{final}";
    QTest::newRow("its tab's refresh replaces it") << "itemReplaced"
                                                   << "item: Item 34 Again @ {alpha}"
                                                   << "Item 34 Again Sword" << nothing;
    QTest::newRow("the header's tab is renamed") << "headerRenamed" << "name: {renamed}"
                                                 << "{renamed row}" << "{final}";
    QTest::newRow("a refilter keeps the item") << "filterKeepsItem" << "item: Item 34 @ {alpha}"
                                               << "Item 34 Sword" << "{final}";
    QTest::newRow("a refilter hides the item") << "filterHidesItem" << nothing << "" << "{final}";
    QTest::newRow("a refilter hides the header") << "filterHidesHeader" << nothing << ""
                                                 << "{final}";
    QTest::newRow("a mode switch keeps the item") << "modeKeepsItem" << "item: Item 34 @ {alpha}"
                                                  << "Item 34 Sword" << "{final}";
    QTest::newRow("a mode switch drops the header") << "modeDropsHeader" << nothing << ""
                                                    << "{final}";
    QTest::newRow("a new search") << "newSearch" << nothing << "" << "{final}";
    QTest::newRow("back to the search") << "searchBack" << "item: Item 34 @ {alpha}"
                                        << "Item 34 Sword" << "{final}";
}

void MainWindowTest::detailsPaneShowsWhatIsCurrent()
{
    QFETCH(QString, transition);
    QFETCH(QString, pane);
    QFETCH(QString, current);
    QFETCH(QString, interim);
    ResetScene s;
    ScreenshotOnFailure screenshot{*s.fixture.window};
    auto *location = s.fixture.window->findChild<QLabel *>("locationLabel");
    QVERIFY(location);
    const ItemLocation renamed = makeTestStashLocation("stash-reset-a", "Alpha Renamed", 0);
    const auto shown = [&] {
        if (s.nameLabel->isHidden()) {
            return "item: " + s.firstLine->text() + " @ " + location->text();
        }
        return "name: " + s.nameLabel->text();
    };
    // For a pane that must stay as it is: past its timer, were it running.
    const auto settle = [&] { settleEvents(); };
    const auto alphaWithout34 = [&] {
        Items items = s.alphaItems(QString());
        std::erase_if(items, [](const auto &item) { return item->id() == "item-34"; });
        return items;
    };
    const auto pickItem34 = [&] {
        s.select(s.row("Item 34 Sword"));
        QTRY_COMPARE(shown(), "item: Item 34 @ " + s.alpha.getHeader());
    };

    // The state the transition starts from, and what the pane then shows.
    if (transition == "headerClicked" || transition == "headerRenamed"
        || transition == "modeDropsHeader") {
        // From an item, so that the header is a change.
        pickItem34();
        if (transition != "headerClicked") {
            s.select(s.header(s.alpha));
        }
    } else if (transition == "filterHidesHeader") {
        s.select(s.header(s.beta));
    } else if (transition == "itemReturns" || transition == "intentCloses") {
        pickItem34();
        s.fixture.itemsManager->onTabRefreshed(s.alpha, alphaWithout34());
        QCOMPARE(shown(), QString("name: Select an item"));
    } else if (transition != "itemClicked") {
        pickItem34();
    }
    settle();
    const QString before = shown();

    if (transition == "itemClicked") {
        s.select(s.row("Item 34 Sword"));
    } else if (transition == "headerClicked") {
        s.select(s.header(s.alpha));
    } else if (transition == "itemLeaves") {
        s.fixture.itemsManager->onTabRefreshed(s.alpha, alphaWithout34());
    } else if (transition == "itemReturns") {
        Items beta = s.betaItems();
        beta.push_back(makeMainWindowItem("item-34", "Item 34", "Sword", s.beta));
        s.fixture.itemsManager->onTabRefreshed(s.beta, beta);
    } else if (transition == "intentCloses") {
        s.fixture.window->onRefreshFinished(RefreshOutcome{CompletedRefresh{}});
        // The next refresh shows the item again: it is not made current.
        Items beta = s.betaItems();
        beta.push_back(makeMainWindowItem("item-34", "Item 34", "Sword", s.beta));
        s.fixture.itemsManager->onTabRefreshed(s.beta, beta);
    } else if (transition == "itemReplaced") {
        s.fixture.itemsManager->onTabRefreshed(s.alpha, s.alphaItems("Item 34 Again"));
    } else if (transition == "headerRenamed") {
        s.fixture.itemsManager
            ->onTabRefreshed(renamed, {makeMainWindowItem("item-00", "Item 00", "Sword", renamed)});
    } else if (transition == "filterKeepsItem") {
        s.filterByName("Item 3");
    } else if (transition == "filterHidesItem") {
        s.filterByName("Item 5");
    } else if (transition == "filterHidesHeader") {
        s.filterByName("Sword");
    } else if (transition == "modeKeepsItem") {
        s.pickMode(1);
    } else if (transition == "modeDropsHeader") {
        s.pickMode(1);
    } else if (transition == "newSearch") {
        s.tabs->setCurrentIndex(1); // "+"
    } else if (transition == "searchBack") {
        s.tabs->setCurrentIndex(1); // "+"
        settle();
        QCOMPARE(shown(), QString("name: Select an item"));
        s.tabs->setCurrentIndex(0);
    } else {
        QFAIL(qPrintable("unknown transition " + transition));
    }

    const auto expand = [&](QString text) {
        text.replace("{alpha row}", s.header(s.alpha).data().toString());
        text.replace("{renamed row}", s.header(renamed).data().toString());
        text.replace("{alpha}", s.alpha.getHeader());
        text.replace("{beta}", s.beta.getHeader());
        text.replace("{renamed}", renamed.getHeader());
        return text;
    };
    const QString expected = expand(pane);
    QString drawn = interim;
    drawn.replace("{final}", expected);
    drawn.replace("{before}", before);
    QCOMPARE(shown(), expand(drawn));
    // Drawn at once, or when the pane's timer fires; and then it stays.
    QTRY_COMPARE(shown(), expected);
    settle();
    QCOMPARE(shown(), expected);
    QCOMPARE(s.current(), expand(current));
}

// #298: while the window moves rows — a delta, the final snapshot, or a
// model reset (a refilter, a view-mode switch) — the view's current-row
// signals are Qt's bookkeeping, not the user's, and the window ignores
// them: what is current, and so the details pane, stays what the user
// chose. A current-row change made from inside the move (here by the test,
// from the model's own signal) stands for any such signal; if the window
// took it, the other row would end current. The selection it makes is
// real and is kept, as any selection is; the price editor's side of the
// same rule is pinned by the typed-price tests above
// (refreshKeepingMultiSelectionLeavesTypedPricePending and others).
void MainWindowTest::viewSignalsWhileRowsMoveAreIgnored_data()
{
    QTest::addColumn<QString>("move");
    QTest::newRow("a delta") << "delta";
    QTest::newRow("the final snapshot") << "snapshot";
    QTest::newRow("a refilter") << "refilter";
    QTest::newRow("a view-mode switch") << "mode";
}

void MainWindowTest::viewSignalsWhileRowsMoveAreIgnored()
{
    QFETCH(QString, move);
    ResetScene s;
    ScreenshotOnFailure screenshot{*s.fixture.window};
    s.select(s.row("Item 34 Sword"));
    QTRY_COMPARE_WITH_TIMEOUT(s.firstLine->text(), QString("Item 34"), 1000);

    // From inside the move, the view is made current on another row, and
    // is seen to be current there before the window settles anything.
    int injected = 0;
    bool other_found = false;
    bool other_current = false;
    const auto inject = [&] {
        if (injected++ > 0) {
            return;
        }
        const QModelIndex other = s.row("Item 36 Sword");
        other_found = other.isValid();
        if (other_found) {
            s.tree->selectionModel()->setCurrentIndex(other,
                                                      QItemSelectionModel::ClearAndSelect
                                                          | QItemSelectionModel::Rows);
            other_current = (s.tree->selectionModel()->currentIndex() == other);
        }
    };
    QAbstractItemModel *model = s.tree->model();
    const auto hook = (move == "delta" || move == "snapshot")
                          ? QObject::connect(model, &QAbstractItemModel::rowsInserted, model, inject)
                          : QObject::connect(model, &QAbstractItemModel::modelReset, model, inject);

    Items beta = s.betaItems();
    beta.push_back(makeMainWindowItem("item-81", "Item 81", "Shield", s.beta));
    if (move == "delta") {
        s.fixture.itemsManager->onTabRefreshed(s.beta, beta);
    } else if (move == "snapshot") {
        Items items = s.items;
        items.push_back(beta.back());
        s.fixture.itemsManager->onItemsRefreshed(items, {s.alpha, s.beta}, false);
    } else if (move == "refilter") {
        s.filterByName("Item 3");
    } else {
        s.pickMode(1);
    }
    QObject::disconnect(hook);
    QCOMPARE(injected, 1);
    QVERIFY(other_found);
    QVERIFY(other_current);

    // Past the details pane's timer, were it running.
    settleEvents();
    QCOMPARE(s.current(), QString("Item 34 Sword"));
    QVERIFY(s.nameLabel->isHidden());
    QCOMPARE(s.firstLine->text(), QString("Item 34"));
}

// A download that was running would put the removed artwork back (#982).
void MainWindowTest::theArtworkIsNotRemovedWhileItDownloads()
{
    MainWindowFixture fixture(MainWindowFixture::Network::Fake);
    auto &network = static_cast<FakeNetworkManager &>(*fixture.networkManager);
    const QDir data(fixture.tempDir.path());
    QVERIFY(data.mkpath("artwork"));
    GameArtwork artwork(network, data);
    fixture.window->offerGameArtwork(artwork);
    auto *download = fixture.window->findChild<QAction *>("actionDownloadArtwork");
    auto *remove = fixture.window->findChild<QAction *>("actionRemoveArtwork");
    QVERIFY(download && remove);
    QVERIFY(remove->isEnabled());

    const int sent = network.count();
    QTimer::singleShot(0, [] {
        if (auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
            box->button(QMessageBox::Yes)->click();
        }
    });
    download->trigger();
    QCOMPARE(network.count(), sent + 1);
    QVERIFY(!remove->isEnabled());

    network.sent(sent).reply->finish({}, 500, QNetworkReply::InternalServerError);
    QTRY_VERIFY(download->isEnabled());
    QVERIFY(remove->isEnabled());
}

ACQ_TEST_MAIN(MainWindowTest)

#include "tst_mainwindow.moc"
