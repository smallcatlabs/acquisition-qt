// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QDialog>

class QPlainTextEdit;
class QTreeWidget;

class Shop;
struct ShopUpdate;

// Shop > Update history... (#521): this session's shop updates, newest
// first, with the last post from before the session as the oldest row.
// Selecting one shows its record as the log writes it, with every change,
// whatever the logging level. It follows the shop from when it is made,
// shown or not, one row for each update.
class ShopHistoryDialog : public QDialog
{
    Q_OBJECT
public:
    explicit ShopHistoryDialog(const Shop &shop, QWidget *parent = nullptr);

private:
    // Lists the updates so far, the newest selected; then adds the row of
    // each update announced, at the top.
    void Fill();
    void Prepend(const ShopUpdate &update);
    void ShowSelected();

    const Shop &m_shop;
    QTreeWidget *m_rows;
    QPlainTextEdit *m_detail;
};
