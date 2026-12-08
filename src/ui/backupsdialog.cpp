// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "ui/backupsdialog.h"

#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QShowEvent>
#include <QTreeWidget>
#include <QUrl>
#include <QVBoxLayout>

#include <utility>
#include <variant>

namespace {

    enum Column { Version, Made, Size, Folder, Note };

    // A row's backup: its place among the backups as they were last read.
    constexpr int kBackupRole = Qt::UserRole;

    // The backups of one move that are still where they were, each by the
    // sentence TrashBackup gave, sorted by which outcome it was.
    struct NotMoved
    {
        void operator()(const BackupTrashed &) {}
        void operator()(const BackupRefused &backup) { refused << backup.reason; }
        void operator()(const BackupNotTaken &backup) { not_taken << backup.reason; }

        QStringList refused;
        QStringList not_taken;
    };

} // namespace

BackupsDialog::BackupsDialog(const QDir &app_data_dir, QWidget *parent, BackupTrash trash)
    : QDialog(parent)
    , m_app_data_dir(app_data_dir.absolutePath())
    , m_trash(std::move(trash))
    , m_rows(new QTreeWidget(this))
    , m_total(new QLabel(this))
    , m_failures(new QLabel(this))
    , m_open_folder(new QPushButton("Open folder", this))
    , m_move(new QPushButton("Move to trash...", this))
{
    setObjectName("backupsDialog");
    setWindowTitle("Backups");
    resize(760, 420);

    auto *about = new QLabel("When a new version of Acquisition first starts, it copies its data "
                             "folder before it changes anything in it. These are the copies. "
                             "Acquisition removes none of them by itself. The ones you choose "
                             "here are moved to the trash, and the space they use is freed when "
                             "you empty the trash.",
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
    m_failures->setObjectName("backupsNotMoved");
    m_failures->setTextFormat(Qt::PlainText);
    m_failures->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_failures->setWordWrap(true);
    m_open_folder->setObjectName("openBackupsFolder");
    m_open_folder->setAutoDefault(false);
    auto *offer = new QHBoxLayout;
    offer->addWidget(m_open_folder);
    offer->addStretch(1);
    SayNotMoved({}, {});

    m_move->setObjectName("trashBackups");
    m_move->setAutoDefault(false);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    buttons->addButton(m_move, QDialogButtonBox::ActionRole);

    auto *layout = new QVBoxLayout(this);
    layout->addWidget(about);
    layout->addWidget(m_rows, 1);
    layout->addWidget(m_total);
    layout->addWidget(m_failures);
    layout->addLayout(offer);
    layout->addWidget(buttons);

    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::close);
    connect(m_move, &QPushButton::clicked, this, &BackupsDialog::TrashSelected);
    connect(m_open_folder, &QPushButton::clicked, this, &BackupsDialog::OpenFolder);
    connect(m_rows, &QTreeWidget::itemSelectionChanged, this, [this] {
        m_move->setEnabled(!m_rows->selectedItems().isEmpty());
    });
}

void BackupsDialog::showEvent(QShowEvent *event)
{
    // Shown by the user, not put back by the window system: what an earlier
    // move said has been read, and the folders may have changed since.
    if (!event->spontaneous()) {
        SayNotMoved({}, {});
        Reload();
    }
    QDialog::showEvent(event);
}

void BackupsDialog::Reload()
{
    const QString where = QDir::toNativeSeparators(m_app_data_dir.path());
    m_rows->clear();
    m_move->setEnabled(false);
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
        // The data in use is shown, and is not for the trash: its row
        // cannot be selected, alone or with the others.
        if (!BackupRemovable(backup)) {
            row->setFlags(row->flags() & ~Qt::ItemIsSelectable);
        }
    }
    m_total->setText(m_backups.empty() ? "No backups in " + where
                                       : BackupsSummary(m_backups) + " in " + where);
}

void BackupsDialog::TrashSelected()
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
    const bool one = folders.size() == 1;
    QMessageBox ask(this);
    ask.setTextFormat(Qt::PlainText);
    ask.setIcon(QMessageBox::Question);
    ask.setWindowTitle("Move backups to the trash");
    ask.setText(
        QString(one ? "Move %1 backup, %2, to the trash?" : "Move %1 backups, %2, to the trash?")
            .arg(folders.size())
            .arg(BackupsSizeText(chosen)));
    ask.setStandardButtons(QMessageBox::Cancel);
    ask.setInformativeText(
        QString("%1 moved from %2 to the trash, and can be brought back from there. The space "
                "%3 is freed when the trash is emptied:\n\n%4")
            .arg(one ? "This folder is" : "These folders are",
                 QDir::toNativeSeparators(m_app_data_dir.path()),
                 one ? "it uses" : "they use",
                 folders.join('\n')));
    const QPushButton *confirmed = ask.addButton("Move to trash", QMessageBox::AcceptRole);
    ask.setDefaultButton(QMessageBox::Cancel);
    ask.setEscapeButton(QMessageBox::Cancel);
    ask.exec();
    if (ask.clickedButton() != confirmed) {
        return;
    }

    // Each of them, whatever became of the one before: one the trash did
    // not take does not keep the others.
    NotMoved not_moved;
    QGuiApplication::setOverrideCursor(Qt::WaitCursor);
    for (const QString &folder : folders) {
        std::visit(not_moved, TrashBackup(m_app_data_dir, folder, m_trash));
    }
    QGuiApplication::restoreOverrideCursor();
    Reload();
    SayNotMoved(not_moved.refused, not_moved.not_taken);
}

void BackupsDialog::SayNotMoved(const QStringList &refused, const QStringList &not_taken)
{
    // A backup that was refused is in use by the data folder, or may be:
    // the list has been read again since, and its row now says so. It is
    // not for removing by hand, so nothing here points to the folder.
    QStringList said;
    if (!refused.isEmpty()) {
        said << refused
             << "A backup that was refused is left as it is. The list has been read again: a "
                "folder in use by the data folder says so in its Note, and cannot be selected.";
    }
    // One the trash did not take is the user's to remove: the words about
    // that and the offer of the folder are there together, or neither is.
    if (!not_taken.isEmpty()) {
        said << not_taken
             << "Nothing was deleted. To remove a backup the trash did not take, open the "
                "folder it is in.";
    }
    m_failures->setText(said.join('\n'));
    m_failures->setVisible(!said.isEmpty());
    m_open_folder->setVisible(!not_taken.isEmpty());
}

void BackupsDialog::OpenFolder()
{
    // A folder that does not open is said, in place of nothing happening.
    if (!QDesktopServices::openUrl(QUrl::fromLocalFile(m_app_data_dir.path()))) {
        m_failures->setText(m_failures->text()
                            + QString("\nThe folder '%1' could not be opened.")
                                  .arg(QDir::toNativeSeparators(m_app_data_dir.path())));
    }
}
