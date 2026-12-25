// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <optional>
#include <utility>

#include <QNetworkRequest>
#include <QString>

namespace poe {

    // Every request that names a realm is built here and nowhere else, and
    // only for a realm known to serve it (poe::RealmServes, poe/realm.h).
    // For any other realm a function gives nothing, so there is no request
    // to send: a caller has to say what it does without one (#642).
    //
    // What is built carries the transfer timeout (F60).

    // A request for the session's rate limiter, with the endpoint label the
    // limiter knows it by. A label is the same for every realm, but for the
    // two character requests of `poe2`, whose routes have rate-limit policies
    // of their own (N41): the limiter keeps one policy for a label. The login
    // sends the character list of `poe2` itself, without the limiter (#643).
    using LabelledRequest = std::pair<const QString &, QNetworkRequest>;

    std::optional<LabelledRequest> MakeStashListRequest(const QString &realm, const QString &league);

    std::optional<LabelledRequest> MakeStashRequest(const QString &realm,
                                                    const QString &league,
                                                    const QString &stash_id,
                                                    const QString &substash_id = {});

    std::optional<LabelledRequest> MakeCharacterListRequest(const QString &realm);

    std::optional<LabelledRequest> MakeCharacterRequest(const QString &realm, const QString &name);

    // The website's stash index, which the forum shop reads. It is not an
    // OAuth endpoint. Its label is the address without the query: the query
    // varies with the account and must not split what the limiter keeps for
    // the endpoint.
    std::optional<LabelledRequest> MakeLegacyStashIndexRequest(const QString &account,
                                                               const QString &realm,
                                                               const QString &league);

    // The list of leagues the login offers for a realm. The login sends it
    // itself, outside the rate limiter, so it has no label.
    std::optional<QNetworkRequest> MakeLeagueListRequest(const QString &realm);

} // namespace poe
