// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "ui/shophistorydialog.h"

#include <QDateTime>
#include <QHeaderView>
#include <QPlainTextEdit>
#include <QSignalBlocker>
#include <QSplitter>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <optional>

#include "shop.h"
#include "shopupdate.h"

namespace {

    // The row of the last post from before the session.
    constexpr int kEarlierPost = -1;

    QString Time(const QDateTime &time)
    {
        return time.toString("yyyy-MM-dd HH:mm:ss");
    }

    QString Outcome(const ShopUpdate &update)
    {
        switch (update.outcome) {
        case ShopUpdate::Outcome::Posted:
            return QString("posted to %1 %2")
                .arg(update.threads)
                .arg(update.threads == 1 ? "thread" : "threads");
        case ShopUpdate::Outcome::Unchanged:
            return "unchanged";
        case ShopUpdate::Outcome::Refused:
            return "refused";
        case ShopUpdate::Outcome::Failed:
            return "failed";
        }
        return {};
    }

    QStringList Row(const ShopUpdate &update)
    {
        const bool listed = (update.outcome == ShopUpdate::Outcome::Posted)
                            || (update.outcome == ShopUpdate::Outcome::Unchanged);
        const bool compared = listed && (update.earlier.kind == EarlierPost::Kind::Known);
        const auto count = [compared](size_t n) {
            return compared ? QString::number(n) : QString();
        };
        return {Time(update.time),
                update.trigger == ShopUpdate::Trigger::Automatic ? "automatic" : "by hand",
                Outcome(update),
                listed ? QString::number(update.listed) : QString(),
                count(update.changes.added.size()),
                count(update.changes.removed.size()),
                count(update.changes.repriced.size())};
    }

} // namespace

ShopHistoryDialog::ShopHistoryDialog(const Shop &shop, QWidget *parent)
    : QDialog(parent)
    , m_shop(shop)
    , m_rows(new QTreeWidget(this))
    , m_detail(new QPlainTextEdit(this))
{
    setObjectName("shopUpdateHistory");
    setWindowTitle("Shop update history");
    resize(760, 480);

    m_rows->setObjectName("shopUpdateRows");
    m_rows->setRootIsDecorated(false);
    m_rows->setUniformRowHeights(true);
    m_rows->setHeaderLabels({"Time", "Started", "Outcome", "Items", "Added", "Removed", "Repriced"});
    m_rows->header()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_detail->setObjectName("shopUpdateDetail");
    m_detail->setReadOnly(true);
    m_detail->setLineWrapMode(QPlainTextEdit::NoWrap);

    auto *splitter = new QSplitter(Qt::Vertical, this);
    splitter->addWidget(m_rows);
    splitter->addWidget(m_detail);
    auto *layout = new QVBoxLayout(this);
    layout->addWidget(splitter);

    connect(m_rows, &QTreeWidget::currentItemChanged, this, &ShopHistoryDialog::ShowSelected);
    connect(&m_shop, &Shop::UpdateRecorded, this, &ShopHistoryDialog::Rebuild);
    Rebuild();
}

void ShopHistoryDialog::Rebuild()
{
    const QTreeWidgetItem *current = m_rows->currentItem();
    const std::optional<int> selected = current
                                            ? std::optional(current->data(0, Qt::UserRole).toInt())
                                            : std::nullopt;
    const QSignalBlocker blocker(m_rows);
    m_rows->clear();
    const auto &updates = m_shop.updates();
    for (int i = int(updates.size()) - 1; i >= 0; --i) {
        auto *row = new QTreeWidgetItem(m_rows, Row(updates[size_t(i)]));
        row->setData(0, Qt::UserRole, i);
    }
    const EarlierPost &earlier = m_shop.earlierSessionPost();
    if (earlier.kind != EarlierPost::Kind::None) {
        const bool known = (earlier.kind == EarlierPost::Kind::Known);
        auto *row = new QTreeWidgetItem(m_rows,
                                        QStringList{known ? Time(QDateTime::fromSecsSinceEpoch(
                                                                earlier.posted_at))
                                                          : QString(),
                                                    "before this session",
                                                    known ? "last post" : "last post unreadable",
                                                    known ? QString::number(earlier.items)
                                                          : QString(),
                                                    QString(),
                                                    QString(),
                                                    QString()});
        row->setData(0, Qt::UserRole, kEarlierPost);
    }
    QTreeWidgetItem *select = m_rows->topLevelItem(0);
    for (int i = 0; selected && (i < m_rows->topLevelItemCount()); ++i) {
        if (m_rows->topLevelItem(i)->data(0, Qt::UserRole).toInt() == *selected) {
            select = m_rows->topLevelItem(i);
        }
    }
    m_rows->setCurrentItem(select);
    ShowSelected();
}

void ShopHistoryDialog::ShowSelected()
{
    const QTreeWidgetItem *current = m_rows->currentItem();
    if (!current) {
        m_detail->clear();
        return;
    }
    const int index = current->data(0, Qt::UserRole).toInt();
    if (index == kEarlierPost) {
        const EarlierPost &earlier = m_shop.earlierSessionPost();
        m_detail->setPlainText(
            earlier.kind == EarlierPost::Kind::Known
                ? QString("The last post before this session listed %1 %2, at %3.")
                      .arg(earlier.items)
                      .arg(earlier.items == 1 ? "item" : "items")
                      .arg(Time(QDateTime::fromSecsSinceEpoch(earlier.posted_at)))
                : QString("The record of the last post before this session could not be read, "
                          "so the first update of this session was not compared with it."));
        return;
    }
    const ShopUpdate &update = m_shop.updates().at(size_t(index));
    QString text = ShopUpdateSummary(update);
    const QStringList changes = ShopUpdateChangeLines(update);
    if (!changes.isEmpty()) {
        text += "\n\n" + changes.join('\n');
    }
    m_detail->setPlainText(text);
}
