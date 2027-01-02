// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2027 Tom Holz

#include "ui/onerowheight.h"

#include <QApplication>
#include <QEvent>
#include <QSize>
#include <QStyle>
#include <QStyleOptionViewItem>
#include <QStyledItemDelegate>
#include <QTreeView>

#include <algorithm>
#include <optional>

namespace {

    class OneHeightDelegate : public QStyledItemDelegate
    {
    public:
        explicit OneHeightDelegate(QTreeView &tree)
            : QStyledItemDelegate(&tree)
        {
            tree.installEventFilter(this);
        }

        QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override
        {
            QSize size = QStyledItemDelegate::sizeHint(option, index);
            if (!m_height) {
                m_height = tallestKindOfCell(option);
            }
            size.setHeight(std::max(size.height(), *m_height));
            return size;
        }

        // The height is of a font and a style, and the tree lays its rows out
        // again when either changes: a filter sees the event before the tree.
        bool eventFilter(QObject *watched, QEvent *event) override
        {
            if (watched != parent()) {
                return QStyledItemDelegate::eventFilter(watched, event);
            }
            if ((event->type() == QEvent::FontChange) || (event->type() == QEvent::StyleChange)) {
                m_height.reset();
            }
            // Not to the base class: it takes what it is given for an editor
            // and keeps that editor's Tab and Escape.
            return false;
        }

    private:
        // What the taller of the tree's two kinds of cell asks for: a text
        // with a check box, and a text with room for an icon.
        static int tallestKindOfCell(const QStyleOptionViewItem &option)
        {
            const QStyle *style = option.widget ? option.widget->style() : QApplication::style();
            int height = 0;
            for (const auto feature :
                 {QStyleOptionViewItem::HasCheckIndicator, QStyleOptionViewItem::HasDecoration}) {
                QStyleOptionViewItem cell = option;
                cell.features |= QStyleOptionViewItem::HasDisplay | feature;
                cell.text = QStringLiteral("X");
                const QSize asked = style->sizeFromContents(QStyle::CT_ItemViewItem,
                                                            &cell,
                                                            QSize(),
                                                            option.widget);
                height = std::max(height, asked.height());
            }
            return height;
        }

        // Worked out once for a font and a style: the columns are sized by
        // asking some thousand cells.
        mutable std::optional<int> m_height;
    };

} // namespace

void giveRowsOneHeight(QTreeView &tree)
{
    tree.setItemDelegate(new OneHeightDelegate(tree));
    tree.setUniformRowHeights(true);
}
