// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "ui/shophistorydialog.h"

#include <QDateTime>
#include <QHeaderView>
#include <QPlainTextEdit>
#include <QSplitter>
#include <QTreeWidget>
#include <QVBoxLayout>

#include "shop.h"
#include "shopupdate.h"

namespace {

    // The row of the last post from before the session.
    constexpr int kEarlierPost = -1;

    QString time(const QDateTime &time)
    {
        return time.toString("yyyy-MM-dd HH:mm:ss");
    }

    // When the last post before the session was made, if that is known.
    QString postTime(const EarlierPost &earlier)
    {
        return earlier.posted_at ? time(QDateTime::fromSecsSinceEpoch(*earlier.posted_at))
                                 : QString("unknown");
    }

    QString outcome(const ShopUpdate &update)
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

    QStringList row(const ShopUpdate &update)
    {
        const bool listed = (update.outcome == ShopUpdate::Outcome::Posted)
                            || (update.outcome == ShopUpdate::Outcome::Unchanged);
        const bool compared = listed && (update.earlier.kind == EarlierPost::Kind::Known);
        const auto count = [compared](size_t n) {
            return compared ? QString::number(n) : QString();
        };
        return {time(update.time),
                update.trigger == ShopUpdate::Trigger::Automatic ? "automatic" : "by hand",
                outcome(update),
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

    connect(m_rows, &QTreeWidget::currentItemChanged, this, &ShopHistoryDialog::showSelected);
    fill();
    connect(&m_shop, &Shop::updateRecorded, this, &ShopHistoryDialog::prepend);
}

void ShopHistoryDialog::fill()
{
    const auto &updates = m_shop.updates();
    for (int i = int(updates.size()) - 1; i >= 0; --i) {
        auto *row = new QTreeWidgetItem(m_rows, ::row(updates[size_t(i)]));
        row->setData(0, Qt::UserRole, i);
    }
    const EarlierPost &earlier = m_shop.earlierSessionPost();
    if (earlier.kind != EarlierPost::Kind::None) {
        const bool known = (earlier.kind == EarlierPost::Kind::Known);
        auto *row = new QTreeWidgetItem(m_rows,
                                        QStringList{known ? postTime(earlier) : QString(),
                                                    "before this session",
                                                    known ? "last post" : "last post unreadable",
                                                    known ? QString::number(earlier.items)
                                                          : QString(),
                                                    QString(),
                                                    QString(),
                                                    QString()});
        row->setData(0, Qt::UserRole, kEarlierPost);
    }
    m_rows->setCurrentItem(m_rows->topLevelItem(0));
}

void ShopHistoryDialog::prepend(const ShopUpdate &update)
{
    // The rows listed stay as they are, and so does the selection: only
    // the new update's row is made.
    auto *row = new QTreeWidgetItem(::row(update));
    row->setData(0, Qt::UserRole, int(m_shop.updates().size()) - 1);
    m_rows->insertTopLevelItem(0, row);
    if (!m_rows->currentItem()) {
        m_rows->setCurrentItem(row);
    }
}

void ShopHistoryDialog::showSelected()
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
                ? QString("The last post before this session listed %1 %2%3.")
                      .arg(earlier.items)
                      .arg(earlier.items == 1 ? "item" : "items")
                      .arg(earlier.posted_at ? ", at " + postTime(earlier)
                                             : QString("; when it was posted is not known"))
                : QString("The record of the last post before this session could not be read, "
                          "so the first update of this session was not compared with it."));
        return;
    }
    const ShopUpdate &update = m_shop.updates().at(size_t(index));
    QString text = shopUpdateSummary(update);
    const QStringList changes = shopUpdateChangeLines(update);
    if (!changes.isEmpty()) {
        text += "\n\n" + changes.join('\n');
    }
    m_detail->setPlainText(text);
}
