// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "filters/filtermatchers.h"

#include <algorithm>
#include <cmath>

#include <QStringList>
#include <QtGlobal>

#include <optional>
#include <type_traits>

#include "filters/itemcategories.h"
#include "item.h"
#include "itemlegacy/itemlegacy.h"
#include "poe/types/frametype.h"

bool MatchesAltart(const Item &item)
{
    static const QStringList altart = {
        // season 1
        "RedBeak2.png",
        "Wanderlust2.png",
        "Ring2b.png",
        "Goldrim2.png",
        "FaceBreaker2.png",
        "Atzirismirror2.png",
        // season 2
        "KaruiWardAlt.png",
        "ShiverstingAlt.png",
        "QuillRainAlt.png",
        "OnyxAmuletAlt.png",
        "DeathsharpAlt.png",
        "CarnageHeartAlt.png",
        "TabulaRasaAlt.png",
        "andvariusAlt.png",
        "AstramentisAlt.png",
        // season 3
        "BlackheartAlt.png",
        "SinTrekAlt.png",
        "ShavronnesPaceAlt.png",
        "Belt3Alt.png",
        "EyeofChayulaAlt.png",
        "SundanceAlt.png",
        "ReapersPursuitAlt.png",
        "WindscreamAlt.png",
        "RainbowStrideAlt.png",
        "TarynsShiverAlt.png",
        // season 4
        "BrightbeakAlt.png",
        "RubyRingAlt.png",
        "TheSearingTouchAlt.png",
        "CloakofFlameAlt.png",
        "AtzirisFoibleAlt.png",
        "DivinariusAlt.png",
        "HrimnorsResolveAlt.png",
        "CarcassJackAlt.png",
        "TheIgnomonAlt.png",
        "HeatShiverAlt.png",
        // season 5
        "KaomsSignAlt.png",
        "StormcloudAlt.png",
        "FairgravesTricorneAlt.png",
        "MoonstoneRingAlt.png",
        "GiftsfromAboveAlt.png",
        "LeHeupofAllAlt.png",
        "QueensDecreeAlt.png",
        "PerandusSignetAlt.png",
        "AuxiumAlt.png",
        "dGlsbGF0ZUFsdCI7czoy",
        // season 6
        "PerandusBlazonAlt.png",
        "AurumvoraxAlt.png",
        "GoldwyrmAlt.png",
        "AmethystAlt.png",
        "DeathRushAlt.png",
        "RingUnique1.png",
        "MeginordsGirdleAlt.png",
        "SidhebreathAlt.png",
        "MingsHeartAlt.png",
        "VoidBatteryAlt.png",
        // season 7
        "Empty-Socket2.png",
        "PrismaticEclipseAlt.png",
        "ThiefsTorment2.png",
        "Amulet5Unique2.png",
        "FurryheadofstarkonjaAlt.png",
        "Headhunter2.png",
        "Belt6Unique2.png",
        "BlackgleamAlt.png",
        "ThousandribbonsAlt.png",
        "IjtzOjI6InNwIjtkOjAu",
        // season 8
        "TheThreeDragonsAlt.png",
        "ImmortalFleshAlt.png",
        "DreamFragmentsAlt2.png",
        "BereksGripAlt.png",
        "SaffellsFrameAlt.png",
        "BereksRespiteAlt.png",
        "LifesprigAlt.png",
        "PillaroftheCagedGodAlt.png",
        "BereksPassAlt.png",
        "PrismaticRingAlt.png",
        // season 9
        "Fencoil.png",
        "TopazRing.png",
        "Cherufe2.png",
        "cy9CbG9ja0ZsYXNrMiI7",
        "BringerOfRain.png",
        "AgateAmuletUnique2.png",
        // season 10
        "StoneofLazhwarAlt.png",
        "SapphireRingAlt.png",
        "CybilsClawAlt.png",
        "DoedresDamningAlt.png",
        "AlphasHowlAlt.png",
        "dCI7czoyOiJzcCI7ZDow",
        // season 11
        "MalachaisArtificeAlt.png",
        "MokousEmbraceAlt.png",
        "RusticSashAlt2.png",
        "MaligarosVirtuosityAlt.png",
        "BinosKitchenKnifeAlt.png",
        "WarpedTimepieceAlt.png",
        // emberwake season
        "UngilsHarmonyAlt.png",
        "LightningColdTwoStoneRingAlt.png",
        "EdgeOfMadnessAlt.png",
        "RashkaldorsPatienceAlt.png",
        "RathpithGlobeAlt.png",
        "EmberwakeAlt.png",
        // bloodgrip season
        "GoreFrenzyAlt.png",
        "BloodGloves.png",
        "BloodAmuletALT.png",
        "TheBloodThornALT.png",
        "BloodJewel.png",
        "BloodRIng.png",
        // soulthirst season
        "ThePrincessAlt.png",
        "EclipseStaff.png",
        "Perandus.png",
        "SoultakerAlt.png",
        "SoulthirstALT.png",
        "bHQiO3M6Mjoic3AiO2Q6",
        // winterheart season
        "AsphyxiasWrathRaceAlt.png",
        "SapphireRingRaceAlt.png",
        "TheWhisperingIceRaceAlt.png",
        "DyadianDawnRaceAlt.png",
        "CallOfTheBrotherhoodRaceAlt.png",
        "WinterHeart.png",
    };

    for (const auto &needle : altart) {
        if (item.icon().contains(needle)) {
            return true;
        }
    }
    return false;
}

QString RarityOf(const Item &item)
{
    const QStringList &choices = RarityChoices();
    const auto frame = item.frameType();
    if (!frame) {
        return QString();
    }
    switch (*frame) {
    case poe::FrameType::Normal:
        return choices[1];
    case poe::FrameType::Magic:
        return choices[2];
    case poe::FrameType::Rare:
        return choices[3];
    case poe::FrameType::Unique:
        return choices[4];
    case poe::FrameType::Foil:
    case poe::FrameType::SupporterFoil:
        return choices[5];
    default:
        return QString();
    }
}

QString CategoryOf(const Item &item, const FilterCatalog &catalog)
{
    const QString &category = item.category();
    if (category.isEmpty()) {
        return category;
    }
    for (const FilterSpec &spec : catalog) {
        const auto *payload = std::get_if<ComboPayload>(&spec.payload);
        if (!payload || (payload->matchKind != ComboMatchKind::CategoryContains)) {
            continue;
        }
        for (const QString &choice : payload->choices) {
            if (choice.compare(category, Qt::CaseInsensitive) == 0) {
                return choice;
            }
        }
    }
    return category;
}

bool matches(const Item &item, const TextState &state, const TextPayload &payload)
{
    return payload.value(item).toLower().contains(state.query.toLower());
}
bool matches(const Item &item, const ComboState &state, const ComboPayload &payload)
{
    if (state.value.isEmpty()) {
        return true;
    }

    switch (payload.matchKind) {
    case ComboMatchKind::CategoryContains: {
        // A category chosen from the list matches that category only, so
        // "Jewels" does not also return "Abyss Jewels". The box is editable;
        // text that is not a listed choice still matches by substring. A set
        // of categories matches each of them.
        const QString &category = item.category();
        if (const auto *classes = ClassesOfSet(state.value)) {
            return classes->contains(category);
        }
        if (category == state.value) {
            return true;
        }
        if (!category.contains(state.value)) {
            return false;
        }
        // Substring but not equal: only reached for items in a longer
        // category, so the choice list is consulted rarely.
        return !payload.choices.contains(state.value, Qt::CaseInsensitive);
    }
    case ComboMatchKind::Rarity: {
        // The item's own rarity, or the choice for the three rarities that
        // are not unique.
        const QStringList &choices = RarityChoices();
        const QString rarity = RarityOf(item);
        if (rarity.isEmpty()) {
            return false;
        }
        return (state.value == rarity)
               || ((state.value == choices[6]) && (choices.indexOf(rarity) <= 3));
    }
    case ComboMatchKind::Legacy: {
        const auto &legacy = item.legacy();
        if (state.value == kAnyLegacyChoice) {
            return !legacy.empty();
        }
        // Text that names no kind, as a search stored by a later version
        // can hold, finds nothing.
        return std::ranges::any_of(legacy, [&state](const ItemLegacy &entry) {
            return LegacyKindName(entry.kind) == state.value;
        });
    }
    }

    Q_ASSERT(false);
    return false;
}
namespace {

    bool Within(double value, const std::optional<double> &min, const std::optional<double> &max)
    {
        return (!min || value >= *min) && (!max || value <= *max);
    }

    // Whether these sockets, `count` of them in all, are what is asked for.
    // Each colour counts its own sockets, as on the trade site: a white one
    // is no red, green or blue one. An abyss or a resonator socket is in the
    // count and has no colour.
    bool SocketsMatch(const SocketsState &state, const ItemSocketGroup &sockets, int count)
    {
        return Within(count, state.min, state.max) && (sockets.r >= state.r.value_or(0))
               && (sockets.g >= state.g.value_or(0)) && (sockets.b >= state.b.value_or(0))
               && (sockets.w >= state.w.value_or(0));
    }

} // namespace

bool matches(const Item &item, const MinMaxState &state, const MinMaxPayload &payload)
{
    if (!payload.present(item)) {
        return payload.absent ? Within(*payload.absent, state.min, state.max)
                              : (!state.min.has_value() && !state.max.has_value());
    }
    return Within(payload.value(item), state.min, state.max);
}
bool matches(const Item &item, const SocketsState &state, const SocketsPayload &payload)
{
    if (!state.isActive()) {
        return true;
    }
    if (payload.scope == SocketsScope::Item) {
        return SocketsMatch(state, item.sockets(), item.sockets_cnt());
    }
    // Linked sockets are sent one after the other under one group number.
    // Item::socket_groups() has only the colours, not how many sockets there
    // are, and an empty group before the first.
    const auto &sockets = item.text_sockets();
    for (auto first = sockets.begin(); first != sockets.end();) {
        const auto last = std::find_if(first, sockets.end(), [&](const ItemSocket &socket) {
            return socket.group != first->group;
        });
        const auto count = [&](SocketKind kind) {
            return static_cast<int>(std::count_if(first, last, [&](const ItemSocket &socket) {
                return socket.kind == kind;
            }));
        };
        const ItemSocketGroup group{count(SocketKind::Red),
                                    count(SocketKind::Green),
                                    count(SocketKind::Blue),
                                    count(SocketKind::White)};
        if (SocketsMatch(state, group, static_cast<int>(last - first))) {
            return true;
        }
        first = last;
    }
    return false;
}
bool matches(const Item &item, const BoolState &state, const BoolPayload &payload)
{
    return !state.choice.has_value() || payload.predicate(item) == *state.choice;
}
namespace {

    bool MatchesGroup(const ModTable &stats, const StatGroup &group)
    {
        if (!group.takesPart()) {
            return true;
        }
        int rows = 0;    // that take part
        int absent = 0;  // of those, the ones whose stat the item lacks
        int matched = 0; // and the ones that match
        double sum = 0;
        for (const ModRow &row : group.rows) {
            if (!row.takesPart()) {
                continue;
            }
            ++rows;
            const auto stat = stats.find(row.mod);
            if (stat == stats.end()) {
                ++absent;
            } else if (Within(stat->second, row.min, row.max)) {
                ++matched;
                sum += stat->second * row.weight.value_or(1);
            }
        }

        switch (group.type) {
        case StatGroupType::And:
            return matched == rows;
        case StatGroupType::Not:
            return matched == 0;
        case StatGroupType::If:
            return matched + absent == rows;
        case StatGroupType::Count:
            return Within(matched, group.min, group.max);
        case StatGroupType::WeightedSum:
            // To six decimals: in binary, 12 * 0.1 is a hair more than 1.2.
            return Within(std::round(sum * 1e6) / 1e6, group.min, group.max);
        }

        Q_ASSERT(false);
        return false;
    }

} // namespace

bool matches(const Item &item, const ModsState &state, const ModsPayload &)
{
    return std::ranges::all_of(state.groups, [&item](const StatGroup &group) {
        return MatchesGroup(item.mod_table(), group);
    });
}

bool MatchesFilter(const Item &item, const FilterSpec &spec, const FilterState &state)
{
    return std::visit(
        [&item, &state](const auto &payload) {
            using Payload = std::decay_t<decltype(payload)>;
            using State = std::conditional_t<
                std::is_same_v<Payload, TextPayload>,
                TextState,
                std::conditional_t<
                    std::is_same_v<Payload, ComboPayload>,
                    ComboState,
                    std::conditional_t<
                        std::is_same_v<Payload, MinMaxPayload>,
                        MinMaxState,
                        std::conditional_t<std::is_same_v<Payload, SocketsPayload>,
                                           SocketsState,
                                           std::conditional_t<std::is_same_v<Payload, BoolPayload>,
                                                              BoolState,
                                                              ModsState>>>>>;
            const auto *typedState = std::get_if<State>(&state);
            Q_ASSERT(typedState);
            return typedState ? matches(item, *typedState, payload) : false;
        },
        spec.payload);
}
