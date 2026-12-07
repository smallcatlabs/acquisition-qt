// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include <QComboBox>
#include <QLineEdit>
#include <QSignalSpy>
#include <QTest>

#include <map>
#include <set>

#include "buyout.h"
#include "testfixtures.h"
#include "testsuite.h"
#include "ui/buyoutpanel.h"

// The price editor on its own (#252): what it commits, when, and to which
// rows. Nothing here gives the panel focus or shows it: no commit depends on
// either.
class BuyoutPanelTest : public QObject
{
    Q_OBJECT

private slots:
    void typingCommitsOnlyOnEnter();
    void enterAgainCommitsNothingMore();
    void showingAPriceCommitsNothing();
    void textThatIsNotAPriceCommitsNothingAndShows();
    void shownPriceIsNeverMarked();
    void comboChoiceCommitsAtOnce();
    void sameTargetsKeepTheTypedValue();
    void otherTargetsCommitTheTypedValueToTheOldOnes();
    void otherTargetsDropTextThatIsNotAPrice();
    void shownPriceIsReadAfterTheCommit();
    void emptiedBoxSaysSo();
    void numberWithoutCurrencyWaitsForOne();
    void noTargetsDisablesThePanel();
    void itemThatCannotBeListedCannotBePriced();
    void firstSelectedRowDecidesWhetherAMixedSelectionCanBePriced();
    void finishEditingKeepsTextItCouldNotCommit();
    void typeChoiceWithEmptyBoxStaysPendingQuietly();
    void currencyBoxSelectsByTag();
    void currentOfferIsShownForAStoredPriceAndNeverOffered();
    void retiredCurrencyIsShownForAStoredPriceAndNeverOffered_data();
    void retiredCurrencyIsShownForAStoredPriceAndNeverOffered();
    void retiredCurrencyOfAGamePriceIsShownByName();
};

namespace {

    PriceTargets items(std::initializer_list<const char *> ids)
    {
        PriceTargets targets;
        for (const char *id : ids) {
            targets.rows.push_back(PriceTarget::ForItem(std::make_shared<Item>(makeTestItem(id))));
        }
        return targets;
    }

    // A panel over a little store of prices by item id: what a commit
    // writes, the panel reads back, as it does from the buyout manager.
    struct Panel
    {
        Panel()
        {
            type = panel.findChild<QComboBox *>("buyoutTypeComboBox");
            currency = panel.findChild<QComboBox *>("buyoutCurrencyComboBox");
            value = panel.findChild<QLineEdit *>("buyoutValueLineEdit");
            if (!type || !currency || !value) {
                qFatal("BuyoutPanelTest: a control is missing");
            }
            panel.setPriceLookup([this](const PriceTarget &target) {
                if (unlistable.contains(target.item->id())) {
                    return EffectivePrice{.buyout = Buyout(), .source = PriceSource::Unlistable};
                }
                const auto it = prices.find(target.item->id());
                if (it == prices.end()) {
                    return EffectivePrice{};
                }
                // A price the game set is an item's note, and locks it.
                return EffectivePrice{.buyout = it->second,
                                      .source = it->second.IsGameSet() ? PriceSource::Note
                                                                       : PriceSource::None};
            });
            QObject::connect(&panel,
                             &BuyoutPanel::committed,
                             [this](const PriceTargets &targets, const Buyout &buyout) {
                                 for (const PriceTarget &row : targets.rows) {
                                     prices[row.item->id()] = buyout;
                                 }
                             });
            // An editable chaos price for one item.
            prices["item-a"] = makeChaosBuyout(5.0);
            prices["item-b"] = makeChaosBuyout(12.0);
            prices["item-c"] = makeChaosBuyout(13.0);
            panel.showTargets(items({"item-a"}));
        }

        std::map<QString, Buyout> prices;
        // Ids whose item cannot be listed where it is (#418).
        std::set<QString> unlistable;
        BuyoutPanel panel;
        QComboBox *type{nullptr};
        QComboBox *currency{nullptr};
        QLineEdit *value{nullptr};
    };

    Buyout committedBuyout(const QSignalSpy &spy, qsizetype n = 0)
    {
        return spy.at(n).at(1).value<Buyout>();
    }

    PriceTargets committedTargets(const QSignalSpy &spy, qsizetype n = 0)
    {
        return spy.at(n).at(0).value<PriceTargets>();
    }

} // namespace

// Typing "150" committed 1, 15 and 150, one write each. Now nothing is
// committed until Enter, and then 150 once, to the rows shown.
void BuyoutPanelTest::typingCommitsOnlyOnEnter()
{
    Panel p;
    QVERIFY(p.value->isEnabled());
    QSignalSpy committed(&p.panel, &BuyoutPanel::committed);

    p.value->clear();
    QTest::keyClicks(p.value, "150");
    QCOMPARE(committed.count(), 0);

    QTest::keyClick(p.value, Qt::Key_Return);
    QCOMPARE(committed.count(), 1);
    QCOMPARE(committedBuyout(committed).value, 150.0);
    QCOMPARE(committedBuyout(committed).currency.type, Currency::CURRENCY_CHAOS_ORB);
    QVERIFY(committedTargets(committed) == items({"item-a"}));
}

void BuyoutPanelTest::enterAgainCommitsNothingMore()
{
    Panel p;
    QSignalSpy committed(&p.panel, &BuyoutPanel::committed);

    p.value->clear();
    QTest::keyClicks(p.value, "7");
    QTest::keyClick(p.value, Qt::Key_Return);
    QTest::keyClick(p.value, Qt::Key_Return);
    QCOMPARE(committed.count(), 1);
}

// A price the panel was shown is not the user's: Enter on it, showing other
// prices and rows, and showing nothing commit nothing.
void BuyoutPanelTest::showingAPriceCommitsNothing()
{
    Panel p;
    QSignalSpy committed(&p.panel, &BuyoutPanel::committed);

    p.panel.showTargets(items({"item-b"}));
    QCOMPARE(p.value->text(), "12");
    QTest::keyClick(p.value, Qt::Key_Return);
    p.panel.showTargets(items({}));
    p.panel.showTargets(items({"item-c"}));
    p.panel.finishEditing();

    QCOMPARE(committed.count(), 0);
}

void BuyoutPanelTest::textThatIsNotAPriceCommitsNothingAndShows()
{
    Panel p;
    QSignalSpy committed(&p.panel, &BuyoutPanel::committed);
    QSignalSpy notices(&p.panel, &BuyoutPanel::notice);

    p.value->clear();
    QTest::keyClicks(p.value, "79/20");
    QTest::keyClick(p.value, Qt::Key_Return);

    QCOMPARE(committed.count(), 0);
    QCOMPARE(p.value->text(), "79/20");
    QVERIFY(!p.value->toolTip().isEmpty());
    QCOMPARE(notices.count(), 1);
    QVERIFY(notices.front().front().toString().contains("not a price"));

    // Once the text is a price again, the box no longer says otherwise.
    p.value->clear();
    QTest::keyClicks(p.value, "79");
    QVERIFY(p.value->toolTip().isEmpty());
}

// #563: the mark says that what the user typed is not a price; a price
// the panel shows is never marked. A ratio the game wrote is shown as
// written, though it could not be typed, and a mark left by typed text
// goes when other rows are shown.
void BuyoutPanelTest::shownPriceIsNeverMarked()
{
    Panel p;
    // The text is from a real store (#563).
    p.prices["item-d"] = ParseGamePrice("~price 22/10 chaos");
    p.panel.showTargets(items({"item-d"}));
    QCOMPARE(p.value->text(), QString("22/10"));
    QVERIFY(!p.value->isEnabled());
    QVERIFY2(p.value->toolTip().isEmpty(), qPrintable(p.value->toolTip()));
    QCOMPARE(p.value->styleSheet(), QString());

    p.panel.showTargets(items({"item-a"}));
    p.value->clear();
    QTest::keyClicks(p.value, "abc");
    QVERIFY(!p.value->toolTip().isEmpty());
    p.panel.showTargets(items({"item-b"}));
    QCOMPARE(p.value->text(), QString("12"));
    QVERIFY2(p.value->toolTip().isEmpty(), qPrintable(p.value->toolTip()));
    QCOMPARE(p.value->styleSheet(), QString());
}

// The type and currency are choices, not typing: they commit when chosen,
// with the value the box holds, typed or not, once.
void BuyoutPanelTest::comboChoiceCommitsAtOnce()
{
    Panel p;
    QSignalSpy committed(&p.panel, &BuyoutPanel::committed);

    p.value->clear();
    QTest::keyClicks(p.value, "150");
    p.currency->setCurrentIndex(p.currency->findData(QString("divine")));
    emit p.currency->activated(p.currency->currentIndex());

    QCOMPARE(committed.count(), 1);
    QCOMPARE(committedBuyout(committed).currency.type, Currency::CURRENCY_DIVINE_ORB);
    QCOMPARE(committedBuyout(committed).value, 150.0);
    // The typed value is committed; Enter now has nothing to add.
    QTest::keyClick(p.value, Qt::Key_Return);
    QCOMPARE(committed.count(), 1);
}

// Shown the same rows again, as a refresh does when it re-adopts the
// selection, the panel keeps the typed value; Enter then commits it.
void BuyoutPanelTest::sameTargetsKeepTheTypedValue()
{
    Panel p;
    p.panel.showTargets(items({"item-a", "item-b"}));
    QSignalSpy committed(&p.panel, &BuyoutPanel::committed);

    p.value->clear();
    QTest::keyClicks(p.value, "150");
    p.panel.showTargets(items({"item-b", "item-a"}));
    QCOMPARE(p.value->text(), "150");
    QCOMPARE(committed.count(), 0);

    QTest::keyClick(p.value, Qt::Key_Return);
    QCOMPARE(committed.count(), 1);
    QVERIFY(committedTargets(committed) == items({"item-a", "item-b"}));
}

// Shown other rows, the panel commits the typed value to the rows it was
// typed for, then shows the new rows' price, read after the commit.
void BuyoutPanelTest::otherTargetsCommitTheTypedValueToTheOldOnes()
{
    Panel p;
    QSignalSpy committed(&p.panel, &BuyoutPanel::committed);

    p.value->clear();
    QTest::keyClicks(p.value, "150");
    p.panel.showTargets(items({"item-b"}));

    QCOMPARE(committed.count(), 1);
    QVERIFY(committedTargets(committed) == items({"item-a"}));
    QCOMPARE(committedBuyout(committed).value, 150.0);
    QCOMPARE(p.value->text(), "12");

    p.panel.showTargets(items({}));
    QCOMPARE(committed.count(), 1);
}

// When the new rows include the rows typed for, what is shown is their
// price after the commit: the first target's, now the typed one.
void BuyoutPanelTest::shownPriceIsReadAfterTheCommit()
{
    Panel p;
    p.value->clear();
    QTest::keyClicks(p.value, "150");

    p.panel.showTargets(items({"item-a", "item-b"}));

    QCOMPARE(p.prices.at("item-a").value, 150.0);
    QCOMPARE(p.value->text(), "150");
    QVERIFY(!p.value->isModified());
}

// Text that is not a price, pending when other rows are shown, is dropped,
// and the panel says it was not applied.
void BuyoutPanelTest::otherTargetsDropTextThatIsNotAPrice()
{
    Panel p;
    QSignalSpy committed(&p.panel, &BuyoutPanel::committed);
    QSignalSpy notices(&p.panel, &BuyoutPanel::notice);

    p.value->clear();
    QTest::keyClicks(p.value, "abc");
    p.panel.showTargets(items({"item-b"}));

    QCOMPARE(committed.count(), 0);
    QCOMPARE(notices.count(), 1);
    QVERIFY(notices.front().front().toString().contains("not applied"));
    QCOMPARE(p.value->text(), "12");
}

// An emptied value box is not a price either: Enter says so and keeps the
// edit pending; other rows shown then say it was not applied.
void BuyoutPanelTest::emptiedBoxSaysSo()
{
    Panel p;
    QSignalSpy committed(&p.panel, &BuyoutPanel::committed);
    QSignalSpy notices(&p.panel, &BuyoutPanel::notice);

    QTest::keyClick(p.value, Qt::Key_Backspace);
    QCOMPARE(p.value->text(), QString());
    QTest::keyClick(p.value, Qt::Key_Return);
    QCOMPARE(committed.count(), 0);
    QCOMPARE(notices.count(), 1);
    QVERIFY(p.value->isModified());

    p.panel.showTargets(items({"item-b"}));
    QCOMPARE(committed.count(), 0);
    QCOMPARE(notices.count(), 2);
    QVERIFY(notices.back().front().toString().contains("nothing was applied"));
}

// A number with no currency chosen is not committed: the panel says a
// currency is needed and the number stays, pending, until one is chosen.
void BuyoutPanelTest::numberWithoutCurrencyWaitsForOne()
{
    Panel p;
    p.prices["item-d"] = Buyout();
    p.panel.showTargets(items({"item-d"}));
    QSignalSpy committed(&p.panel, &BuyoutPanel::committed);
    QSignalSpy notices(&p.panel, &BuyoutPanel::notice);
    // An unpriced row keeps the currency box as it was; here none is set.
    p.currency->setCurrentIndex(p.currency->findData(QString()));
    p.type->setCurrentIndex(p.type->findData(Buyout::BUYOUT_TYPE_BUYOUT));
    emit p.type->activated(p.type->currentIndex());
    QTest::keyClicks(p.value, "5");

    QTest::keyClick(p.value, Qt::Key_Return);
    QCOMPARE(committed.count(), 0);
    QVERIFY(notices.back().front().toString().contains("currency"));
    QCOMPARE(p.value->text(), "5");

    QTest::keyClick(p.currency, Qt::Key_Down);
    QCOMPARE(committed.count(), 1);
    QCOMPARE(committedBuyout(committed).value, 5.0);
    QCOMPARE(committedBuyout(committed).currency.type, Currency::CURRENCY_ORB_OF_ALTERATION);
}

// No targets: nothing to edit.
void BuyoutPanelTest::noTargetsDisablesThePanel()
{
    Panel p;
    QVERIFY(p.type->isEnabled());
    p.panel.showTargets(items({}));
    QVERIFY(!p.type->isEnabled());
    QVERIFY(!p.currency->isEnabled());
    QVERIFY(!p.value->isEnabled());
    QCOMPARE(p.value->text(), QString());
}

// #418: an item that cannot be listed where it is (on a guardian or the
// Wickerman) has no price, and nothing can be typed for it.
void BuyoutPanelTest::itemThatCannotBeListedCannotBePriced()
{
    Panel p;
    p.unlistable.insert("item-a");
    p.panel.showTargets(items({"item-a"}));
    QVERIFY(!p.type->isEnabled());
    QVERIFY(!p.currency->isEnabled());
    QVERIFY(!p.value->isEnabled());
    QCOMPARE(p.value->text(), QString());
}

// #418, on record with #361 (item 6): the panel shows, and enables its
// controls by, the first selected row. A selection whose first row is an
// item that cannot be listed cannot be priced; one whose first row is an
// ordinary item can (the commit then leaves the other alone, ApplyBuyout).
void BuyoutPanelTest::firstSelectedRowDecidesWhetherAMixedSelectionCanBePriced()
{
    Panel p;
    p.unlistable.insert("item-a");
    p.panel.showTargets(items({"item-a", "item-b"}));
    QVERIFY(!p.type->isEnabled());
    QVERIFY(!p.value->isEnabled());

    p.panel.showTargets(items({"item-b", "item-a"}));
    QVERIFY(p.type->isEnabled());
    QVERIFY(p.value->isEnabled());
    QCOMPARE(p.value->text(), QString("12"));
}

// finishEditing() (the window closing, a manual shop update, a clipboard
// copy) on text that is not a price says why and keeps it pending: Enter
// afterwards still says why.
void BuyoutPanelTest::finishEditingKeepsTextItCouldNotCommit()
{
    Panel p;
    QSignalSpy committed(&p.panel, &BuyoutPanel::committed);
    QSignalSpy notices(&p.panel, &BuyoutPanel::notice);
    p.value->clear();
    QTest::keyClicks(p.value, "abc");

    p.panel.finishEditing();
    QCOMPARE(notices.count(), 1);
    QCOMPARE(p.value->text(), "abc");

    QTest::keyClick(p.value, Qt::Key_Return);
    QCOMPARE(notices.count(), 2);
    QCOMPARE(committed.count(), 0);
}

// Choosing a priced type on an unpriced row with the box empty is a first
// step, not an error: no notice, and the choice stays pending through the
// same rows being shown again; typing a number and Enter then commit once.
void BuyoutPanelTest::typeChoiceWithEmptyBoxStaysPendingQuietly()
{
    Panel p;
    p.prices["item-d"] = Buyout();
    p.panel.showTargets(items({"item-d"}));
    QSignalSpy committed(&p.panel, &BuyoutPanel::committed);
    QSignalSpy notices(&p.panel, &BuyoutPanel::notice);

    p.type->setCurrentIndex(p.type->findData(Buyout::BUYOUT_TYPE_BUYOUT));
    emit p.type->activated(p.type->currentIndex());
    QCOMPARE(notices.count(), 0);
    QVERIFY(p.value->isEnabled());

    p.panel.showTargets(items({"item-d"}));
    QCOMPARE(p.type->currentData().toInt(), int(Buyout::BUYOUT_TYPE_BUYOUT));
    QVERIFY(p.value->isEnabled());

    QTest::keyClicks(p.value, "5");
    QTest::keyClick(p.value, Qt::Key_Return);
    QCOMPARE(committed.count(), 1);
    QCOMPARE(committedBuyout(committed).type, Buyout::BUYOUT_TYPE_BUYOUT);
    QCOMPARE(committedBuyout(committed).value, 5.0);
    QCOMPARE(notices.count(), 0);
}

// The currency box shows and reads a currency by its tag.
void BuyoutPanelTest::currencyBoxSelectsByTag()
{
    Panel p;
    Buyout mirror = makeChaosBuyout(2.0);
    mirror.currency = Currency::FromTag("mirror");
    p.prices["item-d"] = mirror;
    p.panel.showTargets(items({"item-d"}));
    QCOMPARE(p.currency->currentData().toString(), QString("mirror"));
    QCOMPARE(p.currency->currentText(), QString("Mirror of Kalandra"));

    QSignalSpy committed(&p.panel, &BuyoutPanel::committed);
    const int vaal = p.currency->findData(QString("vaal"));
    QVERIFY(vaal > 0);
    p.currency->setCurrentIndex(vaal);
    emit p.currency->activated(vaal);
    QCOMPARE(committed.count(), 1);
    QCOMPARE(committedBuyout(committed).currency.AsTag(), QString("vaal"));
    QCOMPARE(committedBuyout(committed).value, 2.0);
}

// #568: Current Offer is retired. The type box has no entry for it, so it
// cannot be chosen. A price stored with it is shown as what it is and is not
// edited: choosing a type replaces it, with its amount and currency, and
// there is then no way back.
void BuyoutPanelTest::currentOfferIsShownForAStoredPriceAndNeverOffered()
{
    Panel p;
    QCOMPARE(p.type->findData(Buyout::BUYOUT_TYPE_CURRENT_OFFER), -1);
    QCOMPARE(p.type->findText("Current Offer"), -1);
    QCOMPARE(p.type->count(), 5);

    // A price stored with it by an earlier version.
    Buyout offer = makeChaosBuyout(5.0);
    offer.type = Buyout::BUYOUT_TYPE_CURRENT_OFFER;
    p.prices["item-d"] = offer;
    p.panel.showTargets(items({"item-d"}));
    // With no entry current, the box reads its placeholder text.
    QCOMPARE(p.type->currentIndex(), -1);
    QCOMPARE(p.type->placeholderText(), QString("Current Offer"));
    QVERIFY(p.type->isEnabled());
    QCOMPARE(p.value->text(), QString("5"));
    QCOMPARE(p.currency->currentData().toString(), QString("chaos"));

    // Its amount and currency are shown and take no edit: an edit would
    // write the type again, and to every row selected with this one.
    QVERIFY(!p.value->isEnabled());
    QVERIFY(!p.currency->isEnabled());
    QSignalSpy committed(&p.panel, &BuyoutPanel::committed);
    QTest::keyClicks(p.value, "7");
    QTest::keyClick(p.value, Qt::Key_Return);
    QTest::keyClick(p.currency, Qt::Key_Down);
    p.panel.finishEditing();
    QCOMPARE(committed.count(), 0);
    QCOMPARE(p.prices["item-d"], offer);

    // Choosing a type replaces it, keeping what it asked.
    const int fixed = p.type->findData(Buyout::BUYOUT_TYPE_FIXED);
    p.type->setCurrentIndex(fixed);
    emit p.type->activated(fixed);
    QCOMPARE(committed.count(), 1);
    QCOMPARE(p.prices["item-d"].type, Buyout::BUYOUT_TYPE_FIXED);
    QCOMPARE(p.prices["item-d"].value, 5.0);
    QCOMPARE(p.prices["item-d"].currency.AsTag(), QString("chaos"));
    QVERIFY(p.value->isEnabled());

    // Walked by key from end to end, the box commits no Current Offer.
    for (int i = 0; i < 2 * p.type->count(); ++i) {
        QTest::keyClick(p.type, i < p.type->count() ? Qt::Key_Up : Qt::Key_Down);
        QVERIFY(p.type->currentData().toInt() != Buyout::BUYOUT_TYPE_CURRENT_OFFER);
        QVERIFY(p.prices["item-d"].type != Buyout::BUYOUT_TYPE_CURRENT_OFFER);
    }
}

void BuyoutPanelTest::retiredCurrencyIsShownForAStoredPriceAndNeverOffered_data()
{
    QTest::addColumn<QString>("tag");
    QTest::addColumn<QString>("name");
    QTest::newRow("chisel") << "chisel" << "Cartographer's Chisel";
    QTest::newRow("coin") << "coin" << "Perandus Coin";
    QTest::newRow("silver") << "silver" << "Silver Coin";
}

// #590: three currencies are no longer in the game. The currency box has no
// entry for them, so no new price is set in one. A price stored in one is
// shown as what it is and its amount is not edited: choosing a currency
// replaces it, with its type and amount, and there is then no way back.
void BuyoutPanelTest::retiredCurrencyIsShownForAStoredPriceAndNeverOffered()
{
    QFETCH(QString, tag);
    QFETCH(QString, name);
    Panel p;
    QCOMPARE(p.currency->findData(tag), -1);
    QCOMPARE(p.currency->findText(name), -1);

    // A price stored in it by an earlier version.
    Buyout stored = makeChaosBuyout(5.0);
    stored.currency = Currency::FromTag(tag);
    QCOMPARE(stored.currency.AsString(), name);
    p.prices["item-d"] = stored;
    p.prices["item-e"] = stored;
    p.panel.showTargets(items({"item-d"}));
    // With no entry current, the box reads its placeholder text.
    QCOMPARE(p.currency->currentIndex(), -1);
    QCOMPARE(p.currency->placeholderText(), name);
    QCOMPARE(p.type->currentData().toInt(), static_cast<int>(stored.type));
    QCOMPARE(p.value->text(), QString("5"));
    QVERIFY(p.type->isEnabled());
    QVERIFY(p.currency->isEnabled());

    // Its amount is shown and takes no edit: an edit would write the
    // currency again, and to every row selected with this one.
    QVERIFY(!p.value->isEnabled());
    QSignalSpy committed(&p.panel, &BuyoutPanel::committed);
    QSignalSpy notices(&p.panel, &BuyoutPanel::notice);
    QTest::keyClicks(p.value, "7");
    QTest::keyClick(p.value, Qt::Key_Return);
    p.panel.finishEditing();
    QCOMPARE(committed.count(), 0);
    QCOMPARE(p.prices["item-d"], stored);

    // Choosing a currency replaces it, keeping what it asked.
    const int vaal = p.currency->findData(QString("vaal"));
    p.currency->setCurrentIndex(vaal);
    emit p.currency->activated(vaal);
    QCOMPARE(committed.count(), 1);
    QCOMPARE(p.prices["item-d"].type, stored.type);
    QCOMPARE(p.prices["item-d"].value, 5.0);
    QCOMPARE(p.prices["item-d"].currency.AsTag(), QString("vaal"));
    QVERIFY(p.value->isEnabled());
    QCOMPARE(p.currency->placeholderText(), QString());

    // Walked by key from end to end, the box commits no such currency.
    for (int i = 0; i < 2 * p.currency->count(); ++i) {
        QTest::keyClick(p.currency, i < p.currency->count() ? Qt::Key_Up : Qt::Key_Down);
        QVERIFY(p.currency->currentData().toString() != tag);
        QVERIFY(p.prices["item-d"].currency.AsTag() != tag);
    }

    // Another priced type would write the currency again too. It is not
    // applied, and the status line names the currency.
    p.panel.showTargets(items({"item-e"}));
    QCOMPARE(p.currency->placeholderText(), name);
    committed.clear();
    notices.clear();
    const Buyout::BuyoutType other = (stored.type == Buyout::BUYOUT_TYPE_FIXED)
                                         ? Buyout::BUYOUT_TYPE_BUYOUT
                                         : Buyout::BUYOUT_TYPE_FIXED;
    p.type->setCurrentIndex(p.type->findData(other));
    emit p.type->activated(p.type->currentIndex());
    QCOMPARE(committed.count(), 0);
    QCOMPARE(notices.count(), 1);
    QVERIFY2(notices.back().front().toString().contains(name),
             qPrintable(notices.back().front().toString()));
    QCOMPARE(p.prices["item-e"], stored);
    QVERIFY(!p.value->isEnabled());

    // A type with no price replaces it, and the box then reads no currency
    // it does not offer.
    const int none = p.type->findData(Buyout::BUYOUT_TYPE_NO_PRICE);
    p.type->setCurrentIndex(none);
    emit p.type->activated(none);
    QCOMPARE(committed.count(), 1);
    QCOMPARE(p.prices["item-e"].type, Buyout::BUYOUT_TYPE_NO_PRICE);
    QCOMPARE(p.currency->placeholderText(), QString());
    QCOMPARE(p.currency->currentData().toString(), QString());
    QCOMPARE(p.currency->currentIndex(), p.currency->findData(QString()));
}

// A price the game set in one of them (a note such as "~price 5 chisel") is
// read as before. It is shown by the currency's name, and nothing of it is
// edited, as with any price the game set.
void BuyoutPanelTest::retiredCurrencyOfAGamePriceIsShownByName()
{
    Panel p;
    Buyout noted = makeChaosBuyout(5.0);
    noted.currency = Currency::FromWord(u"chisel");
    noted.source = Buyout::BUYOUT_SOURCE_GAME;
    QVERIFY(noted.IsGameSet());
    p.prices["item-d"] = noted;
    p.panel.showTargets(items({"item-d"}));
    QCOMPARE(p.currency->currentIndex(), -1);
    QCOMPARE(p.currency->placeholderText(), QString("Cartographer's Chisel"));
    QCOMPARE(p.value->text(), QString("5"));
    QVERIFY(!p.type->isEnabled());
    QVERIFY(!p.currency->isEnabled());
    QVERIFY(!p.value->isEnabled());

    // The next row's own currency is shown in its entry again.
    p.panel.showTargets(items({"item-a"}));
    QCOMPARE(p.currency->currentData().toString(), QString("chaos"));
    QCOMPARE(p.currency->placeholderText(), QString());
}

ACQ_TEST_MAIN(BuyoutPanelTest)

#include "tst_buyoutpanel.moc"
