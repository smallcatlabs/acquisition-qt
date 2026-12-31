// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2014 Ilya Zhuravlev
// Decisions: M3

#include "column.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <numeric>
#include <tuple>
#include <utility>
#include <vector>
#include <QDateTime>
#include <QGuiApplication>
#include <QHash>
#include <QIcon>
#include <QPalette>
#include <QRegularExpression>
#include <QVector>

#include "buyoutmanager.h"
#include "influence.h"
#include "itemconstants.h"
#include "itemlocation.h"
#include "poe/types/frametype.h"

const double EPS = 1e-6;

QColor Column::color(const Item & /* item */) const
{
    return QGuiApplication::palette().color(QPalette::WindowText);
}

QJsonValue RowValue(Column::RowKind kind, const QVariant &said)
{
    switch (kind) {
    case Column::RowKind::Flag:
        return true;
    case Column::RowKind::Number: {
        if (said.typeId() == QMetaType::Double) {
            return QString::number(said.toDouble(), 'g', 6).toDouble();
        }
        static const QRegularExpression number("^(-?\\d+(\\.\\d+)?)(%|/\\d+(\\.\\d+)?)?$");
        const QString text = said.toString();
        const QRegularExpressionMatch match = number.match(text);
        return match.hasMatch() ? QJsonValue(match.captured(1).toDouble()) : QJsonValue(text);
    }
    case Column::RowKind::Text:
        break;
    }
    return said.toString();
}

namespace {

    bool IsDigit(QChar c)
    {
        return (c >= '0') && (c <= '9');
    }

    // The distinct texts of one sort. Each is given a number as it is met, and
    // ranks() says the place of each in their order, so that rows compare
    // numbers.
    class TextRanks
    {
    public:
        std::uint32_t add(const QString &text)
        {
            const auto [entry,
                        added] = m_numbers.tryEmplace(text,
                                                      static_cast<std::uint32_t>(m_texts.size()));
            if (added) {
                m_texts.push_back(text);
            }
            return *entry;
        }

        std::vector<std::uint32_t> ranks() const
        {
            std::vector<std::uint32_t> ordered(m_texts.size());
            std::iota(ordered.begin(), ordered.end(), 0u);
            std::ranges::sort(ordered, {}, [this](std::uint32_t number) -> const QString & {
                return m_texts[number];
            });
            std::vector<std::uint32_t> ranks(ordered.size());
            for (std::uint32_t rank = 0; rank < ordered.size(); ++rank) {
                ranks[ordered[rank]] = rank;
            }
            return ranks;
        }

    private:
        QHash<QString, std::uint32_t> m_numbers;
        std::vector<QString> m_texts;
    };

} // namespace

SortKey Column::sortKey(const Item &item) const
{
    const QVariant value = sortValue(item);
    if ((value.typeId() == QMetaType::Double) || (value.typeId() == QMetaType::Int)) {
        return {.number = value.toDouble()};
    }
    const QString text = value.toString();
    QStringView number(text);
    if (number.startsWith('+')) {
        number.slice(1);
    }
    if (number.endsWith('%')) {
        number.chop(1);
    }
    if (!number.isEmpty()
        && std::ranges::all_of(number, [](QChar c) { return IsDigit(c) || (c == '.'); })) {
        return {.number = number.toDouble()};
    }
    const auto between = std::ranges::find_if_not(text, IsDigit);
    if ((between != text.begin()) && (between != text.end())
        && ((*between == '-') || (*between == '/'))) {
        const QStringView first(text.begin(), between);
        const QStringView last(between + 1, text.end());
        if (!last.isEmpty() && std::ranges::all_of(last, IsDigit)) {
            if (*between == '-') {
                return {.number = 0.5 * (first.toDouble() + last.toDouble())};
            }
            return {.text = item.PrettyName(), .second = first.toDouble()};
        }
    }
    // The second number puts an empty cell after a zero.
    return {.text = text, .second = 1.0};
}

bool Column::before(const Item &lhs, const Item &rhs, Qt::SortOrder order) const
{
    if (order == Qt::DescendingOrder) {
        return before(rhs, lhs, Qt::AscendingOrder);
    }
    const SortKey a = sortKey(lhs);
    const SortKey b = sortKey(rhs);
    return std::tie(a.number, a.text, a.second, lhs) < std::tie(b.number, b.text, b.second, rhs);
}

void Column::sort(Items &items, Qt::SortOrder order) const
{
    struct Row
    {
        double number;
        double second;
        std::uint32_t text;
        std::uint32_t name;
        std::uint32_t item;
    };
    std::vector<Row> rows;
    rows.reserve(items.size());
    TextRanks texts;
    // Items share the texts of their names (TextPool), so a name is put
    // together once for each two texts. Two that are not shared only cost the
    // work again.
    QHash<std::pair<const QChar *, const QChar *>, std::uint32_t> names;
    for (const auto &item : items) {
        const SortKey key = sortKey(*item);
        const auto [name, added] = names.tryEmplace(
            {item->name().constData(), item->typeLine().constData()});
        if (added) {
            *name = texts.add(item->PrettyName());
        }
        rows.push_back({key.number,
                        key.second,
                        texts.add(key.text),
                        *name,
                        static_cast<std::uint32_t>(rows.size())});
    }
    const std::vector<std::uint32_t> ranks = texts.ranks();
    for (Row &row : rows) {
        row.text = ranks[row.text];
        row.name = ranks[row.name];
    }
    const auto above = [&items](const Row &lhs, const Row &rhs) {
        const auto a = std::tie(lhs.number, lhs.text, lhs.second, lhs.name);
        const auto b = std::tie(rhs.number, rhs.text, rhs.second, rhs.name);
        return (a != b) ? (a < b) : (items[lhs.item]->id() < items[rhs.item]->id());
    };
    if (order == Qt::AscendingOrder) {
        std::ranges::stable_sort(rows, above);
    } else {
        std::ranges::stable_sort(rows, [&above](const Row &lhs, const Row &rhs) {
            return above(rhs, lhs);
        });
    }
    Items sorted;
    sorted.reserve(items.size());
    for (const Row &row : rows) {
        sorted.push_back(std::move(items[row.item]));
    }
    items = std::move(sorted);
}

QString NameColumn::name() const
{
    return "Name";
}

QString NameColumn::rowKey() const
{
    return "name";
}

QVariant NameColumn::value(const Item &item) const
{
    return item.PrettyName();
}

QVariant NameColumn::shown(const Item &item) const
{
    // An item on a guardian, attached to the Wickerman or among the skills
    // sits in its character's row among what the character wears and carries
    // (#418, #643), so the list says so after its name. It is no part of
    // the name, which is the game's (#1002).
    switch (item.location().container()) {
    case ItemLocation::Container::None:
        break;
    case ItemLocation::Container::Guardian:
        return item.PrettyName() + " (Guardian)";
    case ItemLocation::Container::Wickerman:
        return item.PrettyName() + " (Wickerman)";
    case ItemLocation::Container::Skills:
        return item.PrettyName() + " (Skill)";
    }
    return item.PrettyName();
}

QColor NameColumn::color(const Item &item) const
{
    // An item without a frame is named in the colour of a normal one.
    switch (item.frameType().value_or(poe::FrameType::Normal)) {
    case poe::FrameType::Magic:
        return QColor(0x00, 0x66, 0x99);
    case poe::FrameType::Rare:
        return QColor(Qt::darkYellow);
    case poe::FrameType::Unique:
        return QColor(234, 117, 0);
    case poe::FrameType::Gem:
        return QColor(0x1b, 0xa2, 0x9b);
    case poe::FrameType::Currency:
        return QColor(0x77, 0x6e, 0x59);
    case poe::FrameType::DivinationCard:
        return QColor(QRgb(0x01bcba));
    case poe::FrameType::Quest:
        return QColor(QRgb(0x4ae63a));
    case poe::FrameType::Prophecy:
        return QColor(181, 75, 255);
    case poe::FrameType::Foil:
        return QColor(QRgb(0x82ad6a));
    case poe::FrameType::SupporterFoil:
        return QColor(QRgb(0x82ad6a)); // TBD: is this right?
    default:
        return QGuiApplication::palette().color(QPalette::WindowText);
    }
}

QString CorruptedColumn::name() const
{
    return "Corr";
}

QString CorruptedColumn::rowKey() const
{
    return "corrupted";
}

QVariant CorruptedColumn::value(const Item &item) const
{
    if (item.corrupted()) {
        return "C";
    }
    return QVariant();
}

QString CraftedColumn::name() const
{
    return "Mast";
}

QString CraftedColumn::rowKey() const
{
    return "crafted";
}

QVariant CraftedColumn::value(const Item &item) const
{
    if (item.crafted()) {
        return "M";
    }
    return QVariant();
}

QString EnchantedColumn::name() const
{
    return "Ench";
}

QString EnchantedColumn::rowKey() const
{
    return "enchanted";
}

QVariant EnchantedColumn::value(const Item &item) const
{
    if (item.enchanted()) {
        return "En";
    }
    return QVariant();
}

QString InfluencedColumn::name() const
{
    return "Inf";
}

QString InfluencedColumn::rowKey() const
{
    // What the column draws is the item's influences, and a row says those
    // in words under this key, from a field of its own: one key for one
    // thing (ItemRow, src/control; #995). The cell here is empty.
    return "influences";
}

QVariant InfluencedColumn::value(const Item & /* item */) const
{
    // The cell shows the influence icons only (icon()); sorting reads the
    // letters from sortValue().
    //TODO maybe add an option to toggle whether to send an icon or text for an influence?
    return "";
}

QVariant InfluencedColumn::sortValue(const Item &item) const
{
    QString influencesString = "";

    if (item.hasInfluence(Item::SHAPER)) {
        influencesString += "S";
    }
    if (item.hasInfluence(Item::ELDER)) {
        influencesString += "E";
    }
    if (item.hasInfluence(Item::HUNTER)) {
        influencesString += "H";
    }
    if (item.hasInfluence(Item::WARLORD)) {
        influencesString += "W";
    }
    if (item.hasInfluence(Item::CRUSADER)) {
        influencesString += "C";
    }
    if (item.hasInfluence(Item::REDEEMER)) {
        influencesString += "R";
    }
    return influencesString;
}

QVariant InfluencedColumn::icon(const Item &item) const
{
    const Item::INFLUENCE_TYPES leftInf = item.influenceLeft();
    const Item::INFLUENCE_TYPES rightInf = item.influenceRight();
    if (leftInf == Item::NONE) {
        return Column::icon(item);
    }
    const QIcon leftIcon(InfluenceSymbolPath(leftInf));
    if (rightInf != Item::NONE && rightInf != leftInf) {
        return combineInflunceIcons(leftIcon, QIcon(InfluenceSymbolPath(rightInf)));
    }
    return leftIcon;
}

PropertyColumn::PropertyColumn(const QString &name,
                               const QString &property,
                               const QString &row_key,
                               RowKind row_kind)
    : m_name(name)
    , m_property(property)
    , m_row_key(row_key)
    , m_row_kind(row_kind)
{}

QString PropertyColumn::name() const
{
    return m_name;
}

QString PropertyColumn::rowKey() const
{
    return m_row_key;
}

QVariant PropertyColumn::value(const Item &item) const
{
    const auto text = item.property_text(m_property);
    return text ? QVariant(*text) : QVariant();
}

QString DPSColumn::name() const
{
    return "DPS";
}

QString DPSColumn::rowKey() const
{
    return "dps";
}

QVariant DPSColumn::value(const Item &item) const
{
    double dps = item.DPS();
    if (fabs(dps) < EPS) {
        return QVariant();
    }
    return dps;
}

QString pDPSColumn::name() const
{
    return "pDPS";
}

QString pDPSColumn::rowKey() const
{
    return "physical_dps";
}

QVariant pDPSColumn::value(const Item &item) const
{
    double pdps = item.pDPS();
    if (fabs(pdps) < EPS) {
        return QVariant();
    }
    return pdps;
}

QString eDPSColumn::name() const
{
    return "eDPS";
}

QString eDPSColumn::rowKey() const
{
    return "elemental_dps";
}

QVariant eDPSColumn::value(const Item &item) const
{
    double edps = item.eDPS();
    if (fabs(edps) < EPS) {
        return QVariant();
    }
    return edps;
}

ElementalDamageColumn::ElementalDamageColumn(int index)
    : m_index(index)
{}

QString ElementalDamageColumn::name() const
{
    if (m_index == 0) {
        return "ED";
    }
    return "";
}

QString ElementalDamageColumn::rowKey() const
{
    // One key for the three columns, which are one thing said of the item:
    // up to three elemental damages.
    return "elemental_damage";
}

QVariant ElementalDamageColumn::value(const Item &item) const
{
    if (const ItemPropertyValue *damage = item.elemental_damage(m_index)) {
        return damage->str;
    }
    return QVariant();
}

QColor ElementalDamageColumn::color(const Item &item) const
{
    if (const ItemPropertyValue *damage = item.elemental_damage(m_index)) {
        switch (damage->type) {
        case ElementalDamageType::ED_FIRE:
            return QColor(0xc5, 0x13, 0x13);
        case ElementalDamageType::ED_COLD:
            return QColor(0x36, 0x64, 0x92);
        case ElementalDamageType::ED_LIGHTNING:
            return QColor(0xb9, 0x9c, 0x00);
        }
    }
    return QColor();
}

QString ChaosDamageColumn::name() const
{
    return "CD";
}

QString ChaosDamageColumn::rowKey() const
{
    return "chaos_damage";
}

QVariant ChaosDamageColumn::value(const Item &item) const
{
    const auto text = item.property_text(QStringLiteral("Chaos Damage"));
    return text ? QVariant(*text) : QVariant();
}

QColor ChaosDamageColumn::color(const Item &item) const
{
    Q_UNUSED(item);
    return QColor(0xd0, 0x20, 0x90);
}

QString cDPSColumn::name() const
{
    return "cDPS";
}

QString cDPSColumn::rowKey() const
{
    return "chaos_dps";
}

QVariant cDPSColumn::value(const Item &item) const
{
    double cdps = item.cDPS();
    if (fabs(cdps) < EPS) {
        return QVariant();
    }
    return cdps;
}

PriceColumn::PriceColumn(const BuyoutManager &bo_manager)
    : m_bo_manager(bo_manager)
{}

QString PriceColumn::name() const
{
    return "Price";
}

QString PriceColumn::rowKey() const
{
    return "price";
}

QVariant PriceColumn::value(const Item &item) const
{
    return m_bo_manager.Effective(item).buyout.AsText();
}

QColor PriceColumn::color(const Item &item) const
{
    return m_bo_manager.Effective(item).buyout.IsInherited()
               ? QColor(0xaa, 0xaa, 0xaa)
               : QGuiApplication::palette().color(QPalette::WindowText);
}

SortKey PriceColumn::sortKey(const Item &item) const
{
    const Buyout bo = m_bo_manager.Effective(item).buyout;
    return {.number = static_cast<double>(bo.currency.SortKey()), .second = bo.UnitValue()};
}

DateColumn::DateColumn(const BuyoutManager &bo_manager)
    : m_bo_manager(bo_manager)
{}

QString DateColumn::name() const
{
    return "Last Update";
}

QString DateColumn::rowKey() const
{
    return "last_update";
}

QString DateColumn::TimeAgoInWords(const QDateTime &then, const QDateTime &now)
{
    struct Unit
    {
        qint64 seconds;
        const char *one;
        const char *many;
    };
    constexpr qint64 DAY = 24 * 60 * 60;
    static constexpr std::array<Unit, 6> UNITS{{{365 * DAY, "year", "years"},
                                                {30 * DAY, "month", "months"},
                                                {DAY, "day", "days"},
                                                {60 * 60, "hour", "hours"},
                                                {60, "minute", "minutes"},
                                                {1, "second", "seconds"}}};

    const qint64 secs = then.secsTo(now);
    // A time still to come is "just now" too.
    if (secs < 5) {
        return "just now";
    }
    // The largest unit of which at least one whole one has passed: the last
    // unit is a second, so there is one.
    const Unit &unit = *std::ranges::find_if(UNITS,
                                             [secs](const Unit &u) { return secs >= u.seconds; });
    // Counted whole: 366 days is "1 year ago". To round up instead, count
    // (secs + unit.seconds - 1) / unit.seconds.
    const qint64 count = secs / unit.seconds;
    return QString("%1 %2 ago").arg(count).arg(count == 1 ? unit.one : unit.many);
}

QVariant DateColumn::value(const Item &item) const
{
    const Buyout bo = m_bo_manager.Effective(item).buyout;
    // A price the game set has no date (#293): nothing is shown for it.
    return (bo.IsActive() && bo.last_update.isValid())
               ? TimeAgoInWords(bo.last_update, QDateTime::currentDateTime())
               : QVariant();
}

SortKey DateColumn::sortKey(const Item &item) const
{
    // An item without a date is before any that has one.
    const QDateTime date = m_bo_manager.Effective(item).buyout.last_update;
    return {.number = date.isValid() ? static_cast<double>(date.toMSecsSinceEpoch())
                                     : -std::numeric_limits<double>::infinity()};
}

QString ItemlevelColumn::name() const
{
    return "ilvl";
}

QString ItemlevelColumn::rowKey() const
{
    return "item_level";
}

QVariant ItemlevelColumn::value(const Item &item) const
{
    if (item.ilvl() > 0) {
        return item.ilvl();
    }
    return QVariant();
}
