// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QByteArray>
#include <QNetworkCookieJar>

// The cookie jar of NetworkManager (#498, F74). It keeps two POESESSIDs
// apart:
//
// - the user's, entered by hand for the forum shop, which goes to
//   www.pathofexile.com alone, the only host that reads it;
// - the anonymous session the server hands out. Any reply to a request
//   without a POESESSID, from the API and the OAuth token endpoint too,
//   carries a new one set on .pathofexile.com. It goes back to the API and
//   the token endpoint, so the server does not start a session for each of
//   their requests.
//
// Neither reaches a request meant for the other. That matters both ways: the
// user's session must not leave www, and with two POESESSIDs www reads the
// first, so an issued session sent beside the user's makes the shop's
// requests anonymous (403 from the stash index, 401 from the forum).
//
// Every other cookie keeps QNetworkCookieJar's rules.
class PoeCookieJar : public QNetworkCookieJar
{
public:
    using QNetworkCookieJar::QNetworkCookieJar;

    // The user's POESESSID; empty removes it.
    void setUserSession(const QByteArray &value);

    QList<QNetworkCookie> cookiesForUrl(const QUrl &url) const override;
    bool setCookiesFromUrl(const QList<QNetworkCookie> &cookies, const QUrl &url) override;

private:
    QByteArray m_user_session;
    QByteArray m_issued_session;
};
