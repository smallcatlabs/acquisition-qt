// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QByteArray>
#include <QFile>
#include <QString>
#include <QStringList>
#include <QTemporaryDir>

#include <filesystem>
#include <memory>
#include <optional>

#include "util/databackup.h"

class QDir;

// Backups of the data folder as Acquisition leaves them, written into a
// test's temporary directory, and what a folder holds as text, for the
// suites of the backups list (#292). A step that fails is fatal: a test
// that goes on without its backups proves nothing.

// Writes the file `path` with `bytes`.
void writeBackupFile(const QString &path, const QByteArray &bytes);

// Sets when the folder `path` was last written, which is the date a backup
// was made by: `hours_ago` hours before a moment fixed at the first call.
void setBackupMade(const QString &path, int hours_ago);

// The folder `name` of `dir`, holding a user store of `store_bytes` bytes
// and a global store of 10, made `hours_ago` hours ago.
void writeTestBackup(const QDir &dir, const QString &name, int hours_ago, int store_bytes = 20);

// A folder in `dir` whose name is `name` and then one byte that is not
// UTF-8, holding one file of 4 bytes, while this lives; a name of that kind
// is no text, and Qt reads the byte as U+FFFD. It has no path where there
// is no such name: on Windows, where a name is text, and on a file system
// that refuses one (macOS). It removes the folder when it goes, which Qt,
// and so the test's temporary directory, cannot: declare it after that
// directory.
class FolderWhoseNameIsNotText
{
public:
    FolderWhoseNameIsNotText(const QDir &dir, const QByteArray &name);
    ~FolderWhoseNameIsNotText();
    FolderWhoseNameIsNotText(const FolderWhoseNameIsNotText &) = delete;
    FolderWhoseNameIsNotText &operator=(const FolderWhoseNameIsNotText &) = delete;

    // The folder, or nothing where none could be made.
    const std::optional<std::filesystem::path> &path() const { return m_path; }

private:
    std::optional<std::filesystem::path> m_path;
};

// Leaves the folder `path` with only `kept` of its owner's permissions while
// it lives, and gives the others back when it goes, so that the test's
// temporary directory can be removed. Without ReadOwner the folder cannot be
// listed; with it and without ExeOwner it can be listed, and nothing in it
// can be looked at.
class RestrictedFolder
{
public:
    RestrictedFolder(const QString &path, QFile::Permissions kept);
    ~RestrictedFolder();
    RestrictedFolder(const RestrictedFolder &) = delete;
    RestrictedFolder &operator=(const RestrictedFolder &) = delete;

    // Whether the permissions were taken and the system holds this user to
    // it. Not on Windows, where they cannot all be taken from a folder and
    // what is left does not stop a read, nor for root: a test of what
    // cannot be read is skipped there.
    bool enforced() const;

private:
    QString m_path;
    QFile::Permissions m_before;
    QFile::Permissions m_kept;
    bool m_set;
};

// Stands in for the system's trash: a folder of the test's own, which it
// makes, and into which a folder handed to it is moved whole, under its
// name, by one rename. So nothing a test trashes reaches a real trash, and
// what was trashed can be looked at. It keeps what it was handed, in
// order; with a `refusal` it moves nothing and gives that as its reason.
// It must outlive what `asTrash` gives.
class TestTrash
{
public:
    // In a temporary directory of its own, which goes with it.
    TestTrash();
    // The folder `folder`, in a directory the test has.
    explicit TestTrash(const QString &folder);
    TestTrash(const TestTrash &) = delete;
    TestTrash &operator=(const TestTrash &) = delete;

    // What TrashBackup and the backups window take as their trash.
    BackupTrash asTrash();
    // Where a folder of that name is once it was moved here.
    QString holding(const QString &name) const;

    QStringList handed;
    std::optional<QString> refusal;

private:
    std::unique_ptr<QTemporaryDir> m_own;
    QString m_folder;
};

// What is at `path` and, for a folder, everything under it, sorted: what
// each entry is, and what a file holds or a link names. No link is
// followed.
QStringList folderTree(const QString &path);
