// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2014 Ilya Zhuravlev

#pragma once

#include <QColor>
#include <QObject>
#include <QRectF>
#include <QSharedData>
#include <QString>

#include <optional>

namespace poe {
    struct Character;
    struct Item;
    struct StashTab;
} // namespace poe

// Where an item is: the place, a stash tab or a character, and where in it.
// The location of a place itself says nothing of the second.
//
// The place is shared (#1003): a copy points at the same one, so the items of
// a reply, whose locations are all made from one, have one place between
// them. It never changes once it is made. What gives a location another name
// or position (rebaseTabMetadata, setFetchId) gives it another place, and a
// copy taken before keeps the old one: the shop posts what it captured, and a
// bucket compares its old location with its new one.
class ItemLocation
{
    Q_GADGET
public:
    enum class ItemLocationType : int { STASH, CHARACTER };
    Q_ENUM(ItemLocationType)

    // Where on a character an item sits when it is neither worn nor carried
    // (F63): on its guardian or attached to its Wickerman (#418), or among
    // its skills (#643). Such an item shows under its character and cannot be
    // listed for sale where it is: a guardian's gear cannot be taken off it,
    // and a Wickerman part or a skill gem has to be taken out first. Like the
    // slot and position, this is the item's own placement: it takes no part in
    // the location's identity, order or row.
    enum class Container { None, Guardian, Wickerman, Skills };

    // What the character list says of a character besides its name (#985).
    // The game sends each flag only where it is true, so one an entry has
    // not is false.
    struct CharacterListing
    {
        // The class as the game names it: the ascendancy once the character
        // has one, and in Path of Exile 2 names such as `Witch3`.
        QString class_name;
        int level{0};
        bool current{false};
        bool ruthless{false};
        bool expired{false};
        bool deleted{false};
    };

    ItemLocation();
    // `realm` is the realm the stash or character was read under (#641): the
    // realm of the request that listed or fetched it, which is the session's,
    // for a reply read back from the store as for a fresh one. It is not an
    // item's own `realm`, which a Path of Exile 1 item does not send (N43).
    // The refresh and the start-up load say it for every location they make.
    // Without one the location is of no realm, and so of no game
    // (poe::GameOfRealm): that is for a test that makes a location by hand
    // and reads neither.
    //
    // A character has no tab index: nothing reads one for a character (its
    // header and sort order use its name), so it stays at the default (#294).
    explicit ItemLocation(const poe::Character &character, const QString &realm = {});
    explicit ItemLocation(const poe::StashTab &stash, const QString &realm = {});
    // Copied and never moved: a location that was moved from would have no
    // place, and every function reads it.
    ItemLocation(const ItemLocation &) = default;
    ItemLocation &operator=(const ItemLocation &) = default;
    ~ItemLocation() = default;

    ItemLocation getItemLocation(const poe::Item &item) const;
    // The same location, for the items of one of the character's containers.
    ItemLocation inContainer(Container container) const;
    Container container() const { return m_container; }
    // False for an item in any of those containers: it has no price, from
    // any source, is never posted and has no forum code.
    bool CanBeListed() const;
    // The location line of an item shown under `row` (the row's current
    // metadata): the row's header, and the container the item is in.
    QString GetItemHeader(const ItemLocation &row) const;
    // What the place's row shows: a tab's number and name, or a character's
    // name, and after it `(deleted)` or `(expired)` where the game's list
    // flags the character so (#985).
    QString GetHeader() const;
    QRectF GetRect() const;
    QString GetForumCode(const QString &realm,
                         const QString &league,
                         unsigned int stash_index) const;

    bool IsValid() const;
    bool operator<(const ItemLocation &other) const;
    bool operator==(const ItemLocation &other) const;
    // True when both render the same header: the same header text and
    // colour. A metadata delta that changes neither needs no repaint.
    bool RendersSameAs(const ItemLocation &other) const;

    ItemLocationType type() const { return m_place->type; }
    QString tab_label() const { return m_place->tab_label; }
    // The game's own name for the kind of tab a stash is (`PremiumStash`,
    // `MapStash`, `Folder`); empty for a character.
    QString tab_type() const { return m_place->tab_type; }
    QString character() const { return m_place->character; }
    bool socketed() const { return m_socketed; }
    bool removeonly() const { return m_place->removeonly; }
    int tab_index() const { return m_place->tab_id; }
    QColor color() const { return m_place->color; }
    QString id() const { return m_place->unique_id; }

    // What the stash list says of a tab besides its name, type and position
    // (#985), from a list reply and from the stored list alike. Whether the
    // tab is public in the game: the game says so only of one that is.
    bool is_public() const { return m_place->is_public; }
    // The tab's colour as the game sent it, which is not always six digits;
    // empty where it sent none. color() is the colour read from it, which
    // the window paints.
    QString colour_sent() const { return m_place->colour_sent; }
    // What the character list says of a character. Nothing for a stash tab,
    // and for a character that was given without a class: the game names a
    // class for every character, so that one is a row of the store that a
    // version before schema 6 wrote, of which the list has not been stored
    // since (CharacterRepo::getCharacterList), or one a test made by hand.
    const std::optional<CharacterListing> &listing() const { return m_place->listing; }

    // The realm this location was read under, spelled as a request spells
    // it (`pc`, `sony`, `xbox`, `poe2`); empty for a location made without
    // one. The game is derived from it (poe::GameOfRealm) and stored nowhere.
    // Like the fetch id it takes no part in operator== or operator<: a
    // session has one realm, which all its locations carry, and the store
    // keys a stash, a character and a price by an id alone, so no key and no
    // stored price moves with it.
    QString realm() const { return m_place->realm; }

    // The id of the stash or character an item was actually fetched from.
    // For children of MapStash/UniqueStash tabs this is the child's own id
    // while id() stays the parent's (the display tab). Folder children are
    // ordinary tabs: they arrive via the stash list and display under their
    // own id (see the F49 ledger entry). The fetch id keys the per-reply
    // atomic item replacement in RefreshWorker and is deliberately
    // excluded from operator== and operator<, so buyout keys and sort order
    // do not depend on it.
    QString fetch_id() const { return m_place->fetch_id; }
    void setFetchId(const QString &id);

    // Folder membership (folder-tree D1): the stash id of the folder this
    // tab sits in, empty when it is in none. Tab metadata like the label,
    // so a tab moved between folders in game is a metadata change; like
    // the fetch id it takes no part in operator==, operator< or GetHeader.
    QString folder_id() const { return m_place->folder_id; }
    // True for a stash of the game's "Folder" tab type.
    bool IsFolder() const { return m_place->is_folder; }

    // Refresh the tab-level metadata (label, colours, position, type,
    // character name, folder, and what else the lists say of the place) from
    // a freshly listed location for the same tab, keeping the per-item
    // fields (slot position, size, sockets, inventory), the fetch id and the
    // realm.
    void rebaseTabMetadata(const ItemLocation &fresh);
    // Points at the place of `other`, a location of the same tab, and keeps
    // the per-item fields. Items rebased one by one would each have a place.
    void sharePlaceOf(const ItemLocation &other) { m_place = other.m_place; }
    bool sharesPlaceWith(const ItemLocation &other) const { return m_place == other.m_place; }
    // Tells places apart without reading them, while the locations live. Two
    // places can be of one tab (a parent's children, or a tab before and
    // after a refresh), so this is not the tab's identity.
    const void *placeKey() const { return m_place.constData(); }

private:
    struct Place : QSharedData
    {
        ItemLocationType type{ItemLocationType::STASH};
        QColor color{QColorConstants::Black};
        bool removeonly{false};
        int tab_id{0};

        //this would be the value "tabs -> id", which seems to be a hashed value generated on their end
        QString unique_id;

        QString fetch_id;

        // The realm of the request this location came from; empty if none was
        // given.
        QString realm;

        // This is the "type" field from GGG, which is different from the ItemLocationType
        // used by Acquisition.
        QString tab_type;

        QString tab_label;
        QString character;
        QString character_sortname;

        // The containing folder's stash id; empty outside a folder.
        QString folder_id;
        // tab_type == "Folder", cached: the items model asks per data() call.
        bool is_folder{false};

        // What the lists say besides: see is_public(), colour_sent(), listing().
        bool is_public{false};
        QString colour_sent;
        std::optional<CharacterListing> listing;
    };

    explicit ItemLocation(const Place &place);

    // Never null.
    QExplicitlySharedDataPointer<const Place> m_place;

    int m_x{0}, m_y{0}, m_w{0}, m_h{0};
    bool m_socketed{false};
    Container m_container{Container::None};
    // The slot of an item of a character; empty for one of a stash, where
    // the game sends it too and nothing reads it.
    QString m_inventory_id;
};

using ItemLocationType = ItemLocation::ItemLocationType;

using Locations = std::vector<ItemLocation>;
