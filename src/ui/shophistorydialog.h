// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QDialog>

class QPlainTextEdit;
class QTreeWidget;

class Shop;

// Shop > Update history... (#521): this session's shop updates, newest
// first, with the last post from before the session as the oldest row.
// Selecting one shows its record as the log writes it, with every change,
// whatever the logging level. It follows the shop while it is open.
class ShopHistoryDialog : public QDialog
{
    Q_OBJECT
public:
    explicit ShopHistoryDialog(const Shop &shop, QWidget *parent = nullptr);

private:
    // Lists the updates again, keeping the selected one selected; the
    // newest when none is.
    void Rebuild();
    void ShowSelected();

    const Shop &m_shop;
    QTreeWidget *m_rows;
    QPlainTextEdit *m_detail;
};
