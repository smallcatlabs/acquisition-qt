// SPDX-License-Identifier: GPL-3.0-or-later

#include <QSqlError>
#include <QSqlQuery>
#include <QTest>

#include <spdlog/sinks/ostream_sink.h>
#include <spdlog/spdlog.h>

#include <functional>
#include <sstream>

#include "applybuyout.h"
#include "appsettings.h"
#include "itemsmanager.h"
#include "shoprender.h"
#include "testfixtures.h"
#include "testsuite.h"

class BuyoutManagerTest : public QObject
{
    Q_OBJECT

private slots:
    void stringToBuyout();
    void refreshLockChangesAreReportedWithTheBatch();
    void importedPricesSurviveAReload();
    // #273: every word the game writes, hyphenated or not, in any case.
    void notesReadHyphenatedAndCapitalisedWords();
    void wordBeforeAHyphenStillReads();
    void ratioIsReadAsWritten();
    void textTheGameDoesNotPriceByIsNoPrice_data();
    void textTheGameDoesNotPriceByIsNoPrice();
    // A stored price in a currency tag this build does not know.
    void unknownStoredCurrencyIsShownButNotPosted();
    void storedCurrentOfferStaysInForceAndIsSaidOnceAtLoad();
    void storedRetiredCurrencyStaysInForceAndIsSaidOnceAtLoad();

    // #295: a stored state that cannot be parsed is replaced.
    void unparseableRefreshChecksAreReplaced();
    // #458: a save of the refresh check state that was not written is tried again.
    void failedSaveOfRefreshChecksIsRetried();
    // #295: written through LeagueSettings, as before.
    void storedRefreshChecksAreUnchanged();
    // #293 step 2: a tab's price is not copied onto its items.
    void tabPriceWritesOneRow();
    void inheritedRowIsIgnoredOnLoad();
    void inheritedDateIsTheTabPricesDate();
    // #293 step 3: a game price is never stored, so a manual one survives.
    void manualItemPriceSurvivesANote();
    void manualTabPriceSurvivesAPricedName();
    void tabEntryKeepsEachPriceAcrossChanges();
    void movedItemIsNotPostableWhileANotePricesIt();
    void itemInTwoTabsIsNotPostable();
    // #663: the note "Do not index" writes.
    void skipNoteKeepsAPricedItemOut_data();
    void skipNoteKeepsAPricedItemOut();
    void tabNamedSkipIsNoSetting();
    void skipNoteOverAPriceKeepsItsTabRefreshed();
    void itemsWithoutAnIdAreNoCopiesOfEachOther();
    void repositoryStoresNoGamePrice();
    // What the two price tables hold, byte for byte, and what an import may
    // not change.
    void aPriceIsStoredInItsOwnColumns_data();
    void aPriceIsStoredInItsOwnColumns();
    void importKeepsATabsManualPrice();
    void importStoppedAtATabWritesNothing();
    void importSaysWhyATableCannotBeUsed();
    void manualPriceSurvivesAReadableNote();
    void noteInAGameWordPricesTheItem();
    void manualPriceSurvivesANoteInAGameWord();
    void noteOnlyCurrencyIsNeverPosted();
    void aNoteInExalIsAGamePriceInExaltedOrbs();
    void itemBuyoutRoundTrip();
    void aJewellersPriceIsStoredUnderItsOldKey();
    void tabBuyoutRoundTrip();
    void aPriceAMillionthFromTheStoredOneIsStored();
    void aTabRenamedToAPriceAMillionthOffHasTheNewPrice();
    void itemShowsItsTabsPrice();
    void clearingItemBuyoutRemovesInMemoryValue();
    void clearingTabBuyoutRemovesInMemoryValue();
    void clearingItemBuyoutRemovesRepoRow();
    void clearingTabBuyoutRemovesRepoRow();
    void clearingAbsentBuyoutSkipsRepo();
    void clearingAbsentTabBuyoutSkipsRepo();
    void failedDeleteKeepsEntryForRetry();
    void failedSaveLeavesEntryUnchanged();

    // A mutation outside any caller batch is one boundary of its own, emitted
    // only after the mutation completes (M3 D1).
    void unbatchedTabListEmitsOnceAfterErase();
    void snapshotWithoutATabKeepsItsManualPrice();

    // #251: a price read from an in-game note or tab name is cleared when
    // the note or name stops yielding one, on the snapshot and delta paths.
    void removedNoteClearsGamePriceOnSnapshot();
    void removedNoteClearsGamePriceOnDelta();
    void renamedTabClearsGameTabPrice();
    void unknownCurrencyClearsGamePrice();
    void manualPriceWithEmptyNoteIsUntouched();
    void inheritedGameTabPriceIsNotRewritten();

    // #290: a snapshot no longer stamps db_version into the per-league
    // file, which the legacy importer reads.
    void snapshotWritesNoDbVersion();

    // #257: when the buyouts did not load, the manager writes nothing —
    // a refresh must not overwrite a price it could not read.
    void failedItemReadKeepsManualRowThroughRefresh();

    // #148: a tab whose own price requires a refresh is locked from the tab
    // list, whether or not any of its items are loaded.
    void gamePricedEmptyTabIsLocked();
    void manuallyPricedEmptyTabIsLocked();
    void removeOnlyPricedTabIsLocked();
    void priceNamedFolderStaysUnlocked();
};

namespace {

    // An ItemsManager over the buyout fixture, fed snapshots and deltas the
    // way the worker publishes them.
    struct PricingFixture
    {
        PricingFixture()
            : settings(QDir(buyouts.tempDir.path()))
            , items(settings, *buyouts.manager)
        {}

        BuyoutManagerFixture buyouts;
        AppSettings settings;
        ItemsManager items;
    };

    // A stash item as the API sends it; the "note" key is present only when
    // the player has written one.
    std::shared_ptr<Item> makeNotedItem(const QString &id,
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

    // Swaps the default logger for one writing to a string, the way
    // tst_securitylogging does (F42: the default logger is replaced, its
    // sinks are never touched), and restores the previous one.
    class LogCapture
    {
    public:
        explicit LogCapture(spdlog::level::level_enum level)
            : m_previous(spdlog::default_logger())
        {
            auto sink = std::make_shared<spdlog::sinks::ostream_sink_mt>(m_output);
            auto logger = std::make_shared<spdlog::logger>("price-text-log-capture", sink);
            logger->set_level(level);
            logger->set_pattern("%v");
            spdlog::set_default_logger(std::move(logger));
        }
        ~LogCapture() { spdlog::set_default_logger(std::move(m_previous)); }
        LogCapture(const LogCapture &) = delete;
        LogCapture &operator=(const LogCapture &) = delete;

        QString text() const
        {
            spdlog::default_logger()->flush();
            return QString::fromStdString(m_output.str());
        }

    private:
        std::ostringstream m_output;
        std::shared_ptr<spdlog::logger> m_previous;
    };

} // namespace

void BuyoutManagerTest::stringToBuyout()
{
    const Buyout chaos = parseGamePrice("~b/o 5 chaos");
    QCOMPARE(chaos.type, Buyout::BUYOUT_TYPE_BUYOUT);
    QCOMPARE(chaos.value, 5.0);
    QCOMPARE(chaos.currency, Currency::CURRENCY_CHAOS_ORB);
    QCOMPARE(chaos.source, Buyout::BUYOUT_SOURCE_GAME);
    QVERIFY(chaos.isActive());

    const Buyout exalted = parseGamePrice("~price 1.5 exalted");
    QCOMPARE(exalted.type, Buyout::BUYOUT_TYPE_FIXED);
    QCOMPARE(exalted.value, 1.5);
    QCOMPARE(exalted.currency, Currency::CURRENCY_EXALTED_ORB);

    const Buyout fusing = parseGamePrice("~gb/o 20 fusing");
    QCOMPARE(fusing.type, Buyout::BUYOUT_TYPE_BUYOUT);
    QCOMPARE(fusing.value, 20.0);
    QCOMPARE(fusing.currency, Currency::CURRENCY_ORB_OF_FUSING);

    QVERIFY(parseGamePrice("not a buyout").isNull());
    // A type word the trade site does not know: no price, and a null one,
    // which Item::hasNotePrice relies on.
    const Buyout unknown_type = parseGamePrice("~level 5 chaos");
    QVERIFY(unknown_type.isNull());
    QCOMPARE(unknown_type.type, Buyout::BUYOUT_TYPE_INHERIT);
    // Nor is it text written as a price: a zero in it is not an error.
    {
        const LogCapture log(spdlog::level::err);
        QVERIFY(parseGamePrice("~level 0 gems").isNull());
        QCOMPARE(log.text(), QString());
    }
    PricingFixture fixture;
    const ItemLocation tab = makeTestStashLocation("stash-unknown-word", "Dump", 0);
    const auto item = makeNotedItem("unknown-word-item", tab, "~level 5 chaos");
    QVERIFY(!item->hasNotePrice());
    fixture.items.onItemsRefreshed({item}, {tab}, false);
    QVERIFY(fixture.buyouts.manager->set(*item, makeChaosBuyout(7.0)));
    QCOMPARE(fixture.buyouts.manager->effective(*item).source, PriceSource::ManualItem);

    const Buyout tolerant = parseGamePrice("prefix ~b/o 7 chaos suffix");
    QCOMPARE(tolerant.type, Buyout::BUYOUT_TYPE_BUYOUT);
    QCOMPARE(tolerant.value, 7.0);
    QCOMPARE(tolerant.currency, Currency::CURRENCY_CHAOS_ORB);
}

void BuyoutManagerTest::notesReadHyphenatedAndCapitalisedWords()
{
    const Buyout gift = parseGamePrice("~price 3 offer-gift");
    QVERIFY(gift.isActive());
    QCOMPARE(gift.value, 3.0);
    QCOMPARE(gift.currency.asString(), QString("Gift to the Goddess"));

    const Buyout orb = parseGamePrice("~price 1 infused-engineers-orb");
    QVERIFY(orb.isActive());
    QCOMPARE(orb.currency.asString(), QString("Infused Engineer's Orb"));

    const Buyout capitalised = parseGamePrice("~b/o 5 Chaos");
    QVERIFY(capitalised.isActive());
    QCOMPARE(capitalised.currency, Currency::CURRENCY_CHAOS_ORB);
}

// A word followed by a hyphen, as in a tab named "~price 5 chaos-each",
// read as its first part before the parser took hyphens; it still does. A
// hyphenated word the game writes is read whole.
void BuyoutManagerTest::wordBeforeAHyphenStillReads()
{
    const Buyout each = parseGamePrice("~price 5 chaos-each");
    QVERIFY(each.isActive());
    QCOMPARE(each.currency, Currency::CURRENCY_CHAOS_ORB);
    QCOMPARE(each.value, 5.0);

    const Buyout gift = parseGamePrice("~price 3 offer-gift");
    QCOMPARE(gift.currency.asString(), QString("Gift to the Goddess"));
}

// #563: a ratio is a price, its two numbers kept as the game wrote them:
// the first is what is asked, the second the lot it buys, and the pair is
// never reduced (trade-ground-truth T2). Both texts are from a real store.
void BuyoutManagerTest::ratioIsReadAsWritten()
{
    const Buyout note = parseGamePrice("~price 22/10 chaos");
    QVERIFY(note.isActive());
    QCOMPARE(note.type, Buyout::BUYOUT_TYPE_FIXED);
    QCOMPARE(note.value, 22.0);
    QCOMPARE(note.currency, Currency::CURRENCY_CHAOS_ORB);
    QCOMPARE(note.source, Buyout::BUYOUT_SOURCE_GAME);
    QCOMPARE(note.asText(), QString("price 22/10 chaos"));

    const Buyout name = parseGamePrice("~b/o 5000/2 chaos");
    QVERIFY(name.isActive());
    QCOMPARE(name.type, Buyout::BUYOUT_TYPE_BUYOUT);
    QCOMPARE(name.asText(), QString("b/o 5000/2 chaos"));

    // The lot is part of the price: a tab renamed from one lot to another
    // has a new price, and 3 for a lot of 1 is not 3 (T2).
    QVERIFY(name != parseGamePrice("~b/o 5000/4 chaos"));
    QVERIFY(parseGamePrice("~price 3/1 chaos") != parseGamePrice("~price 3 chaos"));
    QCOMPARE(parseGamePrice("~price 3/1 chaos").asText(), QString("price 3/1 chaos"));
}

// #568: "~c/o" is a tag the trade site ignores (trade-ground-truth T18:
// "~c/o 5 chaos" lists the item with no price), and an amount of zero asks
// nothing. Neither is a price the game set: read as one, it would lock the
// item and keep its price set in Acquisition off the forum. Each is refused
// with an error in the log that names the text. The item is a real one
// (stash-priced-by-note.json), its note changed.
void BuyoutManagerTest::textTheGameDoesNotPriceByIsNoPrice_data()
{
    QTest::addColumn<QString>("text");
    QTest::newRow("current offer") << "~c/o 5 chaos";
    QTest::newRow("current offer, as a ratio") << "~c/o 22/10 chaos";
    QTest::newRow("zero") << "~price 0 chaos";
    QTest::newRow("zero, with decimals") << "~b/o 0.00 divine";
    QTest::newRow("zero for a lot") << "~price 0/10 chaos";
    QTest::newRow("a lot of none") << "~price 5/0 chaos";
}

void BuyoutManagerTest::textTheGameDoesNotPriceByIsNoPrice()
{
    QFETCH(QString, text);

    QString logged;
    {
        const LogCapture log(spdlog::level::err);
        QVERIFY(parseGamePrice(text).isNull());
        logged = log.text();
    }
    QVERIFY2(logged.contains(text), qPrintable(logged));

    PricingFixture fixture;
    BuyoutManager &manager = *fixture.buyouts.manager;
    SceneTab scene = readSceneTab("stash-priced-by-note.json", emptyGameData());
    QVERIFY(!scene.wire.empty());
    scene.wire.front().note = text;
    const auto item = std::make_shared<Item>(emptyGameData(), scene.wire.front(), scene.location);
    QVERIFY(!item->hasNotePrice());
    fixture.items.onItemsRefreshed({item}, {scene.location}, false);
    QVERIFY(manager.set(*item, makeChaosBuyout(7.0)));
    QCOMPARE(manager.effective(*item).source, PriceSource::ManualItem);
    QCOMPARE(manager.postablePrices(fixture.items.items()).size(), size_t(1));
}

// A row whose currency tag this build does not know (written by a newer
// build, say) is loaded and shown as it is, but is never posted: the forum
// post would carry a price with no currency word.
void BuyoutManagerTest::unknownStoredCurrencyIsShownButNotPosted()
{
    BuyoutManagerFixture fixture;
    const ItemLocation tab = makeTestStashLocation("stash-unknown-currency", "Dump", 0);
    QSqlQuery q(*fixture.db);
    QVERIFY(q.prepare("INSERT INTO item_buyouts (item_id, location_id, location_type, currency, "
                      "inherited, last_update, source, type, value) VALUES ('item-zorkmid', "
                      "'stash-unknown-currency', 'stash', 'zorkmid', 0, 1, 'manual', 'b/o', 5)"));
    QVERIFY(q.exec());
    QVERIFY(q.prepare("INSERT INTO item_buyouts (item_id, location_id, location_type, currency, "
                      "inherited, last_update, source, type, value) VALUES ('item-chaos', "
                      "'stash-unknown-currency', 'stash', 'chaos', 0, 1, 'manual', 'b/o', 6)"));
    QVERIFY(q.exec());
    fixture.manager->reloadBuyouts();

    const Item unknown = makeTestItem("item-zorkmid");
    const Item chaos = makeTestItem("item-chaos");
    const Buyout stored = fixture.manager->get(unknown);
    QVERIFY(stored.isPriced());
    QCOMPARE(stored.value, 5.0);
    QVERIFY(stored.currency.isNone());
    QVERIFY(!stored.isPostable());
    QVERIFY(fixture.manager->get(chaos).isPostable());
    // The shop's capture reads the price in force: the same rule.
    QVERIFY(!fixture.manager->effective(unknown).isPostable());
    QVERIFY(fixture.manager->effective(chaos).isPostable());

    // What the shop takes for the post, and what is then rendered: the
    // price in chaos, and not the other.
    ShopRenderInput input;
    input.shop_template = kShopTemplateItems;
    const Items both{std::make_shared<Item>(unknown), std::make_shared<Item>(chaos)};
    for (const auto &[item, price] : fixture.manager->postablePrices(both)) {
        input.items.push_back(ShopRenderItem{.pretty_name = item->id(),
                                             .location = tab,
                                             .price = price,
                                             .id = item->id()});
    }
    QCOMPARE(input.items.size(), size_t(1));
    QCOMPARE(input.items.front().id, chaos.id());
    // The index is keyed by the tab's id as the item's location carries it.
    input.tab_index[tab.id()] = 0;
    const QString pages = renderShop(input).pages.join('\n');
    QVERIFY2(pages.contains(" 6 chaos\"]") && pages.contains("[linkItem"), qPrintable(pages));
    QVERIFY2(!pages.contains(" 5"), qPrintable(pages));
}

// #568: Current Offer is retired, and a price stored with it by an earlier
// version is not dropped: it stays in force, is shown, and is posted as it
// was. The log says so once when the prices are loaded, and not each time
// one is read (a line per painted cell and per sort comparison).
void BuyoutManagerTest::storedCurrentOfferStaysInForceAndIsSaidOnceAtLoad()
{
    BuyoutManagerFixture fixture;
    const ItemLocation tab = makeTestStashLocation("stash-current-offer", "Offers", 0);
    {
        // A store with none says nothing of the type.
        QVERIFY(fixture.manager->set(makeTestItem("item-priced"), makeChaosBuyout(5.0)));
        const LogCapture log(spdlog::level::warn);
        fixture.manager->reloadBuyouts();
        QCOMPARE(log.text(), QString());
    }
    QSqlQuery q(*fixture.db);
    QVERIFY(q.exec("INSERT INTO item_buyouts (item_id, location_id, location_type, currency, "
                   "inherited, last_update, source, type, value) VALUES ('item-offer', "
                   "'stash-elsewhere', 'stash', 'chaos', 0, 1, 'manual', 'c/o', 5)"));
    QVERIFY(q.exec("INSERT INTO location_buyouts (location_id, location_type, currency, "
                   "inherited, last_update, source, type, value) VALUES ('stash-current-offer', "
                   "'stash', 'divine', 0, 1, 'manual', 'c/o', 2)"));
    {
        const LogCapture log(spdlog::level::warn);
        fixture.manager->reloadBuyouts();
        const QString said = log.text();
        QCOMPARE(said.count('\n'), 1);
        QVERIFY2(said.contains("the trade site probably lists such an item with no price"),
                 qPrintable(said));
        QVERIFY2(said.contains("Current Offer") && said.contains("1 on items")
                     && said.contains("1 on tabs"),
                 qPrintable(said));
    }

    const Item item = makeTestItem("item-offer");
    {
        const LogCapture log(spdlog::level::warn);
        for (int read = 0; read < 3; ++read) {
            QCOMPARE(fixture.manager->get(item).asText(), QString("c/o 5 chaos"));
            QCOMPARE(fixture.manager->getTab(tab).asText(), QString("c/o 2 divine"));
            const EffectivePrice own = fixture.manager->effective(item);
            QCOMPARE(own.source, PriceSource::ManualItem);
            QVERIFY(own.editable());
            QVERIFY(own.isPostable());
            const EffectivePrice tabs = fixture.manager->effectiveTab(tab);
            QCOMPARE(tabs.source, PriceSource::ManualTab);
            QVERIFY(tabs.isPostable());
        }
        QCOMPARE(log.text(), QString());
    }

    {
        // A load that failed says nothing of them: what it holds is not the
        // store, and nothing is posted from it.
        QVERIFY(q.exec("ALTER TABLE item_buyouts RENAME TO item_buyouts_hidden"));
        const LogCapture failed(spdlog::level::warn);
        fixture.manager->reloadBuyouts();
        QVERIFY(!fixture.manager->buyoutsLoaded());
        QVERIFY2(!failed.text().contains("Current Offer"), qPrintable(failed.text()));
    }
    QVERIFY(q.exec("ALTER TABLE item_buyouts_hidden RENAME TO item_buyouts"));
    fixture.manager->reloadBuyouts();

    ShopRenderInput input;
    input.shop_template = kShopTemplateItems;
    input.items = {ShopRenderItem{.pretty_name = "Offer",
                                  .location = tab,
                                  .price = makePostablePrice(fixture.manager->get(item)),
                                  .id = item.id()}};
    input.tab_index[tab.id()] = 0;
    const QString pages = renderShop(input).pages.join('\n');
    QVERIFY2(pages.contains("[spoiler=\" ~c/o 5 chaos\"]"), qPrintable(pages));
}

// #590: Cartographer's Chisel, Perandus Coin and Silver Coin are retired,
// and a price stored in one by an earlier version stays in force and is
// posted as it was. The log says so once when the prices are loaded, naming
// the currencies found, and not each time one is read. A row with no price
// is not counted, whatever currency it was stored with.
void BuyoutManagerTest::storedRetiredCurrencyStaysInForceAndIsSaidOnceAtLoad()
{
    BuyoutManagerFixture fixture;
    const ItemLocation tab = makeTestStashLocation("stash-retired-currency", "Coins", 0);
    QSqlQuery q(*fixture.db);
    {
        // A store with none says nothing of them; nor does a row with no
        // price stored with one.
        QVERIFY(fixture.manager->set(makeTestItem("item-priced"), makeChaosBuyout(5.0)));
        QVERIFY(q.exec("INSERT INTO item_buyouts (item_id, location_id, location_type, "
                       "currency, inherited, last_update, source, type, value) VALUES "
                       "('item-unpriced', 'stash-elsewhere', 'stash', 'coin', 0, 1, 'manual', "
                       "'no price', 0)"));
        const LogCapture log(spdlog::level::warn);
        fixture.manager->reloadBuyouts();
        QCOMPARE(log.text(), QString());
    }
    QVERIFY(q.exec("INSERT INTO item_buyouts (item_id, location_id, location_type, currency, "
                   "inherited, last_update, source, type, value) VALUES ('item-chisel', "
                   "'stash-elsewhere', 'stash', 'chisel', 0, 1, 'manual', 'b/o', 5)"));
    QVERIFY(q.exec("INSERT INTO item_buyouts (item_id, location_id, location_type, currency, "
                   "inherited, last_update, source, type, value) VALUES ('item-silver', "
                   "'stash-elsewhere', 'stash', 'silver', 0, 1, 'manual', 'price', 3)"));
    QVERIFY(q.exec("INSERT INTO location_buyouts (location_id, location_type, currency, "
                   "inherited, last_update, source, type, value) VALUES "
                   "('stash-retired-currency', 'stash', 'silver', 0, 1, 'manual', 'b/o', 2)"));
    {
        const LogCapture log(spdlog::level::warn);
        fixture.manager->reloadBuyouts();
        const QString said = log.text();
        QCOMPARE(said.count('\n'), 1);
        QVERIFY2(said.contains("2 on items") && said.contains("1 on tabs")
                     && said.contains("Cartographer's Chisel") && said.contains("Silver Coin")
                     && !said.contains("Perandus Coin"),
                 qPrintable(said));
    }

    const Item item = makeTestItem("item-chisel");
    {
        const LogCapture log(spdlog::level::warn);
        for (int read = 0; read < 3; ++read) {
            QCOMPARE(fixture.manager->get(item).asText(), QString("b/o 5 chisel"));
            QCOMPARE(fixture.manager->getTab(tab).asText(), QString("b/o 2 silver"));
            const EffectivePrice own = fixture.manager->effective(item);
            QCOMPARE(own.source, PriceSource::ManualItem);
            QVERIFY(own.isPostable());
            const EffectivePrice tabs = fixture.manager->effectiveTab(tab);
            QCOMPARE(tabs.source, PriceSource::ManualTab);
            QVERIFY(tabs.isPostable());
        }
        QCOMPARE(log.text(), QString());
    }

    {
        // A load that failed says nothing of them.
        QVERIFY(q.exec("ALTER TABLE item_buyouts RENAME TO item_buyouts_hidden"));
        const LogCapture failed(spdlog::level::warn);
        fixture.manager->reloadBuyouts();
        QVERIFY(!fixture.manager->buyoutsLoaded());
        QVERIFY2(!failed.text().contains("no longer in the game"), qPrintable(failed.text()));
    }
    QVERIFY(q.exec("ALTER TABLE item_buyouts_hidden RENAME TO item_buyouts"));
}

// A price set on a tab of three items writes one location row and no item
// rows (it wrote one inherited row per item); the items show it.
void BuyoutManagerTest::tabPriceWritesOneRow()
{
    PricingFixture fixture;
    const ItemLocation tab = makeTestStashLocation("stash-one-row", "Dump", 0);
    const auto a = makeNotedItem("one-row-a", tab);
    const auto b = makeNotedItem("one-row-b", tab);
    const auto c = makeNotedItem("one-row-c", tab);
    fixture.items.onItemsRefreshed({a, b, c}, {tab}, false);

    BuyoutTargets targets;
    targets.tabs = {tab};
    const ApplyBuyoutResult result = applyBuyout(*fixture.buyouts.manager,
                                                 fixture.items,
                                                 targets,
                                                 makeChaosEdit(4.0));
    QCOMPARE(result.applied, 1);

    QCOMPARE(fixture.buyouts.repo->loadItemBuyouts().value().size(), size_t(0));
    QCOMPARE(fixture.buyouts.repo->loadLocationBuyouts().value().size(), size_t(1));
    for (const auto &item : {a, b, c}) {
        const EffectivePrice price = fixture.buyouts.manager->effective(*item);
        QCOMPARE(price.source, PriceSource::ManualTab);
        QCOMPARE(price.buyout.value, 4.0);
    }
}

// An inherited row an older build wrote is ignored on load: it is a copy of
// a tab's price, not a price the user set on the item, and it is never read
// as one.
void BuyoutManagerTest::inheritedRowIsIgnoredOnLoad()
{
    BuyoutManagerFixture fixture;
    const Item item = makeTestItem("inherited-row");
    Buyout copy = makeChaosBuyout(3.0);
    copy.inherited = true;
    QVERIFY(
        fixture.repo->saveItemBuyout(copy, item.id(), item.location().id(), item.location().type()));
    fixture.manager->reloadBuyouts();
    QVERIFY(fixture.manager->buyoutsLoaded());

    QVERIFY(fixture.manager->get(item).isNull());
    QCOMPARE(fixture.manager->effective(item).source, PriceSource::None);
}

// The Date column for an item that shows its tab's price shows the tab
// price's own date. It showed when the price was first copied onto the
// item, which changed with every copy.
void BuyoutManagerTest::inheritedDateIsTheTabPricesDate()
{
    PricingFixture fixture;
    const ItemLocation tab = makeTestStashLocation("stash-date", "Dump", 0);
    const auto item = makeNotedItem("date-item", tab);
    const QDateTime set_at = QDateTime::fromSecsSinceEpoch(1000);
    QVERIFY(fixture.buyouts.manager->setTab(tab,
                                            Buyout(4.0,
                                                   Buyout::BUYOUT_TYPE_BUYOUT,
                                                   Currency::CURRENCY_CHAOS_ORB,
                                                   set_at)));
    fixture.items.onItemsRefreshed({item}, {tab}, false);

    QCOMPARE(fixture.buyouts.manager->effective(*item).buyout.last_update, set_at);
}

// The price-loss sequence for an item: a price set in Acquisition, then a
// note in the game. The note's price is in force while the note is there,
// but the manual price stays stored; when the note goes, it is in force
// again. (The note's price overwrote the stored manual price, and the
// note's removal then deleted it.)
void BuyoutManagerTest::manualItemPriceSurvivesANote()
{
    PricingFixture fixture;
    const ItemLocation tab = makeTestStashLocation("stash-loss-item", "Dump", 0);
    const auto plain = makeNotedItem("loss-item", tab);
    fixture.items.onItemsRefreshed({plain}, {tab}, false);
    QVERIFY(fixture.buyouts.manager->set(*plain, makeChaosBuyout(7.0)));

    const auto noted = makeNotedItem("loss-item", tab, "~b/o 5 chaos");
    fixture.items.onItemsRefreshed({noted}, {tab}, false);
    QCOMPARE(fixture.buyouts.manager->effective(*noted).source, PriceSource::Note);
    QCOMPARE(fixture.buyouts.manager->effective(*noted).buyout.value, 5.0);
    QCOMPARE(fixture.buyouts.repo->loadItemBuyouts().value().at("loss-item").value, 7.0);

    const auto cleared = makeNotedItem("loss-item", tab);
    fixture.items.onItemsRefreshed({cleared}, {tab}, false);
    QCOMPARE(fixture.buyouts.manager->effective(*cleared).source, PriceSource::ManualItem);
    QCOMPARE(fixture.buyouts.manager->effective(*cleared).buyout.value, 7.0);
}

// The same for a tab: a price set in Acquisition, then the tab renamed to a
// price in the game, then renamed back.
void BuyoutManagerTest::manualTabPriceSurvivesAPricedName()
{
    PricingFixture fixture;
    const ItemLocation tab = makeTestStashLocation("stash-loss-tab", "Dump", 0);
    fixture.items.onItemsRefreshed({}, {tab}, false);
    QVERIFY(fixture.buyouts.manager->setTab(tab, makeChaosBuyout(3.0)));

    const ItemLocation named = makeTestStashLocation("stash-loss-tab", "~price 2 chaos", 0);
    fixture.items.onItemsRefreshed({}, {named}, false);
    QCOMPARE(fixture.buyouts.manager->effectiveTab(named).source, PriceSource::TabName);
    QCOMPARE(fixture.buyouts.manager->effectiveTab(named).buyout.value, 2.0);
    QCOMPARE(fixture.buyouts.repo->loadLocationBuyouts().value().at("stash-loss-tab").value, 3.0);

    fixture.items.onItemsRefreshed({}, {tab}, false);
    QCOMPARE(fixture.buyouts.manager->effectiveTab(tab).source, PriceSource::ManualTab);
    QCOMPARE(fixture.buyouts.manager->effectiveTab(tab).buyout.value, 3.0);
}

// A tab's two prices share one entry: the one its name gives and the one
// set in Acquisition. Changing or reloading one never costs the other. A
// tab missing from a snapshot's tab list loses the price its name gave, and
// keeps the one set in Acquisition (#295).
void BuyoutManagerTest::tabEntryKeepsEachPriceAcrossChanges()
{
    PricingFixture fixture;
    auto &manager = *fixture.buyouts.manager;
    const ItemLocation named = makeTestStashLocation("stash-entry", "~price 2 chaos", 0);
    const ItemLocation plain = makeTestStashLocation("stash-entry", "Dump", 0);
    fixture.items.onItemsRefreshed({}, {named}, false);
    QVERIFY(manager.setTab(named, makeChaosBuyout(3.0)));
    QCOMPARE(manager.effectiveTab(named).source, PriceSource::TabName);
    QCOMPARE(manager.effectiveTab(named).buyout.value, 2.0);
    QCOMPARE(manager.getTab(named).value, 3.0);

    manager.reloadBuyouts();
    QCOMPARE(manager.effectiveTab(named).source, PriceSource::TabName);
    QCOMPARE(manager.getTab(named).value, 3.0);

    QVERIFY(manager.setTab(named, Buyout()));
    QCOMPARE(manager.effectiveTab(named).source, PriceSource::TabName);
    QCOMPARE(manager.effectiveTab(named).buyout.value, 2.0);
    QVERIFY(manager.getTab(named).isNull());

    QVERIFY(manager.setTab(named, makeChaosBuyout(3.0)));
    fixture.items.onItemsRefreshed({}, {plain}, false);
    QCOMPARE(manager.effectiveTab(plain).source, PriceSource::ManualTab);
    QCOMPARE(manager.effectiveTab(plain).buyout.value, 3.0);

    fixture.items.onItemsRefreshed({}, {named}, false);
    fixture.items.onItemsRefreshed({}, {}, false);
    QCOMPARE(manager.effectiveTab(named).source, PriceSource::ManualTab);
    QCOMPARE(manager.getTab(named).value, 3.0);
}

// The published items can hold two copies of one id: an item moved from
// one tab to another, the new tab's delta in and none for the old tab. The
// worker sends the old tab's first (#653), so this is the case M2 D6 leaves
// ("What is left"): the old tab was deleted in the game, and no final
// snapshot has followed. A note travels with its copy and a manual price is
// the id's, so
// the old copy shows the manual price while the game prices the new one.
// A manual shop update can capture at that moment (nothing gates it on a
// running refresh), so no copy of an id the game prices is postable.
void BuyoutManagerTest::movedItemIsNotPostableWhileANotePricesIt()
{
    PricingFixture fixture;
    auto &manager = *fixture.buyouts.manager;
    const ItemLocation from = makeTestStashLocation("stash-move-from", "Dump", 0);
    const ItemLocation to = makeTestStashLocation("stash-move-to", "Shelf", 1);
    const auto before = makeNotedItem("moved-item", from);
    fixture.items.onItemsRefreshed({before}, {from, to}, false);
    QVERIFY(manager.set(*before, makeChaosBuyout(7.0)));
    QCOMPARE(manager.postablePrices(fixture.items.items()).size(), size_t{1});

    const auto after = makeNotedItem("moved-item", to, "~b/o 5 chaos");
    fixture.items.onTabRefreshed(to, {after});
    QCOMPARE(fixture.items.items().size(), size_t{2});
    QVERIFY(manager.postablePrices(fixture.items.items()).empty());

    // The old tab's delta arrives: one copy, priced by its note.
    fixture.items.onTabRefreshed(from, {});
    QCOMPARE(fixture.items.items().size(), size_t{1});
    QVERIFY(manager.postablePrices(fixture.items.items()).empty());
}

// The same case without a note. Which copy is old is not known here, and a
// link to the old one names a place that is gone, so neither is postable
// until one is left.
void BuyoutManagerTest::itemInTwoTabsIsNotPostable()
{
    PricingFixture fixture;
    auto &manager = *fixture.buyouts.manager;
    const ItemLocation from = makeTestStashLocation("stash-move-from", "Dump", 0);
    const ItemLocation to = makeTestStashLocation("stash-move-to", "Shelf", 1);
    const auto before = makeNotedItem("moved-item", from);
    const auto other = makeNotedItem("other-item", from);
    fixture.items.onItemsRefreshed({before, other}, {from, to}, false);
    QVERIFY(manager.set(*before, makeChaosBuyout(7.0)));
    QVERIFY(manager.set(*other, makeChaosBuyout(3.0)));
    QCOMPARE(manager.postablePrices(fixture.items.items()).size(), size_t{2});

    const auto after = makeNotedItem("moved-item", to);
    fixture.items.onTabRefreshed(to, {after});
    const auto postable = manager.postablePrices(fixture.items.items());
    QCOMPARE(postable.size(), size_t{1});
    QCOMPARE(postable.front().first->id(), QString("other-item"));

    fixture.items.onTabRefreshed(from, {other});
    QCOMPARE(manager.postablePrices(fixture.items.items()).size(), size_t{2});

    // A price of one tab alone reaches one copy alone, and that copy may be
    // the old one.
    QVERIFY(manager.set(*after, Buyout()));
    QVERIFY(manager.setTab(from, makeChaosBuyout(2.0)));
    QCOMPARE(manager.postablePrices({after}).size(), size_t{0});
    QCOMPARE(manager.postablePrices({before}).size(), size_t{1});
    QCOMPARE(manager.postablePrices({before, after}).size(), size_t{0});
}

void BuyoutManagerTest::skipNoteKeepsAPricedItemOut_data()
{
    QTest::addColumn<QString>("note");
    QTest::addColumn<bool>("on_the_tab");
    // As the game writes it, with the space (T10).
    QTest::newRow("own price") << "~skip " << false;
    QTest::newRow("the tab's price") << "~skip " << true;
    // Typed by hand: not seen in a reply, and the owner's word is the same.
    QTest::newRow("no space") << "~skip" << false;
    QTest::newRow("text after it") << "~skip 5 chaos" << false;
}

// The note wins over a price set in Acquisition, which stays stored and is
// in force again once the note is gone.
void BuyoutManagerTest::skipNoteKeepsAPricedItemOut()
{
    QFETCH(const QString, note);
    QFETCH(const bool, on_the_tab);
    PricingFixture fixture;
    auto &manager = *fixture.buyouts.manager;
    const ItemLocation tab = makeTestStashLocation("stash-skip", "Shelf", 0);
    const auto marked = makeNotedItem("skip-item", tab, note);
    fixture.items.onItemsRefreshed({marked}, {tab}, false);
    QVERIFY(on_the_tab ? manager.setTab(tab, makeChaosBuyout(7.0))
                       : manager.set(*marked, makeChaosBuyout(7.0)));

    QVERIFY(manager.postablePrices(fixture.items.items()).empty());
    const EffectivePrice price = manager.effective(*marked);
    QCOMPARE(price.source, PriceSource::Note);
    QCOMPARE(price.buyout.asText(), QString("[ignore]"));
    QVERIFY(!price.editable());

    fixture.items.onTabRefreshed(tab, {makeNotedItem("skip-item", tab)});
    const auto postable = manager.postablePrices(fixture.items.items());
    QCOMPARE(postable.size(), size_t{1});
    QCOMPARE(postable.front().second.buyout().value, 7.0);
}

// The game writes it on an item. A tab that happens to be named so is not
// hidden whole.
void BuyoutManagerTest::tabNamedSkipIsNoSetting()
{
    PricingFixture fixture;
    auto &manager = *fixture.buyouts.manager;
    const ItemLocation tab = makeTestStashLocation("stash-named-skip", "~skip ", 0);
    const auto item = makeNotedItem("in-named-skip", tab);
    fixture.items.onItemsRefreshed({item}, {tab}, false);
    QCOMPARE(manager.effectiveTab(tab).source, PriceSource::None);
    QVERIFY(manager.set(*item, makeChaosBuyout(7.0)));
    QCOMPARE(manager.postablePrices(fixture.items.items()).size(), size_t{1});
}

// What brings the item back is its tab's refresh after the note is cleared
// in the game, so a price under the note keeps the tab in every checked
// refresh, as it does without the note. An item with no price has nothing
// to bring back and locks nothing.
void BuyoutManagerTest::skipNoteOverAPriceKeepsItsTabRefreshed()
{
    PricingFixture fixture;
    auto &manager = *fixture.buyouts.manager;
    const ItemLocation shelf = makeTestStashLocation("stash-skip-shelf", "Shelf", 0);
    const ItemLocation dump = makeTestStashLocation("stash-skip-dump", "Dump", 1);
    const auto priced = makeNotedItem("skip-priced", shelf, "~skip ");
    const auto unpriced = makeNotedItem("skip-unpriced", dump, "~skip ");
    QVERIFY(manager.set(*priced, makeChaosBuyout(7.0)));
    QVERIFY(manager.setRefreshChecked(shelf, false));
    QVERIFY(manager.setRefreshChecked(dump, false));

    // The whole pass, and the one after a single reply.
    fixture.items.onItemsRefreshed({priced, unpriced}, {shelf, dump}, false);
    QVERIFY(manager.getRefreshChecked(shelf));
    QVERIFY(!manager.getRefreshChecked(dump));
    manager.setRefreshLocks({});
    fixture.items.onTabRefreshed(shelf, {priced});
    fixture.items.onTabRefreshed(dump, {unpriced});
    QVERIFY(manager.getRefreshChecked(shelf));
    QVERIFY(!manager.getRefreshChecked(dump));
}

// Two items the game sent without an id (#655) are two items.
void BuyoutManagerTest::itemsWithoutAnIdAreNoCopiesOfEachOther()
{
    PricingFixture fixture;
    auto &manager = *fixture.buyouts.manager;
    const ItemLocation tab = makeTestStashLocation("stash-no-ids", "Shelf", 0);
    QVERIFY(manager.setTab(tab, makeChaosBuyout(2.0)));
    const Items items{makeNotedItem("", tab), makeNotedItem("", tab)};
    QCOMPARE(manager.postablePrices(items).size(), size_t{2});
}

// Nothing writes a price the game set (#293): the repository refuses one
// on every save path, the manager reports it unsaved, and nothing reaches
// either table.
void BuyoutManagerTest::repositoryStoresNoGamePrice()
{
    PricingFixture fixture;
    auto &repo = *fixture.buyouts.repo;
    const ItemLocation tab = makeTestStashLocation("stash-no-game", "Dump", 0);
    const auto item = makeNotedItem("no-game-item", tab);
    fixture.items.onItemsRefreshed({item}, {tab}, false);
    // Dated, as older builds stored it: an undated row would be refused by
    // the table's NOT NULL constraint, which says nothing about the source.
    Buyout game = parseGamePrice("~b/o 5 chaos");
    game.last_update = QDateTime::currentDateTime();
    QVERIFY(game.isGameSet());

    QVERIFY(!repo.saveItemBuyout(game, item->id(), tab.id(), tab.type()));
    QVERIFY(!repo.saveLocationBuyout(game, tab.id(), tab.type()));
    QVERIFY(!fixture.buyouts.manager->set(*item, game));
    QVERIFY(!fixture.buyouts.manager->setTab(tab, game));
    const ItemBuyoutWrite item_write{.buyout = game,
                                     .item_id = item->id(),
                                     .location_id = tab.id(),
                                     .location_type = tab.type(),
                                     .allow_manual_overwrite = false};
    const LocationBuyoutWrite location_write{.buyout = game,
                                             .location_id = tab.id(),
                                             .location_type = tab.type(),
                                             .allow_manual_overwrite = false};
    QVERIFY(!repo.saveImportBatch({item_write}, {}).success);
    QVERIFY(!repo.saveImportBatch({}, {location_write}).success);

    QSqlQuery q(*fixture.buyouts.db);
    QVERIFY(q.exec("SELECT (SELECT COUNT(*) FROM item_buyouts)"
                   " + (SELECT COUNT(*) FROM location_buyouts)"));
    QVERIFY(q.next());
    QCOMPARE(q.value(0).toInt(), 0);
}

namespace {

    // Every row of the two price tables: each column as an SQL literal
    // (quote()), then the storage class of each.
    QStringList storedPriceRows(QSqlDatabase &db)
    {
        const auto select = [](const QString &table, const QStringList &columns) {
            QStringList literals;
            QStringList classes;
            for (const QString &column : columns) {
                literals << "quote(" + column + ")";
                classes << "typeof(" + column + ")";
            }
            return "SELECT " + literals.join(" || ' ' || ") + " || ' | ' || "
                   + classes.join(" || ' ' || ") + " FROM " + table + " ORDER BY "
                   + columns.front();
        };
        const QStringList price{"location_type",
                                "currency",
                                "inherited",
                                "last_update",
                                "source",
                                "type",
                                "value"};
        QStringList rows;
        QSqlQuery q(db);
        for (const QString &sql :
             {select("item_buyouts", QStringList{"item_id", "location_id"} + price),
              select("location_buyouts", QStringList{"location_id"} + price)}) {
            if (!q.exec(sql)) {
                qFatal("Could not read the prices: %s", qPrintable(q.lastError().text()));
            }
            while (q.next()) {
                rows << q.value(0).toString();
            }
        }
        return rows;
    }

} // namespace

void BuyoutManagerTest::aPriceIsStoredInItsOwnColumns_data()
{
    QTest::addColumn<bool>("import");
    QTest::newRow("saved one at a time") << false;
    QTest::newRow("imported") << true;
}

// No two values of a row are alike, and none is the one a new Buyout has,
// so a value written to another's column shows. The second write changes
// every column but the key. A date is the text Qt writes for a local time,
// which names no zone.
void BuyoutManagerTest::aPriceIsStoredInItsOwnColumns()
{
    QFETCH(bool, import);
    BuyoutManagerFixture fixture;
    BuyoutRepo &repo = *fixture.repo;
    const auto write = [&](const Buyout &buyout,
                           const QString &item_id,
                           const QString &item_location_id,
                           const QString &tab_id,
                           ItemLocationType type) {
        if (import) {
            return repo
                .saveImportBatch({ItemBuyoutWrite{.buyout = buyout,
                                                  .item_id = item_id,
                                                  .location_id = item_location_id,
                                                  .location_type = type}},
                                 {LocationBuyoutWrite{.buyout = buyout,
                                                      .location_id = tab_id,
                                                      .location_type = type}})
                .success;
        }
        return repo.saveItemBuyout(buyout, item_id, item_location_id, type)
               && repo.saveLocationBuyout(buyout, tab_id, type);
    };

    Buyout first(2.5,
                 Buyout::BUYOUT_TYPE_FIXED,
                 Currency::CURRENCY_DIVINE_ORB,
                 QDateTime(QDate(2026, 7, 1), QTime(12, 0, 0, 123)));
    first.source = Buyout::BUYOUT_SOURCE_AUTO;
    first.inherited = true;
    QVERIFY(write(first, "item-1", "holder-1", "tab-1", ItemLocationType::CHARACTER));
    QVERIFY(write(first, "item-2", "holder-2", "tab-2", ItemLocationType::CHARACTER));
    const QString first_price = "'character' 'divine' 1 '2026-07-01T12:00:00.123' 'auto' 'price' "
                                "2.5 | ";
    const QString classes = "text text integer text text text real";
    const QStringList neighbours{"'item-2' 'holder-2' " + first_price + "text text " + classes,
                                 "'tab-2' " + first_price + "text " + classes};
    QCOMPARE(storedPriceRows(*fixture.db),
             (QStringList{"'item-1' 'holder-1' " + first_price + "text text " + classes,
                          neighbours[0],
                          "'tab-1' " + first_price + "text " + classes,
                          neighbours[1]}));

    const Buyout second(7.0,
                        Buyout::BUYOUT_TYPE_BUYOUT,
                        Currency::CURRENCY_CHAOS_ORB,
                        QDateTime(QDate(2026, 8, 2), QTime(13, 1, 2, 456)));
    const QString second_price = "'stash' 'chaos' 0 '2026-08-02T13:01:02.456' 'manual' 'b/o' "
                                 "7.0 | ";
    const QStringList changed{"'item-1' 'holder-3' " + second_price + "text text " + classes,
                              neighbours[0],
                              "'tab-1' " + second_price + "text " + classes,
                              neighbours[1]};
    // The second time the row is there already, which is no failure.
    for (int time = 0; time < 2; ++time) {
        QVERIFY(write(second, "item-1", "holder-3", "tab-1", ItemLocationType::STASH));
        QCOMPARE(storedPriceRows(*fixture.db), changed);
    }

    const auto items = repo.loadItemBuyouts().value();
    const auto tabs = repo.loadLocationBuyouts().value();
    QCOMPARE(items.size(), size_t{1});
    QCOMPARE(tabs.size(), size_t{1});
    for (const Buyout &loaded : {items.at("item-1"), tabs.at("tab-1")}) {
        QCOMPARE(loaded, second);
        QCOMPARE(loaded.last_update, second.last_update);
    }

    // A write that changes one column only is no repeat of the row stored.
    // The source is never manual here: an import would leave such a row.
    Buyout price = first;
    ItemLocationType type = ItemLocationType::STASH;
    QVERIFY(repo.removeItemBuyout(makeTestItem("item-1")));
    QVERIFY(repo.removeLocationBuyout(makeTestStashLocation("tab-1")));
    QVERIFY(write(price, "item-1", "holder-3", "tab-1", type));
    const std::vector<std::pair<const char *, std::function<void()>>> changes{
        {"location_type", [&] { type = ItemLocationType::CHARACTER; }},
        {"currency", [&] { price.currency = Currency::CURRENCY_CHAOS_ORB; }},
        {"inherited", [&] { price.inherited = false; }},
        {"last_update", [&] { price.last_update = price.last_update.addMSecs(1); }},
        {"source", [&] { price.source = Buyout::BUYOUT_SOURCE_NONE; }},
        {"type", [&] { price.type = Buyout::BUYOUT_TYPE_BUYOUT; }},
        {"value", [&] { price.value = 2.500001; }},
    };
    for (const auto &[column, change] : changes) {
        const QStringList were = storedPriceRows(*fixture.db);
        change();
        QVERIFY(write(price, "item-1", "holder-3", "tab-1", type));
        const QStringList are = storedPriceRows(*fixture.db);
        QVERIFY2((are[0] != were[0]) && (are[2] != were[2]), column);
    }
    QVERIFY(write(price, "item-1", "holder-4", "tab-1", type));
    QVERIFY(storedPriceRows(*fixture.db)[0].startsWith("'item-1' 'holder-4' "));

    QVERIFY(repo.removeItemBuyout(makeTestItem("item-1")));
    QVERIFY(repo.removeLocationBuyout(makeTestStashLocation("tab-1")));
    QCOMPARE(storedPriceRows(*fixture.db), neighbours);
}

// A tab's manual price is protected as an item's is: an import writes over
// it only where its plan knew of it. The very price that is there already
// is reported so, not as protected.
void BuyoutManagerTest::importKeepsATabsManualPrice()
{
    BuyoutManagerFixture fixture;
    const auto import = [&fixture](double value, bool allow_manual_overwrite) {
        return fixture.repo
            ->saveImportBatch({},
                              {LocationBuyoutWrite{.buyout = makeChaosBuyout(value),
                                                   .location_id = "tab-1",
                                                   .allow_manual_overwrite = allow_manual_overwrite}})
            .location_results;
    };
    const auto stored = [&fixture] {
        return fixture.repo->loadLocationBuyouts().value().at("tab-1").value;
    };
    using Results = std::vector<BuyoutSaveResult>;

    QCOMPARE(import(3.0, false), Results{BuyoutSaveResult::Saved});
    QCOMPARE(import(3.0, false), Results{BuyoutSaveResult::Existing});
    QCOMPARE(import(4.0, false), Results{BuyoutSaveResult::ProtectedManual});
    QCOMPARE(stored(), 3.0);
    QCOMPARE(import(4.0, true), Results{BuyoutSaveResult::Saved});
    QCOMPARE(stored(), 4.0);
}

// The tabs are written after the items, in one transaction with them: a tab
// that cannot be written takes back the items and tabs written before it.
void BuyoutManagerTest::importStoppedAtATabWritesNothing()
{
    BuyoutManagerFixture fixture;
    QVERIFY(fixture.repo->saveItemBuyout(makeChaosBuyout(1.0), makeTestItem("item-1")));
    const QStringList before = storedPriceRows(*fixture.db);
    QCOMPARE(before.size(), 1);
    QSqlQuery q(*fixture.db);
    QVERIFY(q.exec("CREATE TRIGGER block_tab BEFORE INSERT ON location_buyouts "
                   "WHEN NEW.location_id = 'tab-2' "
                   "BEGIN SELECT RAISE(ABORT, 'test: tab blocked'); END"));

    const Buyout price = makeChaosBuyout(5.0);
    const auto result = fixture.repo->saveImportBatch(
        {ItemBuyoutWrite{.buyout = price,
                         .item_id = "item-1",
                         .location_id = "tab-1",
                         .allow_manual_overwrite = true},
         ItemBuyoutWrite{.buyout = price, .item_id = "item-2", .location_id = "tab-1"}},
        {LocationBuyoutWrite{.buyout = price, .location_id = "tab-1"},
         LocationBuyoutWrite{.buyout = price, .location_id = "tab-2"}});

    QVERIFY(!result.success);
    QVERIFY2(result.error.startsWith("Could not save location 'tab-2': ")
                 && result.error.contains("test: tab blocked"),
             qPrintable(result.error));
    QCOMPARE(storedPriceRows(*fixture.db), before);
}

// The user reads this error in the import's report.
void BuyoutManagerTest::importSaysWhyATableCannotBeUsed()
{
    BuyoutManagerFixture fixture;
    QSqlQuery q(*fixture.db);
    QVERIFY(q.exec("ALTER TABLE location_buyouts RENAME TO location_buyouts_hidden"));
    const auto result = fixture.repo
                            ->saveImportBatch({},
                                              {LocationBuyoutWrite{.buyout = makeChaosBuyout(5.0),
                                                                   .location_id = "tab-1"}});
    QVERIFY(!result.success);
    QVERIFY2(result.error.startsWith("Could not prepare location buyout import: ")
                 && result.error.contains("no such table: location_buyouts"),
             qPrintable(result.error));
}

// #273, the user-visible half: a note in a word the game writes
// (trade-ground-truth T9) but the parser did not know was ignored, so the
// item showed its tab's price and could be posted at it. The game's own
// word for Jeweller's Orbs now prices the item, with the game's
// provenance, and a price edit on it is refused.
void BuyoutManagerTest::noteInAGameWordPricesTheItem()
{
    PricingFixture fixture;
    auto &manager = *fixture.buyouts.manager;
    const ItemLocation tab = makeTestStashLocation("stash-273", "Dump", 0);
    const auto item = makeNotedItem("item-273", tab, "~b/o 5 jewellers");
    QVERIFY(manager.setTab(tab, makeChaosBuyout(2.0)));
    fixture.items.onItemsRefreshed({item}, {tab}, false);

    const EffectivePrice price = manager.effective(*item);
    QCOMPARE(price.source, PriceSource::Note);
    QVERIFY(price.buyout.isGameSet());
    QVERIFY(!price.buyout.inherited);
    QCOMPARE(price.buyout.value, 5.0);
    QCOMPARE(price.buyout.currency.asTag(), QString("jew"));
    QVERIFY(!price.isPostable());

    BuyoutTargets targets;
    targets.items.push_back(item.get());
    QCOMPARE(applyBuyout(manager, fixture.items, targets, makeChaosEdit(9.0)).locked, 1);
}

// A price set in Acquisition on such an item stays stored under the note
// (#293) and is in force again when the note goes.
void BuyoutManagerTest::manualPriceSurvivesANoteInAGameWord()
{
    PricingFixture fixture;
    auto &manager = *fixture.buyouts.manager;
    const ItemLocation tab = makeTestStashLocation("stash-273-manual", "Dump", 0);
    const auto plain = makeNotedItem("item-273-manual", tab);
    fixture.items.onItemsRefreshed({plain}, {tab}, false);
    QVERIFY(manager.set(*plain, makeChaosBuyout(7.0)));

    const auto noted = makeNotedItem("item-273-manual", tab, "~b/o 5 jewellers");
    fixture.items.onTabRefreshed(tab, {noted});
    QCOMPARE(manager.effective(*noted).source, PriceSource::Note);
    QCOMPARE(manager.effective(*noted).buyout.value, 5.0);
    QCOMPARE(manager.get(*noted).value, 7.0);

    const auto cleared = makeNotedItem("item-273-manual", tab);
    fixture.items.onTabRefreshed(tab, {cleared});
    QCOMPARE(manager.effective(*cleared).source, PriceSource::ManualItem);
    QCOMPARE(manager.effective(*cleared).buyout.value, 7.0);
}

// A currency read only from notes (Gift to the Goddess) prices the item,
// but a price the game set is never posted, and no price can be set in it
// in Acquisition (it is not offered:
// comboOffersOnlyTheCurrenciesAPriceCanBeSetIn).
void BuyoutManagerTest::noteOnlyCurrencyIsNeverPosted()
{
    PricingFixture fixture;
    const ItemLocation tab = makeTestStashLocation("stash-note-only", "Dump", 0);
    const auto item = makeNotedItem("item-note-only", tab, "~price 3 offer-gift");
    fixture.items.onItemsRefreshed({item}, {tab}, false);
    const EffectivePrice price = fixture.buyouts.manager->effective(*item);
    QCOMPARE(price.source, PriceSource::Note);
    QCOMPARE(price.buyout.currency.asString(), QString("Gift to the Goddess"));
    QCOMPARE(price.buyout.currency.info()->use, CurrencyUse::NoteOnly);
    QVERIFY(!price.isPostable());
    QVERIFY(fixture.buyouts.manager->postablePrices(fixture.items.items()).empty());
}

// #664. `exal` is a word the trade site reads: it lists `~price 5 exal` at
// 5 Exalted Orbs (trade-ground-truth T16). The currency table lacked the
// word, so here such a note was no price: the item was not locked, and a
// price set on it in Acquisition was in force and posted to the forum
// beside the price the site read from the note. The text is the game's
// price now, in an item's note and in a tab's name, and the price set in
// Acquisition is kept underneath, as under any note.
void BuyoutManagerTest::aNoteInExalIsAGamePriceInExaltedOrbs()
{
    PricingFixture fixture;
    auto &manager = *fixture.buyouts.manager;
    const ItemLocation tab = makeTestStashLocation("stash-664", "Dump", 0);
    const auto plain = makeNotedItem("item-664", tab);
    fixture.items.onItemsRefreshed({plain}, {tab}, false);
    QVERIFY(manager.set(*plain, makeChaosBuyout(7.0)));
    QCOMPARE(manager.postablePrices(fixture.items.items()).size(), size_t(1));

    const auto noted = makeNotedItem("item-664", tab, "~price 5 exal");
    fixture.items.onTabRefreshed(tab, {noted});
    const EffectivePrice price = manager.effective(*noted);
    QCOMPARE(price.source, PriceSource::Note);
    QVERIFY(price.buyout.isGameSet());
    QCOMPARE(price.buyout.type, Buyout::BUYOUT_TYPE_FIXED);
    QCOMPARE(price.buyout.value, 5.0);
    QCOMPARE(price.buyout.currency, Currency::CURRENCY_EXALTED_ORB);
    // Shown with the word a price in Exalted Orbs is always written with,
    // not the note's.
    QCOMPARE(price.buyout.asText(), QString("price 5 exa"));
    QVERIFY(!price.isPostable());
    QVERIFY(manager.postablePrices(fixture.items.items()).empty());

    BuyoutTargets targets;
    targets.items.push_back(noted.get());
    QCOMPARE(applyBuyout(manager, fixture.items, targets, makeChaosEdit(9.0)).locked, 1);
    QCOMPARE(manager.get(*noted).asText(), QString("b/o 7 chaos"));

    // A tab's name is read by the same words.
    const ItemLocation named = makeTestStashLocation("stash-664-named", "~b/o 2 exal", 1);
    fixture.items.onItemsRefreshed({noted}, {tab, named}, false);
    const EffectivePrice tabs = manager.effectiveTab(named);
    QCOMPARE(tabs.source, PriceSource::TabName);
    QCOMPARE(tabs.buyout.asText(), QString("b/o 2 exa"));
}

// From the currency-table review: once the parser reads more words (the
// currency table widens the set of readable notes), a note the old build
// ignored starts to count. It must never cost a price set in Acquisition:
// with a note in a word the parser reads, the manual price stays stored
// and comes back when the note goes.
void BuyoutManagerTest::manualPriceSurvivesAReadableNote()
{
    PricingFixture fixture;
    const ItemLocation tab = makeTestStashLocation("stash-readable", "Dump", 0);
    const auto plain = makeNotedItem("readable-item", tab);
    fixture.items.onItemsRefreshed({plain}, {tab}, false);
    QVERIFY(fixture.buyouts.manager->set(*plain, makeChaosBuyout(7.0)));

    const auto noted = makeNotedItem("readable-item", tab, "~price 4 divine");
    fixture.items.onTabRefreshed(tab, {noted});
    QCOMPARE(fixture.buyouts.manager->effective(*noted).source, PriceSource::Note);
    const auto stored = fixture.buyouts.repo->loadItemBuyouts().value();
    QCOMPARE(stored.at("readable-item").value, 7.0);
    QCOMPARE(stored.at("readable-item").source, Buyout::BUYOUT_SOURCE_MANUAL);

    fixture.items.onTabRefreshed(tab, {plain});
    QCOMPARE(fixture.buyouts.manager->effective(*plain).buyout.value, 7.0);
    QCOMPARE(fixture.buyouts.manager->effective(*plain).source, PriceSource::ManualItem);
}

void BuyoutManagerTest::itemBuyoutRoundTrip()
{
    BuyoutManagerFixture fixture;
    const Item item = makeTestItem("item-round-trip");
    const Buyout buyout = makeChaosBuyout(9.0);

    fixture.manager->set(item, buyout);

    QCOMPARE(fixture.manager->get(item), buyout);
}

// #426. `jew` stays the key a Jeweller's price is stored under, whatever
// word the price is written with: a store from an earlier version reads as
// it did, and this version's rows read there.
void BuyoutManagerTest::aJewellersPriceIsStoredUnderItsOldKey()
{
    BuyoutManagerFixture fixture;
    const Item item = makeTestItem("item-jewellers");
    const Buyout buyout(5.0,
                        Buyout::BUYOUT_TYPE_BUYOUT,
                        Currency::CURRENCY_JEWELLERS_ORB,
                        QDateTime::fromSecsSinceEpoch(1));
    fixture.manager->set(item, buyout);
    fixture.manager->save();

    QSqlQuery q(*fixture.db);
    QVERIFY(q.exec("SELECT currency FROM item_buyouts WHERE item_id = 'item-jewellers'"));
    QVERIFY(q.next());
    QCOMPARE(q.value(0).toString(), QString("jew"));

    fixture.manager->reloadBuyouts();
    QCOMPARE(fixture.manager->get(item), buyout);
    QCOMPARE(fixture.manager->get(item).asText(), QString("b/o 5 jewellers"));
}

void BuyoutManagerTest::tabBuyoutRoundTrip()
{
    BuyoutManagerFixture fixture;
    const ItemLocation location = makeTestStashLocation();
    const Buyout buyout = makeChaosBuyout(11.0);

    fixture.manager->setTab(location, buyout);

    QCOMPARE(fixture.manager->getTab(location), buyout);
}

// A price is not written again when it is the one stored. "The one
// stored" was Buyout's comparison when it called amounts within a
// millionth of each other equal: 1 set over a stored 1.0000005 was taken
// for no change, answered as saved, and not stored. It is the same number
// or it is written (Buyout::operator==, exact since #672).
void BuyoutManagerTest::aPriceAMillionthFromTheStoredOneIsStored()
{
    BuyoutManagerFixture fixture;
    BuyoutManager &manager = *fixture.manager;
    const Item item = makeTestItem("item-nearly");
    const ItemLocation tab = makeTestStashLocation();
    QVERIFY(manager.set(item, makeChaosBuyout(1.0000005)));
    QVERIFY(manager.setTab(tab, makeChaosBuyout(1.0000005)));
    int changes = 0;
    QObject::connect(&manager, &BuyoutManager::buyoutsChanged, &manager, [&changes] { ++changes; });

    QVERIFY(manager.set(item, makeChaosBuyout(1.0)));
    QVERIFY2(manager.get(item).value == 1.0, qPrintable(manager.get(item).amountAsText()));
    QVERIFY(manager.setTab(tab, makeChaosBuyout(1.0)));
    QVERIFY2(manager.getTab(tab).value == 1.0, qPrintable(manager.getTab(tab).amountAsText()));
    QCOMPARE(changes, 2);

    // The same price again is still no write.
    QVERIFY(manager.set(item, makeChaosBuyout(1.0)));
    QVERIFY(manager.setTab(tab, makeChaosBuyout(1.0)));
    QCOMPARE(changes, 2);
}

// The same for the price a tab's name gives. A tab renamed from one price
// to another less than a millionth from it kept the old one: the name's
// price was replaced only when Buyout's comparison called the two unequal,
// and it called these equal (#672).
void BuyoutManagerTest::aTabRenamedToAPriceAMillionthOffHasTheNewPrice()
{
    BuyoutManagerFixture fixture;
    BuyoutManager &manager = *fixture.manager;
    const ItemLocation nearly = makeTestStashLocation("stash-nearly", "~price 1.0000005 chaos", 0);
    const ItemLocation one = makeTestStashLocation("stash-nearly", "~price 1 chaos", 0);
    manager.setStashTabLocations({nearly});
    QVERIFY2(manager.effectiveTab(nearly).buyout.value == 1.0000005,
             qPrintable(manager.effectiveTab(nearly).buyout.amountAsText()));
    std::set<QString> reported;
    QObject::connect(&manager,
                     &BuyoutManager::buyoutsChanged,
                     &manager,
                     [&](const BuyoutChangeSet &c) {
                         reported.insert(c.tab_ids.begin(), c.tab_ids.end());
                     });

    manager.setStashTabLocations({one});
    QVERIFY2(manager.effectiveTab(one).buyout.value == 1.0,
             qPrintable(manager.effectiveTab(one).buyout.amountAsText()));
    QCOMPARE(reported, std::set<QString>{"stash-nearly"});

    // The same name again is still no change.
    reported.clear();
    manager.setStashTabLocations({one});
    QVERIFY(reported.empty());
}

// An item without its own price shows its tab's, read when asked, marked
// inherited; an item whose tab has none shows none. Nothing is stored on
// the item.
void BuyoutManagerTest::itemShowsItsTabsPrice()
{
    BuyoutManagerFixture activeFixture;
    const Item activeItem = makeTestItem("propagated-item");
    activeFixture.manager->setTab(activeItem.location(), makeChaosBuyout(12.0));

    const Buyout shown = activeFixture.manager->effective(activeItem).buyout;
    QVERIFY(shown.isActive());
    QVERIFY(shown.isInherited());
    QCOMPARE(shown.value, 12.0);
    QCOMPARE(shown.currency, Currency::CURRENCY_CHAOS_ORB);
    QVERIFY(activeFixture.manager->get(activeItem).isNull());

    BuyoutManagerFixture inactiveFixture;
    const Item inactiveItem = makeTestItem("cleared-inherited-item");
    QCOMPARE(inactiveFixture.manager->effective(inactiveItem).source, PriceSource::None);
}

void BuyoutManagerTest::clearingItemBuyoutRemovesInMemoryValue()
{
    BuyoutManagerFixture fixture;
    const Item item = makeTestItem("f14-item");

    fixture.manager->set(item, makeChaosBuyout(14.0));
    QVERIFY(fixture.manager->get(item).isActive());

    fixture.manager->set(item, Buyout());

    QVERIFY(fixture.manager->get(item).isNull());
}

void BuyoutManagerTest::clearingTabBuyoutRemovesInMemoryValue()
{
    BuyoutManagerFixture fixture;
    const ItemLocation location = makeTestStashLocation("f14-tab");

    fixture.manager->setTab(location, makeChaosBuyout(14.0));
    QVERIFY(fixture.manager->getTab(location).isActive());

    fixture.manager->setTab(location, Buyout());

    QVERIFY(fixture.manager->getTab(location).isNull());
}

// The F52 guard must not weaken the F14 behavior: clearing a buyout that
// exists still removes the database row, not just the in-memory entry.
void BuyoutManagerTest::clearingItemBuyoutRemovesRepoRow()
{
    BuyoutManagerFixture fixture;
    const Item item = makeTestItem("f52-item");

    fixture.manager->set(item, makeChaosBuyout(52.0));
    QVERIFY(fixture.repo->loadItemBuyouts().value().contains(item.id()));

    fixture.manager->set(item, Buyout());

    QVERIFY(!fixture.repo->loadItemBuyouts().value().contains(item.id()));
}

void BuyoutManagerTest::clearingTabBuyoutRemovesRepoRow()
{
    BuyoutManagerFixture fixture;
    const ItemLocation location = makeTestStashLocation("f52-tab");

    fixture.manager->setTab(location, makeChaosBuyout(52.0));
    QVERIFY(fixture.repo->loadLocationBuyouts().value().contains(location.id()));

    fixture.manager->setTab(location, Buyout());

    QVERIFY(!fixture.repo->loadLocationBuyouts().value().contains(location.id()));
}

// Clearing a buyout the manager does not hold must not touch the repo (F52):
// a pass that clears every item would otherwise issue one no-op DELETE for
// each. Pinned by seeding a row behind the manager's back: with the guard, the
// row survives the clear. This is the accepted tradeoff: a desynced row lasts
// until the next load() picks it up.
void BuyoutManagerTest::clearingAbsentBuyoutSkipsRepo()
{
    BuyoutManagerFixture fixture;
    const Item item = makeTestItem("f52-desynced-item");

    fixture.repo->saveItemBuyout(makeChaosBuyout(52.0), item);
    QVERIFY(fixture.manager->get(item).isNull());

    fixture.manager->set(item, Buyout());

    QVERIFY(fixture.repo->loadItemBuyouts().value().contains(item.id()));
}

// setTab carries the same F52 guard as Set; pin the tab side too.
void BuyoutManagerTest::clearingAbsentTabBuyoutSkipsRepo()
{
    BuyoutManagerFixture fixture;
    const ItemLocation location = makeTestStashLocation("f52-desynced-tab");

    fixture.repo->saveLocationBuyout(makeChaosBuyout(52.0), location);
    QVERIFY(fixture.manager->getTab(location).isNull());

    fixture.manager->setTab(location, Buyout());

    QVERIFY(fixture.repo->loadLocationBuyouts().value().contains(location.id()));
}

// The map entry must survive a failed repo delete so a later clear retries
// it — otherwise the F52 guard would skip every retry and the undeleted row
// would resurrect at the next load(). A BEFORE DELETE trigger forces the
// failure without disturbing the row, so both states are observable after
// the failed clear and the retry deletes both for real.
void BuyoutManagerTest::failedDeleteKeepsEntryForRetry()
{
    BuyoutManagerFixture fixture;
    const Item item = makeTestItem("f52-failed-delete-item");

    fixture.manager->set(item, makeChaosBuyout(52.0));

    QSqlQuery q(*fixture.db);
    QVERIFY(q.exec("CREATE TRIGGER f52_block_delete BEFORE DELETE ON item_buyouts "
                   "BEGIN SELECT RAISE(FAIL, 'f52 test: delete blocked'); END"));

    fixture.manager->set(item, Buyout());
    QVERIFY(fixture.manager->get(item).isActive());
    QVERIFY(fixture.repo->loadItemBuyouts().value().contains(item.id()));

    QVERIFY(q.exec("DROP TRIGGER f52_block_delete"));

    fixture.manager->set(item, Buyout());
    QVERIFY(fixture.manager->get(item).isNull());
    QVERIFY(!fixture.repo->loadItemBuyouts().value().contains(item.id()));
}

// #257: the map follows the database. A save the repo rejects leaves the
// previous price in place and reports no change to the model.
void BuyoutManagerTest::failedSaveLeavesEntryUnchanged()
{
    BuyoutManagerFixture fixture;
    const Item item = makeTestItem("failed-save-item");
    const ItemLocation location = makeTestStashLocation("failed-save-tab");
    fixture.manager->set(item, makeChaosBuyout(1.0));
    fixture.manager->setTab(location, makeChaosBuyout(2.0));

    QSqlQuery q(*fixture.db);
    QVERIFY(q.exec("CREATE TRIGGER block_item_update BEFORE UPDATE ON item_buyouts "
                   "BEGIN SELECT RAISE(FAIL, 'test: update blocked'); END"));
    QVERIFY(q.exec("CREATE TRIGGER block_location_update BEFORE UPDATE ON location_buyouts "
                   "BEGIN SELECT RAISE(FAIL, 'test: update blocked'); END"));

    int changes = 0;
    QObject::connect(fixture.manager.get(),
                     &BuyoutManager::buyoutsChanged,
                     fixture.manager.get(),
                     [&changes](const BuyoutChangeSet &) { ++changes; });
    fixture.manager->set(item, makeChaosBuyout(5.0));
    fixture.manager->setTab(location, makeChaosBuyout(6.0));

    QCOMPARE(fixture.manager->get(item).value, 1.0);
    QCOMPARE(fixture.manager->getTab(location).value, 2.0);
    QCOMPARE(changes, 0);
}

// An unbatched tab list coalesces the erasures of the prices its names no
// longer give into one boundary, and a consumer reached by that boundary
// observes post-erase lookup state, never the entries about to go.
void BuyoutManagerTest::unbatchedTabListEmitsOnceAfterErase()
{
    BuyoutManagerFixture fixture;
    const ItemLocation keep = makeTestStashLocation("s2-keep-tab", "~price 1 chaos", 0);
    const ItemLocation goneOne = makeTestStashLocation("s2-gone-one", "~price 2 chaos", 1);
    const ItemLocation goneTwo = makeTestStashLocation("s2-gone-two", "~price 3 chaos", 2);
    fixture.manager->setStashTabLocations({keep, goneOne, goneTwo});

    int emissions = 0;
    bool observedPostEraseState = false;
    std::set<QString> reportedTabs;
    QObject::connect(fixture.manager.get(),
                     &BuyoutManager::buyoutsChanged,
                     fixture.manager.get(),
                     [&](const BuyoutChangeSet &changes) {
                         ++emissions;
                         reportedTabs = changes.tab_ids;
                         observedPostEraseState = (fixture.manager->effectiveTab(goneOne).source
                                                   == PriceSource::None)
                                                  && (fixture.manager->effectiveTab(goneTwo).source
                                                      == PriceSource::None);
                     });
    fixture.manager->setStashTabLocations({keep});

    QCOMPARE(emissions, 1);
    QVERIFY(observedPostEraseState);
    const std::set<QString> expected{"s2-gone-one", "s2-gone-two"};
    QCOMPARE(reportedTabs, expected);
    QCOMPARE(fixture.manager->effectiveTab(keep).source, PriceSource::TabName);
}

// #295: a price set on a tab in Acquisition stays in memory, and in force,
// whatever tab list a snapshot carries: no snapshot's list is a list of the
// account's tabs. Nothing about it is reported as changed.
void BuyoutManagerTest::snapshotWithoutATabKeepsItsManualPrice()
{
    PricingFixture fixture;
    auto &manager = *fixture.buyouts.manager;
    const ItemLocation listed = makeTestStashLocation("stash-listed", "Listed", 0);
    const ItemLocation unlisted = makeTestStashLocation("stash-unlisted", "Unlisted", 1);
    QVERIFY(manager.setTab(listed, makeChaosBuyout(1.0)));
    QVERIFY(manager.setTab(unlisted, makeChaosBuyout(2.0)));

    std::set<QString> reportedTabs;
    QObject::connect(&manager,
                     &BuyoutManager::buyoutsChanged,
                     &manager,
                     [&](const BuyoutChangeSet &c) {
                         reportedTabs.insert(c.tab_ids.begin(), c.tab_ids.end());
                     });
    fixture.items.onItemsRefreshed({}, {listed}, false);
    fixture.items.onItemsRefreshed({}, {}, true);

    QCOMPARE(manager.getTab(unlisted).value, 2.0);
    QCOMPARE(manager.effectiveTab(unlisted).source, PriceSource::ManualTab);
    QCOMPARE(manager.getTab(listed).value, 1.0);
    QVERIFY(!reportedTabs.contains("stash-unlisted"));
}

// #251: deleting an item's in-game note clears the price it set — no
// locked, game-set price is left behind. Since #293 the note's price is
// never stored at all; it goes with the note.
void BuyoutManagerTest::removedNoteClearsGamePriceOnSnapshot()
{
    PricingFixture fixture;
    const ItemLocation tab = makeTestStashLocation("stash-251a", "Dump", 0);

    const auto priced = makeNotedItem("item-251a", tab, "~b/o 5 chaos");
    fixture.items.onItemsRefreshed({priced}, {tab}, false);
    QVERIFY(fixture.buyouts.manager->effective(*priced).buyout.isGameSet());
    QCOMPARE(fixture.buyouts.manager->effective(*priced).buyout.value, 5.0);

    const auto unnoted = makeNotedItem("item-251a", tab);
    fixture.items.onItemsRefreshed({unnoted}, {tab}, false);

    QVERIFY(fixture.buyouts.manager->effective(*unnoted).buyout.isNull());
    QVERIFY(!fixture.buyouts.repo->loadItemBuyouts().value().contains("item-251a"));
}

// #251: the per-tab delta path applies the same rule as the snapshot.
void BuyoutManagerTest::removedNoteClearsGamePriceOnDelta()
{
    PricingFixture fixture;
    const ItemLocation tab = makeTestStashLocation("stash-251b", "Dump", 0);

    const auto priced = makeNotedItem("item-251b", tab, "~b/o 5 chaos");
    fixture.items.onItemsRefreshed({priced}, {tab}, false);
    QVERIFY(fixture.buyouts.manager->effective(*priced).buyout.isGameSet());

    const auto unnoted = makeNotedItem("item-251b", tab);
    fixture.items.onTabRefreshed(tab, {unnoted});

    QVERIFY(fixture.buyouts.manager->effective(*unnoted).buyout.isNull());
    QVERIFY(!fixture.buyouts.repo->loadItemBuyouts().value().contains("item-251b"));
}

// #251: renaming a tab away from a price clears the tab's game-set price,
// and its items go back to inherit (nothing to inherit from).
void BuyoutManagerTest::renamedTabClearsGameTabPrice()
{
    PricingFixture fixture;
    const ItemLocation priced_tab = makeTestStashLocation("stash-251c", "~price 5 chaos", 0);
    const auto item = makeNotedItem("item-251c", priced_tab);
    fixture.items.onItemsRefreshed({item}, {priced_tab}, false);
    QVERIFY(fixture.buyouts.manager->effectiveTab(priced_tab).isGameSet());
    QVERIFY(fixture.buyouts.manager->effective(*item).buyout.isActive());

    const ItemLocation renamed_tab = makeTestStashLocation("stash-251c", "Dump", 0);
    const auto moved = makeNotedItem("item-251c", renamed_tab);
    fixture.items.onItemsRefreshed({moved}, {renamed_tab}, false);

    QVERIFY(fixture.buyouts.manager->effectiveTab(renamed_tab).buyout.isNull());
    QVERIFY(fixture.buyouts.manager->effective(*moved).buyout.isNull());
    QVERIFY(!fixture.buyouts.repo->loadLocationBuyouts().value().contains("stash-251c"));
    QVERIFY(!fixture.buyouts.repo->loadItemBuyouts().value().contains("item-251c"));
}

// #251/#273: a note that names a currency the parser does not know yields
// no active price, so it clears an existing game price instead of storing
// an invalid, locked one — on both paths.
void BuyoutManagerTest::unknownCurrencyClearsGamePrice()
{
    PricingFixture fixture;
    const ItemLocation tab = makeTestStashLocation("stash-251d", "Dump", 0);

    const auto first = makeNotedItem("item-251d", tab, "~b/o 5 chaos");
    const auto second = makeNotedItem("item-251e", tab, "~b/o 3 chaos");
    fixture.items.onItemsRefreshed({first, second}, {tab}, false);
    QVERIFY(fixture.buyouts.manager->effective(*first).buyout.isGameSet());
    QVERIFY(fixture.buyouts.manager->effective(*second).buyout.isGameSet());

    // A word in no currency table, typed by hand.
    const auto first_unknown = makeNotedItem("item-251d", tab, "~b/o 5 tablespoons");
    const auto second_unknown = makeNotedItem("item-251e", tab, "~b/o 3 tablespoons");

    // Delta path first, for the first item only.
    fixture.items.onTabRefreshed(tab, {first_unknown, second});
    QVERIFY(fixture.buyouts.manager->effective(*first_unknown).buyout.isNull());
    QVERIFY(fixture.buyouts.manager->effective(*second).buyout.isGameSet());

    // Then the snapshot path for the second.
    fixture.items.onItemsRefreshed({first_unknown, second_unknown}, {tab}, false);
    QVERIFY(fixture.buyouts.manager->effective(*second_unknown).buyout.isNull());
    QVERIFY(fixture.buyouts.repo->loadItemBuyouts().value().empty());
}

// The rule never touches a price the user set by hand.
void BuyoutManagerTest::manualPriceWithEmptyNoteIsUntouched()
{
    PricingFixture fixture;
    const ItemLocation tab = makeTestStashLocation("stash-251f", "~price 2 chaos", 0);
    const auto item = makeNotedItem("item-251f", tab);
    fixture.items.onItemsRefreshed({item}, {tab}, false);

    const Buyout manual = makeChaosBuyout(9.0);
    fixture.buyouts.manager->set(*item, manual);

    fixture.items.onItemsRefreshed({item}, {tab}, false);
    fixture.items.onTabRefreshed(tab, {item});
    const ItemLocation renamed = makeTestStashLocation("stash-251f", "Dump", 0);
    const auto moved = makeNotedItem("item-251f", renamed);
    fixture.items.onItemsRefreshed({moved}, {renamed}, false);

    QCOMPARE(fixture.buyouts.manager->get(*moved), manual);
    QCOMPARE(fixture.buyouts.manager->get(*moved).source, Buyout::BUYOUT_SOURCE_MANUAL);
    QVERIFY(fixture.buyouts.repo->loadItemBuyouts().value().contains("item-251f"));
}

// An item showing a game-set tab price carries the game source too, and
// nothing is written for it on a refresh (the F52 class of churn): since
// #293 no row is stored for it at all.
void BuyoutManagerTest::inheritedGameTabPriceIsNotRewritten()
{
    PricingFixture fixture;
    const ItemLocation tab = makeTestStashLocation("stash-251g", "~price 5 chaos", 0);
    const auto item = makeNotedItem("item-251g", tab);
    fixture.items.onItemsRefreshed({item}, {tab}, false);
    QVERIFY(fixture.buyouts.manager->effective(*item).buyout.inherited);

    // Rows written through the fixture's connection, counted by SQLite.
    const auto total_changes = [&fixture] {
        QSqlQuery q(*fixture.buyouts.db);
        return q.exec("SELECT total_changes()") && q.next() ? q.value(0).toLongLong() : -1;
    };
    const qint64 changes_before = total_changes();
    int changes = 0;
    QObject::connect(fixture.buyouts.manager.get(),
                     &BuyoutManager::buyoutsChanged,
                     fixture.buyouts.manager.get(),
                     [&changes](const BuyoutChangeSet &) { ++changes; });
    fixture.items.onItemsRefreshed({item}, {tab}, false);
    fixture.items.onTabRefreshed(tab, {item});

    QCOMPARE(total_changes(), changes_before);
    QCOMPARE(changes, 0);
    QVERIFY(fixture.buyouts.manager->effective(*item).buyout.isActive());
}

// The per-league data file is the one the legacy importer reads, and the
// importer accepts only db_version 4 or 5. Pricing a snapshot must leave
// that key alone (#290).
void BuyoutManagerTest::snapshotWritesNoDbVersion()
{
    PricingFixture fixture;
    const ItemLocation tab = makeTestStashLocation("stash-290", "Dump", 0);
    const auto item
        = makeNotedItem("4d3a9f0c2b8e7d6a5f4e3d2c1b0a99887766554433221100ffeeddccbbaa9988",
                        tab,
                        "~b/o 5 chaos");
    QVERIFY(fixture.buyouts.data->get("db_version").isEmpty());

    fixture.items.onItemsRefreshed({item}, {tab}, false);

    QCOMPARE(fixture.buyouts.manager->effective(*item).buyout.value, 5.0);
    QCOMPARE(fixture.buyouts.data->get("db_version"), QString());
}

// #257: a failed item read leaves the manager without the user's item
// prices, so every item looks like "inherit". A refresh must not then
// propagate the tab's price over the manual row it could not see. The
// rows are seeded behind the manager's back and the reload runs with the
// item table hidden, which is the state a failed read at start-up leaves.
// No note on the item and no price in the tab's name, so only the
// propagation pass could touch the row.
void BuyoutManagerTest::failedItemReadKeepsManualRowThroughRefresh()
{
    PricingFixture fixture;
    const ItemLocation tab = makeTestStashLocation("stash-257", "Dump", 0);
    const auto item = makeNotedItem("item-257", tab);

    const Buyout manual = makeChaosBuyout(9.0);
    QVERIFY(fixture.buyouts.repo->saveItemBuyout(manual, item->id(), tab.id(), tab.type()));
    QVERIFY(fixture.buyouts.repo->saveLocationBuyout(makeChaosBuyout(4.0), tab.id(), tab.type()));

    QSqlQuery q(*fixture.buyouts.db);
    QVERIFY(q.exec("ALTER TABLE item_buyouts RENAME TO item_buyouts_hidden"));
    fixture.buyouts.manager->reloadBuyouts();
    QVERIFY(q.exec("ALTER TABLE item_buyouts_hidden RENAME TO item_buyouts"));
    QVERIFY(!fixture.buyouts.manager->buyoutsLoaded());
    QVERIFY(fixture.buyouts.manager->getTab(tab).isActive());

    fixture.items.onItemsRefreshed({item}, {tab}, false);

    const auto rows = fixture.buyouts.repo->loadItemBuyouts();
    QVERIFY(rows);
    QVERIFY(rows->contains("item-257"));
    QCOMPARE(rows->at("item-257").value, 9.0);
    QVERIFY(!rows->at("item-257").inherited);
}

// #148: a tab named with a price but holding no loaded items (empty, or not
// fetched yet) is still locked, so the refresh keeps its price current.
void BuyoutManagerTest::gamePricedEmptyTabIsLocked()
{
    PricingFixture fixture;
    const ItemLocation tab = makeTestStashLocation("stash-148a", "~price 5 chaos", 0);

    fixture.items.onItemsRefreshed({}, {tab}, false);

    QVERIFY(fixture.buyouts.manager->effectiveTab(tab).isGameSet());
    QVERIFY(fixture.buyouts.manager->getRefreshLocked(tab));
    QVERIFY(fixture.buyouts.manager->getRefreshChecked(tab));
}

// #148: the same for a price set on the tab by hand.
void BuyoutManagerTest::manuallyPricedEmptyTabIsLocked()
{
    PricingFixture fixture;
    const ItemLocation tab = makeTestStashLocation("stash-148b", "Dump", 0);
    QVERIFY(fixture.buyouts.manager->setTab(tab, makeChaosBuyout(5.0)));
    fixture.buyouts.manager->setRefreshChecked(tab, false);

    fixture.items.onItemsRefreshed({}, {tab}, false);

    QVERIFY(fixture.buyouts.manager->getRefreshLocked(tab));
    QVERIFY(fixture.buyouts.manager->getRefreshChecked(tab));
}

// #148: a remove-only tab's items can be posted, so a priced remove-only
// tab is refresh-locked like any other: from the tab list, from its loaded
// items, and from a refreshed tab's items before the final pass.
void BuyoutManagerTest::removeOnlyPricedTabIsLocked()
{
    PricingFixture fixture;
    const ItemLocation tab = makeTestStashLocation("stash-148c", "~price 20 chaos (Remove-only)", 0);
    QVERIFY(tab.removeonly());
    const auto item = makeNotedItem("item-148c", tab);

    // Priced by its name, empty or not yet fetched.
    fixture.items.onItemsRefreshed({}, {tab}, false);
    QVERIFY(fixture.buyouts.manager->getRefreshLocked(tab));

    fixture.items.onItemsRefreshed({item}, {tab}, false);
    QVERIFY(fixture.buyouts.manager->effective(*item).buyout.isActive());
    QVERIFY(fixture.buyouts.manager->getRefreshLocked(tab));

    // An item priced by its note in an unpriced remove-only tab.
    const ItemLocation plain = makeTestStashLocation("stash-148e", "Dump (Remove-only)", 1);
    QVERIFY(plain.removeonly());
    const auto noted = makeNotedItem("item-148e", plain, "~b/o 3 chaos");
    fixture.items.onItemsRefreshed({}, {tab, plain}, false);
    QVERIFY(!fixture.buyouts.manager->getRefreshLocked(plain));
    fixture.items.onTabRefreshed(plain, {noted});
    QVERIFY(fixture.buyouts.manager->getRefreshLocked(plain));
    fixture.items.onItemsRefreshed({noted}, {tab, plain}, false);
    QVERIFY(fixture.buyouts.manager->getRefreshLocked(plain));
}

// A folder can be named with a price in game, which lists nothing at that
// price (trade-ground-truth T30), and holds no items to refresh.
void BuyoutManagerTest::priceNamedFolderStaysUnlocked()
{
    PricingFixture fixture;
    poe::StashTab stash;
    stash.id = "folder-148d";
    stash.name = "~price 3333 chaos";
    stash.type = "Folder";
    stash.index = 0;
    const ItemLocation folder(stash);
    QVERIFY(folder.isFolder());

    fixture.items.onItemsRefreshed({}, {folder}, false);

    QVERIFY(!fixture.buyouts.manager->getRefreshLocked(folder));
}

// #295: a stored check state that is present but cannot be parsed is
// replaced, as before #295.
void BuyoutManagerTest::unparseableRefreshChecksAreReplaced()
{
    BuyoutManagerFixture fixture;
    const QString stored = R"({"stash-295c": "no"})";
    QVERIFY(fixture.data->set("refresh_checked_state", stored));
    {
        const auto settings = fixture.openSettings();
        BuyoutManager manager(*settings, *fixture.repo);
        QVERIFY(manager.setRefreshChecked(makeTestStashLocation("stash-295d", "D", 0), false));
        manager.save();
    }
    QCOMPARE(fixture.data->get("refresh_checked_state"), QString(R"({"stash-295d":false})"));
}

// #458: a save whose write failed was taken for done, so the check-box
// change was not saved by a later save() either, and was lost at exit.
void BuyoutManagerTest::failedSaveOfRefreshChecksIsRetried()
{
    BuyoutManagerFixture fixture;
    const ItemLocation unchecked = makeTestStashLocation("stash-458a", "Unchecked", 0);
    QVERIFY(fixture.manager->setRefreshChecked(unchecked, false));

    // A second connection blocks writes to the table for one save.
    const QString connection = "refresh-checks-458";
    {
        QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", connection);
        db.setDatabaseName(fixture.settingsPath());
        QVERIFY(db.open());
    }
    const auto exec = [&](const char *sql) {
        QSqlQuery q(QSqlDatabase::database(connection));
        QVERIFY2(q.exec(sql), qPrintable(q.lastError().text()));
    };
    exec("CREATE TRIGGER block_data BEFORE INSERT ON league_settings "
         "BEGIN SELECT RAISE(FAIL, 'test: write blocked'); END");
    fixture.manager->save();
    QCOMPARE(fixture.data->get("refresh_checked_state"), QString());
    exec("DROP TRIGGER block_data");
    QSqlDatabase::database(connection).close();
    QSqlDatabase::removeDatabase(connection);

    fixture.manager->save();
    QVERIFY(fixture.data->get("refresh_checked_state").contains("stash-458a"));
}

// #148, #295: a tab locked or unlocked for refresh changes its checkbox,
// so each change of the locks is reported: the final pass's whole set as
// its difference from the old one, the delta pass's additions as the tabs
// newly locked. A set that changes nothing reports nothing.
// An imported price is the user's own. One marked inherited would be
// written, shown, and then left out by the next read of the stored prices,
// which takes only authored rows.
void BuyoutManagerTest::importedPricesSurviveAReload()
{
    BuyoutManagerFixture fixture;
    BuyoutManager &manager = *fixture.manager;
    QVERIFY(manager.buyoutsLoaded());

    Buyout price = makeChaosBuyout(7.0);
    price.source = Buyout::BUYOUT_SOURCE_MANUAL;
    price.inherited = true;
    const ItemLocation tab = makeTestStashLocation("stash00001");
    const Item item = makeTestItem("item-1");

    const BuyoutImportResult result = manager.importBuyouts(
        {ItemBuyoutWrite{.buyout = price, .item_id = item.id(), .location_id = tab.id()}},
        {LocationBuyoutWrite{.buyout = price, .location_id = tab.id()}});
    QCOMPARE(result.status, BuyoutImportResult::Status::Imported);

    const Buyout item_before = manager.get(item);
    const Buyout tab_before = manager.getTab(tab);
    QVERIFY(!item_before.inherited);
    QVERIFY(!tab_before.inherited);
    QCOMPARE(item_before.value, 7.0);

    manager.reloadBuyouts();
    QVERIFY(manager.buyoutsLoaded());
    QCOMPARE(manager.get(item), item_before);
    QCOMPARE(manager.getTab(tab), tab_before);
}

void BuyoutManagerTest::refreshLockChangesAreReportedWithTheBatch()
{
    BuyoutManagerFixture fixture;
    BuyoutManager &manager = *fixture.manager;
    std::vector<BuyoutChangeSet> batches;
    QObject::connect(&manager,
                     &BuyoutManager::buyoutsChanged,
                     &manager,
                     [&batches](const BuyoutChangeSet &changes) { batches.push_back(changes); });

    manager.addRefreshLocks({"kept", "dropped"});
    manager.addRefreshLocks({"kept"});
    QCOMPARE(batches.size(), std::size_t(1));
    QCOMPARE(batches.front().refresh_lock_ids, (std::set<QString>{"kept", "dropped"}));
    QVERIFY(!batches.front().pricesChanged());

    batches.clear();
    manager.setRefreshLocks({"kept", "added"});
    QCOMPARE(batches.size(), std::size_t(1));
    QCOMPARE(batches.front().refresh_lock_ids, (std::set<QString>{"dropped", "added"}));
    QVERIFY(manager.getRefreshLocked(makeTestStashLocation("added", "Added", 0)));
    QVERIFY(!manager.getRefreshLocked(makeTestStashLocation("dropped", "Dropped", 1)));

    batches.clear();
    manager.setRefreshLocks({"kept", "added"});
    QVERIFY(batches.empty());

    // Inside a caller's batch the change rides that batch's one emission.
    {
        const BuyoutBatch batch(manager);
        manager.setRefreshLocks({});
        manager.addRefreshLocks({"kept"});
        QVERIFY(batches.empty());
    }
    QCOMPARE(batches.size(), std::size_t(1));
    QCOMPARE(batches.front().refresh_lock_ids, (std::set<QString>{"kept", "added"}));
}

// #295: what a check-box change stores is what the release before
// LeagueSettings stored, byte for byte.
void BuyoutManagerTest::storedRefreshChecksAreUnchanged()
{
    BuyoutManagerFixture fixture;
    QVERIFY(fixture.manager->setRefreshChecked(makeTestStashLocation("stash-bytes", "A", 0), false));
    fixture.manager->save();
    QCOMPARE(dumpStoredSettings(fixture.settingsPath(), fixture.identity),
             QStringList{R"(refresh_checked_state='{"stash-bytes":false}')"});
}

ACQ_TEST_GUILESS_MAIN(BuyoutManagerTest)

#include "tst_buyoutmanager.moc"
