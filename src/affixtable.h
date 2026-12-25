// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QHashFunctions> // Needed for std::unordered_map<QString, ...>
#include <QString>
#include <QStringList>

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
// mod line's side and its values: for each line a prefix or a suffix shows,
// the side, the domain, the groups and the range of every mod that shows it.
// Built once and not changed afterwards (GameData holds one).
//
// The game's reply for an item carries a mod's text and nothing else, so a
// line is all there is to look an affix up by, and several mods show the
// same line: tiers of one affix, the local and the global form of a stat, a
// hybrid mod and a plain one, a craft and the mod an item rolls. The line
// has a side only if every mod that can show it on the item takes the same
// one.
//
// Which mods show a line is read from the mod itself: the game data gives
// each mod the text it shows, and a mod is filed under the lines of that
// text (KeyOf). The stat translations are not asked. They give a line one
// mod name, and the mods of another name that reads the same would be left
// out: "Grants Immunity to Shock for 4 seconds if used while Shocked" is one
// stat's whole text and another stat's text at four seconds.
//
// Which of those mods can be on the item is decided by one thing, the mod's
// domain (ruled 2026-12-07, #648):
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

    // What a line is filed under and looked up by: the line with its
    // numbers taken out, so that an item's line and the text of the mod
    // that shows it read the same.
    //
    // - A range of two numbers in brackets, as the game data writes a value
    //   that is rolled, is "#": "(20-35)".
    // - A number is "#", with its decimals: "20", "1.5". So is one the game
    //   wrote into the wording: the 4 of "for 4 seconds".
    // - A "+" or a "-" directly before either is taken out with it: the
    //   sign an item shows can depend on the value.
    // - White space is one space, a line break included, and none at the
    //   ends.
    //
    // Everything else stays as it is, case included. The text is taken
    // without the game's markup.
    static QString KeyOf(const QString &line);

    // The keys of the stat of this key shown the other way round, one for
    // each word that has a counterpart: "#% reduced Charges per use" of "#%
    // increased Charges per use". The game writes a stat below zero so, and
    // a mod may or may not show each of them.
    static QStringList OppositesOf(const QString &key);

    // A line read whole: its key, and the numbers the key leaves out.
    struct Reading
    {
        QString key;
        // For each "#" of the key, in order, the least and the greatest
        // value it stands for: the two ends of a range, or a number twice.
        // A "-" directly before either makes it negative, so "-(20-10)" is
        // from -20 to -10.
        std::vector<std::pair<double, double>> values;
    };

    // KeyOf a line with its numbers kept: how a line of an item is compared
    // with the text of the mod that shows it, values and all (#838).
    static Reading Read(const QString &line);

    // The keys a mod is filed under: `mod_text` is the mod's whole text
    // without markup, one line of the item on each line of it. The item
    // gets each line of the text as a line of its own, or several of them
    // as one line where one stat is shown on several, so the keys are those
    // of every run of lines.
    static QStringList KeysOf(const QString &mod_text);

    // KeysOf, with the numbers of each.
    static std::vector<Reading> ReadingsOf(const QString &mod_text);

    // What is kept of a mod for one line it shows.
    struct Affix
    {
        QString domain;
        AffixSide side{AffixSide::Undecided};
        // The mod's groups. An item has one mod of a group at most.
        std::vector<QString> groups;
        // The ranges of the line's numbers (Reading::values).
        std::vector<std::pair<double, double>> values;
        bool operator==(const Affix &) const = default;
    };

    // A prefix or a suffix that shows this text, filed under KeysOf it. The
    // mods of one line that say the same are kept once.
    void Add(const QString &mod_text,
             const QString &mod_domain,
             AffixSide side,
             const std::vector<QString> &groups = {});

    // The mods that show a line of this key (KeyOf) and can be on an item of
    // this domain, as SideOf counts them. None for an item of no domain.
    std::vector<Affix> AffixesOf(const QString &key, const QString &item_domain) const;

    // The side of the affix that shows this line on an item of this domain;
    // the line without markup. No side for an item of no domain: one the
    // game data does not know.
    AffixSide SideOf(const QString &line, const QString &item_domain) const;

private:
    std::set<QString> m_item_domains;
    // KeyOf a line -> each mod that shows it.
    std::unordered_map<QString, std::vector<Affix>> m_by_line;
};
