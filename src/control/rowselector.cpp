// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "control/rowselector.h"

#include <QJsonArray>

#include <algorithm>
#include <array>

#include "control/controltools.h"

namespace {

    // What a refusal and `help` say of a kind. The keys are listed by kind,
    // in this order.
    struct KindSaid
    {
        RowKeyKind kind;
        const char *word;
        // How a key of the kind is asked, in a few words.
        const char *takes;
    };

    constexpr std::array kKinds{
        KindSaid{RowKeyKind::Text, "text", "one exact text, or a list of alternatives"},
        KindSaid{RowKeyKind::Number, "number", "{\"min\": 1, \"max\": 9}, with either or both"},
        KindSaid{RowKeyKind::Flag, "flag", "true or false"},
        KindSaid{RowKeyKind::Time, "time", "a time: true or false"},
    };

    // A key as it is listed, with its values where it names them.
    QString KeyListed(const RowKey &key)
    {
        return key.values.isEmpty() ? QString("`%1`").arg(key.key)
                                    : QString("`%1` (%2)").arg(key.key, key.values);
    }

    // Why an argument is refused, the keys there are, and what any of them
    // takes besides what its kind does.
    QString Refused(const QString &why, const QString &name, const std::vector<RowKey> &keys)
    {
        return QString("%1: %2 takes %3. Any key also takes true or false: whether a row says it")
            .arg(why, name, RowKeysListed(keys));
    }

    // Whether a row says a key: it has it, with a value other than false.
    bool Says(const QJsonValue &said)
    {
        return !said.isUndefined() && !said.isNull() && (said != QJsonValue(false));
    }

    // The texts a row says under a key: the one it has there, or each of a
    // list it has there. None where it says anything else, or nothing.
    QStringList Texts(const QJsonValue &said)
    {
        if (said.isString()) {
            return {said.toString()};
        }
        QStringList texts;
        for (const QJsonValue one : said.toArray()) {
            if (one.isString()) {
                texts << one.toString();
            }
        }
        return texts;
    }

} // namespace

QString RowKindWord(RowKeyKind kind)
{
    return std::ranges::find(kKinds, kind, &KindSaid::kind)->word;
}

QString RowKeysListed(const std::vector<RowKey> &keys)
{
    QStringList kinds;
    for (const KindSaid &kind : kKinds) {
        QStringList of_kind;
        for (const RowKey &key : keys) {
            if (key.kind == kind.kind) {
                of_kind << KeyListed(key);
            }
        }
        if (!of_kind.isEmpty()) {
            kinds << QString("%1 (%2)").arg(of_kind.join(", "), kind.takes);
        }
    }
    return kinds.join("; ");
}

std::expected<RowSelector::Asked, QString> RowSelector::Ask(const RowKey &key,
                                                            const QJsonValue &value)
{
    Asked asked{.key = key.key, .kind = key.kind};
    // Whether the row says the key, which any key can be asked, and a flag
    // and a time nothing else.
    if (value.isBool()) {
        asked.said = value.toBool();
        return asked;
    }
    switch (key.kind) {
    case RowKeyKind::Text: {
        const auto refused = [&key] {
            return std::unexpected(
                QString("`%1` is neither a text nor a list of texts").arg(key.key));
        };
        if (value.isString()) {
            asked.texts << value.toString();
        } else if (!value.isArray()) {
            return refused();
        }
        for (const QJsonValue text : value.toArray()) {
            if (!text.isString()) {
                return refused();
            }
            asked.texts << text.toString();
        }
        asked.among = QSet<QString>(asked.texts.cbegin(), asked.texts.cend());
        return asked;
    }
    case RowKeyKind::Number: {
        // A bound is a number, and a range has at least one: a range
        // without one would ask nothing and still count as a key given.
        const QJsonObject bounds = value.toObject();
        const QJsonValue lower = bounds.value("min");
        const QJsonValue upper = bounds.value("max");
        const bool read = value.isObject() && (IsGiven(lower) || IsGiven(upper))
                          && (!IsGiven(lower) || lower.isDouble())
                          && (!IsGiven(upper) || upper.isDouble())
                          && std::ranges::all_of(bounds.keys(), [](const QString &bound) {
                                 return (bound == "min") || (bound == "max");
                             });
        if (!read) {
            return std::unexpected(QString("`%1` is not a range of numbers").arg(key.key));
        }
        if (IsGiven(lower)) {
            asked.at_least = lower.toDouble();
        }
        if (IsGiven(upper)) {
            asked.at_most = upper.toDouble();
        }
        return asked;
    }
    case RowKeyKind::Flag:
    case RowKeyKind::Time:
        break;
    }
    return std::unexpected(QString("`%1` is neither true nor false").arg(key.key));
}

// Whether what a row says under a key is what the key asks. A row that says
// nothing under it answers to no text and no bounds.
bool RowSelector::Answers(const Asked &asked, const QJsonValue &said)
{
    if (asked.said) {
        return Says(said) == *asked.said;
    }
    switch (asked.kind) {
    case RowKeyKind::Text:
        return std::ranges::any_of(Texts(said), [&asked](const QString &text) {
            return asked.among.contains(text);
        });
    case RowKeyKind::Number:
        return said.isDouble() && (!asked.at_least || (said.toDouble() >= *asked.at_least))
               && (!asked.at_most || (said.toDouble() <= *asked.at_most));
    case RowKeyKind::Flag:
    case RowKeyKind::Time:
        break;
    }
    return false;
}

std::expected<RowSelector, QString> RowSelector::Read(const QString &name,
                                                      const std::vector<RowKey> &keys,
                                                      const QJsonValue &argument)
{
    if (IsGiven(argument) && !argument.isObject()) {
        return std::unexpected(Refused(QString("%1 is not a JSON object").arg(name), name, keys));
    }
    const QJsonObject given = argument.toObject();
    for (auto key = given.begin(); key != given.end(); ++key) {
        if (std::ranges::find(keys, key.key(), &RowKey::key) == keys.end()) {
            return std::unexpected(
                Refused(QString("%1 has no key `%2`").arg(name, key.key()), name, keys));
        }
    }
    // What the argument asks, key by key in the order of `keys`; nothing for
    // a key it does not give.
    RowSelector selector;
    for (const RowKey &key : keys) {
        if (const QJsonValue value = given.value(key.key); IsGiven(value)) {
            auto asked = Ask(key, value);
            if (!asked) {
                return std::unexpected(Refused(asked.error(), name, keys));
            }
            selector.m_asked.push_back(std::move(*asked));
        }
    }
    return selector;
}

bool RowSelector::asks(const QString &key) const
{
    return std::ranges::find(m_asked, key, &Asked::key) != m_asked.end();
}

bool RowSelector::asksTextOf(const QString &key) const
{
    const auto asked = std::ranges::find(m_asked, key, &Asked::key);
    return (asked != m_asked.end()) && !asked->texts.isEmpty();
}

bool RowSelector::selects(const QJsonObject &row) const
{
    return std::ranges::all_of(m_asked, [&row](const Asked &asked) {
        return Answers(asked, row.value(asked.key));
    });
}

void RowSelector::sees(const QJsonObject &row)
{
    for (Asked &asked : m_asked) {
        if (asked.texts.isEmpty()) {
            continue;
        }
        for (const QString &text : Texts(row.value(asked.key))) {
            if (asked.among.contains(text)) {
                asked.matched.insert(text);
            }
        }
    }
}

QJsonObject RowSelector::matchedNothing() const
{
    QJsonObject by_key;
    for (const Asked &asked : m_asked) {
        QJsonArray nothing;
        QSet<QString> seen = asked.matched;
        for (const QString &text : asked.texts) {
            if (!seen.contains(text)) {
                seen.insert(text);
                nothing.append(text);
            }
        }
        if (!nothing.isEmpty()) {
            by_key.insert(asked.key, nothing);
        }
    }
    return by_key;
}
