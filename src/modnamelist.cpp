// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "modnamelist.h"

#include <QRegularExpression>

#include <algorithm>
#include <optional>
#include <span>
#include <tuple>
#include <unordered_map>
#include <utility>

#include "gamedata.h"
#include "item.h"
#include "modlinetable.h"
#include "modlist.h"
#include "pseudomods.h"

namespace {

    // Whether `word` is in `text` where a word of it starts.
    bool StartsAWord(const QString &text, const QString &word)
    {
        for (qsizetype at = text.indexOf(word); at >= 0; at = text.indexOf(word, at + 1)) {
            if (at == 0 || !text.at(at - 1).isLetterOrNumber()) {
                return true;
            }
        }
        return false;
    }

    using ItemPointers = std::span<const std::shared_ptr<Item>>;

    // Calls visit(items, lines) for the items, with the table their lines are
    // in. The items of a session share one; where some are of other game data
    // (a test's), it is called for each run of items that share theirs.
    template<typename Visit>
    void ForEachTable(ItemPointers items, Visit &&visit)
    {
        while (!items.empty()) {
            const ModLineTable *table = items.front()->mod_line_table().get();
            const auto end = std::ranges::find_if(items, [table](const auto &item) {
                return item->mod_line_table().get() != table;
            });
            const auto count = static_cast<size_t>(end - items.begin());
            visit(items.first(count), table->read());
            items = items.subspan(count);
        }
    }

    // A name one of an item's lines adds to. `source` is the source's place
    // in StatSources(), or nothing for the name by itself.
    struct NameOfItem
    {
        ModLineTable::ModKey key;
        const ModLineTable::Addend &addend;
        size_t addend_number;
        std::optional<size_t> source;
    };

    // Calls visit(NameOfItem) for each name of each item, once an item
    // however many of its lines add to it, and for the first of them.
    // `last_item` holds by key the last item that had it, counted from 1,
    // and 0 for every key at first: a vector of all keys or a map.
    template<typename LastItem, typename Visit>
    void ForEachName(ItemPointers items,
                     const ModLineTable::Reader &lines,
                     LastItem last_item,
                     Visit &&visit)
    {
        size_t number = 0;
        for (const auto &item : items) {
            ++number;
            const auto once = [&last_item, &visit, number](const NameOfItem &name) {
                if (std::exchange(last_item[name.key], number) != number) {
                    visit(name);
                }
            };
            for (const ItemModLine &line : item->mod_lines()) {
                lines.forEachAddend(line.id,
                                    [&](const ModLineTable::Addend &addend, double, size_t at) {
                                        once({addend.key, addend, at, std::nullopt});
                                        for (size_t source = 0;
                                             addend.has_sources && (source < kModSourceCount);
                                             ++source) {
                                            if ((line.sources & (1U << source)) != 0) {
                                                once({ModLineTable::keyOf(addend.name_id, source),
                                                      addend,
                                                      at,
                                                      source});
                                            }
                                        }
                                    });
            }
        }
    }

} // namespace

void ModNameList::Add(const QString &name)
{
    const QString folded = name.toCaseFolded();
    const auto [entry, added] = m_names.try_emplace(folded);
    if (added || (name < entry->second.spelling)) {
        entry->second.spelling = name;
        entry->second.matched = PseudoMods().contains(name) ? WithPseudo(name).toCaseFolded()
                                                            : folded;
    }
}

void ModNameList::SetNames(const QStringList &names)
{
    m_names.clear();
    for (const QString &name : names) {
        Add(name);
    }
}

void ModNameList::SetGameData(const GameData &game_data)
{
    SetNames(game_data.mod_names());
}

void ModNameList::AddOwnTextNames(const std::vector<std::shared_ptr<Item>> &items)
{
    ForEachTable(items, [this](ItemPointers of_table, const ModLineTable::Reader &lines) {
        // Most of the names are on many items; each is added, and its case
        // folded, once for each way a mod spells it.
        const auto add_each = [&](auto last_item, auto added) {
            ForEachName(of_table, lines, std::move(last_item), [this, &added](const NameOfItem &name) {
                if (!name.source && name.addend.is_known) {
                    return;
                }
                const size_t place = name.addend_number * (kModSourceCount + 1)
                                     + (name.source ? *name.source + 1 : 0);
                if (added[place]) {
                    return;
                }
                added[place] = true;
                Add(name.source ? SourcedName(StatSources()[static_cast<qsizetype>(*name.source)],
                                              name.addend.name)
                                : name.addend.name);
            });
        };
        // A reply of a refresh is a few items beside all the lines of the
        // session, and must cost what it holds and not what they are. A
        // snapshot has more lines than there are distinct ones, and a place
        // for each of those is cheaper than looking one up.
        size_t held = 0;
        for (const auto &item : of_table) {
            held += item->mod_lines().size();
        }
        if (held < lines.lineCount()) {
            add_each(std::unordered_map<ModLineTable::ModKey, size_t>(),
                     std::unordered_map<size_t, bool>());
        } else {
            add_each(std::vector<size_t>(lines.keyEnd(), 0),
                     std::vector<bool>(lines.addendCount() * (kModSourceCount + 1), false));
        }
    });
}

bool ModNameList::contains(const QString &name) const
{
    const QString folded = name.toCaseFolded();
    if (m_names.contains(folded)) {
        return true;
    }
    const auto plain = m_names.find(WithoutSource(folded));
    return plain != m_names.end() && WithoutSource(plain->second.spelling).isEmpty()
           && !PseudoMods().contains(plain->second.spelling);
}

void ModNameList::CountItems(const std::vector<std::shared_ptr<Item>> &items)
{
    for (auto &[folded, name] : m_names) {
        name.items = 0;
    }
    ForEachTable(items, [this](ItemPointers of_table, const ModLineTable::Reader &lines) {
        std::vector<qsizetype> counts(lines.keyEnd(), 0);
        ForEachName(of_table,
                    lines,
                    std::vector<size_t>(lines.keyEnd(), 0),
                    [&counts](const NameOfItem &name) { ++counts[name.key]; });
        for (size_t key = 0; key < counts.size(); ++key) {
            if (counts[key] == 0) {
                continue;
            }
            const auto name = m_names.find(lines.foldedText(static_cast<ModLineTable::ModKey>(key)));
            if (name != m_names.end()) {
                name->second.items += counts[key];
            }
        }
    });
}

QStringList ModNameList::Matches(const QString &query, qsizetype limit) const
{
    static const QRegularExpression space(QStringLiteral("\\s+"));
    const QString typed = query.trimmed().toCaseFolded();
    QStringList terms;
    if (typed.startsWith('~')) {
        terms = typed.sliced(1).split(space, Qt::SkipEmptyParts);
    } else if (!typed.isEmpty()) {
        terms = {typed};
    }
    if (terms.isEmpty()) {
        return {};
    }

    struct Match
    {
        bool sourced;
        qsizetype inside; // terms that start no word of the name
        const Name *name;
        const QString *folded;

        // The order Matches promises (modnamelist.h), first smallest.
        using Key = std::tuple<bool, qsizetype, qsizetype, qsizetype, const QString &>;
        Key key() const { return {sourced, -name->items, inside, name->spelling.size(), *folded}; }
    };
    std::vector<Match> matches;
    for (const auto &[folded, name] : m_names) {
        const QString &text = name.matched;
        const auto holds = [&text](const QString &term) { return text.contains(term); };
        if (std::ranges::all_of(terms, holds)) {
            const auto inside = [&text](const QString &term) { return !StartsAWord(text, term); };
            matches.push_back({!WithoutSource(name.spelling).isEmpty(),
                               std::ranges::count_if(terms, inside),
                               &name,
                               &folded});
        }
    }

    const auto end = matches.begin()
                     + std::clamp<qsizetype>(limit, 0, static_cast<qsizetype>(matches.size()));
    std::partial_sort(matches.begin(), end, matches.end(), [](const Match &a, const Match &b) {
        return a.key() < b.key();
    });
    QStringList names;
    names.reserve(end - matches.begin());
    for (auto match = matches.begin(); match != end; ++match) {
        names << match->name->spelling;
    }
    return names;
}
