// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2015 Guillaume DUPUY <glorf@glorf.fr>

#pragma once

#include <QObject>
#include <QString>

#include <expected>
#include <memory>
#include <vector>

#include "currency.h"

class QSettings;

class Item;
class ItemsManager;
class LeagueSettings;

struct CurrencyRatio
{
    Currency curr1;
    Currency curr2;
    double value1;
    double value2;
    CurrencyRatio()
        : curr1(Currency::CURRENCY_NONE)
        , curr2(Currency::CURRENCY_NONE)
        , value1(0)
        , value2(0)
    {}
    CurrencyRatio(Currency c1, Currency c2, double v1, double v2)
        : curr1(c1)
        , curr2(c2)
        , value1(v1)
        , value2(v2)
    {}
};

struct CurrencyItem
{
    int count;
    Currency currency;
    QString name;
    // What one Divine Orb buys of this currency. Until #38 the anchor was
    // the Exalted Orb.
    CurrencyRatio divine;
    CurrencyRatio chaos;
    CurrencyItem(int co, Currency curr, double chaos_ratio, double divine_ratio)
        : count(co)
        , currency(curr)
        , name(curr.AsString())
        , divine(curr, Currency::CURRENCY_DIVINE_ORB, divine_ratio, 1)
        , chaos(curr, Currency::CURRENCY_CHAOS_ORB, chaos_ratio, 1)
    {}
};

class CurrencyManager : public QObject
{
    Q_OBJECT
public:
    explicit CurrencyManager(QSettings &settings,
                             LeagueSettings &league_settings,
                             ItemsManager &items_manager);
    ~CurrencyManager();
    void ClearCurrency();
    // Called from CurrencyManager::Update.
    void ParseSingleItem(const Item &item);
    const std::vector<std::shared_ptr<CurrencyItem>> &currencies() const { return m_currencies; }
    double TotalDivineValue();
    double TotalChaosValue();
    int TotalWisdomValue();
    void Update();
    // Writes the history to `file_name` as CSV. When the history cannot be
    // read or the file written, nothing is written, and the error says why
    // (#295).
    std::expected<void, QString> ExportCurrency(const QString &file_name);

signals:
    void Updated();

public slots:
    void SaveCurrencyValue();
    // Saves the ratios, which the currency dialog edits in place (#285).
    void SaveCurrencyItems();

private:
    QSettings &m_settings;
    // The ratios, the last value and the history, as stored (#295). A save
    // that fails is logged; the ratios are saved again by the next edit and
    // at exit, and an update not recorded is recorded by the next one.
    LeagueSettings &m_league_settings;
    ItemsManager &m_items_manager;

    // One per currency a price could ever be set in (a retired one too:
    // CurrencyInfo::InCurrencyDialog), in table order: the dialog's rows.
    // The history string and its CSV columns are positional over them.
    std::vector<std::shared_ptr<CurrencyItem>> m_currencies;
    // The currencies counted in the wisdom total, from the table.
    struct WisdomCount
    {
        QString name;
        int wisdom;
        int count;
    };
    std::vector<WisdomCount> m_wisdom;
    // A new item per row of the dialog, with the default ratios.
    void MakeCurrencyItems();
    // Used only the first time we launch the app
    void FirstInitCurrency();
    //Migrate from old storage (csv-like serializing) to new one (using json)
    void MigrateCurrency(const QString &currency_base);
    void InitCurrency(const QString &currency_items);
    // Reads the ratios stored against the Exalted Orb as Divine ratios (#38).
    void ConvertExaltedRatios(const QString &currency_items);
    // Restates every row's ratio, held against the Exalted Orb, against the
    // Divine Orb. False, with the rows at their defaults, when the rows give
    // no Exalted-to-Divine rate.
    bool RestateAgainstDivine();
    QString Serialize(const std::vector<std::shared_ptr<CurrencyItem>> &currencies);
    void Deserialize(const QString &data, std::vector<std::shared_ptr<CurrencyItem>> &currencies);
    void Save();
};
