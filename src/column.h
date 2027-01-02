// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2014 Ilya Zhuravlev

#pragma once

#include <QColor>
#include <QDateTime>
#include <QJsonValue>
#include <QString>
#include <QVariant>

#include "item.h"
#include "sortkey.h"

class BuyoutManager;

class Column
{
public:
    Column() = default;

    // Non-copyable
    Column(const Column &) = delete;
    Column &operator=(const Column &) = delete;

    // Moveable
    Column(Column &&) = default;
    Column &operator=(Column &&) = default;

    virtual QString name() const = 0;
    virtual QVariant value(const Item &item) const = 0;
    // What the cell shows: the value, and what the list adds to it for the eye.
    virtual QVariant shown(const Item &item) const { return value(item); }
    // The cell's icon. The default, a valid value that is no icon, draws
    // nothing but makes the view reserve an icon's space, which an invalid
    // QVariant would not: the texts would move left and the rows shrink.
    virtual QVariant icon(const Item & /* item */) const { return QVariant(0); }
    virtual QColor color(const Item &item) const;
    // True for columns whose values and sort keys read BuyoutManager (M3
    // D1 rule 4): Price and Date. The buyout batch response gates
    // reordering on this and repaints exactly these cells.
    virtual bool buyoutDependent() const { return false; }
    // True for a column whose value is measured from the time it is asked
    // for, so that it is another at another time for the same item and the
    // same prices: Date, which says how long ago. The local control leaves
    // such a column out of a row (itemRow, src/control).
    virtual bool relativeToNow() const { return false; }
    // The column as a value of the item, for whoever reads an item as a row
    // of named values and not as cells under headings: the local control's
    // `items` (itemRow, src/control). Nothing of the window reads these: its
    // headings, cells and order are name(), shown() and sortKey().
    //
    // rowKey() is the column's name there, said once, here, beside its
    // heading: lower case, words joined by `_`, the words a player would use
    // (`quality` for `Q`). A column added to the list has to say one, and is
    // then a key of a row. Columns that say one key are one value of the
    // item, and a row joins what they say: the three columns of an item's
    // elemental damages. A column that says the key of something a row has
    // from the item itself adds nothing to a row: `influences`, which the
    // column draws as symbols and a row says in words.
    //
    // rowKind() is how a cell is read. A flag's cell is a mark where the
    // item has the flag (`C`), and the value is that it has it. A number's
    // cell is a number as text (`20`), and the value is the number. A cell
    // that is a number followed by `%` is that number (`5.00%` is 5, `26%`
    // is 26): the key says what it is a chance of. A cell that is a number
    // followed by `/` and a number is the first (`5/40`, a stack with the
    // size it can have, is 5). A cell that is not a number in any of these
    // ways stays the text it is.
    enum class RowKind { Text, Number, Flag };
    virtual QString rowKey() const = 0;
    virtual RowKind rowKind() const { return RowKind::Text; }
    // The order of the column, which every sort in the application uses:
    // whether `lhs` is shown above `rhs`, and `items` put in that order. They
    // agree (sortAgreesWithComparingTwoItems). Items that tie keep the order
    // they had (M3 D5). A sort reads each item once; to compare two reads both,
    // which is for finding the place of a few items among many.
    bool before(const Item &lhs, const Item &rhs, Qt::SortOrder order) const;
    void sort(Items &items, Qt::SortOrder order) const;
    // Read from the value: a number, with or without a sign or `%`; the
    // mean of a range (`12-24`); of a stack (`5/40`) the item's name and then
    // the first number; any other text as it is.
    virtual SortKey sortKey(const Item &item) const;
    virtual ~Column() = default;

protected:
    // The value the column sorts by. Defaults to the displayed value; a
    // column that displays only an icon returns its sortable text here.
    virtual QVariant sortValue(const Item &item) const { return value(item); }
};

// What a column's cell says of an item as a row holds it, by the column's
// kind (Column::rowKind). A flag's cell holds a mark where the item has the
// flag, and the row says true. A number's cell is the number: one with a
// fraction (the DPS columns) is held to six significant digits, which is how
// the window's item list shows it, since the list's delegate writes a number
// as Qt's default one does (QStyledItemDelegate::displayText; the delegate of
// ui/onerowheight.cpp changes a cell's height only). A list whose delegate
// wrote numbers its own way would show another number than a row says, and
// this is the line to change with it. A number's cell that holds a text is
// the number where the text is wholly one (`20`, `1.40`) or one followed by
// `%` (`5.00%`, `26%`). One followed by `/` and a number is the first number:
// the game writes a stack with the size it can have (`5/40`), and how many
// the stack holds is the number a row says and bounds are asked of; the size
// it can have is in the item's text. Any other text stays the text it is, and
// is then within no bounds (control/rowselector.h). Anything else is the
// cell's text.
//
// It is here, beside the columns, and not with the rows of the local control
// (itemRow, src/control), so that what a row says can be asked of the filter
// that has the column's key: the `shared-key` rule of tests/corpusrules.h.
QJsonValue rowValue(Column::RowKind kind, const QVariant &said);

class NameColumn : public Column
{
public:
    QString name() const override;
    QString rowKey() const override;
    QVariant value(const Item &item) const override;
    QVariant shown(const Item &item) const override;
    // The tie-break is the order of the names.
    SortKey sortKey(const Item &) const override { return {}; }
    QColor color(const Item &item) const override;
};

class CorruptedColumn : public Column
{
public:
    QString name() const override;
    QString rowKey() const override;
    RowKind rowKind() const override { return RowKind::Flag; }
    QVariant value(const Item &item) const override;
};

class CraftedColumn : public Column
{
public:
    QString name() const override;
    QString rowKey() const override;
    RowKind rowKind() const override { return RowKind::Flag; }
    QVariant value(const Item &item) const override;
};

class EnchantedColumn : public Column
{
public:
    QString name() const override;
    QString rowKey() const override;
    RowKind rowKind() const override { return RowKind::Flag; }
    QVariant value(const Item &item) const override;
};

class InfluencedColumn : public Column
{
public:
    QString name() const override;
    QString rowKey() const override;
    QVariant value(const Item &item) const override;
    QVariant icon(const Item &item) const override;

protected:
    QVariant sortValue(const Item &item) const override;
};

// Returns values from item -> properties
class PropertyColumn : public Column
{
public:
    // The heading, the name of the property among the item's, and what the
    // column is in a row (rowKey, rowKind).
    PropertyColumn(const QString &name,
                   const QString &property,
                   const QString &row_key,
                   RowKind row_kind);
    QString name() const override;
    QString rowKey() const override;
    RowKind rowKind() const override { return m_row_kind; }
    QVariant value(const Item &item) const override;

private:
    QString m_name;
    QString m_property;
    QString m_row_key;
    RowKind m_row_kind;
};

class DPSColumn : public Column
{
public:
    QString name() const override;
    QString rowKey() const override;
    RowKind rowKind() const override { return RowKind::Number; }
    QVariant value(const Item &item) const override;
};

class pDPSColumn : public Column
{
public:
    QString name() const override;
    QString rowKey() const override;
    RowKind rowKind() const override { return RowKind::Number; }
    QVariant value(const Item &item) const override;
};

class eDPSColumn : public Column
{
public:
    QString name() const override;
    QString rowKey() const override;
    RowKind rowKind() const override { return RowKind::Number; }
    QVariant value(const Item &item) const override;
};

class ElementalDamageColumn : public Column
{
public:
    explicit ElementalDamageColumn(int index);
    QString name() const override;
    QString rowKey() const override;
    QVariant value(const Item &item) const override;
    QColor color(const Item &item) const override;

private:
    size_t m_index;
};

class ChaosDamageColumn : public Column
{
public:
    QString name() const override;
    QString rowKey() const override;
    QVariant value(const Item &item) const override;
    QColor color(const Item &item) const override;
};

class cDPSColumn : public Column
{
public:
    QString name() const override;
    QString rowKey() const override;
    RowKind rowKind() const override { return RowKind::Number; }
    QVariant value(const Item &item) const override;
};

class PriceColumn : public Column
{
public:
    explicit PriceColumn(const BuyoutManager &bo_manager);
    QString name() const override;
    QString rowKey() const override;
    QVariant value(const Item &item) const override;
    QColor color(const Item &item) const override;
    bool buyoutDependent() const override { return true; }
    SortKey sortKey(const Item &item) const override;

private:
    const BuyoutManager &m_bo_manager;
};

class DateColumn : public Column
{
public:
    explicit DateColumn(const BuyoutManager &bo_manager);

    // How long before now a time was, in the largest unit of which at least
    // one whole one has passed: "3 months ago", "1 day ago". Under five
    // seconds, or still to come, it is "just now".
    static QString timeAgoInWords(const QDateTime &then, const QDateTime &now);

    QString name() const override;
    QString rowKey() const override;
    QVariant value(const Item &item) const override;
    bool buyoutDependent() const override { return true; }
    bool relativeToNow() const override { return true; }
    SortKey sortKey(const Item &item) const override;

private:
    const BuyoutManager &m_bo_manager;
};

class ItemlevelColumn : public Column
{
public:
    QString name() const override;
    QString rowKey() const override;
    RowKind rowKind() const override { return RowKind::Number; }
    QVariant value(const Item &item) const override;
};
