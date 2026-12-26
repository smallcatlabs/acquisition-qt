// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "filters/filterspec.h"

#include <algorithm>
#include <utility>

#include "buyoutmanager.h"
#include "filters/filtermatchers.h"
#include "filters/itemcategories.h"
#include "gamedata.h"
#include "item.h"
#include "itemlegacy/itemlegacy.h"
#include "itemlocation.h"

const QStringList &RarityChoices()
{
    static const QStringList choices{kAnyFilterChoice,
                                     "Normal",
                                     "Magic",
                                     "Rare",
                                     "Unique",
                                     "Unique (Foil)",
                                     "Any Non-Unique"};
    return choices;
}

const QStringList &LegacyChoices()
{
    static const QStringList choices = [] {
        QStringList all{kAnyFilterChoice, kAnyLegacyChoice};
        for (const LegacyKind kind : LegacyKinds()) {
            all.append(LegacyKindName(kind));
        }
        return all;
    }();
    return choices;
}

// The sentinel belongs to the filter, not to the item data: it is a choice
// the form offers, and the matcher never sees it.
static QStringList CategoryChoices(const GameData &gameData)
{
    QStringList choices{kAnyFilterChoice};
    const QStringList &classes = gameData.item_categories();
    // The trade site's sets of classes, when there is a class of the set.
    for (const ItemCategory &category : ItemCategories()) {
        if (std::ranges::any_of(category.classes, [&classes](const QString &name) {
                return classes.contains(name);
            })) {
            choices.append(category.name);
        }
    }
    choices.append(classes);
    return choices;
}

FilterCatalog::FilterCatalog(std::vector<FilterSpec> specs)
    : m_specs(std::move(specs))
{
    for (qsizetype index = 0; index < size(); ++index) {
        if (m_specs.at(static_cast<size_t>(index)).buyoutDependent) {
            m_buyout_dependent_indices.push_back(index);
        }
    }
}

qsizetype FilterCatalog::indexOf(const QString &id) const
{
    const auto found = std::ranges::find(m_specs, id, &FilterSpec::id);
    return found == m_specs.end() ? -1 : found - m_specs.begin();
}

void FilterCatalog::SetGameData(const GameData &gameData)
{
    for (FilterSpec &spec : m_specs) {
        auto *payload = std::get_if<ComboPayload>(&spec.payload);
        if (payload && (payload->matchKind == ComboMatchKind::CategoryContains)) {
            payload->choices = CategoryChoices(gameData);
        }
    }
}

// Every filter but the ones that read a price. It is not given the
// BuyoutManager, so a filter built here cannot read a price; those come in
// already built and marked (PricedFilter).
static std::vector<FilterSpec> BuildSpecs(FilterSpec priced, const GameData &gameData)
{
    using enum RefreshMode;

    const auto flag =
        [](const char *id, const char *caption, std::function<bool(const Item &)> predicate) {
            return FilterSpec{id,
                              caption,
                              FilterGroup::Misc,
                              Immediate,
                              BoolPayload{std::move(predicate)}};
        };
    const auto text = [](const char *id,
                         const char *caption,
                         FilterGroup group,
                         std::function<QString(const Item &)> value) {
        return FilterSpec{id, caption, group, Debounced, TextPayload{std::move(value)}};
    };
    const auto combo = [](const char *id,
                          const char *caption,
                          FilterGroup group,
                          ComboMatchKind matchKind,
                          QStringList choices) {
        return FilterSpec{id,
                          caption,
                          group,
                          Debounced,
                          ComboPayload{matchKind, kAnyFilterChoice, std::move(choices)}};
    };
    const auto sockets = [](const char *id, const char *caption, SocketsScope scope) {
        return FilterSpec{id, caption, FilterGroup::Sockets, Debounced, SocketsPayload{scope}};
    };
    const auto minMax = [](const char *id,
                           const char *caption,
                           FilterGroup group,
                           std::function<double(const Item &)> value,
                           std::function<bool(const Item &)> present) {
        return FilterSpec{id,
                          caption,
                          group,
                          Debounced,
                          MinMaxPayload{std::move(value), std::move(present)}};
    };
    const auto simpleProperty =
        [&minMax](const char *id, const char *property, const char *caption, FilterGroup group) {
            const QString propertyName = QString::fromUtf8(property);
            return minMax(
                id,
                caption,
                group,
                [propertyName](const Item &item) {
                    // Present but not a number reads as 0, as before.
                    const auto &numeric = item.numeric_properties();
                    const auto found = numeric.find(propertyName);
                    return found == numeric.end() ? 0.0 : found->second;
                },
                [propertyName](const Item &item) { return item.properties().count(propertyName); });
        };
    const auto defaultProperty = [&minMax](const char *id,
                                           const char *property,
                                           const char *caption,
                                           FilterGroup group,
                                           double defaultValue) {
        const QString propertyName = QString::fromUtf8(property);
        return minMax(
            id,
            caption,
            group,
            [propertyName, defaultValue](const Item &item) {
                const auto &numeric = item.numeric_properties();
                const auto found = numeric.find(propertyName);
                return found == numeric.end() ? defaultValue : found->second;
            },
            [](const Item &) { return true; });
    };
    const auto requiredStat =
        [&minMax](const char *id, const char *property, const char *caption, FilterGroup group) {
            const QString propertyName = QString::fromUtf8(property);
            return minMax(
                id,
                caption,
                group,
                [propertyName](const Item &item) {
                    const auto &requirements = item.requirements();
                    const auto found = requirements.find(propertyName);
                    return found == requirements.end() ? 0.0 : static_cast<double>(found->second);
                },
                [](const Item &) { return true; });
        };
    const auto itemMethod = [&minMax](const char *id,
                                      const char *caption,
                                      FilterGroup group,
                                      std::function<double(const Item &)> value) {
        return minMax(id, caption, group, std::move(value), [](const Item &) { return true; });
    };

    // An item that deals none of the damage has no value to compare (#776).
    const auto damage =
        [&minMax](const char *id, const char *caption, std::function<double(const Item &)> value) {
            return minMax(id, caption, FilterGroup::Weapon, value, [value](const Item &item) {
                return value(item) > 0;
            });
        };

    std::vector<FilterSpec> specs;
    specs.reserve(50);
    specs.push_back(text("acquisition.tab", "Tab", FilterGroup::TopForm, [](const Item &item) {
        return item.location().GetHeader();
    }));
    specs.push_back(text("acquisition.name", "Name", FilterGroup::TopForm, [](const Item &item) {
        return item.PrettyName();
    }));
    specs.push_back(combo("type_filters.category",
                          "Category",
                          FilterGroup::TopForm,
                          ComboMatchKind::CategoryContains,
                          CategoryChoices(gameData)));
    specs.push_back(combo("type_filters.rarity",
                          "Rarity",
                          FilterGroup::TopForm,
                          ComboMatchKind::Rarity,
                          RarityChoices()));
    // The groups, the names and the order within a group are the trade
    // site's. A filter the site does not have keeps a name of ours and is
    // last in its group.
    specs.push_back(simpleProperty("weapon_filters.aps",
                                   "Attacks per Second",
                                   "Attacks per Second",
                                   FilterGroup::Weapon));
    specs.push_back(simpleProperty("weapon_filters.crit",
                                   "Critical Strike Chance",
                                   "Critical Chance",
                                   FilterGroup::Weapon));
    specs.push_back(damage("weapon_filters.dps", "Damage per Second", [](const Item &item) {
        return item.DPS();
    }));
    specs.push_back(damage("weapon_filters.pdps", "Physical DPS", [](const Item &item) {
        return item.pDPS();
    }));
    specs.push_back(damage("weapon_filters.edps", "Elemental DPS", [](const Item &item) {
        return item.eDPS();
    }));
    specs.push_back(
        damage("acquisition.cdps", "Chaos DPS", [](const Item &item) { return item.cDPS(); }));
    specs.push_back(simpleProperty("armour_filters.ar", "Armour", "Armour", FilterGroup::Armour));
    specs.push_back(
        simpleProperty("armour_filters.ev", "Evasion Rating", "Evasion", FilterGroup::Armour));
    specs.push_back(
        simpleProperty("armour_filters.es", "Energy Shield", "Energy Shield", FilterGroup::Armour));
    specs.push_back(simpleProperty("armour_filters.ward", "Ward", "Ward", FilterGroup::Armour));
    specs.push_back(
        simpleProperty("armour_filters.block", "Chance to Block", "Block", FilterGroup::Armour));
    specs.push_back(sockets("socket_filters.sockets", "Sockets", SocketsScope::Item));
    specs.push_back(sockets("socket_filters.links", "Link Groups", SocketsScope::LinkGroup));
    specs.push_back(requiredStat("req_filters.lvl", "Level", "Level", FilterGroup::Requirements));
    specs.push_back(requiredStat("req_filters.str", "Str", "Strength", FilterGroup::Requirements));
    specs.push_back(requiredStat("req_filters.dex", "Dex", "Dexterity", FilterGroup::Requirements));
    specs.push_back(
        requiredStat("req_filters.int", "Int", "Intelligence", FilterGroup::Requirements));
    // The tier may come from the base type (#229) or the monster level (#920)
    // rather than a property, so presence is read from the numeric view.
    specs.push_back(minMax(
        "map_filters.map_tier",
        "Map Tier",
        FilterGroup::Map,
        [](const Item &item) {
            const auto &numeric = item.numeric_properties();
            const auto found = numeric.find(QStringLiteral("Map Tier"));
            return found == numeric.end() ? 0.0 : found->second;
        },
        [](const Item &item) {
            return item.numeric_properties().contains(QStringLiteral("Map Tier"));
        }));
    // The site's names for these three begin with "Increased", and two of them
    // are cut to the same text in the form's column.
    specs.push_back(simpleProperty("map_filters.map_packsize",
                                   "Monster Pack Size",
                                   "Pack Size",
                                   FilterGroup::Map));
    specs.push_back(
        simpleProperty("map_filters.map_iiq", "Item Quantity", "Item Quantity", FilterGroup::Map));
    specs.push_back(
        simpleProperty("map_filters.map_iir", "Item Rarity", "Item Rarity", FilterGroup::Map));
    specs.push_back(
        simpleProperty("map_filters.map_bonus", "Atlas Drops", "Atlas Drops", FilterGroup::Map));
    specs.push_back(
        simpleProperty("map_filters.area_level", "Area Level", "Area Level", FilterGroup::Map));
    specs.push_back(
        defaultProperty("misc_filters.quality", "Quality", "Quality", FilterGroup::Misc, 0.0));
    specs.push_back(
        itemMethod("misc_filters.ilvl", "Item Level", FilterGroup::Misc, [](const Item &item) {
            return item.ilvl();
        }));
    // A gem's level, and the Level property of any other item that has one.
    specs.push_back(
        simpleProperty("misc_filters.gem_level", "Level", "Gem Level", FilterGroup::Misc));
    specs.push_back(flag("misc_filters.fractured_item", "Fractured Item", [](const Item &item) {
        return item.fractured();
    }));
    specs.push_back(flag("misc_filters.synthesised_item", "Synthesised Item", [](const Item &item) {
        return item.synthesized();
    }));
    specs.push_back(flag("misc_filters.searing_item", "Searing Exarch Item", [](const Item &item) {
        return item.hasInfluence(Item::SEARING_EXARCH);
    }));
    specs.push_back(flag("misc_filters.tangled_item", "Eater of Worlds Item", [](const Item &item) {
        return item.hasInfluence(Item::EATER_OF_WORLDS);
    }));
    specs.push_back(flag("misc_filters.identified", "Identified", [](const Item &item) {
        return item.identified();
    }));
    specs.push_back(flag("misc_filters.corrupted", "Corrupted", [](const Item &item) {
        return item.corrupted();
    }));
    specs.push_back(flag("misc_filters.twice_corrupted", "Twice Corrupted", [](const Item &item) {
        return item.twiceCorrupted();
    }));
    specs.push_back(flag("misc_filters.mirrored", "Mirrored", [](const Item &item) {
        return item.mirrored();
    }));
    specs.push_back(
        flag("misc_filters.split", "Split", [](const Item &item) { return item.split(); }));
    specs.push_back(
        flag("misc_filters.crafted", "Crafted", [](const Item &item) { return item.crafted(); }));
    specs.push_back(
        flag("misc_filters.veiled", "Veiled", [](const Item &item) { return item.veiled(); }));
    // The property is "21/40", no single number; the item holds the count.
    specs.push_back(minMax(
        "misc_filters.stack_size",
        "Stack Size",
        FilterGroup::Misc,
        [](const Item &item) { return item.count(); },
        [](const Item &item) { return item.properties().contains(QStringLiteral("Stack Size")); }));
    specs.push_back(flag("misc_filters.alternate_art", "Alternate Art", MatchesAltart));
    // The game's API calls it mutated.
    specs.push_back(
        flag("misc_filters.mutated", "Foulborn", [](const Item &item) { return item.mutated(); }));
    specs.push_back(flag("acquisition.influenced", "Influenced", [](const Item &item) {
        // Only the six conqueror/elder-war influences: Item::hasInfluence()
        // would also match fractured, synthesised, and eldritch items, which
        // have their own filters and are separate concepts in game (F38).
        return item.hasInfluence(Item::SHAPER) || item.hasInfluence(Item::ELDER)
               || item.hasInfluence(Item::CRUSADER) || item.hasInfluence(Item::REDEEMER)
               || item.hasInfluence(Item::HUNTER) || item.hasInfluence(Item::WARLORD);
    }));
    specs.push_back(flag("acquisition.enchanted", "Enchanted", [](const Item &item) {
        return item.enchanted();
    }));
    specs.push_back(std::move(priced));
    // Items on a character's guardian or attached to its Wickerman (#418).
    specs.push_back(flag("acquisition.guardian", "Guardian", [](const Item &item) {
        return item.location().container() == ItemLocation::Container::Guardian;
    }));
    specs.push_back(flag("acquisition.wickerman", "Wickerman", [](const Item &item) {
        return item.location().container() == ItemLocation::Container::Wickerman;
    }));
    // The kinds of legacy item, one list for all of them (#836). The site
    // has a filter for some kinds and none for the idea; a link is written
    // with the site's filter for the kind chosen (tradelink.cpp).
    specs.push_back(
        FilterSpec{"acquisition.legacy",
                   "Legacy",
                   FilterGroup::Misc,
                   Immediate,
                   ComboPayload{ComboMatchKind::Legacy, kAnyFilterChoice, LegacyChoices()}});
    specs.push_back(
        FilterSpec{"acquisition.stats", "Mods", FilterGroup::Mods, Debounced, ModsPayload{}});
    return specs;
}

// The filters that read a price, each marked buyoutDependent (#268).
static FilterSpec PricedFilter(const BuyoutManager &buyoutManager)
{
    return FilterSpec{"acquisition.priced",
                      "Priced",
                      FilterGroup::Misc,
                      RefreshMode::Immediate,
                      BoolPayload{[&buyoutManager](const Item &item) {
                          return buyoutManager.Effective(item).buyout.IsActive();
                      }},
                      true};
}

FilterCatalog BuildFilterCatalog(const BuyoutManager &buyoutManager, const GameData &gameData)
{
    return FilterCatalog(BuildSpecs(PricedFilter(buyoutManager), gameData));
}
