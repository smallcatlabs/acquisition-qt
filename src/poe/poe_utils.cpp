// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "poe/poe_utils.h"

#include <QUrl>
#include <QUrlQuery>

#include "poe/realm.h"
#include "replytimeout.h"

namespace {

    constexpr const char *kOauthListStashesEndpoint = "List Stashes";
    constexpr const char *kOAuthListStashesUrl = "https://api.pathofexile.com/stash";

    constexpr const char *kOAuthListCharactersEndpoint = "List Characters";
    constexpr const char *kOAuthListCharactersUrl = "https://api.pathofexile.com/character";

    constexpr const char *kOAuthGetStashEndpoint = "Get Stash";
    constexpr const char *kOAuthGetStashUrl = "https://api.pathofexile.com/stash";

    constexpr const char *kOAuthGetCharacterEndpoint = "Get Character";
    constexpr const char *kOAuthGetCharacterUrl = "https://api.pathofexile.com/character";

    // The limiter learns an endpoint's policy from the first request under
    // the endpoint's label, and the character routes of `poe2` have policies
    // of their own (N41). So they have labels of their own: a limiter that is
    // handed a request of `poe2` and one of another realm paces each by its
    // own policy. No other realm is known to differ.
    constexpr const char *kOAuthListCharactersEndpointPoe2 = "List Characters (poe2)";
    constexpr const char *kOAuthGetCharacterEndpointPoe2 = "Get Character (poe2)";

    bool hasCharacterPoliciesOfItsOwn(const QString &realm)
    {
        return realm == "poe2";
    }

    constexpr const char *kLegacyStashIndexUrl
        = "https://www.pathofexile.com/character-window/get-stash-items";

    constexpr const char *kLeagueListUrl
        = "https://api.pathofexile.com/leagues?type=main&compact=1";

    QNetworkRequest makeApiRequest(const QUrl &url)
    {
        QNetworkRequest request{url};
        request.setTransferTimeout(kPoeApiTimeout);
        return request;
    }

    // The address of an OAuth route for `realm`: `base`, and the realm's
    // segment unless the realm is `pc`, whose routes have none. Nothing if
    // the realm is not known to serve `service`. The four OAuth requests
    // below get their realm from here, so none can name a realm without
    // asking.
    std::optional<QString> oauthUrlOf(const char *base,
                                      const QString &realm,
                                      poe::RealmService service)
    {
        if (!poe::realmServes(realm, service)) {
            return std::nullopt;
        }
        QString url(base);
        if (realm != "pc") {
            url += "/" + realm;
        }
        return url;
    }

} // namespace

std::optional<poe::LabelledRequest> poe::makeStashListRequest(const QString &realm,
                                                              const QString &league)
{
    static const QString endpoint{kOauthListStashesEndpoint};

    std::optional<QString> url = oauthUrlOf(kOAuthListStashesUrl, realm, RealmService::Stashes);
    if (!url) {
        return std::nullopt;
    }
    *url += "/" + league;

    return LabelledRequest{endpoint, makeApiRequest(QUrl(*url))};
}

std::optional<poe::LabelledRequest> poe::makeCharacterListRequest(const QString &realm)
{
    static const QString endpoint{kOAuthListCharactersEndpoint};
    static const QString poe2_endpoint{kOAuthListCharactersEndpointPoe2};

    const std::optional<QString> url = oauthUrlOf(kOAuthListCharactersUrl,
                                                  realm,
                                                  RealmService::Characters);
    if (!url) {
        return std::nullopt;
    }

    return LabelledRequest{hasCharacterPoliciesOfItsOwn(realm) ? poe2_endpoint : endpoint,
                           makeApiRequest(QUrl(*url))};
}

std::optional<poe::LabelledRequest> poe::makeStashRequest(const QString &realm,
                                                          const QString &league,
                                                          const QString &stash_id,
                                                          const QString &substash_id)
{
    static const QString endpoint{kOAuthGetStashEndpoint};

    std::optional<QString> url = oauthUrlOf(kOAuthGetStashUrl, realm, RealmService::Stashes);
    if (!url) {
        return std::nullopt;
    }
    *url += "/" + league;
    *url += "/" + stash_id;
    if (!substash_id.isEmpty()) {
        *url += "/" + substash_id;
    }

    return LabelledRequest{endpoint, makeApiRequest(QUrl(*url))};
}

std::optional<poe::LabelledRequest> poe::makeCharacterRequest(const QString &realm,
                                                              const QString &name)
{
    static const QString endpoint{kOAuthGetCharacterEndpoint};
    static const QString poe2_endpoint{kOAuthGetCharacterEndpointPoe2};

    std::optional<QString> url = oauthUrlOf(kOAuthGetCharacterUrl, realm, RealmService::Characters);
    if (!url) {
        return std::nullopt;
    }
    *url += "/" + name;

    return LabelledRequest{hasCharacterPoliciesOfItsOwn(realm) ? poe2_endpoint : endpoint,
                           makeApiRequest(QUrl(*url))};
}

std::optional<poe::LabelledRequest> poe::makeLegacyStashIndexRequest(const QString &account,
                                                                     const QString &realm,
                                                                     const QString &league)
{
    static const QString endpoint{kLegacyStashIndexUrl};

    if (!realmServes(realm, RealmService::LegacyStashIndex)) {
        return std::nullopt;
    }

    QUrlQuery query;
    query.addQueryItem("accountName", account);
    query.addQueryItem("realm", realm);
    query.addQueryItem("league", league);
    query.addQueryItem("tabs", "1");
    query.addQueryItem("tabIndex", "0");

    QUrl url(endpoint);
    url.setQuery(query);

    return LabelledRequest{endpoint, makeApiRequest(url)};
}

std::optional<QNetworkRequest> poe::makeLeagueListRequest(const QString &realm)
{
    if (!realmServes(realm, RealmService::LeagueList)) {
        return std::nullopt;
    }

    // It lists the leagues of one realm: pc, unless asked.
    QUrl url{QString(kLeagueListUrl)};
    QUrlQuery query(url);
    query.addQueryItem("realm", realm);
    url.setQuery(query);

    return makeApiRequest(url);
}
