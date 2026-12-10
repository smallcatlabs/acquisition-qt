// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "util/databackup.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QLocale>

#include <filesystem>
#include <optional>
#include <system_error>
#include <vector>

#include "util/spdlog_qt.h" // IWYU pragma: keep

namespace {

    // The folder in the data directory that holds the backups (#292).
    constexpr const char *kBackupsName = "backups";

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

    // Moves every folder directly in `base` whose name begins
    // "data-backup-", where earlier versions made the backups, into
    // `backups` under its own name (#292). One that cannot be moved stays
    // where it is, and the log says why.
    void moveEarlierBackups(const QDir &base, const QDir &backups)
    {
        const QStringList names = base.entryList({"data-backup-*"},
                                                 QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot);
        for (const QString &name : names) {
            const QString from = base.filePath(name);
            const QString to = backups.filePath(name);
            if (taken(to)) {
                spdlog::warn("Application: the backup '{}' is not moved: '{}' is taken", from, to);
            } else if (!QDir().rename(from, to)) {
                spdlog::warn("Application: the backup '{}' could not be moved to '{}'", from, to);
            } else {
                spdlog::info("Application: moved the backup '{}' to '{}'", from, to);
            }
        }
    }

    bool writeMarker(const QDir &staging)
    {
        const QByteArray text(kMarkerText);
        QFile marker(staging.filePath(kMarkerName));
        return marker.open(QIODevice::NewOnly) && (marker.write(text) == text.size())
               && marker.flush();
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
        std::vector<fs::path> copies;
        if (files_info.isDir()) {
            const auto listed = listFolder(files_path, failure);
            if (!listed) {
                return failure;
            }
            for (const fs::path &copy : *listed) {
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
            copies = *listed;
        }

        for (const fs::path &copy : copies) {
            std::error_code error;
            if (!fs::remove(copy, error) || error) {
                return QString("could not remove '%1': %2")
                    .arg(QFileInfo(copy).filePath(), QString::fromLocal8Bit(error.message()));
            }
        }
        if (files_info.isDir() && !QDir().rmdir(files_path)) {
            return QString("could not remove the folder '%1'").arg(files_path);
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

    // The backups are kept in one folder (#292). Those of earlier versions
    // are moved into it first, so the new one's name is chosen among them.
    const QString backups_path = base.filePath(kBackupsName);
    if (!QDir().mkpath(backups_path)) {
        return failed(QString("could not create the folder '%1'").arg(backups_path));
    }
    const QDir backups{backups_path};
    moveEarlierBackups(base, backups);

    // Find a backup directory we can use.
    const QString dst_base = backups.filePath("data-backup-" + previous_version);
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
    return BackupMade{dst_path};
}

QString BackupsFolder(const QDir &app_data_dir)
{
    return app_data_dir.absoluteFilePath(kBackupsName);
}

qint64 BackupsSize(const QDir &app_data_dir)
{
    // A folder that cannot be read is passed over by the iterator without a
    // word; the log names it, so the total says what it left out. The
    // backups folder itself is one of them.
    const auto unreadable = [](const QFileInfo &folder) {
        if (folder.isDir() && !folder.isReadable()) {
            spdlog::warn("Application: the size of '{}' is not counted: it cannot be read",
                         folder.filePath());
        }
    };
    unreadable(QFileInfo(BackupsFolder(app_data_dir)));
    qint64 bytes = 0;
    QDirIterator it(BackupsFolder(app_data_dir),
                    QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System
                        | QDir::NoSymLinks,
                    QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QFileInfo entry = it.nextFileInfo();
        if (entry.isDir()) {
            unreadable(entry);
        } else {
            bytes += entry.size();
        }
    }
    return bytes;
}

QString BackupsSizeText(qint64 bytes)
{
    return QLocale::c().formattedDataSize(bytes, 1, QLocale::DataSizeSIFormat);
}
