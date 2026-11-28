// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2022 testpushpleaseignore <elnino2k10@gmail.com>

#pragma once

#include <QByteArray>
#include <QString>
#include <QStringList>

#include "gamedata.h"

// The game data the functions below answer from, rebuilt from the files
// given so far whenever one is given (#296).
GameDataFiles &PublishedGameDataFiles();
void RepublishGameData();
const GameData &PublishedGameData();

void InitItemClasses(const QByteArray &classes);
void InitItemBaseTypes(const QByteArray &baseTypes);

QString GetItemCategory(const QString &baseType);

// The names of the base items of one item class, by the class's key in the
// game data ("Support Skill Gem"), in order. Empty before the base items load.
QStringList BaseTypesOfClass(const QString &classId);

const QStringList &GetItemCategories();

// Whether Path of Building imports items of this RePoE item class id: gear
// (a class the game can give influence tags) or one of the classes above.
bool IsPathOfBuildingItemClass(const QString &classId);

// Whether Path of Building imports an item of this base type.
bool IsPathOfBuildingBaseType(const QString &baseType);
