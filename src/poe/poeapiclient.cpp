// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "poe/poeapiclient.h"

#include <utility>

#include <QFuture>
#include <QNetworkRequest>
#include <QUrl>

#include "poe/poe_utils.h"
#include "ratelimit/ratelimiter.h"
#include "util/json_readers.h"

namespace {

    using RateLimit::FetchError;
    using RateLimit::FetchOutcome;

    // Chain a parse onto a fetch. The continuation is exception-tight
    // (IR4): anything that escapes becomes a value, because a throwing
    // continuation produces an EXCEPTIONAL QFuture, which crosses the
    // value-only boundary and rethrows out of the caller's co_await.
    //
    // No context object and values captured by copy — a context would bind
    // the continuation to an object's lifetime and thread affinity, and the
    // facade has neither.
    template<typename T, typename Reader>
    QFuture<std::expected<T, FetchError>> ParseInto(QFuture<FetchOutcome> fetch,
                                                    Reader reader,
                                                    QString endpoint,
                                                    QUrl url)
    {
        return fetch.then([reader, endpoint, url](
                              const FetchOutcome &outcome) -> std::expected<T, FetchError> {
            if (!outcome) {
                // Fetch failures pass through untouched: the pump already
                // said everything there is to say about them.
                return std::unexpected(outcome.error());
            }
            try {
                auto parsed = reader(*outcome);
                if (!parsed) {
                    FetchError error;
                    error.kind = FetchError::Kind::Parse;
                    error.endpoint = endpoint;
                    error.url = url;
                    error.message = QString("could not parse the response from '%1'").arg(endpoint);
                    return std::unexpected(std::move(error));
                }
                return std::move(*parsed);
            } catch (const std::exception &e) {
                FetchError error;
                error.kind = FetchError::Kind::Parse;
                error.endpoint = endpoint;
                error.url = url;
                error.message = QString("parsing the response from '%1' threw: %2")
                                    .arg(endpoint, QString::fromUtf8(e.what()));
                return std::unexpected(std::move(error));
            } catch (...) {
                FetchError error;
                error.kind = FetchError::Kind::Internal;
                error.endpoint = endpoint;
                error.url = url;
                error.message = QString("parsing the response from '%1' threw an unknown exception")
                                    .arg(endpoint);
                return std::unexpected(std::move(error));
            }
        });
    }

    // What a caller gets for a request that cannot be built, because the
    // realm is not known to serve it (poe/realm.h): a future that is already
    // finished and holds an Internal error. Nothing is handed to the
    // limiter, so nothing is sent. It is Internal because a caller that asks
    // a realm for what it does not serve has a bug: the table is there to be
    // asked first (poe::RealmServes).
    template<typename T>
    QFuture<std::expected<T, FetchError>> NotServed(const QString &realm, const QString &what)
    {
        FetchError error;
        error.kind = FetchError::Kind::Internal;
        error.endpoint = what;
        error.message = QString("the realm '%1' is not known to serve %2; nothing was asked")
                            .arg(realm, what);
        return QtFuture::makeReadyValueFuture(
            std::expected<T, FetchError>(std::unexpected(std::move(error))));
    }

    // Hand a built request to the limiter and chain its parse.
    template<typename T, typename Reader>
    QFuture<std::expected<T, FetchError>> Fetch(RateLimiter &limiter,
                                                const poe::LabelledRequest &built,
                                                Reader reader,
                                                std::stop_token token)
    {
        const auto &[endpoint, request] = built;
        return ParseInto<T>(limiter.SubmitFuture(endpoint, request, std::move(token)),
                            reader,
                            endpoint,
                            request.url());
    }

} // namespace

PoeApiClient::Result<poe::StashListWrapper> PoeApiClient::listStashes(const QString &realm,
                                                                      const QString &league,
                                                                      std::stop_token token)
{
    const auto built = poe::MakeStashListRequest(realm, league);
    if (!built) {
        return NotServed<poe::StashListWrapper>(realm, "a stash list");
    }
    return Fetch<poe::StashListWrapper>(m_rate_limiter,
                                        *built,
                                        &json::readStashListWrapper,
                                        std::move(token));
}

PoeApiClient::Result<poe::StashPayload> PoeApiClient::getStash(const QString &realm,
                                                               const QString &league,
                                                               const QString &stash_id,
                                                               const QString &substash_id,
                                                               std::stop_token token)
{
    const auto built = poe::MakeStashRequest(realm, league, stash_id, substash_id);
    if (!built) {
        return NotServed<poe::StashPayload>(realm, "a stash");
    }
    return Fetch<poe::StashPayload>(m_rate_limiter,
                                    *built,
                                    &json::readStashPayload,
                                    std::move(token));
}

PoeApiClient::Result<poe::CharacterListWrapper> PoeApiClient::listCharacters(const QString &realm,
                                                                             std::stop_token token)
{
    const auto built = poe::MakeCharacterListRequest(realm);
    if (!built) {
        return NotServed<poe::CharacterListWrapper>(realm, "a character list");
    }
    return Fetch<poe::CharacterListWrapper>(m_rate_limiter,
                                            *built,
                                            &json::readCharacterListWrapper,
                                            std::move(token));
}

PoeApiClient::Result<poe::CharacterPayload> PoeApiClient::getCharacter(const QString &realm,
                                                                       const QString &name,
                                                                       std::stop_token token)
{
    const auto built = poe::MakeCharacterRequest(realm, name);
    if (!built) {
        return NotServed<poe::CharacterPayload>(realm, "a character");
    }
    return Fetch<poe::CharacterPayload>(m_rate_limiter,
                                        *built,
                                        &json::readCharacterPayload,
                                        std::move(token));
}

PoeApiClient::Result<poe::WebStashListWrapper> PoeApiClient::getLegacyStashIndex(
    const QString &account, const QString &realm, const QString &league, std::stop_token token)
{
    // The request is built with the transfer timeout, which the hand-rolled
    // request in Shop never had (F60): without it a stalled connection could
    // hold a gate slot forever.
    const auto built = poe::MakeLegacyStashIndexRequest(account, realm, league);
    if (!built) {
        return NotServed<poe::WebStashListWrapper>(realm, "the website's stash index");
    }
    return Fetch<poe::WebStashListWrapper>(m_rate_limiter,
                                           *built,
                                           &json::readWebStashListWrapper,
                                           std::move(token));
}
