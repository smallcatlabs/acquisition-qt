// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <memory>

#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>

#include <spdlog/spdlog.h>

#include "appsettings.h"
#include "currencymanager.h"
#include "datastore/searchrepo.h"
#include "fakenetwork.h"
#include "fakenetworkmanager.h"
#include "fakescheduler.h"
#include "gamedata.h"
#include "imagecache.h"
#include "itemsmanager.h"
#include "poe/poeapiclient.h"
#include "ratelimit/ratelimiter.h"
#include "shop.h"
#include "testfixtures.h"
#include "ui/mainwindow.h"
#include "util/networkmanager.h"

// The game data of the window tests: the Category list offers Weapons and
// Belts. Belts are gear, so the real Stygian Vise (character-guardian.json) can be
// copied for Path of Building.
inline std::shared_ptr<const GameData> MainWindowTestGameData()
{
    return GameData::Build({
        .item_classes
        = R"json({"TestClass":{"name":"Weapons"},"Belt":{"name":"Belts","influence_tags":["belt_shaper","belt_elder"]}})json",
        .base_items
        = R"json({"Metadata/Items/TestSword":{"item_class":"TestClass","name":"Test Sword","release_state":"released"},"Metadata/Items/Belts/Belt7":{"item_class":"Belt","name":"Stygian Vise","release_state":"released"}})json",
    });
}

class MainWindowFixture
{
public:
    // Real: no test here starts a request. Fake: the network is answered by
    // the test (FakeNetworkManager, FakeRateLimiter), for one that does.
    enum class Network { Real, Fake };

    explicit MainWindowFixture(Network network = Network::Real)
    {
        // Keep any QStandardPaths lookup in Qt's test sandbox.
        QStandardPaths::setTestModeEnabled(true);
        if (!spdlog::get("main")) {
            qFatal("MainWindowFixture: the 'main' logger was not registered");
        }

        settings = std::make_unique<QSettings>(tempDir.filePath("settings.ini"),
                                               QSettings::IniFormat);
        appSettings = std::make_unique<AppSettings>(QDir(tempDir.path()));
        stashRepo = std::make_unique<StashRepo>(*buyoutFixture.db);
        characterRepo = std::make_unique<CharacterRepo>(*buyoutFixture.db);
        searchRepo = std::make_unique<SearchRepo>(*buyoutFixture.db);
        if (!stashRepo->ensureSchema() || !characterRepo->ensureSchema()
            || !searchRepo->ensureSchema()) {
            qFatal("MainWindowFixture: failed to create current-store schema");
        }
        if (network == Network::Fake) {
            networkManager = std::make_unique<FakeNetworkManager>();
            rateLimiter = std::make_unique<FakeRateLimiter>(*networkManager);
        } else {
            networkManager = std::make_unique<NetworkManager>();
            rateLimiter = std::make_unique<RateLimiter>(*networkManager);
        }
        api = std::make_unique<PoeApiClient>(*rateLimiter);
        itemsManager = std::make_unique<ItemsManager>(*appSettings, *buyoutFixture.manager);
        currencyManager = std::make_unique<CurrencyManager>(*appSettings,
                                                            *buyoutFixture.leagueSettings,
                                                            *itemsManager);
        shop = std::make_unique<Shop>(*appSettings,
                                      identity,
                                      *networkManager,
                                      *api,
                                      shopScheduler,
                                      *buyoutFixture.leagueSettings,
                                      *itemsManager,
                                      *buyoutFixture.manager);
        imageCache = std::make_unique<ImageCache>(*networkManager, tempDir.filePath("cache"));
        openWindow(identity, gameData);
    }

    // Closes the window, if there is one, and opens another on the same
    // stores, as the next start does: for the session `session`, and with no
    // game data loaded yet when `data` is null.
    void openWindow(const SessionIdentity &session, const std::shared_ptr<const GameData> &data)
    {
        window.reset();
        window = std::make_unique<MainWindow>(*appSettings,
                                              session,
                                              *networkManager,
                                              *rateLimiter,
                                              *itemsManager,
                                              *buyoutFixture.manager,
                                              *stashRepo,
                                              *characterRepo,
                                              *searchRepo,
                                              *currencyManager,
                                              *shop,
                                              *imageCache,
                                              QDir(tempDir.path()));
        // As ConnectGameData does when the data is already loaded.
        if (data) {
            window->OnGameDataLoaded(data);
        }

        QObject::connect(itemsManager.get(),
                         &ItemsManager::ItemsRefreshed,
                         window.get(),
                         &MainWindow::OnItemsRefreshed);
        // Streamed deltas (M2 D9), wired the way ConnectMainWindow does.
        QObject::connect(itemsManager.get(),
                         &ItemsManager::TabRefreshed,
                         window.get(),
                         &MainWindow::OnTabRefreshed);
        QObject::connect(itemsManager.get(),
                         &ItemsManager::ChildrenReconciled,
                         window.get(),
                         &MainWindow::OnChildrenReconciled);
        QObject::connect(itemsManager.get(),
                         &ItemsManager::RefreshFinished,
                         window.get(),
                         &MainWindow::OnRefreshFinished);
    }

    // What the window's items are built from (Item, AppendWireItems).
    const std::shared_ptr<const GameData> gameData = MainWindowTestGameData();
    QTemporaryDir tempDir;
    BuyoutManagerFixture buyoutFixture;
    std::unique_ptr<StashRepo> stashRepo;
    std::unique_ptr<CharacterRepo> characterRepo;
    std::unique_ptr<SearchRepo> searchRepo;
    // The test's own view of the settings file, by its raw keys, and the one
    // the application's objects are given.
    std::unique_ptr<QSettings> settings;
    std::unique_ptr<AppSettings> appSettings;
    const SessionIdentity identity = makeTestIdentity("TestAccount", "pc", "Standard");
    std::unique_ptr<NetworkManager> networkManager;
    std::unique_ptr<RateLimiter> rateLimiter;
    std::unique_ptr<PoeApiClient> api;
    std::unique_ptr<ItemsManager> itemsManager;
    std::unique_ptr<CurrencyManager> currencyManager;
    // The shop's clock: it moves when a test advances it, so the pause the
    // shop makes between two requests takes no time.
    FakeScheduler shopScheduler;
    std::unique_ptr<Shop> shop;
    std::unique_ptr<ImageCache> imageCache;
    std::unique_ptr<MainWindow> window;
};
