// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

// The game data the payload corpus needs (#246): not a test, run by hand.
//
//   corpus_gamedata <repoe-dir> <payloads-dir> <out-dir> [<realm> [<items-dir>]]
//
// <realm> is `pc` unless given. With `poe2` the replies are the
// poe2-character-*.json of <payloads-dir> and the game data is Path of
// Exile 2's (#644). The files of <items-dir> are read too, each one item and
// not a reply (tests/fixtures/items).
//
// <repoe-dir> is a directory of the RePoE files the application downloads,
// laid out as the application keeps them (the `repoe` directory inside a data
// directory, or the `repoe/poe2` one). The tool builds every item of the
// corpus with that game data, then writes to <out-dir> the entries those
// items use, in the same layout: every base item of the names the items were
// found by, the support gems a mod name in their mod tables names (#419), and
// every stat translation that gives a mod name in their mod tables or whose
// text is the text of one of their mod lines once numbers and signs are left
// out of both and the game's [id|text] markup is read as its text. The second
// rule keeps the translations a line nearly matches, so that a change to the
// matching which lets a line reach a different translation shows on the
// excerpt too. Of the mods it writes those that are asked for the affix side
// of a line whose side an item asks for (#551: a fractured, a crafted and a
// rare-only line): the prefixes and suffixes whose own text shows the line,
// on an item of that domain. It also writes the mods that say where an
// enchantment line of an item comes from (#837), and those whose values an
// explicit line of a magic or rare item is held against (#845), and the mods
// that are the implicits of the base items it writes (#838): a base item
// names its implicits by the ids of their mods, and without one of them the
// application knows no implicit of that base. Entries are copied byte for
// byte.
//
// It then loads <out-dir> in place of the whole game data, builds the items
// again and compares what they become, line by line. It exits with 1 if the
// excerpt gives a different result, so tst_golden, which runs on the
// excerpt, pins what the whole game data gives.
//
// It prints the corpus census (corpusdump.h) for the whole game data, and
// what the application logged at warning or above while it built the items
// and wrote them out, each line with its reply and its item. Those are the
// lines the dump holds, so the comparison covers them too.
//
// It prints how many of the lines that ask for an affix side got one, with
// the whole game data and with the excerpt, and the lines that got none.
// The dump holds the side of a line only for an item Path of Building
// takes, in the header above it; a map's rare-only line is compared here.

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QRegularExpression>
#include <QStringList>

#include <algorithm>
#include <cstdio>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include "affixtable.h"
#include "corpusdump.h"
#include "itemlegacy/itemlegacy.h"
#include "poe/types/itemmod.h"
#include "repoe/baseitem.h"
#include "repoe/mod.h"
#include "util/json_glaze.h"
#include "util/text.h"

namespace {

    constexpr glz::opts permissive{.error_on_unknown_keys = false};

    void writeFile(const QString &path, const QByteArray &data)
    {
        QDir().mkpath(QFileInfo(path).absolutePath());
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly) || (file.write(data) != data.size())) {
            qFatal("cannot write %s", qPrintable(path));
        }
    }

    // A mod line whose affix side an item asks the game data for, as
    // Item::LoadModifiers asks: an explicit line the game flags fractured,
    // crafted or rare-only. A line of one item is one line, in however many
    // replies the item is: an item is known again by its id. An item the
    // game sent without one is not known again, and each of its lines
    // counts where it is.
    struct SidedLine
    {
        QString kind; // "crafted", "fractured", "rare-only"
        std::optional<QString> item_id;
        QString item_name;
        GameData::ItemClass item_class;
        QString line;
    };

    // The item class of one item of a reply, by the application's own lookup
    // (GameData::ClassOf). The base type is read as Item reads it, after any
    // <<set:...>> marker.
    GameData::ItemClass classOf(const GameData &game_data, const poe::Item &item)
    {
        QString name = item.baseType;
        const auto marker = name.lastIndexOf(">>");
        if (marker >= 0) {
            name = name.sliced(marker + 2);
        }
        return game_data.ClassOf(name, item.frameType, item.properties);
    }

    // What the items of a reply ask of the game data beyond their mod
    // names: the base items they are found by, and the sides of their lines.
    struct Asked
    {
        std::set<QString> base_names;
        // In the order the replies hold them.
        std::vector<SidedLine> sided_lines;
        // The kind, item id and text of each line above whose item has an
        // id: what a line of an item seen before is known by, looked up
        // without reading the lines again.
        std::set<std::tuple<QString, QString, QString>> seen_lines;
        // The enchantment lines, without markup: an item's legacy kinds ask
        // the game data where each comes from (#837).
        std::set<QString> enchant_lines;
        // The keys (AffixTable::KeyOf) whose mods' values an item's legacy
        // kinds ask for (#845), each with the item class that asks.
        std::map<QString, std::vector<GameData::ItemClass>> valued_keys;
    };

    // The explicit lines of a magic or a rare item of a permanent league, and
    // the same stats shown the other way round: what the rule of old
    // modifier values asks of (itemlegacy/oldvalue.cpp).
    void addValuedKeys(const poe::Item &item, const GameData::ItemClass &item_class, Asked &asked)
    {
        const bool rolled = (item.frameType == poe::FrameType::Magic)
                            || (item.frameType == poe::FrameType::Rare);
        if (!rolled || !item.explicitMods || !IsPermanentLeague(item.league.value_or(QString()))) {
            return;
        }
        for (const poe::ItemMod &mod : *item.explicitMods) {
            const QString key = AffixTable::KeyOf(Util::WithoutMarkup(mod.description));
            for (const QString &asks : QStringList{key} + AffixTable::OppositesOf(key)) {
                auto &classes = asked.valued_keys[asks];
                if (!std::ranges::contains(classes,
                                           item_class.domain,
                                           &GameData::ItemClass::domain)) {
                    classes.push_back(item_class);
                }
            }
        }
    }

    // The lines of one item that ask for a side. A line goes where
    // Item::LoadModifiers files it: fractured before crafted, and a mutated
    // or a vestigial line asks nothing.
    void addSidedLines(const poe::Item &item, const GameData::ItemClass &item_class, Asked &asked)
    {
        if (!item.explicitMods) {
            return;
        }
        for (const poe::ItemMod &mod : *item.explicitMods) {
            const poe::ItemMod::Flags flags = mod.flags.value_or(poe::ItemMod::Flags{});
            QString kind;
            if (flags.fractured.value_or(false)) {
                kind = "fractured";
            } else if (flags.mutated.value_or(false)) {
                continue;
            } else if (flags.crafted.value_or(false)) {
                kind = "crafted";
            } else if (flags.vestigial.value_or(false)) {
                continue;
            } else if (flags.rareonly.value_or(false)) {
                kind = "rare-only";
            } else {
                continue;
            }
            SidedLine line{
                .kind = kind,
                .item_id = item.id,
                .item_name = item.name + " " + item.typeLine,
                .item_class = item_class,
                .line = Util::WithoutMarkup(mod.description),
            };
            if (line.item_id
                && !asked.seen_lines.emplace(line.kind, *line.item_id, line.line).second) {
                continue; // this line of this item, in an earlier reply
            }
            asked.sided_lines.push_back(std::move(line));
        }
    }

    // What each item asks, and what the items socketed in it ask.
    void addAsked(const GameData &game_data, const poe::Item &item, Asked &asked)
    {
        const GameData::ItemClass item_class = classOf(game_data, item);
        if (!item_class.base_name.isEmpty()) {
            asked.base_names.insert(item_class.base_name);
        }
        addSidedLines(item, item_class, asked);
        addValuedKeys(item, item_class, asked);
        if (item.enchantMods) {
            for (const auto &[mod] : *item.enchantMods) {
                asked.enchant_lines.insert(Util::WithoutMarkup(mod.description));
            }
        }
        if (item.socketedItems) {
            for (const poe::Item &socketed : *item.socketedItems) {
                addAsked(game_data, socketed, asked);
            }
        }
    }

    void addAsked(const GameData &game_data,
                  const std::optional<std::vector<poe::Item>> &items,
                  Asked &asked)
    {
        if (items) {
            for (const poe::Item &item : *items) {
                addAsked(game_data, item, asked);
            }
        }
    }

    // A mod line or a mod name with its numbers, placeholders and their
    // signs left out, and the game's [id|text] markup read as its text: what
    // the two have in common whatever the matching rule.
    QString skeleton(QString text)
    {
        static const QRegularExpression markup(R"(\[[^\]|]*\|([^\]]*)\])");
        static const QRegularExpression value(R"([+-]?(?:#|[0-9]+(?:\.[0-9]+)?))");
        return text.replace(markup, R"(\1)").remove(value).simplified();
    }

    // Every line the application logged for one reply, each after the
    // reply's file and the part of the dump it is under.
    QStringList loggedLines(const QString &file, const corpus::Reply &reply)
    {
        QStringList out;
        const auto add = [&out, &file](const QString &part, const QStringList &lines) {
            for (const QString &line : lines) {
                out << file + ", " + part + ": " + line;
            }
        };
        add("no item, built", reply.logged.no_item);
        for (size_t i = 0; i < reply.items.size(); ++i) {
            const Item &item = *reply.items[i];
            const QString name = QString("item %1 (%2)")
                                     .arg(item.id(), corpus::oneLine(item.PrettyName()));
            add(name + ", built", reply.logged.built[i]);
            add(name + ", written out", reply.logged.written[i]);
        }
        add("forum shop", reply.logged.shop);
        return out;
    }

    struct Corpus
    {
        QStringList dump;
        // What the application logged at warning or above, by loggedLines.
        QStringList logged;
        corpus::Census census;
        std::set<QString> mod_names;
        std::set<QString> mod_line_skeletons;
        Asked asked;
    };

    // Build every item of the corpus from this game data.
    Corpus readCorpus(const GameData &game_data,
                      const QDir &payloads,
                      poe::Game game,
                      const std::optional<QDir> &items)
    {
        std::vector<std::pair<QString, QByteArray>> replies;
        for (const QString &name : corpus::payloadFiles(payloads, game)) {
            replies.emplace_back(name, corpus::readFile(payloads.filePath(name)));
        }
        if (items) {
            for (const QString &name : corpus::itemFiles(*items)) {
                replies.emplace_back(name,
                                     corpus::itemReply(corpus::readFile(items->filePath(name))));
            }
        }
        Corpus result;
        for (const auto &[name, json] : replies) {
            const corpus::Reply reply = corpus::readReply(game_data, name, json);
            result.dump << "##### " + name << reply.dump;
            result.logged << loggedLines(name, reply);
            result.census.add(game_data, reply.items);
            for (const auto &item : reply.items) {
                for (const auto &[mod, value] : modTableOf(*item)) {
                    result.mod_names.insert(mod);
                }
                for (const ItemMods &lines : item->text_mods()) {
                    for (const QString &line : lines) {
                        result.mod_line_skeletons.insert(skeleton(line));
                    }
                }
            }
            if (corpus::isCharacter(name)) {
                const auto character = json::readCharacter(json);
                addAsked(game_data, character->equipment, result.asked);
                addAsked(game_data, character->inventory, result.asked);
                addAsked(game_data, character->rucksack, result.asked);
                addAsked(game_data, character->jewels, result.asked);
                addAsked(game_data, character->guardian, result.asked);
                addAsked(game_data, character->wickerman, result.asked);
                addAsked(game_data, character->skills, result.asked);
            } else {
                addAsked(game_data, json::readStash(json)->items, result.asked);
            }
        }
        return result;
    }

    // The mod names one stat translation entry gives, by the application's
    // own reading of it.
    std::set<QString> modNamesOf(const std::string &entry)
    {
        const auto data = GameData::Build(
            {.stat_translations = {QByteArray("[") + QByteArray::fromStdString(entry) + "]"}});
        const QStringList &names = data->mod_names();
        return std::set<QString>(names.begin(), names.end());
    }

    // Cut the entries of one stat translation file that give a mod name
    // the corpus uses or nearly uses. Returns how many were kept.
    size_t cutTranslations(const QString &from,
                           const QString &to,
                           const Corpus &corpus,
                           const std::set<QString> &pseudo)
    {
        const std::string text = corpus::readFile(from).toStdString();
        std::vector<glz::raw_json> entries;
        if (const auto error = glz::read<permissive>(entries, text)) {
            qFatal("cannot parse %s: %s", qPrintable(from), glz::format_error(error, text).c_str());
        }
        QByteArray out = "[";
        size_t kept = 0;
        for (const glz::raw_json &entry : entries) {
            bool keep = false;
            for (const QString &name : modNamesOf(entry.str)) {
                if (pseudo.contains(name)) {
                    continue; // every entry "gives" the pseudo-mods
                }
                if (corpus.mod_names.contains(name)
                    || corpus.mod_line_skeletons.contains(skeleton(name))) {
                    keep = true;
                    break;
                }
            }
            if (keep) {
                out += (kept == 0 ? "\n" : ",\n") + QByteArray::fromStdString(entry.str);
                ++kept;
            }
        }
        out += "\n]\n";
        writeFile(to, out);
        return kept;
    }

    // Cut the base items with a wanted name: every entry of that name, so a
    // name the game data gives several item classes keeps them all and the
    // excerpt resolves it as the whole does (#390, #562). Returns how many
    // were kept, and adds to `implicits` the ids of the mods that are their
    // implicits.
    size_t cutBaseItems(const QString &from,
                        const QString &to,
                        const std::set<QString> &wanted,
                        std::set<QString> &implicits)
    {
        const std::string text = corpus::readFile(from).toStdString();
        std::map<std::string, glz::raw_json> entries;
        if (const auto error = glz::read<permissive>(entries, text)) {
            qFatal("cannot parse %s: %s", qPrintable(from), glz::format_error(error, text).c_str());
        }
        QByteArray out = "{";
        size_t kept = 0;
        for (const auto &[key, entry] : entries) {
            repoe::BaseItem base;
            if (glz::read<permissive>(base, entry.str) || !wanted.contains(base.name)) {
                continue;
            }
            implicits.insert(base.implicits.begin(), base.implicits.end());
            std::string quoted;
            (void) glz::write_json(key, quoted);
            out += (kept == 0 ? "\n" : ",\n") + QByteArray::fromStdString(quoted) + ":"
                   + QByteArray::fromStdString(entry.str);
            ++kept;
        }
        out += "\n}\n";
        writeFile(to, out);
        return kept;
    }

    // Base items that have, between them, every domain the base items of
    // `file` have, and nothing else: no name, so no item is found by one.
    // Which domains are a base item's decides where a mod is asked
    // (AffixTable).
    QByteArray domainsOf(const QString &file)
    {
        const std::string text = corpus::readFile(file).toStdString();
        std::map<std::string, repoe::BaseItem> entries;
        if (const auto error = glz::read<permissive>(entries, text)) {
            qFatal("cannot parse %s: %s", qPrintable(file), glz::format_error(error, text).c_str());
        }
        std::set<QString> domains;
        for (const auto &[key, base] : entries) {
            domains.insert(base.domain);
        }
        QByteArray out = "{";
        for (const QString &domain : domains) {
            std::string quoted;
            (void) glz::write_json(domain, quoted);
            out += (out.size() == 1 ? "" : ",") + QByteArray::fromStdString(quoted)
                   + R"(:{"domain":)" + QByteArray::fromStdString(quoted)
                   + R"(,"item_class":"","name":"","release_state":"released"})";
        }
        return out + "}";
    }

    // Cut the mods that are asked for a side: an entry is kept when, loaded
    // alone beside the domains of the whole game data's base items, it
    // gives one of the corpus's lines a side. Alone, a mod is the only one
    // a line can ask, so it gives the line its side exactly when the
    // application counts it among the affixes that show the line and can be
    // on the item: the rule is GameData's own, and the excerpt holds every
    // mod the whole game data lets a line of the corpus ask, and no other.
    // A mod kept is of the domain of an item of the corpus, whose base item
    // the excerpt has, or of a domain no base item has, so it is asked in
    // the excerpt where it is asked in the whole. Returns the keys of those
    // kept.
    //
    // Cut the same way are the mods that say where an enchantment comes
    // from (#837): an entry is kept when, loaded alone, it gives one of the
    // corpus's enchantment lines a source (GameData::EnchantmentSourceOf).
    // A line has the source of the one kind of mod that shows it, so the
    // excerpt gives each line of the corpus the source the whole does.
    //
    // And the mods whose values a line is held against (#845): an entry is
    // kept when, loaded alone, it is among the affixes of one of the
    // corpus's keys (GameData::AffixesOf).
    //
    // And every mod that `implicits` names, the implicits of the base items
    // the excerpt has (#838), whatever its text: GameData knows a base
    // item's implicits only when it has every one of their mods.
    //
    // A mod gives a line a side only if it is filed under the line's key,
    // so the lines are indexed by key once, and an entry is loaded alone
    // only when one of the keys of its text (AffixTable::KeysOf, as the
    // table files it) is a line's, and asked those lines only. The work
    // is one reading of each entry, whatever the number of lines.
    std::set<QString> cutMods(const QString &from,
                              const QString &to,
                              const std::vector<SidedLine> &lines,
                              const std::set<QString> &enchant_lines,
                              const std::map<QString, std::vector<GameData::ItemClass>> &valued_keys,
                              const std::set<QString> &implicits,
                              const QByteArray &domains)
    {
        // What a line asks depends on its key and on the item's domain:
        // two rolls of one line on two rings ask the same, and one of them
        // stands for both.
        std::map<QString, std::vector<SidedLine>> asks;
        for (const SidedLine &line : lines) {
            auto &of_key = asks[AffixTable::KeyOf(line.line)];
            const auto same_domain = [&line](const SidedLine &other) {
                return other.item_class.domain == line.item_class.domain;
            };
            if (std::ranges::none_of(of_key, same_domain)) {
                of_key.push_back(line);
            }
        }

        std::map<QString, std::vector<QString>> enchant_asks;
        for (const QString &line : enchant_lines) {
            enchant_asks[AffixTable::KeyOf(line)].push_back(line);
        }

        const std::string text = corpus::readFile(from).toStdString();
        std::map<std::string, glz::raw_json> entries;
        if (const auto error = glz::read<permissive>(entries, text)) {
            qFatal("cannot parse %s: %s", qPrintable(from), glz::format_error(error, text).c_str());
        }
        QByteArray out = "{";
        std::set<QString> kept;
        for (const auto &[key, entry] : entries) {
            // An entry that cannot be read is not an entry without text:
            // the application takes no side from a mods file with one.
            repoe::Mod mod;
            if (const auto error = glz::read<permissive>(mod, entry.str)) {
                qFatal("cannot parse the mod %s of %s: %s",
                       key.c_str(),
                       qPrintable(from),
                       glz::format_error(error, entry.str).c_str());
            }
            std::string quoted;
            (void) glz::write_json(key, quoted);
            const QByteArray written = QByteArray::fromStdString(quoted) + ":"
                                       + QByteArray::fromStdString(entry.str);
            if (implicits.contains(QString::fromStdString(key))) {
                out += (kept.empty() ? "\n" : ",\n") + written;
                kept.insert(QString::fromStdString(key));
                continue;
            }
            if (!mod.text) {
                continue; // filed under no line
            }
            std::vector<const SidedLine *> asked;
            std::vector<const QString *> enchant_asked;
            std::vector<std::pair<QString, const GameData::ItemClass *>> valued_asked;
            for (const QString &mod_key : AffixTable::KeysOf(Util::WithoutMarkup(*mod.text))) {
                const auto of_key = asks.find(mod_key);
                if (of_key != asks.end()) {
                    for (const SidedLine &line : of_key->second) {
                        asked.push_back(&line);
                    }
                }
                const auto valued_of_key = valued_keys.find(mod_key);
                if (valued_of_key != valued_keys.end()) {
                    for (const GameData::ItemClass &item_class : valued_of_key->second) {
                        valued_asked.emplace_back(mod_key, &item_class);
                    }
                }
                const auto enchant_of_key = enchant_asks.find(mod_key);
                if (enchant_of_key != enchant_asks.end()) {
                    for (const QString &line : enchant_of_key->second) {
                        enchant_asked.push_back(&line);
                    }
                }
            }
            if (asked.empty() && enchant_asked.empty() && valued_asked.empty()) {
                continue;
            }
            // No item classes and no stat translations: neither is read
            // for a side. A file the application could not read would give
            // no line a side, which must not pass for a mod that is not
            // asked.
            const auto alone = GameData::Build({
                .item_classes = "{}",
                .base_items = domains,
                .mods = "{" + written + "}",
            });
            if (!alone->errors().isEmpty()) {
                qFatal("the mod %s of %s, loaded alone: %s",
                       key.c_str(),
                       qPrintable(from),
                       qPrintable(alone->errors().join("; ")));
            }
            if (std::ranges::none_of(asked,
                                     [&alone](const SidedLine *line) {
                                         return alone->SideOf(line->item_class, line->line)
                                                != AffixSide::Undecided;
                                     })
                && std::ranges::none_of(enchant_asked,
                                        [&alone](const QString *line) {
                                            return alone->EnchantmentSourceOf(*line)
                                                   != EnchantmentSource::Other;
                                        })
                && std::ranges::none_of(valued_asked, [&alone](const auto &valued) {
                       return !alone->AffixesOf(*valued.second, valued.first).empty();
                   })) {
                continue;
            }
            out += (kept.empty() ? "\n" : ",\n") + written;
            kept.insert(QString::fromStdString(key));
        }
        out += "\n}\n";
        writeFile(to, out);
        return kept;
    }

    // The game data of `dir`, every file of it read. The application runs
    // on with what loaded, and so would the tool: a mods file it could not
    // read gives no line a side, with the whole game data and with the
    // excerpt alike, and the two would agree over nothing.
    std::shared_ptr<const GameData> loadWhole(const QDir &dir, poe::Game game)
    {
        auto data = corpus::loadGameData(dir, game);
        if (!data->errors().isEmpty()) {
            qFatal("the game data of %s was not read whole: %s",
                   qPrintable(dir.path()),
                   qPrintable(data->errors().join("; ")));
        }
        return data;
    }

    QString sideName(AffixSide side)
    {
        switch (side) {
        case AffixSide::Undecided:
            return "no side";
        case AffixSide::Prefix:
            return "prefix";
        case AffixSide::Suffix:
            return "suffix";
        }
        return {};
    }

    // What the game data makes of the lines that ask for a side: how many
    // of each kind got one, then every line with what it got.
    QStringList sidesOf(const GameData &game_data, const std::vector<SidedLine> &lines)
    {
        QStringList counts;
        QStringList each;
        for (const QString kind : {"crafted", "fractured", "rare-only"}) {
            int asked = 0;
            int decided = 0;
            for (const SidedLine &line : lines) {
                if (line.kind != kind) {
                    continue;
                }
                const AffixSide side = game_data.SideOf(line.item_class, line.line);
                ++asked;
                decided += (side != AffixSide::Undecided) ? 1 : 0;
                each << QString("  %1, %2: %3 (%4, %5)")
                            .arg(kind,
                                 sideName(side),
                                 corpus::oneLine(line.line),
                                 line.item_name.trimmed(),
                                 line.item_class.name);
            }
            counts << QString("  %1: %2 of %3 have a side").arg(kind).arg(decided).arg(asked);
        }
        return counts + each;
    }

} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    const auto game = poe::GameOfRealm(argc >= 5 ? QString::fromLocal8Bit(argv[4]) : "pc");
    if (argc < 4 || argc > 6 || !game) {
        std::fprintf(stderr,
                     "usage: corpus_gamedata <repoe-dir> <payloads-dir> <out-dir> "
                     "[<realm> [<items-dir>]]\n");
        return 2;
    }
    const QDir repoe(QString::fromLocal8Bit(argv[1]));
    const QDir payloads(QString::fromLocal8Bit(argv[2]));
    const QDir out(QString::fromLocal8Bit(argv[3]));
    const auto items = argc == 6 ? std::optional(QDir(QString::fromLocal8Bit(argv[5])))
                                 : std::nullopt;

    const auto whole_data = loadWhole(repoe, *game);
    const Corpus whole = readCorpus(*whole_data, payloads, *game, items);

    std::set<QString> pseudo;
    for (const auto &[name, sources] : PseudoMods()) {
        pseudo.insert(name);
    }

    // A mod name can hold a support gem's name, which the application takes
    // from the base items (#419): those gems are wanted too.
    std::set<QString> base_names = whole.asked.base_names;
    for (const QString &gem : whole_data->BaseTypesOfClass("Support Skill Gem")) {
        for (const QString &mod : whole.mod_names) {
            if (mod.contains(gem)) {
                base_names.insert(gem);
                break;
            }
        }
    }

    std::set<QString> implicits;
    const size_t base_items = cutBaseItems(repoe.filePath("base_items.min.json"),
                                           out.filePath("base_items.min.json"),
                                           base_names,
                                           implicits);
    std::vector<std::pair<QString, size_t>> translations;
    for (const QString &name : corpus::translationFiles(*game)) {
        translations
            .emplace_back(name,
                          cutTranslations(repoe.filePath(name), out.filePath(name), whole, pseudo));
    }
    writeFile(out.filePath("item_classes.min.json"),
              corpus::readFile(repoe.filePath("item_classes.min.json")));
    writeFile(out.filePath("version.txt"), corpus::readFile(repoe.filePath("version.txt")));
    const std::set<QString> mods = cutMods(repoe.filePath("mods.min.json"),
                                           out.filePath("mods.min.json"),
                                           whole.asked.sided_lines,
                                           whole.asked.enchant_lines,
                                           whole.asked.valued_keys,
                                           implicits,
                                           domainsOf(repoe.filePath("base_items.min.json")));

    const auto excerpt_data = loadWhole(out, *game);
    const Corpus excerpt = readCorpus(*excerpt_data, payloads, *game, items);
    const QStringList whole_sides = sidesOf(*whole_data, whole.asked.sided_lines);
    const QStringList excerpt_sides = sidesOf(*excerpt_data, excerpt.asked.sided_lines);

    std::printf("game data version: %s\n",
                corpus::readFile(repoe.filePath("version.txt")).trimmed().constData());
    std::printf("base items kept: %zu\n", base_items);
    for (const auto &[name, kept] : translations) {
        std::printf("entries of %s kept: %zu\n", qPrintable(name), kept);
    }
    std::printf("mods kept: %zu\n", mods.size());
    std::printf("\ncensus with the whole game data:\n");
    for (const QString &line : whole.census.lines()) {
        std::printf("%s\n", qPrintable(line));
    }

    std::printf("\nlogged at warning or above with the whole game data: %lld line(s)\n",
                static_cast<long long>(whole.logged.size()));
    for (const QString &line : whole.logged) {
        std::printf("%s\n", qPrintable(line));
    }

    std::printf("\naffix sides with the whole game data, a line of an item counted once:\n");
    for (const QString &line : whole_sides) {
        std::printf("%s\n", qPrintable(line));
    }

    if ((whole.dump == excerpt.dump) && (whole_sides == excerpt_sides)) {
        std::printf("\nthe excerpt gives the same %lld lines as the whole game data, and the "
                    "same affix sides\n",
                    static_cast<long long>(whole.dump.size()));
        return 0;
    }
    std::printf("\nTHE EXCERPT GIVES A DIFFERENT RESULT\n");
    int shown = 0;
    for (qsizetype i = 0; i < std::max(whole_sides.size(), excerpt_sides.size()); ++i) {
        const QString a = whole_sides.value(i);
        const QString b = excerpt_sides.value(i);
        if (a != b) {
            std::printf("affix side\n  whole:   %s\n  excerpt: %s\n", qPrintable(a), qPrintable(b));
            ++shown;
        }
    }
    for (qsizetype i = 0; i < std::max(whole.dump.size(), excerpt.dump.size()); ++i) {
        const QString a = whole.dump.value(i);
        const QString b = excerpt.dump.value(i);
        if (a != b) {
            std::printf("line %lld\n  whole:   %s\n  excerpt: %s\n",
                        static_cast<long long>(i + 1),
                        qPrintable(a),
                        qPrintable(b));
            if (++shown == 20) {
                break;
            }
        }
    }
    return 1;
}
