// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "tradelink.h"

#include <QRegularExpression>

#include <algorithm>
#include <map>
#include <optional>
#include <string_view>

#include "filters/filterspec.h"
#include "gamedata.h"
#include "util/gunzip.h"
#include "util/json_glaze.h"

// The site's query as it writes it, cut to what is read here. The site writes
// null for a value that was emptied.
namespace trade_query {

    struct StatValue
    {
        std::optional<double> min;
        std::optional<double> max;
        std::optional<double> weight;
        std::optional<glz::raw_json> option;
    };

    struct Stat
    {
        QString id;
        std::optional<StatValue> value;
        std::optional<bool> disabled;
    };

    struct Stats
    {
        QString type;
        std::vector<Stat> filters;
        std::optional<StatValue> value;
        std::optional<bool> disabled;
    };

    struct FilterValue
    {
        std::optional<QString> option;
        std::optional<QString> input;
        std::optional<double> min;
        std::optional<double> max;
        std::optional<int> r;
        std::optional<int> g;
        std::optional<int> b;
        std::optional<int> w;

        // An emptied filter, and one left at the site's "Any".
        bool asksNothing() const
        {
            return (!option || (*option == QStringLiteral("any"))) && !input && !min && !max && !r
                   && !g && !b && !w;
        }
    };

    struct Filters
    {
        std::optional<bool> disabled;
        std::map<QString, std::optional<FilterValue>> filters;
    };

    // A name or a type that has variants. One without is a plain string.
    struct Variant
    {
        QString option;
        std::optional<QString> discriminator;
    };

    struct Query
    {
        std::optional<QString> term;
        std::optional<glz::raw_json> name;
        std::optional<glz::raw_json> type;
        std::optional<std::vector<Stats>> stats;
        std::optional<std::map<QString, std::optional<Filters>>> filters;
    };

} // namespace trade_query

namespace {

    using namespace trade_query;

    template<typename T>
    bool Parse(std::string_view json, T &value)
    {
        return !glz::read<glz::opts{.error_on_unknown_keys = false}>(value, json);
    }

    const QString UNREADABLE = QStringLiteral("The search in this link could not be read.");

    // The form builds its widgets for every stat, and a few bytes of gzip can
    // hold thousands of them.
    constexpr size_t MAX_STATS = 100;

    // Fills the search it is given from one query.
    class Reader
    {
    public:
        Reader(const FilterCatalog &catalog, const GameData &gameData, TradeSearch &search)
            : m_catalog(catalog)
            , m_game_data(gameData)
            , m_search(search)
        {
            for (const FilterSpec &spec : catalog) {
                m_search.states.push_back(MakeDefaultState(spec));
            }
        }

        // False when a name is neither of the forms the site writes.
        bool ReadName(const Query &query)
        {
            QStringList words;
            for (const auto &part : {query.name, query.type}) {
                if (!part) {
                    continue;
                }
                Variant variant;
                if (!Parse(part->str, variant.option) && !Parse(part->str, variant)) {
                    return false;
                }
                if (variant.option.isEmpty()) {
                    Note("What the link asks of an item's name or type could not be read.");
                    continue;
                }
                words.append(variant.option);
                if (variant.discriminator) {
                    Note(QString("The variant \"%1\" of \"%2\" is not told apart from the others.")
                             .arg(*variant.discriminator, variant.option));
                }
            }
            if (query.term) {
                words.append(*query.term);
            }
            // The Name filter reads an item's name and its type, in this
            // order with a space between them (Item::PrettyName).
            Set("acquisition.name", TextState{words.join(' ')});
            return true;
        }

        void ReadFilters(const std::map<QString, std::optional<Filters>> &groups)
        {
            for (const auto &[group_id, group] : groups) {
                if (!group) {
                    continue;
                }
                const auto asks = [](const auto &filter) {
                    return filter.second && !filter.second->asksNothing();
                };
                const bool off = group->disabled.value_or(false);
                // The site's group of Type and Rarity, which have no switch here.
                if (off && (group_id == "type_filters")) {
                    if (std::ranges::any_of(group->filters, asks)) {
                        Note(QString("\"%1\" is switched off in the link.").arg(group_id));
                    }
                    continue;
                }
                for (const auto &filter : group->filters) {
                    if (asks(filter)) {
                        ReadFilter(group_id, filter.first, *filter.second, off);
                    }
                }
            }
        }

        void ReadStats(const std::vector<Stats> &groups)
        {
            ModsState state{.groups = {}};
            for (const Stats &group : groups) {
                static const std::map<QString, StatGroupType> TYPES{
                    {"and", StatGroupType::And},
                    {"not", StatGroupType::Not},
                    {"if", StatGroupType::If},
                    {"count", StatGroupType::Count},
                    {"weight", StatGroupType::WeightedSum},
                    {"weight2", StatGroupType::WeightedSum},
                };
                const auto type = TYPES.find(group.type);
                if (type == TYPES.end()) {
                    Note(QString("A stat group of the type \"%1\" has no counterpart here.")
                             .arg(group.type));
                    continue;
                }
                StatGroup read{.type = type->second, .enabled = !group.disabled.value_or(false)};
                if (group.value) {
                    read.min = group.value->min;
                    read.max = group.value->max;
                }
                for (const Stat &stat : group.filters) {
                    ReadStat(stat, read.rows);
                }
                if (read.rows.empty()) {
                    continue;
                }
                const auto bounded = [](const ModRow &row) { return row.min || row.max; };
                if ((group.type == "weight") && std::ranges::any_of(read.rows, bounded)) {
                    Note("The site's \"Weighted Sum\" group is opened as a \"Weighted Sum v2\" "
                         "group, which reads the min and max of a stat differently.");
                }
                state.groups.push_back(std::move(read));
            }
            if (!state.groups.empty()) {
                Set("acquisition.stats", std::move(state));
            }
        }

    private:
        void Note(const QString &sentence) { m_search.notes.append(sentence); }

        void NoteOnce(const QString &sentence)
        {
            if (!m_search.notes.contains(sentence)) {
                Note(sentence);
            }
        }

        void Set(const QString &id, FilterState state)
        {
            const qsizetype index = m_catalog.indexOf(id);
            Q_ASSERT(index >= 0);
            m_search.states.at(static_cast<size_t>(index)) = std::move(state);
        }

        void ReadFilter(const QString &group_id,
                        const QString &filter_id,
                        const FilterValue &value,
                        bool off)
        {
            const QString id = group_id + '.' + filter_id;
            if (group_id == "trade_filters") {
                Note(QString("\"%1\" is about a listing on the site and has no meaning here.")
                         .arg(id));
                return;
            }
            const qsizetype index = m_catalog.indexOf(id);
            if (index < 0) {
                Note(QString("There is no filter here for \"%1\".").arg(id));
                return;
            }
            FilterState state = StateFor(m_catalog[index], value);
            if (!IsActive(state)) {
                Note(value.option ? QString("There is no choice here for \"%1\" of \"%2\".")
                                        .arg(*value.option, id)
                                  : QString("What \"%1\" asks could not be read.").arg(id));
                return;
            }
            Set(id, std::move(state));
            if (off) {
                m_search.groups_off.insert(m_catalog[index].group);
            }
            static const QStringList AT_MAXIMUM_QUALITY{"armour_filters.ar",
                                                        "armour_filters.ev",
                                                        "armour_filters.es",
                                                        "armour_filters.ward",
                                                        "weapon_filters.dps",
                                                        "weapon_filters.pdps"};
            if (AT_MAXIMUM_QUALITY.contains(id)) {
                NoteOnce("Armour, evasion, energy shield, ward and damage per second are compared "
                         "as the item shows them; the site compares them at maximum quality.");
            }
        }

        // What `value` asks of the filter; nothing when it is not of the
        // filter's kind.
        static FilterState StateFor(const FilterSpec &spec, const FilterValue &value)
        {
            FilterState state = MakeDefaultState(spec);
            if (auto *bounds = std::get_if<MinMaxState>(&state)) {
                *bounds = {.min = value.min, .max = value.max};
            } else if (auto *sockets = std::get_if<SocketsState>(&state)) {
                *sockets = {.r = value.r,
                            .g = value.g,
                            .b = value.b,
                            .w = value.w,
                            .min = value.min,
                            .max = value.max};
            } else if (auto *flag = std::get_if<BoolState>(&state)) {
                if ((value.option == "true") || (value.option == "false")) {
                    flag->choice = (value.option == "true");
                }
            } else if (auto *choice = std::get_if<ComboState>(&state)) {
                const auto &payload = std::get<ComboPayload>(spec.payload);
                choice->value = ChoiceFor(payload, value.option.value_or(QString()));
            }
            return state;
        }

        // The choice of the list the site's option is, or nothing.
        static QString ChoiceFor(const ComboPayload &payload, const QString &option)
        {
            if (payload.matchKind == ComboMatchKind::Rarity) {
                static const std::map<QString, QString> RARITIES{
                    {"normal", "Normal"},
                    {"magic", "Magic"},
                    {"rare", "Rare"},
                    {"unique", "Unique"},
                    {"uniquefoil", "Unique (Foil)"},
                    {"nonunique", "Any Non-Unique"},
                };
                const auto rarity = RARITIES.find(option);
                return rarity == RARITIES.end() ? QString() : rarity->second;
            }
            const auto category = std::ranges::find(TradeCategories(),
                                                    option,
                                                    &std::pair<QString, QString>::first);
            // The filter holds a category in lower case, as an item does.
            return (category != TradeCategories().end())
                           && payload.choices.contains(category->second)
                       ? category->second.toLower()
                       : QString();
        }

        void ReadStat(const Stat &stat, std::vector<ModRow> &rows)
        {
            const auto [text, mod_name] = m_game_data.TradeStatOf(stat.id);
            const QString shown = text.isEmpty()
                                      ? QString("\"%1\"").arg(stat.id)
                                      : QString("\"%1\" (%2)").arg(text.simplified(), stat.id);
            const StatValue value = stat.value.value_or(StatValue{});
            if (value.option) {
                Note(QString("The stat %1 is asked with an option, which has no counterpart here.")
                         .arg(shown));
                return;
            }
            if (mod_name.isEmpty()) {
                Note(QString("The stat %1 has no counterpart here.").arg(shown));
                return;
            }
            const ModRow read{.mod = mod_name,
                              .min = value.min,
                              .max = value.max,
                              .weight = value.weight,
                              .enabled = !stat.disabled.value_or(false)};
            // Twice in a group, one mod of an item would count twice.
            const auto same = [&read](const ModRow &row) {
                return row.enabled && read.enabled && (row.mod == read.mod);
            };
            if (std::ranges::any_of(rows, same)) {
                NoteOnce("A stat here is its total from every source, so a stat asked for from "
                         "several sources in one group is taken once, with the first one's "
                         "bounds.");
                return;
            }
            rows.push_back(read);
        }

        const FilterCatalog &m_catalog;
        const GameData &m_game_data;
        TradeSearch &m_search;
    };

    // The id at the end of a link, or why there is none.
    std::expected<QString, QString> IdOf(const QString &link)
    {
        static const QRegularExpression id(R"(^[\w-]+=*$)");
        // The site's address, then a realm (not for pc), a league and the id,
        // then "live" for the live view of the same search.
        static const QRegularExpression
            url(R"(^(?:https?://)?(?:\w+\.)?pathofexile\.com/(trade2?)/search/)"
                R"((?:(xbox|sony|poe2)/)?[^/?#]+/([^/?#]+)(?:/live)?/?(?:[?#].*)?$)",
                QRegularExpression::CaseInsensitiveOption);

        const QString text = link.trimmed();
        if (id.match(text).hasMatch()) {
            return text;
        }
        const auto match = url.match(text);
        if (!match.hasMatch()) {
            return std::unexpected("This is not a search link of the Path of Exile trade site.");
        }
        if ((match.captured(1).toLower() == "trade2") || (match.captured(2).toLower() == "poe2")) {
            return std::unexpected(
                "This is a link of the Path of Exile 2 trade site; only links of "
                "the Path of Exile 1 trade site can be opened here.");
        }
        return match.captured(3);
    }

} // namespace

std::expected<TradeSearch, QString> ReadTradeLink(const QString &link,
                                                  const FilterCatalog &catalog,
                                                  const GameData &gameData)
{
    const auto id = IdOf(link);
    if (!id) {
        return std::unexpected(id.error());
    }
    const auto decoded
        = QByteArray::fromBase64Encoding(id->toLatin1(),
                                         QByteArray::Base64UrlEncoding
                                             | QByteArray::AbortOnBase64DecodingErrors);
    if (!decoded || !(*decoded).startsWith("\x1f\x8b")) {
        return std::unexpected("This link does not hold its search. The site's older, short links "
                               "are only a name the site knew the search by.");
    }
    const auto json = Util::Gunzip(*decoded);
    if (!json) {
        return std::unexpected(UNREADABLE);
    }
    return ReadTradeQuery(*json, catalog, gameData);
}

std::expected<TradeSearch, QString> ReadTradeQuery(const QByteArray &json,
                                                   const FilterCatalog &catalog,
                                                   const GameData &gameData)
{
    Query query;
    TradeSearch search;
    Reader reader(catalog, gameData, search);
    if (!Parse({json.constData(), static_cast<size_t>(json.size())}, query)
        || !reader.ReadName(query)) {
        return std::unexpected(UNREADABLE);
    }
    if (query.filters) {
        reader.ReadFilters(*query.filters);
    }
    if (query.stats) {
        size_t count = 0;
        for (const trade_query::Stats &group : *query.stats) {
            count += group.filters.size();
        }
        if (count > MAX_STATS) {
            return std::unexpected(
                QString("The search in this link has more than %1 stats.").arg(MAX_STATS));
        }
        reader.ReadStats(*query.stats);
    }
    return search;
}

const std::vector<std::pair<QString, QString>> &TradeCategories()
{
    // From search/repoe/data/class-to-trade-category.csv of
    // smallcatlabs/acquisition: the rows whose category is that of one class
    // name only, and the application's own Captured Beasts. A category that
    // groups others ("weapon.onesword") or takes in several classes ("flask")
    // is left out. The site keeps cluster jewels out of "jewel.base" and
    // awakened gems out of "gem.supportgem"; the class has them.
    static const std::vector<std::pair<QString, QString>> categories{
        {"weapon.bow", "Bows"},
        {"weapon.claw", "Claws"},
        {"weapon.basedagger", "Daggers"},
        {"weapon.runedagger", "Rune Daggers"},
        {"weapon.oneaxe", "One Hand Axes"},
        {"weapon.basesword", "One Hand Swords"},
        {"weapon.rapier", "Thrusting One Hand Swords"},
        {"weapon.basemace", "One Hand Maces"},
        {"weapon.sceptre", "Sceptres"},
        {"weapon.basestaff", "Staves"},
        {"weapon.warstaff", "Warstaves"},
        {"weapon.twoaxe", "Two Hand Axes"},
        {"weapon.twomace", "Two Hand Maces"},
        {"weapon.twosword", "Two Hand Swords"},
        {"weapon.wand", "Wands"},
        {"weapon.rod", "Fishing Rods"},
        {"armour.chest", "Body Armours"},
        {"armour.boots", "Boots"},
        {"armour.gloves", "Gloves"},
        {"armour.helmet", "Helmets"},
        {"armour.shield", "Shields"},
        {"armour.quiver", "Quivers"},
        {"accessory.amulet", "Amulets"},
        {"accessory.belt", "Belts"},
        {"accessory.ring", "Rings"},
        {"accessory.trinket", "Trinkets"},
        {"gem.activegem", "Skill Gems"},
        {"gem.supportgem", "Support Gems"},
        {"jewel.base", "Jewels"},
        {"jewel.abyss", "Abyss Jewels"},
        {"map.breachstone", "Breachstones"},
        {"leaguestone", "Leaguestones"},
        {"memoryline", "Memories"},
        {"card", "Divination Cards"},
        {"heistequipment.heistweapon", "Heist Gear"},
        {"heistequipment.heisttool", "Heist Tools"},
        {"heistequipment.heistutility", "Heist Cloaks"},
        {"heistequipment.heistreward", "Heist Brooches"},
        {"heistmission.contract", "Contracts"},
        {"heistmission.blueprint", "Blueprints"},
        {"logbook", "Expedition Logbooks"},
        {"sanctum.research", "Sanctum Research"},
        {"tincture", "Tinctures"},
        {"corpse", "Corpses"},
        {"idol", "Idols"},
        {"wombgift", "Wombgifts"},
        {"enshrouded", "Enshrouded Items"},
        {"chart", "Chart"},
        {"currency.piece", "Pieces"},
        {"currency.incubator", "Incubators"},
        {"currency.heistobjective", "Heist Targets"},
        {"monster.beast", "Captured Beasts"},
    };
    return categories;
}
