// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include <QAction>
#include <QApplication>
#include <QInputMethodEvent>
#include <QLineEdit>
#include <QMenu>
#include <QProxyStyle>
#include <QSignalSpy>
#include <QTest>
#include <QWheelEvent>

#include <map>
#include <set>

#include "buyout.h"
#include "priceeditordriver.h"
#include "testfixtures.h"
#include "testsuite.h"
#include "ui/buyoutpanel.h"
#include "ui/menuchoicebutton.h"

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
    void aChoiceCommitsAtOnce();
    void sameTargetsKeepTheTypedValue();
    void otherTargetsCommitTheTypedValueToTheOldOnes();
    void otherTargetsDropTextThatIsNotAPrice();
    void shownPriceIsReadAfterTheCommit();
    void emptiedBoxSaysSo();
    void numberWithoutCurrencyWaitsForOne();
    void theCurrencyMenuOffersNoEntryForNoCurrency();
    void aPriceInNoCurrencyIsShownAndItsAmountTakesAnEdit();
    void noTargetsDisablesThePanel();
    void itemThatCannotBeListedCannotBePriced();
    void anyRowThatCanBePricedEnablesTheEditor();
    void aControlSetWithoutTheUserIsNotAnEntry();
    void rowsThatDifferShowNoRowsValue();
    void mixedIsShownWholeAtTheEditorsLeastWidth_data();
    void mixedIsShownWholeAtTheEditorsLeastWidth();
    void amountsWrittenAlikeThatDifferShowAsMixed();
    void aChoiceOverRowsThatDifferSendsOnlyThatField();
    void typedValueAndEnterKeepEachRowsTypeAndCurrency();
    void whatWasEnteredStaysWhileARowLacksAField();
    void whatStayedIsSentAgainOnlyByWhatIsEnteredNext();
    void theCurrencyLastUsedIsTheOneEntered_data();
    void theCurrencyLastUsedIsTheOneEntered();
    void rowsWithNoPriceTakeTheCurrencyLastUsed();
    void theCurrencyLastUsedIsNoPartOfTheEdit();
    void whatIsMissingIsSaidOfTheRowAsItIsNow();
    void anItemShowingItsTabsPriceKeepsItsOtherFields();
    void aRatioShownIsNoAmountARowKeeps();
    void aKeyOnAClosedButtonChangesNothing_data();
    void aKeyOnAClosedButtonChangesNothing();
    void theWheelOverAClosedButtonDoesNothing_data();
    void theWheelOverAClosedButtonDoesNothing();
    void textFromAnInputMethodOnAClosedButtonChangesNothing_data();
    void textFromAnInputMethodOnAClosedButtonChangesNothing();
    void enterInTheOpenMenuAppliesAtOnce();
    void aClickInTheOpenMenuAppliesAtOnce();
    void escapeClosesTheMenuWithNoChange();
    void aKeyInTheOpenMenuThatIsNoChoiceChoosesNothing_data();
    void aKeyInTheOpenMenuThatIsNoChoiceChoosesNothing();
    void theMenuMarksTheEntryShown();
    void tabGoesFromTheTypeToTheCurrencyToTheAmount();
    void finishEditingKeepsTextItCouldNotCommit();
    void typeChoiceWithEmptyBoxStaysPendingQuietly();
    void currencyButtonSelectsByTag();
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

    // A panel over a little store of prices by item id: what is written
    // there when the panel sends an edit, the panel reads back, as it does
    // from the buyout manager. The plan of an edit is the one ApplyBuyout
    // makes (PlanPriceEdit), over the store's prices, and the rows it says
    // take a price are written it.
    struct Panel
    {
        Panel()
        {
            type = panel.findChild<MenuChoiceButton *>("buyoutTypeButton");
            currency = panel.findChild<MenuChoiceButton *>("buyoutCurrencyButton");
            value = panel.findChild<QLineEdit *>("buyoutValueLineEdit");
            if (!type || !currency || !value) {
                qFatal("BuyoutPanelTest: a control is missing");
            }
            panel.setPriceLookup([this](const PriceTarget &target) {
                const auto it = shown.find(target.item->id());
                return (it == shown.end())
                           ? inForce(target.item->id())
                           : EffectivePrice{.buyout = it->second, .source = PriceSource::None};
            });
            panel.setPricePlanner(
                [this](const PriceTargets &targets,
                       const PriceEdit &edit,
                       const Currency &last_used) { return planFor(targets, edit, last_used); });
            QObject::connect(&panel,
                             &BuyoutPanel::committed,
                             &panel,
                             [this](const PriceTargets &targets,
                                    const PriceEdit &edit,
                                    const Currency &last_used) {
                                 const PricePlan plan = planFor(targets, edit, last_used);
                                 for (size_t i = 0; i < targets.rows.size(); ++i) {
                                     if (plan.rows[i].plan == RowPlan::Write) {
                                         prices[targets.rows[i].item->id()] = plan.rows[i].price;
                                     }
                                 }
                             });
            // An editable chaos price for one item.
            prices["item-a"] = makeChaosBuyout(5.0);
            prices["item-b"] = makeChaosBuyout(12.0);
            prices["item-c"] = makeChaosBuyout(13.0);
            panel.showTargets(items({"item-a"}));
        }

        PricePlan planFor(const PriceTargets &targets,
                          const PriceEdit &edit,
                          const Currency &last_used) const
        {
            std::vector<PriceRow> rows;
            for (const PriceTarget &row : targets.rows) {
                const QString id = row.item->id();
                rows.push_back(PriceRow{.price = inForce(id), .item_id = id});
            }
            return PlanPriceEdit(rows, edit, last_used);
        }

        // The price in force of the item with this id.
        EffectivePrice inForce(const QString &id) const
        {
            if (unlistable.contains(id)) {
                return EffectivePrice{.buyout = Buyout(), .source = PriceSource::Unlistable};
            }
            const auto it = prices.find(id);
            if (it == prices.end()) {
                return EffectivePrice{};
            }
            // A price the game set is an item's note, and locks it; one
            // marked inherited is its tab's, shown on the item.
            const Buyout &price = it->second;
            return EffectivePrice{.buyout = price,
                                  .source = !price.IsGameSet() ? PriceSource::None
                                            : price.inherited  ? PriceSource::TabName
                                                               : PriceSource::Note};
        }

        std::map<QString, Buyout> prices;
        // What the panel reads for an id where that is no longer its price
        // in force: the panel reads the item it was shown, and a refresh
        // can have replaced that item. The plan goes by `prices`.
        std::map<QString, Buyout> shown;
        // Ids whose item cannot be listed where it is (#418).
        std::set<QString> unlistable;
        BuyoutPanel panel;
        MenuChoiceButton *type{nullptr};
        MenuChoiceButton *currency{nullptr};
        QLineEdit *value{nullptr};
    };

    PriceTargets committedTargets(const QSignalSpy &spy, qsizetype n = 0)
    {
        return spy.at(n).at(0).value<PriceTargets>();
    }

    PriceEdit committedEdit(const QSignalSpy &spy, qsizetype n = 0)
    {
        return spy.at(n).at(1).value<PriceEdit>();
    }

    // The currency last used, which goes beside the edit.
    Currency committedLastUsed(const QSignalSpy &spy, qsizetype n = 0)
    {
        return spy.at(n).at(2).value<Currency>();
    }

    // A price set in Acquisition, by the tag its currency is stored under.
    Buyout price(Buyout::BuyoutType type, double amount, const char *tag)
    {
        return Buyout(amount, type, Currency::FromTag(tag), QDateTime::fromSecsSinceEpoch(1));
    }

    // What the panel shows where the selected rows differ (ruling 1 of #638).
    const QString MIXED = QStringLiteral("(mixed)");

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
    QCOMPARE(p.prices.at("item-a").value, 150.0);
    QCOMPARE(p.prices.at("item-a").currency.type, Currency::CURRENCY_CHAOS_ORB);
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
void BuyoutPanelTest::aChoiceCommitsAtOnce()
{
    Panel p;
    QSignalSpy committed(&p.panel, &BuyoutPanel::committed);

    p.value->clear();
    QTest::keyClicks(p.value, "150");
    chooseEntry(p.currency, QString("divine"));

    QCOMPARE(committed.count(), 1);
    QCOMPARE(p.prices.at("item-a").currency.type, Currency::CURRENCY_DIVINE_ORB);
    QCOMPARE(p.prices.at("item-a").value, 150.0);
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
    QCOMPARE(p.prices.at("item-a").value, 150.0);
    QCOMPARE(p.value->text(), "12");

    p.panel.showTargets(items({}));
    QCOMPARE(committed.count(), 1);
}

// When the new rows include the rows typed for, what is shown is their
// price after the commit: one row's alone is the typed one, and beside a
// row at 12 the amounts differ, so no row's is shown (it was the first
// row's, 150, and a choice then wrote it to both, #638).
void BuyoutPanelTest::shownPriceIsReadAfterTheCommit()
{
    Panel p;
    p.value->clear();
    QTest::keyClicks(p.value, "150");

    p.panel.showTargets(items({"item-a", "item-b"}));

    QCOMPARE(p.prices.at("item-a").value, 150.0);
    QCOMPARE(p.value->text(), QString());
    QCOMPARE(p.value->placeholderText(), MIXED);
    QVERIFY(!p.value->isModified());

    p.panel.showTargets(items({"item-a"}));
    QCOMPARE(p.value->text(), "150");
    QCOMPARE(p.value->placeholderText(), QString());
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
    // An unpriced row shows the currency last used. None is kept while
    // nothing is selected, and the row selected next shows none: the
    // button reads nothing, and no entry of its menu is the one shown.
    p.panel.showTargets(items({}));
    p.panel.showTargets(items({"item-d"}));
    QCOMPARE(p.currency->shownEntry(), -1);
    QCOMPARE(p.currency->text(), QString());
    QSignalSpy committed(&p.panel, &BuyoutPanel::committed);
    QSignalSpy notices(&p.panel, &BuyoutPanel::notice);
    chooseEntry(p.type, Buyout::BUYOUT_TYPE_BUYOUT);
    QVERIFY(p.currency->isEnabled());
    QTest::keyClicks(p.value, "5");

    QTest::keyClick(p.value, Qt::Key_Return);
    QCOMPARE(committed.count(), 0);
    QVERIFY(notices.back().front().toString().contains("currency"));
    QCOMPARE(p.value->text(), "5");

    chooseEntry(p.currency, QString("alt"));
    QCOMPARE(committed.count(), 1);
    QCOMPARE(p.prices.at("item-d").value, 5.0);
    QCOMPARE(p.prices.at("item-d").currency.type, Currency::CURRENCY_ORB_OF_ALTERATION);
}

// The currency menu lists the currencies a price can be set in and nothing
// else. It had a blank first entry for no currency, kept from the box it
// replaced; an entry that is chosen is written at once, and this one could
// only be answered "No currency chosen". It is removed (ruled on #638,
// 2026-12-13).
void BuyoutPanelTest::theCurrencyMenuOffersNoEntryForNoCurrency()
{
    Panel p;
    QCOMPARE(p.currency->findData(QString()), -1);
    const QList<QAction *> actions = p.currency->menu()->actions();
    QCOMPARE(actions.size(), qsizetype(p.currency->count()));
    QCOMPARE(p.currency->count(), 16);
    for (int entry = 0; entry < p.currency->count(); ++entry) {
        const QString tag = p.currency->entryData(entry).toString();
        QVERIFY2(!p.currency->entryText(entry).isEmpty(), qPrintable(tag));
        QVERIFY2(!actions.at(entry)->text().isEmpty(), qPrintable(tag));
        QVERIFY2(!Currency::FromTag(tag).IsNone(), qPrintable(p.currency->entryText(entry)));
    }

    // A row's currency goes, with its amount, when a type that asks none is
    // chosen for it (ruling 4): nothing of either is stored. The button
    // takes no edit then, and reads the currency last used (ruling 6).
    QSignalSpy committed(&p.panel, &BuyoutPanel::committed);
    chooseEntry(p.type, Buyout::BUYOUT_TYPE_NO_PRICE);
    QCOMPARE(committed.count(), 1);
    QCOMPARE(p.prices.at("item-a").type, Buyout::BUYOUT_TYPE_NO_PRICE);
    QVERIFY(p.prices.at("item-a").currency.IsNone());
    QCOMPARE(p.prices.at("item-a").value, 0.0);
    QVERIFY(!p.currency->isEnabled());
    QCOMPARE(p.currency->text(), QString("Chaos Orb"));
}

// A buyout stored in a currency this build does not know (a newer version
// stored it, say) is read as a buyout in no currency. The button reads
// nothing for it and shows no entry, and the amount still takes an edit, as
// it did while the menu had a blank entry for the button to show: only
// beside a currency that is one, and that the menu does not offer, is the
// amount shown and not edited. An amount alone is answered that a currency
// is needed, and a currency chosen then saves both.
void BuyoutPanelTest::aPriceInNoCurrencyIsShownAndItsAmountTakesAnEdit()
{
    Panel p;
    p.prices["item-d"] = Buyout(5.0,
                                Buyout::BUYOUT_TYPE_BUYOUT,
                                Currency(),
                                QDateTime::fromSecsSinceEpoch(1));
    p.panel.showTargets(items({"item-d"}));
    QCOMPARE(p.type->shownData().toInt(), int(Buyout::BUYOUT_TYPE_BUYOUT));
    QCOMPARE(p.currency->shownEntry(), -1);
    QCOMPARE(p.currency->text(), QString());
    QCOMPARE(p.value->text(), QString("5"));
    QVERIFY(p.type->isEnabled());
    QVERIFY(p.currency->isEnabled());
    QVERIFY(p.value->isEnabled());

    QSignalSpy committed(&p.panel, &BuyoutPanel::committed);
    QSignalSpy notices(&p.panel, &BuyoutPanel::notice);
    typeAmount(p.value, "7");
    QTest::keyClick(p.value, Qt::Key_Return);
    QCOMPARE(committed.count(), 0);
    QCOMPARE(notices.count(), 1);
    QVERIFY2(notices.back().front().toString().contains("No currency chosen"),
             qPrintable(notices.back().front().toString()));
    QCOMPARE(p.value->text(), QString("7"));

    chooseEntry(p.currency, QString("divine"));
    QCOMPARE(committed.count(), 1);
    QCOMPARE(p.prices.at("item-d"), price(Buyout::BUYOUT_TYPE_BUYOUT, 7.0, "divine"));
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
    // The three read nothing: no type, not [Inherit] either, and no
    // currency.
    QCOMPARE(p.type->shownEntry(), -1);
    QCOMPARE(p.type->text(), QString());
    QCOMPARE(p.currency->shownData().toString(), QString());
    QCOMPARE(p.currency->text(), QString());
    QCOMPARE(p.value->placeholderText(), QString());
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

// Ruling 2 of #638 (the first selected row decided, #418): one selected row
// that can be priced enables the editor, wherever it comes among the rows,
// and the editor shows it. A row that cannot be listed and a row the game
// priced are not what the editor shows, and a price entered leaves them
// alone. With no row that can be priced, the editor shows what the rows
// have, and is disabled.
void BuyoutPanelTest::anyRowThatCanBePricedEnablesTheEditor()
{
    Panel p;
    p.unlistable.insert("item-a");
    // A note, as the game sends it.
    p.prices["item-n"] = ParseGamePrice("~b/o 9 divine");
    const Buyout noted = p.prices.at("item-n");

    for (const PriceTargets &rows : {items({"item-a", "item-b"}),
                                     items({"item-b", "item-a"}),
                                     items({"item-n", "item-b"}),
                                     items({"item-a", "item-n", "item-b"})}) {
        p.panel.showTargets(rows);
        QVERIFY(p.type->isEnabled());
        QVERIFY(p.currency->isEnabled());
        QVERIFY(p.value->isEnabled());
        QCOMPARE(p.value->text(), QString("12"));
        QCOMPARE(p.currency->shownData().toString(), QString("chaos"));
    }

    typeAmount(p.value, "7");
    QTest::keyClick(p.value, Qt::Key_Return);
    QCOMPARE(p.prices.at("item-b"), makeChaosBuyout(7.0));
    QCOMPARE(p.prices.at("item-n"), noted);
    QCOMPARE(p.prices.at("item-a"), makeChaosBuyout(5.0));

    for (const PriceTargets &rows : {items({"item-n"}), items({"item-n", "item-a"})}) {
        p.panel.showTargets(rows);
        QVERIFY(!p.type->isEnabled());
        QVERIFY(!p.currency->isEnabled());
        QVERIFY(!p.value->isEnabled());
    }
    p.panel.showTargets(items({"item-n"}));
    QCOMPARE(p.value->text(), QString("9"));
    QCOMPARE(p.currency->shownData().toString(), QString("divine"));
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

    chooseEntry(p.type, Buyout::BUYOUT_TYPE_BUYOUT);
    QCOMPARE(notices.count(), 0);
    QVERIFY(p.value->isEnabled());

    p.panel.showTargets(items({"item-d"}));
    QCOMPARE(p.type->shownData().toInt(), int(Buyout::BUYOUT_TYPE_BUYOUT));
    QVERIFY(p.value->isEnabled());

    QTest::keyClicks(p.value, "5");
    QTest::keyClick(p.value, Qt::Key_Return);
    QCOMPARE(committed.count(), 1);
    QCOMPARE(p.prices.at("item-d").type, Buyout::BUYOUT_TYPE_BUYOUT);
    QCOMPARE(p.prices.at("item-d").value, 5.0);
    QCOMPARE(notices.count(), 0);
}

// The currency box shows and reads a currency by its tag.
void BuyoutPanelTest::currencyButtonSelectsByTag()
{
    Panel p;
    Buyout mirror = makeChaosBuyout(2.0);
    mirror.currency = Currency::FromTag("mirror");
    p.prices["item-d"] = mirror;
    p.panel.showTargets(items({"item-d"}));
    QCOMPARE(p.currency->shownData().toString(), QString("mirror"));
    QCOMPARE(p.currency->text(), QString("Mirror of Kalandra"));

    QSignalSpy committed(&p.panel, &BuyoutPanel::committed);
    chooseEntry(p.currency, QString("vaal"));
    QCOMPARE(committed.count(), 1);
    QCOMPARE(p.prices.at("item-d").currency.AsTag(), QString("vaal"));
    QCOMPARE(p.prices.at("item-d").value, 2.0);
}

// #568: Current Offer is retired. The type box has no entry for it, so it
// cannot be chosen. A price stored with it is shown as what it is and is not
// edited: choosing a type replaces it, with its amount and currency, and
// there is then no way back.
void BuyoutPanelTest::currentOfferIsShownForAStoredPriceAndNeverOffered()
{
    Panel p;
    QCOMPARE(p.type->findData(Buyout::BUYOUT_TYPE_CURRENT_OFFER), -1);
    for (int i = 0; i < p.type->count(); ++i) {
        QVERIFY(p.type->entryText(i) != "Current Offer");
    }
    QCOMPARE(p.type->count(), 5);

    // A price stored with it by an earlier version.
    Buyout offer = makeChaosBuyout(5.0);
    offer.type = Buyout::BUYOUT_TYPE_CURRENT_OFFER;
    p.prices["item-d"] = offer;
    p.panel.showTargets(items({"item-d"}));
    // With no entry current, the box reads its placeholder text.
    QCOMPARE(p.type->shownEntry(), -1);
    QCOMPARE(p.type->text(), QString("Current Offer"));
    QVERIFY(p.type->isEnabled());
    QCOMPARE(p.value->text(), QString("5"));
    QCOMPARE(p.currency->shownData().toString(), QString("chaos"));

    // Its amount and currency are shown and take no edit: an edit would
    // write the type again, and to every row selected with this one.
    QVERIFY(!p.value->isEnabled());
    QVERIFY(!p.currency->isEnabled());
    QSignalSpy committed(&p.panel, &BuyoutPanel::committed);
    QTest::keyClicks(p.value, "7");
    QTest::keyClick(p.value, Qt::Key_Return);
    p.panel.finishEditing();
    QCOMPARE(committed.count(), 0);
    QCOMPARE(p.prices["item-d"], offer);

    // Choosing a type replaces it, keeping what it asked.
    chooseEntry(p.type, Buyout::BUYOUT_TYPE_FIXED);
    QCOMPARE(committed.count(), 1);
    QCOMPARE(p.prices["item-d"].type, Buyout::BUYOUT_TYPE_FIXED);
    QCOMPARE(p.prices["item-d"].value, 5.0);
    QCOMPARE(p.prices["item-d"].currency.AsTag(), QString("chaos"));
    QVERIFY(p.value->isEnabled());

    // From end to end, the list has no entry that is Current Offer.
    for (int i = 0; i < p.type->count(); ++i) {
        QVERIFY(p.type->entryData(i).toInt() != Buyout::BUYOUT_TYPE_CURRENT_OFFER);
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
    for (int i = 0; i < p.currency->count(); ++i) {
        QVERIFY(p.currency->entryText(i) != name);
    }

    // A price stored in it by an earlier version.
    Buyout stored = makeChaosBuyout(5.0);
    stored.currency = Currency::FromTag(tag);
    QCOMPARE(stored.currency.AsString(), name);
    p.prices["item-d"] = stored;
    p.prices["item-e"] = stored;
    p.panel.showTargets(items({"item-d"}));
    // With no entry current, the box reads its placeholder text.
    QCOMPARE(p.currency->shownEntry(), -1);
    QCOMPARE(p.currency->text(), name);
    QCOMPARE(p.type->shownData().toInt(), static_cast<int>(stored.type));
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
    chooseEntry(p.currency, QString("vaal"));
    QCOMPARE(committed.count(), 1);
    QCOMPARE(p.prices["item-d"].type, stored.type);
    QCOMPARE(p.prices["item-d"].value, 5.0);
    QCOMPARE(p.prices["item-d"].currency.AsTag(), QString("vaal"));
    QVERIFY(p.value->isEnabled());
    QCOMPARE(p.currency->text(), p.currency->entryText(p.currency->shownEntry()));

    // From end to end, the list has no entry that is such a currency.
    for (int i = 0; i < p.currency->count(); ++i) {
        QVERIFY(p.currency->entryData(i).toString() != tag);
    }

    // Another priced type would write the currency again too. It is not
    // applied, and the status line names the currency.
    p.panel.showTargets(items({"item-e"}));
    QCOMPARE(p.currency->text(), name);
    committed.clear();
    notices.clear();
    const Buyout::BuyoutType other = (stored.type == Buyout::BUYOUT_TYPE_FIXED)
                                         ? Buyout::BUYOUT_TYPE_BUYOUT
                                         : Buyout::BUYOUT_TYPE_FIXED;
    chooseEntry(p.type, other);
    QCOMPARE(committed.count(), 0);
    QCOMPARE(notices.count(), 1);
    QVERIFY2(notices.back().front().toString().contains(name),
             qPrintable(notices.back().front().toString()));
    QCOMPARE(p.prices["item-e"], stored);
    QVERIFY(!p.value->isEnabled());

    // A type with no price replaces it, and the box then reads no currency
    // it does not offer.
    chooseEntry(p.type, Buyout::BUYOUT_TYPE_NO_PRICE);
    QCOMPARE(committed.count(), 1);
    QCOMPARE(p.prices["item-e"].type, Buyout::BUYOUT_TYPE_NO_PRICE);
    QCOMPARE(p.currency->text(), QString());
    QCOMPARE(p.currency->shownData().toString(), QString());
    QCOMPARE(p.currency->shownEntry(), -1);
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
    QCOMPARE(p.currency->shownEntry(), -1);
    QCOMPARE(p.currency->text(), QString("Cartographer's Chisel"));
    QCOMPARE(p.value->text(), QString("5"));
    QVERIFY(!p.type->isEnabled());
    QVERIFY(!p.currency->isEnabled());
    QVERIFY(!p.value->isEnabled());

    // The next row's own currency is shown in its entry again.
    p.panel.showTargets(items({"item-a"}));
    QCOMPARE(p.currency->shownData().toString(), QString("chaos"));
    QCOMPARE(p.currency->text(), p.currency->entryText(p.currency->shownEntry()));
}

// A control that was set, and not by the user (a test's showEntry, a stray
// setText), has entered nothing: the panel sends what the user entered, and
// shows its own state again.
void BuyoutPanelTest::aControlSetWithoutTheUserIsNotAnEntry()
{
    Panel p;
    QSignalSpy committed(&p.panel, &BuyoutPanel::committed);

    p.type->showEntry(p.type->findData(Buyout::BUYOUT_TYPE_FIXED));
    p.currency->showEntry(p.currency->findData(QString("divine")));
    p.value->setText("99");
    QTest::keyClick(p.value, Qt::Key_Return);
    p.panel.finishEditing();
    QCOMPARE(committed.count(), 0);
    QCOMPARE(p.prices.at("item-a"), makeChaosBuyout(5.0));

    typeAmount(p.value, "7");
    QTest::keyClick(p.value, Qt::Key_Return);
    QCOMPARE(committed.count(), 1);
    QCOMPARE(committedEdit(committed), PriceEdit{.amount = 7.0});
    QCOMPARE(p.prices.at("item-a"), makeChaosBuyout(7.0));
    QCOMPARE(p.type->shownData().toInt(), int(Buyout::BUYOUT_TYPE_BUYOUT));
    QCOMPARE(p.currency->shownData().toString(), QString("chaos"));
    QCOMPARE(p.value->text(), QString("7"));
}

// Two amounts that are written the same, to the fifteen digits an amount
// is written in, and are not the same number: the rows differ, and the box
// shows no row's amount. It showed "1" for both.
void BuyoutPanelTest::amountsWrittenAlikeThatDifferShowAsMixed()
{
    Panel p;
    p.prices["item-a"] = price(Buyout::BUYOUT_TYPE_BUYOUT, 1.0, "chaos");
    p.prices["item-b"] = price(Buyout::BUYOUT_TYPE_BUYOUT, 1.000000000000001, "chaos");

    p.panel.showTargets(items({"item-a", "item-b"}));

    QCOMPARE(p.value->text(), QString());
    QCOMPARE(p.value->placeholderText(), MIXED);
    QCOMPARE(p.currency->shownData().toString(), QString("chaos"));
}

// Ruling 1 of #638: a field the selected rows differ in shows no row's
// value. The box reads "(mixed)" with no entry current, and the value box
// is empty with the same placeholder. A field they agree in shows it.
void BuyoutPanelTest::rowsThatDifferShowNoRowsValue()
{
    Panel p;
    p.prices["item-f"] = price(Buyout::BUYOUT_TYPE_FIXED, 12.0, "divine");
    p.prices["item-g"] = price(Buyout::BUYOUT_TYPE_BUYOUT, 5.0, "divine");
    p.prices["item-d"] = Buyout();

    // 5 chaos and 12 chaos: only the amounts differ.
    p.panel.showTargets(items({"item-a", "item-b"}));
    QCOMPARE(p.type->shownData().toInt(), int(Buyout::BUYOUT_TYPE_BUYOUT));
    QCOMPARE(p.currency->shownData().toString(), QString("chaos"));
    QCOMPARE(p.value->text(), QString());
    QCOMPARE(p.value->placeholderText(), MIXED);

    // 5 chaos and 5 divine: only the currencies differ.
    p.panel.showTargets(items({"item-a", "item-g"}));
    QCOMPARE(p.type->shownData().toInt(), int(Buyout::BUYOUT_TYPE_BUYOUT));
    QCOMPARE(p.currency->shownEntry(), -1);
    QCOMPARE(p.currency->text(), MIXED);
    QCOMPARE(p.value->text(), QString("5"));
    QCOMPARE(p.value->placeholderText(), QString());

    // A buyout of 5 chaos beside a fixed price of 12 divine, and a priced
    // row beside one with no price, in either order: everything differs.
    for (const PriceTargets &rows : {items({"item-a", "item-f"}),
                                     items({"item-f", "item-a"}),
                                     items({"item-a", "item-d"}),
                                     items({"item-d", "item-a"})}) {
        p.panel.showTargets(rows);
        QCOMPARE(p.type->shownEntry(), -1);
        QCOMPARE(p.type->text(), MIXED);
        QCOMPARE(p.currency->shownEntry(), -1);
        QCOMPARE(p.currency->text(), MIXED);
        QCOMPARE(p.value->text(), QString());
        QCOMPARE(p.value->placeholderText(), MIXED);
        // One of the rows asks an amount: all three take an edit.
        QVERIFY(p.type->isEnabled());
        QVERIFY(p.currency->isEnabled());
        QVERIFY(p.value->isEnabled());
        QCOMPARE(p.value->styleSheet(), QString());
    }

    // One row again: its own, and nothing mixed.
    p.panel.showTargets(items({"item-a"}));
    QCOMPARE(p.type->shownData().toInt(), int(Buyout::BUYOUT_TYPE_BUYOUT));
    QCOMPARE(p.type->text(), p.type->entryText(p.type->shownEntry()));
    QCOMPARE(p.currency->shownData().toString(), QString("chaos"));
    QCOMPARE(p.currency->text(), p.currency->entryText(p.currency->shownEntry()));
    QCOMPARE(p.value->text(), QString("5"));
    QCOMPARE(p.value->placeholderText(), QString());
}

namespace {

    // A style that keeps more of a line edit's width for its frame than the
    // size it gives for contents allows for. Qt's Windows 11 style is one
    // (read in Qt 6.11, not run here): it keeps four pixels on either side
    // (SE_LineEditContents), and its size for contents (CT_LineEdit) adds
    // the width of the frame's line alone. This one keeps four more on
    // either side than the style the tests run under.
    class FrameKeepingStyle : public QProxyStyle
    {
    public:
        QRect subElementRect(SubElement element,
                             const QStyleOption *option,
                             const QWidget *widget) const override
        {
            const QRect rect = QProxyStyle::subElementRect(element, option, widget);
            return (element == SE_LineEditContents) ? rect.adjusted(4, 0, -4, 0) : rect;
        }
    };

} // namespace

void BuyoutPanelTest::mixedIsShownWholeAtTheEditorsLeastWidth_data()
{
    QTest::addColumn<bool>("frameKeeping");
    QTest::newRow("the style the tests run under") << false;
    QTest::newRow("a style that keeps more for the frame than its sizes allow for") << true;
}

// Ruling 1 of #638 as it looks: where the amounts differ the value box
// reads "(mixed)", all of it, however little room the editor is given. The
// window gives it the least it asks for when the list above it is narrow,
// and of a QLineEdit that is room for one character: the box read "(mix".
// The room is what the style leaves the text when the box is drawn, which
// under some styles is less than the size they give for a text allows for:
// asked for by that size, the box still read "(mix" under such a style.
void BuyoutPanelTest::mixedIsShownWholeAtTheEditorsLeastWidth()
{
    QFETCH(bool, frameKeeping);
    FrameKeepingStyle style; // outlives the panel
    Panel p;
    if (frameKeeping) {
        p.value->setStyle(&style);
    }
    p.panel.showTargets(items({"item-a", "item-b"}));
    QCOMPARE(p.value->text(), QString());
    QCOMPARE(p.value->placeholderText(), MIXED);

    p.panel.resize(p.panel.minimumSizeHint());
    p.panel.show();
    QVERIFY(QTest::qWaitForWindowExposed(&p.panel));
    QCOMPARE(p.panel.width(), p.panel.minimumSizeHint().width());
    QCOMPARE(p.value->width(), p.value->minimumSizeHint().width());

    QCOMPARE(placeholderAsDrawn(*p.value), MIXED);
    // The helper tells a box that is too narrow: it is not always whole.
    p.value->setFixedWidth(p.value->width() / 2);
    QVERIFY(placeholderAsDrawn(*p.value) != MIXED);
}

// #638 itself: a currency chosen over a buyout of 150 chaos and a fixed
// price of 12 alch wrote the first row's type and amount to both. The
// choice now sends the currency and nothing else, and each row keeps its
// type and its amount; a type chosen afterwards sends the type alone.
void BuyoutPanelTest::aChoiceOverRowsThatDifferSendsOnlyThatField()
{
    for (const bool reversed : {false, true}) {
        Panel p;
        p.prices["item-a"] = makeChaosBuyout(150.0);
        p.prices["item-f"] = price(Buyout::BUYOUT_TYPE_FIXED, 12.0, "alch");
        p.panel.showTargets(reversed ? items({"item-f", "item-a"}) : items({"item-a", "item-f"}));
        QSignalSpy committed(&p.panel, &BuyoutPanel::committed);

        chooseEntry(p.currency, QString("divine"));
        QCOMPARE(committed.count(), 1);
        QCOMPARE(committedEdit(committed), PriceEdit{.currency = Currency::FromTag("divine")});
        QCOMPARE(p.prices.at("item-a"), price(Buyout::BUYOUT_TYPE_BUYOUT, 150.0, "divine"));
        QCOMPARE(p.prices.at("item-f"), price(Buyout::BUYOUT_TYPE_FIXED, 12.0, "divine"));
        QCOMPARE(p.currency->shownData().toString(), QString("divine"));
        QCOMPARE(p.value->text(), QString());
        QCOMPARE(p.value->placeholderText(), MIXED);
        QCOMPARE(p.type->text(), MIXED);

        chooseEntry(p.type, Buyout::BUYOUT_TYPE_FIXED);
        QCOMPARE(committed.count(), 2);
        QCOMPARE(committedEdit(committed, 1), PriceEdit{.type = Buyout::BUYOUT_TYPE_FIXED});
        QCOMPARE(p.prices.at("item-a"), price(Buyout::BUYOUT_TYPE_FIXED, 150.0, "divine"));
        QCOMPARE(p.prices.at("item-f"), price(Buyout::BUYOUT_TYPE_FIXED, 12.0, "divine"));
        // Nothing is left entered.
        QTest::keyClick(p.value, Qt::Key_Return);
        p.panel.finishEditing();
        QCOMPARE(committed.count(), 2);
    }
}

// An amount typed over rows of two types and two currencies, and Enter: the
// amount alone is sent, and each row keeps its type and its currency.
void BuyoutPanelTest::typedValueAndEnterKeepEachRowsTypeAndCurrency()
{
    Panel p;
    p.prices["item-f"] = price(Buyout::BUYOUT_TYPE_FIXED, 12.0, "divine");
    p.panel.showTargets(items({"item-a", "item-f"}));
    QSignalSpy committed(&p.panel, &BuyoutPanel::committed);
    QVERIFY(p.value->isEnabled());

    QTest::keyClicks(p.value, "7");
    QCOMPARE(committed.count(), 0);
    QTest::keyClick(p.value, Qt::Key_Return);

    QCOMPARE(committed.count(), 1);
    QCOMPARE(committedEdit(committed), PriceEdit{.amount = 7.0});
    QCOMPARE(p.prices.at("item-a"), price(Buyout::BUYOUT_TYPE_BUYOUT, 7.0, "chaos"));
    QCOMPARE(p.prices.at("item-f"), price(Buyout::BUYOUT_TYPE_FIXED, 7.0, "divine"));
    // Every row now has the amount, and the others still differ.
    QCOMPARE(p.value->text(), QString("7"));
    QCOMPARE(p.value->placeholderText(), QString());
    QCOMPARE(p.type->text(), MIXED);
    QCOMPARE(p.currency->text(), MIXED);
    QTest::keyClick(p.value, Qt::Key_Return);
    QCOMPARE(committed.count(), 1);
}

// Ruling 3 of #638: a row that lacks a field the edit does not supply is
// skipped, and the others are written. What was entered then stays shown,
// and goes again with the next thing entered, until every row has taken it:
// so a row with a price and a row with none are priced in one go.
void BuyoutPanelTest::whatWasEnteredStaysWhileARowLacksAField()
{
    Panel p;
    p.prices["item-d"] = Buyout();
    p.panel.showTargets(items({"item-a", "item-d"}));
    QSignalSpy committed(&p.panel, &BuyoutPanel::committed);
    QSignalSpy notices(&p.panel, &BuyoutPanel::notice);

    QTest::keyClicks(p.value, "7");
    QTest::keyClick(p.value, Qt::Key_Return);
    QCOMPARE(committed.count(), 1);
    QCOMPARE(committedEdit(committed, 0), PriceEdit{.amount = 7.0});
    QCOMPARE(p.prices.at("item-a"), makeChaosBuyout(7.0));
    QVERIFY(p.prices.at("item-d").IsNull());
    QCOMPARE(p.value->text(), QString("7"));

    // The same rows shown again, as by a refresh, leave it.
    p.panel.showTargets(items({"item-d", "item-a"}));
    QCOMPARE(committed.count(), 1);
    QCOMPARE(p.value->text(), QString("7"));

    // The row has no currency either, and the rows differ in theirs, so
    // none is sent for it.
    chooseEntry(p.type, Buyout::BUYOUT_TYPE_BUYOUT);
    QCOMPARE(committed.count(), 2);
    QCOMPARE(committedEdit(committed, 1),
             (PriceEdit{.type = Buyout::BUYOUT_TYPE_BUYOUT, .amount = 7.0}));
    QVERIFY(p.prices.at("item-d").IsNull());
    QCOMPARE(p.type->shownData().toInt(), int(Buyout::BUYOUT_TYPE_BUYOUT));
    QCOMPARE(p.value->text(), QString("7"));

    chooseEntry(p.currency, QString("chaos"));
    QCOMPARE(committed.count(), 3);
    QCOMPARE(committedEdit(committed, 2), makeChaosEdit(7.0));
    QCOMPARE(p.prices.at("item-a"), makeChaosBuyout(7.0));
    QCOMPARE(p.prices.at("item-d"), makeChaosBuyout(7.0));

    // Every row took it: nothing is entered any more.
    QTest::keyClick(p.value, Qt::Key_Return);
    p.panel.finishEditing();
    QCOMPARE(committed.count(), 3);
    // The window says how many rows were skipped (ApplyBuyoutNotice); the
    // panel had nothing to refuse.
    QCOMPARE(notices.count(), 0);
}

// What stayed entered because a row lacked a field has been sent as it is.
// It goes again when the user enters something more or presses Enter, which
// is what can make a row take it. Other rows being shown, and
// finishEditing(), are not that: they send what was entered and not sent
// yet, and of what stayed there is nothing. So the rows are not written,
// and the status line and the log not told, a second time for one edit.
void BuyoutPanelTest::whatStayedIsSentAgainOnlyByWhatIsEnteredNext()
{
    Panel p;
    p.prices["item-d"] = Buyout();
    p.panel.showTargets(items({"item-a", "item-d"}));
    QSignalSpy committed(&p.panel, &BuyoutPanel::committed);

    QTest::keyClicks(p.value, "7");
    QTest::keyClick(p.value, Qt::Key_Return);
    QCOMPARE(committed.count(), 1);
    QCOMPARE(p.value->text(), QString("7"));

    // Nothing more was entered: nothing more is sent, and it stays shown.
    p.panel.finishEditing();
    QCOMPARE(committed.count(), 1);
    QCOMPARE(p.value->text(), QString("7"));

    // Enter asks for it again.
    QTest::keyClick(p.value, Qt::Key_Return);
    QCOMPARE(committed.count(), 2);
    QCOMPARE(committedEdit(committed, 1), PriceEdit{.amount = 7.0});

    // Other rows: what stayed is dropped, unsent.
    p.panel.showTargets(items({"item-b"}));
    QCOMPARE(committed.count(), 2);
    QCOMPARE(p.value->text(), QString("12"));
    QCOMPARE(p.prices.at("item-b"), makeChaosBuyout(12.0));
    QVERIFY(p.prices.at("item-d").IsNull());

    // Something typed after the send has not been sent, and other rows
    // being shown sends it, with what stayed, to the rows it was typed for.
    p.panel.showTargets(items({"item-a", "item-d"}));
    committed.clear();
    QTest::keyClicks(p.value, "7");
    QTest::keyClick(p.value, Qt::Key_Return);
    QCOMPARE(committed.count(), 1);
    typeAmount(p.value, "8");
    p.panel.showTargets(items({"item-c"}));
    QCOMPARE(committed.count(), 2);
    QVERIFY(committedTargets(committed, 1) == items({"item-a", "item-d"}));
    QCOMPARE(committedEdit(committed, 1), PriceEdit{.amount = 8.0});
    QCOMPARE(p.prices.at("item-a"), makeChaosBuyout(8.0));
    QCOMPARE(p.value->text(), QString("13"));

    p.panel.showTargets(items({"item-b"}));
    p.panel.finishEditing();
    QCOMPARE(committed.count(), 2);
}

void BuyoutPanelTest::theCurrencyLastUsedIsTheOneEntered_data()
{
    QTest::addColumn<bool>("refreshed");
    QTest::newRow("no refresh") << false;
    QTest::newRow("a refresh that keeps the selection") << true;
}

void BuyoutPanelTest::theCurrencyLastUsedIsTheOneEntered()
{
    QFETCH(bool, refreshed);
    Panel p;
    // The text is from a real store (#563).
    Buyout named = ParseGamePrice("~price 22/10 chaos");
    named.inherited = true;
    p.prices["item-r"] = named;
    p.prices["item-d"] = Buyout();
    p.panel.showTargets(items({"item-r"}));
    QSignalSpy committed(&p.panel, &BuyoutPanel::committed);
    QCOMPARE(p.currency->shownData().toString(), QString("chaos"));

    chooseEntry(p.currency, QString("divine"));
    QCOMPARE(committed.count(), 0);
    QCOMPARE(p.currency->shownData().toString(), QString("divine"));

    if (refreshed) {
        p.panel.showTargets(items({"item-r"}));
        QCOMPARE(p.currency->shownData().toString(), QString("divine"));
    }

    p.panel.showTargets(items({"item-d"}));
    QCOMPARE(committed.count(), 0);
    QCOMPARE(p.currency->shownData().toString(), QString("divine"));

    // And a price entered for the row is in it.
    chooseEntry(p.type, Buyout::BUYOUT_TYPE_BUYOUT);
    QTest::keyClicks(p.value, "5");
    QTest::keyClick(p.value, Qt::Key_Return);
    QCOMPARE(p.prices.at("item-d"), price(Buyout::BUYOUT_TYPE_BUYOUT, 5.0, "divine"));
}

// Ruling 6 of #638: rows with no price show the currency last used, and a
// price entered for them is in it. It is no part of the edit, which is
// what the user entered: it goes beside it, and is used only when no
// selected row has a currency. It replaces no row's.
void BuyoutPanelTest::rowsWithNoPriceTakeTheCurrencyLastUsed()
{
    Panel p; // item-a is shown, at 5 chaos
    p.prices["item-d"] = Buyout();
    p.prices["item-e"] = Buyout();
    p.panel.showTargets(items({"item-d", "item-e"}));
    QSignalSpy committed(&p.panel, &BuyoutPanel::committed);
    QSignalSpy notices(&p.panel, &BuyoutPanel::notice);
    QCOMPARE(p.type->shownData().toInt(), int(Buyout::BUYOUT_TYPE_INHERIT));
    QCOMPARE(p.currency->shownData().toString(), QString("chaos"));
    QVERIFY(!p.currency->isEnabled());
    QVERIFY(!p.value->isEnabled());

    // A type that asks an amount, chosen before one is typed, is a first
    // step for every row: nothing is sent, and nothing is said.
    chooseEntry(p.type, Buyout::BUYOUT_TYPE_BUYOUT);
    QCOMPARE(committed.count(), 0);
    QCOMPARE(notices.count(), 0);
    QVERIFY(p.currency->isEnabled());
    QVERIFY(p.value->isEnabled());

    QTest::keyClicks(p.value, "5");
    QTest::keyClick(p.value, Qt::Key_Return);
    QCOMPARE(committed.count(), 1);
    QCOMPARE(committedEdit(committed),
             (PriceEdit{.type = Buyout::BUYOUT_TYPE_BUYOUT, .amount = 5.0}));
    QCOMPARE(committedLastUsed(committed), Currency::FromTag("chaos"));
    QCOMPARE(p.prices.at("item-d"), makeChaosBuyout(5.0));
    QCOMPARE(p.prices.at("item-e"), makeChaosBuyout(5.0));
    QCOMPARE(notices.count(), 0);

    // Beside a row priced in divine, a row with no price is not given the
    // currency last used: the rows differ, and the user chooses.
    p.prices["item-g"] = price(Buyout::BUYOUT_TYPE_BUYOUT, 3.0, "divine");
    p.prices["item-h"] = Buyout();
    p.panel.showTargets(items({"item-g", "item-h"}));
    QCOMPARE(p.currency->text(), MIXED);
    committed.clear();
    QTest::keyClicks(p.value, "8");
    QTest::keyClick(p.value, Qt::Key_Return);
    QCOMPARE(committed.count(), 1);
    QCOMPARE(committedEdit(committed), PriceEdit{.amount = 8.0});
    QCOMPARE(p.prices.at("item-g"), price(Buyout::BUYOUT_TYPE_BUYOUT, 8.0, "divine"));
    QVERIFY(p.prices.at("item-h").IsNull());
    // Nor with a type chosen for it: it lacks a currency, which is not
    // shown and so not taken from the one last used.
    chooseEntry(p.type, Buyout::BUYOUT_TYPE_FIXED);
    QCOMPARE(p.prices.at("item-g"), price(Buyout::BUYOUT_TYPE_FIXED, 8.0, "divine"));
    QVERIFY(p.prices.at("item-h").IsNull());
    QCOMPARE(p.currency->text(), MIXED);
}

// The panel reads the items it was shown, and a refresh can replace one
// before what was entered is sent. What an edit does is the plan's, made
// for the rows as they are then, and nothing is decided from what the panel
// last read. The row is shown with no price, so the currency reads the one
// last used, chaos. By now it is at 3 divine. Buyout is chosen: the edit is
// the type alone, and the row keeps its divine. The currency last used
// went as part of the edit, as though chosen, and replaced it.
void BuyoutPanelTest::theCurrencyLastUsedIsNoPartOfTheEdit()
{
    Panel p; // item-a is shown, at 5 chaos
    p.prices["item-d"] = price(Buyout::BUYOUT_TYPE_FIXED, 3.0, "divine");
    p.shown["item-d"] = Buyout();
    p.panel.showTargets(items({"item-d"}));
    QCOMPARE(p.currency->shownData().toString(), QString("chaos"));
    QSignalSpy committed(&p.panel, &BuyoutPanel::committed);
    chooseEntry(p.type, Buyout::BUYOUT_TYPE_BUYOUT);
    QCOMPARE(committed.count(), 1);
    QCOMPARE(committedEdit(committed), PriceEdit{.type = Buyout::BUYOUT_TYPE_BUYOUT});
    QCOMPARE(p.prices.at("item-d"), price(Buyout::BUYOUT_TYPE_BUYOUT, 3.0, "divine"));
}

// So with what is said of an edit that is not sent. The row is shown at 5
// chaos, and by now is at 5 in a currency that can no longer be chosen. A
// type is chosen, which would write that currency again: the status line
// names it. It said that no currency was chosen, of the chaos the panel
// had read.
void BuyoutPanelTest::whatIsMissingIsSaidOfTheRowAsItIsNow()
{
    Panel p;
    Buyout retired = makeChaosBuyout(5.0);
    retired.currency = Currency::FromTag("coin");
    p.prices["item-d"] = retired;
    p.shown["item-d"] = makeChaosBuyout(5.0);
    p.panel.showTargets(items({"item-d"}));
    QSignalSpy notices(&p.panel, &BuyoutPanel::notice);
    chooseEntry(p.type, Buyout::BUYOUT_TYPE_FIXED);
    QCOMPARE(notices.count(), 1);
    QVERIFY2(notices.back().front().toString().contains("Perandus Coin can no longer"),
             qPrintable(notices.back().front().toString()));
    QCOMPARE(p.prices.at("item-d"), retired);
}

// Ruling 5 of #638: an item that shows its tab's price keeps that price's
// other fields when one field is edited, and so gets a price of its own,
// alone (as before) and beside a row that differs from it.
void BuyoutPanelTest::anItemShowingItsTabsPriceKeepsItsOtherFields()
{
    Panel p;
    Buyout tabs = price(Buyout::BUYOUT_TYPE_FIXED, 3.0, "alch");
    tabs.inherited = true;
    p.prices["item-i"] = tabs;
    p.prices["item-j"] = tabs;

    p.panel.showTargets(items({"item-i", "item-a"}));
    chooseEntry(p.currency, QString("divine"));
    QCOMPARE(p.prices.at("item-i"), price(Buyout::BUYOUT_TYPE_FIXED, 3.0, "divine"));
    QVERIFY(!p.prices.at("item-i").inherited);
    QCOMPARE(p.prices.at("item-a"), price(Buyout::BUYOUT_TYPE_BUYOUT, 5.0, "divine"));

    p.panel.showTargets(items({"item-j"}));
    QCOMPARE(p.value->text(), QString("3"));
    typeAmount(p.value, "4");
    QTest::keyClick(p.value, Qt::Key_Return);
    QCOMPARE(p.prices.at("item-j"), price(Buyout::BUYOUT_TYPE_FIXED, 4.0, "alch"));
    QVERIFY(!p.prices.at("item-j").inherited);
}

// A ratio, which only the game writes, is shown as written on an item that
// stacks and shows its tab's name price. It is no amount the item keeps: a
// type or currency chosen for it is refused as before, with the ratio named
// as no price, until an amount is typed.
void BuyoutPanelTest::aRatioShownIsNoAmountARowKeeps()
{
    Panel p;
    // The text is from a real store (#563).
    Buyout named = ParseGamePrice("~price 22/10 chaos");
    named.inherited = true;
    p.prices["item-r"] = named;
    p.panel.showTargets(items({"item-r"}));
    QSignalSpy committed(&p.panel, &BuyoutPanel::committed);
    QSignalSpy notices(&p.panel, &BuyoutPanel::notice);
    QCOMPARE(p.value->text(), QString("22/10"));
    QVERIFY(p.type->isEnabled());
    QVERIFY(p.value->isEnabled());

    chooseEntry(p.type, Buyout::BUYOUT_TYPE_BUYOUT);
    QCOMPARE(committed.count(), 0);
    QCOMPARE(notices.count(), 1);
    QVERIFY2(notices.back().front().toString().contains("\"22/10\" is not a price"),
             qPrintable(notices.back().front().toString()));
    QCOMPARE(p.prices.at("item-r"), named);

    typeAmount(p.value, "3");
    QTest::keyClick(p.value, Qt::Key_Return);
    QCOMPARE(committed.count(), 1);
    QCOMPARE(p.prices.at("item-r"), price(Buyout::BUYOUT_TYPE_BUYOUT, 3.0, "chaos"));
    QVERIFY(!p.prices.at("item-r").IsGameSet());
}

namespace {

    // The panel shown, as a menu opens only for a button on the screen,
    // with one row at a buyout of 5 chaos; and what must not change when a
    // key or the wheel reaches a closed button.
    struct ShownPanel : Panel
    {
        ShownPanel()
            : committed(&panel, &BuyoutPanel::committed)
        {
            panel.show();
            if (!QTest::qWaitForWindowExposed(&panel)) {
                qFatal("BuyoutPanelTest: the panel was not shown");
            }
            before = prices;
        }
        ~ShownPanel()
        {
            type->menu()->hide();
            currency->menu()->hide();
        }

        MenuChoiceButton *button(const QString &name) const
        {
            return name == "type" ? type : currency;
        }
        // Nothing was sent and nothing written, and each button reads what
        // it read: a buyout, in chaos.
        bool unchanged() const
        {
            return committed.isEmpty() && (prices == before)
                   && (type->shownData().toInt() == Buyout::BUYOUT_TYPE_BUYOUT)
                   && (type->text() == "Buyout") && (currency->shownData().toString() == "chaos")
                   && (currency->text() == "Chaos Orb");
        }
        // What a failed check says of it.
        QByteArray state() const
        {
            return QString("the type button reads %1, the currency button %2, %3 sent")
                .arg(type->text(), currency->text())
                .arg(committed.count())
                .toUtf8();
        }

        QSignalSpy committed;
        std::map<QString, Buyout> before;
    };

    // The texts of the entries a menu marks.
    QStringList marked(const QMenu *menu)
    {
        QStringList texts;
        for (const QAction *action : menu->actions()) {
            if (action->isChecked()) {
                texts.append(action->text());
            }
        }
        return texts;
    }

    QString highlighted(const QMenu *menu)
    {
        return menu->activeAction() ? menu->activeAction()->text() : QString("(none)");
    }

} // namespace

// Ruling 7 of #638: the type and the currency change only through the open
// list. Each is a button that shows an entry and opens a menu of them, and
// a closed button has no entry to move to: no key changes what it shows or
// the price of a row (on a combo box, Up from Buyout was [Ignore] for every
// selected row at once). Up and Down open the menu, as the keys that press
// a button do; no other key does anything, a typed letter included.
// Escape then closes the menu, and nothing has been entered.
void BuyoutPanelTest::aKeyOnAClosedButtonChangesNothing_data()
{
    QTest::addColumn<QString>("name");
    QTest::addColumn<int>("key");
    QTest::addColumn<int>("modifiers");
    QTest::addColumn<QString>("text");
    QTest::addColumn<bool>("opens");
    for (const char *name : {"type", "currency"}) {
        const auto row = [name](const char *key_name,
                                Qt::Key key,
                                bool opens,
                                Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
            QTest::addRow("%s button, %s", name, key_name)
                << QString(name) << int(key) << int(modifiers) << QString() << opens;
        };
        row("Up", Qt::Key_Up, true);
        row("Down", Qt::Key_Down, true);
        row("Alt+Down", Qt::Key_Down, true, Qt::AltModifier);
        row("Space", Qt::Key_Space, true);
        row("Return", Qt::Key_Return, true);
        row("Enter", Qt::Key_Enter, true, Qt::KeypadModifier);
        row("Page Up", Qt::Key_PageUp, false);
        row("Page Down", Qt::Key_PageDown, false);
        row("Home", Qt::Key_Home, false);
        row("End", Qt::Key_End, false);
        row("Left", Qt::Key_Left, false);
        row("Right", Qt::Key_Right, false);
        row("F4", Qt::Key_F4, false);
    }
    // A letter typed went to the next entry of a combo box that begins
    // with it.
    const auto letter = [](const char *name, const char *text, Qt::Key key) {
        QTest::addRow("%s button, the character %s", name, text)
            << QString(name) << int(key) << int(Qt::NoModifier) << QString(text) << false;
    };
    letter("type", "f", Qt::Key_F);
    letter("type", "n", Qt::Key_N);
    letter("type", "[", Qt::Key_BracketLeft);
    letter("currency", "d", Qt::Key_D);
    letter("currency", "e", Qt::Key_E);
    letter("currency", "V", Qt::Key_V);
}

void BuyoutPanelTest::aKeyOnAClosedButtonChangesNothing()
{
    QFETCH(QString, name);
    QFETCH(int, key);
    QFETCH(int, modifiers);
    QFETCH(QString, text);
    QFETCH(bool, opens);
    ShownPanel p;
    MenuChoiceButton *button = p.button(name);
    QMenu *menu = button->menu();
    QVERIFY(button->isEnabled());
    QVERIFY(!menu->isVisible());

    if (text.isEmpty()) {
        QTest::keyClick(button, static_cast<Qt::Key>(key), Qt::KeyboardModifiers(modifiers));
    } else {
        QTest::keyClicks(button, text);
    }

    QVERIFY2(p.unchanged(), p.state().constData());
    QCOMPARE(menu->isVisible(), opens);

    if (opens) {
        QTest::keyClick(menu, Qt::Key_Escape);
        QVERIFY(!menu->isVisible());
    }
    p.panel.finishEditing();
    QVERIFY2(p.unchanged(), p.state().constData());
}

// The wheel turned over a closed combo box went to the next entry, or the
// one before, and wrote it to every selected row. Over a button it does
// nothing.
void BuyoutPanelTest::theWheelOverAClosedButtonDoesNothing_data()
{
    QTest::addColumn<QString>("name");
    QTest::addColumn<int>("turn");
    QTest::newRow("type button, away") << "type" << 120;
    QTest::newRow("type button, towards") << "type" << -120;
    QTest::newRow("currency button, away") << "currency" << 120;
    QTest::newRow("currency button, towards") << "currency" << -120;
}

void BuyoutPanelTest::theWheelOverAClosedButtonDoesNothing()
{
    QFETCH(QString, name);
    QFETCH(int, turn);
    ShownPanel p;
    MenuChoiceButton *button = p.button(name);
    const QPoint at = button->rect().center();

    // Three notches, as a turn of the wheel sends them.
    for (int notch = 0; notch < 3; ++notch) {
        QWheelEvent wheel(at,
                          button->mapToGlobal(at),
                          QPoint(),
                          QPoint(0, turn),
                          Qt::NoButton,
                          Qt::NoModifier,
                          Qt::NoScrollPhase,
                          false);
        QApplication::sendEvent(button, &wheel);
    }

    QVERIFY2(p.unchanged(), p.state().constData());
    QVERIFY(!button->menu()->isVisible());
    p.panel.finishEditing();
    QVERIFY2(p.unchanged(), p.state().constData());
}

// Text an input method commits reaches a control as an event of its own,
// not as a key: a combo box searched its entries for it, went to the one
// found and said the user chose it, with its list never opened. A button
// takes no text.
void BuyoutPanelTest::textFromAnInputMethodOnAClosedButtonChangesNothing_data()
{
    QTest::addColumn<QString>("name");
    QTest::addColumn<QString>("text");
    QTest::newRow("type button, f") << "type" << "f";
    QTest::newRow("type button, [") << "type" << "[";
    QTest::newRow("currency button, d") << "currency" << "d";
    QTest::newRow("currency button, e") << "currency" << "e";
}

void BuyoutPanelTest::textFromAnInputMethodOnAClosedButtonChangesNothing()
{
    QFETCH(QString, name);
    QFETCH(QString, text);
    ShownPanel p;
    MenuChoiceButton *button = p.button(name);

    QInputMethodEvent typed;
    typed.setCommitString(text);
    QApplication::sendEvent(button, &typed);

    QVERIFY2(p.unchanged(), p.state().constData());
    QVERIFY(!button->menu()->isVisible());
    p.panel.finishEditing();
    QVERIFY2(p.unchanged(), p.state().constData());
}

// A menu opened from the keys starts at the entry shown. The arrow keys
// move the highlight, which changes nothing, and Enter applies the entry
// at once, as a choice always did.
void BuyoutPanelTest::enterInTheOpenMenuAppliesAtOnce()
{
    ShownPanel p;
    QMenu *menu = p.type->menu();
    QTest::keyClick(p.type, Qt::Key_Down);
    QVERIFY(menu->isVisible());
    QCOMPARE(highlighted(menu), QString("Buyout"));

    QTest::keyClick(menu, Qt::Key_Down);
    QCOMPARE(highlighted(menu), QString("Fixed price"));
    QVERIFY2(p.unchanged(), p.state().constData());

    QTest::keyClick(menu, Qt::Key_Return);
    QVERIFY(!menu->isVisible());
    QCOMPARE(p.committed.count(), 1);
    QCOMPARE(committedEdit(p.committed), PriceEdit{.type = Buyout::BUYOUT_TYPE_FIXED});
    QCOMPARE(p.prices.at("item-a"), price(Buyout::BUYOUT_TYPE_FIXED, 5.0, "chaos"));
    QCOMPARE(p.type->shownData().toInt(), int(Buyout::BUYOUT_TYPE_FIXED));
    QCOMPARE(p.type->text(), QString("Fixed price"));
}

// A click on the button opens its menu, and a click on an entry there
// applies it at once.
void BuyoutPanelTest::aClickInTheOpenMenuAppliesAtOnce()
{
    ShownPanel p;
    QMenu *menu = p.currency->menu();
    QTest::mouseClick(p.currency, Qt::LeftButton);
    QVERIFY(menu->isVisible());
    QVERIFY2(p.unchanged(), p.state().constData());

    QAction *divine = menu->actions().at(p.currency->findData(QString("divine")));
    QCOMPARE(divine->text(), QString("Divine Orb"));
    const QPoint at = menu->actionGeometry(divine).center();
    QTest::mouseMove(menu, at);
    QTest::mouseClick(menu, Qt::LeftButton, Qt::NoModifier, at);

    QTRY_VERIFY(!menu->isVisible());
    QCOMPARE(p.committed.count(), 1);
    QCOMPARE(committedEdit(p.committed), PriceEdit{.currency = Currency::FromTag("divine")});
    QCOMPARE(p.prices.at("item-a"), price(Buyout::BUYOUT_TYPE_BUYOUT, 5.0, "divine"));
    QCOMPARE(p.currency->shownData().toString(), QString("divine"));
    QCOMPARE(p.currency->text(), QString("Divine Orb"));
}

// Escape closes the open menu wherever its highlight was moved to, and
// nothing is changed or entered.
void BuyoutPanelTest::escapeClosesTheMenuWithNoChange()
{
    for (const char *name : {"type", "currency"}) {
        ShownPanel p;
        QMenu *menu = p.button(name)->menu();
        QTest::keyClick(p.button(name), Qt::Key_Up);
        QVERIFY(menu->isVisible());
        const QString first = highlighted(menu);
        QTest::keyClick(menu, Qt::Key_Down);
        QTest::keyClick(menu, Qt::Key_Down);
        QVERIFY(highlighted(menu) != first);

        QTest::keyClick(menu, Qt::Key_Escape);
        QVERIFY(!menu->isVisible());
        QVERIFY2(p.unchanged(), p.state().constData());
        QTest::keyClick(p.value, Qt::Key_Return);
        p.panel.finishEditing();
        QVERIFY2(p.unchanged(), p.state().constData());
    }
}

// In the open menu only choosing an entry chooses, and these keys are none
// that a menu chooses its highlighted entry for (a menu does that for
// Enter, and under some styles for Space; the keys are the menu's own, and
// the button adds and removes none). The open list of a combo box also took
// its highlighted entry when F4 or Alt+Down closed it: over rows that
// differ the box read (mixed), its list opened with its first entry
// highlighted, and closing it so made every selected row [Ignore]. Here
// none of these keys chooses, whether the menu opened at an entry (one row)
// or at none (rows that differ).
void BuyoutPanelTest::aKeyInTheOpenMenuThatIsNoChoiceChoosesNothing_data()
{
    QTest::addColumn<bool>("differ");
    QTest::addColumn<QString>("name");
    QTest::addColumn<int>("key");
    QTest::addColumn<int>("modifiers");
    for (const bool differ : {true, false}) {
        for (const char *name : {"type", "currency"}) {
            const auto row = [differ, name](const char *key_name,
                                            Qt::Key key,
                                            Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
                QTest::addRow("%s, %s menu, %s", differ ? "rows that differ" : "one row", name, key_name)
                    << differ << QString(name) << int(key) << int(modifiers);
            };
            row("F4", Qt::Key_F4);
            row("Alt+Down", Qt::Key_Down, Qt::AltModifier);
            row("Escape", Qt::Key_Escape);
            row("Left", Qt::Key_Left);
            row("Right", Qt::Key_Right);
            row("Tab", Qt::Key_Tab);
            row("the letter f", Qt::Key_F);
            row("the letter d", Qt::Key_D);
        }
    }
}

void BuyoutPanelTest::aKeyInTheOpenMenuThatIsNoChoiceChoosesNothing()
{
    QFETCH(bool, differ);
    QFETCH(QString, name);
    QFETCH(int, key);
    QFETCH(int, modifiers);
    Panel p;
    if (differ) {
        p.prices["item-f"] = price(Buyout::BUYOUT_TYPE_FIXED, 12.0, "divine");
        p.panel.showTargets(items({"item-a", "item-f"}));
    }
    p.panel.show();
    QVERIFY(QTest::qWaitForWindowExposed(&p.panel));
    MenuChoiceButton *button = name == "type" ? p.type : p.currency;
    QMenu *menu = button->menu();
    QCOMPARE(button->text(), differ ? MIXED : button->entryText(button->shownEntry()));
    QSignalSpy committed(&p.panel, &BuyoutPanel::committed);
    const std::map<QString, Buyout> before = p.prices;
    const QString shown = button->text();

    QTest::keyClick(button, Qt::Key_Down);
    QVERIFY(menu->isVisible());
    // Where the rows differ no entry is shown, and none is highlighted.
    QCOMPARE(highlighted(menu), differ ? QString("(none)") : shown);
    QTest::keyClick(menu, static_cast<Qt::Key>(key), Qt::KeyboardModifiers(modifiers));
    menu->hide();
    p.panel.finishEditing();

    QCOMPARE(committed.count(), 0);
    QVERIFY(p.prices == before);
    QCOMPARE(button->text(), shown);
}

// The open menu marks the entry its button shows, so that the user sees
// where they are; and none where the button shows none.
void BuyoutPanelTest::theMenuMarksTheEntryShown()
{
    ShownPanel p;
    const auto marks = [](MenuChoiceButton *button) {
        button->showMenu();
        const QStringList texts = button->menu()->isVisible()
                                      ? marked(button->menu())
                                      : QStringList{"(the menu did not open)"};
        button->menu()->hide();
        return texts;
    };
    QCOMPARE(marks(p.type), QStringList{"Buyout"});
    QCOMPARE(marks(p.currency), QStringList{"Chaos Orb"});

    // A choice is marked when the button shows it, and the one before it
    // no longer.
    chooseEntry(p.type, Buyout::BUYOUT_TYPE_FIXED);
    chooseEntry(p.currency, QString("divine"));
    QCOMPARE(marks(p.type), QStringList{"Fixed price"});
    QCOMPARE(marks(p.currency), QStringList{"Divine Orb"});

    // Rows that differ: (mixed) is no entry.
    p.panel.showTargets(items({"item-a", "item-b"}));
    QCOMPARE(p.type->text(), MIXED);
    QCOMPARE(p.currency->text(), MIXED);
    QCOMPARE(marks(p.type), QStringList());
    QCOMPARE(marks(p.currency), QStringList());

    // A choice made and refused (a buyout wants an amount the unpriced row
    // has not) marks what the button shows, which is what was entered.
    p.prices["item-d"] = Buyout();
    p.panel.showTargets(items({"item-d"}));
    chooseEntry(p.type, Buyout::BUYOUT_TYPE_BUYOUT);
    QCOMPARE(marks(p.type), QStringList{"Buyout"});
}

// The three controls are reached by Tab in the order they stand in, as the
// boxes were.
void BuyoutPanelTest::tabGoesFromTheTypeToTheCurrencyToTheAmount()
{
    ShownPanel p;
    p.panel.activateWindow();
    p.type->setFocus();
    QTRY_VERIFY(p.type->hasFocus());
    QTest::keyClick(p.type, Qt::Key_Tab);
    QVERIFY(p.currency->hasFocus());
    QTest::keyClick(p.currency, Qt::Key_Tab);
    QVERIFY(p.value->hasFocus());
    QTest::keyClick(p.value, Qt::Key_Backtab);
    QVERIFY(p.currency->hasFocus());
    QVERIFY(!p.type->menu()->isVisible());
    QVERIFY(!p.currency->menu()->isVisible());
    QVERIFY2(p.unchanged(), p.state().constData());
}

ACQ_TEST_MAIN(BuyoutPanelTest)

#include "tst_buyoutpanel.moc"
