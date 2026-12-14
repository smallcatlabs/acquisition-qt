// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

// The audit (#560): the application's own reading run over every reply of a
// directory, and what it found, as a report. corpus_audit prints it for a
// directory that tests/export_replies.py wrote; BUILD.md, "Real replies",
// says how to run it and how to read it.
//
// The report has three parts:
//
//   1. Strict read. The replies the application's reader refuses, and every
//      key the wire types do not name, with its path and the number of
//      replies that carry it.
//   2. Census. The counts of corpus::Census (corpusdump.h), as census.txt
//      has them for the sample, and under each count that lists something
//      what causes it: an item without a category by its frame type and its
//      base type, a mod line by its text, a property by its name.
//   3. What the application logged at warning or above while the items were
//      built and written out (corpusdump.h), by message.
//
// A line under a count begins with how many there are and ends with one
// example in square brackets: the reply's file and the id of an item that
// shows it, which is what tests/cut_replies.py takes.
//
// What the report may hold, so that it can be pasted into an issue: the
// names of the reply files, item ids, JSON keys, and the game's own text
// (base types, mod lines, property names), each with its numbers written
// "#". What it may not hold: an item's own name, a note, the name of a tab or
// of a character, a property's value. A logged message can quote any of the
// first four, so part 3 prints it with them taken out (corpus::without).
// The names of the files are the export's, which carry no name but the
// league's.

#include <QByteArray>
#include <QString>
#include <QStringList>

#include <memory>

class GameData;
class QDir;

namespace corpus {

    class Audit
    {
    public:
        Audit();
        ~Audit();
        Audit(const Audit &) = delete;
        Audit &operator=(const Audit &) = delete;

        // Reads one reply: `json` is a stash's object, or a character's when
        // `file` begins "character-", as corpus::readReply tells them apart.
        // `file` is the name the report gives the reply. A reply the
        // application's reader refuses is counted and named in part 1, and
        // nothing else is read of it.
        void read(const GameData &game_data, const QString &file, const QByteArray &json);

        // The parts of the report, each without its heading.
        QStringList strictRead() const;
        QStringList census() const;
        QStringList logged() const;

        // The report: the three parts, each under its heading, an empty line
        // between two.
        QStringList report() const;

    private:
        struct State;
        const std::unique_ptr<State> m_state;
    };

    // The audit of every reply file of `dir` (corpus::payloadFiles), read in
    // the order of their names.
    std::unique_ptr<Audit> auditOf(const GameData &game_data, const QDir &dir);

    // `text` with `secret` taken out of it. `mark` stands in the place of
    // every four or more characters in a row that also stand, in the same
    // order, somewhere in `secret`: so a part of the secret that a message
    // quotes goes as the whole does. A secret of fewer than four characters
    // goes only where the whole of it stands alone, with no letter or digit
    // beside it. This takes out more than the secret: a word the text and the
    // secret happen to share goes too.
    QString without(const QString &text, const QString &secret, const QString &mark);

    // The same of a text that is only ever quoted whole, an item's own name:
    // `mark` stands where the whole of `whole` stands alone.
    QString withoutWhole(const QString &text, const QString &whole, const QString &mark);

} // namespace corpus
