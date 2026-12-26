// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "datastore/characterrepo.h"

#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QString>

#include "datastore/datastore_utils.h"
#include "poe/types/character.h"
#include "util/json_readers.h"
#include "util/json_writers.h"
#include "util/spdlog_qt.h" // IWYU pragma: keep

constexpr const char *CREATE_CHARACTER_TABLE{R"(
CREATE TABLE IF NOT EXISTS characters (
    id              TEXT PRIMARY KEY,
    name            TEXT NOT NULL,
    realm           TEXT NOT NULL,
    league          TEXT,
    listed_at       TEXT NOT NULL,
    json_fetched_at TEXT,
    json_data       TEXT,
    json_version    INTEGER
)
)"};

constexpr const char *UPSERT_CHARACTER_ENTRY{R"(
INSERT INTO characters (
    id, name, realm, league, listed_at
) VALUES (
    :id, :name, :realm, :league, :listed_at
)
ON CONFLICT(id) DO UPDATE SET
    name            = excluded.name,
    realm           = excluded.realm,
    league          = excluded.league,
    listed_at       = excluded.listed_at
)"};

constexpr const char *UPDATE_CHARACTER{R"(
UPDATE characters
SET
    name            = :name,
    realm           = :realm,
    league          = :league,
    json_fetched_at = :json_fetched_at,
    json_data       = :json_data,
    json_version    = :json_version
WHERE id = :id
)"};

constexpr const char *INSERT_CHARACTER_ENTRY{R"(
INSERT INTO characters (
    id, name, realm, league, listed_at
) VALUES (
    :id, :name, :realm, :league, :listed_at
)
ON CONFLICT(id) DO NOTHING
)"};

CharacterRepo::CharacterRepo(QSqlDatabase &db)
    : m_db(db) {};

bool CharacterRepo::resetRepo()
{
    QSqlQuery q(m_db);

    if (!q.exec("DROP TABLE IF EXISTS characters")) {
        ds::logQueryError("CharacterRepo::reset", q);
        return false;
    }
    return ensureSchema();
}

bool CharacterRepo::ensureSchema()
{
    QSqlQuery q(m_db);

    if (!q.exec(CREATE_CHARACTER_TABLE)) {
        ds::logQueryError("CharacterRepo::ensureSchema", q);
        return false;
    }
    return true;
}

bool CharacterRepo::saveCharacter(const poe::Character &character, const QByteArray &bytes)
{
    return saveCharacterAt(character, bytes, ds::timestamp());
}

CharacterRepo::CachedRow CharacterRepo::cachedRow(const QString &id)
{
    QSqlQuery q(m_db);
    if (!q.prepare("SELECT json_data IS NOT NULL, json_version, json_fetched_at"
                   " FROM characters WHERE id = :id")) {
        ds::logQueryError("CharacterRepo::cachedRow()", q);
        return {};
    }
    q.bindValue(":id", id);
    if (!q.exec()) {
        ds::logQueryError("CharacterRepo::cachedRow()", q);
        return {};
    }
    if (!q.next()) {
        return {};
    }
    CachedRow row{.listed = true, .fetched_at = {}};
    // The rule getCharacter() reads by: contents of another payload version
    // are contents that were never fetched.
    if (q.value(0).toBool() && !q.isNull(1) && (q.value(1).toInt() == json::PAYLOAD_VERSION)) {
        row.fetched_at = ds::readTimestamp(q.value(2));
    }
    return row;
}

bool CharacterRepo::addCharacterEntry(const poe::Character &character, const QDateTime &listed_at)
{
    QSqlQuery q(m_db);
    if (!q.prepare(INSERT_CHARACTER_ENTRY)) {
        spdlog::error("CharacterRepo: prepare() failed: {}", q.lastError().text());
        return false;
    }

    q.bindValue(":id", character.id);
    q.bindValue(":name", character.name);
    q.bindValue(":realm", character.realm);
    q.bindValue(":league", ds::optionalAsNull(character.league));
    q.bindValue(":listed_at", listed_at);

    if (!q.exec()) {
        ds::logQueryError("CharacterRepo::addCharacterEntry()", q);
        return false;
    }
    return true;
}

bool CharacterRepo::saveCharacterAt(const poe::Character &character,
                                    const QByteArray &bytes,
                                    const QDateTime &json_fetched_at)
{
    spdlog::debug("CharacterRepo: saving character: name='{}', id='{}', realm='{}', league='{}'",
                  character.name,
                  character.id,
                  character.realm,
                  character.league.value_or(""));

    QSqlQuery q(m_db);
    if (!q.prepare(UPDATE_CHARACTER)) {
        spdlog::error("CharacterRepo: prepare() failed: {}", q.lastError().text());
        return false;
    }

    q.bindValue(":id", character.id);
    q.bindValue(":name", character.name);
    q.bindValue(":realm", character.realm);
    q.bindValue(":league", ds::optionalAsNull(character.league));
    q.bindValue(":json_fetched_at", json_fetched_at);
    q.bindValue(":json_data", bytes);
    q.bindValue(":json_version", json::PAYLOAD_VERSION);

    if (!q.exec()) {
        ds::logQueryError("CharacterRepo::saveCharacter()", q);
        return false;
    }
    return true;
}

bool CharacterRepo::saveCharacterList(const std::vector<poe::Character> &characters)
{
    spdlog::debug("CharacterRepo: saving character list: size={}", characters.size());

    if (characters.empty()) {
        spdlog::debug("CharacterRepo: nothing to do");
        return true;
    }

    const QDateTime listed_at = ds::timestamp();

    std::vector<QVariantList> data{5, QVariantList()};
    for (auto list : data) {
        list.reserve(characters.size());
    }

    for (const auto &character : characters) {
        data[0].push_back(character.id);
        data[1].push_back(character.name);
        data[2].push_back(character.realm);
        data[3].push_back(ds::optionalAsNull(character.league));
        data[4].push_back(listed_at);
    }

    QSqlQuery q(m_db);
    if (!q.prepare(UPSERT_CHARACTER_ENTRY)) {
        spdlog::error("CharacterRepo: prepare() failed: {}", q.lastError().text());
        return false;
    }

    q.bindValue(":id", data[0]);
    q.bindValue(":name", data[1]);
    q.bindValue(":realm", data[2]);
    q.bindValue(":league", data[3]);
    q.bindValue(":listed_at", data[4]);

    if (!q.execBatch(QSqlQuery::ValuesAsRows)) {
        ds::logQueryError("CharacterRepo::saveCharacterList()", q);
        return false;
    }
    return true;
}

bool CharacterRepo::reconcileCharacterList(const std::vector<poe::Character> &characters,
                                           const QString &realm)
{
    // A fresh character list is authoritative: rows the server no longer
    // lists are deleted so deleted characters cannot resurrect from the
    // cache at the next startup (F53). The list endpoint returns every
    // character in the realm regardless of league, so reconciliation is
    // realm-wide, and an empty list deletes every row for the realm.
    spdlog::debug("CharacterRepo: reconciling character list: realm='{}', size={}",
                  realm,
                  characters.size());

    QString sql{"DELETE FROM characters WHERE realm = ?"};
    if (!characters.empty()) {
        sql += " AND id NOT IN (" + ds::placeholders(qsizetype(characters.size())) + ")";
    }

    QSqlQuery q(m_db);
    if (!q.prepare(sql)) {
        spdlog::error("CharacterRepo: prepare() failed: {}", q.lastError().text());
        return false;
    }

    q.addBindValue(realm);
    for (const auto &character : characters) {
        q.addBindValue(character.id);
    }

    if (!q.exec()) {
        ds::logQueryError("CharacterRepo::reconcileCharacterList()", q);
        return false;
    }
    if (q.numRowsAffected() > 0) {
        spdlog::debug("CharacterRepo: deleted {} rows absent from the fresh character list",
                      q.numRowsAffected());
    }
    return true;
}

std::optional<poe::Character> CharacterRepo::getCharacter(const QString &name, const QString &realm)
{
    spdlog::debug("CharacterRepo: getting character: name='{}', realm='{}'", name, realm);

    QSqlQuery q(m_db);

    if (!q.prepare("SELECT json_data, json_version"
                   " FROM characters WHERE name = :name AND realm = :realm")) {
        ds::logQueryError("CharacterRepo::getCharacter()", q);
        return std::nullopt;
    }

    q.bindValue(":name", name);
    q.bindValue(":realm", realm);

    if (!q.exec()) {
        ds::logQueryError("CharacterRepo::getCharacter()", q);
        return std::nullopt;
    }

    if (q.size() > 1) {
        spdlog::error("CharacterRepo: multiple characters found: name='{}', realm='{}'",
                      name,
                      realm);
        return std::nullopt;
    }

    if (!q.next()) {
        spdlog::error("CharacterRepo: character not found: name='{}', realm='{}'", name, realm);
        return std::nullopt;
    }

    if (q.isNull(0)) {
        spdlog::debug("CharacterRepo: character has not been fetched: name='{}', realm='{}'",
                      name,
                      realm);
        return std::nullopt;
    }

    // A blob written by a different payload version cannot be trusted to
    // parse, or to mean the same thing if it does, so it is treated exactly
    // like a character that was never fetched: the caller refetches it. The
    // comparison is deliberately '!=' rather than '<' so a blob from a newer
    // Acquisition is refetched after a downgrade instead of being misparsed.
    if (q.isNull(1) || (q.value(1).toInt() != json::PAYLOAD_VERSION)) {
        spdlog::debug("CharacterRepo: character json is not payload version {}: name='{}',"
                      " realm='{}'",
                      json::PAYLOAD_VERSION,
                      name,
                      realm);
        return std::nullopt;
    }

    const auto json = q.value(0).toByteArray();
    return json::readCharacter(json);
}

std::vector<poe::Character> CharacterRepo::getCharacterList(const QString &realm,
                                                            const std::optional<QString> league)
{
    if (league) {
        spdlog::debug("CharacterRepo: getting character list for realm='{}', league='{}'",
                      realm,
                      *league);
    } else {
        spdlog::debug("CharacterRepo: getting character list for realm='{}'", realm);
    }

    QString sql{"SELECT id, name, realm, league FROM characters WHERE realm = :realm"};
    if (league) {
        sql += " AND league = :league";
    }

    QSqlQuery q(m_db);

    if (!q.prepare(sql)) {
        ds::logQueryError("CharacterRepo::getCharacterList()", q);
        return {};
    }

    q.bindValue(":realm", realm);
    if (league) {
        q.bindValue(":league", *league);
    }

    if (!q.exec()) {
        ds::logQueryError("CharacterRepo::getCharacterList()", q);
        return {};
    }

    std::vector<poe::Character> characters;

    while (q.next()) {
        poe::Character character;
        character.id = q.value("id").toString();
        character.name = q.value("name").toString();
        character.realm = q.value("realm").toString();
        if (!q.isNull("league")) {
            character.league = q.value("league").toString();
        }
        characters.push_back(character);
    }

    spdlog::debug("CharacterRepo: returning {} characters", characters.size());
    return characters;
}
