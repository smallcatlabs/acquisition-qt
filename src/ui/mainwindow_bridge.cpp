// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "ui/mainwindow_bridge.h"

#include "application.h"
#include "control/controlserver.h"
#include "gamedata.h"
#include "imagecache.h"
#include "itemsmanager.h"
#include "refreshworker.h"
#include "repoe/repoe.h"
#include "shop.h"
#include "ui/mainwindow.h"
#include "ui/updateprompt.h"
#include "util/updatechecker.h"

void MainWindowDeleter::operator()(MainWindow *window) const
{
    delete window;
}

MainWindow *createMainWindow(AppSettings &settings,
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
{
    return new MainWindow(settings,
                          identity,
                          network_manager,
                          rate_limiter,
                          items_manager,
                          buyout_manager,
                          stash_repo,
                          character_repo,
                          search_repo,
                          currency_manager,
                          shop,
                          image_cache,
                          app_data_dir);
}

void connectMainWindow(Application &application,
                       MainWindow &main_window,
                       ItemsManager &items_manager,
                       RefreshWorker &items_worker,
                       Shop &shop,
                       UpdateChecker &update_checker,
                       ImageCache &image_cache,
                       OAuthManager &oauth_manager)
{
    QObject::connect(&main_window,
                     &MainWindow::setSessionId,
                     &application,
                     &Application::setSessionId);
    QObject::connect(&main_window, &MainWindow::setTheme, &application, &Application::setTheme);
    connectUpdateChecker(main_window, update_checker);

    QObject::connect(&items_manager,
                     &ItemsManager::itemsRefreshed,
                     &main_window,
                     &MainWindow::onItemsRefreshed);
    // Streamed deltas (items-pipeline M2 D3, M3 D3/D4): the manager's light
    // re-emits apply synchronously as bucket-scoped model operations on the
    // current search; background searches are marked items-dirty.
    QObject::connect(&items_manager,
                     &ItemsManager::tabRefreshed,
                     &main_window,
                     &MainWindow::onTabRefreshed);
    QObject::connect(&items_manager,
                     &ItemsManager::childrenReconciled,
                     &main_window,
                     &MainWindow::onChildrenReconciled);
    // The typed terminal event (M2 D4): closes the selection-intent
    // window on every outcome, terminal failure included (M3 D3).
    QObject::connect(&items_manager,
                     &ItemsManager::refreshFinished,
                     &main_window,
                     &MainWindow::onRefreshFinished);
    // Its pair: what starts a refresh is off from the one to the other.
    QObject::connect(&items_worker,
                     &RefreshWorker::refreshStarted,
                     &main_window,
                     &MainWindow::onRefreshStarted);
    QObject::connect(&items_manager,
                     &ItemsManager::statusUpdate,
                     &main_window,
                     &MainWindow::onStatusUpdate);
    QObject::connect(&items_worker,
                     &RefreshWorker::notifyUser,
                     &main_window,
                     &MainWindow::onNotifyUser);

    QObject::connect(&main_window, &MainWindow::getImage, &image_cache, &ImageCache::fetch);
    QObject::connect(&image_cache,
                     &ImageCache::imageReady,
                     &main_window,
                     &MainWindow::onImageFetched);

    QObject::connect(&shop, &Shop::statusUpdate, &main_window, &MainWindow::onStatusUpdate);
    QObject::connect(&oauth_manager,
                     &OAuthManager::stateChanged,
                     &main_window,
                     &MainWindow::onLoginStateChanged);
    main_window.onLoginStateChanged(oauth_manager.state());
    QObject::connect(&shop,
                     &Shop::userWarning,
                     &main_window,
                     &MainWindow::onShopWarning,
                     Qt::QueuedConnection);
}

void connectUpdateChecker(MainWindow &main_window, UpdateChecker &update_checker)
{
    // The "Update available" button is shown only once a check has found a
    // newer version, so a click asks the user what to do about it. The
    // periodic check runs on the UpdateChecker's own timer.
    QObject::connect(&main_window,
                     &MainWindow::updateCheckRequested,
                     &update_checker,
                     [&update_checker] { askUserToUpdate(update_checker); });
    QObject::connect(&update_checker,
                     &UpdateChecker::updateAvailable,
                     &main_window,
                     &MainWindow::onUpdateAvailable);
}

void connectGameData(MainWindow &main_window, RePoE &repoe)
{
    QObject::connect(&repoe,
                     &RePoE::updateInstalled,
                     &main_window,
                     &MainWindow::onGameDataUpdateInstalled);
    if (const auto game_data = repoe.game_data()) {
        main_window.onGameDataLoaded(game_data);
        return;
    }
    // Shown until the cache load, which waits for the game data, says how far
    // it is.
    main_window.onStatusUpdate(ProgramState::Initializing, "Waiting for the game data");
    QObject::connect(
        &repoe,
        &RePoE::finished,
        &main_window,
        [&main_window, &repoe] { main_window.onGameDataLoaded(repoe.game_data()); },
        Qt::SingleShotConnection);
}

void connectGameArtwork(MainWindow &main_window, GameArtwork &game_artwork)
{
    main_window.offerGameArtwork(game_artwork);
}

void showBackupNotice(MainWindow &main_window, const QString &line)
{
    main_window.showBackupNotice(line);
}

void offerTradeLeagues(MainWindow &main_window, const QStringList &leagues)
{
    main_window.offerTradeLeagues(leagues);
}

void connectControl(MainWindow &main_window, ControlServer &control)
{
    QObject::connect(&main_window,
                     &MainWindow::setLocalControl,
                     &control,
                     &ControlServer::setAllowed);
    const auto show = [&main_window, &control] {
        main_window.showLocalControl(control.isListening(), control.lastTool(), control.problem());
    };
    QObject::connect(&control, &ControlServer::changed, &main_window, show);
    show();
}

void showMainWindow(MainWindow &window)
{
    window.show();
}
