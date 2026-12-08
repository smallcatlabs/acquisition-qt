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

#include <algorithm>
#include <utility>
#include <variant>
#include <vector>

namespace {

    enum Column { Version, Made, Size, Folder, Note };

    // A row's backup: its place among the backups as they were last read.
    constexpr int kBackupRole = Qt::UserRole;

    // How many of the chosen folders the question names in its text. A
    // message box's text does not scroll, and a box that names sixty is
    // taller than a screen, with its buttons off it.
    constexpr qsizetype kFoldersNamedInQuestion = 10;

    // Puts the backup `folder` among those its move left where they were,
    // with the reason TrashBackup gave, by which outcome it was.
    struct SortLeft
    {
        void operator()(const BackupTrashed &) const {}
        void operator()(const BackupRefused &no) const { refused.push_back({folder, no.reason}); }
        void operator()(const BackupNotTaken &no) const
        {
            not_taken.push_back({folder, no.reason});
        }

        const QString &folder;
        std::vector<BackupLeft> &refused;
        std::vector<BackupLeft> &not_taken;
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
    // The selected rows as the view gives them, which leaves out a row that
    // cannot be selected (a row asked whether it is selected does not, once
    // everything was selected). From the top: what is said of them names
    // them in the order the list has them.
    std::vector<size_t> rows;
    for (const QTreeWidgetItem *row : m_rows->selectedItems()) {
        rows.push_back(size_t(row->data(0, kBackupRole).toULongLong()));
    }
    std::ranges::sort(rows);
    std::vector<BackupListing> chosen;
    QStringList folders;
    for (const size_t row : rows) {
        chosen.push_back(m_backups.at(row));
        folders << chosen.back().folder;
    }
    if (chosen.empty()) {
        return;
    }

    // The question names the folders and the data directory as they are
    // written. Its format is set before either text is, so neither is ever
    // looked at for markup: a name can hold what reads as a tag.
    //
    // It names all of up to ten folders. Of more it names the first ten and
    // says how many more there are, and every name is in its details, which
    // are plain text too, and scroll.
    QStringList named = folders.mid(0, kFoldersNamedInQuestion);
    if (folders.size() > named.size()) {
        named << QString("and %1 more (\"Show Details...\" lists all %2)")
                     .arg(folders.size() - named.size())
                     .arg(folders.size());
    }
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
                 named.join('\n')));
    if (folders.size() > kFoldersNamedInQuestion) {
        ask.setDetailedText(folders.join('\n'));
    }
    const QPushButton *confirmed = ask.addButton("Move to trash", QMessageBox::AcceptRole);
    ask.setDefaultButton(QMessageBox::Cancel);
    ask.setEscapeButton(QMessageBox::Cancel);
    ask.exec();
    if (ask.clickedButton() != confirmed) {
        return;
    }

    // Each of them, whatever became of the one before: one the trash did
    // not take does not keep the others.
    std::vector<BackupLeft> refused;
    std::vector<BackupLeft> not_taken;
    QGuiApplication::setOverrideCursor(Qt::WaitCursor);
    for (const QString &folder : folders) {
        std::visit(SortLeft{folder, refused, not_taken},
                   TrashBackup(m_app_data_dir, folder, m_trash));
    }
    QGuiApplication::restoreOverrideCursor();
    Reload();
    SayNotMoved(refused, not_taken);
}

void BackupsDialog::SayNotMoved(const std::vector<BackupLeft> &refused,
                                const std::vector<BackupLeft> &not_taken)
{
    // A backup that was refused is in use by the data folder, or may be:
    // the list has been read again since, and its row now says so. It is
    // not for removing by hand, so nothing here points to the folder.
    QStringList said;
    if (!refused.empty()) {
        said << BackupsLeftText(refused)
             << "A backup that was refused is left as it is. The list has been read again: a "
                "folder in use by the data folder says so in its Note, and cannot be selected.";
    }
    // One the trash did not take is the user's to remove: the words about
    // that and the offer of the folder are there together, or neither is.
    if (!not_taken.empty()) {
        said << BackupsLeftText(not_taken)
             << "Nothing was deleted. To remove a backup the trash did not take, open the "
                "folder it is in.";
    }
    m_failures->setText(said.join('\n'));
    m_failures->setVisible(!said.isEmpty());
    m_open_folder->setVisible(!not_taken.empty());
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
