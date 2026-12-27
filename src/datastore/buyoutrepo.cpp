// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "buyoutrepo.h"

#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>

#include "currency.h"
#include "datastore/datastore_utils.h"
#include "item.h"
#include "itemlocation.h"
#include "util/spdlog_qt.h"

using namespace Qt::StringLiterals;

constexpr const char *CREATE_ITEM_BUYOUT_TABLE{R"(
CREATE TABLE IF NOT EXISTS item_buyouts (
    item_id         TEXT PRIMARY KEY,
    location_id     TEXT NOT NULL,
    location_type   TEXT NOT NULL CHECK (location_type IN ('character', 'stash')),
    currency        TEXT NOT NULL,
    inherited       INTEGER NOT NULL CHECK (inherited IN (0,1)),
    last_update     INTEGER NOT NULL,
    source          TEXT NOT NULL,
    type            TEXT NOT NULL,
    value           REAL NOT NULL
)
)"};

constexpr const char *CREATE_LOCATION_BUYOUT_TABLE{R"(
CREATE TABLE IF NOT EXISTS location_buyouts (
    location_id     TEXT PRIMARY KEY,
    location_type   TEXT NOT NULL CHECK (location_type IN ('character', 'stash')),
    currency        TEXT NOT NULL,
    inherited       INTEGER NOT NULL CHECK (inherited IN (0,1)),
    last_update     INTEGER NOT NULL,
    source          TEXT NOT NULL,
    type            TEXT NOT NULL,
    value           REAL NOT NULL
)
)"};

// Each table has one statement that writes a price, for a save and for an
// import. It replaces the row of the id, except one that holds the same
// values in every column already (the last WHERE), so that an import can say
// which prices were there before it. 0 rows affected is therefore success:
// the price is in the table.
constexpr const char *WRITE_ITEM_BUYOUT{R"(
INSERT INTO item_buyouts (
    item_id, location_id, location_type, currency, inherited, last_update, source, type, value
) VALUES (
    :item_id, :location_id, :location_type, :currency, :inherited, :last_update, :source, :type, :value
)
ON CONFLICT(item_id) DO UPDATE SET
    location_id     = excluded.location_id,
    location_type   = excluded.location_type,
    currency        = excluded.currency,
    inherited       = excluded.inherited,
    last_update     = excluded.last_update,
    source          = excluded.source,
    type            = excluded.type,
    value           = excluded.value
WHERE item_buyouts.location_id IS NOT excluded.location_id
   OR item_buyouts.location_type IS NOT excluded.location_type
   OR item_buyouts.currency IS NOT excluded.currency
   OR item_buyouts.inherited IS NOT excluded.inherited
   OR item_buyouts.last_update IS NOT excluded.last_update
   OR item_buyouts.source IS NOT excluded.source
   OR item_buyouts.type IS NOT excluded.type
   OR item_buyouts.value IS NOT excluded.value
)"};

constexpr const char *WRITE_LOCATION_BUYOUT{R"(
INSERT INTO location_buyouts (
    location_id, location_type, currency, inherited, last_update, source, type, value
) VALUES (
    :location_id, :location_type, :currency, :inherited, :last_update, :source, :type, :value
)
ON CONFLICT(location_id) DO UPDATE SET
    location_type   = excluded.location_type,
    currency        = excluded.currency,
    inherited       = excluded.inherited,
    last_update     = excluded.last_update,
    source          = excluded.source,
    type            = excluded.type,
    value           = excluded.value
WHERE location_buyouts.location_type IS NOT excluded.location_type
   OR location_buyouts.currency IS NOT excluded.currency
   OR location_buyouts.inherited IS NOT excluded.inherited
   OR location_buyouts.last_update IS NOT excluded.last_update
   OR location_buyouts.source IS NOT excluded.source
   OR location_buyouts.type IS NOT excluded.type
   OR location_buyouts.value IS NOT excluded.value
)"};

namespace {

    // The two tables of prices: the items' and the locations', a location
    // being a tab or a character. They have the same columns, but an item's
    // row also names the location the item is in. What is done with a price
    // is written once, below, for both.
    struct PriceTable
    {
        // What a row prices, in the errors the user sees and in the log.
        QLatin1StringView name;
        // Reads the id and the price (readPrice), for selectAuthored.
        const char *load;
        // Reads the source of the row of one id, and whether the row holds
        // the values bound; for selectAuthored, with `of_id`.
        const char *compare;
        const char *of_id;
        const char *write;
        const char *remove;
    };

    constexpr PriceTable kItems{
        .name = "item"_L1,
        .load = "SELECT item_id, currency, inherited, last_update, source, type, value"
                " FROM item_buyouts",
        .compare = "SELECT source,"
                   "    (location_id = :location_id AND location_type = :location_type"
                   "     AND currency = :currency AND inherited = :inherited"
                   "     AND last_update = :last_update AND source = :source"
                   "     AND type = :type AND value = :value) AS identical"
                   " FROM item_buyouts",
        .of_id = "item_id = :item_id",
        .write = WRITE_ITEM_BUYOUT,
        .remove = "DELETE FROM item_buyouts WHERE item_id = ?",
    };

    constexpr PriceTable kLocations{
        .name = "location"_L1,
        .load = "SELECT location_id, currency, inherited, last_update, source, type, value"
                " FROM location_buyouts",
        .compare = "SELECT source,"
                   "    (location_type = :location_type AND currency = :currency"
                   "     AND inherited = :inherited AND last_update = :last_update"
                   "     AND source = :source AND type = :type AND value = :value)"
                   " AS identical"
                   " FROM location_buyouts",
        .of_id = "location_id = :location_id",
        .write = WRITE_LOCATION_BUYOUT,
        .remove = "DELETE FROM location_buyouts WHERE location_id = ?",
    };

    // The rows a user authored (#293): not a copy of a tab's price that an
    // older build stored on each item, marked inherited, and not a price
    // an older build read from a note or a tab's name, sourced game. Every
    // read that decides whether a price exists, or is manual, reads only
    // these; other rows are left in the tables and ignored. The same rule
    // is applied to both tables.
    QString selectAuthored(const char *select_from, const char *condition = nullptr)
    {
        QString sql = QString::fromLatin1(select_from)
                      + QStringLiteral(" WHERE inherited = 0 AND source <> 'game'");
        if (condition) {
            sql += QStringLiteral(" AND ") + QString::fromLatin1(condition);
        }
        return sql;
    }

    QString locationTypeTag(ItemLocationType type)
    {
        switch (type) {
        case ItemLocationType::STASH:
            return "stash";
        case ItemLocationType::CHARACTER:
            return "character";
        }
        // Null, which the tables refuse.
        return {};
    }

    void bindPrice(QSqlQuery &query, const Buyout &buyout)
    {
        query.bindValue(":currency", buyout.CurrencyAsTag());
        query.bindValue(":inherited", buyout.inherited);
        query.bindValue(":last_update", buyout.last_update);
        query.bindValue(":source", buyout.BuyoutSourceAsTag());
        query.bindValue(":type", buyout.BuyoutTypeAsTag());
        query.bindValue(":value", buyout.value);
    }

    // Every column of a row, for `write` and `compare` of its table.
    void bindRow(QSqlQuery &query, const ItemBuyoutWrite &row)
    {
        query.bindValue(":item_id", row.item_id);
        query.bindValue(":location_id", row.location_id);
        query.bindValue(":location_type", locationTypeTag(row.location_type));
        bindPrice(query, row.buyout);
    }

    void bindRow(QSqlQuery &query, const LocationBuyoutWrite &row)
    {
        query.bindValue(":location_id", row.location_id);
        query.bindValue(":location_type", locationTypeTag(row.location_type));
        bindPrice(query, row.buyout);
    }

    const QString &idOf(const ItemBuyoutWrite &row)
    {
        return row.item_id;
    }

    const QString &idOf(const LocationBuyoutWrite &row)
    {
        return row.location_id;
    }

    // The price in a row that `load` of its table read.
    Buyout readPrice(const QSqlQuery &query)
    {
        Buyout buyout;
        buyout.currency = Currency::FromTag(query.value(1).toString());
        buyout.inherited = query.value(2).toBool();
        buyout.last_update = query.value(3).toDateTime();
        buyout.source = Buyout::TagAsBuyoutSource(query.value(4).toString());
        buyout.type = Buyout::TagAsBuyoutType(query.value(5).toString());
        buyout.value = query.value(6).toDouble();
        return buyout;
    }

    std::optional<std::unordered_map<QString, Buyout>> loadPrices(QSqlDatabase &db,
                                                                  const PriceTable &table)
    {
        spdlog::debug("BuyoutRepo: loading the {} prices", QString(table.name));

        QSqlQuery q(db);
        if (!q.prepare(selectAuthored(table.load))) {
            spdlog::error("BuyoutRepo: prepare() failed: {}", q.lastError().text());
            return std::nullopt;
        }
        if (!q.exec()) {
            ds::logQueryError("BuyoutRepo::loadPrices()", q);
            return std::nullopt;
        }
        std::unordered_map<QString, Buyout> buyouts;
        while (q.next()) {
            buyouts[q.value(0).toString()] = readPrice(q);
        }
        if (q.lastError().isValid()) {
            ds::logQueryError("BuyoutRepo::loadPrices()", q);
            return std::nullopt;
        }
        return buyouts;
    }

    bool removePrice(QSqlDatabase &db, const PriceTable &table, const QString &id)
    {
        QSqlQuery q(db);
        if (!q.prepare(table.remove)) {
            spdlog::error("BuyoutRepo: prepare() failed: {}", q.lastError().text());
            return false;
        }
        q.addBindValue(id);
        if (!q.exec()) {
            ds::logQueryError("BuyoutRepo::removePrice()", q);
            return false;
        }
        return true;
    }

    // No save path stores a price the game set (#293): it is read again
    // from the game at every refresh, and a stored copy is never read back.
    template<typename Row>
    bool refusesGamePrice(const PriceTable &table, const Row &row)
    {
        if (!row.buyout.IsGameSet()) {
            return false;
        }
        spdlog::error("BuyoutRepo: refusing to store a price set in the game for {} {}",
                      QString(table.name),
                      idOf(row));
        return true;
    }

    template<typename Row>
    bool savePrice(QSqlDatabase &db, const PriceTable &table, const Row &row)
    {
        if (refusesGamePrice(table, row)) {
            return false;
        }
        QSqlQuery q(db);
        if (!q.prepare(table.write)) {
            spdlog::error("BuyoutRepo: prepare() failed: {}", q.lastError().text());
            return false;
        }
        bindRow(q, row);
        if (!q.exec()) {
            ds::logQueryError("BuyoutRepo::savePrice()", q);
            return false;
        }
        return true;
    }

    // Writes the rows of an import into one table and adds what became of
    // each to `results`. Stops at the first that fails and returns why; the
    // caller has the transaction, and takes back what was written.
    template<typename Row>
    std::optional<QString> importPrices(QSqlDatabase &db,
                                        const PriceTable &table,
                                        const std::vector<Row> &rows,
                                        std::vector<BuyoutSaveResult> &results)
    {
        if (rows.empty()) {
            return std::nullopt;
        }
        QSqlQuery compare(db);
        QSqlQuery write(db);
        const auto notPrepared = [&table](const QSqlQuery &query) {
            return QString("Could not prepare %1 buyout import: %2")
                .arg(table.name, query.lastError().text());
        };
        if (!compare.prepare(selectAuthored(table.compare, table.of_id))) {
            return notPrepared(compare);
        }
        if (!write.prepare(table.write)) {
            return notPrepared(write);
        }
        results.reserve(rows.size());
        for (const Row &row : rows) {
            // The manual guard reads the target row inside the same
            // transaction, so a manual price written between plan and apply
            // (a later hand edit, or the auto-refresh timer) is seen and
            // protected here rather than trusted to the plan-time prefill. A
            // manual row identical to the incoming write is this plan's own
            // earlier import, so a re-run still reports it already-present
            // instead of protected.
            if (!row.allow_manual_overwrite) {
                bindRow(compare, row);
                if (!compare.exec()) {
                    ds::logQueryError("BuyoutRepo::importPrices(compare)", compare);
                    return QString("Could not check %1 '%2': %3")
                        .arg(table.name, idOf(row), compare.lastError().text());
                }
                if (compare.next()
                    && (Buyout::TagAsBuyoutSource(compare.value(0).toString())
                        == Buyout::BUYOUT_SOURCE_MANUAL)) {
                    results.push_back(compare.value(1).toBool()
                                          ? BuyoutSaveResult::Existing
                                          : BuyoutSaveResult::ProtectedManual);
                    continue;
                }
            }
            bindRow(write, row);
            if (!write.exec()) {
                ds::logQueryError("BuyoutRepo::importPrices(write)", write);
                return QString("Could not save %1 '%2': %3")
                    .arg(table.name, idOf(row), write.lastError().text());
            }
            results.push_back(write.numRowsAffected() == 0 ? BuyoutSaveResult::Existing
                                                           : BuyoutSaveResult::Saved);
        }
        return std::nullopt;
    }

} // namespace

BuyoutRepo::BuyoutRepo(QSqlDatabase &db)
    : m_db(db)
{}

bool BuyoutRepo::ensureSchema()
{
    constexpr std::array statements{
        CREATE_ITEM_BUYOUT_TABLE,
        CREATE_LOCATION_BUYOUT_TABLE,
    };

    QSqlQuery q(m_db);

    // Run setup statements.
    for (const auto &sql : statements) {
        if (!q.exec(sql)) {
            ds::logQueryError("BuyoutRepo::ensureSchema", q);
            return false;
        }
    }

    return true;
}

std::optional<std::unordered_map<QString, Buyout>> BuyoutRepo::loadItemBuyouts()
{
    return loadPrices(m_db, kItems);
}

std::optional<std::unordered_map<QString, Buyout>> BuyoutRepo::loadLocationBuyouts()
{
    return loadPrices(m_db, kLocations);
}

bool BuyoutRepo::saveItemBuyout(const Buyout &buyout, const Item &item)
{
    spdlog::debug("BuyoutRepo: saving item buyout: PrettyName='{}' ({}), buyout='{}'",
                  item.PrettyName(),
                  item.id(),
                  buyout.AsText());

    const ItemLocation &location = item.location();
    return saveItemBuyout(buyout, item.id(), location.id(), location.type());
}

bool BuyoutRepo::saveItemBuyout(const Buyout &buyout,
                                const QString &item_id,
                                const QString &location_id,
                                ItemLocationType location_type)
{
    return savePrice(m_db,
                     kItems,
                     ItemBuyoutWrite{.buyout = buyout,
                                     .item_id = item_id,
                                     .location_id = location_id,
                                     .location_type = location_type});
}

bool BuyoutRepo::saveLocationBuyout(const Buyout &buyout, const ItemLocation &location)
{
    spdlog::debug("BuyoutRepo: saving location buyout: location='{}' ({}), buyout='{}'",
                  location.GetHeader(),
                  location.id(),
                  buyout.AsText());

    return saveLocationBuyout(buyout, location.id(), location.type());
}

bool BuyoutRepo::saveLocationBuyout(const Buyout &buyout,
                                    const QString &location_id,
                                    ItemLocationType location_type)
{
    return savePrice(m_db,
                     kLocations,
                     LocationBuyoutWrite{.buyout = buyout,
                                         .location_id = location_id,
                                         .location_type = location_type});
}

BuyoutBatchSaveResult BuyoutRepo::saveImportBatch(const std::vector<ItemBuyoutWrite> &items,
                                                  const std::vector<LocationBuyoutWrite> &locations)
{
    BuyoutBatchSaveResult result;
    const auto refuses = [&result](const PriceTable &table, const auto &rows) {
        for (const auto &row : rows) {
            if (refusesGamePrice(table, row)) {
                result.error = QString("A price set in the game is not stored (%1 '%2').")
                                   .arg(table.name, idOf(row));
                return true;
            }
        }
        return false;
    };
    if (refuses(kItems, items) || refuses(kLocations, locations)) {
        return result;
    }
    if (!m_db.transaction()) {
        result.error = QString("Could not start buyout import transaction: %1")
                           .arg(m_db.lastError().text());
        return result;
    }

    std::optional<QString> error = importPrices(m_db, kItems, items, result.item_results);
    if (!error) {
        error = importPrices(m_db, kLocations, locations, result.location_results);
    }
    if (!error && !m_db.commit()) {
        error = QString("Could not commit buyout import transaction: %1")
                    .arg(m_db.lastError().text());
    }
    if (error) {
        result.error = *error;
        if (!m_db.rollback()) {
            result.error += QString("; rollback also failed: %1").arg(m_db.lastError().text());
        }
        return result;
    }

    result.success = true;
    return result;
}

bool BuyoutRepo::removeItemBuyout(const Item &item)
{
    spdlog::debug("BuyoutRepo: removing item buyout: PrettyName='{}' ({})",
                  item.PrettyName(),
                  item.id());
    return removePrice(m_db, kItems, item.id());
}

bool BuyoutRepo::removeLocationBuyout(const ItemLocation &location)
{
    spdlog::debug("BuyoutRepo: removing location buyout: '{}' ({})",
                  location.GetHeader(),
                  location.id());
    return removePrice(m_db, kLocations, location.id());
}
