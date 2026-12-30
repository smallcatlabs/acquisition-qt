// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QDateTime>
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
// #930), and the one way they answer one (#985). A place is a stash tab or a
// character.
//
// What is said of a place is a field, and the fields are one table
// (placeselector.cpp): a field has its key, its kind (a text, a number, a
// flag, or a time, which is answered and never asked), what it is of (a
// stash tab, a character, both), and how it is read from a place. From that
// table are printed a place's row of an answer (PlaceRow), what the argument
// `places` asks (SelectPlaces), and the argument as the list of the tools, a
// refusal and `help` say it (PlacesArgument). So a key of a place's row is a
// key of `places`, and a field added is one row of the table: it is then
// answered, listed and, unless it is a time, selectable, in every tool that
// takes places.
//
// The argument is one JSON object. Each key asks something of what a place's
// row says under that key; the keys narrow each other, and an object without
// keys, like no argument at all, means every place:
//
//   {"type": ["QuadStash", "MapStash"], "index": {"max": 9}, "checked": true}
//
// A key is asked by its kind, in the shapes the filters of a search have: a
// text by one text or a list of alternatives, each exact; a number by
// {"min": 1, "max": 9}, with either or both; a flag by true or false. A
// field that says nothing of a place is not in its row, and the place then
// answers to nothing asked of that field: a character has no `type`.
//
// A place's id is the game's own, of a stash tab as of a character
// (ItemLocation::id). It means one place where a name can mean several.
//
// A folder holds tabs and is never a place: nothing is done to a folder, and
// its id is never written or refreshed (folder-tree D10). A tab says the
// folder it is in under `folder`, by the folder's name, and that is the one
// way a folder's tabs are meant: a tab answers to nothing else of its folder.

// What a place answers to under `name`, and is named by: a tab's name or a
// character's.
QString PlaceName(const ItemLocation &place);

// What the session knows of a place and the place does not hold: what the
// fields are read from besides the place. Whoever asks gives all of it. What
// costs something to know, such as the items counted or the store read, is
// the giver's to work out once, and only when it is asked.
struct PlaceFacts
{
    // The places known. A tab's folder is looked up among them.
    const LocationInventory &inventory;
    // Whether a refresh of the checked tabs fetches the place
    // (BuyoutManager::GetRefreshChecked).
    std::function<bool(const ItemLocation &)> checked;
    // Whether the place is always refreshed, whatever its checkbox says
    // (BuyoutManager::GetRefreshLocked).
    std::function<bool(const ItemLocation &)> locked;
    // How many items are held of the place.
    std::function<int(const ItemLocation &)> items;
    // When the place's items were fetched: the oldest of the times at which
    // the replies they came from were fetched, the place's own included,
    // since the items of a map or unique tab come from its children's
    // replies. Not valid where one of those replies has no time: a place
    // whose items were never fetched, or were fetched nobody knows when.
    std::function<QDateTime(const ItemLocation &)> fetched;
};

// The argument as a tool lists it: its name, `places`, its JSON Schema with
// the keys by their kind and the rule in a few sentences, and for `help`
// every field: what it says of a place, and how it is asked.
const ControlArgument &PlacesArgument();

// A place as a row of an answer: what each field says of it, under the
// field's key. A field that says nothing of the place is left out.
QJsonObject PlaceRow(const ItemLocation &place, const PlaceFacts &facts);

struct PlaceSelection
{
    // The places meant, in the selector's own order, which is the same at
    // every call, so that a tool's `limit` cuts the same rows: tabs by their
    // position in the stash, then characters by name, and of two at one
    // position or of one name the one of the lesser id first. It is not the
    // order of the window's tree, which groups a folder's tabs. Never a
    // folder.
    std::vector<ItemLocation> places;
    // The texts of the argument that no place has, by key:
    // {"name": ["Sale 9"]}. It is not an error, and a tool says it in its
    // answer. A text that a place has is not here, also where another key
    // leaves that place out.
    QJsonObject matched_nothing;
    // The argument gives no key, as {} does: every place is meant, and not
    // only those of the inventory. `refresh` then refreshes also a place
    // that is not known yet, which no key can select.
    bool every = false;
};

// The places of `facts.inventory` that `argument` means, which is a tool's
// argument `places`. Where the call does not give it (IsGiven), every place
// is meant (PlaceSelection::every), and a key of it that is not given says
// nothing; a tool that acts refuses a call that does not give it, before it
// asks here.
// An argument that cannot be read, for a key that is not known or a value
// of the wrong kind, selects nothing: the error is the sentence that says
// what is wrong and names the keys there are, with what each takes.
std::expected<PlaceSelection, QString> SelectPlaces(const QJsonValue &argument,
                                                    const PlaceFacts &facts);
