// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QJsonObject>
#include <QJsonValue>
#include <QSet>
#include <QString>
#include <QStringList>

#include <expected>
#include <optional>
#include <vector>

// The one rule by which the control's tools select rows (#995): a row of an
// answer is selected by what it says. This file is the rule and knows
// nothing of what a row is of: whoever answers rows says which keys a row
// can have, each with its kind, and asks here of each row whether an
// argument selects it. The places are selected so (placeselector.h).
//
// The argument is one JSON object. Each of its keys asks something of what a
// row says under that key; the keys narrow each other, and an object without
// keys, like no argument at all, selects every row:
//
//   {"type": ["QuadStash", "MapStash"], "index": {"max": 9}, "checked": true}
//
// A key is asked by its kind: a text by one text or a list of alternatives,
// each exact; a number by {"min": 1, "max": 9}, with either or both. A row
// that has no such key answers to neither. Where a row says a list of texts
// under a key, as an item says its influences, one of them equal is enough.
//
// And any key is asked by true or false: whether the row says it. A row says
// a key that it has with a value other than false. So a flag and a time,
// which are asked in no other way, need no rule of their own: {"checked":
// false} means the rows that do not say `checked`, as {"price": false} means
// those without a price and {"fetched": false} those never fetched.

// How a key of a row is asked, which is how a row says it.
enum class RowKeyKind { Text, Number, Flag, Time };

// A key a row can have.
struct RowKey
{
    QString key;
    RowKeyKind kind;
    // The values there are, where they are few and not to be guessed: said
    // after the key wherever the keys are listed.
    QString values = {};
};

// The word for a kind, as `help` says it of a key: `text`, `number`.
QString rowKindWord(RowKeyKind kind);

// The keys by their kind, each kind with what it takes: what a refusal says
// of an argument, and what the list of the tools can.
QString rowKeysListed(const std::vector<RowKey> &keys);

// What one argument asks of rows.
class RowSelector
{
public:
    // Reads `argument`, which a tool takes under `name`, as one that asks of
    // rows with `keys`. Where the call does not give it (isGiven), nothing is
    // asked, and a key of it that is not given says nothing. An argument
    // that cannot be read, for a key that is not among `keys` or a value
    // that is not of the key's kind, is refused: the error is the sentence
    // that says what is wrong and names the keys there are, with what each
    // takes.
    static std::expected<RowSelector, QString> read(const QString &name,
                                                    const std::vector<RowKey> &keys,
                                                    const QJsonValue &argument);

    // The argument gives no key, as {} does: every row is selected.
    bool asksNothing() const { return m_asked.empty(); }

    // Whether the argument gives `key`. A row is selected by the keys asked
    // and no other, so whoever makes a row at a cost makes it of these.
    bool asks(const QString &key) const;

    // Whether the argument asks a text of `key`: what sees() takes note of.
    // Where it asks none of any key, nothing can have matched nothing, and
    // no row need be seen.
    bool asksTextOf(const QString &key) const;

    // Whether `row` has what every key asks.
    bool selects(const QJsonObject &row) const;

    // Takes note of the texts asked that `row` has. A text that a row has
    // has matched, also where another key leaves that row out, so this is
    // asked of every row there is, selected or not. Of the row, the keys
    // that a text is asked of are read (asksTextOf).
    void sees(const QJsonObject &row);

    // The texts asked that no row seen has, by key, in the order asked and
    // each once: {"name": ["Sale 9"]}. It is not an error, and a tool says
    // it in its answer.
    QJsonObject matchedNothing() const;

private:
    // What a key of the argument asks, of which its kind reads one part.
    struct Asked
    {
        QString key;
        RowKeyKind kind;
        // The texts asked, in the order asked, which is the order they are
        // answered in where nothing has them; and the same texts to look one
        // up in, since a list of thousands of ids is asked of every row.
        QStringList texts = {};
        QSet<QString> among = {};
        std::optional<double> at_least = {};
        std::optional<double> at_most = {};
        // Whether the row is to say the key, where true or false asks that:
        // nothing else is then asked of it.
        std::optional<bool> said = {};
        // The texts asked that a row seen has.
        QSet<QString> matched = {};
    };

    static std::expected<Asked, QString> ask(const RowKey &key, const QJsonValue &value);
    static bool answers(const Asked &asked, const QJsonValue &said);

    std::vector<Asked> m_asked;
};
