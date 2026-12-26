// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz
// Decisions: network-redesign

// Logging in, step 1 of the release smoke list (RELEASE.md, "The smoke
// list"; #380), on the real Application (appfixture.h): the login dialog,
// the OAuth manager and the token store are the application's own. One
// scenario per process.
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
//
// Nor was a login that fails in the browser ever captured. A denied
// authorization is the redirect RFC 6749 describes (4.1.2.1: `error`,
// `error_description`, `state`), and a refused code exchange is a 400
// `invalid_grant` in the same error body; both descriptions are invented,
// and so is the 503 with a page for a body.

#include <QTest>

#include <QCryptographicHash>
#include <QDesktopServices>
#include <QHostAddress>
#include <QPushButton>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTcpServer>
#include <QTcpSocket>
#include <QUrlQuery>

#include <map>
#include <mutex>
#include <string>
#include <thread>

#include <spdlog/sinks/callback_sink.h>
#include <spdlog/sinks/dist_sink.h>
#include <spdlog/spdlog.h>

#include "appfixture.h"
#include "datastore/sqlitedatastore.h"
#include "oauthtestaccess.h"
#include "replytimeout.h"
#include "shop.h"
#include "testsuite.h"
#include "util/oauthtoken.h"
#include "util/spdlog_qt.h"
#include "version_defines.h"
#include "viewtranscript.h"
#include "workertestaccess.h"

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

    void theLoginWindowIsAnOrdinaryWindowOnMacOS();
    void storedTokenIsRefreshedAndLogsIn();
    void browserLoginStoresTheTokenAndLogsIn();
    void rejectedStoredTokenIsDroppedAndSaid();
    void unreachableServerKeepsTheStoredToken();
    void serverErrorKeepsTheStoredToken();
    void otherRefusalEndsTheStoredLogin();
    void storedLoginRefusedWhileTheBrowserIsOut();
    void refreshRefusedDuringARunEndsTheLogin();
    void failedReauthenticationKeepsTheLogin();
    void redirectWithWrongStateEndsTheAttempt();
    void deniedInTheBrowserIsShown();
    void refusedCodeExchangeIsShown();
    void failedCodeExchangeIsShown();
    void refusedReauthenticationKeepsTheLogin();
    void secondAuthenticateReplacesTheFirst();
    void redirectForAnAbandonedAttemptIsRefused();
    void loginEndsAWaitingBrowserLogin();
    void refusedLoginLeavesTheBrowserLoginWaiting();
    void refreshWhileTheBrowserIsOutLeavesItWaiting();
    void failedRefreshWhileTheBrowserIsOutLeavesItWaiting();
    void loginDuringTheCodeExchangeKeepsTheSession();
    void secondAuthenticateDuringTheCodeExchange();
    void staleRefreshLeavesANewerLoginAlone();
    void redirectDuringARefreshIsTaken();
    void replayedRedirectIsNotExchangedAgain();
    void tokensInARedirectAreNotTaken();
    void heldLoginIsRefreshedOnTimeAfterAnAbandonedExchange();
    void exchangeWithNoAnswerEndsTheAttempt();
    void refreshWithNoAnswerAtStartIsSaid();
    void codeWithEscapesIsExchangedAsSent();
    void refreshWithoutARefreshTokenKeepsTheOneHeld();
    void refreshThatFailsIsTriedAgain();
    void realmChangeAbandonsTheEarlierLeagueRequest();
    void leagueListFailureIsClearedByTheNextRealm();
    void unreadableLeagueListIsAnError();
    void emptyLeagueListIsAnError();
    void loginWaitsForTheLeagueList();
    void signInErrorKeepsTheLeagueError();
    void firstRunSavesTheLeagueOnlyOnceChosen();
    void leagueListIsAskedForOnceForEachChoiceOfRealm();
    void newRealmsListIsWaitedForWhenTheEarlierIsDropped();
    void leagueListErrorStandsUntilTheNextAnswer();
    void savedLeagueIsShownThoughNoListHasIt();
    void poe2AsksForItsLeaguesOnceSignedIn();
    void poe2AnswerIsKeptWhileAnotherRealmIsChosen();
    void poe2LeaguesAreThoseOfTheAccountSignedIn();
    void poe2ListWithoutALeagueIsKept();
    void poe2ListThatFailsIsAskedAgainAfterAWait();
    void poe2ListRefusedForTheTokenIsAskedAgain();
    void poe2ListTooSoonWaitsAsToldBeforeAskingAgain();
    void poe2WaitOutlastsARestart();
    void poe2WaitAsksToAuthenticateOnlyWhileNobodyIsSignedIn();
    void savedPoe2LeagueIsChosenOnlyWhileItIsListed();
    void leavingPoe2OnceSignedInGetsTheLeagueList();
    void poe2LoginShowsItsCharacters();
    void apiRejectionRenewsTheLogin();
    void refusedRenewalEndsTheLoginInTheSession();
    // #577: Login follows the login's state.
    void loginIsWithdrawnWhenTheHeldLoginIsRefused();
    void loginWaitsWhileTheLoginIsRenewed();
    void loginWithAnExpiredAccessTokenLogsIn();
    void pressOfLoginWithoutAnActiveLoginLogsNobodyIn();
    void accountShownAndLoggedInIsTheOneHeld();
    // #295: a login whose account data cannot be used.
    void newerStoreInDeleteModeRefusesTheLogin();
    void newerStoreInWalModeRefusesTheLogin();
    void unreadableStoreRefusesTheLogin();
    void unwritableStoreRefusesTheLogin();
    void refusedStoreLeavesTheBrowserLoginWaiting();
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
    const QString kCode = "fake-authorization-code-5555";
    const QString kForgedCode = "fake-forged-authorization-code-6666";
    const QString kSecondCode = "fake-second-authorization-code-7777";
    const QString kAbandonedCode = "fake-abandoned-authorization-code-8888";
    // Another account's login, as the browser sign-in of someone else gives.
    const QString kOtherAccount = "OtherAccount#1111";
    const QString kOtherAccess = "fake-other-access-token-9999";
    const QString kOtherRefresh = "fake-other-refresh-token-0000";
    // The held login's token once refreshed again, later in the run.
    const QString kRefreshedAccess = "fake-refreshed-access-token-aaaa";
    const QString kRefreshedRefresh = "fake-refreshed-refresh-token-bbbb";
    // The other account's token once refreshed.
    const QString kOtherRefreshedAccess = "fake-other-refreshed-access-token-cccc";
    const QString kOtherRefreshedRefresh = "fake-other-refreshed-refresh-token-dddd";

    constexpr const char *kTokenUrl = "https://www.pathofexile.com/oauth/token";
    constexpr const char *kAuthorizeUrl = "https://www.pathofexile.com/oauth/authorize";
    // What the browser shows once the listener has taken a redirect: the same
    // page whether the login then succeeds or not (#409).
    constexpr const char *kCallbackText = "You can close this page and return to Acquisition.";

    // What the Authenticate button reads: with no login held, while the
    // browser is out, and with a login held.
    constexpr const char *kAuthenticate = "Authenticate";
    constexpr const char *kAuthenticating = "Authenticating...";
    constexpr const char *kReauthenticate = "Re-authenticate (as someone else).";

    // What the label beside it reads with no login held, and with one.
    constexpr const char *kNotAuthenticated = "You must be authenticated to login.";
    QString authenticatedAs(const QString &account)
    {
        return QString("You are authenticated as \"%1\"").arg(account);
    }

    // What the dialog says when the browser's reply carries a state that is
    // not this attempt's.
    constexpr const char *kWrongStateError
        = "Authentication failed: the reply from the browser did not match this login attempt.";

    // When the token endpoint refuses the code, in the scenarios' words.
    constexpr const char *kRefusedCode
        = R"({"error":"invalid_grant","error_description":"Authorization code is invalid"})";
    constexpr const char *kRefusedCodeError
        = "Authentication failed: invalid_grant (Authorization code is invalid)";

    // And when the redirect was this attempt's but no token came of it, nor
    // an error the server named.
    constexpr const char *kNoTokenError
        = "Authentication failed: no token was received from Path of Exile.";

    // What the dialog says when the server refuses the stored login, and
    // while a refresh that failed any other way waits to be tried again.
    constexpr const char *kRefusedLoginError
        = "The stored login was refused by Path of Exile. Please authenticate again.";
    constexpr const char *kUnreachableError
        = "Could not refresh the stored login: the Path of Exile server could not be reached. "
          "Trying again.";

    // What the log says when an answer of the token endpoint arrives that
    // nothing waits for any more, and when a refresh of the login held fails.
    constexpr const char *kAnswerIgnoredLog
        = "OAuth: ignoring an answer of the token endpoint nothing waits for";
    constexpr const char *kRefreshFailedLog = "OAuth: the refresh failed";
    // And when the server refuses it (#500).
    constexpr const char *kRefreshRefusedLog = "OAuth: the server refused the login";

    // The token endpoint's refusal of a refresh token (N46).
    constexpr const char *kInvalidGrant
        = R"({"error":"invalid_grant",)"
          R"("error_description":"Refresh token doesn't exist or has expired"})";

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

    // The names of a form's fields; a field without a value ("a&b=1") is
    // named all the same.
    QStringList fieldNames(const QByteArray &form)
    {
        QStringList names;
        for (const QByteArray &pair : form.split('&')) {
            const qsizetype equals = pair.indexOf('=');
            names << QString::fromUtf8((equals < 0) ? pair : pair.first(equals));
        }
        return names;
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

    QByteArray deliverRedirect(const QUrl &redirect, const QUrlQuery &query)
    {
        return deliverRedirect(redirect, query.toString(QUrl::FullyEncoded).toLatin1());
    }

    // The redirect after the user has approved: the code and the state.
    QByteArray deliverRedirect(const QUrl &redirect, const QString &code, const QString &state)
    {
        QUrlQuery query;
        query.addQueryItem("code", code);
        query.addQueryItem("state", state);
        return deliverRedirect(redirect, query);
    }

    // True while the login listens on the port `redirect` names: a browser
    // sent there would be answered. Asked of the login's own listener, not
    // by connecting: a port nobody listens on takes Windows seconds to
    // refuse. Every scenario that asks it of a closed port has first seen it
    // true of the same port while the login waited.
    bool listensFor(const AppFixture &fixture, const QUrl &redirect)
    {
        const auto servers = fixture.access().oauth().findChildren<QTcpServer *>();
        return std::ranges::any_of(servers, [&](const QTcpServer *server) {
            return server->isListening() && (server->serverPort() == redirect.port());
        });
    }

    // The S256 challenge of a PKCE verifier, as the authorize address carries it.
    QString challengeOf(const QString &verifier)
    {
        return QString::fromLatin1(
            QCryptographicHash::hash(verifier.toLatin1(), QCryptographicHash::Sha256)
                .toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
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

// #799: on macOS a dialog is a panel, which is put behind another window when
// its desktop is come back to. The login window stands alone, so there it is
// an ordinary window; elsewhere it stays the dialog it was.
void AppLoginTest::theLoginWindowIsAnOrdinaryWindowOnMacOS()
{
    AppFixture fixture([](AppFixture &) {});
    const LoginDialog &dialog = fixture.access().login();
#ifdef Q_OS_MACOS
    QCOMPARE(dialog.windowType(), Qt::Window);
    QVERIFY(!dialog.windowFlags().testFlag(Qt::WindowMaximizeButtonHint));
#else
    QCOMPARE(dialog.windowType(), Qt::Dialog);
#endif
}

// A token stored by an earlier run is refreshed as the application starts;
// once the leagues are in, Login gives a session for the account the token
// names and the league the user picked.
void AppLoginTest::storedTokenIsRefreshedAndLogsIn()
{
    AppFixture fixture([](AppFixture &f) {
        storeToken(f, kStoredAccess, kStoredRefresh);
        // The last run was another account's, in another league: the
        // session's account comes from the token, its league from the user.
        QSettings settings(f.dir.filePath("settings.ini"), QSettings::IniFormat);
        settings.setValue("account", "PreviousAccount#1111");
        settings.setValue("league", "Standard");
        f.network->answer(kTokenUrl, tokenAnswer(200, grantedToken(kFreshAccess, kFreshRefresh)));
    });
    LoginDialog &dialog = fixture.access().login();
    auto &league = child<QComboBox>(dialog, "leagueComboBox");
    auto &login = child<QPushButton>(dialog, "loginButton");
    auto &error = child<QLabel>(dialog, "errorLabel");
    auto &authenticated = child<QLabel>(dialog, "authenticateLabel");

    // One refresh grant, without the user, from the stored refresh token.
    QVERIFY(QTest::qWaitFor([&] { return login.isEnabled(); }, 10000));
    const QList<QByteArray> posts = tokenPosts(fixture);
    QCOMPARE(posts.size(), 1);
    QCOMPARE(AppFixture::formField(posts[0], "grant_type"), QString("refresh_token"));
    QCOMPARE(AppFixture::formField(posts[0], "refresh_token"), kStoredRefresh);
    QCOMPARE(AppFixture::formField(posts[0], "client_id"), QString("acquisition"));
    // The server refuses a refresh that carries an empty client_secret.
    QVERIFY2(!fieldNames(posts[0]).contains("client_secret"), posts[0].constData());
    QCOMPARE(authenticated.text(),
             QString("You are authenticated as \"%1\"").arg(AppFixture::kAccount));
    // The refresh token rotates on every refresh (N33): the new one is kept.
    const auto stored = storedToken(fixture);
    QVERIFY(stored);
    QCOMPARE(stored->refresh_token.reveal(), kFreshRefresh);
    QCOMPARE(stored->access_token.reveal(), kFreshAccess);

    // The leagues arrive, and the user picks one.
    QVERIFY(QTest::qWaitFor([&] { return league.count() == 2; }, 10000));
    QCOMPARE(league.currentText(), QString("Standard"));
    league.setCurrentIndex(league.findText(AppFixture::kLeague));
    login.click();

    QVERIFY2(fixture.access().hasSession(), qPrintable(error.text()));
    QCOMPARE(fixture.access().identity().account(), QString(AppFixture::kAccount));
    QCOMPARE(fixture.access().identity().realm(), QString(AppFixture::kRealm));
    QCOMPARE(fixture.access().identity().league(), QString(AppFixture::kLeague));
    // The accepted login is saved for the next launch.
    QCOMPARE(fixture.access().settings().value("account").toString(), QString(AppFixture::kAccount));
    QCOMPARE(fixture.access().settings().value("realm").toString(), QString(AppFixture::kRealm));
    QCOMPARE(fixture.access().settings().value("league").toString(), QString(AppFixture::kLeague));
    QVERIFY(!dialog.isVisible());
    QVERIFY(fixture.window().isVisible());
    // The leagues the dialog had are those a trade link can be for (#798).
    const auto &trade_league = child<QComboBox>(fixture.window(), "tradeLeagueComboBox");
    QCOMPARE(trade_league.count(), 2);
    QCOMPARE(trade_league.currentText(), QString(AppFixture::kLeague));
    // The session is that account's in that league: its cached tabs load.
    QVERIFY(QTest::qWaitFor([&] { return fixture.tree().model()->rowCount() == 3; }, 10000));

    QCOMPARE(m_browser.opened, QList<QUrl>());
    QCOMPARE(surprises(fixture), QString());
    checkNoSecretLogged({kStoredAccess, kStoredRefresh, kFreshAccess, kFreshRefresh});
}

// No token: the user authenticates in the browser. The application opens the
// authorize page with PKCE and a loopback redirect, exchanges the code the
// redirect brings, stores the token, and Login gives a session.
void AppLoginTest::browserLoginStoresTheTokenAndLogsIn()
{
    AppFixture fixture([](AppFixture &f) {
        f.network->answer(kTokenUrl, tokenAnswer(200, grantedToken(kFreshAccess, kFreshRefresh)));
    });
    LoginDialog &dialog = fixture.access().login();
    auto &league = child<QComboBox>(dialog, "leagueComboBox");
    auto &login = child<QPushButton>(dialog, "loginButton");
    auto &error = child<QLabel>(dialog, "errorLabel");
    auto &authenticate = child<QPushButton>(dialog, "authenticateButton");
    auto &authenticated = child<QLabel>(dialog, "authenticateLabel");

    // Nothing stored, so nothing is refreshed and Login waits.
    QVERIFY(QTest::qWaitFor([&] { return league.count() == 2; }, 10000));
    QVERIFY(!login.isEnabled());
    QCOMPARE(tokenPosts(fixture), QList<QByteArray>());
    QCOMPARE(storedToken(fixture).has_value(), false);

    authenticate.click();
    QCOMPARE(m_browser.opened.size(), 1);
    const auto authorize = checkAuthorizeUrl(m_browser.opened.first());
    QVERIFY(authorize);
    QVERIFY(listensFor(fixture, authorize->redirect));
    // Nothing is exchanged before the browser comes back.
    QCOMPARE(tokenPosts(fixture), QList<QByteArray>());

    const QByteArray answered = deliverRedirect(authorize->redirect, kCode, authorize->state);
    QVERIFY2(answered.contains(kCallbackText), answered.constData());
    QVERIFY(QTest::qWaitFor([&] { return login.isEnabled(); }, 10000));

    // The code is exchanged once, with the verifier the challenge was made from.
    const QList<QByteArray> posts = tokenPosts(fixture);
    QCOMPARE(posts.size(), 1);
    QCOMPARE(AppFixture::formField(posts[0], "grant_type"), QString("authorization_code"));
    QCOMPARE(AppFixture::formField(posts[0], "code"), kCode);
    QCOMPARE(AppFixture::formField(posts[0], "client_id"), QString("acquisition"));
    QCOMPARE(AppFixture::formField(posts[0], "redirect_uri"), authorize->redirect.toString());
    const QString verifier = AppFixture::formField(posts[0], "code_verifier");
    QVERIFY(!verifier.startsWith("(no field"));
    QCOMPARE(challengeOf(verifier), authorize->challenge);

    QCOMPARE(authenticated.text(),
             QString("You are authenticated as \"%1\"").arg(AppFixture::kAccount));
    const auto stored = storedToken(fixture);
    QVERIFY(stored);
    QCOMPARE(stored->access_token.reveal(), kFreshAccess);
    QCOMPARE(stored->refresh_token.reveal(), kFreshRefresh);
    QCOMPARE(stored->username, QString(AppFixture::kAccount));
    // The listener is closed once access is granted: the same redirect again
    // would find nobody listening, and nothing more is exchanged.
    QVERIFY(!listensFor(fixture, authorize->redirect));
    QCOMPARE(tokenPosts(fixture).size(), 1);

    league.setCurrentIndex(league.findText(AppFixture::kLeague));
    login.click();
    QVERIFY2(fixture.access().hasSession(), qPrintable(error.text()));
    QCOMPARE(fixture.access().identity().account(), QString(AppFixture::kAccount));
    QCOMPARE(fixture.access().identity().league(), QString(AppFixture::kLeague));
    QVERIFY(QTest::qWaitFor([&] { return fixture.tree().model()->rowCount() == 3; }, 10000));

    QCOMPARE(m_browser.opened.size(), 1);
    QCOMPARE(surprises(fixture), QString());
    checkNoSecretLogged({kCode, verifier, kFreshAccess, kFreshRefresh});
}

namespace {

    // The server rejects the stored token's refresh (N46, #402): the dialog says
    // the stored login was refused, the token is removed from the store, and
    // authenticating in the browser is offered. The next start, in the same data
    // directory, has no token to refresh and asks the token endpoint for nothing.
    void checkRefusedStoredTokenIsDropped(const char *refusal, const LoginTestBrowser &browser)
    {
        AppFixture fixture([&](AppFixture &f) {
            storeToken(f, kStoredAccess, kStoredRefresh);
            f.network->answer(kTokenUrl, tokenAnswer(400, refusal));
        });
        {
            LoginDialog &dialog = fixture.access().login();
            auto &league = child<QComboBox>(dialog, "leagueComboBox");
            auto &login = child<QPushButton>(dialog, "loginButton");
            auto &error = child<QLabel>(dialog, "errorLabel");
            auto &authenticate = child<QPushButton>(dialog, "authenticateButton");
            auto &authenticated = child<QLabel>(dialog, "authenticateLabel");

            QVERIFY(QTest::qWaitFor([&] { return league.count() == 2; }, 10000));
            QVERIFY(QTest::qWaitFor([&] { return !error.isHidden(); }, 10000));
            QCOMPARE(error.text(), QString(kRefusedLoginError));
            QCOMPARE(tokenPosts(fixture).size(), 1);
            QCOMPARE(AppFixture::formField(tokenPosts(fixture)[0], "refresh_token"), kStoredRefresh);
            QCOMPARE(storedToken(fixture).has_value(), false);

            QVERIFY(!login.isEnabled());
            login.click(); // a disabled button takes no click
            QVERIFY(!fixture.access().hasSession());
            QVERIFY(authenticate.isEnabled());
            QCOMPARE(authenticate.text(), QString(kAuthenticate));
            QCOMPARE(authenticated.text(), QString("You must be authenticated to login."));
            QCOMPARE(surprises(fixture), QString());
        }

        // The next start. Its script has no answer for the token endpoint: a
        // refresh would be a surprise.
        fixture.restart();
        {
            LoginDialog &dialog = fixture.access().login();
            auto &league = child<QComboBox>(dialog, "leagueComboBox");
            auto &login = child<QPushButton>(dialog, "loginButton");
            auto &error = child<QLabel>(dialog, "errorLabel");

            QVERIFY(QTest::qWaitFor([&] { return league.count() == 2; }, 10000));
            QCOMPARE(tokenPosts(fixture), QList<QByteArray>());
            QVERIFY(error.isHidden());
            QVERIFY(!login.isEnabled());
            QCOMPARE(surprises(fixture), QString());
        }

        QCOMPARE(browser.opened, QList<QUrl>());
        checkNoSecretLogged({kStoredAccess, kStoredRefresh});
    }

} // namespace

// The server refuses the stored token with invalid_grant (N46, #402).
void AppLoginTest::rejectedStoredTokenIsDroppedAndSaid()
{
    checkRefusedStoredTokenIsDropped(kInvalidGrant, m_browser);
}

namespace {

    // A refresh of the stored token that fails without the server refusing
    // the token (#402): the dialog says the server could not be reached and
    // that it tries again (#500), and the token is kept. The login is still
    // held, so the dialog names its account and offers to authenticate as
    // someone else (#577). The next start refreshes it again, and with the
    // endpoint answering it logs in.
    void checkFailedRefreshKeepsTheToken(const ScriptedNetwork::Answer &failure,
                                         const LoginTestBrowser &browser)
    {
        AppFixture fixture([&](AppFixture &f) {
            storeToken(f, kStoredAccess, kStoredRefresh);
            f.network->answer(kTokenUrl, failure);
        });
        {
            LoginDialog &dialog = fixture.access().login();
            auto &league = child<QComboBox>(dialog, "leagueComboBox");
            auto &login = child<QPushButton>(dialog, "loginButton");
            auto &error = child<QLabel>(dialog, "errorLabel");
            auto &authenticate = child<QPushButton>(dialog, "authenticateButton");
            auto &authenticated = child<QLabel>(dialog, "authenticateLabel");

            QVERIFY(QTest::qWaitFor([&] { return league.count() == 2; }, 10000));
            QVERIFY(QTest::qWaitFor([&] { return !error.isHidden(); }, 10000));
            QCOMPARE(error.text(), QString(kUnreachableError));
            QCOMPARE(tokenPosts(fixture).size(), 1);
            const auto stored = storedToken(fixture);
            QVERIFY(stored);
            QCOMPARE(stored->refresh_token.reveal(), kStoredRefresh);
            QCOMPARE(stored->access_token.reveal(), kStoredAccess);

            QVERIFY(!login.isEnabled());
            QVERIFY(!fixture.access().hasSession());
            QVERIFY(authenticate.isEnabled());
            QCOMPARE(authenticated.text(), authenticatedAs(AppFixture::kAccount));
            QCOMPARE(authenticate.text(), QString(kReauthenticate));
            QCOMPARE(surprises(fixture), QString());
        }

        fixture.restart([](AppFixture &f) {
            f.network->answer(kTokenUrl,
                              tokenAnswer(200, grantedToken(kFreshAccess, kFreshRefresh)));
        });
        {
            LoginDialog &dialog = fixture.access().login();
            auto &login = child<QPushButton>(dialog, "loginButton");
            auto &error = child<QLabel>(dialog, "errorLabel");

            QVERIFY(QTest::qWaitFor([&] { return login.isEnabled(); }, 10000));
            QCOMPARE(tokenPosts(fixture).size(), 1);
            QCOMPARE(AppFixture::formField(tokenPosts(fixture)[0], "refresh_token"), kStoredRefresh);
            QVERIFY(error.isHidden());
            QCOMPARE(surprises(fixture), QString());
        }

        QCOMPARE(browser.opened, QList<QUrl>());
        checkNoSecretLogged({kStoredAccess, kStoredRefresh, kFreshAccess, kFreshRefresh});
    }

} // namespace

// The token endpoint cannot be reached: no status, no headers, no body.
void AppLoginTest::unreachableServerKeepsTheStoredToken()
{
    checkFailedRefreshKeepsTheToken({.status = 0, .error = QNetworkReply::ConnectionRefusedError},
                                    m_browser);
}

// The token endpoint answers with a server error, and not in JSON.
void AppLoginTest::serverErrorKeepsTheStoredToken()
{
    checkFailedRefreshKeepsTheToken({.body = "<html><body>Service Unavailable</body></html>",
                                     .status = 503,
                                     .headers = {{"Content-Type", "text/html"}},
                                     .error = QNetworkReply::ServiceUnavailableError},
                                    m_browser);
}

// The token endpoint refuses the request with another error. Any refusal
// is final, as it is later in the run (#500): asking again would be refused
// again, so the login has ended and the token goes.
void AppLoginTest::otherRefusalEndsTheStoredLogin()
{
    checkRefusedStoredTokenIsDropped(
        R"({"error":"invalid_request",)"
        R"("error_description":"The grant type was not specified in the request"})",
        m_browser);
}

// The user presses Authenticate before the refresh of the stored login has
// been answered, and the answer is a refusal: the dialog says so and the
// token is dropped, but the browser login is not what failed. Its button
// still reads "Authenticating...", and its redirect logs in.
void AppLoginTest::storedLoginRefusedWhileTheBrowserIsOut()
{
    AppFixture fixture([](AppFixture &f) {
        storeToken(f, kStoredAccess, kStoredRefresh);
        // Every token request but the first is the code exchange.
        f.network->answer(kTokenUrl, tokenAnswer(200, grantedToken(kFreshAccess, kFreshRefresh)));
        // The first is the refresh (the rule added last is asked first).
        f.network->answer(
            [refused = false](QNetworkAccessManager::Operation,
                              const QUrl &url) mutable -> std::optional<ScriptedNetwork::Answer> {
                if (refused || (url.toString() != kTokenUrl)) {
                    return std::nullopt;
                }
                refused = true;
                return tokenAnswer(400, kInvalidGrant);
            });
    });
    LoginDialog &dialog = fixture.access().login();
    auto &login = child<QPushButton>(dialog, "loginButton");
    auto &error = child<QLabel>(dialog, "errorLabel");
    auto &authenticate = child<QPushButton>(dialog, "authenticateButton");
    auto &authenticated = child<QLabel>(dialog, "authenticateLabel");

    // No event has been processed since the application was built: the
    // refresh is on its way and its answer has not come.
    QCOMPARE(tokenPosts(fixture).size(), 1);
    QVERIFY(error.isHidden());
    authenticate.click();
    QCOMPARE(m_browser.opened.size(), 1);
    const auto authorize = checkAuthorizeUrl(m_browser.opened.first());
    QVERIFY(authorize);

    QVERIFY(QTest::qWaitFor([&] { return !error.isHidden(); }, 10000));
    QCOMPARE(error.text(), QString(kRefusedLoginError));
    QCOMPARE(storedToken(fixture).has_value(), false);
    QCOMPARE(authenticate.text(), QString(kAuthenticating));
    QVERIFY(!login.isEnabled());

    QVERIFY(deliverRedirect(authorize->redirect, kCode, authorize->state).contains(kCallbackText));
    QVERIFY(QTest::qWaitFor([&] { return login.isEnabled(); }, 10000));
    const QList<QByteArray> posts = tokenPosts(fixture);
    QCOMPARE(posts.size(), 2);
    QCOMPARE(AppFixture::formField(posts[0], "grant_type"), QString("refresh_token"));
    QCOMPARE(AppFixture::formField(posts[1], "code"), kCode);
    QCOMPARE(authenticated.text(),
             QString("You are authenticated as \"%1\"").arg(AppFixture::kAccount));
    const auto stored = storedToken(fixture);
    QVERIFY(stored);
    QCOMPARE(stored->refresh_token.reveal(), kFreshRefresh);

    QCOMPARE(m_browser.opened.size(), 1);
    QCOMPARE(surprises(fixture), QString());
    checkNoSecretLogged({kStoredAccess,
                         kStoredRefresh,
                         kCode,
                         AppFixture::formField(posts[1], "code_verifier"),
                         kFreshAccess,
                         kFreshRefresh});
}

// A refresh the server refuses later in the run, when the token it granted
// is about to expire, ends the login as at start (#500): the dialog says so,
// the token leaves the store, and it is not refreshed again.
void AppLoginTest::refreshRefusedDuringARunEndsTheLogin()
{
    AppFixture fixture([](AppFixture &f) {
        // Every token request but the first is the refresh, and is refused.
        f.network->answer(kTokenUrl, tokenAnswer(400, kInvalidGrant));
        // The first is the code exchange (the rule added last is asked
        // first). The token it grants expires in two seconds, shorter than
        // the lead time, so the refresh comes at half its life: a second
        // after the grant.
        f.network->answer(
            [granted = false](QNetworkAccessManager::Operation,
                              const QUrl &url) mutable -> std::optional<ScriptedNetwork::Answer> {
                if (granted || (url.toString() != kTokenUrl)) {
                    return std::nullopt;
                }
                granted = true;
                return tokenAnswer(200, grantedToken(kFreshAccess, kFreshRefresh, 2));
            });
    });
    LoginDialog &dialog = fixture.access().login();
    auto &league = child<QComboBox>(dialog, "leagueComboBox");
    auto &login = child<QPushButton>(dialog, "loginButton");
    auto &error = child<QLabel>(dialog, "errorLabel");
    auto &authenticate = child<QPushButton>(dialog, "authenticateButton");

    QVERIFY(QTest::qWaitFor([&] { return league.count() == 2; }, 10000));
    authenticate.click();
    QCOMPARE(m_browser.opened.size(), 1);
    const auto authorize = checkAuthorizeUrl(m_browser.opened.first());
    QVERIFY(authorize);
    QVERIFY(deliverRedirect(authorize->redirect, kCode, authorize->state).contains(kCallbackText));
    QVERIFY(QTest::qWaitFor([&] { return login.isEnabled(); }, 10000));

    // The refresh, and its rejection.
    QVERIFY(QTest::qWaitFor([&] { return tokenPosts(fixture).size() == 2; }, 10000));
    QCOMPARE(AppFixture::formField(tokenPosts(fixture)[1], "grant_type"), QString("refresh_token"));
    QVERIFY(QTest::qWaitFor([] { return loggedText().contains(kRefreshRefusedLog); }, 10000));
    QVERIFY(!error.isHidden());
    QCOMPARE(error.text(), QString(kRefusedLoginError));
    // A refusal is final (N46): the refresh is not tried again.
    QCOMPARE(OAuthTestAccess(fixture.access().oauth()).refreshDue().has_value(), false);
    QCOMPARE(fixture.access().oauth().state(), OAuthManager::LoginState::Ended);
    QCOMPARE(storedToken(fixture).has_value(), false);

    QCOMPARE(m_browser.opened.size(), 1);
    QCOMPARE(surprises(fixture), QString());
    checkNoSecretLogged({kCode,
                         AppFixture::formField(tokenPosts(fixture)[0], "code_verifier"),
                         kFreshAccess,
                         kFreshRefresh});
}

// With a login held (the stored token, refreshed at start), authenticating
// again fails: the dialog says why, the button offers to re-authenticate as
// before, and the login that was held still logs in.
void AppLoginTest::failedReauthenticationKeepsTheLogin()
{
    AppFixture fixture([](AppFixture &f) {
        storeToken(f, kStoredAccess, kStoredRefresh);
        f.network->answer(kTokenUrl, tokenAnswer(200, grantedToken(kFreshAccess, kFreshRefresh)));
    });
    LoginDialog &dialog = fixture.access().login();
    auto &league = child<QComboBox>(dialog, "leagueComboBox");
    auto &login = child<QPushButton>(dialog, "loginButton");
    auto &error = child<QLabel>(dialog, "errorLabel");
    auto &authenticate = child<QPushButton>(dialog, "authenticateButton");
    const QString reauthenticate = "Re-authenticate (as someone else).";

    QVERIFY(QTest::qWaitFor([&] { return league.count() == 2; }, 10000));
    QVERIFY(QTest::qWaitFor([&] { return login.isEnabled(); }, 10000));
    QCOMPARE(authenticate.text(), reauthenticate);

    authenticate.click();
    QCOMPARE(authenticate.text(), QString(kAuthenticating));
    QCOMPARE(m_browser.opened.size(), 1);
    const auto authorize = checkAuthorizeUrl(m_browser.opened.first());
    QVERIFY(authorize);
    QVERIFY(deliverRedirect(authorize->redirect, kForgedCode, authorize->state + "-forged")
                .contains(kCallbackText));
    QVERIFY(QTest::qWaitFor([&] { return !error.isHidden(); }, 10000));
    QCOMPARE(error.text(), QString(kWrongStateError));
    QCOMPARE(authenticate.text(), reauthenticate);
    QVERIFY(authenticate.isEnabled());
    // Only the refresh at start went to the token endpoint.
    QCOMPARE(tokenPosts(fixture).size(), 1);
    const auto stored = storedToken(fixture);
    QVERIFY(stored);
    QCOMPARE(stored->refresh_token.reveal(), kFreshRefresh);

    QVERIFY(login.isEnabled());
    league.setCurrentIndex(league.findText(AppFixture::kLeague));
    login.click();
    QVERIFY2(fixture.access().hasSession(), qPrintable(error.text()));
    QCOMPARE(fixture.access().identity().account(), QString(AppFixture::kAccount));

    QCOMPARE(m_browser.opened.size(), 1);
    QCOMPARE(surprises(fixture), QString());
    checkNoSecretLogged({kForgedCode, kStoredAccess, kStoredRefresh, kFreshAccess, kFreshRefresh});
}

// A redirect whose state is not the one the application sent is not
// exchanged, and the attempt ends there (#401): the dialog says why and
// offers Authenticate again, and the listener is closed, so the genuine
// redirect that follows is not answered. Authenticating again logs in: the
// listener was there, and the check told the two redirects apart.
void AppLoginTest::redirectWithWrongStateEndsTheAttempt()
{
    AppFixture fixture([](AppFixture &f) {
        f.network->answer(kTokenUrl, tokenAnswer(200, grantedToken(kFreshAccess, kFreshRefresh)));
    });
    LoginDialog &dialog = fixture.access().login();
    auto &league = child<QComboBox>(dialog, "leagueComboBox");
    auto &login = child<QPushButton>(dialog, "loginButton");
    auto &error = child<QLabel>(dialog, "errorLabel");
    auto &authenticate = child<QPushButton>(dialog, "authenticateButton");

    QVERIFY(QTest::qWaitFor([&] { return league.count() == 2; }, 10000));
    QCOMPARE(authenticate.text(), QString(kAuthenticate));
    authenticate.click();
    QCOMPARE(m_browser.opened.size(), 1);
    const auto first = checkAuthorizeUrl(m_browser.opened.first());
    QVERIFY(first);
    QVERIFY(listensFor(fixture, first->redirect));

    const QString forged_state = first->state + "-forged";
    QVERIFY(deliverRedirect(first->redirect, kForgedCode, forged_state).contains(kCallbackText));
    // The application has seen the redirect and refused it, and says so.
    QVERIFY(QTest::qWaitFor([&] { return !error.isHidden(); }, 10000));
    QCOMPARE(error.text(), QString(kWrongStateError));
    QCOMPARE(authenticate.text(), QString(kAuthenticate));
    QVERIFY(authenticate.isEnabled());
    QCOMPARE(tokenPosts(fixture), QList<QByteArray>());
    QCOMPARE(storedToken(fixture).has_value(), false);
    QVERIFY(!login.isEnabled());
    QVERIFY(!fixture.access().hasSession());

    // The attempt is over: the genuine redirect would find nobody listening.
    QVERIFY(!listensFor(fixture, first->redirect));
    QCOMPARE(tokenPosts(fixture), QList<QByteArray>());
    QVERIFY(!login.isEnabled());

    // Authenticating again starts afresh, and only its code is exchanged.
    authenticate.click();
    QCOMPARE(m_browser.opened.size(), 2);
    QVERIFY(error.isHidden());
    const auto second = checkAuthorizeUrl(m_browser.opened.last());
    QVERIFY(second);
    const QByteArray answered = deliverRedirect(second->redirect, kSecondCode, second->state);
    QVERIFY2(answered.contains(kCallbackText), answered.constData());
    QVERIFY(QTest::qWaitFor([&] { return login.isEnabled(); }, 10000));
    const QList<QByteArray> posts = tokenPosts(fixture);
    QCOMPARE(posts.size(), 1);
    QCOMPARE(AppFixture::formField(posts[0], "code"), kSecondCode);
    QVERIFY(error.isHidden());
    QVERIFY(!fixture.access().hasSession());

    QCOMPARE(m_browser.opened.size(), 2);
    QCOMPARE(surprises(fixture), QString());
    checkNoSecretLogged({kForgedCode,
                         kCode,
                         kSecondCode,
                         AppFixture::formField(posts[0], "code_verifier"),
                         kFreshAccess,
                         kFreshRefresh});
}

// The user refuses the request in the browser: the redirect carries an error
// instead of a code (#401). The dialog shows the server's error and offers
// Authenticate again; nothing is exchanged, and the attempt is over.
void AppLoginTest::deniedInTheBrowserIsShown()
{
    // No answer for the token endpoint: an exchange would be a surprise.
    AppFixture fixture;
    LoginDialog &dialog = fixture.access().login();
    auto &league = child<QComboBox>(dialog, "leagueComboBox");
    auto &login = child<QPushButton>(dialog, "loginButton");
    auto &error = child<QLabel>(dialog, "errorLabel");
    auto &authenticate = child<QPushButton>(dialog, "authenticateButton");

    QVERIFY(QTest::qWaitFor([&] { return league.count() == 2; }, 10000));
    authenticate.click();
    QCOMPARE(m_browser.opened.size(), 1);
    const auto authorize = checkAuthorizeUrl(m_browser.opened.first());
    QVERIFY(authorize);
    QVERIFY(listensFor(fixture, authorize->redirect));

    QUrlQuery denied;
    denied.addQueryItem("error", "access_denied");
    denied.addQueryItem("error_description", "The user denied the request");
    denied.addQueryItem("state", authorize->state);
    QVERIFY(deliverRedirect(authorize->redirect, denied).contains(kCallbackText));
    QVERIFY(QTest::qWaitFor([&] { return !error.isHidden(); }, 10000));
    QCOMPARE(error.text(),
             QString("Authentication failed: access_denied (The user denied the request)"));
    // The server's words are shown as written, not rendered.
    QCOMPARE(error.textFormat(), Qt::PlainText);
    QCOMPARE(authenticate.text(), QString(kAuthenticate));
    QVERIFY(authenticate.isEnabled());
    QVERIFY(!login.isEnabled());
    QCOMPARE(storedToken(fixture).has_value(), false);

    // The attempt is over: a redirect with a code would find nobody
    // listening.
    QVERIFY(!listensFor(fixture, authorize->redirect));
    QCOMPARE(tokenPosts(fixture), QList<QByteArray>());
    QVERIFY(!login.isEnabled());

    // An error in a redirect that is not the attempt's own is nobody's word:
    // the dialog reports the mismatch, not the text the redirect brought.
    authenticate.click();
    QCOMPARE(m_browser.opened.size(), 2);
    QVERIFY(error.isHidden());
    const auto second = checkAuthorizeUrl(m_browser.opened.last());
    QVERIFY(second);
    QUrlQuery forged;
    forged.addQueryItem("error", "access_denied");
    forged.addQueryItem("error_description", "Forged words");
    forged.addQueryItem("state", second->state + "-forged");
    QVERIFY(deliverRedirect(second->redirect, forged).contains(kCallbackText));
    QVERIFY(QTest::qWaitFor([&] { return !error.isHidden(); }, 10000));
    QCOMPARE(error.text(), QString(kWrongStateError));
    QCOMPARE(tokenPosts(fixture), QList<QByteArray>());
    QVERIFY(!login.isEnabled());
    QVERIFY(!fixture.access().hasSession());

    QCOMPARE(m_browser.opened.size(), 2);
    QCOMPARE(surprises(fixture), QString());
    checkNoSecretLogged({kCode, authorize->state, second->state});
}

// The token endpoint refuses the code the redirect brought (#401): the dialog
// shows the server's error and offers Authenticate again, and no token is
// stored. A redirect without a code, next, is told apart from that. The
// third attempt, which the endpoint grants, logs in.
void AppLoginTest::refusedCodeExchangeIsShown()
{
    AppFixture fixture(
        [](AppFixture &f) { f.network->answer(kTokenUrl, tokenAnswer(400, kRefusedCode)); });
    LoginDialog &dialog = fixture.access().login();
    auto &league = child<QComboBox>(dialog, "leagueComboBox");
    auto &login = child<QPushButton>(dialog, "loginButton");
    auto &error = child<QLabel>(dialog, "errorLabel");
    auto &authenticate = child<QPushButton>(dialog, "authenticateButton");
    auto &authenticated = child<QLabel>(dialog, "authenticateLabel");

    QVERIFY(QTest::qWaitFor([&] { return league.count() == 2; }, 10000));
    authenticate.click();
    QCOMPARE(m_browser.opened.size(), 1);
    const auto first = checkAuthorizeUrl(m_browser.opened.first());
    QVERIFY(first);

    // The listener takes the redirect: only the exchange can refuse the code.
    QVERIFY(deliverRedirect(first->redirect, kCode, first->state).contains(kCallbackText));
    QVERIFY(QTest::qWaitFor([&] { return !error.isHidden(); }, 10000));
    QCOMPARE(error.text(), QString(kRefusedCodeError));
    QCOMPARE(authenticate.text(), QString(kAuthenticate));
    QVERIFY(authenticate.isEnabled());
    QCOMPARE(tokenPosts(fixture).size(), 1);
    QCOMPARE(AppFixture::formField(tokenPosts(fixture)[0], "code"), kCode);
    const QString first_verifier = AppFixture::formField(tokenPosts(fixture)[0], "code_verifier");
    QCOMPARE(storedToken(fixture).has_value(), false);
    QVERIFY(!login.isEnabled());
    QCOMPARE(authenticated.text(), QString("You must be authenticated to login."));

    // The next attempt's redirect brings the state and no code. Nothing
    // is exchanged, and the dialog does not repeat the server's words from
    // the attempt before.
    authenticate.click();
    QCOMPARE(m_browser.opened.size(), 2);
    QVERIFY(error.isHidden());
    const auto codeless = checkAuthorizeUrl(m_browser.opened.last());
    QVERIFY(codeless);
    QUrlQuery no_code;
    no_code.addQueryItem("state", codeless->state);
    QVERIFY(deliverRedirect(codeless->redirect, no_code).contains(kCallbackText));
    QVERIFY(QTest::qWaitFor([&] { return !error.isHidden(); }, 10000));
    QCOMPARE(error.text(), QString(kNoTokenError));
    QCOMPARE(authenticate.text(), QString(kAuthenticate));
    QCOMPARE(tokenPosts(fixture).size(), 1);

    // The endpoint grants the next attempt's code.
    fixture.network->answer(kTokenUrl, tokenAnswer(200, grantedToken(kFreshAccess, kFreshRefresh)));
    authenticate.click();
    QCOMPARE(m_browser.opened.size(), 3);
    QVERIFY(error.isHidden());
    const auto second = checkAuthorizeUrl(m_browser.opened.last());
    QVERIFY(second);
    QVERIFY(deliverRedirect(second->redirect, kSecondCode, second->state).contains(kCallbackText));
    QVERIFY(QTest::qWaitFor([&] { return login.isEnabled(); }, 10000));
    const QList<QByteArray> posts = tokenPosts(fixture);
    QCOMPARE(posts.size(), 2);
    QCOMPARE(AppFixture::formField(posts[1], "code"), kSecondCode);
    // Each attempt has its own verifier.
    const QString second_verifier = AppFixture::formField(posts[1], "code_verifier");
    QCOMPARE(challengeOf(second_verifier), second->challenge);
    QCOMPARE(authenticated.text(),
             QString("You are authenticated as \"%1\"").arg(AppFixture::kAccount));
    const auto stored = storedToken(fixture);
    QVERIFY(stored);
    QCOMPARE(stored->refresh_token.reveal(), kFreshRefresh);
    QVERIFY(error.isHidden());

    QCOMPARE(m_browser.opened.size(), 3);
    QCOMPARE(surprises(fixture), QString());
    checkNoSecretLogged(
        {kCode, kSecondCode, first_verifier, second_verifier, kFreshAccess, kFreshRefresh});
}

// The code exchange fails without the server naming an error (a 503 with a
// page for a body): the dialog says no token was received, nothing is stored,
// and Authenticate is offered again.
void AppLoginTest::failedCodeExchangeIsShown()
{
    AppFixture fixture([](AppFixture &f) {
        f.network->answer(kTokenUrl,
                          {.body = "<html><body>Service Unavailable</body></html>",
                           .status = 503,
                           .headers = {{"Content-Type", "text/html"}},
                           .error = QNetworkReply::ServiceUnavailableError});
    });
    LoginDialog &dialog = fixture.access().login();
    auto &league = child<QComboBox>(dialog, "leagueComboBox");
    auto &login = child<QPushButton>(dialog, "loginButton");
    auto &error = child<QLabel>(dialog, "errorLabel");
    auto &authenticate = child<QPushButton>(dialog, "authenticateButton");

    QVERIFY(QTest::qWaitFor([&] { return league.count() == 2; }, 10000));
    authenticate.click();
    QCOMPARE(m_browser.opened.size(), 1);
    const auto authorize = checkAuthorizeUrl(m_browser.opened.first());
    QVERIFY(authorize);
    QVERIFY(deliverRedirect(authorize->redirect, kCode, authorize->state).contains(kCallbackText));
    QVERIFY(QTest::qWaitFor([&] { return !error.isHidden(); }, 10000));
    QCOMPARE(error.text(), QString(kNoTokenError));
    QCOMPARE(authenticate.text(), QString(kAuthenticate));
    QCOMPARE(tokenPosts(fixture).size(), 1);
    QCOMPARE(storedToken(fixture).has_value(), false);
    QVERIFY(!login.isEnabled());
    QVERIFY(!fixture.access().hasSession());

    QCOMPARE(m_browser.opened.size(), 1);
    QCOMPARE(surprises(fixture), QString());
    checkNoSecretLogged({kCode, AppFixture::formField(tokenPosts(fixture)[0], "code_verifier")});
}

// With a login held (the stored token, refreshed at start), authenticating
// again is refused at the code exchange: the dialog says why, the button
// offers to re-authenticate as before, and the login that was held is still
// the one in the store and still logs in.
void AppLoginTest::refusedReauthenticationKeepsTheLogin()
{
    AppFixture fixture([](AppFixture &f) {
        storeToken(f, kStoredAccess, kStoredRefresh);
        // Every token request but the first is the code exchange.
        f.network->answer(kTokenUrl, tokenAnswer(400, kRefusedCode));
        // The first is the refresh at start (the rule added last is asked
        // first).
        f.network->answer(
            [granted = false](QNetworkAccessManager::Operation,
                              const QUrl &url) mutable -> std::optional<ScriptedNetwork::Answer> {
                if (granted || (url.toString() != kTokenUrl)) {
                    return std::nullopt;
                }
                granted = true;
                return tokenAnswer(200, grantedToken(kFreshAccess, kFreshRefresh));
            });
    });
    LoginDialog &dialog = fixture.access().login();
    auto &league = child<QComboBox>(dialog, "leagueComboBox");
    auto &login = child<QPushButton>(dialog, "loginButton");
    auto &error = child<QLabel>(dialog, "errorLabel");
    auto &authenticate = child<QPushButton>(dialog, "authenticateButton");
    const QString reauthenticate = "Re-authenticate (as someone else).";

    QVERIFY(QTest::qWaitFor([&] { return league.count() == 2; }, 10000));
    QVERIFY(QTest::qWaitFor([&] { return login.isEnabled(); }, 10000));
    QCOMPARE(authenticate.text(), reauthenticate);

    authenticate.click();
    QCOMPARE(authenticate.text(), QString(kAuthenticating));
    QCOMPARE(m_browser.opened.size(), 1);
    const auto authorize = checkAuthorizeUrl(m_browser.opened.first());
    QVERIFY(authorize);
    QVERIFY(deliverRedirect(authorize->redirect, kCode, authorize->state).contains(kCallbackText));
    QVERIFY(QTest::qWaitFor([&] { return !error.isHidden(); }, 10000));
    QCOMPARE(error.text(), QString(kRefusedCodeError));
    QCOMPARE(authenticate.text(), reauthenticate);
    QVERIFY(authenticate.isEnabled());
    const QList<QByteArray> posts = tokenPosts(fixture);
    QCOMPARE(posts.size(), 2);
    QCOMPARE(AppFixture::formField(posts[1], "code"), kCode);
    // The refused exchange has put nothing in the place of the login held.
    const auto stored = storedToken(fixture);
    QVERIFY(stored);
    QCOMPARE(stored->refresh_token.reveal(), kFreshRefresh);
    QCOMPARE(stored->access_token.reveal(), kFreshAccess);

    QVERIFY(login.isEnabled());
    league.setCurrentIndex(league.findText(AppFixture::kLeague));
    login.click();
    QVERIFY2(fixture.access().hasSession(), qPrintable(error.text()));
    QCOMPARE(fixture.access().identity().account(), QString(AppFixture::kAccount));

    QCOMPARE(m_browser.opened.size(), 1);
    QCOMPARE(surprises(fixture), QString());
    checkNoSecretLogged({kStoredAccess,
                         kStoredRefresh,
                         kCode,
                         AppFixture::formField(posts[1], "code_verifier"),
                         kFreshAccess,
                         kFreshRefresh});
}

// The browser never comes back (#401): the button stays usable while it reads
// "Authenticating...", and pressing it again drops the attempt and opens the
// browser afresh. The first attempt's redirect, arriving late, finds nobody
// listening; the second attempt's logs in.
void AppLoginTest::secondAuthenticateReplacesTheFirst()
{
    AppFixture fixture([](AppFixture &f) {
        f.network->answer(kTokenUrl, tokenAnswer(200, grantedToken(kFreshAccess, kFreshRefresh)));
    });
    LoginDialog &dialog = fixture.access().login();
    auto &league = child<QComboBox>(dialog, "leagueComboBox");
    auto &login = child<QPushButton>(dialog, "loginButton");
    auto &error = child<QLabel>(dialog, "errorLabel");
    auto &authenticate = child<QPushButton>(dialog, "authenticateButton");
    auto &authenticated = child<QLabel>(dialog, "authenticateLabel");

    QVERIFY(QTest::qWaitFor([&] { return league.count() == 2; }, 10000));
    authenticate.click();
    QCOMPARE(m_browser.opened.size(), 1);
    const auto first = checkAuthorizeUrl(m_browser.opened.first());
    QVERIFY(first);
    QVERIFY(listensFor(fixture, first->redirect));
    QCOMPARE(authenticate.text(), QString(kAuthenticating));
    QVERIFY(authenticate.isEnabled());

    authenticate.click();
    QCOMPARE(m_browser.opened.size(), 2);
    const auto second = checkAuthorizeUrl(m_browser.opened.last());
    QVERIFY(second);
    QVERIFY(listensFor(fixture, second->redirect));
    QCOMPARE(authenticate.text(), QString(kAuthenticating));
    QVERIFY(authenticate.isEnabled());
    // The second attempt is another login: its own state, its own verifier.
    QVERIFY(second->state != first->state);
    QVERIFY(second->challenge != first->challenge);
    if (second->redirect.port() == first->redirect.port()) {
        // Then the late redirect reaches the second listener, which is the
        // case redirectForAnAbandonedAttemptIsRefused covers.
        QSKIP("the system gave the second listener the first one's port");
    }

    // The first attempt's redirect would arrive late: nobody listens for it,
    // and the second attempt goes on waiting.
    QVERIFY(!listensFor(fixture, first->redirect));
    QCOMPARE(tokenPosts(fixture), QList<QByteArray>());
    QCOMPARE(authenticate.text(), QString(kAuthenticating));
    QVERIFY(error.isHidden());
    QVERIFY(!login.isEnabled());

    const QByteArray answered = deliverRedirect(second->redirect, kCode, second->state);
    QVERIFY2(answered.contains(kCallbackText), answered.constData());
    QVERIFY(QTest::qWaitFor([&] { return login.isEnabled(); }, 10000));
    const QList<QByteArray> posts = tokenPosts(fixture);
    QCOMPARE(posts.size(), 1);
    QCOMPARE(AppFixture::formField(posts[0], "code"), kCode);
    QCOMPARE(AppFixture::formField(posts[0], "redirect_uri"), second->redirect.toString());
    const QString verifier = AppFixture::formField(posts[0], "code_verifier");
    QCOMPARE(challengeOf(verifier), second->challenge);
    QCOMPARE(authenticated.text(),
             QString("You are authenticated as \"%1\"").arg(AppFixture::kAccount));
    QVERIFY(error.isHidden());

    league.setCurrentIndex(league.findText(AppFixture::kLeague));
    login.click();
    QVERIFY2(fixture.access().hasSession(), qPrintable(error.text()));
    QCOMPARE(fixture.access().identity().account(), QString(AppFixture::kAccount));

    QCOMPARE(m_browser.opened.size(), 2);
    QCOMPARE(surprises(fixture), QString());
    checkNoSecretLogged({kAbandonedCode, kCode, verifier, kFreshAccess, kFreshRefresh});
}

// The redirect of an attempt the user abandoned by pressing Authenticate
// again, arriving where the new attempt listens (as when the system gives
// both listeners the same port): its state is no longer the application's, so
// it is refused like any other wrong state and logs nobody in.
void AppLoginTest::redirectForAnAbandonedAttemptIsRefused()
{
    // No answer for the token endpoint: an exchange would be a surprise.
    AppFixture fixture;
    LoginDialog &dialog = fixture.access().login();
    auto &league = child<QComboBox>(dialog, "leagueComboBox");
    auto &login = child<QPushButton>(dialog, "loginButton");
    auto &error = child<QLabel>(dialog, "errorLabel");
    auto &authenticate = child<QPushButton>(dialog, "authenticateButton");

    QVERIFY(QTest::qWaitFor([&] { return league.count() == 2; }, 10000));
    authenticate.click();
    QCOMPARE(m_browser.opened.size(), 1);
    const auto first = checkAuthorizeUrl(m_browser.opened.first());
    QVERIFY(first);
    authenticate.click();
    QCOMPARE(m_browser.opened.size(), 2);
    const auto second = checkAuthorizeUrl(m_browser.opened.last());
    QVERIFY(second);

    QVERIFY(deliverRedirect(second->redirect, kAbandonedCode, first->state).contains(kCallbackText));
    QVERIFY(QTest::qWaitFor([&] { return !error.isHidden(); }, 10000));
    QCOMPARE(error.text(), QString(kWrongStateError));
    QCOMPARE(tokenPosts(fixture), QList<QByteArray>());
    QCOMPARE(storedToken(fixture).has_value(), false);
    QVERIFY(!login.isEnabled());
    QVERIFY(!fixture.access().hasSession());

    QCOMPARE(m_browser.opened.size(), 2);
    QCOMPARE(surprises(fixture), QString());
    checkNoSecretLogged({kAbandonedCode, first->state, second->state});
}

namespace {

    // The token endpoint for a login held at start and a browser sign-in as
    // someone else afterwards: the first request is the refresh of the
    // stored token, and every later one is granted as the other account.
    void answerRefreshThenOtherAccount(AppFixture &f)
    {
        f.network
            ->answer(kTokenUrl,
                     tokenAnswer(200,
                                 grantedToken(kOtherAccess, kOtherRefresh, 36000, kOtherAccount)));
        // The rule added last is asked first.
        f.network->answer(
            [refreshed = false](QNetworkAccessManager::Operation,
                                const QUrl &url) mutable -> std::optional<ScriptedNetwork::Answer> {
                if (refreshed || (url.toString() != kTokenUrl)) {
                    return std::nullopt;
                }
                refreshed = true;
                return tokenAnswer(200, grantedToken(kFreshAccess, kFreshRefresh));
            });
    }

} // namespace

// With a login held, the user starts to authenticate as someone else and
// then presses Login without finishing in the browser (#408). The session is
// the held account's, and starting it ends the browser login: the redirect
// that comes afterwards, with a code for the other account, is not answered,
// nothing is exchanged, and the stored token stays the session's own.
void AppLoginTest::loginEndsAWaitingBrowserLogin()
{
    AppFixture fixture([](AppFixture &f) {
        storeToken(f, kStoredAccess, kStoredRefresh);
        answerRefreshThenOtherAccount(f);
    });
    LoginDialog &dialog = fixture.access().login();
    auto &league = child<QComboBox>(dialog, "leagueComboBox");
    auto &login = child<QPushButton>(dialog, "loginButton");
    auto &error = child<QLabel>(dialog, "errorLabel");
    auto &authenticate = child<QPushButton>(dialog, "authenticateButton");

    QVERIFY(QTest::qWaitFor([&] { return league.count() == 2; }, 10000));
    QVERIFY(QTest::qWaitFor([&] { return login.isEnabled(); }, 10000));
    authenticate.click();
    QCOMPARE(authenticate.text(), QString(kAuthenticating));
    QCOMPARE(m_browser.opened.size(), 1);
    const auto authorize = checkAuthorizeUrl(m_browser.opened.first());
    QVERIFY(authorize);
    QVERIFY(listensFor(fixture, authorize->redirect));

    league.setCurrentIndex(league.findText(AppFixture::kLeague));
    login.click();
    QVERIFY2(fixture.access().hasSession(), qPrintable(error.text()));
    QCOMPARE(fixture.access().identity().account(), QString(AppFixture::kAccount));

    // The browser sign-in would be finished now, as the other account:
    // nobody listens for it.
    QVERIFY(!listensFor(fixture, authorize->redirect));
    // The session goes on as the held account's: its cached tabs load, and
    // only the refresh at start has gone to the token endpoint.
    QVERIFY(QTest::qWaitFor([&] { return fixture.tree().model()->rowCount() == 3; }, 10000));
    QCOMPARE(tokenPosts(fixture).size(), 1);
    QCOMPARE(AppFixture::formField(tokenPosts(fixture)[0], "grant_type"), QString("refresh_token"));
    const auto stored = storedToken(fixture);
    QVERIFY(stored);
    QCOMPARE(stored->username, QString(AppFixture::kAccount));
    QCOMPARE(stored->access_token.reveal(), kFreshAccess);
    QCOMPARE(stored->refresh_token.reveal(), kFreshRefresh);
    QCOMPARE(fixture.access().identity().account(), QString(AppFixture::kAccount));

    QCOMPARE(m_browser.opened.size(), 1);
    QCOMPARE(surprises(fixture), QString());
    checkNoSecretLogged({kStoredAccess,
                         kStoredRefresh,
                         kFreshAccess,
                         kFreshRefresh,
                         kCode,
                         kOtherAccess,
                         kOtherRefresh});
}

// A Login that is refused starts no session, so it leaves a waiting browser
// login alone: the button still reads "Authenticating...", and the sign-in
// finished afterwards, as the other account, is the login the next press of
// Login uses.
void AppLoginTest::refusedLoginLeavesTheBrowserLoginWaiting()
{
    AppFixture fixture([](AppFixture &f) {
        storeToken(f, kStoredAccess, kStoredRefresh);
        answerRefreshThenOtherAccount(f);
    });
    LoginDialog &dialog = fixture.access().login();
    auto &league = child<QComboBox>(dialog, "leagueComboBox");
    auto &login = child<QPushButton>(dialog, "loginButton");
    auto &error = child<QLabel>(dialog, "errorLabel");
    auto &authenticate = child<QPushButton>(dialog, "authenticateButton");
    auto &authenticated = child<QLabel>(dialog, "authenticateLabel");

    QVERIFY(QTest::qWaitFor([&] { return league.count() == 2; }, 10000));
    QVERIFY(QTest::qWaitFor([&] { return login.isEnabled(); }, 10000));
    authenticate.click();
    QCOMPARE(m_browser.opened.size(), 1);
    const auto authorize = checkAuthorizeUrl(m_browser.opened.first());
    QVERIFY(authorize);

    // No league: Login is refused, and no session starts.
    league.setCurrentIndex(-1);
    QCOMPARE(league.currentText(), QString());
    login.click();
    QCOMPARE(error.text(), QString("Please select a league before logging in."));
    QVERIFY(!fixture.access().hasSession());
    QCOMPARE(authenticate.text(), QString(kAuthenticating));

    // The browser login is still waiting: its redirect is taken.
    QVERIFY(deliverRedirect(authorize->redirect, kCode, authorize->state).contains(kCallbackText));
    QVERIFY(QTest::qWaitFor([&] { return tokenPosts(fixture).size() == 2; }, 10000));
    QVERIFY(QTest::qWaitFor(
        [&] {
            return authenticated.text()
                   == QString("You are authenticated as \"%1\"").arg(kOtherAccount);
        },
        10000));
    QCOMPARE(AppFixture::formField(tokenPosts(fixture)[1], "code"), kCode);
    const auto stored = storedToken(fixture);
    QVERIFY(stored);
    QCOMPARE(stored->username, kOtherAccount);
    QCOMPARE(stored->refresh_token.reveal(), kOtherRefresh);

    league.setCurrentIndex(league.findText(AppFixture::kLeague));
    login.click();
    QVERIFY2(fixture.access().hasSession(), qPrintable(error.text()));
    QCOMPARE(fixture.access().identity().account(), kOtherAccount);

    QCOMPARE(m_browser.opened.size(), 1);
    QCOMPARE(surprises(fixture), QString());
    checkNoSecretLogged({kStoredAccess,
                         kStoredRefresh,
                         kFreshAccess,
                         kFreshRefresh,
                         kCode,
                         AppFixture::formField(tokenPosts(fixture)[1], "code_verifier"),
                         kOtherAccess,
                         kOtherRefresh});
}

namespace {

    // Answers the token endpoint's requests in turn, one answer each. A
    // request past the last answer is left to the other rules.
    void answerTokenRequestsInTurn(AppFixture &f, const QList<ScriptedNetwork::Answer> &answers)
    {
        f.network->answer([answers, next = qsizetype(0)](QNetworkAccessManager::Operation,
                                                         const QUrl &url) mutable
                              -> std::optional<ScriptedNetwork::Answer> {
            if ((url.toString() != kTokenUrl) || (next >= answers.size())) {
                return std::nullopt;
            }
            return answers[next++];
        });
    }

    // The same answer, kept back until the scenario releases it.
    ScriptedNetwork::Answer heldBack(ScriptedNetwork::Answer answer)
    {
        answer.hold = true;
        return answer;
    }

    // Refreshes the login held now, as the refresh timer does when the
    // access token is about to expire. A scenario that calls it decides the
    // moment, instead of a token's expiry against the wall clock.
    void refreshNow(AppFixture &f)
    {
        OAuthTestAccess(f.access().oauth()).refreshNow();
    }

} // namespace

// The stored login's refresh is answered while the user is in the browser
// (#410). The refresh is taken, and the browser login goes on waiting: its
// redirect is answered, and the sign-in finished there, as another account,
// is the login held afterwards.
void AppLoginTest::refreshWhileTheBrowserIsOutLeavesItWaiting()
{
    AppFixture fixture([](AppFixture &f) {
        storeToken(f, kStoredAccess, kStoredRefresh);
        answerRefreshThenOtherAccount(f);
    });
    LoginDialog &dialog = fixture.access().login();
    auto &league = child<QComboBox>(dialog, "leagueComboBox");
    auto &login = child<QPushButton>(dialog, "loginButton");
    auto &error = child<QLabel>(dialog, "errorLabel");
    auto &authenticate = child<QPushButton>(dialog, "authenticateButton");
    auto &authenticated = child<QLabel>(dialog, "authenticateLabel");

    // No event has been processed since the application was built: the
    // refresh is on its way and its answer has not come.
    QCOMPARE(tokenPosts(fixture).size(), 1);
    authenticate.click();
    QCOMPARE(m_browser.opened.size(), 1);
    const auto authorize = checkAuthorizeUrl(m_browser.opened.first());
    QVERIFY(authorize);

    // The refresh is granted. The dialog takes it as it takes any grant: the
    // held login is shown, and the button offers to re-authenticate.
    QVERIFY(QTest::qWaitFor([&] { return login.isEnabled(); }, 10000));
    QCOMPARE(authenticated.text(),
             QString("You are authenticated as \"%1\"").arg(AppFixture::kAccount));
    QCOMPARE(authenticate.text(), QString("Re-authenticate (as someone else)."));
    QVERIFY(error.isHidden());

    // The browser login is still waiting: its redirect is taken.
    QVERIFY(deliverRedirect(authorize->redirect, kCode, authorize->state).contains(kCallbackText));
    QVERIFY(QTest::qWaitFor(
        [&] {
            return authenticated.text()
                   == QString("You are authenticated as \"%1\"").arg(kOtherAccount);
        },
        10000));
    const QList<QByteArray> posts = tokenPosts(fixture);
    QCOMPARE(posts.size(), 2);
    QCOMPARE(AppFixture::formField(posts[1], "code"), kCode);
    const auto stored = storedToken(fixture);
    QVERIFY(stored);
    QCOMPARE(stored->username, kOtherAccount);
    QCOMPARE(stored->refresh_token.reveal(), kOtherRefresh);
    QVERIFY(error.isHidden());

    league.setCurrentIndex(league.findText(AppFixture::kLeague));
    login.click();
    QVERIFY2(fixture.access().hasSession(), qPrintable(error.text()));
    QCOMPARE(fixture.access().identity().account(), kOtherAccount);

    QCOMPARE(m_browser.opened.size(), 1);
    QCOMPARE(surprises(fixture), QString());
    checkNoSecretLogged({kStoredAccess,
                         kStoredRefresh,
                         kFreshAccess,
                         kFreshRefresh,
                         kCode,
                         AppFixture::formField(posts[1], "code_verifier"),
                         kOtherAccess,
                         kOtherRefresh});
}

// A refresh later in the run is refused while the user is in the browser
// (#410). That is no failure of the browser login, which goes on waiting:
// the button still reads "Authenticating...", and the redirect logs in. What
// is said is the login's state (#500): ended, until the redirect's token is
// taken.
void AppLoginTest::failedRefreshWhileTheBrowserIsOutLeavesItWaiting()
{
    AppFixture fixture([](AppFixture &f) {
        answerTokenRequestsInTurn(
            f,
            {// The first browser login.
             tokenAnswer(200, grantedToken(kFreshAccess, kFreshRefresh)),
             // Its refresh, refused once the user is back in the browser.
             tokenAnswer(400, kInvalidGrant),
             // The second browser login, as someone else.
             tokenAnswer(200, grantedToken(kOtherAccess, kOtherRefresh, 36000, kOtherAccount))});
    });
    LoginDialog &dialog = fixture.access().login();
    auto &league = child<QComboBox>(dialog, "leagueComboBox");
    auto &login = child<QPushButton>(dialog, "loginButton");
    auto &error = child<QLabel>(dialog, "errorLabel");
    auto &authenticate = child<QPushButton>(dialog, "authenticateButton");
    auto &authenticated = child<QLabel>(dialog, "authenticateLabel");

    QVERIFY(QTest::qWaitFor([&] { return league.count() == 2; }, 10000));
    authenticate.click();
    QCOMPARE(m_browser.opened.size(), 1);
    const auto first = checkAuthorizeUrl(m_browser.opened.first());
    QVERIFY(first);
    QVERIFY(deliverRedirect(first->redirect, kCode, first->state).contains(kCallbackText));
    QVERIFY(QTest::qWaitFor([&] { return login.isEnabled(); }, 10000));

    // The user authenticates again, and the token is refreshed meanwhile.
    authenticate.click();
    QCOMPARE(m_browser.opened.size(), 2);
    const auto second = checkAuthorizeUrl(m_browser.opened.last());
    QVERIFY(second);
    refreshNow(fixture);
    QVERIFY(QTest::qWaitFor([&] { return tokenPosts(fixture).size() == 2; }, 10000));
    QCOMPARE(AppFixture::formField(tokenPosts(fixture)[1], "grant_type"), QString("refresh_token"));
    QVERIFY(QTest::qWaitFor([] { return loggedText().contains(kRefreshRefusedLog); }, 10000));
    QCOMPARE(error.text(), QString(kRefusedLoginError));
    QCOMPARE(authenticate.text(), QString(kAuthenticating));

    QVERIFY(deliverRedirect(second->redirect, kSecondCode, second->state).contains(kCallbackText));
    QVERIFY(QTest::qWaitFor(
        [&] {
            return authenticated.text()
                   == QString("You are authenticated as \"%1\"").arg(kOtherAccount);
        },
        10000));
    const QList<QByteArray> posts = tokenPosts(fixture);
    QCOMPARE(posts.size(), 3);
    QCOMPARE(AppFixture::formField(posts[2], "code"), kSecondCode);
    const auto stored = storedToken(fixture);
    QVERIFY(stored);
    QCOMPARE(stored->username, kOtherAccount);
    QVERIFY(error.isHidden());

    league.setCurrentIndex(league.findText(AppFixture::kLeague));
    login.click();
    QVERIFY2(fixture.access().hasSession(), qPrintable(error.text()));
    QCOMPARE(fixture.access().identity().account(), kOtherAccount);

    QCOMPARE(m_browser.opened.size(), 2);
    QCOMPARE(surprises(fixture), QString());
    checkNoSecretLogged({kCode,
                         kSecondCode,
                         AppFixture::formField(posts[0], "code_verifier"),
                         AppFixture::formField(posts[2], "code_verifier"),
                         kFreshAccess,
                         kFreshRefresh,
                         kOtherAccess,
                         kOtherRefresh});
}

// With a login held, the user authenticates as someone else, the redirect
// arrives, and Login is pressed before the code exchange is answered (#414).
// Starting the session abandons the exchange, and its answer, when it comes,
// is taken by nobody: the stored login and the session's account are
// unchanged, nothing is said, and the next refresh sends the held login's
// refresh token.
void AppLoginTest::loginDuringTheCodeExchangeKeepsTheSession()
{
    AppFixture fixture([](AppFixture &f) {
        storeToken(f, kStoredAccess, kStoredRefresh);
        answerTokenRequestsInTurn(
            f,
            {// The refresh at start.
             tokenAnswer(200, grantedToken(kFreshAccess, kFreshRefresh)),
             // The code exchange, as the other account, kept back until the
             // session has started.
             heldBack(
                 tokenAnswer(200, grantedToken(kOtherAccess, kOtherRefresh, 36000, kOtherAccount))),
             // The next refresh.
             tokenAnswer(200, grantedToken(kRefreshedAccess, kRefreshedRefresh))});
    });
    LoginDialog &dialog = fixture.access().login();
    auto &league = child<QComboBox>(dialog, "leagueComboBox");
    auto &login = child<QPushButton>(dialog, "loginButton");
    auto &error = child<QLabel>(dialog, "errorLabel");
    auto &authenticate = child<QPushButton>(dialog, "authenticateButton");

    QVERIFY(QTest::qWaitFor([&] { return league.count() == 2; }, 10000));
    QVERIFY(QTest::qWaitFor([&] { return login.isEnabled(); }, 10000));
    authenticate.click();
    QCOMPARE(m_browser.opened.size(), 1);
    const auto authorize = checkAuthorizeUrl(m_browser.opened.first());
    QVERIFY(authorize);
    QVERIFY(deliverRedirect(authorize->redirect, kCode, authorize->state).contains(kCallbackText));
    QVERIFY(QTest::qWaitFor([&] { return tokenPosts(fixture).size() == 2; }, 10000));
    QCOMPARE(AppFixture::formField(tokenPosts(fixture)[1], "code"), kCode);

    league.setCurrentIndex(league.findText(AppFixture::kLeague));
    login.click();
    QVERIFY2(fixture.access().hasSession(), qPrintable(error.text()));
    QCOMPARE(fixture.access().identity().account(), QString(AppFixture::kAccount));

    // The exchange is answered now, for the other account.
    QCOMPARE(fixture.network->release(), 1);
    // Ignored, or (before #414) taken: either is logged.
    QVERIFY(QTest::qWaitFor(
        [] {
            return loggedText().contains(kAnswerIgnoredLog) || loggedText().contains(kOtherAccount);
        },
        10000));
    auto stored = storedToken(fixture);
    QVERIFY(stored);
    QCOMPARE(stored->username, QString(AppFixture::kAccount));
    QCOMPARE(stored->refresh_token.reveal(), kFreshRefresh);
    QCOMPARE(fixture.access().identity().account(), QString(AppFixture::kAccount));

    // The next refresh is the held login's, and is taken.
    refreshNow(fixture);
    QVERIFY(QTest::qWaitFor([&] { return tokenPosts(fixture).size() == 3; }, 10000));
    const QList<QByteArray> posts = tokenPosts(fixture);
    QCOMPARE(AppFixture::formField(posts[2], "grant_type"), QString("refresh_token"));
    QCOMPARE(AppFixture::formField(posts[2], "refresh_token"), kFreshRefresh);
    QVERIFY(QTest::qWaitFor(
        [&] {
            stored = storedToken(fixture);
            return stored && (stored->refresh_token.reveal() == kRefreshedRefresh);
        },
        10000));
    QCOMPARE(stored->username, QString(AppFixture::kAccount));
    QCOMPARE(fixture.access().identity().account(), QString(AppFixture::kAccount));
    // Nothing failed, so nothing was reported.
    QVERIFY(!loggedText().contains(kRefreshFailedLog));

    QCOMPARE(m_browser.opened.size(), 1);
    QCOMPARE(surprises(fixture), QString());
    checkNoSecretLogged({kStoredAccess,
                         kStoredRefresh,
                         kFreshAccess,
                         kFreshRefresh,
                         kCode,
                         AppFixture::formField(posts[1], "code_verifier"),
                         kOtherAccess,
                         kOtherRefresh,
                         kRefreshedAccess,
                         kRefreshedRefresh});
}

// The redirect arrives, and the user presses Authenticate again before the
// code exchange is answered. The answer is the abandoned attempt's, and is
// refused: nothing is stored, nothing is said, and the new attempt goes on
// waiting. Its own redirect then logs in.
void AppLoginTest::secondAuthenticateDuringTheCodeExchange()
{
    AppFixture fixture([](AppFixture &f) {
        answerTokenRequestsInTurn(
            f,
            {// The first attempt's exchange, as the other account, kept back
             // until the second attempt has started.
             heldBack(
                 tokenAnswer(200, grantedToken(kOtherAccess, kOtherRefresh, 36000, kOtherAccount))),
             // The second attempt's.
             tokenAnswer(200, grantedToken(kFreshAccess, kFreshRefresh))});
    });
    LoginDialog &dialog = fixture.access().login();
    auto &league = child<QComboBox>(dialog, "leagueComboBox");
    auto &login = child<QPushButton>(dialog, "loginButton");
    auto &error = child<QLabel>(dialog, "errorLabel");
    auto &authenticate = child<QPushButton>(dialog, "authenticateButton");
    auto &authenticated = child<QLabel>(dialog, "authenticateLabel");

    QVERIFY(QTest::qWaitFor([&] { return league.count() == 2; }, 10000));
    authenticate.click();
    QCOMPARE(m_browser.opened.size(), 1);
    const auto first = checkAuthorizeUrl(m_browser.opened.first());
    QVERIFY(first);
    QVERIFY(deliverRedirect(first->redirect, kAbandonedCode, first->state).contains(kCallbackText));
    QVERIFY(QTest::qWaitFor([&] { return tokenPosts(fixture).size() == 1; }, 10000));
    QCOMPARE(AppFixture::formField(tokenPosts(fixture)[0], "code"), kAbandonedCode);

    authenticate.click();
    QCOMPARE(m_browser.opened.size(), 2);
    const auto second = checkAuthorizeUrl(m_browser.opened.last());
    QVERIFY(second);

    // The first attempt's exchange is answered now.
    QCOMPARE(fixture.network->release(), 1);
    QVERIFY(QTest::qWaitFor(
        [] {
            return loggedText().contains(kAnswerIgnoredLog) || loggedText().contains(kOtherAccount);
        },
        10000));
    QCOMPARE(storedToken(fixture).has_value(), false);
    QCOMPARE(authenticated.text(), QString("You must be authenticated to login."));
    QCOMPARE(authenticate.text(), QString(kAuthenticating));
    QVERIFY(error.isHidden());
    QVERIFY(!login.isEnabled());

    QVERIFY(deliverRedirect(second->redirect, kCode, second->state).contains(kCallbackText));
    QVERIFY(QTest::qWaitFor([&] { return login.isEnabled(); }, 10000));
    const QList<QByteArray> posts = tokenPosts(fixture);
    QCOMPARE(posts.size(), 2);
    QCOMPARE(AppFixture::formField(posts[1], "code"), kCode);
    QCOMPARE(challengeOf(AppFixture::formField(posts[1], "code_verifier")), second->challenge);
    QCOMPARE(authenticated.text(),
             QString("You are authenticated as \"%1\"").arg(AppFixture::kAccount));
    const auto stored = storedToken(fixture);
    QVERIFY(stored);
    QCOMPARE(stored->refresh_token.reveal(), kFreshRefresh);
    QVERIFY(error.isHidden());
    QVERIFY(!loggedText().contains(kRefreshFailedLog));

    league.setCurrentIndex(league.findText(AppFixture::kLeague));
    login.click();
    QVERIFY2(fixture.access().hasSession(), qPrintable(error.text()));
    QCOMPARE(fixture.access().identity().account(), QString(AppFixture::kAccount));

    QCOMPARE(m_browser.opened.size(), 2);
    QCOMPARE(surprises(fixture), QString());
    checkNoSecretLogged({kAbandonedCode,
                         kCode,
                         AppFixture::formField(posts[0], "code_verifier"),
                         AppFixture::formField(posts[1], "code_verifier"),
                         kOtherAccess,
                         kOtherRefresh,
                         kFreshAccess,
                         kFreshRefresh});
}

// The stored login's refresh at start is slow. Meanwhile the user signs in
// in the browser as someone else, that exchange is answered first, and Login
// starts the session for the new account. The refresh's answer, arriving
// last, renews a login no longer held: it is refused, and the stored login,
// the session's account and the next refresh stay the new account's.
void AppLoginTest::staleRefreshLeavesANewerLoginAlone()
{
    AppFixture fixture([](AppFixture &f) {
        storeToken(f, kStoredAccess, kStoredRefresh);
        answerTokenRequestsInTurn(
            f,
            {// The refresh at start, kept back until the session has started.
             heldBack(tokenAnswer(200, grantedToken(kFreshAccess, kFreshRefresh))),
             // The browser sign-in, as the other account.
             tokenAnswer(200, grantedToken(kOtherAccess, kOtherRefresh, 36000, kOtherAccount)),
             // The other account's next refresh.
             tokenAnswer(200,
                         grantedToken(kRefreshedAccess, kRefreshedRefresh, 36000, kOtherAccount))});
    });
    LoginDialog &dialog = fixture.access().login();
    auto &league = child<QComboBox>(dialog, "leagueComboBox");
    auto &login = child<QPushButton>(dialog, "loginButton");
    auto &error = child<QLabel>(dialog, "errorLabel");
    auto &authenticate = child<QPushButton>(dialog, "authenticateButton");
    auto &authenticated = child<QLabel>(dialog, "authenticateLabel");

    QVERIFY(QTest::qWaitFor([&] { return league.count() == 2; }, 10000));
    QCOMPARE(tokenPosts(fixture).size(), 1);
    authenticate.click();
    QCOMPARE(m_browser.opened.size(), 1);
    const auto authorize = checkAuthorizeUrl(m_browser.opened.first());
    QVERIFY(authorize);
    QVERIFY(deliverRedirect(authorize->redirect, kCode, authorize->state).contains(kCallbackText));
    QVERIFY(QTest::qWaitFor(
        [&] {
            return authenticated.text()
                   == QString("You are authenticated as \"%1\"").arg(kOtherAccount);
        },
        10000));
    league.setCurrentIndex(league.findText(AppFixture::kLeague));
    login.click();
    QVERIFY2(fixture.access().hasSession(), qPrintable(error.text()));
    QCOMPARE(fixture.access().identity().account(), kOtherAccount);

    // The refresh at start is answered now, for the account held before.
    QCOMPARE(fixture.network->release(), 1);
    QVERIFY(QTest::qWaitFor(
        [] {
            return loggedText().contains(kAnswerIgnoredLog)
                   || loggedText().contains("OAuth: tokens received for "
                                            + QString(AppFixture::kAccount));
        },
        10000));
    auto stored = storedToken(fixture);
    QVERIFY(stored);
    QCOMPARE(stored->username, kOtherAccount);
    QCOMPARE(stored->refresh_token.reveal(), kOtherRefresh);
    QCOMPARE(fixture.access().identity().account(), kOtherAccount);

    // The next refresh is the other account's.
    refreshNow(fixture);
    QVERIFY(QTest::qWaitFor([&] { return tokenPosts(fixture).size() == 3; }, 10000));
    const QList<QByteArray> posts = tokenPosts(fixture);
    QCOMPARE(AppFixture::formField(posts[2], "refresh_token"), kOtherRefresh);
    QVERIFY(QTest::qWaitFor(
        [&] {
            stored = storedToken(fixture);
            return stored && (stored->refresh_token.reveal() == kRefreshedRefresh);
        },
        10000));
    QCOMPARE(stored->username, kOtherAccount);
    QVERIFY(!loggedText().contains(kRefreshFailedLog));

    QCOMPARE(m_browser.opened.size(), 1);
    QCOMPARE(surprises(fixture), QString());
    checkNoSecretLogged({kStoredAccess,
                         kStoredRefresh,
                         kFreshAccess,
                         kFreshRefresh,
                         kCode,
                         AppFixture::formField(posts[1], "code_verifier"),
                         kOtherAccess,
                         kOtherRefresh,
                         kRefreshedAccess,
                         kRefreshedRefresh});
}

// With a login held, the user is in the browser when the token is
// refreshed, and the redirect arrives before the refresh is answered (#410).
// The redirect is taken and exchanged. Its answer, as another account, is
// the login held from then on; the refresh, answered last, renews the login
// held before and is refused.
void AppLoginTest::redirectDuringARefreshIsTaken()
{
    AppFixture fixture([](AppFixture &f) {
        storeToken(f, kStoredAccess, kStoredRefresh);
        answerTokenRequestsInTurn(
            f,
            {// The refresh at start.
             tokenAnswer(200, grantedToken(kFreshAccess, kFreshRefresh)),
             // The next refresh, kept back until the browser has come back.
             heldBack(tokenAnswer(200, grantedToken(kRefreshedAccess, kRefreshedRefresh))),
             // The browser sign-in, as the other account.
             tokenAnswer(200, grantedToken(kOtherAccess, kOtherRefresh, 36000, kOtherAccount))});
    });
    LoginDialog &dialog = fixture.access().login();
    auto &league = child<QComboBox>(dialog, "leagueComboBox");
    auto &login = child<QPushButton>(dialog, "loginButton");
    auto &error = child<QLabel>(dialog, "errorLabel");
    auto &authenticate = child<QPushButton>(dialog, "authenticateButton");
    auto &authenticated = child<QLabel>(dialog, "authenticateLabel");

    QVERIFY(QTest::qWaitFor([&] { return league.count() == 2; }, 10000));
    QVERIFY(QTest::qWaitFor([&] { return login.isEnabled(); }, 10000));
    authenticate.click();
    QCOMPARE(m_browser.opened.size(), 1);
    const auto authorize = checkAuthorizeUrl(m_browser.opened.first());
    QVERIFY(authorize);
    refreshNow(fixture);
    QVERIFY(QTest::qWaitFor([&] { return tokenPosts(fixture).size() == 2; }, 10000));

    // The redirect, while the refresh is on its way: it is exchanged.
    QVERIFY(deliverRedirect(authorize->redirect, kCode, authorize->state).contains(kCallbackText));
    QVERIFY(QTest::qWaitFor([&] { return tokenPosts(fixture).size() == 3; }, 10000));
    QList<QByteArray> posts = tokenPosts(fixture);
    QCOMPARE(AppFixture::formField(posts[1], "grant_type"), QString("refresh_token"));
    QCOMPARE(AppFixture::formField(posts[2], "code"), kCode);
    QVERIFY(QTest::qWaitFor(
        [&] {
            return authenticated.text()
                   == QString("You are authenticated as \"%1\"").arg(kOtherAccount);
        },
        10000));

    // The refresh is answered last, for the login held before: refused.
    QCOMPARE(fixture.network->release(), 1);
    QVERIFY(QTest::qWaitFor([] { return loggedText().contains(kAnswerIgnoredLog); }, 10000));
    const auto stored = storedToken(fixture);
    QVERIFY(stored);
    QCOMPARE(stored->username, kOtherAccount);
    QCOMPARE(stored->refresh_token.reveal(), kOtherRefresh);
    QCOMPARE(authenticated.text(), QString("You are authenticated as \"%1\"").arg(kOtherAccount));
    QVERIFY(error.isHidden());

    league.setCurrentIndex(league.findText(AppFixture::kLeague));
    login.click();
    QVERIFY2(fixture.access().hasSession(), qPrintable(error.text()));
    QCOMPARE(fixture.access().identity().account(), kOtherAccount);

    QCOMPARE(m_browser.opened.size(), 1);
    QCOMPARE(surprises(fixture), QString());
    posts = tokenPosts(fixture);
    checkNoSecretLogged({kStoredAccess,
                         kStoredRefresh,
                         kFreshAccess,
                         kFreshRefresh,
                         kCode,
                         AppFixture::formField(posts[2], "code_verifier"),
                         kRefreshedAccess,
                         kRefreshedRefresh,
                         kOtherAccess,
                         kOtherRefresh});
}

// The browser sends the redirect again (a reload of the page) while its code
// is being exchanged, once before a refresh is answered and once after. The
// first redirect was taken, and the code is not exchanged a second time.
void AppLoginTest::replayedRedirectIsNotExchangedAgain()
{
    AppFixture fixture([](AppFixture &f) {
        storeToken(f, kStoredAccess, kStoredRefresh);
        answerTokenRequestsInTurn(
            f,
            {// The refresh at start.
             tokenAnswer(200, grantedToken(kFreshAccess, kFreshRefresh)),
             // The browser sign-in, as the other account, kept back.
             heldBack(
                 tokenAnswer(200, grantedToken(kOtherAccess, kOtherRefresh, 36000, kOtherAccount))),
             // A refresh while the code is exchanged.
             tokenAnswer(200, grantedToken(kRefreshedAccess, kRefreshedRefresh)),
             // The next refresh, the other account's.
             tokenAnswer(200,
                         grantedToken(kOtherRefreshedAccess,
                                      kOtherRefreshedRefresh,
                                      36000,
                                      kOtherAccount))});
    });
    LoginDialog &dialog = fixture.access().login();
    auto &league = child<QComboBox>(dialog, "leagueComboBox");
    auto &login = child<QPushButton>(dialog, "loginButton");
    auto &error = child<QLabel>(dialog, "errorLabel");
    auto &authenticate = child<QPushButton>(dialog, "authenticateButton");
    auto &authenticated = child<QLabel>(dialog, "authenticateLabel");

    QVERIFY(QTest::qWaitFor([&] { return league.count() == 2; }, 10000));
    QVERIFY(QTest::qWaitFor([&] { return login.isEnabled(); }, 10000));
    authenticate.click();
    QCOMPARE(m_browser.opened.size(), 1);
    const auto authorize = checkAuthorizeUrl(m_browser.opened.first());
    QVERIFY(authorize);
    QVERIFY(deliverRedirect(authorize->redirect, kCode, authorize->state).contains(kCallbackText));
    QVERIFY(QTest::qWaitFor([&] { return tokenPosts(fixture).size() == 2; }, 10000));

    // The same redirect again: answered by the page, not exchanged.
    QVERIFY(deliverRedirect(authorize->redirect, kCode, authorize->state).contains(kCallbackText));
    settleEvents();
    QCOMPARE(tokenPosts(fixture).size(), 2);

    // A refresh is answered while the code is exchanged; the same redirect
    // once more is still not exchanged.
    refreshNow(fixture);
    QVERIFY(QTest::qWaitFor([&] { return tokenPosts(fixture).size() == 3; }, 10000));
    QCOMPARE(AppFixture::formField(tokenPosts(fixture)[2], "grant_type"), QString("refresh_token"));
    QVERIFY(QTest::qWaitFor(
        [&] {
            const auto stored = storedToken(fixture);
            return stored && (stored->refresh_token.reveal() == kRefreshedRefresh);
        },
        10000));
    QVERIFY(deliverRedirect(authorize->redirect, kCode, authorize->state).contains(kCallbackText));
    settleEvents();
    QCOMPARE(tokenPosts(fixture).size(), 3);

    // The exchange is answered: the login is the other account's.
    QCOMPARE(fixture.network->release(), 1);
    QVERIFY(QTest::qWaitFor(
        [&] {
            return authenticated.text()
                   == QString("You are authenticated as \"%1\"").arg(kOtherAccount);
        },
        10000));
    auto stored = storedToken(fixture);
    QVERIFY(stored);
    QCOMPARE(stored->username, kOtherAccount);
    QVERIFY(error.isHidden());

    // The exchange's answer is the login held now, although a refresh was
    // answered meanwhile: the next refresh sends the other account's
    // refresh token.
    refreshNow(fixture);
    QVERIFY(QTest::qWaitFor([&] { return tokenPosts(fixture).size() == 4; }, 10000));
    const QList<QByteArray> posts = tokenPosts(fixture);
    QCOMPARE(AppFixture::formField(posts[3], "refresh_token"), kOtherRefresh);
    QVERIFY(QTest::qWaitFor(
        [&] {
            stored = storedToken(fixture);
            return stored && (stored->refresh_token.reveal() == kOtherRefreshedRefresh);
        },
        10000));
    QCOMPARE(stored->username, kOtherAccount);

    QCOMPARE(m_browser.opened.size(), 1);
    QCOMPARE(surprises(fixture), QString());
    checkNoSecretLogged({kStoredAccess,
                         kStoredRefresh,
                         kFreshAccess,
                         kFreshRefresh,
                         kCode,
                         AppFixture::formField(posts[1], "code_verifier"),
                         kRefreshedAccess,
                         kRefreshedRefresh,
                         kOtherAccess,
                         kOtherRefresh,
                         kOtherRefreshedAccess,
                         kOtherRefreshedRefresh});
}

// A redirect that carries tokens instead of a code, with the attempt's state,
// as anything able to reach the loopback listener could send: no token is
// taken from it. Tokens are taken only from the token endpoint's answer.
void AppLoginTest::tokensInARedirectAreNotTaken()
{
    // No answer for the token endpoint: an exchange would be a surprise.
    AppFixture fixture;
    LoginDialog &dialog = fixture.access().login();
    auto &league = child<QComboBox>(dialog, "leagueComboBox");
    auto &login = child<QPushButton>(dialog, "loginButton");
    auto &error = child<QLabel>(dialog, "errorLabel");
    auto &authenticate = child<QPushButton>(dialog, "authenticateButton");
    auto &authenticated = child<QLabel>(dialog, "authenticateLabel");

    QVERIFY(QTest::qWaitFor([&] { return league.count() == 2; }, 10000));
    authenticate.click();
    QCOMPARE(m_browser.opened.size(), 1);
    const auto authorize = checkAuthorizeUrl(m_browser.opened.first());
    QVERIFY(authorize);

    QUrlQuery forged;
    forged.addQueryItem("access_token", kOtherAccess);
    forged.addQueryItem("refresh_token", kOtherRefresh);
    forged.addQueryItem("token_type", "bearer");
    forged.addQueryItem("expires_in", "36000");
    forged.addQueryItem("scope", "account:leagues account:characters account:stashes");
    forged.addQueryItem("username", kOtherAccount);
    forged.addQueryItem("state", authorize->state);
    QVERIFY(deliverRedirect(authorize->redirect, forged).contains(kCallbackText));
    QVERIFY(QTest::qWaitFor([&] { return !error.isHidden(); }, 10000));
    QCOMPARE(error.text(), QString(kNoTokenError));
    QCOMPARE(storedToken(fixture).has_value(), false);
    QCOMPARE(authenticated.text(), QString("You must be authenticated to login."));
    QCOMPARE(authenticate.text(), QString(kAuthenticate));
    QVERIFY(!login.isEnabled());
    QVERIFY(!loggedText().contains("OAuth: tokens received"));
    QCOMPARE(tokenPosts(fixture), QList<QByteArray>());

    QCOMPARE(surprises(fixture), QString());
    checkNoSecretLogged({kOtherAccess, kOtherRefresh, authorize->state});
}

// After a browser login started and its exchange was abandoned (Login pressed
// before the answer), the login held is still refreshed on time: the refresh
// timer stays armed for the held token's expiry, and the refresh it sends is
// the held login's, with its refresh token.
void AppLoginTest::heldLoginIsRefreshedOnTimeAfterAnAbandonedExchange()
{
    AppFixture fixture([](AppFixture &f) {
        storeToken(f, kStoredAccess, kStoredRefresh);
        answerTokenRequestsInTurn(
            f,
            {// The refresh at start.
             tokenAnswer(200, grantedToken(kFreshAccess, kFreshRefresh)),
             // The code exchange, kept back until the session has started.
             heldBack(
                 tokenAnswer(200, grantedToken(kOtherAccess, kOtherRefresh, 36000, kOtherAccount))),
             // The refresh of the login held.
             tokenAnswer(200, grantedToken(kRefreshedAccess, kRefreshedRefresh))});
    });
    LoginDialog &dialog = fixture.access().login();
    auto &league = child<QComboBox>(dialog, "leagueComboBox");
    auto &login = child<QPushButton>(dialog, "loginButton");
    auto &error = child<QLabel>(dialog, "errorLabel");
    auto &authenticate = child<QPushButton>(dialog, "authenticateButton");
    const OAuthTestAccess oauth(fixture.access().oauth());

    QVERIFY(QTest::qWaitFor([&] { return league.count() == 2; }, 10000));
    QVERIFY(QTest::qWaitFor([&] { return login.isEnabled(); }, 10000));
    authenticate.click();
    QCOMPARE(m_browser.opened.size(), 1);
    const auto authorize = checkAuthorizeUrl(m_browser.opened.first());
    QVERIFY(authorize);
    QVERIFY(deliverRedirect(authorize->redirect, kCode, authorize->state).contains(kCallbackText));
    QVERIFY(QTest::qWaitFor([&] { return tokenPosts(fixture).size() == 2; }, 10000));
    league.setCurrentIndex(league.findText(AppFixture::kLeague));
    login.click();
    QVERIFY2(fixture.access().hasSession(), qPrintable(error.text()));
    QCOMPARE(fixture.network->release(), 1);
    QVERIFY(QTest::qWaitFor([] { return loggedText().contains(kAnswerIgnoredLog); }, 10000));
    QCOMPARE(tokenPosts(fixture).size(), 2);

    // The timer is armed for the held token: 36000 seconds less the lead
    // time of 300, counted from the refresh at start a moment ago (a coarse
    // timer may report a little more).
    const auto due = oauth.refreshDue();
    QVERIFY(due);
    QVERIFY2((*due > std::chrono::seconds(35700 - 60)) && (*due < std::chrono::seconds(35700 + 60)),
             qPrintable(QString::number(due->count())));

    // When it fires, the login held is refreshed.
    refreshNow(fixture);
    QVERIFY(QTest::qWaitFor([&] { return tokenPosts(fixture).size() == 3; }, 10000));
    const QList<QByteArray> posts = tokenPosts(fixture);
    QCOMPARE(AppFixture::formField(posts[2], "grant_type"), QString("refresh_token"));
    QCOMPARE(AppFixture::formField(posts[2], "refresh_token"), kFreshRefresh);
    std::optional<OAuthToken> stored;
    QVERIFY(QTest::qWaitFor(
        [&] {
            stored = storedToken(fixture);
            return stored && (stored->refresh_token.reveal() == kRefreshedRefresh);
        },
        10000));
    QCOMPARE(stored->username, QString(AppFixture::kAccount));
    QCOMPARE(fixture.access().identity().account(), QString(AppFixture::kAccount));
    QVERIFY(!loggedText().contains(kRefreshFailedLog));
    // And the timer is armed again, for the new token.
    QVERIFY(oauth.refreshDue());

    QCOMPARE(m_browser.opened.size(), 1);
    QCOMPARE(surprises(fixture), QString());
    checkNoSecretLogged({kStoredAccess,
                         kStoredRefresh,
                         kFreshAccess,
                         kFreshRefresh,
                         kCode,
                         AppFixture::formField(posts[1], "code_verifier"),
                         kOtherAccess,
                         kOtherRefresh,
                         kRefreshedAccess,
                         kRefreshedRefresh});
}

namespace {

    // How long the scenarios below wait for a token request nobody answers,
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

// The token endpoint takes the code exchange and never answers. The request
// carries a transfer timeout, Qt abandons it when that runs out, and the
// browser login ends: the dialog says no token was received and offers
// Authenticate again.
void AppLoginTest::exchangeWithNoAnswerEndsTheAttempt()
{
    AppFixture fixture([](AppFixture &f) {
        f.network->answer(kTokenUrl, ScriptedNetwork::Answer{.silent = true});
        f.network->silent_wait = kSilentWait;
    });
    LoginDialog &dialog = fixture.access().login();
    auto &league = child<QComboBox>(dialog, "leagueComboBox");
    auto &login = child<QPushButton>(dialog, "loginButton");
    auto &error = child<QLabel>(dialog, "errorLabel");
    auto &authenticate = child<QPushButton>(dialog, "authenticateButton");

    QVERIFY(QTest::qWaitFor([&] { return league.count() == 2; }, 10000));
    authenticate.click();
    QCOMPARE(m_browser.opened.size(), 1);
    const auto authorize = checkAuthorizeUrl(m_browser.opened.first());
    QVERIFY(authorize);
    QVERIFY(deliverRedirect(authorize->redirect, kCode, authorize->state).contains(kCallbackText));
    QVERIFY(QTest::qWaitFor([&] { return tokenPosts(fixture).size() == 1; }, 10000));

    QVERIFY(QTest::qWaitFor([&] { return !error.isHidden(); }, 10000));
    QCOMPARE(error.text(), QString(kNoTokenError));
    QCOMPARE(authenticate.text(), QString(kAuthenticate));
    QVERIFY(authenticate.isEnabled());
    QVERIFY(!login.isEnabled());
    QCOMPARE(storedToken(fixture).has_value(), false);
    checkTokenRequestsCarryTheTimeout(fixture);

    QCOMPARE(m_browser.opened.size(), 1);
    QCOMPARE(surprises(fixture), QString());
    // The abandoned reply is not read for a body: Qt has closed it.
    QVERIFY(!loggedText().contains("device not open"));
    checkNoSecretLogged({kCode, AppFixture::formField(tokenPosts(fixture)[0], "code_verifier")});
}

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

// A refresh answer may leave out the refresh token (RFC 6749, 6): the one
// held stays, in memory and in the store, and the next refresh sends it.
void AppLoginTest::refreshWithoutARefreshTokenKeepsTheOneHeld()
{
    AppFixture fixture([](AppFixture &f) {
        storeToken(f, kStoredAccess, kStoredRefresh);
        QJsonObject without = QJsonDocument::fromJson(grantedToken(kFreshAccess, QString())).object();
        without.remove("refresh_token");
        answerTokenRequestsInTurn(f,
                                  {tokenAnswer(200,
                                               QJsonDocument(without).toJson(
                                                   QJsonDocument::Compact)),
                                   tokenAnswer(200,
                                               grantedToken(kRefreshedAccess, kRefreshedRefresh))});
    });
    LoginDialog &dialog = fixture.access().login();
    auto &login = child<QPushButton>(dialog, "loginButton");

    QVERIFY(QTest::qWaitFor([&] { return login.isEnabled(); }, 10000));
    auto stored = storedToken(fixture);
    QVERIFY(stored);
    QCOMPARE(stored->access_token.reveal(), kFreshAccess);
    QCOMPARE(stored->refresh_token.reveal(), kStoredRefresh);

    refreshNow(fixture);
    QVERIFY(QTest::qWaitFor([&] { return tokenPosts(fixture).size() == 2; }, 10000));
    QCOMPARE(AppFixture::formField(tokenPosts(fixture)[1], "refresh_token"), kStoredRefresh);
    QVERIFY(QTest::qWaitFor(
        [&] {
            stored = storedToken(fixture);
            return stored && (stored->refresh_token.reveal() == kRefreshedRefresh);
        },
        10000));

    QCOMPARE(surprises(fixture), QString());
    checkNoSecretLogged(
        {kStoredAccess, kStoredRefresh, kFreshAccess, kRefreshedAccess, kRefreshedRefresh});
}

// A refresh during the run that gets no answer (the network is down, or the
// computer has just woken) is tried again soon, and the next one succeeds.
void AppLoginTest::refreshThatFailsIsTriedAgain()
{
    AppFixture fixture([](AppFixture &f) {
        storeToken(f, kStoredAccess, kStoredRefresh);
        answerTokenRequestsInTurn(
            f,
            {tokenAnswer(200, grantedToken(kFreshAccess, kFreshRefresh)),
             ScriptedNetwork::Answer{.status = 0, .error = QNetworkReply::ConnectionRefusedError},
             tokenAnswer(200, grantedToken(kRefreshedAccess, kRefreshedRefresh))});
    });
    LoginDialog &dialog = fixture.access().login();
    auto &login = child<QPushButton>(dialog, "loginButton");
    auto &error = child<QLabel>(dialog, "errorLabel");
    const OAuthTestAccess oauth(fixture.access().oauth());

    QVERIFY(QTest::qWaitFor([&] { return login.isEnabled(); }, 10000));
    refreshNow(fixture);
    QVERIFY(QTest::qWaitFor([] { return loggedText().contains(kRefreshFailedLog); }, 10000));
    // The dialog says so while it waits (#500).
    QCOMPARE(error.text(), QString(kUnreachableError));
    // Tried again within the minute, not at the token's expiry.
    const auto due = oauth.refreshDue();
    QVERIFY(due);
    QVERIFY2(*due <= std::chrono::seconds(60), qPrintable(QString::number(due->count())));

    refreshNow(fixture);
    QVERIFY(QTest::qWaitFor([&] { return tokenPosts(fixture).size() == 3; }, 10000));
    QCOMPARE(AppFixture::formField(tokenPosts(fixture)[2], "refresh_token"), kFreshRefresh);
    std::optional<OAuthToken> stored;
    QVERIFY(QTest::qWaitFor(
        [&] {
            stored = storedToken(fixture);
            return stored && (stored->refresh_token.reveal() == kRefreshedRefresh);
        },
        10000));
    QVERIFY(oauth.refreshDue() > std::chrono::seconds(35000));
    QVERIFY(error.isHidden());

    QCOMPARE(surprises(fixture), QString());
    checkNoSecretLogged({kStoredAccess,
                         kStoredRefresh,
                         kFreshAccess,
                         kFreshRefresh,
                         kRefreshedAccess,
                         kRefreshedRefresh});
}

// The league list is the selected realm's (#287): the first request carries
// the saved realm, and choosing another realm asks again. A realm change
// abandons the request still on its way, so only the list of the realm now
// chosen is shown, even when the abandoned one is answered after it.
//
// No captured reply of the league list exists in the repository. These are
// in the shape json::readLeagueList reads (`compact=1`: an id and a realm per
// league); the console lists are invented, and differ only so that one can be
// told from the other.
void AppLoginTest::realmChangeAbandonsTheEarlierLeagueRequest()
{
    static const QByteArray pc = R"([{"id":"Standard","realm":"pc"},{"id":"Hardcore","realm":"pc"}])";
    static const QByteArray xbox
        = R"([{"id":"Standard","realm":"xbox"},{"id":"Xbox Stale","realm":"xbox"}])";
    static const QByteArray sony = R"([{"id":"Standard","realm":"sony"},)"
                                   R"({"id":"Hardcore","realm":"sony"},)"
                                   R"({"id":"Solo Self-Found","realm":"sony"}])";
    AppFixture fixture([](AppFixture &f) {
        f.network->answer([](QNetworkAccessManager::Operation,
                             const QUrl &url) -> std::optional<ScriptedNetwork::Answer> {
            if ((url.host() != "api.pathofexile.com") || (url.path() != "/leagues")) {
                return std::nullopt;
            }
            const QString realm = QUrlQuery(url).queryItemValue("realm");
            if (realm == "pc") {
                return ScriptedNetwork::Answer{.body = pc};
            }
            if (realm == "xbox") {
                // Kept back until the user has moved on to another realm.
                return ScriptedNetwork::Answer{.body = xbox, .hold = true};
            }
            if (realm == "sony") {
                return ScriptedNetwork::Answer{.body = sony};
            }
            return std::nullopt;
        });
    });
    LoginDialog &dialog = fixture.access().login();
    auto &realm = child<QComboBox>(dialog, "realmComboBox");
    auto &league = child<QComboBox>(dialog, "leagueComboBox");
    auto &error = child<QLabel>(dialog, "errorLabel");
    const auto items = [&league] {
        QStringList found;
        for (int i = 0; i < league.count(); ++i) {
            found << league.itemText(i);
        }
        return found;
    };
    const auto leagueRequests = [&fixture] {
        return fixture.network->requested(QNetworkAccessManager::GetOperation,
                                          "https://api.pathofexile.com/leagues");
    };
    const QString base = "https://api.pathofexile.com/leagues?type=main&compact=1&realm=";

    // The saved realm's list, with the saved league chosen.
    QCOMPARE(realm.currentText(), QString(AppFixture::kRealm));
    QVERIFY(QTest::qWaitFor([&] { return league.isEnabled(); }, 10000));
    QCOMPARE(leagueRequests(), QStringList{base + "pc"});
    QCOMPARE(items(), (QStringList{"Standard", "Hardcore"}));
    QCOMPARE(league.currentText(), QString(AppFixture::kLeague));

    // Another realm: its list is asked for, and the league box waits for it.
    realm.setCurrentText("xbox");
    QCOMPARE(leagueRequests(), (QStringList{base + "pc", base + "xbox"}));
    QVERIFY(!league.isEnabled());

    // And another, before the first has answered: this one's list is shown,
    // with the saved league still chosen, since it is in this list too.
    realm.setCurrentText("sony");
    QCOMPARE(leagueRequests(), (QStringList{base + "pc", base + "xbox", base + "sony"}));
    QVERIFY(QTest::qWaitFor([&] { return league.isEnabled(); }, 10000));
    const QStringList sony_leagues{"Standard", "Hardcore", "Solo Self-Found"};
    QCOMPARE(items(), sony_leagues);
    QCOMPARE(league.currentText(), QString(AppFixture::kLeague));

    // The abandoned request's answer is let go, and changes nothing.
    QCOMPARE(fixture.network->release(), qsizetype(1));
    settleEvents();
    QCOMPARE(items(), sony_leagues);
    QCOMPARE(league.currentText(), QString(AppFixture::kLeague));
    QVERIFY(league.isEnabled());
    QCOMPARE(error.text(), QString());

    QCOMPARE(surprises(fixture), QString());
}

namespace {

    // A league list of one realm, in the shape json::readLeagueList reads
    // (see realmChangeAbandonsTheEarlierLeagueRequest).
    QByteArray leagueList(const QString &realm)
    {
        return QString(R"([{"id":"Standard","realm":"%1"},{"id":"Hardcore","realm":"%1"}])")
            .arg(realm)
            .toUtf8();
    }

    // The realm of a league list request, or nothing for another request.
    std::optional<QString> leagueRealm(const QUrl &url)
    {
        if ((url.host() != "api.pathofexile.com") || (url.path() != "/leagues")) {
            return std::nullopt;
        }
        return QUrlQuery(url).queryItemValue("realm");
    }

} // namespace

// A league list that could not be had blocks Login, and the next realm's list
// (#287), once it arrives, takes the error away and gives Login back.
void AppLoginTest::leagueListFailureIsClearedByTheNextRealm()
{
    AppFixture fixture([](AppFixture &f) {
        storeToken(f, kStoredAccess, kStoredRefresh);
        f.network->answer(kTokenUrl, tokenAnswer(200, grantedToken(kFreshAccess, kFreshRefresh)));
        f.network->answer([](QNetworkAccessManager::Operation,
                             const QUrl &url) -> std::optional<ScriptedNetwork::Answer> {
            const auto realm = leagueRealm(url);
            if (realm == "xbox") {
                return ScriptedNetwork::Answer{.status = 503,
                                               .error = QNetworkReply::ServiceUnavailableError};
            }
            if (realm) {
                return ScriptedNetwork::Answer{.body = leagueList(*realm)};
            }
            return std::nullopt;
        });
    });
    LoginDialog &dialog = fixture.access().login();
    auto &realm = child<QComboBox>(dialog, "realmComboBox");
    auto &league = child<QComboBox>(dialog, "leagueComboBox");
    auto &login = child<QPushButton>(dialog, "loginButton");
    auto &error = child<QLabel>(dialog, "errorLabel");
    QVERIFY(QTest::qWaitFor([&] { return login.isEnabled() && league.isEnabled(); }, 10000));

    realm.setCurrentText("xbox");
    QVERIFY(QTest::qWaitFor([&] { return !error.isHidden(); }, 10000));
    QVERIFY2(error.text().startsWith("Error requesting leagues"), qPrintable(error.text()));
    QVERIFY(!login.isEnabled());

    realm.setCurrentText("sony");
    QVERIFY(QTest::qWaitFor([&] { return league.isEnabled(); }, 10000));
    QCOMPARE(league.currentText(), QString(AppFixture::kLeague));
    QVERIFY(error.isHidden());
    QCOMPARE(error.text(), QString());
    QVERIFY(login.isEnabled());

    QCOMPARE(surprises(fixture), QString());
}

// A league list that cannot be read is said, and blocks Login, as a failed
// request does; choosing the realm again asks again.
void AppLoginTest::unreadableLeagueListIsAnError()
{
    auto xbox_requests = std::make_shared<int>(0);
    AppFixture fixture([xbox_requests](AppFixture &f) {
        storeToken(f, kStoredAccess, kStoredRefresh);
        f.network->answer(kTokenUrl, tokenAnswer(200, grantedToken(kFreshAccess, kFreshRefresh)));
        f.network->answer(
            [xbox_requests](QNetworkAccessManager::Operation,
                            const QUrl &url) -> std::optional<ScriptedNetwork::Answer> {
                const auto realm = leagueRealm(url);
                if ((realm == "xbox") && (++*xbox_requests == 1)) {
                    return ScriptedNetwork::Answer{.body = "<html>Maintenance</html>"};
                }
                if (realm) {
                    return ScriptedNetwork::Answer{.body = leagueList(*realm)};
                }
                return std::nullopt;
            });
    });
    LoginDialog &dialog = fixture.access().login();
    auto &realm = child<QComboBox>(dialog, "realmComboBox");
    auto &league = child<QComboBox>(dialog, "leagueComboBox");
    auto &login = child<QPushButton>(dialog, "loginButton");
    auto &error = child<QLabel>(dialog, "errorLabel");
    QVERIFY(QTest::qWaitFor([&] { return login.isEnabled() && league.isEnabled(); }, 10000));

    realm.setCurrentText("xbox");
    QVERIFY(QTest::qWaitFor([&] { return !error.isHidden(); }, 10000));
    QVERIFY2(error.text().startsWith("Error requesting leagues"), qPrintable(error.text()));
    QVERIFY(!login.isEnabled());
    QVERIFY(!league.isEnabled());

    // The user chooses the same realm again.
    emit realm.activated(realm.currentIndex());
    QVERIFY(QTest::qWaitFor([&] { return league.isEnabled(); }, 10000));
    QCOMPARE(*xbox_requests, 2);
    QVERIFY(error.isHidden());
    QVERIFY(login.isEnabled());

    QCOMPARE(surprises(fixture), QString());
}

// A league list with no league in it is an error, as an unreadable one is,
// even with no league saved to fall back on; choosing the realm again asks
// again.
void AppLoginTest::emptyLeagueListIsAnError()
{
    auto pc_requests = std::make_shared<int>(0);
    AppFixture fixture([pc_requests](AppFixture &f) {
        QSettings settings(f.dir.filePath("settings.ini"), QSettings::IniFormat);
        settings.remove("league");
        storeToken(f, kStoredAccess, kStoredRefresh);
        f.network->answer(kTokenUrl, tokenAnswer(200, grantedToken(kFreshAccess, kFreshRefresh)));
        f.network->answer([pc_requests](QNetworkAccessManager::Operation,
                                        const QUrl &url) -> std::optional<ScriptedNetwork::Answer> {
            const auto realm = leagueRealm(url);
            if (!realm) {
                return std::nullopt;
            }
            if (++*pc_requests == 1) {
                return ScriptedNetwork::Answer{.body = "[]"};
            }
            return ScriptedNetwork::Answer{.body = leagueList(*realm)};
        });
    });
    LoginDialog &dialog = fixture.access().login();
    auto &realm = child<QComboBox>(dialog, "realmComboBox");
    auto &league = child<QComboBox>(dialog, "leagueComboBox");
    auto &login = child<QPushButton>(dialog, "loginButton");
    auto &error = child<QLabel>(dialog, "errorLabel");

    QVERIFY(QTest::qWaitFor([&] { return !error.isHidden(); }, 10000));
    QCOMPARE(error.text(), QString("Error requesting leagues: the list held no leagues"));
    settleEvents();
    QVERIFY(!login.isEnabled());
    QVERIFY(!league.isEnabled());

    // The user chooses the same realm again.
    emit realm.activated(realm.currentIndex());
    QVERIFY(QTest::qWaitFor([&] { return league.isEnabled(); }, 10000));
    QCOMPARE(*pc_requests, 2);
    QVERIFY(error.isHidden());
    QVERIFY(QTest::qWaitFor([&] { return login.isEnabled(); }, 10000));

    QCOMPARE(surprises(fixture), QString());
}

// Login waits while the league list of a newly chosen realm is on its way, and
// is offered again once it is in.
void AppLoginTest::loginWaitsForTheLeagueList()
{
    AppFixture fixture([](AppFixture &f) {
        storeToken(f, kStoredAccess, kStoredRefresh);
        f.network->answer(kTokenUrl, tokenAnswer(200, grantedToken(kFreshAccess, kFreshRefresh)));
        f.network->answer([](QNetworkAccessManager::Operation,
                             const QUrl &url) -> std::optional<ScriptedNetwork::Answer> {
            const auto realm = leagueRealm(url);
            if (!realm) {
                return std::nullopt;
            }
            return ScriptedNetwork::Answer{.body = leagueList(*realm), .hold = (realm == "xbox")};
        });
    });
    LoginDialog &dialog = fixture.access().login();
    auto &realm = child<QComboBox>(dialog, "realmComboBox");
    auto &league = child<QComboBox>(dialog, "leagueComboBox");
    auto &login = child<QPushButton>(dialog, "loginButton");
    QVERIFY(QTest::qWaitFor([&] { return login.isEnabled() && league.isEnabled(); }, 10000));

    realm.setCurrentText("xbox");
    QVERIFY(!login.isEnabled());
    settleEvents();
    QVERIFY(!login.isEnabled());

    QCOMPARE(fixture.network->release(), qsizetype(1));
    QVERIFY(QTest::qWaitFor([&] { return league.isEnabled(); }, 10000));
    QVERIFY(login.isEnabled());

    QCOMPARE(surprises(fixture), QString());
}

// A sign-in error that arrives while the league list's error stands is shown
// with it: Login is still unavailable for that reason, and the label still
// says so (#480).
void AppLoginTest::signInErrorKeepsTheLeagueError()
{
    auto pc_requests = std::make_shared<int>(0);
    AppFixture fixture([pc_requests](AppFixture &f) {
        f.network->answer([pc_requests](QNetworkAccessManager::Operation,
                                        const QUrl &url) -> std::optional<ScriptedNetwork::Answer> {
            const auto realm = leagueRealm(url);
            if (!realm) {
                return std::nullopt;
            }
            if (++*pc_requests == 1) {
                return ScriptedNetwork::Answer{.body = "[]"};
            }
            return ScriptedNetwork::Answer{.body = leagueList(*realm)};
        });
    });
    LoginDialog &dialog = fixture.access().login();
    auto &realm = child<QComboBox>(dialog, "realmComboBox");
    auto &league = child<QComboBox>(dialog, "leagueComboBox");
    auto &error = child<QLabel>(dialog, "errorLabel");
    auto &authenticate = child<QPushButton>(dialog, "authenticateButton");
    const QString league_error = "Error requesting leagues: the list held no leagues";
    const QString denied_error
        = "Authentication failed: access_denied (The user denied the request)";

    QVERIFY(QTest::qWaitFor([&] { return !error.isHidden(); }, 10000));
    QCOMPARE(error.text(), league_error);

    // The browser login is refused while the league error stands.
    authenticate.click();
    QCOMPARE(error.text(), league_error);
    const auto authorize = checkAuthorizeUrl(m_browser.opened.last());
    QVERIFY(authorize);
    QUrlQuery denied;
    denied.addQueryItem("error", "access_denied");
    denied.addQueryItem("error_description", "The user denied the request");
    denied.addQueryItem("state", authorize->state);
    QVERIFY(deliverRedirect(authorize->redirect, denied).contains(kCallbackText));
    QVERIFY(QTest::qWaitFor([&] { return error.text() != league_error; }, 10000));
    QCOMPARE(error.text(), denied_error + "\n" + league_error);
    QVERIFY(!error.isHidden());

    // The list arrives: its error is over, and the sign-in error stays.
    emit realm.activated(realm.currentIndex());
    QVERIFY(QTest::qWaitFor([&] { return league.isEnabled(); }, 10000));
    QCOMPARE(error.text(), denied_error);
    QVERIFY(!error.isHidden());

    QCOMPARE(surprises(fixture), QString());
}

// With no league saved, the box shows the realm's first league, and the
// setting is left alone: it is written from the box, when the user picks a
// league or logs in, so it is always the id the box shows (#480).
void AppLoginTest::firstRunSavesTheLeagueOnlyOnceChosen()
{
    AppFixture fixture([](AppFixture &f) {
        QSettings settings(f.dir.filePath("settings.ini"), QSettings::IniFormat);
        settings.remove("league");
        storeToken(f, kStoredAccess, kStoredRefresh);
        f.network->answer(kTokenUrl, tokenAnswer(200, grantedToken(kFreshAccess, kFreshRefresh)));
        f.network->answer([](QNetworkAccessManager::Operation,
                             const QUrl &url) -> std::optional<ScriptedNetwork::Answer> {
            const auto realm = leagueRealm(url);
            if (!realm) {
                return std::nullopt;
            }
            return ScriptedNetwork::Answer{.body = leagueList(*realm)};
        });
    });
    LoginDialog &dialog = fixture.access().login();
    QSettings &settings = fixture.access().settings();
    auto &league = child<QComboBox>(dialog, "leagueComboBox");
    auto &login = child<QPushButton>(dialog, "loginButton");

    QVERIFY(QTest::qWaitFor([&] { return login.isEnabled() && league.isEnabled(); }, 10000));
    QCOMPARE(league.currentText(), QString("Standard"));
    QVERIFY(!settings.contains("league"));

    // The user picks a league: that is saved.
    league.setCurrentIndex(league.findText("Hardcore"));
    QCOMPARE(settings.value("league").toString(), QString("Hardcore"));

    QCOMPARE(surprises(fixture), QString());
}

namespace {

    // The dialog's league list, driven as a user does, with what each realm's
    // list is answered with set by the scenario. A realm without an answer of
    // its own gets leagueList(). The login is a stored one.
    struct LeagueListScene
    {
        std::map<QString, ScriptedNetwork::Answer> answers; // by realm
        AppFixture fixture;
        LoginDialog &dialog = fixture.access().login();
        QComboBox &realm = child<QComboBox>(dialog, "realmComboBox");
        QComboBox &league = child<QComboBox>(dialog, "leagueComboBox");
        QPushButton &login = child<QPushButton>(dialog, "loginButton");
        QLabel &error = child<QLabel>(dialog, "errorLabel");

        // `saved` is what settings.ini holds besides; a "token" in it is not a
        // setting, and says the stored login is refused.
        explicit LeagueListScene(const QString &saved_league = AppFixture::kLeague,
                                 const std::map<QString, QString> &saved = {})
            : fixture([this, saved_league, saved](AppFixture &f) {
                QSettings settings(f.dir.filePath("settings.ini"), QSettings::IniFormat);
                settings.setValue("league", saved_league);
                for (const auto &[key, value] : saved) {
                    if (key != "token") {
                        settings.setValue(key, value);
                    }
                }
                storeToken(f, kStoredAccess, kStoredRefresh);
                f.network->answer(kTokenUrl,
                                  saved.contains("token")
                                      ? tokenAnswer(400, kInvalidGrant)
                                      : tokenAnswer(200, grantedToken(kFreshAccess, kFreshRefresh)));
                f.network->answer([this](QNetworkAccessManager::Operation,
                                         const QUrl &url) -> std::optional<ScriptedNetwork::Answer> {
                    const auto name = leagueRealm(url);
                    if (!name) {
                        return std::nullopt;
                    }
                    const auto found = answers.find(*name);
                    return (found != answers.end())
                               ? found->second
                               : ScriptedNetwork::Answer{.body = leagueList(*name)};
                });
            })
        {}

        // A choice in the realm box, as Qt reports a user's: the text changes
        // if another realm was chosen, and the choice is told either way.
        void choose(const QString &name)
        {
            realm.setCurrentText(name);
            emit realm.activated(realm.currentIndex());
        }

        // The realms whose list was asked for, in order.
        QStringList asked() const
        {
            QStringList realms;
            for (const ScriptedNetwork::Request &request : fixture.network->requests()) {
                if (const auto name = leagueRealm(request.url)) {
                    realms << *name;
                }
            }
            return realms;
        }

        QStringList listed() const
        {
            QStringList leagues;
            for (int i = 0; i < league.count(); ++i) {
                leagues << league.itemText(i);
            }
            return leagues;
        }

        // A league can be chosen, and Login pressed: the list is in.
        bool offered() const { return league.isEnabled() && login.isEnabled(); }
        // Neither can be: there is no list.
        bool withheld() const { return !league.isEnabled() && !login.isEnabled(); }
        bool waitUntilOffered()
        {
            return QTest::qWaitFor([this] { return offered(); }, 10000);
        }
    };

} // namespace

// The league list is asked for when the dialog is built and when another
// realm is chosen, once each time, also for a realm whose list was had
// before. The same realm chosen again asks nothing while its list is on its
// way or in.
void AppLoginTest::leagueListIsAskedForOnceForEachChoiceOfRealm()
{
    LeagueListScene scene;
    QVERIFY(scene.waitUntilOffered());
    QCOMPARE(scene.asked(), QStringList{"pc"});
    scene.choose("pc");
    QCOMPARE(scene.asked(), QStringList{"pc"});

    scene.choose("sony");
    QCOMPARE(scene.asked(), (QStringList{"pc", "sony"}));
    QVERIFY(scene.waitUntilOffered());

    scene.answers["xbox"] = {.body = leagueList("xbox"), .hold = true};
    scene.choose("xbox");
    scene.choose("xbox");
    QCOMPARE(scene.asked(), (QStringList{"pc", "sony", "xbox"}));
    QCOMPARE(scene.fixture.network->release(), qsizetype(1));
    QVERIFY(scene.waitUntilOffered());

    scene.choose("pc");
    QVERIFY(scene.waitUntilOffered());
    QCOMPARE(scene.asked(), (QStringList{"pc", "sony", "xbox", "pc"}));

    QCOMPARE(surprises(scene.fixture), QString());
}

// A realm chosen while the list of another is on its way: the earlier request
// is dropped without a word, and the dialog waits for the new realm's list.
void AppLoginTest::newRealmsListIsWaitedForWhenTheEarlierIsDropped()
{
    LeagueListScene scene;
    QVERIFY(scene.waitUntilOffered());

    scene.answers["xbox"] = {.body = R"([{"id":"Xbox Stale","realm":"xbox"}])", .hold = true};
    scene.answers["sony"] = {.body = leagueList("sony"), .hold = true};
    scene.choose("xbox");
    QVERIFY(scene.withheld());
    scene.choose("sony");
    settleEvents();
    QVERIFY(scene.withheld());
    QCOMPARE(scene.error.text(), QString());
    QCOMPARE(scene.asked(), (QStringList{"pc", "xbox", "sony"}));

    QCOMPARE(scene.fixture.network->release(), qsizetype(2));
    QVERIFY(scene.waitUntilOffered());
    QCOMPARE(scene.listed(), (QStringList{"Standard", "Hardcore"}));
    QCOMPARE(scene.league.currentText(), QString(AppFixture::kLeague));
    QCOMPARE(scene.error.text(), QString());

    QCOMPARE(surprises(scene.fixture), QString());
}

// Why a list could not be had is said until the next request is answered, not
// only until it is sent: by a list, which takes the error away, or by another
// failure, whose reason replaces it. One choice sends one request.
void AppLoginTest::leagueListErrorStandsUntilTheNextAnswer()
{
    const QString failed = "Error requesting leagues: fake network error";
    const QString unreadable = "Error requesting leagues: the reply could not be read";
    LeagueListScene scene;
    QVERIFY(scene.waitUntilOffered());

    scene.answers["xbox"] = {.status = 503, .error = QNetworkReply::ServiceUnavailableError};
    scene.choose("xbox");
    QVERIFY(QTest::qWaitFor([&] { return !scene.error.isHidden(); }, 10000));
    QCOMPARE(scene.error.text(), failed);
    QVERIFY(scene.withheld());
    QCOMPARE(scene.asked(), (QStringList{"pc", "xbox"}));

    // The same realm again, which fails in another way.
    scene.answers["xbox"] = {.body = "<html>Maintenance</html>", .hold = true};
    scene.choose("xbox");
    scene.choose("xbox");
    QCOMPARE(scene.asked(), (QStringList{"pc", "xbox", "xbox"}));
    QCOMPARE(scene.error.text(), failed);
    QVERIFY(!scene.error.isHidden());
    QVERIFY(scene.withheld());
    QCOMPARE(scene.fixture.network->release(), qsizetype(1));
    QVERIFY(QTest::qWaitFor([&] { return scene.error.text() != failed; }, 10000));
    QCOMPARE(scene.error.text(), unreadable);
    QVERIFY(scene.withheld());

    // Another realm, whose list arrives.
    scene.answers["sony"] = {.body = leagueList("sony"), .hold = true};
    scene.choose("sony");
    QCOMPARE(scene.asked(), (QStringList{"pc", "xbox", "xbox", "sony"}));
    QCOMPARE(scene.error.text(), unreadable);
    QVERIFY(scene.withheld());
    QCOMPARE(scene.fixture.network->release(), qsizetype(1));
    QVERIFY(scene.waitUntilOffered());
    QCOMPARE(scene.error.text(), QString());
    QVERIFY(scene.error.isHidden());
    QCOMPARE(scene.league.currentText(), QString(AppFixture::kLeague));

    QCOMPARE(surprises(scene.fixture), QString());
}

// A saved league no list has, a private one, is shown when each realm's list
// arrives, a failed list between them included; it is not added to the list,
// the setting is left alone, and Login logs in to it.
void AppLoginTest::savedLeagueIsShownThoughNoListHasIt()
{
    const QString saved = "Invented League (PL12345)";
    LeagueListScene scene(saved);
    const QSettings &settings = scene.fixture.access().settings();
    QVERIFY(scene.waitUntilOffered());
    QCOMPARE(scene.league.currentText(), saved);
    QCOMPARE(scene.listed(), (QStringList{"Standard", "Hardcore"}));

    scene.answers["xbox"] = {.status = 503, .error = QNetworkReply::ServiceUnavailableError};
    scene.choose("xbox");
    QVERIFY(QTest::qWaitFor([&] { return !scene.error.isHidden(); }, 10000));
    QCOMPARE(settings.value("league").toString(), saved);

    scene.choose("pc");
    QVERIFY(scene.waitUntilOffered());
    QCOMPARE(scene.league.currentText(), saved);
    QCOMPARE(scene.listed(), (QStringList{"Standard", "Hardcore"}));
    QCOMPARE(settings.value("league").toString(), saved);

    scene.login.click();
    QVERIFY2(scene.fixture.access().hasSession(), qPrintable(scene.error.text()));
    QCOMPARE(scene.fixture.access().identity().league(), saved);
    QCOMPARE(settings.value("league").toString(), saved);

    QCOMPARE(surprises(scene.fixture), QString());
}

namespace {

    constexpr const char *kPoe2List = "https://api.pathofexile.com/character/poe2";

    // The real character list of an account, which has characters in two
    // leagues. Every other list below is invented in its shape, since the
    // repository has no second one.
    const QStringList kPoe2Leagues{"Early Access", "Conquerors of Wraeclast"};

    ScriptedNetwork::Answer poe2List(const QByteArray &body, bool hold = false)
    {
        return {.body = body, .hold = hold};
    }

    ScriptedNetwork::Answer poe2ListIn(const QString &league)
    {
        QJsonObject list = QJsonDocument::fromJson(readScene("poe2-characters-two-leagues.json"))
                               .object();
        QJsonObject entry = list["characters"].toArray().first().toObject();
        if (league.isEmpty()) {
            entry.remove("league");
        } else {
            entry["league"] = league;
        }
        list["characters"] = QJsonArray{entry};
        return poe2List(QJsonDocument(list).toJson(QJsonDocument::Compact));
    }

    ScriptedNetwork::Answer tooManyRequests(const QByteArray &retry_after)
    {
        ScriptedNetwork::Answer answer{.status = 429, .error = QNetworkReply::UnknownContentError};
        if (!retry_after.isEmpty()) {
            answer.headers = {{"Retry-After", retry_after}};
        }
        return answer;
    }

    // The dialog with `poe2` to choose. The login is the stored one's.
    struct Poe2LoginScene : LeagueListScene
    {
        ScriptedNetwork::Answer list = poe2List(readScene("poe2-characters-two-leagues.json"));

        explicit Poe2LoginScene(const std::map<QString, QString> &saved = {})
            : LeagueListScene(AppFixture::kLeague, saved)
        {
            fixture.network->answer(
                [this](QNetworkAccessManager::Operation,
                       const QUrl &url) -> std::optional<ScriptedNetwork::Answer> {
                    return (url.toString() == kPoe2List) ? std::optional(list) : std::nullopt;
                });
        }

        // Runs while a 429 forbids to ask again.
        QTimer &wait() const { return child<QTimer>(dialog, "characterLeaguesWait"); }
        // How often the characters were asked for.
        qsizetype lists() const
        {
            return fixture.network->requested(QNetworkAccessManager::GetOperation, kPoe2List).size();
        }
        bool waitForError(const QString &part)
        {
            return QTest::qWaitFor([&] { return error.text().contains(part); }, 10000);
        }
        // Signs in with the browser, as the account the token endpoint names.
        void authenticate(const LoginTestBrowser &browser)
        {
            child<QPushButton>(dialog, "authenticateButton").click();
            const auto authorize = checkAuthorizeUrl(browser.opened.last());
            QVERIFY(authorize);
            deliverRedirect(authorize->redirect, kCode, authorize->state);
        }
    };

} // namespace

// #643: the leagues of `poe2` are those of the account's characters, so they
// are asked for only once somebody is signed in. A login gives a session of
// the league chosen, which is remembered apart from the other realms' league.
void AppLoginTest::poe2AsksForItsLeaguesOnceSignedIn()
{
    Poe2LoginScene scene({{"realm", "poe2"}, {"token", "refused"}});
    QCOMPARE(scene.realm.currentText(), QString("poe2"));
    QVERIFY(scene.waitForError(kRefusedLoginError));
    QVERIFY(scene.withheld());
    QCOMPARE(scene.league.placeholderText(), QString("Authenticate to see your leagues"));
    scene.choose("poe2");
    QCOMPARE(scene.lists(), 0);
    QCOMPARE(scene.asked(), QStringList());
    auto &note = child<QLabel>(scene.dialog, "realmNoteLabel");
    QVERIFY(!note.isHidden());

    scene.fixture.network->answer(kTokenUrl,
                                  tokenAnswer(200, grantedToken(kFreshAccess, kFreshRefresh)));
    scene.authenticate(m_browser);
    QVERIFY(scene.waitUntilOffered());
    QCOMPARE(scene.lists(), 1);
    QCOMPARE(scene.listed(), kPoe2Leagues);
    QCOMPARE(scene.league.currentText(), kPoe2Leagues.first());
    QVERIFY(!scene.league.isEditable());
    for (const ScriptedNetwork::Request &request : scene.fixture.network->requests()) {
        if (request.url.toString() == kPoe2List) {
            QCOMPARE(request.transfer_timeout, kPoeApiTimeout);
        }
    }

    // The realms with a league list are as they were.
    scene.choose("pc");
    QVERIFY(scene.waitUntilOffered());
    QVERIFY(note.isHidden());
    QVERIFY(scene.league.isEditable());
    QCOMPARE(scene.listed(), (QStringList{"Standard", "Hardcore"}));
    QCOMPARE(scene.league.currentText(), QString(AppFixture::kLeague));

    scene.choose("poe2");
    QVERIFY(scene.offered());
    scene.league.setCurrentText(kPoe2Leagues.last());
    scene.login.click();
    QVERIFY2(scene.fixture.access().hasSession(), qPrintable(scene.error.text()));
    QCOMPARE(scene.fixture.access().identity().realm(), QString("poe2"));
    QCOMPARE(scene.fixture.access().identity().league(), kPoe2Leagues.last());
    const QSettings &settings = scene.fixture.access().settings();
    QCOMPARE(settings.value("realm").toString(), QString("poe2"));
    QCOMPARE(settings.value("league_poe2").toString(), kPoe2Leagues.last());
    QCOMPARE(settings.value("league").toString(), QString(AppFixture::kLeague));
    QCOMPARE(scene.lists(), 1);
    QCOMPARE(surprises(scene.fixture), QString());
}

// The request for the characters is let finish when another realm is chosen,
// and its answer serves the rest of the sign-in, a renewed token included.
void AppLoginTest::poe2AnswerIsKeptWhileAnotherRealmIsChosen()
{
    Poe2LoginScene scene;
    QVERIFY(scene.waitUntilOffered());
    scene.list.hold = true;
    scene.choose("poe2");
    QCOMPARE(scene.lists(), 1);
    QVERIFY(scene.withheld());
    QCOMPARE(scene.listed(), QStringList());

    scene.choose("pc");
    scene.choose("poe2");
    QVERIFY(scene.withheld());
    scene.choose("pc");
    QVERIFY(scene.waitUntilOffered());
    QCOMPARE(scene.fixture.network->release(), qsizetype(1));
    settleEvents();
    QCOMPARE(scene.listed(), (QStringList{"Standard", "Hardcore"}));
    QCOMPARE(scene.league.currentText(), QString(AppFixture::kLeague));

    for (int i = 0; i < 3; ++i) {
        scene.choose("poe2");
        QVERIFY(scene.offered());
        QCOMPARE(scene.listed(), kPoe2Leagues);
        scene.choose("sony");
        QVERIFY(scene.waitUntilOffered());
    }
    scene.choose("poe2");
    const qsizetype posts = tokenPosts(scene.fixture).size();
    refreshNow(scene.fixture);
    QVERIFY(QTest::qWaitFor([&] { return tokenPosts(scene.fixture).size() > posts; }, 10000));
    QVERIFY(scene.waitUntilOffered());
    QCOMPARE(scene.lists(), 1);
    QCOMPARE(surprises(scene.fixture), QString());
}

// Another account's token brings its own leagues: what the earlier account's
// request answers afterwards is not shown.
void AppLoginTest::poe2LeaguesAreThoseOfTheAccountSignedIn()
{
    Poe2LoginScene scene;
    QVERIFY(scene.waitUntilOffered());
    scene.list.hold = true;
    scene.choose("poe2");
    QCOMPARE(scene.lists(), 1);

    scene.list = poe2ListIn("Invented League");
    scene.fixture.network
        ->answer(kTokenUrl,
                 tokenAnswer(200, grantedToken(kOtherAccess, kOtherRefresh, 36000, kOtherAccount)));
    scene.authenticate(m_browser);
    QVERIFY(scene.waitUntilOffered());
    QCOMPARE(scene.lists(), 2);
    scene.fixture.network->release();
    settleEvents();
    QCOMPARE(scene.listed(), QStringList{"Invented League"});

    // The login ends: whose leagues they were is nobody's now.
    scene.fixture.network->answer(kTokenUrl, tokenAnswer(400, kInvalidGrant));
    refreshNow(scene.fixture);
    QVERIFY(scene.waitForError(kRefusedLoginError));
    QVERIFY(scene.withheld());
    QCOMPARE(scene.listed(), QStringList());
    QCOMPARE(scene.lists(), 2);
    QCOMPARE(surprises(scene.fixture), QString());
}

// A list with no character in a league is the account's answer like any
// other: it is said, and `poe2` chosen again asks nothing. Another account's
// list is asked for.
void AppLoginTest::poe2ListWithoutALeagueIsKept()
{
    const QString no_league = "This account has no Path of Exile 2 character in a league. "
                              "Once it has one, restart Acquisition.";
    Poe2LoginScene scene;
    QVERIFY(scene.waitUntilOffered());
    scene.list = poe2List(R"({"characters":[]})");
    for (int i = 0; i < 4; ++i) {
        scene.choose("poe2");
        QVERIFY2(scene.waitForError(no_league), qPrintable(scene.error.text()));
        QVERIFY(scene.withheld());
        scene.choose("poe2");
        scene.choose("pc");
        QVERIFY(scene.waitUntilOffered());
        QCOMPARE(scene.error.text(), QString());
    }
    QCOMPARE(scene.lists(), 1);

    scene.choose("poe2");
    scene.list = poe2ListIn({});
    scene.fixture.network
        ->answer(kTokenUrl,
                 tokenAnswer(200, grantedToken(kOtherAccess, kOtherRefresh, 36000, kOtherAccount)));
    scene.authenticate(m_browser);
    QVERIFY(QTest::qWaitFor([&] { return scene.lists() == 2; }, 10000));
    QVERIFY(scene.waitForError(no_league));
    QVERIFY(scene.withheld());
    QCOMPARE(surprises(scene.fixture), QString());
}

// A list that could not be had is asked for again by the dialog itself, after
// a wait that keeps the login within both of the server's limits. Nothing
// the user does in between asks sooner.
void AppLoginTest::poe2ListThatFailsIsAskedAgainAfterAWait()
{
    using namespace std::chrono_literals;
    const std::vector<std::pair<ScriptedNetwork::Answer, QString>> cases{
        {{.status = 503, .error = QNetworkReply::ServiceUnavailableError},
         "Error requesting leagues: fake network error"},
        {poe2List("<html>Maintenance</html>"),
         "Error requesting leagues: the reply could not be read"},
    };
    Poe2LoginScene scene;
    QVERIFY(scene.waitUntilOffered());
    qsizetype asked = 0;
    for (const auto &[answer, said] : cases) {
        scene.list = answer;
        if (asked == 0) {
            scene.choose("poe2");
        } else {
            scene.wait().start(0);
        }
        ++asked;
        QVERIFY2(scene.waitForError(said), qPrintable(scene.error.text()));
        QVERIFY2(scene.error.text().contains("asks again at"), qPrintable(scene.error.text()));
        QVERIFY(scene.withheld());
        const auto left = scene.wait().remainingTimeAsDuration();
        QVERIFY(left > 80s && left <= 91s);
        for (int i = 0; i < 3; ++i) {
            scene.choose("poe2");
            scene.choose("pc");
            QVERIFY(scene.waitUntilOffered());
            QCOMPARE(scene.error.text(), QString());
            scene.choose("poe2");
        }
        QCOMPARE(scene.lists(), asked);
    }

    scene.list = poe2List(readScene("poe2-characters-two-leagues.json"));
    scene.wait().start(0);
    QVERIFY(scene.waitUntilOffered());
    QCOMPARE(scene.lists(), asked + 1);
    QCOMPARE(scene.error.text(), QString());
    QCOMPARE(scene.listed(), kPoe2Leagues);
    QCOMPARE(surprises(scene.fixture), QString());
}

// A 401 renews the login. A wait that is over meanwhile leaves the request
// to the new token, which sends it once.
void AppLoginTest::poe2ListRefusedForTheTokenIsAskedAgain()
{
    Poe2LoginScene scene;
    QVERIFY(scene.waitUntilOffered());
    scene.list = {.status = 401, .error = QNetworkReply::AuthenticationRequiredError};
    ScriptedNetwork::Answer renewed = tokenAnswer(200,
                                                  grantedToken(kRefreshedAccess, kRefreshedRefresh));
    renewed.hold = true;
    scene.fixture.network->answer(kTokenUrl, renewed);
    scene.choose("poe2");
    QVERIFY(scene.waitForError("Error requesting leagues"));
    QCOMPARE(tokenPosts(scene.fixture).size(), 2);

    scene.list = poe2List(readScene("poe2-characters-two-leagues.json"));
    scene.wait().start(0);
    settleEvents();
    QCOMPARE(scene.lists(), 1);
    scene.fixture.network->release();
    QVERIFY(scene.waitUntilOffered());
    QCOMPARE(scene.lists(), 2);
    QCOMPARE(surprises(scene.fixture), QString());
}

// After a 429 nothing asks for the characters until the server's wait is
// over: not `poe2` chosen again, not another realm in between, not another
// account. Then the dialog asks by itself, if `poe2` is still chosen.
void AppLoginTest::poe2ListTooSoonWaitsAsToldBeforeAskingAgain()
{
    using namespace std::chrono_literals;
    const QString said = "Path of Exile allows no more requests";
    Poe2LoginScene scene;
    QVERIFY(scene.waitUntilOffered());
    scene.list = tooManyRequests("300");
    const QDateTime before = QDateTime::currentDateTime();
    scene.choose("poe2");
    QVERIFY(scene.waitForError(said));
    QVERIFY(scene.withheld());
    // The wait told, and the limiter's margin.
    const auto left = scene.wait().remainingTimeAsDuration();
    QVERIFY(left > 350s && left <= 361s);
    const QTime at = QTime::fromString(scene.error.text().right(9).chopped(1), "HH:mm:ss");
    QVERIFY2(at.isValid(), qPrintable(scene.error.text()));
    const int shown = before.time().secsTo(at);
    QVERIFY(((shown + 86400) % 86400) >= 360 && ((shown + 86400) % 86400) <= 372);

    scene.list = poe2List(readScene("poe2-characters-two-leagues.json"));
    scene.choose("poe2");
    scene.choose("pc");
    QVERIFY(scene.waitUntilOffered());
    QCOMPARE(scene.error.text(), QString());
    scene.choose("poe2");
    QVERIFY(scene.error.text().contains(said));
    scene.fixture.network
        ->answer(kTokenUrl,
                 tokenAnswer(200, grantedToken(kOtherAccess, kOtherRefresh, 36000, kOtherAccount)));
    scene.authenticate(m_browser);
    QVERIFY(
        QTest::qWaitFor([&] { return scene.fixture.access().oauth().account() == kOtherAccount; },
                        10000));
    settleEvents();
    QCOMPARE(scene.lists(), 1);
    QVERIFY(scene.wait().isActive());

    // The wait is over while another realm is chosen: nothing is asked
    // until `poe2` is.
    scene.choose("pc");
    scene.wait().start(0);
    settleEvents();
    QCOMPARE(scene.lists(), 1);

    // Refused again, with no time that can be read, or with one of a month,
    // of which a day is waited for. This time `poe2` stays chosen.
    scene.list = tooManyRequests({});
    scene.choose("poe2");
    QVERIFY(scene.waitForError(said));
    QVERIFY(scene.wait().remainingTimeAsDuration() > 900s);
    scene.list = tooManyRequests("2592000");
    scene.wait().start(0);
    QVERIFY(QTest::qWaitFor([&] { return scene.lists() == 3 && scene.wait().isActive(); }, 10000));
    QVERIFY(scene.wait().remainingTimeAsDuration() > 86400s);
    QVERIFY(scene.wait().remainingTimeAsDuration() <= 86461s);
    // A wait that ends on another day says which.
    const QDateTime until = QDateTime::currentDateTime().addDuration(
        scene.wait().remainingTimeAsDuration());
    const QString day = until.toString("yyyy-MM-dd");
    QVERIFY2(scene.error.text().contains(day), qPrintable(scene.error.text()));
    scene.list = poe2List(readScene("poe2-characters-two-leagues.json"));
    scene.wait().start(0);
    QVERIFY(scene.waitUntilOffered());
    QCOMPARE(scene.lists(), 4);
    QCOMPARE(scene.error.text(), QString());
    QCOMPARE(surprises(scene.fixture), QString());
}

// The wait is kept over a restart, whose login asks nothing before it is
// over. A stored time that is past, no time at all, or further away than any
// wait the login sets (a clock set back) does not hold anybody up.
void AppLoginTest::poe2WaitOutlastsARestart()
{
    const QString key = "poe2_characters_not_before";
    ScriptedNetwork::Answer list = tooManyRequests("300");
    QString stored;
    const auto script = [&](AppFixture &f) {
        QSettings settings(f.dir.filePath("settings.ini"), QSettings::IniFormat);
        settings.setValue("realm", "poe2");
        if (!stored.isEmpty()) {
            settings.setValue(key, stored);
        }
        storeToken(f, kStoredAccess, kStoredRefresh);
        f.network->answer(kTokenUrl, tokenAnswer(200, grantedToken(kFreshAccess, kFreshRefresh)));
        f.network->answer([&list](QNetworkAccessManager::Operation,
                                  const QUrl &url) -> std::optional<ScriptedNetwork::Answer> {
            return (url.toString() == kPoe2List) ? std::optional(list) : std::nullopt;
        });
    };
    AppFixture fixture(script);
    const auto lists = [&] {
        return fixture.network->requested(QNetworkAccessManager::GetOperation, kPoe2List).size();
    };
    const auto error = [&] { return child<QLabel>(fixture.access().login(), "errorLabel").text(); };
    const auto wait = [&]() -> QTimer & {
        return child<QTimer>(fixture.access().login(), "characterLeaguesWait");
    };
    const auto offered = [&] {
        return child<QPushButton>(fixture.access().login(), "loginButton").isEnabled();
    };
    const auto active = [&] {
        return fixture.access().oauth().state() == OAuthManager::LoginState::Active;
    };
    QVERIFY(QTest::qWaitFor([&] { return error().contains("asks again at"); }, 10000));
    const QString at = error().right(9);

    list = poe2List(readScene("poe2-characters-two-leagues.json"));
    fixture.restart(script);
    QVERIFY(QTest::qWaitFor(active, 10000));
    settleEvents();
    QCOMPARE(lists(), 0);
    QVERIFY(!offered());
    QCOMPARE(error().right(9), at);
    QVERIFY(wait().remainingTimeAsDuration() > std::chrono::seconds(340));
    // Somebody is signed in, so the box does not ask to authenticate (#870).
    QCOMPARE(child<QComboBox>(fixture.access().login(), "leagueComboBox").placeholderText(),
             QString());
    wait().start(0);
    QVERIFY(QTest::qWaitFor(offered, 10000));
    QCOMPARE(lists(), 1);
    QVERIFY(!fixture.access().settings().contains(key));

    const QDateTime now = QDateTime::currentDateTimeUtc();
    for (const QString &value : {now.addSecs(-1).toString(Qt::ISODate),
                                 now.addDays(2).toString(Qt::ISODate),
                                 QString("not a time")}) {
        stored = value;
        fixture.restart(script);
        QVERIFY2(QTest::qWaitFor(offered, 10000), qPrintable(value + ": " + error()));
        QCOMPARE(lists(), 1);
        QVERIFY(!fixture.access().settings().contains(key));
    }
    QCOMPARE(surprises(fixture), QString());
}

// During a wait the League box asks to authenticate while nobody is signed in,
// and only then: a login that comes or ends meanwhile changes it, and leaves
// the wait as it is (#870).
void AppLoginTest::poe2WaitAsksToAuthenticateOnlyWhileNobodyIsSignedIn()
{
    const QString ask = "Authenticate to see your leagues";
    const QString until = QDateTime::currentDateTimeUtc().addSecs(600).toString(Qt::ISODateWithMs);
    Poe2LoginScene scene(
        {{"realm", "poe2"}, {"token", "refused"}, {"poe2_characters_not_before", until}});
    QVERIFY(scene.waitForError(kRefusedLoginError));
    QVERIFY(scene.wait().isActive());
    QCOMPARE(scene.league.placeholderText(), ask);

    const auto state = [&] { return scene.fixture.access().oauth().state(); };
    scene.fixture.network->answer(kTokenUrl,
                                  tokenAnswer(200, grantedToken(kFreshAccess, kFreshRefresh)));
    scene.authenticate(m_browser);
    QVERIFY(QTest::qWaitFor([&] { return state() == OAuthManager::LoginState::Active; }, 10000));
    settleEvents();
    QCOMPARE(scene.league.placeholderText(), QString());
    QVERIFY(scene.withheld());

    scene.fixture.network->answer(kTokenUrl, tokenAnswer(400, kInvalidGrant));
    refreshNow(scene.fixture);
    QVERIFY(QTest::qWaitFor([&] { return state() == OAuthManager::LoginState::Ended; }, 10000));
    settleEvents();
    QCOMPARE(scene.league.placeholderText(), ask);

    QVERIFY(scene.error.text().contains("asks again at"));
    QVERIFY(scene.wait().isActive());
    QCOMPARE(scene.lists(), 0);
    QCOMPARE(surprises(scene.fixture), QString());
}

// The league remembered for `poe2` is chosen again while a character is in
// it. When none is any more, no league is chosen for the user.
void AppLoginTest::savedPoe2LeagueIsChosenOnlyWhileItIsListed()
{
    Poe2LoginScene scene({{"realm", "poe2"}, {"league_poe2", kPoe2Leagues.last()}});
    QVERIFY(scene.waitUntilOffered());
    QCOMPARE(scene.asked(), QStringList());
    QCOMPARE(scene.lists(), 1);
    QCOMPARE(scene.league.currentText(), kPoe2Leagues.last());

    scene.list = poe2ListIn("Invented League");
    scene.fixture.network
        ->answer(kTokenUrl,
                 tokenAnswer(200, grantedToken(kOtherAccess, kOtherRefresh, 36000, kOtherAccount)));
    scene.authenticate(m_browser);
    QVERIFY(
        QTest::qWaitFor([&] { return scene.listed() == QStringList{"Invented League"}; }, 10000));
    QCOMPARE(scene.league.currentText(), QString());
    QCOMPARE(scene.league.placeholderText(), QString("Choose a league"));
    scene.login.click();
    QVERIFY(!scene.fixture.access().hasSession());
    QCOMPARE(scene.error.text(), QString("Please select a league before logging in."));
    QCOMPARE(scene.fixture.access().settings().value("league_poe2").toString(), kPoe2Leagues.last());

    scene.league.setCurrentIndex(0);
    QCOMPARE(scene.fixture.access().settings().value("league_poe2").toString(),
             QString("Invented League"));
    QCOMPARE(scene.fixture.access().settings().value("league").toString(),
             QString(AppFixture::kLeague));
    QCOMPARE(surprises(scene.fixture), QString());
}

// A start on `poe2` asks for no league list, so the first one is asked for
// when another realm is chosen, with the login's token already set. The list
// is public and refuses that token: it has to be asked for without it.
void AppLoginTest::leavingPoe2OnceSignedInGetsTheLeagueList()
{
    AppFixture fixture([](AppFixture &f) {
        QSettings(f.dir.filePath("settings.ini"), QSettings::IniFormat).setValue("realm", "poe2");
        storeToken(f, kStoredAccess, kStoredRefresh);
        f.network->answer(kTokenUrl, tokenAnswer(200, grantedToken(kFreshAccess, kFreshRefresh)));
        f.network->answer(kPoe2List, {.body = readScene("poe2-characters-two-leagues.json")});
    });
    LoginDialog &dialog = fixture.access().login();
    auto &realm = child<QComboBox>(dialog, "realmComboBox");
    auto &league = child<QComboBox>(dialog, "leagueComboBox");
    auto &login = child<QPushButton>(dialog, "loginButton");
    auto &error = child<QLabel>(dialog, "errorLabel");
    QCOMPARE(realm.currentText(), QString("poe2"));
    QVERIFY(QTest::qWaitFor([&] { return login.isEnabled(); }, 10000));
    QCOMPARE(fixture.network->requested(QNetworkAccessManager::GetOperation, "/leagues"),
             QStringList{});

    realm.setCurrentText("pc");
    QVERIFY(QTest::qWaitFor([&] { return login.isEnabled() || !error.isHidden(); }, 10000));
    QCOMPARE(error.text(), QString());
    QVERIFY(login.isEnabled());
    QVERIFY(league.findText(AppFixture::kLeague) >= 0);

    QCOMPARE(surprises(fixture), QString());
}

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
            QVERIFY(QDir(f.dir.filePath("data")).removeRecursively());
            QVERIFY(QDir(f.dir.path()).mkpath("data"));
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

    constexpr const char *kStashList = "https://api.pathofexile.com/stash/Hardcore";

    QLabel &loginStateLabel(AppFixture &fixture)
    {
        return child<QLabel>(fixture.window(), "loginStateLabel");
    }

} // namespace

// #500: the API answers 401 in the session, for the access token held. The
// login renews it at once, rather than wait for its refresh timer (a
// computer that slept may be hours past it), and the next refresh works.
void AppLoginTest::apiRejectionRenewsTheLogin()
{
    AppFixture fixture([](AppFixture &f) {
        storeToken(f, kStoredAccess, kStoredRefresh);
        answerTokenRequestsInTurn(f,
                                  {tokenAnswer(200, grantedToken(kFreshAccess, kFreshRefresh)),
                                   tokenAnswer(200,
                                               grantedToken(kRefreshedAccess, kRefreshedRefresh))});
        // The stash list's first GET is turned away. (A HEAD turned away
        // would also hold the endpoint in the rate limiter's setup cooldown,
        // D4, which is not the login's business.)
        f.network->answer(
            [rejected = false](QNetworkAccessManager::Operation op,
                               const QUrl &url) mutable -> std::optional<ScriptedNetwork::Answer> {
                if (rejected || (op != QNetworkAccessManager::GetOperation)
                    || (url.toString() != kStashList)) {
                    return std::nullopt;
                }
                rejected = true;
                return ScriptedNetwork::Answer{.status = 401,
                                               .error = QNetworkReply::AuthenticationRequiredError};
            });
    });
    OAuthManager &oauth = fixture.access().oauth();
    QVERIFY(
        QTest::qWaitFor([&] { return oauth.state() == OAuthManager::LoginState::Active; }, 10000));
    QVERIFY(fixture.logInAndLoad());
    QVERIFY(loginStateLabel(fixture).isHidden());

    auto *refresh_checked = fixture.window().findChild<QAction *>("actionRefreshCheckedTabs");
    QVERIFY(refresh_checked);
    QVERIFY(!AppFixture::isClean(fixture.refresh([&] { refresh_checked->trigger(); })));

    // The rejected token is renewed, without waiting for its timer.
    QVERIFY(QTest::qWaitFor([&] { return tokenPosts(fixture).size() == 2; }, 10000));
    QCOMPARE(AppFixture::formField(tokenPosts(fixture)[1], "refresh_token"), kFreshRefresh);
    QVERIFY(
        QTest::qWaitFor([&] { return oauth.state() == OAuthManager::LoginState::Active; }, 10000));
    const auto stored = storedToken(fixture);
    QVERIFY(stored);
    QCOMPARE(stored->access_token.reveal(), kRefreshedAccess);
    QVERIFY(loginStateLabel(fixture).isHidden());

    QVERIFY(AppFixture::isClean(fixture.refresh([&] { refresh_checked->trigger(); })));
    QCOMPARE(surprises(fixture), QString());
    checkNoSecretLogged({kStoredAccess,
                         kStoredRefresh,
                         kFreshAccess,
                         kFreshRefresh,
                         kRefreshedAccess,
                         kRefreshedRefresh});
}

// #500: the server refuses the login's refresh in the session. The login has
// ended: the token leaves the store, the window says so once and goes on
// saying it in the status bar, and the refresh timer sends nothing more.
void AppLoginTest::refusedRenewalEndsTheLoginInTheSession()
{
    AppFixture fixture([](AppFixture &f) {
        storeToken(f, kStoredAccess, kStoredRefresh);
        answerTokenRequestsInTurn(f,
                                  {tokenAnswer(200, grantedToken(kFreshAccess, kFreshRefresh)),
                                   tokenAnswer(400, kInvalidGrant)});
    });
    OAuthManager &oauth = fixture.access().oauth();
    QVERIFY(
        QTest::qWaitFor([&] { return oauth.state() == OAuthManager::LoginState::Active; }, 10000));
    QVERIFY(fixture.logInAndLoad());
    QVERIFY(loginStateLabel(fixture).isHidden());

    refreshNow(fixture);
    QVERIFY(
        QTest::qWaitFor([&] { return oauth.state() == OAuthManager::LoginState::Ended; }, 10000));
    QCOMPARE(storedToken(fixture).has_value(), false);
    QVERIFY(!loginStateLabel(fixture).isHidden());
    QCOMPARE(loginStateLabel(fixture).text(),
             QString("Logged out: restart Acquisition to log in again"));
    QVERIFY(QTest::qWaitFor([&] { return !fixture.dialogs.isEmpty(); }, 10000));
#ifdef Q_OS_MACOS
    // A message box has no title on macOS: QMessageBox::setWindowTitle does
    // nothing there, as Apple's guidelines ask.
    const QString title;
#else
    const QString title = "Acquisition";
#endif
    QCOMPARE(fixture.dialogs, QStringList{title + ": Path of Exile has ended your login."});

    // The timer's refresh is not sent: it would only be refused. No refresh
    // was started, so there is none whose requests could still be on their
    // way.
    const QStringList before = fixture.apiRequests();
    fixture.access().itemsManager().OnAutoRefreshTimer();
    settleEvents();
    QVERIFY(!WorkerTestAccess(fixture.access().itemsWorker()).isUpdating());
    QCOMPARE(fixture.apiRequests(), before);

    QCOMPARE(fixture.network->unanswered(), QStringList());
    QCOMPARE(tokenPosts(fixture).size(), 2);
    checkNoSecretLogged({kStoredAccess, kStoredRefresh, kFreshAccess, kFreshRefresh});
}

namespace {

    // Calls the slot a click on Login calls. A disabled button takes no
    // click, so this is how a scenario asks what a press does in a state
    // that offers no Login: the dialog checks the press itself, and does not
    // rely on the button for it.
    bool pressLogin(LoginDialog &dialog)
    {
        return QMetaObject::invokeMethod(&dialog, "OnLoginButtonClicked", Qt::DirectConnection);
    }

} // namespace

// #577: Path of Exile refuses a login the dialog has shown as held, before
// Login is pressed. The dialog follows the login's state: Login is no longer
// offered, a press that arrives all the same logs nobody in, and no login is
// shown as held. Authenticating again, here as someone else, gives Login
// back.
void AppLoginTest::loginIsWithdrawnWhenTheHeldLoginIsRefused()
{
    AppFixture fixture([](AppFixture &f) {
        storeToken(f, kStoredAccess, kStoredRefresh);
        answerTokenRequestsInTurn(
            f,
            {// The refresh at start.
             tokenAnswer(200, grantedToken(kFreshAccess, kFreshRefresh)),
             // The next refresh, refused.
             tokenAnswer(400, kInvalidGrant),
             // The browser login afterwards, as someone else.
             tokenAnswer(200, grantedToken(kOtherAccess, kOtherRefresh, 36000, kOtherAccount))});
    });
    LoginDialog &dialog = fixture.access().login();
    OAuthManager &oauth = fixture.access().oauth();
    auto &league = child<QComboBox>(dialog, "leagueComboBox");
    auto &login = child<QPushButton>(dialog, "loginButton");
    auto &error = child<QLabel>(dialog, "errorLabel");
    auto &authenticate = child<QPushButton>(dialog, "authenticateButton");
    auto &authenticated = child<QLabel>(dialog, "authenticateLabel");

    // The stored login is refreshed and shown, and Login is offered.
    QVERIFY(QTest::qWaitFor([&] { return league.count() == 2; }, 10000));
    QVERIFY(QTest::qWaitFor([&] { return login.isEnabled(); }, 10000));
    QCOMPARE(authenticated.text(), authenticatedAs(AppFixture::kAccount));
    QCOMPARE(authenticate.text(), QString(kReauthenticate));
    league.setCurrentIndex(league.findText(AppFixture::kLeague));

    // Its next refresh is refused.
    refreshNow(fixture);
    QVERIFY(
        QTest::qWaitFor([&] { return oauth.state() == OAuthManager::LoginState::Ended; }, 10000));
    QCOMPARE(storedToken(fixture).has_value(), false);
    QCOMPARE(error.text(), QString(kRefusedLoginError));

    QVERIFY(!login.isEnabled());
    QVERIFY(pressLogin(dialog));
    QVERIFY2(!fixture.access().hasSession(), "a session started on a login Path of Exile refused");
    QVERIFY(dialog.isVisible());
    // The state says why; the press adds nothing to it.
    QCOMPARE(error.text(), QString(kRefusedLoginError));
    QCOMPARE(login.text(), QString("Login"));
    QVERIFY(!login.isEnabled());
    QCOMPARE(authenticated.text(), QString(kNotAuthenticated));
    QCOMPARE(authenticate.text(), QString(kAuthenticate));

    // Only a new login replaces the one that ended.
    authenticate.click();
    QCOMPARE(m_browser.opened.size(), 1);
    const auto authorize = checkAuthorizeUrl(m_browser.opened.first());
    QVERIFY(authorize);
    QVERIFY(deliverRedirect(authorize->redirect, kCode, authorize->state).contains(kCallbackText));
    QVERIFY(QTest::qWaitFor([&] { return login.isEnabled(); }, 10000));
    QCOMPARE(authenticated.text(), authenticatedAs(kOtherAccount));
    QCOMPARE(authenticate.text(), QString(kReauthenticate));
    QVERIFY(error.isHidden());
    login.click();
    QVERIFY2(fixture.access().hasSession(), qPrintable(error.text()));
    QCOMPARE(fixture.access().identity().account(), kOtherAccount);

    const QList<QByteArray> posts = tokenPosts(fixture);
    QCOMPARE(posts.size(), 3);
    QCOMPARE(m_browser.opened.size(), 1);
    QCOMPARE(surprises(fixture), QString());
    checkNoSecretLogged({kStoredAccess,
                         kStoredRefresh,
                         kFreshAccess,
                         kFreshRefresh,
                         kCode,
                         AppFixture::formField(posts[2], "code_verifier"),
                         kOtherAccess,
                         kOtherRefresh});
}

// #577: while the login is being renewed, Login waits. It is not offered, a
// press that arrives all the same logs nobody in, and nothing is said: a
// renewal is no error of the user's. The login is still shown as held. Once
// the renewal is granted Login is offered again, and logs in.
void AppLoginTest::loginWaitsWhileTheLoginIsRenewed()
{
    AppFixture fixture([](AppFixture &f) {
        storeToken(f, kStoredAccess, kStoredRefresh);
        answerTokenRequestsInTurn(f,
                                  {// The refresh at start.
                                   tokenAnswer(200, grantedToken(kFreshAccess, kFreshRefresh)),
                                   // The next refresh, kept back while the scenario looks.
                                   heldBack(tokenAnswer(200,
                                                        grantedToken(kRefreshedAccess,
                                                                     kRefreshedRefresh)))});
    });
    LoginDialog &dialog = fixture.access().login();
    OAuthManager &oauth = fixture.access().oauth();
    auto &league = child<QComboBox>(dialog, "leagueComboBox");
    auto &login = child<QPushButton>(dialog, "loginButton");
    auto &error = child<QLabel>(dialog, "errorLabel");
    auto &authenticate = child<QPushButton>(dialog, "authenticateButton");
    auto &authenticated = child<QLabel>(dialog, "authenticateLabel");

    QVERIFY(QTest::qWaitFor([&] { return league.count() == 2; }, 10000));
    QVERIFY(QTest::qWaitFor([&] { return login.isEnabled(); }, 10000));
    league.setCurrentIndex(league.findText(AppFixture::kLeague));

    // The refresh is out.
    refreshNow(fixture);
    QVERIFY(QTest::qWaitFor([&] { return tokenPosts(fixture).size() == 2; }, 10000));
    QCOMPARE(oauth.state(), OAuthManager::LoginState::Renewing);
    QVERIFY(!login.isEnabled());
    QVERIFY(error.isHidden());
    QVERIFY(pressLogin(dialog));
    QVERIFY2(!fixture.access().hasSession(), "a session started while the login was being renewed");
    QVERIFY(error.isHidden());
    QCOMPARE(error.text(), QString());
    QCOMPARE(login.text(), QString("Login"));
    QVERIFY(!login.isEnabled());
    QCOMPARE(authenticated.text(), authenticatedAs(AppFixture::kAccount));
    QCOMPARE(authenticate.text(), QString(kReauthenticate));

    // It is granted.
    QCOMPARE(fixture.network->release(), 1);
    QVERIFY(
        QTest::qWaitFor([&] { return oauth.state() == OAuthManager::LoginState::Active; }, 10000));
    QVERIFY(login.isEnabled());
    QVERIFY(error.isHidden());
    login.click();
    QVERIFY2(fixture.access().hasSession(), qPrintable(error.text()));
    QCOMPARE(fixture.access().identity().account(), QString(AppFixture::kAccount));

    QCOMPARE(m_browser.opened, QList<QUrl>());
    QCOMPARE(surprises(fixture), QString());
    checkNoSecretLogged({kStoredAccess,
                         kStoredRefresh,
                         kFreshAccess,
                         kFreshRefresh,
                         kRefreshedAccess,
                         kRefreshedRefresh});
}

// #577: the computer slept past the access token's expiry, and the refresh
// timer, overdue, has not fired yet, so the login is still Active. Login
// logs in: whether the token still serves is the login's own business, and
// the timer renews it as soon as it fires.
void AppLoginTest::loginWithAnExpiredAccessTokenLogsIn()
{
    AppFixture fixture([](AppFixture &f) {
        storeToken(f, kStoredAccess, kStoredRefresh);
        answerTokenRequestsInTurn(f,
                                  {// The refresh at start, kept back until the league list is in.
                                   // The token it grants expires in two seconds, shorter than the
                                   // lead time, so its refresh is due at half its life: a second
                                   // after the grant.
                                   heldBack(
                                       tokenAnswer(200,
                                                   grantedToken(kFreshAccess, kFreshRefresh, 2))),
                                   // That refresh, once the timer fires.
                                   tokenAnswer(200,
                                               grantedToken(kRefreshedAccess, kRefreshedRefresh))});
    });
    LoginDialog &dialog = fixture.access().login();
    OAuthManager &oauth = fixture.access().oauth();
    auto &league = child<QComboBox>(dialog, "leagueComboBox");
    auto &login = child<QPushButton>(dialog, "loginButton");
    auto &error = child<QLabel>(dialog, "errorLabel");

    QVERIFY(QTest::qWaitFor([&] { return league.count() == 2; }, 10000));
    league.setCurrentIndex(league.findText(AppFixture::kLeague));
    QCOMPARE(fixture.network->release(), 1);
    QVERIFY(QTest::qWaitFor([&] { return login.isEnabled(); }, 10000));

    // The computer sleeps: nothing runs, the refresh timer included, until
    // the access token has expired.
    QTest::qSleep(2200);
    QCOMPARE(oauth.state(), OAuthManager::LoginState::Active);
    QCOMPARE(tokenPosts(fixture).size(), 1);
    auto stored = storedToken(fixture);
    QVERIFY(stored);
    QCOMPARE(stored->access_token.reveal(), kFreshAccess);
    QVERIFY(stored->access_expiration);
    QVERIFY(*stored->access_expiration < QDateTime::currentDateTime());
    // The timer is overdue, and has not fired.
    const auto due = OAuthTestAccess(oauth).refreshDue();
    QVERIFY(due);
    QVERIFY2(due->count() == 0, qPrintable(QString::number(due->count())));

    login.click();
    QVERIFY2(fixture.access().hasSession(), qPrintable(error.text()));
    QCOMPARE(fixture.access().identity().account(), QString(AppFixture::kAccount));

    // The timer fires, and the login renews its token.
    QVERIFY(QTest::qWaitFor([&] { return tokenPosts(fixture).size() == 2; }, 10000));
    QCOMPARE(AppFixture::formField(tokenPosts(fixture)[1], "refresh_token"), kFreshRefresh);
    QVERIFY(QTest::qWaitFor(
        [&] {
            stored = storedToken(fixture);
            return stored && (stored->access_token.reveal() == kRefreshedAccess);
        },
        10000));
    QCOMPARE(oauth.state(), OAuthManager::LoginState::Active);

    QCOMPARE(m_browser.opened, QList<QUrl>());
    QCOMPARE(surprises(fixture), QString());
    checkNoSecretLogged({kStoredAccess,
                         kStoredRefresh,
                         kFreshAccess,
                         kFreshRefresh,
                         kRefreshedAccess,
                         kRefreshedRefresh});
}

// #577: a press of Login that arrives with no login held, or with one whose
// renewal is being retried, logs nobody in. With none held it says so; what
// a retry means the dialog says already, from the login's state, and the
// press adds nothing to it.
void AppLoginTest::pressOfLoginWithoutAnActiveLoginLogsNobodyIn()
{
    AppFixture fixture([](AppFixture &f) {
        answerTokenRequestsInTurn(
            f,
            {// The browser login.
             tokenAnswer(200, grantedToken(kFreshAccess, kFreshRefresh)),
             // Its refresh, which gets no answer.
             ScriptedNetwork::Answer{.status = 0, .error = QNetworkReply::ConnectionRefusedError}});
    });
    LoginDialog &dialog = fixture.access().login();
    OAuthManager &oauth = fixture.access().oauth();
    auto &league = child<QComboBox>(dialog, "leagueComboBox");
    auto &login = child<QPushButton>(dialog, "loginButton");
    auto &error = child<QLabel>(dialog, "errorLabel");
    auto &authenticate = child<QPushButton>(dialog, "authenticateButton");
    auto &authenticated = child<QLabel>(dialog, "authenticateLabel");

    // No login.
    QVERIFY(QTest::qWaitFor([&] { return league.count() == 2; }, 10000));
    QCOMPARE(oauth.state(), OAuthManager::LoginState::None);
    QVERIFY(!login.isEnabled());
    QVERIFY(pressLogin(dialog));
    QVERIFY(!fixture.access().hasSession());
    QCOMPARE(error.text(), QString("You are not authenticated."));
    QCOMPARE(login.text(), QString("Login"));
    QVERIFY(!login.isEnabled());

    // The user authenticates, and the login's next refresh gets no answer.
    authenticate.click();
    QVERIFY(error.isHidden());
    QCOMPARE(m_browser.opened.size(), 1);
    const auto authorize = checkAuthorizeUrl(m_browser.opened.first());
    QVERIFY(authorize);
    QVERIFY(deliverRedirect(authorize->redirect, kCode, authorize->state).contains(kCallbackText));
    QVERIFY(QTest::qWaitFor([&] { return login.isEnabled(); }, 10000));
    refreshNow(fixture);
    QVERIFY(QTest::qWaitFor([&] { return oauth.state() == OAuthManager::LoginState::Retrying; },
                            10000));
    QCOMPARE(error.text(), QString(kUnreachableError));

    QVERIFY(!login.isEnabled());
    QVERIFY(pressLogin(dialog));
    QVERIFY2(!fixture.access().hasSession(),
             "a session started on a login whose renewal is being retried");
    QCOMPARE(error.text(), QString(kUnreachableError));
    QCOMPARE(login.text(), QString("Login"));
    QVERIFY(!login.isEnabled());
    // The login is kept, and still shown as held.
    QCOMPARE(authenticated.text(), authenticatedAs(AppFixture::kAccount));
    QCOMPARE(authenticate.text(), QString(kReauthenticate));

    const QList<QByteArray> posts = tokenPosts(fixture);
    QCOMPARE(posts.size(), 2);
    QCOMPARE(m_browser.opened.size(), 1);
    QCOMPARE(surprises(fixture), QString());
    checkNoSecretLogged(
        {kCode, AppFixture::formField(posts[0], "code_verifier"), kFreshAccess, kFreshRefresh});
}

// #577: the account the dialog names, and the one a session is for, is the
// account of the login OAuthManager holds. With one account's login held
// and a Login refused, a refresh of that login leaves the refusal shown: it
// was about this account (#295). The browser login, finished as someone
// else, then takes the held login's place: the dialog names the other
// account, the refusal goes, and Login gives the other account's session.
void AppLoginTest::accountShownAndLoggedInIsTheOneHeld()
{
    AppFixture fixture([](AppFixture &f) {
        storeToken(f, kStoredAccess, kStoredRefresh);
        answerTokenRequestsInTurn(
            f,
            {// The refresh at start.
             tokenAnswer(200, grantedToken(kFreshAccess, kFreshRefresh)),
             // The next refresh, of the same account's login.
             tokenAnswer(200, grantedToken(kRefreshedAccess, kRefreshedRefresh)),
             // The browser login, as someone else.
             tokenAnswer(200, grantedToken(kOtherAccess, kOtherRefresh, 36000, kOtherAccount))});
    });
    LoginDialog &dialog = fixture.access().login();
    OAuthManager &oauth = fixture.access().oauth();
    auto &league = child<QComboBox>(dialog, "leagueComboBox");
    auto &login = child<QPushButton>(dialog, "loginButton");
    auto &error = child<QLabel>(dialog, "errorLabel");
    auto &authenticate = child<QPushButton>(dialog, "authenticateButton");
    auto &authenticated = child<QLabel>(dialog, "authenticateLabel");
    const QString refusal = "Please select a league before logging in.";

    QVERIFY(QTest::qWaitFor([&] { return league.count() == 2; }, 10000));
    QVERIFY(QTest::qWaitFor([&] { return login.isEnabled(); }, 10000));
    QCOMPARE(oauth.account(), QString(AppFixture::kAccount));
    QCOMPARE(authenticated.text(), authenticatedAs(AppFixture::kAccount));

    // The user starts to authenticate as someone else, and meanwhile
    // presses Login with no league chosen: it is refused.
    authenticate.click();
    QCOMPARE(m_browser.opened.size(), 1);
    const auto authorize = checkAuthorizeUrl(m_browser.opened.first());
    QVERIFY(authorize);
    league.setCurrentIndex(-1);
    login.click();
    QCOMPARE(error.text(), refusal);
    QVERIFY(!fixture.access().hasSession());

    // The held login is refreshed. It is the same account's, so the refusal
    // stays.
    refreshNow(fixture);
    QVERIFY(QTest::qWaitFor(
        [&] {
            const auto stored = storedToken(fixture);
            return stored && (stored->refresh_token.reveal() == kRefreshedRefresh);
        },
        10000));
    QCOMPARE(oauth.account(), QString(AppFixture::kAccount));
    QCOMPARE(authenticated.text(), authenticatedAs(AppFixture::kAccount));
    QCOMPARE(error.text(), refusal);

    // The browser login is finished, as the other account.
    QVERIFY(deliverRedirect(authorize->redirect, kCode, authorize->state).contains(kCallbackText));
    QVERIFY(QTest::qWaitFor([&] { return oauth.account() == kOtherAccount; }, 10000));
    QCOMPARE(authenticated.text(), authenticatedAs(kOtherAccount));
    QCOMPARE(authenticate.text(), QString(kReauthenticate));
    QCOMPARE(error.text(), QString());

    league.setCurrentIndex(league.findText(AppFixture::kLeague));
    login.click();
    QVERIFY2(fixture.access().hasSession(), qPrintable(error.text()));
    QCOMPARE(fixture.access().identity().account(), kOtherAccount);
    QCOMPARE(fixture.access().settings().value("account").toString(), kOtherAccount);

    const QList<QByteArray> posts = tokenPosts(fixture);
    QCOMPARE(posts.size(), 3);
    QCOMPARE(m_browser.opened.size(), 1);
    QCOMPARE(surprises(fixture), QString());
    checkNoSecretLogged({kStoredAccess,
                         kStoredRefresh,
                         kFreshAccess,
                         kFreshRefresh,
                         kRefreshedAccess,
                         kRefreshedRefresh,
                         kCode,
                         AppFixture::formField(posts[2], "code_verifier"),
                         kOtherAccess,
                         kOtherRefresh});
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

// #295: a Login refused for its account's data ends nothing: a browser
// login the user started, as another account, is still waiting, and once it
// is finished Login gives that account's session, whose data opens.
void AppLoginTest::refusedStoreLeavesTheBrowserLoginWaiting()
{
    AppFixture fixture([](AppFixture &f) {
        storeToken(f, kStoredAccess, kStoredRefresh);
        answerRefreshThenOtherAccount(f);
        runOnUserStore(f, {"PRAGMA user_version = 6"});
    });
    LoginDialog &dialog = fixture.access().login();
    auto &league = child<QComboBox>(dialog, "leagueComboBox");
    auto &login = child<QPushButton>(dialog, "loginButton");
    auto &error = child<QLabel>(dialog, "errorLabel");
    auto &authenticate = child<QPushButton>(dialog, "authenticateButton");
    auto &authenticated = child<QLabel>(dialog, "authenticateLabel");

    QVERIFY(QTest::qWaitFor([&] { return league.count() == 2; }, 10000));
    QVERIFY(QTest::qWaitFor([&] { return login.isEnabled(); }, 10000));
    authenticate.click();
    QCOMPARE(m_browser.opened.size(), 1);
    const auto authorize = checkAuthorizeUrl(m_browser.opened.first());
    QVERIFY(authorize);

    league.setCurrentIndex(league.findText(AppFixture::kLeague));
    login.click();
    QVERIFY(!fixture.access().hasSession());
    QCOMPARE(error.text(), newerStoreMessage(fixture));
    QCOMPARE(authenticate.text(), QString(kAuthenticating));

    // The browser login is still waiting: its redirect is taken.
    QVERIFY(deliverRedirect(authorize->redirect, kCode, authorize->state).contains(kCallbackText));
    QVERIFY(QTest::qWaitFor([&] { return tokenPosts(fixture).size() == 2; }, 10000));
    QVERIFY(QTest::qWaitFor(
        [&] {
            return authenticated.text()
                   == QString("You are authenticated as \"%1\"").arg(kOtherAccount);
        },
        10000));
    // The refusal was of the other account's data: it is not shown beside
    // this one.
    QCOMPARE(error.text(), QString());

    login.click();
    QVERIFY2(fixture.access().hasSession(), qPrintable(error.text()));
    QCOMPARE(fixture.access().identity().account(), kOtherAccount);
    QCOMPARE(fixture.access().settings().value("account").toString(), kOtherAccount);
    QVERIFY(!dialog.isVisible());

    QCOMPARE(m_browser.opened.size(), 1);
    QCOMPARE(surprises(fixture), QString());
    checkNoSecretLogged({kStoredAccess,
                         kStoredRefresh,
                         kFreshAccess,
                         kFreshRefresh,
                         kCode,
                         kOtherAccess,
                         kOtherRefresh});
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
