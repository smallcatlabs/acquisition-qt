// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include <QTest>

#include <QAbstractButton>
#include <QApplication>
#include <QDateTime>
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

#include <functional>

#include <spdlog/spdlog.h>

#include "backupfixture.h"
#include "logcapture.h"
#include "testsuite.h"
#include "ui/backupsdialog.h"
#include "viewtranscript.h"

// Settings > Backups... (#292), the window alone, over a temporary data
// directory: what it lists, and that it removes what the user selected and
// confirmed, and nothing else. What is a backup and how one is removed is
// tst_backuplist's.
class BackupsDialogTest : public QObject
{
    Q_OBJECT

private slots:
    void backupsAreListedNewestFirstWithTheirTotal();
    void nothingToListIsSaid();
    void dataDirectoryThatCannotBeReadIsSaid();
    void deleteNeedsASelection();
    void deleteAsksFirstAndCancelRemovesNothing();
    void confirmedDeleteRemovesTheSelectedAndReadsTheListAgain();
    void backupThatCouldNotBeRemovedIsSaidAndTheListReadAgain();
    void listIsReadAgainWhenTheWindowIsShownAgain();
    void sizeThatIsNotKnownIsSaidInTheRowTheTotalAndTheQuestion();
    void backupsThatCannotBeLookedAtAreShownAndNotOfferedForDelete();
    void folderInUseByTheDataFolderCannotBeDeleted_data();
    void folderInUseByTheDataFolderCannotBeDeleted();
    void namesThatReadAsMarkupAreShownAsTheyAre();
};

namespace {

    // The window's parts, by the names it gives them.
    struct Parts
    {
        explicit Parts(BackupsDialog &dialog)
            : rows(dialog.findChild<QTreeWidget *>("backupRows"))
            , total(dialog.findChild<QLabel *>("backupsTotal"))
            , failures(dialog.findChild<QLabel *>("backupsNotRemoved"))
            , remove(dialog.findChild<QPushButton *>("deleteBackups"))
        {}

        bool all() const { return rows && total && failures && remove; }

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

    // Presses Delete and answers the confirmation by the button labelled
    // `choice`, after `look` has seen it standing.
    Asked pressDelete(QPushButton &remove,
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

    BackupsDialog dialog(dir);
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

    BackupsDialog dialog(dir);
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

    BackupsDialog dialog{QDir(missing)};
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

// Delete is for the selected rows: with none it cannot be pressed, and
// more than one row can be selected.
void BackupsDialogTest::deleteNeedsASelection()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QDir dir(temp.path());
    writeThree(dir);

    BackupsDialog dialog(dir);
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog));
    const Parts parts(dialog);
    QVERIFY(parts.all());
    QCOMPARE(parts.rows->selectedItems().size(), 0);
    QVERIFY(!parts.remove->isEnabled());

    parts.select({"data-backup-1.2.0", "data-backup-1.2.1-beta.2"});
    QCOMPARE(parts.rows->selectedItems().size(), 2);
    QVERIFY(parts.remove->isEnabled());

    parts.select({});
    QVERIFY(!parts.remove->isEnabled());
}

// Delete asks before anything is removed, saying how many backups and how
// much, and which. Cancel, the answer Enter and Escape give, removes
// nothing.
void BackupsDialogTest::deleteAsksFirstAndCancelRemovesNothing()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QDir dir(temp.path());
    QVERIFY(dir.mkpath("data"));
    writeBackupFile(dir.filePath("data/userstore-TestAccount.db"), "rows");
    writeThree(dir);
    const QStringList before = folderTree(temp.path());

    BackupsDialog dialog(dir);
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog));
    const Parts parts(dialog);
    QVERIFY(parts.all());
    parts.select({"data-backup-1.2.0", "data-backup-UNKNOWN-VERSION"});

    // While the question stands, nothing is removed yet.
    QStringList standing;
    QString keys;
    const Asked asked = pressDelete(*parts.remove, "Cancel", [&](QMessageBox &box) {
        standing = folderTree(temp.path());
        if (box.defaultButton() && box.escapeButton()) {
            keys = "Enter: " + box.defaultButton()->text().remove('&')
                   + ", Escape: " + box.escapeButton()->text().remove('&');
        }
    });

    QVERIFY(asked.shown);
    QCOMPARE(standing, before);
    QCOMPARE(keys, QString("Enter: Cancel, Escape: Cancel"));
    QCOMPARE(asked.text, QString("Delete 2 backups, 1.0 kB?"));
    QVERIFY2(asked.detail.contains("data-backup-1.2.0")
                 && asked.detail.contains("data-backup-UNKNOWN-VERSION")
                 && !asked.detail.contains("data-backup-1.2.1-beta.2")
                 && asked.detail.contains(QDir::toNativeSeparators(dir.path())),
             qPrintable(asked.detail));
    QCOMPARE(folderTree(temp.path()), before);
    QCOMPARE(parts.lines(), kThree);
    QVERIFY(parts.failures->isHidden());

    // One backup is asked about as one.
    parts.select({"data-backup-1.2.0"});
    QCOMPARE(pressDelete(*parts.remove, "Cancel").text, QString("Delete 1 backup, 30 bytes?"));
    QCOMPARE(folderTree(temp.path()), before);
}

// Confirmed, the selected backups are removed and nothing else is; the
// list is then read again, so it shows what is there now, a backup that
// appeared meanwhile included.
void BackupsDialogTest::confirmedDeleteRemovesTheSelectedAndReadsTheListAgain()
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

    BackupsDialog dialog(dir);
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog));
    const Parts parts(dialog);
    QVERIFY(parts.all());
    QCOMPARE(parts.lines(), kThree);
    parts.select({"data-backup-1.2.0", "data-backup-1.2.1-beta.2"});
    writeTestBackup(dir, "data-backup-1.2.2", 50, 502);

    LogCapture log(spdlog::level::info);
    const Asked asked = pressDelete(*parts.remove, "Delete");
    QVERIFY(asked.shown);
    QCOMPARE(asked.text, QString("Delete 2 backups, 2.0 kB?"));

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
    QVERIFY(!parts.remove->isEnabled());
    // The log names each backup removed.
    const QStringList lines = LogCapture::withLevels(log.lines());
    QCOMPARE(lines.size(), 2);
    QVERIFY2(lines.at(0).contains("data-backup-1.2.") && lines.at(1).contains("data-backup-1.2."),
             qPrintable(lines.join('\n')));
}

// A backup that could not be removed, here a folder of the user's own that
// holds a folder, is said in the window with its reason, and in the log.
// The others selected are removed all the same, and the list is read again.
void BackupsDialogTest::backupThatCouldNotBeRemovedIsSaidAndTheListReadAgain()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QDir dir(temp.path());
    writeThree(dir);
    writeTestBackup(dir, "data-backup-mine", 400);
    QVERIFY(dir.mkpath("data-backup-mine/photos"));
    writeBackupFile(dir.filePath("data-backup-mine/photos/one"), "kept");
    setBackupMade(dir.filePath("data-backup-mine"), 400);
    const QStringList mine = folderTree(dir.filePath("data-backup-mine"));

    BackupsDialog dialog(dir);
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog));
    const Parts parts(dialog);
    QVERIFY(parts.all());
    QCOMPARE(parts.lines(),
             kThree
                 + QStringList{
                     " | 30 bytes | data-backup-mine | holds 1 entry that is not a file"});
    parts.select({"data-backup-mine", "data-backup-1.2.0"});

    LogCapture log(spdlog::level::warn);
    QVERIFY(pressDelete(*parts.remove, "Delete").shown);

    QCOMPARE(folderTree(dir.filePath("data-backup-mine")), mine);
    QVERIFY(!dir.exists("data-backup-1.2.0"));
    QCOMPARE(parts.lines(),
             kThree.mid(0, 2)
                 + QStringList{
                     " | 30 bytes | data-backup-mine | holds 1 entry that is not a file"});
    QVERIFY(!parts.failures->isHidden());
    QVERIFY2(parts.failures->text().startsWith("The backup 'data-backup-mine' is not removed: ")
                 && parts.failures->text().contains("photos"),
             qPrintable(parts.failures->text()));
    const QStringList warned = LogCapture::withLevels(log.lines());
    QCOMPARE(warned.size(), 1);
    QVERIFY2(warned.front().contains(parts.failures->text()), qPrintable(warned.front()));

    // A delete that then removes everything it was asked to says nothing.
    QVERIFY(QFile::remove(dir.filePath("data-backup-mine/photos/one")));
    QVERIFY(dir.rmdir("data-backup-mine/photos"));
    parts.select({"data-backup-mine"});
    QVERIFY(pressDelete(*parts.remove, "Delete").shown);
    QCOMPARE(parts.lines(), kThree.mid(0, 2));
    QVERIFY(parts.failures->isHidden());
}

// The window is kept between uses: shown again, it lists what is there
// then.
void BackupsDialogTest::listIsReadAgainWhenTheWindowIsShownAgain()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QDir dir(temp.path());
    writeThree(dir);

    BackupsDialog dialog(dir);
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
// known" and why, and the total and the question before a delete, which
// add it to others, say "at least".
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

    BackupsDialog dialog(dir);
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
    const Asked asked = pressDelete(*parts.remove, "Cancel");
    QVERIFY(asked.shown);
    QCOMPARE(asked.text, QString("Delete 2 backups, at least 30 bytes?"));
    QCOMPARE(folderTree(dir.filePath("data-backup-1.2.0")), before);

    // Without it the question is of what is known.
    parts.select({"data-backup-1.2.0"});
    QCOMPARE(pressDelete(*parts.remove, "Cancel").text, QString("Delete 1 backup, 30 bytes?"));

    // Of it alone nothing is known, and no number is given.
    parts.select({"data-backup-UNKNOWN-VERSION"});
    QCOMPARE(pressDelete(*parts.remove, "Cancel").text, QString("Delete 1 backup, size not known?"));
}

// A data directory that can be listed and not searched: the window does
// not say "No backups". Each name a backup has is a row with nothing known
// of it and the reason in its note, no row can be selected, and the total
// gives no number.
void BackupsDialogTest::backupsThatCannotBeLookedAtAreShownAndNotOfferedForDelete()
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

    BackupsDialog dialog(dir);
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

// A folder the data in use is in ('data' leads to it, or one file in 'data'
// leads into it) is shown and said to be in use, and is not counted among
// the backups. Its row cannot be selected, alone or with every other row,
// so Delete never has it: with everything selected, the question is of the
// others, and they alone are removed.
void BackupsDialogTest::folderInUseByTheDataFolderCannotBeDeleted_data()
{
    QTest::addColumn<QString>("link");
    QTest::addColumn<QString>("leads_to");
    QTest::newRow("'data' leads to it") << "data" << "data-backup-UNKNOWN-VERSION";
    QTest::newRow("one file in 'data' leads into it")
        << "data/userstore-TestAccount.db"
        << "../data-backup-UNKNOWN-VERSION/userstore-TestAccount.db";
}

void BackupsDialogTest::folderInUseByTheDataFolderCannotBeDeleted()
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

    BackupsDialog dialog(dir);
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
    const Asked asked = pressDelete(*parts.remove, "Delete");
    QVERIFY(asked.shown);
    QCOMPARE(asked.text, QString("Delete 2 backups, 2.0 kB?"));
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
// the question with its list of folders, and what is said of a removal
// that failed all show a path.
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
    // A backup that holds a folder is refused, which is said with its path.
    QVERIFY(dir.mkpath("data-backup-<i>old/<u>folder"));

    BackupsDialog dialog(dir);
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog));
    const Parts parts(dialog);
    QVERIFY(parts.all());
    QCOMPARE(parts.rows->topLevelItem(0)->text(3), QString("data-backup-<i>old"));
    QCOMPARE(drawn(*parts.total), QString("2 backups use 60 bytes in %1").arg(where));

    parts.select({"data-backup-<i>old"});
    QStringList said;
    const Asked asked = pressDelete(*parts.remove, "Delete", [&said](QMessageBox &box) {
        for (const QLabel *label : box.findChildren<QLabel *>()) {
            if (!label->text().isEmpty()) {
                said << drawn(*label);
            }
        }
    });
    QVERIFY(asked.shown);
    QVERIFY2(said.contains("Delete 1 backup, 30 bytes?"), qPrintable(said.join(" / ")));
    QVERIFY2(said.contains(QString("This folder is removed from %1 and cannot be brought "
                                   "back:\n\ndata-backup-<i>old")
                               .arg(where)),
             qPrintable(said.join(" / ")));

    QVERIFY(parts.failures->isVisible());
    QVERIFY2(drawn(*parts.failures).contains(dir.filePath("data-backup-<i>old/<u>folder")),
             qPrintable(drawn(*parts.failures)));
    QCOMPARE(drawn(*parts.total), QString("2 backups use 60 bytes in %1").arg(where));
}

ACQ_TEST_MAIN(BackupsDialogTest)
#include "tst_backupsdialog.moc"
