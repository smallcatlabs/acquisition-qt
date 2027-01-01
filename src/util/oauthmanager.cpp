// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2023 Tom Holz

#include "util/oauthmanager.h"

#include <QCryptographicHash>
#include <QDesktopServices>
#include <QHostAddress>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkRequest>
#include <QOAuthHttpServerReplyHandler>
#include <QRandomGenerator>
#include <QUrlQuery>

#include <algorithm>
#include <array>
#include <chrono>
#include <initializer_list>
#include <type_traits>
#include <utility>

#include "datastore/globalstore.h"
#include "ratelimit/ratelimit.h"
#include "replytimeout.h"
#include "util/json_glaze.h"
#include "util/networkmanager.h"
#include "util/spdlog_qt.h" // IWYU pragma: keep

// The state machine. Each region changes only through enter().
//
// Login, what the session uses (#500). Each state is one of LoginState,
// which the rest of the application reads: only Active lets requests go out
// by themselves.
//   NoLogin --a stored token at start--> Renewing
//   Active --the refresh timer, or a 401 for its token--> Renewing
//   Retrying --the refresh timer--> Renewing
//   Renewing --granted--> Active
//   Renewing --refused (a 4xx naming an error)--> Ended, the token removed
//   Renewing --anything else (classify)--> Retrying, after a backoff
//   any --a code exchange granted--> Active (a refresh on its way is dropped)
// Nothing else moves the login: a timer or a 401 in another state, or a 401
// for a token no longer held, changes nothing.
//
// Browser, the login in the browser:
//   any --initLogin--> Waiting, with a new state and verifier
//   Waiting --redirect with its state and a code--> Exchanging
//   Waiting --redirect with another state, an error or no code--> NoBrowser, loginFailed
//   Exchanging --granted--> NoBrowser, and the login is Active
//   Exchanging --failed--> NoBrowser, loginFailed
//   any --endLogin--> NoBrowser
//
// An answer of the token endpoint is taken only when it is the reply the
// current state waits for. One that is not, the reply of a state left since,
// is dropped where it arrives (receiveAnswer).

namespace {

    using namespace std::chrono_literals;

    constexpr const char *AUTHORIZATION_URL = "https://www.pathofexile.com/oauth/authorize";
    constexpr const char *TOKEN_URL = "https://www.pathofexile.com/oauth/token";
    constexpr const char *CLIENT_ID = POE_OAUTH_CLIENT_ID;
    constexpr std::array SCOPE = {"account:leagues", "account:stashes", "account:characters"};

    // Acquisition as currently approved uses a plain HTTP callback.
    // This should be changed to HTTPS or a private URI scheme at some point.
    constexpr const char *CALLBACK_HOST = "127.0.0.1";
    constexpr const char *CALLBACK_PATH = "/auth/path-of-exile";

    // How long before the access token expires it is refreshed, and how soon
    // a refresh that got no answer is tried again: doubling from the first
    // delay up to the last, then at the last, expired or not. The token
    // endpoint's limit is 60 requests in 30 seconds per IP (N33,
    // `60:30:30`), so these delays stay well inside it.
    constexpr std::chrono::seconds REFRESH_LEAD_TIME = 300s;
    constexpr std::chrono::seconds RETRY_FIRST = 30s;
    constexpr std::chrono::seconds RETRY_CAP = 120s;

    // How much of a reply is read.
    constexpr qint64 BODY_LIMIT = 64 * 1024;

    // 32 bytes from the system's generator, base64url: a state, or a PKCE
    // verifier (43 characters, RFC 7636, 4.1).
    QString randomString()
    {
        std::array<quint32, 8> words;
        QRandomGenerator::system()->fillRange(words.data(), qsizetype(words.size()));
        const QByteArray bytes(reinterpret_cast<const char *>(words.data()), sizeof(words));
        return QString::fromLatin1(
            bytes.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
    }

    // The S256 code challenge of a PKCE verifier (RFC 7636, 4.2).
    QString challengeOf(const QString &verifier)
    {
        return QString::fromLatin1(
            QCryptographicHash::hash(verifier.toLatin1(), QCryptographicHash::Sha256)
                .toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
    }

    // An application/x-www-form-urlencoded body. Every value is percent
    // encoded, '+' included, which a form decoder would read as a space.
    QByteArray form(std::initializer_list<std::pair<const char *, QString>> fields)
    {
        QByteArray body;
        for (const auto &[name, value] : fields) {
            if (!body.isEmpty()) {
                body += '&';
            }
            body += name;
            body += '=';
            body += QUrl::toPercentEncoding(value);
        }
        return body;
    }

    // The line for the user when the server answered a login with an error.
    QString serverErrorReason(const QString &error, const QString &description)
    {
        return description.isEmpty()
                   ? QString("Authentication failed: %1").arg(error)
                   : QString("Authentication failed: %1 (%2)").arg(error, description);
    }

    // The request a state waits for an answer to, if any.
    template<class Variant>
    QNetworkReply *awaited(const Variant &state)
    {
        return std::visit(
            [](const auto &s) -> QNetworkReply * {
                if constexpr (requires { s.refresh; }) {
                    return s.refresh;
                } else if constexpr (requires { s.exchange; }) {
                    return s.exchange;
                } else {
                    return nullptr;
                }
            },
            state);
    }

    // Drops a request nothing waits for any more. Its answer, if it still
    // comes, finds no state waiting for it.
    void abandon(QNetworkReply *before, QNetworkReply *after, const char *what)
    {
        if (before && (before != after) && before->isRunning()) {
            spdlog::info("OAuth: abandoning the {} nothing waits for any more", what);
            before->abort();
        }
    }

} // namespace

OAuthManager::OAuthManager(NetworkManager &network_manager,
                           GlobalStore &global_store,
                           QObject *parent)
    : QObject(parent)
    , m_network_manager(network_manager)
    , m_global_store(global_store)
{
    // Qt's handler listens for the redirect, answers the browser with a page
    // and reports the redirect's query; the token requests are not its
    // business here. It listens as it is built, and is closed until a
    // browser login waits.
    m_listener = new QOAuthHttpServerReplyHandler(QHostAddress::LocalHost, 0, this);
    m_listener->close();
    m_listener->setCallbackHost(CALLBACK_HOST);
    m_listener->setCallbackPath(CALLBACK_PATH);
    // The handler answers every redirect it takes with this page, before
    // the redirect is judged, so it must hold whatever the outcome (#409):
    // the login window says whether the login succeeded.
    m_listener->setCallbackText("You can close this page and return to Acquisition.");
    connect(m_listener,
            &QAbstractOAuthReplyHandler::callbackReceived,
            this,
            &OAuthManager::receiveRedirect);

    m_refresh_timer.setSingleShot(true);
    connect(&m_refresh_timer, &QTimer::timeout, this, &OAuthManager::refreshNow);
    connect(&m_network_manager,
            &NetworkManager::bearerRejected,
            this,
            &OAuthManager::bearerRejected);

    // A stored login is refreshed at once: whether its access token still
    // works is not known, and only a refresh says whether the login does.
    const QString stored = m_global_store.token();
    if (!stored.isEmpty()) {
        renew(OAuthToken::fromJson(stored), 0);
    }
}

OAuthManager::LoginState OAuthManager::state() const
{
    static_assert(
        std::is_same_v<std::variant_alternative_t<size_t(LoginState::None), Login>, NoLogin>);
    static_assert(
        std::is_same_v<std::variant_alternative_t<size_t(LoginState::Renewing), Login>, Renewing>);
    static_assert(
        std::is_same_v<std::variant_alternative_t<size_t(LoginState::Retrying), Login>, Retrying>);
    static_assert(
        std::is_same_v<std::variant_alternative_t<size_t(LoginState::Active), Login>, Active>);
    static_assert(
        std::is_same_v<std::variant_alternative_t<size_t(LoginState::Ended), Login>, Ended>);
    return LoginState(m_login.index());
}

QString OAuthManager::account() const
{
    // The states that hold a login are the ones that hold its token.
    return std::visit(
        [](const auto &login) -> QString {
            if constexpr (requires { login.token; }) {
                return login.token.username;
            } else {
                return {};
            }
        },
        m_login);
}

void OAuthManager::enter(Login next)
{
    const LoginState was = state();
    QNetworkReply *before = awaited(m_login);
    m_login = std::move(next);
    abandon(before, awaited(m_login), "refresh");
    if (state() != was) {
        emit stateChanged(state());
    }
}

void OAuthManager::enter(Browser next)
{
    QNetworkReply *before = awaited(m_browser);
    m_browser = std::move(next);
    abandon(before, awaited(m_browser), "code exchange");
    if (std::holds_alternative<NoBrowser>(m_browser)) {
        m_listener->close();
    }
}

bool OAuthManager::initLogin()
{
    // Every login binds its own listener on IPv4 loopback (#316): the
    // redirect goes to CALLBACK_HOST, so a listener anywhere else could
    // never receive it.
    enter(NoBrowser{});
    if (!m_listener->listen(QHostAddress::LocalHost)) {
        spdlog::error("OAuth: cannot listen for the login callback on {}: not starting the login",
                      CALLBACK_HOST);
        return false;
    }
    Waiting attempt{.state = randomString(),
                    .verifier = randomString(),
                    .redirect_uri = m_listener->callback()};

    QStringList scope;
    for (const char *token : SCOPE) {
        scope << token;
    }
    QUrlQuery query;
    query.addQueryItem("response_type", "code");
    query.addQueryItem("client_id", CLIENT_ID);
    query.addQueryItem("redirect_uri", attempt.redirect_uri);
    query.addQueryItem("scope", scope.join(' '));
    query.addQueryItem("state", attempt.state);
    query.addQueryItem("code_challenge", challengeOf(attempt.verifier));
    query.addQueryItem("code_challenge_method", "S256");
    QUrl url(AUTHORIZATION_URL);
    url.setQuery(query);

    enter(std::move(attempt));
    spdlog::info("OAuth: starting authentication.");
    QDesktopServices::openUrl(url);
    return true;
}

void OAuthManager::endLogin()
{
    enter(NoBrowser{});
}

void OAuthManager::receiveRedirect(const QVariantMap &raw)
{
    // Qt's handler leaves some escapes in the values (%2B, %2F, %25) and a
    // '+' for a space. Each value is decoded here, once, as the form encoding
    // of a query (RFC 6749, 4.1.2) says.
    QVariantMap query;
    for (auto it = raw.cbegin(); it != raw.cend(); ++it) {
        query[it.key()] = QUrl::fromPercentEncoding(
            it.value().toString().replace('+', ' ').toUtf8());
    }
    const auto *waiting = std::get_if<Waiting>(&m_browser);
    if (!waiting) {
        // A redirect sent again while its code is exchanged (a reload of the
        // page), or one that reached a listener closing.
        spdlog::info("OAuth: ignoring a redirect no browser login waits for");
        return;
    }
    // A redirect with another state is anybody's: its error, if it has one,
    // is not shown.
    if (query.value("state").toString() != waiting->state) {
        spdlog::error("OAuth: the redirect does not carry this login's state");
        failLogin("Authentication failed: the reply from the browser did not match this login "
                  "attempt.");
        return;
    }
    const QString error = query.value("error").toString();
    if (!error.isEmpty()) {
        spdlog::error("OAuth: the redirect brought an error: {}", error);
        failLogin(serverErrorReason(error, query.value("error_description").toString()));
        return;
    }
    const QString code = query.value("code").toString();
    if (code.isEmpty()) {
        spdlog::error("OAuth: the redirect brought no code");
        failLogin("Authentication failed: no token was received from Path of Exile.");
        return;
    }
    spdlog::info("OAuth: exchanging the code");
    enter(Exchanging{post(form({{"grant_type", "authorization_code"},
                                {"code", code},
                                {"redirect_uri", waiting->redirect_uri},
                                {"client_id", CLIENT_ID},
                                {"code_verifier", waiting->verifier}}))});
}

void OAuthManager::refreshNow()
{
    if (const auto *active = std::get_if<Active>(&m_login)) {
        renew(active->token, 0);
    } else if (const auto *retrying = std::get_if<Retrying>(&m_login)) {
        renew(retrying->token, retrying->failures);
    }
}

void OAuthManager::renew(const OAuthToken &token, int failures)
{
    spdlog::info("OAuth: refreshing token for '{}'", token.username);
    m_refresh_timer.stop();
    QNetworkReply *refresh = post(form({{"grant_type", "refresh_token"},
                                        {"refresh_token", token.refresh_token.reveal()},
                                        {"client_id", CLIENT_ID}}));
    enter(Renewing{token, refresh, failures});
}

void OAuthManager::bearerRejected(const Credential &access_token)
{
    // A request sent with an earlier token, answered after this one was
    // taken, says nothing about this one.
    const auto *active = std::get_if<Active>(&m_login);
    if (!active || (active->token.access_token != access_token)) {
        return;
    }
    // Expired early, revoked, or outlived by a computer that slept through
    // the refresh timer: a refresh says which.
    spdlog::warn("OAuth: the API rejected the access token held: refreshing it");
    refreshNow();
}

QNetworkReply *OAuthManager::post(const QByteArray &body)
{
    QNetworkRequest request{QUrl{TOKEN_URL}};
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/x-www-form-urlencoded");
    request.setTransferTimeout(kOAuthTokenTimeout);
    QNetworkReply *reply = m_network_manager.post(request, body);
    connect(reply, &QNetworkReply::finished, this, [this, reply] { receiveAnswer(reply); });
    return reply;
}

void OAuthManager::receiveAnswer(QNetworkReply *reply)
{
    reply->deleteLater();
    if ((reply != awaited(m_browser)) && (reply != awaited(m_login))) {
        // Abandoned: the attempt or the login it was sent for has ended.
        spdlog::info("OAuth: ignoring an answer of the token endpoint nothing waits for");
        return;
    }
    // A reply Qt abandoned (a timeout, a lost connection) is closed, and has
    // no body to read.
    const QJsonObject body = reply->isOpen()
                                 ? QJsonDocument::fromJson(reply->read(BODY_LIMIT)).object()
                                 : QJsonObject();
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const Answer answer{
        .verdict = classify(status, body, RateLimit::parseRetryAfter(reply)),
        .fields = body.toVariantMap(),
        .error = body.value("error").toString(),
        .description = body.value("error_description").toString(),
        .http_status = status,
        .network_error = reply->error(),
    };
    if (reply == awaited(m_browser)) {
        exchangeAnswered(answer);
    } else {
        refreshAnswered(answer);
    }
}

OAuthManager::Verdict OAuthManager::classify(int http_status,
                                             const QJsonObject &body,
                                             std::optional<int> retry_after)
{
    if ((http_status / 100 == 2) && !body.value("access_token").toString().isEmpty()) {
        return {Verdict::Granted};
    }
    // Only a client error that names one refuses the grant (RFC 6749, 5.2).
    // A server error, a 429, no answer at all, or a body of another shape (a
    // CDN's page) passes, and is worth trying again.
    if ((http_status / 100 == 4) && (http_status != 429)
        && !body.value("error").toString().isEmpty()) {
        return {Verdict::Refused};
    }
    return {Verdict::Transient, std::chrono::seconds(retry_after.value_or(0))};
}

void OAuthManager::exchangeAnswered(const Answer &answer)
{
    if (answer.verdict.kind != Verdict::Granted) {
        spdlog::error("OAuth: the code exchange failed (HTTP {}, network error {}): {}",
                      answer.http_status,
                      static_cast<int>(answer.network_error),
                      answer.error);
        failLogin(answer.error.isEmpty()
                      ? "Authentication failed: no token was received from Path of Exile."
                      : serverErrorReason(answer.error, answer.description));
        return;
    }
    enter(NoBrowser{});
    hold(OAuthToken::fromTokens(answer.fields));
}

void OAuthManager::refreshAnswered(const Answer &answer)
{
    // Only Renewing waits for a refresh. The token is copied: entering the
    // next state replaces the one it is read from.
    const Renewing renewing = std::get<Renewing>(m_login);
    switch (answer.verdict.kind) {
    case Verdict::Granted: {
        OAuthToken token = OAuthToken::fromTokens(answer.fields);
        // An answer without a refresh token leaves the one sent valid
        // (RFC 6749, 6).
        if (token.refresh_token.isEmpty()) {
            token.refresh_token = renewing.token.refresh_token;
        }
        hold(token);
        return;
    }
    case Verdict::Refused:
        // One refusal is final (N46): trying again would be refused again,
        // and refreshing it at the next start would spend a request. The
        // access token, while it lasts, still serves the requests the user
        // asks for.
        spdlog::error("OAuth: the server refused the login (HTTP {}): {}: removing it",
                      answer.http_status,
                      answer.error);
        m_global_store.setToken("");
        enter(Ended{});
        return;
    case Verdict::Transient: {
        // No answer, a server error, a 429, or a body of another shape: the
        // network, the server, or a computer that has just woken. Tried
        // again soon, and no sooner than the answer's Retry-After.
        spdlog::error("OAuth: the refresh failed (HTTP {}, network error {}): {}",
                      answer.http_status,
                      static_cast<int>(answer.network_error),
                      answer.error);
        const int failures = renewing.failures + 1;
        m_refresh_timer.start(
            std::max(answer.verdict.retry_after,
                     std::min(RETRY_FIRST * (1 << std::min(failures - 1, 8)), RETRY_CAP)));
        enter(Retrying{renewing.token, failures});
        return;
    }
    }
}

void OAuthManager::failLogin(const QString &reason)
{
    enter(NoBrowser{});
    emit loginFailed(reason);
}

void OAuthManager::hold(const OAuthToken &token)
{
    spdlog::info("OAuth: tokens received for {}", token.username);

    std::string serialized;
    if (const auto ec = glz::write_json(token, serialized)) {
        // The buffer holds the token, so log the error without it (F73).
        // OAuthToken contains only glaze-supported scalar fields, so this
        // defensive branch has no constructible runtime failure for a unit
        // test; keep its logging context-free by inspection.
        const std::string msg = glz::format_error(ec);
        spdlog::error("OAuthManager: error serializing received token: {}", msg);
    } else {
        m_global_store.setToken(QString::fromStdString(serialized));
    }
    m_network_manager.setBearerToken(token.access_token);

    // A reply without a scope grants the scope requested (RFC 6749, 5.1).
    const QStringList granted = token.scope.split(' ', Qt::SkipEmptyParts);
    QStringList missing;
    for (const char *scope : SCOPE) {
        if (!granted.isEmpty() && !granted.contains(QLatin1StringView(scope))) {
            missing << scope;
        }
    }
    if (!missing.isEmpty()) {
        spdlog::error("OAuth: was not granted these requested scopes: {}", missing.join(", "));
    }

    // Refreshed the lead time before it expires, or at half its life when
    // that is later: a token that lives no longer than the lead time would
    // otherwise be refreshed at once, again and again.
    const std::chrono::milliseconds lifetime = std::chrono::seconds(token.expires_in);
    if (lifetime > 0s) {
        m_refresh_timer.start(std::max(lifetime - REFRESH_LEAD_TIME, lifetime / 2));
    } else {
        m_refresh_timer.stop();
    }
    spdlog::info("OAuth: access was granted.");
    // The token is in force before anybody hears of it.
    enter(Active{token});
    emit grantAccess(token);
}
