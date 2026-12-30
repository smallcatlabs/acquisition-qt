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

// listed_at is when the character was last in a character list that was
// stored. The application writes it and does not read it.
//
// class, level, current, ruthless, expired and deleted are what the
// character list said of the character besides its name (#985), written with
// the list and with nothing else: a character's own reply leaves them as
// they are. They are NULL in a row that a version before schema 6 stored,
// until the list is stored again. The step to schema 6 adds them in this
// order (UserStore::migrate), which is why they come last.
constexpr const char *CREATE_CHARACTER_TABLE{R"(
CREATE TABLE IF NOT EXISTS characters (
    id              TEXT PRIMARY KEY,
    name            TEXT NOT NULL,
    realm           TEXT NOT NULL,
    league          TEXT,
    listed_at       TEXT NOT NULL,
    json_fetched_at TEXT,
    json_data       TEXT,
    json_version    INTEGER,
    class           TEXT,
    level           INTEGER,
    current         INTEGER CHECK (current IN (0,1)),
    ruthless        INTEGER CHECK (ruthless IN (0,1)),
    expired         INTEGER CHECK (expired IN (0,1)),
    deleted         INTEGER CHECK (deleted IN (0,1))
)
)"};

constexpr const char *UPSERT_CHARACTER_ENTRY{R"(
INSERT INTO characters (
    id, name, realm, league, listed_at,
    class, level, current, ruthless, expired, deleted
) VALUES (
    :id, :name, :realm, :league, :listed_at,
    :class, :level, :current, :ruthless, :expired, :deleted
)
ON CONFLICT(id) DO UPDATE SET
    name            = excluded.name,
    realm           = excluded.realm,
    league          = excluded.league,
    listed_at       = excluded.listed_at,
    class           = excluded.class,
    level           = excluded.level,
    current         = excluded.current,
    ruthless        = excluded.ruthless,
    expired         = excluded.expired,
    deleted         = excluded.deleted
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

CharacterRepo::CharacterRepo(QSqlDatabase &db)
    : m_db(db)
{}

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

    const QDateTime json_fetched_at = ds::timestamp();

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

    QSqlQuery q(m_db);
    if (!q.prepare(UPSERT_CHARACTER_ENTRY)) {
        spdlog::error("CharacterRepo: prepare() failed: {}", q.lastError().text());
        return false;
    }

    for (const auto &character : characters) {
        q.bindValue(":id", character.id);
        q.bindValue(":name", character.name);
        q.bindValue(":realm", character.realm);
        q.bindValue(":league", ds::optionalAsNull(character.league));
        q.bindValue(":listed_at", listed_at);
        q.bindValue(":class", character.class_);
        q.bindValue(":level", character.level);
        q.bindValue(":current", character.current);
        q.bindValue(":ruthless", character.ruthless);
        q.bindValue(":expired", character.expired);
        q.bindValue(":deleted", character.deleted);

        if (!q.exec()) {
            ds::logQueryError("CharacterRepo::saveCharacterList()", q);
            return false;
        }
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

CharacterRepo::CharacterRead CharacterRepo::getCharacter(const QString &id)
{
    spdlog::debug("CharacterRepo: getting character: id='{}'", id);

    QSqlQuery q(m_db);

    if (!q.prepare("SELECT json_data, json_version, name FROM characters WHERE id = :id")) {
        return std::unexpected(ds::queryFailure("CharacterRepo::getCharacter()", q));
    }

    q.bindValue(":id", id);

    if (!q.exec()) {
        return std::unexpected(ds::queryFailure("CharacterRepo::getCharacter()", q));
    }

    if (!q.next()) {
        if (q.lastError().isValid()) {
            return std::unexpected(ds::queryFailure("CharacterRepo::getCharacter()", q));
        }
        spdlog::error("CharacterRepo: character not found: id='{}'", id);
        return std::nullopt;
    }

    if (q.isNull(0)) {
        spdlog::debug("CharacterRepo: character has not been fetched: id='{}'", id);
        return std::nullopt;
    }

    // As for a stash tab; see StashRepo::getStash().
    const auto warnNotLoaded = [&] {
        spdlog::warn("The cached items of character '{}' cannot be read by this version and were"
                     " not loaded; refresh the character to load them again (id='{}')",
                     q.value(2).toString(),
                     id);
    };

    // A blob written by a different payload version cannot be trusted to
    // parse, or to mean the same thing if it does, so it is treated exactly
    // like a character that was never fetched: the caller refetches it. The
    // comparison is deliberately '!=' rather than '<' so a blob from a newer
    // Acquisition is refetched after a downgrade instead of being misparsed.
    if (q.isNull(1) || (q.value(1).toInt() != json::PAYLOAD_VERSION)) {
        spdlog::debug("CharacterRepo: character json is not payload version {}: id='{}'",
                      json::PAYLOAD_VERSION,
                      id);
        warnNotLoaded();
        return std::nullopt;
    }

    // A blob that does not parse is nothing cached too; see
    // StashRepo::getStash().
    auto character = json::readCharacter(q.value(0).toByteArray());
    if (!character) {
        warnNotLoaded();
    }
    return character;
}

CharacterRepo::FetchTimesRead CharacterRepo::getFetchTimes(const QString &realm)
{
    spdlog::debug("CharacterRepo: getting fetch times for realm='{}'", realm);

    QSqlQuery q(m_db);

    if (!q.prepare("SELECT id, json_fetched_at"
                   " FROM characters"
                   " WHERE realm = :realm AND json_fetched_at IS NOT NULL")) {
        return std::unexpected(ds::queryFailure("CharacterRepo::getFetchTimes()", q));
    }

    q.bindValue(":realm", realm);

    if (!q.exec()) {
        return std::unexpected(ds::queryFailure("CharacterRepo::getFetchTimes()", q));
    }

    std::unordered_map<QString, QDateTime> times;
    while (q.next()) {
        const QDateTime fetched_at = ds::readTimestamp(q.value(1));
        if (fetched_at.isValid()) {
            times.emplace(q.value(0).toString(), fetched_at);
        }
    }
    // A row that fails to step ends the loop like the last row does.
    if (q.lastError().isValid()) {
        return std::unexpected(ds::queryFailure("CharacterRepo::getFetchTimes()", q));
    }
    return times;
}

CharacterRepo::CharacterListRead CharacterRepo::getCharacterList(const QString &realm,
                                                                 const std::optional<QString> league)
{
    if (league) {
        spdlog::debug("CharacterRepo: getting character list for realm='{}', league='{}'",
                      realm,
                      *league);
    } else {
        spdlog::debug("CharacterRepo: getting character list for realm='{}'", realm);
    }

    QString sql{"SELECT id, name, realm, league, class, level, current, ruthless, expired, deleted"
                " FROM characters WHERE realm = :realm"};
    if (league) {
        sql += " AND league = :league";
    }

    QSqlQuery q(m_db);

    if (!q.prepare(sql)) {
        return std::unexpected(ds::queryFailure("CharacterRepo::getCharacterList()", q));
    }

    q.bindValue(":realm", realm);
    if (league) {
        q.bindValue(":league", *league);
    }

    if (!q.exec()) {
        return std::unexpected(ds::queryFailure("CharacterRepo::getCharacterList()", q));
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
        // NULL, in a row no list was stored for since schema 6, reads as no
        // class, no level and no flag.
        character.class_ = q.value("class").toString();
        character.level = q.value("level").toUInt();
        character.current = q.value("current").toBool();
        character.ruthless = q.value("ruthless").toBool();
        character.expired = q.value("expired").toBool();
        character.deleted = q.value("deleted").toBool();
        characters.push_back(character);
    }
    // A row that fails to step ends the loop like the last row does.
    if (q.lastError().isValid()) {
        return std::unexpected(ds::queryFailure("CharacterRepo::getCharacterList()", q));
    }

    spdlog::debug("CharacterRepo: returning {} characters", characters.size());
    return characters;
}
