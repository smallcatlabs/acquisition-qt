// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "itemsfromwire.h"

#include <algorithm>
#include <array>
#include <iterator>
#include <memory>
#include <optional>
#include <tuple>
#include <utility>

#include "itemlocation.h"
#include "poe/types/character.h"
#include "poe/types/item.h"
#include "poe/types/stashtab.h"
#include "util/spdlog_qt.h" // IWYU pragma: keep

namespace {

    // The items socketed in `item`, which is at `location`, each followed by
    // those socketed in it. Nothing is said of one without an id: Path of
    // Exile 2 sends a skill that an item grants, and a support socketed in
    // that skill, without one as a matter of course (N44).
    void AppendSocketedItems(const GameData &game_data,
                             const poe::Item &item,
                             const ItemLocation &location,
                             Items &out)
    {
        if (!item.socketedItems) {
            return;
        }
        for (const auto &socketed : *item.socketedItems) {
            const ItemLocation socketed_location = location.getItemLocation(socketed);
            out.push_back(std::make_shared<Item>(game_data, socketed, socketed_location));
            AppendSocketedItems(game_data, socketed, socketed_location, out);
        }
    }

    // Whether `skill` is sent in one of `equipment` too, as a skill that a
    // weapon or shield grants is: no id in either place, and the same name
    // (N44).
    bool IsSentInEquipment(const poe::Item &skill,
                           const std::optional<std::vector<poe::Item>> &equipment)
    {
        return equipment && std::ranges::any_of(*equipment, [&](const poe::Item &item) {
                   return item.socketedItems
                          && std::ranges::any_of(*item.socketedItems, [&](const poe::Item &socketed) {
                                 return (socketed.id == skill.id)
                                        && (socketed.typeLine == skill.typeLine);
                             });
               });
    }

} // namespace

void AppendWireItems(const GameData &game_data,
                     const std::vector<poe::Item> &items,
                     const ItemLocation &base,
                     Items &out)
{
    for (const auto &item : items) {
        const ItemLocation location = base.getItemLocation(item);
        auto built = std::make_shared<Item>(game_data, item, location);
        if (built->id().isEmpty()) {
            // A degenerate case, said and nothing more (#655): the item is
            // appended like any other. It is said before the item is
            // appended, as everything logged while the item was built was,
            // so a reader that counts the items appended so far takes the
            // line for this item's (tests/corpusdump.h).
            spdlog::error("{} in {} has no id, so prices and the selection cannot tell it from "
                          "other items without one",
                          built->PrettyName(),
                          location.GetItemHeader(location));
        }
        out.push_back(std::move(built));
        AppendSocketedItems(game_data, item, location, out);
    }
}

void AppendWireItems(const GameData &game_data,
                     const poe::StashTab &stash,
                     const ItemLocation &base,
                     Items &out)
{
    if (stash.items) {
        AppendWireItems(game_data, *stash.items, base, out);
    }
}

void AppendWireItems(const GameData &game_data,
                     const poe::Character &character,
                     const ItemLocation &base,
                     Items &out,
                     const CharacterContainerVisitor &visit)
{
    const std::array containers{
        std::make_pair("equipment", &character.equipment),
        std::make_pair("inventory", &character.inventory),
        std::make_pair("rucksack", &character.rucksack),
        std::make_pair("jewels", &character.jewels),
    };
    for (const auto &[name, items] : containers) {
        if (!*items) {
            continue;
        }
        if (visit) {
            visit(name, (*items)->size());
        }
        AppendWireItems(game_data, **items, base, out);
    }
    // Their items show under the character and cannot be listed for sale
    // where they sit (#418, F63). A guardian's item names the character's own
    // slot, so the array an item arrived in is what says where it is.
    const std::array set_apart{
        std::make_tuple("guardian", &character.guardian, ItemLocation::Container::Guardian),
        std::make_tuple("wickerman", &character.wickerman, ItemLocation::Container::Wickerman),
    };
    for (const auto &[name, items, container] : set_apart) {
        if (!*items) {
            continue;
        }
        if (visit) {
            visit(name, (*items)->size());
        }
        AppendWireItems(game_data, **items, base.inContainer(container), out);
    }
    if (character.skills) {
        std::vector<poe::Item> skills;
        std::ranges::copy_if(*character.skills,
                             std::back_inserter(skills),
                             [&](const poe::Item &skill) {
                                 return !IsSentInEquipment(skill, character.equipment);
                             });
        if (visit) {
            visit("skills", skills.size());
        }
        AppendWireItems(game_data, skills, base.inContainer(ItemLocation::Container::Skills), out);
    }
}
