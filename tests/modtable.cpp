// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2014 Ilya Zhuravlev

#include "modtable.h"

#include "gamedata.h"
#include "item.h"
#include "pseudomods.h"

namespace {

    void addLine(const ModLineTable::Reader &lines,
                 ModLineTable::LineId id,
                 std::uint8_t sources,
                 ModTable &table)
    {
        lines.forEachAddend(id, [&](const ModLineTable::Addend &addend, double value, size_t) {
            table[addend.name] += value;
            for (size_t n = 0; addend.has_sources && (n < kModSourceCount); ++n) {
                if ((sources & sourceBit(static_cast<ModSource>(n))) != 0) {
                    table[sourcedName(statSources()[static_cast<qsizetype>(n)], addend.name)]
                        += value;
                }
            }
        });
    }

} // namespace

ModTable modTableOf(const Item &item)
{
    ModTable table;
    const auto lines = item.modLineTable()->read();
    for (const ItemModLine &line : item.modLines()) {
        addLine(lines, line.id, line.sources, table);
    }
    return table;
}

ModTable modTableOf(const ModLineTable &lines, ModLineTable::LineId id)
{
    ModTable table;
    addLine(lines.read(), id, 0, table);
    return table;
}

void addModToTable(const GameData &game_data,
                   const QString &mod,
                   ModTable &output,
                   UnnamedLine unnamed,
                   const QStringList &sources)
{
    const auto file = [&output, &sources](const QString &name, double value) {
        output[name] += value;
        for (const QString &source : sources) {
            output[sourcedName(source, name)] += value;
        }
    };
    // Pseudo-mods sum the mods they name. They sum every line and have no
    // source.
    const auto add_to_pseudo_mods = [&output](const QString &name, double value) {
        const PseudoModLookup &lookup = pseudoModsBySummedMod();
        const auto it = lookup.find(name);
        if (it == lookup.end()) {
            return;
        }
        for (const auto &[pseudo_mod, weight] : it->second) {
            output[pseudo_mod] += value * weight;
        }
    };

    const ModReading reading = readModLine(game_data, mod, unnamed);
    if (reading.mod) {
        // The same mod can appear in several sections (implicit and explicit,
        // say); the item's value is the sum of its lines (#262).
        const QString &name = reading.mod->name;
        const double value = meanOf(reading.mod->numbers);
        file(name, value);
        if (reading.is_known) {
            // A line that is the negated form of the trade site's stat is that
            // stat as well, below zero, and feeds the pseudo-mods as that (#780).
            const QString site_name = game_data.negatedNameOf(name);
            if (site_name.isEmpty()) {
                add_to_pseudo_mods(name, value);
            } else {
                const double site_value = -value;
                file(site_name, site_value);
                add_to_pseudo_mods(site_name, site_value);
            }
        }
    }
    if (reading.summed) {
        add_to_pseudo_mods(reading.summed->name, meanOf(reading.summed->numbers));
    }
}

ModTable filedLineByLine(const GameData &game_data, const Item &item)
{
    ModTable table;
    for (const ItemModLine &line : item.modLines()) {
        QStringList sources;
        for (qsizetype n = 0; n < statSources().size(); ++n) {
            if ((line.sources & sourceBit(static_cast<ModSource>(n))) != 0) {
                sources << statSources()[n];
            }
        }
        addModToTable(game_data,
                      item.modLineTable()->text(line.id),
                      table,
                      item.unnamedLines(),
                      sources);
    }
    return table;
}
