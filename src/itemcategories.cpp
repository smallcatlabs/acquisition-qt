// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2022 testpushpleaseignore <elnino2k10@gmail.com>

#include "itemcategories.h"

#include <QByteArray>
#include <QString>

#include <memory>

#include "gamedata.h"
#include "util/spdlog_qt.h" // IWYU pragma: keep

namespace {

    // The files read so far and the value built from them (#296): every
    // function here answers from that one value.
    GameDataFiles published_files;
    std::shared_ptr<const GameData> published = std::make_shared<const GameData>();

} // namespace

GameDataFiles &PublishedGameDataFiles()
{
    return published_files;
}

void RepublishGameData()
{
    published = GameData::Build(published_files);
}

const GameData &PublishedGameData()
{
    return *published;
}

void InitItemClasses(const QByteArray &classes)
{
    published_files.item_classes = classes;
    RepublishGameData();
}

void InitItemBaseTypes(const QByteArray &baseTypes)
{
    published_files.base_items = baseTypes;
    RepublishGameData();
}

QString GetItemCategory(const QString &baseType)
{
    return published->ItemCategory(baseType);
}

QStringList BaseTypesOfClass(const QString &classId)
{
    return published->BaseTypesOfClass(classId);
}

const QStringList &GetItemCategories()
{
    if (published->item_categories().isEmpty()) {
        // Not an error: a login can come before the game data, and the
        // search form asks again when it arrives (#386).
        spdlog::debug("Item categories are not loaded yet");
    }
    return published->item_categories();
}

bool IsPathOfBuildingItemClass(const QString &classId)
{
    return published->IsPathOfBuildingItemClass(classId);
}

bool IsPathOfBuildingBaseType(const QString &baseType)
{
    return published->IsPathOfBuildingBaseType(baseType);
}
