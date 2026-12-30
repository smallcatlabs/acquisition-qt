// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2014 Ilya Zhuravlev

#include "modlist.h"

#include <QRegularExpression>
#include <QRegularExpressionMatch>
#include <QStringBuilder>

#include <utility>

#include "gamedata.h"
#include "pseudomods.h"

ModReading ReadModLine(const GameData &game_data, const QString &line, UnnamedLine unnamed)
{
    const QString generic_line = ModCatalogue::generic(line);
    ModReading reading;
    if (auto match = game_data.mods().match(line, generic_line)) {
        reading.mod = std::move(match);
        reading.is_known = true;
        return reading;
    }

    if ((unnamed == UnnamedLine::FiledUnderItsText) && !line.trimmed().isEmpty()) {
        // The game data did not foresee this line; the item still has it
        // (#429). A sign is left in the text, as the game data leaves it
        // where it writes one ("-# to ..."). A line without text has no
        // name to be filed under.
        static const QRegularExpression number(R"([0-9]+(?:\.[0-9]+)?)");
        ModCatalogue::Match &own = reading.mod.emplace();
        auto numbers = number.globalMatchView(line);
        while (numbers.hasNext()) {
            own.numbers.push_back(numbers.next().capturedView(0).toDouble());
        }
        own.name = line;
        own.name.replace(number, "#");
    }

    // The pseudo-mods read such a line by the catalogue's rewrite, as they
    // always have, whether or not it is filed under its own text.
    if (PseudoModsBySummedMod().contains(generic_line)) {
        // Where no value can be read, the line does not count (#265).
        if (auto numbers = ModCatalogue::MatchMod(generic_line, line)) {
            reading.summed = ModCatalogue::Match{generic_line, std::move(*numbers)};
        }
    }
    return reading;
}

void AddModToTable(const GameData &game_data,
                   const QString &mod,
                   ModTable &output,
                   UnnamedLine unnamed,
                   const QStringList &sources)
{
    const auto file = [&output, &sources](const QString &name, double value) {
        output[name] += value;
        for (const QString &source : sources) {
            output[SourcedName(source, name)] += value;
        }
    };
    // Pseudo-mods sum the mods they name. They sum every line and have no
    // source.
    const auto add_to_pseudo_mods = [&output](const QString &name, double value) {
        const PseudoModLookup &lookup = PseudoModsBySummedMod();
        const auto it = lookup.find(name);
        if (it == lookup.end()) {
            return;
        }
        for (const auto &[pseudo_mod, weight] : it->second) {
            output[pseudo_mod] += value * weight;
        }
    };

    const ModReading reading = ReadModLine(game_data, mod, unnamed);
    if (reading.mod) {
        // The same mod can appear in several sections (implicit and explicit,
        // say); the item's value is the sum of its lines (#262).
        const QString &name = reading.mod->name;
        const double value = MeanOf(reading.mod->numbers);
        file(name, value);
        if (reading.is_known) {
            // A line that is the negated form of the trade site's stat is that
            // stat as well, below zero, and feeds the pseudo-mods as that (#780).
            const QString site_name = game_data.NegatedNameOf(name);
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
        add_to_pseudo_mods(reading.summed->name, MeanOf(reading.summed->numbers));
    }
}

const QStringList &StatSources()
{
    static const QStringList sources{"explicit", "implicit", "crafted", "fractured", "enchant"};
    return sources;
}

QStringList SourcesIn(std::uint8_t bits)
{
    QStringList sources;
    for (qsizetype n = 0; n < StatSources().size(); ++n) {
        if ((bits & SourceBit(static_cast<ModSource>(n))) != 0) {
            sources << StatSources()[n];
        }
    }
    return sources;
}

QString SourcedName(const QString &source, const QString &name)
{
    // Built in one piece: every item keeps its names, and a string that was
    // added to keeps room for more.
    return source % ' ' % name;
}

QString WithoutSource(const QString &name)
{
    const qsizetype space = name.indexOf(' ');
    return (space > 0 && StatSources().contains(name.first(space))) ? name.sliced(space + 1)
                                                                    : QString();
}
