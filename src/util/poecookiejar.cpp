// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "util/poecookiejar.h"

#include <QDateTime>
#include <QNetworkCookie>
#include <QUrl>

#include "util/spdlog_qt.h" // IWYU pragma: keep

namespace {

    constexpr const char *SESSION_COOKIE = "POESESSID";
    constexpr const char *WEBSITE_HOST = "www.pathofexile.com";
    constexpr const char *API_HOST = "api.pathofexile.com";
    // The OAuth token endpoint is on the website's host but reads no login.
    constexpr const char *TOKEN_PATH = "/oauth/token";

    enum class SessionFor { User, Issued, None };

    SessionFor sessionFor(const QUrl &url)
    {
        const QString host = url.host();
        if (host == WEBSITE_HOST) {
            return (url.path() == TOKEN_PATH) ? SessionFor::Issued : SessionFor::User;
        }
        if (host == API_HOST) {
            return SessionFor::Issued;
        }
        return SessionFor::None;
    }

    QNetworkCookie sessionCookie(const QByteArray &value, const QUrl &url)
    {
        QNetworkCookie cookie(SESSION_COOKIE, value);
        cookie.setDomain(url.host());
        cookie.setPath("/");
        return cookie;
    }

} // namespace

void PoeCookieJar::setUserSession(const QByteArray &value)
{
    m_user_session = value;
}

QList<QNetworkCookie> PoeCookieJar::cookiesForUrl(const QUrl &url) const
{
    // No POESESSID is ever stored in the base jar.
    QList<QNetworkCookie> cookies = QNetworkCookieJar::cookiesForUrl(url);
    switch (sessionFor(url)) {
    case SessionFor::User:
        if (!m_user_session.isEmpty()) {
            cookies.prepend(sessionCookie(m_user_session, url));
        }
        break;
    case SessionFor::Issued:
        if (!m_issued_session.isEmpty()) {
            cookies.prepend(sessionCookie(m_issued_session, url));
        }
        break;
    case SessionFor::None:
        break;
    }
    return cookies;
}

bool PoeCookieJar::setCookiesFromUrl(const QList<QNetworkCookie> &cookies, const QUrl &url)
{
    QList<QNetworkCookie> others;
    bool changed = false;
    for (const QNetworkCookie &cookie : cookies) {
        if (cookie.name() != SESSION_COOKIE) {
            others.append(cookie);
            continue;
        }
        // A session the server set is never the user's: it is kept for the
        // API and the token endpoint, whichever reply it came with.
        const bool expired = !cookie.isSessionCookie()
                             && (cookie.expirationDate() <= QDateTime::currentDateTimeUtc());
        const QByteArray value = expired ? QByteArray() : cookie.value();
        if (value != m_issued_session) {
            spdlog::debug("PoeCookieJar: {} sent {} session",
                          url.host(),
                          value.isEmpty() ? "the end of its" : "a new");
            m_issued_session = value;
            changed = true;
        }
    }
    if (!others.isEmpty()) {
        changed = QNetworkCookieJar::setCookiesFromUrl(others, url) || changed;
    }
    return changed;
}
