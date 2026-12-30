// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "control/controlservice.h"

#include <QApplication>
#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMenu>
#include <QRegularExpression>
#include <QSet>
#include <QStringList>
#include <QTextDocumentFragment>
#include <QTimer>
#include <QVariant>

#include <algorithm>
#include <array>
#include <cmath>
#include <expected>
#include <initializer_list>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <unordered_map>
#include <utility>
#include <variant>

#include "bucket.h"
#include "buyoutmanager.h"
#include "column.h"
#include "control/controltools.h"
#include "control/placeselector.h"
#include "control/rowselector.h"
#include "datastore/characterrepo.h"
#include "datastore/stashrepo.h"
#include "filters/filtermatchers.h"
#include "item.h"
#include "itemlegacy/itemlegacy.h"
#include "itemsmanager.h"
#include "locationinventory.h"
#include "poe/realm.h"
#include "refreshworker.h"
#include "search.h"
#include "searchjson.h"
#include "sessionidentity.h"
#include "shop.h"
#include "tradelink.h"
#include "ui/itemtooltiptext.h"
#include "ui/mainwindow.h"

namespace {

    // A value as JSON without a space or a line break.
    QString Compact(const QJsonValue &value)
    {
        const QByteArray listed = QJsonDocument(QJsonArray{value}).toJson(QJsonDocument::Compact);
        return QString::fromUtf8(listed.sliced(1, listed.size() - 2));
    }

    // An answer that is one JSON object, as every tool writes it: a key a
    // line, and where a key holds a list, a line for each thing listed, so
    // that a row of an answer with rows is one line.
    mcp::Called Json(const QJsonObject &object)
    {
        QStringList lines{"{"};
        for (auto key = object.begin(); key != object.end(); ++key) {
            const QString end = (std::next(key) == object.end()) ? "" : ",";
            const QString name = QString("    %1: ").arg(Compact(key.key()));
            const QJsonArray listed = key.value().toArray();
            if (listed.isEmpty()) {
                lines << name + Compact(key.value()) + end;
                continue;
            }
            lines << name + "[";
            for (qsizetype i = 0; i < listed.size(); ++i) {
                lines << "        " + Compact(listed.at(i)) + ((i + 1 < listed.size()) ? "," : "");
            }
            lines << "    ]" + end;
        }
        lines << "}";
        return mcp::Text(lines.join('\n'));
    }

    QString Ended(const RefreshOutcome &outcome)
    {
        if (const auto *completed = std::get_if<CompletedRefresh>(&outcome)) {
            return completed->skipped.empty()
                       ? QString("clean")
                       : QString("completed, %1 skipped").arg(completed->skipped.size());
        }
        return "failed";
    }

    // An argument that is a whole number of 0 or more, or `unless_given`
    // where the call does not give it.
    std::expected<qsizetype, QString> WholeNumber(const QJsonObject &arguments,
                                                  const char *argument,
                                                  qsizetype unless_given)
    {
        const QJsonValue given = arguments.value(argument);
        if (!IsGiven(given)) {
            return unless_given;
        }
        const double number = given.toDouble(-1);
        if ((number < 0) || (number != std::floor(number))) {
            return std::unexpected(QString("`%1` is not a whole number of 0 or more").arg(argument));
        }
        return qsizetype(std::min(number, 1e9));
    }

    // How long a call asks to wait, by its argument `wait`: not at all
    // without it.
    std::expected<std::chrono::seconds, QString> WaitAsked(const QJsonObject &arguments)
    {
        const QJsonValue given = arguments.value(kWaitArgument);
        if (!IsGiven(given)) {
            return std::chrono::seconds(0);
        }
        const double seconds = given.toDouble(-1);
        if ((seconds < 0) || (seconds > kLongestWait) || (seconds != std::floor(seconds))) {
            return std::unexpected(
                QString("`%1` is not a whole number of seconds from 0 to %2: to wait longer, "
                        "call `status` with `%1` again")
                    .arg(kWaitArgument)
                    .arg(kLongestWait));
        }
        return std::chrono::seconds(int(seconds));
    }

    // The rows a call asks for, by its arguments `offset` and `limit`: from
    // the first row, and `limit_unless_given` of them, where it gives
    // neither. A tool that lists no `offset` is given none
    // (mcp::Protocol refuses an argument a tool does not have).
    std::expected<ControlPage, QString> PageAsked(const QJsonObject &arguments,
                                                  qsizetype limit_unless_given)
    {
        const auto offset = WholeNumber(arguments, kOffsetArgument, 0);
        if (!offset) {
            return std::unexpected(offset.error());
        }
        const auto limit = WholeNumber(arguments, kLimitArgument, limit_unless_given);
        if (!limit) {
            return std::unexpected(limit.error());
        }
        ControlPage page;
        page.offset = *offset;
        page.limit = *limit;
        return page;
    }

    // How many rows there are after those answered, of `matched` in all.
    qint64 LeftOut(qint64 matched, const ControlPage &page, qsizetype answered)
    {
        return std::max<qint64>(0, matched - page.offset - answered);
    }

    // What of a call's arguments matched nothing, as every tool answers it
    // under `matched_nothing`: by the argument, and under it by the key, the
    // texts asked that no row has (RowSelector::matchedNothing). An argument
    // of which every text matched is left out, so the answer is {} where
    // nothing is to be said.
    QJsonObject MatchedNothing(std::initializer_list<std::pair<const char *, QJsonObject>> by_key)
    {
        QJsonObject by_argument;
        for (const auto &[argument, nothing] : by_key) {
            if (!nothing.isEmpty()) {
                by_argument.insert(argument, nothing);
            }
        }
        return by_argument;
    }

    // The items a call names by its argument `id`: one id, or a list of
    // them, as a text key of `places` takes one text or a list. None where
    // the call does not give the argument, which then narrows nothing. A
    // list that is empty names no item.
    std::expected<std::optional<QStringList>, QString> IdsAsked(const QJsonObject &arguments)
    {
        const QJsonValue given = arguments.value(kIdArgument);
        if (!IsGiven(given)) {
            return std::nullopt;
        }
        const auto refused = [] {
            return std::unexpected(
                QString("`%1` is neither a text nor a list of texts: items takes `%1`, the id of "
                        "an item as a row of `items` says it, or a list of ids")
                    .arg(kIdArgument));
        };
        if (given.isString()) {
            return QStringList{given.toString()};
        }
        if (!given.isArray()) {
            return refused();
        }
        QStringList ids;
        for (const QJsonValue id : given.toArray()) {
            if (!id.isString()) {
                return refused();
            }
            ids << id.toString();
        }
        return ids;
    }

    // Whether a call asks for its rows in full, by its argument `detail`:
    // `full`, or the argument left out. Anything else is refused in a
    // sentence that names `full` and what it adds, which is `adds`.
    std::expected<bool, QString> FullAsked(const QJsonObject &arguments, const char *adds)
    {
        const QJsonValue given = arguments.value(kDetailArgument);
        if (!IsGiven(given)) {
            return false;
        }
        if (given.toString() != kFullDetail) {
            return std::unexpected(QString("`%1` is `%2` or left out: `%2` adds to %3")
                                       .arg(kDetailArgument, kFullDetail, adds));
        }
        return true;
    }

    // What a column says of an item as a row holds it, by the column's kind
    // (Column::rowKind). A flag's cell holds a mark where the item has the
    // flag, and the row says true. A number's cell is the number: one with a
    // fraction (the DPS columns) is held to six significant digits, which is
    // how the window's item list shows it, since the list has Qt's default
    // delegate, and that writes a number so
    // (QStyledItemDelegate::displayText). A list given a delegate of its own
    // would show another number than a row says, and this is the line to
    // change with it. A number's cell that holds a text is the number where
    // the text is wholly one (`20`, `1.40`) or one followed by `%` (`5.00%`,
    // `26%`), and else stays the text it is (`5/40`). Anything else is the
    // cell's text.
    QJsonValue Shown(Column::RowKind kind, const QVariant &said)
    {
        switch (kind) {
        case Column::RowKind::Flag:
            return true;
        case Column::RowKind::Number: {
            if (said.typeId() == QMetaType::Double) {
                return QString::number(said.toDouble(), 'g', 6).toDouble();
            }
            static const QRegularExpression number("^(-?\\d+(\\.\\d+)?)%?$");
            const QString text = said.toString();
            const QRegularExpressionMatch match = number.match(text);
            return match.hasMatch() ? QJsonValue(match.captured(1).toDouble()) : QJsonValue(text);
        }
        case Column::RowKind::Text:
            break;
        }
        return said.toString();
    }

    // Where a price in force comes from, as a row says it (`price_from`).
    QString PriceFrom(PriceSource source)
    {
        switch (source) {
        case PriceSource::None:
            break;
        case PriceSource::Note:
            return "note";
        case PriceSource::ManualItem:
            return "item";
        case PriceSource::TabName:
            return "tab name";
        case PriceSource::ManualTab:
            return "tab";
        case PriceSource::Unlistable:
            return "unlistable";
        }
        return "none";
    }

    // What an item's row is read from: the item, the place it is shown
    // under, the search of the call, whose columns are the window's and
    // whose catalog spells a category, and the buyout manager, which says
    // where a price in force comes from.
    struct ItemRead
    {
        const Item &item;
        const ItemLocation &place;
        const Search &search;
        const BuyoutManager &buyouts;
    };

    // What a row says of an item that it says nothing of.
    QJsonValue Nothing()
    {
        return QJsonValue(QJsonValue::Undefined);
    }

    // One thing a row says of an item beside what the columns of the
    // window's item list say. A new thing to say of an item, and to select
    // items by, is a row of kItemFields, or a column of the list.
    struct ItemField
    {
        const char *key;
        RowKeyKind kind;
        // Said by a row in full alone (`detail` as `full`). It is read for
        // the selecting all the same, whether the answer is in full or not.
        bool in_full;
        // What the field says of the item, or Nothing().
        QJsonValue (*read)(const ItemRead &of);
    };

    // The table of item fields. What says nothing is left out, the id too:
    // the game sends some items without one (in Path of Exile 2 a skill an
    // item grants, and its supports), and such a row has no `id`.
    constexpr std::array kItemFields{
        ItemField{"id",
                  RowKeyKind::Text,
                  false,
                  [](const ItemRead &of) -> QJsonValue {
                      return of.item.id().isEmpty() ? Nothing() : QJsonValue(of.item.id());
                  }},
        // The place the item is shown under, by its name and by its id,
        // which means that place alone in `places`.
        ItemField{"place",
                  RowKeyKind::Text,
                  false,
                  [](const ItemRead &of) -> QJsonValue { return PlaceName(of.place); }},
        ItemField{"place_id",
                  RowKeyKind::Text,
                  false,
                  [](const ItemRead &of) -> QJsonValue { return of.place.id(); }},
        // What the window says by a colour and by nothing: the item's
        // rarity and its category, each as the list of the filter of that
        // name spells the choice (`type_filters.rarity`,
        // `type_filters.category`), so what a row says can be asked of a
        // search too. An item without a rarity, such as a gem, has no
        // `rarity`, and one whose base type the game data does not have has
        // no `category`.
        ItemField{"rarity",
                  RowKeyKind::Text,
                  false,
                  [](const ItemRead &of) -> QJsonValue {
                      const QString rarity = RarityOf(of.item);
                      return rarity.isEmpty() ? Nothing() : QJsonValue(rarity);
                  }},
        ItemField{"category",
                  RowKeyKind::Text,
                  false,
                  [](const ItemRead &of) -> QJsonValue {
                      const QString category = CategoryOf(of.item, of.search.catalog());
                      return category.isEmpty() ? Nothing() : QJsonValue(category);
                  }},
        // Where the price in force comes from. Left out where there is
        // none, as a column that says nothing is.
        ItemField{"price_from",
                  RowKeyKind::Text,
                  false,
                  [](const ItemRead &of) -> QJsonValue {
                      const PriceSource from = of.buyouts.Effective(of.item).source;
                      return (from == PriceSource::None) ? Nothing() : QJsonValue(PriceFrom(from));
                  }},
        // Why the item is legacy: there for an item that can no longer be
        // made.
        ItemField{"legacy",
                  RowKeyKind::Text,
                  true,
                  [](const ItemRead &of) -> QJsonValue {
                      QJsonArray legacy;
                      for (const ItemLegacy &kind : of.item.legacy()) {
                          legacy.append(
                              QString("%1: %2").arg(LegacyKindName(kind.kind), kind.reason));
                      }
                      return legacy.isEmpty() ? Nothing() : QJsonValue(legacy);
                  }},
        // What the Inf column draws as symbols, in the game's words: there
        // for an item that has any. A key of its own, as `legacy` is: the
        // game text says these and the tooltip's text does not.
        ItemField{"influences",
                  RowKeyKind::Text,
                  true,
                  [](const ItemRead &of) -> QJsonValue {
                      QJsonArray influences;
                      for (const Item::INFLUENCE_TYPES influence : of.item.influences()) {
                          influences.append(Item::InfluenceLine(influence));
                      }
                      return influences.isEmpty() ? Nothing() : QJsonValue(influences);
                  }},
    };

    // How a column's key is asked (rowselector.h), by how its cell is read.
    RowKeyKind KindOf(Column::RowKind kind)
    {
        switch (kind) {
        case Column::RowKind::Number:
            return RowKeyKind::Number;
        case Column::RowKind::Flag:
            return RowKeyKind::Flag;
        case Column::RowKind::Text:
            break;
        }
        return RowKeyKind::Text;
    }

    // What of an item's row is read: some of the fields and some of the
    // columns. A call works it out once for each thing it reads rows for
    // (the answer, the selecting), and no item is then asked what the call
    // does not read.
    struct ItemRowParts
    {
        std::vector<const ItemField *> fields;
        std::vector<const Column *> columns;
    };

    // The parts of an item's row whose key `wanted` says, which is asked a
    // key and whether only a row in full says it. They are the fields of the
    // table and the columns of the search, which are the window's
    // (Search::columns), each under its key (Column::rowKey), which is a
    // word where the heading is an abbreviation: so a column added there is
    // a key here and nothing describes an item a second time. A column whose
    // value is measured from the time of the call (Column::relativeToNow,
    // the date's "3 months ago") is no part of a row: a row says what the
    // item is, not how long ago something was, and no answer holds a value
    // that is another at the next call for nothing changed.
    template<typename Wanted>
    ItemRowParts RowParts(const Search &search, Wanted wanted)
    {
        ItemRowParts parts;
        for (const ItemField &field : kItemFields) {
            if (wanted(QString(field.key), field.in_full)) {
                parts.fields.push_back(&field);
            }
        }
        for (const auto &column : search.columns()) {
            if (!column->relativeToNow() && wanted(column->rowKey(), false)) {
                parts.columns.push_back(column.get());
            }
        }
        return parts;
    }

    // The keys an item's row can have, each with its kind: what the argument
    // `items` can ask (rowselector.h). Every part of a row is one, so a
    // field or a column added is a key of the argument at once.
    std::vector<RowKey> ItemKeys(const Search &search)
    {
        std::vector<RowKey> keys;
        for (const ItemField &field : kItemFields) {
            keys.push_back({field.key, field.kind, QString()});
        }
        for (const auto &column : search.columns()) {
            // Columns of one key are one key.
            if (const QString key = column->rowKey();
                !column->relativeToNow()
                && (std::ranges::find(keys, key, &RowKey::key) == keys.end())) {
                keys.push_back({key, KindOf(column->rowKind()), QString()});
            }
        }
        return keys;
    }

    // An item as a row of an answer, of the parts given: what each says of
    // the item, under its key. What says nothing of the item is left out.
    QJsonObject ItemRow(const ItemRead &of, const ItemRowParts &parts)
    {
        QJsonObject row;
        for (const ItemField *field : parts.fields) {
            if (const QJsonValue said = field->read(of); !said.isUndefined()) {
                row.insert(field->key, said);
            }
        }
        for (const Column *column : parts.columns) {
            const QVariant said = column->value(of.item);
            if (said.toString().isEmpty()) {
                continue;
            }
            // Columns of one key are one thing said of the item, and their
            // texts are joined: the second and third of an item's elemental
            // damages.
            const QString key = column->rowKey();
            const auto before = row.constFind(key);
            row.insert(key,
                       (before == row.constEnd())
                           ? Shown(column->rowKind(), said)
                           : QJsonValue(before->toVariant().toString() + ", " + said.toString()));
        }
        return row;
    }

    // The item as text, in a rendering the window has: sections of lines,
    // a line of dashes between them. Where the window offers "Copy for PoB"
    // (Item::Wearable) it is what that copies, the game's own text of an
    // item, which names the kind of each line and says the sockets, the item
    // level and the influences. That text is written for no other item, so
    // any other is said as the window's tooltip says it, without the
    // tooltip's colours and with the game text's dashes where the tooltip
    // rules a line.
    QString ItemText(const Item &item)
    {
        if (item.Wearable()) {
            return item.GameText();
        }
        static const QRegularExpression ruled("\n{2,}");
        return QTextDocumentFragment::fromHtml(GenerateItemInfo(item, QString(), false))
            .toPlainText()
            .replace(ruled, "\n--------\n");
    }

    // The modifiers a search asks for by name: the stat of each row that
    // takes part in the stat filters, once, in the order asked. None where
    // those filters are switched off.
    QStringList ModsAsked(const Search &search)
    {
        QStringList mods;
        for (qsizetype index = 0; index < search.filterStateCount(); ++index) {
            const auto *state = std::get_if<ModsState>(&search.filterStateAt(index));
            if (!state || !search.TakesPart(index)) {
                continue;
            }
            for (const StatGroup &group : state->groups) {
                for (const ModRow &row : group.rows) {
                    if (group.takesPart() && row.takesPart() && !mods.contains(row.mod)) {
                        mods.append(row.mod);
                    }
                }
            }
        }
        return mods;
    }

    // What an item has of each of `mods`, under the name asked for: the
    // number the stat filters read (the matcher of ModsState). One the item
    // lacks is left out.
    QJsonObject ModValues(const Item &item, const QStringList &mods)
    {
        QJsonObject values;
        for (const QString &mod : mods) {
            if (const auto stat = item.mod_table().find(mod); stat != item.mod_table().end()) {
                values.insert(mod, Shown(Column::RowKind::Number, stat->second));
            }
        }
        return values;
    }

    // What the user has open in front of the window, and has to answer or
    // close before a click reaches the window: a popup, such as a menu or
    // the list of a box, or a modal dialog. It is named for a refusal, by
    // its title where it has one. None where nothing is open.
    std::optional<QString> OpenInFrontOfTheWindow()
    {
        const auto named = [](const QWidget &open, const QString &kind) {
            const QString title = open.windowTitle();
            return title.isEmpty() ? QString("a %1").arg(kind)
                                   : QString("the %1 `%2`").arg(kind, title);
        };
        // A popup first: it is in front of a dialog that opened it.
        if (const QWidget *popup = QApplication::activePopupWidget()) {
            return named(*popup, qobject_cast<const QMenu *>(popup) ? "menu" : "list");
        }
        if (const QWidget *modal = QApplication::activeModalWidget()) {
            return named(*modal, "dialog");
        }
        return std::nullopt;
    }

} // namespace

ControlService::ControlService(const SessionIdentity &identity,
                               const ItemsManager &items_manager,
                               const BuyoutManager &buyout_manager,
                               const RefreshWorker &items_worker,
                               const Shop &shop,
                               StashRepo &stashes,
                               CharacterRepo &characters,
                               MainWindow &main_window,
                               QObject *parent)
    : QObject(parent)
    , m_identity(identity)
    , m_items_manager(items_manager)
    , m_buyout_manager(buyout_manager)
    , m_items_worker(items_worker)
    , m_shop(shop)
    , m_stashes(stashes)
    , m_characters(characters)
    , m_main_window(main_window)
{
    connect(&items_manager,
            &ItemsManager::RefreshFinished,
            this,
            [this](const RefreshOutcome &outcome) {
                m_last_refresh = Ended(outcome);
                m_last_refresh_ended = QDateTime::currentDateTimeUtc();
                // After both are written: a call that waited says them.
                lookForIdleNext();
            });
    // The stored items are loaded: the first of these says so, and every
    // later one is of a refresh, whose end is heard above.
    connect(&items_manager, &ItemsManager::ItemsRefreshed, this, &ControlService::lookForIdleNext);
}

bool ControlService::isIdle() const
{
    return m_items_worker.isInitialized() && !m_items_worker.isRefreshing();
}

void ControlService::answerWhenIdle(std::chrono::seconds wait,
                                    std::function<mcp::Called()> says,
                                    mcp::Protocol::Answer answer)
{
    if ((wait.count() == 0) || isIdle()) {
        answer(says());
        return;
    }
    const quint64 id = ++m_last_waiting_id;
    m_waiting.push_back({id, std::move(says), std::move(answer)});
    // The time is up, if the call still waits then: one that was answered
    // or dropped meanwhile is not in the list, and nothing is done.
    QTimer::singleShot(wait, this, [this, id] {
        const auto found = std::ranges::find(m_waiting, id, &Waiting::id);
        if (found == m_waiting.end()) {
            return;
        }
        // Out of the list before it is answered, as below.
        const Waiting held = std::move(*found);
        m_waiting.erase(found);
        held.answer(held.says());
    });
}

void ControlService::answerIfIdle()
{
    if (!isIdle()) {
        return;
    }
    // Out of the list before any is answered: an answer is the caller's
    // code, and a call it made from there would be one of the next list.
    for (const Waiting &held : std::exchange(m_waiting, {})) {
        held.answer(held.says());
    }
}

void ControlService::lookForIdleNext()
{
    QMetaObject::invokeMethod(this, &ControlService::answerIfIdle, Qt::QueuedConnection);
}

void ControlService::dropWaiting()
{
    m_waiting.clear();
}

void ControlService::call(const mcp::Tool &tool,
                          const QJsonObject &arguments,
                          mcp::Protocol::Answer answer)
{
    const ControlTool *known = FindControlTool(tool.name);
    if (!known) {
        answer(mcp::Text(QString("there is no tool `%1`").arg(tool.name), true));
        return;
    }
    // A tool that changes the window's search tabs is refused while the user
    // has a dialog or a menu open. What is open waits in an event loop of
    // its own, which goes on answering the control. The dialog that renames
    // a search tab, and a tab's menu, hold their tab by its place among the
    // tabs: with a tab closed meanwhile they would rename or delete another,
    // or none. And whatever is open, the tab shown and its filters would
    // change under it, which no click of the user's can do then. This is
    // the one place that says so, for every tool of the kind: the window's
    // handlers are not taught it one by one.
    if (known->kind == ControlKind::ActOnSearchTabs) {
        if (const auto open = OpenInFrontOfTheWindow()) {
            answer(mcp::Text(
                QString("Acquisition has %1 open, which is the user's to answer or close: `%2` "
                        "changes the window's search tabs, so it does nothing meanwhile, and "
                        "nothing was changed. Call it again once the user has closed it")
                    .arg(*open, known->name),
                true));
            return;
        }
    }
    // No default: a tool of the table that is not done here does not compile.
    switch (known->id) {
    case ControlToolId::Status:
        status(arguments, std::move(answer));
        return;
    case ControlToolId::Places:
        answer(places(arguments));
        return;
    case ControlToolId::Refresh:
        refresh(arguments, std::move(answer));
        return;
    case ControlToolId::Check:
        answer(check(arguments));
        return;
    case ControlToolId::Items:
        answer(items(arguments));
        return;
    case ControlToolId::Searches:
        answer(searches(arguments));
        return;
    case ControlToolId::OpenSearch:
        answer(openSearch(arguments));
        return;
    case ControlToolId::CloseSearch:
        answer(closeSearch(arguments));
        return;
    case ControlToolId::Help:
        answer(help(arguments));
        return;
    }
    answer(mcp::Text(QString("the tool `%1` is not done").arg(tool.name), true));
}

mcp::Called ControlService::help(const QJsonObject &arguments) const
{
    if (const auto said = ControlHelpAnswer(arguments)) {
        return *said;
    }
    // The topic that the table of the tools does not hold (kFiltersTopic):
    // the filters a search can ask, printed from the window's.
    const auto filters = m_main_window.DescribeSearchFilters();
    return mcp::Text(filters ? *filters : filters.error(), !filters);
}

void ControlService::status(const QJsonObject &arguments, mcp::Protocol::Answer answer)
{
    const auto wait = WaitAsked(arguments);
    if (!wait) {
        answer(mcp::Text(wait.error(), true));
        return;
    }
    answerWhenIdle(*wait, [this] { return status(); }, std::move(answer));
}

mcp::Called ControlService::status() const
{
    QJsonObject answer{{"account", m_identity.account()},
                       {"realm", m_identity.realm()},
                       {"league", m_identity.league()},
                       {"status", m_main_window.StatusLine()},
                       {"items_loaded", m_items_worker.isInitialized()},
                       {"refresh_running", m_items_worker.isRefreshing()},
                       {"last_refresh", m_last_refresh}};
    // When that refresh ended, written as a place's `fetched` is: by it a
    // caller tells the refresh it asked for from one before it, which
    // `last_refresh` alone reads the same for.
    if (m_last_refresh_ended.isValid()) {
        answer.insert("last_refresh_ended", m_last_refresh_ended.toString(Qt::ISODate));
    }
    // Whether a refresh that ends clean posts the forum shop
    // (Shop::OnRefreshFinished), also one a tool starts. A session whose
    // realm serves no stashes has no shop to post (#643), whatever the
    // setting says, which every session shares.
    if (poe::RealmServes(m_identity.realm(), poe::RealmService::Stashes)) {
        answer.insert("automatic_shop_update", m_shop.auto_update());
    }
    return Json(answer);
}

PlaceFacts ControlService::placeFacts() const
{
    // An item is of the place it is shown under. What is held of each place
    // is gathered in one pass over the published collection, as a snapshot's
    // consumer may (ItemsManager::items), at the first place asked for: a
    // call that answers no row and selects by no count makes no pass. It is
    // how many items there are, and the ids they were fetched by
    // (ItemLocation::fetch_id): the place's own, and for a map or unique
    // tab, whose items are its children's, the id of each child that holds
    // one.
    struct Held
    {
        int items = 0;
        std::set<QString> fetched_by = {};
    };
    using HeldByPlace = std::map<LocationInventory::Key, Held>;
    const auto gathered = std::make_shared<std::optional<HeldByPlace>>();
    const auto held = [this, gathered](const ItemLocation &place) -> const Held & {
        if (!*gathered) {
            gathered->emplace();
            for (const auto &item : m_items_manager.items()) {
                Held &of_place = (**gathered)[LocationInventory::KeyFor(item->location())];
                ++of_place.items;
                of_place.fetched_by.insert(item->location().fetch_id());
            }
        }
        static const Held nothing;
        const auto found = (*gathered)->find(LocationInventory::KeyFor(place));
        return (found == (*gathered)->end()) ? nothing : found->second;
    };
    // When a reply was fetched is what the store says (json_fetched_at), and
    // nothing else knows it: a reply is stored as it is accepted (F62), with
    // the time, so the store says it of a refresh of this run as of an
    // earlier one. It is read once, at the first place asked for. A read
    // that fails is logged by the repo, and the rows then say no time.
    using Times = std::unordered_map<QString, QDateTime>;
    struct Fetched
    {
        Times stashes;
        Times characters;
    };
    const auto fetched = std::make_shared<std::optional<Fetched>>();
    return {.inventory = m_items_manager.locationInventory(),
            .checked =
                [this](const ItemLocation &place) {
                    return m_buyout_manager.GetRefreshChecked(place);
                },
            .locked =
                [this](const ItemLocation &place) {
                    return m_buyout_manager.GetRefreshLocked(place);
                },
            .items = [held](const ItemLocation &place) { return held(place).items; },
            .fetched =
                [this, held, fetched](const ItemLocation &place) {
                    if (!*fetched) {
                        const QString realm = m_identity.realm();
                        fetched->emplace(
                            Fetched{.stashes = m_stashes.getFetchTimes(realm, m_identity.league())
                                                   .value_or(Times()),
                                    .characters = m_characters.getFetchTimes(realm).value_or(
                                        Times())});
                    }
                    const Times &times = (place.type() == ItemLocationType::CHARACTER)
                                             ? (*fetched)->characters
                                             : (*fetched)->stashes;
                    // One rule for every place: the oldest of the replies its
                    // items came from, its own included. A refresh can take a
                    // map tab's reply and leave a child's as it was, and the
                    // items are then as old as the child's. Where the store has
                    // no time for one of them, how old the items are is not
                    // known, and no time is said.
                    std::set<QString> replies = held(place).fetched_by;
                    replies.insert(place.id());
                    QDateTime oldest;
                    for (const QString &id : replies) {
                        const auto at = times.find(id);
                        if (at == times.end()) {
                            return QDateTime();
                        }
                        if (!oldest.isValid() || (at->second < oldest)) {
                            oldest = at->second;
                        }
                    }
                    return oldest;
                }};
}

std::expected<PlaceSelection, QString> ControlService::selectPlaces(const QJsonObject &arguments) const
{
    return SelectPlaces(arguments.value(PlacesArgument().name), placeFacts());
}

std::expected<QStringList, QString> ControlService::setSearch(const QJsonObject &arguments,
                                                              Search &search) const
{
    const QJsonValue given = arguments.value(kSearchArgument);
    if (IsGiven(given) && !given.isObject()) {
        return std::unexpected(SearchRefused("search is not a JSON object"));
    }
    const QJsonObject keys = given.toObject();
    // What a key holds, where the call gives it: one of another kind is
    // refused, as a key that is none of these is.
    struct Kind
    {
        QJsonValue::Type type;
        const char *name;
    };
    const std::map<QString, Kind> kinds{
        {kFiltersKey, {QJsonValue::Object, "a JSON object"}},
        {kOffKey, {QJsonValue::Array, "a list"}},
        {kTradeKey, {QJsonValue::String, "a text"}},
        {kTabKey, {QJsonValue::String, "a text"}},
    };
    QStringList named;
    for (auto key = keys.begin(); key != keys.end(); ++key) {
        const auto kind = kinds.find(key.key());
        if (kind == kinds.end()) {
            return std::unexpected(SearchRefused(QString("search has no key `%1`").arg(key.key())));
        }
        if (!IsGiven(key.value())) {
            continue;
        }
        if (key.value().type() != kind->second.type) {
            return std::unexpected(
                SearchRefused(QString("`%1` is not %2").arg(key.key(), kind->second.name)));
        }
        if (key.key() != kOffKey) {
            named << key.key();
        }
    }
    if (named.size() > 1) {
        return std::unexpected(
            SearchRefused(QString("search has both `%1` and `%2`").arg(named.at(0), named.at(1))));
    }
    const QJsonValue filters = keys.value(kFiltersKey);
    const QJsonValue off = keys.value(kOffKey);
    const QJsonValue trade = keys.value(kTradeKey);
    const QJsonValue tab = keys.value(kTabKey);
    if (IsGiven(off) && !IsGiven(filters)) {
        return std::unexpected(SearchRefused(
            QString("`%1` goes with `%2`, whose groups it switches off").arg(kOffKey, kFiltersKey)));
    }

    // The filters themselves, in the form a search is stored in, read with
    // the window's filters and mod names: whole, or refused in a sentence
    // that names what there is (ReadFilters, searchjson.h).
    if (IsGiven(filters)) {
        QJsonObject stored{{kFiltersKey, filters}};
        if (IsGiven(off)) {
            stored.insert(kOffKey, off);
        }
        const auto read = m_main_window.ReadSearchFilters(
            QString::fromUtf8(QJsonDocument(stored).toJson(QJsonDocument::Compact)));
        if (!read) {
            return std::unexpected(read.error());
        }
        search.setFilters(read->states, read->groups_off);
        return QStringList();
    }

    // A trade link, as the window's Import Trade Link reads it and puts it
    // on the search tab it opens (MainWindow::OnTradeLink). A link that
    // cannot be read is refused in the sentence the window says of it.
    if (IsGiven(trade)) {
        const auto asked = m_main_window.ReadTradeSearch(trade.toString());
        if (!asked) {
            return std::unexpected(asked.error());
        }
        // The window opens the search without a key that nothing reads, and
        // says so in a message. An answer's `notes` come after its rows,
        // and the rows would be those of another search than the one
        // written: `filter` for `filters` asks for every item. So such a
        // search is refused here, as filters written out are (ReadFilters).
        if (!asked->unread.isEmpty()) {
            return std::unexpected(
                QString("the search of this link has %1 that nothing here reads, `%2`, so it is "
                        "not run: without %3 it is another search than the one written. A search "
                        "of the trade site is written %4, alone or as the `query` of an object. "
                        "`%5` of `search` asks the same of Acquisition's own filters, without a "
                        "link")
                    .arg(asked->unread.size() == 1 ? "a key" : "keys",
                         asked->unread.join("`, `"),
                         asked->unread.size() == 1 ? "it" : "them",
                         QString::fromUtf8(TradeQueryExample()),
                         kFiltersKey));
        }
        search.setFilters(asked->states, asked->groups_off);
        return asked->notes;
    }

    // A search tab of the window: its filters as they are, read and copied.
    // The tab keeps its view and its rows, and is not shown.
    if (IsGiven(tab)) {
        const std::vector<int> tabs_named = searchTabsNamed(tab.toString());
        if (tabs_named.empty()) {
            return std::unexpected(noSearchTabNamed(tab.toString()));
        }
        if (tabs_named.size() > 1) {
            return std::unexpected(severalSearchTabsNamed(
                tab.toString(),
                tabs_named.size(),
                QString("none was read: have the user rename one of them in the window (a "
                        "right-click on the tab), or give the filters of the one meant as "
                        "`%1`, as `searches` lists them")
                    .arg(kFiltersKey)));
        }
        const Search *shown = m_main_window.SearchTabs().at(size_t(tabs_named.front()));
        search.setFilters(shown->filterStates(), shown->groupsOff());
        return QStringList();
    }
    return QStringList();
}

std::expected<PlaceSelection, QString> ControlService::selectPlacesToActOn(
    const char *tool, const QJsonObject &arguments) const
{
    const char *argument = PlacesArgument().name;
    if (!IsGiven(arguments.value(argument))) {
        return std::unexpected(
            QString("%1 takes `%2`, the stash tabs and characters to act on: {\"%2\": {}} means "
                    "every one")
                .arg(tool, argument));
    }
    return selectPlaces(arguments);
}

QJsonObject ControlService::placesAnswer(const PlaceSelection &selected,
                                         const ControlPage &page) const
{
    // Read now, and not when the places were selected: a tool that acts
    // answers the places as they are once it has written.
    const PlaceFacts facts = placeFacts();
    QJsonArray rows;
    for (size_t place = size_t(page.offset); place < selected.places.size(); ++place) {
        if (rows.size() >= page.limit) {
            break;
        }
        rows.append(PlaceRow(selected.places[place], facts));
    }
    const qint64 matched = qint64(selected.places.size());
    return {{"matched", matched},
            {"matched_nothing", MatchedNothing({{PlacesArgument().name, selected.matched_nothing}})},
            {"left_out", LeftOut(matched, page, rows.size())},
            {"places", rows}};
}

mcp::Called ControlService::places(const QJsonObject &arguments) const
{
    const auto selected = selectPlaces(arguments);
    if (!selected) {
        return mcp::Text(selected.error(), true);
    }
    const auto page = PageAsked(arguments, kRowsUnlessLimited);
    if (!page) {
        return mcp::Text(page.error(), true);
    }
    return Json(placesAnswer(*selected, *page));
}

void ControlService::refresh(const QJsonObject &arguments, mcp::Protocol::Answer answer)
{
    // What is refused is refused at once, and before anything is started.
    const auto wait = WaitAsked(arguments);
    if (!wait) {
        answer(mcp::Text(wait.error(), true));
        return;
    }
    const std::expected<Started, QString> started = startRefresh(arguments);
    if (!started) {
        answer(mcp::Text(started.error(), true));
        return;
    }
    // Where no refresh was started, Acquisition is idle and the answer is
    // given here.
    answerWhenIdle(
        *wait,
        [this, arguments, begun = *started] {
            // The rows are the places as they are when the answer is given,
            // as everything else of it is: selected again by the same
            // argument, so an answer that waited has what the refresh
            // fetched, and with {} the places it newly listed. The argument
            // was read when the call came, so it is read here too.
            QJsonObject said = begun.places;
            if (!arguments.value(kListsOnlyArgument).toBool()) {
                const auto selected = selectPlaces(arguments);
                const auto page = PageAsked(arguments, kRowsUnlessLimited);
                if (selected && page) {
                    said = placesAnswer(*selected, *page);
                }
            }
            // Whether a refresh runs is read from the worker when the answer
            // is given, and answered under the key `status` has for it.
            const bool running = m_items_worker.isRefreshing();
            said.insert("refresh_running", running);
            if (running) {
                // Just started, or the time the call asked to wait is up.
                said.insert("then", "status with wait answers when the refresh has ended");
            } else if (begun.running) {
                // It ran when the tool had started it and runs no more: how
                // it ended and when, as `status` says them.
                said.insert("last_refresh", m_last_refresh);
                said.insert("last_refresh_ended", m_last_refresh_ended.toString(Qt::ISODate));
            } else if (begun.expected) {
                said.insert("then", "no refresh runs: status says why");
            }
            return Json(said);
        },
        std::move(answer));
}

std::expected<ControlService::Started, QString> ControlService::startRefresh(
    const QJsonObject &arguments)
{
    const char *argument = PlacesArgument().name;
    const QJsonValue lists = arguments.value(kListsOnlyArgument);
    if (IsGiven(lists) && !lists.isBool()) {
        return std::unexpected(QString("`%1` is neither true nor false").arg(kListsOnlyArgument));
    }
    const bool lists_only = lists.toBool();
    const bool places_given = IsGiven(arguments.value(argument));
    // `places` says whose items to fetch. The lists alone are no place's
    // items, so a call that says both is refused, and not read as either.
    if (lists_only && places_given) {
        return std::unexpected(
            QString("refresh with `%1` takes no `%2`: it fetches the list of the stash tabs and "
                    "the list of the characters and no place's items, so `%2` has nothing to "
                    "select. Leave out `%2` for the lists alone, or `%1` to refresh the places")
                .arg(kListsOnlyArgument, argument));
    }
    // An act is told what it acts on, as `check` is (selectPlacesToActOn).
    if (!lists_only && !places_given) {
        return std::unexpected(
            QString("refresh takes `%1`, the stash tabs and characters to act on: {\"%1\": {}} "
                    "means every one, and {\"%2\": true} in its place fetches the lists of them "
                    "alone")
                .arg(argument, kListsOnlyArgument));
    }
    // No place with `lists_only`: the answer then has no rows.
    const std::expected<PlaceSelection, QString> selected = lists_only ? PlaceSelection()
                                                                       : selectPlaces(arguments);
    if (!selected) {
        return std::unexpected(selected.error());
    }
    const auto page = PageAsked(arguments, kRowsUnlessLimited);
    if (!page) {
        return std::unexpected(page.error());
    }
    // The window says two things of a refresh in a message box that waits
    // for the user (RefreshWorker::Update, MainWindow::OnNotifyUser), which
    // this tool has no way to answer: that it keeps one for later while the
    // stored items are loading, and that it refuses one while one runs. So
    // the tool asks both first and refuses in its answer, and keeps none
    // for later.
    if (!m_items_worker.isInitialized()) {
        return std::unexpected(
            "Acquisition still loads the stash tabs, characters and items it stored, so no "
            "refresh was started: `status` says when they are loaded, as `items_loaded`");
    }
    if (m_items_worker.isRefreshing()) {
        return std::unexpected("a refresh is running, so none was started: `status` says "
                               "whether one runs, and how the last one ended");
    }
    // The rows as the call found the places, for an answer that cannot
    // read them again.
    Started started;
    started.places = lists_only ? QJsonObject() : placesAnswer(*selected, *page);
    // Called here, in the turn of the questions above: nothing is run in
    // between, so the items are loaded and no other refresh has started,
    // and both boxes the call could open are ruled out. No other dialog is
    // opened by what is called here, so the answer waits for nobody.
    //
    // Every place is not the places known: a refresh of the places known
    // (RefreshTabs) fetches a list only where one of them is of its kind,
    // and leaves the items of a place that the list newly names for a
    // refresh of every place (RefreshWorker::ProcessTab). So {} is what the
    // window's Refresh all tabs is, and with no place known it downloads
    // the account, where RefreshTabs would start nothing.
    if (lists_only) {
        m_main_window.OnFetchTabsList();
    } else if (selected->every) {
        m_main_window.OnRefreshAllTabs();
    } else {
        m_main_window.RefreshTabs(selected->places);
    }
    // Whether a refresh runs is read from the worker, not concluded from the
    // places: "started" would be wrong in the last case here. The window
    // starts none where keys select no place (RefreshTabs). The worker
    // starts none for places of which its own list holds no tab, which the
    // places published can hold after a refresh that failed (M2 D3): it says
    // so on the status bar, and no RefreshFinished follows. And an update
    // whose list request is answered inside the call, as that of an endpoint
    // cooling down after a failed setup is (network-redesign D4), has failed
    // and is over by now: `status` says `failed`.
    started.running = m_items_worker.isRefreshing();
    started.expected = lists_only || selected->every || !selected->places.empty();
    return started;
}

mcp::Called ControlService::check(const QJsonObject &arguments)
{
    const auto selected = selectPlacesToActOn("check", arguments);
    if (!selected) {
        return mcp::Text(selected.error(), true);
    }
    const QJsonValue checked = arguments.value(kCheckedArgument);
    if (!checked.isBool()) {
        return mcp::Text(QString("check takes `%1`, which is true to check the places and false "
                                 "to uncheck them")
                             .arg(kCheckedArgument),
                         true);
    }
    const auto page = PageAsked(arguments, kRowsUnlessLimited);
    if (!page) {
        return mcp::Text(page.error(), true);
    }
    // The window writes, and redraws its checkboxes. It opens nothing, so it
    // is called here. What it does not write, the checkbox of a place that
    // is always refreshed, is seen in the rows: they are read afterwards.
    m_main_window.SetTabsChecked(selected->places, checked.toBool());
    return Json(placesAnswer(*selected, *page));
}

mcp::Called ControlService::items(const QJsonObject &arguments) const
{
    const auto selected = selectPlaces(arguments);
    if (!selected) {
        return mcp::Text(selected.error(), true);
    }
    // A row in full is long, so an answer in full has fewer rows unless the
    // call says how many.
    const auto full = FullAsked(arguments, kFullItems);
    if (!full) {
        return mcp::Text(full.error(), true);
    }
    const auto page = PageAsked(arguments, *full ? kFullRowsUnlessLimited : kRowsUnlessLimited);
    if (!page) {
        return mcp::Text(page.error(), true);
    }

    // A search of the control's own over the published items, built for
    // this call and dropped after it: it is no search tab of the window,
    // which neither shows nor stores it (MainWindow::MakeSearch), and no
    // refresh reaches it. Without `search` no filter of it is set, so every
    // place has its bucket, with the items the window shows under that
    // place. With one, a place has a bucket if an item of it matches, as in
    // a search tab that filters.
    const std::unique_ptr<Search> search = m_main_window.MakeSearch();
    const auto notes = setSearch(arguments, *search);
    if (!notes) {
        return mcp::Text(notes.error(), true);
    }
    // What `items` asks of an item's row, read by the rule every row is
    // selected by (rowselector.h), with the keys a row of this search has.
    const std::vector<RowKey> keys = ItemKeys(*search);
    auto rows_asked = RowSelector::Read(kItemsArgument, keys, arguments.value(kItemsArgument));
    if (!rows_asked) {
        return mcp::Text(rows_asked.error(), true);
    }
    // A text of `items` has matched nothing where no item held has it,
    // whatever `places` and `search` select: an item they leave out is
    // held. So every item held is seen, where a text is asked at all, and
    // of its row what a text is asked of. An item is of the place it is
    // shown under, as in placeFacts().
    if (const ItemRowParts seen = RowParts(*search,
                                           [&rows_asked](const QString &key, bool) {
                                               return rows_asked->asksTextOf(key);
                                           });
        !seen.fields.empty() || !seen.columns.empty()) {
        const LocationInventory &inventory = m_items_manager.locationInventory();
        for (const auto &item : m_items_manager.items()) {
            rows_asked->sees(
                ItemRow({*item, inventory.Canonical(item->location()), *search, m_buyout_manager},
                        seen));
        }
    }
    const auto ids = IdsAsked(arguments);
    if (!ids) {
        return mcp::Text(ids.error(), true);
    }
    // The items named are those of the ids asked, where the call gives any.
    // An id can name an item in two places (PriceTarget, applybuyout.h),
    // each with a price in force of its own, and each is a row.
    const std::optional<QSet<QString>> named = *ids ? std::optional(QSet<QString>((*ids)->begin(),
                                                                                  (*ids)->end()))
                                                    : std::nullopt;
    RowsAsked asked;
    asked.page = *page;
    asked.named = named ? &*named : nullptr;
    asked.items = rows_asked->asksNothing() ? nullptr : &*rows_asked;
    asked.full = *full;
    const Found found = find(*search, selected->places, asked);
    QJsonObject answer{{"matched", found.matched},
                       {"matched_nothing",
                        MatchedNothing({{PlacesArgument().name, selected->matched_nothing},
                                        {kItemsArgument, rows_asked->matchedNothing()}})},
                       {"notes", QJsonArray::fromStringList(*notes)},
                       {"left_out", LeftOut(found.matched, *page, found.rows.size())},
                       {"items", found.rows}};
    // An id that no item has is said, and is no refusal: the other items
    // named are answered. It is one that no item held has, whatever
    // `places` and `search` select: an item they leave out is not unknown.
    // The key is there only where there is such an id.
    if (*ids) {
        QSet<QString> held;
        for (const auto &item : m_items_manager.items()) {
            held.insert(item->id());
        }
        // No item has an id that is empty: one the game sends without an id
        // has none.
        held.remove(QString());
        QJsonArray unknown;
        for (const QString &id : **ids) {
            if (!held.contains(id)) {
                held.insert(id);
                unknown.append(id);
            }
        }
        if (!unknown.isEmpty()) {
            answer.insert("unknown_ids", unknown);
        }
    }
    return Json(answer);
}

ControlService::Found ControlService::find(Search &search,
                                           const std::vector<ItemLocation> &in_places,
                                           const RowsAsked &asked) const
{
    search.FilterItems(m_items_manager.items());
    const QStringList mods = ModsAsked(search);
    // What of a row is read for the answer, and what for the selecting.
    const ItemRowParts answering = RowParts(search, [&asked](const QString &, bool in_full) {
        return asked.full || !in_full;
    });
    const ItemRowParts selecting = RowParts(search, [&asked](const QString &key, bool) {
        return asked.items && asked.items->asks(key);
    });

    Found found;
    for (const ItemLocation &place : in_places) {
        const int bucket = search.rowForKey(LocationInventory::KeyFor(place));
        if (bucket < 0) {
            continue;
        }
        for (const auto &item : search.bucket(bucket).items()) {
            // An item without an id has an empty one, which names nothing.
            if (asked.named && (item->id().isEmpty() || !asked.named->contains(item->id()))) {
                continue;
            }
            const ItemRead of{*item, place, search, m_buyout_manager};
            // By what its row says: of the row, the keys asked are read.
            if (asked.items && !asked.items->selects(ItemRow(of, selecting))) {
                continue;
            }
            // Counted whether it is answered or not: passed over, or past
            // the last row asked for.
            const qint64 at = found.matched++;
            if ((at < asked.page.offset) || (found.rows.size() >= asked.page.limit)) {
                continue;
            }
            QJsonObject row = ItemRow(of, answering);
            // What the item has of the modifiers the search asks for. The
            // window has no column for these, so no column says them.
            if (const QJsonObject values = ModValues(*item, mods); !values.isEmpty()) {
                row.insert("mods", values);
            }
            // The item as text, which only a row in full has.
            if (asked.full) {
                row.insert("text", ItemText(*item));
            }
            found.rows.append(row);
        }
    }
    return found;
}

std::vector<ItemLocation> ControlService::everyPlace() const
{
    return selectPlaces({}).value_or(PlaceSelection()).places;
}

QJsonObject ControlService::searchRow(const Search &tab,
                                      const std::vector<ItemLocation> &everywhere,
                                      bool full) const
{
    // Counted as `items` counts for {"search": {"tab": <this tab>}}, by the
    // same function, so the two say one number: a search of the call's own
    // with the tab's filters, which filters once. That is one search built
    // and one pass over the published items, in which the filters in force
    // are worked out once and not for every item. The count in the tab's
    // own label is not read: it is of when the window last filtered the
    // tab, and a tab not shown since the start has none.
    const std::unique_ptr<Search> own = m_main_window.MakeSearch();
    own->setFilters(tab.filterStates(), tab.groupsOff());
    QJsonObject row{{"name", tab.caption()},
                    {"items", find(*own, everywhere, RowsAsked()).matched},
                    {"current", &tab == m_main_window.ShownSearchTab()}};
    // What the tab asks, under the keys `search` takes it back by, and
    // written by the code that stores a search: so a tab built in the
    // window is an example of the form, and its filters can be given to
    // `items` with a value changed. WriteFilters says what of a tab is not
    // written, and what is written and refused when given back. `off` is
    // left out where no group is switched off, as a caller leaves it out.
    const QJsonObject asked = QJsonDocument::fromJson(WriteFilters(tab).toUtf8()).object();
    row.insert(kFiltersKey, asked.value(kFiltersKey));
    if (!asked.value(kOffKey).toArray().isEmpty()) {
        row.insert(kOffKey, asked.value(kOffKey));
    }
    // As Export Trade Link writes it for the tab the window shows. Only
    // where it is asked for: a link is long, and says again what `filters`
    // says.
    if (!full) {
        return row;
    }
    if (const auto written = m_main_window.TradeLinkTo(tab)) {
        row.insert("trade_link", written->link);
        if (!written->notes.isEmpty()) {
            row.insert("trade_link_notes", QJsonArray::fromStringList(written->notes));
        }
    }
    return row;
}

mcp::Called ControlService::searches(const QJsonObject &arguments) const
{
    const auto full = FullAsked(arguments, kFullSearches);
    if (!full) {
        return mcp::Text(full.error(), true);
    }
    const std::vector<ItemLocation> everywhere = everyPlace();
    QJsonArray rows;
    for (const Search *tab : m_main_window.SearchTabs()) {
        rows.append(searchRow(*tab, everywhere, *full));
    }
    return Json({{"searches", rows}});
}

std::vector<int> ControlService::searchTabsNamed(const QString &name) const
{
    std::vector<int> named;
    const std::vector<const Search *> tabs = m_main_window.SearchTabs();
    for (size_t tab = 0; tab < tabs.size(); ++tab) {
        if (tabs[tab]->caption() == name) {
            named.push_back(int(tab));
        }
    }
    return named;
}

QStringList ControlService::searchTabNames() const
{
    QStringList names;
    for (const Search *tab : m_main_window.SearchTabs()) {
        names << tab->caption();
    }
    return names;
}

QString ControlService::noSearchTabNamed(const QString &name) const
{
    return QString("no search tab is named `%1`: the window's are `%2`")
        .arg(name, searchTabNames().join("`, `"));
}

QString ControlService::severalSearchTabsNamed(const QString &name,
                                               size_t count,
                                               const QString &so) const
{
    return QString("%1 search tabs are named `%2`, and nothing says which is meant, so %3")
        .arg(count)
        .arg(name, so);
}

mcp::Called ControlService::openSearch(const QJsonObject &arguments)
{
    // An act is told what it acts on: the tab, and what the tab is to ask.
    // A call that leaves `search` out would empty the filters of a tab that
    // has the name, so a search that asks nothing is said on purpose, as {}.
    const QString name = arguments.value(kNameArgument).toString();
    if (name.isEmpty()) {
        return mcp::Text(QString("open_search takes `%1`, the name of the search tab as a text: "
                                 "the tab that has it gets the filters, or a new tab of that "
                                 "name")
                             .arg(kNameArgument),
                         true);
    }
    if (!IsGiven(arguments.value(kSearchArgument))) {
        return mcp::Text(QString("open_search takes `%1`, what the tab is to ask: "
                                 "{\"%1\": {}} asks nothing, and every item matches")
                             .arg(kSearchArgument),
                         true);
    }
    // Of two tabs that have the name the filters of the one not meant would
    // be gone.
    const std::vector<int> named = searchTabsNamed(name);
    if (named.size() > 1) {
        return mcp::Text(severalSearchTabsNamed(
                             name,
                             named.size(),
                             "none was changed: give a name that no tab has, which makes a new "
                             "tab, or have the user rename one of them in the window (a "
                             "right-click on the tab)"),
                         true);
    }
    // The search is read whole before the window is touched, on a search of
    // the call's own: one that is refused makes and changes no tab.
    const std::unique_ptr<Search> asked = m_main_window.MakeSearch();
    const auto notes = setSearch(arguments, *asked);
    if (!notes) {
        return mcp::Text(notes.error(), true);
    }
    // The window gives the tab the filters, as it gives a new tab those of
    // a trade link (MainWindow::OnTradeLink), and shows it. It opens no
    // dialog, so it is called here.
    m_main_window.OpenSearch({.states = asked->filterStates(), .groups_off = asked->groupsOff()},
                             name,
                             named.empty() ? std::nullopt : std::optional(named.front()));
    // The tab is the one the window now shows. Its row is read afterwards,
    // so it says what the tab holds, which is what the search form took.
    return Json({{"tab", named.empty() ? "made" : "filters replaced"},
                 {"notes", QJsonArray::fromStringList(*notes)},
                 {"searches",
                  QJsonArray{searchRow(*m_main_window.ShownSearchTab(), everyPlace(), false)}}});
}

mcp::Called ControlService::closeSearch(const QJsonObject &arguments)
{
    const QString name = arguments.value(kNameArgument).toString();
    if (name.isEmpty()) {
        return mcp::Text(QString("close_search takes `%1`, the name of the search tab to close, "
                                 "as a text: the window's are `%2`")
                             .arg(kNameArgument, searchTabNames().join("`, `")),
                         true);
    }
    const std::vector<int> named = searchTabsNamed(name);
    if (named.empty()) {
        return mcp::Text(noSearchTabNamed(name), true);
    }
    if (named.size() > 1) {
        return mcp::Text(severalSearchTabsNamed(name,
                                                named.size(),
                                                "none was closed: have the user rename or close "
                                                "one of them in the window (a right-click on "
                                                "the tab)"),
                         true);
    }
    // What Delete Tab of the tab's menu does, and a middle click on the tab.
    // The window asks nothing, so it is called here. It shows the tab
    // before the one closed where that was shown, and it is never without a
    // tab: closing the last one makes a new one, which asks nothing. The
    // answer is read afterwards, and so names it.
    m_main_window.OnDeleteTabClicked(named.front());
    const Search *shown = m_main_window.ShownSearchTab();
    return Json({{"closed", name},
                 {"shown", shown ? shown->caption() : QString()},
                 {"tabs", QJsonArray::fromStringList(searchTabNames())}});
}
