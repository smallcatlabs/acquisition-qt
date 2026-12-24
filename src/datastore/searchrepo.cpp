// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "datastore/searchrepo.h"

#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>

#include "datastore/datastore_utils.h"
#include "util/spdlog_qt.h" // IWYU pragma: keep

static constexpr const char *CREATE_SEARCHES_TABLE{R"(
CREATE TABLE IF NOT EXISTS searches (
    realm       TEXT NOT NULL,
    position    INTEGER NOT NULL,
    search      TEXT NOT NULL,
    PRIMARY KEY (realm, position)
)
)"};

SearchRepo::SearchRepo(QSqlDatabase &db)
    : m_db(db)
{}

bool SearchRepo::ensureSchema()
{
    QSqlQuery q(m_db);
    if (!q.exec(CREATE_SEARCHES_TABLE)) {
        ds::logQueryError("SearchRepo::ensureSchema", q);
        return false;
    }
    return true;
}

std::expected<QStringList, QString> SearchRepo::load(const QString &realm)
{
    QSqlQuery q(m_db);
    q.prepare("SELECT search FROM searches WHERE realm = ? ORDER BY position");
    q.addBindValue(realm);
    if (!q.exec()) {
        return std::unexpected(ds::queryFailure("SearchRepo::load", q));
    }
    QStringList searches;
    while (q.next()) {
        searches.append(q.value(0).toString());
    }
    if (q.lastError().isValid()) {
        return std::unexpected(ds::queryFailure("SearchRepo::load", q));
    }
    return searches;
}

bool SearchRepo::save(const QString &realm, const QStringList &searches)
{
    if (!m_db.transaction()) {
        spdlog::error("SearchRepo: cannot begin a save: {}", m_db.lastError().text());
        return false;
    }
    const auto write = [&] {
        QSqlQuery q(m_db);
        q.prepare("DELETE FROM searches WHERE realm = ?");
        q.addBindValue(realm);
        if (!q.exec()) {
            ds::logQueryError("SearchRepo::save", q);
            return false;
        }
        q.prepare("INSERT INTO searches (realm, position, search) VALUES (?, ?, ?)");
        for (qsizetype position = 0; position < searches.size(); ++position) {
            q.addBindValue(realm);
            q.addBindValue(position);
            q.addBindValue(searches.at(position));
            if (!q.exec()) {
                ds::logQueryError("SearchRepo::save", q);
                return false;
            }
        }
        return true;
    };
    if (!write()) {
        m_db.rollback();
        return false;
    }
    if (!m_db.commit()) {
        spdlog::error("SearchRepo: cannot commit a save: {}", m_db.lastError().text());
        m_db.rollback();
        return false;
    }
    return true;
}
