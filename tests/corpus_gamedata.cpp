// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

// The game data the payload corpus needs (#246): not a test, run by hand.
//
//   corpus_gamedata <repoe-dir> <payloads-dir> <out-dir>
//
// <repoe-dir> is a directory of the RePoE files the application downloads,
// laid out as the application keeps them (the `repoe` directory inside a data
// directory). The tool builds every item of the corpus with that game data,
// then writes to <out-dir> the entries those items use, in the same layout:
// every base item of the names the items were found by, the support gems a mod name in
// their mod tables names (#419), and every stat translation
// that gives a mod name in their mod tables or whose text is the text of one
// of their mod lines once numbers and signs are left out of both and the
// game's [id|text] markup is read as its text. The second
// rule keeps the translations a line nearly matches, so that a change to the
// matching which lets a line reach a different translation shows on the
// excerpt too. Of the mods it writes those that say the affix side of a
// line whose side an item asks for (#551: a fractured, a crafted and a
// rare-only line), and of the crafting bench's options those that add one
// of them. Entries are copied byte for byte.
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
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include "affixtable.h"
#include "corpusdump.h"
#include "poe/types/itemmod.h"
#include "repoe/baseitem.h"
#include "repoe/craftingbenchoption.h"
#include "repoe/mod.h"
#include "repoe/stattranslation.h"
#include "util/json_glaze.h"
#include "util/util.h"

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
    // replies the item is.
    struct SidedLine
    {
        QString kind; // "crafted", "fractured", "rare-only"
        AffixOrigin origin;
        QString item_id;
        QString item_name;
        GameData::ItemClass item_class;
        QString line;

        auto key() const { return std::tie(kind, item_id, line); }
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
        std::vector<SidedLine> sided_lines;
    };

    // The lines of one item that ask for a side. A line goes where
    // Item::LoadModifiers files it: fractured before crafted, and a mutated
    // or a vestigial line asks nothing.
    void addSidedLines(const poe::Item &item,
                       const GameData::ItemClass &item_class,
                       std::vector<SidedLine> &lines)
    {
        if (!item.explicitMods) {
            return;
        }
        for (const poe::ItemMod &mod : *item.explicitMods) {
            const poe::ItemMod::Flags flags = mod.flags.value_or(poe::ItemMod::Flags{});
            QString kind;
            AffixOrigin origin = AffixOrigin::Rolled;
            if (flags.fractured.value_or(false)) {
                kind = "fractured";
            } else if (flags.mutated.value_or(false)) {
                continue;
            } else if (flags.crafted.value_or(false)) {
                kind = "crafted";
                origin = AffixOrigin::Crafted;
            } else if (flags.vestigial.value_or(false)) {
                continue;
            } else if (flags.rareonly.value_or(false)) {
                kind = "rare-only";
            } else {
                continue;
            }
            SidedLine line{
                .kind = kind,
                .origin = origin,
                .item_id = item.id.value_or(QString()),
                .item_name = item.name + " " + item.typeLine,
                .item_class = item_class,
                .line = Util::WithoutMarkup(mod.description),
            };
            if (!std::ranges::contains(lines, line.key(), &SidedLine::key)) {
                lines.push_back(std::move(line));
            }
        }
    }

    // What each item asks, and what the items socketed in it ask.
    void addAsked(const GameData &game_data, const poe::Item &item, Asked &asked)
    {
        const GameData::ItemClass item_class = classOf(game_data, item);
        if (!item_class.base_name.isEmpty()) {
            asked.base_names.insert(item_class.base_name);
        }
        addSidedLines(item, item_class, asked.sided_lines);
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
    Corpus readCorpus(const GameData &game_data, const QDir &payloads)
    {
        Corpus result;
        for (const QString &name : corpus::payloadFiles(payloads)) {
            const QByteArray json = corpus::readFile(payloads.filePath(name));
            const corpus::Reply reply = corpus::readReply(game_data, name, json);
            result.dump << "##### " + name << reply.dump;
            result.logged << loggedLines(name, reply);
            result.census.add(game_data, reply.items);
            for (const auto &item : reply.items) {
                for (const auto &[mod, value] : item->mod_table()) {
                    result.mod_names.insert(mod);
                }
                for (const auto &[section, lines] : item->text_mods()) {
                    for (const QString &line : lines) {
                        result.mod_line_skeletons.insert(skeleton(line));
                    }
                }
            }
            if (name.startsWith("character-")) {
                const auto character = json::readCharacter(json);
                addAsked(game_data, character->equipment, result.asked);
                addAsked(game_data, character->inventory, result.asked);
                addAsked(game_data, character->rucksack, result.asked);
                addAsked(game_data, character->jewels, result.asked);
                addAsked(game_data, character->guardian, result.asked);
                addAsked(game_data, character->wickerman, result.asked);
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
    // were kept.
    size_t cutBaseItems(const QString &from, const QString &to, const std::set<QString> &wanted)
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

    // The stats one of these mod names shows, by the stat translations of
    // `file`: the stats of every entry that gives one of the names.
    void addStatsShownBy(const QString &file,
                         const std::set<QString> &names,
                         std::set<QString> &stats)
    {
        const std::string text = corpus::readFile(file).toStdString();
        std::vector<glz::raw_json> entries;
        if (const auto error = glz::read<permissive>(entries, text)) {
            qFatal("cannot parse %s: %s", qPrintable(file), glz::format_error(error, text).c_str());
        }
        for (const glz::raw_json &entry : entries) {
            const std::set<QString> given = modNamesOf(entry.str);
            if (std::ranges::none_of(given, [&names](const QString &name) {
                    return names.contains(name);
                })) {
                continue;
            }
            repoe::StatTranslation translation;
            if (!glz::read<permissive>(translation, entry.str)) {
                stats.insert(translation.ids.begin(), translation.ids.end());
            }
        }
    }

    // Cut the mods that say a side: a prefix or suffix is kept when, loaded
    // alone beside the excerpt's stat translations and the whole crafting
    // bench, it gives one of the corpus's lines a side. Alone, a mod is the
    // only one a line can ask, so it gives the line its side exactly when
    // the application counts it among the affixes that can be on the item:
    // the rule is GameData's own, and the excerpt holds every mod the whole
    // game data lets a line of the corpus ask, and no other. Returns the
    // keys of those kept.
    //
    // Only a mod that shows one of the lines' mod names is tried, which is
    // a twelfth of the prefixes and suffixes.
    std::set<QString> cutMods(const QString &from,
                              const QString &to,
                              const GameData &whole,
                              const std::vector<SidedLine> &lines,
                              const QDir &excerpt,
                              const QByteArray &bench)
    {
        const QStringList translation_files{
            excerpt.filePath("stat_translations.min.json"),
            excerpt.filePath("stat_translations/necropolis.min.json"),
        };
        std::set<QString> names;
        for (const SidedLine &line : lines) {
            ModTable named;
            AddModToTable(whole, line.line, named);
            for (const auto &[name, value] : named) {
                names.insert(name);
            }
        }
        std::set<QString> stats;
        std::vector<QByteArray> translations;
        for (const QString &file : translation_files) {
            addStatsShownBy(file, names, stats);
            translations.push_back(corpus::readFile(file));
        }

        const std::string text = corpus::readFile(from).toStdString();
        std::map<std::string, glz::raw_json> entries;
        if (const auto error = glz::read<permissive>(entries, text)) {
            qFatal("cannot parse %s: %s", qPrintable(from), glz::format_error(error, text).c_str());
        }
        QByteArray out = "{";
        std::set<QString> kept;
        for (const auto &[key, entry] : entries) {
            repoe::Mod mod;
            if (glz::read<permissive>(mod, entry.str)) {
                continue;
            }
            if ((mod.generation_type != "prefix") && (mod.generation_type != "suffix")) {
                continue;
            }
            if (std::ranges::none_of(mod.stats, [&stats](const repoe::ModStat &stat) {
                    return stats.contains(stat.id);
                })) {
                continue;
            }
            std::string quoted;
            (void) glz::write_json(key, quoted);
            const QByteArray written = QByteArray::fromStdString(quoted) + ":"
                                       + QByteArray::fromStdString(entry.str);
            const auto alone = GameData::Build({
                .stat_translations = translations,
                .mods = "{" + written + "}",
                .crafting_bench_options = bench,
            });
            if (std::ranges::none_of(lines, [&alone](const SidedLine &line) {
                    return alone->SideOf(line.item_class, line.origin, line.line)
                           != AffixSide::Undecided;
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

    // Cut the crafting bench's options that add one of these mods: every
    // one, so that a mod is the bench's for the same item classes in the
    // excerpt as in the whole. Returns how many were kept.
    size_t cutBenchOptions(const QByteArray &bench, const QString &to, const std::set<QString> &mods)
    {
        const std::string text = bench.toStdString();
        std::vector<glz::raw_json> entries;
        if (const auto error = glz::read<permissive>(entries, text)) {
            qFatal("cannot parse the crafting bench's options: %s",
                   glz::format_error(error, text).c_str());
        }
        QByteArray out = "[";
        size_t kept = 0;
        for (const glz::raw_json &entry : entries) {
            repoe::CraftingBenchOption option;
            if (glz::read<permissive>(option, entry.str) || !option.actions.add_explicit_mod
                || !mods.contains(*option.actions.add_explicit_mod)) {
                continue;
            }
            out += (kept == 0 ? "\n" : ",\n") + QByteArray::fromStdString(entry.str);
            ++kept;
        }
        out += "\n]\n";
        writeFile(to, out);
        return kept;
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
                const AffixSide side = game_data.SideOf(line.item_class, line.origin, line.line);
                ++asked;
                decided += (side != AffixSide::Undecided) ? 1 : 0;
                each << QString("  %1, %2: %3 (%4, %5)")
                            .arg(kind,
                                 sideName(side),
                                 corpus::oneLine(line.line),
                                 line.item_name.trimmed(),
                                 line.item_class.id);
            }
            counts << QString("  %1: %2 of %3 have a side").arg(kind).arg(decided).arg(asked);
        }
        return counts + each;
    }

} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    if (argc != 4) {
        std::fprintf(stderr, "usage: corpus_gamedata <repoe-dir> <payloads-dir> <out-dir>\n");
        return 2;
    }
    const QDir repoe(QString::fromLocal8Bit(argv[1]));
    const QDir payloads(QString::fromLocal8Bit(argv[2]));
    const QDir out(QString::fromLocal8Bit(argv[3]));

    const auto whole_data = corpus::loadGameData(repoe);
    const Corpus whole = readCorpus(*whole_data, payloads);

    std::set<QString> pseudo;
    for (const auto &[name, sources] : PseudoModManager::SUMMING_MODS) {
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

    const size_t base_items = cutBaseItems(repoe.filePath("base_items.min.json"),
                                           out.filePath("base_items.min.json"),
                                           base_names);
    const size_t translations = cutTranslations(repoe.filePath("stat_translations.min.json"),
                                                out.filePath("stat_translations.min.json"),
                                                whole,
                                                pseudo);
    const size_t necropolis = cutTranslations(repoe.filePath(
                                                  "stat_translations/necropolis.min.json"),
                                              out.filePath("stat_translations/necropolis.min.json"),
                                              whole,
                                              pseudo);
    writeFile(out.filePath("item_classes.min.json"),
              corpus::readFile(repoe.filePath("item_classes.min.json")));
    writeFile(out.filePath("version.txt"), corpus::readFile(repoe.filePath("version.txt")));
    // After the stat translations: the mods are tried beside the excerpt's.
    const QByteArray bench = corpus::readFile(repoe.filePath("crafting_bench_options.min.json"));
    const std::set<QString> mods = cutMods(repoe.filePath("mods.min.json"),
                                           out.filePath("mods.min.json"),
                                           *whole_data,
                                           whole.asked.sided_lines,
                                           out,
                                           bench);
    const size_t bench_options = cutBenchOptions(bench,
                                                 out.filePath("crafting_bench_options.min.json"),
                                                 mods);

    const auto excerpt_data = corpus::loadGameData(out);
    const Corpus excerpt = readCorpus(*excerpt_data, payloads);
    const QStringList whole_sides = sidesOf(*whole_data, whole.asked.sided_lines);
    const QStringList excerpt_sides = sidesOf(*excerpt_data, excerpt.asked.sided_lines);

    std::printf("game data version: %s\n",
                corpus::readFile(repoe.filePath("version.txt")).trimmed().constData());
    std::printf("base items kept: %zu\n", base_items);
    std::printf("stat translations kept: %zu\n", translations);
    std::printf("necropolis stat translations kept: %zu\n", necropolis);
    std::printf("mods kept: %zu\n", mods.size());
    std::printf("crafting bench options kept: %zu\n", bench_options);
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
