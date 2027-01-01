// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "modlinetable.h"

#include <utility>

#include "gamedata.h"
#include "modlist.h"
#include "pseudomods.h"

namespace {

    // A name's source, by its place in statSources(), where the name (case
    // folded) begins with one.
    std::optional<size_t> sourceOf(const QString &folded, const QString &rest)
    {
        if (rest.isEmpty()) {
            return std::nullopt;
        }
        const QString word = folded.first(folded.size() - rest.size() - 1);
        return static_cast<size_t>(statSources().indexOf(word));
    }

    template<typename T>
    size_t vectorBytes(const std::vector<T> &vector)
    {
        return vector.capacity() * sizeof(T);
    }

    template<typename Value>
    size_t hashBytes(const QHash<QString, Value> &hash)
    {
        // A place for each entry there is room for, and its byte in the
        // table of places.
        return static_cast<size_t>(hash.capacity()) * (sizeof(QString) + sizeof(Value) + 1);
    }

} // namespace

ModLineTable::ModLineTable()
    // The template that adds to nothing.
    : m_templates{{0, 0}}
{
    Q_ASSERT(static_cast<size_t>(statSources().size()) + 1 == kKeysOfAName);
}

ModLineTable::LineId ModLineTable::idOf(const GameData &game_data,
                                        const QString &line,
                                        UnnamedLine unnamed)
{
    const std::scoped_lock lock(m_mutex);
    const auto by_unnamed = static_cast<size_t>(unnamed);
    if (const auto found = m_line_ids.constFind(line); found != m_line_ids.cend()) {
        if (const LineId id = found->by_unnamed[by_unnamed]; id != kNoLine) {
            return id;
        }
    }
    bool is_known = false;
    const LineId id = add(game_data, line, unnamed, is_known);
    LineIds &ids = m_line_ids[text(id)];
    if (is_known) {
        ids.by_unnamed.fill(id);
    } else {
        ids.by_unnamed[by_unnamed] = id;
    }
    return id;
}

ModLineTable::LineId ModLineTable::add(const GameData &game_data,
                                       const QString &line,
                                       UnnamedLine unnamed,
                                       bool &is_known)
{
    const ModReading reading = readModLine(game_data, line, unnamed);
    is_known = reading.is_known;
    const Line record{{readingOf(game_data,
                                 reading.is_known ? TemplateKind::Known : TemplateKind::OwnText,
                                 reading.mod),
                       readingOf(game_data, TemplateKind::Summed, reading.summed)}};

    const auto id = static_cast<LineId>(m_lines.size());
    const Place place = placeOf(id);
    Q_ASSERT(place.block < kBlocks);
    if (!m_texts[place.block]) {
        m_texts[place.block] = std::make_unique<QString[]>(kFirstBlock << place.block);
    }
    m_texts[place.block][place.at] = line;
    m_lines.push_back(record);
    return id;
}

ModLineTable::Reading ModLineTable::readingOf(const GameData &game_data,
                                              TemplateKind kind,
                                              const std::optional<ModCatalogue::Match> &match)
{
    if (!match) {
        return {};
    }
    const Reading reading{.template_id = templateOf(game_data, kind, match->name),
                          .first_number = static_cast<std::uint32_t>(m_numbers.size()),
                          .numbers = static_cast<std::uint32_t>(match->numbers.size())};
    m_numbers.insert(m_numbers.end(), match->numbers.begin(), match->numbers.end());
    return reading;
}

std::uint32_t ModLineTable::templateOf(const GameData &game_data,
                                       TemplateKind kind,
                                       const QString &name)
{
    auto &ids = m_template_ids[static_cast<size_t>(kind)];
    if (const auto found = ids.constFind(name); found != ids.cend()) {
        return *found;
    }

    const size_t first = m_addends.size();
    const auto add_to = [this, &game_data](const QString &to, double weight, bool has_sources) {
        const NameId id = nameOf(to.toCaseFolded());
        m_addends.push_back({.name = to,
                             .name_id = id,
                             .key = m_names[id].key,
                             .weight = weight,
                             .has_sources = has_sources,
                             .is_known = game_data.isModName(to)});
    };
    // Pseudo-mods sum the mods they name. They sum every line and have no
    // source.
    const auto add_to_pseudo_mods = [&add_to](const QString &summed, double sign) {
        const PseudoModLookup &lookup = pseudoModsBySummedMod();
        const auto it = lookup.find(summed);
        if (it == lookup.end()) {
            return;
        }
        for (const auto &[pseudo_mod, weight] : it->second) {
            add_to(pseudo_mod, sign * weight, false);
        }
    };

    if (kind != TemplateKind::Summed) {
        add_to(name, 1.0, true);
    }
    if (kind != TemplateKind::OwnText) {
        // A line that is the negated form of the trade site's stat is that
        // stat as well, below zero, and feeds the pseudo-mods as that (#780).
        const QString site_name = (kind == TemplateKind::Known) ? game_data.negatedNameOf(name)
                                                                : QString();
        if (site_name.isEmpty()) {
            add_to_pseudo_mods(name, 1.0);
        } else {
            add_to(site_name, -1.0, true);
            add_to_pseudo_mods(site_name, -1.0);
        }
    }

    const auto id = static_cast<std::uint32_t>(m_templates.size());
    m_templates.push_back(
        {static_cast<std::uint32_t>(first), static_cast<std::uint32_t>(m_addends.size() - first)});
    ids.insert(name, id);
    return id;
}

ModLineTable::NameId ModLineTable::nameOf(const QString &folded)
{
    if (const auto found = m_name_ids.constFind(folded); found != m_name_ids.cend()) {
        return *found;
    }
    // A name that begins with the word of a source is what the rest of it is
    // under that source: one key for the two, as they are one text.
    const QString rest = withoutSource(folded);
    std::optional<ModKey> sourced;
    if (const auto source = sourceOf(folded, rest)) {
        sourced = keyOf(nameOf(rest), *source);
    }
    const auto id = static_cast<NameId>(m_names.size());
    m_names.push_back({folded, sourced.value_or(id * kKeysOfAName)});
    m_name_ids.insert(folded, id);
    return id;
}

size_t ModLineTable::Reader::keyEnd() const
{
    return m_table.m_names.size() * kKeysOfAName;
}

size_t ModLineTable::Reader::recordBytes() const
{
    size_t bytes = vectorBytes(m_table.m_lines) + vectorBytes(m_table.m_numbers)
                   + vectorBytes(m_table.m_templates) + vectorBytes(m_table.m_addends)
                   + vectorBytes(m_table.m_names) + hashBytes(m_table.m_line_ids)
                   + hashBytes(m_table.m_name_ids);
    for (const auto &ids : m_table.m_template_ids) {
        bytes += hashBytes(ids);
    }
    for (size_t block = 0; block < kBlocks; ++block) {
        bytes += m_table.m_texts[block] ? (kFirstBlock << block) * sizeof(QString) : 0;
    }
    return bytes;
}

std::optional<ModLineTable::Asked> ModLineTable::Reader::find(const QString &name) const
{
    const QString folded = name.toCaseFolded();
    const QString rest = withoutSource(folded);
    std::optional<Asked> asked;
    if (const auto found = m_table.m_name_ids.constFind(folded);
        found != m_table.m_name_ids.cend()) {
        asked = Asked{.key = m_table.m_names[*found].key};
    }
    if (const auto source = sourceOf(folded, rest)) {
        if (const auto found = m_table.m_name_ids.constFind(rest);
            found != m_table.m_name_ids.cend()) {
            asked = Asked{.key = keyOf(*found, *source),
                          .source = static_cast<std::uint8_t>(1U << *source),
                          .sourced_name = *found};
        }
    }
    return asked;
}

QString ModLineTable::Reader::foldedText(ModKey key) const
{
    const QString &name = m_table.m_names[key / kKeysOfAName].folded;
    const ModKey source = key % kKeysOfAName;
    return (source == 0) ? name : sourcedName(statSources()[source - 1], name);
}
