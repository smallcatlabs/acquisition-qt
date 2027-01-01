// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "datastore/datastore_utils.h"

#include <QFileInfo>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>

#include "util/spdlog_qt.h" // IWYU pragma: keep

QDateTime ds::timestamp()
{
    // QDateTime::toString does not output timezone:
    // https://qt-project.atlassian.net/browse/QTBUG-26161
    //
    // To get around that bug, we feed the UTC offset back into the datetime.
    QDateTime now = QDateTime::currentDateTime();
    now = now.toOffsetFromUtc(now.offsetFromUtc());
    return now;
}

QDateTime ds::readTimestamp(const QVariant &stored)
{
    // Qt's SQLite driver writes a QDateTime as ISO 8601 text with
    // milliseconds and the offset from UTC that timestamp() gave it.
    if (stored.isNull()) {
        return {};
    }
    return QDateTime::fromString(stored.toString(), Qt::ISODateWithMs);
}

QString ds::placeholders(qsizetype n)
{
    QStringList list;
    list.reserve(n);
    for (qsizetype i = 0; i < n; ++i) {
        list.append("?");
    }
    return list.join(", ");
}

void ds::removeConnection(QSqlDatabase &db)
{
    if (db.isValid()) {
        db.close();
    }
    const QString connection = db.connectionName();
    db = QSqlDatabase();
    if (QSqlDatabase::contains(connection)) {
        QSqlDatabase::removeDatabase(connection);
    }
}

void ds::logQueryError(const char *context, const QSqlQuery &q)
{
    const QString err = q.lastError().text();

    // lastQuery() is the statement the call was given. executedQuery() is the
    // last one that ran: after an exec(sql) that failed, an earlier statement
    // (#1036).
    const QString sql = q.lastQuery().simplified();

    const QStringList names = q.boundValueNames();
    const QVariantList values = q.boundValues();

    QStringList binds;
    binds.reserve(std::max(names.size(), values.size()));

    if (names.isEmpty()) {
        for (int i = 0; i < values.size(); ++i) {
            binds.push_back(QString(":%1='%2'").arg(i).arg(summarizeVariant(values[i])));
        }
    } else {
        const int n = std::min(names.size(), values.size());
        for (int i = 0; i < n; ++i) {
            binds.push_back(QString("%1='%2'").arg(names[i], summarizeVariant(values[i])));
        }
        // If mismatch, include what we can without crashing or losing everything
        if (names.size() != values.size()) {
            binds.push_back(
                QString("<mismatch names=%1 values=%2>").arg(names.size()).arg(values.size()));
        }
    }

    spdlog::error("{}: exec failed: '{}' executing '{}' with {}",
                  context,
                  err,
                  sql,
                  binds.join(", "));
}

QString ds::queryFailure(const char *context, const QSqlQuery &q)
{
    logQueryError(context, q);
    return QString("%1: %2").arg(QString::fromUtf8(context), q.lastError().text());
}

QString ds::summarizeVariant(const QVariant &v)
{
    if (!v.isValid() || v.isNull()) {
        return "<NULL>";
    }

    // QByteArray / BLOB
    if (v.metaType() == QMetaType::fromType<QByteArray>()) {
        const auto bytes = v.toByteArray();
        return QString("<blob %1 bytes>").arg(bytes.size());
    }

    // Default string-ish summary with truncation
    QString s = v.toString();
    constexpr int kMaxLen = 200;
    if (s.size() > kMaxLen) {
        s.truncate(kMaxLen);
        s += "...";
    }

    // Avoid multiline spam
    s.replace('\n', "\\n");
    s.replace('\r', "\\r");
    s.replace('\t', "\\t");
    return s;
}

bool ds::isWriteRestriction(const QSqlError &error, const QString &filename)
{
    bool ok = false;
    const int code = error.nativeErrorCode().toInt(&ok);
    if (!ok) {
        return false;
    }
    const int primary = code & 0xff;
    if (primary == 8 /* SQLITE_READONLY */) {
        return true;
    }
    if (primary != 14 /* SQLITE_CANTOPEN */) {
        return false;
    }
    const QFileInfo file(filename);
    const QFileInfo folder(file.absolutePath());
    return (file.exists() && !file.isWritable()) || !folder.isWritable();
}

bool ds::writeBackUserVersion(QSqlQuery &q)
{
    if (!q.exec("PRAGMA user_version") || !q.next()) {
        return false;
    }
    const int version = q.value(0).toInt();
    return q.exec(QString("PRAGMA user_version=%1").arg(version));
}
