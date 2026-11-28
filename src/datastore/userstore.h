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
    };
    Kind kind;
    // The file, so the user can find it.
    QString path;

    // What the user is told: what happened, what to do, and the file.
    QString message() const;
};

// The per-account database: data/userstore-<account>.db. There is no
// unusable one: open() gives a store that opened, is of this build's schema
// (migrated if it was older) and is ready for reads and writes, or says why
// it could not (#295).
class UserStore : public QObject
{
    Q_OBJECT
public:
    static std::expected<std::unique_ptr<UserStore>, UserStoreError> open(const QDir &dir,
                                                                          const QString &username);
    ~UserStore();

    StashRepo &stashes() { return *m_stashes; }
    CharacterRepo &characters() { return *m_characters; }
    BuyoutRepo &buyouts() { return *m_buyouts; }

private:
    explicit UserStore(const QString &username);

    std::optional<UserStoreError::Kind> openDatabase(const QString &filename);
    std::optional<int> userVersion(QSqlError *error = nullptr);
    std::optional<UserStoreError::Kind> migrate();

    QSqlDatabase m_db;
    std::unique_ptr<StashRepo> m_stashes;
    std::unique_ptr<CharacterRepo> m_characters;
    std::unique_ptr<BuyoutRepo> m_buyouts;
};
