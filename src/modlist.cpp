// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2014 Ilya Zhuravlev

#include "modlist.h"

#include <QRegularExpression>
#include <QRegularExpressionMatch>
#include <QStringBuilder>

#include "gamedata.h"
#include "pseudomods.h"
#include "util/util.h"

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
    auto match = game_data.mods().match(raw_mod, generic_mod);

    if (match) {
        // The same mod can appear in several sections (implicit and explicit,
        // say); the item's value is the sum of its lines (#262).
        file(match->name, match->value);
        // A line that is the negated form of the trade site's stat is that
        // stat as well, below zero, and feeds the pseudo-mods as that (#780).
        if (const QString site_name = game_data.NegatedNameOf(match->name); !site_name.isEmpty()) {
            match = ModCatalogue::Match{site_name, -match->value};
            file(match->name, match->value);
        }
    } else if ((unnamed == UnnamedLine::FiledUnderItsText) && !raw_mod.trimmed().isEmpty()) {
        // The game data did not foresee this line; the item still has it
        // (#429). A sign is left in the text, as the game data leaves it
        // where it writes one ("-# to ..."). A line without text has no
        // name to be filed under.
        static const QRegularExpression number(R"([0-9]+(?:\.[0-9]+)?)");
        double sum = 0.0;
        int count = 0;
        auto numbers = number.globalMatchView(raw_mod);
        while (numbers.hasNext()) {
            sum += numbers.next().capturedView(0).toDouble();
            ++count;
        }
        QString own_text = raw_mod;
        own_text.replace(number, "#");
        file(own_text, (count > 0) ? sum / count : 0.0);
    }

    // Pseudo-mods sum the mods they name. A line that matched no template
    // still feeds them under its rewritten text, as it always has. They sum
    // every line and have no source.
    const QString &summed = match ? match->name : generic_mod;
    const auto it = PseudoModManager::SUMMING_MODS_LOOKUP.find(summed);
    if (it == PseudoModManager::SUMMING_MODS_LOOKUP.end()) {
        return;
    }
    double value = 0.0;
    if (match) {
        value = match->value;
    } else if (!Util::MatchMod(generic_mod.toStdString().c_str(),
                               raw_mod.toStdString().c_str(),
                               &value)) {
        // No value can be read, so the line does not count (#265).
        return;
    }
    for (const auto &[pseudo_mod, weight] : it->second) {
        output[pseudo_mod] += value * weight;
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
