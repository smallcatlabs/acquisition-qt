// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2014 Ilya Zhuravlev

#include "datastore/globalstore.h"

#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>

#include "datastore/datastore_utils.h"
#include "util/spdlog_qt.h" // IWYU pragma: keep

QString GlobalStore::path(const QDir &data_dir)
{
    // The MD5 of "|".
    return data_dir.filePath("b99834bc19bbad24580b3adfa04fb947");
}

GlobalStore::GlobalStore(const QDir &data_dir)
    : m_db(QSqlDatabase::addDatabase("QSQLITE",
                                     "GlobalStore:"
                                         + QUuid::createUuid().toString(QUuid::WithoutBraces)))
{
    QDir().mkpath(data_dir.path());
    m_db.setDatabaseName(path(data_dir));
    if (!m_db.open()) {
        spdlog::error("GlobalStore: cannot open {}: {}",
                      m_db.databaseName(),
                      m_db.lastError().text());
        return;
    }
    // secure_delete overwrites deleted and replaced content instead of
    // leaving it in free space: a cleared or rotated token must not stay
    // recoverable from the file or its backups. `currency` is not used; the
    // file has always had it, and its schema does not change. The file is
    // not vacuumed on open (#292).
    for (const char *sql :
         {"PRAGMA secure_delete=ON",
          "CREATE TABLE IF NOT EXISTS data(key TEXT PRIMARY KEY, value BLOB)",
          "CREATE TABLE IF NOT EXISTS currency(timestamp INTEGER PRIMARY KEY, value TEXT)"}) {
        QSqlQuery q(m_db);
        if (!q.exec(sql)) {
            spdlog::error("GlobalStore: '{}' failed: {}", sql, q.lastError().text());
        }
    }
}

GlobalStore::~GlobalStore()
{
    ds::removeConnection(m_db);
}

QString GlobalStore::read(const QString &key)
{
    QSqlQuery q(m_db);
    q.prepare("SELECT value FROM data WHERE key = ?");
    q.addBindValue(key);
    const bool ran = q.exec();
    if (ran && q.next()) {
        return QString(q.value(0).toByteArray());
    }
    if (!ran || q.lastError().isValid()) {
        spdlog::error("GlobalStore: cannot read {}: {}", key, q.lastError().text());
    }
    return {};
}

void GlobalStore::write(const QString &key, const QString &value)
{
    QSqlQuery q(m_db);
    q.prepare("INSERT OR REPLACE INTO data (key, value) VALUES (?, ?)");
    q.addBindValue(key);
    q.addBindValue(value);
    if (!q.exec()) {
        // Not ds::logQueryError, which logs the values: one is the token.
        spdlog::error("GlobalStore: cannot store {}: {}", key, q.lastError().text());
    }
}
