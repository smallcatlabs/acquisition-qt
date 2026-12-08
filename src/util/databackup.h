// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QDateTime>
#include <QString>
#include <QStringList>

#include <expected>
#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <variant>
#include <vector>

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
// Recording current_version afterwards is the caller's job
// (OpenGlobalDataStore). `copy_file` copies each file; only tests pass
// another.
BackupOutcome BackupDataOnNewVersion(const QDir &app_data_dir,
                                     const QString &previous_version,
                                     const QString &current_version,
                                     bool (*copy_file)(const QString &,
                                                       const QString &) = &CopyBackupFile);

// Acquisition removes no backup by itself (#292). It lists them, and moves
// the ones the user chooses in the list to the trash (ui/backupsdialog.h).

// What a backup's folder holds.
struct BackupContents
{
    // The files in it, and their sizes added up. A link is not a file, and
    // none is followed.
    int files{0};
    qint64 bytes{0};
    // The entries in it that are not files: folders, links. Acquisition
    // puts none in a backup, and they are not in `bytes`.
    int others{0};
};

// A backup beside the 'data' folder, as the list shows it. Every fact here
// is read from the folder; none says whether the backup is a complete copy,
// which a backup's folder cannot tell: it holds the copies and nothing else.
struct BackupListing
{
    // The folder's name. It is what TrashBackup takes.
    QString folder;
    // The version whose data the backup holds, when the name is one
    // Acquisition gives with a version in it: "data-backup-", a version as
    // Acquisition's are written (1.2.3, or 1.2.3 with "-dev", "-alpha.N",
    // "-beta.N" or "-rc.N"), and then the "-1" to "-20" of a name that was
    // taken. Empty for any other name: "data-backup-UNKNOWN-VERSION", an
    // old pre-release's, a folder of the user's own.
    QString version;
    // When the folder was last written. That is when the backup was made:
    // nothing is written into one afterwards. Not valid when it could not
    // be read (BackupMadeText).
    QDateTime made;
    // Whether the data Acquisition is using is in this folder, whatever the
    // folder's name: 'data' leads to it or into it, or an entry directly in
    // 'data' does, as after a restore made by linking the folder or one
    // file of it. Or why that could not be told. A folder in use is listed,
    // and said to be so, and is not counted among the backups
    // (BackupsSummary); neither it nor one of which this could not be told
    // can be moved to the trash (BackupRemovable, TrashBackup).
    //
    // 'data' is flat: every store is a file directly in it, opened by its
    // name there, and SQLite's journals lie beside the file a store's name
    // leads to. So the look goes that deep and no deeper: 'data', and each
    // entry directly in it. A second name for a backup's file (a hard link)
    // in 'data' is not looked for: the file keeps its name in 'data'
    // wherever the backup goes.
    std::expected<bool, QString> used_by_data{false};
    // What it holds, or why that could not be read: the folder or one of
    // its entries could not be looked at. Its size is then not known, and
    // no number stands in for it: a sum over part of the entries is not
    // kept.
    std::expected<BackupContents, QString> contents;
};

// The backups in app_data_dir, the newest first by when they were made (and
// by name among those of one date), or why the directory could not be read.
//
// Listed is every folder directly in it, itself and no link or junction,
// whose name begins "data-backup-". The user decides what goes, so a folder
// of the user's own under such a name is listed too, by its name;
// the one exception to the user deciding is a folder the data in use is in.
// Not listed: a file or a link under such a name, the staging folder
// "data-backup.unfinished", and anything else.
//
// A name of that kind under which nothing could be looked at (the directory
// can be listed and not searched) is not known to be a folder, and is not
// left out as if it were known to be none: it is listed as a row with no
// date, `contents` and `used_by_data` both giving the one reason, so its
// size is not known, every sum with it says so, and it cannot be chosen.
//
// So is a name that is not text: on Unix a name may hold bytes that are not
// UTF-8, Qt reads each as U+FFFD, and the name written again is another
// entry's, or no one's. Its `folder` is the name as read, which TrashBackup
// would take for that other entry: the row cannot be chosen, and nothing
// is looked up or moved by a name that did not come back as it was read.
std::expected<std::vector<BackupListing>, QString> ListBackups(const QDir &app_data_dir);

// What the list says of a backup beyond its numbers: that it is in use by
// the data folder, or why that is not known; that it holds no files, that
// it holds what is not a file, or why it could not be read. Empty when
// there is nothing to say; that is not a statement that the backup is
// complete.
QString BackupNote(const BackupListing &backup);

// Whether the list offers `backup` for the trash: only one known not to be
// in use by the data folder. TrashBackup decides the same again, by itself.
bool BackupRemovable(const BackupListing &backup);

// When a backup was made, as its row shows it: "2026-12-07 16:20", or "not
// known" when the folder's date could not be read.
QString BackupMadeText(const BackupListing &backup);

// A size as the list and the notice write it: "37.6 MB".
QString BackupSizeText(qint64 bytes);

// A backup's size as its row shows it: "37.6 MB", or "not known" for one
// whose contents could not be read.
QString BackupSizeText(const BackupListing &backup);

// The sizes of `backups` added up: "512.3 MB". When the size of one of
// them is not known, the sum is of the others and says so: "at least
// 512.3 MB". When none of them is known there is no sum: "size not known",
// not "at least 0 bytes".
QString BackupsSizeText(std::span<const BackupListing> backups);

// "14 backups use 512.3 MB", or "1 backup uses 37.6 MB"; "14 backups use at
// least 512.3 MB" when the size of one of them is not known, and "14 backups
// of a size that is not known" when none is known. A folder in
// use by the data folder is not one of the backups: it is neither counted
// nor added. One of which that is not known is counted as a backup.
QString BackupsSummary(const std::vector<BackupListing> &backups);

// The path above `place`, or `place` itself, that is as deep as `folder`:
// that has as many parts. None when `place` is less deep. Nothing is looked
// up: the parts are counted as the paths are written.
//
// It is how the in-use fact asks whether a place of the data is a backup's
// folder or in it, both with every link followed: if it is, the folder is
// the ancestor of the place at the folder's own depth, so that one path is
// compared with the folder, by what it is (std::filesystem::equivalent: a
// name written in another case, or a share named in another way, is still
// the same folder). Nothing above that depth is asked about. What is there
// is not the folder (but for the case below), and not everything there can
// be asked: of "\\server\share\profile" on Windows the library gives
// "\\server\" as the root, which is no folder, and a comparison with it
// fails, which left the fact not known and an ordinary backup not movable.
//
// Not seen by this: a folder that, with every link followed, still has two
// paths of different depths (one disk mounted twice, a share of this
// computer's own disk). As with the chain of links (TrashBackup), the
// folder is then in the trash and is brought back from it.
std::optional<std::filesystem::path> AncestorAsDeepAs(const std::filesystem::path &place,
                                                      const std::filesystem::path &folder);

// What moves a folder to the trash: given the folder's path, it moves the
// folder there whole, or says why it did not. Then the folder is as it was,
// under its name.
using BackupTrash = std::function<std::expected<void, QString>(const QString &path)>;

// The trash of the system: the Recycle Bin on Windows, the Trash on macOS,
// and elsewhere the trash of the desktop (QFile::moveToTrash). Nothing is
// freed by it: the space a folder uses is free once the user empties the
// trash. It does not take a folder where the system has no trash, or none
// for the disk the folder is on, and then says so.
std::expected<void, QString> MoveToSystemTrash(const QString &path);

// What became of a backup handed to TrashBackup: one of these three. In the
// last two the folder is where it was, as it was, and `reason` says why, in
// words that follow "is not moved to the trash: " (BackupsLeftText); the
// log has that sentence, with the backup's name, as a warning. They are two
// outcomes and not one, because what the user can do differs.

// The trash took it: it is there, whole.
struct BackupTrashed
{};

// It was not handed to the trash, because it is not for moving: it is in
// use by the data folder, or that could not be told, or it is no folder
// the list lists (a name it does not list, or nothing, a file or a link
// under the name by now). It is not for the user to remove by hand either:
// the list, read again, says what it is.
struct BackupRefused
{
    QString reason;
};

// It was handed to the trash, which did not take it. Nothing was deleted in
// the trash's place. The folder is one the user can remove where it is.
struct BackupNotTaken
{
    QString reason;
};

using TrashOutcome = std::variant<BackupTrashed, BackupRefused, BackupNotTaken>;

// A backup that a move left where it was: its folder, and the `reason` of
// its outcome.
struct BackupLeft
{
    QString folder;
    QString reason;
};

// What is said of the backups one move left where they were. It is bounded,
// however many they are: a sentence for each reason, in the order the
// reasons first came, and no more than three of those; the backups of any
// further reasons are counted in one sentence more. A reason of up to three
// backups names them ("The backup 'data-backup-1.2.0' is not moved to the
// trash: <reason>."), one of more gives their number ("12 backups are not
// moved to the trash: <reason>. The log names each one."). For one backup
// it is the sentence the log has.
QStringList BackupsLeftText(std::span<const BackupLeft> left);

// Moves the backup `folder` of app_data_dir, which the user chose in the
// list, to the trash, whole: Acquisition deletes no backup for good (#292).
// Says what became of it (TrashOutcome). `trash` is the system's; a test
// hands in its own.
//
// `folder` must be one ListBackups lists: a name, with no path in it, that
// begins as a backup's does and is a folder, itself and no link. What the
// folder holds does not matter: it goes as it is, a folder or a link in it
// too, and nothing in it is looked at or removed here. A folder in use by
// the data folder (BackupListing::used_by_data) is not moved, and neither
// is one of which that could not be told: this is looked up here, again,
// whatever the list said, which was read before the user chose. Every
// refusal changes nothing, and so does a trash that does not take the
// folder: nothing is deleted in its place.
//
// That guard looks where 'data' and each entry directly in it finally lead,
// and not at every link on the way there, so a store reached through a
// chain of links that passes through a backup is not detected. That is
// accepted (ruled on #292): the folder is then in the trash, and is put
// back from it.
TrashOutcome TrashBackup(const QDir &app_data_dir,
                         const QString &folder,
                         const BackupTrash &trash = &MoveToSystemTrash);
