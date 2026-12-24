// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "modnamelist.h"

#include <QHash>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>
#include <tuple>
#include <utility>

#include "gamedata.h"
#include "item.h"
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

} // namespace

void ModNameList::Add(const QString &name)
{
    const QString folded = name.toCaseFolded();
    const auto [entry, added] = m_names.try_emplace(folded);
    if (added || (name < entry->second.spelling)) {
        entry->second.spelling = name;
        entry->second.matched = PseudoModManager::SUMMING_MODS.contains(name)
                                    ? WithPseudo(name).toCaseFolded()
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
    // Most of the names are on many items; each is added, and its case
    // folded, once.
    QSet<QString> spelled;
    for (const auto &item : items) {
        for (const QString &name : item->own_text_mods()) {
            spelled.insert(name);
        }
    }
    for (const QString &name : std::as_const(spelled)) {
        Add(name);
    }
}

bool ModNameList::contains(const QString &name) const
{
    const QString folded = name.toCaseFolded();
    if (m_names.contains(folded)) {
        return true;
    }
    const auto plain = m_names.find(WithoutSource(folded));
    return plain != m_names.end() && WithoutSource(plain->second.spelling).isEmpty()
           && !PseudoModManager::SUMMING_MODS.contains(plain->second.spelling);
}

void ModNameList::CountItems(const std::vector<std::shared_ptr<Item>> &items)
{
    // By spelling first: a name's case is then folded once for each way
    // the items spell it, not once for each item that has it.
    QHash<QString, qsizetype> spelled;
    for (const auto &item : items) {
        // The table holds a name once, whatever its lines and their case
        // (ModTable), so this counts items.
        for (const auto &[name, value] : item->mod_table()) {
            ++spelled[name];
        }
    }
    for (auto &[folded, name] : m_names) {
        name.items = 0;
    }
    for (const auto &[spelling, count] : spelled.asKeyValueRange()) {
        const auto name = m_names.find(spelling.toCaseFolded());
        if (name != m_names.end()) {
            name->second.items += count;
        }
    }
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
