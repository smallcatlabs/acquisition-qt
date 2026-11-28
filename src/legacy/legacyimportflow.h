// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QDir>
#include <QString>

#include <functional>

class BuyoutManager;
class CharacterRepo;
class QWidget;
class StashRepo;

// The Buyouts menu's two imports, with their prompts and file dialogs. They
// live with the importer, so a build without it (ACQ_LEGACY_IMPORT off,
// #302) carries neither them nor QXlsx.
struct LegacyImportContext
{
    QWidget *parent;
    // Plans against the prices it holds, and writes them (#295).
    BuyoutManager &buyout_manager;
    StashRepo &stash_repo;
    CharacterRepo &character_repo;
    QString realm;
    QString league;
    // Where a new plan is written, and where the file dialogs open.
    QDir data_dir;
    // Called once buyouts were written, before the summary is shown, inside
    // the import's buyout batch: what it changes reaches the window in the
    // import's one BuyoutsChanged.
    std::function<void()> imported;
};

// Plans an import from a data file from before 0.16, then imports the plan
// or saves it for review.
void RecoverLegacyBuyouts(const LegacyImportContext &context);

// Imports a plan saved earlier, edited or not.
void ImportLegacyBuyoutPlan(const LegacyImportContext &context);
