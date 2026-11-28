// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "legacy/legacyimportflow.h"

#include <QApplication>
#include <QDateTime>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QMessageBox>
#include <QPushButton>
#include <QSaveFile>
#include <QScopeGuard>

#include "buyoutmanager.h"
#include "legacy/legacybuyoutimporter.h"
#include "util/spdlog_qt.h" // IWYU pragma: keep

namespace {

    QString legacyBuyoutAuditPath(const QDir &data_dir)
    {
        const QString timestamp = QDateTime::currentDateTimeUtc().toString("yyyyMMdd'T'HHmmss'Z'");
        const QString stem = "buyout-import-" + timestamp;
        QString path = data_dir.filePath(stem + ".xlsx");
        int suffix = 2;
        while (QFileInfo::exists(path)) {
            path = data_dir.filePath(QString("%1-%2.xlsx").arg(stem).arg(suffix++));
        }
        return path;
    }

    bool copyPlanFile(const QString &source_path, const QString &destination_path, QString &error)
    {
        QFile source(source_path);
        if (!source.open(QIODevice::ReadOnly)) {
            error = source.errorString();
            return false;
        }
        const QByteArray contents = source.readAll();
        if (source.error() != QFileDevice::NoError) {
            error = source.errorString();
            return false;
        }
        source.close();

        QSaveFile destination(destination_path);
        if (!destination.open(QIODevice::WriteOnly)) {
            error = destination.errorString();
            return false;
        }
        if (destination.write(contents) != contents.size() || !destination.commit()) {
            error = destination.errorString();
            return false;
        }
        return true;
    }

    bool showActionPrompt(QWidget *parent,
                          QMessageBox::Icon icon,
                          const QString &title,
                          const QString &text,
                          const QString &informative_text,
                          const QString &accept_text)
    {
        QMessageBox dialog(parent);
        dialog.setWindowTitle(title);
        dialog.setIcon(icon);
        dialog.setText(text);
        dialog.setInformativeText(informative_text);
        QPushButton *const accept = dialog.addButton(accept_text, QMessageBox::AcceptRole);
        accept->setMinimumWidth(accept->sizeHint().width());
        QPushButton *const cancel = dialog.addButton(QMessageBox::Cancel);
        dialog.setDefaultButton(cancel);
        dialog.exec();
        return dialog.clickedButton() == accept;
    }

    // An import writes buyouts, which nothing may do while they are not
    // loaded (#257). BuyoutManager refuses the plan and the write by
    // itself; this only says so before the user chooses a file. Returns
    // true, after telling the user, when the import must not start.
    bool refuseImportWithoutBuyouts(QWidget *parent, const BuyoutManager &buyout_manager)
    {
        if (buyout_manager.BuyoutsLoaded()) {
            return false;
        }
        QMessageBox::warning(parent,
                             QObject::tr("Legacy buyout import"),
                             QObject::tr("Acquisition cannot save prices in this session, so "
                                         "it cannot import buyouts.\n\nThe log file says why."),
                             QMessageBox::Ok);
        return true;
    }

    bool confirmLegacyBuyoutWrite(QWidget *parent)
    {
        return showActionPrompt(
            parent,
            QMessageBox::Warning,
            QObject::tr("Confirm legacy buyout import"),
            QObject::tr("Import buyouts into the current account?"),
            QObject::tr("This will write the selected buyouts to the current account's data "
                        "file. Are you sure you want to continue?"),
            QObject::tr("Import buyouts"));
    }

    // Applies the plan and, when prices were written, lets the caller
    // follow up, all in one buyout batch (#295): the window sees the import
    // as one change, after what it recomputes from the new prices.
    LegacyBuyoutApplyReport applyImport(const LegacyImportContext &context,
                                        LegacyBuyoutImporter &importer,
                                        const QString &plan_path)
    {
        const BuyoutBatch batch(context.buyout_manager);
        LegacyBuyoutApplyReport report = importer.applyPlan(plan_path);
        if (report.success && (report.imported > 0)) {
            context.imported();
        }
        return report;
    }

} // namespace

void RecoverLegacyBuyouts(const LegacyImportContext &context)
{
    if (refuseImportWithoutBuyouts(context.parent, context.buyout_manager)) {
        return;
    }
    if (!showActionPrompt(
            context.parent,
            QMessageBox::Information,
            QObject::tr("Recover legacy buyouts"),
            QObject::tr("Select a data file containing legacy buyouts."),
            QObject::tr("Choose an Acquisition data file from before version 0.16 that contains "
                        "the buyouts you want to recover."),
            QObject::tr("Choose data file…"))) {
        return;
    }

    const QString file_name
        = QFileDialog::getOpenFileName(context.parent,
                                       QObject::tr("Open Acquisition data file"),
                                       QDir::toNativeSeparators(context.data_dir.absolutePath()),
                                       QObject::tr("Acquisition database files (*)"));
    if (file_name.isEmpty()) {
        return;
    }

    const QString plan_path = legacyBuyoutAuditPath(context.data_dir);
    LegacyBuyoutImporter importer(context.buyout_manager,
                                  context.stash_repo,
                                  context.character_repo,
                                  context.realm,
                                  context.league);
    QApplication::setOverrideCursor(Qt::WaitCursor);
    auto restore_cursor = qScopeGuard([] { QApplication::restoreOverrideCursor(); });
    const LegacyBuyoutPlanReport plan = importer.createPlan(file_name, plan_path);
    if (!plan.success) {
        spdlog::info("Legacy buyout planning failed for '{}': {}", file_name, plan.error);
        QMessageBox::warning(context.parent, QObject::tr("Legacy buyout import"), plan.error);
        return;
    }
    QApplication::restoreOverrideCursor();
    restore_cursor.dismiss();

    QMessageBox choice(context.parent);
    choice.setWindowTitle(QObject::tr("Legacy buyout import"));
    choice.setIcon(QMessageBox::Information);
    choice.setText(plan.summary());
    choice.setInformativeText(
        QObject::tr(
            "Import works best immediately after a full refresh of stashes and characters.\n\n"
            "The audit plan is saved at:\n%1")
            .arg(QDir::toNativeSeparators(plan_path)));
    QPushButton *const import_now = choice.addButton(QObject::tr("Import now"),
                                                     QMessageBox::AcceptRole);
    QPushButton *const save_plan = choice.addButton(QObject::tr("Save plan for review…"),
                                                    QMessageBox::ActionRole);
    save_plan->setMinimumWidth(save_plan->sizeHint().width());
    QPushButton *const cancel = choice.addButton(QMessageBox::Cancel);
    choice.setDefaultButton(cancel);
    choice.exec();

    if (choice.clickedButton() == save_plan) {
        const QString destination
            = QFileDialog::getSaveFileName(context.parent,
                                           QObject::tr("Save legacy buyout plan"),
                                           QDir::toNativeSeparators(
                                               QFileInfo(file_name).dir().filePath(
                                                   QFileInfo(plan_path).fileName())),
                                           QObject::tr("Excel workbooks (*.xlsx)"));
        if (destination.isEmpty()) {
            return;
        }
        QString copy_error;
        if (!copyPlanFile(plan_path, destination, copy_error)) {
            QMessageBox::warning(context.parent,
                                 QObject::tr("Legacy buyout import"),
                                 QObject::tr("Could not save the plan: %1").arg(copy_error));
            return;
        }
        QMessageBox::information(context.parent,
                                 QObject::tr("Legacy buyout import"),
                                 QObject::tr("The editable plan was saved to:\n%1")
                                     .arg(QDir::toNativeSeparators(destination)));
        return;
    }
    if (choice.clickedButton() != import_now) {
        return;
    }
    if (!confirmLegacyBuyoutWrite(context.parent)) {
        return;
    }

    QApplication::setOverrideCursor(Qt::WaitCursor);
    auto restore_apply_cursor = qScopeGuard([] { QApplication::restoreOverrideCursor(); });
    const LegacyBuyoutApplyReport report = applyImport(context, importer, plan_path);
    if (!report.success) {
        spdlog::error("Legacy buyout plan apply failed for '{}': {}", plan_path, report.error);
        QMessageBox::warning(context.parent,
                             QObject::tr("Legacy buyout import"),
                             report.error + "\n\n" + report.summary());
        return;
    }
    QApplication::restoreOverrideCursor();
    restore_apply_cursor.dismiss();
    QString log_summary = report.summary();
    log_summary.replace('\n', ", ");
    spdlog::info("Legacy buyout import from '{}' via '{}': {}", file_name, plan_path, log_summary);
    if (report.warning.isEmpty()) {
        QMessageBox::information(context.parent,
                                 QObject::tr("Legacy buyout import"),
                                 report.summary());
    } else {
        spdlog::warn("Legacy buyout import: {}", report.warning);
        QMessageBox::warning(context.parent,
                             QObject::tr("Legacy buyout import"),
                             report.summary() + "\n\n" + report.warning);
    }
}

void ImportLegacyBuyoutPlan(const LegacyImportContext &context)
{
    if (refuseImportWithoutBuyouts(context.parent, context.buyout_manager)) {
        return;
    }
    if (!showActionPrompt(context.parent,
                          QMessageBox::Information,
                          QObject::tr("Import buyout plan"),
                          QObject::tr("Select a previously exported or edited buyout plan."),
                          QObject::tr(
                              "Choose an Excel workbook previously exported by Acquisition, either "
                              "unchanged or edited."),
                          QObject::tr("Choose plan…"))) {
        return;
    }

    const QString plan_path = QFileDialog::getOpenFileName(context.parent,
                                                           QObject::tr("Open legacy buyout plan"),
                                                           QDir::toNativeSeparators(
                                                               context.data_dir.absolutePath()),
                                                           QObject::tr("Excel workbooks (*.xlsx)"));
    if (plan_path.isEmpty()) {
        return;
    }

    if (!confirmLegacyBuyoutWrite(context.parent)) {
        return;
    }

    LegacyBuyoutImporter importer(context.buyout_manager);
    QApplication::setOverrideCursor(Qt::WaitCursor);
    auto restore_cursor = qScopeGuard([] { QApplication::restoreOverrideCursor(); });
    const LegacyBuyoutApplyReport report = applyImport(context, importer, plan_path);
    if (!report.success) {
        spdlog::error("Legacy buyout plan apply failed for '{}': {}", plan_path, report.error);
        QMessageBox::warning(context.parent,
                             QObject::tr("Legacy buyout import"),
                             report.error + "\n\n" + report.summary());
        return;
    }
    QApplication::restoreOverrideCursor();
    restore_cursor.dismiss();
    QString log_summary = report.summary();
    log_summary.replace('\n', ", ");
    spdlog::info("Legacy buyout plan applied from '{}': {}", plan_path, log_summary);
    if (report.warning.isEmpty()) {
        QMessageBox::information(context.parent,
                                 QObject::tr("Legacy buyout import"),
                                 report.summary());
    } else {
        spdlog::warn("Legacy buyout import: {}", report.warning);
        QMessageBox::warning(context.parent,
                             QObject::tr("Legacy buyout import"),
                             report.summary() + "\n\n" + report.warning);
    }
}
