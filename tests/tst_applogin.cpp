// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz
// Decisions: network-redesign

// What the application does with a login that neither a table nor a
// scenario file can say, on the real Application (appfixture.h): the login
// dialog, the OAuth manager and the token store are the application's own.
// One scenario per process.
//
// The rules of the login are not here: the transitions of its state machine
// are tst_oauthmanager's table, and the login window's league lists
// tst_logindialog's. Nor is what the login hands to the application: the
// two starts of the smoke list's first step (RELEASE.md, "The smoke list";
// #380), a login refused or renewed in the session, and a browser login
// around a press of Login are files of tests/scenarios. What stays:
//
//   - refreshWithNoAnswerAtStartIsSaid: a real socket that takes the request
//     and never answers, for what Qt makes of the transfer timeout;
//   - codeWithEscapesIsExchangedAsSent: bytes written to the listener's
//     socket as no URL class would write them, for how Qt's handler and the
//     login decode them between them;
//   - poe2LoginShowsItsCharacters: a server that counts requests on the
//     application's clock and refuses the third, as the real one does (N41);
//   - the user store that cannot be used (#295, #536, #577): each damages
//     the store's file, a file beside it or its directory in another way
//     and compares what the store and the settings hold afterwards with
//     what they held, byte for byte; two repair the damage and log in.
//
// Nothing here reaches a real server or a real browser. The token endpoint
// and the league list are answered by the scripted network, and a request it
// does not answer fails the scenario. The browser is replaced, for the
// process, by a URL handler that records the address it was asked to open;
// the redirect the browser would make afterwards is sent by the test to the
// application's own loopback listener.
//
// No captured reply of the token endpoint exists in the repository. Its
// shape here is the fields OAuthToken::fromTokens reads, with the values the
// ground truth records: expires_in 36000, the scope reordered, the rate-limit
// headers of `token-request-limit` (N33), and a rejected refresh as HTTP 400
// `invalid_grant` (N46) with the error body of N34. The Content-Type is
// assumed to be application/json. A refresh that fails any other way was
// never captured: a 503 with a page for a body, a 400 with another error
// code, and a failure with no answer at all are invented.

#include <QTest>

#include <QDesktopServices>
#include <QHostAddress>
#include <QPushButton>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTcpSocket>
#include <QUrlQuery>

#include <mutex>
#include <thread>

#include <spdlog/sinks/callback_sink.h>
#include <spdlog/sinks/dist_sink.h>
#include <spdlog/spdlog.h>

#include "appfixture.h"
#include "datastore/sqlitedatastore.h"
#include "replytimeout.h"
#include "shop.h"
#include "testsuite.h"
#include "util/oauthtoken.h"
#include "util/spdlog_qt.h"
#include "version_defines.h"
#include "viewtranscript.h"

// Stands in for the user's browser: QDesktopServices hands it every http and
// https address the application asks to open, and it opens nothing.
class LoginTestBrowser : public QObject
{
    Q_OBJECT
public:
    QList<QUrl> opened;
public slots:
    void open(const QUrl &url) { opened << url; }
};

class AppLoginTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void cleanupTestCase();
    void init();
    void cleanup();

    void refreshWithNoAnswerAtStartIsSaid();
    void codeWithEscapesIsExchangedAsSent();
    void poe2LoginShowsItsCharacters();
    // #295: a login whose account data cannot be used.
    void newerStoreInDeleteModeRefusesTheLogin();
    void newerStoreInWalModeRefusesTheLogin();
    void unreadableStoreRefusesTheLogin();
    void unwritableStoreRefusesTheLogin();
    void unreadableLeagueSettingsRefuseTheLogin();
    void loginRefusedByTheStoreWorksOnceTheStoreOpens();
    void loginRefusedByTheStoreWorksForAnotherRealm();
    void newLeagueMakesNoSettingsFileAtLogin();
    void refusedStoreLeavesTheLeagueSettingsAlone();
    void earlierLeagueSettingsAreCopiedAtLogin();
    void unreadableCurrencyHistoryRefusesTheLogin();
    // #577: data of an earlier version that could not be backed up.
    void failedBackupRefusesTheLoginUntilItIsMade();

private:
    std::shared_ptr<spdlog::logger> m_previous_logger;
    LoginTestBrowser m_browser;
};

namespace {

    // Invented, and recognisable in a log.
    const QString kStoredAccess = "fake-stored-access-token-1111";
    const QString kStoredRefresh = "fake-stored-refresh-token-2222";
    const QString kFreshAccess = "fake-fresh-access-token-3333";
    const QString kFreshRefresh = "fake-fresh-refresh-token-4444";
    // The held login's token once refreshed again, later in the run.
    const QString kRefreshedAccess = "fake-refreshed-access-token-aaaa";
    const QString kRefreshedRefresh = "fake-refreshed-refresh-token-bbbb";

    constexpr const char *kTokenUrl = "https://www.pathofexile.com/oauth/token";
    constexpr const char *kAuthorizeUrl = "https://www.pathofexile.com/oauth/authorize";
    // What the browser shows once the listener has taken a redirect: the same
    // page whether the login then succeeds or not (#409).
    constexpr const char *kCallbackText = "You can close this page and return to Acquisition.";

    // What the Authenticate button reads with a login held.
    constexpr const char *kReauthenticate = "Re-authenticate (as someone else).";

    // What the label beside it reads with a login held.
    QString authenticatedAs(const QString &account)
    {
        return QString("You are authenticated as \"%1\"").arg(account);
    }

    // What the dialog says while a refresh that failed waits to be tried
    // again.
    constexpr const char *kUnreachableError
        = "Could not refresh the stored login: the Path of Exile server could not be reached. "
          "Trying again.";

    // Everything logged while the scenario runs: the application's log and
    // Qt's own messages, in one text.
    std::mutex g_log_mutex;
    QString g_log;
    QtMessageHandler g_previous_handler = nullptr;

    void appendLog(const QString &line)
    {
        const std::lock_guard lock(g_log_mutex);
        g_log += line;
        g_log += '\n';
    }

    QString loggedText()
    {
        const std::lock_guard lock(g_log_mutex);
        return g_log;
    }

    void captureQtMessage(QtMsgType type, const QMessageLogContext &context, const QString &message)
    {
        appendLog("qt: " + message);
        if (g_previous_handler) {
            g_previous_handler(type, context, message);
        }
    }

    // The secrets among `secrets` that the log holds.
    QStringList leaked(const QStringList &secrets)
    {
        const QString log = loggedText();
        QStringList found;
        for (const QString &secret : secrets) {
            if (!secret.isEmpty() && log.contains(secret)) {
                found << secret;
            }
        }
        return found;
    }

    // A token endpoint reply: the body, with the rate-limit headers the
    // endpoint sends with every answer, errors included (N33).
    ScriptedNetwork::Answer tokenAnswer(int status, const QByteArray &body)
    {
        return {.body = body,
                .status = status,
                .headers = {{"Content-Type", "application/json"},
                            {"X-Rate-Limit-Policy", "token-request-limit"},
                            {"X-Rate-Limit-Rules", "Ip"},
                            {"X-Rate-Limit-Ip", "60:30:30"},
                            {"X-Rate-Limit-Ip-State", "1:30:0"}},
                .error = (status == 200) ? QNetworkReply::NoError
                                         : QNetworkReply::ProtocolInvalidOperationError};
    }

    // A granted token, as the token endpoint sends it for either grant.
    QByteArray grantedToken(const QString &access,
                            const QString &refresh,
                            int expires_in = 36000,
                            const QString &username = AppFixture::kAccount)
    {
        return QJsonDocument(
                   QJsonObject{{"access_token", access},
                               {"expires_in", expires_in},
                               {"token_type", "bearer"},
                               {"scope", "account:leagues account:characters account:stashes"},
                               {"username", username},
                               {"sub", "00000000-0000-4000-8000-000000000000"},
                               {"refresh_token", refresh}})
            .toJson(QJsonDocument::Compact);
    }

    QString globalStorePath(const AppFixture &fixture)
    {
        return fixture.dir.filePath("data/" + SqliteDataStore::MakeFilename("", ""));
    }

    // Stores a token the way OAuthManager stores the one it receives, as
    // after an earlier run. Only before the application is built.
    void storeToken(AppFixture &fixture, const QString &access, const QString &refresh)
    {
        const QVariantMap fields
            = QJsonDocument::fromJson(grantedToken(access, refresh)).object().toVariantMap();
        SqliteDataStore(globalStorePath(fixture))
            .Set(DataStore::ReplaceOnly::OAuthToken,
                 serializeTestToken(OAuthToken::fromTokens(fields)));
    }

    // The token in the global store on disk, if there is one. Read from a
    // thread of its own: SqliteDataStore names its connection by file and
    // thread, and the application's store holds that name on this thread.
    std::optional<OAuthToken> storedToken(const AppFixture &fixture)
    {
        QString stored;
        std::thread([&] {
            stored = SqliteDataStore(globalStorePath(fixture))
                         .Get(DataStore::ReplaceOnly::OAuthToken);
        }).join();
        if (stored.isEmpty()) {
            return std::nullopt;
        }
        return json::readOAuthToken(stored.toUtf8());
    }

    // The forms posted to the token endpoint so far, as sent.
    QList<QByteArray> tokenPosts(const AppFixture &fixture)
    {
        QList<QByteArray> bodies;
        for (const ScriptedNetwork::Request &request : fixture.network->requests()) {
            if ((request.op == QNetworkAccessManager::PostOperation)
                && (request.url.toString() == kTokenUrl)) {
                bodies << request.body;
            }
        }
        return bodies;
    }

    template<class Widget>
    Widget &child(const QWidget &parent, const char *name)
    {
        auto *widget = parent.findChild<Widget *>(name);
        if (!widget) {
            qFatal("tst_applogin: no widget named %s", name);
        }
        return *widget;
    }

    // What the browser does once the user has decided: it follows the
    // redirect to the application's loopback listener, with what the server
    // put in the query. Returns what the listener answered, empty if nothing
    // listened.
    // `query` is sent as written, already percent-encoded.
    QByteArray deliverRedirect(const QUrl &redirect, const QByteArray &query)
    {
        QTcpSocket socket;
        socket.connectToHost(QHostAddress::LocalHost, quint16(redirect.port()));
        // A refused connection ends the wait too: then nothing listens.
        (void) QTest::qWaitFor(
            [&] {
                return (socket.state() == QAbstractSocket::ConnectedState)
                       || (socket.error() != QAbstractSocket::UnknownSocketError);
            },
            5000);
        if (socket.state() != QAbstractSocket::ConnectedState) {
            return {};
        }
        socket.write("GET " + redirect.path(QUrl::FullyEncoded).toLatin1() + '?' + query
                     + " HTTP/1.1\r\nHost: 127.0.0.1:" + QByteArray::number(redirect.port())
                     + "\r\nConnection: close\r\n\r\n");
        QByteArray answer;
        // What was answered is the result, whether or not the listener closed.
        (void) QTest::qWaitFor(
            [&] {
                answer += socket.readAll();
                return socket.state() == QAbstractSocket::UnconnectedState;
            },
            5000);
        return answer + socket.readAll();
    }

    // What a scenario must end without: a request the script did not
    // answer, or a dialog box.
    QString surprises(const AppFixture &fixture)
    {
        QStringList found;
        for (const QString &url : fixture.network->unanswered()) {
            found << "unanswered request: " + url;
        }
        for (const QString &dialog : fixture.dialogs) {
            found << "dialog: " + dialog;
        }
        return found.join('\n');
    }

    // The scenario's end: none of `secrets` was logged, and the check would
    // have seen one. The control logs the first secret through the
    // application's logger at its lowest level and the last through Qt.
    void checkNoSecretLogged(const QStringList &secrets)
    {
        QCOMPARE(leaked(secrets), QStringList());
        spdlog::trace("leak check control: {}", secrets.first());
        QCOMPARE(leaked(secrets), QStringList{secrets.first()});
        qDebug("leak check control: %s", qPrintable(secrets.last()));
        QCOMPARE(leaked(secrets), (QStringList{secrets.first(), secrets.last()}));
    }

    // The authorize address the browser was asked to open, checked; its
    // state, code challenge and redirect, for what follows.
    struct Authorize
    {
        QString state;
        QString challenge;
        QUrl redirect;
    };

    std::optional<Authorize> checkAuthorizeUrl(const QUrl &url)
    {
        bool ok = false;
        [&] {
            QCOMPARE(url.toString(QUrl::RemoveQuery), QString(kAuthorizeUrl));
            const QUrlQuery asked(url);
            QCOMPARE(asked.queryItemValue("response_type"), QString("code"));
            QCOMPARE(asked.queryItemValue("client_id"), QString("acquisition"));
            QStringList scopes = asked.queryItemValue("scope", QUrl::FullyDecoded).split(' ');
            scopes.sort();
            QCOMPARE(scopes,
                     (QStringList{"account:characters", "account:leagues", "account:stashes"}));
            QCOMPARE(asked.queryItemValue("code_challenge_method"), QString("S256"));
            QVERIFY(!asked.queryItemValue("code_challenge").isEmpty());
            QVERIFY(!asked.queryItemValue("state").isEmpty());
            const QUrl redirect(asked.queryItemValue("redirect_uri", QUrl::FullyDecoded));
            QCOMPARE(redirect.scheme(), QString("http"));
            QCOMPARE(redirect.host(), QString("127.0.0.1"));
            QCOMPARE(redirect.path(), QString("/auth/path-of-exile"));
            QVERIFY(redirect.port() > 0);
            ok = true;
        }();
        if (!ok) {
            return std::nullopt;
        }
        const QUrlQuery asked(url);
        return Authorize{.state = asked.queryItemValue("state", QUrl::FullyDecoded),
                         .challenge = asked.queryItemValue("code_challenge", QUrl::FullyDecoded),
                         .redirect = QUrl(asked.queryItemValue("redirect_uri", QUrl::FullyDecoded))};
    }

} // namespace

void AppLoginTest::initTestCase()
{
    // The application's logger, built as logging::init builds it (F42): the
    // log panel attaches through the hub, and the capture sees every level.
    auto capture = std::make_shared<spdlog::sinks::callback_sink_mt>(
        [](const spdlog::details::log_msg &message) {
            appendLog(QString::fromUtf8(message.payload.data(), qsizetype(message.payload.size())));
        });
    auto hub = std::make_shared<spdlog::sinks::dist_sink_mt>();
    const std::vector<spdlog::sink_ptr> sinks{capture, hub};
    auto logger = std::make_shared<spdlog::logger>("main", sinks.begin(), sinks.end());
    logger->set_level(spdlog::level::trace);
    spdlog::register_logger(logger);
    m_previous_logger = spdlog::default_logger();
    spdlog::set_default_logger(logger);
    g_previous_handler = qInstallMessageHandler(captureQtMessage);
}

void AppLoginTest::cleanupTestCase()
{
    qInstallMessageHandler(g_previous_handler);
    spdlog::set_default_logger(m_previous_logger);
    spdlog::drop("main");
}

void AppLoginTest::init()
{
    // Before the application exists, so nothing it does can reach a browser.
    QDesktopServices::setUrlHandler("https", &m_browser, "open");
    QDesktopServices::setUrlHandler("http", &m_browser, "open");
}

void AppLoginTest::cleanup()
{
    QDesktopServices::unsetUrlHandler("https");
    QDesktopServices::unsetUrlHandler("http");
    if (QTest::currentTestFailed()) {
        fprintf(stderr, "--- the scenario's log ---\n%s\n", qPrintable(loggedText()));
    }
}

namespace {

    // How long the scenario below waits for a token request nobody answers,
    // in place of the request's own transfer timeout (kOAuthTokenTimeout).
    constexpr std::chrono::milliseconds kSilentWait{500};

    // Every request to the token endpoint carried its transfer timeout.
    void checkTokenRequestsCarryTheTimeout(const AppFixture &fixture)
    {
        for (const ScriptedNetwork::Request &request : fixture.network->requests()) {
            if (request.url.toString() == kTokenUrl) {
                QCOMPARE(request.transfer_timeout, kOAuthTokenTimeout);
            }
        }
    }

} // namespace

// The refresh of the stored login at start is taken and never answered: it
// ends at its transfer timeout, and the dialog says the server could not be
// reached. The token is kept, and the login with it: the button offers to
// authenticate as someone else.
//
// While the refresh is out, from the moment the dialog is built, the stored
// login is shown as held (#577): the dialog names its account and offers to
// authenticate as someone else, Login waits, and nothing is said.
void AppLoginTest::refreshWithNoAnswerAtStartIsSaid()
{
    AppFixture fixture([](AppFixture &f) {
        storeToken(f, kStoredAccess, kStoredRefresh);
        f.network->answer(kTokenUrl, ScriptedNetwork::Answer{.silent = true});
        f.network->silent_wait = kSilentWait;
    });
    LoginDialog &dialog = fixture.access().login();
    auto &login = child<QPushButton>(dialog, "loginButton");
    auto &error = child<QLabel>(dialog, "errorLabel");
    auto &authenticate = child<QPushButton>(dialog, "authenticateButton");
    auto &authenticated = child<QLabel>(dialog, "authenticateLabel");

    // No event has been processed since the application was built, and no
    // reply delivered. The login was being refreshed before the dialog was
    // built, so no stateChanged has told the dialog of it: it reads the
    // state when it is built.
    QCOMPARE(tokenPosts(fixture).size(), 1);
    QCOMPARE(fixture.access().oauth().state(), OAuthManager::LoginState::Renewing);
    QCOMPARE(authenticated.text(), authenticatedAs(AppFixture::kAccount));
    QCOMPARE(authenticate.text(), QString(kReauthenticate));
    QVERIFY(!login.isEnabled());
    QVERIFY(error.isHidden());
    QCOMPARE(error.text(), QString());

    QVERIFY(QTest::qWaitFor([&] { return !error.isHidden(); }, 10000));
    QCOMPARE(error.text(), QString(kUnreachableError));
    const auto stored = storedToken(fixture);
    QVERIFY(stored);
    QCOMPARE(stored->refresh_token.reveal(), kStoredRefresh);
    QVERIFY(!login.isEnabled());
    QCOMPARE(authenticate.text(), QString(kReauthenticate));
    checkTokenRequestsCarryTheTimeout(fixture);

    QCOMPARE(m_browser.opened, QList<QUrl>());
    QCOMPARE(surprises(fixture), QString());
    // The abandoned reply is not read for a body: Qt has closed it.
    QVERIFY(!loggedText().contains("device not open"));
    checkNoSecretLogged({kStoredAccess, kStoredRefresh});
}

// The code the server puts in the redirect may hold characters that the
// query escapes ('+', '/', '%', '=', '&'; a '+' itself stands for a space).
// The token endpoint receives the code itself, decoded once and encoded once.
void AppLoginTest::codeWithEscapesIsExchangedAsSent()
{
    AppFixture fixture([](AppFixture &f) {
        // Nobody is signed in: the one request to the token endpoint is the
        // exchange of the code.
        f.noStoredLogin();
        f.network->answer(kTokenUrl, tokenAnswer(200, grantedToken(kFreshAccess, kFreshRefresh)));
    });
    LoginDialog &dialog = fixture.access().login();
    auto &league = child<QComboBox>(dialog, "leagueComboBox");
    auto &login = child<QPushButton>(dialog, "loginButton");
    auto &authenticate = child<QPushButton>(dialog, "authenticateButton");

    QVERIFY(QTest::qWaitFor([&] { return league.count() == 2; }, 10000));
    authenticate.click();
    QCOMPARE(m_browser.opened.size(), 1);
    const auto authorize = checkAuthorizeUrl(m_browser.opened.first());
    QVERIFY(authorize);
    const QByteArray query = "code=a%2Bb%2Fc%3Dd%26e%25f%7Eg+h&state="
                             + QUrl::toPercentEncoding(authorize->state);
    QVERIFY(deliverRedirect(authorize->redirect, query).contains(kCallbackText));
    QVERIFY(QTest::qWaitFor([&] { return login.isEnabled(); }, 10000));
    const QList<QByteArray> posts = tokenPosts(fixture);
    QCOMPARE(posts.size(), 1);
    QCOMPARE(AppFixture::formField(posts[0], "code"), QString("a+b/c=d&e%f~g h"));

    QCOMPARE(surprises(fixture), QString());
}

namespace {

    constexpr const char *kPoe2List = "https://api.pathofexile.com/character/poe2";

} // namespace

// #643 from end to end: a user who has never used Path of Exile 2 here chooses
// `poe2`, logs in, and refreshes at once. The server counts requests for the
// character list as the real one does, two in ten seconds (N41), and nothing
// is refused: the login's request and the refresh's are the two. No stash is
// asked for and nothing goes to the website, with automatic shop updates on.
//
// The server's ten seconds are counted on the application's clock, the one
// its rate limiter waits on, so the scenario does not sit through them: the
// refresh that has to wait skips to the end of the limiter's wait
// (AppFixture::refresh), and a limiter that waited too short a time on that
// clock is refused as it would be by the real server.
void AppLoginTest::poe2LoginShowsItsCharacters()
{
    const QByteArray list = readScene("poe2-characters-two-leagues.json");
    int refused = 0;
    AppFixture fixture(
        [&](AppFixture &f) {
            f.removeAccountData();
            QSettings(f.dir.filePath("settings.ini"), QSettings::IniFormat)
                .setValue("shop_autoupdate", true);
            storeToken(f, kStoredAccess, kStoredRefresh);
            f.network->answer(kTokenUrl,
                              tokenAnswer(200, grantedToken(kFreshAccess, kFreshRefresh)));
            f.network->answer([&refused,
                               list,
                               clock = f.clock,
                               sent = QList<qint64>()](QNetworkAccessManager::Operation op,
                                                       const QUrl &url) mutable
                                  -> std::optional<ScriptedNetwork::Answer> {
                if (url.toString() != kPoe2List) {
                    return std::nullopt;
                }
                // In milliseconds of the application's clock.
                const qint64 now = clock->Now().count();
                sent.removeIf([&](qint64 t) { return now - t >= 10000; });
                if (op == QNetworkAccessManager::GetOperation) {
                    sent << now; // a HEAD is not counted
                }
                const QByteArray hits = QByteArray::number(sent.size());
                ScriptedNetwork::Answer answer{.body = list,
                                               .headers = {{"X-Rate-Limit-Policy",
                                                            "character-list-request-limit-poe2"},
                                                           {"X-Rate-Limit-Rules", "Account"},
                                                           {"X-Rate-Limit-Account",
                                                            "2:10:60,5:300:300"},
                                                           {"X-Rate-Limit-Account-State",
                                                            hits + ":10:0," + hits + ":300:0"},
                                                           {"Date", httpDateNow()}}};
                if (sent.size() > 2) {
                    ++refused;
                    answer.status = 429;
                    answer.error = QNetworkReply::UnknownContentError;
                    answer.headers << QNetworkReply::RawHeaderPair{"Retry-After", "60"};
                }
                return answer;
            });
        },
        AppFixture::Scene::Poe2Characters);
    LoginDialog &dialog = fixture.access().login();
    auto &login = child<QPushButton>(dialog, "loginButton");
    QVERIFY(QTest::qWaitFor([&] { return login.isEnabled(); }, 10000));
    child<QComboBox>(dialog, "realmComboBox").setCurrentText("poe2");
    QVERIFY(!login.isEnabled());
    QVERIFY(QTest::qWaitFor([&] { return login.isEnabled(); }, 10000));
    QCOMPARE(child<QComboBox>(dialog, "leagueComboBox").currentText(),
             QString(AppFixture::kPoe2League));
    saveTestScreenshot(dialog, "login");
    login.click();
    QVERIFY(fixture.access().hasSession());
    // The window says of the session what the login said.
    QVERIFY(fixture.statusText().contains(child<QLabel>(dialog, "realmNoteLabel").text()));
    QCOMPARE(fixture.tree().model()->rowCount(), 0);

    auto *fetch_list = fixture.window().findChild<QAction *>("actionFetchTabsList");
    QVERIFY(fetch_list);
    QVERIFY(QTest::qWaitFor([&] { return fixture.statusText().contains("Parsed"); }, 10000));
    QVERIFY(AppFixture::isClean(fixture.refresh([&] { fetch_list->trigger(); })));
    QCOMPARE(fixture.tree().model()->rowCount(), 6);
    QCOMPARE(refused, 0);
    QCOMPARE(fixture.apiRequests(),
             (QStringList{"GET /character/poe2", "HEAD /character/poe2", "GET /character/poe2"}));

    // One character's items. This refresh asks for the list a third time, and
    // the limiter holds it until the server allows it: eleven seconds from
    // the second reply, on the application's clock. Without the hold the
    // refresh is three requests, under a second.
    fixture.select("ExampleCharacter7");
    QAction &refresh_selected = fixture.menuAction("Refresh Selected");
    const std::chrono::milliseconds asked_at = fixture.clock->Now();
    QVERIFY(AppFixture::isClean(fixture.refresh([&] { refresh_selected.trigger(); })));
    QCOMPARE(refused, 0);
    QVERIFY(fixture.clock->Now() - asked_at > std::chrono::seconds(5));
    QVERIFY(fixture.row("Splintered Tower Shield").isValid());
    saveTestScreenshot(fixture.window(), "refreshed");

    QCOMPARE(fixture.apiRequests().filter("stash"), QStringList());
    QCOMPARE(fixture.websiteRequests().filter("/oauth/token").size(), 1);
    QCOMPARE(fixture.websiteRequests().size(), 1);
    QCOMPARE(fixture.access().shop().updates().size(), size_t(0));
    QCOMPARE(surprises(fixture), QString());
}

namespace {

    QString userStorePath(const AppFixture &f)
    {
        return QDir(f.dir.filePath("data"))
            .filePath(QString("userstore-%1.db").arg(AppFixture::kAccount));
    }

    // The file a version before schema 4 kept the settings of the session's
    // account and league in (#536).
    QString leagueSettingsPath(const AppFixture &f)
    {
        return QDir(f.dir.filePath("data"))
            .filePath(SqliteDataStore::MakeFilename(AppFixture::kAccount, AppFixture::kLeague));
    }

    // Runs `statements` on the user store through a connection of the
    // test's own.
    void runOnUserStore(const AppFixture &f, const QStringList &statements)
    {
        const QString connection = "applogin-userstore";
        {
            QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", connection);
            db.setDatabaseName(userStorePath(f));
            if (!db.open()) {
                qFatal("runOnUserStore: cannot open the user store");
            }
            QSqlQuery q(db);
            for (const QString &sql : statements) {
                if (!q.exec(sql)) {
                    qFatal("runOnUserStore: %s failed", qPrintable(sql));
                }
            }
            db.close();
        }
        QSqlDatabase::removeDatabase(connection);
    }

    QByteArray fileBytes(const QString &path)
    {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) {
            qFatal("fileBytes: cannot read %s", qPrintable(path));
        }
        return file.readAll();
    }

    // Every setting, as the application holds them.
    QVariantMap allSettings(const AppFixture &f)
    {
        QSettings &settings = f.access().settings();
        QVariantMap all;
        for (const QString &key : settings.allKeys()) {
            all.insert(key, settings.value(key));
        }
        return all;
    }

    // Every request made to the API but the login dialog's league list.
    QStringList apiRequestsBeyondLeagues(const AppFixture &fixture)
    {
        QStringList found;
        for (const ScriptedNetwork::Request &request : fixture.network->requests()) {
            if ((request.url.host() == "api.pathofexile.com")
                && !request.url.path().startsWith("/leagues")) {
                found << request.url.toString();
            }
        }
        return found;
    }

    // A stored login, the last run another account's in another league, and
    // the user's store for this account in the state `prepare` leaves it.
    AppFixture refusedStoreFixture(const std::function<void(AppFixture &)> &prepare)
    {
        return AppFixture([prepare](AppFixture &f) {
            storeToken(f, kStoredAccess, kStoredRefresh);
            f.network->answer(kTokenUrl,
                              tokenAnswer(200, grantedToken(kFreshAccess, kFreshRefresh)));
            QSettings settings(f.dir.filePath("settings.ini"), QSettings::IniFormat);
            settings.setValue("account", "PreviousAccount#1111");
            settings.setValue("league", "Standard");
            prepare(f);
        });
    }

    // Picks the scene's league and presses Login, as the user does, on a
    // store that cannot be used, and checks the refusal: no session, no
    // request to the API, what the store holds (its journal mode, version,
    // schema and rows) and the settings as they were before the press, and
    // the dialog still up, saying `said`, with Login offered again.
    void checkLoginRefused(AppFixture &fixture, const QString &said)
    {
        LoginDialog &dialog = fixture.access().login();
        auto &league = child<QComboBox>(dialog, "leagueComboBox");
        auto &login = child<QPushButton>(dialog, "loginButton");
        auto &error = child<QLabel>(dialog, "errorLabel");
        QVERIFY(QTest::qWaitFor([&] { return league.count() == 2; }, 10000));
        QVERIFY(QTest::qWaitFor([&] { return login.isEnabled(); }, 10000));
        league.setCurrentIndex(league.findText(AppFixture::kLeague));
        const QStringList content = dumpSqliteContent(userStorePath(fixture));
        const QVariantMap settings = allSettings(fixture);

        login.click();

        QVERIFY(!fixture.access().hasSession());
        QVERIFY(dialog.isVisible());
        QVERIFY(!error.isHidden());
        QCOMPARE(error.text(), said);
        QCOMPARE(login.text(), QString("Login"));
        QVERIFY(login.isEnabled());
        QCOMPARE(allSettings(fixture), settings);
        QCOMPARE(fixture.access().settings().value("account").toString(),
                 QString("PreviousAccount#1111"));
        // Nor does what the press left to the event loop start one: only a
        // session has a way to the API.
        settleEvents();
        QVERIFY(!fixture.access().hasSession());
        QCOMPARE(apiRequestsBeyondLeagues(fixture).join(' '), QString());
        QCOMPARE(dumpSqliteContent(userStorePath(fixture)), content);
        QCOMPARE(surprises(fixture), QString());
    }

    // The user store as version 0.18.12 left it: at schema 3, which has no
    // table for the settings of a league (#536). The tables it has are the
    // ones this build makes; the three of schema 4 and the one of 5 go.
    void leaveTheStoreAsVersion0_18_12(AppFixture &f)
    {
        runOnUserStore(f,
                       {"DROP TABLE leagues",
                        "DROP TABLE league_settings",
                        "DROP TABLE currency_history",
                        "DROP TABLE searches",
                        "PRAGMA user_version = 3"});
    }

    QString newerStoreMessage(const AppFixture &f)
    {
        return "The data for this account was written by a newer version of Acquisition, "
               "which this version cannot use. Please run that version or a later one. The "
               "file is:\n"
               + QDir::toNativeSeparators(userStorePath(f));
    }

} // namespace

namespace {

    // #295: a store a newer build wrote, left in `journal` mode, is not this
    // build's to read or write. Login is refused with what to do, nothing is
    // saved or written, and closing the dialog then leaves no window, so the
    // application quits.
    void checkNewerStoreRefusesTheLogin(const QString &journal)
    {
        AppFixture fixture = refusedStoreFixture([journal](AppFixture &f) {
            runOnUserStore(f, {"PRAGMA journal_mode=" + journal, "PRAGMA user_version = 6"});
        });
        checkLoginRefused(fixture, newerStoreMessage(fixture));

        // quitOnLastWindowClosed quits once no window is left; the signal
        // itself comes only from exec().
        QVERIFY(QApplication::quitOnLastWindowClosed());
        QVERIFY(fixture.access().login().close());
        QStringList visible;
        for (const QWidget *window : QApplication::topLevelWidgets()) {
            if (window->isVisible()) {
                visible << window->metaObject()->className();
            }
        }
        QCOMPARE(visible.join(' '), QString());
        QVERIFY(!fixture.access().hasSession());
        checkNoSecretLogged({kStoredAccess, kStoredRefresh, kFreshAccess, kFreshRefresh});
    }

} // namespace

// The journal mode is written in the file's header, so a store left in
// DELETE mode would change if it were opened for writing.
void AppLoginTest::newerStoreInDeleteModeRefusesTheLogin()
{
    checkNewerStoreRefusesTheLogin("DELETE");
}

void AppLoginTest::newerStoreInWalModeRefusesTheLogin()
{
    checkNewerStoreRefusesTheLogin("WAL");
}

// #295: a store that is not a database at all cannot be opened. Login is
// refused and points at the log, nothing is saved, and the file keeps every
// byte.
void AppLoginTest::unreadableStoreRefusesTheLogin()
{
    AppFixture fixture = refusedStoreFixture([](AppFixture &f) {
        QFile file(userStorePath(f));
        if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)
            || (file.write(QByteArray(4096, 'x')) != 4096)) {
            qFatal("unreadableStoreRefusesTheLogin: cannot overwrite the store");
        }
    });
    checkLoginRefused(fixture,
                      "The data for this account could not be opened or read; the log says why. "
                      "The file is:\n"
                          + QDir::toNativeSeparators(userStorePath(fixture)));
    QCOMPARE(fileBytes(userStorePath(fixture)), QByteArray(4096, 'x'));
    checkNoSecretLogged({kStoredAccess, kStoredRefresh, kFreshAccess, kFreshRefresh});
}

// #295: a store that cannot be written is found at the login, not by the
// first price or refresh that fails to save. Login is refused with what the
// user must do, and nothing is saved.
void AppLoginTest::unwritableStoreRefusesTheLogin()
{
    AppFixture fixture = refusedStoreFixture([](AppFixture &f) {
        QFile::setPermissions(userStorePath(f), QFile::ReadOwner | QFile::ReadUser);
    });
    {
        // Root, and some file systems, write whatever the permissions say.
        QFile probe(userStorePath(fixture));
        if (probe.open(QIODevice::ReadWrite | QIODevice::Append)) {
            QSKIP("the permissions cannot be enforced here (running as root?)");
        }
    }
    checkLoginRefused(fixture,
                      "The data for this account cannot be changed: Acquisition needs permission "
                      "to write the file and the folder it is in. The file is:\n"
                          + QDir::toNativeSeparators(userStorePath(fixture)));
    checkNoSecretLogged({kStoredAccess, kStoredRefresh, kFreshAccess, kFreshRefresh});
}

// #536: the settings an earlier version kept for the league are copied into
// the user store at its first login. A file of them that cannot be read is
// not taken for none: the login is refused and names that file, before
// anything is built or changed. The file keeps every byte and the store is
// not migrated, so the next login asks again.
void AppLoginTest::unreadableLeagueSettingsRefuseTheLogin()
{
    AppFixture fixture = refusedStoreFixture([](AppFixture &f) {
        leaveTheStoreAsVersion0_18_12(f);
        QFile settings(leagueSettingsPath(f));
        if (!settings.open(QIODevice::WriteOnly)
            || (settings.write(QByteArray(4096, 'x')) != 4096)) {
            qFatal("unreadableLeagueSettingsRefuseTheLogin: cannot write the file");
        }
    });
    QVERIFY(dumpSqliteContent(userStorePath(fixture)).contains("user_version 3"));
    checkLoginRefused(fixture,
                      "The settings of this account for this league (the forum shop, the Refresh "
                      "Checked tabs and the currency) could not be opened or read; the log says "
                      "why. The file is:\n"
                          + QDir::toNativeSeparators(leagueSettingsPath(fixture)));
    QCOMPARE(fileBytes(leagueSettingsPath(fixture)), QByteArray(4096, 'x'));
    checkNoSecretLogged({kStoredAccess, kStoredRefresh, kFreshAccess, kFreshRefresh});
}

namespace {

    // A login that the store refuses, for a file of the league's settings
    // that cannot be read (#536). The refusal built nothing and asked for no
    // game's data (#644), so the next login starts where the first did.
    void checkRefusedForTheLeagueFile(AppFixture &fixture)
    {
        checkLoginRefused(fixture,
                          "The settings of this account for this league (the forum shop, the "
                          "Refresh Checked tabs and the currency) could not be opened or read; the "
                          "log says why. The file is:\n"
                              + QDir::toNativeSeparators(leagueSettingsPath(fixture)));
        QCOMPARE(fixture.network->requested(QNetworkAccessManager::GetOperation, "repoe-fork"),
                 QStringList());
        QVERIFY(!fixture.access().gameDataLoaded());
    }

    void leaveALeagueFileThatCannotBeRead(AppFixture &f)
    {
        leaveTheStoreAsVersion0_18_12(f);
        QFile settings(leagueSettingsPath(f));
        if (!settings.open(QIODevice::WriteOnly)
            || (settings.write(QByteArray(4096, 'x')) != 4096)) {
            qFatal("leaveALeagueFileThatCannotBeRead: cannot write the file");
        }
    }

} // namespace

// #536, #644: a login the store refused is pressed again once the store
// opens, here once the file of an earlier version can be read, and gives
// the session: its settings copied, and the game data of its realm's game.
void AppLoginTest::loginRefusedByTheStoreWorksOnceTheStoreOpens()
{
    AppFixture fixture = refusedStoreFixture(leaveALeagueFileThatCannotBeRead);
    checkRefusedForTheLeagueFile(fixture);
    if (QTest::currentTestFailed()) {
        return;
    }

    QVERIFY(QFile::remove(leagueSettingsPath(fixture)));
    {
        TestDataStore settings(leagueSettingsPath(fixture));
        QVERIFY(settings.Set("shop", "123;456"));
    }
    LoginDialog &dialog = fixture.access().login();
    child<QPushButton>(dialog, "loginButton").click();

    QVERIFY2(fixture.access().hasSession(), qPrintable(child<QLabel>(dialog, "errorLabel").text()));
    QCOMPARE(fixture.access().shop().threads(), (QStringList{"123", "456"}));
    QVERIFY(QTest::qWaitFor([&] { return fixture.access().gameDataLoaded(); }, 10000));
    const QStringList asked = fixture.network->requested(QNetworkAccessManager::GetOperation,
                                                         "repoe-fork");
    QVERIFY(!asked.isEmpty());
    QCOMPARE(asked.filter("/poe2/"), QStringList());
    QCOMPARE(surprises(fixture), QString());
    checkNoSecretLogged({kStoredAccess, kStoredRefresh, kFreshAccess, kFreshRefresh});
}

// #536, #644: after a login the store refused, a login to a league of
// another realm, of the other game, gives the session. The data loaded is
// that game's alone, and the league that was refused is still not set up.
void AppLoginTest::loginRefusedByTheStoreWorksForAnotherRealm()
{
    AppFixture fixture = refusedStoreFixture(leaveALeagueFileThatCannotBeRead);
    checkRefusedForTheLeagueFile(fixture);
    if (QTest::currentTestFailed()) {
        return;
    }

    emit fixture.access().login().LoginRequested(
        makeTestIdentity(AppFixture::kAccount, AppFixture::kPoe2Realm, AppFixture::kPoe2League));

    QVERIFY(fixture.access().hasSession());
    QVERIFY(QTest::qWaitFor([&] { return fixture.access().gameDataLoaded(); }, 10000));
    const QStringList asked = fixture.network->requested(QNetworkAccessManager::GetOperation,
                                                         "repoe-fork");
    QVERIFY(!asked.isEmpty());
    QCOMPARE(asked.filter("https://repoe-fork.github.io/poe2/"), asked);
    QCOMPARE(querySqliteFile(userStorePath(fixture), "SELECT realm, league FROM leagues"),
             QStringList{QString("%1|%2").arg(AppFixture::kPoe2Realm, AppFixture::kPoe2League)});
    QCOMPARE(fileBytes(leagueSettingsPath(fixture)), QByteArray(4096, 'x'));
    QCOMPARE(surprises(fixture), QString());
    checkNoSecretLogged({kStoredAccess, kStoredRefresh, kFreshAccess, kFreshRefresh});
}

// #536: a league never played here has no settings yet. The login goes on,
// and no file is made for them: they are kept in the user store.
void AppLoginTest::newLeagueMakesNoSettingsFileAtLogin()
{
    AppFixture fixture = refusedStoreFixture(leaveTheStoreAsVersion0_18_12);
    LoginDialog &dialog = fixture.access().login();
    auto &league = child<QComboBox>(dialog, "leagueComboBox");
    auto &login = child<QPushButton>(dialog, "loginButton");
    auto &error = child<QLabel>(dialog, "errorLabel");
    QVERIFY(QTest::qWaitFor([&] { return league.count() == 2; }, 10000));
    QVERIFY(QTest::qWaitFor([&] { return login.isEnabled(); }, 10000));
    league.setCurrentIndex(league.findText(AppFixture::kLeague));

    login.click();

    QVERIFY2(fixture.access().hasSession(), qPrintable(error.text()));
    QVERIFY(!QFileInfo::exists(leagueSettingsPath(fixture)));
    QVERIFY(!QFileInfo::exists(leagueSettingsPath(fixture).chopped(5)));
    QCOMPARE(querySqliteFile(userStorePath(fixture), "SELECT realm, league FROM leagues"),
             QStringList{QString("%1|%2").arg(AppFixture::kRealm, AppFixture::kLeague)});
    QCOMPARE(surprises(fixture), QString());
    checkNoSecretLogged({kStoredAccess, kStoredRefresh, kFreshAccess, kFreshRefresh});
}

// #295: a login refused for the user store leaves the settings an earlier
// version kept for the league as they were.
void AppLoginTest::refusedStoreLeavesTheLeagueSettingsAlone()
{
    AppFixture fixture = refusedStoreFixture([](AppFixture &f) {
        runOnUserStore(f, {"PRAGMA user_version = 6"});
        TestDataStore settings(leagueSettingsPath(f));
        if (!settings.Set("shop", "123;456") || !settings.Set("shop_template", "[items]")) {
            qFatal("refusedStoreLeavesTheLeagueSettingsAlone: cannot write the settings");
        }
    });
    const QStringList settings = dumpSqliteContent(leagueSettingsPath(fixture));
    QVERIFY2(settings.contains("row data: shop|123;456"), qPrintable(settings.join('\n')));
    checkLoginRefused(fixture, newerStoreMessage(fixture));
    QCOMPARE(dumpSqliteContent(leagueSettingsPath(fixture)), settings);
    checkNoSecretLogged({kStoredAccess, kStoredRefresh, kFreshAccess, kFreshRefresh});
}

// #536: the first login of a version with schema 4, on the data version
// 0.18.12 left. The store is brought up to date and the league's settings
// are copied into it from the file that version kept them in, so the session
// has the shop it had. The file keeps every byte.
void AppLoginTest::earlierLeagueSettingsAreCopiedAtLogin()
{
    AppFixture fixture = refusedStoreFixture([](AppFixture &f) {
        leaveTheStoreAsVersion0_18_12(f);
        TestDataStore settings(leagueSettingsPath(f));
        if (!settings.Set("shop", "123;456") || !settings.Set("shop_template", "Mine: [items]")
            || !settings.Set("buyouts", "{}")
            || !runOnSqliteFile(leagueSettingsPath(f),
                                {"INSERT INTO currency (timestamp, value) VALUES (10, '1;0')"})) {
            qFatal("earlierLeagueSettingsAreCopiedAtLogin: cannot write the settings");
        }
    });
    const QByteArray file = fileBytes(leagueSettingsPath(fixture));
    LoginDialog &dialog = fixture.access().login();
    auto &league = child<QComboBox>(dialog, "leagueComboBox");
    auto &login = child<QPushButton>(dialog, "loginButton");
    auto &error = child<QLabel>(dialog, "errorLabel");
    QVERIFY(QTest::qWaitFor([&] { return league.count() == 2; }, 10000));
    QVERIFY(QTest::qWaitFor([&] { return login.isEnabled(); }, 10000));
    league.setCurrentIndex(league.findText(AppFixture::kLeague));

    login.click();

    QVERIFY2(fixture.access().hasSession(), qPrintable(error.text()));
    QCOMPARE(fixture.access().shop().threads(), (QStringList{"123", "456"}));
    QCOMPARE(fixture.access().shop().shop_template(), QString("Mine: [items]"));
    const QStringList stored = dumpSqliteContent(userStorePath(fixture));
    QVERIFY2(stored.contains("user_version 5"), qPrintable(stored.join('\n')));
    // What was copied, beside what the session has saved since; the
    // legacy store's prices in the file are not among them.
    const QStringList settings = dumpStoredSettings(userStorePath(fixture), AppFixture::identity());
    for (const char *copied :
         {"shop='123;456'", "shop_template='Mine: [items]'", "currency='1;0'"}) {
        QVERIFY2(settings.contains(copied), qPrintable(settings.join('\n')));
    }
    QVERIFY2(settings.filter("buyouts").isEmpty(), qPrintable(settings.join('\n')));
    QCOMPARE(fileBytes(leagueSettingsPath(fixture)), file);
    QCOMPARE(surprises(fixture), QString());
    checkNoSecretLogged({kStoredAccess, kStoredRefresh, kFreshAccess, kFreshRefresh});
}

// #295: a currency history that cannot be read refuses the login, as the
// other settings do, before every snapshot and export fails.
void AppLoginTest::unreadableCurrencyHistoryRefusesTheLogin()
{
    AppFixture fixture = refusedStoreFixture([](AppFixture &f) {
        leaveTheStoreAsVersion0_18_12(f);
        if (!runOnSqliteFile(leagueSettingsPath(f),
                             {"CREATE TABLE data(key TEXT PRIMARY KEY, value BLOB)",
                              "CREATE TABLE currency(timestamp INTEGER PRIMARY KEY)"})) {
            qFatal("unreadableCurrencyHistoryRefusesTheLogin: cannot write the settings");
        }
    });
    const QStringList settings = dumpSqliteContent(leagueSettingsPath(fixture));
    checkLoginRefused(fixture,
                      "The settings of this account for this league (the forum shop, the Refresh "
                      "Checked tabs and the currency) could not be opened or read; the log says "
                      "why. The file is:\n"
                          + QDir::toNativeSeparators(leagueSettingsPath(fixture)));
    QCOMPARE(dumpSqliteContent(leagueSettingsPath(fixture)), settings);
    checkNoSecretLogged({kStoredAccess, kStoredRefresh, kFreshAccess, kFreshRefresh});
}

namespace {

    // The version that last used the data, in the scenario.
    constexpr const char *kEarlierVersion = "0.18.10";

    // Where the backups folder is made (#292): a file there is in the way.
    QString backupsFolderPath(const AppFixture &f)
    {
        return f.dir.filePath("backups");
    }

    // The version recorded in the global store on disk. Read from a thread
    // of its own, as storedToken() reads.
    QString storedVersion(const AppFixture &fixture)
    {
        QString stored;
        std::thread([&] {
            stored = SqliteDataStore(globalStorePath(fixture)).Get(DataStore::ReplaceOnly::Version);
        }).join();
        return stored;
    }

} // namespace

// #577: the data of an earlier version is backed up before this version
// uses it. When the backup cannot be made, here because a file has the
// backups folder's name, the application stays open and every Login is refused
// with what happened and what to do; the user store is not opened, so not
// migrated, and the version is not recorded. Started again with the
// obstacle gone, the backup is made, of the store as the earlier version
// left it, the version is recorded, and Login gives the session.
void AppLoginTest::failedBackupRefusesTheLoginUntilItIsMade()
{
    QByteArray store_bytes;
    AppFixture fixture = refusedStoreFixture([&store_bytes](AppFixture &f) {
        SqliteDataStore(globalStorePath(f)).Set(DataStore::ReplaceOnly::Version, kEarlierVersion);
        // A store this version migrates at login.
        runOnUserStore(f, {"PRAGMA user_version = 2"});
        store_bytes = fileBytes(userStorePath(f));
        QFile obstacle(backupsFolderPath(f));
        if (!obstacle.open(QIODevice::WriteOnly) || (obstacle.write("in the way") != 10)) {
            qFatal("failedBackupRefusesTheLoginUntilItIsMade: cannot write the obstacle");
        }
    });
    checkLoginRefused(
        fixture,
        "The data of an earlier version of Acquisition could not be backed up, so no account is "
        "opened until it is: no account's data is read, changed or brought up to date. The log "
        "says what failed. Make sure the disk has free space and that Acquisition may write to "
        "the folder, then quit Acquisition and start it again. The folder is:\n"
            + QDir::toNativeSeparators(QDir(fixture.dir.path()).absolutePath()));
    QCOMPARE(fileBytes(userStorePath(fixture)), store_bytes);
    QVERIFY(dumpSqliteContent(userStorePath(fixture)).contains("user_version 2"));
    QCOMPARE(storedVersion(fixture), QString(kEarlierVersion));
    QVERIFY(QFileInfo(backupsFolderPath(fixture)).isFile());
    QVERIFY2(loggedText().contains(backupsFolderPath(fixture)), qPrintable(loggedText()));

    fixture.restart([](AppFixture &f) {
        if (!QFile::remove(backupsFolderPath(f))) {
            qFatal("failedBackupRefusesTheLoginUntilItIsMade: cannot remove the obstacle");
        }
        f.network->answer(kTokenUrl,
                          tokenAnswer(200, grantedToken(kRefreshedAccess, kRefreshedRefresh)));
    });
    const QString backup = fixture.dir.filePath(QString("backups/data-backup-") + kEarlierVersion);
    QCOMPARE(QDir(fixture.dir.path()).entryList({"data-backup*"}, QDir::AllEntries), QStringList());
    QCOMPARE(QDir(fixture.dir.filePath("backups")).entryList({"data-backup*"}, QDir::AllEntries),
             QStringList{QFileInfo(backup).fileName()});
    QCOMPARE(fileBytes(QDir(backup).filePath(QFileInfo(userStorePath(fixture)).fileName())),
             store_bytes);
    QCOMPARE(storedVersion(fixture), QString(APP_VERSION_STRING));

    LoginDialog &dialog = fixture.access().login();
    auto &league = child<QComboBox>(dialog, "leagueComboBox");
    auto &login = child<QPushButton>(dialog, "loginButton");
    auto &error = child<QLabel>(dialog, "errorLabel");
    QVERIFY(QTest::qWaitFor([&] { return league.count() == 2; }, 10000));
    QVERIFY(QTest::qWaitFor([&] { return login.isEnabled(); }, 10000));
    league.setCurrentIndex(league.findText(AppFixture::kLeague));
    login.click();
    QVERIFY2(fixture.access().hasSession(), qPrintable(error.text()));
    // The store is the session's now: migrated.
    QVERIFY(!dumpSqliteContent(userStorePath(fixture)).contains("user_version 2"));
    QCOMPARE(surprises(fixture), QString());
    checkNoSecretLogged({kStoredAccess,
                         kStoredRefresh,
                         kFreshAccess,
                         kFreshRefresh,
                         kRefreshedAccess,
                         kRefreshedRefresh});
}

ACQ_TEST_GUI_SCENARIO_MAIN(AppLoginTest)
#include "tst_applogin.moc"
