// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "util/databackup.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QStringList>

#include <algorithm>
#include <array>
#include <filesystem>
#include <optional>
#include <system_error>
#include <utility>
#include <vector>

#include "util/spdlog_qt.h" // IWYU pragma: keep

namespace {

    // Where a backup is made before it takes its name. No backup's name can
    // be this one: those all begin "data-backup-".
    constexpr const char *kStagingName = "data-backup.unfinished";

    // Written into the staging folder before anything else, so that a
    // staging folder left by a start that ended is known as Acquisition's.
    // The files are copied into the subfolder beside it, so no file of the
    // data folder can have the marker's name in the same folder.
    constexpr const char *kMarkerName = ".acquisition-unfinished-backup";
    constexpr const char *kMarkerText = "An unfinished backup of Acquisition's data folder. "
                                        "Acquisition removes this folder at its next start.\n";
    constexpr const char *kFilesName = "files";

    // Whether something is at `path`: an entry of any kind, a link that
    // leads nowhere included.
    bool taken(const QString &path)
    {
        const QFileInfo info(path);
        return info.exists() || info.isSymLink();
    }

    // Whether `info` is a link, or a Windows junction (which is no link to
    // QFileInfo): what is behind one is not the staging folder's.
    bool isLink(const QFileInfo &info)
    {
        return info.isSymLink() || info.isJunction();
    }

    // The entries of the folder `path`, in one traversal that reports a
    // read that fails, where a listing would give a short or empty list.
    std::optional<std::vector<std::filesystem::path>> listFolder(const QString &path,
                                                                 QString &failure)
    {
        std::vector<std::filesystem::path> entries;
        std::error_code error;
        for (std::filesystem::directory_iterator it(QFileInfo(path).filesystemFilePath(), error),
             end;
             !error && (it != end);
             it.increment(error)) {
            entries.push_back(it->path());
        }
        if (error) {
            failure = QString("could not read the folder '%1': %2")
                          .arg(path, QString::fromLocal8Bit(error.message()));
            return std::nullopt;
        }
        return entries;
    }

    // The marker is a file of its name whose content is the start of its
    // text, the whole text or none of it included: a start that ended while
    // it wrote the marker leaves it empty or cut short, and that folder is
    // Acquisition's all the same. A file of that name with other content is
    // not the marker.
    bool holdsMarker(const QDir &staging)
    {
        const QByteArray text(kMarkerText);
        const QFileInfo info(staging.filePath(kMarkerName));
        if (!info.isFile() || isLink(info)) {
            return false;
        }
        QFile marker(info.filePath());
        if (!marker.open(QIODevice::ReadOnly)) {
            return false;
        }
        const QByteArray content = marker.read(text.size() + 1);
        return (marker.error() == QFileDevice::NoError) && text.startsWith(content);
    }

    bool writeMarker(const QDir &staging)
    {
        const QByteArray text(kMarkerText);
        QFile marker(staging.filePath(kMarkerName));
        return marker.open(QIODevice::NewOnly) && (marker.write(text) == text.size())
               && marker.flush();
    }

    // Removes the folder `path`, which holds copies of files: each copy as
    // itself, then the folder. Every entry is looked at before any is
    // removed, and a folder among them, or a listing that fails, stops it
    // with nothing removed. Nothing is removed as a tree and no link or
    // junction is followed, so what a link among the copies leads to
    // stays. Gives what stopped it, or nothing once the folder is removed.
    std::optional<QString> removeFolderOfCopies(const QString &path)
    {
        namespace fs = std::filesystem;
        QString failure;
        const auto copies = listFolder(path, failure);
        if (!copies) {
            return failure;
        }
        for (const fs::path &copy : *copies) {
            std::error_code error;
            const fs::file_type type = fs::symlink_status(copy, error).type();
            if (error) {
                return QString("could not read what '%1' is: %2")
                    .arg(QFileInfo(copy).filePath(), QString::fromLocal8Bit(error.message()));
            }
            if (type == fs::file_type::directory) {
                return QString("'%1' is a folder, which Acquisition does not put there")
                    .arg(QFileInfo(copy).filePath());
            }
        }
        for (const fs::path &copy : *copies) {
            std::error_code error;
            if (!fs::remove(copy, error) || error) {
                return QString("could not remove '%1': %2")
                    .arg(QFileInfo(copy).filePath(), QString::fromLocal8Bit(error.message()));
            }
        }
        if (!QDir().rmdir(path)) {
            return QString("could not remove the folder '%1'").arg(path);
        }
        return std::nullopt;
    }

    // Removes a staging folder, and only what Acquisition puts in one: the
    // marker, and 'files' holding copies, which are files. Everything is
    // looked at before anything is removed: anything else in it (a folder
    // among the copies, another entry beside the marker, a 'files' that is
    // no folder), a link or a junction at the folder or as 'files', or a
    // folder that cannot be read stops the removal with nothing removed.
    // Then the copies go, then 'files', then the marker, then the folder;
    // a step that fails stops it before the marker. Nothing is removed as a
    // tree and no link or junction is followed: each entry is removed as
    // itself, so what a link leads to stays. The folder stays Acquisition's
    // until it is gone. Gives what stopped it, or nothing once it is
    // removed.
    std::optional<QString> removeStaging(const QString &path)
    {
        namespace fs = std::filesystem;
        const QDir staging(path);
        if (isLink(QFileInfo(path))) {
            return QString("'%1' is a link").arg(path);
        }
        const QString files_path = staging.filePath(kFilesName);
        const QFileInfo files_info(files_path);
        if (isLink(files_info) || (taken(files_path) && !files_info.isDir())) {
            return QString("'%1' is not a folder Acquisition made").arg(files_path);
        }
        QString failure;
        const auto entries = listFolder(path, failure);
        if (!entries) {
            return failure;
        }
        for (const fs::path &entry : *entries) {
            const QString name = QFileInfo(entry).fileName();
            if ((name != kMarkerName) && (name != kFilesName)) {
                return QString("'%1' is not anything Acquisition puts there")
                    .arg(QFileInfo(entry).filePath());
            }
        }
        // The copies are looked at next, and are the first to go.
        if (files_info.isDir()) {
            if (const auto stopped = removeFolderOfCopies(files_path)) {
                return stopped;
            }
        }
        const QString marker = staging.filePath(kMarkerName);
        if (taken(marker) && !QFile::remove(marker)) {
            return QString("could not remove '%1'").arg(marker);
        }
        if (!QDir().rmdir(path)) {
            return QString("could not remove the folder '%1'").arg(path);
        }
        return std::nullopt;
    }

    // How many backups are kept: one that has this many newer than it is
    // removed (#292).
    constexpr int kBackupsKept = 3;

    // A backup's name begins with this, and then names the version whose
    // data it holds.
    constexpr const char *kBackupPrefix = "data-backup-";

    // A backup that is being removed takes this in place of kBackupPrefix,
    // in one step, before any of it is removed: so removing a backup
    // leaves no part of one under a backup's name, and a folder under this
    // name is on its way out, however much of it is left. No backup's name
    // can begin so: those all begin "data-backup-".
    constexpr const char *kLeavingPrefix = "data-backup.removed-";

    // A version as a backup's name carries it, as numbers that compare in
    // the order Acquisition's versions are released in: major, minor,
    // patch, then the stage (a "-dev" build, an alpha, a beta, a release
    // candidate, the release) and the stage's number. That is the order of
    // semantic versioning but for "-dev", which is the first build of a
    // version here (RELEASE.md) and would sort after its betas there.
    using BackupVersion = std::array<qulonglong, 5>;

    // What the name of a backup says.
    struct BackupName
    {
        BackupVersion version;
        // Whether it is the name of a backup on its way out (kLeavingPrefix).
        bool leaving;
    };

    // Reads the name of a backup, or gives nothing when `name` is not
    // exactly a name Acquisition gives one: "data-backup-", a version it
    // gives itself (1.2.3, or 1.2.3 with "-dev", "-alpha.N", "-beta.N" or
    // "-rc.N"), and then the "-1" to "-20" a name already taken adds; or
    // the same with kLeavingPrefix. A backup does not hold what made it, so
    // the name is all that tells one from a folder a user keeps beside it,
    // and it is read strictly: "data-backup-1.2.3-keep" is a version to
    // semantic versioning, and is no backup's name here. Nor is
    // "data-backup-UNKNOWN-VERSION", which Acquisition does give: it
    // carries no version to place it by.
    std::optional<BackupName> readBackupName(const QString &name)
    {
        // The whole name and nothing after it, a line break included.
        static const QRegularExpression pattern(QRegularExpression::anchoredPattern(
            "data-backup(?<leaving>\\.removed)?-"
            "(?<major>0|[1-9][0-9]*)\\.(?<minor>0|[1-9][0-9]*)\\.(?<patch>0|[1-9][0-9]*)"
            "(?:-(?:(?<dev>dev)|(?<stage>alpha|beta|rc)\\.(?<number>0|[1-9][0-9]*)))?"
            "(?:-(?:[1-9]|1[0-9]|20))?"));
        const QRegularExpressionMatch match = pattern.match(name);
        if (!match.hasMatch()) {
            return std::nullopt;
        }
        // The stages in the order they are released in; the release, which
        // names none, comes after them all.
        static const QStringList stages{"dev", "alpha", "beta", "rc"};
        const QString stage = match.hasCaptured(u"dev") ? QString("dev") : match.captured(u"stage");
        const qsizetype rank = stage.isEmpty() ? stages.size() : stages.indexOf(stage);
        BackupName read{{0, 0, 0, qulonglong(rank), 0}, match.hasCaptured(u"leaving")};
        // Where each number of the name goes. One too large to hold is no
        // version of Acquisition's.
        const std::array<std::pair<QStringView, size_t>, 4> numbers{
            {{u"major", 0}, {u"minor", 1}, {u"patch", 2}, {u"number", 4}}};
        for (const auto &[group, index] : numbers) {
            if (match.hasCaptured(group)) {
                bool ok = false;
                read.version[index] = match.captured(group).toULongLong(&ok);
                if (!ok) {
                    return std::nullopt;
                }
            }
        }
        return read;
    }

    // A backup found beside the data folder.
    struct Backup
    {
        QString name;
        BackupVersion version;
        // When its folder was last written, which is when it was made:
        // nothing is written into a backup again.
        std::filesystem::file_time_type written;
        // Whether it is the backup this start made.
        bool just_made;
    };

    // Whether `a` is newer than `b`: it was made later, and is not of an
    // earlier version. Both must hold. By the date alone a copy of the data
    // directory, which gives folders the date of the copy, would make old
    // backups the newest; by the version alone the backup made before the
    // latest upgrade would count for less than those of later versions a
    // user went back from. The backup just made is later than any other
    // because it was just made, whatever the clock said then or says now,
    // and backups of one date are neither newer than the other.
    bool newer(const Backup &a, const Backup &b)
    {
        const bool later = a.just_made || (!b.just_made && (a.written > b.written));
        return later && (a.version >= b.version);
    }

    // Reads into `backup` when the folder at `path`, which has a backup's
    // name, was made; or gives why it is not a backup Acquisition made. A
    // backup is a folder, itself and no link or junction to one, that holds
    // files and nothing else, as every version that made backups left them:
    // one that holds a folder or a link is not as Acquisition made it, and
    // one that holds nothing is a backup of nothing.
    std::optional<QString> readBackup(const QString &path, Backup &backup)
    {
        namespace fs = std::filesystem;
        const QFileInfo info(path);
        std::error_code error;
        const fs::file_type type = fs::symlink_status(info.filesystemFilePath(), error).type();
        if (error) {
            return QString("could not read what it is: %1")
                .arg(QString::fromLocal8Bit(error.message()));
        }
        if ((type != fs::file_type::directory) || isLink(info)) {
            return QString("it is not a folder");
        }
        QString failure;
        const auto entries = listFolder(path, failure);
        if (!entries) {
            return failure;
        }
        if (entries->empty()) {
            return QString("it holds nothing");
        }
        for (const fs::path &entry : *entries) {
            const fs::file_type held = fs::symlink_status(entry, error).type();
            if (error) {
                return QString("could not read what '%1' is: %2")
                    .arg(QFileInfo(entry).filePath(), QString::fromLocal8Bit(error.message()));
            }
            if (held != fs::file_type::regular) {
                return QString("it holds '%1', which is not a file").arg(QFileInfo(entry).fileName());
            }
        }
        backup.written = fs::last_write_time(info.filesystemFilePath(), error);
        if (error) {
            return QString("could not read when it was made: %1")
                .arg(QString::fromLocal8Bit(error.message()));
        }
        return std::nullopt;
    }

    // Removes what is at `path`, the name of a backup on its way out: a
    // folder, itself and no link or junction, and the copies it holds
    // (removeFolderOfCopies). Gives what stopped it, or nothing once it is
    // removed.
    std::optional<QString> removeLeavingBackup(const QString &path)
    {
        const QFileInfo info(path);
        if (isLink(info) || !info.isDir()) {
            return QString("it is not a folder");
        }
        return removeFolderOfCopies(path);
    }

    // Removes the backups in `base` that have kBackupsKept newer than them
    // (see newer()), so the newest are kept. Called once a backup has been
    // made whole and has its name, `made_name`, and from nowhere else.
    //
    // Only a backup Acquisition made is counted or removed: an entry of
    // `base` whose name is exactly a backup's with a version
    // (readBackupName) and which is a folder of files (readBackup).
    // Anything else is left as it is and counts for nothing.
    //
    // A backup is first renamed, beside itself, from kBackupPrefix to
    // kLeavingPrefix, and then removed: each file as itself, then the
    // folder. So it leaves its name whole; a start that ends partway, or a
    // file that cannot be removed, leaves it under the name of a backup on
    // its way out, and the next call removes what is left before it looks
    // for older backups. Nothing outside `base` is reached: a name is an
    // entry of `base`, nothing is removed as a tree, and no link is
    // followed. What is not removed is named in the log, and stops nothing.
    void removeOlderBackups(const QDir &base, const QString &made_name)
    {
        QString failure;
        const auto entries = listFolder(base.path(), failure);
        if (!entries) {
            spdlog::warn("Application: no older backup is removed: {}", failure);
            return;
        }
        std::vector<Backup> backups;
        QStringList leaving;
        for (const std::filesystem::path &entry : *entries) {
            const QString name = QFileInfo(entry).fileName();
            const QString path = base.filePath(name);
            const auto read = readBackupName(name);
            if (!read) {
                if (name.startsWith(kBackupPrefix) || name.startsWith(kLeavingPrefix)) {
                    spdlog::debug("Application: '{}' is left as it is: its name is not a "
                                  "backup's with a version",
                                  path);
                }
            } else if (read->leaving) {
                leaving << name;
            } else {
                Backup backup{name, read->version, {}, name == made_name};
                if (const auto why = readBackup(path, backup)) {
                    spdlog::info("Application: '{}' is left as it is, and is not counted as a "
                                 "backup: {}",
                                 path,
                                 *why);
                } else {
                    backups.push_back(backup);
                }
            }
        }

        leaving.sort();
        for (const QString &name : leaving) {
            const QString path = base.filePath(name);
            if (const auto stopped = removeLeavingBackup(path)) {
                spdlog::warn("Application: '{}', what is left of an older backup, is not "
                             "removed: {}",
                             path,
                             *stopped);
            } else {
                spdlog::info("Application: removed '{}', what was left of an older backup", path);
            }
        }

        QStringList older;
        for (const Backup &backup : backups) {
            const auto newer_ones = std::ranges::count_if(backups, [&backup](const Backup &other) {
                return (&other != &backup) && newer(other, backup);
            });
            if (newer_ones >= kBackupsKept) {
                older << backup.name;
            }
        }
        older.sort();
        for (const QString &name : older) {
            const QString path = base.filePath(name);
            const QString leaving_path = base.filePath(
                kLeavingPrefix + name.mid(qsizetype(qstrlen(kBackupPrefix))));
            if (taken(leaving_path)) {
                spdlog::warn("Application: the older backup '{}' is not removed: '{}' is in "
                             "the way",
                             path,
                             leaving_path);
            } else if (!QDir().rename(path, leaving_path)) {
                spdlog::warn("Application: the older backup '{}' is not removed: could not "
                             "rename it to '{}'",
                             path,
                             leaving_path);
            } else if (const auto stopped = removeLeavingBackup(leaving_path)) {
                spdlog::warn("Application: the older backup '{}' is now '{}', and is not "
                             "removed: {}",
                             path,
                             leaving_path,
                             *stopped);
            } else {
                spdlog::info("Application: removed the older backup '{}': {} newer ones are "
                             "kept",
                             path,
                             kBackupsKept);
            }
        }
    }

} // namespace

bool CopyBackupFile(const QString &from, const QString &to)
{
    QFile file(from);
    if (file.copy(to)) {
        return true;
    }
    spdlog::error("Application: could not copy '{}' to '{}': {}", from, to, file.errorString());
    return false;
}

BackupOutcome BackupDataOnNewVersion(const QDir &app_data_dir,
                                     const QString &previous_version,
                                     const QString &current_version,
                                     bool (*copy_file)(const QString &, const QString &))
{
    // Do nothing if the version is current.
    if (previous_version == current_version) {
        spdlog::debug("Application: skipping backup: version is current");
        return BackupNotNeeded{};
    }

    // Every path is resolved once, against the absolute data directory: a
    // relative one (--data-dir profile) would otherwise be resolved against
    // itself again.
    const QDir base{app_data_dir.absolutePath()};
    const QString src_path = base.filePath("data");
    const QString staging_path = base.filePath(kStagingName);
    const QDir src{src_path};
    const QDir staging{staging_path};

    // Whether this attempt made the staging folder; only then does a
    // failure remove it.
    bool staging_made = false;
    const auto failed = [&](const QString &reason) {
        spdlog::error("Application: the data of version '{}' could not be backed up: {}",
                      previous_version,
                      reason);
        if (staging_made) {
            if (const auto stopped = removeStaging(staging_path)) {
                spdlog::error("Application: the unfinished backup '{}' is not removed: {}",
                              staging_path,
                              *stopped);
            }
        }
        return BackupFailed{reason};
    };

    // Do nothing if there is no data directory, and only then: one that
    // cannot be looked up (a folder on its path that may not be searched)
    // is not one that is missing. A link that leads nowhere leads to none.
    std::error_code lookup_error;
    if (!std::filesystem::exists(src.filesystemPath(), lookup_error)) {
        if (lookup_error) {
            return failed(QString("could not look for the folder '%1': %2")
                              .arg(src_path, QString::fromLocal8Bit(lookup_error.message())));
        }
        spdlog::debug("Application: skipping backup: directory does not exist: {}", src_path);
        return BackupNotNeeded{};
    }

    // One traversal decides what the backup holds: each entry is read once,
    // and an open, a step or a status that fails fails the backup, where a
    // listing that broke off would give a short list that looks complete.
    // Nothing is left out for being hidden: a store is opened by its name,
    // hidden or not, whatever the system calls hidden.
    //
    // What Acquisition keeps in the data folder are files: the SQLite
    // databases and the journals SQLite leaves beside them. A file, or a
    // link that leads to one, is copied. Anything else is no data of
    // Acquisition's and cannot be copied as a file: a folder, a link that
    // leads nowhere, a pipe, a socket or a device is left out, and named in
    // the log.
    namespace fs = std::filesystem;
    QStringList files;
    QStringList left_out;
    std::error_code error;
    for (fs::directory_iterator it(src.filesystemPath(), error), end; !error && (it != end);
         it.increment(error)) {
        const QString name = QFileInfo(it->path()).fileName();
        std::error_code status_error;
        const fs::file_type type = it->status(status_error).type();
        if (type == fs::file_type::regular) {
            files << name;
        } else if (type == fs::file_type::directory) {
            left_out << QString("the folder '%1'").arg(src.filePath(name));
        } else if (type == fs::file_type::not_found) {
            left_out << QString("'%1', which leads nowhere").arg(src.filePath(name));
        } else if (status_error) {
            return failed(
                QString("could not read what '%1' is: %2")
                    .arg(src.filePath(name), QString::fromLocal8Bit(status_error.message())));
        } else {
            left_out << QString("'%1', which is not a file").arg(src.filePath(name));
        }
    }
    if (error) {
        return failed(QString("could not read the folder '%1': %2")
                          .arg(src_path, QString::fromLocal8Bit(error.message())));
    }
    if (files.isEmpty() && left_out.isEmpty()) {
        spdlog::debug("Application: skipping backup: directory is empty: {}", src_path);
        return BackupNotNeeded{};
    }
    // In a stable order, whatever order the file system lists them in.
    files.sort();
    left_out.sort();

    // Find a backup directory we can use.
    const QString dst_base = base.filePath(kBackupPrefix + previous_version);
    QString dst_path = dst_base;
    int n{0};
    while (taken(dst_path)) {
        dst_path = dst_base + QString("-%1").arg(++n);
        if (n > 20) {
            spdlog::error("Application: skipping backup: '{}' and its {} numbered copies "
                          "already exist",
                          dst_base,
                          n - 1);
            return BackupNoFreeName{dst_base};
        }
    }

    // What is at the staging folder's name is one of the states the header
    // lists. An empty folder holds nothing to lose, and one that holds the
    // marker is Acquisition's; anything else is not Acquisition's to
    // remove, nor is a link: removing through it would remove what it leads
    // to.
    const QFileInfo found(staging_path);
    const bool folder = found.isDir() && !isLink(found);
    if (folder && QDir().rmdir(staging_path)) {
        spdlog::debug("Application: removed the empty folder '{}'", staging_path);
    } else if (folder && holdsMarker(staging)) {
        spdlog::warn("Application: removing the unfinished backup '{}' an earlier start left",
                     staging_path);
        if (const auto stopped = removeStaging(staging_path)) {
            return failed(QString("the unfinished backup '%1' is not removed: %2")
                              .arg(staging_path, *stopped));
        }
    }
    if (taken(staging_path)) {
        return failed(QString("'%1' is in the way, and is not an unfinished backup of "
                              "Acquisition's; it is left as it is")
                          .arg(staging_path));
    }
    if (!QDir().mkdir(staging_path)) {
        return failed(QString("could not create the folder '%1'").arg(staging_path));
    }
    staging_made = true;
    if (!writeMarker(staging)) {
        return failed(QString("could not write '%1'").arg(staging.filePath(kMarkerName)));
    }
    const QString files_path = staging.filePath(kFilesName);
    if (!QDir().mkdir(files_path)) {
        return failed(QString("could not create the folder '%1'").arg(files_path));
    }
    const QDir copies{files_path};

    spdlog::info("Application: backing up data from version '{}' into '{}'",
                 previous_version,
                 dst_path);

    for (const QString &entry : left_out) {
        spdlog::warn("Application: not backing up {}", entry);
    }
    for (const QString &filename : files) {
        const QString a = src.filePath(filename);
        const QString b = copies.filePath(filename);
        spdlog::debug("Application: backing up {} to {}", a, b);
        if (!copy_file(a, b)) {
            return failed(QString("could not copy '%1' to '%2'").arg(a, b));
        }
    }

    // The backup takes its name only now, complete, and holds only the
    // copies. What is left of the staging folder is the marker, and is
    // removed as any staging folder is; if that fails, the next start
    // finds the marker and removes it.
    if (!QDir().rename(files_path, dst_path)) {
        return failed(QString("could not rename '%1' to '%2'").arg(files_path, dst_path));
    }
    staging_made = false;
    if (const auto stopped = removeStaging(staging_path)) {
        spdlog::warn("Application: the unfinished backup '{}' is not removed: {}",
                     staging_path,
                     *stopped);
    }
    spdlog::info("Your data is backed up into '{}'", dst_path);

    // The one place that knows a backup was made whole: older ones go here,
    // and nowhere else.
    removeOlderBackups(base, QFileInfo(dst_path).fileName());
    return BackupMade{dst_path};
}
