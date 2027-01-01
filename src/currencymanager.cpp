// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2015 Guillaume DUPUY <glorf@glorf.fr>

#include "currencymanager.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QSaveFile>
#include <QTextStream>

#include <cmath>

#include "appsettings.h"
#include "datastore/leaguesettings.h"
#include "item.h"
#include "itemsmanager.h"
#include "util/json_glaze.h"
#include "util/spdlog_qt.h" // IWYU pragma: keep

struct SerializedCurrency
{
    QString currency;
    int count;
    double chaos_ratio;
    double divine_ratio;
};

// An entry of "currency_items".
struct ExaltedCurrency
{
    QString currency;
    int count;
    double chaos_ratio;
    double exalt_ratio;
};

CurrencyManager::CurrencyManager(AppSettings &settings,
                                 LeagueSettings &league_settings,
                                 ItemsManager &items_manager)
    : QObject()
    , m_settings(settings)
    , m_league_settings(league_settings)
    , m_items_manager(items_manager)
{
    for (const CurrencyInfo &row : CurrencyTable::defaultTable().rows()) {
        if (row.wisdom > 0) {
            m_wisdom.push_back(WisdomCount{.name = row.name, .wisdom = row.wisdom, .count = 0});
        }
    }
    // The ratios against the Exalted Orb, from before #38, are read once, to
    // convert them, and left as they are: a version from before #38 still
    // reads them, and would fail on an entry with a field it does not know.
    if (!m_league_settings.currencyItems().isEmpty()) {
        initCurrency(m_league_settings.currencyItems());
    } else if (!m_league_settings.exaltedCurrencyItems().isEmpty()) {
        convertExaltedRatios(m_league_settings.exaltedCurrencyItems());
    } else {
        firstInitCurrency();
        const QString base = m_league_settings.currencyBase();
        if (!base.isEmpty()) {
            migrateCurrency(base);
            spdlog::warn("Found old currency values, migrated them to the new system");
        }
    }
}

CurrencyManager::~CurrencyManager()
{
    save();
}

void CurrencyManager::save()
{
    saveCurrencyItems();
    saveCurrencyValue();
}

void CurrencyManager::update()
{
    clearCurrency();
    for (auto &item : m_items_manager.items()) {
        parseSingleItem(*item);
    }
    saveCurrencyValue();
    emit updated();
}

const double EPS = 1e-6;
double CurrencyManager::totalDivineValue()
{
    double out = 0;
    for (const auto &currency : m_currencies) {
        if (fabs(currency->divine.value1) > EPS) {
            out += currency->count / currency->divine.value1;
        }
    }
    return out;
}

double CurrencyManager::totalChaosValue()
{
    double out = 0;
    for (const auto &currency : m_currencies) {
        if (fabs(currency->chaos.value1) > EPS) {
            out += currency->count / currency->chaos.value1;
        }
    }
    return out;
}

int CurrencyManager::totalWisdomValue()
{
    int out = 0;
    for (const WisdomCount &row : m_wisdom) {
        out += row.count * row.wisdom;
    }
    return out;
}

void CurrencyManager::clearCurrency()
{
    for (auto &currency : m_currencies) {
        currency->count = 0;
    }
    for (WisdomCount &row : m_wisdom) {
        row.count = 0;
    }
}

void CurrencyManager::makeCurrencyItems()
{
    const auto &table = CurrencyTable::defaultTable();
    m_currencies.clear();
    for (size_t row = 0; row < table.size(); ++row) {
        if (table.at(row).inCurrencyDialog()) {
            m_currencies.push_back(std::make_shared<CurrencyItem>(0, Currency::atRow(row), 1, 1));
        }
    }
}

void CurrencyManager::initCurrency(const QString &currency_items)
{
    makeCurrencyItems();
    deserialize(currency_items, m_currencies);
}

void CurrencyManager::firstInitCurrency()
{
    makeCurrencyItems();
    // A placeholder last value: the total, then a count per currency.
    QString value = "0";
    for (size_t row = 0; row < m_currencies.size(); ++row) {
        value += ";0";
    }
    saveCurrencyItems();
    if (!m_league_settings.setCurrencyLastValue(value)) {
        spdlog::warn("CurrencyManager: the first currency value could not be saved");
    }
    m_settings.showChaos.set(true);
    m_settings.showDivine.set(true);
}

void CurrencyManager::migrateCurrency(const QString &currency_base)
{
    // The old list is positional over the old currency enum, whose first
    // entry was "no currency": entry i is table row i - 1.
    const QStringList list = currency_base.split(';');
    for (qsizetype i = 1; (i < list.size()) && (static_cast<size_t>(i - 1) < m_currencies.size());
         ++i) {
        // We can't use the toDouble function from QT, because it encodes a double with a ","
        // Might be related to localisation issue, but anyway it's safer this way
        m_currencies[static_cast<size_t>(i - 1)]->divine.value1 = list[i].toDouble();
    }
    // The old list is against the Exalted Orb too.
    if (!restateAgainstDivine()) {
        spdlog::warn("The old currency values give no rate between the Exalted Orb and the "
                     "Divine Orb, so the Divine ratios start at their defaults");
    }
    // The old list is emptied with the save, so it is converted once.
    if (!m_league_settings.setCurrencyItemsFromBase(serialize(m_currencies))) {
        spdlog::warn("CurrencyManager: the converted currency ratios could not be saved");
    }
}

QString CurrencyManager::serialize(const std::vector<std::shared_ptr<CurrencyItem>> &currencies)
{
    std::vector<SerializedCurrency> output;
    output.reserve(currencies.size());
    for (const auto &currency : currencies) {
        SerializedCurrency c{.currency = currency->currency.asTag(),
                             .count = currency->count,
                             .chaos_ratio = currency->chaos.value1,
                             .divine_ratio = currency->divine.value1};
        output.push_back(c);
    }

    const auto result = glz::write_json(output);
    if (!result) {
        const auto msg = glz::format_error(result.error());
        spdlog::error("Error serializing currency: {}", msg);
        return QString();
    }
    return QString::fromStdString(*result);
}

void CurrencyManager::deserialize(const QString &string_data,
                                  std::vector<std::shared_ptr<CurrencyItem>> &currencies)
{
    // Maybe clear something would be good
    if (string_data.isEmpty()) {
        return;
    }

    const auto bytes = string_data.toUtf8();
    const std::string_view sv{bytes.constData(), size_t(bytes.size())};
    const auto result = glz::read_json<std::vector<SerializedCurrency>>(sv);
    if (!result) {
        const auto msg = glz::format_error(result.error(), sv);
        spdlog::error("Error deserializing currency: {}", msg);
        return;
    }

    for (const auto &obj : *result) {
        Currency curr = Currency::fromTag(obj.currency);
        for (auto &item : currencies) {
            if (curr == item->currency) {
                item = std::make_shared<CurrencyItem>(obj.count,
                                                      curr,
                                                      obj.chaos_ratio,
                                                      obj.divine_ratio);
                break;
            }
        }
    }
}

void CurrencyManager::convertExaltedRatios(const QString &currency_items)
{
    makeCurrencyItems();
    const auto bytes = currency_items.toUtf8();
    const std::string_view sv{bytes.constData(), size_t(bytes.size())};
    const auto result = glz::read_json<std::vector<ExaltedCurrency>>(sv);
    if (!result) {
        // As before #38 for a list that cannot be parsed (one from before
        // version 0.16, say): the defaults replace it.
        const auto msg = glz::format_error(result.error(), sv);
        spdlog::error("Error deserializing currency: {}", msg);
    } else {
        for (const auto &obj : *result) {
            const Currency curr = Currency::fromTag(obj.currency);
            for (auto &item : m_currencies) {
                if (curr == item->currency) {
                    item = std::make_shared<CurrencyItem>(obj.count,
                                                          curr,
                                                          obj.chaos_ratio,
                                                          obj.exalt_ratio);
                    break;
                }
            }
        }
        if (restateAgainstDivine()) {
            spdlog::info("The currency ratios against the Exalted Orb were restated against the "
                         "Divine Orb");
        } else {
            spdlog::warn("The currency ratios against the Exalted Orb give no rate between it "
                         "and the Divine Orb, so the Divine ratios start at their defaults");
        }
    }
    saveCurrencyItems();
    // The check box follows the one it replaces.
    if (!m_settings.showDivine.isStored() && m_settings.showExalt.isStored()) {
        m_settings.showDivine.set(m_settings.showExalt.get());
    }
}

bool CurrencyManager::restateAgainstDivine()
{
    // What one Exalted Orb buys in Divine Orbs.
    double rate = 0;
    for (const auto &currency : m_currencies) {
        if (currency->currency == Currency::CURRENCY_DIVINE_ORB) {
            rate = currency->divine.value1;
        }
    }
    const bool known = fabs(rate) > EPS;
    for (auto &currency : m_currencies) {
        // One Exalted Orb buys `value1` of this currency and `rate` Divine
        // Orbs, so one Divine Orb buys `value1 / rate` of it. A currency
        // that was not counted (0) stays uncounted.
        currency->divine.value1 = known ? currency->divine.value1 / rate : 1;
    }
    return known;
}

void CurrencyManager::saveCurrencyItems()
{
    if (!m_league_settings.setCurrencyItems(serialize(m_currencies))) {
        spdlog::warn("CurrencyManager: the currency ratios could not be saved");
    }
}

void CurrencyManager::saveCurrencyValue()
{
    QString value = "";
    // Useless to save if every count is 0.
    bool empty = true;
    value = QString::number(totalDivineValue());
    for (auto &currency : m_currencies) {
        value += ";" + QString::number(currency->count);
        if (currency->count != 0) {
            empty = false;
        }
    }
    if (value != m_league_settings.currencyLastValue() && !empty) {
        CurrencyUpdate update = CurrencyUpdate();
        update.timestamp = QDateTime::currentSecsSinceEpoch();
        update.value = value;
        // The history entry and the last value are saved together (#285,
        // #295), so an update that was not saved is tried again next time.
        if (!m_league_settings.addCurrencyUpdate(update)) {
            spdlog::warn("CurrencyManager: the currency update could not be saved; the next "
                         "update tries again");
        }
    }
}

std::expected<void, QString> CurrencyManager::exportCurrency(const QString &file_name)
{
    if (file_name.isEmpty()) {
        return {};
    }
    QString header_csv = "Date,Total value";
    for (const auto &item : m_currencies) {
        header_csv += "," + item->currency.asString();
    }
    // A history that cannot be read is not an empty one: no file is
    // written (#295).
    const auto history = m_league_settings.currencyHistory();
    if (!history) {
        return std::unexpected(QString("The currency history could not be read, so nothing was "
                                       "exported. Check the log file for details."));
    }
    // Written whole or not at all: a previous export is replaced only once
    // the new one is complete (#295).
    QSaveFile file(QDir::toNativeSeparators(file_name));
    const auto failed = [&file, &file_name] {
        spdlog::warn("CurrencyManager::exportCurrency: cannot write {}: {}",
                     file_name,
                     file.errorString());
        return std::unexpected(QString("The currency history could not be exported to %1: %2")
                                   .arg(QDir::toNativeSeparators(file_name), file.errorString()));
    };
    if (!file.open(QFile::WriteOnly | QFile::Text)) {
        return failed();
    }
    QTextStream out(&file);
    out << header_csv << "\n";
    for (const auto &update : *history) {
        const QDateTime timestamp = QDateTime::fromSecsSinceEpoch(update.timestamp).toLocalTime();
        const QString value = update.value;
        out << timestamp.toString("yyyy-MM-dd hh:mm") << ",";
        out << value.split(";").join(",") << "\n";
    }
    out.flush();
    if (out.status() != QTextStream::Ok) {
        file.cancelWriting();
    }
    if (!file.commit()) {
        return failed();
    }
    return {};
}

void CurrencyManager::parseSingleItem(const Item &item)
{
    for (auto &currency : m_currencies) {
        if (item.prettyName() == currency->name) {
            currency->count += item.count();
        }
    }
    for (WisdomCount &row : m_wisdom) {
        if (item.prettyName() == row.name) {
            row.count += item.count();
        }
    }
}
