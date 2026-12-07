// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QHashFunctions> // Needed for std::unordered_map<QString, ...>
#include <QString>
#include <QStringList>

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
// hybrid mod and a plain one. They are narrowed to those that can be on the
// item, and the line has a side only if those left all take the same one.
class AffixTable
{
public:
    // A prefix or suffix an item can roll, by what says which items.
    struct Rolled
    {
        AffixSide side{AffixSide::Undecided};
        // The domain of the items it is for: "item", "flask", "area".
        QString domain;
        // Only an essence gives it. Its spawn weights are all zero, and the
        // game data read here does not say which items an essence works on.
        bool essence_only{false};
        // Each tag with whether its weight is above zero, in the game's
        // order: the first tag an item has decides.
        std::vector<std::pair<QString, bool>> spawn_weights;

        bool operator==(const Rolled &) const = default;
    };

    // The mods of one name that say the same are kept once.
    void AddRolled(const QString &mod_name, const Rolled &affix);
    void AddCrafted(const QString &mod_name, const QString &item_class, AffixSide side);

    // The side of the affix that shows a line of this mod name on an item of
    // this item class (its key in the game data, "Body Armour"), domain and
    // tags.
    //
    // Crafted: the mods the crafting bench adds to an item of the class.
    //
    // Rolled: the mods of the item's domain that the first of their tags the
    // item has gives a weight above zero. An item of the domain "item" can
    // also carry the mods of the domains "delve" (a fossil's) and "unveiled",
    // narrowed the same way, and any mod only an essence gives. A mod that
    // reaches an item some other way is not among them, and its line has no
    // side unless a mod that is shows the same line.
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
    };

    static bool CanBeOn(const Rolled &affix, const QString &domain, const QStringList &tags);

    std::unordered_map<QString, Named> m_by_name;
};
