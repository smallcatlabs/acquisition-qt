// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2015 Ilya Zhuravlev

#include "ui/itemtooltiptext.h"

#include <array>

#include "item.h"
#include "itemlegacy/itemlegacy.h"

// The game's orange for what the scourge gave an item.
static const char *const kScourgeColor = "#ff6e25";

/*
    PoE colors:
    Default: 0
    Augmented: 1
    Unmet: 2
    PhysicalDamage: 3
    FireDamage: 4
    ColdDamage: 5
    LightningDamage: 6
    ChaosDamage: 7
    MagicItem: 8
    RareItem: 9
    UniqueItem: 10
*/

static std::array kPoEColors
    = {"#fff", "#88f", "#d20000", "#fff", "#960000", "#366492", "gold", "#d02090"};

QString ColorPropertyValue(const ItemPropertyValue &value)
{
    size_t type = value.type;
    if (type >= kPoEColors.size()) {
        type = 0;
    }
    const QString color = kPoEColors[type];
    return "<font color='" + color + "'>" + value.str + "</font>";
}

QString FormatProperty(const ItemProperty &prop)
{
    if (prop.display_mode == poe::DisplayMode::InsertedValues) {
        QString format(prop.name);
        for (size_t i = 0; i < prop.values.size(); ++i) {
            const QString placeholder = QString("{%1}").arg(i);
            const QString value = ColorPropertyValue(prop.values[i]);
            format = format.replace(placeholder, value);
        }
        return format;
    }
    QString text = prop.name;
    if (!prop.values.empty()) {
        if (prop.name.size() > 0) {
            text += ": ";
        }
        bool first = true;
        for (auto &value : prop.values) {
            if (!first) {
                text += ", ";
            }
            first = false;
            text += ColorPropertyValue(value);
        }
    }
    return text;
}

static QString FormatProperties(const std::vector<ItemProperty> &properties)
{
    QString text;
    bool first = true;
    for (auto &property : properties) {
        if (!first) {
            text += "<br>";
        }
        first = false;
        text += FormatProperty(property);
    }

    return text;
}

QString GenerateRequirements(const Item &item)
{
    QString text;
    bool first = true;
    for (auto &requirement : item.text_requirements()) {
        text += first ? "Requires " : ", ";
        first = false;
        if (requirement.display_mode == poe::DisplayMode::InsertedValues) {
            // "Level {0} in {1}", on heist gear: the values go in their
            // places, as a property's do (#677).
            text += FormatProperty(requirement);
        } else {
            text += requirement.name + " " + ColorPropertyValue(requirement.values.front());
        }
    }
    return text;
}

// Lines in one colour: a list of texts, or some of an item's mod lines.
template<typename Lines = QStringList>
static QString ColorLines(const Lines &lines, const char *color)
{
    return QString("<font color='%1'>%2</font>")
        .arg(color, QStringList(lines.begin(), lines.end()).join("<br>"));
}

QString getTextMods(const Item &item, ModSection section, const char *modColor)
{
    const ItemMods lines = item.text_mods(section);
    return lines.empty() ? QString() : ColorLines(lines, modColor);
}

std::vector<QString> GenerateMods(const Item &item)
{
    // Create colored strings for each mod set.
    const auto enchantMods = getTextMods(item, ModSection::Enchant, "#b4b4ff");
    const auto runeMods = getTextMods(item, ModSection::Rune, "#b4b4ff");
    const auto implicitMods = getTextMods(item, ModSection::Implicit, "#88f");
    const auto fracturedMods = getTextMods(item, ModSection::Fractured, "#a29162");
    const auto explicitMods = getTextMods(item, ModSection::Explicit, "#88f");
    const auto craftedMods = getTextMods(item, ModSection::Crafted, "#b4b4ff");
    const auto mutatedMods = getTextMods(item, ModSection::Mutated, "#cd2285");
    const auto vestigialMods = getTextMods(item, ModSection::Vestigial, "#88f");
    // The lines of the allocated nodes of a crucible tree, in the colour the
    // game gives them: rgb(255, 115, 57) (#675).
    const auto crucibleMods = getTextMods(item, ModSection::Crucible, "#ff7339");

    // There are no spacers between fractured, explicit, and crafted mods.
    // Mutuated mods on foulborn uniques go at the bottom of this section as well.
    QStringList main_section;
    if (!fracturedMods.isEmpty()) {
        main_section.push_back(fracturedMods);
    }
    if (!explicitMods.isEmpty()) {
        main_section.push_back(explicitMods);
    }
    if (!craftedMods.isEmpty()) {
        main_section.push_back(craftedMods);
    }
    if (!mutatedMods.isEmpty()) {
        main_section.push_back(mutatedMods);
    }

    // There are spacers between enchants, rune mods, scourge mods (below the
    // enchants, where the game's own tooltip has them), implicits, vestigial
    // mods (shown apart so the flag can be seen, #266) and the main section.
    std::vector<QString> sections;
    if (!enchantMods.isEmpty()) {
        sections.push_back(enchantMods);
    }
    if (!runeMods.isEmpty()) {
        sections.push_back(runeMods);
    }
    if (!item.scourge_mods().empty()) {
        sections.push_back(ColorLines(item.scourge_mods(), kScourgeColor));
    }
    if (!implicitMods.isEmpty()) {
        sections.push_back(implicitMods);
    }
    if (!vestigialMods.isEmpty()) {
        sections.push_back(vestigialMods);
    }
    if (!main_section.isEmpty()) {
        sections.push_back(main_section.join("<br>"));
    }
    // The crucible lines are a section of their own after the main one,
    // where the game's own tooltip has them, and before what
    // GenerateItemInfo ends an item with ("Corrupted").
    if (!crucibleMods.isEmpty()) {
        sections.push_back(crucibleMods);
    }
    return sections;
}

QString GenerateItemInfo(const Item &item, const QString &key, bool fancy)
{
    std::vector<QString> sections;

    QString properties_text = FormatProperties(item.text_properties());
    // Where the game's own copy of a flask has them (Item::GameText).
    if (!item.utility_mods().empty()) {
        properties_text += (properties_text.isEmpty() ? "" : "<br>")
                           + ColorLines(item.utility_mods(), "#88f");
    }
    if (properties_text.size() > 0) {
        sections.push_back(properties_text);
    }

    QString requirements_text = GenerateRequirements(item);
    if (requirements_text.size() > 0) {
        sections.push_back(requirements_text);
    }

    const QString granted_skills_text = FormatProperties(item.granted_skills());
    if (granted_skills_text.size() > 0) {
        sections.push_back(granted_skills_text);
    }

    std::vector<QString> mods = GenerateMods(item);
    sections.insert(sections.end(), mods.begin(), mods.end());

    QString unmet;
    if (!item.identified()) {
        unmet += "Unidentified";
    }
    if (item.corrupted()) {
        unmet += (unmet.isEmpty() ? "" : "<br>") + QString("Corrupted");
    }
    if (!unmet.isEmpty()) {
        sections.emplace_back(ColorPropertyValue(ItemPropertyValue{unmet, 2}));
    }

    // The game ends its tooltip with the tier of a scourged item.
    if (item.scourge_tier()) {
        sections.push_back(
            ColorLines({QString("Scourged (Tier %1)").arg(*item.scourge_tier())}, kScourgeColor));
    }

    // What makes the item a legacy one, a line for each kind (#836). The
    // game shows nothing of the sort, so it is last and in the grey of a
    // property's name.
    if (!item.legacy().empty()) {
        std::vector<QString> lines;
        for (const ItemLegacy &entry : item.legacy()) {
            lines.push_back(
                QString("Legacy (%1): %2").arg(LegacyKindName(entry.kind), entry.reason));
        }
        sections.push_back(ColorLines(lines, "#7f7f7f"));
    }

    QString text;
    bool first = true;
    for (auto &s : sections) {
        if (!first) {
            text += "<br>";
            if (fancy) {
                text += "<img src='art:separators/Separator" + key + ".png'><br>";
            } else {
                text += "<hr>";
            }
        }
        first = false;
        text += s;
    }
    if (!fancy) {
        text = ColorPropertyValue(ItemPropertyValue{item.PrettyName(), 0}) + "<hr>" + text;
    }
    // A break the game sent inside a text, of a mod line or of a property, is
    // a new line here too: rich text shows a line break as a space (#858).
    text.replace("\r\n", "<br>").replace('\n', "<br>");
    return "<center>" + text + "</center>";
}
