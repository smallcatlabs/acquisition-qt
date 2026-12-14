// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2025 Tom Holz

#pragma once

#include <QByteArray>
#include <QDateTime>
#include <QObject>
#include <QString>
#include <QStringList>

#include <expected>
#include <optional>
#include <unordered_map>
#include <vector>

#include "poe/types/stashtab.h"

class QSqlDatabase;

class StashRepo : public QObject
{
    Q_OBJECT
public:
    explicit StashRepo(QSqlDatabase &db);

    // A read reports failure (#295): the error is why the query failed,
    // which is not the same as nothing cached. A single stash is nullopt when
    // nothing usable is cached for it: no row, a row whose contents were
    // never fetched, a blob of another payload version, or a blob that does
    // not parse (logged); the caller refetches it.
    using StashRead = std::expected<std::optional<poe::StashTab>, QString>;
    using StashListRead = std::expected<std::vector<poe::StashTab>, QString>;

    StashRead getStash(const QString &id, const QString &realm, const QString &league);
    StashListRead getStashList(const QString &realm,
                               const QString &league,
                               const std::optional<QString> type = {});

    // The children whose contents are cached, under the same rules as
    // getStash().
    StashListRead getStashChildren(const QString &id, const QString &realm, const QString &league);

    // When each stash's stored reply was fetched (json_fetched_at), by stash
    // id. A stash is left out when its row does not say: never fetched, or a
    // value that is not a time.
    using FetchTimesRead = std::expected<std::unordered_map<QString, QDateTime>, QString>;
    FetchTimesRead getFetchTimes(const QString &realm, const QString &league);

    bool resetRepo();
    bool ensureSchema();

public slots:
    // `bytes` is the exact wire JSON of the reply's stash sub-object (F62):
    // it is stored as-is in json_data, never a re-serialization of `stash`,
    // so the cache keeps every field the poe:: types do not model. The typed
    // `stash` fills the queryable columns.
    bool saveStash(const poe::StashTab &stash,
                   const QByteArray &bytes,
                   const QString &realm,
                   const QString &league);
    bool saveStashList(const std::vector<poe::StashTab> &stashes,
                       const QString &realm,
                       const QString &league);
    bool reconcileStashList(const std::vector<poe::StashTab> &stashes,
                            const QString &realm,
                            const QString &league);
    bool reconcileStashChildren(const QString &parent_id,
                                const QStringList &child_ids,
                                const QString &realm,
                                const QString &league);

private:
    QSqlDatabase &m_db;
};
