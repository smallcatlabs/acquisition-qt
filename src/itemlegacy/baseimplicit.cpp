// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "itemlegacy/rules.h"

#include <QStringList>

#include <algorithm>
#include <tuple>
#include <utility>
#include <vector>

#include "affixtable.h"
#include "gamedata.h"
#include "item.h"
#include "poe/types/item.h"

// When the game changes the implicit of a base item, the items that exist
// keep the one they dropped with: a Moonstone Ring with maximum Energy
// Shield where the base now has Cast Speed, a Vaal Rapier with +30% to
// Global Critical Strike Multiplier where the base now has +25%. So an
// implicit line the base does not have today, or one with a value outside
// the range it has today, says the item is older than the change (#838).
// The game data says what a base has today (GameData::BaseImplicitsOf), and
// a line is compared with a mod's text as an affix's is (AffixTable::Read).
//
// The comparison is only as good as the claim that an item's implicit lines
// are its base's own, so every item that claim does not hold for is left
// alone:
//
// - A corrupted item: a corruption can replace the implicit.
// - A synthesised item, whose implicits are the synthesis's.
// - An item with an implicit of the Searing Exarch or the Eater of Worlds,
//   which takes the place of the base's.
// - A line the game flags (fractured, crafted and the rest) is not among
//   the implicit lines an Item keeps.
// - A unique. Its implicit is its own design's and not always its base's
//   (String of Servitude, Starforge), and a mod of it can change the
//   implicit's value ("Implicit Modifier magnitudes are doubled"). The
//   older forms of a unique are a kind of their own (#842).
// - A line the game puts among the implicits of an item of any base
//   (AddedToAnyBase).
// - What is not gear, by the domain of its base item: a map's implicits
//   come from what was done to the map, a part for the Wickerman rolls
//   its own, and neither is in the game data.
//
// An implicit the base has today and the item lacks is not looked for.
namespace {

    // A line or a mod's text that shows a base's implicit, read.
    struct Shown
    {
        AffixTable::Reading reading;
        // The whole text of the mod it is of.
        QString mod_text;
    };

    // What an item can show of these implicits: each line of a mod's text,
    // and each run of its lines as one, since a reply sends a mod of two
    // lines as one line or as two.
    std::vector<Shown> ShownBy(const QStringList &implicits)
    {
        std::vector<Shown> shown;
        for (const QString &text : implicits) {
            const QStringList lines = text.split(u'\n');
            for (qsizetype first = 0; first < lines.size(); ++first) {
                for (qsizetype last = first; last < lines.size(); ++last) {
                    shown.push_back(
                        {AffixTable::Read(lines.mid(first, last - first + 1).join(u'\n')), text});
                }
            }
        }
        return shown;
    }

    // Whether the game puts this line among the implicits of an item
    // whatever its base: it says nothing of the base. One is known, on items
    // of more than 20% quality in a real Standard stash.
    bool AddedToAnyBase(const QString &line)
    {
        return line == QStringLiteral("Item sells for much more to vendors");
    }

    // The quality a catalyst gave the item, in percent: 20 of "Quality (Life
    // and Mana Modifiers)" with the value "+20%". The quality of a weapon or
    // an armour is named "Quality" alone and changes no mod.
    double CatalystQuality(const poe::Item &reply)
    {
        if (!reply.properties) {
            return 0;
        }
        for (const poe::ItemProperty &property : *reply.properties) {
            if (property.name.startsWith(QStringLiteral("Quality (")) && !property.values.empty()) {
                QString value = std::get<0>(property.values.front());
                return value.remove(u'+').remove(u'%').toDouble();
            }
        }
        return 0;
    }

    // Whether the numbers of an item's line are all within the ranges of a
    // mod's text of the same key. A catalyst's quality raises the values of
    // the mods it is for; which those are the game data does not say here,
    // so the quality widens every range, away from zero.
    bool Within(const AffixTable::Reading &line, const AffixTable::Reading &text, double quality)
    {
        if (line.values.size() != text.values.size()) {
            return false;
        }
        const double scale = 1 + (quality / 100);
        constexpr double slack = 1e-9;
        for (size_t i = 0; i < line.values.size(); ++i) {
            const auto [least, most] = text.values[i];
            const double low = std::min(least, least * scale);
            const double high = std::max(most, most * scale);
            const double value = line.values[i].first;
            if ((value < low - slack) || (value > high + slack)) {
                return false;
            }
        }
        return true;
    }

    // The texts as the reason quotes them: "A", "B" or "C"; a mod of two
    // lines with " / " between them.
    QString Quoted(QStringList texts)
    {
        texts.removeDuplicates();
        for (QString &text : texts) {
            text = QStringLiteral("\"%1\"").arg(text.replace(u'\n', QStringLiteral(" / ")));
        }
        if (texts.size() < 2) {
            return texts.join(QString());
        }
        const QString last = texts.takeLast();
        return texts.join(QStringLiteral(", ")) + QStringLiteral(" or ") + last;
    }

} // namespace

std::optional<QString> BaseImplicitLegacy(const LegacySubject &subject)
{
    const auto section = subject.item.text_mods().find(QStringLiteral("implicitMods"));
    if ((section == subject.item.text_mods().end()) || section->second.empty()) {
        return std::nullopt;
    }
    const poe::Item &reply = subject.reply;
    using poe::FrameType;
    const bool plain = reply.frameType
                       && ((*reply.frameType == FrameType::Normal)
                           || (*reply.frameType == FrameType::Magic)
                           || (*reply.frameType == FrameType::Rare));
    if (!plain || subject.item.corrupted() || reply.synthesised.value_or(false)
        || reply.searing.value_or(false) || reply.tangled.value_or(false)) {
        return std::nullopt;
    }
    const GameData::ItemClass item_class = subject.game_data.ClassOf(subject.item.baseType(),
                                                                     reply.frameType,
                                                                     reply.properties);
    if (item_class.domain != QStringLiteral("item")) {
        return std::nullopt;
    }
    const auto implicits = subject.game_data.BaseImplicitsOf(item_class);
    if (!implicits) {
        return std::nullopt;
    }
    const std::vector<Shown> shown = ShownBy(*implicits);
    const double quality = CatalystQuality(reply);

    for (const QString &line : section->second) {
        if (AddedToAnyBase(line)) {
            continue;
        }
        const AffixTable::Reading reading = AffixTable::Read(line);
        // The mods of the base that show this line, whatever its values.
        QStringList same_line;
        bool fits = false;
        for (const Shown &candidate : shown) {
            if (candidate.reading.key == reading.key) {
                same_line.append(candidate.mod_text);
                fits = fits || Within(reading, candidate.reading, quality);
            }
        }
        if (fits) {
            continue;
        }
        const QString now = !same_line.isEmpty()   ? Quoted(same_line)
                            : implicits->isEmpty() ? QStringLiteral("no implicit")
                                                   : Quoted(*implicits);
        return QStringLiteral("has the implicit \"%1\"; %2 now has %3")
            .arg(QString(line).replace(u'\n', QStringLiteral(" / ")), item_class.base_name, now);
    }
    return std::nullopt;
}
