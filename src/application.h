// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2014 Ilya Zhuravlev

#pragma once

#include <QApplication>
#include <QDateTime>
#include <QDir>
#include <QMessageBox>
#include <QObject>
#include <QString>

#include <memory>
#include <optional>
#include <thread>

#include "sessionidentity.h"

class QNetworkReply;
class QSettings;

class BuyoutManager;
class CurrencyManager;
class DataStore;
class ImageCache;
class ItemsManager;
class ItemsManagerWorker;
class LoginDialog;
class MainWindow;
class NetworkManager;
class OAuthManager;
struct OAuthToken;
class PoeApiClient;
class RateLimiter;
class RePoE;
class Shop;
class UserStore;
class UpdateChecker;

namespace RateLimit {
    class Scheduler;
}

struct GlobalDataStore
{
    std::unique_ptr<DataStore> store;
    // Why no session may start on the data, as the login window says it;
    // none when one may. There is one when the data of an earlier version
    // could not be backed up.
    std::optional<QString> refusal;
    // What a start that made a backup says of the backups (#292): how much
    // space they use. None when it made none; never beside a refusal.
    std::optional<QString> backup_notice;
};

// Opens the global data store under <data dir>/data, first backing up that
// folder when the version that last used it is not this version. This
// version is then recorded in the store, unless the backup failed: then the
// next start tries again, and no session may start on the data. A backup
// that was made is announced, in the log and in what is returned.
GlobalDataStore OpenGlobalDataStore(const QDir &dataDir, QSettings &settings);

// Gives the application its name and version, whatever the executable is
// called. Called by main() before anything asks for a standard path.
void SetApplicationIdentity();

struct MainWindowDeleter
{
    void operator()(MainWindow *window) const;
};

class Application : public QObject
{
    Q_OBJECT
public:
    // The network manager is the application's only way out to the network,
    // so whoever builds the application supplies it: main() a NetworkManager,
    // a test one that answers from files (#377).
    Application(const QDir &appDataDir, std::unique_ptr<NetworkManager> network_manager);
    // The same, on the clock given: a session's waits between requests, the
    // rate limiter's pacing and the shop's pauses, run on it. The
    // constructor above gives real time (RateLimit::TimerScheduler), which
    // is what main() runs on; a test gives a clock it can move.
    Application(const QDir &appDataDir,
                std::unique_ptr<NetworkManager> network_manager,
                std::unique_ptr<RateLimit::Scheduler> clock);
    ~Application();
    Application(const Application &) = delete;
    Application &operator=(const Application &) = delete;

public slots:
    void ClearSessionId();
    void SetSessionId(const QString &poesessid);
    void SetTheme(const QString &theme);
    void OnLogin(const SessionIdentity &identity);
    void OnItemsRefreshed(bool initial_refresh);

private:
    // The single test-only seam into Application (#378), as for the worker:
    // only forward-declared here and DEFINED in a test-only header
    // (tests/applicationtestaccess.h), so production code cannot reach it.
    friend class ApplicationTestAccess;

    struct CoreServices
    {
        CoreServices(const QDir &appDataDir, std::unique_ptr<NetworkManager> network);

        const QDir dir;
        std::unique_ptr<QSettings> settings;
        std::unique_ptr<NetworkManager> network_manager;
        std::unique_ptr<DataStore> global_data;
        // Why every login is refused, if one is (OpenGlobalDataStore).
        std::optional<QString> data_refusal;
        // What the session's window says of a backup this start made, if it
        // made one (OpenGlobalDataStore).
        std::optional<QString> backup_notice;
        std::unique_ptr<UpdateChecker> update_checker;
        std::unique_ptr<OAuthManager> oauth_manager;
        std::unique_ptr<RePoE> repoe;
        std::unique_ptr<ImageCache> image_cache;
        std::unique_ptr<LoginDialog> login;
    };

    struct UserSession
    {
        // A session is built only on a user store that opened, which has
        // the league's settings (#295, #536).
        UserSession(const Application::CoreServices &core,
                    RateLimit::Scheduler &clock,
                    const SessionIdentity &login_identity,
                    std::unique_ptr<UserStore> store);

        const SessionIdentity identity;
        const QDir data_dir;
        // Before every consumer of it, so it outlives them.
        std::unique_ptr<UserStore> userstore;
        std::unique_ptr<RateLimiter> rate_limiter;
        // Declared immediately after the limiter it references, so it dies
        // before the limiter and after every consumer that holds it (R6-2).
        std::unique_ptr<PoeApiClient> api;
        std::unique_ptr<BuyoutManager> buyout_manager;
        std::unique_ptr<ItemsManager> items_manager;
        std::unique_ptr<ItemsManagerWorker> items_worker;
        std::unique_ptr<Shop> shop;
        std::unique_ptr<CurrencyManager> currency_manager;
        std::unique_ptr<MainWindow, MainWindowDeleter> main_window;
        // The start-up cache load (#294). Declared last so it is destroyed
        // first: destruction stops and joins the load before the worker it
        // seeds goes, and Application is destroyed before logging is torn
        // down (F29).
        std::jthread cache_load;
    };

    CoreServices &core() const;

    inline QSettings &settings() const { return *core().settings; }
    inline NetworkManager &network_manager() const { return *core().network_manager; }
    inline UpdateChecker &update_checker() const { return *core().update_checker; }
    inline OAuthManager &oauth_manager() const { return *core().oauth_manager; }
    inline DataStore &global_data() const { return *core().global_data; }
    inline RePoE &repoe() const { return *core().repoe; }
    inline ImageCache &image_cache() const { return *core().image_cache; }
    inline LoginDialog &login() const { return *core().login; }

    UserSession &session() const;

    inline UserStore &userstore() const { return *session().userstore; }
    inline RateLimiter &rate_limiter() const { return *session().rate_limiter; }
    inline BuyoutManager &buyout_manager() const { return *session().buyout_manager; }
    inline ItemsManager &items_manager() const { return *session().items_manager; }
    inline ItemsManagerWorker &items_worker() const { return *session().items_worker; }
    inline Shop &shop() const { return *session().shop; }
    inline CurrencyManager &currency_manager() const { return *session().currency_manager; }
    inline MainWindow &main_window() const { return *session().main_window; }

    void InitCoreServices(std::unique_ptr<NetworkManager> network_manager);
    void InitUserSession(const SessionIdentity &identity, std::unique_ptr<UserStore> store);

    // Declared before the session, whose rate limiter and shop hold it.
    std::unique_ptr<RateLimit::Scheduler> m_clock;
    std::unique_ptr<CoreServices> m_core;
    std::unique_ptr<UserSession> m_session;

    QDir m_data_dir;
};
