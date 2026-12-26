// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QDateTime>
#include <QString>
#include <QStringList>

#include "sessionidentity.h"

class CharacterRepo;
class StashRepo;

// Reads the stash tabs and characters of one account, realm and league out
// of a "facts file": the per-account store of the Rust implementation
// (smallcatlabs/acquisition, crate acquisition-store), and writes them into
// the user store as a refresh would have.
//
// The facts file keeps each reply split: the stash or character object
// without its item lists in one row, and one row per item, socketed items
// included. The import joins them again. What comes back is the reply's
// content, not its bytes (the facts file never kept those), with four known
// differences, each pinned by tst_factsimport against the payload fixtures:
//
//   - the items of a list are in id order (the facts file keeps no order);
//   - an empty `socketedItems` is absent (the facts file cannot tell them
//     apart);
//   - a stash without `items` has an empty `items`;
//   - a float can differ in its last digit (the facts file's writer parsed
//     and rewrote it).
//
// The file is opened read-only and read in one transaction. It is refused
// whole when its schema version is not the one this code was written
// against (FACT_SCHEMA_VERSION) or when it belongs to another account. A
// tab or character is refused, and left for a refresh, when the facts file
// does not hold exactly what its last reply carried:
//
//   - the count of items the reply's row records is not the count of item
//     rows (an item has since been seen somewhere else, so the tab is known
//     to be stale);
//   - its item rows were not all seen by the same reply;
//   - a socketed item's host is not among them;
//   - the joined object does not parse with the reader the cache uses.
//
// Not detected: a socketed item that has since been seen in another tab
// leaves its old host without it and that host's tab is still imported.
//
// A tab or character this store fetched later than the facts file did is
// kept. Nothing is deleted; the next refresh's lists reconcile (F53).
class FactsImporter
{
public:
    // The facts schema this code reads; the file's `PRAGMA user_version`.
    static constexpr int FACT_SCHEMA_VERSION = 9;

    // What the file holds for the session, before anything is written.
    struct Survey
    {
        bool readable{false};
        QString error; // why not, in words
        int stashes{0};
        int characters{0};
        int items{0}; // socketed items included
        QDateTime oldest_fetch;
        QDateTime newest_fetch;

        QString summary() const;
    };

    struct Report
    {
        bool success{false};
        QString error;
        int stashes{0};
        int characters{0};
        int items{0};        // socketed items included
        int listed{0};       // tabs and characters this store did not list before
        int kept{0};         // fetched later here than in the facts file
        QStringList refused; // one line each: name, id and the reason

        QString summary() const;
    };

    FactsImporter(StashRepo &stashes, CharacterRepo &characters, const SessionIdentity &identity);

    Survey survey(const QString &facts_file);
    Report apply(const QString &facts_file);

private:
    StashRepo &m_stashes;
    CharacterRepo &m_characters;
    const SessionIdentity m_identity;
};
