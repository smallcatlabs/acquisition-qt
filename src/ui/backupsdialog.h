// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QDialog>
#include <QDir>

#include <vector>

#include "util/databackup.h"

class QLabel;
class QPushButton;
class QTreeWidget;

// Settings > Backups... (#292): the backups of the data folder that new
// versions of Acquisition made, newest first, each with its version, when
// it was made and its size, and their total. Acquisition removes none of
// them by itself, and deletes none for good: the user selects rows here and
// moves them to the trash, after a confirmation that says how many, how
// much, and that the space is freed when the trash is emptied.
//
// What is listed, and how one is moved, is util/databackup.h's (ListBackups,
// TrashBackup); this window shows it. The list is read each time the window
// is shown and after every move. A backup the trash did not take is where
// it was: the window says which and why under the list, the log has it too,
// and beside it the window offers to open the folder the backups are in,
// for the user to remove it there. A backup that was refused, because the
// data folder came to use it after the list was read, is said too, and with
// no such offer: it is not for removing by hand, and the list, read again,
// shows it as in use. `trash` is the system's trash; a test hands in its
// own.
class BackupsDialog : public QDialog
{
    Q_OBJECT
public:
    explicit BackupsDialog(const QDir &app_data_dir,
                           QWidget *parent = nullptr,
                           BackupTrash trash = &MoveToSystemTrash);

protected:
    void showEvent(QShowEvent *event) override;

private:
    // Reads the backups and shows them in place of the rows there were.
    void Reload();
    // Asks, and moves the selected rows' backups to the trash if the answer
    // is yes.
    void TrashSelected();
    // Says which backups were not moved and why: the ones TrashBackup
    // refused, and the ones the trash did not take. What is said is bounded
    // however many they are (BackupsLeftText), so that it does not push the
    // buttons off the screen. The folder is offered when the trash did not
    // take one, and only then. With neither, nothing is said and nothing
    // offered.
    void SayNotMoved(const std::vector<BackupLeft> &refused,
                     const std::vector<BackupLeft> &not_taken);
    // Opens the folder the backups are in, in the system's file manager.
    void OpenFolder();

    const QDir m_app_data_dir;
    const BackupTrash m_trash;
    // The backups as last read; the rows show these.
    std::vector<BackupListing> m_backups;
    QTreeWidget *m_rows;
    QLabel *m_total;
    QLabel *m_failures;
    QPushButton *m_open_folder;
    QPushButton *m_move;
};
