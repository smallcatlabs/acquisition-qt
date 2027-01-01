// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2025 Tom Holz

#pragma once

#include <QDateTime>
#include <QMetaType>
#include <QString>
#include <QVariant>

#include <optional>

class QSqlDatabase;
class QSqlError;
class QSqlQuery;

namespace ds {

    template<typename T>
    inline QVariant optionalAsNull(std::optional<T> wrapper)
    {
        return wrapper ? *wrapper : QVariant{QMetaType::fromType<T>()};
    }

    QDateTime timestamp();

    // The time a column written from timestamp() holds, read back. Not
    // valid for NULL and for text that is not such a time.
    QDateTime readTimestamp(const QVariant &stored);

    // "?, ?, ?" for building IN (...) clauses with positional binds.
    QString placeholders(qsizetype n);

    // Closes a connection and removes it by name, once nothing uses it.
    void removeConnection(QSqlDatabase &db);

    // Logs the error of the statement `q` was last given, with that
    // statement and the values bound to it.
    void logQueryError(const char *context, const QSqlQuery &q);

    // Logs the query's error, as logQueryError does, and returns it as the
    // reason a read failed, for a read that reports failure (#295).
    QString queryFailure(const char *context, const QSqlQuery &q);

    QString summarizeVariant(const QVariant &v);

    // True when SQLite's refusal is evidence that the file `filename` cannot
    // be written: its read-only code, or a cannot-open while the file or its
    // folder is in fact not writable by this process. Any other cannot-open
    // (a folder at the file's name, a link SQLite will not follow) is no
    // restriction the user can lift with permissions (#295).
    bool isWriteRestriction(const QSqlError &error, const QString &filename);

    // Writes the file's user_version back as it is, through `q`, inside the
    // caller's write transaction, which the caller ends. SQLite opens a file
    // it cannot write read-only without saying so, and even grants it a
    // write lock; only a write is refused. False, with the error in
    // q.lastError(), when the write is refused (#295).
    bool writeBackUserVersion(QSqlQuery &q);

} // namespace ds
