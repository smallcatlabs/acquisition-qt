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

    // "?, ?, ?" for building IN (...) clauses with positional binds.
    QString placeholders(qsizetype n);

    void logQueryError(const char *context, const QSqlQuery &q);

    // Logs the query's error, as logQueryError does, and returns it as the
    // reason a read failed, for a read that reports failure (#295).
    QString queryFailure(const char *context, const QSqlQuery &q);

    QString summarizeVariant(const QVariant &v);

} // namespace ds
