// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2014 Ilya Zhuravlev

#pragma once

#include <QHashFunctions> // Needed to avoid obscure errors in std::unordered_map with QString keys.
#include <QString>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <ranges>
#include <span>
#include <tuple>
#include <unordered_map>
#include <vector>

#include "buyout.h"
#include "itemlegacy/itemlegacy.h"
#include "itemlocation.h"
#include "modlinetable.h"
#include "modtable.h"
#include "poe/types/displaymode.h"
#include "poe/types/item.h"
#include "poe/types/itemproperty.h"
#include "poe/types/itemsocket.h"

namespace poe {

    struct Item;

}

struct ItemSocketGroup
{
    int r{0};
    int g{0};
    int b{0};
    int w{0};
};

struct ItemPropertyValue
{
    QString str;
    int type;
};

struct ItemProperty
{
    QString name;
    std::vector<ItemPropertyValue> values;
    poe::DisplayMode display_mode;
};

// A requirement has the shape of a property, in the API too, and at least
// one value: one the API sends without any is not kept. Most are a name and
// a value to follow it ("Level", "68"). The name of one with display mode 3
// is a pattern its values go into: "Level {0} in {1}" with "4" and "Any
// Job", on heist gear (#677).
using ItemRequirement = ItemProperty;

// What a socket is, decided once from the game's socket attribute: "S",
// "D", "I", "G", "A" or "DV" (or the colour "R", "G", "B", "W", "A", "DV").
enum class SocketKind : unsigned char { Red, Green, Blue, White, Abyss, Resonator, Unknown };

struct ItemSocket
{
    unsigned char group;
    SocketKind kind;
};

class GameData;

// The sections an item's mod lines are shown and searched in. They are
// declared in the order an item holds its lines and its sums take them
// (Item::LoadModifiers): of lines whose names differ only in case the first
// spells the name, and a sum of fractions depends on the order in its last
// digit. What shows an item has its own order.
enum class ModSection : unsigned char {
    Crafted,
    Crucible,
    Enchant,
    Explicit,
    Fractured,
    Implicit,
    Mutated,
    Rune,
    Vestigial,
    // What the scourging gave an item. It is summed as the others are, after
    // them, and is none of the sections of Item::text_mods: whoever shows or
    // judges an item asks for these lines by themselves (Item::scourge_mods).
    Scourge
};
// Without the scourge lines.
inline constexpr size_t kModSectionCount = static_cast<size_t>(ModSection::Scourge);

enum class UnnamedLine;               // modlist.h
enum class AffixSide : unsigned char; // affixtable.h

// One mod line of an item: which line it is, and what the item knows of it.
// Eight bytes, and nothing of the line itself, which the table holds once for
// every item that has it (ModLineTable).
struct ItemModLine
{
    ModLineTable::LineId id;
    ModSection section;
    // The sources of the trade site's stats that the line has, a bit each
    // (SourceBit, modlist.h).
    std::uint8_t sources;
    // The side of its affix, for the header GameText writes. It is looked up
    // only for a line whose header names one (Item::LoadModifiers).
    AffixSide side;
    // A line of the fractured section that the game flags crafted as well.
    // GameText names both kinds in its header (#668), and the item is
    // crafted by it (Item::crafted, #680); everything else reads the line as
    // a fractured one.
    bool crafted_too;
};

// The text of an item's mod line, read from the table without a lock.
struct ModLineText
{
    const ModLineTable *table{nullptr};
    const QString &operator()(const ItemModLine &line) const { return table->text(line.id); }
};

// Some of an item's mod lines as their texts, in order: a view that copies
// nothing, with empty(), size() and []. It is good for as long as the item.
using ItemMods = std::ranges::transform_view<std::span<const ItemModLine>, ModLineText>;

// One allocated node of an item's crucible tree, as far as the header the
// game's copy writes over its lines needs it: its tier, when the API sends
// one, and how many lines are its own. The lines are in the item's crucible
// section (Item::text_mods), each node's together and the nodes in order.
struct ItemCrucibleNode
{
    std::optional<unsigned> tier;
    size_t lines;
};

class Item
{
public:
    enum INFLUENCE_TYPES {
        NONE,
        SHAPER,
        ELDER,
        CRUSADER,
        REDEEMER,
        HUNTER,
        WARLORD,
        SYNTHESISED,
        FRACTURED,
        SEARING_EXARCH,
        EATER_OF_WORLDS
    };

    // The game data names the item's category and its mods; it is read
    // here and not kept.
    Item(const GameData &game_data, const poe::Item &item, const ItemLocation &base_location);

    // Building an item reports, in the log, what its reply holds that the
    // code assumes the game does not send. A report that can repeat for
    // every item of an account is made at warning the first time in the
    // process and at debug afterwards (first_report_of, item.cpp), so what
    // is logged for one item depends on the items built before it.
    //
    // While one of these lives, every such report is made at warning, on
    // every thread, and says nothing about later ones: what is logged for
    // an item is then a matter of that item alone. The application makes
    // none. It is for code that says what the application makes of each
    // item of a reply by itself, whatever the process built before. They
    // are counted, so one may live inside another.
    class ReportEveryOccurrence
    {
    public:
        ReportEveryOccurrence();
        ~ReportEveryOccurrence();
        ReportEveryOccurrence(const ReportEveryOccurrence &) = delete;
        ReportEveryOccurrence &operator=(const ReportEveryOccurrence &) = delete;
    };

    const QString &id() const { return m_uid; }
    const QString &name() const { return m_name; }
    const QString &typeLine() const { return m_typeLine; }
    // The base type the item's class was found by (GameData::ClassOf).
    const QString &baseType() const { return m_baseType; }
    QString PrettyName() const;
    bool identified() const { return m_identified; }
    bool corrupted() const { return m_corrupted; }
    // Such an item is corrupted() too.
    bool twiceCorrupted() const { return m_double_corrupted; }
    bool mirrored() const { return m_mirrored; }
    // Has a veiled affix, on either side.
    bool veiled() const { return (m_veiled_prefixes > 0) || (m_veiled_suffixes > 0); }
    bool crafted() const { return m_crafted; }
    bool enchanted() const { return m_enchanted; }
    bool fractured() const { return m_fractured; }
    bool split() const { return m_split; }
    bool synthesized() const { return m_synthesized; }
    bool mutated() const { return m_mutated; }
    bool hasInfluence(INFLUENCE_TYPES type) const
    {
        return std::ranges::contains(m_influenceList, type);
    }
    INFLUENCE_TYPES influenceLeft() const
    {
        return m_influenceList.empty() ? NONE : m_influenceList[0];
    }
    INFLUENCE_TYPES influenceRight() const
    {
        return m_influenceList.empty()       ? NONE
               : m_influenceList.size() == 1 ? m_influenceList[0]
                                             : m_influenceList[1];
    }
    bool hasInfluence() const { return !m_influenceList.empty(); }
    // Every influence of the item, and whether it is synthesised or
    // fractured, which the Inf column draws with them: in the order they
    // were read.
    const std::vector<INFLUENCE_TYPES> &influences() const { return m_influenceList; }
    // The line the game writes on an item for an influence, or for being
    // synthesised or fractured: "Shaper Item", "Fractured Item". Empty for
    // NONE. It is the one list of these words: the game's copy of an item
    // (GameText) writes them, and the local control's `items` says them.
    static QString InfluenceLine(INFLUENCE_TYPES influence);
    // The kinds of legacy item this one is, each with what decided it, in
    // the order of LegacyKinds(); none for most items, and none for an item
    // outside a permanent league of Path of Exile 1 (LegacyGate). They are
    // worked out once, when the item is built (#836).
    const std::vector<ItemLegacy> &legacy() const { return m_legacy; }
    bool IsLegacy(LegacyKind kind) const
    {
        return std::ranges::contains(m_legacy, kind, &ItemLegacy::kind);
    }
    int w() const { return m_w; }
    int h() const { return m_h; }
    // None when the reply named no frame; a number the enum has no name for is
    // kept.
    std::optional<poe::FrameType> frameType() const { return m_frameType; }
    // What becomes of a mod line that fits no mod name of the game data
    // (#429). On a gem, a currency item and a divination card the lines
    // are the game's description of the item, so they are dropped; on
    // every other item such a line is filed under its own text.
    UnnamedLine unnamed_lines() const;
    // The names in the mod table that are no mod name of the game data: a
    // line's own text, and every name with a source (SourcedName). The Mods
    // filter's list of names takes them from the loaded items
    // (ModNameList::AddOwnTextNames).
    const std::vector<QString> &own_text_mods() const { return m_own_text_mods; }
    const QString &icon() const { return m_icon; }
    // Property values as the game displays them ("8.00%", "35-120"), for
    // columns and other display; Quality and Level are stored stripped.
    // What Path of Exile 2 names "Critical Hit Chance" and "Block chance" is
    // under Path of Exile 1's names; text_properties() has the game's own.
    const std::map<QString, QString> &properties() const { return m_properties; }
    // The properties whose value is a single number, parsed: a leading "+"
    // and a trailing "%" are dropped. Ranges and other non-numbers are absent.
    // A catalyst's "Quality (<kind>)" also counts as "Quality" here unless the
    // item carries a plain Quality property.
    const std::map<QString, double> &numeric_properties() const { return m_numeric_properties; }
    const std::vector<ItemProperty> &text_properties() const { return m_text_properties; }
    const std::vector<ItemRequirement> &text_requirements() const { return m_text_requirements; }
    // The skills a Path of Exile 2 item grants, each a line of the tooltip:
    // "Grants Skill" with the value "Level 1 Raise Shield". No filter reads
    // them: the skill is an item of its own, socketed in this one (#645).
    const std::vector<ItemProperty> &granted_skills() const { return m_granted_skills; }
    // What a utility flask or a Path of Exile 2 charm does while it is in
    // use: the game shows these lines after the properties. They are not in
    // the mod table, since the item gives them only then (#645).
    const std::vector<QString> &utility_mods() const { return m_utility_mods; }
    // The mods the scourging gave an item, and the tier it was scourged to; a
    // scourged map has the tier alone.
    ItemMods scourge_mods() const { return text_mods(ModSection::Scourge); }
    std::optional<unsigned> scourge_tier() const { return m_scourge_tier; }
    // The item's mod lines by section, as the game shows them, its markup
    // read as text; most sections of an item have no line. The crucible
    // section holds the lines of the allocated nodes of the item's crucible
    // tree, that of a node that gives a support gem among them, and nothing
    // of a node that is not allocated (#675). The mod table is made of the
    // lines of all the sections, and of the item's scourge mods, which are in
    // none of them (#797).
    ItemMods text_mods(ModSection section) const
    {
        return ItemMods(lines_of(section), ModLineText{m_mod_line_table.get()});
    }
    // All of them, in the order of ModSection.
    std::array<ItemMods, kModSectionCount> text_mods() const;
    // Every line that is summed, by id: those of the sections in the order
    // of ModSection, each section's in the order the game sent them, and
    // then the scourge lines. A search reads these, and nothing of the
    // table (ModSum, filters/modsmatcher.h).
    const std::vector<ItemModLine> &mod_lines() const { return m_mod_lines; }
    // The table the ids are of.
    const ModLineTable &mod_line_table() const { return *m_mod_line_table; }
    const std::vector<ItemSocket> &text_sockets() const { return m_text_sockets; }
    // The damage of each element a weapon has, a range ("10-20"). Its type is
    // the element: an ElementalDamageType (itemconstants.h).
    const std::vector<ItemPropertyValue> &elemental_damage() const { return m_elemental_damage; }
    // Requirement values by name, with "Strength", "Dexterity" and
    // "Intelligence" stored under "Str", "Dex" and "Int". A requirement
    // whose name is a pattern ("Level {0} in {1}", a level in a heist job)
    // is under the pattern as sent, with its first value: it is not the
    // "Level" a character needs, and no filter asks for it (#677).
    const std::map<QString, int> &requirements() const { return m_requirements; }
    double DPS() const;
    double pDPS() const;
    double eDPS() const;
    double cDPS() const;
    int sockets_cnt() const { return m_sockets_cnt; }
    int links_cnt() const { return m_links_cnt; }
    const ItemSocketGroup &sockets() const { return m_sockets; }
    const std::vector<ItemSocketGroup> &socket_groups() const { return m_socket_groups; }
    const ItemLocation &location() const { return m_location; }
    // Rebase the embedded location onto fresh tab metadata after a tab-list
    // reconciliation.
    void RebaseLocation(const ItemLocation &fresh_tab) { m_location.rebaseTabMetadata(fresh_tab); }
    const QString &note() const { return m_note; }
    // The price the note sets, or [Ignore] for "Do not index" (#663), parsed
    // once when the item is built; a null buyout when the note sets neither
    // (ParseItemNote returns an active buyout or a null one), so a type other
    // than inherit means the note prices it.
    const Buyout &note_price() const { return m_note_price; }
    // The reply gave the item a maximum stack size. A ratio prices a lot, so
    // only on such an item is it a price: on any other the trade site lists
    // nothing (trade-ground-truth T19; for a tab's name, T11). The site's
    // own list of what its bulk exchange takes (T33) is on no surface the
    // application may read, and is narrower than this: an item that stacks
    // and is not on it is still read as priced by its ratio (#563).
    bool Stacks() const { return m_stacks; }
    bool HasNotePrice() const { return m_note_price.type != Buyout::BUYOUT_TYPE_INHERIT; }
    const QString &category() const { return m_category; }
    // The item's class as the game writes it ("Belts"); empty for an item
    // whose base type the game data does not have.
    const QString &item_class() const { return m_item_class; }
    int count() const { return m_count; }
    const ModTable &mod_table() const { return m_mod_table; }
    int ilvl() const { return m_ilvl; }
    // The tie-break every order of items ends on, as references: name,
    // then id (M3 D5). Items it leaves equal, such as two of one name that
    // have no id, keep the order they had: every sort of items is stable.
    // It is the tie-break's one definition: operator< compares two of
    // these, and Column::suffix copies one into the sort key. pretty_name is
    // this item's PrettyName(), which the caller computes once and keeps
    // alive while the tuple is used; a temporary is refused.
    using TieBreak = std::tuple<const QString &, const QString &>;
    TieBreak tie_break(const QString &pretty_name) const { return {pretty_name, m_uid}; }
    TieBreak tie_break(const QString &&pretty_name) const = delete;
    bool operator<(const Item &other) const;
    // Whether Path of Building imports this item: decided by its item class
    // (GameData::ClassOf) when the item was built.
    bool Wearable() const { return m_wearable; }
    // The item as the game's Ctrl+Alt+C copies it, which Path of Building
    // and Awakened PoE Trade both read. The API sends no affix name, tier
    // or roll range, so each mod's header says only what kind of mod it is;
    // the header of a fractured, a crafted and a rare-only mod also names
    // its side, prefix or suffix, where the game data gave exactly one
    // (#551). The allocated nodes of a crucible tree are a section of their
    // own, each node under a header that names its tier; it is the last
    // section but for the note (#666).
    QString GameText() const;

private:
    void LoadInfluences(const poe::Item &item);
    // The side of the affix one of this item's lines shows: the game data's
    // answer for the item's class (GameData::SideOf).
    using SideOf = std::function<AffixSide(const QString &)>;
    std::span<const ItemModLine> lines_of(ModSection section) const
    {
        const auto lines = std::ranges::equal_range(m_mod_lines, section, {}, &ItemModLine::section);
        return {lines.begin(), lines.end()};
    }
    void LoadModifiers(const GameData &game_data, const poe::Item &item, const SideOf &side_of);
    void LoadProperties(const std::vector<poe::ItemProperty> &properties);
    void LoadRequirements(const std::vector<poe::ItemProperty> &requirements);
    void LoadSockets(const std::vector<poe::ItemSocket> &sockets);

    QString m_name;
    ItemLocation m_location;
    QString m_typeLine;
    QString m_baseType;
    QString m_category;
    QString m_item_class; // as the game writes it: "Belts"
    bool m_identified{true};
    bool m_corrupted{false};
    bool m_crafted{false};
    bool m_enchanted{false};
    bool m_fractured{false};
    bool m_split{false};
    bool m_synthesized{false};
    bool m_mutated{false};
    bool m_wearable{false};
    bool m_stacks{false};
    // The API's doubleCorrupted (corrupted() is true too) and duplicated,
    // which only the game's copy of the item writes (GameText), and the tier
    // of its scourged.
    bool m_double_corrupted{false};
    bool m_mirrored{false};
    std::optional<unsigned> m_scourge_tier;
    std::vector<INFLUENCE_TYPES> m_influenceList;
    // Veiled affixes, by side. The API sends no text for them, only an id
    // that names the side ("Suffix05").
    unsigned char m_veiled_prefixes{0};
    unsigned char m_veiled_suffixes{0};
    int m_w{0};
    int m_h{0};
    std::optional<poe::FrameType> m_frameType;
    int m_foil_variation{0}; // the API's foilVariation; 0 when it sends none
    QString m_icon;
    std::map<QString, QString> m_properties;
    std::map<QString, double> m_numeric_properties;
    std::vector<ItemPropertyValue> m_elemental_damage;
    int m_sockets_cnt{0};
    int m_links_cnt{0};
    ItemSocketGroup m_sockets;
    std::vector<ItemSocketGroup> m_socket_groups;
    std::map<QString, int> m_requirements;
    int m_count{1};
    int m_ilvl{0};
    std::vector<ItemProperty> m_text_properties;
    std::vector<ItemRequirement> m_text_requirements;
    std::vector<ItemProperty> m_granted_skills;
    // By section (mod_lines()).
    std::vector<ItemModLine> m_mod_lines;
    // Beside the lines, since a search reads both. The item shares the table
    // with the game data it was built from, and so can outlive that and
    // never the table.
    std::shared_ptr<const ModLineTable> m_mod_line_table;
    std::vector<ItemSocket> m_text_sockets;
    std::vector<QString> m_utility_mods;
    // The allocated nodes of the item's crucible tree, in the order of their
    // numbers in the tree, which is the order the game's copy writes them in
    // (#666). Their lines are the crucible section's, each node's
    // together and in that order, where the item's other readers find them
    // (#675); here is what GameText writes over each node's lines, and only
    // GameText reads it. The API's `crucibleMods` is one list of lines, in
    // an order that takes a node's lines apart, so it is not what is kept; a
    // node that gives a support gem takes its line from that list. With it,
    // the section holds all the lines of the allocated nodes of every item
    // seen: nothing is kept of a node that is not allocated.
    std::vector<ItemCrucibleNode> m_crucible_nodes;
    std::vector<ItemLegacy> m_legacy;
    QString m_note;
    ModTable m_mod_table;
    std::vector<QString> m_own_text_mods;
    QString m_uid;
    // Beside m_uid, which every price read touches: a member elsewhere in
    // the item costs every effective read a cache miss (#293 benchmark).
    Buyout m_note_price;
};

using Items = std::vector<std::shared_ptr<Item>>;
