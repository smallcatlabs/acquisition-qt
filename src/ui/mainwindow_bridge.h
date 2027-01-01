// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QStringList>

class QObject;
class QDir;
class QString;

class AppSettings;
class Application;
class BuyoutManager;
class CharacterRepo;
class ControlServer;
class CurrencyManager;
class GameArtwork;
class ImageCache;
class ItemsManager;
class RefreshWorker;
class MainWindow;
class NetworkManager;
class OAuthManager;
class RateLimiter;
class RePoE;
class SearchRepo;
class SessionIdentity;
class Shop;
class StashRepo;
class UpdateChecker;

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
                             const QDir &app_data_dir);

void connectMainWindow(Application &application,
                       MainWindow &main_window,
                       ItemsManager &items_manager,
                       RefreshWorker &items_worker,
                       Shop &shop,
                       UpdateChecker &update_checker,
                       ImageCache &image_cache,
                       OAuthManager &oauth_manager);
// The update checker's half of connectMainWindow.
void connectUpdateChecker(MainWindow &main_window, UpdateChecker &update_checker);
// Hands the window the game data, now if it is loaded, else when it is; and
// the news that newer data waits for the next start.
void connectGameData(MainWindow &main_window, RePoE &repoe);
// Hands the window the artwork its Settings menu downloads and removes.
void connectGameArtwork(MainWindow &main_window, GameArtwork &game_artwork);
// Hands the window the line about a backup this start made, for its status
// bar (MainWindow::showBackupNotice).
void showBackupNotice(MainWindow &main_window, const QString &line);
// Hands the window the leagues the login offered
// (MainWindow::offerTradeLeagues).
void offerTradeLeagues(MainWindow &main_window, const QStringList &leagues);

// The window's menu entry allows the local control, and its status bar says
// what the control does (MainWindow::showLocalControl).
void connectControl(MainWindow &main_window, ControlServer &control);

void showMainWindow(MainWindow &window);
