// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2025 Tom Holz

#pragma once

#include <QByteArray>
#include <QObject>
#include <QString>

#include <expected>
#include <optional>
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
    CharacterListRead getCharacterList(const QString &realm,
                                       const std::optional<QString> league = {});

    bool resetRepo();
    bool ensureSchema();

public slots:
    // `bytes` is the exact wire JSON of the reply's character sub-object
    // (F62): stored as-is in json_data, never a re-serialization of
    // `character` — see StashRepo::saveStash.
    bool saveCharacter(const poe::Character &character, const QByteArray &bytes);
    bool saveCharacterList(const std::vector<poe::Character> &characters);
    bool reconcileCharacterList(const std::vector<poe::Character> &characters, const QString &realm);

private:
    QSqlDatabase &m_db;
};
