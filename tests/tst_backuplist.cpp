// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include <QTest>

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QScopeGuard>
#include <QTemporaryDir>

#include <algorithm>
#include <expected>
#include <filesystem>
#include <system_error>
#include <utility>
#include <vector>

#include <spdlog/spdlog.h>

#include "backupfixture.h"
#include "logcapture.h"
#include "testsuite.h"
#include "util/databackup.h"

// The list of the backups beside the data folder, and the removal of one
// the user chose (#292): ListBackups and RemoveBackup, without a window.
class BackupListTest : public QObject
{
    Q_OBJECT

private slots:
    void foldersNamedAsBackupsAreListedNewestFirst();
    void whatIsNotABackupFolderIsLeftOut();
    void sizeIsOfTheFilesAndNoLinkIsFollowed();
    void backupThatHoldsNoFilesSaysSo();
    void dataDirectoryThatCannotBeReadIsSaid();
    void sizesAreWrittenAsTheListShowsThem_data();
    void sizesAreWrittenAsTheListShowsThem();
    void summaryCountsTheBackupsAndAddsTheirSizes();
    void sizeThatIsNotKnownIsSaidInWordsAndATotalWithItSaysAtLeast();
    void dateThatIsNotKnownIsSaidInWords();
    void backupThatCannotBeLookedAtIsListedWithNothingKnown();
    void backupThatCannotBeReadHasNoSize_data();
    void backupThatCannotBeReadHasNoSize();
    void folderTheDataIsInIsSaidAndNotCounted_data();
    void folderTheDataIsInIsSaidAndNotCounted();
    void dataThatIsElsewhereMarksNoBackup();
    void folderInUseByTheDataFolderIsNotRemoved_data();
    void folderInUseByTheDataFolderIsNotRemoved();
    void backupWhoseUseCannotBeToldIsSaidAndNotRemoved();
    void onlyTheBackupChosenIsRemoved();
    void removalFollowsNoLink();
    void nameThatIsNotAListedFolderIsRefused_data();
    void nameThatIsNotAListedFolderIsRefused();
    void fileOrLinkUnderABackupsNameIsRefused();
    void backupThatHoldsAFolderIsNeitherRemovedNorRenamed();
    void backupWhoseRemovalStoppedIsListedAsSuch();
    void backupLeftByARemovalIsListedAndCanBeRemoved();
    void backupWhoseWayOutIsTakenStaysWhole();
};

namespace {

    // The list, one line for each backup: its folder, version, files, bytes
    // and note; "contents not known" where the files and bytes are not.
    QStringList listed(const QDir &dir)
    {
        const auto backups = ListBackups(dir);
        if (!backups) {
            return {"(not listed: " + backups.error() + ")"};
        }
        QStringList lines;
        for (const BackupListing &backup : *backups) {
            const QString contents = backup.contents ? QString("%1 files | %2 bytes")
                                                           .arg(backup.contents->files)
                                                           .arg(backup.contents->bytes)
                                                     : QString("contents not known");
            lines << QStringList({backup.folder, backup.version, contents, BackupNote(backup)})
                         .join(" | ");
        }
        return lines;
    }

    // The warnings logged, each as "[warning] text".
    QStringList warnings(const LogCapture &log)
    {
        return LogCapture::withLevels(log.lines());
    }

    bool anyNames(const QStringList &lines, const QString &text)
    {
        return std::ranges::any_of(lines,
                                   [&text](const QString &line) { return line.contains(text); });
    }

} // namespace

// Every folder beside 'data' whose name begins "data-backup-" is listed,
// the newest first by when it was made. Its version is shown when the name
// is one Acquisition gives with a version in it, the number of a repeated
// backup left off; a backup of an unknown version, an old pre-release's and
// a folder of the user's own are listed by their names alone.
void BackupListTest::foldersNamedAsBackupsAreListedNewestFirst()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QDir dir(temp.path());
    QVERIFY(dir.mkpath("data"));
    writeBackupFile(dir.filePath("data/userstore-TestAccount.db"), "rows");
    QVERIFY(dir.mkpath("cache"));
    writeBackupFile(dir.filePath("settings.ini"), "[General]");
    writeTestBackup(dir, "data-backup-0.17.0-alpha.trace.3", 900);
    writeTestBackup(dir, "data-backup-UNKNOWN-VERSION", 800, 5);
    writeTestBackup(dir, "data-backup-mine", 700);
    writeTestBackup(dir, "data-backup-1.2.0", 600, 1000);
    writeTestBackup(dir, "data-backup-1.2.1-dev", 500);
    writeTestBackup(dir, "data-backup-1.2.1-alpha.2", 450);
    writeTestBackup(dir, "data-backup-1.2.1-beta.2", 400);
    writeTestBackup(dir, "data-backup-1.2.1-rc.1", 350);
    writeTestBackup(dir, "data-backup-1.2.1", 300);
    writeTestBackup(dir, "data-backup-1.2.1-1", 200);
    writeTestBackup(dir, "data-backup-1.2.1-beta.2-20", 100);
    writeTestBackup(dir, "data-backup-1.2.1-keep", 50);

    QCOMPARE(listed(dir),
             QStringList({"data-backup-1.2.1-keep |  | 2 files | 30 bytes | ",
                          "data-backup-1.2.1-beta.2-20 | 1.2.1-beta.2 | 2 files | 30 bytes | ",
                          "data-backup-1.2.1-1 | 1.2.1 | 2 files | 30 bytes | ",
                          "data-backup-1.2.1 | 1.2.1 | 2 files | 30 bytes | ",
                          "data-backup-1.2.1-rc.1 | 1.2.1-rc.1 | 2 files | 30 bytes | ",
                          "data-backup-1.2.1-beta.2 | 1.2.1-beta.2 | 2 files | 30 bytes | ",
                          "data-backup-1.2.1-alpha.2 | 1.2.1-alpha.2 | 2 files | 30 bytes | ",
                          "data-backup-1.2.1-dev | 1.2.1-dev | 2 files | 30 bytes | ",
                          "data-backup-1.2.0 | 1.2.0 | 2 files | 1010 bytes | ",
                          "data-backup-mine |  | 2 files | 30 bytes | ",
                          "data-backup-UNKNOWN-VERSION |  | 2 files | 15 bytes | ",
                          "data-backup-0.17.0-alpha.trace.3 |  | 2 files | 30 bytes | "}));

    // When each was made is when its folder was last written.
    const auto backups = ListBackups(dir);
    QVERIFY(backups);
    for (const BackupListing &backup : *backups) {
        QCOMPARE(backup.made, QFileInfo(dir.filePath(backup.folder)).lastModified());
        QVERIFY(backup.made.isValid());
        QVERIFY(!backup.removal_unfinished);
    }

    // Backups of one date are listed by their names.
    setBackupMade(dir.filePath("data-backup-1.2.0"), 700);
    const QStringList again = listed(dir);
    QCOMPARE(again.mid(8, 2),
             QStringList({"data-backup-1.2.0 | 1.2.0 | 2 files | 1010 bytes | ",
                          "data-backup-mine |  | 2 files | 30 bytes | "}));
}

// A file or a link under a backup's name is no backup, nor is the folder a
// backup is copied into before it takes its name, nor anything named
// otherwise.
void BackupListTest::whatIsNotABackupFolderIsLeftOut()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    QVERIFY(QDir(temp.path()).mkpath("profile"));
    const QDir dir(temp.filePath("profile"));
    QVERIFY(dir.mkpath("data"));
    writeTestBackup(dir, "data-backup-1.2.0", 10);
    writeBackupFile(dir.filePath("data-backup-1.0.0"), "a file");
    writeBackupFile(dir.filePath("data-backup.removed-1.0.0"), "a file");
    for (const char *name : {"data-backup.unfinished",
                             "data-backup.unfinished-1.0.0",
                             "data-backup",
                             "data-backup.removed",
                             "data-backup.1.0.0",
                             "my-data-backup-1.0.0",
                             "backup-1.0.0"}) {
        writeTestBackup(dir, name, 10);
    }
#ifndef Q_OS_WIN
    // A link needs a privilege on Windows.
    const QString outside = temp.filePath("outside");
    QVERIFY(QDir().mkpath(outside));
    writeBackupFile(QDir(outside).filePath("userstore-TestAccount.db"), "kept");
    QVERIFY(QFile::link(outside, dir.filePath("data-backup-1.0.1")));
    QVERIFY(QFile::link(outside, dir.filePath("data-backup.removed-1.0.1")));
    QVERIFY(QFile::link(temp.filePath("nowhere"), dir.filePath("data-backup-1.0.2")));
#endif

    QCOMPARE(listed(dir), QStringList{"data-backup-1.2.0 | 1.2.0 | 2 files | 30 bytes | "});
}

// A backup's size is that of the files in it. A folder in it, and a link,
// are not files of a backup: they are counted and said, their sizes are not
// added, and what a link leads to is not read.
void BackupListTest::sizeIsOfTheFilesAndNoLinkIsFollowed()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    QVERIFY(QDir(temp.path()).mkpath("profile"));
    const QDir dir(temp.filePath("profile"));
    writeTestBackup(dir, "data-backup-1.2.0", 10, 1000);
    QVERIFY(dir.mkpath("data-backup-1.2.0/folder"));
    writeBackupFile(dir.filePath("data-backup-1.2.0/folder/big"), QByteArray(5000, 'x'));
    int others = 1;
#ifndef Q_OS_WIN
    // A link needs a privilege on Windows.
    const QString outside = temp.filePath("outside");
    QVERIFY(QDir().mkpath(outside));
    writeBackupFile(QDir(outside).filePath("big"), QByteArray(7000, 'x'));
    QVERIFY(QFile::link(QDir(outside).filePath("big"), dir.filePath("data-backup-1.2.0/link")));
    QVERIFY(QFile::link(outside, dir.filePath("data-backup-1.2.0/folder-link")));
    others = 3;
#endif

    const auto backups = ListBackups(dir);
    QVERIFY(backups);
    QCOMPARE(backups->size(), size_t(1));
    const BackupListing &backup = backups->front();
    QVERIFY(backup.contents);
    QCOMPARE(backup.contents->files, 2);
    QCOMPARE(backup.contents->bytes, qint64(1010));
    QCOMPARE(backup.contents->others, others);
    QCOMPARE(BackupSizeText(backup), QString("1010 bytes"));
    QCOMPARE(BackupNote(backup),
             QString(others == 1 ? "holds 1 entry that is not a file"
                                 : "holds 3 entries that are not files"));
}

void BackupListTest::backupThatHoldsNoFilesSaysSo()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QDir dir(temp.path());
    QVERIFY(dir.mkpath("data-backup-1.2.0"));

    QCOMPARE(listed(dir),
             QStringList{"data-backup-1.2.0 | 1.2.0 | 0 files | 0 bytes | holds no files"});
}

// A data directory that cannot be read is not one without backups.
void BackupListTest::dataDirectoryThatCannotBeReadIsSaid()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QString missing = temp.filePath("missing");

    const auto backups = ListBackups(QDir(missing));
    QVERIFY(!backups);
    QVERIFY2(backups.error().contains(missing), qPrintable(backups.error()));
}

void BackupListTest::sizesAreWrittenAsTheListShowsThem_data()
{
    QTest::addColumn<qint64>("bytes");
    QTest::addColumn<QString>("text");
    QTest::newRow("nothing") << qint64(0) << "0 bytes";
    QTest::newRow("bytes") << qint64(1023) << "1023 bytes";
    QTest::newRow("a kilobyte") << qint64(1024) << "1.0 kB";
    QTest::newRow("kilobytes") << qint64(1536) << "1.5 kB";
    QTest::newRow("megabytes") << qint64(39426458) << "37.6 MB";
    QTest::newRow("gigabytes") << qint64(3) * 1024 * 1024 * 1024 << "3.0 GB";
}

void BackupListTest::sizesAreWrittenAsTheListShowsThem()
{
    QFETCH(qint64, bytes);
    QFETCH(QString, text);
    QCOMPARE(BackupSizeText(bytes), text);
}

void BackupListTest::summaryCountsTheBackupsAndAddsTheirSizes()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QDir dir(temp.path());
    QCOMPARE(BackupsSummary(*ListBackups(dir)), QString("0 backups use 0 bytes"));

    writeTestBackup(dir, "data-backup-1.2.0", 20, 1526);
    QCOMPARE(BackupsSummary(*ListBackups(dir)), QString("1 backup uses 1.5 kB"));

    writeTestBackup(dir, "data-backup-1.2.1", 10, 3 * 1024 * 1024);
    writeTestBackup(dir, "data-backup-UNKNOWN-VERSION", 30, 1024 * 1024 - 1536 - 20);
    QCOMPARE(BackupsSummary(*ListBackups(dir)), QString("3 backups use 4.0 MB"));
}

namespace {

    BackupListing listingOf(const QString &folder, std::expected<BackupContents, QString> contents)
    {
        BackupListing backup;
        backup.folder = folder;
        backup.contents = std::move(contents);
        return backup;
    }

} // namespace

// A backup whose contents could not be read has no size: its row says "not
// known", never a number, and a total it is part of is the sum of the
// others and says "at least". A total of which no part is known is not
// known, and is not written as "at least" nothing.
void BackupListTest::sizeThatIsNotKnownIsSaidInWordsAndATotalWithItSaysAtLeast()
{
    const BackupListing small = listingOf("data-backup-1.2.0", BackupContents{2, 30, 0});
    const BackupListing large = listingOf("data-backup-1.2.1", BackupContents{2, 2048, 0});
    const BackupListing unread = listingOf("data-backup-1.2.2",
                                           std::unexpected(QString("could not read the folder")));

    QCOMPARE(BackupSizeText(small), QString("30 bytes"));
    QCOMPARE(BackupSizeText(unread), QString("not known"));
    QCOMPARE(BackupNote(unread), QString("could not read the folder"));

    QCOMPARE(BackupsSizeText(std::vector{small, large}), QString("2.0 kB"));
    QCOMPARE(BackupsSizeText(std::vector{small, unread, large}), QString("at least 2.0 kB"));
    QCOMPARE(BackupsSizeText(std::vector{unread}), QString("size not known"));
    QCOMPARE(BackupsSizeText(std::vector{unread, unread}), QString("size not known"));
    const BackupListing empty = listingOf("data-backup-1.2.3", BackupContents{});
    QCOMPARE(BackupsSizeText(std::vector{empty, unread}), QString("at least 0 bytes"));
    QCOMPARE(BackupsSizeText(std::vector<BackupListing>{}), QString("0 bytes"));

    QCOMPARE(BackupsSummary({small, large}), QString("2 backups use 2.0 kB"));
    QCOMPARE(BackupsSummary({small, unread, large}), QString("3 backups use at least 2.0 kB"));
    QCOMPARE(BackupsSummary({unread}), QString("1 backup of a size that is not known"));
    QCOMPARE(BackupsSummary({unread, unread}), QString("2 backups of a size that is not known"));
    QCOMPARE(BackupsSummary({}), QString("0 backups use 0 bytes"));
}

// A date that could not be read is not shown as an empty cell.
void BackupListTest::dateThatIsNotKnownIsSaidInWords()
{
    BackupListing backup = listingOf("data-backup-1.2.0", BackupContents{2, 30, 0});
    QCOMPARE(BackupMadeText(backup), QString("not known"));
    backup.made = QDateTime(QDate(2026, 12, 7), QTime(16, 20, 59));
    QCOMPARE(BackupMadeText(backup), QString("2026-12-07 16:20"));
}

// A data directory that can be listed and not searched gives the names in
// it and nothing of what is under them. A name a backup has may be a
// backup: it is listed, with nothing known of it and the reason said once,
// it is not offered for removal, and RemoveBackup refuses it for the same
// reason and not as something that is no backup. The total has no number.
void BackupListTest::backupThatCannotBeLookedAtIsListedWithNothingKnown()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    QVERIFY(QDir(temp.path()).mkpath("profile"));
    const QDir dir(temp.filePath("profile"));
    writeTestBackup(dir, "data-backup-1.2.0", 20);
    writeTestBackup(dir, "data-backup.removed-1.2.1", 10);
    writeBackupFile(dir.filePath("settings.ini"), "[General]");
    const QStringList before = folderTree(dir.path());
    {
        const RestrictedFolder closed(dir.path(), QFile::ReadOwner);
        if (!closed.enforced()) {
            QSKIP("the folder can be read without permission here (Windows, or running as root)");
        }

        const auto backups = ListBackups(dir);
        QVERIFY(backups);
        QCOMPARE(backups->size(), size_t(2));
        // By name: no date is known.
        QCOMPARE(backups->at(0).folder, QString("data-backup-1.2.0"));
        QCOMPARE(backups->at(0).version, QString("1.2.0"));
        QCOMPARE(backups->at(1).folder, QString("data-backup.removed-1.2.1"));
        QCOMPARE(backups->at(1).version, QString("1.2.1"));
        for (const BackupListing &backup : *backups) {
            const QString reason = "could not read what '" + dir.filePath(backup.folder) + "' is: ";
            QVERIFY(!backup.contents);
            QVERIFY(!backup.used_by_data);
            QVERIFY(!BackupRemovable(backup));
            QCOMPARE(BackupMadeText(backup), QString("not known"));
            QCOMPARE(BackupSizeText(backup), QString("not known"));
            const QString note = BackupNote(backup);
            QVERIFY2(note.startsWith(backup.removal_unfinished ? "removal not finished; " + reason
                                                               : reason),
                     qPrintable(note));
            QCOMPARE(note.count("could not"), 1);
        }
        QCOMPARE(BackupsSummary(*backups), QString("2 backups of a size that is not known"));

        const LogCapture log(spdlog::level::warn);
        const auto stopped = RemoveBackup(dir, "data-backup-1.2.0");
        QVERIFY(stopped);
        QVERIFY2(stopped->contains("could not read what '" + dir.filePath("data-backup-1.2.0"))
                     && !stopped->contains("not a backup's folder"),
                 qPrintable(*stopped));
        QCOMPARE(warnings(log).size(), 1);
    }
    QCOMPARE(folderTree(dir.path()), before);
}

// A backup's folder that cannot be listed, and one that can be listed while
// nothing in it can be looked at, are both listed without contents: the
// second is not given the size of the entries read before the one that
// failed. The note says what could not be read.
void BackupListTest::backupThatCannotBeReadHasNoSize_data()
{
    QTest::addColumn<bool>("listable");
    QTest::addColumn<QString>("note");
    QTest::newRow("the folder cannot be listed") << false << "could not read the folder '";
    QTest::newRow("its entries cannot be looked at") << true << "could not read what '";
}

void BackupListTest::backupThatCannotBeReadHasNoSize()
{
    QFETCH(bool, listable);
    QFETCH(QString, note);
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QDir dir(temp.path());
    writeTestBackup(dir, "data-backup-1.2.0", 20, 1000);
    writeTestBackup(dir, "data-backup-1.2.1", 10);
    const RestrictedFolder closed(dir.filePath("data-backup-1.2.0"),
                                  listable ? QFile::ReadOwner : QFile::Permissions{});
    if (!closed.enforced()) {
        QSKIP("the folder can be read without permission here (Windows, or running as root)");
    }

    const auto backups = ListBackups(dir);
    QVERIFY(backups);
    QCOMPARE(backups->size(), size_t(2));
    const BackupListing &unread = backups->at(1);
    QCOMPARE(unread.folder, QString("data-backup-1.2.0"));
    QCOMPARE(unread.version, QString("1.2.0"));
    QVERIFY(!unread.contents);
    QVERIFY2(BackupNote(unread).startsWith(note), qPrintable(BackupNote(unread)));
    QVERIFY2(BackupNote(unread).contains("data-backup-1.2.0"), qPrintable(BackupNote(unread)));
    QCOMPARE(BackupSizeText(unread), QString("not known"));
    QCOMPARE(BackupsSummary(*backups), QString("2 backups use at least 30 bytes"));
}

// The data in use can be in a backup's folder: a user restores a backup by
// pointing 'data' at it, or by pointing one file in 'data' at the file in
// the backup. Either way the folder is in use by the data folder, under a
// backup's name. It is listed with that said, the others are not marked,
// and it is not one of the backups the summary counts.
void BackupListTest::folderTheDataIsInIsSaidAndNotCounted_data()
{
    QTest::addColumn<QString>("folder");
    QTest::addColumn<QString>("link");
    QTest::addColumn<QString>("leads_to");
    const QString file = "/userstore-TestAccount.db";
    QTest::newRow("'data' leads to it, by its whole path")
        << "data-backup-1.2.0" << "data" << "%1/data-backup-1.2.0";
    QTest::newRow("'data' leads to it, by its name")
        << "data-backup-1.2.0" << "data" << "data-backup-1.2.0";
    QTest::newRow("'data' leads to what a removal left")
        << "data-backup.removed-1.2.0" << "data" << "%1/data-backup.removed-1.2.0";
    QTest::newRow("one file in 'data' leads into it, by its whole path")
        << "data-backup-1.2.0" << ("data" + file) << ("%1/data-backup-1.2.0" + file);
    QTest::newRow("one file in 'data' leads into it, from where it is")
        << "data-backup-1.2.0" << ("data" + file) << ("../data-backup-1.2.0" + file);
    QTest::newRow("one file in 'data' leads into what a removal left")
        << "data-backup.removed-1.2.0" << ("data" + file)
        << ("%1/data-backup.removed-1.2.0" + file);
    QTest::newRow("a file in 'data' under another name leads into it")
        << "data-backup-1.2.0" << "data/another-name.db" << ("%1/data-backup-1.2.0" + file);
}

void BackupListTest::folderTheDataIsInIsSaidAndNotCounted()
{
#ifdef Q_OS_WIN
    QSKIP("a link needs a privilege on Windows");
#endif
    QFETCH(QString, folder);
    QFETCH(QString, link);
    QFETCH(QString, leads_to);
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QDir dir(temp.path());
    writeTestBackup(dir, folder, 20, 1000);
    writeTestBackup(dir, "data-backup-1.2.1", 10);
    if (link != "data") {
        QVERIFY(dir.mkpath("data"));
        writeBackupFile(dir.filePath("data/global.db"), "its own rows");
    }
    QVERIFY(QFile::link(leads_to.contains("%1") ? leads_to.arg(dir.path()) : leads_to,
                        dir.filePath(link)));

    const auto backups = ListBackups(dir);
    QVERIFY(backups);
    QCOMPARE(backups->size(), size_t(2));
    QCOMPARE(backups->at(0).folder, QString("data-backup-1.2.1"));
    QCOMPARE(backups->at(0).used_by_data, (std::expected<bool, QString>(false)));
    QVERIFY(BackupRemovable(backups->at(0)));
    QCOMPARE(BackupNote(backups->at(0)), QString());
    const BackupListing &used = backups->at(1);
    QCOMPARE(used.folder, folder);
    QCOMPARE(used.used_by_data, (std::expected<bool, QString>(true)));
    QVERIFY(!BackupRemovable(used));
    QVERIFY2(BackupNote(used).startsWith("in use by the data folder"), qPrintable(BackupNote(used)));
    // Its size is shown in its row; it is not part of what the backups use.
    QCOMPARE(BackupSizeText(used), QString("1010 bytes"));
    QCOMPARE(BackupsSummary(*backups), QString("1 backup uses 30 bytes"));
}

// No 'data' at all, a 'data' that is a folder of its own files, one that
// leads to a folder that is no backup or leads nowhere, and a 'data' whose
// files lead elsewhere or nowhere: no backup is in use. Nor is one in use
// for a second name of one of its files in 'data' (a hard link): the file
// stays under that name when the backup's name for it is removed.
void BackupListTest::dataThatIsElsewhereMarksNoBackup()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    QVERIFY(QDir(temp.path()).mkpath("profile"));
    const QDir dir(temp.filePath("profile"));
    writeTestBackup(dir, "data-backup-1.2.0", 20);
    const auto noneInUse = [&dir] {
        const auto backups = ListBackups(dir);
        return backups && (backups->size() == 1)
               && (backups->front().used_by_data == std::expected<bool, QString>(false))
               && BackupRemovable(backups->front()) && BackupNote(backups->front()).isEmpty()
               && (BackupsSummary(*backups) == "1 backup uses 30 bytes");
    };
    QVERIFY(noneInUse());

    QVERIFY(dir.mkpath("data"));
    writeBackupFile(dir.filePath("data/userstore-TestAccount.db"), "rows");
    QVERIFY(noneInUse());

    std::error_code error;
    std::filesystem::create_hard_link(QFileInfo(dir.filePath("data-backup-1.2.0/global.db"))
                                          .filesystemFilePath(),
                                      QFileInfo(dir.filePath("data/global.db")).filesystemFilePath(),
                                      error);
    if (!error) {
        QVERIFY(noneInUse());
        QVERIFY(QFile::remove(dir.filePath("data/global.db")));
    }
#ifndef Q_OS_WIN
    // A link needs a privilege on Windows.
    QVERIFY(QDir(temp.path()).mkpath("elsewhere"));
    writeBackupFile(temp.filePath("elsewhere/global.db"), "rows kept elsewhere");
    QVERIFY(QFile::link(temp.filePath("elsewhere/global.db"), dir.filePath("data/global.db")));
    QVERIFY(QFile::link(temp.filePath("nowhere.db"), dir.filePath("data/leads-nowhere.db")));
    QVERIFY(noneInUse());
    QVERIFY(QFile::remove(dir.filePath("data/global.db")));
    QVERIFY(QFile::remove(dir.filePath("data/leads-nowhere.db")));

    QVERIFY(QFile::remove(dir.filePath("data/userstore-TestAccount.db")));
    QVERIFY(dir.rmdir("data"));
    QVERIFY(QFile::link(temp.filePath("elsewhere"), dir.filePath("data")));
    QVERIFY(noneInUse());

    QVERIFY(QFile::remove(dir.filePath("data")));
    QVERIFY(QFile::link(temp.filePath("nowhere"), dir.filePath("data")));
    QVERIFY(noneInUse());
#endif
}

// A folder the data in use is in is refused, whoever asks: it and the link
// stay as they are, under their names, the refusal says why, and what the
// link leads to can still be read.
void BackupListTest::folderInUseByTheDataFolderIsNotRemoved_data()
{
    QTest::addColumn<QString>("folder");
    QTest::addColumn<QString>("link");
    QTest::addColumn<QString>("leads_to");
    const QString file = "/userstore-TestAccount.db";
    QTest::newRow("'data' leads to a backup") << "data-backup-1.2.0" << "data"
                                              << "data-backup-1.2.0";
    QTest::newRow("'data' leads to what a removal left")
        << "data-backup.removed-1.2.0" << "data" << "data-backup.removed-1.2.0";
    QTest::newRow("one file in 'data' leads into a backup")
        << "data-backup-1.2.0" << ("data" + file) << ("../data-backup-1.2.0" + file);
    QTest::newRow("one file in 'data' leads into what a removal left")
        << "data-backup.removed-1.2.0" << ("data" + file)
        << ("../data-backup.removed-1.2.0" + file);
}

void BackupListTest::folderInUseByTheDataFolderIsNotRemoved()
{
#ifdef Q_OS_WIN
    QSKIP("a link needs a privilege on Windows");
#endif
    QFETCH(QString, folder);
    QFETCH(QString, link);
    QFETCH(QString, leads_to);
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QDir dir(temp.path());
    writeTestBackup(dir, folder, 20);
    writeTestBackup(dir, "data-backup-1.2.1", 10);
    if (link != "data") {
        QVERIFY(dir.mkpath("data"));
        writeBackupFile(dir.filePath("data/global.db"), "its own rows");
    }
    QVERIFY(QFile::link(leads_to, dir.filePath(link)));
    const QStringList before = folderTree(temp.path());
    const auto dataRead = [&dir] {
        QFile store(dir.filePath("data/userstore-TestAccount.db"));
        return store.open(QIODevice::ReadOnly) ? store.readAll().size() : qsizetype(-1);
    };
    QCOMPARE(dataRead(), qsizetype(20));

    LogCapture log(spdlog::level::warn);
    const auto stopped = RemoveBackup(dir, folder);
    QVERIFY(stopped);
    QVERIFY2(stopped->contains(folder) && stopped->contains("in use by the data folder")
                 && stopped->contains(dir.filePath(link)),
             qPrintable(*stopped));
    QCOMPARE(folderTree(temp.path()), before);
    QCOMPARE(warnings(log).size(), 1);
    // The data is still read through the link.
    QCOMPARE(dataRead(), qsizetype(20));

    // A backup beside it goes as any other.
    QVERIFY(!RemoveBackup(dir, "data-backup-1.2.1"));
    QVERIFY(!dir.exists("data-backup-1.2.1"));
    QCOMPARE(dataRead(), qsizetype(20));
}

// A 'data' that cannot be read may lead into any backup: of each it is not
// known whether it is in use, the list says so and why, offers none for
// removal, and RemoveBackup refuses with the same reason, changing nothing.
// They are still counted: they are backups unless shown to be in use.
void BackupListTest::backupWhoseUseCannotBeToldIsSaidAndNotRemoved()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QDir dir(temp.path());
    writeTestBackup(dir, "data-backup-1.2.0", 20);
    writeTestBackup(dir, "data-backup-1.2.1", 10);
    QVERIFY(dir.mkpath("data"));
    writeBackupFile(dir.filePath("data/global.db"), "rows");
    const RestrictedFolder closed(dir.filePath("data"), QFile::Permissions{});
    if (!closed.enforced()) {
        QSKIP("the folder can be read without permission here (Windows, or running as root)");
    }

    const auto backups = ListBackups(dir);
    QVERIFY(backups);
    QCOMPARE(backups->size(), size_t(2));
    for (const BackupListing &backup : *backups) {
        QVERIFY(!backup.used_by_data);
        QVERIFY(!BackupRemovable(backup));
        const QString note = BackupNote(backup);
        QVERIFY2(note.startsWith("not known whether in use by the data folder: could not read")
                     && note.contains(dir.filePath("data")),
                 qPrintable(note));
        QCOMPARE(BackupSizeText(backup), QString("30 bytes"));
    }
    QCOMPARE(BackupsSummary(*backups), QString("2 backups use 60 bytes"));

    LogCapture log(spdlog::level::warn);
    const auto stopped = RemoveBackup(dir, "data-backup-1.2.0");
    QVERIFY(stopped);
    QVERIFY2(stopped->contains("data-backup-1.2.0")
                 && stopped->contains("may be in use by the data folder: could not read"),
             qPrintable(*stopped));
    QCOMPARE(warnings(log).size(), 1);
    QCOMPARE(dir.entryList(QDir::AllEntries | QDir::NoDotAndDotDot),
             QStringList({"data", "data-backup-1.2.0", "data-backup-1.2.1"}));
    QCOMPARE(folderTree(dir.filePath("data-backup-1.2.0")).size(), 3);
}

// Removing a backup removes that backup: the others, the data folder and
// everything else beside it are as they were, and nothing is left of it
// under any name.
void BackupListTest::onlyTheBackupChosenIsRemoved()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QDir dir(temp.path());
    QVERIFY(dir.mkpath("data"));
    writeBackupFile(dir.filePath("data/userstore-TestAccount.db"), "rows");
    writeBackupFile(dir.filePath("settings.ini"), "[General]");
    writeTestBackup(dir, "data-backup-1.2.0", 30);
    writeTestBackup(dir, "data-backup-1.2.1", 20);
    writeTestBackup(dir, "data-backup-mine", 10);
    const QStringList kept = folderTree(dir.filePath("data"))
                             + folderTree(dir.filePath("settings.ini"))
                             + folderTree(dir.filePath("data-backup-1.2.0"))
                             + folderTree(dir.filePath("data-backup-mine"));

    const auto stopped = RemoveBackup(dir, "data-backup-1.2.1");
    QVERIFY2(!stopped, qPrintable(stopped.value_or(QString())));

    QCOMPARE(dir.entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot),
             QStringList({"data", "data-backup-1.2.0", "data-backup-mine", "settings.ini"}));
    QCOMPARE(folderTree(dir.filePath("data")) + folderTree(dir.filePath("settings.ini"))
                 + folderTree(dir.filePath("data-backup-1.2.0"))
                 + folderTree(dir.filePath("data-backup-mine")),
             kept);

    // A folder of the user's own under a backup's name goes when chosen.
    QVERIFY(!RemoveBackup(dir, "data-backup-mine"));
    QVERIFY(!dir.exists("data-backup-mine"));
}

// A link in a backup is removed as itself: what it leads to, outside the
// data directory, stays.
void BackupListTest::removalFollowsNoLink()
{
#ifdef Q_OS_WIN
    QSKIP("a link needs a privilege on Windows");
#endif
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    QVERIFY(QDir(temp.path()).mkpath("profile"));
    const QDir dir(temp.filePath("profile"));
    const QString outside = temp.filePath("outside");
    QVERIFY(QDir().mkpath(outside));
    writeBackupFile(QDir(outside).filePath("keep"), "kept");
    writeTestBackup(dir, "data-backup-1.2.0", 10);
    QVERIFY(QFile::link(outside, dir.filePath("data-backup-1.2.0/folder-link")));
    QVERIFY(QFile::link(QDir(outside).filePath("keep"), dir.filePath("data-backup-1.2.0/link")));
    const QStringList outside_before = folderTree(outside);

    const auto stopped = RemoveBackup(dir, "data-backup-1.2.0");
    QVERIFY2(!stopped, qPrintable(stopped.value_or(QString())));
    QCOMPARE(dir.entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot),
             QStringList());
    QCOMPARE(folderTree(outside), outside_before);
}

// Only a folder the list lists is removed: a name with a path in it, or one
// that does not begin as a backup's does, is refused, and nothing changes.
void BackupListTest::nameThatIsNotAListedFolderIsRefused_data()
{
    QTest::addColumn<QString>("name");
    for (const char *name : {"",
                             ".",
                             "..",
                             "data",
                             "cache",
                             "settings.ini",
                             "outside",
                             "../outside",
                             "../profile/data-backup-1.2.0",
                             "data-backup-1.2.0/../data",
                             "data-backup-1.2.0/",
                             "./data-backup-1.2.0",
                             "data-backup-1.2.0\\..\\data",
                             "data-backup-",
                             "data-backup-9.9.9",
                             "data-backup.unfinished",
                             "data-backup.removed-",
                             "my-data-backup-1.0.0"}) {
        QTest::newRow(*name ? name : "(empty)") << QString(name);
    }
}

void BackupListTest::nameThatIsNotAListedFolderIsRefused()
{
    QFETCH(QString, name);
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    QVERIFY(QDir(temp.path()).mkpath("profile"));
    const QDir dir(temp.filePath("profile"));
    QVERIFY(dir.mkpath("data"));
    writeBackupFile(dir.filePath("data/userstore-TestAccount.db"), "rows");
    QVERIFY(dir.mkpath("cache"));
    writeBackupFile(dir.filePath("settings.ini"), "[General]");
    writeTestBackup(dir, "data-backup-1.2.0", 10);
    writeTestBackup(dir, "data-backup.unfinished", 10);
    writeTestBackup(dir, "my-data-backup-1.0.0", 10);
    QVERIFY(QDir(temp.path()).mkpath("outside"));
    writeBackupFile(temp.filePath("outside/keep"), "kept");
    const QStringList before = folderTree(temp.path());

    LogCapture log(spdlog::level::warn);
    const auto stopped = RemoveBackup(dir, name);
    QVERIFY(stopped);
    QVERIFY(!stopped->isEmpty());
    QCOMPARE(folderTree(temp.path()), before);
    QCOMPARE(warnings(log).size(), 1);
}

void BackupListTest::fileOrLinkUnderABackupsNameIsRefused()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    QVERIFY(QDir(temp.path()).mkpath("profile"));
    const QDir dir(temp.filePath("profile"));
    writeBackupFile(dir.filePath("data-backup-1.0.0"), "a file");
    QStringList names{"data-backup-1.0.0"};
#ifndef Q_OS_WIN
    // A link needs a privilege on Windows.
    const QString outside = temp.filePath("outside");
    QVERIFY(QDir().mkpath(outside));
    writeBackupFile(QDir(outside).filePath("userstore-TestAccount.db"), "kept");
    QVERIFY(QFile::link(outside, dir.filePath("data-backup-1.0.1")));
    QVERIFY(QFile::link(outside, dir.filePath("data-backup.removed-1.0.1")));
    names << "data-backup-1.0.1"
          << "data-backup.removed-1.0.1";
#endif
    const QStringList before = folderTree(temp.path());

    for (const QString &name : names) {
        const auto stopped = RemoveBackup(dir, name);
        QVERIFY2(stopped, qPrintable(name));
        QVERIFY2(stopped->contains(name), qPrintable(*stopped));
    }
    QCOMPARE(folderTree(temp.path()), before);
}

// Acquisition puts files in a backup, and nothing removes a tree: a folder
// under a backup's name that holds a folder is left as it is, under its own
// name, and the refusal names what is in the way.
void BackupListTest::backupThatHoldsAFolderIsNeitherRemovedNorRenamed()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QDir dir(temp.path());
    writeTestBackup(dir, "data-backup-mine", 10);
    QVERIFY(dir.mkpath("data-backup-mine/photos"));
    writeBackupFile(dir.filePath("data-backup-mine/photos/one"), "kept");
    const QStringList before = folderTree(temp.path());

    LogCapture log(spdlog::level::warn);
    const auto stopped = RemoveBackup(dir, "data-backup-mine");
    QVERIFY(stopped);
    QVERIFY2(stopped->contains("photos"), qPrintable(*stopped));
    QCOMPARE(folderTree(temp.path()), before);
    QVERIFY2(anyNames(warnings(log), "data-backup-mine"), qPrintable(warnings(log).join('\n')));
}

// A backup whose files cannot be removed, here because its folder may not
// be written to, has left its name: it is not listed as the backup it was,
// but as one whose removal did not finish, with what it still holds. The
// failure names both names, in what is given back and in the log. Chosen
// again with the obstacle gone, it is removed.
void BackupListTest::backupWhoseRemovalStoppedIsListedAsSuch()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QDir dir(temp.path());
    writeTestBackup(dir, "data-backup-1.2.0", 20);
    writeTestBackup(dir, "data-backup-1.2.1", 10);
    const QString stuck = dir.filePath("data-backup-1.2.0");
    const QString left = dir.filePath("data-backup.removed-1.2.0");
    const auto permissions = QFile::permissions(stuck);
    QVERIFY(QFile::setPermissions(stuck, QFile::ReadOwner | QFile::ExeOwner));
    const auto restore = qScopeGuard([&] {
        QFile::setPermissions(stuck, permissions);
        QFile::setPermissions(left, permissions);
    });
    QFile probe(QDir(stuck).filePath("probe"));
    if (probe.open(QIODevice::WriteOnly)) {
        probe.close();
        QVERIFY(probe.remove());
        QSKIP("the folder can be written to without permission here (Windows, or running as "
              "root)");
    }
    const QStringList other = folderTree(dir.filePath("data-backup-1.2.1"));

    LogCapture log(spdlog::level::warn);
    const auto stopped = RemoveBackup(dir, "data-backup-1.2.0");
    QVERIFY(stopped);
    QVERIFY2(stopped->contains("data-backup-1.2.0")
                 && stopped->contains("data-backup.removed-1.2.0"),
             qPrintable(*stopped));
    QVERIFY2(anyNames(warnings(log), "data-backup.removed-1.2.0"),
             qPrintable(warnings(log).join('\n')));
    QCOMPARE(listed(dir),
             QStringList({"data-backup-1.2.1 | 1.2.1 | 2 files | 30 bytes | ",
                          "data-backup.removed-1.2.0 | 1.2.0 | 2 files | 30 bytes | removal not "
                          "finished"}));
    QCOMPARE(folderTree(dir.filePath("data-backup-1.2.1")), other);

    QVERIFY(QFile::setPermissions(left, permissions));
    QVERIFY(!RemoveBackup(dir, "data-backup.removed-1.2.0"));
    QCOMPARE(listed(dir), QStringList{"data-backup-1.2.1 | 1.2.1 | 2 files | 30 bytes | "});
}

// What a removal that stopped left, with some of its files gone or all of
// them, is listed as a removal that did not finish, whatever the name after
// "data-backup.removed-", and is removed when chosen.
void BackupListTest::backupLeftByARemovalIsListedAndCanBeRemoved()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QDir dir(temp.path());
    writeTestBackup(dir, "data-backup.removed-1.2.0-beta.1-2", 30);
    QVERIFY(QFile::remove(dir.filePath("data-backup.removed-1.2.0-beta.1-2/global.db")));
    setBackupMade(dir.filePath("data-backup.removed-1.2.0-beta.1-2"), 30);
    QVERIFY(dir.mkpath("data-backup.removed-mine"));
    setBackupMade(dir.filePath("data-backup.removed-mine"), 20);

    const auto backups = ListBackups(dir);
    QVERIFY(backups);
    QCOMPARE(backups->size(), size_t(2));
    QVERIFY(backups->at(0).removal_unfinished && backups->at(1).removal_unfinished);
    QCOMPARE(listed(dir),
             QStringList(
                 {"data-backup.removed-mine |  | 0 files | 0 bytes | removal not finished",
                  "data-backup.removed-1.2.0-beta.1-2 | 1.2.0-beta.1 | 1 files | 20 bytes | "
                  "removal not finished"}));

    QVERIFY(!RemoveBackup(dir, "data-backup.removed-1.2.0-beta.1-2"));
    QVERIFY(!RemoveBackup(dir, "data-backup.removed-mine"));
    QCOMPARE(dir.entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot),
             QStringList());
}

// The name a backup would leave under is taken. The backup is refused and
// stays under its own name, whole; what has the other name is not touched.
void BackupListTest::backupWhoseWayOutIsTakenStaysWhole()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QDir dir(temp.path());
    writeTestBackup(dir, "data-backup-1.2.0", 20);
    writeTestBackup(dir, "data-backup.removed-1.2.0", 10, 7);
    const QStringList before = folderTree(temp.path());

    LogCapture log(spdlog::level::warn);
    const auto stopped = RemoveBackup(dir, "data-backup-1.2.0");
    QVERIFY(stopped);
    QVERIFY2(stopped->contains("data-backup.removed-1.2.0"), qPrintable(*stopped));
    QCOMPARE(folderTree(temp.path()), before);
    QVERIFY2(anyNames(warnings(log), "data-backup-1.2.0"), qPrintable(warnings(log).join('\n')));
}

ACQ_TEST_GUILESS_MAIN(BackupListTest)
#include "tst_backuplist.moc"
