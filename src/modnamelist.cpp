// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "modnamelist.h"

#include <QStringList>

#include <algorithm>

#include "gamedata.h"
#include "item.h"

void ModNameList::SetGameData(const GameData &game_data)
{
    m_model.setStringList(game_data.mod_names());
}

void ModNameList::AddOwnTextNames(const std::vector<std::shared_ptr<Item>> &items)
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
                const QStringList list = m_model.stringList();
                const auto [first, last] = std::equal_range(list.begin(), list.end(), name, before);
                if (std::find(first, last, name) != last) {
                    continue;
                }
                row = static_cast<int>(first - list.begin());
            }
            m_model.insertRows(row, 1);
            m_model.setData(m_model.index(row), name);
        }
    }
}
