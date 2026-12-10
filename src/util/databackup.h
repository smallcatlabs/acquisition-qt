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
// 'backups/data-backup-<previous_version>' (BackupsFolder).
//
// Before choosing the name, a start that backs up moves every folder
// directly in app_data_dir whose name begins "data-backup-", where earlier
// versions made the backups, into the backups folder under its own name. A
// folder that cannot be moved, its name being taken there or the rename
// failing, stays where it is and the log says so; that stops nothing.
//
// The backup is made in the staging folder 'data-backup.unfinished', which
// no backup's name can be (those all begin "data-backup-"):
//
//   data-backup.unfinished/
//       .acquisition-unfinished-backup   the marker, written first
//       files/                           the copies
//
// Once every copy succeeded, 'files' is renamed to the backup's name, so a
// backup holds only the copies, and the staging folder is removed. One
// function removes a staging folder, whatever the reason, and only what
// Acquisition puts in one: it looks at everything first, and removes
// nothing if it finds anything else; then each copy in 'files' as itself,
// then 'files', then the marker, then the folder. It removes no tree and
// follows no link or junction, and a step that fails stops it before the
// marker. The marker is
// recognised when a file of its name holds the start of its text, the whole
// text or none of it included.
//
// What a start finds at the staging folder's name, and what leaves it:
//   - nothing: no start, or one whose removal finished. The folder is made,
//     the marker written, 'files' made, and the copies made.
//   - an empty folder: a start that ended after making the folder and
//     before creating the marker, or mid-removal after removing the
//     marker. It is removed, and the backup goes on.
//   - a folder that holds the marker and nothing but what Acquisition puts
//     there ('files' holding copies, which are files): a start that ended
//     after creating the marker (while writing it, before 'files'),
//     mid-copy, after the rename and before the removal, or mid-removal
//     before the marker went. It is Acquisition's: it is removed, and the
//     backup goes on.
//   - a folder that holds the marker and anything else (a folder among the
//     copies, another entry beside the marker), or that cannot be read, or
//     whose 'files' is a link: no step of Acquisition's adds that. Nothing
//     in it is removed, the marker stays, and the backup fails, naming what
//     is in the way; the next start finds the same state.
//   - anything else (a file, a link or junction, a folder that is not empty
//     and holds no marker): no start of Acquisition's leaves it. It is left
//     as it is, and the backup fails, naming it.
//
// A name is taken when anything is there, a link that leads nowhere
// included; the search for the backup's name and the staging folder's
// check both say so.
//
// The files of the data folder, hidden or not, and links that lead to files
// are copied; a folder, a link that leads nowhere, a pipe, a socket or a
// device is not, and the log names it. A data folder that cannot be read,
// or whose reading breaks off, fails the backup, and so does one that
// cannot be looked up; only one confirmed missing needs no backup.
// Recording current_version afterwards is the caller's job
// (OpenGlobalDataStore). `copy_file` copies each file; only tests pass
// another.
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
// out, and no link is followed. A folder whose permissions say it cannot be
// read is named in the log; others that fail are not (findings.md, #292).
// None when there is no backups folder.
qint64 BackupsSize(const QDir &app_data_dir);

// A size as the notice writes it, the same in every locale: "512.3 MB".
QString BackupsSizeText(qint64 bytes);
