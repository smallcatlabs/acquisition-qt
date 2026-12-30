// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2025 Tom Holz

#pragma once

#include <QByteArray>
#include <QDateTime>
#include <QObject>
#include <QString>

#include <expected>
#include <optional>
#include <unordered_map>
#include <vector>

#include "poe/types/character.h"

class QSqlDatabase;

class CharacterRepo : public QObject
{
    Q_OBJECT
public:
    explicit CharacterRepo(QSqlDatabase &db);

    // A read reports failure (#295), with the same rules as StashRepo's: the
    // error is why the query failed, and a single character is nullopt when
    // nothing usable is cached for it.
    using CharacterRead = std::expected<std::optional<poe::Character>, QString>;
    using CharacterListRead = std::expected<std::vector<poe::Character>, QString>;

    // By the table's key: names are not unique, since a deleted character's
    // row can remain beside a new one of its name until it is reconciled.
    CharacterRead getCharacter(const QString &id);
    // The stored list: of each character what the list said of it, its
    // class, level and flags among it (#985), and none of what its own reply
    // holds. A character without a class is one whose row a version before
    // schema 6 stored, and whose list was not stored since: the game names
    // a class for every character, and of that one nothing is known but its
    // id, name, realm and league.
    CharacterListRead getCharacterList(const QString &realm,
                                       const std::optional<QString> league = {});

    // When each character's stored reply was fetched (json_fetched_at), by
    // character id. A character is left out when its row does not say: never
    // fetched, or a value that is not a time.
    using FetchTimesRead = std::expected<std::unordered_map<QString, QDateTime>, QString>;
    FetchTimesRead getFetchTimes(const QString &realm);

    bool resetRepo();
    bool ensureSchema();

    // `bytes` is the exact wire JSON of the reply's character sub-object
    // (F62): stored as-is in json_data, never a re-serialization of
    // `character` — see StashRepo::saveStash.
    bool saveCharacter(const poe::Character &character, const QByteArray &bytes);
    bool saveCharacterList(const std::vector<poe::Character> &characters);
    bool reconcileCharacterList(const std::vector<poe::Character> &characters, const QString &realm);

private:
    QSqlDatabase &m_db;
};
