// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2025 Tom Holz

#pragma once

#include <QDateTime>
#include <QMetaType>
#include <QString>
#include <QVariant>

#include <optional>

class QSqlDatabase;
class QSqlQuery;

namespace ds {

    template<typename T>
    inline QVariant optionalAsNull(std::optional<T> wrapper)
    {
        return wrapper ? *wrapper : QVariant{QMetaType::fromType<T>()};
    }

    QDateTime timestamp();

    // The same form for a moment that is not now: unix seconds, as another
    // store recorded them.
    QDateTime timestampAt(qint64 secs_since_epoch);

    // A json_fetched_at or listed_at column back as a moment; invalid when
    // the column is NULL or does not read as one.
    QDateTime readTimestamp(const QVariant &column);

    // "?, ?, ?" for building IN (...) clauses with positional binds.
    QString placeholders(qsizetype n);

    void logQueryError(const char *context, const QSqlQuery &q);

    QString summarizeVariant(const QVariant &v);

} // namespace ds
