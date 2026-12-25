// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz
// Decisions: network-redesign

// Logging in, step 1 of the release smoke list (RELEASE.md, "The smoke
// list"; #380), on the real Application (appfixture.h): the login dialog,
// the OAuth manager and the token store are the application's own. One
// scenario per process.
//
// The rules of the login are not here: the transitions of its state machine
// are tst_oauthmanager's table, and the login window's league lists
// tst_logindialog's. What is here is what the application does with a
// login, and what a table cannot say.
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

#include <mutex>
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

    void storedTokenIsRefreshedAndLogsIn();
    void browserLoginStoresTheTokenAndLogsIn();
    void rejectedStoredTokenIsDroppedAndSaid();
    void unreachableServerKeepsTheStoredToken();
    void loginEndsAWaitingBrowserLogin();
    void refreshWithNoAnswerAtStartIsSaid();
    void codeWithEscapesIsExchangedAsSent();
    void leavingPoe2OnceSignedInGetsTheLeagueList();
    void poe2LoginShowsItsCharacters();
    void apiRejectionRenewsTheLogin();
    void refusedRenewalEndsTheLoginInTheSession();
    // #577: Login follows the login's state.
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
    // Another account's login, as the browser sign-in of someone else gives.
    const QString kOtherAccount = "OtherAccount#1111";
    const QString kOtherAccess = "fake-other-access-token-9999";
    const QString kOtherRefresh = "fake-other-refresh-token-0000";
    // The held login's token once refreshed again, later in the run.
    const QString kRefreshedAccess = "fake-refreshed-access-token-aaaa";
    const QString kRefreshedRefresh = "fake-refreshed-refresh-token-bbbb";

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

    // What the label beside it reads with a login held.
    QString authenticatedAs(const QString &account)
    {
        return QString("You are authenticated as \"%1\"").arg(account);
    }

    // What the dialog says when the server refuses the stored login, and
    // while a refresh that failed any other way waits to be tried again.
    constexpr const char *kRefusedLoginError
        = "The stored login was refused by Path of Exile. Please authenticate again.";
    constexpr const char *kUnreachableError
        = "Could not refresh the stored login: the Path of Exile server could not be reached. "
          "Trying again.";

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

    // Refreshes the login held now, as the refresh timer does when the
    // access token is about to expire. A scenario that calls it decides the
    // moment, instead of a token's expiry against the wall clock.
    void refreshNow(AppFixture &f)
    {
        OAuthTestAccess(f.access().oauth()).refreshNow();
    }

} // namespace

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
