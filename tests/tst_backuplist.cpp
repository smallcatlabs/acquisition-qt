// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include <QTest>

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QScopeGuard>
#include <QStandardPaths>
#include <QTemporaryDir>

#include <algorithm>
#include <expected>
#include <filesystem>
#include <iterator>
#include <optional>
#include <system_error>
#include <utility>
#include <variant>
#include <vector>

#include <spdlog/spdlog.h>

#include "backupfixture.h"
#include "logcapture.h"
#include "testsuite.h"
#include "util/databackup.h"

// The list of the backups beside the data folder, and the move to the trash
// of one the user chose (#292): ListBackups and TrashBackup, without a
// window. The trash is a folder of the test's own (TestTrash); one test,
// on Linux, uses the system's, kept inside the test's temporary directory.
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
    void folderWhoseNameIsNotTextIsListedAndNeverTakenForAnother();
    void backupThatCannotBeReadHasNoSize_data();
    void backupThatCannotBeReadHasNoSize();
    void folderTheDataIsInIsSaidAndNotCounted_data();
    void folderTheDataIsInIsSaidAndNotCounted();
    void dataThatIsElsewhereMarksNoBackup();
    void onlyThePathAsDeepAsABackupIsComparedWithIt_data();
    void onlyThePathAsDeepAsABackupIsComparedWithIt();
    void dataDirectoryReachedThroughALinkSeesTheSameUse();
    void folderInUseByTheDataFolderIsNotTrashed_data();
    void folderInUseByTheDataFolderIsNotTrashed();
    void backupWhoseUseCannotBeToldIsSaidAndNotTrashed();
    void onlyTheBackupChosenGoesToTheTrash();
    void backupGoesToTheTrashWholeWhateverItHolds();
    void nameThatIsNotAListedFolderIsRefused_data();
    void nameThatIsNotAListedFolderIsRefused();
    void fileOrLinkUnderABackupsNameIsRefused();
    void backupTheTrashDoesNotTakeStaysAsItIs();
    void backupsNotMovedAreSaidInOneLineForEachReason();
    void systemTrashTakesABackupWhole();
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

    // What became of a backup handed to the trash, as a test compares it:
    // "trashed", or "refused: " or "not taken: " and the reason given.
    QString outcome(const TrashOutcome &outcome)
    {
        struct Said
        {
            QString operator()(const BackupTrashed &) const { return "trashed"; }
            QString operator()(const BackupRefused &no) const { return "refused: " + no.reason; }
            QString operator()(const BackupNotTaken &no) const { return "not taken: " + no.reason; }
        };
        return std::visit(Said{}, outcome);
    }

    // The warnings logged, each as "[warning] text".
    QStringList warnings(const LogCapture &log)
    {
        return LogCapture::withLevels(log.lines());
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
    for (const char *name : {"data-backup.unfinished",
                             "data-backup.unfinished-1.0.0",
                             "data-backup",
                             "data-backup.removed-1.0.0",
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
// it is not offered for the trash, and TrashBackup refuses it for the same
// reason and not as something that is no backup. The total has no number.
void BackupListTest::backupThatCannotBeLookedAtIsListedWithNothingKnown()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    QVERIFY(QDir(temp.path()).mkpath("profile"));
    const QDir dir(temp.filePath("profile"));
    writeTestBackup(dir, "data-backup-1.2.0", 20);
    writeTestBackup(dir, "data-backup-1.2.1", 10);
    writeBackupFile(dir.filePath("settings.ini"), "[General]");
    const QStringList before = folderTree(dir.path());
    TestTrash trash(temp.filePath("trash"));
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
        QCOMPARE(backups->at(1).folder, QString("data-backup-1.2.1"));
        QCOMPARE(backups->at(1).version, QString("1.2.1"));
        for (const BackupListing &backup : *backups) {
            const QString reason = "could not read what '" + dir.filePath(backup.folder) + "' is: ";
            QVERIFY(!backup.contents);
            QVERIFY(!backup.used_by_data);
            QVERIFY(!BackupRemovable(backup));
            QCOMPARE(BackupMadeText(backup), QString("not known"));
            QCOMPARE(BackupSizeText(backup), QString("not known"));
            const QString note = BackupNote(backup);
            QVERIFY2(note.startsWith(reason), qPrintable(note));
            QCOMPARE(note.count("could not"), 1);
        }
        QCOMPARE(BackupsSummary(*backups), QString("2 backups of a size that is not known"));

        const LogCapture log(spdlog::level::warn);
        const QString moved = outcome(TrashBackup(dir, "data-backup-1.2.0", trash.asTrash()));
        QVERIFY2(moved.startsWith("refused: ")
                     && moved.contains("could not read what '" + dir.filePath("data-backup-1.2.0"))
                     && !moved.contains("not a backup's folder"),
                 qPrintable(moved));
        QCOMPARE(warnings(log).size(), 1);
    }
    QCOMPARE(trash.handed, QStringList());
    QCOMPARE(folderTree(dir.path()), before);
}

// A folder's name may hold bytes that are no text (not UTF-8, on Unix). Qt
// reads each as U+FFFD, and that name written again is another name: of no
// folder, or of another one. Such a folder is not left out, and is not
// shown with the facts of the folder its name reads as: it is a row with
// nothing known of it and the reason in its note, and it cannot be chosen.
// The folder that really has the name it reads as is a backup like any
// other, and it alone goes when that name is handed to TrashBackup.
void BackupListTest::folderWhoseNameIsNotTextIsListedAndNeverTakenForAnother()
{
    namespace fs = std::filesystem;
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    QVERIFY(QDir(temp.path()).mkpath("profile"));
    const QDir dir(temp.filePath("profile"));
    writeTestBackup(dir, "data-backup-1.2.1", 10);
    const FolderWhoseNameIsNotText made(dir, "data-backup-1.2.0-");
    const auto &not_text = made.path();
    if (!not_text) {
        QSKIP("no folder's name can be other than text here (Windows, or a file system that "
              "refuses the name, as on macOS)");
    }
    const QString read_as = QString("data-backup-1.2.0-") + QChar(0xFFFD);
    const QString note = "its name is not text (it holds bytes that are not UTF-8), so it "
                         "cannot be looked at or moved here";

    QCOMPARE(listed(dir),
             QStringList({"data-backup-1.2.1 | 1.2.1 | 2 files | 30 bytes | ",
                          read_as + " |  | contents not known | " + note}));
    {
        const auto backups = ListBackups(dir);
        QVERIFY(backups);
        QVERIFY(!BackupRemovable(backups->at(1)));
        QCOMPARE(BackupMadeText(backups->at(1)), QString("not known"));
        QCOMPARE(BackupsSummary(*backups), QString("2 backups use at least 30 bytes"));
    }

    // Beside it, the folder whose name is what the other's reads as.
    writeTestBackup(dir, read_as, 20, 100);
    QCOMPARE(listed(dir),
             QStringList({"data-backup-1.2.1 | 1.2.1 | 2 files | 30 bytes | ",
                          read_as + " |  | 2 files | 110 bytes | ",
                          read_as + " |  | contents not known | " + note}));
    const auto backups = ListBackups(dir);
    QVERIFY(backups);
    QVERIFY(BackupRemovable(backups->at(1)));
    QVERIFY(!BackupRemovable(backups->at(2)));

    TestTrash trash(temp.filePath("trash"));
    QCOMPARE(outcome(TrashBackup(dir, read_as, trash.asTrash())), QString("trashed"));
    QCOMPARE(trash.handed, QStringList{dir.filePath(read_as)});
    QCOMPARE(folderTree(trash.holding(read_as)).size(), 3);
    std::error_code error;
    QVERIFY(fs::is_directory(*not_text, error));
    QCOMPARE(fs::file_size(*not_text / "global.db", error), std::uintmax_t(4));
    QCOMPARE(listed(dir),
             QStringList({"data-backup-1.2.1 | 1.2.1 | 2 files | 30 bytes | ",
                          read_as + " |  | contents not known | " + note}));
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
    QTest::newRow("one file in 'data' leads into it, by its whole path")
        << "data-backup-1.2.0" << ("data" + file) << ("%1/data-backup-1.2.0" + file);
    QTest::newRow("one file in 'data' leads into it, from where it is")
        << "data-backup-1.2.0" << ("data" + file) << ("../data-backup-1.2.0" + file);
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

// Whether a place of the data is a backup's folder or in it is asked of one
// path: the ancestor of the place that is as deep as the folder. Nothing
// above that is asked about, the root least of all. A place less deep than
// the folder has no such ancestor, and is not in it.
//
// The rows with a server and a share are the reason (a data directory on a
// Windows share): there the library names "//server" the root's name, so
// the top of the path, "//server/", is no folder and cannot be asked about.
// Here they are read as on the system the test runs on: with that root name
// on Windows, as ordinary folders elsewhere. Either way what is compared is
// as deep as the backup, which lies under the share.
void BackupListTest::onlyThePathAsDeepAsABackupIsComparedWithIt_data()
{
    QTest::addColumn<QString>("place");
    QTest::addColumn<QString>("folder");
    QTest::addColumn<QString>("compared");
    const QString backup = "/home/user/profile/data-backup-1.2.0";
    QTest::newRow("a file in the backup") << (backup + "/global.db") << backup << backup;
    QTest::newRow("the backup itself") << backup << backup << backup;
    QTest::newRow("the data folder beside it")
        << "/home/user/profile/data" << backup << "/home/user/profile/data";
    QTest::newRow("a file of the data folder beside it")
        << "/home/user/profile/data/global.db" << backup << "/home/user/profile/data";
    QTest::newRow("a file far below another folder")
        << "/mnt/disk/kept/stores/2026/december/global.db" << backup << "/mnt/disk/kept/stores";
    QTest::newRow("a file less deep than the backup") << "/mnt/global.db" << backup << "";
    QTest::newRow("the root") << "/" << backup << "";
    const QString shared = "//server/share/profile/data-backup-1.2.0";
    QTest::newRow("on a share, a file of the data folder")
        << "//server/share/profile/data/global.db" << shared << "//server/share/profile/data";
    QTest::newRow("on a share, the folder above the backup")
        << "//server/share/profile" << shared << "";
    const QString top = "//server/share/data-backup-1.2.0";
    QTest::newRow("a backup at the top of a share, a file in it")
        << (top + "/global.db") << top << top;
    QTest::newRow("a backup at the top of a share, the data folder beside it")
        << "//server/share/data" << top << "//server/share/data";
    QTest::newRow("a backup at the top of a share, the share") << "//server/share" << top << "";
}

void BackupListTest::onlyThePathAsDeepAsABackupIsComparedWithIt()
{
    namespace fs = std::filesystem;
    QFETCH(QString, place);
    QFETCH(QString, folder);
    QFETCH(QString, compared);
    const fs::path at(place.toStdString());
    const fs::path backup(folder.toStdString());
    const std::optional<fs::path> level = AncestorAsDeepAs(at, backup);
    // Compared part by part, as paths are: how the slashes at the start are
    // written is the library's.
    const QString said = level ? QString::fromStdString(level->generic_string()) : QString("none");
    QVERIFY2(level.has_value() == !compared.isEmpty(), qPrintable(said));
    if (level) {
        QVERIFY2(*level == fs::path(compared.toStdString()), qPrintable(said));
        // As deep as the backup, and so below the root.
        QCOMPARE(std::distance(level->begin(), level->end()),
                 std::distance(backup.begin(), backup.end()));
        QVERIFY(level->has_relative_path());
        QVERIFY(*level != level->root_path());
    }
}

// The data directory may itself be reached through a link, and is then
// written less deep, or deeper, than where it is. What is in use is told
// from where the folders are, not from how the directory was written.
void BackupListTest::dataDirectoryReachedThroughALinkSeesTheSameUse()
{
#ifdef Q_OS_WIN
    QSKIP("a link needs a privilege on Windows");
#endif
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    QVERIFY(QDir(temp.path()).mkpath("kept/deeper/down/profile"));
    const QDir real(temp.filePath("kept/deeper/down/profile"));
    writeTestBackup(real, "data-backup-1.2.0", 20, 1000);
    writeTestBackup(real, "data-backup-1.2.1", 10);
    QVERIFY(real.mkpath("data"));
    QVERIFY(QFile::link("../data-backup-1.2.0/userstore-TestAccount.db",
                        real.filePath("data/userstore-TestAccount.db")));
    QVERIFY(QFile::link(real.path(), temp.filePath("profile")));
    const QDir dir(temp.filePath("profile"));

    QCOMPARE(listed(dir),
             QStringList({"data-backup-1.2.1 | 1.2.1 | 2 files | 30 bytes | ",
                          "data-backup-1.2.0 | 1.2.0 | 2 files | 1010 bytes | in use by the data "
                          "folder"}));
    TestTrash trash(temp.filePath("trash"));
    QVERIFY(std::holds_alternative<BackupRefused>(
        TrashBackup(dir, "data-backup-1.2.0", trash.asTrash())));
    QCOMPARE(outcome(TrashBackup(dir, "data-backup-1.2.1", trash.asTrash())), QString("trashed"));
    QCOMPARE(trash.handed, QStringList{dir.filePath("data-backup-1.2.1")});
    QCOMPARE(listed(dir),
             QStringList{"data-backup-1.2.0 | 1.2.0 | 2 files | 1010 bytes | in use by the data "
                         "folder"});
}

// A folder the data in use is in is refused, whoever asks: the trash is not
// handed it, it and the link stay as they are, under their names, the
// refusal says why, and what the link leads to can still be read.
void BackupListTest::folderInUseByTheDataFolderIsNotTrashed_data()
{
    QTest::addColumn<QString>("link");
    QTest::addColumn<QString>("leads_to");
    const QString file = "/userstore-TestAccount.db";
    QTest::newRow("'data' leads to it") << "data" << "data-backup-1.2.0";
    QTest::newRow("one file in 'data' leads into it")
        << ("data" + file) << ("../data-backup-1.2.0" + file);
}

void BackupListTest::folderInUseByTheDataFolderIsNotTrashed()
{
#ifdef Q_OS_WIN
    QSKIP("a link needs a privilege on Windows");
#endif
    QFETCH(QString, link);
    QFETCH(QString, leads_to);
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    QVERIFY(QDir(temp.path()).mkpath("profile"));
    const QDir dir(temp.filePath("profile"));
    TestTrash trash(temp.filePath("trash"));
    writeTestBackup(dir, "data-backup-1.2.0", 20);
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
    const QString moved = outcome(TrashBackup(dir, "data-backup-1.2.0", trash.asTrash()));
    QCOMPARE(moved,
             QString("refused: it is in use by the data folder: '%1' leads into it")
                 .arg(dir.filePath(link)));
    QCOMPARE(trash.handed, QStringList());
    QCOMPARE(folderTree(temp.path()), before);
    QCOMPARE(warnings(log).size(), 1);
    // The data is still read through the link.
    QCOMPARE(dataRead(), qsizetype(20));

    // A backup beside it goes as any other.
    QCOMPARE(outcome(TrashBackup(dir, "data-backup-1.2.1", trash.asTrash())), QString("trashed"));
    QCOMPARE(trash.handed, QStringList{dir.filePath("data-backup-1.2.1")});
    QVERIFY(!dir.exists("data-backup-1.2.1"));
    QCOMPARE(dataRead(), qsizetype(20));
}

// A 'data' that cannot be read may lead into any backup: of each it is not
// known whether it is in use, the list says so and why, offers none for the
// trash, and TrashBackup refuses with the same reason, changing nothing.
// They are still counted: they are backups unless shown to be in use.
void BackupListTest::backupWhoseUseCannotBeToldIsSaidAndNotTrashed()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    QVERIFY(QDir(temp.path()).mkpath("profile"));
    const QDir dir(temp.filePath("profile"));
    TestTrash trash(temp.filePath("trash"));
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
    const QString moved = outcome(TrashBackup(dir, "data-backup-1.2.0", trash.asTrash()));
    QVERIFY2(moved.startsWith("refused: it may be in use by the data folder: could not read"),
             qPrintable(moved));
    QCOMPARE(warnings(log).size(), 1);
    QCOMPARE(trash.handed, QStringList());
    QCOMPARE(dir.entryList(QDir::AllEntries | QDir::NoDotAndDotDot),
             QStringList({"data", "data-backup-1.2.0", "data-backup-1.2.1"}));
    QCOMPARE(folderTree(dir.filePath("data-backup-1.2.0")).size(), 3);
}

// The backup chosen is handed to the trash, once, by its whole path, and is
// there afterwards with everything it held. The others, the data folder
// and everything else beside it are as they were, nothing is left of it
// in the data directory under any name, and the log says where it went.
void BackupListTest::onlyTheBackupChosenGoesToTheTrash()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    QVERIFY(QDir(temp.path()).mkpath("profile"));
    const QDir dir(temp.filePath("profile"));
    TestTrash trash(temp.filePath("trash"));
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
    const QStringList chosen = folderTree(dir.filePath("data-backup-1.2.1"));

    LogCapture log(spdlog::level::info);
    QCOMPARE(outcome(TrashBackup(dir, "data-backup-1.2.1", trash.asTrash())), QString("trashed"));
    QCOMPARE(trash.handed, QStringList{dir.filePath("data-backup-1.2.1")});
    QCOMPARE(LogCapture::withLevels(log.lines()),
             QStringList{"[info] Application: moved the backup '"
                         + dir.filePath("data-backup-1.2.1") + "' to the trash"});

    QCOMPARE(dir.entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot),
             QStringList({"data", "data-backup-1.2.0", "data-backup-mine", "settings.ini"}));
    QCOMPARE(folderTree(dir.filePath("data")) + folderTree(dir.filePath("settings.ini"))
                 + folderTree(dir.filePath("data-backup-1.2.0"))
                 + folderTree(dir.filePath("data-backup-mine")),
             kept);
    // It is in the trash as it was, but for where it is.
    QStringList trashed = folderTree(trash.holding("data-backup-1.2.1"));
    trashed.replaceInStrings(trash.holding("data-backup-1.2.1"), dir.filePath("data-backup-1.2.1"));
    QCOMPARE(trashed, chosen);

    // A folder of the user's own under a backup's name goes when chosen.
    QCOMPARE(outcome(TrashBackup(dir, "data-backup-mine", trash.asTrash())), QString("trashed"));
    QVERIFY(!dir.exists("data-backup-mine"));
    QVERIFY(QFileInfo(trash.holding("data-backup-mine")).isDir());
}

// A backup goes whole, whatever it holds: a folder in it, which Acquisition
// puts in none, and links, which go as themselves. Nothing in it is looked
// at or removed on the way, and what a link leads to stays where it is.
void BackupListTest::backupGoesToTheTrashWholeWhateverItHolds()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    QVERIFY(QDir(temp.path()).mkpath("profile"));
    const QDir dir(temp.filePath("profile"));
    TestTrash trash(temp.filePath("trash"));
    const QString outside = temp.filePath("outside");
    QVERIFY(QDir().mkpath(outside));
    writeBackupFile(QDir(outside).filePath("keep"), "kept");
    writeTestBackup(dir, "data-backup-mine", 10);
    QVERIFY(dir.mkpath("data-backup-mine/photos"));
    writeBackupFile(dir.filePath("data-backup-mine/photos/one"), "a picture");
#ifndef Q_OS_WIN
    // A link needs a privilege on Windows.
    QVERIFY(QFile::link(outside, dir.filePath("data-backup-mine/folder-link")));
    QVERIFY(QFile::link(QDir(outside).filePath("keep"), dir.filePath("data-backup-mine/link")));
#endif
    const QStringList outside_before = folderTree(outside);
    const QStringList whole = folderTree(dir.filePath("data-backup-mine"));

    QCOMPARE(outcome(TrashBackup(dir, "data-backup-mine", trash.asTrash())), QString("trashed"));
    QCOMPARE(dir.entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot),
             QStringList());
    QStringList trashed = folderTree(trash.holding("data-backup-mine"));
    trashed.replaceInStrings(trash.holding("data-backup-mine"), dir.filePath("data-backup-mine"));
    QCOMPARE(trashed, whole);
    QCOMPARE(folderTree(outside), outside_before);
}

// Only a folder the list lists goes: a name with a path in it, or one that
// does not begin as a backup's does, is refused, the trash is not handed
// anything, and nothing changes.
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
                             "data-backup.removed-1.2.0",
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
    writeTestBackup(dir, "data-backup.removed-1.2.0", 10);
    writeTestBackup(dir, "my-data-backup-1.0.0", 10);
    QVERIFY(QDir(temp.path()).mkpath("outside"));
    writeBackupFile(temp.filePath("outside/keep"), "kept");
    TestTrash trash(temp.filePath("trash"));
    const QStringList before = folderTree(temp.path());

    LogCapture log(spdlog::level::warn);
    const QString moved = outcome(TrashBackup(dir, name, trash.asTrash()));
    QCOMPARE(moved, QString("refused: it is not a backup's folder in '%1'").arg(dir.path()));
    QCOMPARE(trash.handed, QStringList());
    QCOMPARE(folderTree(temp.path()), before);
    // The log has the sentence with the name in it.
    QCOMPARE(warnings(log),
             QStringList{QString("[warning] Application: The backup '%1' is not moved to the "
                                 "trash: it is not a backup's folder in '%2'.")
                             .arg(name, dir.path())});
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
    names << "data-backup-1.0.1";
#endif
    TestTrash trash(temp.filePath("trash"));
    const QStringList before = folderTree(temp.path());

    for (const QString &name : names) {
        const QString moved = outcome(TrashBackup(dir, name, trash.asTrash()));
        QVERIFY2(moved.startsWith("refused: it is not a backup's folder in '"),
                 qPrintable(name + ": " + moved));
    }
    QCOMPARE(trash.handed, QStringList());
    QCOMPARE(folderTree(temp.path()), before);
}

// A trash that does not take the backup: it stays as it is, under its own
// name, whole, and is listed as before, with no note. What is given back
// names the backup and the trash's reason, the log has the same, and
// nothing is deleted in the trash's place.
void BackupListTest::backupTheTrashDoesNotTakeStaysAsItIs()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    QVERIFY(QDir(temp.path()).mkpath("profile"));
    const QDir dir(temp.filePath("profile"));
    TestTrash trash(temp.filePath("trash"));
    trash.refusal = "there is no trash on this disk";
    writeTestBackup(dir, "data-backup-1.2.0", 20);
    writeTestBackup(dir, "data-backup-1.2.1", 10);
    const QStringList before = folderTree(temp.path());
    const QStringList listed_before = listed(dir);

    LogCapture log(spdlog::level::warn);
    const QString sentence = "The backup 'data-backup-1.2.0' is not moved to the trash: there is "
                             "no trash on this disk.";
    QCOMPARE(outcome(TrashBackup(dir, "data-backup-1.2.0", trash.asTrash())),
             QString("not taken: there is no trash on this disk"));
    QCOMPARE(trash.handed, QStringList{dir.filePath("data-backup-1.2.0")});
    QCOMPARE(warnings(log), QStringList{"[warning] Application: " + sentence});
    QCOMPARE(folderTree(temp.path()), before);
    QCOMPARE(listed(dir), listed_before);
}

// What is said of the backups one move left where they were is bounded,
// however many they are: one sentence for each reason, in the order the
// reasons first came. A reason of up to three backups names them, one of
// more gives their number, and after three reasons the rest are counted
// together. The log has a sentence for each backup (TrashBackup).
void BackupListTest::backupsNotMovedAreSaidInOneLineForEachReason()
{
    const QString no_trash = "there is no trash on this disk";
    const QString full = "the trash is full";
    QCOMPARE(BackupsLeftText({}), QStringList());
    QCOMPARE(BackupsLeftText(std::vector<BackupLeft>{{"data-backup-1.2.0", no_trash}}),
             QStringList{"The backup 'data-backup-1.2.0' is not moved to the trash: there is no "
                         "trash on this disk."});
    QCOMPARE(BackupsLeftText(std::vector<BackupLeft>{
                 {"data-backup-1.2.0", no_trash},
                 {"data-backup-1.2.1", no_trash},
                 {"data-backup-1.2.2", no_trash},
             }),
             QStringList{"The backups 'data-backup-1.2.0', 'data-backup-1.2.1', "
                         "'data-backup-1.2.2' are not moved to the trash: there is no trash on "
                         "this disk."});

    std::vector<BackupLeft> twenty;
    for (int i = 0; i < 20; ++i) {
        twenty.push_back({QString("data-backup-1.2.%1").arg(i), no_trash});
    }
    QCOMPARE(BackupsLeftText(twenty),
             QStringList{"20 backups are not moved to the trash: there is no trash on this disk. "
                         "The log names each one."});

    // Two reasons, in the order they first came, whatever the order of
    // the backups.
    twenty[1].reason = full;
    twenty[7].reason = full;
    QCOMPARE(BackupsLeftText(twenty),
             QStringList({"18 backups are not moved to the trash: there is no trash on this "
                          "disk. The log names each one.",
                          "The backups 'data-backup-1.2.1', 'data-backup-1.2.7' are not moved to "
                          "the trash: the trash is full."}));

    // A reason of its own for each backup: three are said, the others
    // counted.
    for (int i = 0; i < 20; ++i) {
        twenty[size_t(i)].reason = QString("could not read what '/profile/data-backup-1.2.%1' is")
                                       .arg(i);
    }
    QCOMPARE(BackupsLeftText(twenty),
             QStringList({"The backup 'data-backup-1.2.0' is not moved to the trash: could not "
                          "read what '/profile/data-backup-1.2.0' is.",
                          "The backup 'data-backup-1.2.1' is not moved to the trash: could not "
                          "read what '/profile/data-backup-1.2.1' is.",
                          "The backup 'data-backup-1.2.2' is not moved to the trash: could not "
                          "read what '/profile/data-backup-1.2.2' is.",
                          "17 more backups are not moved to the trash, for other reasons. The "
                          "log names each one."}));
}

// The trash of the system, where a test can keep it to itself: on Linux Qt
// moves a folder into $XDG_DATA_HOME/Trash by one rename, and here that is
// a folder of the test's temporary directory, beside the data directory and
// so on one file system with it. The backup is there afterwards, whole, and
// the list no longer has it. Where the trash would be is checked before
// anything is handed to it.
void BackupListTest::systemTrashTakesABackupWhole()
{
#ifndef Q_OS_LINUX
    QSKIP("only on Linux can a test keep the system's trash inside its temporary directory");
#else
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    QVERIFY(QDir(temp.path()).mkpath("profile"));
    QVERIFY(QDir(temp.path()).mkpath("xdg-data"));
    const QDir dir(temp.filePath("profile"));
    const QString xdg = temp.filePath("xdg-data");
    writeTestBackup(dir, "data-backup-1.2.0", 20);
    writeTestBackup(dir, "data-backup-1.2.1", 10);
    QVERIFY(dir.mkpath("data-backup-1.2.0/folder"));
    writeBackupFile(dir.filePath("data-backup-1.2.0/folder/file"), "in a folder");
    const QStringList chosen = folderTree(dir.filePath("data-backup-1.2.0"));

    const bool was_set = qEnvironmentVariableIsSet("XDG_DATA_HOME");
    const QByteArray was = qgetenv("XDG_DATA_HOME");
    const bool test_mode = QStandardPaths::isTestModeEnabled();
    const auto restore = qScopeGuard([&] {
        was_set ? qputenv("XDG_DATA_HOME", was) : qunsetenv("XDG_DATA_HOME");
        QStandardPaths::setTestModeEnabled(test_mode);
    });
    QStandardPaths::setTestModeEnabled(false);
    qputenv("XDG_DATA_HOME", QFile::encodeName(xdg));
    // Qt's trash is "Trash" under this location. Nothing is handed to it
    // unless that is inside the temporary directory.
    QCOMPARE(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation), xdg);

    QCOMPARE(outcome(TrashBackup(dir, "data-backup-1.2.0")), QString("trashed"));
    QCOMPARE(listed(dir), QStringList{"data-backup-1.2.1 | 1.2.1 | 2 files | 30 bytes | "});
    QVERIFY(!QFileInfo::exists(dir.filePath("data-backup-1.2.0")));
    const QString in_trash = QDir(xdg).filePath("Trash/files/data-backup-1.2.0");
    QStringList trashed = folderTree(in_trash);
    trashed.replaceInStrings(in_trash, dir.filePath("data-backup-1.2.0"));
    QCOMPARE(trashed, chosen);
    QVERIFY(QFileInfo::exists(QDir(xdg).filePath("Trash/info/data-backup-1.2.0.trashinfo")));
#endif
}

ACQ_TEST_GUILESS_MAIN(BackupListTest)
#include "tst_backuplist.moc"
