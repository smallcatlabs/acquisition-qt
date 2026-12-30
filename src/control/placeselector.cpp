// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "control/placeselector.h"

#include <algorithm>
#include <array>

#include "control/rowselector.h"
#include "locationinventory.h"

namespace {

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
        RowKeyKind kind;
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

    // The table of place fields, in the order `help` lists them.
    constexpr std::array kPlaceFields{
        PlaceField{"kind",
                   RowKeyKind::Text,
                   Of::Both,
                   [](const ItemLocation &place, const PlaceFacts &) -> QJsonValue {
                       return (place.type() == ItemLocationType::CHARACTER) ? QString("character")
                                                                            : QString("stash");
                   },
                   "which of the two the place is, a stash tab or a character, so {\"kind\": "
                   "\"stash\"} means every stash tab and no character",
                   "`stash` or `character`"},
        PlaceField{"id",
                   RowKeyKind::Text,
                   Of::Both,
                   [](const ItemLocation &place, const PlaceFacts &) -> QJsonValue {
                       return place.id();
                   },
                   "the place's id as the game gives it, of a stash tab as of a character; an id "
                   "means one place, where a name can mean several"},
        PlaceField{"name",
                   RowKeyKind::Text,
                   Of::Both,
                   [](const ItemLocation &place, const PlaceFacts &) -> QJsonValue {
                       return PlaceName(place);
                   },
                   "the name of the stash tab or of the character; places that share a name are "
                   "all meant"},
        PlaceField{"type",
                   RowKeyKind::Text,
                   Of::Stash,
                   [](const ItemLocation &place, const PlaceFacts &) -> QJsonValue {
                       return place.tab_type();
                   },
                   "the type of the stash tab as the game names it: `PremiumStash`, `QuadStash`, "
                   "`MapStash` and so on"},
        PlaceField{"folder",
                   RowKeyKind::Text,
                   Of::Stash,
                   [](const ItemLocation &place, const PlaceFacts &facts) -> QJsonValue {
                       const ItemLocation *folder = Folder(place, facts.inventory);
                       return folder ? QJsonValue(PlaceName(*folder)) : Nothing();
                   },
                   "the name of the folder the tab is in, and nothing for a tab that is in none. "
                   "A folder is no place and has no row: its name under this key means the tabs "
                   "in it, and neither its name nor its id means anything under another"},
        PlaceField{"index",
                   RowKeyKind::Number,
                   Of::Stash,
                   [](const ItemLocation &place, const PlaceFacts &) -> QJsonValue {
                       return place.tab_index();
                   },
                   "the tab's position in the stash as the game counts it, from 0: the window "
                   "writes one more before the tab's name, `#16` for 15"},
        PlaceField{"colour",
                   RowKeyKind::Text,
                   Of::Stash,
                   [](const ItemLocation &place, const PlaceFacts &) -> QJsonValue {
                       const QString sent = place.colour_sent();
                       return sent.isEmpty() ? Nothing() : QJsonValue(sent);
                   },
                   "the tab's colour as the game sends it, hexadecimal digits (`7c5436`): six "
                   "of them, or for some old tabs two or four, which stand for the last digits "
                   "of six; nothing for a tab the game sends no colour of"},
        PlaceField{"public",
                   RowKeyKind::Flag,
                   Of::Stash,
                   [](const ItemLocation &place, const PlaceFacts &) -> QJsonValue {
                       return place.is_public();
                   },
                   "true for a tab the game's stash list says is public, false for the others"},
        PlaceField{"class",
                   RowKeyKind::Text,
                   Of::Character,
                   &Listed<&ItemLocation::CharacterListing::class_name>,
                   "the character's class as the game names it, verbatim: the ascendancy once "
                   "the character has one (`Necromancer`), and in Path of Exile 2 names such as "
                   "`Witch3`. This and the five keys after it are what the game's character "
                   "list says; a character that a version of Acquisition before 0.21 stored has "
                   "none of the six until the list is fetched again"},
        PlaceField{"level",
                   RowKeyKind::Number,
                   Of::Character,
                   &Listed<&ItemLocation::CharacterListing::level>,
                   "the character's level"},
        PlaceField{"current",
                   RowKeyKind::Flag,
                   Of::Character,
                   &Listed<&ItemLocation::CharacterListing::current>,
                   "true for a character the game's list marks as `current`, false for the "
                   "others"},
        PlaceField{"ruthless",
                   RowKeyKind::Flag,
                   Of::Character,
                   &Listed<&ItemLocation::CharacterListing::ruthless>,
                   "true for a character the list marks as `ruthless`, which only Path of Exile "
                   "1 does; false for the others"},
        PlaceField{"expired",
                   RowKeyKind::Flag,
                   Of::Character,
                   &Listed<&ItemLocation::CharacterListing::expired>,
                   "true for a character the list marks as `expired`, false for the others"},
        PlaceField{"deleted",
                   RowKeyKind::Flag,
                   Of::Character,
                   &Listed<&ItemLocation::CharacterListing::deleted>,
                   "true for a character the list marks as `deleted`, false for the others. "
                   "The game lists it, so it is a place like any other"},
        PlaceField{"checked",
                   RowKeyKind::Flag,
                   Of::Both,
                   [](const ItemLocation &place, const PlaceFacts &facts) -> QJsonValue {
                       return facts.checked(place);
                   },
                   "true for the places a refresh of the checked tabs fetches, whose refresh "
                   "checkbox is checked or which a price keeps refreshed; false for the others"},
        PlaceField{"locked",
                   RowKeyKind::Flag,
                   Of::Both,
                   [](const ItemLocation &place, const PlaceFacts &facts) -> QJsonValue {
                       return facts.locked(place);
                   },
                   "true for a place that is always refreshed, whatever its checkbox says, "
                   "because it or an item in it has a price"},
        PlaceField{"items",
                   RowKeyKind::Number,
                   Of::Both,
                   [](const ItemLocation &place, const PlaceFacts &facts) -> QJsonValue {
                       return facts.items(place);
                   },
                   "how many items of the place Acquisition holds"},
        PlaceField{"fetched",
                   RowKeyKind::Time,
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

    // The keys of a place's row, which are those of the argument: the table,
    // as the rule that selects rows takes it (rowselector.h).
    const std::vector<RowKey> &PlaceKeys()
    {
        static const std::vector<RowKey> keys = [] {
            std::vector<RowKey> listed;
            for (const PlaceField &field : kPlaceFields) {
                listed.push_back({field.key, field.kind, field.values ? field.values : ""});
            }
            return listed;
        }();
        return keys;
    }

    // A place as a row: what each field says of it, under the field's key,
    // for the fields `wanted` says. A field that says nothing of the place
    // is left out.
    template<typename Wanted>
    QJsonObject Row(const ItemLocation &place, const PlaceFacts &facts, Wanted wanted)
    {
        QJsonObject row;
        for (const PlaceField &field : kPlaceFields) {
            if (!wanted(field)) {
                continue;
            }
            if (const QJsonValue said = Said(field, place, facts); !said.isUndefined()) {
                row.insert(field.key, said);
            }
        }
        return row;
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
              "same key, and a place is meant when its row has what the key asks. A text is "
              "asked by one text or by a list of alternatives, each exact, capitals included: "
              "{\"type\": \"QuadStash\"}, {\"type\": [\"QuadStash\", \"MapStash\"]}. A number is "
              "asked by its bounds, {\"min\": 1, \"max\": 9} with either or both: the places "
              "whose number is `min` or more and `max` or less. Where a row has no such key, as a "
              "character's has no `type`, the place is meant by no text and no bounds asked of "
              "it. Any key is also asked by true or false, which ask whether the row says the "
              "key: it does where it has the key with a value other than false. So "
              "{\"folder\": true} means the tabs in a folder, {\"fetched\": false} the places "
              "whose items were never fetched, and {\"public\": false} every place whose row "
              "does not say that it is public, the characters among them. A flag and a time are "
              "asked in no other way. The keys:";
        for (const PlaceField &field : kPlaceFields) {
            detail += QString(" `%1` (%2%3%4): %5.")
                          .arg(field.key,
                               RowKindWord(field.kind),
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
                  .arg(RowKeysListed(PlaceKeys()))}},
            false,
            detail};
    }();
    return argument;
}

QJsonObject PlaceRow(const ItemLocation &place, const PlaceFacts &facts)
{
    return Row(place, facts, [](const PlaceField &) { return true; });
}

std::expected<PlaceSelection, QString> SelectPlaces(const QJsonValue &argument,
                                                    const PlaceFacts &facts)
{
    // The rule is the one every row is selected by (rowselector.h): what is
    // asked is read there, and a place answers by its row.
    auto asked = RowSelector::Read(PlacesArgument().name, PlaceKeys(), argument);
    if (!asked) {
        return std::unexpected(asked.error());
    }
    // A place is meant when its row has what every key given asks, and no
    // folder is a place. Of the row, only what is asked is read: a field can
    // cost a pass over the items, or a read of the store (PlaceFacts).
    PlaceSelection selection;
    selection.every = asked->asksNothing();
    for (const auto &[_, place] : facts.inventory.entries()) {
        if (!place.IsValid() || place.IsFolder()) {
            continue;
        }
        const QJsonObject row = Row(place, facts, [&asked](const PlaceField &field) {
            return asked->asks(field.key);
        });
        asked->sees(row);
        if (asked->selects(row)) {
            selection.places.push_back(place);
        }
    }
    // The selector's own order, the same at every call: ItemLocation's, and
    // of two places it does not tell apart, the one of the lesser id first.
    std::ranges::sort(selection.places, [](const ItemLocation &a, const ItemLocation &b) {
        return (a < b) || (!(b < a) && (a.id() < b.id()));
    });
    selection.matched_nothing = asked->matchedNothing();
    return selection;
}
