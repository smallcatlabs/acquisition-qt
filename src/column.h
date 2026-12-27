// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2014 Ilya Zhuravlev

#pragma once

#include <QColor>
#include <QDateTime>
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
    // such a column out of a row (ItemRow, src/control).
    virtual bool relativeToNow() const { return false; }
    // The column's order compared item by item: the oracle the sort keys
    // are tested against (keyedOrderMatchesComparatorOrder). Only tests
    // call it; every sort in the application orders by key.
    virtual bool lt(const Item *lhs, const Item *rhs) const;
    // The item's sort key (M3 D1), the order every sort in the application
    // uses: the column's head tuple, then the tie-break. Each family builds
    // its head from the helper its lt also calls (parts, head), and the
    // tie-break is Item::tie_break, the one operator< compares; a key
    // ordering otherwise than lt is a defect the oracle test catches.
    virtual ItemSortKey key(const Item &item) const;
    virtual ~Column() = default;

protected:
    // The value lt and key sort by. Defaults to the displayed value; a
    // column that displays only an icon returns its sortable text here.
    virtual QVariant sortValue(const Item &item) const { return value(item); }

    // The key's tie-break, Item::tie_break copied into owned strings (M3
    // D5), shared by every key implementation. Takes the already-computed
    // PrettyName so the caller can share its buffer with the head (M3 D1's
    // s2/suffix sharing); uid and fingerprint are CoW copies of the Item's own
    // members.
    static ItemSortKey::Suffix suffix(const Item &item, const QString &pretty);

private:
    using sort_tuple = std::tuple<double, QString, double, QString, const Item &>;
    struct MultivalueParts
    {
        double d1 = 0.0;
        QString s1;
        double d2 = 0.0;
        QString s2;
    };
    MultivalueParts parts(const Item *item, const QString &pretty) const;
    sort_tuple multivalue(const Item *item) const;
};

class NameColumn : public Column
{
public:
    QString name() const override;
    QVariant value(const Item &item) const override;
    QColor color(const Item &item) const override;
};

class CorruptedColumn : public Column
{
public:
    QString name() const override;
    QVariant value(const Item &item) const override;
};

class CraftedColumn : public Column
{
public:
    QString name() const override;
    QVariant value(const Item &item) const override;
};

class EnchantedColumn : public Column
{
public:
    QString name() const override;
    QVariant value(const Item &item) const override;
};

class InfluencedColumn : public Column
{
public:
    QString name() const override;
    QVariant value(const Item &item) const override;
    QVariant icon(const Item &item) const override;

protected:
    QVariant sortValue(const Item &item) const override;
};

// Returns values from item -> properties
class PropertyColumn : public Column
{
public:
    explicit PropertyColumn(const QString &name);
    PropertyColumn(const QString &name, const QString &property);
    QString name() const override;
    QVariant value(const Item &item) const override;

private:
    QString m_name;
    QString m_property;
};

class DPSColumn : public Column
{
public:
    QString name() const override;
    QVariant value(const Item &item) const override;
};

class pDPSColumn : public Column
{
public:
    QString name() const override;
    QVariant value(const Item &item) const override;
};

class eDPSColumn : public Column
{
public:
    QString name() const override;
    QVariant value(const Item &item) const override;
};

class ElementalDamageColumn : public Column
{
public:
    explicit ElementalDamageColumn(int index);
    QString name() const override;
    QVariant value(const Item &item) const override;
    QColor color(const Item &item) const override;

private:
    size_t m_index;
};

class ChaosDamageColumn : public Column
{
public:
    QString name() const override;
    QVariant value(const Item &item) const override;
    QColor color(const Item &item) const override;
};

class cDPSColumn : public Column
{
public:
    QString name() const override;
    QVariant value(const Item &item) const override;
};

class PriceColumn : public Column
{
public:
    explicit PriceColumn(const BuyoutManager &bo_manager);
    QString name() const override;
    QVariant value(const Item &item) const override;
    QColor color(const Item &item) const override;
    bool buyoutDependent() const override { return true; }
    bool lt(const Item *lhs, const Item *rhs) const override;
    ItemSortKey key(const Item &item) const override;

private:
    // The comparator's head tuple, shared by lt (via multivalue) and key
    // so Price ordering is defined once.
    ItemSortKey::PriceHead head(const Item &item) const;
    std::tuple<int, double, const Item &> multivalue(const Item *item) const;
    const BuyoutManager &m_bo_manager;
};

class DateColumn : public Column
{
public:
    explicit DateColumn(const BuyoutManager &bo_manager);

    // How long before now a time was, in the largest unit of which at least
    // one whole one has passed: "3 months ago", "1 day ago". Under five
    // seconds, or still to come, it is "just now".
    static QString TimeAgoInWords(const QDateTime &then, const QDateTime &now);

    QString name() const override;
    QVariant value(const Item &item) const override;
    bool buyoutDependent() const override { return true; }
    bool relativeToNow() const override { return true; }
    bool lt(const Item *lhs, const Item *rhs) const override;
    ItemSortKey key(const Item &item) const override;

private:
    // The comparator's head tuple, shared by lt and key so Date ordering
    // is defined once.
    ItemSortKey::DateHead head(const Item &item) const;
    const BuyoutManager &m_bo_manager;
};

class ItemlevelColumn : public Column
{
public:
    QString name() const override;
    QVariant value(const Item &item) const override;
};
