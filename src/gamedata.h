// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QByteArray>
#include <QHashFunctions> // Needed for std::unordered_map<QString, ...>
#include <QSet>
#include <QString>
#include <QStringList>

#include <map>
#include <memory>
#include <optional>
#include <set>
#include <unordered_map>
#include <utility>
#include <vector>

#include "affixtable.h"
#include "legacyreference.h"
#include "modcatalogue.h"
#include "modlinetable.h"
#include "modnamemap.h"
#include "poe/types/frametype.h"
#include "poe/types/itemproperty.h"
#include "propertytable.h"
#include "textpool.h"

// The bytes of the game-data files (RePoE) a GameData is built from. A file
// that could not be read is empty.
struct GameDataFiles
{
    QByteArray item_classes{};
    QByteArray base_items{};
    // The main one first.
    std::vector<QByteArray> stat_translations{};
    // mods.min.json: what gives a mod line's side (SideOf, #551) and an
    // enchantment line's source (EnchantmentSourceOf, #837).
    QByteArray mods{};
    // The legacy reference dataset (legacyreference.h, #840), which the
    // application carries; RePoE does not publish it. Empty for a game that
    // has none.
    QByteArray legacy_reference{};
};

// Where an enchantment line comes from, for the two sources the game data
// names that give no enchantment any more (#837). Other is every other
// line: one of a source that still gives it, and one the game data does not
// know.
enum class EnchantmentSource : unsigned char { Other, Labyrinth, HarvestFlask };

// The game data an Item is built from (#296): the item classes, the base
// items, the mod names of the stat translations and the sides of the affixes
// that show them. Immutable once built, so any thread may read one; it is
// handed around as a shared_ptr to const.
//
// Three parts grow, each behind a lock of its own: the table of the mod
// lines seen so far (mod_lines), which is a memo of what the immutable parts
// say of a line, that of the property lines (property_lines), and the texts
// that items share (texts). Each gives any thread the answer it gives every
// other, and no reader can tell whether a line or a text was in it before.
//
// A default-constructed GameData is the one no file gave anything: Captured
// Beasts as its only category, and the pseudo-mods as its only mod names.
// Build gives the loaded one.
class GameData
{
public:
    GameData();

    // Read the files. No file, network or global state is touched: the
    // value depends on the bytes alone. A file that cannot be parsed (or is
    // empty) gives no entries, the others still do, and errors() says which
    // failed; the application runs on with what loaded, as it always has.
    // The pseudo-mods are mod names whatever the files hold.
    //
    // The sides of mod lines (SideOf) are the one thing that needs more
    // than its own file: a side is what every mod that shows a line agrees
    // on, so none is given unless the mods were read whole. Entries read
    // before an error are never used. The base items say which domains are
    // a base item's, and an item of a base that was not read has no side.
    // The stat translations are not read for the sides.
    static std::shared_ptr<const GameData> Build(const GameDataFiles &files);

    // The legacy reference dataset. Empty when no file was given, which is
    // no error, and when the file could not be read, which is one.
    const LegacyReference &legacy_reference() const { return m_legacy_reference; }

    // One line for each file that could not be parsed, in the order read.
    const QStringList &errors() const { return m_errors; }

    // Mod matching (modlist.h, ReadModLine).
    const ModCatalogue &mods() const { return m_mods; }

    // Every mod line an item built from this game data has, held once. The
    // items share it, and keep it for as long as they live.
    const std::shared_ptr<ModLineTable> &mod_lines() const { return m_mod_lines; }

    // Every property and requirement line of those items, held once. They
    // share it as they do the mod lines.
    const std::shared_ptr<PropertyTable> &property_lines() const { return m_property_lines; }

    // The texts that items built from this game data have in common, held
    // once. An item does not need the pool to keep them.
    TextPool &texts() const { return *m_texts; }

    // Whether the game data, or the pseudo-mods, give this mod name.
    bool IsModName(const QString &name) const { return m_mods.contains(name); }

    // A stat of the trade site's searches, by its id there: the site's text
    // for it, and the mod name that is that text, without what the site adds
    // at its end to tell two stats apart ("+# to Armour (Local)"). Each is
    // empty when neither the game data nor the pseudo-mods give it.
    struct TradeStat
    {
        QString text;
        QString mod_name;
    };
    TradeStat TradeStatOf(const QString &id) const;

    // TradeStatOf the other way round: the ids of the site's stats, of every
    // source and in the game data's order, whose mod name is `name`.
    QStringList TradeIdsOf(const QString &name) const;

    // The game writes many stats two ways, by the sign of the value: "10%
    // reduced Movement Speed" is -10 of "#% increased Movement Speed". The
    // trade site has one of the two texts for both, usually but not always
    // the one above zero. For a mod name that is the other one, this is the
    // site's, whose value is this name's negated (#780); empty for any other
    // name. The stat translations say which texts are one stat, which of
    // them print it negated, and which is the site's.
    QString NegatedNameOf(const QString &name) const;

    // Whether the first of the stat translations, the main one, gave any mod
    // name. An export can go out with it empty, which is no error in the
    // file (#644).
    bool NamesMods() const { return m_names_mods; }

    // Every mod name, sorted without regard to case: the names the Mods
    // filter offers.
    const QStringList &mod_names() const { return m_mod_names; }

    // What the game data says an item is: the item class of the base item
    // its reply names (ClassOf). Empty when it names none.
    struct ItemClass
    {
        // The name of the game data's base items the item was found by.
        QString base_name;
        // As the game writes it ("Belts", "One Hand Swords"); empty when
        // the class has none.
        QString name;
        // Whether Path of Building imports the item
        // (IsPathOfBuildingItemClass).
        bool path_of_building{false};
        // The domain of the base item ("item", "flask", "jewel", "area"),
        // which says which affixes can be on the item (SideOf).
        QString domain;

        // The class's name in lower case: the item's category.
        QString category() const { return name.toLower(); }
    };

    // The item class of an item, from what its reply says: its base type,
    // its frame and its properties. The one place a reply's name meets the
    // game data.
    //
    // A captured beast is named after its monster, and the game data has no
    // class for beasts: an item with a "Genus" property is of the
    // application's own class, Captured Beasts, whatever the files hold
    // (#561). It has no base name.
    //
    // The base items are those of the base type's name. When it names none,
    // they are those of the name without a leading "Blighted ",
    // "Blight-ravaged " or "Greater " (a blighted map, a greater part for
    // the Wickerman), or else, for a transfigured gem, those of the name
    // before the last " of " in it.
    // The game data gives some names entries of several classes
    // ("Energy Blade": a skill gem and two swords). The frame chooses among
    // them, a gem's frame taking a gem's class and any other frame another
    // class (#562), and the entry whose key comes last wins among those it
    // leaves (#390); among all of them where the frame fits none, or the
    // reply sends no frame.
    ItemClass ClassOf(const QString &base_type,
                      std::optional<poe::FrameType> frame,
                      const std::optional<std::vector<poe::ItemProperty>> &properties) const;

    // Which side of the item the affix behind one of its mod lines takes
    // (#551): the game's reply does not say, and the game's own copy of the
    // item does. `line` is the line as the item holds it, without markup.
    // Undecided when no affix shows the line, when none that does can be on
    // the item, and when those that can do not all take one side
    // (AffixTable says which affixes are asked, and how a line is compared
    // with a mod's text). What the game flags the line, crafted or
    // fractured, changes nothing.
    AffixSide SideOf(const ItemClass &item_class, const QString &line) const;

    // The affixes that show a line and can be on an item of the class (#845),
    // each with its groups and its values: the ones SideOf asks. `line_key`
    // is AffixTable::KeyOf the line.
    std::vector<AffixTable::Affix> AffixesOf(const ItemClass &item_class,
                                             const QString &line_key) const;

    // The source of an enchantment line (#837): `line` is the line as the
    // item holds it, without markup, and it is compared with a mod's text as
    // a line is for its side (AffixTable::KeyOf), so the value an item
    // shows need not be one the mod gives today.
    //
    // - Labyrinth: the mod's generation type is "enchantment". Every such
    //   mod is one the Labyrinth's font gave a helmet, gloves, boots or a
    //   belt, and no other enchantment has that type. One the game retired
    //   while the font still enchanted is among them, with every spawn
    //   weight zero.
    // - HarvestFlask: the mod's key begins "HarvestFlaskEnchantment". The
    //   game data files the four of them under the generation type "unique",
    //   with much else, so the key is all that tells them.
    //
    // Other when the mods could not be read whole: nothing then says what a
    // line is.
    EnchantmentSource EnchantmentSourceOf(const QString &line) const;

    // The implicits the game data gives the base of an item today (#838):
    // the text of each mod that is one, as the mods write it and without
    // markup, a value that is rolled as its range ("+(20-30) to Dexterity")
    // and a mod of several lines with "\n" between them. A mod that shows
    // nothing is left out.
    //
    // A reply names a base item by its name alone, and several base items
    // can have one name (three are named Two-Stone Ring, each with other
    // resistances): the implicits are those of every base item of the name
    // and of the class's domain, each once, in the game data's order.
    //
    // Nothing when they are not known, which is not the same as an empty
    // list, a base without an implicit: for a class that names no base
    // item, when the mods were not read, and when a base item of the name
    // has an implicit the mods do not have.
    std::optional<QStringList> BaseImplicitsOf(const ItemClass &item_class) const;

    // The item classes' names, and Captured Beasts, sorted: the Category
    // filter's choices.
    const QStringList &item_categories() const { return m_categories; }

    // The names of the base items of one item class, by the class's key in
    // the game data ("Support Skill Gem"), in order.
    QStringList BaseTypesOfClass(const QString &class_id) const;

    // Whether Path of Building imports items of this RePoE item class id:
    // gear (a class the game can give influence tags) or one of
    // PathOfBuildingNonGearClassIds().
    bool IsPathOfBuildingItemClass(const QString &class_id) const;

private:
    void SetModNames(const std::set<QString> &names);
    void SetCategories(QSet<QString> names);

    QStringList m_errors;

    // What is kept of a base item: its item class key, its domain and its
    // implicits. The implicits are the ids of their mods until the mods are
    // read, and then the texts of those mods; without the mods, or with an
    // id the mods do not have, they are not known.
    struct BaseItem
    {
        QString class_id;
        QString domain;
        std::optional<QStringList> implicits;
    };

    std::map<QString, QString> m_class_names; // item class key -> name
    // Base item name -> its entries, in key order.
    std::map<QString, std::vector<BaseItem>> m_base_items;
    // Class ids that carry influence_tags: the gear classes.
    std::set<QString> m_gear_class_ids;
    QStringList m_categories;

    ModCatalogue m_mods;
    // Made with the mod names, which say what a line is.
    std::shared_ptr<ModLineTable> m_mod_lines;
    std::shared_ptr<PropertyTable> m_property_lines{std::make_shared<PropertyTable>()};
    std::unique_ptr<TextPool> m_texts{std::make_unique<TextPool>()};
    QStringList m_mod_names;
    bool m_names_mods{false};
    // The site's stats, in the files' order: the id and the site's text.
    std::vector<std::pair<QString, QString>> m_trade_stats;
    ModNameMap m_negated_names; // name -> the site's name
    AffixTable m_affixes;
    LegacyReference m_legacy_reference;
    // AffixTable::KeyOf a line -> where the enchantment comes from.
    std::unordered_map<QString, EnchantmentSource> m_enchantment_sources;
};

// The item classes, besides gear, whose items Path of Building imports:
// the flasks and the jewels, by RePoE item class id.
const QStringList &PathOfBuildingNonGearClassIds();
