// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QJsonObject>
#include <QJsonValue>
#include <QString>

#include <expected>
#include <functional>
#include <vector>

#include "control/controltools.h"
#include "itemlocation.h"

class LocationInventory;

// The one way the control's tools select places (rule 2 of controltools.h,
// #930). A place is a stash tab or a character. Every tool that takes places
// has the argument PlacesArgument() and gives its value to SelectPlaces(), so
// a new way to select is one key here, and every tool has it.
//
// The argument is one JSON object. Each key says something of the places
// meant; the values of one key are alternatives, the keys narrow each other,
// and an object without keys, like no argument at all, means every place:
//
//   {"names": ["Sale 1", "Sale 2"], "types": ["QuadStash"], "checked": true}
//
// A place's id is the game's own, of a stash tab as of a character
// (ItemLocation::id). It means one place where a name can mean several.
//
// A folder holds tabs and is never a place: nothing is done to a folder, and
// its id is never written or refreshed (folder-tree D10). A tab in a folder
// answers to its folder's name, type and id as to its own, so a folder that
// is named, or the type `Folder`, means the tabs in it.

// The word for a character in `types`, and as the type of its row. A tab's
// type is the game's own name for it (ItemLocation::tab_type), none of
// which is this word.
inline constexpr const char *kCharacterType = "Character";

// What a place answers to under `names` and under `types`, and is listed
// as: a tab's name or a character's; a tab's type or kCharacterType.
QString PlaceName(const ItemLocation &place);
QString PlaceType(const ItemLocation &place);

// The folder a tab is in; null where it is in none, or in one that
// `inventory` does not know.
const ItemLocation *PlaceFolder(const ItemLocation &place, const LocationInventory &inventory);

// The argument as a tool lists it: its name, `places`, its JSON Schema with
// the keys and the rule in a few sentences, and for `help` the description
// of every key.
const ControlArgument &PlacesArgument();

struct PlaceSelection
{
    // The places meant, in the selector's own order, which is the same at
    // every call, so that a tool's `limit` cuts the same rows: tabs by their
    // position in the stash, then characters by name, and of two at one
    // position or of one name the one of the lesser id first. It is not the
    // order of the window's tree, which groups a folder's tabs. Never a
    // folder.
    std::vector<ItemLocation> places;
    // What of the argument no place answers to, by key: {"names": ["Sale 9"]}.
    // It is not an error, and a tool says it in its answer. A value that a
    // place answers to is not here, also where another key leaves that
    // place out.
    QJsonObject matched_nothing;
    // The argument gives no key, as {} does: every place is meant, and not
    // only those of `inventory`. `refresh` then refreshes also a place that
    // is not known yet, which no key can select.
    bool every = false;
};

// The places of `inventory` that `argument` means, which is a tool's
// argument `places`. Where the call does not give it (IsGiven), every place
// is meant (PlaceSelection::every), and a key of it that is not given says
// nothing; a tool that acts refuses a call that does not give it, before it
// asks here. `checked` says whether a place's refresh checkbox is checked
// (BuyoutManager::GetRefreshChecked).
// An argument that cannot be read, for a key that is not known or a value
// of the wrong kind, selects nothing: the error is the sentence that says
// what is wrong and names the keys there are.
std::expected<PlaceSelection, QString> SelectPlaces(
    const QJsonValue &argument,
    const LocationInventory &inventory,
    const std::function<bool(const ItemLocation &)> &checked);
