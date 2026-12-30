// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "control/placeselector.h"

#include <QJsonArray>
#include <QSet>
#include <QStringList>

#include <algorithm>
#include <array>
#include <optional>

#include "locationinventory.h"

namespace {

    // How a field is asked in the argument, and how a place answers. A time
    // is answered in a row and never asked. Nothing but the table below and
    // the three functions after it knows a kind.
    enum class Kind { Text, Number, Flag, Time };

    // What `help`, a refusal and the list of the tools say of a kind. The
    // keys are listed by kind, in this order.
    struct KindSaid
    {
        Kind kind;
        const char *word;
        // How a key of the kind is asked, in a few words.
        const char *takes;
        // The same in full, for `help`.
        const char *asked;
    };

    constexpr std::array kKinds{
        KindSaid{Kind::Text,
                 "text",
                 "one exact text, or a list of alternatives",
                 "A text is asked by one text or by a list of alternatives, each exact, capitals "
                 "included: {\"type\": \"QuadStash\"}, {\"type\": [\"QuadStash\", \"MapStash\"]}"},
        KindSaid{Kind::Number,
                 "number",
                 "{\"min\": 1, \"max\": 9}, with either or both",
                 "A number is asked by its bounds, {\"min\": 1, \"max\": 9} with either or both: "
                 "the places whose number is `min` or more and `max` or less"},
        KindSaid{Kind::Flag, "flag", "true or false", "A flag is asked by true or false"},
        KindSaid{Kind::Time,
                 "time",
                 "a time, answered only",
                 "A time is answered in a row, and no place is selected by one"},
    };

    // What a field is of: a row of a place it is not of has no such key.
    enum class Of { Both, Stash, Character };

    // What a field says of a place it says nothing of.
    QJsonValue Nothing()
    {
        return QJsonValue(QJsonValue::Undefined);
    }

    // The folder a tab is in; null where it is in none, or in one that
    // `inventory` does not know.
    const ItemLocation *Folder(const ItemLocation &place, const LocationInventory &inventory)
    {
        if (place.folder_id().isEmpty()) {
            return nullptr;
        }
        const auto &known = inventory.entries();
        const auto found = known.find({ItemLocationType::STASH, place.folder_id()});
        return ((found != known.end()) && found->second.IsFolder()) ? &found->second : nullptr;
    }

    // What the character list says of a character under one of its fields
    // (ItemLocation::CharacterListing): a text, a number or a flag, by the
    // field's own type. Nothing of a character the list's fields are not
    // known of.
    template<auto Field>
    QJsonValue Listed(const ItemLocation &place, const PlaceFacts &)
    {
        const auto &listing = place.listing();
        return listing ? QJsonValue((*listing).*Field) : Nothing();
    }

    // One thing said of a place. A new thing to say of a place, and to
    // select places by, is a row of kPlaceFields.
    struct PlaceField
    {
        const char *key;
        Kind kind;
        Of of;
        // What the field says of a place it is of: a text, a number or a
        // flag, by its kind, and a time as a text, or Nothing().
        QJsonValue (*read)(const ItemLocation &place, const PlaceFacts &facts);
        // What it says, for `help`.
        const char *says;
        // The values there are, where they are few and not to be guessed:
        // said after the key wherever the keys are listed.
        const char *values = nullptr;
    };

    // A key as it is listed, with its values where the table has them.
    QString KeyListed(const PlaceField &field)
    {
        return field.values ? QString("`%1` (%2)").arg(field.key, field.values)
                            : QString("`%1`").arg(field.key);
    }

    // The table of place fields, in the order `help` lists them.
    constexpr std::array kPlaceFields{
        PlaceField{"kind",
                   Kind::Text,
                   Of::Both,
                   [](const ItemLocation &place, const PlaceFacts &) -> QJsonValue {
                       return (place.type() == ItemLocationType::CHARACTER) ? QString("character")
                                                                            : QString("stash");
                   },
                   "which of the two the place is, a stash tab or a character, so {\"kind\": "
                   "\"stash\"} means every stash tab and no character",
                   "`stash` or `character`"},
        PlaceField{"id",
                   Kind::Text,
                   Of::Both,
                   [](const ItemLocation &place, const PlaceFacts &) -> QJsonValue {
                       return place.id();
                   },
                   "the place's id as the game gives it, of a stash tab as of a character; an id "
                   "means one place, where a name can mean several"},
        PlaceField{"name",
                   Kind::Text,
                   Of::Both,
                   [](const ItemLocation &place, const PlaceFacts &) -> QJsonValue {
                       return PlaceName(place);
                   },
                   "the name of the stash tab or of the character; places that share a name are "
                   "all meant"},
        PlaceField{"type",
                   Kind::Text,
                   Of::Stash,
                   [](const ItemLocation &place, const PlaceFacts &) -> QJsonValue {
                       return place.tab_type();
                   },
                   "the type of the stash tab as the game names it: `PremiumStash`, `QuadStash`, "
                   "`MapStash` and so on"},
        PlaceField{"folder",
                   Kind::Text,
                   Of::Stash,
                   [](const ItemLocation &place, const PlaceFacts &facts) -> QJsonValue {
                       const ItemLocation *folder = Folder(place, facts.inventory);
                       return folder ? QJsonValue(PlaceName(*folder)) : Nothing();
                   },
                   "the name of the folder the tab is in, and nothing for a tab that is in none. "
                   "A folder is no place and has no row: its name under this key means the tabs "
                   "in it, and neither its name nor its id means anything under another"},
        PlaceField{"index",
                   Kind::Number,
                   Of::Stash,
                   [](const ItemLocation &place, const PlaceFacts &) -> QJsonValue {
                       return place.tab_index();
                   },
                   "the tab's position in the stash as the game counts it, from 0: the window "
                   "writes one more before the tab's name, `#16` for 15"},
        PlaceField{"colour",
                   Kind::Text,
                   Of::Stash,
                   [](const ItemLocation &place, const PlaceFacts &) -> QJsonValue {
                       const QString sent = place.colour_sent();
                       return sent.isEmpty() ? Nothing() : QJsonValue(sent);
                   },
                   "the tab's colour as the game sends it, hexadecimal digits (`7c5436`): six "
                   "of them, or for some old tabs two or four, which stand for the last digits "
                   "of six; nothing for a tab the game sends no colour of"},
        PlaceField{"public",
                   Kind::Flag,
                   Of::Stash,
                   [](const ItemLocation &place, const PlaceFacts &) -> QJsonValue {
                       return place.is_public();
                   },
                   "true for a tab the game's stash list says is public, false for the others"},
        PlaceField{"class",
                   Kind::Text,
                   Of::Character,
                   &Listed<&ItemLocation::CharacterListing::class_name>,
                   "the character's class as the game names it, verbatim: the ascendancy once "
                   "the character has one (`Necromancer`), and in Path of Exile 2 names such as "
                   "`Witch3`. This and the five keys after it are what the game's character "
                   "list says; a character that a version of Acquisition before 0.21 stored has "
                   "none of the six until the list is fetched again"},
        PlaceField{"level",
                   Kind::Number,
                   Of::Character,
                   &Listed<&ItemLocation::CharacterListing::level>,
                   "the character's level"},
        PlaceField{"current",
                   Kind::Flag,
                   Of::Character,
                   &Listed<&ItemLocation::CharacterListing::current>,
                   "true for a character the game's list marks as `current`, false for the "
                   "others"},
        PlaceField{"ruthless",
                   Kind::Flag,
                   Of::Character,
                   &Listed<&ItemLocation::CharacterListing::ruthless>,
                   "true for a character the list marks as `ruthless`, which only Path of Exile "
                   "1 does; false for the others"},
        PlaceField{"expired",
                   Kind::Flag,
                   Of::Character,
                   &Listed<&ItemLocation::CharacterListing::expired>,
                   "true for a character the list marks as `expired`, false for the others"},
        PlaceField{"deleted",
                   Kind::Flag,
                   Of::Character,
                   &Listed<&ItemLocation::CharacterListing::deleted>,
                   "true for a character the list marks as `deleted`, false for the others. "
                   "The game lists it, so it is a place like any other"},
        PlaceField{"checked",
                   Kind::Flag,
                   Of::Both,
                   [](const ItemLocation &place, const PlaceFacts &facts) -> QJsonValue {
                       return facts.checked(place);
                   },
                   "true for the places a refresh of the checked tabs fetches, whose refresh "
                   "checkbox is checked or which a price keeps refreshed; false for the others"},
        PlaceField{"locked",
                   Kind::Flag,
                   Of::Both,
                   [](const ItemLocation &place, const PlaceFacts &facts) -> QJsonValue {
                       return facts.locked(place);
                   },
                   "true for a place that is always refreshed, whatever its checkbox says, "
                   "because it or an item in it has a price"},
        PlaceField{"items",
                   Kind::Number,
                   Of::Both,
                   [](const ItemLocation &place, const PlaceFacts &facts) -> QJsonValue {
                       return facts.items(place);
                   },
                   "how many items of the place Acquisition holds"},
        PlaceField{"fetched",
                   Kind::Time,
                   Of::Both,
                   [](const ItemLocation &place, const PlaceFacts &facts) -> QJsonValue {
                       // ISO 8601 in UTC, to the second: `2026-12-30T10:11:12Z`.
                       const QDateTime at = facts.fetched(place);
                       return at.isValid() ? QJsonValue(at.toUTC().toString(Qt::ISODate))
                                           : Nothing();
                   },
                   "when the items of the place were fetched from the game, which is how old "
                   "its `items` are: a time in UTC, `2026-12-30T10:11:12Z`, which Acquisition "
                   "keeps over a restart; for a map or unique tab, whose items are fetched in "
                   "several replies, the oldest of them; nothing for a place whose items were "
                   "never fetched, or where one of those replies has no time"},
    };

    // What `field` says of `place`: nothing of a place it is not of.
    QJsonValue Said(const PlaceField &field, const ItemLocation &place, const PlaceFacts &facts)
    {
        const bool character = place.type() == ItemLocationType::CHARACTER;
        if ((field.of == Of::Stash && character) || (field.of == Of::Character && !character)) {
            return Nothing();
        }
        return field.read(place, facts);
    }

    // What a key of the argument asks, of which its kind reads one part.
    struct Asked
    {
        QStringList texts = {};
        std::optional<double> at_least = {};
        std::optional<double> at_most = {};
        bool flag = false;
    };

    // What the value of a key asks; where it is not of the key's kind, why.
    std::expected<Asked, QString> Ask(const PlaceField &field, const QJsonValue &value)
    {
        Asked asked;
        switch (field.kind) {
        case Kind::Text: {
            const auto refused = [&field] {
                return std::unexpected(
                    QString("`%1` is neither a text nor a list of texts").arg(field.key));
            };
            if (value.isString()) {
                asked.texts << value.toString();
                return asked;
            }
            if (!value.isArray()) {
                return refused();
            }
            for (const QJsonValue text : value.toArray()) {
                if (!text.isString()) {
                    return refused();
                }
                asked.texts << text.toString();
            }
            return asked;
        }
        case Kind::Number: {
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
                return std::unexpected(QString("`%1` is not a range of numbers").arg(field.key));
            }
            if (IsGiven(lower)) {
                asked.at_least = lower.toDouble();
            }
            if (IsGiven(upper)) {
                asked.at_most = upper.toDouble();
            }
            return asked;
        }
        case Kind::Flag:
            if (!value.isBool()) {
                return std::unexpected(QString("`%1` is neither true nor false").arg(field.key));
            }
            asked.flag = value.toBool();
            return asked;
        case Kind::Time:
            return std::unexpected(
                QString("`%1` is a time, which a row says and no key asks").arg(field.key));
        }
        return std::unexpected(QString("`%1` cannot be asked").arg(field.key));
    }

    // Whether what a field says of a place is what its key asks. A field
    // that says nothing of the place is nothing that can be asked.
    bool Answers(Kind kind, const Asked &asked, const QJsonValue &said)
    {
        switch (kind) {
        case Kind::Text:
            return said.isString() && asked.texts.contains(said.toString());
        case Kind::Number:
            return said.isDouble() && (!asked.at_least || (said.toDouble() >= *asked.at_least))
                   && (!asked.at_most || (said.toDouble() <= *asked.at_most));
        case Kind::Flag:
            return said.isBool() && (said.toBool() == asked.flag);
        case Kind::Time:
            break;
        }
        return false;
    }

    // The keys by their kind, each kind with what it takes: what a refusal
    // and the list of the tools say of the argument.
    QString KeysByKind()
    {
        QStringList kinds;
        for (const KindSaid &kind : kKinds) {
            QStringList keys;
            for (const PlaceField &field : kPlaceFields) {
                if (field.kind == kind.kind) {
                    keys << KeyListed(field);
                }
            }
            if (!keys.isEmpty()) {
                kinds << QString("%1 (%2)").arg(keys.join(", "), kind.takes);
            }
        }
        return kinds.join("; ");
    }

    // Why the argument is refused, and the keys there are.
    QString Refused(const QString &why)
    {
        return QString("%1: places takes %2").arg(why, KeysByKind());
    }

} // namespace

QString PlaceName(const ItemLocation &place)
{
    return (place.type() == ItemLocationType::CHARACTER) ? place.character() : place.tab_label();
}

const ControlArgument &PlacesArgument()
{
    static const ControlArgument argument = [] {
        // In full, for `help`; the list of the tools has the keys by their
        // kind and the rule, and four tools take the argument.
        QString detail
            = "Which stash tabs and characters are meant, as one JSON object with any of the "
              "keys below. A key is what the tool `places` says of a place in its row, under the "
              "same key, and a place is meant when its row has what the key asks.";
        for (const KindSaid &kind : kKinds) {
            detail += QString(" %1.").arg(kind.asked);
        }
        detail += " Where a row has no such key, as a character's has no `type`, the place is "
                  "not meant, whatever is asked of the key. The keys:";
        for (const PlaceField &field : kPlaceFields) {
            const auto kind = std::ranges::find(kKinds, field.kind, &KindSaid::kind);
            detail += QString(" `%1` (%2%3%4): %5.")
                          .arg(field.key,
                               kind->word,
                               (field.of == Of::Stash)
                                   ? ", of a stash tab"
                                   : ((field.of == Of::Character) ? ", of a character" : ""),
                               field.values ? QString(", %1").arg(field.values) : QString(),
                               field.says);
        }
        detail += " The values of one key are alternatives and the keys narrow each other: "
                  "{\"type\": [\"QuadStash\", \"MapStash\"], \"checked\": true} means the quad "
                  "and map tabs that are checked. {} means every stash tab and character, and so "
                  "does a call without the argument, except to a tool that requires it. A list "
                  "that is empty means none. A text asked that no place has is no error: the "
                  "answer lists it under `matched_nothing`.";
        return ControlArgument{
            "places",
            {{"type", "object"},
             {"description",
              QString("Which stash tabs and characters are meant, by what their rows of the "
                      "tool `places` say: one JSON object with any of the keys %1. The keys narrow "
                      "each other, and {} "
                      "means every place. `help` with the topic `places` says more.")
                  .arg(KeysByKind())}},
            false,
            detail};
    }();
    return argument;
}

QJsonObject PlaceRow(const ItemLocation &place, const PlaceFacts &facts)
{
    QJsonObject row;
    for (const PlaceField &field : kPlaceFields) {
        if (const QJsonValue said = Said(field, place, facts); !said.isUndefined()) {
            row.insert(field.key, said);
        }
    }
    return row;
}

std::expected<PlaceSelection, QString> SelectPlaces(const QJsonValue &argument,
                                                    const PlaceFacts &facts)
{
    if (IsGiven(argument) && !argument.isObject()) {
        return std::unexpected(Refused("places is not a JSON object"));
    }
    const QJsonObject keys = argument.toObject();

    for (const QString &given : keys.keys()) {
        if (std::ranges::none_of(kPlaceFields, [&given](const PlaceField &field) {
                return given == field.key;
            })) {
            return std::unexpected(Refused(QString("places has no key `%1`").arg(given)));
        }
    }

    // What the argument asks, field by field; nothing for a key it does not
    // give.
    std::array<std::optional<Asked>, kPlaceFields.size()> asked;
    for (size_t f = 0; f < kPlaceFields.size(); ++f) {
        if (const QJsonValue value = keys.value(kPlaceFields[f].key); IsGiven(value)) {
            const auto read = Ask(kPlaceFields[f], value);
            if (!read) {
                return std::unexpected(Refused(read.error()));
            }
            asked[f] = *read;
        }
    }

    // A place is meant when it answers to every key given, and no folder is
    // a place. A text some place has has matched, whatever the other keys
    // say of that place.
    PlaceSelection selection;
    selection.every = std::ranges::none_of(asked, [](const auto &key) { return key.has_value(); });
    std::array<QSet<QString>, kPlaceFields.size()> matched;
    for (const auto &[_, place] : facts.inventory.entries()) {
        if (!place.IsValid() || place.IsFolder()) {
            continue;
        }
        bool meant = true;
        for (size_t f = 0; f < kPlaceFields.size(); ++f) {
            if (!asked[f]) {
                continue;
            }
            const PlaceField &field = kPlaceFields[f];
            const QJsonValue said = Said(field, place, facts);
            const bool answers = Answers(field.kind, *asked[f], said);
            if (answers && (field.kind == Kind::Text)) {
                matched[f].insert(said.toString());
            }
            meant = meant && answers;
        }
        if (meant) {
            selection.places.push_back(place);
        }
    }
    // The selector's own order, the same at every call: ItemLocation's, and
    // of two places it does not tell apart, the one of the lesser id first.
    std::ranges::sort(selection.places, [](const ItemLocation &a, const ItemLocation &b) {
        return (a < b) || (!(b < a) && (a.id() < b.id()));
    });

    for (size_t f = 0; f < kPlaceFields.size(); ++f) {
        // The texts asked that no place has, in the order asked, each once.
        QJsonArray nothing;
        QSet<QString> seen = matched[f];
        for (const QString &text : asked[f].value_or(Asked()).texts) {
            if (!seen.contains(text)) {
                seen.insert(text);
                nothing.append(text);
            }
        }
        if (!nothing.isEmpty()) {
            selection.matched_nothing.insert(kPlaceFields[f].key, nothing);
        }
    }
    return selection;
}
