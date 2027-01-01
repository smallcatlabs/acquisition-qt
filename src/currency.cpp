// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2014 Ilya Zhuravlev

#include "currency.h"

#include <utility>

namespace {

    // The ranks in the table are the order of the currencies' values in the
    // challenge league of November 27, 2026 (the maintainer's economy
    // snapshot, #38), equal values ordered by their Standard values. They
    // are an approximation: values move, and differ between leagues.

    // Offered by the game's price dialog but with no market value in that
    // snapshot (the Goddess offerings are not currencies): they share this
    // rank, below every ranked currency, a later row above an earlier one
    // (Currency::sortKey).
    constexpr int kUnrankedRank = 1;

    // No longer in the game (Cartographer's Chisel, Perandus Coin, Silver
    // Coin, the Engineer's Orbs) or no longer something an item can be
    // priced in (Facetor's Lens). They keep their rows, so that a stored
    // price in them still reads, and sort below every other currency, a
    // later row above an earlier one.
    constexpr int kRemovedRank = 0;

    // Empty but not null: a tag is bound into NOT NULL columns, and "no
    // currency" has always been stored as "".
    const QString kEmpty("");

} // namespace

CurrencyTable::CurrencyTable(std::vector<CurrencyInfo> rows)
    : m_rows(std::move(rows))
{}

const CurrencyTable &CurrencyTable::defaultTable()
{
    // The first 19 rows are the currencies the application has always had,
    // in their old order, with their stored tags; the history is positional,
    // so new currencies are appended. The words include the game's own
    // (trade-ground-truth T9). A Jeweller's price is written with the game's
    // word and stored under its old tag (#426); the other eighteen are
    // written with their tags. The ranks are explained above (#38). Wisdom
    // values are the currency dialog's (Scroll of Wisdom equivalents). Only
    // the first 19 were ever offered for a price: nothing says the forum
    // reads the others' words (T32: the trade site does not read `facetors`
    // at all). Three of the 19 are no longer in the game and are retired
    // (#590).
    using enum CurrencyUse;
    // clang-format off
    static const CurrencyTable table({
        {"alt", "Orb of Alteration", {"alt", "alts", "alteration", "alterations"}, 11, 0, Offered},
        {"fuse", "Orb of Fusing", {"fusing", "fuse", "fuses", "fusings"}, 9, 0, Offered},
        {"alch", "Orb of Alchemy", {"alch", "alchs", "alchemy"}, 7, 0, Offered},
        {"chaos", "Chaos Orb", {"chaos"}, 22, 0, Offered},
        {"gcp", "Gemcutter's Prism", {"gcp", "gcps", "gemcutter", "gemcutters"}, 26, 0, Offered},
        // `exal` is typed by hand, not written by the game: the trade site
        // lists `~price 5 exal` at 5 Exalted Orbs (T16), so the word is read
        // here too (#664). For that word alone: how loosely the site matches
        // a currency word is not established.
        {"exa", "Exalted Orb", {"exalted", "exa", "exal"}, 23, 0, Offered},
        {"chrom", "Chromatic Orb", {"chrome", "chrom", "chromes", "chromatic", "chromatics"}, 25, 0, Offered},
        {"jew", "Jeweller's Orb", {"jewellers", "jew", "jewel", "jewels", "jeweler", "jewelers"}, 2, 0, Offered, "jewellers"},
        {"chance", "Orb of Chance", {"chance"}, 18, 0, Offered},
        {"chisel", "Cartographer's Chisel", {"chisel", "chisels", "cartographer", "cartographers"}, kRemovedRank, 0, Retired},
        {"scour", "Orb of Scouring", {"scour", "scours", "scouring"}, 19, 0, Offered},
        {"blessed", "Blessed Orb", {"blessed"}, 6, 0, Offered},
        {"regret", "Orb of Regret", {"regret", "regrets"}, 21, 0, Offered},
        {"regal", "Regal Orb", {"regal", "regals"}, 13, 0, Offered},
        {"divine", "Divine Orb", {"divine", "divines"}, 32, 0, Offered},
        {"vaal", "Vaal Orb", {"vaal"}, 17, 0, Offered},
        {"coin", "Perandus Coin", {"coin", "coins", "perandus", "p", "shekel"}, kRemovedRank, 0, Retired},
        {"mirror", "Mirror of Kalandra", {"mirror", "mir"}, 33, 0, Offered},
        {"silver", "Silver Coin", {"silver"}, kRemovedRank, 0, Retired},
        // Added from T9, to read notes: the tag is the game's word.
        {"annul", "Orb of Annulment", {"annul"}, 28, 0, NoteOnly},
        {"aug", "Orb of Augmentation", {"aug"}, 14, 0, NoteOnly},
        {"transmute", "Orb of Transmutation", {"transmute"}, 4, 4, NoteOnly},
        {"wisdom", "Scroll of Wisdom", {"wisdom"}, 3, 1, NoteOnly},
        {"portal", "Portal Scroll", {"portal"}, 5, 1, NoteOnly},
        {"scrap", "Armourer's Scrap", {"scrap"}, 10, 2, NoteOnly},
        {"whetstone", "Blacksmith's Whetstone", {"whetstone"}, 8, 4, NoteOnly},
        {"bauble", "Glassblower's Bauble", {"bauble"}, 20, 0, NoteOnly},
        {"offer", "Offering to the Goddess", {"offer"}, kUnrankedRank, 0, NoteOnly},
        {"offer-dedication", "Dedication to the Goddess", {"offer-dedication"}, kUnrankedRank, 0, NoteOnly},
        {"offer-gift", "Gift to the Goddess", {"offer-gift"}, kUnrankedRank, 0, NoteOnly},
        {"offer-tribute", "Tribute to the Goddess", {"offer-tribute"}, kUnrankedRank, 0, NoteOnly},
        {"lesser-ember", "Lesser Eldritch Ember", {"lesser-ember"}, 15, 0, NoteOnly},
        {"greater-ember", "Greater Eldritch Ember", {"greater-ember"}, 24, 0, NoteOnly},
        {"grand-ember", "Grand Eldritch Ember", {"grand-ember"}, 29, 0, NoteOnly},
        {"excep-ember", "Exceptional Eldritch Ember", {"excep-ember"}, 30, 0, NoteOnly},
        {"lesser-echor", "Lesser Eldritch Ichor", {"lesser-echor"}, 12, 0, NoteOnly},
        {"greater-echor", "Greater Eldritch Ichor", {"greater-echor"}, 16, 0, NoteOnly},
        {"grand-echor", "Grand Eldritch Ichor", {"grand-echor"}, 27, 0, NoteOnly},
        {"excep-echor", "Exceptional Eldritch Ichor", {"excep-echor"}, 31, 0, NoteOnly},
        {"facetors", "Facetor's Lens", {"facetors"}, kRemovedRank, 0, NoteOnly},
        {"engineers", "Engineer's Orb", {"engineers"}, kRemovedRank, 0, NoteOnly},
        {"infused-engineers-orb", "Infused Engineer's Orb", {"infused-engineers-orb"}, kRemovedRank, 0, NoteOnly},
    });
    // clang-format on
    return table;
}

std::optional<size_t> CurrencyTable::findTag(QStringView tag) const
{
    for (size_t row = 0; row < m_rows.size(); ++row) {
        if (m_rows[row].tag == tag) {
            return row;
        }
    }
    return std::nullopt;
}

std::optional<size_t> CurrencyTable::findWord(QStringView word) const
{
    for (size_t row = 0; row < m_rows.size(); ++row) {
        for (const QString &known : m_rows[row].words) {
            if (word.compare(known, Qt::CaseInsensitive) == 0) {
                return row;
            }
        }
    }
    return std::nullopt;
}

Currency Currency::atRow(size_t row)
{
    return Currency(static_cast<CurrencyType>(row + 1));
}

Currency Currency::fromTag(const QString &tag)
{
    const auto row = CurrencyTable::defaultTable().findTag(tag);
    return row ? atRow(*row) : Currency();
}

Currency Currency::fromWord(QStringView word)
{
    const auto &table = CurrencyTable::defaultTable();
    auto row = table.findWord(word);
    if (!row) {
        const qsizetype hyphen = word.indexOf(u'-');
        if (hyphen > 0) {
            row = table.findWord(word.first(hyphen));
        }
    }
    return row ? atRow(*row) : Currency();
}

const CurrencyInfo *Currency::info() const
{
    const auto &table = CurrencyTable::defaultTable();
    const int row = static_cast<int>(type) - 1;
    if ((row < 0) || (static_cast<size_t>(row) >= table.size())) {
        return nullptr;
    }
    return &table.at(static_cast<size_t>(row));
}

const QString &Currency::asString() const
{
    const CurrencyInfo *info = this->info();
    return info ? info->name : kEmpty;
}

const QString &Currency::asTag() const
{
    const CurrencyInfo *info = this->info();
    return info ? info->tag : kEmpty;
}

const QString &Currency::asWord() const
{
    const CurrencyInfo *info = this->info();
    if (!info) {
        return kEmpty;
    }
    return info->written.isEmpty() ? info->tag : info->written;
}

int Currency::asRank() const
{
    const CurrencyInfo *info = this->info();
    return info ? info->rank : 0;
}

int Currency::sortKey() const
{
    const CurrencyInfo *info = this->info();
    if (!info) {
        return -1;
    }
    // Ranks differ between ranked currencies, so the row only orders the
    // ones that share kUnrankedRank or kRemovedRank: a later row is higher.
    return (info->rank * 1000) + (static_cast<int>(type) - 1);
}
