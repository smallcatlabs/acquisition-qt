// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2014 Ilya Zhuravlev

#include "modlist.h"

#include <QRegularExpression>
#include <QRegularExpressionMatch>

#include <algorithm>
#include <memory>
#include <vector>

#include "gamedata.h"
#include "item.h"
#include "itemcategories.h"
#include "pseudomods.h"
#include "util/spdlog_qt.h"
#include "util/util.h"

namespace {

    QStringListModel m_mod_list_model;

} // namespace

QStringListModel &mod_list_model()
{
    return m_mod_list_model;
}

void InitStatTranslations()
{
    spdlog::trace("InitStatTranslations() entered");
    PublishedGameDataFiles().stat_translations.clear();
}

void AddStatTranslations(const QByteArray &statTranslations)
{
    spdlog::trace("AddStatTranslations() entered");
    PublishedGameDataFiles().stat_translations.push_back(statTranslations);
}

bool IsModName(const QString &name)
{
    return PublishedGameData().IsModName(name);
}

void AddOwnTextModNames(const std::vector<std::shared_ptr<Item>> &items)
{
    const auto before = [](const QString &a, const QString &b) {
        return a.compare(b, Qt::CaseInsensitive) < 0;
    };
    for (const auto &item : items) {
        for (const QString &name : item->own_text_mods()) {
            int row = 0;
            {
                // The list is in this order (GameData::mod_names); names that
                // differ only in case sit together. The copy shares the
                // model's list, so it is gone before the model changes.
                const QStringList list = m_mod_list_model.stringList();
                const auto [first, last] = std::equal_range(list.begin(), list.end(), name, before);
                if (std::find(first, last, name) != last) {
                    continue;
                }
                row = static_cast<int>(first - list.begin());
            }
            m_mod_list_model.insertRows(row, 1);
            m_mod_list_model.setData(m_mod_list_model.index(row), name);
        }
    }
}

void InitModList()
{
    spdlog::trace("InitModList() entered");

    RepublishGameData();
    const GameData &data = PublishedGameData();
    for (const auto &[pseudo_mod, sources] : PseudoModManager::SUMMING_MODS) {
        for (const QString &source : sources) {
            if (!data.IsModName(source)) {
                spdlog::debug("Pseudo-mod {} sums {}, which no stat translation names",
                              pseudo_mod,
                              source);
            }
        }
    }
    m_mod_list_model.setStringList(data.mod_names());
}

void AddModToTable(const QString &raw_mod, ModTable &output, UnnamedLine unnamed)
{
    const QString generic_mod = ModCatalogue::generic(raw_mod);
    const auto match = PublishedGameData().mods().match(raw_mod, generic_mod);

    if (match) {
        // The same mod can appear in several sections (implicit and explicit,
        // say); the item's value is the sum of its lines (#262).
        output[match->name] += match->value;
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
        output[own_text] += (count > 0) ? sum / count : 0.0;
    }

    // Pseudo-mods sum the mods they name. A line that matched no template
    // still feeds them under its rewritten text, as it always has.
    const QString &source = match ? match->name : generic_mod;
    const auto it = PseudoModManager::SUMMING_MODS_LOOKUP.find(source);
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
    for (const QString &pseudo_mod : it->second) {
        output[pseudo_mod] += value;
    }
}
