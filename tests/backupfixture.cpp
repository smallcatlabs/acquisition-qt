// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "backupfixture.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>

#include <chrono>
#include <expected>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <system_error>

void writeBackupFile(const QString &path, const QByteArray &bytes)
{
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly) || (file.write(bytes) != bytes.size())) {
        qFatal("backupfixture: cannot write %s", qPrintable(path));
    }
}

void setBackupMade(const QString &path, int hours_ago)
{
    namespace fs = std::filesystem;
    static const fs::file_time_type now = fs::file_time_type::clock::now();
    std::error_code error;
    fs::last_write_time(QFileInfo(path).filesystemFilePath(),
                        now - std::chrono::hours(hours_ago),
                        error);
    if (error) {
        qFatal("backupfixture: cannot set when %s was written: %s",
               qPrintable(path),
               error.message().c_str());
    }
}

void writeTestBackup(const QDir &dir, const QString &name, int hours_ago, int store_bytes)
{
    if (!dir.mkpath(name)) {
        qFatal("backupfixture: cannot create %s", qPrintable(dir.filePath(name)));
    }
    writeBackupFile(dir.filePath(name + "/userstore-TestAccount.db"), QByteArray(store_bytes, 'u'));
    writeBackupFile(dir.filePath(name + "/global.db"), QByteArray(10, 'g'));
    setBackupMade(dir.filePath(name), hours_ago);
}

FolderWhoseNameIsNotText::FolderWhoseNameIsNotText(const QDir &dir, const QByteArray &name)
{
#ifdef Q_OS_WIN
    Q_UNUSED(dir);
    Q_UNUSED(name);
#else
    namespace fs = std::filesystem;
    const fs::path folder = QFileInfo(dir.absolutePath()).filesystemFilePath()
                            / fs::path(name.toStdString() + "\xff");
    std::error_code error;
    if (!fs::create_directory(folder, error) || error) {
        return;
    }
    m_path = folder;
    std::ofstream file(folder / "global.db", std::ios::binary);
    file << "rows";
    file.close();
    if (!file) {
        qFatal("backupfixture: cannot write into a folder whose name is not text");
    }
#endif
}

FolderWhoseNameIsNotText::~FolderWhoseNameIsNotText()
{
    if (m_path) {
        std::error_code error;
        std::filesystem::remove_all(*m_path, error);
    }
}

RestrictedFolder::RestrictedFolder(const QString &path, QFile::Permissions kept)
    : m_path(path)
    , m_before(QFile::permissions(path))
    , m_kept(kept)
    , m_set(QFile::setPermissions(path, kept))
{}

RestrictedFolder::~RestrictedFolder()
{
    QFile::setPermissions(m_path, m_before);
}

bool RestrictedFolder::enforced() const
{
    // Windows refuses to take every permission from a folder: nothing was
    // restricted, so nothing is enforced.
    if (!m_set) {
        return false;
    }
    const bool listed = QFileInfo(m_path).isReadable();
    const bool searched = QFileInfo::exists(m_path + "/.");
    return (m_kept.testFlag(QFile::ReadOwner) || !listed)
           && (m_kept.testFlag(QFile::ExeOwner) || !searched);
}

TestTrash::TestTrash()
    : m_own(std::make_unique<QTemporaryDir>())
    , m_folder(m_own->path())
{
    if (!m_own->isValid()) {
        qFatal("backupfixture: cannot create a temporary directory for a trash");
    }
}

TestTrash::TestTrash(const QString &folder)
    : m_folder(folder)
{
    if (!QDir().mkpath(folder)) {
        qFatal("backupfixture: cannot create %s", qPrintable(folder));
    }
}

BackupTrash TestTrash::asTrash()
{
    return [this](const QString &path) -> std::expected<void, QString> {
        handed << path;
        if (refusal) {
            return std::unexpected(*refusal);
        }
        if (!QDir().rename(path, holding(QFileInfo(path).fileName()))) {
            return std::unexpected(QString("the test's trash could not take it"));
        }
        return {};
    };
}

QString TestTrash::holding(const QString &name) const
{
    return QDir(m_folder).filePath(name);
}

QStringList folderTree(const QString &path)
{
    QStringList lines;
    const auto describe = [&lines](const QFileInfo &info) {
        if (info.isSymLink()) {
            lines << "link " + info.filePath() + " -> " + info.symLinkTarget();
        } else if (info.isDir()) {
            lines << "folder " + info.filePath();
        } else {
            QFile file(info.filePath());
            lines << "file " + info.filePath() + ": "
                         + (file.open(QIODevice::ReadOnly) ? QString::fromLatin1(file.readAll())
                                                           : QString("(cannot be read)"));
        }
    };
    const QFileInfo top(path);
    describe(top);
    if (top.isDir() && !top.isSymLink()) {
        QDirIterator it(path,
                        QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot,
                        QDirIterator::Subdirectories);
        while (it.hasNext()) {
            describe(it.nextFileInfo());
        }
    }
    lines.sort();
    return lines;
}
