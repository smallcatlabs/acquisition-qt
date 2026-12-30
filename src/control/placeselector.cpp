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

    constexpr const char *kChecked = "checked";

    // A key that lists texts: a place is meant when it answers to one of
    // them. A new way to select by a text of the place is a row here.
    struct TextKey
    {
        const char *name;
        // What a place answers to under the key.
        QString (*of)(const ItemLocation &place);
        const char *description;
    };

    constexpr std::array kTextKeys{
        TextKey{"names",
                &PlaceName,
                "names of stash tabs or characters, each exact; tabs that share a name are all "
                "meant, and a folder's name means the tabs in it"},
        TextKey{"types",
                &PlaceType,
                "types: a stash tab's as the game names it (`PremiumStash`, `QuadStash`, "
                "`MapStash`, ...; `Folder` means the tabs in folders), or `Character` for the "
                "characters"},
        TextKey{"ids",
                [](const ItemLocation &place) { return place.id(); },
                "ids of stash tabs or characters, as the game gives them and a row of `tabs` "
                "says them; an id means one place, where a name can mean several, and a folder's "
                "id means the tabs in it"},
    };

    constexpr const char *kCheckedDescription
        = "true for the places a refresh of the checked tabs fetches, whose refresh checkbox is "
          "checked or which a price keeps refreshed; false for the others";

    // Why the argument is refused, and the keys there are.
    QString Refused(const QString &why)
    {
        QStringList keys;
        for (const TextKey &key : kTextKeys) {
            keys << QString("`%1` (a list of texts)").arg(key.name);
        }
        keys << QString("`%1` (true or false)").arg(kChecked);
        return QString("%1: places takes %2").arg(why, keys.join(", "));
    }

    // The texts of a list; none where the value is no list, or holds
    // something else.
    std::optional<QStringList> Texts(const QJsonValue &value)
    {
        if (!value.isArray()) {
            return std::nullopt;
        }
        QStringList texts;
        for (const QJsonValue text : value.toArray()) {
            if (!text.isString()) {
                return std::nullopt;
            }
            texts << text.toString();
        }
        return texts;
    }

} // namespace

QString PlaceName(const ItemLocation &place)
{
    return (place.type() == ItemLocationType::CHARACTER) ? place.character() : place.tab_label();
}

QString PlaceType(const ItemLocation &place)
{
    return (place.type() == ItemLocationType::CHARACTER) ? QString(kCharacterType)
                                                         : place.tab_type();
}

const ItemLocation *PlaceFolder(const ItemLocation &place, const LocationInventory &inventory)
{
    if (place.folder_id().isEmpty()) {
        return nullptr;
    }
    const auto &known = inventory.entries();
    const auto found = known.find({ItemLocationType::STASH, place.folder_id()});
    return ((found != known.end()) && found->second.IsFolder()) ? &found->second : nullptr;
}

const ControlArgument &PlacesArgument()
{
    static const ControlArgument argument = [] {
        // In full, for `help`; the list of the tools has the keys and the
        // rule, and four tools take the argument.
        QString detail
            = "Which stash tabs and characters are meant, as one JSON object with any of these "
              "keys.";
        QStringList lists;
        QJsonObject properties;
        for (const TextKey &key : kTextKeys) {
            detail += QString(" `%1`: a list of %2.").arg(key.name, key.description);
            lists << QString("`%1`").arg(key.name);
            properties.insert(key.name,
                              QJsonObject{{"type", "array"},
                                          {"items", QJsonObject{{"type", "string"}}}});
        }
        detail += QString(" `%1`: %2.").arg(kChecked, kCheckedDescription);
        properties.insert(kChecked, QJsonObject{{"type", "boolean"}});
        detail += " The values of one key are alternatives and the keys narrow each other: "
                  "{\"types\": [\"QuadStash\", \"MapStash\"], \"checked\": true} means the quad "
                  "and map tabs that are checked. {} means every stash tab and character, and so "
                  "does a call without the argument, except to a tool that requires it. A list "
                  "that is empty means none.";
        return ControlArgument{
            "places",
            {{"type", "object"},
             {"description",
              QString("Which stash tabs and characters are meant: one JSON object with any of "
                      "the keys %1 (each a list of texts, any of which may match; a type is "
                      "`QuadStash`, `Character`, ...) and `%2` (true or false). The keys narrow "
                      "each other, and {} means every place. `help` with the topic `places` "
                      "says more.")
                  .arg(lists.join(", "), kChecked)},
             {"properties", properties},
             {"additionalProperties", false}},
            false,
            detail};
    }();
    return argument;
}

std::expected<PlaceSelection, QString> SelectPlaces(
    const QJsonValue &argument,
    const LocationInventory &inventory,
    const std::function<bool(const ItemLocation &)> &checked)
{
    if (IsGiven(argument) && !argument.isObject()) {
        return std::unexpected(Refused("places is not a JSON object"));
    }
    const QJsonObject keys = argument.toObject();

    for (const QString &given : keys.keys()) {
        const bool known = (given == kChecked)
                           || std::ranges::any_of(kTextKeys, [&given](const TextKey &key) {
                                  return given == key.name;
                              });
        if (!known) {
            return std::unexpected(Refused(QString("places has no key `%1`").arg(given)));
        }
    }

    // What the argument says, key by key; nothing for a key it does not give.
    std::array<std::optional<QStringList>, kTextKeys.size()> wanted;
    for (size_t k = 0; k < kTextKeys.size(); ++k) {
        if (const QJsonValue value = keys.value(kTextKeys[k].name); IsGiven(value)) {
            wanted[k] = Texts(value);
            if (!wanted[k]) {
                return std::unexpected(
                    Refused(QString("`%1` is not a list of texts").arg(kTextKeys[k].name)));
            }
        }
    }
    std::optional<bool> wanted_checked;
    if (const QJsonValue value = keys.value(kChecked); IsGiven(value)) {
        if (!value.isBool()) {
            return std::unexpected(Refused(QString("`%1` is neither true nor false").arg(kChecked)));
        }
        wanted_checked = value.toBool();
    }

    // A place is meant when it answers to every key given. A tab in a folder
    // answers to the folder's texts as to its own, and no folder is a place.
    // A text some place answers to has matched, whatever the other keys say
    // of that place.
    PlaceSelection selection;
    selection.every = !wanted_checked && std::ranges::none_of(wanted, [](const auto &texts) {
        return texts.has_value();
    });
    std::array<QSet<QString>, kTextKeys.size()> matched;
    for (const auto &[_, place] : inventory.entries()) {
        if (!place.IsValid() || place.IsFolder()) {
            continue;
        }
        const ItemLocation *folder = PlaceFolder(place, inventory);
        bool meant = !wanted_checked || (checked(place) == *wanted_checked);
        for (size_t k = 0; k < kTextKeys.size(); ++k) {
            if (!wanted[k]) {
                continue;
            }
            QStringList answers_to{kTextKeys[k].of(place)};
            if (folder) {
                answers_to << kTextKeys[k].of(*folder);
            }
            bool answers = false;
            for (const QString &text : answers_to) {
                if (wanted[k]->contains(text)) {
                    matched[k].insert(text);
                    answers = true;
                }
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

    for (size_t k = 0; k < kTextKeys.size(); ++k) {
        // In the order asked, each once.
        QJsonArray nothing;
        QSet<QString> seen = matched[k];
        for (const QString &text : wanted[k].value_or(QStringList())) {
            if (!seen.contains(text)) {
                seen.insert(text);
                nothing.append(text);
            }
        }
        if (!nothing.isEmpty()) {
            selection.matched_nothing.insert(kTextKeys[k].name, nothing);
        }
    }
    return selection;
}
