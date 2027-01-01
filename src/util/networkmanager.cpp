// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2024 Tom Holz

#include "util/networkmanager.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QNetworkReply>

#include "ratelimit/ratelimit.h"
#include "ratelimit/ratelimitpolicy.h"
#include "util/poecookiejar.h"
#include "util/spdlog_qt.h" // IWYU pragma: keep
#include "version_defines.h"

// The form GGG's developer documentation asks of API clients (F75, #499):
// OAuth {clientId}/{version} (contact: {contact}).
static const QByteArray USER_AGENT = QByteArray("OAuth ") + POE_OAUTH_CLIENT_ID
                                     + "/" APP_VERSION_STRING " (contact: " APP_PUBLISHER_EMAIL ")";

constexpr const char *POE_API_HOST = "api.pathofexile.com";
// The public league list. It refuses the login's token, which lacks its scope,
// and answers without one (N56, N60).
constexpr const char *POE_LEAGUE_LIST_PATH = "/leagues";

// The OAuth token endpoint (TOKEN_URL in oauthmanager.cpp), whose replies
// are watched here for their rate limit.
constexpr const char *POE_WWW_HOST = "www.pathofexile.com";
constexpr const char *POE_OAUTH_TOKEN_PATH = "/oauth/token";

// The public attributes as of Qt 6.11, which are described at
// https://doc.qt.io/qt-6/qnetworkrequest.html#Attribute-enum
//
// clang-format off
constexpr std::array<std::pair<QNetworkRequest::Attribute, const char *>, 28> KNOWN_ATTRIBUTES{{
    {QNetworkRequest::HttpStatusCodeAttribute, "HttpStatusCodeAttribute"},
    {QNetworkRequest::HttpReasonPhraseAttribute, "HttpReasonPhraseAttribute"},
    {QNetworkRequest::RedirectionTargetAttribute, "RedirectionTargetAttribute"},
    {QNetworkRequest::ConnectionEncryptedAttribute, "ConnectionEncryptedAttribute"},
    {QNetworkRequest::CacheLoadControlAttribute, "CacheLoadControlAttribute"},
    {QNetworkRequest::CacheSaveControlAttribute, "CacheSaveControlAttribute"},
    {QNetworkRequest::SourceIsFromCacheAttribute, "SourceIsFromCacheAttribute"},
    {QNetworkRequest::DoNotBufferUploadDataAttribute, "DoNotBufferUploadDataAttribute"},
    {QNetworkRequest::HttpPipeliningAllowedAttribute, "HttpPipeliningAllowedAttribute"},
    {QNetworkRequest::HttpPipeliningWasUsedAttribute, "HttpPipeliningWasUsedAttribute"},
    {QNetworkRequest::CustomVerbAttribute, "CustomVerbAttribute"},
    {QNetworkRequest::CookieLoadControlAttribute, "CookieLoadControlAttribute"},
    {QNetworkRequest::CookieSaveControlAttribute, "CookieSaveControlAttribute"},
    {QNetworkRequest::AuthenticationReuseAttribute, "AuthenticationReuseAttribute"},
    {QNetworkRequest::BackgroundRequestAttribute, "BackgroundRequestAttribute"},
    {QNetworkRequest::Http2AllowedAttribute, "Http2AllowedAttribute"},
    {QNetworkRequest::Http2WasUsedAttribute, "Http2WasUsedAttribute"},
    {QNetworkRequest::EmitAllUploadProgressSignalsAttribute, "EmitAllUploadProgressSignalsAttribute"},
    {QNetworkRequest::OriginalContentLengthAttribute, "OriginalContentLengthAttribute"},
    {QNetworkRequest::RedirectPolicyAttribute, "RedirectPolicyAttribute"},
    {QNetworkRequest::Http2DirectAttribute, "Http2DirectAttribute"},
    {QNetworkRequest::AutoDeleteReplyOnFinishAttribute, "AutoDeleteReplyOnFinishAttribute"},
    {QNetworkRequest::ConnectionCacheExpiryTimeoutSecondsAttribute, "ConnectionCacheExpiryTimeoutSecondsAttribute"},
    {QNetworkRequest::Http2CleartextAllowedAttribute, "Http2CleartextAllowedAttribute"},
    {QNetworkRequest::UseCredentialsAttribute, "UseCredentialsAttribute"},
    {QNetworkRequest::FullLocalServerNameAttribute, "FullLocalServerNameAttribute"},
    {QNetworkRequest::User, "User"},
    // Custom user attributes can be in this range.
    {QNetworkRequest::UserMax, "UserMax"}
}};
// clang-format on

NetworkManager::NetworkManager(QObject *parent)
    : QNetworkAccessManager(parent)
    , m_cookie_jar(new PoeCookieJar(this))
{
    // Takes ownership; m_cookie_jar is the same object, kept typed.
    setCookieJar(m_cookie_jar);
    // Qt's standard timeout, for a request that sets none of its own. Qt adds
    // it as it sends, so the rate limiter still refuses a request that
    // reaches it without one (F60).
    setTransferTimeout();
}

void NetworkManager::removeLegacyDiskCache(const QDir &dataDir)
{
    const QString path = dataDir.filePath("network_cache");
    const QFileInfo info(path);
    if (info.isSymbolicLink() || info.isJunction()) {
        // Never follow a link: removing its contents would delete whatever it
        // points at. Remove the link itself, which leaves the target alone.
        spdlog::info("NetworkManager: removing the link {}", path);
        if (!QFile::remove(path) && !QDir().rmdir(path)) {
            spdlog::warn("NetworkManager: could not remove the link {}", path);
        }
        return;
    }
    QDir cache_dir(path);
    if (cache_dir.exists()) {
        spdlog::info("NetworkManager: removing the old HTTP disk cache: {}", cache_dir.path());
        if (!cache_dir.removeRecursively()) {
            spdlog::warn("NetworkManager: could not remove all of {}", cache_dir.path());
        }
    }
}

void NetworkManager::clearPoeSessionId()
{
    spdlog::debug("NetworkManager: clearing POESESSID");
    m_cookie_jar->setUserSession({});
}

void NetworkManager::setPoeSessionId(const QString &poesessid)
{
    QString masked = poesessid;
    masked.fill('*');
    spdlog::debug("NetworkManager: setting POESESSID: {} (masked for security)", masked);

    m_cookie_jar->setUserSession(poesessid.toUtf8());
}

void NetworkManager::setBearerToken(const Credential &token)
{
    m_bearerToken = token;
}

QNetworkReply *NetworkManager::createRequest(QNetworkAccessManager::Operation op,
                                             const QNetworkRequest &originalRequest,
                                             QIODevice *outgoingData)
{
    // Always set the user agent.
    QNetworkRequest request(originalRequest);
    request.setRawHeader("User-Agent", USER_AGENT);

    const auto host = request.url().host();

    // Add a bearer token for api calls, except to the league list, which
    // refuses it (#737). Without one, a call that needs it fails with a 401
    // that its caller reports.
    const bool takes_token = (host == POE_API_HOST)
                             && (request.url().path() != POE_LEAGUE_LIST_PATH);
    const Credential bearer = takes_token ? m_bearerToken : Credential();
    if (!bearer.isEmpty()) {
        QString masked = bearer.reveal();
        masked.fill('*');
        spdlog::trace("NetworkManager: setting bearer token: {} (masked for security)", masked);
        request.setRawHeader("Authorization", "Bearer " + bearer.reveal().toUtf8());
    }

    spdlog::trace("Network: requesting {}", request.url().toDisplayString());

    QNetworkReply *reply = send(op, request, outgoingData);

    // A 401 for the token sent is the login's business, whoever sent the
    // request (#500).
    if (!bearer.isEmpty()) {
        connect(reply, &QNetworkReply::finished, this, [this, reply, bearer]() {
            if (RateLimit::parseStatus(reply) == 401) {
                emit bearerRejected(bearer);
            }
        });
    }

    // Watch token-endpoint replies for rate-limit trouble (N33).
    if ((host == POE_WWW_HOST) && (request.url().path() == POE_OAUTH_TOKEN_PATH)) {
        connect(reply, &QNetworkReply::finished, reply, [reply]() {
            logOAuthTokenRateLimits(reply);
        });
    }
    return reply;
}

QNetworkReply *NetworkManager::send(QNetworkAccessManager::Operation op,
                                    const QNetworkRequest &request,
                                    QIODevice *outgoingData)
{
    return QNetworkAccessManager::createRequest(op, request, outgoingData);
}

void NetworkManager::logOAuthTokenRateLimits(QNetworkReply *reply)
{
    const int status = RateLimit::parseStatus(reply);
    if (status == 429) {
        const auto retry_after = RateLimit::parseRetryAfter(reply);
        const QString wait = retry_after ? QString("%1s").arg(*retry_after)
                                         : QString("absent or invalid");
        spdlog::error("OAuth token endpoint returned 429 (policy '{}'): Retry-After {}",
                      RateLimit::parseRateLimitPolicy(reply),
                      wait);
        return;
    }
    const auto policy = RateLimitPolicy::parse(reply);
    if (!policy) {
        // No usable rate-limit headers — e.g. a Cloudflare-mitigated reply
        // (N28) or a non-HTTP transport failure.
        spdlog::debug("OAuth token endpoint reply (HTTP status {}) had no parseable rate-limit "
                      "policy: {}",
                      status,
                      policy.error());
        return;
    }
    if (policy->status() >= RateLimit::Status::BORDERLINE) {
        spdlog::warn("OAuth token endpoint rate limit '{}' is {}:\n{}",
                     policy->name(),
                     policy->status(),
                     policy->getPolicyReport());
    }
}

void NetworkManager::logRequest(const QNetworkRequest &request)
{
    auto attributes = [=](QNetworkRequest::Attribute code) { return request.attribute(code); };
    spdlog::debug("Network: request url = {}", request.url().toDisplayString());
    logHeaders("request", request.headers());
    logAttributes("request", attributes);
}

void NetworkManager::logReply(const QNetworkReply *reply)
{
    auto attributes = [=](QNetworkRequest::Attribute code) { return reply->attribute(code); };
    logHeaders("reply", reply->headers());
    logAttributes("reply", attributes);
}

void NetworkManager::logAttributes(const QString &name, AttributeGetter getAttribute)
{
    QStringList lines;
    for (const auto &[code, attribute] : KNOWN_ATTRIBUTES) {
        const QVariant value = getAttribute(code);
        if (value.isValid()) {
            lines.append(QString("%1 attribute %2 = %3").arg(name, attribute, value.toString()));
        }
    }
    if (lines.isEmpty()) {
        spdlog::debug("Network: {} has 0 attributes.", name);
    } else {
        spdlog::debug("Network: {} has {} attributes:\n{}", name, lines.size(), lines.join("\n"));
    }
}

namespace {

    // "name=value" with the value masked. The name stays, so the log still
    // says which cookie was there.
    QString maskCookiePair(const QString &pair)
    {
        const qsizetype equals = pair.indexOf('=');
        if (equals < 0) {
            return pair;
        }
        return pair.left(equals + 1) + "***";
    }

    // A Cookie header: "a=1; b=2" becomes "a=***; b=***".
    QString maskCookieHeader(const QString &value)
    {
        QStringList pairs = value.split(';');
        for (QString &pair : pairs) {
            pair = maskCookiePair(pair);
        }
        return pairs.join(';');
    }

    // A Set-Cookie header, one cookie per line (Qt joins several with a
    // newline): the first pair is the cookie, the rest are its attributes.
    QString maskSetCookieHeader(const QString &value)
    {
        QStringList lines = value.split('\n');
        for (QString &line : lines) {
            const qsizetype semicolon = line.indexOf(';');
            line = (semicolon < 0) ? maskCookiePair(line)
                                   : maskCookiePair(line.left(semicolon)) + line.mid(semicolon);
        }
        return lines.join('\n');
    }

} // namespace

void NetworkManager::logHeaders(const QString &name, const QHttpHeaders &headers)
{
    QStringList lines;
    const auto headerPairs = headers.toListOfPairs();
    for (const auto &[header, value] : headerPairs) {
        const bool is_authorization = (0 == header.compare("Authorization", Qt::CaseInsensitive));
        QString v = value;
        if (is_authorization) {
            // Mask the OAuth bearer token so it's not written to the log.
            v.fill('*');
            v += " (masked for security)";
        } else if (0 == header.compare("Cookie", Qt::CaseInsensitive)) {
            // A cookie is a credential: the POESESSID logs into the website
            // (#513).
            v = maskCookieHeader(v) + " (masked for security)";
        } else if (0 == header.compare("Set-Cookie", Qt::CaseInsensitive)) {
            v = maskSetCookieHeader(v) + " (masked for security)";
        }
        lines.append(QString("%1 %2 = '%3'").arg(name, header, v));
    }
    if (lines.isEmpty()) {
        spdlog::debug("Network: {} has 0 headers.", name);
    } else {
        spdlog::debug("Network: {} has {} headers:\n{}", name, lines.size(), lines.join("\n"));
    }
}
