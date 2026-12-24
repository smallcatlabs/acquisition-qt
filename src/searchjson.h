// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QString>

#include <expected>

class Search;

// A search as the text it is stored as: its name, its view, the groups that
// are switched off, and what each filter that is not empty asks, by the
// filter's id (FilterSpec::id). What a filter asks is its state, written as
// the struct in filters/filterstate.h is, so renaming a member there changes
// the format (tst_searchjson holds the text). Nothing the search found is in
// it, nor how it is shown beyond the view.
QString WriteSearch(const Search &search);

// Reads what WriteSearch wrote into `search`, which is a new one. A filter
// that is not in the search's catalogue, or whose state is not of its kind, is
// left empty, and the log says so. Text that is no search, or one of a later
// format, is refused with the reason, and `search` is as it was.
std::expected<void, QString> ReadSearch(const QString &json, Search &search);
