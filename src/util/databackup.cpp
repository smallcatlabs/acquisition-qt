// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "util/databackup.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLocale>
#include <QRegularExpression>

#include <algorithm>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <iterator>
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

    // Find a backup directory we can use.
    const QString dst_base = base.filePath("data-backup-" + previous_version);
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

namespace {

    // What a backup's name begins with.
    constexpr QLatin1StringView kBackupPrefix{"data-backup-"};

    // Whether `path` is a folder, itself: not a link or a junction to one.
    // Or why that could not be told: a lookup that fails is neither a yes
    // nor a no. Nothing being there is a no, which the library may give
    // with an error code beside it.
    //
    // isLink asks Qt, which says no where its own lookup fails. It is
    // asked only of what the standard library has just called a folder,
    // and only for a junction that library takes for one: where the
    // library tells junctions apart, it has said already that this is none.
    std::expected<bool, QString> isFolderItself(const QString &path)
    {
        namespace fs = std::filesystem;
        const QFileInfo info(path);
        std::error_code error;
        const fs::file_type type = fs::symlink_status(info.filesystemFilePath(), error).type();
        if (type == fs::file_type::not_found) {
            return false;
        }
        if (error) {
            return std::unexpected(QString("could not read what '%1' is: %2")
                                       .arg(path, QString::fromLocal8Bit(error.message())));
        }
        return (type == fs::file_type::directory) && !isLink(info);
    }

    // Whether the name Qt reads for `entry`, which a listing gave, is that
    // entry's name when it is written again. It is not on Unix for a name
    // with bytes that are not UTF-8: Qt reads each as U+FFFD, and that name
    // written again is the name of another entry, or of none. A folder is
    // looked at and moved here by the name Qt has for it (QFile::moveToTrash
    // takes no other), so one whose name does not come back can be neither,
    // and must not be taken for the folder its name reads as.
    bool nameIsText(const std::filesystem::path &entry)
    {
        const QString name = QFileInfo(entry).fileName();
        return QFileInfo(name).filesystemFilePath().native() == entry.filename().native();
    }

    // A place the data in use is at, with every link on the way followed,
    // and the path that leads there: 'data', or an entry directly in it.
    struct DataPlace
    {
        QString from;
        std::filesystem::path at;
    };

    // Where the data in use is: the folder 'data' of `base` leads to, and
    // what each entry directly in that folder leads to when that is
    // somewhere else. That deep and no deeper: every store is a file
    // directly in 'data', opened by its name there, and SQLite keeps its
    // journals beside the file that name leads to. A 'data' that is not
    // there, and a link that leads nowhere, are places of no data. Anything
    // that could not be looked up or followed is given as the reason the
    // places are not known: it is not read as leading nowhere.
    //
    // Only links are followed, and each to where it finally leads, not
    // step by step: a chain of links that passes through a backup on its
    // way elsewhere is not detected, which is accepted because the backup
    // goes to the trash and can be put back (TrashBackup, databackup.h). A
    // second name for a file (a hard link) is not looked for: the file
    // keeps its name in 'data' wherever the backup goes.
    std::expected<std::vector<DataPlace>, QString> placesOfTheData(const QDir &base)
    {
        namespace fs = std::filesystem;
        const auto notKnown = [](const QString &what, const QString &path, std::error_code error) {
            return std::unexpected(QString("could not %1 '%2': %3")
                                       .arg(what, path, QString::fromLocal8Bit(error.message())));
        };
        const QString data_path = base.filePath("data");
        const fs::path data = QFileInfo(data_path).filesystemFilePath();
        std::error_code error;
        if (!fs::exists(data, error)) {
            if (error) {
                return notKnown("look for the folder", data_path, error);
            }
            return std::vector<DataPlace>{};
        }
        const fs::path data_at = fs::canonical(data, error);
        if (error) {
            return notKnown("read where the folder leads,", data_path, error);
        }
        std::vector<DataPlace> places{{data_path, data_at}};
        const bool folder = fs::is_directory(data_at, error);
        if (error) {
            return notKnown("read what is at", data_path, error);
        }
        if (!folder) {
            return places;
        }
        QString failure;
        const auto entries = listFolder(data_path, failure);
        if (!entries) {
            return std::unexpected(failure);
        }
        for (const fs::path &entry : *entries) {
            const QString entry_path = QFileInfo(entry).filePath();
            if (!fs::exists(entry, error)) {
                if (error) {
                    return notKnown("read what is at", entry_path, error);
                }
                continue;
            }
            fs::path at = fs::canonical(entry, error);
            if (error) {
                return notKnown("read where it leads,", entry_path, error);
            }
            // An entry that is no link is in the folder 'data' leads to,
            // under its own name: that place is in the list already.
            if (at != data_at / entry.filename()) {
                places.push_back({entry_path, std::move(at)});
            }
        }
        return places;
    }

    // What leads to the data in the folder `path`: the path of the first of
    // `places` that is that folder or is inside it, or none when no data
    // in use is there. Of each place one path is compared with the folder,
    // the one as deep as the folder is (AncestorAsDeepAs says why that is
    // enough, and why nothing above it is asked about), and by what it is
    // (std::filesystem::equivalent), not by how it is written. The folder's
    // depth is that of where it is, every link followed, as the places'
    // are. A lookup or a comparison that fails, and places that are not
    // known, are given as the reason this is not known.
    std::expected<std::optional<QString>, QString> dataIn(
        const QString &path, const std::expected<std::vector<DataPlace>, QString> &places)
    {
        namespace fs = std::filesystem;
        if (!places) {
            return std::unexpected(places.error());
        }
        std::error_code error;
        const fs::path folder = fs::canonical(QFileInfo(path).filesystemFilePath(), error);
        if (error) {
            return std::unexpected(QString("could not read where '%1' is: %2")
                                       .arg(path, QString::fromLocal8Bit(error.message())));
        }
        for (const DataPlace &place : *places) {
            const auto level = AncestorAsDeepAs(place.at, folder);
            if (!level) {
                continue;
            }
            const bool same = fs::equivalent(*level, folder, error);
            if (error) {
                return std::unexpected(
                    QString("could not tell whether '%1' leads into it: %2")
                        .arg(place.from, QString::fromLocal8Bit(error.message())));
            }
            if (same) {
                return place.from;
            }
        }
        return std::nullopt;
    }

    // The version in a backup's name, when the name is one Acquisition
    // gives with a version in it (databackup.h); empty otherwise.
    QString versionNamed(const QString &folder)
    {
        static const QRegularExpression named(QRegularExpression::anchoredPattern(
            "data-backup-"
            "(?<version>(?:0|[1-9][0-9]*)\\.(?:0|[1-9][0-9]*)\\.(?:0|[1-9][0-9]*)"
            "(?:-(?:dev|(?:alpha|beta|rc)\\.(?:0|[1-9][0-9]*)))?)"
            "(?:-(?:[1-9]|1[0-9]|20))?"));
        return named.match(folder).captured("version");
    }

    // Counts what the folder `path` holds, or says why it could not: the
    // folder could not be read, or one entry could not be looked at. Then
    // no count is given, the part counted so far included. Each entry is
    // looked at as itself, so a link is an entry that is not a file, and
    // what it leads to is not read.
    std::expected<BackupContents, QString> measure(const QString &path)
    {
        namespace fs = std::filesystem;
        QString failure;
        const auto entries = listFolder(path, failure);
        if (!entries) {
            return std::unexpected(failure);
        }
        BackupContents contents;
        for (const fs::path &entry : *entries) {
            std::error_code error;
            const fs::file_type type = fs::symlink_status(entry, error).type();
            if (!error && (type != fs::file_type::regular)) {
                ++contents.others;
                continue;
            }
            const std::uintmax_t size = error ? 0 : fs::file_size(entry, error);
            if (error) {
                return std::unexpected(
                    QString("could not read what '%1' is: %2")
                        .arg(QFileInfo(entry).filePath(), QString::fromLocal8Bit(error.message())));
            }
            ++contents.files;
            contents.bytes += qint64(size);
        }
        return contents;
    }

} // namespace

std::expected<std::vector<BackupListing>, QString> ListBackups(const QDir &app_data_dir)
{
    const QDir base{app_data_dir.absolutePath()};
    QString failure;
    const auto entries = listFolder(base.path(), failure);
    if (!entries) {
        return std::unexpected(failure);
    }
    // Where the data in use is, looked up once for all the rows.
    const auto places = placesOfTheData(base);
    std::vector<BackupListing> backups;
    for (const std::filesystem::path &entry : *entries) {
        const QString name = QFileInfo(entry).fileName();
        if (!name.startsWith(kBackupPrefix)) {
            continue;
        }
        // `path` is written from the name as Qt reads it. Where that is
        // not the entry's name it is another entry's path, or no one's, and
        // nothing is asked of it.
        const QString path = base.filePath(name);
        const auto itself = nameIsText(entry)
                                ? isFolderItself(path)
                                : std::unexpected(
                                      QString("its name is not text (it holds bytes that are not "
                                              "UTF-8), so it cannot be looked at or moved here"));
        if (itself && !*itself) {
            continue;
        }
        BackupListing backup;
        backup.folder = name;
        backup.version = versionNamed(name);
        if (!itself) {
            // What is under the name could not be looked at, or the name
            // is not one it can be looked at by. It may be a backup, so it
            // is listed, with nothing known of it: no date, no size, and
            // not whether the data is in it. One reason stands behind both
            // of those, and the row cannot be chosen (BackupRemovable).
            backup.used_by_data = std::unexpected(itself.error());
            backup.contents = std::unexpected(itself.error());
            backups.push_back(std::move(backup));
            continue;
        }
        // No date where Qt could not read one: BackupMadeText says so.
        backup.made = QFileInfo(path).lastModified();
        if (const auto through = dataIn(path, places)) {
            backup.used_by_data = through->has_value();
        } else {
            backup.used_by_data = std::unexpected(through.error());
        }
        backup.contents = measure(path);
        backups.push_back(std::move(backup));
    }
    // A date that is not known is no date: those rows come last, by name.
    std::ranges::sort(backups, [](const BackupListing &a, const BackupListing &b) {
        return (a.made != b.made) ? (a.made > b.made) : (a.folder < b.folder);
    });
    return backups;
}

QString BackupNote(const BackupListing &backup)
{
    QStringList notes;
    // A folder that could not be looked at has one reason for everything
    // that is not known of it, and the reason is said once, as why it could
    // not be read.
    const bool unseen = !backup.used_by_data && !backup.contents
                        && (backup.used_by_data.error() == backup.contents.error());
    if (!backup.used_by_data) {
        if (!unseen) {
            notes << "not known whether in use by the data folder: " + backup.used_by_data.error();
        }
    } else if (*backup.used_by_data) {
        notes << "in use by the data folder";
    }
    if (!backup.contents) {
        notes << backup.contents.error();
    } else if (backup.contents->others == 1) {
        notes << "holds 1 entry that is not a file";
    } else if (backup.contents->others > 1) {
        notes << QString("holds %1 entries that are not files").arg(backup.contents->others);
    } else if (backup.contents->files == 0) {
        notes << "holds no files";
    }
    return notes.join("; ");
}

bool BackupRemovable(const BackupListing &backup)
{
    return backup.used_by_data && !*backup.used_by_data;
}

QString BackupMadeText(const BackupListing &backup)
{
    return backup.made.isValid() ? backup.made.toString("yyyy-MM-dd HH:mm") : QString("not known");
}

QString BackupSizeText(qint64 bytes)
{
    return QLocale::c().formattedDataSize(bytes, 1, QLocale::DataSizeTraditionalFormat);
}

QString BackupSizeText(const BackupListing &backup)
{
    return backup.contents ? BackupSizeText(backup.contents->bytes) : QString("not known");
}

namespace {

    // The sizes of backups added up: the sum of those that are known, and
    // how many are known and are not. The sum is the whole sum when all are
    // known, a lower bound when some are, and nothing when none is.
    struct SizeSum
    {
        qint64 bytes{0};
        int known{0};
        int not_known{0};

        bool whole() const { return not_known == 0; }
        bool nothing() const { return (known == 0) && (not_known > 0); }
    };

    SizeSum sumOf(std::span<const BackupListing> backups)
    {
        SizeSum sum;
        for (const BackupListing &backup : backups) {
            if (backup.contents) {
                sum.bytes += backup.contents->bytes;
                ++sum.known;
            } else {
                ++sum.not_known;
            }
        }
        return sum;
    }

} // namespace

QString BackupsSizeText(std::span<const BackupListing> backups)
{
    const SizeSum sum = sumOf(backups);
    if (sum.whole()) {
        return BackupSizeText(sum.bytes);
    }
    return sum.nothing() ? QString("size not known") : "at least " + BackupSizeText(sum.bytes);
}

QString BackupsSummary(const std::vector<BackupListing> &backups)
{
    std::vector<BackupListing> counted;
    std::ranges::copy_if(backups, std::back_inserter(counted), [](const BackupListing &backup) {
        return !backup.used_by_data || !*backup.used_by_data;
    });
    if (sumOf(counted).nothing()) {
        return QString(counted.size() == 1 ? "%1 backup of a size that is not known"
                                           : "%1 backups of a size that is not known")
            .arg(counted.size());
    }
    return QString(counted.size() == 1 ? "%1 backup uses %2" : "%1 backups use %2")
        .arg(counted.size())
        .arg(BackupsSizeText(counted));
}

std::optional<std::filesystem::path> AncestorAsDeepAs(const std::filesystem::path &place,
                                                      const std::filesystem::path &folder)
{
    auto above = std::distance(place.begin(), place.end())
                 - std::distance(folder.begin(), folder.end());
    if (above < 0) {
        return std::nullopt;
    }
    std::filesystem::path up = place;
    for (; above > 0; --above) {
        up = up.parent_path();
    }
    return up;
}

std::expected<void, QString> MoveToSystemTrash(const QString &path)
{
    if (!QFile::supportsMoveToTrash()) {
        return std::unexpected(QString("this system has no trash that Acquisition can use"));
    }
    QFile folder(path);
    if (!folder.moveToTrash()) {
        return std::unexpected(
            QString("the system did not take it into its trash (%1)").arg(folder.errorString()));
    }
    return {};
}

QStringList BackupsLeftText(std::span<const BackupLeft> left)
{
    // How many backups of one reason are named, and how many reasons are
    // said, before a number stands for them.
    constexpr qsizetype named = 3;
    constexpr size_t reasons_said = 3;

    // The reasons in the order they first came, each with its backups.
    struct Reason
    {
        QString reason;
        QStringList folders;
    };
    std::vector<Reason> reasons;
    for (const BackupLeft &backup : left) {
        auto known = std::ranges::find(reasons, backup.reason, &Reason::reason);
        if (known == reasons.end()) {
            known = reasons.insert(reasons.end(), Reason{backup.reason, {}});
        }
        known->folders << backup.folder;
    }

    QStringList said;
    qsizetype others = 0;
    for (size_t i = 0; i < reasons.size(); ++i) {
        const auto &[reason, folders] = reasons[i];
        if (i >= reasons_said) {
            others += folders.size();
        } else if (folders.size() == 1) {
            said << QString("The backup '%1' is not moved to the trash: %2.")
                        .arg(folders.constFirst(), reason);
        } else if (folders.size() <= named) {
            said << QString("The backups '%1' are not moved to the trash: %2.")
                        .arg(folders.join("', '"), reason);
        } else {
            said << QString("%1 backups are not moved to the trash: %2. The log names each one.")
                        .arg(QString::number(folders.size()), reason);
        }
    }
    if (others == 1) {
        said << "1 more backup is not moved to the trash, for another reason. The log names it.";
    } else if (others > 1) {
        said << QString("%1 more backups are not moved to the trash, for other reasons. The log "
                        "names each one.")
                    .arg(others);
    }
    return said;
}

TrashOutcome TrashBackup(const QDir &app_data_dir, const QString &folder, const BackupTrash &trash)
{
    const QDir base{app_data_dir.absolutePath()};
    // Logs that the folder was not moved and why, in the sentence a window
    // says of one backup, and gives the reason back for the outcome. Which
    // of the two outcomes that is is said where it is returned.
    const auto notMoved = [&folder](const QString &reason) {
        const BackupLeft left{folder, reason};
        spdlog::warn("Application: {}", BackupsLeftText({&left, 1}).constFirst());
        return reason;
    };

    // Only a folder the list lists: a name directly in the data directory,
    // with no path in it, that begins as a backup's does.
    const QString path = base.filePath(folder);
    const bool named = folder.startsWith(kBackupPrefix) && (QFileInfo(path).fileName() == folder);
    const auto itself = named ? isFolderItself(path) : std::expected<bool, QString>(false);
    if (!itself) {
        return BackupRefused{notMoved(itself.error())};
    }
    if (!*itself) {
        return BackupRefused{
            notMoved(QString("it is not a backup's folder in '%1'").arg(base.path()))};
    }
    // The data in use is no backup, whatever the folder is called and
    // whatever the caller was shown. Looked up here, last before the folder
    // is handed over. Not known is refused as in use is.
    const auto through = dataIn(path, placesOfTheData(base));
    if (!through) {
        return BackupRefused{notMoved("it may be in use by the data folder: " + through.error())};
    }
    if (*through) {
        return BackupRefused{notMoved(
            QString("it is in use by the data folder: '%1' leads into it").arg(**through))};
    }
    // It goes whole, or stays whole: nothing in it is touched here, and
    // nothing is deleted where the trash does not take it.
    if (const auto moved = trash(path); !moved) {
        return BackupNotTaken{notMoved(moved.error())};
    }
    spdlog::info("Application: moved the backup '{}' to the trash", path);
    return BackupTrashed{};
}
