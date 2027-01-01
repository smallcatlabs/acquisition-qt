// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QString>
#include <QStringList>

#include <functional>
#include <optional>
#include <utility>
#include <variant>
#include <vector>

class BuyoutManager;
class GameData;
class Item;

// Where the search form shows a filter. After the top row the groups are the
// trade site's, each under a heading.
enum class FilterGroup { TopForm, Weapon, Armour, Sockets, Requirements, Map, Misc, Mods };
enum class RefreshMode { Immediate, Debounced };

inline const QString kAnyFilterChoice = QStringLiteral("<any>");

struct TextPayload
{
    std::function<QString(const Item &)> value;
};

// Legacy: the kinds of legacy item (itemlegacy/itemlegacy.h), and a choice
// for an item of any kind.
enum class ComboMatchKind { CategoryContains, Rarity, Legacy };
struct ComboPayload
{
    ComboMatchKind matchKind;
    QString anySentinel;
    // What the list offers, the sentinel first. The category list follows
    // the game data (FilterCatalog::SetGameData).
    QStringList choices;
};

struct MinMaxPayload
{
    std::function<double(const Item &)> value;
    std::function<bool(const Item &)> present;
    // What an item without the number counts as: an item without quality
    // is one of quality 0. Without it such an item is within no bound, and
    // matches only a filter that asks none.
    std::optional<double> absent;
};

struct BoolPayload
{
    std::function<bool(const Item &)> predicate;
};

// Which sockets the filter asks: all the item's, or those of some one group of
// linked sockets.
enum class SocketsScope { Item, LinkGroup };
struct SocketsPayload
{
    SocketsScope scope;
};

struct ModsPayload
{};

using FilterPayload
    = std::variant<TextPayload, ComboPayload, MinMaxPayload, BoolPayload, SocketsPayload, ModsPayload>;

struct FilterSpec
{
    FilterSpec(QString id_,
               QString key_,
               QString caption_,
               FilterGroup group_,
               RefreshMode refreshMode_,
               FilterPayload payload_,
               bool buyoutDependent_ = false)
        : id(std::move(id_))
        , key(std::move(key_))
        , caption(std::move(caption_))
        , group(group_)
        , refreshMode(refreshMode_)
        , payload(std::move(payload_))
        , buyoutDependent(buyoutDependent_)
    {}

    // What names the filter outside the program: the trade site's id, group
    // and filter ("weapon_filters.dps"), or one of ours ("acquisition.tab").
    QString id;
    // What names the filter to a caller who has not seen a stored search
    // (ReadFilters, searchjson.h): words in lower case joined by `_`, said
    // once, where the filter is made. Where a row of the local control's
    // `items` says what the filter asks, it is the row's key: that of the
    // column of the item list that shows it (Column::rowKey: `item_level`,
    // `armour`), or the key a row has it under from elsewhere (`category`,
    // `place`, `price`). Otherwise it is the caption in words, with no
    // abbreviation (`required_strength`). A key shared with a row asks the
    // same thing as the row says: the `shared-key` rule of
    // tests/corpusrules.h holds the two together, and a filter that asks
    // something else has another key (`influenced`: a row's `influences`
    // are also those of an item that is fractured or synthesised). Nothing
    // is stored under a key: a stored search has the id.
    QString key;
    QString caption;
    FilterGroup group;
    RefreshMode refreshMode;
    FilterPayload payload;
    // What the filter decides follows the prices, as a column's
    // buyoutDependent() says for its cells (#268): a price change marks
    // every search where the filter is active, and the active one is
    // reconciled as row operations.
    bool buyoutDependent;
};

class FilterCatalog
{
public:
    explicit FilterCatalog(std::vector<FilterSpec> specs);

    // Takes the category choices from the game data, which can arrive after
    // the catalog was built (#386). A form built on the catalog asks for them
    // again (SearchForm::refreshChoices).
    void setGameData(const GameData &gameData);

    qsizetype size() const { return static_cast<qsizetype>(m_specs.size()); }
    bool empty() const { return m_specs.empty(); }
    const FilterSpec &operator[](qsizetype index) const { return m_specs.at(index); }
    // Where the filter with this id is; -1 when there is none.
    qsizetype indexOf(const QString &id) const;
    // Where the filter with this key is; -1 when there is none.
    qsizetype indexOfKey(const QString &key) const;
    auto begin() const { return m_specs.cbegin(); }
    auto end() const { return m_specs.cend(); }
    // The indices of the filters whose decision follows the prices.
    const std::vector<qsizetype> &buyoutDependentIndices() const
    {
        return m_buyout_dependent_indices;
    }

private:
    std::vector<FilterSpec> m_specs;
    std::vector<qsizetype> m_buyout_dependent_indices;
};

const QStringList &rarityChoices();
// The Legacy filter's choice for an item of any kind, and its choices: the
// sentinel, that one, then the name of each kind (LegacyKindName). A search
// is stored with the choice's text, so a kind keeps its name.
inline const QString kAnyLegacyChoice = QStringLiteral("Any legacy");
const QStringList &legacyChoices();
// The category choices are those of `gameData`; SetGameData replaces them.
FilterCatalog buildFilterCatalog(const BuyoutManager &buyoutManager, const GameData &gameData);
