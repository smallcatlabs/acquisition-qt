// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include <QTest>

#include <QNetworkCookie>
#include <QNetworkCookieJar>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QScopedPointer>
#include <QSignalSpy>
#include <QUrl>

#include "fakenetworkmanager.h"
#include "testsuite.h"
#include "util/networkmanager.h"
#include "version_defines.h"

// What NetworkManager adds to a request before it is sent.

namespace {

    class RequestingNetworkManager : public NetworkManager
    {
    public:
        // The request as it leaves, with what createRequest added. Nothing
        // listens on the port, and the reply is aborted at once.
        QNetworkRequest sent(const QString &url)
        {
            QUrl target(url);
            target.setPort(9);
            QScopedPointer<QNetworkReply> reply(
                createRequest(QNetworkAccessManager::GetOperation, QNetworkRequest(target)));
            reply->abort();
            return reply->request();
        }
    };

    const QString kStashIndex = "https://www.pathofexile.com/character-window/get-stash-items";
    const QString kForum = "https://www.pathofexile.com/forum/edit-thread/1";
    const QString kTokenEndpoint = "https://www.pathofexile.com/oauth/token";
    const QString kApi = "https://api.pathofexile.com/stash/Standard";
    const QString kLeagues = "https://api.pathofexile.com/leagues?type=main&compact=1&realm=pc";
    const QString kCdn = "https://webcdn.pathofexile.com/image.png";
    const QString kBareDomain = "https://pathofexile.com/";

    // What a reply from `url` does to the jar when it carries the
    // Set-Cookie the server sends to a request without a session (#498):
    // POESESSID=<value>; path=/; domain=.pathofexile.com; secure; HttpOnly.
    void serverIssuesSession(NetworkManager &network, const QString &url, const QByteArray &value)
    {
        QNetworkCookie cookie("POESESSID", value);
        cookie.setDomain(".pathofexile.com");
        cookie.setPath("/");
        cookie.setSecure(true);
        cookie.setHttpOnly(true);
        network.cookieJar()->setCookiesFromUrl({cookie}, QUrl(url));
    }

    // The POESESSID values a request to `url` would carry, in order.
    QList<QByteArray> sessionsSentTo(NetworkManager &network, const QString &url)
    {
        QList<QByteArray> values;
        for (const QNetworkCookie &cookie : network.cookieJar()->cookiesForUrl(QUrl(url))) {
            if (cookie.name() == "POESESSID") {
                values.append(cookie.value());
            }
        }
        return values;
    }

} // namespace

class NetworkManagerTest : public QObject
{
    Q_OBJECT

private slots:
    // #499 (F75): every request names the application the way GGG's
    // developer documentation asks, OAuth {clientId}/{version} (contact:
    // {contact}), with the client id the OAuth flow signs in with.
    void userAgentHasTheDocumentedForm();

    // #498 (F74). The server gives every request that arrives without a
    // POESESSID a new anonymous session, set on .pathofexile.com, and with
    // two POESESSIDs www.pathofexile.com reads the first. So the user's
    // POESESSID goes to www.pathofexile.com alone, the anonymous session the
    // server issued goes to the API and the token endpoint, and neither can
    // stand in for the other.
    void userSessionGoesOnlyToTheWebsite();
    void issuedSessionGoesToTheApiAndTokenEndpoint();
    void issuedSessionNeverReplacesTheUsers();
    void clearingRemovesOnlyTheUsersSession();
    void otherCookiesKeepTheirUsualRules();

    // #500: a 401 from the API for a request that carried a bearer token is
    // reported with that token, the one the request was sent with.
    void apiRejectionNamesTheTokenSent_data();
    void apiRejectionNamesTheTokenSent();
};

void NetworkManagerTest::userAgentHasTheDocumentedForm()
{
    RequestingNetworkManager network;
    const QByteArray expected = "OAuth acquisition/" APP_VERSION_STRING
                                " (contact: " APP_PUBLISHER_EMAIL ")";
    for (const char *url : {"https://api.pathofexile.com/league",
                            "https://www.pathofexile.com/oauth/token",
                            "https://web.poecdn.com/image.png"}) {
        QCOMPARE(network.sent(url).rawHeader("User-Agent"), expected);
    }
}

void NetworkManagerTest::userSessionGoesOnlyToTheWebsite()
{
    NetworkManager network;
    network.setPoeSessionId("user-session");
    for (const QString &url : {kStashIndex, kForum}) {
        QCOMPARE(sessionsSentTo(network, url), QList<QByteArray>{"user-session"});
    }
    for (const QString &url : {kTokenEndpoint, kApi, kCdn, kBareDomain}) {
        QVERIFY2(sessionsSentTo(network, url).isEmpty(), qPrintable(url));
    }
}

// The order at start-up: the token refresh and the league list go out before
// the user's POESESSID is installed, and their replies issue sessions.
void NetworkManagerTest::issuedSessionGoesToTheApiAndTokenEndpoint()
{
    NetworkManager network;
    serverIssuesSession(network, kTokenEndpoint, "issued-by-token-endpoint");
    serverIssuesSession(network, "https://api.pathofexile.com/leagues", "issued-by-api");
    network.setPoeSessionId("user-session");

    for (const QString &url : {kStashIndex, kForum}) {
        QCOMPARE(sessionsSentTo(network, url), QList<QByteArray>{"user-session"});
    }
    // The last one issued: the session the server last handed this client.
    for (const QString &url : {kApi, kTokenEndpoint}) {
        QCOMPARE(sessionsSentTo(network, url), QList<QByteArray>{"issued-by-api"});
    }
    for (const QString &url : {kCdn, kBareDomain}) {
        QVERIFY2(sessionsSentTo(network, url).isEmpty(), qPrintable(url));
    }
}

void NetworkManagerTest::issuedSessionNeverReplacesTheUsers()
{
    NetworkManager network;
    network.setPoeSessionId("user-session");
    serverIssuesSession(network, kApi, "issued-by-api");
    serverIssuesSession(network, kForum, "issued-by-forum");

    QCOMPARE(sessionsSentTo(network, kStashIndex), QList<QByteArray>{"user-session"});
    QCOMPARE(sessionsSentTo(network, kForum), QList<QByteArray>{"user-session"});
}

void NetworkManagerTest::clearingRemovesOnlyTheUsersSession()
{
    NetworkManager network;
    serverIssuesSession(network, kApi, "issued-by-api");
    network.setPoeSessionId("user-session");
    network.clearPoeSessionId();

    QVERIFY(sessionsSentTo(network, kStashIndex).isEmpty());
    QVERIFY(sessionsSentTo(network, kForum).isEmpty());
    QCOMPARE(sessionsSentTo(network, kApi), QList<QByteArray>{"issued-by-api"});
}

// Cloudflare and the site set cookies of their own; those keep Qt's rules.
void NetworkManagerTest::otherCookiesKeepTheirUsualRules()
{
    NetworkManager network;
    QNetworkCookie other("__cf_bm", "edge");
    other.setDomain(".pathofexile.com");
    other.setPath("/");
    network.cookieJar()->setCookiesFromUrl({other}, QUrl(kForum));

    for (const QString &url : {kStashIndex, kApi, kCdn}) {
        const QList<QNetworkCookie> cookies = network.cookieJar()->cookiesForUrl(QUrl(url));
        QCOMPARE(cookies.size(), 1);
        QCOMPARE(cookies.front().name(), QByteArray("__cf_bm"));
    }
}

void NetworkManagerTest::apiRejectionNamesTheTokenSent_data()
{
    QTest::addColumn<QString>("url");
    QTest::addColumn<QString>("token");       // set before the request, or empty
    QTest::addColumn<QString>("token_after"); // set before the answer, or empty
    QTest::addColumn<int>("status");
    QTest::addColumn<QStringList>("reported");

    // clang-format off
    QTest::newRow("401 from the API") << kApi << "A" << "" << 401 << QStringList{"A"};
    QTest::newRow("401 for a token since replaced") << kApi << "A" << "B" << 401 << QStringList{"A"};
    QTest::newRow("200 from the API") << kApi << "A" << "" << 200 << QStringList{};
    QTest::newRow("403 from the API") << kApi << "A" << "" << 403 << QStringList{};
    QTest::newRow("401 from the API without a token") << kApi << "" << "" << 401 << QStringList{};
    QTest::newRow("401 from the league list") << kLeagues << "A" << "" << 401 << QStringList{};
    QTest::newRow("401 from the forum") << kForum << "A" << "" << 401 << QStringList{};
    // clang-format on
}

void NetworkManagerTest::apiRejectionNamesTheTokenSent()
{
    QFETCH(QString, url);
    QFETCH(QString, token);
    QFETCH(QString, token_after);
    QFETCH(int, status);
    QFETCH(QStringList, reported);

    FakeNetworkManager network;
    QStringList heard;
    connect(&network, &NetworkManager::bearerRejected, this, [&](const Credential &rejected) {
        heard << rejected.reveal();
    });
    network.setBearerToken(Credential(token));
    QScopedPointer<QNetworkReply> reply(network.get(QNetworkRequest(QUrl(url))));
    QCOMPARE(network.count(), 1);
    QCOMPARE(network.sent(0).request.hasRawHeader("Authorization"),
             !token.isEmpty() && (url == kApi));
    if (!token_after.isEmpty()) {
        network.setBearerToken(Credential(token_after));
    }
    network.sent(0).reply->finish({},
                                  status,
                                  (status == 200) ? QNetworkReply::NoError
                                                  : QNetworkReply::AuthenticationRequiredError);
    QCOMPARE(heard, reported);
}

ACQ_TEST_GUILESS_MAIN(NetworkManagerTest)

#include "tst_networkmanager.moc"
