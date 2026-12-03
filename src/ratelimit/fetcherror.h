// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz
// Decisions: network-redesign

#pragma once

#include <expected>

#include <QByteArray>
#include <QMetaEnum>
#include <QNetworkReply>
#include <QString>
#include <QUrl>

namespace RateLimit {

    // The value-only failure type at the network boundary (network-redesign
    // spec, D1/D8). Errors are values, never exceptions: nothing thrown ever
    // crosses a layer boundary, so every consumer handles the same struct
    // whether the failure came from the transport, the server, the rate
    // limiter, or a parse.
    struct FetchError
    {
        enum class Kind {
            // Transport failure — including a reply truncated after a 2xx
            // status arrived. Carries the Qt error code and string.
            Network,
            // A non-2xx status other than 429. Carries the status.
            Http,
            // A facade-level payload (JSON) failure.
            Parse,
            // A 2xx whose rate-limit headers fail to parse or name a
            // different policy — setup or steady state (D4/D8/IR1).
            Protocol,
            // A terminal 429: retries exhausted *or* non-retryable. One kind
            // for every terminal 429 (R7); carries the attempt count and
            // whether an acceptable Retry-After was present.
            RateLimited,
            // An exception escaped inside the pump or the facade, or the hub
            // refused a submission that broke one of its rules — a bug,
            // contained as a value rather than propagated.
            Internal,
            // The caller requested stop (D2). An outcome, not a failure:
            // consumers return silently and it never counts toward
            // request-failure accounting.
            Canceled,
        };

        Kind kind = Kind::Internal;

        // The API endpoint label the request was submitted under, and the
        // request's URL. Always populated for requests that reached a pump.
        QString endpoint;
        QUrl url;

        // The HTTP status, when the reply carried a status line; 0 otherwise.
        int http_status = 0;

        // The Qt transport error, when there was one.
        QNetworkReply::NetworkError network_error = QNetworkReply::NoError;
        QString network_error_string;

        // Send attempts made for this request (1 unless the 429 retry loop
        // ran). Meaningful for RateLimited.
        int attempts = 0;

        // Whether the terminal 429 carried an acceptable Retry-After
        // (present, numeric, nonnegative, at or below the product cap).
        // Meaningful for RateLimited.
        bool retry_after_acceptable = false;

        // A human-readable description for logs; never parsed.
        QString message;
    };

    // A short stable name for a kind, for log messages.
    constexpr const char *ToString(FetchError::Kind kind)
    {
        switch (kind) {
        case FetchError::Kind::Network:
            return "Network";
        case FetchError::Kind::Http:
            return "Http";
        case FetchError::Kind::Parse:
            return "Parse";
        case FetchError::Kind::Protocol:
            return "Protocol";
        case FetchError::Kind::RateLimited:
            return "RateLimited";
        case FetchError::Kind::Internal:
            return "Internal";
        case FetchError::Kind::Canceled:
            return "Canceled";
        }
        return "Unknown";
    }

    // What the user is told about a failure, for the status line. Built from
    // the kind and the structured fields only, never from `message` or the
    // request: a Qt error string or an endpoint label can carry a URL, and
    // nothing from the request belongs on screen.
    inline QString DescribeForUser(const FetchError &error)
    {
        switch (error.kind) {
        case FetchError::Kind::Network:
            // Every API request carries a transfer timeout, and Qt ends a
            // reply that runs out of it with OperationCanceledError.
            // Acquisition never aborts an API reply itself (D2), so here
            // that code means the server did not answer.
            if ((error.network_error == QNetworkReply::OperationCanceledError)
                || (error.network_error == QNetworkReply::TimeoutError)) {
                return "the server did not answer in time";
            }
            return QString("network error (%1)")
                .arg(QString::fromLatin1(
                    QMetaEnum::fromType<QNetworkReply::NetworkError>().valueToKey(
                        error.network_error)));
        case FetchError::Kind::Http:
            if (error.http_status == 401) {
                // The login renews itself on a 401, and the status bar says
                // when it cannot (#500).
                return "Path of Exile rejected the login (HTTP 401)";
            }
            return QString("the server answered HTTP %1").arg(error.http_status);
        case FetchError::Kind::Parse:
            return "the server's reply could not be read";
        case FetchError::Kind::Protocol:
            return "the server's rate-limit headers could not be read";
        case FetchError::Kind::RateLimited:
            // Not every terminal 429 knows its attempts or Retry-After (a
            // failed setup HEAD carries neither), so claim neither.
            return "rate limited by the server";
        case FetchError::Kind::Internal:
            return "an internal error occurred; see the log";
        case FetchError::Kind::Canceled:
            return "the update was canceled";
        }
        return "an unknown error occurred";
    }

    // What the rate limiter delivers: the response body on success (D1). The
    // facade chains a parse onto this and yields typed payloads.
    using FetchOutcome = std::expected<QByteArray, FetchError>;

} // namespace RateLimit
