// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QString>

#include <expected>
#include <set>
#include <vector>

#include "filters/filterspec.h"
#include "filters/filterstate.h"

class ModNameList;
class Search;

// A search as the text it is stored as: its name, its view, the groups that
// are switched off, and what each filter that is not empty asks, by the
// filter's id (FilterSpec::id). What a filter asks is its state, written as
// the struct in filters/filterstate.h is, so renaming a member there changes
// the format (tst_searchjson holds the text). Nothing the search found is in
// it, nor how it is shown beyond the view.
QString writeSearch(const Search &search);

// Reads what writeSearch wrote into `search`, which is a new one. A filter
// that is not in the search's catalogue, or whose state is not of its kind, is
// left empty, and the log says so. Text that is no search, or one of a later
// format, is refused with the reason, and `search` is as it was.
std::expected<void, QString> readSearch(const QString &json, Search &search);

// What a search asks of an item: a state for each filter of the catalogue, in
// its order, and the groups that are switched off.
struct SearchFilters
{
    std::vector<FilterState> states;
    std::set<FilterGroup> groups_off;
};

// Reads what a caller asks, in the form a search is stored in: the object
// `filters` of what writeSearch writes, and beside it `off`, the groups that
// are switched off. Either may be left out.
//
//   {"filters": {"misc_filters.ilvl": {"min": 75}}, "off": ["weapon"]}
//
// A caller may name a filter by its key in place of its id (FilterSpec::key,
// #998), a word that is a key of an item's row where a row says what the
// filter asks: `item_level` for `misc_filters.ilvl`. One filter named twice,
// by its key and by its id, is refused. And it may write what the filter
// asks in the plainest form the filter's kind has: true or false for a flag,
// the choice for a list, the text for a text, where a state is stored as an
// object around it. A range and sockets have no plainer form. The modifiers
// have a short one: under the name of each modifier a range, or true for an
// item that has it, which is one group that asks all of them, the group the
// search form starts with. It is told from the stored state by its keys,
// which are names of modifiers where a state has `groups`; what else the
// stats can ask (another type of group, a weight, a row switched off) is
// written as it is stored.
//
//   {"filters": {"category": "Rings", "corrupted": true, "item_level": {"min": 75},
//                "mods": {"+#% total to Cold Resistance": {"min": 30}}}}
//
// A plain value is put as the state that is stored for it before anything
// is read, so there is one reading, and what is refused of a stored state
// is refused of a plain value.
//
// A filter is read by the code that reads a stored one. The two readings
// differ in what becomes of what is not understood: a store leaves it out and
// goes on, since a search another version stored is the user's all the same,
// and a caller is refused, since a search that asks less than was written
// finds items nobody asked for. So this refuses what readSearch leaves out,
// and what a stored search may hold and the search form marks or cannot
// show: a choice a list does not have, a modifier that `mod_names` does not
// hold, a row that names none, and a group that has no switch. The error is
// one sentence that says what is wrong and names what there is: the filters,
// what a filter of the kind takes, the list's choices, the nearest names
// (ModNameList::matches), with the filters by their keys and the filter that
// is refused by the name the caller gave it. A choice is read whatever its
// case, and is held as the search form holds it.
std::expected<SearchFilters, QString> readFilters(const QString &json,
                                                  const FilterCatalog &catalog,
                                                  const ModNameList &mod_names);

// What `search` asks, as readFilters reads it: the `filters` of what
// writeSearch writes, written by the same code, and `off` beside it, which is
// empty where no group is switched off. So what is written here can be given
// to readFilters, and then asks what `search` asks.
//
// One thing a stored search holds is not written: stats that name no
// modifier (ModRow::named, which is what the matching asks), which are a row
// the user added to the search form and has not filled, and a group without
// a row that is. They ask nothing, and readFilters refuses them, so that a
// caller who left out a row's `mod` is told.
//
// What a search asks and a caller may not is written as it is: text typed
// into the Type list that is none of its choices (#777), a modifier's name
// that `mod_names` no longer holds, a name of white space, which the search
// form stores none of. Leaving it out would write another search.
// readFilters refuses it in the sentence that names what there is.
QString writeFilters(const Search &search);

// What readFilters reads, said for a caller who has not seen a stored search:
// how `filters` and `off` are written, what a filter of each kind takes in
// words and what it asks, how the kind is stored where that is another form
// (said once, at the kind), and every filter of `catalog` by its group, with
// its key, its id, its kind and, for a list, its choices, for a range what
// an item without the number counts as (MinMaxPayload::absent). It is printed from
// the catalogue and from the states as they are stored, so a filter that is
// added is in it, and a member that is renamed is renamed in it. Lines of
// text, for a reader who reads all of it: it is no longer than it was before
// the keys (#998), and what is added to it takes the place of something.
QString describeFilters(const FilterCatalog &catalog);
