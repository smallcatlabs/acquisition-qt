// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2023 Tom Holz

#include "ratelimit/ratelimit.h"

#include <QMetaEnum>
#include <QNetworkReply>

#include "util/spdlog_qt.h" // IWYU pragma: keep

using namespace RateLimit;

QString RateLimit::statusName(Status status)
{
    return QMetaEnum::fromType<Status>().valueToKey(static_cast<int>(status));
}

std::optional<int> RateLimit::parseRetryAfter(QNetworkReply *const reply)
{
    if (!reply->hasRawHeader("Retry-After")) {
        return std::nullopt;
    }
    bool ok = false;
    const int seconds = reply->rawHeader("Retry-After").toInt(&ok);
    if (!ok || seconds < 0 || seconds > RETRY_AFTER_CAP_SECS) {
        return std::nullopt;
    }
    return seconds;
}

// Get a header field from an HTTP reply.
QByteArray RateLimit::parseHeader(QNetworkReply *const reply, const QByteArray &name)
{
    if (!reply->hasRawHeader(name)) {
        spdlog::error("RateLimit: the network reply is missing a header: {}", name);
    }
    return reply->rawHeader(name);
}

// Return the name of the policy from a network reply.
QByteArray RateLimit::parseRateLimitPolicy(QNetworkReply *const reply)
{
    return parseHeader(reply, "X-Rate-Limit-Policy");
}

// Return the date from the HTTP reply headers, in local time. It is an
// HTTP-date, which is always in GMT (RFC 9110, 5.6.7): a zone Qt's RFC 2822
// reader does not know by name, so it is given the offset. Date is optional:
// a reply without one (a transport failure has no headers at all) yields an
// invalid date without logging; only a Date that is present but unparseable
// is an error.
QDateTime RateLimit::parseDate(QNetworkReply *const reply)
{
    if (!reply->hasRawHeader("Date")) {
        return QDateTime();
    }
    QByteArray header = parseHeader(reply, "Date");
    if (header.endsWith("GMT")) {
        header.chop(3);
        header += "+0000";
    }
    const QString timestamp = QString(header);
    const QDateTime date = QDateTime::fromString(timestamp, Qt::RFC2822Date).toLocalTime();
    if (!date.isValid()) {
        spdlog::error("invalid date parsed from {}", timestamp);
    }
    return date;
}

// Return the HTTP status from the reply headers.
int RateLimit::parseStatus(QNetworkReply *const reply)
{
    return reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
}
