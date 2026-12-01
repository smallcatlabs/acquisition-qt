// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QByteArray>
#include <QString>
#include <QStringList>

#include <map>
#include <memory>
#include <set>
#include <vector>

#include "modcatalogue.h"

// The bytes of the game-data files (RePoE) a GameData is built from. A file
// that could not be read is empty.
struct GameDataFiles
{
    QByteArray item_classes{};
    QByteArray base_items{};
    std::vector<QByteArray> stat_translations{};
};

// The game data an Item is built from (#296): the item classes, the base
// items and the mod names of the stat translations. Immutable once built, so
// any thread may read one; it is handed around as a shared_ptr to const.
//
// A default-constructed GameData is the one no file gave anything: no
// category, and the pseudo-mods as its only mod names. Build gives the
// loaded one.
class GameData
{
public:
    GameData();

    // Read the files. No file, network or global state is touched: the
    // value depends on the bytes alone. A file that cannot be parsed (or is
    // empty) gives no entries, the others still do, and errors() says which
    // failed; the application runs on with what loaded, as it always has.
    // The pseudo-mods are mod names whatever the files hold.
    static std::shared_ptr<const GameData> Build(const GameDataFiles &files);

    // One line for each file that could not be parsed, in the order read.
    const QStringList &errors() const { return m_errors; }

    // Mod matching (modlist.h, AddModToTable).
    const ModCatalogue &mods() const { return m_mods; }

    // Whether the game data, or the pseudo-mods, give this mod name.
    bool IsModName(const QString &name) const { return m_mods.contains(name); }

    // Every mod name, sorted without regard to case: the names the Mods
    // filter offers.
    const QStringList &mod_names() const { return m_mod_names; }

    // The name of a base type's item class, as the game writes it ("Belts",
    // "One Hand Swords"); empty when it has none.
    QString ItemClassName(const QString &base_type) const;

    // The category (the item class's name, in lower case) of a base type;
    // empty when it has none.
    QString ItemCategory(const QString &base_type) const;

    // The item classes' names, sorted: the Category filter's choices.
    const QStringList &item_categories() const { return m_categories; }

    // The names of the base items of one item class, by the class's key in
    // the game data ("Support Skill Gem"), in order.
    QStringList BaseTypesOfClass(const QString &class_id) const;

    // Whether Path of Building imports items of this RePoE item class id:
    // gear (a class the game can give influence tags) or one of
    // PathOfBuildingNonGearClassIds().
    bool IsPathOfBuildingItemClass(const QString &class_id) const;

    // Whether Path of Building imports an item of this base type.
    bool IsPathOfBuildingBaseType(const QString &base_type) const;

private:
    void SetModNames(const std::set<QString> &names);

    QStringList m_errors;

    std::map<QString, QString> m_class_names;       // item class key -> name
    std::map<QString, QString> m_base_type_classes; // base type name -> item class key
    // Class ids that carry influence_tags: the gear classes.
    std::set<QString> m_gear_class_ids;
    QStringList m_categories;

    ModCatalogue m_mods;
    QStringList m_mod_names;
};

// The item classes, besides gear, whose items Path of Building imports:
// the flasks and the jewels, by RePoE item class id.
const QStringList &PathOfBuildingNonGearClassIds();
