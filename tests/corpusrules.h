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
// tst_golden asks these of every reply it compares, one more of what a row
// of the local control and a filter say under one key (sharedKeyViolations),
// and two more of the reply as a whole, which need its text (written out and
// read again; read under a locale whose decimal point is a comma). What it
// finds must be what tests/fixtures/golden-known-violations.txt lists, line
// for line.

#include <QJsonValue>
#include <QRegularExpression>
#include <QString>
#include <QStringList>

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>
#include <variant>
#include <vector>

#include "column.h"
#include "corpusdump.h"
#include "filters/filtermatchers.h"
#include "filters/filterspec.h"
#include "filters/filterstate.h"
#include "item.h"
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
            if (item.note().startsWith('~') && !item.HasNotePrice()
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
            for (const auto &[requirement, value] : item.requirements()) {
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
    //                 filter of that key finds the item by. A number: the
    //                 filter asked for it, as bounds, finds the item. A
    //                 flag's filter asked for true finds the item when its
    //                 row says the key, and asked for false when it does
    //                 not.
    //
    // The bounds are the row's number less and more one part in 100,000. A
    // row holds a number that has a fraction to six significant digits
    // (RowValue, column.h), which moves it by half that at the most, and no
    // filter reads a number so near another that the slack would hide a
    // difference. A number's key under which the row has a text (`20
    // (Max)`) is within no bounds in a row either, and is passed over. A
    // text and a text's filter are not ruled: a row's `name` is exact, and
    // the filter finds a part of one.
    //
    // `search` has the columns and the catalogue the reply was read with.
    inline std::vector<Violation> sharedKeyViolations(const Reply &reply, const Search &search)
    {
        constexpr double slack = 1e-5;
        const FilterCatalog &filters = search.catalog();
        std::vector<Violation> found;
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
                // (ItemRow, src/control): nothing for an empty cell.
                const QVariant cell = column->value(item);
                const bool says = !cell.toString().isEmpty();
                const QJsonValue said = says ? RowValue(column->rowKind(), cell) : QJsonValue();
                FilterState asked;
                QString as;
                if (std::holds_alternative<BoolPayload>(spec.payload)) {
                    asked = BoolState{.choice = says};
                    as = says ? "true" : "false";
                } else if (std::holds_alternative<MinMaxPayload>(spec.payload) && said.isDouble()) {
                    const double much = said.toDouble();
                    const double less = much - std::abs(much) * slack;
                    const double more = much + std::abs(much) * slack;
                    asked = MinMaxState{.min = less, .max = more};
                    as = QString("{\"min\": %1, \"max\": %2}").arg(number(less), number(more));
                } else {
                    continue;
                }
                if (!MatchesFilter(item, spec, asked)) {
                    found.push_back(
                        {itemNameFor(reply, at),
                         "shared-key",
                         QString("%1: the row says %2, and the filter %3 asked %4 does not find "
                                 "the item")
                             .arg(key,
                                  says ? oneLine(said.toVariant().toString()) : "nothing",
                                  spec.id,
                                  as)});
                }
            }
        }
        return found;
    }

} // namespace corpus
