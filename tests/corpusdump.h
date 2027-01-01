// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

// What the application makes of the real replies in tests/fixtures/payloads
// (#246), written out as text: each item as the application builds it, its
// tooltip, its Path of Building text and the forum shop that lists it, and
// with each of them what the application logged at warning or above while
// it did that (#560).
// tst_golden compares this with the files in tests/fixtures/payloads-golden;
// corpus_gamedata uses it to show that the game data excerpt in
// tests/fixtures/payloads-repoe gives the same result as the whole game data.
// Both do the same for the Path of Exile 2 characters in
// tests/fixtures/scenes, with poe2-golden and poe2-repoe (#644).
//
// Everything here is ordered and formatted the same on every platform:
// unordered tables are sorted and numbers are written with ten significant
// digits. What a reply becomes depends on the reply and the game data
// alone, not on what the process read before it.

#include <QByteArray>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QString>
#include <QStringList>
#include <QTimeZone>

#include <algorithm>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <utility>
#include <vector>

#include "buyout.h"
#include "buyoutmanager.h"
#include "currency.h"
#include "filters/filtermatchers.h"
#include "filters/filterspec.h"
#include "filters/filterstate.h"
#include "gamedata.h"
#include "item.h"
#include "itemlocation.h"
#include "itemsfromwire.h"
#include "legacyreference.h"
#include "logcapture.h"
#include "modlist.h"
#include "modtable.h"
#include "poe/realm.h"
#include "poe/types/character.h"
#include "poe/types/stashtab.h"
#include "propertymaps.h"
#include "pseudomods.h"
#include "shoprender.h"
#include "ui/itemtooltiptext.h"
#include "util/json_readers.h"

namespace corpus {

    // The league the forum shop is rendered for. The payload files do not say
    // which league they came from, and nothing else here reads it.
    inline constexpr const char *kLeague = "Corpus";

    // The realm of a reply file, whose name says it first when it is `poe2`
    // (tests/fixtures/scenes/README.md).
    inline QString realmOf(const QString &file_name)
    {
        return file_name.startsWith("poe2-") ? "poe2" : "pc";
    }

    inline bool isCharacter(const QString &file_name)
    {
        return file_name.startsWith("character-") || file_name.startsWith("poe2-character-");
    }

    // The reply files of one game. No Path of Exile 2 stash has been seen.
    inline QStringList payloadFiles(const QDir &dir, poe::Game game = poe::Game::PathOfExile1)
    {
        const QStringList names = (game == poe::Game::PathOfExile2)
                                      ? QStringList{"poe2-character-*.json"}
                                      : QStringList{"stash-*.json", "character-*.json"};
        return dir.entryList(names, QDir::Files, QDir::Name);
    }

    // The files of a directory whose every file is one item
    // (tests/fixtures/items), and the reply that holds the item of one alone.
    inline QStringList itemFiles(const QDir &dir)
    {
        return dir.entryList({"*.json"}, QDir::Files, QDir::Name);
    }
    inline QByteArray itemReply(const QByteArray &item)
    {
        return R"({"id":"0000000000","name":"One item","type":"PremiumStash","index":0,)"
               R"("metadata":{"colour":"7c5436"},"items":[)"
               + item + "]}";
    }

    inline QByteArray readFile(const QString &path)
    {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) {
            qFatal("cannot read %s", qPrintable(path));
        }
        return file.readAll();
    }

    // The stat translation files of a game's export, as RePoE::sourceOf has
    // them.
    inline QStringList translationFiles(poe::Game game)
    {
        if (game == poe::Game::PathOfExile2) {
            return {"stat_translations/stat_descriptions.min.json"};
        }
        return {"stat_translations.min.json", "stat_translations/necropolis.min.json"};
    }

    // The game data in `dir`, which is laid out like the application's own
    // directory for that game, read the way RePoE::build reads it: every
    // file must be there. The legacy reference dataset (#840) is in no
    // directory: the application carries it for Path of Exile 1 and for no
    // other game (RePoE::sourceOf), and it is read here from where the
    // application reads it.
    //
    // tests/fixtures/repoe is the one directory that is not laid out so. Its
    // entries are cut by hand, its files are named without the ".min"
    // (base_items.json), and it has the main stat translation file only. A
    // directory without base_items.min.json is read as that one.
    inline std::shared_ptr<const GameData> loadGameData(const QDir &dir,
                                                        poe::Game game = poe::Game::PathOfExile1)
    {
        const bool by_hand = !dir.exists("base_items.min.json");
        const auto file = [&dir, by_hand](QString name) {
            return readFile(dir.filePath(by_hand ? name.replace(".min.json", ".json") : name));
        };
        std::vector<QByteArray> translations;
        for (const QString &name : translationFiles(game)) {
            if (!by_hand || translations.empty()) {
                translations.push_back(file(name));
            }
        }
        return GameData::build({
            // The item classes are the whole file there too, under its name.
            .item_classes = readFile(dir.filePath("item_classes.min.json")),
            .base_items = file("base_items.min.json"),
            .stat_translations = std::move(translations),
            .mods = file("mods.min.json"),
            .legacy_reference = (game == poe::Game::PathOfExile1)
                                    ? readFile(LegacyReference::bundledPath())
                                    : QByteArray(),
        });
    }

    inline QString number(double value)
    {
        return QString::number(value, 'g', 10);
    }

    // A text that may hold line breaks, on one line. The game ends a line
    // inside a mod with "\r\n".
    inline QString oneLine(QString text)
    {
        return text.replace('\r', "\\r").replace('\n', "\\n");
    }

    inline QString influenceName(Item::INFLUENCE_TYPES type)
    {
        switch (type) {
        case Item::NONE:
            return "none";
        case Item::SHAPER:
            return "shaper";
        case Item::ELDER:
            return "elder";
        case Item::CRUSADER:
            return "crusader";
        case Item::REDEEMER:
            return "redeemer";
        case Item::HUNTER:
            return "hunter";
        case Item::WARLORD:
            return "warlord";
        case Item::SYNTHESISED:
            return "synthesised";
        case Item::FRACTURED:
            return "fractured";
        case Item::SEARING_EXARCH:
            return "searing exarch";
        case Item::EATER_OF_WORLDS:
            return "eater of worlds";
        }
        return "?";
    }

    inline QChar socketLetter(SocketKind kind)
    {
        switch (kind) {
        case SocketKind::Red:
            return 'R';
        case SocketKind::Green:
            return 'G';
        case SocketKind::Blue:
            return 'B';
        case SocketKind::White:
            return 'W';
        case SocketKind::Abyss:
            return 'A';
        case SocketKind::Resonator:
            return 'D';
        case SocketKind::Unknown:
            return '?';
        }
        return '?';
    }

    // Whether the forum shop can list a realm's items: it reads the website's
    // stash index.
    inline bool hasForumShop(const QString &realm)
    {
        return poe::realmServes(realm, poe::RealmService::LegacyStashIndex);
    }

    // The forum code that links this item in a shop.
    inline QString forumCode(const Item &item)
    {
        return item.location().getForumCode(item.location().realm(), kLeague, 0);
    }

    // The number of the item's frame as the API sent it, or -1 when it sent
    // none.
    inline int frameNumber(const Item &item)
    {
        const auto frame = item.frameType();
        return frame ? static_cast<int>(*frame) : -1;
    }

    // One item, as the application built it.
    inline QStringList dumpItem(const Item &item)
    {
        QStringList out;
        out << "=== " + oneLine(item.prettyName());
        out << "id: " + item.id();
        out << "location: " + item.location().getHeader()
                   + (item.location().socketed() ? " (socketed)" : "");
        if (hasForumShop(item.location().realm())) {
            out << "forum code: " + forumCode(item);
        }
        out << QString("frame type %1, category '%2', item level %3, %4x%5, count %6")
                   .arg(frameNumber(item))
                   .arg(item.category())
                   .arg(item.ilvl())
                   .arg(item.w())
                   .arg(item.h())
                   .arg(item.count());

        QStringList flags;
        const auto flag = [&flags](bool set, const char *name) {
            if (set) {
                flags << name;
            }
        };
        flag(item.identified(), "identified");
        flag(item.corrupted(), "corrupted");
        flag(item.crafted(), "crafted");
        flag(item.enchanted(), "enchanted");
        flag(item.fractured(), "fractured");
        flag(item.split(), "split");
        flag(item.synthesized(), "synthesized");
        flag(item.mutated(), "mutated");
        flag(item.wearable(), "path of building item");
        out << "flags: " + flags.join(", ");

        if (item.hasInfluence()) {
            out << "influence: " + influenceName(item.influenceLeft()) + ", "
                       + influenceName(item.influenceRight());
        }
        if (!item.note().isEmpty()) {
            out << "note: " + oneLine(item.note())
                       + (item.hasNotePrice() ? " => " + item.notePrice().asText() : " => no price");
        }

        if (!item.textSockets().empty()) {
            QString sockets;
            for (size_t i = 0; i < item.textSockets().size(); ++i) {
                const ItemSocket &socket = item.textSockets()[i];
                if (i > 0) {
                    sockets += (socket.group == item.textSockets()[i - 1].group) ? "-" : " ";
                }
                sockets += socketLetter(socket.kind);
            }
            const ItemSocketGroup &all = item.sockets();
            out << QString("sockets: %1 (%2 sockets, %3 linked; r%4 g%5 b%6 w%7)")
                       .arg(sockets)
                       .arg(item.socketCount())
                       .arg(item.linkCount())
                       .arg(all.r)
                       .arg(all.g)
                       .arg(all.b)
                       .arg(all.w);
        }

        const auto properties = propertyTextsOf(item);
        const auto numbers = propertyNumbersOf(item);
        if (!properties.empty()) {
            out << "properties:";
            for (const auto &[name, value] : properties) {
                const auto numeric = numbers.find(name);
                out << "  " + oneLine(name) + " = " + oneLine(value)
                           + (numeric != numbers.end() ? " (number " + number(numeric->second) + ")"
                                                       : QString());
            }
        }
        // A number stored under a name that is not a property of its own: a
        // map's tier, a catalyst's quality counted as Quality.
        for (const auto &[name, value] : numbers) {
            if (!properties.contains(name)) {
                out << "number without a property: " + oneLine(name) + " = " + number(value);
            }
        }
        if (item.elementalDamage(0)) {
            QStringList parts;
            for (size_t n = 0; const ItemPropertyValue *damage = item.elementalDamage(n); ++n) {
                parts << QString("%1 (type %2)").arg(damage->str).arg(damage->type);
            }
            out << "elemental damage: " + parts.join(", ");
        }
        if (item.dps() != 0.0) {
            out << QString("dps: %1 (physical %2, elemental %3, chaos %4)")
                       .arg(number(item.dps()),
                            number(item.pDPS()),
                            number(item.eDPS()),
                            number(item.cDPS()));
        }
        if (const auto requirements = requirementsOf(item); !requirements.empty()) {
            QStringList parts;
            for (const auto &[name, value] : requirements) {
                parts << QString("%1 %2").arg(name).arg(value);
            }
            out << "requirements: " + parts.join(", ");
        }

        if (const ModTable table = modTableOf(item); !table.empty()) {
            out << "mod table:";
            const std::map<QString, double> sorted(table.begin(), table.end());
            for (const auto &[name, value] : sorted) {
                out << "  " + oneLine(name) + " = " + number(value);
            }
        }

        if (item.wearable()) {
            out << "path of building:";
            for (const QString &line : item.gameText().split('\n')) {
                out << "  " + oneLine(line);
            }
        }

        // The tooltip's text, one line for each line break it asks for.
        QString tooltip = oneLine(generateItemInfo(item, QString(), false));
        tooltip.replace("<br>", "<br>\n");
        tooltip.replace("<hr>", "<hr>\n");
        out << "tooltip:";
        for (const QString &line : tooltip.split('\n')) {
            out << "  " + line;
        }

        return out;
    }

    // A choice of a list as the search form hands it to the matcher: a
    // category in lower case, which is how an item has its own (SearchForm's
    // list, saveTo).
    inline ComboState chosen(const ComboPayload &list, const QString &choice)
    {
        const bool lower = (list.matchKind == ComboMatchKind::CategoryContains);
        return ComboState{lower ? choice.toLower() : choice};
    }

    // The choices of a list that find the item, each asked as the form asks
    // it: what a list filter reads of an item.
    inline QStringList choicesThatFind(const Item &item, const ComboPayload &list)
    {
        QStringList found;
        for (const QString &choice : list.choices) {
            if ((choice != list.anySentinel) && matches(item, chosen(list, choice), list)) {
                found << choice;
            }
        }
        return found;
    }

    // What every search filter reads from one item (`catalog` is the
    // application's own, buildFilterCatalog), so that a filter and the real
    // items cannot come to disagree unseen about a name: the requirements
    // arrive in two spellings and the filter read one (#263); a blighted map
    // has its tier in its name and the filter read the property (#669).
    //
    // Only what a filter finds is written, each filter by its id:
    //   - a text filter: the text it searches;
    //   - a list filter: the choices of its list that find the item, each
    //     asked as the form asks it;
    //   - a number filter: the number, when the item has one for it. Those
    //     that read 0 share one line, "0:". A filter not written has nothing
    //     to compare, and an active bound of it never finds the item (#776);
    //   - a flag: on the line "yes:" when the item has it;
    //   - a socket filter: the most it can ask and still find the item, in
    //     all and of each colour, asked of the matcher itself.
    // The Mods filter reads the mod table, which dumpItem writes whole.
    inline QStringList dumpFilters(const Item &item, const FilterCatalog &catalog)
    {
        QStringList out;
        QStringList zero;
        QStringList yes;
        for (const FilterSpec &spec : catalog) {
            if (const auto *text = std::get_if<TextPayload>(&spec.payload)) {
                out << "  " + spec.id + " = " + oneLine(text->value(item));
            } else if (const auto *list = std::get_if<ComboPayload>(&spec.payload)) {
                const QStringList found = choicesThatFind(item, *list);
                if (!found.isEmpty()) {
                    out << "  " + spec.id + ": " + found.join("; ");
                }
            } else if (const auto *bounds = std::get_if<MinMaxPayload>(&spec.payload)) {
                // An item without the number is compared as what the filter
                // counts it as (MinMaxPayload::absent), or not at all.
                const bool present = bounds->present(item);
                if (!present && !bounds->absent) {
                    continue;
                }
                const double value = present ? bounds->value(item) : *bounds->absent;
                if (value == 0.0) {
                    zero << spec.id;
                } else {
                    out << "  " + spec.id + " = " + number(value);
                }
            } else if (const auto *flag = std::get_if<BoolPayload>(&spec.payload)) {
                if (flag->predicate(item)) {
                    yes << spec.id;
                }
            } else if (const auto *sockets = std::get_if<SocketsPayload>(&spec.payload)) {
                // The largest number for which `asking` it still finds the
                // item.
                const auto most = [&item, sockets](const auto &asking) {
                    int found = 0;
                    while ((found < 99) && matches(item, asking(found + 1), *sockets)) {
                        ++found;
                    }
                    return found;
                };
                const int all = most([](int n) { return SocketsState{.min = n}; });
                if (all > 0) {
                    out << QString("  %1: %2 (r%3 g%4 b%5 w%6)")
                               .arg(spec.id)
                               .arg(all)
                               .arg(most([](int n) { return SocketsState{.r = n}; }))
                               .arg(most([](int n) { return SocketsState{.g = n}; }))
                               .arg(most([](int n) { return SocketsState{.b = n}; }))
                               .arg(most([](int n) { return SocketsState{.w = n}; }));
                }
            }
        }
        if (!zero.isEmpty()) {
            out << "  0: " + zero.join(", ");
        }
        if (!yes.isEmpty()) {
            out << "  yes: " + yes.join(", ");
        }
        return QStringList{"filters:"} + out;
    }

    // The forum shop that lists every item of a payload at one price, with
    // a line break before each item's link.
    inline QStringList dumpShop(const Items &items)
    {
        ShopRenderInput input;
        input.shop_template = kShopTemplateItems;
        input.realm = "pc";
        input.league = kLeague;
        const Buyout chaos(1.0,
                           Buyout::BUYOUT_TYPE_BUYOUT,
                           Currency::CURRENCY_CHAOS_ORB,
                           QDateTime::fromSecsSinceEpoch(1, QTimeZone::UTC));
        const PostablePrice price
            = EffectivePrice{.buyout = chaos, .source = PriceSource::ManualItem}.postable().value();
        for (const auto &item : items) {
            input.items.push_back({item->prettyName(), item->location(), price, item->id()});
            input.tab_index[item->location().id()] = 0;
        }
        const RenderedShop shop = renderShop(input);

        QStringList out;
        out << QString("=== forum shop with every item at ~b/o 1 chaos: %1 page(s), %2 unlinked")
                   .arg(shop.pages.size())
                   .arg(shop.unlinked.size());
        for (QString page : shop.pages) {
            page.replace("[linkItem", "\n  [linkItem");
            out << page.split('\n');
        }
        return out;
    }

    // What writes the forum shop's part of a reply's dump: dumpShop. The
    // shop's rendering has no log site that dumpShop's input reaches, so a
    // test of where a line logged there goes gives a shop of its own.
    using ShopDump = std::function<QStringList(const Items &)>;

    // What the application logged at warning or above from the moment a
    // reply's items began to be built until its dump was written, each line
    // as "[warning] its text", by what was being done when it was logged.
    struct ReplyLog
    {
        // While each item was built, and while each was written out: a list
        // for each item, in the items' order.
        std::vector<QStringList> built;
        std::vector<QStringList> written;
        // While the items were built, about none of them.
        QStringList no_item;
        // While the forum shop was rendered.
        QStringList shop;
    };

    // What the application makes of one reply.
    struct Reply
    {
        // Its items, by the walk the cache load and a refresh share. A
        // stash's items are placed in that stash, also where the
        // application would show them under a parent tab.
        Items items;
        ReplyLog logged;
        // The items and, for a realm that has one, the forum shop that lists
        // them, written out, each followed by what was logged for it: the
        // text tst_golden compares.
        // A part for which nothing was logged says nothing about the log.
        QStringList dump;
        // Each item's own lines of the dump (dumpItem, then dumpFilters when
        // the reply was read with a catalog), in the items' order: what the
        // rules of corpusrules.h read.
        std::vector<QStringList> item_dumps;
    };

    namespace detail {

        // The lines that say, under one part of a dump, what was logged for
        // it; none when nothing was.
        inline QStringList loggedPart(const QString &heading, const QStringList &logged)
        {
            QStringList out;
            if (!logged.isEmpty()) {
                out << heading;
                for (const QString &line : logged) {
                    out << "  " + line;
                }
            }
            return out;
        }

        // A captured line as a dump prints it.
        inline QString printed(const LogCapture::Line &line)
        {
            return oneLine(line.withLevel());
        }

        inline QStringList printed(const std::vector<LogCapture::Line> &lines)
        {
            QStringList out;
            for (const LogCapture::Line &line : lines) {
                out << printed(line);
            }
            return out;
        }

        // `Wire` is poe::StashTab or poe::Character. With `filters`, each
        // item says what the filters read from it (dumpFilters).
        template<typename Wire>
        Reply readReply(const GameData &game_data,
                        const Wire &wire,
                        const ShopDump &shop,
                        const QString &realm,
                        const FilterCatalog *filters)
        {
            Reply reply;
            // Every item says what is logged about it, whatever the process
            // has reported before: a reply becomes the same text each time.
            const Item::ReportEveryOccurrence every_occurrence;
            // From here to the end, what the application logs at warning or
            // above is captured by `log`, or by `walk` while the items are
            // built, and every line captured is put in the dump.
            LogCapture log(spdlog::level::warn);

            const ItemLocation base(wire, realm);
            // What is logged during the walk, by how many items there were
            // by then. appendWireItems builds an item and appends it before
            // it turns to the items socketed in it and then to the next
            // (itemsfromwire.h), so a line logged while there are k items
            // was logged while the item appended next was built.
            std::map<size_t, QStringList> logged_at;
            {
                const LogCapture walk(spdlog::level::warn,
                                      [&reply, &logged_at](const LogCapture::Line &line) {
                                          logged_at[reply.items.size()] << printed(line);
                                      });
                appendWireItems(game_data, wire, base, reply.items);
            }
            // With no item: what was logged before the walk, and anything
            // logged after the last item was appended.
            reply.logged.no_item = printed(log.take());
            reply.logged.built.resize(reply.items.size());
            for (const auto &[count, lines] : logged_at) {
                (count < reply.items.size() ? reply.logged.built[count] : reply.logged.no_item)
                    << lines;
            }

            reply.dump << QString("%1 item(s)").arg(reply.items.size());
            reply.dump << loggedPart("logged while the items were built, about none of them:",
                                     reply.logged.no_item);
            for (size_t i = 0; i < reply.items.size(); ++i) {
                reply.item_dumps.push_back(dumpItem(*reply.items[i]));
                if (filters) {
                    reply.item_dumps.back() << dumpFilters(*reply.items[i], *filters);
                }
                reply.dump << QString() << reply.item_dumps.back();
                reply.logged.written.push_back(printed(log.take()));
                reply.dump << loggedPart("logged while it was built:", reply.logged.built[i]);
                reply.dump << loggedPart("logged while it was written out:",
                                         reply.logged.written[i]);
            }
            if (hasForumShop(realm)) {
                reply.dump << QString() << shop(reply.items);
                reply.logged.shop = printed(log.take());
                reply.dump << loggedPart("logged while the shop was rendered:", reply.logged.shop);
            }
            return reply;
        }

    } // namespace detail

    // What the application makes of a stash's reply, or a character's.
    inline Reply readReply(const GameData &game_data,
                           const poe::StashTab &stash,
                           const ShopDump &shop = dumpShop,
                           const FilterCatalog *filters = nullptr)
    {
        return detail::readReply(game_data, stash, shop, "pc", filters);
    }

    inline Reply readReply(const GameData &game_data,
                           const poe::Character &character,
                           const ShopDump &shop = dumpShop,
                           const QString &realm = "pc",
                           const FilterCatalog *filters = nullptr)
    {
        return detail::readReply(game_data, character, shop, realm, filters);
    }

    // What the application makes of one payload file.
    inline Reply readReply(const GameData &game_data,
                           const QString &file_name,
                           const QByteArray &json,
                           const FilterCatalog *filters = nullptr)
    {
        if (isCharacter(file_name)) {
            const auto character = json::readCharacter(json);
            if (!character) {
                qFatal("cannot parse %s", qPrintable(file_name));
            }
            return readReply(game_data, *character, dumpShop, realmOf(file_name), filters);
        }
        const auto stash = json::readStash(json);
        if (!stash) {
            qFatal("cannot parse %s", qPrintable(file_name));
        }
        return readReply(game_data, *stash, dumpShop, filters);
    }

    // What the corpus as a whole shows about the game data and the reading
    // of items: a change in the game's files, or in the code that reads
    // them, moves one of these numbers.
    class Census
    {
    public:
        // What the census lists under four of its counts.
        enum class Listed { NoCategory, NoModName, OwnText, TextProperty };

        // Told of each thing as it is counted under one of those four: the
        // place of its item in `items`, and the item's type line, the mod
        // line or the property's name. For whoever says what causes a count
        // and which item shows it (corpusaudit.h).
        using Observer = std::function<void(Listed what, size_t item, const QString &text)>;

        // `items` were built from `game_data`.
        void add(const GameData &game_data, const Items &items, const Observer &observer = {})
        {
            const auto listed = [&observer](Listed what, size_t at, const QString &text) {
                if (observer) {
                    observer(what, at, text);
                }
            };
            for (size_t at = 0; at < items.size(); ++at) {
                const auto &item = items[at];
                ++m_items;
                if (item->category().isEmpty()) {
                    m_uncategorised.insert(item->typeLine());
                    ++m_uncategorised_items;
                    listed(Listed::NoCategory, at, item->typeLine());
                }
                for (const ItemMods &lines : item->textMods()) {
                    for (const QString &line : lines) {
                        ++m_mod_lines;
                        ModTable named;
                        addModToTable(game_data, line, named);
                        if (!named.empty()) {
                            continue;
                        }
                        // No mod name of the game data fits. The item
                        // says what becomes of such a line (#429).
                        ModTable filed;
                        addModToTable(game_data, line, filed, item->unnamedLines());
                        if (filed.empty()) {
                            ++m_unmatched_lines;
                            m_unmatched.insert(oneLine(line));
                            listed(Listed::NoModName, at, line);
                        } else {
                            ++m_own_text_lines;
                            m_own_text.insert(oneLine(line));
                            listed(Listed::OwnText, at, line);
                        }
                    }
                }
                for (const auto &[name, value] : propertyTextsOf(*item)) {
                    ++m_properties;
                    if (item->propertyNumber(name)) {
                        m_numeric_names.insert(name);
                    } else {
                        ++m_text_properties;
                        m_text_names.insert(name);
                        listed(Listed::TextProperty, at, name);
                    }
                }
            }
        }

        // The counts, each of the four that list something followed by its
        // list: the census's own, or the lines `in_place` gives for it.
        QStringList lines(const std::function<QStringList(Listed)> &in_place = {}) const
        {
            QStringList out;
            // Under a count: what `in_place` gives, or else the census's own
            // list, which `own` writes.
            const auto list = [&out, &in_place](Listed what, const auto &own) {
                if (in_place) {
                    out << in_place(what);
                } else {
                    own();
                }
            };
            out << QString("items, with those socketed in others: %1").arg(m_items);
            out << QString("items without a category: %1").arg(m_uncategorised_items);
            list(Listed::NoCategory, [this, &out] {
                for (const QString &name : m_uncategorised) {
                    out << "  " + name;
                }
            });
            out << QString("mod lines read into mod tables: %1").arg(m_mod_lines);
            out << QString("mod lines that reach no mod name: %1, %2 of them different")
                       .arg(m_unmatched_lines)
                       .arg(m_unmatched.size());
            list(Listed::NoModName, [this, &out] {
                for (const QString &line : m_unmatched) {
                    out << "  " + line;
                }
            });
            out << QString("mod lines filed under their own text: %1, %2 of them different")
                       .arg(m_own_text_lines)
                       .arg(m_own_text.size());
            list(Listed::OwnText, [this, &out] {
                for (const QString &line : m_own_text) {
                    out << "  " + line;
                }
            });
            out << QString("properties with a value: %1").arg(m_properties);
            out << QString("properties whose value is not one number: %1").arg(m_text_properties);
            list(Listed::TextProperty, [this, &out] {
                for (const QString &name : m_text_names) {
                    out << "  " + oneLine(name)
                               + (m_numeric_names.contains(name) ? " (a number on other items)"
                                                                 : QString());
                }
            });
            return out;
        }

    private:
        int m_items{0};
        int m_uncategorised_items{0};
        int m_mod_lines{0};
        int m_unmatched_lines{0};
        int m_own_text_lines{0};
        int m_properties{0};
        int m_text_properties{0};
        std::set<QString> m_uncategorised;
        std::set<QString> m_unmatched;
        std::set<QString> m_own_text;
        std::set<QString> m_numeric_names;
        std::set<QString> m_text_names;
    };

} // namespace corpus
