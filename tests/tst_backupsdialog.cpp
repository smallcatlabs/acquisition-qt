// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include <QTest>

#include <QAbstractButton>
#include <QApplication>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QTemporaryDir>
#include <QTextDocumentFragment>
#include <QTimer>
#include <QTreeWidget>
#include <QUrl>

#include <expected>
#include <filesystem>
#include <functional>
#include <system_error>

#include <spdlog/spdlog.h>

#include "backupfixture.h"
#include "logcapture.h"
#include "testsuite.h"
#include "ui/backupsdialog.h"
#include "viewtranscript.h"

// Settings > Backups... (#292), the window alone, over a temporary data
// directory: what it lists, and that it moves to the trash what the user
// selected and confirmed, and nothing else. What is a backup and how one is
// moved is tst_backuplist's. The trash of every window here is a folder of
// the test's own (TestTrash), never the system's.
class BackupsDialogTest : public QObject
{
    Q_OBJECT

private slots:
    void backupsAreListedNewestFirstWithTheirTotal();
    void nothingToListIsSaid();
    void dataDirectoryThatCannotBeReadIsSaid();
    void moveNeedsASelection();
    void moveAsksFirstAndCancelMovesNothing();
    void questionNamesAFewOfManyAndKeepsTheRestInItsDetails();
    void confirmedMovePutsTheSelectedInTheTrashAndReadsTheListAgain();
    void backupTheTrashDoesNotTakeIsSaidWithAWayToItsFolder();
    void manyBackupsNotMovedAreSaidInOneLineForEachReason();
    void backupThatCameIntoUseSinceTheListWasReadIsRefusedWithNoWayToItsFolder();
    void listIsReadAgainWhenTheWindowIsShownAgain();
    void sizeThatIsNotKnownIsSaidInTheRowTheTotalAndTheQuestion();
    void backupsThatCannotBeLookedAtAreShownAndNotOffered();
    void folderWhoseNameIsNotTextCannotBeChosenAndAnotherIsNotMovedForIt();
    void folderInUseByTheDataFolderCannotBeChosen_data();
    void folderInUseByTheDataFolderCannotBeChosen();
    void namesThatReadAsMarkupAreShownAsTheyAre();
};

// Receives the folders QDesktopServices would open, so that no file manager
// is started by a test.
class FolderCatcher : public QObject
{
    Q_OBJECT

public:
    FolderCatcher() { QDesktopServices::setUrlHandler("file", this, "open"); }
    ~FolderCatcher() override { QDesktopServices::unsetUrlHandler("file"); }

    QList<QUrl> urls;

public slots:
    void open(const QUrl &url) { urls.append(url); }
};

namespace {

    // The window's parts, by the names it gives them.
    struct Parts
    {
        explicit Parts(BackupsDialog &dialog)
            : rows(dialog.findChild<QTreeWidget *>("backupRows"))
            , total(dialog.findChild<QLabel *>("backupsTotal"))
            , failures(dialog.findChild<QLabel *>("backupsNotMoved"))
            , open(dialog.findChild<QPushButton *>("openBackupsFolder"))
            , remove(dialog.findChild<QPushButton *>("trashBackups"))
        {}

        bool all() const { return rows && total && failures && open && remove; }

        // The rows, each as "version | size | folder | note": every column
        // but the date.
        QStringList lines() const
        {
            QStringList lines;
            for (int i = 0; i < rows->topLevelItemCount(); ++i) {
                const QTreeWidgetItem *row = rows->topLevelItem(i);
                lines << QStringList({row->text(0), row->text(2), row->text(3), row->text(4)})
                             .join(" | ");
            }
            return lines;
        }

        void select(const QStringList &folders) const
        {
            rows->clearSelection();
            for (int i = 0; i < rows->topLevelItemCount(); ++i) {
                QTreeWidgetItem *row = rows->topLevelItem(i);
                row->setSelected(folders.contains(row->text(3)));
            }
        }

        QTreeWidget *rows;
        QLabel *total;
        QLabel *failures;
        QPushButton *open;
        QPushButton *remove;
    };

    // What a label draws: its text as it is, or, where the label takes the
    // text for markup (by Qt's own rule for a label left to decide), what
    // the markup reads as.
    QString drawn(const QLabel &label)
    {
        const bool markup = (label.textFormat() == Qt::RichText)
                            || ((label.textFormat() == Qt::AutoText)
                                && Qt::mightBeRichText(label.text()));
        return markup ? QTextDocumentFragment::fromHtml(label.text()).toPlainText() : label.text();
    }

    // What the confirmation said, and whether it was shown at all.
    struct Asked
    {
        bool shown{false};
        QString text;
        QString detail;
    };

    // Presses "Move to trash..." and answers the confirmation by the button
    // labelled `choice`, after `look` has seen it standing.
    Asked pressMove(QPushButton &remove,
                    const QString &choice,
                    const std::function<void(QMessageBox &)> &look = {})
    {
        Asked asked;
        QTimer poll;
        poll.setInterval(10);
        QObject::connect(&poll, &QTimer::timeout, [&] {
            auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
            if (!box) {
                return;
            }
            poll.stop();
            asked.shown = true;
            asked.text = box->text();
            asked.detail = box->informativeText();
            if (look) {
                look(*box);
            }
            for (QAbstractButton *button : box->buttons()) {
                if (button->text().remove('&') == choice) {
                    button->click();
                    return;
                }
            }
            asked.text += " (no button '" + choice + "')";
            box->reject();
        });
        poll.start();
        remove.click();
        return asked;
    }

    // Three backups, of 30, 1034 and 2058 bytes, the largest the newest.
    void writeThree(const QDir &dir)
    {
        writeTestBackup(dir, "data-backup-1.2.0", 300);
        writeTestBackup(dir, "data-backup-UNKNOWN-VERSION", 200, 1024);
        writeTestBackup(dir, "data-backup-1.2.1-beta.2", 100, 2048);
    }

    const QStringList kThree{"1.2.1-beta.2 | 2.0 kB | data-backup-1.2.1-beta.2 | ",
                             " | 1.0 kB | data-backup-UNKNOWN-VERSION | ",
                             "1.2.0 | 30 bytes | data-backup-1.2.0 | "};

} // namespace

void BackupsDialogTest::backupsAreListedNewestFirstWithTheirTotal()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QDir dir(temp.path());
    QVERIFY(dir.mkpath("data"));
    writeThree(dir);

    TestTrash trash;
    BackupsDialog dialog(dir, nullptr, trash.asTrash());
    QCOMPARE(dialog.objectName(), QString("backupsDialog"));
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog));
    const Parts parts(dialog);
    QVERIFY(parts.all());

    QStringList header;
    for (int column = 0; column < parts.rows->columnCount(); ++column) {
        header << parts.rows->headerItem()->text(column);
    }
    QCOMPARE(header, QStringList({"Version", "Made", "Size", "Folder", "Note"}));
    QCOMPARE(parts.lines(), kThree);
    // When each was made, to the minute, in local time.
    for (int i = 0; i < parts.rows->topLevelItemCount(); ++i) {
        const QTreeWidgetItem *row = parts.rows->topLevelItem(i);
        QCOMPARE(row->text(1),
                 QFileInfo(dir.filePath(row->text(3))).lastModified().toString("yyyy-MM-dd HH:mm"));
    }
    QCOMPARE(parts.total->text(),
             QString("3 backups use 3.0 kB in %1").arg(QDir::toNativeSeparators(dir.path())));
    QVERIFY(parts.failures->isHidden());
    saveTestScreenshot(dialog, "backups");
}

void BackupsDialogTest::nothingToListIsSaid()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QDir dir(temp.path());
    QVERIFY(dir.mkpath("data"));

    TestTrash trash;
    BackupsDialog dialog(dir, nullptr, trash.asTrash());
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog));
    const Parts parts(dialog);
    QVERIFY(parts.all());
    QCOMPARE(parts.rows->topLevelItemCount(), 0);
    QCOMPARE(parts.total->text(),
             QString("No backups in %1").arg(QDir::toNativeSeparators(dir.path())));
}

// A directory that cannot be read is not shown as one without backups.
void BackupsDialogTest::dataDirectoryThatCannotBeReadIsSaid()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QString missing = temp.filePath("missing");

    TestTrash trash;
    BackupsDialog dialog(QDir(missing), nullptr, trash.asTrash());
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog));
    const Parts parts(dialog);
    QVERIFY(parts.all());
    QCOMPARE(parts.rows->topLevelItemCount(), 0);
    QVERIFY2(parts.total->text().startsWith("The backups could not be listed: "),
             qPrintable(parts.total->text()));
    QVERIFY2(parts.total->text().contains(missing), qPrintable(parts.total->text()));
    QVERIFY(!parts.remove->isEnabled());
}

// "Move to trash..." is for the selected rows: with none it cannot be
// pressed, and more than one row can be selected.
void BackupsDialogTest::moveNeedsASelection()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QDir dir(temp.path());
    writeThree(dir);

    TestTrash trash;
    BackupsDialog dialog(dir, nullptr, trash.asTrash());
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog));
    const Parts parts(dialog);
    QVERIFY(parts.all());
    QCOMPARE(parts.rows->selectedItems().size(), 0);
    QVERIFY(!parts.remove->isEnabled());
    QCOMPARE(parts.remove->text(), QString("Move to trash..."));

    parts.select({"data-backup-1.2.0", "data-backup-1.2.1-beta.2"});
    QCOMPARE(parts.rows->selectedItems().size(), 2);
    QVERIFY(parts.remove->isEnabled());

    parts.select({});
    QVERIFY(!parts.remove->isEnabled());
}

// It asks before anything is moved, saying how many backups and how much,
// which, that they go to the trash and can be brought back from it, and
// that the space is freed when the trash is emptied. Cancel, the answer
// Enter and Escape give, moves nothing: the trash is handed nothing.
void BackupsDialogTest::moveAsksFirstAndCancelMovesNothing()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QDir dir(temp.path());
    QVERIFY(dir.mkpath("data"));
    writeBackupFile(dir.filePath("data/userstore-TestAccount.db"), "rows");
    writeThree(dir);
    const QStringList before = folderTree(temp.path());

    TestTrash trash;
    BackupsDialog dialog(dir, nullptr, trash.asTrash());
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog));
    const Parts parts(dialog);
    QVERIFY(parts.all());
    parts.select({"data-backup-1.2.0", "data-backup-UNKNOWN-VERSION"});

    // While the question stands, nothing is moved yet.
    QStringList standing;
    QString keys;
    const Asked asked = pressMove(*parts.remove, "Cancel", [&](QMessageBox &box) {
        standing = folderTree(temp.path());
        if (box.defaultButton() && box.escapeButton()) {
            keys = "Enter: " + box.defaultButton()->text().remove('&')
                   + ", Escape: " + box.escapeButton()->text().remove('&');
        }
    });

    QVERIFY(asked.shown);
    QCOMPARE(standing, before);
    QCOMPARE(keys, QString("Enter: Cancel, Escape: Cancel"));
    QCOMPARE(asked.text, QString("Move 2 backups, 1.0 kB, to the trash?"));
    QVERIFY2(asked.detail.contains("data-backup-1.2.0")
                 && asked.detail.contains("data-backup-UNKNOWN-VERSION")
                 && !asked.detail.contains("data-backup-1.2.1-beta.2")
                 && asked.detail.contains(QDir::toNativeSeparators(dir.path()))
                 && asked.detail.contains("to the trash")
                 && asked.detail.contains("can be brought back from there")
                 && asked.detail.contains("freed when the trash is emptied"),
             qPrintable(asked.detail));
    QCOMPARE(trash.handed, QStringList());
    QCOMPARE(folderTree(temp.path()), before);
    QCOMPARE(parts.lines(), kThree);
    QVERIFY(parts.failures->isHidden());

    // One backup is asked about as one.
    parts.select({"data-backup-1.2.0"});
    QCOMPARE(pressMove(*parts.remove, "Cancel").text,
             QString("Move 1 backup, 30 bytes, to the trash?"));
    QCOMPARE(folderTree(temp.path()), before);
    QCOMPARE(trash.handed, QStringList());
}

// The question does not grow with the number of backups chosen: it names up
// to ten of them, and with more it names the first ten, says how many more
// there are, and has every name in its details, which scroll. (Sixty names
// in the text itself made a box taller than the screen, its buttons off
// it.) The number and the size are of all of them, and so is the move.
void BackupsDialogTest::questionNamesAFewOfManyAndKeepsTheRestInItsDetails()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QDir dir(temp.path());
    QStringList names;
    for (int i = 0; i < 60; ++i) {
        names << QString("data-backup-1.%1.0").arg(i);
        writeTestBackup(dir, names.last(), 100 + i);
    }
    const QString intro = QString("These folders are moved from %1 to the trash, and can be "
                                  "brought back from there. The space they use is freed when the "
                                  "trash is emptied:")
                              .arg(QDir::toNativeSeparators(dir.path()));

    TestTrash trash;
    BackupsDialog dialog(dir, nullptr, trash.asTrash());
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog));
    const Parts parts(dialog);
    QVERIFY(parts.all());

    // Ten: all of them in the text, and no details.
    parts.select(names.mid(0, 10));
    QString details = "not looked at";
    bool cancel_is_default = false;
    const auto look = [&](QMessageBox &box) {
        details = box.detailedText();
        cancel_is_default = (box.defaultButton() == box.button(QMessageBox::Cancel))
                            && (box.escapeButton() == box.button(QMessageBox::Cancel));
    };
    Asked asked = pressMove(*parts.remove, "Cancel", look);
    QVERIFY(asked.shown);
    QCOMPARE(asked.text, QString("Move 10 backups, 300 bytes, to the trash?"));
    QCOMPARE(asked.detail.split('\n'), QStringList({intro, ""}) + names.mid(0, 10));
    QCOMPARE(details, QString());

    // Sixty: ten in the text, all sixty in the details.
    parts.rows->selectAll();
    asked = pressMove(*parts.remove, "Cancel", look);
    QVERIFY(asked.shown);
    QCOMPARE(asked.text, QString("Move 60 backups, 1.8 kB, to the trash?"));
    QCOMPARE(asked.detail.split('\n'),
             QStringList({intro, ""}) + names.mid(0, 10)
                 + QStringList{"and 50 more (\"Show Details...\" lists all 60)"});
    QCOMPARE(details.split('\n'), names);
    // The details bring a button of their own; Cancel is still the answer
    // of Enter and Escape.
    QVERIFY(cancel_is_default);
    QCOMPARE(trash.handed, QStringList());

    // Confirmed, all sixty go.
    QVERIFY(pressMove(*parts.remove, "Move to trash").shown);
    QCOMPARE(trash.handed.size(), 60);
    QCOMPARE(parts.rows->topLevelItemCount(), 0);
}

// Confirmed, the selected backups are handed to the trash, whole, and
// nothing else is; the list is then read again, so it shows what is there
// now, a backup that appeared meanwhile included.
void BackupsDialogTest::confirmedMovePutsTheSelectedInTheTrashAndReadsTheListAgain()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QDir dir(temp.path());
    QVERIFY(dir.mkpath("data"));
    writeBackupFile(dir.filePath("data/userstore-TestAccount.db"), "rows");
    writeBackupFile(dir.filePath("settings.ini"), "[General]");
    writeThree(dir);
    const QStringList kept = folderTree(dir.filePath("data"))
                             + folderTree(dir.filePath("settings.ini"))
                             + folderTree(dir.filePath("data-backup-UNKNOWN-VERSION"));

    TestTrash trash;
    BackupsDialog dialog(dir, nullptr, trash.asTrash());
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog));
    const Parts parts(dialog);
    QVERIFY(parts.all());
    QCOMPARE(parts.lines(), kThree);
    parts.select({"data-backup-1.2.0", "data-backup-1.2.1-beta.2"});
    writeTestBackup(dir, "data-backup-1.2.2", 50, 502);

    LogCapture log(spdlog::level::info);
    const Asked asked = pressMove(*parts.remove, "Move to trash");
    QVERIFY(asked.shown);
    QCOMPARE(asked.text, QString("Move 2 backups, 2.0 kB, to the trash?"));

    QStringList handed = trash.handed;
    handed.sort();
    QCOMPARE(handed,
             QStringList(
                 {dir.filePath("data-backup-1.2.0"), dir.filePath("data-backup-1.2.1-beta.2")}));
    // Each is in the trash with what it held.
    QCOMPARE(folderTree(trash.holding("data-backup-1.2.0")).size(), 3);
    QCOMPARE(folderTree(trash.holding("data-backup-1.2.1-beta.2")).size(), 3);
    QCOMPARE(dir.entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot),
             QStringList(
                 {"data", "data-backup-1.2.2", "data-backup-UNKNOWN-VERSION", "settings.ini"}));
    QCOMPARE(folderTree(dir.filePath("data")) + folderTree(dir.filePath("settings.ini"))
                 + folderTree(dir.filePath("data-backup-UNKNOWN-VERSION")),
             kept);
    QCOMPARE(parts.lines(),
             QStringList({"1.2.2 | 512 bytes | data-backup-1.2.2 | ",
                          " | 1.0 kB | data-backup-UNKNOWN-VERSION | "}));
    QCOMPARE(parts.total->text(),
             QString("2 backups use 1.5 kB in %1").arg(QDir::toNativeSeparators(dir.path())));
    QVERIFY(parts.failures->isHidden());
    QVERIFY(parts.open->isHidden());
    QVERIFY(!parts.remove->isEnabled());
    // The log names each backup moved.
    const QStringList lines = LogCapture::withLevels(log.lines());
    QCOMPARE(lines.size(), 2);
    QVERIFY2(lines.at(0).contains("data-backup-1.2.") && lines.at(0).endsWith("to the trash")
                 && lines.at(1).contains("data-backup-1.2.")
                 && lines.at(1).endsWith("to the trash"),
             qPrintable(lines.join('\n')));
}

// A trash that does not take a backup: the window says which backup and
// why, that nothing was deleted, and offers to open the folder the backups
// are in; the log has each failure. Each selected backup is still handed
// over, whatever became of the one before, every one of them is where it
// was, and the list is read again. The offer opens the data directory. A
// move that then goes through, and the window shown again, take the words
// and the offer away.
void BackupsDialogTest::backupTheTrashDoesNotTakeIsSaidWithAWayToItsFolder()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QDir dir(temp.path());
    writeThree(dir);
    const QStringList chosen = folderTree(dir.filePath("data-backup-1.2.0"))
                               + folderTree(dir.filePath("data-backup-UNKNOWN-VERSION"));

    TestTrash trash;
    trash.refusal = "there is no trash on this disk";
    BackupsDialog dialog(dir, nullptr, trash.asTrash());
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog));
    const Parts parts(dialog);
    QVERIFY(parts.all());
    QVERIFY(parts.open->isHidden());
    parts.select({"data-backup-1.2.0", "data-backup-UNKNOWN-VERSION"});
    writeTestBackup(dir, "data-backup-1.2.2", 50, 502);

    LogCapture log(spdlog::level::warn);
    QVERIFY(pressMove(*parts.remove, "Move to trash").shown);

    QCOMPARE(trash.handed.size(), 2);
    QCOMPARE(folderTree(dir.filePath("data-backup-1.2.0"))
                 + folderTree(dir.filePath("data-backup-UNKNOWN-VERSION")),
             chosen);
    QCOMPARE(parts.lines(), QStringList{"1.2.2 | 512 bytes | data-backup-1.2.2 | "} + kThree);
    QVERIFY(parts.failures->isVisible());
    // One reason, one sentence, the backups in the order of their rows.
    QCOMPARE(parts.failures->text().split('\n'),
             QStringList({"The backups 'data-backup-UNKNOWN-VERSION', 'data-backup-1.2.0' are not "
                          "moved to the trash: there is no trash on this disk.",
                          "Nothing was deleted. To remove a backup the trash did not take, open "
                          "the folder it is in."}));
    // The log has a sentence for each.
    QCOMPARE(LogCapture::withLevels(log.lines()),
             QStringList({"[warning] Application: The backup 'data-backup-UNKNOWN-VERSION' is not "
                          "moved to the trash: there is no trash on this disk.",
                          "[warning] Application: The backup 'data-backup-1.2.0' is not moved to "
                          "the trash: there is no trash on this disk."}));

    // The offer opens the folder the backups are in.
    QVERIFY(parts.open->isVisible());
    QCOMPARE(parts.open->text(), QString("Open folder"));
    {
        FolderCatcher opened;
        parts.open->click();
        QCOMPARE(opened.urls, QList<QUrl>{QUrl::fromLocalFile(dir.path())});
    }

    // A move that puts everything it was asked to in the trash says nothing.
    trash.refusal.reset();
    parts.select({"data-backup-1.2.0"});
    QVERIFY(pressMove(*parts.remove, "Move to trash").shown);
    QVERIFY(QFileInfo(trash.holding("data-backup-1.2.0")).isDir());
    QVERIFY(parts.failures->isHidden());
    QVERIFY(parts.open->isHidden());

    // Shown again, the window has forgotten what an earlier move said.
    trash.refusal = "the trash is full";
    parts.select({"data-backup-1.2.2"});
    QVERIFY(pressMove(*parts.remove, "Move to trash").shown);
    QVERIFY(parts.failures->isVisible() && parts.open->isVisible());
    dialog.hide();
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog));
    QVERIFY(parts.failures->isHidden());
    QVERIFY(parts.open->isHidden());
}

// A trash that takes nothing, with many backups chosen: what the window
// says does not grow with their number. One reason is one sentence, with
// the number of backups; the words about the folder and its button are as
// they are for one backup; the log has a sentence for each backup. Two
// reasons are two sentences.
void BackupsDialogTest::manyBackupsNotMovedAreSaidInOneLineForEachReason()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QDir dir(temp.path());
    for (int i = 0; i < 20; ++i) {
        writeTestBackup(dir, QString("data-backup-1.%1.0").arg(i), 100 + i);
    }
    const QStringList before = folderTree(dir.path());
    const QString not_deleted = "Nothing was deleted. To remove a backup the trash did not take, "
                                "open the folder it is in.";

    // The trash of this test: it takes nothing, and has two reasons.
    // Once `no_trash_for` names some backups, the others meet a full trash.
    QStringList handed;
    QStringList no_trash_for;
    const BackupTrash trash = [&](const QString &path) -> std::expected<void, QString> {
        handed << path;
        const bool full = !no_trash_for.isEmpty()
                          && !no_trash_for.contains(QFileInfo(path).fileName());
        return std::unexpected(
            QString(full ? "the trash is full" : "there is no trash on this disk"));
    };
    BackupsDialog dialog(dir, nullptr, trash);
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog));
    const Parts parts(dialog);
    QVERIFY(parts.all());
    QCOMPARE(parts.rows->topLevelItemCount(), 20);

    parts.rows->selectAll();
    LogCapture log(spdlog::level::warn);
    QVERIFY(pressMove(*parts.remove, "Move to trash").shown);
    QCOMPARE(handed.size(), 20);
    QCOMPARE(folderTree(dir.path()), before);
    QCOMPARE(parts.failures->text().split('\n'),
             QStringList({"20 backups are not moved to the trash: there is no trash on this "
                          "disk. The log names each one.",
                          not_deleted}));
    QVERIFY(parts.open->isVisible());
    QCOMPARE(parts.open->text(), QString("Open folder"));
    QCOMPARE(log.lines().size(), size_t(20));

    // Two reasons.
    no_trash_for = {"data-backup-1.0.0", "data-backup-1.2.0", "data-backup-1.3.0"};
    parts.rows->selectAll();
    QVERIFY(pressMove(*parts.remove, "Move to trash").shown);
    QCOMPARE(parts.failures->text().split('\n'),
             QStringList({"The backups 'data-backup-1.0.0', 'data-backup-1.2.0', "
                          "'data-backup-1.3.0' are not moved to the trash: there is no trash on "
                          "this disk.",
                          "17 backups are not moved to the trash: the trash is full. The log "
                          "names each one.",
                          not_deleted}));
    QVERIFY(parts.open->isVisible());
}

// The list is as it was read: a backup can come into use by the data folder
// afterwards (one store of 'data' made a link to the file in it). When the
// move is then confirmed that backup is refused, and that is not said as a
// trash that failed is: the window says why, and that the list, read again,
// now says so, and it does not offer the folder, where the user would
// remove by hand the very folder the data is in. The row can no longer be
// selected. The others chosen still go.
//
// A refusal and a trash that did not take another backup, in one move: each
// is said with its own words, and the folder is offered for the second.
void BackupsDialogTest::backupThatCameIntoUseSinceTheListWasReadIsRefusedWithNoWayToItsFolder()
{
#ifdef Q_OS_WIN
    QSKIP("a link needs a privilege on Windows");
#endif
    const QString refused_is_said = "A backup that was refused is left as it is. The list has "
                                    "been read again: a folder in use by the data folder says so "
                                    "in its Note, and cannot be selected.";
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QDir dir(temp.path());
    writeThree(dir);
    QVERIFY(dir.mkpath("data"));
    writeBackupFile(dir.filePath("data/global.db"), "its own rows");

    TestTrash trash;
    BackupsDialog dialog(dir, nullptr, trash.asTrash());
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog));
    const Parts parts(dialog);
    QVERIFY(parts.all());
    QCOMPARE(parts.lines(), kThree);
    parts.select({"data-backup-1.2.0", "data-backup-UNKNOWN-VERSION"});
    QCOMPARE(parts.rows->selectedItems().size(), 2);

    // After the list was read.
    QVERIFY(QFile::link("../data-backup-1.2.0/userstore-TestAccount.db",
                        dir.filePath("data/userstore-TestAccount.db")));
    const QStringList used = folderTree(dir.filePath("data-backup-1.2.0"));

    LogCapture log(spdlog::level::warn);
    QVERIFY(pressMove(*parts.remove, "Move to trash").shown);

    QCOMPARE(trash.handed, QStringList{dir.filePath("data-backup-UNKNOWN-VERSION")});
    QCOMPARE(folderTree(dir.filePath("data-backup-1.2.0")), used);
    const QString refusal = QString("The backup 'data-backup-1.2.0' is not moved to the trash: it "
                                    "is in use by the data folder: '%1' leads into it.")
                                .arg(dir.filePath("data/userstore-TestAccount.db"));
    QVERIFY(parts.failures->isVisible());
    QCOMPARE(parts.failures->text().split('\n'), QStringList({refusal, refused_is_said}));
    QVERIFY(parts.open->isHidden());
    QCOMPARE(LogCapture::withLevels(log.lines()), QStringList{"[warning] Application: " + refusal});
    // The list was read again: it says what the refusal said, and the row
    // is not offered any more.
    QCOMPARE(parts.lines(),
             QStringList({"1.2.1-beta.2 | 2.0 kB | data-backup-1.2.1-beta.2 | ",
                          "1.2.0 | 30 bytes | data-backup-1.2.0 | in use by the data folder"}));
    QVERIFY(!parts.rows->topLevelItem(1)->flags().testFlag(Qt::ItemIsSelectable));
    parts.rows->selectAll();
    QCOMPARE(parts.rows->selectedItems().size(), 1);

    // One refused and one the trash does not take, in one move.
    writeTestBackup(dir, "data-backup-1.2.2", 50);
    dialog.hide();
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog));
    QVERIFY(parts.failures->isHidden());
    parts.select({"data-backup-1.2.2", "data-backup-1.2.1-beta.2"});
    QCOMPARE(parts.rows->selectedItems().size(), 2);
    QVERIFY(QFile::link("../data-backup-1.2.2/global.db", dir.filePath("data/another-name.db")));
    trash.refusal = "there is no trash on this disk";
    QVERIFY(pressMove(*parts.remove, "Move to trash").shown);

    QCOMPARE(trash.handed,
             QStringList({dir.filePath("data-backup-UNKNOWN-VERSION"),
                          dir.filePath("data-backup-1.2.1-beta.2")}));
    QCOMPARE(parts.failures->text().split('\n'),
             QStringList(
                 {QString("The backup 'data-backup-1.2.2' is not moved to the trash: it is in use "
                          "by the data folder: '%1' leads into it.")
                      .arg(dir.filePath("data/another-name.db")),
                  refused_is_said,
                  "The backup 'data-backup-1.2.1-beta.2' is not moved to the trash: there is no "
                  "trash on this disk.",
                  "Nothing was deleted. To remove a backup the trash did not take, open the "
                  "folder it is in."}));
    QVERIFY(parts.open->isVisible());
    QCOMPARE(parts.lines(),
             QStringList({"1.2.2 | 30 bytes | data-backup-1.2.2 | in use by the data folder",
                          "1.2.1-beta.2 | 2.0 kB | data-backup-1.2.1-beta.2 | ",
                          "1.2.0 | 30 bytes | data-backup-1.2.0 | in use by the data folder"}));
}

// The window is kept between uses: shown again, it lists what is there
// then.
void BackupsDialogTest::listIsReadAgainWhenTheWindowIsShownAgain()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QDir dir(temp.path());
    writeThree(dir);

    TestTrash trash;
    BackupsDialog dialog(dir, nullptr, trash.asTrash());
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog));
    const Parts parts(dialog);
    QVERIFY(parts.all());
    QCOMPARE(parts.lines(), kThree);

    dialog.hide();
    writeTestBackup(dir, "data-backup-1.2.2", 50);
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog));
    QCOMPARE(parts.lines(), QStringList{"1.2.2 | 30 bytes | data-backup-1.2.2 | "} + kThree);
}

// A backup that cannot be read has no size to show: its row says "not
// known" and why, and the total and the question before a move, which add
// it to others, say "at least".
void BackupsDialogTest::sizeThatIsNotKnownIsSaidInTheRowTheTotalAndTheQuestion()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QDir dir(temp.path());
    writeThree(dir);
    const RestrictedFolder closed(dir.filePath("data-backup-UNKNOWN-VERSION"), {});
    if (!closed.enforced()) {
        QSKIP("the folder can be read without permission here (Windows, or running as root)");
    }
    const QStringList before = folderTree(dir.filePath("data-backup-1.2.0"));

    TestTrash trash;
    BackupsDialog dialog(dir, nullptr, trash.asTrash());
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog));
    const Parts parts(dialog);
    QVERIFY(parts.all());
    QCOMPARE(parts.rows->topLevelItemCount(), 3);
    const QTreeWidgetItem *unread = parts.rows->topLevelItem(1);
    QCOMPARE(unread->text(3), QString("data-backup-UNKNOWN-VERSION"));
    QCOMPARE(unread->text(2), QString("not known"));
    QVERIFY2(unread->text(4).startsWith("could not read the folder '"), qPrintable(unread->text(4)));
    QCOMPARE(parts.total->text(),
             QString("3 backups use at least 2.0 kB in %1")
                 .arg(QDir::toNativeSeparators(dir.path())));

    parts.select({"data-backup-1.2.0", "data-backup-UNKNOWN-VERSION"});
    const Asked asked = pressMove(*parts.remove, "Cancel");
    QVERIFY(asked.shown);
    QCOMPARE(asked.text, QString("Move 2 backups, at least 30 bytes, to the trash?"));
    QCOMPARE(folderTree(dir.filePath("data-backup-1.2.0")), before);

    // Without it the question is of what is known.
    parts.select({"data-backup-1.2.0"});
    QCOMPARE(pressMove(*parts.remove, "Cancel").text,
             QString("Move 1 backup, 30 bytes, to the trash?"));

    // Of it alone nothing is known, and no number is given.
    parts.select({"data-backup-UNKNOWN-VERSION"});
    QCOMPARE(pressMove(*parts.remove, "Cancel").text,
             QString("Move 1 backup, size not known, to the trash?"));
}

// A data directory that can be listed and not searched: the window does
// not say "No backups". Each name a backup has is a row with nothing known
// of it and the reason in its note, no row can be selected, and the total
// gives no number.
void BackupsDialogTest::backupsThatCannotBeLookedAtAreShownAndNotOffered()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    QVERIFY(QDir(temp.path()).mkpath("profile"));
    const QDir dir(temp.filePath("profile"));
    writeThree(dir);
    const RestrictedFolder closed(dir.path(), QFile::ReadOwner);
    if (!closed.enforced()) {
        QSKIP("the folder can be read without permission here (Windows, or running as root)");
    }

    TestTrash trash;
    BackupsDialog dialog(dir, nullptr, trash.asTrash());
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog));
    const Parts parts(dialog);
    QVERIFY(parts.all());
    QCOMPARE(parts.rows->topLevelItemCount(), 3);
    for (int i = 0; i < parts.rows->topLevelItemCount(); ++i) {
        const QTreeWidgetItem *row = parts.rows->topLevelItem(i);
        QCOMPARE(row->text(1), QString("not known"));
        QCOMPARE(row->text(2), QString("not known"));
        QVERIFY2(row->text(4).startsWith("could not read what '" + dir.filePath(row->text(3))),
                 qPrintable(row->text(4)));
        QVERIFY(!row->flags().testFlag(Qt::ItemIsSelectable));
    }
    QCOMPARE(parts.total->text(),
             QString("3 backups of a size that is not known in %1")
                 .arg(QDir::toNativeSeparators(dir.path())));

    parts.rows->selectAll();
    QCOMPARE(parts.rows->selectedItems().size(), 0);
    QVERIFY(!parts.remove->isEnabled());
}

// A folder whose name is not text (bytes that are not UTF-8) is read under
// another name, which a second folder may really have. Its row says so and
// cannot be selected; with every row selected, the folder that has the name
// goes to the trash, once, and the one whose name only reads so stays.
void BackupsDialogTest::folderWhoseNameIsNotTextCannotBeChosenAndAnotherIsNotMovedForIt()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QDir dir(temp.path());
    const FolderWhoseNameIsNotText made(dir, "data-backup-1.2.0-");
    const auto &not_text = made.path();
    if (!not_text) {
        QSKIP("no folder's name can be other than text here (Windows, or a file system that "
              "refuses the name, as on macOS)");
    }
    const QString read_as = QString("data-backup-1.2.0-") + QChar(0xFFFD);
    const QString unread = " | not known | " + read_as
                           + " | its name is not text (it holds bytes that are not UTF-8), so "
                             "it cannot be looked at or moved here";
    writeTestBackup(dir, read_as, 20, 100);

    TestTrash trash;
    BackupsDialog dialog(dir, nullptr, trash.asTrash());
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog));
    const Parts parts(dialog);
    QVERIFY(parts.all());
    QCOMPARE(parts.lines(), QStringList({" | 110 bytes | " + read_as + " | ", unread}));
    QVERIFY(!parts.rows->topLevelItem(1)->flags().testFlag(Qt::ItemIsSelectable));

    parts.rows->selectAll();
    QCOMPARE(parts.rows->selectedItems().size(), 1);
    const Asked asked = pressMove(*parts.remove, "Move to trash");
    QVERIFY(asked.shown);
    QCOMPARE(asked.text, QString("Move 1 backup, 110 bytes, to the trash?"));

    QCOMPARE(trash.handed, QStringList{dir.filePath(read_as)});
    QVERIFY(parts.failures->isHidden());
    std::error_code error;
    QVERIFY(std::filesystem::is_directory(*not_text, error));
    QVERIFY(std::filesystem::exists(*not_text / "global.db", error));
    QCOMPARE(parts.lines(), QStringList{unread});
}

// A folder the data in use is in ('data' leads to it, or one file in 'data'
// leads into it) is shown and said to be in use, and is not counted among
// the backups. Its row cannot be selected, alone or with every other row,
// so it is never moved: with everything selected, the question is of the
// others, and they alone go to the trash.
void BackupsDialogTest::folderInUseByTheDataFolderCannotBeChosen_data()
{
    QTest::addColumn<QString>("link");
    QTest::addColumn<QString>("leads_to");
    QTest::newRow("'data' leads to it") << "data" << "data-backup-UNKNOWN-VERSION";
    QTest::newRow("one file in 'data' leads into it")
        << "data/userstore-TestAccount.db"
        << "../data-backup-UNKNOWN-VERSION/userstore-TestAccount.db";
}

void BackupsDialogTest::folderInUseByTheDataFolderCannotBeChosen()
{
#ifdef Q_OS_WIN
    QSKIP("a link needs a privilege on Windows");
#endif
    QFETCH(QString, link);
    QFETCH(QString, leads_to);
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QDir dir(temp.path());
    writeThree(dir);
    if (link != "data") {
        QVERIFY(dir.mkpath("data"));
        writeBackupFile(dir.filePath("data/global.db"), "its own rows");
    }
    QVERIFY(QFile::link(leads_to, dir.filePath(link)));
    const QStringList used = folderTree(dir.filePath("data-backup-UNKNOWN-VERSION"))
                             + folderTree(dir.filePath("data"));

    TestTrash trash;
    BackupsDialog dialog(dir, nullptr, trash.asTrash());
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog));
    const Parts parts(dialog);
    QVERIFY(parts.all());
    QCOMPARE(parts.lines(),
             QStringList({"1.2.1-beta.2 | 2.0 kB | data-backup-1.2.1-beta.2 | ",
                          " | 1.0 kB | data-backup-UNKNOWN-VERSION | in use by the data folder",
                          "1.2.0 | 30 bytes | data-backup-1.2.0 | "}));
    QCOMPARE(parts.total->text(),
             QString("2 backups use 2.0 kB in %1").arg(QDir::toNativeSeparators(dir.path())));

    parts.select({"data-backup-UNKNOWN-VERSION"});
    QCOMPARE(parts.rows->selectedItems().size(), 0);
    QVERIFY(!parts.remove->isEnabled());

    parts.rows->selectAll();
    QCOMPARE(parts.rows->selectedItems().size(), 2);
    const Asked asked = pressMove(*parts.remove, "Move to trash");
    QVERIFY(asked.shown);
    QCOMPARE(asked.text, QString("Move 2 backups, 2.0 kB, to the trash?"));
    QVERIFY2(!asked.detail.contains("UNKNOWN-VERSION"), qPrintable(asked.detail));

    QCOMPARE(dir.entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot),
             QStringList({"data", "data-backup-UNKNOWN-VERSION"}));
    QCOMPARE(folderTree(dir.filePath("data-backup-UNKNOWN-VERSION"))
                 + folderTree(dir.filePath("data")),
             used);
    QCOMPARE(parts.lines(),
             QStringList{" | 1.0 kB | data-backup-UNKNOWN-VERSION | in use by the data folder"});
    QVERIFY(parts.failures->isHidden());
    // What the link leads to is still read through it.
    QFile store(dir.filePath("data/userstore-TestAccount.db"));
    QVERIFY(store.open(QIODevice::ReadOnly));
    QCOMPARE(store.readAll().size(), qsizetype(1024));
}

// A folder's name, and the path of the data directory, are shown as they
// are written, also where they read as markup: before a delete the user
// sees the name of what goes, not what a tag in it would draw. The total,
// the question with its list of folders, and what is said of a backup the
// trash did not take all show a name or a path.
void BackupsDialogTest::namesThatReadAsMarkupAreShownAsTheyAre()
{
#ifdef Q_OS_WIN
    QSKIP("'<' and '>' cannot be in a name on Windows");
#endif
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    QVERIFY(QDir(temp.path()).mkpath("<b>profile"));
    const QDir dir(temp.filePath("<b>profile"));
    const QString where = QDir::toNativeSeparators(dir.path());
    writeTestBackup(dir, "data-backup-<i>old", 100);
    writeTestBackup(dir, "data-backup-1.2.0", 300);

    TestTrash trash;
    trash.refusal = "the trash of <u>this disk is full";
    BackupsDialog dialog(dir, nullptr, trash.asTrash());
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog));
    const Parts parts(dialog);
    QVERIFY(parts.all());
    QCOMPARE(parts.rows->topLevelItem(0)->text(3), QString("data-backup-<i>old"));
    QCOMPARE(drawn(*parts.total), QString("2 backups use 60 bytes in %1").arg(where));

    parts.select({"data-backup-<i>old"});
    QStringList said;
    const Asked asked = pressMove(*parts.remove, "Move to trash", [&said](QMessageBox &box) {
        for (const QLabel *label : box.findChildren<QLabel *>()) {
            if (!label->text().isEmpty()) {
                said << drawn(*label);
            }
        }
    });
    QVERIFY(asked.shown);
    QVERIFY2(said.contains("Move 1 backup, 30 bytes, to the trash?"), qPrintable(said.join(" / ")));
    QVERIFY2(said.contains(QString("This folder is moved from %1 to the trash, and can be "
                                   "brought back from there. The space it uses is freed when "
                                   "the trash is emptied:\n\ndata-backup-<i>old")
                               .arg(where)),
             qPrintable(said.join(" / ")));

    QVERIFY(parts.failures->isVisible());
    QVERIFY2(drawn(*parts.failures)
                 .startsWith("The backup 'data-backup-<i>old' is not moved to the trash: the "
                             "trash of <u>this disk is full."),
             qPrintable(drawn(*parts.failures)));
    QCOMPARE(drawn(*parts.total), QString("2 backups use 60 bytes in %1").arg(where));
}

ACQ_TEST_MAIN(BackupsDialogTest)
#include "tst_backupsdialog.moc"
