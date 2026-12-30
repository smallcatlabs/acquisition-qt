// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QHash>
#include <QString>

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <vector>

#include "modcatalogue.h"

class GameData;
enum class UnnamedLine; // modlist.h

// The mod lines of all items, each distinct one held once (#1003). A line is
// a tuple: the text an item shows ("Adds 10 to 20 Fire Damage"), the numbers
// in it (10 and 20), and a template, which is all that its words say: the
// names it adds to, each with a weight. An item holds the id of each of its
// lines (ItemModLine, item.h), and a search asks by id (ModSum,
// filters/modsmatcher.h).
//
// The table is a memo: what a line is follows from the game data and the
// line alone, so it is worked out when an item first has the line, and every
// thread gets the same answer. The game data owns one (GameData::mod_lines),
// and so does every item built from it, so no item outlives the lines it
// points at, whichever goes first.
//
// An id is a place in this table and in no other, and depends on the order
// the lines were first seen in. It never leaves the process: nothing stores
// one, and nothing shows one.
//
// The table does not shrink: the lines of items that have gone stay until
// the table goes, with the session's game data. That is meant. A line is
// about three hundred bytes with its text (items_benchmark says), and most
// come back with the next item.
//
// Threads. A line is never changed once it is in the table, and its text
// never moves, so a text is read without the lock (text()). Everything else
// is in vectors that move when they grow, and is read under the lock
// (read()). One lock is enough: the start-up load builds its items on a
// thread of its own and a refresh builds them on the main thread, rarely at
// the same time. If items were ever built on several threads at once, a
// shared lock for a line that is already here would take its place.
class ModLineTable
{
public:
    using LineId = std::uint32_t;
    using NameId = std::uint32_t;

    // A name with one of the sources (StatSources) or with none, as one
    // number: what a key of a table of an item's mods is as text. Two keys
    // are equal exactly when their texts (SourcedName) are one name whatever
    // the case, also where a name begins with the word of a source itself
    // ("Implicit Modifiers Cannot Be Changed").
    using ModKey = std::uint32_t;

    // One name a line adds to, and how: its value times the weight.
    struct Addend
    {
        // As this line spells it. A name is one whatever its case (#541),
        // and so is its id.
        QString name;
        NameId name_id;
        ModKey key; // of the name without a source
        double weight;
        // Whether the line adds to the name under each of its sources too.
        // A total sums every line and has no source.
        bool has_sources;
        // Whether the game data has the name, in this spelling.
        bool is_known;
    };

    // What a search asks for: the key, and where the key has a source, the
    // name and the bit of that source (ItemModLine::sources).
    struct Asked
    {
        ModKey key;
        std::uint8_t source{0};
        NameId sourced_name{0};
    };

    ModLineTable();
    ModLineTable(const ModLineTable &) = delete;
    ModLineTable &operator=(const ModLineTable &) = delete;

    // The id of a line, which is put in the table if it is not there.
    // `game_data` is the one that owns this table.
    //
    // It is a line as an item files it: one that the game data does not
    // know has two records, for the items that file it under its own text
    // and for those that do not (Item::unnamed_lines). So what a line adds
    // to is a matter of its id, and no reader asks what item it is on.
    LineId idOf(const GameData &game_data, const QString &line, UnnamedLine unnamed);

    // The line as an item shows it. It takes no lock: a text is written
    // before idOf gives its id to anybody, at an address it keeps, and
    // whoever has the id got it from there.
    const QString &text(LineId id) const
    {
        const Place place = placeOf(id);
        return m_texts[place.block][place.at];
    }

    // The table's other parts, for as long as this lives: it holds the lock,
    // so whoever has one calls idOf on no account.
    class Reader
    {
    public:
        size_t lineCount() const { return m_table.m_lines.size(); }
        size_t templateCount() const { return m_table.m_templates.size(); }
        size_t nameCount() const { return m_table.m_names.size(); }
        size_t numberCount() const { return m_table.m_numbers.size(); }
        // Every addend has a number below this one (forEachAddend).
        size_t addendCount() const { return m_table.m_addends.size(); }
        // Every key is below this one.
        size_t keyEnd() const;
        // What the table takes without the characters of its texts: an
        // estimate, since the hashes do not say what they hold.
        size_t recordBytes() const;

        // The key a name has, or nothing where no line adds to it: `name` as
        // a search has it, with a source's word before it or none.
        std::optional<Asked> find(const QString &name) const;

        // The text of a key, case folded.
        QString foldedText(ModKey key) const;

        // Calls visit(addend, value, number) for each name a line adds to,
        // in the order an item's sums take them: `value` is what the line
        // adds, and `number` is the addend's among all addends.
        template<typename Visit>
        void forEachAddend(LineId id, Visit &&visit) const
        {
            for (const Reading &reading : m_table.m_lines[id].readings) {
                const Template &adds_to = m_table.m_templates[reading.template_id];
                if (adds_to.count == 0) {
                    continue;
                }
                const double mean = MeanOf(
                    std::span(m_table.m_numbers).subspan(reading.first_number, reading.numbers));
                for (size_t n = adds_to.first; n < adds_to.first + adds_to.count; ++n) {
                    const Addend &addend = m_table.m_addends[n];
                    // A product by itself, never one step with the addition
                    // to a sum: a compiler may round the two as one on one
                    // platform and not on another.
                    const double value = mean * addend.weight;
                    visit(addend, value, n);
                }
            }
        }

    private:
        friend class ModLineTable;
        explicit Reader(const ModLineTable &table)
            : m_table(table)
            , m_lock(table.m_mutex)
        {}

        const ModLineTable &m_table;
        std::scoped_lock<std::mutex> m_lock;
    };
    Reader read() const { return Reader(*this); }

    // The key of a name under a source, by the source's place in
    // StatSources().
    static ModKey keyOf(NameId name, size_t source)
    {
        return name * kKeysOfAName + 1 + static_cast<ModKey>(source);
    }

private:
    // One for no source, and one for each of StatSources().
    static constexpr ModKey kKeysOfAName = 6;

    // What the words of a line add to: some of m_addends, one after another.
    struct Template
    {
        std::uint32_t first;
        std::uint32_t count;
    };
    // A template and the numbers that go with it, some of m_numbers.
    struct Reading
    {
        std::uint32_t template_id;
        std::uint32_t first_number;
        std::uint32_t numbers;
    };
    // The two readings of ModReading: the mod, and what the totals read of a
    // line the game data does not know, whose numbers can be others. One
    // that is not there has the template that adds to nothing.
    struct Line
    {
        std::array<Reading, 2> readings;
    };
    struct Name
    {
        QString folded;
        ModKey key; // of the name without a source
    };

    // The names a mod adds to depend on what the line's reading found.
    enum class TemplateKind { Known, OwnText, Summed };

    // Where a text is: the blocks double in size, so that a fixed number of
    // them holds any id there can be and none of them ever moves.
    struct Place
    {
        size_t block;
        size_t at;
    };
    static constexpr size_t kFirstBlock = 1024;
    static constexpr size_t kBlocks = 22;
    static Place placeOf(LineId id)
    {
        const size_t n = size_t{id} + kFirstBlock;
        const size_t size = std::bit_floor(n);
        return {static_cast<size_t>(std::bit_width(size) - std::bit_width(kFirstBlock)), n - size};
    }

    LineId add(const GameData &game_data, const QString &line, UnnamedLine unnamed, bool &is_known);
    Reading readingOf(const GameData &game_data,
                      TemplateKind kind,
                      const std::optional<ModCatalogue::Match> &match);
    std::uint32_t templateOf(const GameData &game_data, TemplateKind kind, const QString &name);
    NameId nameOf(const QString &folded);

    mutable std::mutex m_mutex;

    std::array<std::unique_ptr<QString[]>, kBlocks> m_texts;
    std::vector<Line> m_lines;
    // One pool for the numbers of all lines, which have one or two each.
    std::vector<double> m_numbers;
    std::vector<Template> m_templates;
    std::vector<Addend> m_addends;
    std::vector<Name> m_names;

    // By a line's text, its id by UnnamedLine: one id twice for a line the
    // game data knows.
    static constexpr LineId kNoLine = ~LineId{0};
    struct LineIds
    {
        std::array<LineId, 2> by_unnamed{kNoLine, kNoLine};
    };
    QHash<QString, LineIds> m_line_ids;
    // By TemplateKind and then by the name as the line's reading spells it.
    std::array<QHash<QString, std::uint32_t>, 3> m_template_ids;
    QHash<QString, NameId> m_name_ids; // by the name, case folded
};
