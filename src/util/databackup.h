// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QString>

#include <variant>

class QDir;

// What became of the backup of the 'data' folder. OpenGlobalDataStore
// decides from it whether the version is recorded and whether a session may
// start on the data.

// No backup was needed: the version is current, or there is no 'data'
// folder, or nothing in it.
struct BackupNotNeeded
{};

// The backup was made, complete, at `path`.
struct BackupMade
{
    QString path;
};

// The backup's name, `base`, and its 20 numbered names are all taken: no
// backup was made (#446).
struct BackupNoFreeName
{
    QString base;
};

// The backup could not be made; `reason` says what failed, naming the file
// that could not be copied and where to, or the folder that could not be
// read, made or renamed, or that is in the way. Nothing is left under a
// backup's name.
struct BackupFailed
{
    QString reason;
};

using BackupOutcome = std::variant<BackupNotNeeded, BackupMade, BackupNoFreeName, BackupFailed>;

// Copies the file `from` to `to`, which does not exist yet, and says whether
// it did; a copy that fails is logged with the system's reason.
bool CopyBackupFile(const QString &from, const QString &to);

// Backs up the 'data' folder inside app_data_dir when previous_version, the
// version that last used that data, differs from current_version, into
// 'backups/data-backup-<previous_version>' (BackupsFolder), adding "-1" to
// "-20" when that name is taken. Backups are a convenience (#292): see the
// rule in findings.md, "Standing constraints".
//
// Before choosing the name, the folders directly in app_data_dir whose name
// begins "data-backup-", where earlier versions made the backups, are moved
// into the backups folder. One that cannot be moved stays, and the log says
// so.
//
// The files directly in 'data', hidden or not, are copied into the name
// with ".partial" added, which then takes the name: a folder under a
// backup's name is a complete copy. When a copy fails, the partial folder
// is removed and the backup fails. A partial folder an interrupted start
// left is not reused or removed: the user can see it and delete it.
//
// No 'data' folder, or none with files in it, needs no backup; one that
// cannot be read fails it. Recording current_version afterwards is the
// caller's job (OpenGlobalDataStore). `copy_file` copies each file; only
// tests pass another.
BackupOutcome BackupDataOnNewVersion(const QDir &app_data_dir,
                                     const QString &previous_version,
                                     const QString &current_version,
                                     bool (*copy_file)(const QString &,
                                                       const QString &) = &CopyBackupFile);

// Backups are a convenience (#292; findings.md, "Standing constraints").
// They are kept in one folder, which Acquisition never deletes from, and a
// start that makes one says how much space they use.

// The folder that holds the backups: 'backups' in app_data_dir.
QString BackupsFolder(const QDir &app_data_dir);

// The space the backups use: the sizes of the files in the backups folder,
// at any depth, added up. It is approximate: what cannot be read is left
// out, and no link is followed. None when there is no backups folder.
qint64 BackupsSize(const QDir &app_data_dir);

// A size as the notice writes it, the same in every locale: "512.3 MB".
QString BackupsSizeText(qint64 bytes);
