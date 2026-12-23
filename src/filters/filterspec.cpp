// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "filters/filterspec.h"

#include <utility>

#include "buyoutmanager.h"
#include "filters/filtermatchers.h"
#include "gamedata.h"
#include "item.h"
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

// The sentinel belongs to the filter, not to the item data: it is a choice
// the form offers, and the matcher never sees it.
static QStringList CategoryChoices(const GameData &gameData)
{
    QStringList choices{kAnyFilterChoice};
    choices.append(gameData.item_categories());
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

    const auto flag = [](const char *caption, std::function<bool(const Item &)> predicate) {
        return FilterSpec{caption, FilterGroup::Misc, Immediate, BoolPayload{std::move(predicate)}};
    };
    const auto text =
        [](const char *caption, FilterGroup group, std::function<QString(const Item &)> value) {
            return FilterSpec{caption, group, Debounced, TextPayload{std::move(value)}};
        };
    const auto combo =
        [](const char *caption, FilterGroup group, ComboMatchKind matchKind, QStringList choices) {
            return FilterSpec{caption,
                              group,
                              Debounced,
                              ComboPayload{matchKind, kAnyFilterChoice, std::move(choices)}};
        };
    const auto colors = [](const char *caption, ColorsMatchKind matchKind) {
        return FilterSpec{caption, FilterGroup::Sockets, Immediate, ColorsPayload{matchKind}};
    };
    const auto minMax = [](const char *caption,
                           FilterGroup group,
                           std::function<double(const Item &)> value,
                           std::function<bool(const Item &)> present) {
        return FilterSpec{caption,
                          group,
                          Debounced,
                          MinMaxPayload{std::move(value), std::move(present)}};
    };
    const auto simpleProperty =
        [&minMax](const char *property, const char *caption, FilterGroup group) {
            const QString propertyName = QString::fromUtf8(property);
            return minMax(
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
    const auto defaultProperty = [&minMax](const char *property,
                                           const char *caption,
                                           FilterGroup group,
                                           double defaultValue) {
        const QString propertyName = QString::fromUtf8(property);
        return minMax(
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
        [&minMax](const char *property, const char *caption, FilterGroup group) {
            const QString propertyName = QString::fromUtf8(property);
            return minMax(
                caption,
                group,
                [propertyName](const Item &item) {
                    const auto &requirements = item.requirements();
                    const auto found = requirements.find(propertyName);
                    return found == requirements.end() ? 0.0 : static_cast<double>(found->second);
                },
                [](const Item &) { return true; });
        };
    const auto itemMethod = [&minMax](const char *caption,
                                      FilterGroup group,
                                      std::function<double(const Item &)> value) {
        return minMax(caption, group, std::move(value), [](const Item &) { return true; });
    };

    std::vector<FilterSpec> specs;
    specs.reserve(51);
    specs.push_back(text("Tab", FilterGroup::TopForm, [](const Item &item) {
        return item.location().GetHeader();
    }));
    specs.push_back(
        text("Name", FilterGroup::TopForm, [](const Item &item) { return item.PrettyName(); }));
    specs.push_back(combo("Category",
                          FilterGroup::TopForm,
                          ComboMatchKind::CategoryContains,
                          CategoryChoices(gameData)));
    specs.push_back(combo("Rarity", FilterGroup::TopForm, ComboMatchKind::Rarity, RarityChoices()));
    // The groups, the names and the order within a group are the trade
    // site's. A filter the site does not have keeps a name of ours and is
    // last in its group.
    specs.push_back(simpleProperty("Attacks per Second", "Attacks per Second", FilterGroup::Weapon));
    specs.push_back(
        simpleProperty("Critical Strike Chance", "Critical Chance", FilterGroup::Weapon));
    specs.push_back(itemMethod("Damage per Second", FilterGroup::Weapon, [](const Item &item) {
        return item.DPS();
    }));
    specs.push_back(itemMethod("Physical DPS", FilterGroup::Weapon, [](const Item &item) {
        return item.pDPS();
    }));
    specs.push_back(itemMethod("Elemental DPS", FilterGroup::Weapon, [](const Item &item) {
        return item.eDPS();
    }));
    specs.push_back(
        itemMethod("Chaos DPS", FilterGroup::Weapon, [](const Item &item) { return item.cDPS(); }));
    specs.push_back(simpleProperty("Armour", "Armour", FilterGroup::Armour));
    specs.push_back(simpleProperty("Evasion Rating", "Evasion", FilterGroup::Armour));
    specs.push_back(simpleProperty("Energy Shield", "Energy Shield", FilterGroup::Armour));
    specs.push_back(simpleProperty("Ward", "Ward", FilterGroup::Armour));
    specs.push_back(simpleProperty("Chance to Block", "Block", FilterGroup::Armour));
    specs.push_back(itemMethod("Sockets", FilterGroup::Sockets, [](const Item &item) {
        return item.sockets_cnt();
    }));
    specs.push_back(itemMethod("Links", FilterGroup::Sockets, [](const Item &item) {
        return item.links_cnt();
    }));
    specs.push_back(colors("Colors", ColorsMatchKind::Sockets));
    specs.push_back(colors("Linked", ColorsMatchKind::Links));
    specs.push_back(requiredStat("Level", "Level", FilterGroup::Requirements));
    specs.push_back(requiredStat("Str", "Strength", FilterGroup::Requirements));
    specs.push_back(requiredStat("Dex", "Dexterity", FilterGroup::Requirements));
    specs.push_back(requiredStat("Int", "Intelligence", FilterGroup::Requirements));
    // The tier may come from the base type rather than a property (#229),
    // so presence is read from the numeric view.
    specs.push_back(minMax(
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
    specs.push_back(simpleProperty("Monster Pack Size", "Increased Packsize", FilterGroup::Map));
    specs.push_back(simpleProperty("Item Quantity", "Increased Item Quantity", FilterGroup::Map));
    specs.push_back(simpleProperty("Item Rarity", "Increased Item Rarity", FilterGroup::Map));
    specs.push_back(simpleProperty("Area Level", "Area Level", FilterGroup::Map));
    specs.push_back(defaultProperty("Quality", "Quality", FilterGroup::Misc, 0.0));
    specs.push_back(
        itemMethod("Item Level", FilterGroup::Misc, [](const Item &item) { return item.ilvl(); }));
    // A gem's level, and the Level property of any other item that has one.
    specs.push_back(simpleProperty("Level", "Gem Level", FilterGroup::Misc));
    specs.push_back(flag("Fractured Item", [](const Item &item) { return item.fractured(); }));
    specs.push_back(flag("Synthesised Item", [](const Item &item) { return item.synthesized(); }));
    specs.push_back(flag("Searing Exarch Item",
                         [](const Item &item) { return item.hasInfluence(Item::SEARING_EXARCH); }));
    specs.push_back(flag("Eater of Worlds Item", [](const Item &item) {
        return item.hasInfluence(Item::EATER_OF_WORLDS);
    }));
    specs.push_back(flag("Identified", [](const Item &item) { return item.identified(); }));
    specs.push_back(flag("Corrupted", [](const Item &item) { return item.corrupted(); }));
    specs.push_back(flag("Twice Corrupted", [](const Item &item) { return item.twiceCorrupted(); }));
    specs.push_back(flag("Mirrored", [](const Item &item) { return item.mirrored(); }));
    specs.push_back(flag("Split", [](const Item &item) { return item.split(); }));
    specs.push_back(flag("Crafted", [](const Item &item) { return item.crafted(); }));
    specs.push_back(flag("Veiled", [](const Item &item) { return item.veiled(); }));
    // The property is "21/40", no single number; the item holds the count.
    specs.push_back(minMax(
        "Stack Size",
        FilterGroup::Misc,
        [](const Item &item) { return item.count(); },
        [](const Item &item) { return item.properties().contains(QStringLiteral("Stack Size")); }));
    specs.push_back(flag("Alternate Art", MatchesAltart));
    // The game's API calls it mutated.
    specs.push_back(flag("Foulborn", [](const Item &item) { return item.mutated(); }));
    specs.push_back(flag("Influenced", [](const Item &item) {
        // Only the six conqueror/elder-war influences: Item::hasInfluence()
        // would also match fractured, synthesised, and eldritch items, which
        // have their own filters and are separate concepts in game (F38).
        return item.hasInfluence(Item::SHAPER) || item.hasInfluence(Item::ELDER)
               || item.hasInfluence(Item::CRUSADER) || item.hasInfluence(Item::REDEEMER)
               || item.hasInfluence(Item::HUNTER) || item.hasInfluence(Item::WARLORD);
    }));
    specs.push_back(flag("Enchanted", [](const Item &item) { return item.enchanted(); }));
    specs.push_back(std::move(priced));
    // Items on a character's guardian or attached to its Wickerman (#418).
    specs.push_back(flag("Guardian", [](const Item &item) {
        return item.location().container() == ItemLocation::Container::Guardian;
    }));
    specs.push_back(flag("Wickerman", [](const Item &item) {
        return item.location().container() == ItemLocation::Container::Wickerman;
    }));
    specs.push_back(FilterSpec{"Mods", FilterGroup::Mods, Debounced, ModsPayload{}});
    return specs;
}

// The filters that read a price, each marked buyoutDependent (#268).
static FilterSpec PricedFilter(const BuyoutManager &buyoutManager)
{
    return FilterSpec{"Priced",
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
