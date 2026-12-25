// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QString>

#include "itemlegacy/itemlegacy.h"

// What the rules that look an item up by name share (#841).

// The name of the item as a unique, or nothing: the item is identified and
// in a unique's frame, a foil's included. A rare item can have the words of
// a unique's name, and an unidentified unique has no name.
QString UniqueNameOf(const LegacySubject &subject);

// " since 3.28.0", or nothing where no version is known.
QString SinceVersion(const QString &version);
