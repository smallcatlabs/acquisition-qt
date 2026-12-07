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
// them by itself: the user selects rows here and deletes them, after a
// confirmation that says how many and how much.
//
// What is listed, and how one is removed, is util/databackup.h's
// (ListBackups, RemoveBackup); this window shows it. The list is read each
// time the window is shown and after every delete. A backup that could not
// be removed is said under the list, and the log has it too.
class BackupsDialog : public QDialog
{
    Q_OBJECT
public:
    explicit BackupsDialog(const QDir &app_data_dir, QWidget *parent = nullptr);

protected:
    void showEvent(QShowEvent *event) override;

private:
    // Reads the backups and shows them in place of the rows there were.
    void Reload();
    // Asks, and removes the selected rows' backups if the answer is yes.
    void DeleteSelected();

    const QDir m_app_data_dir;
    // The backups as last read; the rows show these.
    std::vector<BackupListing> m_backups;
    QTreeWidget *m_rows;
    QLabel *m_total;
    QLabel *m_failures;
    QPushButton *m_delete;
};
