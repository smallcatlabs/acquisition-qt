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

// The backup was made, complete, at `path`, and the backups older than the
// newest three were removed, or are named in the log.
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
// version that last used that data, differs from current_version.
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
//
// The newest three backups are kept (#292). Once the backup has its name,
// and at no other time (not when none was needed, when it failed, or when
// no name was free), each backup that has three newer than it is removed.
//   - A backup is a folder beside 'data', itself and no link or junction,
//     that holds files and nothing else, and whose name is exactly one
//     Acquisition gives with a version in it: "data-backup-", a version
//     as Acquisition's are written (1.2.3, or 1.2.3 with "-dev",
//     "-alpha.N", "-beta.N" or "-rc.N"), and the "-1" to "-20" of a name
//     that was taken. Nothing else is counted or removed: not a folder of
//     any other name ("data-backup-mine", "data-backup-1.2.3-keep"), nor
//     "data-backup-UNKNOWN-VERSION", which has no version to place it by,
//     nor a file or a link under a backup's name, nor a folder under one
//     that holds nothing, or holds a folder or a link.
//   - One backup is newer than another when it was made later and is not
//     of an earlier version; both, so that neither a date a copy of the
//     data directory changed nor the versions a user went back from can
//     alone make a backup old. When a backup was made is when its folder
//     was last written, and the one just made is later than every other
//     whatever its date. Backups of one date are neither newer; versions
//     are in the order they are released in.
//   - A backup is removed in two steps. It is renamed where it is, its
//     "data-backup-" becoming "data-backup.removed-", which no backup's
//     name begins with; then each file in it is removed as itself, and
//     then the folder. So removing a backup leaves no part of one under a
//     backup's name, and a folder under the other name is on its way out,
//     however much of it is left: the next time a backup is made, what is
//     left is removed first. It is removed only if it is a folder, itself and no
//     link, that holds no folder. Nothing outside the folder that holds
//     the backups is reached: no tree is removed and no link followed.
//   - A backup that cannot be removed is named in the log, and stops
//     nothing: not this start, and no later one.
//
// Recording current_version afterwards is the caller's job
// (OpenGlobalDataStore). `copy_file` copies each file; only tests pass
// another.
BackupOutcome BackupDataOnNewVersion(const QDir &app_data_dir,
                                     const QString &previous_version,
                                     const QString &current_version,
                                     bool (*copy_file)(const QString &,
                                                       const QString &) = &CopyBackupFile);
