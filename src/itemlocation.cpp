// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2014 Ilya Zhuravlev

#include "itemlocation.h"

#include <QString>

#include "itemconstants.h"
#include "poe/types/character.h"
#include "poe/types/stashtab.h"
#include "util/spdlog_qt.h" // IWYU pragma: keep

namespace {

    // The colour of a tab; black when it has none or one that cannot be read.
    QColor GetTabColor(const poe::StashTab &stash)
    {
        if (!stash.metadata.colour) {
            spdlog::debug("StashTab metadata does not have a colour: {} ({})", stash.id, stash.name);
            return QColorConstants::Black;
        }
        // The colour field is supposed to be a 6-character string, but in some really old
        // tabs it's only 4 characters or 2 characters, and GGG has confirmed that in these
        // cases the leading values should be treated as zeros.
        bool ok = false;
        const uint rgb = stash.metadata.colour->toUInt(&ok, 16);
        if (!ok || rgb > 0xffffff) {
            spdlog::debug("Could not parse stash tab colour from {}: {} ({})",
                          *stash.metadata.colour,
                          stash.id,
                          stash.name);
            return QColorConstants::Black;
        }
        return QColor::fromRgb(rgb);
    }

    // What the list said of a character; nothing of one without a class
    // (ItemLocation::listing).
    std::optional<ItemLocation::CharacterListing> ListingOf(const poe::Character &character)
    {
        if (character.class_.isEmpty()) {
            return std::nullopt;
        }
        return ItemLocation::CharacterListing{.class_name = character.class_,
                                              .level = int(character.level),
                                              .current = character.current,
                                              .ruthless = character.ruthless,
                                              .expired = character.expired,
                                              .deleted = character.deleted};
    }

} // namespace

ItemLocation::ItemLocation(const Place &place)
    : m_place(new Place(place))
{}

ItemLocation::ItemLocation()
{
    static const QExplicitlySharedDataPointer<const Place> nowhere(new Place);
    m_place = nowhere;
}

ItemLocation::ItemLocation(const poe::Character &character, const QString &realm)
    : ItemLocation([&] {
        Place place;
        place.type = ItemLocationType::CHARACTER;
        place.unique_id = character.id;
        place.fetch_id = character.id;
        place.realm = realm;
        place.character = character.name;
        place.character_sortname = character.name.toLower();
        place.listing = ListingOf(character);
        return place;
    }())
{}

ItemLocation::ItemLocation(const poe::StashTab &stash, const QString &realm)
    : ItemLocation([&] {
        Place place;
        place.type = ItemLocationType::STASH;
        place.color = GetTabColor(stash);
        place.removeonly = stash.name.endsWith("(Remove-only)");
        place.tab_id = int(stash.index.value_or(0));
        place.unique_id = stash.id;
        place.fetch_id = stash.id;
        place.realm = realm;
        place.tab_type = stash.type;
        place.tab_label = stash.name;
        place.folder_id = stash.folder.value_or(QString());
        place.is_folder = (stash.type == "Folder");
        place.is_public = stash.metadata.public_.value_or(false);
        place.colour_sent = stash.metadata.colour.value_or(QString());
        return place;
    }())
{}

void ItemLocation::setFetchId(const QString &id)
{
    auto *place = new Place(*m_place);
    place->fetch_id = id;
    m_place = QExplicitlySharedDataPointer<const Place>(place);
}

ItemLocation ItemLocation::getItemLocation(const poe::Item &item) const
{
    ItemLocation item_location = *this;
    if (item.x) {
        item_location.m_x = *item.x;
    }
    if (item.y) {
        item_location.m_y = *item.y;
    }
    item_location.m_w = item.w;
    item_location.m_h = item.h;
    if (item.inventoryId && (type() == ItemLocationType::CHARACTER)) {
        item_location.m_inventory_id = *item.inventoryId;
    }
    if (item.socket) {
        item_location.m_socketed = true;
    }
    return item_location;
}

ItemLocation ItemLocation::inContainer(Container container) const
{
    ItemLocation location = *this;
    location.m_container = container;
    return location;
}

bool ItemLocation::CanBeListed() const
{
    return m_container == Container::None;
}

QString ItemLocation::GetItemHeader(const ItemLocation &row) const
{
    switch (m_container) {
    case Container::Guardian:
        return QString("%1 (Guardian)").arg(row.GetHeader());
    case Container::Wickerman:
        return QString("%1 (Wickerman)").arg(row.GetHeader());
    case Container::Skills:
        return QString("%1 (Skills)").arg(row.GetHeader());
    case Container::None:
        break;
    }
    return row.GetHeader();
}

void ItemLocation::rebaseTabMetadata(const ItemLocation &fresh)
{
    // All that the lists say of a tab, and of this location what they do not.
    auto *place = new Place(*fresh.m_place);
    place->type = m_place->type;
    place->unique_id = m_place->unique_id;
    place->fetch_id = m_place->fetch_id;
    place->realm = m_place->realm;
    m_place = QExplicitlySharedDataPointer<const Place>(place);
}

QString ItemLocation::GetHeader() const
{
    switch (m_place->type) {
    case ItemLocationType::STASH:
        return QString("#%1, \"%2\"").arg(m_place->tab_id + 1).arg(m_place->tab_label);
    case ItemLocationType::CHARACTER: {
        // A character the game's list flags as deleted or expired is listed
        // all the same, and nobody knows when the game sets either flag, so
        // it is a place and is shown, with the flag after its name (ruled on
        // #985). This is the one place the mark is written: the row, the
        // location line and the Tab filter read the header.
        QString header = m_place->character;
        if (m_place->listing && m_place->listing->deleted) {
            header += " (deleted)";
        }
        if (m_place->listing && m_place->listing->expired) {
            header += " (expired)";
        }
        return header;
    }
    default:
        return "";
    }
}

QRectF ItemLocation::GetRect() const
{
    QRectF result;
    // A guardian's item names the character's own slot, and a Wickerman part
    // or a skill gem a slot the picture does not have: none is drawn.
    if (!CanBeListed()) {
        return result;
    }
    position itemPos{double(m_x), double(m_y)};

    if ((!m_inventory_id.isEmpty()) && (m_place->type == ItemLocationType::CHARACTER)) {
        auto &map = POS_MAP();
        if (m_inventory_id == "MainInventory") {
            itemPos.y += map.at(m_inventory_id).y;
        } else if (m_inventory_id == "Flask") {
            itemPos.x += map.at(m_inventory_id).x;
            itemPos.y = map.at(m_inventory_id).y;
        } else if (map.contains(m_inventory_id)) {
            itemPos = map.at(m_inventory_id);
        }
    }

    // The number of pixels per slot depends on whether we are looking
    // at a quad stash or not.
    qreal pixels_per_slot = PIXELS_PER_MINIMAP_SLOT;
    if (0 == m_place->tab_type.compare("QuadStash")) {
        pixels_per_slot /= 2.0;
    }

    result.setX(pixels_per_slot * itemPos.x);
    result.setY(pixels_per_slot * itemPos.y);
    result.setWidth(pixels_per_slot * m_w);
    result.setHeight(pixels_per_slot * m_h);
    return result;
}

QString ItemLocation::GetForumCode(const QString &realm,
                                   const QString &league,
                                   unsigned int tab_index) const
{
    // Nothing there can be listed, and a guardian's item names its
    // character's own slot: a code would link the character's item.
    if (!CanBeListed()) {
        return "";
    }
    switch (m_place->type) {
    case ItemLocationType::STASH:
        return QString(R"([linkItem location="Stash%1" league="%2" x="%3" y="%4" realm="%5"])")
            .arg(QString::number(tab_index + 1),
                 league,
                 QString::number(m_x),
                 QString::number(m_y),
                 realm);
    case ItemLocationType::CHARACTER:
        return QString(R"([linkItem location="%1" character="%2" x="%3" y="%4" realm="%5"])")
            .arg(m_inventory_id,
                 m_place->character,
                 QString::number(m_x),
                 QString::number(m_y),
                 realm);
    default:
        return "";
    }
}

bool ItemLocation::IsValid() const
{
    return !m_place->unique_id.isEmpty();
}

bool ItemLocation::operator<(const ItemLocation &rhs) const
{
    if (m_place->type == rhs.m_place->type) {
        switch (m_place->type) {
        case ItemLocationType::STASH:
            return m_place->tab_id < rhs.m_place->tab_id;
        case ItemLocationType::CHARACTER:
            return (QString::localeAwareCompare(m_place->character_sortname,
                                                rhs.m_place->character_sortname)
                    < 0);
        default:
            spdlog::error("Invalid location type: {}", m_place->type);
            return true;
        }
    } else {
        // STASH locations will always be less than CHARACTER locations.
        return (m_place->type == ItemLocationType::STASH);
    }
}

bool ItemLocation::operator==(const ItemLocation &other) const
{
    return m_place->unique_id == other.m_place->unique_id;
}

bool ItemLocation::RendersSameAs(const ItemLocation &other) const
{
    return (GetHeader() == other.GetHeader()) && (m_place->color == other.m_place->color);
}
