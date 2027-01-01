// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2015 Guillaume DUPUY <glorf@glorf.fr>

#pragma once

#include <QDialog>
#include <QObject>

#include <memory>
#include <vector>

class QCheckBox;
class QDoubleSpinBox;
class QFrame;
class QLabel;
class QVBoxLayout;

struct CurrencyItem;
class AppSettings;
class CurrencyManager;
struct CurrencyLabels;

// One currency's row in the dialog: its widgets are placed in the dialog's
// grid, so the row itself is only their owner's bookkeeping, not a widget.
class CurrencyWidget : public QObject
{
    Q_OBJECT
public:
    void update();
    void updateVisual(bool show_chaos, bool show_divine);

    CurrencyWidget(std::shared_ptr<CurrencyItem> currency, QWidget *parent);

    QLabel *name;
    QLabel *count;
    QDoubleSpinBox *chaos_ratio;
    QDoubleSpinBox *chaos_value;
    QDoubleSpinBox *divine_ratio;
    QDoubleSpinBox *divine_value;

private:
    std::shared_ptr<CurrencyItem> m_currency;
};

class CurrencyDialog : public QDialog
{
    Q_OBJECT
public:
    CurrencyDialog(AppSettings &settings, CurrencyManager &manager, QWidget *parent = nullptr);
    ~CurrencyDialog() override;
    bool showChaos() const;
    bool showDivine() const;

    void updateValues();
    void updateVisual();
    void updateVisibility(bool show_chaos, bool show_divine);
    void updateTotalValue();

private:
    AppSettings &m_settings;
    CurrencyManager &m_currency_manager;
    std::vector<CurrencyWidget *> m_currencies_widgets;
    std::unique_ptr<CurrencyLabels> m_headers;
    QVBoxLayout *m_layout;
    QLabel *m_total_divine_value;
    QLabel *m_total_chaos_value;
    QLabel *m_total_wisdom_value;
    QCheckBox *m_show_chaos;
    QCheckBox *m_show_divine;
    QFrame *m_separator;
    QVBoxLayout *generateLayout(bool show_chaos, bool show_divine);
    void updateTotalWisdomValue();
};
