// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include <QSettings>
#include <QSignalSpy>
#include <QSqlQuery>
#include <QTest>

#include "applybuyout.h"
#include "buyoutmanager.h"
#include "itemsmanager.h"
#include "logcapture.h"
#include "testfixtures.h"
#include "testsuite.h"

// The price-edit command without a window (#298): the selection policy is
// the caller's; what is locked, what is saved and how the edit reaches the
// model are pinned here.
class ApplyBuyoutTest : public QObject
{
    Q_OBJECT

private slots:
    void appliesToTabsAndItems();
    void leavesGamePricedTargetsAlone();
    void countsWhatWasNotSaved();
    void isOneBatch();
    void noticeNamesTheCause();
    void targetsCompareAsSets();
    void resolvesTargetsThatAreStillThere();
    void resolvesToTheCopyWhereItWasShown();
    void anItemNoLongerWhereItWasShownIsMissing();
    void copiesInTwoChildrenOfOneTabAreTwoTargets();
    void noticeStatesEveryReason();
    void aRowsPriceIsComposedFromTheEditAndItsOwn();
    void aCurrencyAloneLeavesEachRowItsAmount();
    void noPriceIgnoreAndInheritAreATypeAndNothingElse();
    void aRowThatLacksAFieldTakesNoPrice();
    void aRetiredTypeOrCurrencyIsNotKept();
    void aRowPricedInTheGameTakesNoPrice();
    void anItemShowingItsTabsPriceKeepsThatPricesOtherFields();
    void aComposedPriceNeverCarriesTheGamesSourceOrALot();
    void heldPriceIsReadFieldByField();
    void amountsWrittenAlikeAreOneAmountOnlyWhenEqual();
    void rowsPricedInTheGameStayOutOfWhatIsHeld();
    void withNoRowToPriceEveryRowIsRead();
    void aTabAndItsItemAreComposedBeforeEitherIsWritten();
    void rowsThatLackAFieldAreSkippedCountedAndLogged();
    void aTypeThatAsksNoAmountIsStoredAlone();
    void twoCopiesSelectedResolveEachToItsOwn();
    void copiesThatWouldTakeDifferentPricesAreNotWritten_data();
    void copiesThatWouldTakeDifferentPricesAreNotWritten();
    void aCopyPricedInTheGameBesideOneThatIsNotIsNoConflict_data();
    void aCopyPricedInTheGameBesideOneThatIsNotIsNoConflict();
    void aCopyThatCannotBeListedBesideOneThatCanIsNoConflict_data();
    void aCopyThatCannotBeListedBesideOneThatCanIsNoConflict();
    void copiesThatTakeOnePriceAreOneWrite();
    void thePlanSaysWhatAnEditDoesToEachRow();
    void thePlanSaysWhenThereIsNothingToSendYet();
    void copiesWithAmountsAMillionthApartAreNotOnePrice_data();
    void copiesWithAmountsAMillionthApartAreNotOnePrice();
};

namespace {

    struct Fixture
    {
        Fixture()
            : settings(buyouts.tempDir.filePath("settings.ini"), QSettings::IniFormat)
            , items(settings, *buyouts.manager)
        {}

        BuyoutManagerFixture buyouts;
        QSettings settings;
        ItemsManager items;
    };

    // A stash item as the API sends it; "note" only when the player wrote one.
    std::shared_ptr<Item> makeItem(const QString &id,
                                   const ItemLocation &location,
                                   const QString &note = QString())
    {
        const QString note_field = note.isEmpty() ? QString()
                                                  : QString(R"("note": "%1",)").arg(note);
        const QByteArray json = QString(R"({
            "verified": false,
            "w": 1,
            "h": 1,
            "icon": "https://web.poecdn.com/image/test.png",
            "id": "%1",
            "name": "",
            "typeLine": "Iron Ring",
            "baseType": "Iron Ring",
            "identified": true,
            "ilvl": 1,
            %2
            "x": 0,
            "y": 0
        })")
                                    .arg(id, note_field)
                                    .toUtf8();
        return std::make_shared<Item>(makeTestItem(json.constData(), location));
    }

    // A price set in Acquisition, by the tag its currency is stored under.
    Buyout price(Buyout::BuyoutType type, double amount, const char *tag)
    {
        return Buyout(amount, type, Currency::FromTag(tag), QDateTime::fromSecsSinceEpoch(1));
    }

    // The price in force of a row, by where it comes from.
    EffectivePrice ownPrice(const Buyout &buyout)
    {
        return EffectivePrice{.buyout = buyout, .source = PriceSource::ManualItem};
    }

    EffectivePrice tabsPrice(Buyout buyout)
    {
        buyout.inherited = true;
        return EffectivePrice{.buyout = buyout, .source = PriceSource::ManualTab};
    }

    EffectivePrice tabNamesPrice(const char *name)
    {
        Buyout buyout = ParseGamePrice(name);
        buyout.inherited = true;
        return EffectivePrice{.buyout = buyout, .source = PriceSource::TabName};
    }

    EffectivePrice notesPrice(const char *note)
    {
        return EffectivePrice{.buyout = ParseGamePrice(note), .source = PriceSource::Note};
    }

    EffectivePrice cannotBeListed()
    {
        return EffectivePrice{.buyout = Buyout(), .source = PriceSource::Unlistable};
    }

    Currency tagged(const char *tag)
    {
        return Currency::FromTag(tag);
    }

} // namespace

void ApplyBuyoutTest::appliesToTabsAndItems()
{
    Fixture f;
    const ItemLocation tab = makeTestStashLocation("stash-a", "Dump", 0);
    const auto own = makeItem("item-own", tab);
    const auto other = makeItem("item-other", tab);
    f.items.OnItemsRefreshed({own, other}, {tab}, false);

    BuyoutTargets targets;
    targets.tabs.push_back(tab);
    targets.items.push_back(own.get());
    const ApplyBuyoutResult result = ApplyBuyout(*f.buyouts.manager,
                                                 f.items,
                                                 targets,
                                                 makeChaosEdit(7.0));

    QCOMPARE(result.applied, 2);
    QCOMPARE(result.locked, 0);
    QCOMPARE(result.not_saved, 0);
    QCOMPARE(f.buyouts.manager->GetTab(tab).value, 7.0);
    QCOMPARE(f.buyouts.manager->Get(*own).value, 7.0);
    QVERIFY(!f.buyouts.manager->Get(*own).IsInherited());
    // The item without its own price shows the tab's.
    QCOMPARE(f.buyouts.manager->Effective(*other).buyout.value, 7.0);
    QVERIFY(f.buyouts.manager->Effective(*other).buyout.IsInherited());
}

void ApplyBuyoutTest::leavesGamePricedTargetsAlone()
{
    Fixture f;
    const ItemLocation dump = makeTestStashLocation("stash-dump", "Dump", 0);
    const ItemLocation priced = makeTestStashLocation("stash-priced", "~price 2 chaos", 1);
    const auto noted = makeItem("item-noted", dump, "~b/o 5 chaos");
    const auto inside = makeItem("item-inside", priced);
    f.items.OnItemsRefreshed({noted, inside}, {dump, priced}, false);

    BuyoutTargets targets;
    targets.tabs.push_back(priced);
    targets.items = {noted.get(), inside.get()};
    const ApplyBuyoutResult result = ApplyBuyout(*f.buyouts.manager,
                                                 f.items,
                                                 targets,
                                                 makeChaosEdit(7.0));

    // The note and the tab's name are locked. The item inside the tab only
    // shows the name's price, so it is given its own, which wins (#459).
    QCOMPARE(result.applied, 1);
    QCOMPARE(result.locked, 2);
    QCOMPARE(result.not_saved, 0);
    QCOMPARE(f.buyouts.manager->Effective(*noted).buyout.value, 5.0);
    QCOMPARE(f.buyouts.manager->EffectiveTab(priced).buyout.value, 2.0);
    QCOMPARE(f.buyouts.manager->Effective(*inside).source, PriceSource::ManualItem);
    QCOMPARE(f.buyouts.manager->Effective(*inside).buyout.value, 7.0);
}

void ApplyBuyoutTest::countsWhatWasNotSaved()
{
    Fixture f;
    const ItemLocation tab = makeTestStashLocation("stash-b", "Dump", 0);
    const auto item = makeItem("item-b", tab);
    f.items.OnItemsRefreshed({item}, {tab}, false);

    QSqlQuery q(*f.buyouts.db);
    QVERIFY(q.exec("CREATE TRIGGER block_item_insert BEFORE INSERT ON item_buyouts "
                   "BEGIN SELECT RAISE(FAIL, 'test: insert blocked'); END"));
    BuyoutTargets targets;
    targets.tabs.push_back(tab);
    targets.items.push_back(item.get());
    const ApplyBuyoutResult result = ApplyBuyout(*f.buyouts.manager,
                                                 f.items,
                                                 targets,
                                                 makeChaosEdit(7.0));

    QCOMPARE(result.applied, 1);
    QCOMPARE(result.not_saved, 1);
    QVERIFY(f.buyouts.manager->Get(*item).IsInherited());
}

// One command is one model update (M3 R2-5), the propagation pass included.
void ApplyBuyoutTest::isOneBatch()
{
    Fixture f;
    const ItemLocation tab = makeTestStashLocation("stash-c", "Dump", 0);
    const auto first = makeItem("item-c1", tab);
    const auto second = makeItem("item-c2", tab);
    f.items.OnItemsRefreshed({first, second}, {tab}, false);

    QSignalSpy changes(f.buyouts.manager.get(), &BuyoutManager::BuyoutsChanged);
    BuyoutTargets targets;
    targets.tabs.push_back(tab);
    targets.items.push_back(first.get());
    ApplyBuyout(*f.buyouts.manager, f.items, targets, makeChaosEdit(7.0));

    QCOMPARE(changes.count(), 1);
}

void ApplyBuyoutTest::noticeNamesTheCause()
{
    // Rows the price was typed for that went away are counted.
    ApplyBuyoutResult gone;
    gone.applied = 1;
    gone.missing = 2;
    const QString missing = ApplyBuyoutNotice(gone, true);
    QVERIFY2(missing.contains("2 row(s)") && missing.contains("no longer there"),
             qPrintable(missing));
    // Which, for an item, is its tab: it may well be in another.
    QVERIFY2(missing.contains("no longer in that tab"), qPrintable(missing));
    QVERIFY(
        ApplyBuyoutNotice(ApplyBuyoutResult{.applied = 2, .locked = 0, .not_saved = 0, .missing = 0},
                          true)
            .isEmpty());
    // Rows priced in the game are left alone, and the user is told why.
    const QString locked = ApplyBuyoutNotice(ApplyBuyoutResult{.applied = 2,
                                                               .locked = 1,
                                                               .not_saved = 0,
                                                               .missing = 0},
                                             true);
    QVERIFY2(locked.contains("in the game"), qPrintable(locked));
    const QString rejected = ApplyBuyoutNotice(ApplyBuyoutResult{.applied = 0,
                                                                 .locked = 0,
                                                                 .not_saved = 1,
                                                                 .missing = 0},
                                               true);
    QVERIFY(rejected.contains("log file"));
    const QString unloaded = ApplyBuyoutNotice(ApplyBuyoutResult{.applied = 0,
                                                                 .locked = 0,
                                                                 .not_saved = 1,
                                                                 .missing = 0},
                                               false);
    QVERIFY(unloaded.contains("cannot be saved in this session"));
}

// The same rows in another order are the same targets; an item is
// compared by its id and the tab it is shown in (a refresh's replacement
// there is the same target) and a tab by its type and id, so a renamed tab
// is the same target.
void ApplyBuyoutTest::targetsCompareAsSets()
{
    const ItemLocation tab = makeTestStashLocation("stash-x", "Before", 0);
    const auto a = makeItem("a", tab);
    const auto b = makeItem("b", tab);
    PriceTargets first;
    first.rows = {PriceTarget::ForItem(a), PriceTarget::ForItem(b), PriceTarget::ForLocation(tab)};
    PriceTargets second;
    second.rows = {PriceTarget::ForLocation(makeTestStashLocation("stash-x", "After", 0)),
                   PriceTarget::ForItem(makeItem("b", tab)),
                   PriceTarget::ForItem(a)};
    QVERIFY(first == second);

    second.rows.pop_back();
    QVERIFY(!(first == second));
    QVERIFY(PriceTargets() == PriceTargets());

    // An item is in two tabs until a refresh has read the one it left. Its
    // two rows are two targets: what is entered for one is not for the
    // other.
    const ItemLocation other = makeTestStashLocation("stash-y", "Other", 1);
    PriceTargets shown_here;
    shown_here.rows = {PriceTarget::ForItem(a)};
    PriceTargets shown_there;
    shown_there.rows = {PriceTarget::ForItem(makeItem("a", other))};
    QVERIFY(!(shown_here == shown_there));
    // Where it is in its tab is no part of that.
    PriceTargets renamed_tab;
    renamed_tab.rows = {
        PriceTarget::ForItem(makeItem("a", makeTestStashLocation("stash-x", "After", 3)))};
    QVERIFY(shown_here == renamed_tab);
}

// An item a refresh replaced with the same id resolves to the new object;
// an item or tab that is gone is counted, not resolved.
void ApplyBuyoutTest::resolvesTargetsThatAreStillThere()
{
    Fixture f;
    const ItemLocation tab = makeTestStashLocation("stash-r", "Dump", 0);
    const ItemLocation gone_tab = makeTestStashLocation("stash-gone", "Gone", 1);
    const auto kept = makeItem("item-kept", tab);
    const auto gone = makeItem("item-gone", tab);
    f.items.OnItemsRefreshed({kept, gone}, {tab, gone_tab}, false);
    const auto replacement = makeItem("item-kept", tab);
    f.items.OnItemsRefreshed({replacement}, {tab}, false);

    PriceTargets targets;
    targets.rows = {PriceTarget::ForItem(kept),
                    PriceTarget::ForItem(gone),
                    PriceTarget::ForLocation(tab),
                    PriceTarget::ForLocation(gone_tab)};
    const ResolvedTargets resolved = ResolvePriceTargets(targets,
                                                         f.items.items(),
                                                         f.items.locationInventory());

    QCOMPARE(resolved.missing, 2);
    QCOMPARE(resolved.targets.items.size(), size_t(1));
    QCOMPARE(resolved.targets.items.front(), replacement.get());
    QCOMPARE(resolved.targets.tabs.size(), size_t(1));
    QCOMPARE(resolved.targets.tabs.front().id(), tab.id());
}

// Mid-refresh an id can sit in two tabs. The target resolves to the copy in
// the tab it was shown in, so the lock check sees that copy's tab: shown in
// an ordinary tab, it is not refused because another copy sits in a tab
// priced in the game.
void ApplyBuyoutTest::resolvesToTheCopyWhereItWasShown()
{
    Fixture f;
    const ItemLocation priced = makeTestStashLocation("stash-priced", "~price 2 chaos", 0);
    const ItemLocation plain = makeTestStashLocation("stash-plain", "Dump", 1);
    const auto in_priced = makeItem("item-twice", priced);
    const auto in_plain = makeItem("item-twice", plain);
    f.items.OnItemsRefreshed({in_priced, in_plain}, {priced, plain}, false);

    PriceTargets shown_plain;
    shown_plain.rows = {PriceTarget::ForItem(in_plain)};
    const ResolvedTargets resolved = ResolvePriceTargets(shown_plain,
                                                         f.items.items(),
                                                         f.items.locationInventory());
    QCOMPARE(resolved.targets.items.size(), size_t(1));
    QCOMPARE(resolved.targets.items.front(), in_plain.get());

    PriceTargets shown_priced;
    shown_priced.rows = {PriceTarget::ForItem(in_priced)};
    QCOMPARE(ResolvePriceTargets(shown_priced, f.items.items(), f.items.locationInventory())
                 .targets.items.front(),
             in_priced.get());
}

// A row is an item in one tab. An item that is no longer in that tab is
// gone from the row, wherever else it is: the row resolves to nothing and
// is counted. It resolved to any copy of the id, and a price entered for
// the row of one tab was written for the item as it is in another.
void ApplyBuyoutTest::anItemNoLongerWhereItWasShownIsMissing()
{
    Fixture f;
    const ItemLocation left = makeTestStashLocation("stash-left", "Dump", 0);
    const ItemLocation shop = makeTestStashLocation("stash-shop", "Shop", 1);
    const auto shown = makeItem("item-moved", left);
    f.items.OnItemsRefreshed({makeItem("item-moved", shop)}, {left, shop}, false);

    PriceTargets targets;
    targets.rows = {PriceTarget::ForItem(shown)};
    const ResolvedTargets resolved = ResolvePriceTargets(targets,
                                                         f.items.items(),
                                                         f.items.locationInventory());

    QCOMPARE(resolved.missing, 1);
    QVERIFY(resolved.targets.items.empty());
}

// The children of a Map or Unique tab show under the one tab
// (ItemLocation::id() is the parent's) and are fetched each by its own id
// (fetch_id()). An item moved from one child to another is in both until
// the child it left is read again: two copies under one tab. Each is its
// own target, and resolves to itself: by the tab alone the second resolved
// to the first, and with a price note on one of them the writer was given
// the wrong one to refuse or to price.
void ApplyBuyoutTest::copiesInTwoChildrenOfOneTabAreTwoTargets()
{
    Fixture f;
    const ItemLocation maps = makeTestStashLocation("stash-maps", "Maps", 0);
    ItemLocation left = maps;
    left.setFetchId("child-left");
    ItemLocation went = maps;
    went.setFetchId("child-went");
    const auto in_left = makeItem("item-twice", left);
    const auto in_went = makeItem("item-twice", went, "~b/o 5 chaos");
    QCOMPARE(in_left->location().fetch_id(), QString("child-left"));
    QCOMPARE(in_went->location().id(), in_left->location().id());
    f.items.OnItemsRefreshed({in_left, in_went}, {maps}, false);

    PriceTargets shown_left;
    shown_left.rows = {PriceTarget::ForItem(in_left)};
    PriceTargets shown_went;
    shown_went.rows = {PriceTarget::ForItem(in_went)};
    const auto resolve = [&f](const PriceTargets &targets) {
        return ResolvePriceTargets(targets, f.items.items(), f.items.locationInventory());
    };
    QCOMPARE(resolve(shown_left).targets.items, std::vector<const Item *>{in_left.get()});
    QCOMPARE(resolve(shown_went).targets.items, std::vector<const Item *>{in_went.get()});
    QVERIFY(!(shown_left == shown_went));

    // A reply that replaces the object in the same child leaves the target.
    PriceTargets read_again;
    read_again.rows = {PriceTarget::ForItem(makeItem("item-twice", went))};
    QVERIFY(shown_went == read_again);
    // And the copy a reply took out of its child is gone, though the other
    // child, under the same tab, has one.
    f.items.OnTabRefreshed(left, {});
    QCOMPARE(resolve(shown_left).missing, 1);
    QVERIFY(resolve(shown_left).targets.items.empty());
}

// Every reason that applies is stated, with its count, not just the first.
void ApplyBuyoutTest::noticeStatesEveryReason()
{
    ApplyBuyoutResult result;
    result.applied = 1;
    result.locked = 2;
    result.not_saved = 3;
    result.missing = 4;
    const QString notice = ApplyBuyoutNotice(result, true);
    QVERIFY2(notice.contains("saved for 1 row"), qPrintable(notice));
    QVERIFY2(notice.contains("2 row(s) are priced in the game"), qPrintable(notice));
    QVERIFY2(notice.contains("not saved for 3 row"), qPrintable(notice));
    QVERIFY2(notice.contains("4 row(s)"), qPrintable(notice));
}

// #638: an edit holds the fields that were entered. Each field of a row's
// new price is the edit's, or else the row's own.
void ApplyBuyoutTest::aRowsPriceIsComposedFromTheEditAndItsOwn()
{
    const EffectivePrice row = ownPrice(price(Buyout::BUYOUT_TYPE_BUYOUT, 5.0, "chaos"));

    const auto typed = ComposePrice(row, PriceEdit{.type = Buyout::BUYOUT_TYPE_FIXED});
    QVERIFY(typed.has_value());
    QCOMPARE(typed->type, Buyout::BUYOUT_TYPE_FIXED);
    QCOMPARE(typed->value, 5.0);
    QCOMPARE(typed->currency.AsTag(), QString("chaos"));

    const auto amount = ComposePrice(row, PriceEdit{.amount = 2.5});
    QVERIFY(amount.has_value());
    QCOMPARE(amount->type, Buyout::BUYOUT_TYPE_BUYOUT);
    QCOMPARE(amount->value, 2.5);
    QCOMPARE(amount->currency.AsTag(), QString("chaos"));

    // A row with no price takes one whose three fields are all the edit's.
    const PriceEdit whole{.type = Buyout::BUYOUT_TYPE_FIXED,
                          .currency = tagged("divine"),
                          .amount = 3.0};
    for (const EffectivePrice &any : {EffectivePrice{}, row}) {
        const auto all = ComposePrice(any, whole);
        QVERIFY(all.has_value());
        QCOMPARE(*all, price(Buyout::BUYOUT_TYPE_FIXED, 3.0, "divine"));
    }
    // The writer dates it.
    QVERIFY(typed->last_update.isNull());
}

// The case of #638: a currency chosen over rows at 150 and 12 leaves each
// its amount, and its type.
void ApplyBuyoutTest::aCurrencyAloneLeavesEachRowItsAmount()
{
    const PriceEdit edit{.currency = tagged("divine")};

    const auto dear = ComposePrice(ownPrice(price(Buyout::BUYOUT_TYPE_BUYOUT, 150.0, "chaos")),
                                   edit);
    const auto cheap = ComposePrice(ownPrice(price(Buyout::BUYOUT_TYPE_FIXED, 12.0, "alch")), edit);

    QVERIFY(dear.has_value() && cheap.has_value());
    QCOMPARE(*dear, price(Buyout::BUYOUT_TYPE_BUYOUT, 150.0, "divine"));
    QCOMPARE(*cheap, price(Buyout::BUYOUT_TYPE_FIXED, 12.0, "divine"));
}

// Ruling 4 of #638: these types store no currency and no amount, whatever
// the row had and whatever the edit holds beside the type.
void ApplyBuyoutTest::noPriceIgnoreAndInheritAreATypeAndNothingElse()
{
    const EffectivePrice row = ownPrice(price(Buyout::BUYOUT_TYPE_BUYOUT, 5.0, "chaos"));
    for (const Buyout::BuyoutType type :
         {Buyout::BUYOUT_TYPE_NO_PRICE, Buyout::BUYOUT_TYPE_IGNORE, Buyout::BUYOUT_TYPE_INHERIT}) {
        for (const PriceEdit &edit :
             {PriceEdit{.type = type},
              PriceEdit{.type = type, .currency = tagged("divine"), .amount = 9.0}}) {
            const auto composed = ComposePrice(row, edit);
            QVERIFY(composed.has_value());
            QCOMPARE(composed->type, type);
            QCOMPARE(composed->value, 0.0);
            QVERIFY(composed->currency.IsNone());
            QVERIFY(composed->IsValid());
        }
    }
    // Back on a priced type, the row has no amount to keep.
    const auto none = ComposePrice(row, PriceEdit{.type = Buyout::BUYOUT_TYPE_NO_PRICE});
    const auto back = ComposePrice(ownPrice(*none), PriceEdit{.type = Buyout::BUYOUT_TYPE_BUYOUT});
    QVERIFY(!back.has_value());
    QCOMPARE(back.error(), PriceRefusal::NoAmount);

    // A row an earlier version stored as No price with an amount and a
    // currency is read as what it is, and keeps neither.
    const EffectivePrice old = ownPrice(price(Buyout::BUYOUT_TYPE_NO_PRICE, 5.0, "chaos"));
    QCOMPARE(ReadHeldPrice({old}).type, Held<Buyout::BuyoutType>(Buyout::BUYOUT_TYPE_NO_PRICE));
    QVERIFY(std::holds_alternative<std::monostate>(ReadHeldPrice({old}).amount));
    QCOMPARE(ComposePrice(old, PriceEdit{.type = Buyout::BUYOUT_TYPE_BUYOUT}).error(),
             PriceRefusal::NoAmount);
}

// Ruling 3 of #638: a row that lacks a field the edit does not supply takes
// no price, and the reason is the first field missing.
void ApplyBuyoutTest::aRowThatLacksAFieldTakesNoPrice()
{
    const EffectivePrice unpriced;
    const EffectivePrice none = ownPrice(price(Buyout::BUYOUT_TYPE_NO_PRICE, 0.0, ""));

    for (const EffectivePrice &row : {unpriced, none}) {
        QCOMPARE(ComposePrice(row, PriceEdit{.amount = 5.0}).error(), PriceRefusal::NoType);
        QCOMPARE(ComposePrice(row, PriceEdit{.currency = tagged("chaos")}).error(),
                 PriceRefusal::NoType);
        QCOMPARE(ComposePrice(row, PriceEdit{.type = Buyout::BUYOUT_TYPE_BUYOUT}).error(),
                 PriceRefusal::NoAmount);
        QCOMPARE(ComposePrice(row,
                              PriceEdit{.type = Buyout::BUYOUT_TYPE_BUYOUT,
                                        .currency = tagged("chaos")})
                     .error(),
                 PriceRefusal::NoAmount);
        QCOMPARE(ComposePrice(row, PriceEdit{.type = Buyout::BUYOUT_TYPE_BUYOUT, .amount = 5.0})
                     .error(),
                 PriceRefusal::NoCurrency);
    }
    for (const PriceRefusal lack :
         {PriceRefusal::NoType, PriceRefusal::NoAmount, PriceRefusal::NoCurrency}) {
        QVERIFY(LacksAField(lack));
    }

    // No currency chosen (the blank entry of the list) is no currency, and
    // an amount of nothing is no amount.
    const EffectivePrice row = ownPrice(price(Buyout::BUYOUT_TYPE_BUYOUT, 5.0, "chaos"));
    QCOMPARE(ComposePrice(row, PriceEdit{.currency = Currency()}).error(), PriceRefusal::NoCurrency);
    QCOMPARE(ComposePrice(row, PriceEdit{.amount = 0.0}).error(), PriceRefusal::NoAmount);
}

// #568, #590: what is retired is shown and never written again. A row on
// Current Offer keeps its amount and currency under a type chosen for it; a
// row in a retired currency keeps its type and amount under a currency
// chosen for it; neither takes an edit that would keep what is retired.
void ApplyBuyoutTest::aRetiredTypeOrCurrencyIsNotKept()
{
    const EffectivePrice offer = ownPrice(price(Buyout::BUYOUT_TYPE_CURRENT_OFFER, 5.0, "chaos"));
    QCOMPARE(ComposePrice(offer, PriceEdit{.amount = 7.0}).error(), PriceRefusal::NoType);
    QCOMPARE(ComposePrice(offer, PriceEdit{.type = Buyout::BUYOUT_TYPE_CURRENT_OFFER}).error(),
             PriceRefusal::NoType);
    QCOMPARE(*ComposePrice(offer, PriceEdit{.type = Buyout::BUYOUT_TYPE_FIXED}),
             price(Buyout::BUYOUT_TYPE_FIXED, 5.0, "chaos"));

    for (const char *tag : {"chisel", "coin", "silver"}) {
        const EffectivePrice row = ownPrice(price(Buyout::BUYOUT_TYPE_BUYOUT, 5.0, tag));
        QCOMPARE(ComposePrice(row, PriceEdit{.amount = 7.0}).error(), PriceRefusal::NoCurrency);
        QCOMPARE(ComposePrice(row, PriceEdit{.type = Buyout::BUYOUT_TYPE_FIXED}).error(),
                 PriceRefusal::NoCurrency);
        QCOMPARE(ComposePrice(row, PriceEdit{.currency = tagged(tag)}).error(),
                 PriceRefusal::NoCurrency);
        QCOMPARE(*ComposePrice(row, PriceEdit{.currency = tagged("vaal")}),
                 price(Buyout::BUYOUT_TYPE_BUYOUT, 5.0, "vaal"));
    }
}

// A row the game priced, or one that cannot be listed for sale where it is,
// takes no price from any edit.
void ApplyBuyoutTest::aRowPricedInTheGameTakesNoPrice()
{
    const PriceEdit whole{.type = Buyout::BUYOUT_TYPE_FIXED,
                          .currency = tagged("divine"),
                          .amount = 3.0};
    QCOMPARE(ComposePrice(notesPrice("~b/o 5 chaos"), whole).error(), PriceRefusal::PricedInGame);
    // A tab's own row, priced by its name.
    const Buyout named = ParseGamePrice("~price 2 chaos");
    QCOMPARE(ComposePrice(EffectivePrice{.buyout = named, .source = PriceSource::TabName}, whole)
                 .error(),
             PriceRefusal::PricedInGame);
    QCOMPARE(ComposePrice(cannotBeListed(), whole).error(), PriceRefusal::CannotBeListed);
    QVERIFY(!LacksAField(PriceRefusal::PricedInGame));
    QVERIFY(!LacksAField(PriceRefusal::CannotBeListed));
}

// Ruling 5 of #638: an item that shows its tab's price keeps that price's
// other fields when one field is edited, and so gets a price of its own.
void ApplyBuyoutTest::anItemShowingItsTabsPriceKeepsThatPricesOtherFields()
{
    const EffectivePrice set = tabsPrice(price(Buyout::BUYOUT_TYPE_BUYOUT, 3.0, "chaos"));
    const auto own = ComposePrice(set, PriceEdit{.currency = tagged("divine")});
    QVERIFY(own.has_value());
    QCOMPARE(*own, price(Buyout::BUYOUT_TYPE_BUYOUT, 3.0, "divine"));
    QVERIFY(!own->inherited);

    // The tab's name, as the game sends it.
    const auto named = ComposePrice(tabNamesPrice("~price 2 chaos"), PriceEdit{.amount = 4.0});
    QVERIFY(named.has_value());
    QCOMPARE(*named, price(Buyout::BUYOUT_TYPE_FIXED, 4.0, "chaos"));
}

// A price is built from its three fields, not copied from the one the row
// shows: it is set in Acquisition, for one item, and is the row's own. A
// ratio is no amount a row keeps, and a currency that only notes name is
// none it keeps.
void ApplyBuyoutTest::aComposedPriceNeverCarriesTheGamesSourceOrALot()
{
    const EffectivePrice named = tabNamesPrice("~price 2 chaos");
    QVERIFY(named.buyout.IsGameSet());
    const auto typed = ComposePrice(named, PriceEdit{.type = Buyout::BUYOUT_TYPE_BUYOUT});
    QVERIFY(typed.has_value());
    QCOMPARE(typed->source, Buyout::BUYOUT_SOURCE_MANUAL);
    QVERIFY(!typed->IsGameSet());
    QVERIFY(!typed->inherited);
    QVERIFY(typed->IsPostable());

    // The text is from a real store (#563).
    const EffectivePrice ratio = tabNamesPrice("~price 22/10 chaos");
    QVERIFY(ratio.buyout.IsRatio());
    QCOMPARE(ComposePrice(ratio, PriceEdit{.currency = tagged("divine")}).error(),
             PriceRefusal::NoAmount);
    const auto whole = ComposePrice(ratio, PriceEdit{.amount = 3.0});
    QVERIFY(whole.has_value());
    QVERIFY(!whole->IsRatio());
    QCOMPARE(whole->AmountAsText(), QString("3"));
    QCOMPARE(whole->UnitValue(), 3.0);

    const EffectivePrice annul = tabNamesPrice("~b/o 5 annul");
    QVERIFY(!annul.buyout.currency.IsNone());
    QCOMPARE(ComposePrice(annul, PriceEdit{.amount = 3.0}).error(), PriceRefusal::NoCurrency);
    QCOMPARE(*ComposePrice(annul, PriceEdit{.currency = tagged("chaos")}),
             price(Buyout::BUYOUT_TYPE_BUYOUT, 5.0, "chaos"));
}

// What the editor shows of each field: the value every row has, nothing
// when no row has one, or that the rows differ.
void ApplyBuyoutTest::heldPriceIsReadFieldByField()
{
    const EffectivePrice five = ownPrice(price(Buyout::BUYOUT_TYPE_BUYOUT, 5.0, "chaos"));
    const EffectivePrice twelve = ownPrice(price(Buyout::BUYOUT_TYPE_BUYOUT, 12.0, "chaos"));
    const EffectivePrice fixed = ownPrice(price(Buyout::BUYOUT_TYPE_FIXED, 5.0, "divine"));
    const EffectivePrice unpriced;

    const HeldPrice one = ReadHeldPrice({five});
    QCOMPARE(one.type, Held<Buyout::BuyoutType>(Buyout::BUYOUT_TYPE_BUYOUT));
    QCOMPARE(one.currency, Held<Currency>(tagged("chaos")));
    QCOMPARE(one.amount, Held<PriceAmount>(PriceAmount{.value = 5.0}));
    QVERIFY(one.editable);
    QVERIFY(one.asks_an_amount);

    const HeldPrice amounts = ReadHeldPrice({five, twelve});
    QCOMPARE(amounts.type, one.type);
    QCOMPARE(amounts.currency, one.currency);
    QCOMPARE(amounts.amount, Held<PriceAmount>(RowsDiffer{}));

    const HeldPrice others = ReadHeldPrice({five, fixed});
    QCOMPARE(others.type, Held<Buyout::BuyoutType>(RowsDiffer{}));
    QCOMPARE(others.currency, Held<Currency>(RowsDiffer{}));
    QCOMPARE(others.amount, one.amount);

    // A row with no price has a type, and no currency or amount: beside a
    // row that has them, the rows differ, in either order.
    for (const std::vector<EffectivePrice> &rows :
         {std::vector{five, unpriced}, std::vector{unpriced, five}}) {
        const HeldPrice mixed = ReadHeldPrice(rows);
        QCOMPARE(mixed.type, Held<Buyout::BuyoutType>(RowsDiffer{}));
        QCOMPARE(mixed.currency, Held<Currency>(RowsDiffer{}));
        QCOMPARE(mixed.amount, Held<PriceAmount>(RowsDiffer{}));
        QVERIFY(mixed.asks_an_amount);
    }

    const HeldPrice none = ReadHeldPrice({unpriced, unpriced});
    QCOMPARE(none.type, Held<Buyout::BuyoutType>(Buyout::BUYOUT_TYPE_INHERIT));
    QVERIFY(std::holds_alternative<std::monostate>(none.currency));
    QVERIFY(std::holds_alternative<std::monostate>(none.amount));
    QVERIFY(none.editable);
    QVERIFY(!none.asks_an_amount);

    QCOMPARE(ReadHeldPrice({}), HeldPrice());
    QVERIFY(!HeldPrice().editable);

    // A ratio is shown as the game wrote it. The retired type asks an
    // amount, and is none a price can be given.
    QCOMPARE(ReadHeldPrice({tabNamesPrice("~price 22/10 chaos")}).amount,
             Held<PriceAmount>(PriceAmount{.value = 22.0, .lot = 10.0}));
    const HeldPrice offer = ReadHeldPrice(
        {ownPrice(price(Buyout::BUYOUT_TYPE_CURRENT_OFFER, 5.0, "chaos"))});
    QCOMPARE(offer.amount, Held<PriceAmount>(PriceAmount{.value = 5.0}));
    QVERIFY(!offer.asks_an_amount);
}

// Ruling 2 of #638: a row the game priced, or one that cannot be listed, is
// not among the rows whose fields are compared, and one row that can be
// priced is enough for the editor.
void ApplyBuyoutTest::amountsWrittenAlikeAreOneAmountOnlyWhenEqual()
{
    // An amount is written to fifteen digits, and these two are both "1".
    // They are two amounts: the rows differ, as the writer finds copies of
    // one item at these two prices to differ
    // (copiesWithAmountsAMillionthApartAreNotOnePrice). Read as their
    // text, they were shown as one.
    const EffectivePrice one = ownPrice(price(Buyout::BUYOUT_TYPE_BUYOUT, 1.0, "chaos"));
    const EffectivePrice nearly = ownPrice(
        price(Buyout::BUYOUT_TYPE_BUYOUT, 1.000000000000001, "chaos"));
    QVERIFY(one.buyout.value != nearly.buyout.value);
    QCOMPARE(one.buyout.AmountAsText(), nearly.buyout.AmountAsText());

    const HeldPrice held = ReadHeldPrice({one, nearly});
    QVERIFY(std::holds_alternative<RowsDiffer>(held.amount));
    QCOMPARE(held.currency, Held<Currency>(tagged("chaos")));

    // The game's ratios likewise, by both of their numbers.
    QVERIFY(std::holds_alternative<RowsDiffer>(
        ReadHeldPrice({tabNamesPrice("~price 22/10 chaos"),
                       tabNamesPrice("~price 22/10.000000000000002 chaos")})
            .amount));
    QVERIFY(!std::holds_alternative<RowsDiffer>(
        ReadHeldPrice({tabNamesPrice("~price 22/10 chaos"), tabNamesPrice("~price 22/10 chaos")})
            .amount));
}

void ApplyBuyoutTest::rowsPricedInTheGameStayOutOfWhatIsHeld()
{
    const EffectivePrice five = ownPrice(price(Buyout::BUYOUT_TYPE_BUYOUT, 5.0, "chaos"));
    const HeldPrice alone = ReadHeldPrice({five});
    for (const std::vector<EffectivePrice> &rows :
         {std::vector{notesPrice("~price 9 divine"), five, cannotBeListed()},
          std::vector{five, notesPrice("~price 9 divine")},
          std::vector{cannotBeListed(), five}}) {
        QCOMPARE(ReadHeldPrice(rows), alone);
    }
}

// With no row that can be priced the editor shows what the rows have, and
// edits nothing.
void ApplyBuyoutTest::withNoRowToPriceEveryRowIsRead()
{
    const HeldPrice noted = ReadHeldPrice({notesPrice("~b/o 5 chaos")});
    QVERIFY(!noted.editable);
    QVERIFY(!noted.asks_an_amount);
    QCOMPARE(noted.type, Held<Buyout::BuyoutType>(Buyout::BUYOUT_TYPE_BUYOUT));
    QCOMPARE(noted.currency, Held<Currency>(tagged("chaos")));
    QCOMPARE(noted.amount, Held<PriceAmount>(PriceAmount{.value = 5.0}));

    const HeldPrice two = ReadHeldPrice({notesPrice("~b/o 5 chaos"), notesPrice("~b/o 6 chaos")});
    QVERIFY(!two.editable);
    QCOMPARE(two.amount, Held<PriceAmount>(RowsDiffer{}));

    const HeldPrice unlistable = ReadHeldPrice({cannotBeListed()});
    QVERIFY(!unlistable.editable);
    QVERIFY(std::holds_alternative<std::monostate>(unlistable.amount));
}

// A tab priced 3 chaos and an item that shows that price, edited together:
// each is composed from what it had before the edit, so the item gets a
// price of its own with the tab's type and amount (ruling 5 of #638),
// whichever of the two is written first. The prices of one edit have one
// date.
void ApplyBuyoutTest::aTabAndItsItemAreComposedBeforeEitherIsWritten()
{
    Fixture f;
    const ItemLocation tab = makeTestStashLocation("stash-both", "Dump", 0);
    const auto item = makeItem("item-both", tab);
    f.items.OnItemsRefreshed({item}, {tab}, false);
    auto &manager = *f.buyouts.manager;
    QVERIFY(manager.SetTab(tab, makeChaosBuyout(3.0)));
    QCOMPARE(manager.Effective(*item).source, PriceSource::ManualTab);

    BuyoutTargets targets;
    targets.tabs.push_back(tab);
    targets.items.push_back(item.get());
    const ApplyBuyoutResult result = ApplyBuyout(manager,
                                                 f.items,
                                                 targets,
                                                 PriceEdit{.currency = tagged("divine")});

    QCOMPARE(result.applied, 2);
    QCOMPARE(result.skipped, 0);
    const Buyout expected = price(Buyout::BUYOUT_TYPE_BUYOUT, 3.0, "divine");
    QCOMPARE(manager.GetTab(tab), expected);
    QCOMPARE(manager.Get(*item), expected);
    QCOMPARE(manager.Effective(*item).source, PriceSource::ManualItem);
    QVERIFY(manager.Get(*item).last_update.isValid());
    QCOMPARE(manager.Get(*item).last_update, manager.GetTab(tab).last_update);
    QVERIFY(manager.GetTab(tab).last_update > makeChaosBuyout(3.0).last_update);
}

// Ruling 3 of #638: a row that lacks a field the edit does not supply is
// skipped and the others are written; the number skipped is in the result,
// in the status line and, as one warning, in the log.
void ApplyBuyoutTest::rowsThatLackAFieldAreSkippedCountedAndLogged()
{
    Fixture f;
    const ItemLocation tab = makeTestStashLocation("stash-lack", "Dump", 0);
    const auto priced = makeItem("item-priced", tab);
    const auto unpriced = makeItem("item-unpriced", tab);
    f.items.OnItemsRefreshed({priced, unpriced}, {tab}, false);
    auto &manager = *f.buyouts.manager;
    QVERIFY(manager.Set(*priced, makeChaosBuyout(5.0)));

    BuyoutTargets targets;
    targets.tabs.push_back(tab);
    targets.items = {priced.get(), unpriced.get()};
    LogCapture log(spdlog::level::warn);
    const ApplyBuyoutResult result = ApplyBuyout(manager,
                                                 f.items,
                                                 targets,
                                                 PriceEdit{.amount = 7.0});

    QCOMPARE(result.applied, 1);
    QCOMPARE(result.skipped, 2);
    QCOMPARE(result.locked, 0);
    QCOMPARE(result.not_saved, 0);
    QCOMPARE(manager.Get(*priced), makeChaosBuyout(7.0));
    QVERIFY(manager.Get(*unpriced).IsNull());
    QVERIFY(manager.GetTab(tab).IsNull());
    const QStringList warnings = LogCapture::withLevels(log.take());
    QCOMPARE(warnings.size(), 1);
    QVERIFY2(warnings.front().startsWith("[warning]") && warnings.front().contains("2 row(s)"),
             qPrintable(warnings.front()));
    const QString notice = ApplyBuyoutNotice(result, true);
    QVERIFY2(notice.contains("saved for 1 row"), qPrintable(notice));
    QVERIFY2(notice.contains("2 row(s) need a type, a currency or an amount"), qPrintable(notice));

    // An edit every row takes says nothing.
    QCOMPARE(ApplyBuyout(manager, f.items, targets, makeChaosEdit(9.0)).skipped, 0);
    QVERIFY(log.take().empty());
}

// Ruling 4 of #638, as it is stored: No price and [Ignore] take no currency
// and no amount to the database, whatever the edit holds beside them, and
// [Inherit] leaves no price of the row's own.
void ApplyBuyoutTest::aTypeThatAsksNoAmountIsStoredAlone()
{
    Fixture f;
    const ItemLocation tab = makeTestStashLocation("stash-none", "Dump", 0);
    const auto item = makeItem("item-none", tab);
    f.items.OnItemsRefreshed({item}, {tab}, false);
    auto &manager = *f.buyouts.manager;
    BuyoutTargets targets;
    targets.tabs.push_back(tab);
    targets.items.push_back(item.get());

    for (const Buyout::BuyoutType type :
         {Buyout::BUYOUT_TYPE_NO_PRICE, Buyout::BUYOUT_TYPE_IGNORE}) {
        QCOMPARE(ApplyBuyout(manager, f.items, targets, makeChaosEdit(5.0)).applied, 2);
        PriceEdit edit = makeChaosEdit(6.0);
        edit.type = type;
        QCOMPARE(ApplyBuyout(manager, f.items, targets, edit).applied, 2);
        manager.ReloadBuyouts();
        for (const Buyout &stored : {manager.Get(*item), manager.GetTab(tab)}) {
            QCOMPARE(stored.type, type);
            QCOMPARE(stored.value, 0.0);
            QVERIFY2(stored.currency.IsNone(), qPrintable(stored.currency.AsTag()));
            QVERIFY(stored.IsValid());
        }
    }

    PriceEdit inherit = makeChaosEdit(6.0);
    inherit.type = Buyout::BUYOUT_TYPE_INHERIT;
    QCOMPARE(ApplyBuyout(manager, f.items, targets, inherit).applied, 2);
    QVERIFY(manager.Get(*item).IsNull());
    QVERIFY(manager.GetTab(tab).IsNull());
}

// Mid-refresh an id can sit in two tabs (resolvesToTheCopyWhereItWasShown),
// and both copies can be selected. Each row resolves to the copy in the tab
// it was shown in: the lookup was by id alone, and gave both rows the copy
// the first of them was shown in.
void ApplyBuyoutTest::twoCopiesSelectedResolveEachToItsOwn()
{
    Fixture f;
    const ItemLocation from = makeTestStashLocation("stash-from", "From", 0);
    const ItemLocation to = makeTestStashLocation("stash-to", "To", 1);
    const auto in_from = makeItem("item-twice", from);
    const auto in_to = makeItem("item-twice", to);
    f.items.OnItemsRefreshed({in_from, in_to}, {from, to}, false);

    for (const bool reversed : {false, true}) {
        const auto &first = reversed ? in_to : in_from;
        const auto &second = reversed ? in_from : in_to;
        PriceTargets targets;
        targets.rows = {PriceTarget::ForItem(first), PriceTarget::ForItem(second)};
        const ResolvedTargets resolved = ResolvePriceTargets(targets,
                                                             f.items.items(),
                                                             f.items.locationInventory());
        QCOMPARE(resolved.missing, 0);
        QCOMPARE(resolved.targets.items.size(), size_t(2));
        QCOMPARE(resolved.targets.items.at(0), first.get());
        QCOMPARE(resolved.targets.items.at(1), second.get());
    }
}

// An item has one stored price, by its id. Its two copies show the prices
// of two tabs, 3 and 9 chaos, and a currency alone is entered: one copy
// would be 3 divine, the other 9 divine, and the item cannot be both. It
// was given the price of the copy that came first among the rows. Nothing
// is written for it now, whichever comes first; the rows are counted, and
// said in the status line and in the log. A row beside them is written.
void ApplyBuyoutTest::copiesThatWouldTakeDifferentPricesAreNotWritten_data()
{
    QTest::addColumn<bool>("reversed");
    QTest::newRow("the copy at 3 chaos first") << false;
    QTest::newRow("the copy at 9 chaos first") << true;
}

void ApplyBuyoutTest::copiesThatWouldTakeDifferentPricesAreNotWritten()
{
    QFETCH(bool, reversed);
    Fixture f;
    const ItemLocation from = makeTestStashLocation("stash-from", "From", 0);
    const ItemLocation to = makeTestStashLocation("stash-to", "To", 1);
    const auto in_from = makeItem("item-twice", from);
    const auto in_to = makeItem("item-twice", to);
    const auto once = makeItem("item-once", from);
    f.items.OnItemsRefreshed({in_from, in_to, once}, {from, to}, false);
    auto &manager = *f.buyouts.manager;
    QVERIFY(manager.SetTab(from, makeChaosBuyout(3.0)));
    QVERIFY(manager.SetTab(to, makeChaosBuyout(9.0)));
    QVERIFY(manager.Set(*once, makeChaosBuyout(5.0)));
    QCOMPARE(manager.Effective(*in_from).buyout.value, 3.0);
    QCOMPARE(manager.Effective(*in_to).buyout.value, 9.0);

    BuyoutTargets targets;
    targets.items = reversed ? std::vector<const Item *>{in_to.get(), once.get(), in_from.get()}
                             : std::vector<const Item *>{in_from.get(), once.get(), in_to.get()};
    LogCapture log(spdlog::level::warn);
    const ApplyBuyoutResult result = ApplyBuyout(manager,
                                                 f.items,
                                                 targets,
                                                 PriceEdit{.currency = tagged("divine")});

    QVERIFY2(manager.Get(*in_from).IsNull(), qPrintable(manager.Get(*in_from).AsText()));
    QCOMPARE(manager.Effective(*in_from).buyout.AsText(), QString("b/o 3 chaos"));
    QCOMPARE(manager.Effective(*in_to).buyout.AsText(), QString("b/o 9 chaos"));
    QCOMPARE(manager.Get(*once), price(Buyout::BUYOUT_TYPE_BUYOUT, 5.0, "divine"));
    QCOMPARE(result.applied, 1);
    QCOMPARE(result.conflicting, 2);
    QCOMPARE(result.skipped, 0);
    const QStringList warnings = LogCapture::withLevels(log.take());
    QCOMPARE(warnings.size(), 1);
    QVERIFY2(warnings.front().startsWith("[warning]") && warnings.front().contains("2 row(s)")
                 && warnings.front().contains("copies of one item"),
             qPrintable(warnings.front()));
    const QString notice = ApplyBuyoutNotice(result, true);
    QVERIFY2(notice.contains("saved for 1 row"), qPrintable(notice));
    QVERIFY2(notice.contains("2 row(s) are copies of one item in two tabs"), qPrintable(notice));
}

// One copy of an item has a price in its note and the other has not: the
// note was written, or taken off, after the item left the tab that still
// lists it. The game prices one of them, so no edit gives the two one
// price, a whole price included: nothing is written, and the rows are not
// counted with those that would take different prices, whose way out
// (enter all three) does nothing here. The notice names the one that works.
void ApplyBuyoutTest::aCopyPricedInTheGameBesideOneThatIsNotIsNoConflict_data()
{
    QTest::addColumn<bool>("reversed");
    QTest::newRow("the copy with no note first") << false;
    QTest::newRow("the copy the game prices first") << true;
}

void ApplyBuyoutTest::aCopyPricedInTheGameBesideOneThatIsNotIsNoConflict()
{
    QFETCH(bool, reversed);
    Fixture f;
    const ItemLocation from = makeTestStashLocation("stash-from", "From", 0);
    const ItemLocation to = makeTestStashLocation("stash-to", "To", 1);
    const auto in_from = makeItem("item-twice", from);
    const auto in_to = makeItem("item-twice", to, "~b/o 5 chaos");
    f.items.OnItemsRefreshed({in_from, in_to}, {from, to}, false);
    auto &manager = *f.buyouts.manager;
    QVERIFY(manager.SetTab(from, makeChaosBuyout(3.0)));

    BuyoutTargets targets;
    targets.items = reversed ? std::vector<const Item *>{in_to.get(), in_from.get()}
                             : std::vector<const Item *>{in_from.get(), in_to.get()};
    LogCapture log(spdlog::level::warn);
    const ApplyBuyoutResult result = ApplyBuyout(manager, f.items, targets, makeChaosEdit(7.0));

    QVERIFY2(manager.Get(*in_from).IsNull(), qPrintable(manager.Get(*in_from).AsText()));
    QCOMPARE(result.applied, 0);
    QCOMPARE(result.conflicting, 0);
    QCOMPARE(result.locked, 0);
    QCOMPARE(result.unpriceable_copy.priced_in_game, 2);
    QCOMPARE(result.unpriceable_copy.unlistable, 0);
    const QString notice = ApplyBuyoutNotice(result, true);
    QVERIFY2(notice.contains("2 row(s) are copies of one item listed in two places, and one copy "
                             "is priced in the game"),
             qPrintable(notice));
    QVERIFY2(notice.contains("Refresh the tab or character the item left"), qPrintable(notice));
    QVERIFY2(!notice.contains("Enter the type"), qPrintable(notice));
    const QStringList warnings = LogCapture::withLevels(log.take());
    QCOMPARE(warnings.size(), 1);
    QVERIFY2(warnings.front().startsWith("[warning]") && warnings.front().contains("2 row(s)")
                 && warnings.front().contains("priced in the game"),
             qPrintable(warnings.front()));
}

// The same for a copy on a guardian or the Wickerman, where an item cannot
// be listed for sale (#418), beside one in a tab: the item was put on, or
// taken off, since the other place was read. No edit gives the two one
// price, and the notice says which it is and what to do.
void ApplyBuyoutTest::aCopyThatCannotBeListedBesideOneThatCanIsNoConflict_data()
{
    QTest::addColumn<bool>("reversed");
    QTest::newRow("the copy in the tab first") << false;
    QTest::newRow("the copy on the guardian first") << true;
}

void ApplyBuyoutTest::aCopyThatCannotBeListedBesideOneThatCanIsNoConflict()
{
    QFETCH(bool, reversed);
    Fixture f;
    poe::Character character;
    character.id = "character-418";
    character.name = "Builder";
    const ItemLocation self(character);
    const ItemLocation guardian = self.inContainer(ItemLocation::Container::Guardian);
    const ItemLocation tab = makeTestStashLocation("stash-to", "To", 1);
    const auto on_guardian = makeItem("item-twice", guardian);
    const auto in_tab = makeItem("item-twice", tab);
    f.items.OnItemsRefreshed({on_guardian, in_tab}, {tab, self}, false);
    auto &manager = *f.buyouts.manager;
    QVERIFY(manager.SetTab(tab, makeChaosBuyout(3.0)));
    QVERIFY(manager.Effective(*on_guardian).CannotBeListed());

    BuyoutTargets targets;
    targets.items = reversed ? std::vector<const Item *>{on_guardian.get(), in_tab.get()}
                             : std::vector<const Item *>{in_tab.get(), on_guardian.get()};
    LogCapture log(spdlog::level::warn);
    const ApplyBuyoutResult result = ApplyBuyout(manager, f.items, targets, makeChaosEdit(7.0));

    QVERIFY2(manager.Get(*in_tab).IsNull(), qPrintable(manager.Get(*in_tab).AsText()));
    QCOMPARE(result.applied, 0);
    QCOMPARE(result.conflicting, 0);
    QCOMPARE(result.unlistable, 0);
    QCOMPARE(result.unpriceable_copy.unlistable, 2);
    QCOMPARE(result.unpriceable_copy.priced_in_game, 0);
    const QString notice = ApplyBuyoutNotice(result, true);
    QVERIFY2(notice.contains("2 row(s) are copies of one item listed in two places, and one copy "
                             "is on a guardian or the Wickerman"),
             qPrintable(notice));
    QVERIFY2(notice.contains("Refresh the tab or character the item left"), qPrintable(notice));
    QVERIFY2(!notice.contains("Enter the type"), qPrintable(notice));
    QVERIFY2(!notice.contains("priced in the game"), qPrintable(notice));
    const QStringList warnings = LogCapture::withLevels(log.take());
    QCOMPARE(warnings.size(), 1);
    QVERIFY2(warnings.front().startsWith("[warning]") && warnings.front().contains("2 row(s)")
                 && warnings.front().contains("guardian"),
             qPrintable(warnings.front()));
}

// The plan of an edit, which the writer writes and a price editor goes by:
// what becomes of each row, the rows of one item together.
void ApplyBuyoutTest::thePlanSaysWhatAnEditDoesToEachRow()
{
    const auto item = [](const EffectivePrice &price, const char *id) {
        return PriceRow{.price = price, .item_id = QString(id)};
    };
    const auto tab = [](const EffectivePrice &price) {
        return PriceRow{.price = price, .item_id = std::nullopt};
    };
    const EffectivePrice three = tabsPrice(price(Buyout::BUYOUT_TYPE_BUYOUT, 3.0, "chaos"));
    const EffectivePrice nine = tabsPrice(price(Buyout::BUYOUT_TYPE_BUYOUT, 9.0, "chaos"));
    const EffectivePrice unpriced;
    const PriceEdit divine{.currency = tagged("divine")};

    // Rows that are not one item are planned each alone, in their order.
    const PricePlan apart = PlanPriceEdit({tab(three),
                                           item(nine, "a"),
                                           item(unpriced, "b"),
                                           item(notesPrice("~b/o 5 chaos"), "c"),
                                           item(cannotBeListed(), "d")},
                                          divine);
    QCOMPARE(apart.rows.size(), size_t(5));
    QCOMPARE(apart.rows[0].plan, RowPlan::Write);
    QCOMPARE(apart.rows[0].price.AsText(), QString("b/o 3 divine"));
    QCOMPARE(apart.rows[1].plan, RowPlan::Write);
    QCOMPARE(apart.rows[1].price.AsText(), QString("b/o 9 divine"));
    QCOMPARE(apart.rows[2].plan, RowPlan::LacksAField);
    QCOMPARE(apart.rows[3].plan, RowPlan::PricedInGame);
    QCOMPARE(apart.rows[4].plan, RowPlan::CannotBeListed);
    QCOMPARE(apart.lack, std::optional(PriceRefusal::NoType));
    QCOMPARE(apart.count(RowPlan::Write), 2);
    QCOMPARE(apart.missing, 0);

    // The rows of one item, in either order, with another row between.
    for (const bool reversed : {false, true}) {
        const EffectivePrice &first = reversed ? nine : three;
        const EffectivePrice &second = reversed ? three : nine;
        const PricePlan differ = PlanPriceEdit({item(first, "x"), tab(three), item(second, "x")},
                                               divine);
        QCOMPARE(differ.rows[0].plan, RowPlan::CopiesDiffer);
        QCOMPARE(differ.rows[1].plan, RowPlan::Write);
        QCOMPARE(differ.rows[2].plan, RowPlan::CopiesDiffer);
        QVERIFY(differ.LeavesRowsToComplete());

        const PricePlan one = PlanPriceEdit({item(first, "x"), item(second, "x")},
                                            makeChaosEdit(7.0));
        QCOMPARE(one.count(RowPlan::Write), 2);
        QCOMPARE(one.rows[0].price.AsText(), QString("b/o 7 chaos"));
        QCOMPARE(one.rows[1].price.AsText(), QString("b/o 7 chaos"));
        QVERIFY(!one.LeavesRowsToComplete());
    }

    // Copies that all lack a field, and not the same one, lack a field:
    // none of them would take a price, so they would take no two.
    const EffectivePrice ratio = tabNamesPrice("~price 22/10 chaos");
    QCOMPARE(ComposePrice(unpriced, divine).error(), PriceRefusal::NoType);
    QCOMPARE(ComposePrice(ratio, divine).error(), PriceRefusal::NoAmount);
    const PricePlan lacking = PlanPriceEdit({item(ratio, "x"), item(unpriced, "x")}, divine);
    QCOMPARE(lacking.count(RowPlan::LacksAField), 2);
    QCOMPARE(lacking.lack, std::optional(PriceRefusal::NoType));
}

// A price editor asks the plan whether to send what was entered, and
// whether to keep it once sent; it works out neither from the rows.
void ApplyBuyoutTest::thePlanSaysWhenThereIsNothingToSendYet()
{
    const auto item = [](const EffectivePrice &price, const char *id) {
        return PriceRow{.price = price, .item_id = QString(id)};
    };
    const EffectivePrice unpriced;
    const EffectivePrice noted = notesPrice("~b/o 5 chaos");
    const PriceEdit buyout{.type = Buyout::BUYOUT_TYPE_BUYOUT};

    // Buyout chosen for a row with no price: a first step. It lacks an
    // amount, and nothing else would happen.
    const PricePlan step = PlanPriceEdit({item(unpriced, "x")}, buyout);
    QCOMPARE(step.count(RowPlan::LacksAField), 1);
    QCOMPARE(step.lack, std::optional(PriceRefusal::NoAmount));
    QVERIFY(step.NothingToSendYet());
    // And beside another item, which the game prices.
    QVERIFY(PlanPriceEdit({item(noted, "y"), item(unpriced, "x")}, buyout).NothingToSendYet());

    // The same two rows as copies of one item are not a first step: no
    // amount entered next would be written. The edit is sent, for the
    // writer to say that one copy is priced in the game, and is not kept.
    for (const bool reversed : {false, true}) {
        const PricePlan copies = PlanPriceEdit({item(reversed ? unpriced : noted, "x"),
                                                item(reversed ? noted : unpriced, "x")},
                                               buyout);
        QCOMPARE(copies.count(RowPlan::CopyPricedInGame), 2);
        QVERIFY(!copies.lack);
        QVERIFY(!copies.NothingToSendYet());
        QVERIFY(!copies.LeavesRowsToComplete());
    }
    // Likewise with a copy that cannot be listed where it is.
    const PricePlan unlistable = PlanPriceEdit({item(cannotBeListed(), "x"), item(unpriced, "x")},
                                               buyout);
    QCOMPARE(unlistable.count(RowPlan::CopyCannotBeListed), 2);
    QVERIFY(!unlistable.NothingToSendYet());

    // An edit some row takes is sent, and kept while another lacks a field.
    const PricePlan some = PlanPriceEdit({item(ownPrice(makeChaosBuyout(5.0)), "a"),
                                          item(unpriced, "b")},
                                         PriceEdit{.amount = 7.0});
    QVERIFY(!some.NothingToSendYet());
    QVERIFY(some.LeavesRowsToComplete());
    // An edit every row takes is sent and dropped; so is one for no rows.
    const PricePlan all = PlanPriceEdit({item(unpriced, "a")}, makeChaosEdit(7.0));
    QVERIFY(!all.NothingToSendYet());
    QVERIFY(!all.LeavesRowsToComplete());
    QVERIFY(!PlanPriceEdit({}, buyout).NothingToSendYet());
}

// Copies that the edit gives one price are one write: an edit that names
// all three fields, or one field over copies whose other fields agree.
void ApplyBuyoutTest::copiesThatTakeOnePriceAreOneWrite()
{
    Fixture f;
    const ItemLocation from = makeTestStashLocation("stash-from", "From", 0);
    const ItemLocation to = makeTestStashLocation("stash-to", "To", 1);
    const auto in_from = makeItem("item-twice", from);
    const auto in_to = makeItem("item-twice", to);
    f.items.OnItemsRefreshed({in_from, in_to}, {from, to}, false);
    auto &manager = *f.buyouts.manager;
    QVERIFY(manager.SetTab(from, makeChaosBuyout(3.0)));
    QVERIFY(manager.SetTab(to, makeChaosBuyout(9.0)));
    BuyoutTargets targets;
    targets.items = {in_from.get(), in_to.get()};

    ApplyBuyoutResult result = ApplyBuyout(manager, f.items, targets, makeChaosEdit(7.0));
    QCOMPARE(result.applied, 2);
    QCOMPARE(result.conflicting, 0);
    QCOMPARE(manager.Get(*in_from), makeChaosBuyout(7.0));
    QCOMPARE(manager.Effective(*in_to).buyout.AsText(), QString("b/o 7 chaos"));

    // Both copies show the item's own price now, and agree in every field.
    result = ApplyBuyout(manager, f.items, targets, PriceEdit{.currency = tagged("divine")});
    QCOMPARE(result.applied, 2);
    QCOMPARE(result.conflicting, 0);
    QCOMPARE(manager.Get(*in_from), price(Buyout::BUYOUT_TYPE_BUYOUT, 7.0, "divine"));
}

// Two prices are compared as equal when their amounts are within a millionth
// (Buyout::operator==). Copies whose tabs are priced 1.0000001 and 1.0000002
// chaos passed as agreeing, and the item was given the amount of the copy
// that came first among the rows. What the copies come to is compared
// exactly: these two differ, and neither is written, whichever comes first.
void ApplyBuyoutTest::copiesWithAmountsAMillionthApartAreNotOnePrice_data()
{
    QTest::addColumn<bool>("reversed");
    QTest::newRow("the copy at 1.0000001 chaos first") << false;
    QTest::newRow("the copy at 1.0000002 chaos first") << true;
}

void ApplyBuyoutTest::copiesWithAmountsAMillionthApartAreNotOnePrice()
{
    QFETCH(bool, reversed);
    Fixture f;
    const ItemLocation from = makeTestStashLocation("stash-from", "From", 0);
    const ItemLocation to = makeTestStashLocation("stash-to", "To", 1);
    const auto in_from = makeItem("item-twice", from);
    const auto in_to = makeItem("item-twice", to);
    f.items.OnItemsRefreshed({in_from, in_to}, {from, to}, false);
    auto &manager = *f.buyouts.manager;
    QVERIFY(manager.SetTab(from, makeChaosBuyout(1.0000001)));
    QVERIFY(manager.SetTab(to, makeChaosBuyout(1.0000002)));
    QCOMPARE(manager.Effective(*in_from).buyout.value, 1.0000001);
    QCOMPARE(manager.Effective(*in_to).buyout.value, 1.0000002);
    // The comparison that let them pass.
    QVERIFY(manager.Effective(*in_from).buyout == manager.Effective(*in_to).buyout);

    BuyoutTargets targets;
    targets.items = reversed ? std::vector<const Item *>{in_to.get(), in_from.get()}
                             : std::vector<const Item *>{in_from.get(), in_to.get()};
    const ApplyBuyoutResult result = ApplyBuyout(manager,
                                                 f.items,
                                                 targets,
                                                 PriceEdit{.currency = tagged("divine")});

    QVERIFY2(manager.Get(*in_from).IsNull(),
             qPrintable(QString("stored %1 divine").arg(manager.Get(*in_from).value, 0, 'f', 7)));
    QCOMPARE(result.applied, 0);
    QCOMPARE(result.conflicting, 2);
}

ACQ_TEST_GUILESS_MAIN(ApplyBuyoutTest)

#include "tst_applybuyout.moc"
