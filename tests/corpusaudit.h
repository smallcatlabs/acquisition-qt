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
#include <vector>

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

    // A text a logged line may not hold, and what the report writes in its
    // place.
    struct Unsaid
    {
        QString text;
        QString mark;
        // Taken out only where the whole of it stands alone, with no letter
        // or digit beside it: an item's own name, which is only ever quoted
        // whole. A text of fewer than four characters is taken out so too.
        bool whole{false};
    };

    // `text` with every one of `unsaid` taken out of it. The mark of one
    // that is not `whole` stands in the place of every four or more
    // characters in a row that also stand, in the same order, somewhere in
    // it: so a part of a note that a message quotes goes as the whole does.
    // This takes out more than was to go: a word the text happens to share
    // with a note goes too.
    //
    // Each is looked for in `text` as it came, not in what another left of
    // it, and what they find is taken out together: a run that begins
    // inside another and ends after it goes, and so does the rest of a
    // tab's name whose beginning a note took. A place that two of them find
    // has the mark of the first, and marks that are the same and meet are
    // written once.
    QString without(const QString &text, const std::vector<Unsaid> &unsaid);

    // The same with one text: a note, or the name of a tab or a character.
    QString without(const QString &text, const QString &secret, const QString &mark);

    // And with one that is only ever quoted whole, an item's own name.
    QString withoutWhole(const QString &text, const QString &whole, const QString &mark);

} // namespace corpus
