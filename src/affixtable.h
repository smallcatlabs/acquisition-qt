// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QHashFunctions> // Needed for std::unordered_map<QString, ...>
#include <QString>

#include <set>
#include <unordered_map>
#include <utility>
#include <vector>

// The side of an item an affix takes. Undecided is the answer whenever the
// game data does not give exactly one: the game's reply names no side, and a
// reader of the copied item (Path of Building) computes with the side it is
// told, so none is ever guessed (#551).
enum class AffixSide : unsigned char { Undecided, Prefix, Suffix };

// The affixes of the game data (RePoE's mods.json), reduced to what gives a
// mod line's side: for each mod name (ModCatalogue), the side and the domain
// of every prefix and suffix that shows a line of that name. Built once and
// not changed afterwards (GameData holds one).
//
// The game's reply for an item carries a mod's text and nothing else, so a
// line is all there is to look an affix up by, and several mods show the
// same line: tiers of one affix, the local and the global form of a stat, a
// hybrid mod and a plain one, a craft and the mod an item rolls. The line
// has a side only if every mod that can show it on the item takes the same
// one.
//
// Which mods those are is decided by one thing, the mod's domain (ruled
// 2026-12-07, #648):
//
// - A mod whose domain is also a base item's domain ("item", "flask",
//   "jewel", "abyss_jewel", "area") is on items of that domain only. A
//   flask's mod is on no ring.
// - A mod of any other domain ("crafted", "delve", "unveiled") is asked on
//   every item. Such a domain names how a mod comes onto an item, not which
//   items it is on: a fossil's mods are on gear and on jewels alike.
//
// Nothing else narrows them: not the spawn weights or the tags they name,
// not what the game flags the line (crafted, fractured), not the item
// classes the crafting bench offers a craft for. Each says how a mod gets
// onto an item today, and an item that exists may have been made under
// other rules: a mod the game took out of the pool keeps its tags with
// every weight zero, and a cluster jewel takes its notables by a tag its
// enchantment gives, which no base item has. So the common lines have no
// side: lightning resistance is a suffix everywhere but for one prefix a
// fossil once gave.
class AffixTable
{
public:
    AffixTable() = default;
    // `item_domains`: the domains the base items of the game data have.
    explicit AffixTable(std::set<QString> item_domains);

    // A prefix or a suffix that shows a line of this mod name. The mods of
    // one name that say the same are kept once.
    void Add(const QString &mod_name, const QString &mod_domain, AffixSide side);

    // The side of the affix that shows a line of this mod name on an item
    // of this domain. No side for an item of no domain: one the game data
    // does not know.
    AffixSide SideOf(const QString &mod_name, const QString &item_domain) const;

private:
    std::set<QString> m_item_domains;
    // Mod name -> the domain and side of each mod that shows it.
    std::unordered_map<QString, std::vector<std::pair<QString, AffixSide>>> m_by_name;
};
