// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

// Rules for what the application makes of a real reply (corpusdump.h): what
// must hold of every item, whatever a golden file says.
//
// A golden file says that something changed. It holds a wrong line as
// faithfully as a right one: census.txt printed "items without a category:
// 4" for weeks (#561), and a golden file held `Requires Level {0} in {1}`
// until somebody read it (#677). A rule says that something is wrong, on the
// day the reply is added.
//
// tst_golden asks these of every reply it compares, and two more of the reply
// as a whole, which need its text (written out and read again; read under a
// locale whose decimal point is a comma). What it finds must be what
// tests/fixtures/golden-known-violations.txt lists, line for line. One more
// rule is of what a row of the local control and a filter say under one key
// (sharedKeyDifferences): what breaks it is listed in the same file by its
// kind, once for every reply.

#include <QJsonValue>
#include <QRegularExpression>
#include <QString>
#include <QStringList>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <utility>
#include <variant>
#include <vector>

#include "column.h"
#include "corpusdump.h"
#include "filters/filtermatchers.h"
#include "filters/filterspec.h"
#include "filters/filterstate.h"
#include "filters/modsmatcher.h"
#include "item.h"
#include "modlist.h"
#include "modtable.h"
#include "propertymaps.h"
#include "search.h"

namespace corpus {

    // What breaks a rule, as tests/fixtures/golden-known-violations.txt
    // writes it after the reply's file.
    struct Violation
    {
        // The item's id; for an item sent without one, "item <n>", its place
        // among the reply's items counted from 1; "-" for the reply itself.
        QString item;
        QString rule;
        QString what;

        QString line() const { return item + " | " + rule + " | " + what; }
    };

    inline QString itemNameFor(const Reply &reply, size_t at)
    {
        const QString id = reply.items[at]->id();
        return id.isEmpty() ? QString("item %1").arg(at + 1) : id;
    }

    // The lines of an item's dump under `heading`, which are indented.
    inline QStringList under(const QStringList &item_dump, const QString &heading)
    {
        QStringList found;
        bool inside = false;
        for (const QString &line : item_dump) {
            if (!line.startsWith("  ")) {
                inside = (line == heading);
            } else if (inside) {
                found << line.mid(2);
            }
        }
        return found;
    }

    // What a person is shown of an item, or copies: its name, its tooltip
    // and the text Copy for Path of Building writes. Not the names its
    // properties and requirements are kept under, which hold the game's
    // placeholders by design ("Weapon Range: {0} metres").
    inline QStringList shownText(const QStringList &item_dump)
    {
        return QStringList{item_dump.value(0)} + under(item_dump, "tooltip:")
               + under(item_dump, "path of building:");
    }

    // The different pieces of `lines` that `pattern` finds, on one line.
    inline QString piecesOf(const QStringList &lines, const QRegularExpression &pattern)
    {
        QStringList found;
        for (const QString &line : lines) {
            auto matches = pattern.globalMatch(line);
            while (matches.hasNext()) {
                const QString piece = matches.next().captured(0);
                if (!found.contains(piece)) {
                    found << piece;
                }
            }
        }
        return found.join(' ');
    }

    // The rules of one item. Each is named for the known-violations file;
    // the numbers are of the defects a rule would have flagged on the day
    // the reply was added.
    //
    //   category      every item has a category (#561: 288 of one account's
    //                 items had none, of four causes; #562).
    //   placeholder   no shown text holds a placeholder of the game's that
    //                 was not filled, `{0}` (#677).
    //   markup        no shown text holds the game's markup: `<name>{text}`
    //                 or `[id|text]` (#391, #420).
    //   note          a note that begins `~` is one of three things: a
    //                 price, the game's "do not index", or text the log says
    //                 is no price. A fourth, read as nothing and said
    //                 nowhere, is a price the user set and does not get
    //                 (#563, #663, #664).
    //   category-list an item's category is one the Category filter's list
    //                 offers and finds it by: a category nobody can choose
    //                 is no category to a search (#779).
    //   map-tier      a map has a tier, which the Map Tier filter reads, and
    //                 nothing but a map has one (#669: a blighted map was
    //                 found by no tier; #920: so was a map the game names
    //                 without one).
    //   gem           an item in a gem's frame is a gem, and a gem is in a
    //                 gem's frame (#562: Energy Blade, the gem, was a
    //                 sword).
    //   requirement   every requirement of an item is the number its filter
    //                 reads (#263: they arrive in two spellings, and the
    //                 filter read one).
    //   logged        the application has nothing to say at warning or
    //                 above about a real item, but that a note is no price
    //                 (#560).
    //
    // The reply was read with the application's filters (readReply's
    // `filters`): three of the rules are of what a filter reads.
    inline std::vector<Violation> itemViolations(const Reply &reply)
    {
        static const QRegularExpression placeholder(R"(\{\d+(:[^{}]*)?\})");
        static const QRegularExpression markup(
            R"((<|&lt;)[A-Za-z_:,0-9 ]+(>|&gt;)\{[^{}]*\}?|\[[^\[\]|]*\|[^\[\]]*\])");
        static const std::array<std::pair<const char *, const char *>, 4> requirement_filters{{
            {"Level", "req_filters.lvl"},
            {"Str", "req_filters.str"},
            {"Dex", "req_filters.dex"},
            {"Int", "req_filters.int"},
        }};
        static const QString no_price = "is not read as a price";

        std::vector<Violation> found;
        for (size_t at = 0; at < reply.items.size(); ++at) {
            const Item &item = *reply.items[at];
            const QString name = itemNameFor(reply, at);
            const auto violates = [&found, &name](const char *rule, const QString &what) {
                found.push_back({name, rule, oneLine(what)});
            };

            if (item.category().isEmpty()) {
                violates("category",
                         QString("%1 (frame type %2)").arg(item.typeLine()).arg(frameNumber(item)));
            }

            const QStringList shown = shownText(reply.item_dumps[at]);
            if (const QString pieces = piecesOf(shown, placeholder); !pieces.isEmpty()) {
                violates("placeholder", pieces);
            }
            if (const QString pieces = piecesOf(shown, markup); !pieces.isEmpty()) {
                violates("markup", pieces);
            }

            const QStringList logged = reply.logged.built[at] + reply.logged.written[at];
            if (item.note().startsWith('~') && !item.hasNotePrice()
                && logged.filter(no_price).isEmpty()) {
                violates("note", item.note());
            }

            if (!reply.item_dumps[at].contains("filters:")) {
                qFatal("the rules are asked of a reply that was read with the filters");
            }
            const QStringList filters = under(reply.item_dumps[at], "filters:");
            // The number the filter with this id reads, as the dump writes
            // it; empty when it reads none, or zero.
            const auto read_by = [&filters](const QString &id) {
                const QStringList lines = filters.filter(
                    QRegularExpression("^" + QRegularExpression::escape(id) + " = "));
                return lines.isEmpty() ? QString() : lines.first().section(" = ", 1);
            };
            // The choices of the Category list that find the item. Its own
            // category must be one of them: a set it belongs to, "Any
            // Accessory", is another choice.
            const QStringList choices = filters
                                            .filter(
                                                QRegularExpression("^type_filters\\.category: "))
                                            .value(0)
                                            .section(": ", 1)
                                            .split("; ");
            if (!item.category().isEmpty()
                && !choices.contains(item.category(), Qt::CaseInsensitive)) {
                violates("category-list", item.category());
            }

            const bool map = (item.category() == "maps");
            const bool tier = !read_by("map_filters.map_tier").isEmpty();
            if (map != tier) {
                violates("map-tier", item.typeLine());
            }

            const bool gem_frame = (item.frameType() == poe::FrameType::Gem);
            const bool gem = item.category().endsWith(" gems");
            if (gem_frame != gem) {
                violates("gem",
                         QString("%1: frame type %2, category '%3'")
                             .arg(item.typeLine())
                             .arg(frameNumber(item))
                             .arg(item.category()));
            }

            QStringList unread;
            for (const auto &[requirement, value] : requirementsOf(item)) {
                const auto filter = std::ranges::find(requirement_filters,
                                                      requirement,
                                                      [](const auto &pair) {
                                                          return QString(pair.first);
                                                      });
                if (filter == requirement_filters.end()) {
                    unread << requirement;
                } else if ((value != 0) && (read_by(filter->second) != number(value))) {
                    unread << QString("%1 %2, where %3 reads %4")
                                  .arg(requirement)
                                  .arg(value)
                                  .arg(filter->second,
                                       read_by(filter->second).isEmpty() ? QString("none")
                                                                         : read_by(filter->second));
                }
            }
            if (!unread.isEmpty()) {
                violates("requirement", unread.join(", "));
            }

            for (const QString &line : logged) {
                if (!line.contains(no_price)) {
                    violates("logged", line);
                }
            }
        }
        return found;
    }

    // The rule of a key that a column of the item list and a filter of the
    // search form share (Column::rowKey, FilterSpec::key). The local control
    // asks an item's row under the key with its argument `items`, and the
    // filter under the same key with `search` (#998), so the two must mean
    // one thing: a query tried on the rows and then opened as a search tab
    // shows the same items.
    //
    //   shared-key    what an item's row says under the key is what the
    //                 filter of that key reads of the item: asked for what
    //                 the row says, the filter finds the item, and where
    //                 the row says nothing, the filter reads nothing.
    //
    // A filter is asked as its kind is asked, and reads nothing as its kind
    // does (sharedKeyAnswer). The kinds are the whole of the rule's cases:
    //
    //   a range   Asked for the row's number, as bounds, it finds the item.
    //             It reads nothing where, asked for every number there is,
    //             it does not find the item. A filter that says what an
    //             item without the number counts as (MinMaxPayload::absent)
    //             finds every item at some number, and reads nothing where
    //             that is the number: asked for exactly it, it finds the
    //             item.
    //   a flag    Asked for true, it finds the item. It reads nothing
    //             where, asked for false, it finds the item.
    //   a text    Asked for the row's whole text, it finds the item: a
    //             filter that finds a part of a text finds the whole. It
    //             reads nothing where the text it searches is empty. No
    //             question says that, since every text holds the empty one,
    //             so the text is read as the filter reads it
    //             (TextPayload::value).
    //   a list    Asked for the row's text as its choice, it finds the
    //             item. It reads nothing where no choice of its list finds
    //             the item.
    //
    // The sockets and the modifiers are asked in forms that no row says: a
    // key shared with one of those filters breaks the rule by being shared.
    //
    // The bounds are the row's number less and more one part in 100,000. A
    // row holds a number that has a fraction to six significant digits
    // (rowValue, column.h), which moves it by half that at the most, and no
    // filter reads a number so near another that the slack would hide a
    // difference. Where a row has a text under a range's key (`20 (Max)`),
    // its number is the first one written in the text, which is the number
    // a reader takes from it; a text without a number says none.
    //
    // What breaks the rule is a difference, and is of a kind: what the row
    // says and what the filter reads, without the item's own values. The
    // kinds there are today are listed, each once, with the items of every
    // reply counted (tests/fixtures/golden-known-violations.txt, the lines
    // that begin `*`).

    // What a filter answers the rule `shared-key` for one item.
    struct SharedKeyAnswer
    {
        // Whether what the row says and what the filter reads are one thing.
        bool same = false;
        // What the filter was asked, as a caller writes it. Empty where
        // nothing was asked for the row: it says nothing, or no number.
        QString asked;
        // What the filter reads of the item, for whoever reads a difference:
        // with the item's own values (`20`), and without them (`a number`).
        QString reads;
        QString reads_a;
    };

    // Asks the filter `spec` what the row of `item` says under the filter's
    // key, which is `said`: undefined where the row says nothing.
    inline SharedKeyAnswer sharedKeyAnswer(const Item &item,
                                           const FilterSpec &spec,
                                           const QJsonValue &said)
    {
        constexpr double slack = 1e-5;
        const bool says = !said.isUndefined();
        const QString text = said.toVariant().toString();
        const auto finds = [&item, &spec](const FilterState &state) {
            return matchesFilter(item, spec, state);
        };
        const auto quoted = [](const QString &what) { return "'" + oneLine(what) + "'"; };

        if (const auto *flag = std::get_if<BoolPayload>(&spec.payload)) {
            const QString holds = flag->predicate(item) ? "true" : "false";
            return {finds(BoolState{.choice = says}), says ? "true" : "", holds, holds};
        }
        if (const auto *range = std::get_if<MinMaxPayload>(&spec.payload)) {
            static const QRegularExpression written(R"(-?\d+(\.\d+)?)");
            std::optional<double> much;
            if (said.isDouble()) {
                much = said.toDouble();
            } else if (const auto first = written.match(text); first.hasMatch()) {
                much = first.captured(0).toDouble();
            }
            const bool present = range->present(item);
            SharedKeyAnswer answer;
            answer.reads = present ? number(range->value(item)) : "no number";
            answer.reads_a = !present ? "no number" : much ? "another number" : "a number";
            if (much) {
                const double less = *much - std::abs(*much) * slack;
                const double more = *much + std::abs(*much) * slack;
                answer.same = finds(MinMaxState{.min = less, .max = more});
                answer.asked = QString("{\"min\": %1, \"max\": %2}").arg(number(less), number(more));
            } else if (range->absent) {
                answer.same = finds(MinMaxState{.min = range->absent, .max = range->absent});
            } else {
                // Every number is at least the least there is.
                answer.same = !finds(
                    MinMaxState{.min = std::numeric_limits<double>::lowest(), .max = std::nullopt});
            }
            return answer;
        }
        if (const auto *searched = std::get_if<TextPayload>(&spec.payload)) {
            const QString read = searched->value(item);
            if (!says) {
                return {read.isEmpty(), "", quoted(read), "a text"};
            }
            return {finds(TextState{.query = text}),
                    quoted(text),
                    read.isEmpty() ? "nothing" : quoted(read),
                    read.isEmpty() ? "nothing" : "a text that does not hold it"};
        }
        if (const auto *list = std::get_if<ComboPayload>(&spec.payload)) {
            const QStringList choices = choicesThatFind(item, *list);
            if (!says) {
                return {choices.isEmpty(), "", quoted(choices.join("; ")), "a choice"};
            }
            return {finds(chosen(*list, text)),
                    quoted(text),
                    choices.isEmpty() ? "nothing" : quoted(choices.join("; ")),
                    choices.isEmpty() ? "nothing" : "another choice"};
        }
        return {false, "", "what no row says", "what no row says"};
    }

    // What breaks the rule `shared-key`: an item under a key.
    struct SharedKeyDifference
    {
        // As a violation names an item (itemNameFor).
        QString item;
        // "<key>: the row says <what>, and the filter <id> reads <what>",
        // without the item's own values: `a number`, `a text`, `nothing`.
        QString kind;
        // The same with the item's own values, and with what the filter was
        // asked where it was asked for what the row says.
        QString what;
    };

    // `search` has the columns and the catalogue the reply was read with.
    inline std::vector<SharedKeyDifference> sharedKeyDifferences(const Reply &reply,
                                                                 const Search &search)
    {
        const FilterCatalog &filters = search.catalog();
        std::vector<SharedKeyDifference> found;
        for (size_t at = 0; at < reply.items.size(); ++at) {
            const Item &item = *reply.items[at];
            for (const auto &column : search.columns()) {
                const QString key = column->rowKey();
                const qsizetype index = filters.indexOfKey(key);
                if (index < 0) {
                    continue;
                }
                const FilterSpec &spec = filters[index];
                // What the row says under the key, as a row reads a column
                // (itemRow, src/control): nothing for an empty cell.
                const QVariant cell = column->value(item);
                const bool says = !cell.toString().isEmpty();
                const QJsonValue said = says ? rowValue(column->rowKind(), cell)
                                             : QJsonValue(QJsonValue::Undefined);
                const SharedKeyAnswer answer = sharedKeyAnswer(item, spec, said);
                if (answer.same) {
                    continue;
                }
                const QString text = said.toVariant().toString();
                const QString says_a = !says             ? "nothing"
                                       : said.isBool()   ? "true"
                                       : said.isDouble() ? "a number"
                                                         : "a text";
                const QString says_what = !says             ? "nothing"
                                          : said.isString() ? "'" + oneLine(text) + "'"
                                                            : text;
                const QString sentence = "%1: the row says %2, and the filter %3 %4";
                found.push_back(
                    {itemNameFor(reply, at),
                     sentence.arg(key, says_a, spec.id, "reads " + answer.reads_a),
                     sentence.arg(key,
                                  says_what,
                                  spec.id,
                                  answer.asked.isEmpty()
                                      ? "reads " + answer.reads
                                      : QString("asked %1 does not find the item: it reads %2")
                                            .arg(answer.asked, answer.reads))});
            }
        }
        return found;
    }

    // The rule of the sums a search asks for (#1003): for every item and every
    // name, what ModSum gives is what filing the item's lines one by one
    // gives (filedLineByLine), to the last bit and the sign of a zero, and
    // it is nothing exactly where no line is filed under the name. Asked is
    // every name any of the items has, by itself and under each source,
    // spelled in capitals too, and a name none has: an item is asked for far
    // more names it lacks than names it has. The table the golden files
    // print (modTableOf) is held against the same.
    //
    // Gives a line for each difference. `items` were built from `game_data`.
    inline QStringList modSumDifferences(const GameData &game_data, const Items &items)
    {
        const auto said = [](std::optional<double> sum) {
            return sum ? QString("%1 (bits %2)")
                             .arg(*sum, 0, 'g', 17)
                             .arg(std::bit_cast<std::uint64_t>(*sum), 0, 16)
                       : QString("nothing");
        };
        QStringList found;
        std::vector<ModTable> filed;
        std::set<QString> names{QStringLiteral("# to a Modifier no Item has")};
        for (const auto &item : items) {
            const ModTable &table = filed.emplace_back(filedLineByLine(game_data, *item));
            const ModTable printed = modTableOf(*item);
            const auto lines_of = [&said](const ModTable &sums) {
                std::map<QString, QString> lines;
                for (const auto &[name, sum] : sums) {
                    lines.emplace(name, said(sum));
                }
                return lines;
            };
            if (lines_of(printed) != lines_of(table)) {
                found << item->id() + ": the table printed is not the lines filed one by one";
            }
            for (const auto &[name, sum] : table) {
                names.insert(name);
                if (withoutSource(name).isEmpty()) {
                    for (const QString &source : statSources()) {
                        names.insert(sourcedName(source, name));
                    }
                }
            }
        }
        for (const QString &name : names) {
            for (const QString &asked : {name, name.toUpper()}) {
                ModSum sum(asked);
                for (size_t at = 0; at < items.size(); ++at) {
                    const auto entry = filed[at].find(asked);
                    const QString expected = said(
                        entry != filed[at].end() ? std::optional(entry->second) : std::nullopt);
                    if (const QString given = said(sum.of(*items[at])); given != expected) {
                        found << QString("%1: '%2' is %3, and its lines sum to %4")
                                     .arg(items[at]->id(), oneLine(asked), given, expected);
                    }
                }
            }
        }
        return found;
    }

} // namespace corpus
