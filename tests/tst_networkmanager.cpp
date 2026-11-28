// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include <QTest>

#include <QNetworkCookie>
#include <QNetworkCookieJar>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QScopedPointer>
#include <QUrl>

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

} // namespace

class NetworkManagerTest : public QObject
{
    Q_OBJECT

private slots:
    // #499 (F75): every request names the application the way GGG's
    // developer documentation asks, OAuth {clientId}/{version} (contact:
    // {contact}), with the client id the OAuth flow signs in with.
    void userAgentHasTheDocumentedForm();
    // #498 (F74): the POESESSID goes only to www.pathofexile.com, where the
    // forum and the legacy stash index read it, and not to the API, the
    // CDN or the bare domain.
    void sessionIdGoesOnlyToWww();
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

void NetworkManagerTest::sessionIdGoesOnlyToWww()
{
    RequestingNetworkManager network;
    network.setPoeSessionId("session-secret");
    const auto sent = [&network](const char *url) {
        return network.cookieJar()->cookiesForUrl(QUrl(url));
    };

    for (const char *url : {"https://www.pathofexile.com/character-window/get-stash-items",
                            "https://www.pathofexile.com/forum/edit-thread/1"}) {
        const QList<QNetworkCookie> cookies = sent(url);
        QCOMPARE(cookies.size(), 1);
        QCOMPARE(cookies.front().name(), QByteArray("POESESSID"));
        QCOMPARE(cookies.front().value(), QByteArray("session-secret"));
    }
    for (const char *url : {"https://api.pathofexile.com/stash/Standard",
                            "http://webcdn.pathofexile.com/image.png",
                            "https://pathofexile.com/"}) {
        QVERIFY2(sent(url).isEmpty(), url);
    }

    network.clearPoeSessionId();
    QVERIFY(sent("https://www.pathofexile.com/forum/edit-thread/1").isEmpty());
}

ACQ_TEST_GUILESS_MAIN(NetworkManagerTest)

#include "tst_networkmanager.moc"
