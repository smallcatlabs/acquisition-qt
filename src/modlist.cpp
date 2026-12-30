// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2014 Ilya Zhuravlev

#include "modlist.h"

#include <QRegularExpression>
#include <QRegularExpressionMatch>
#include <QStringBuilder>

#include <optional>

#include "gamedata.h"
#include "modcatalogue.h"
#include "pseudomods.h"

void AddModToTable(const GameData &game_data,
                   const QString &raw_mod,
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

    const QString generic_mod = ModCatalogue::generic(raw_mod);
    const auto match = game_data.mods().match(raw_mod, generic_mod);
    // The name and the value the pseudo-mods read the line by.
    QString summed = generic_mod;
    std::optional<double> value;

    if (match) {
        summed = match->name;
        value = MeanOf(match->numbers);
        // The same mod can appear in several sections (implicit and explicit,
        // say); the item's value is the sum of its lines (#262).
        file(summed, *value);
        // A line that is the negated form of the trade site's stat is that
        // stat as well, below zero, and feeds the pseudo-mods as that (#780).
        if (const QString site_name = game_data.NegatedNameOf(match->name); !site_name.isEmpty()) {
            summed = site_name;
            value = -*value;
            file(summed, *value);
        }
    } else if ((unnamed == UnnamedLine::FiledUnderItsText) && !raw_mod.trimmed().isEmpty()) {
        // The game data did not foresee this line; the item still has it
        // (#429). A sign is left in the text, as the game data leaves it
        // where it writes one ("-# to ..."). A line without text has no
        // name to be filed under.
        static const QRegularExpression number(R"([0-9]+(?:\.[0-9]+)?)");
        ModNumbers own_numbers;
        auto numbers = number.globalMatchView(raw_mod);
        while (numbers.hasNext()) {
            own_numbers.append(numbers.next().capturedView(0).toDouble());
        }
        QString own_text = raw_mod;
        own_text.replace(number, "#");
        file(own_text, MeanOf(own_numbers));
    }

    // Pseudo-mods sum the mods they name. A line that matched no template
    // still feeds them under its rewritten text, as it always has. They sum
    // every line and have no source.
    const PseudoModLookup &lookup = PseudoModsBySummedMod();
    const auto it = lookup.find(summed);
    if (it == lookup.end()) {
        return;
    }
    if (!match) {
        const auto numbers = ModCatalogue::MatchMod(generic_mod, raw_mod);
        if (!numbers) {
            // No value can be read, so the line does not count (#265).
            return;
        }
        value = MeanOf(*numbers);
    }
    for (const auto &[pseudo_mod, weight] : it->second) {
        output[pseudo_mod] += *value * weight;
    }
}

const QStringList &StatSources()
{
    static const QStringList sources{"explicit", "implicit", "crafted", "fractured", "enchant"};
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
