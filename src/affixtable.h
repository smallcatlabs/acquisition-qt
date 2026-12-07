// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QHashFunctions> // Needed for std::unordered_map<QString, ...>
#include <QString>
#include <QStringList>

#include <optional>
#include <unordered_map>
#include <utility>
#include <vector>

// The side of an item an affix takes. Undecided is the answer whenever the
// game data does not give exactly one: the game's reply names no side, and a
// reader of the copied item (Path of Building) computes with the side it is
// told, so none is ever guessed (#551).
enum class AffixSide : unsigned char { Undecided, Prefix, Suffix };

// How a mod came onto an item, which says where its affix is looked for.
enum class AffixOrigin {
    // The item rolled it, or an essence, a fossil or an unveiling gave it:
    // an ordinary explicit mod, whatever the game flags it (fractured,
    // rare-only).
    Rolled,
    // Added at the crafting bench.
    Crafted,
};

// The affixes of the game data (RePoE's mods.json), reduced to what gives a
// mod line's side: for each mod name (ModCatalogue), which side the mods
// that show a line of that name take, and where each of them can be. Built
// once and not changed afterwards (GameData holds one).
//
// The game's reply for an item carries a mod's text and nothing else, so a
// line is all there is to look an affix up by, and several mods show the
// same line: tiers of one affix, the local and the global form of a stat, a
// hybrid mod and a plain one. The line has a side only if every mod that
// can be on the item takes the same one.
//
// Which mods can be on an item. The item exists, and may have been made
// under rules the game no longer has, so a mod is left out only by what the
// game data says of the kinds of item the mod is about, never by what it
// says of today's chances:
//
// - Its domain. A flask's mod is on no ring.
// - The tags its spawn weights name (Tags, below): an item with none of
//   them is not one of the mod's items.
// - For a craft the bench offers, the item classes the bench offers it for.
//
// A weight of zero leaves no mod out. The game data writes a mod taken out
// of the pool with its tags kept and every weight zero
// (DelveArmourLightningResistance1, a prefix that shows the line of the
// lightning resistance suffix), and a mod taken off one kind of item the
// same way: zero says "not rolled today", and items made before carry the
// mod still. A craft the bench does not offer is read the same way, by its
// tags.
class AffixTable
{
public:
    // The tags a mod's spawn weights name, "default" aside: the kinds of
    // item the mod is about, whatever weight each has. Nothing when the
    // weights do not say: they name no tag (an essence's mod, many a
    // retired one), or give "default" a weight, which is every item.
    //
    // This reads a zeroed list as still naming where the mod was. It would
    // be wrong for a mod that named only the items it was kept off, was
    // rolled on all others through "default", and then had that zeroed too.
    // The game data of 3.30 shows no such list among the mods of gear,
    // maps, flasks and jewels: every zeroed list there names a tag some mod
    // that rolls today is placed by, and the mods without a weight in the
    // two families of gear placed through "default" (life, life
    // regeneration) name no tag at all.
    using Tags = std::optional<std::vector<QString>>;
    static Tags NamedTags(const std::vector<std::pair<QString, int>> &spawn_weights);

    // A prefix or suffix that is not a craft.
    struct Rolled
    {
        AffixSide side{AffixSide::Undecided};
        // The domain of the items it is for: "item", "flask", "area".
        QString domain;
        Tags only_on;

        bool operator==(const Rolled &) const = default;
    };

    // A craft the bench does not offer: one of an earlier bench.
    struct FormerCraft
    {
        AffixSide side{AffixSide::Undecided};
        Tags only_on;

        bool operator==(const FormerCraft &) const = default;
    };

    // The mods of one name that say the same are kept once.
    void AddRolled(const QString &mod_name, const Rolled &affix);
    // A craft the bench offers for this item class.
    void AddCrafted(const QString &mod_name, const QString &item_class, AffixSide side);
    void AddFormerCraft(const QString &mod_name, const FormerCraft &craft);

    // The side of the affix that shows a line of this mod name on an item of
    // this item class (its key in the game data, "Body Armour"), domain and
    // tags. No side for an item of no class or no domain: one the game data
    // does not know.
    //
    // Rolled: the mods of the item's domain whose tags do not leave the item
    // out. An item of the domain "item" can also carry the mods of the
    // domains "delve" (a fossil's), "unveiled" and "mercenary" (those of a
    // mercenary's gear).
    //
    // Crafted: the crafts the bench offers for the item's class, and the
    // former crafts whose tags do not leave the item out.
    AffixSide SideOf(const QString &mod_name,
                     AffixOrigin origin,
                     const QString &item_class,
                     const QString &domain,
                     const QStringList &tags) const;

private:
    struct Named
    {
        std::vector<Rolled> rolled;
        // Item class and side.
        std::vector<std::pair<QString, AffixSide>> crafted;
        std::vector<FormerCraft> former_crafts;
    };

    std::unordered_map<QString, Named> m_by_name;
};
