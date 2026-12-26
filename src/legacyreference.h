// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QByteArray>
#include <QHashFunctions> // Needed for std::unordered_map<QString, ...>
#include <QString>

#include <optional>
#include <unordered_map>
#include <vector>

// The legacy reference dataset (#840): what is known of the forms a unique
// item has had, of whether it can still be obtained, of the item types that
// no longer drop, and of the modifiers that can no longer roll on a kind of
// item. The game's replies say none of this, and the legacy
// filters (#835) find such items by comparing an item with these facts.
//
// The application carries the dataset as one file, which
// tools/legacy_dataset/build_legacy_dataset.py writes from Path of Building's
// unique items and from facts written down by hand; README.md there says
// what the file holds and leaves out. It is a file of Path of Exile 1: Path
// of Exile 2 has none.
//
// A value is immutable once read, and is part of a GameData.
class LegacyReference
{
public:
    // One of the forms a unique has had: a variant, or a version. Path of
    // Building keeps the two apart for an item that has both a choice
    // (which of three mods it has) and a history.
    struct Form
    {
        // As Path of Building names it: "Pre 3.8.0", "Current", "Fire".
        QString name;
        // The game version that ended the form, from a name with "Pre" in
        // it; empty for any other. A retired form says the item read this
        // way before that version; whether copies from then still do is the
        // game's to say for each change.
        QString retired_in;
        // A name that is only a version ("3.19.0") beside a current form:
        // not the current form, and the name does not say which side of
        // that version it is on.
        QString as_of;
    };

    // A mod line, with its rolls as ranges: "(25-30)% increased Cold Damage".
    // A mod the game writes over two lines is two of these.
    struct Line
    {
        QString text;
        // The forms that have the line, as indices into the unique's
        // variants and versions. An empty list is every one of them.
        std::vector<int> variants;
        std::vector<int> versions;
        // "crafted", "enchant" or "fractured".
        std::vector<QString> flags;
        // On a line only retired forms have: the game version whose change
        // to it reached the copies there were, as the patch notes say. Such
        // a copy is the item of today, though it can still show this text
        // ("the level will display incorrectly unless a Divine Orb is
        // used"), so the line says nothing of a copy's age. Empty for any
        // other line.
        QString updated_in;
        // On a line no form has: the game version that took it from the
        // unique, from the patch notes, where Path of Building lists only
        // the line of today. The line's forms say nothing then. Empty for
        // any other line.
        QString retired_in;
    };

    struct Base
    {
        QString name;
        // The variants with this base type; empty for every one.
        std::vector<int> variants;
    };

    struct Unique
    {
        QString name;
        // One, or one for each variant that changed it (Blightwell).
        std::vector<Base> bases;
        // False for a unique Path of Building marks as no longer obtainable.
        bool obtainable{true};
        std::vector<QString> leagues;
        std::vector<Form> variants;
        std::vector<Form> versions;
        std::vector<Line> implicits;
        std::vector<Line> explicits;
    };

    // An item type the hand-written facts name.
    struct ItemType
    {
        QString name;
        bool drops{true};
        // Not empty: the entry is of an item of the type with one of these
        // enchantment lines, each as AffixTable::KeyOf writes it, and says
        // nothing of any other (a Medium Cluster Jewel of the aura type).
        std::vector<QString> enchantments;
        // The game version that changed it, and where that is said.
        QString since;
        QString source;
    };

    // What the hand-written facts say of a unique by its name: that it can
    // no longer be obtained, where Path of Building does not say so or does
    // not have the unique at all (a unique map, a Harbinger piece), or that
    // new copies have another name. A note says one of the two.
    struct UniqueNote
    {
        QString name;
        bool obtainable{true};
        // The name the unique has had since: Iron Heart is The Iron Fortress.
        // Copies from before keep the old one.
        QString renamed_to;
        // The game version that changed it, and where that is said.
        QString since;
        QString source;
    };

    // A modifier a patch note says can no longer roll on a kind of item
    // (#846): the items that had it kept it, and nothing puts the same line
    // in the same place on that kind of item today. One entry is one
    // statement of a note, which often names several lines.
    struct RetiredMod
    {
        // What the entry is, for whoever reads the file: "Resistances on
        // weapons".
        QString name;
        // Each line as AffixTable::KeyOf writes one: "#% to Fire Resistance".
        std::vector<QString> lines;
        // The item classes as the game writes them: "Daggers", "Abyss
        // Jewels".
        std::vector<QString> item_classes;
        // Where on the item the line is: "implicit", "explicit",
        // "fractured" or "crafted", the reply's member without its "Mods".
        std::vector<QString> sections;
        // Only on an item the game flags synthesised, and only as an
        // implicit: the line is one a synthesis no longer gives.
        bool synthesised{false};
        // The game version that stopped it, and where that is said.
        QString since;
        QString source;
    };

    // Where facts of the file come from, and under which licence.
    struct Source
    {
        QString name;
        QString url;
        QString revision;
        QString date;
        QString licence;
        // The copyright and permission notice the licence asks to be kept
        // with copies.
        QString notice;
    };

    // The file the application carries, in its resources.
    static QString BundledPath();

    // The dataset of a file's bytes, or why they cannot be read. No bytes
    // are the dataset with nothing in it, and no error.
    static std::optional<QString> Read(const QByteArray &bytes, LegacyReference &reference);

    const std::vector<Source> &sources() const { return m_sources; }
    const std::vector<Unique> &uniques() const { return m_uniques; }
    const std::vector<ItemType> &item_types() const { return m_item_types; }
    const std::vector<UniqueNote> &unique_notes() const { return m_unique_notes; }
    const std::vector<RetiredMod> &retired_mods() const { return m_retired_mods; }

    // The uniques of a name, in the file's order: more than one where a
    // name is on several base types (Grand Spectrum).
    std::vector<const Unique *> UniquesNamed(const QString &name) const;

    // The item type of a name, or null.
    const ItemType *ItemTypeNamed(const QString &name) const;

    // The note on the unique of a name, or null.
    const UniqueNote *UniqueNoteNamed(const QString &name) const;
    // The retired modifiers that name this line in this section on an item
    // of this class, in the file's order. `line_key` is AffixTable::KeyOf
    // the item's line; the class is taken whatever its case, since an
    // item's category is its class in lower case.
    std::vector<const RetiredMod *> RetiredModsFor(const QString &line_key,
                                                   const QString &item_class,
                                                   const QString &section) const;

private:
    std::vector<Source> m_sources;
    std::vector<Unique> m_uniques;
    std::vector<ItemType> m_item_types;
    std::vector<UniqueNote> m_unique_notes;
    // Name -> indices into the lists above.
    std::unordered_map<QString, std::vector<size_t>> m_uniques_by_name;
    std::unordered_map<QString, size_t> m_item_types_by_name;
    std::unordered_map<QString, size_t> m_unique_notes_by_name;
    std::vector<RetiredMod> m_retired_mods;
    // A line's key -> the retired modifiers that name it.
    std::unordered_map<QString, std::vector<size_t>> m_retired_mods_by_line;
};
