// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2025 Tom Holz

#pragma once

#include <QDir>
#include <QObject>
#include <QSqlDatabase>
#include <QString>

#include <expected>
#include <memory>
#include <optional>

class QSqlError;

class BuyoutRepo;
class CharacterRepo;
class LeagueSettings;
class SearchRepo;
class SessionIdentity;
class StashRepo;

// Why a user store could not be opened (#295). The session is not started on
// it, and the user is told which of these it was: each asks something else of
// them.
struct UserStoreError
{
    enum class Kind {
        // A newer build wrote the file: its shape is not this build's to read
        // or write (#257). Using that build, or a later one, is the remedy.
        NewerVersion,
        // The file could not be opened, or its version could not be read.
        Unreadable,
        // The file is older than this build, and bringing it up to date
        // failed; the migration rolled back.
        MigrationFailed,
        // The file, or the folder it is in, cannot be written. The user has
        // to give Acquisition permission to change them.
        NotWritable,
        // The file an earlier version kept the league's settings in, which
        // they are copied from, could not be opened or read (#536). It is
        // not taken for an empty one, and it is asked again at the next
        // login.
        OldSettingsUnreadable,
    };
    Kind kind;
    // The file, so the user can find it: the store, or for
    // OldSettingsUnreadable the file of the earlier version.
    QString path;

    // What the user is told: what happened, what to do, and the file.
    QString message() const;
};

// The per-account database: data/userstore-<account>.db. There is no
// unusable one: open() gives a store that opened, is of this build's schema
// (migrated if it was older), has the settings of the session's league
// loaded (copied, the first time, from the file an earlier version kept
// them in) and is ready for reads and writes, or says why it could not
// (#295, #536).
class UserStore : public QObject
{
    Q_OBJECT
public:
    // Opens the store of `scope`'s account in `dir`, for its realm and
    // league.
    static std::expected<std::unique_ptr<UserStore>, UserStoreError> open(
        const QDir &dir, const SessionIdentity &scope);
    ~UserStore();

    StashRepo &stashes() { return *m_stashes; }
    CharacterRepo &characters() { return *m_characters; }
    BuyoutRepo &buyouts() { return *m_buyouts; }
    SearchRepo &searches() { return *m_searches; }
    // The settings of the league the store was opened for.
    LeagueSettings &league() { return *m_league; }

private:
    UserStore(const QDir &dir, const SessionIdentity &scope);

    std::optional<UserStoreError::Kind> openDatabase(const QString &filename);
    std::optional<int> userVersion(QSqlError *error = nullptr);
    // Everything the open changes in the store, in one transaction.
    std::optional<UserStoreError::Kind> migrateAndSetUpLeague();
    // The ladder, inside that transaction; false when a step failed.
    bool migrate(int version);

    QSqlDatabase m_db;
    std::unique_ptr<StashRepo> m_stashes;
    std::unique_ptr<CharacterRepo> m_characters;
    std::unique_ptr<BuyoutRepo> m_buyouts;
    std::unique_ptr<SearchRepo> m_searches;
    std::unique_ptr<LeagueSettings> m_league;
};

// A connection for reading a store the session has opened (the start-up
// cache load, #295), on a thread of its own: read-only by SQLite's flag, so
// it takes no write lock and cannot write. It never migrates or changes the
// journal mode; a store at another version than this build's is not the one
// the session opened, and is Unreadable.
class UserStoreReader
{
public:
    static std::expected<std::unique_ptr<UserStoreReader>, UserStoreError> open(
        const QDir &dir, const QString &username);
    ~UserStoreReader();
    UserStoreReader(const UserStoreReader &) = delete;
    UserStoreReader &operator=(const UserStoreReader &) = delete;

    // The repos' writes fail on this connection; only their reads are used.
    StashRepo &stashes() { return *m_stashes; }
    CharacterRepo &characters() { return *m_characters; }

private:
    explicit UserStoreReader(const QString &username);

    QSqlDatabase m_db;
    std::unique_ptr<StashRepo> m_stashes;
    std::unique_ptr<CharacterRepo> m_characters;
};
