// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "ui/backupsdialog.h"

#include <QDialogButtonBox>
#include <QGuiApplication>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QShowEvent>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <utility>

namespace {

    enum Column { Version, Made, Size, Folder, Note };

    // A row's backup: its place among the backups as they were last read.
    constexpr int kBackupRole = Qt::UserRole;

} // namespace

BackupsDialog::BackupsDialog(const QDir &app_data_dir, QWidget *parent)
    : QDialog(parent)
    , m_app_data_dir(app_data_dir.absolutePath())
    , m_rows(new QTreeWidget(this))
    , m_total(new QLabel(this))
    , m_failures(new QLabel(this))
    , m_delete(new QPushButton("Delete selected...", this))
{
    setObjectName("backupsDialog");
    setWindowTitle("Backups");
    resize(760, 420);

    auto *about = new QLabel("When a new version of Acquisition first starts, it copies its data "
                             "folder before it changes anything in it. These are the copies. "
                             "Acquisition removes none of them by itself.",
                             this);
    about->setWordWrap(true);

    m_rows->setObjectName("backupRows");
    m_rows->setRootIsDecorated(false);
    m_rows->setUniformRowHeights(true);
    m_rows->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_rows->setHeaderLabels({"Version", "Made", "Size", "Folder", "Note"});
    m_rows->header()->setSectionResizeMode(QHeaderView::ResizeToContents);

    // What is shown of a path or a folder's name is shown as it is written:
    // a name may hold what a label left to decide would take for markup.
    m_total->setObjectName("backupsTotal");
    m_total->setTextFormat(Qt::PlainText);
    m_total->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_total->setWordWrap(true);
    m_failures->setObjectName("backupsNotRemoved");
    m_failures->setTextFormat(Qt::PlainText);
    m_failures->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_failures->setWordWrap(true);
    m_failures->hide();

    m_delete->setObjectName("deleteBackups");
    m_delete->setAutoDefault(false);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    buttons->addButton(m_delete, QDialogButtonBox::ActionRole);

    auto *layout = new QVBoxLayout(this);
    layout->addWidget(about);
    layout->addWidget(m_rows, 1);
    layout->addWidget(m_total);
    layout->addWidget(m_failures);
    layout->addWidget(buttons);

    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::close);
    connect(m_delete, &QPushButton::clicked, this, &BackupsDialog::DeleteSelected);
    connect(m_rows, &QTreeWidget::itemSelectionChanged, this, [this] {
        m_delete->setEnabled(!m_rows->selectedItems().isEmpty());
    });
}

void BackupsDialog::showEvent(QShowEvent *event)
{
    // Shown by the user, not put back by the window system: what an earlier
    // delete said has been read, and the folders may have changed since.
    if (!event->spontaneous()) {
        m_failures->clear();
        m_failures->hide();
        Reload();
    }
    QDialog::showEvent(event);
}

void BackupsDialog::Reload()
{
    const QString where = QDir::toNativeSeparators(m_app_data_dir.path());
    m_rows->clear();
    m_delete->setEnabled(false);
    m_backups.clear();
    auto backups = ListBackups(m_app_data_dir);
    if (!backups) {
        m_total->setText("The backups could not be listed: " + backups.error());
        return;
    }
    m_backups = std::move(*backups);
    for (size_t i = 0; i < m_backups.size(); ++i) {
        const BackupListing &backup = m_backups[i];
        auto *row = new QTreeWidgetItem(m_rows);
        row->setText(Version, backup.version);
        row->setText(Made, BackupMadeText(backup));
        row->setText(Size, BackupSizeText(backup));
        row->setTextAlignment(Size, Qt::AlignRight | Qt::AlignVCenter);
        row->setText(Folder, backup.folder);
        row->setText(Note, BackupNote(backup));
        row->setData(0, kBackupRole, qulonglong(i));
        // The data in use is shown, and is not for Delete: its row cannot
        // be selected, alone or with the others.
        if (!BackupRemovable(backup)) {
            row->setFlags(row->flags() & ~Qt::ItemIsSelectable);
        }
    }
    m_total->setText(m_backups.empty() ? "No backups in " + where
                                       : BackupsSummary(m_backups) + " in " + where);
}

void BackupsDialog::DeleteSelected()
{
    std::vector<BackupListing> chosen;
    QStringList folders;
    for (const QTreeWidgetItem *row : m_rows->selectedItems()) {
        chosen.push_back(m_backups.at(size_t(row->data(0, kBackupRole).toULongLong())));
        folders << chosen.back().folder;
    }
    if (chosen.empty()) {
        return;
    }

    // The question names the folders and the data directory as they are
    // written. Its format is set before either text is, so neither is ever
    // looked at for markup: a name can hold what reads as a tag.
    QMessageBox ask(this);
    ask.setTextFormat(Qt::PlainText);
    ask.setIcon(QMessageBox::Warning);
    ask.setWindowTitle("Delete backups");
    ask.setText(QString(folders.size() == 1 ? "Delete %1 backup, %2?" : "Delete %1 backups, %2?")
                    .arg(folders.size())
                    .arg(BackupsSizeText(chosen)));
    ask.setStandardButtons(QMessageBox::Cancel);
    ask.setInformativeText(QString("%1 removed from %2 and cannot be brought back:\n\n%3")
                               .arg(folders.size() == 1 ? "This folder is" : "These folders are",
                                    QDir::toNativeSeparators(m_app_data_dir.path()),
                                    folders.join('\n')));
    const QPushButton *confirmed = ask.addButton("Delete", QMessageBox::DestructiveRole);
    ask.setDefaultButton(QMessageBox::Cancel);
    ask.setEscapeButton(QMessageBox::Cancel);
    ask.exec();
    if (ask.clickedButton() != confirmed) {
        return;
    }

    // Each of them, whatever became of the one before: one that could not
    // be removed does not keep the others.
    QStringList failures;
    QGuiApplication::setOverrideCursor(Qt::WaitCursor);
    for (const QString &folder : folders) {
        if (const auto stopped = RemoveBackup(m_app_data_dir, folder)) {
            failures << *stopped;
        }
    }
    QGuiApplication::restoreOverrideCursor();
    Reload();
    m_failures->setText(failures.join('\n'));
    m_failures->setVisible(!failures.isEmpty());
}
