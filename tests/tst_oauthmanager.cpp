// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

// OAuthManager's state machine as a table: each row is a sequence of events
// and the state of both regions after each one (oauthmanager.cpp has the
// diagram). The manager is driven alone, over a network whose replies the
// row completes by hand, in any order. tst_applogin runs the same cases
// through the whole application.

#include <QTest>

#include <QDateTime>
#include <QDesktopServices>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTimeZone>

#include "datastore/sqlitedatastore.h"
#include "fakenetworkmanager.h"
#include "oauthtestaccess.h"
#include "testsuite.h"
#include "util/oauthmanager.h"
#include "util/oauthtoken.h"

// Takes the addresses the manager asks the browser to open.
class OAuthTestBrowser : public QObject
{
    Q_OBJECT
public slots:
    void open(const QUrl &) {}
};

class OAuthManagerTest : public QObject
{
    Q_OBJECT

private slots:
    void init();
    void cleanup();
    void transitions_data();
    void transitions();
    void classify_data();
    void classify();
    void storedLoginIsWritten();
    void storedLoginIsRead();

private:
    OAuthTestBrowser m_browser;
};

void OAuthManagerTest::init()
{
    QDesktopServices::setUrlHandler("https", &m_browser, "open");
}

void OAuthManagerTest::cleanup()
{
    QDesktopServices::unsetUrlHandler("https");
}

namespace {

    QByteArray token(const QString &account, int expires_in)
    {
        return QJsonDocument(
                   QJsonObject{{"access_token", "access-" + account},
                               {"expires_in", expires_in},
                               {"token_type", "bearer"},
                               {"scope", "account:leagues account:stashes account:characters"},
                               {"username", account},
                               {"refresh_token", "refresh-" + account}})
            .toJson(QJsonDocument::Compact);
    }

} // namespace

// Steps:
//   authenticate      initLogin()
//   redirect          the redirect of the waiting login, with a code
//   redirect wrong    a redirect with another state
//   redirect again    the last redirect sent again
//   end               endLogin(), as Login does
//   timer             the refresh timer fires
//   reject A          the API answers 401 to a request with A's access token
//   grant N A [S]     request N (from 0) is answered with a token for A,
//                     which expires in S seconds (36000)
//   refuse N          request N is answered 400 invalid_grant
//   fail N            request N gets no answer (connection refused)
//   answer N S [R]    request N is answered with HTTP status S, a body that
//                     names an error, and Retry-After R if given
// After each step, and before the first, the state is "login / browser",
// with the account of the login held (OAuthManager::account), if one is,
// after another " / ". After each step, too,
// the last stateChanged names the login's state, and an Ended login has left
// no token in the store. At the end, `running`
// lists the requests still on their way: a request whose state was left is
// not among them, it was aborted. `due` is when the refresh timer fires, in
// seconds, or -1 when it is not armed.
void OAuthManagerTest::transitions_data()
{
    QTest::addColumn<bool>("stored");
    QTest::addColumn<QStringList>("steps");
    QTest::addColumn<QStringList>("states");
    QTest::addColumn<QStringList>("signals_");
    QTest::addColumn<int>("requests");
    QTest::addColumn<QList<int>>("running");
    QTest::addColumn<int>("due");

    // clang-format off
    QTest::newRow("stored login refreshed") << true
        << QStringList{"grant 0 A"}
        << QStringList{"Renewing / NoBrowser / Stored", "Active / NoBrowser / A"}
        << QStringList{"granted A"} << 1 << QList<int>{} << 35700;
    QTest::newRow("stored login refused") << true
        << QStringList{"refuse 0"}
        << QStringList{"Renewing / NoBrowser / Stored", "Ended / NoBrowser"}
        << QStringList{} << 1 << QList<int>{} << -1;
    QTest::newRow("stored login unreachable is tried again") << true
        << QStringList{"fail 0"}
        << QStringList{"Renewing / NoBrowser / Stored", "Retrying+1 / NoBrowser / Stored"}
        << QStringList{} << 1 << QList<int>{} << 30;
    QTest::newRow("browser login") << false
        << QStringList{"authenticate", "redirect", "grant 0 A"}
        << QStringList{"NoLogin / NoBrowser", "NoLogin / Waiting", "NoLogin / Exchanging",
                       "Active / NoBrowser / A"}
        << QStringList{"granted A"} << 1 << QList<int>{} << 35700;
    QTest::newRow("redirect with another state") << false
        << QStringList{"authenticate", "redirect wrong"}
        << QStringList{"NoLogin / NoBrowser", "NoLogin / Waiting", "NoLogin / NoBrowser"}
        << QStringList{"loginFailed"} << 0 << QList<int>{} << -1;
    QTest::newRow("refused exchange keeps the login held") << true
        << QStringList{"grant 0 A", "authenticate", "redirect", "refuse 1"}
        << QStringList{"Renewing / NoBrowser / Stored", "Active / NoBrowser / A",
                       "Active / Waiting / A", "Active / Exchanging / A",
                       "Active / NoBrowser / A"}
        << QStringList{"granted A", "loginFailed"} << 2 << QList<int>{} << 35700;
    QTest::newRow("#410 stored login refreshed while the browser is out") << true
        << QStringList{"authenticate", "grant 0 A", "redirect", "grant 1 B"}
        << QStringList{"Renewing / NoBrowser / Stored", "Renewing / Waiting / Stored",
                       "Active / Waiting / A", "Active / Exchanging / A",
                       "Active / NoBrowser / B"}
        << QStringList{"granted A", "granted B"} << 2 << QList<int>{} << 35700;
    QTest::newRow("#410 refused refresh while the browser is out") << false
        << QStringList{"authenticate", "redirect", "grant 0 A", "authenticate", "timer",
                       "refuse 1"}
        << QStringList{"NoLogin / NoBrowser", "NoLogin / Waiting", "NoLogin / Exchanging",
                       "Active / NoBrowser / A", "Active / Waiting / A",
                       "Renewing / Waiting / A", "Ended / Waiting"}
        << QStringList{"granted A"} << 2 << QList<int>{} << -1;
    QTest::newRow("#414 Login during the exchange") << true
        << QStringList{"grant 0 A", "authenticate", "redirect", "end"}
        << QStringList{"Renewing / NoBrowser / Stored", "Active / NoBrowser / A",
                       "Active / Waiting / A", "Active / Exchanging / A",
                       "Active / NoBrowser / A"}
        << QStringList{"granted A"} << 2 << QList<int>{} << 35700;
    QTest::newRow("Authenticate again during the exchange") << false
        << QStringList{"authenticate", "redirect", "authenticate", "redirect", "grant 1 A"}
        << QStringList{"NoLogin / NoBrowser", "NoLogin / Waiting", "NoLogin / Exchanging",
                       "NoLogin / Waiting", "NoLogin / Exchanging", "Active / NoBrowser / A"}
        << QStringList{"granted A"} << 2 << QList<int>{} << 35700;
    QTest::newRow("stale refresh at start") << true
        << QStringList{"authenticate", "redirect", "grant 1 B"}
        << QStringList{"Renewing / NoBrowser / Stored", "Renewing / Waiting / Stored",
                       "Renewing / Exchanging / Stored", "Active / NoBrowser / B"}
        << QStringList{"granted B"} << 2 << QList<int>{} << 35700;
    QTest::newRow("redirect during a refresh") << true
        << QStringList{"grant 0 A", "authenticate", "timer", "redirect", "grant 2 B"}
        << QStringList{"Renewing / NoBrowser / Stored", "Active / NoBrowser / A",
                       "Active / Waiting / A", "Renewing / Waiting / A",
                       "Renewing / Exchanging / A", "Active / NoBrowser / B"}
        << QStringList{"granted A", "granted B"} << 3 << QList<int>{} << 35700;
    QTest::newRow("refresh answered during the exchange") << true
        << QStringList{"grant 0 A", "authenticate", "redirect", "timer", "grant 2 A",
                       "grant 1 B"}
        << QStringList{"Renewing / NoBrowser / Stored", "Active / NoBrowser / A",
                       "Active / Waiting / A", "Active / Exchanging / A",
                       "Renewing / Exchanging / A", "Active / Exchanging / A",
                       "Active / NoBrowser / B"}
        << QStringList{"granted A", "granted A", "granted B"} << 3 << QList<int>{} << 35700;
    QTest::newRow("redirect sent again during the exchange") << false
        << QStringList{"authenticate", "redirect", "redirect again"}
        << QStringList{"NoLogin / NoBrowser", "NoLogin / Waiting", "NoLogin / Exchanging",
                       "NoLogin / Exchanging"}
        << QStringList{} << 1 << QList<int>{0} << -1;
    QTest::newRow("one refresh at a time") << true
        << QStringList{"grant 0 A", "timer", "timer"}
        << QStringList{"Renewing / NoBrowser / Stored", "Active / NoBrowser / A",
                       "Renewing / NoBrowser / A", "Renewing / NoBrowser / A"}
        << QStringList{"granted A"} << 2 << QList<int>{1} << -1;
    QTest::newRow("no refresh without a login held") << false
        << QStringList{"timer", "authenticate", "timer"}
        << QStringList{"NoLogin / NoBrowser", "NoLogin / NoBrowser", "NoLogin / Waiting",
                       "NoLogin / Waiting"}
        << QStringList{} << 0 << QList<int>{} << -1;
    QTest::newRow("a refresh that fails is tried again") << true
        << QStringList{"grant 0 A", "timer", "fail 1"}
        << QStringList{"Renewing / NoBrowser / Stored", "Active / NoBrowser / A",
                       "Renewing / NoBrowser / A", "Retrying+1 / NoBrowser / A"}
        << QStringList{"granted A"} << 2 << QList<int>{} << 30;
    QTest::newRow("tried again later each time, up to a cap") << true
        << QStringList{"grant 0 A", "timer", "fail 1", "timer", "fail 2", "timer", "fail 3",
                       "timer", "fail 4", "timer", "fail 5"}
        << QStringList{"Renewing / NoBrowser / Stored", "Active / NoBrowser / A",
                       "Renewing / NoBrowser / A", "Retrying+1 / NoBrowser / A",
                       "Renewing+1 / NoBrowser / A",
                       "Retrying+2 / NoBrowser / A",
                       "Renewing+2 / NoBrowser / A",
                       "Retrying+3 / NoBrowser / A",
                       "Renewing+3 / NoBrowser / A",
                       "Retrying+4 / NoBrowser / A",
                       "Renewing+4 / NoBrowser / A",
                       "Retrying+5 / NoBrowser / A"}
        << QStringList{"granted A"} << 6 << QList<int>{} << 120;
    QTest::newRow("a retry that succeeds holds the new token") << true
        << QStringList{"grant 0 A", "timer", "fail 1", "timer", "grant 2 A"}
        << QStringList{"Renewing / NoBrowser / Stored", "Active / NoBrowser / A",
                       "Renewing / NoBrowser / A", "Retrying+1 / NoBrowser / A",
                       "Renewing+1 / NoBrowser / A", "Active / NoBrowser / A"}
        << QStringList{"granted A", "granted A"} << 3 << QList<int>{} << 35700;
    QTest::newRow("a refused refresh ends the login") << true
        << QStringList{"grant 0 A", "timer", "refuse 1", "timer"}
        << QStringList{"Renewing / NoBrowser / Stored", "Active / NoBrowser / A",
                       "Renewing / NoBrowser / A", "Ended / NoBrowser",
                       "Ended / NoBrowser"}
        << QStringList{"granted A"} << 2 << QList<int>{} << -1;
    QTest::newRow("a browser login after a refusal holds its token") << true
        << QStringList{"grant 0 A", "timer", "refuse 1", "authenticate", "redirect", "grant 2 B"}
        << QStringList{"Renewing / NoBrowser / Stored", "Active / NoBrowser / A",
                       "Renewing / NoBrowser / A", "Ended / NoBrowser",
                       "Ended / Waiting", "Ended / Exchanging",
                       "Active / NoBrowser / B"}
        << QStringList{"granted A", "granted B"} << 3 << QList<int>{} << 35700;
    QTest::newRow("a refresh answered 500 is tried again") << true
        << QStringList{"grant 0 A", "timer", "answer 1 500"}
        << QStringList{"Renewing / NoBrowser / Stored", "Active / NoBrowser / A",
                       "Renewing / NoBrowser / A", "Retrying+1 / NoBrowser / A"}
        << QStringList{"granted A"} << 2 << QList<int>{} << 30;
    QTest::newRow("a refresh answered 429 waits as long as it is asked") << true
        << QStringList{"grant 0 A", "timer", "answer 1 429 90"}
        << QStringList{"Renewing / NoBrowser / Stored", "Active / NoBrowser / A",
                       "Renewing / NoBrowser / A", "Retrying+1 / NoBrowser / A"}
        << QStringList{"granted A"} << 2 << QList<int>{} << 90;
    QTest::newRow("a short-lived token is refreshed at half its life") << false
        << QStringList{"authenticate", "redirect", "grant 0 A 300"}
        << QStringList{"NoLogin / NoBrowser", "NoLogin / Waiting", "NoLogin / Exchanging",
                       "Active / NoBrowser / A"}
        << QStringList{"granted A"} << 1 << QList<int>{} << 150;
    // #500: a 401 from the API for the token held is an event of the login.
    QTest::newRow("a 401 for the token held renews it") << true
        << QStringList{"grant 0 A", "reject A", "grant 1 A"}
        << QStringList{"Renewing / NoBrowser / Stored", "Active / NoBrowser / A",
                       "Renewing / NoBrowser / A", "Active / NoBrowser / A"}
        << QStringList{"granted A", "granted A"} << 2 << QList<int>{} << 35700;
    QTest::newRow("a 401 whose renewal is refused ends the login") << true
        << QStringList{"grant 0 A", "reject A", "refuse 1"}
        << QStringList{"Renewing / NoBrowser / Stored", "Active / NoBrowser / A",
                       "Renewing / NoBrowser / A", "Ended / NoBrowser"}
        << QStringList{"granted A"} << 2 << QList<int>{} << -1;
    QTest::newRow("a 401 for an earlier token changes nothing") << true
        << QStringList{"grant 0 A", "timer", "grant 1 B", "reject A"}
        << QStringList{"Renewing / NoBrowser / Stored", "Active / NoBrowser / A",
                       "Renewing / NoBrowser / A", "Active / NoBrowser / B",
                       "Active / NoBrowser / B"}
        << QStringList{"granted A", "granted B"} << 2 << QList<int>{} << 35700;
    QTest::newRow("a 401 while renewing waits for the renewal") << true
        << QStringList{"grant 0 A", "timer", "reject A"}
        << QStringList{"Renewing / NoBrowser / Stored", "Active / NoBrowser / A",
                       "Renewing / NoBrowser / A", "Renewing / NoBrowser / A"}
        << QStringList{"granted A"} << 2 << QList<int>{1} << -1;
    QTest::newRow("a 401 while retrying waits for the timer") << true
        << QStringList{"grant 0 A", "timer", "fail 1", "reject A"}
        << QStringList{"Renewing / NoBrowser / Stored", "Active / NoBrowser / A",
                       "Renewing / NoBrowser / A", "Retrying+1 / NoBrowser / A",
                       "Retrying+1 / NoBrowser / A"}
        << QStringList{"granted A"} << 2 << QList<int>{} << 30;
    QTest::newRow("a 401 after the login ended changes nothing") << true
        << QStringList{"grant 0 A", "timer", "refuse 1", "reject A", "timer"}
        << QStringList{"Renewing / NoBrowser / Stored", "Active / NoBrowser / A",
                       "Renewing / NoBrowser / A", "Ended / NoBrowser", "Ended / NoBrowser",
                       "Ended / NoBrowser"}
        << QStringList{"granted A"} << 2 << QList<int>{} << -1;
    // clang-format on
}

void OAuthManagerTest::transitions()
{
    QFETCH(bool, stored);
    QFETCH(QStringList, steps);
    QFETCH(QStringList, states);
    QFETCH(QStringList, signals_);
    QFETCH(int, requests);
    QFETCH(QList<int>, running);
    QFETCH(int, due);

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    FakeNetworkManager network;
    SqliteDataStore datastore(dir.filePath("global.db"));
    if (stored) {
        datastore.Set(DataStore::ReplaceOnly::OAuthToken,
                      R"({"username":"Stored","refresh_token":"refresh-Stored"})");
    }
    OAuthManager manager(network, datastore);
    const OAuthTestAccess access(manager);

    QStringList emitted;
    connect(&manager, &OAuthManager::grantAccess, this, [&](const OAuthToken &token) {
        emitted << "granted " + token.username;
    });
    connect(&manager, &OAuthManager::loginFailed, this, [&] { emitted << "loginFailed"; });
    // What the rest of the application hears of the login's state.
    OAuthManager::LoginState heard = manager.state();
    connect(&manager, &OAuthManager::stateChanged, this, [&](OAuthManager::LoginState state) {
        QVERIFY(state != heard);
        heard = state;
    });

    const auto state = [&] {
        const QString account = manager.account();
        return access.state() + (account.isEmpty() ? QString() : " / " + account);
    };

    QCOMPARE(state(), states.value(0));
    QString last_state;
    for (qsizetype i = 0; i < steps.size(); ++i) {
        const QStringList step = steps[i].split(' ');
        const QString &verb = step[0];
        if (verb == "authenticate") {
            QVERIFY(manager.initLogin());
        } else if (verb == "redirect") {
            const QString waiting = access.waitingState();
            if (step.value(1) == "again") {
                access.redirect({{"code", "code"}, {"state", last_state}});
            } else if (step.value(1) == "wrong") {
                access.redirect({{"code", "code"}, {"state", waiting + "-wrong"}});
            } else {
                last_state = waiting;
                access.redirect({{"code", "code"}, {"state", waiting}});
            }
        } else if (verb == "end") {
            manager.endLogin();
        } else if (verb == "timer") {
            access.refreshNow();
        } else if (verb == "reject") {
            emit network.bearerRejected(Credential("access-" + step.value(1)));
        } else {
            const int n = step.value(1).toInt();
            QVERIFY(n < network.count());
            InFlightReply *reply = network.sent(size_t(n)).reply;
            QVERIFY(reply);
            if (verb == "grant") {
                reply->finish({{"Content-Type", "application/json"}},
                              200,
                              QNetworkReply::NoError,
                              token(step.value(2), step.value(3, "36000").toInt()));
            } else if (verb == "refuse") {
                reply->finish({{"Content-Type", "application/json"}},
                              400,
                              QNetworkReply::ProtocolInvalidOperationError,
                              R"({"error":"invalid_grant"})");
            } else if (verb == "answer") {
                QList<QNetworkReply::RawHeaderPair> headers{{"Content-Type", "application/json"}};
                if (step.size() > 3) {
                    headers.append({"Retry-After", step[3].toLatin1()});
                }
                const int status = step.value(2).toInt();
                reply->finish(headers,
                              status,
                              (status == 429) ? QNetworkReply::UnknownContentError
                                              : QNetworkReply::InternalServerError,
                              status == 429 ? R"({"error":"rate_limited"})"
                                            : R"({"error":"server_error"})");
            } else {
                QCOMPARE(verb, QString("fail"));
                reply->finish({}, 0, QNetworkReply::ConnectionRefusedError);
            }
        }
        QVERIFY2(state() == states.value(i + 1),
                 qPrintable(QString("after '%1': %2, expected %3")
                                .arg(steps[i], state(), states.value(i + 1))));
        QCOMPARE(heard, manager.state());
        if (manager.state() == OAuthManager::LoginState::Ended) {
            QCOMPARE(datastore.Get(DataStore::ReplaceOnly::OAuthToken), QString());
        }
    }
    QCOMPARE(emitted, signals_);
    QCOMPARE(network.count(), requests);
    QList<int> still_running;
    for (int n = 0; n < network.count(); ++n) {
        if (network.sent(size_t(n)).reply && network.sent(size_t(n)).reply->isRunning()) {
            still_running << n;
        }
    }
    QCOMPARE(still_running, running);
    const auto remaining = access.refreshDue();
    const int seconds = remaining ? int(remaining->count() / 1000) : -1;
    // A coarse timer may report a second either way.
    QVERIFY2(std::abs(seconds - due) <= 1,
             qPrintable(QString("refresh due in %1 s, expected %2").arg(seconds).arg(due)));
}

// What an answer of the token endpoint comes to (OAuthManager::classify):
// only a 4xx other than 429 that names an error refuses the grant; any other
// failure is passing, and is tried again no sooner than Retry-After asks.
void OAuthManagerTest::classify_data()
{
    QTest::addColumn<int>("status");
    QTest::addColumn<QByteArray>("body");
    QTest::addColumn<int>("retry_after"); // -1 for none
    QTest::addColumn<QString>("verdict");

    const QByteArray granted = token("A", 36000);
    // clang-format off
    QTest::newRow("200 with a token") << 200 << granted << -1 << "granted";
    QTest::newRow("200 malformed") << 200 << QByteArray("{\"access_token\":") << -1 << "retry";
    QTest::newRow("200 without a token") << 200 << QByteArray("{}") << -1 << "retry";
    QTest::newRow("400 invalid_grant") << 400 << QByteArray(R"({"error":"invalid_grant"})") << -1 << "refused";
    QTest::newRow("400 another error") << 400 << QByteArray(R"({"error":"invalid_request"})") << -1 << "refused";
    QTest::newRow("400 an error that is not a string") << 400 << QByteArray(R"({"error":{"code":1}})") << -1 << "retry";
    QTest::newRow("401 invalid_client") << 401 << QByteArray(R"({"error":"invalid_client"})") << -1 << "refused";
    QTest::newRow("429 with Retry-After") << 429 << QByteArray(R"({"error":"rate_limited"})") << 90 << "retry after 90";
    QTest::newRow("429 without Retry-After") << 429 << QByteArray() << -1 << "retry";
    QTest::newRow("500 naming an error") << 500 << QByteArray(R"({"error":"server_error"})") << -1 << "retry";
    QTest::newRow("503 temporarily_unavailable") << 503 << QByteArray(R"({"error":"temporarily_unavailable"})") << 30 << "retry after 30";
    QTest::newRow("503 from the CDN, in HTML") << 503 << QByteArray("<html>Service Unavailable</html>") << -1 << "retry";
    QTest::newRow("no answer") << 0 << QByteArray() << -1 << "retry";
    // clang-format on
}

void OAuthManagerTest::classify()
{
    QFETCH(int, status);
    QFETCH(QByteArray, body);
    QFETCH(int, retry_after);
    QFETCH(QString, verdict);
    QCOMPARE(OAuthTestAccess::classify(status,
                                       body,
                                       retry_after < 0 ? std::nullopt
                                                       : std::optional<int>(retry_after)),
             verdict);
}

// The login in the global store is read by later versions and by earlier ones,
// and one that does not read is lost. These two tests hold its JSON: the
// keys, the value types and the date format.
void OAuthManagerTest::storedLoginIsWritten()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    FakeNetworkManager network;
    SqliteDataStore datastore(dir.filePath("global.db"));
    datastore.Set(DataStore::ReplaceOnly::OAuthToken, R"({"refresh_token":"made-up-old"})");
    const OAuthManager manager(network, datastore);
    QCOMPARE(network.count(), 1);
    network.sent(0).reply->finish({{"Content-Type", "application/json"}},
                                  200,
                                  QNetworkReply::NoError,
                                  R"({"access_token":"made-up/access+\"é\"","expires_in":36000,)"
                                  R"("token_type":"bearer","scope":"account:stashes",)"
                                  R"("username":"Tester#1234","sub":"made-up-sub",)"
                                  R"("refresh_token":"made-up/refresh+\\="})");

    const QString stored = datastore.Get(DataStore::ReplaceOnly::OAuthToken);
    const QString birthday
        = QJsonDocument::fromJson(stored.toUtf8()).object().value("birthday").toString();
    const QDateTime received = QDateTime::fromString(birthday, Qt::RFC2822Date).toLocalTime();
    QVERIFY2(received.isValid(), qPrintable(stored));
    QCOMPARE(stored,
             QString(R"({"access_token":"made-up/access+\"é\"","expires_in":36000,)"
                     R"("refresh_token":"made-up/refresh+\\=","scope":"account:stashes",)"
                     R"("username":"Tester#1234","sub":"made-up-sub","token_type":"bearer",)"
                     R"("birthday":"%1","access_expiration":"%2","refresh_expiration":"%3"})")
                 .arg(birthday,
                      received.addSecs(36000).toString(Qt::RFC2822Date),
                      received.addDays(7).toString(Qt::RFC2822Date)));
}

void OAuthManagerTest::storedLoginIsRead()
{
    const OAuthToken token = OAuthToken::fromJson(
        R"({"access_token":"made-up/access+\"é\"","expires_in":36000,)"
        R"("refresh_token":"made-up/refresh+\\=","scope":"account:stashes",)"
        R"("username":"Tester#1234","sub":"made-up-sub","token_type":"bearer",)"
        R"("birthday":"01 Dec 2026 10:00:00 +0100",)"
        R"("access_expiration":"01 Dec 2026 20:00:00 +0100",)"
        R"("refresh_expiration":"08 Dec 2026 10:00:00 +0100"})");

    QCOMPARE(token.access_token.reveal(), QString(R"(made-up/access+"é")"));
    QCOMPARE(token.expires_in, 36000);
    QCOMPARE(token.refresh_token.reveal(), QString(R"(made-up/refresh+\=)"));
    QCOMPARE(token.scope, QString("account:stashes"));
    QCOMPARE(token.username, QString("Tester#1234"));
    QCOMPARE(token.sub, QString("made-up-sub"));
    QCOMPARE(token.token_type, QString("bearer"));
    const QDateTime received(QDate(2026, 12, 1), QTime(9, 0), QTimeZone::UTC);
    QCOMPARE(token.birthday, received);
    QCOMPARE(token.access_expiration, received.addSecs(36000));
    QCOMPARE(token.refresh_expiration, received.addDays(7));
}

ACQ_TEST_MAIN(OAuthManagerTest)
#include "tst_oauthmanager.moc"
