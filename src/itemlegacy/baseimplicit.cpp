// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "itemlegacy/baseimplicit.h"

#include <QStringList>

#include <algorithm>
#include <utility>
#include <vector>

#include "affixtable.h"
#include "gamedata.h"
#include "item.h"
#include "itemlegacy/catalyst.h"
#include "itemlegacy/rules.h"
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
//   older forms of a unique are a kind of their own (#842), which asks here
//   for the uniques whose implicit is their base's (uniquevariant.cpp).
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

std::optional<BaseImplicits> BaseImplicitsToday(const LegacySubject &subject)
{
    const auto section = subject.item.text_mods().find(QStringLiteral("implicitMods"));
    if ((section == subject.item.text_mods().end()) || section->second.empty()) {
        return std::nullopt;
    }
    const poe::Item &reply = subject.reply;
    if (subject.item.corrupted() || reply.synthesised.value_or(false)
        || reply.searing.value_or(false) || reply.tangled.value_or(false)) {
        return std::nullopt;
    }
    GameData::ItemClass item_class = subject.game_data.ClassOf(subject.item.baseType(),
                                                               reply.frameType,
                                                               reply.properties);
    if (item_class.domain != QStringLiteral("item")) {
        return std::nullopt;
    }
    auto texts = subject.game_data.BaseImplicitsOf(item_class);
    if (!texts) {
        return std::nullopt;
    }
    return BaseImplicits{std::move(item_class), std::move(*texts)};
}

bool IsImplicitOf(const BaseImplicits &base, const QString &line)
{
    // Path of Building does not always write a word's case as the game does.
    const AffixTable::Reading reading = AffixTable::Read(line);
    return std::ranges::any_of(ShownBy(base.texts), [&](const Shown &shown) {
        return (shown.reading.key.compare(reading.key, Qt::CaseInsensitive) == 0)
               && (shown.reading.values == reading.values);
    });
}

std::optional<QString> OldBaseImplicit(const LegacySubject &subject, const BaseImplicits &base)
{
    const auto section = subject.item.text_mods().find(QStringLiteral("implicitMods"));
    if (section == subject.item.text_mods().end()) {
        return std::nullopt;
    }
    const std::vector<Shown> shown = ShownBy(base.texts);
    const double quality = CatalystQuality(subject.reply);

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
                            : base.texts.isEmpty() ? QStringLiteral("no implicit")
                                                   : Quoted(base.texts);
        return QStringLiteral("has the implicit \"%1\"; %2 now has %3")
            .arg(QString(line).replace(u'\n', QStringLiteral(" / ")),
                 base.item_class.base_name,
                 now);
    }
    return std::nullopt;
}

std::optional<QString> BaseImplicitLegacy(const LegacySubject &subject)
{
    using poe::FrameType;
    const auto frame = subject.reply.frameType;
    const bool plain = frame
                       && ((*frame == FrameType::Normal) || (*frame == FrameType::Magic)
                           || (*frame == FrameType::Rare));
    if (!plain) {
        return std::nullopt;
    }
    const auto base = BaseImplicitsToday(subject);
    return base ? OldBaseImplicit(subject, *base) : std::nullopt;
}
