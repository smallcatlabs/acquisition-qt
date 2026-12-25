// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2024 Tom Holz

#pragma once

#include <QNetworkAccessManager>
#include <QObject>

#include "util/credential.h"

class PoeCookieJar;
class QDir;

// The client id Path of Exile registered this application under. The OAuth
// flow signs in with it, and every request's User-Agent names it (F75).
inline constexpr char POE_OAUTH_CLIENT_ID[] = "acquisition";

class NetworkManager : public QNetworkAccessManager
{
    Q_OBJECT

public:
    explicit NetworkManager(QObject *parent = nullptr);

    void clearPoeSessionId();
    void setPoeSessionId(const QString &poesessid);
    void setBearerToken(const Credential &token);

    // Removes the HTTP disk cache that earlier versions kept in
    // <data dir>/network_cache. Idempotent.
    static void removeLegacyDiskCache(const QDir &dataDir);

    static void logRequest(const QNetworkRequest &request);
    static void logReply(const QNetworkReply *reply);

    // Observation-only rate-limit logging for the OAuth token endpoint
    // (ground truth N33): the endpoint carries its own IP-scoped policy but
    // stays outside the rate-limiter hub (network-redesign D5 scope
    // rationale). Public and static so tests can drive it with a fake reply.
    static void logOAuthTokenRateLimits(QNetworkReply *reply);

signals:
    // The API answered 401 to a request that carried this access token
    // (#500). The token is the one the request was sent with, which need
    // not be the one set now.
    void bearerRejected(const Credential &access_token);

protected:
    // Adds what every request carries (the User-Agent, the bearer token for
    // the API but not its league list), sends it with send(), and watches the reply.
    QNetworkReply *createRequest(QNetworkAccessManager::Operation op,
                                 const QNetworkRequest &originalRequest,
                                 QIODevice *outgoingData = nullptr) override;
    // Sends a request createRequest has completed: through Qt, or, in a
    // test, to whatever answers in its place.
    virtual QNetworkReply *send(QNetworkAccessManager::Operation op,
                                const QNetworkRequest &request,
                                QIODevice *outgoingData);

private:
    Credential m_bearerToken;
    // Owned by the manager (setCookieJar); the user's POESESSID and the
    // server's anonymous session live here (#498).
    PoeCookieJar *m_cookie_jar;

    using AttributeGetter = std::function<QVariant(QNetworkRequest::Attribute)>;

    static void logAttributes(const QString &name, AttributeGetter attrs);
    static void logHeaders(const QString &name, const QHttpHeaders &headers);
};
