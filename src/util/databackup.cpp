// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "util/databackup.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QLocale>

#include "util/spdlog_qt.h" // IWYU pragma: keep

namespace {

    // The folder in the data directory that holds the backups (#292).
    constexpr const char *kBackupsName = "backups";

    // Added to a backup's name while it is copied; it takes the name once
    // every file is copied.
    constexpr const char *kPartialSuffix = ".partial";

    // Whether something is at `path`: an entry of any kind, a link that
    // leads nowhere included.
    bool taken(const QString &path)
    {
        const QFileInfo info(path);
        return info.exists() || info.isSymLink();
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
    if (previous_version == current_version) {
        spdlog::debug("Application: skipping backup: version is current");
        return BackupNotNeeded{};
    }

    // Every path is resolved once, against the absolute data directory: a
    // relative one (--data-dir profile) would otherwise be resolved against
    // itself again.
    const QDir base{app_data_dir.absolutePath()};
    const QString src_path = base.filePath("data");
    const QFileInfo src_info(src_path);
    if (!src_info.exists()) {
        spdlog::debug("Application: skipping backup: directory does not exist: {}", src_path);
        return BackupNotNeeded{};
    }
    const auto failed = [&previous_version](const QString &reason) {
        spdlog::error("Application: the data of version '{}' could not be backed up: {}",
                      previous_version,
                      reason);
        return BackupFailed{reason};
    };
    // A data folder that cannot be read would look empty, and the new
    // version would then change the data with no copy behind it.
    if (!src_info.isReadable()) {
        return failed(QString("could not read the folder '%1'").arg(src_path));
    }

    // What Acquisition keeps in the data folder are files: the SQLite
    // databases and the journals beside them. Those are copied, hidden or
    // not, and nothing else.
    const QDir src{src_path};
    const QStringList files = src.entryList(QDir::Files | QDir::Hidden, QDir::Name);
    if (files.isEmpty()) {
        spdlog::debug("Application: skipping backup: directory is empty: {}", src_path);
        return BackupNotNeeded{};
    }

    // The backups are kept in one folder (#292). Those of earlier versions
    // are moved into it first, so the new one's name is chosen among them.
    const QString backups_path = base.filePath(kBackupsName);
    if (!QDir().mkpath(backups_path)) {
        return failed(QString("could not create the folder '%1'").arg(backups_path));
    }
    const QDir backups{backups_path};
    moveEarlierBackups(base, backups);

    // A name is free when neither it nor its partial copy is taken: a
    // partial copy an interrupted start left is the user's to look at and
    // delete, and is not reused.
    const QString dst_base = backups.filePath("data-backup-" + previous_version);
    QString dst_path = dst_base;
    int n{0};
    while (taken(dst_path) || taken(dst_path + kPartialSuffix)) {
        dst_path = dst_base + QString("-%1").arg(++n);
        if (n > 20) {
            spdlog::error("Application: skipping backup: '{}' and its {} numbered copies "
                          "already exist",
                          dst_base,
                          n - 1);
            return BackupNoFreeName{dst_base};
        }
    }

    // The files are copied under a partial name, which the backup takes
    // once every copy is made, so a folder under a backup's name is a
    // complete copy. A copy that fails removes the partial folder, which
    // this start made and which holds only its copies.
    const QString partial_path = dst_path + kPartialSuffix;
    if (!QDir().mkdir(partial_path)) {
        return failed(QString("could not create the folder '%1'").arg(partial_path));
    }
    spdlog::info("Application: backing up data from version '{}' into '{}'",
                 previous_version,
                 dst_path);
    QDir partial{partial_path};
    for (const QString &filename : files) {
        const QString a = src.filePath(filename);
        const QString b = partial.filePath(filename);
        spdlog::debug("Application: backing up {} to {}", a, b);
        if (!copy_file(a, b)) {
            partial.removeRecursively();
            return failed(QString("could not copy '%1' to '%2'").arg(a, b));
        }
    }
    if (!QDir().rename(partial_path, dst_path)) {
        partial.removeRecursively();
        return failed(QString("could not rename '%1' to '%2'").arg(partial_path, dst_path));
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
    qint64 bytes = 0;
    QDirIterator it(BackupsFolder(app_data_dir),
                    QDir::Files | QDir::Hidden | QDir::System | QDir::NoSymLinks,
                    QDirIterator::Subdirectories);
    while (it.hasNext()) {
        bytes += it.nextFileInfo().size();
    }
    return bytes;
}

QString BackupsSizeText(qint64 bytes)
{
    return QLocale::c().formattedDataSize(bytes, 1, QLocale::DataSizeSIFormat);
}
