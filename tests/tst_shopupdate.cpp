// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include <QTest>

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include "buyout.h"
#include "itemlocation.h"
#include "poe/types/character.h"
#include "shoprender.h"
#include "shopupdate.h"
#include "testfixtures.h"
#include "testsuite.h"

// #521: what a post listed, how two posts differ, and how an update is said.
class ShopUpdateTest : public QObject
{
    Q_OBJECT

private slots:
    void itemsAreNamedByTabOrCharacter();
    void postListsTheItemsOfThePostedPages();
    void postOfATemplateWithoutItemsListsNone();

    void addedRemovedAndRepricedAreFound();
    void unchangedPostHasNoChanges();
    void movedItemIsNotAChange();
    void changesAreOrderedByLocation();

    void storedPostIsReadBackEqual();
    void nothingStoredIsNoPost();
    void unreadableStoredPostIsSaidSo_data();
    void unreadableStoredPostIsSaidSo();
    void largeShopWeighs();

    void postedUpdateIsSaidAgainstTheLastPost();
    void firstPostIsSaidToHaveNothingToCompare();
    void postAfterAnUnreadableRecordSaysSo();
    void unchangedUpdateIsSaid();
    void refusedAndFailedUpdatesAreSaid();
    void unconfirmedThreadIsSaidToBeUnknown();
    void postWithoutATimeIsSaidSo();
    void inferredLastPostIsSaidAsSuch();
    void leftOutItemsAreCounted();
    void changeLinesNameItemPriceAndLocation();
};

namespace {

    PostedItem posted(const QString &id,
                      const QString &name,
                      const QString &price,
                      const QString &location = R"(tab "Sale")")
    {
        return {id, name, price, location};
    }

    ShopPost post(std::vector<PostedItem> items, qint64 at = 1000)
    {
        std::sort(items.begin(), items.end(), [](const PostedItem &a, const PostedItem &b) {
            return a.id < b.id;
        });
        return {at, std::move(items)};
    }

    QStringList names(const std::vector<PostedItem> &items)
    {
        QStringList out;
        for (const auto &item : items) {
            out << item.name;
        }
        return out;
    }

    ShopRenderItem renderItem(const QString &id,
                              const QString &name,
                              const ItemLocation &location,
                              double chaos)
    {
        return {name, location, makePostablePrice(makeChaosBuyout(chaos)), id};
    }

    ShopUpdate postedUpdate(ShopUpdate::Trigger trigger, qsizetype listed, qsizetype threads)
    {
        ShopUpdate update;
        update.trigger = trigger;
        update.outcome = ShopUpdate::Outcome::Posted;
        update.listed = listed;
        update.threads = threads;
        update.threads_total = threads;
        return update;
    }

} // namespace

void ShopUpdateTest::itemsAreNamedByTabOrCharacter()
{
    QCOMPARE(postedLocation(makeTestStashLocation("stash00001", "Sale 3", 2)),
             QString(R"(tab "Sale 3")"));
    poe::Character character;
    character.id = "character-0001";
    character.name = "I_Exist";
    QCOMPARE(postedLocation(ItemLocation(character)), QString(R"(character "I_Exist")"));
}

// The items on the pages that reach a thread, and none on a page beyond the
// threads, ordered by id.
void ShopUpdateTest::postListsTheItemsOfThePostedPages()
{
    const ItemLocation tab = makeTestStashLocation("stash00001", "Sale", 0);
    RenderedShop rendered;
    rendered.pages = {"page 1", "page 2"};
    rendered.listed = {{renderItem("b", "Second", tab, 2), 0},
                       {renderItem("a", "First", tab, 1), 0},
                       {renderItem("c", "Third", tab, 3), 1}};

    const ShopPost one_thread = postOfRenderedShop(rendered, 1, 77);
    QCOMPARE(one_thread.posted_at, 77);
    QCOMPARE(one_thread.items,
             (std::vector<PostedItem>{posted("a", "First", "b/o 1 chaos"),
                                      posted("b", "Second", "b/o 2 chaos")}));
    QCOMPARE(postOfRenderedShop(rendered, 2, 77).items.size(), size_t(3));
}

// A template without "[items]" lists nothing: the renderer lists no item,
// so neither does the post.
void ShopUpdateTest::postOfATemplateWithoutItemsListsNone()
{
    const ItemLocation tab = makeTestStashLocation("stash00001", "Sale", 0);
    ShopRenderInput input;
    input.shop_template = "Nothing here";
    input.realm = "pc";
    input.league = "Standard";
    input.items = {renderItem("a", "First", tab, 1)};
    input.tab_index = {{"stash00001", 0}};
    const RenderedShop rendered = renderShop(input);
    QCOMPARE(rendered.pages, QStringList{"Nothing here"});
    QVERIFY(rendered.listed.empty());

    input.shop_template = "[items]";
    const RenderedShop with_items = renderShop(input);
    QCOMPARE(with_items.listed.size(), size_t(1));
    QCOMPARE(postOfRenderedShop(with_items, 1, 0).items,
             std::vector<PostedItem>{posted("a", "First", "b/o 1 chaos")});
}

void ShopUpdateTest::addedRemovedAndRepricedAreFound()
{
    const ShopPost before = post({posted("1", "Kept", "b/o 1 chaos"),
                                  posted("2", "Sold", "b/o 2 chaos"),
                                  posted("3", "Cheaper", "b/o 9 chaos")});
    const ShopPost after = post({posted("1", "Kept", "b/o 1 chaos"),
                                 posted("3", "Cheaper", "b/o 5 chaos"),
                                 posted("4", "New", "b/o 4 chaos")});
    const ShopPostChanges changes = compareShopPosts(before, after);
    QCOMPARE(names(changes.added), QStringList{"New"});
    QCOMPARE(names(changes.removed), QStringList{"Sold"});
    QCOMPARE(changes.removed.front().price, QString("b/o 2 chaos"));
    QCOMPARE(changes.repriced.size(), size_t(1));
    QCOMPARE(changes.repriced.front().before.price, QString("b/o 9 chaos"));
    QCOMPARE(changes.repriced.front().after.price, QString("b/o 5 chaos"));
}

void ShopUpdateTest::unchangedPostHasNoChanges()
{
    const ShopPost same = post({posted("1", "Kept", "b/o 1 chaos")});
    const ShopPostChanges changes = compareShopPosts(same, same);
    QVERIFY(changes.added.empty());
    QVERIFY(changes.removed.empty());
    QVERIFY(changes.repriced.empty());
}

// The shop offers the same item at the same price: a move is not a change.
void ShopUpdateTest::movedItemIsNotAChange()
{
    const ShopPostChanges changes
        = compareShopPosts(post({posted("1", "Moved", "b/o 1 chaos", R"(tab "A")")}),
                           post({posted("1", "Moved", "b/o 1 chaos", R"(tab "B")")}));
    QVERIFY(changes.added.empty());
    QVERIFY(changes.removed.empty());
    QVERIFY(changes.repriced.empty());
}

// What one tab lost reads as one run, whatever the ids.
void ShopUpdateTest::changesAreOrderedByLocation()
{
    const ShopPost before = post({posted("1", "Zeta", "b/o 1 chaos", R"(tab "B")"),
                                  posted("2", "Alpha", "b/o 1 chaos", R"(tab "C")"),
                                  posted("3", "Beta", "b/o 1 chaos", R"(tab "B")"),
                                  posted("4", "Gamma", "b/o 1 chaos", R"(tab "A")")});
    QCOMPARE(names(compareShopPosts(before, post({})).removed),
             (QStringList{"Gamma", "Beta", "Zeta", "Alpha"}));
}

void ShopUpdateTest::storedPostIsReadBackEqual()
{
    const ShopPost written = post({posted("1", "Kept \"quoted\" ñ", "b/o 1 chaos", R"(tab "A")"),
                                   posted("2", "Other", "~price 2.5 divine", R"(character "Me")"),
                                   posted("3", "Third", "no price", R"(tab "A")")},
                                  1764300000);
    const QString stored = writeShopPost(written);
    QVERIFY(!stored.isEmpty());
    const RememberedShopPost read = readShopPost(stored);
    QVERIFY(std::holds_alternative<ShopPost>(read));
    QCOMPARE(std::get<ShopPost>(read), written);
    // Its version is inside the value.
    QCOMPARE(QJsonDocument::fromJson(stored.toUtf8()).object().value("version").toInt(), 1);
    // An empty post is a post, not none.
    QVERIFY(std::holds_alternative<ShopPost>(readShopPost(writeShopPost(post({}, 5)))));
}

void ShopUpdateTest::nothingStoredIsNoPost()
{
    QVERIFY(std::holds_alternative<NoShopPost>(readShopPost(QString())));
    QCOMPARE(describeEarlierPost(readShopPost(QString())).kind, EarlierPost::Kind::None);
}

void ShopUpdateTest::unreadableStoredPostIsSaidSo_data()
{
    QTest::addColumn<QString>("stored");
    QTest::newRow("not json") << "garbage";
    QTest::newRow("not an object") << "[1,2]";
    QTest::newRow("another version") << R"({"version":2,"posted_at":1,"tabs":[]})";
    QTest::newRow("no version") << R"({"posted_at":1,"tabs":[]})";
    QTest::newRow("time not whole seconds") << R"({"version":1,"posted_at":1.5,"tabs":[]})";
    QTest::newRow("time out of range") << R"({"version":1,"posted_at":1e100,"tabs":[]})";
    QTest::newRow("tabs not a list") << R"({"version":1,"posted_at":1,"tabs":{}})";
    QTest::newRow("item not a triple")
        << R"({"version":1,"posted_at":1,"tabs":[{"location":"tab \"A\"","items":[["id","name"]]}]})";
    QTest::newRow("item without id")
        << R"({"version":1,"posted_at":1,"tabs":[{"location":"tab \"A\"","items":[["","n","p"]]}]})";
}

void ShopUpdateTest::unreadableStoredPostIsSaidSo()
{
    QFETCH(QString, stored);
    const RememberedShopPost read = readShopPost(stored);
    QVERIFY(std::holds_alternative<UnreadableShopPost>(read));
    QCOMPARE(describeEarlierPost(read).kind, EarlierPost::Kind::Unreadable);
}

// What a large shop's remembered post weighs: 3000 items, with the 64
// character ids the API gives, names of the usual length, across 30 tabs.
void ShopUpdateTest::largeShopWeighs()
{
    std::vector<PostedItem> items;
    for (int i = 0; i < 3000; ++i) {
        items.push_back(posted(QString("%1").arg(i, 64, 16, QChar('0')),
                               QString("Item Name %1 Of A Typical Length").arg(i),
                               QString("b/o %1 chaos").arg(i % 200),
                               QString(R"(tab "Sale tab %1")").arg(i % 30)));
    }
    const QString stored = writeShopPost(post(items));
    const qsizetype bytes = stored.toUtf8().size();
    qInfo("a remembered post of 3000 items is %lld bytes", static_cast<long long>(bytes));
    QVERIFY(bytes < 400 * 1000);
    QCOMPARE(std::get<ShopPost>(readShopPost(stored)).items.size(), size_t(3000));
}

void ShopUpdateTest::postedUpdateIsSaidAgainstTheLastPost()
{
    ShopUpdate update = postedUpdate(ShopUpdate::Trigger::Automatic, 154, 3);
    update.earlier = {EarlierPost::Kind::Known, 1000, 212};
    update.changes.added = {posted("1", "A", "b/o 1 chaos"),
                            posted("2", "B", "b/o 1 chaos"),
                            posted("3", "C", "b/o 1 chaos")};
    update.changes.removed = {posted("4", "D", "b/o 1 chaos")};
    update.changes.repriced = {{posted("5", "E", "b/o 1 chaos"), posted("5", "E", "b/o 2 chaos")}};
    QCOMPARE(shopUpdateSummary(update),
             QString("Shop update (automatic): 154 items posted to 3 threads; 3 added, 1 removed, "
                     "1 repriced since the last post (212 items)."));

    ShopUpdate one = postedUpdate(ShopUpdate::Trigger::ByHand, 1, 1);
    one.earlier = {EarlierPost::Kind::Known, 1000, 1};
    QCOMPARE(shopUpdateSummary(one),
             QString("Shop update (by hand): 1 item posted to 1 thread; 0 added, 0 removed, 0 "
                     "repriced since the last post (1 item)."));
}

void ShopUpdateTest::firstPostIsSaidToHaveNothingToCompare()
{
    ShopUpdate update = postedUpdate(ShopUpdate::Trigger::ByHand, 2, 1);
    update.earlier = {EarlierPost::Kind::None, 0, 0};
    QCOMPARE(shopUpdateSummary(update),
             QString("Shop update (by hand): 2 items posted to 1 thread; no earlier post "
                     "recorded to compare with."));
}

void ShopUpdateTest::postAfterAnUnreadableRecordSaysSo()
{
    ShopUpdate update = postedUpdate(ShopUpdate::Trigger::Automatic, 2, 1);
    update.earlier = {EarlierPost::Kind::Unreadable, 0, 0};
    QCOMPARE(shopUpdateSummary(update),
             QString("Shop update (automatic): 2 items posted to 1 thread; the record of the "
                     "earlier post could not be read, so there is nothing to compare with."));
}

void ShopUpdateTest::unchangedUpdateIsSaid()
{
    ShopUpdate update;
    update.trigger = ShopUpdate::Trigger::Automatic;
    update.outcome = ShopUpdate::Outcome::Unchanged;
    update.listed = 154;
    update.threads_total = 3;
    update.earlier = {EarlierPost::Kind::Known, 1000, 154};
    QCOMPARE(shopUpdateSummary(update),
             QString("Shop update (automatic): nothing posted, the shop is unchanged since the "
                     "last post (154 items)."));
}

void ShopUpdateTest::refusedAndFailedUpdatesAreSaid()
{
    ShopUpdate refused;
    refused.trigger = ShopUpdate::Trigger::Automatic;
    refused.outcome = ShopUpdate::Outcome::Refused;
    refused.reason = "no forum threads are set";
    QCOMPARE(shopUpdateSummary(refused),
             QString("Shop update (automatic) refused: no forum threads are set. Nothing was "
                     "posted."));

    ShopUpdate failed;
    failed.trigger = ShopUpdate::Trigger::ByHand;
    failed.outcome = ShopUpdate::Outcome::Failed;
    failed.reason = "The forum refused the post (HTTP 500).\n\nTry again.";
    failed.threads = 0;
    failed.threads_total = 2;
    QCOMPARE(shopUpdateSummary(failed),
             QString("Shop update (by hand) failed: The forum refused the post (HTTP 500). Try "
                     "again. No thread was updated; the last post recorded stays as it was."));
    failed.threads = 1;
    QCOMPARE(shopUpdateSummary(failed),
             QString("Shop update (by hand) failed: The forum refused the post (HTTP 500). Try "
                     "again. 1 of 2 threads was confirmed updated and the other was not; the "
                     "last post recorded stays as it was."));
}

// An unchanged shop with no remembered post: the threads hold the shop
// whose hash is the last post's, and the items now are taken as that post,
// with no time (#521 review).
void ShopUpdateTest::inferredLastPostIsSaidAsSuch()
{
    ShopUpdate update;
    update.trigger = ShopUpdate::Trigger::Automatic;
    update.outcome = ShopUpdate::Outcome::Unchanged;
    update.listed = 1;
    update.earlier = {EarlierPost::Kind::None, std::nullopt, 0};
    QCOMPARE(shopUpdateSummary(update),
             QString("Shop update (automatic): nothing posted, the shop matches the hash of the "
                     "last post; no record of that post's items was kept, so the 1 item listed "
                     "now is taken as the last post, posted at a time that is not known."));
    update.earlier.kind = EarlierPost::Kind::Unreadable;
    update.listed = 2;
    QCOMPARE(shopUpdateSummary(update),
             QString("Shop update (automatic): nothing posted, the shop matches the hash of the "
                     "last post; the record of that post's items could not be read, so the 2 "
                     "items listed now are taken as the last post, posted at a time that is not "
                     "known."));
}

// A post whose answer did not say whether it was saved is not counted as
// updated, nor said not to be (#521 review): the user is asked to update again
// later (#527).
void ShopUpdateTest::unconfirmedThreadIsSaidToBeUnknown()
{
    ShopUpdate failed;
    failed.trigger = ShopUpdate::Trigger::Automatic;
    failed.outcome = ShopUpdate::Outcome::Failed;
    failed.reason = "The forum did not answer (Operation canceled).";
    failed.threads = 0;
    failed.threads_total = 1;
    failed.unconfirmed_thread = "3445874";
    QCOMPARE(shopUpdateSummary(failed),
             QString("Shop update (automatic) failed: The forum did not answer (Operation "
                     "canceled). 0 of 1 thread was confirmed updated; the post to thread 3445874 "
                     "may have been saved, so update the shop again later; the last post recorded "
                     "stays as it was."));
    failed.threads = 2;
    failed.threads_total = 4;
    QCOMPARE(shopUpdateSummary(failed),
             QString("Shop update (automatic) failed: The forum did not answer (Operation "
                     "canceled). 2 of 4 threads were confirmed updated; the post to thread "
                     "3445874 may have been saved, so update the shop again later; the last post "
                     "recorded stays as it was."));
}

// A last post inferred from a matching hash has no posting time (#521
// review): it is stored without one, and said to be unknown.
void ShopUpdateTest::postWithoutATimeIsSaidSo()
{
    const ShopPost untimed{std::nullopt, {posted("1", "Kept", "b/o 1 chaos")}};
    const QString stored = writeShopPost(untimed);
    QVERIFY2(!stored.contains("posted_at"), qPrintable(stored));
    const RememberedShopPost read = readShopPost(stored);
    QVERIFY(std::holds_alternative<ShopPost>(read));
    QCOMPARE(std::get<ShopPost>(read), untimed);
    QCOMPARE(describeEarlierPost(read).posted_at, std::optional<qint64>());
    QVERIFY(std::holds_alternative<UnreadableShopPost>(
        readShopPost(R"({"version":1,"posted_at":"yesterday","tabs":[]})")));

    ShopUpdate update = postedUpdate(ShopUpdate::Trigger::Automatic, 1, 1);
    update.earlier = {EarlierPost::Kind::Known, std::nullopt, 1};
    QCOMPARE(shopUpdateSummary(update),
             QString("Shop update (automatic): 1 item posted to 1 thread; 0 added, 0 removed, 0 "
                     "repriced since the last post (1 item; when it was posted is not known)."));
    update.outcome = ShopUpdate::Outcome::Unchanged;
    QCOMPARE(shopUpdateSummary(update),
             QString("Shop update (automatic): nothing posted, the shop is unchanged since the "
                     "last post (1 item; when it was posted is not known)."));
}

void ShopUpdateTest::leftOutItemsAreCounted()
{
    ShopUpdate update = postedUpdate(ShopUpdate::Trigger::Automatic, 10, 1);
    update.earlier = {EarlierPost::Kind::None, 0, 0};
    update.left_out_unlinked = 2;
    update.left_out_two_tabs = 3;
    update.left_out_no_thread = 1;
    QCOMPARE(shopUpdateSummary(update),
             QString("Shop update (automatic): 10 items posted to 1 thread; no earlier post "
                     "recorded to compare with. 2 items were left out because their tab is not "
                     "in pathofexile.com's list of your tabs. 3 items were left out because they "
                     "are in more than one tab; the log names the tabs to refresh. 1 item was "
                     "left out because the shop needs more threads."));
}

void ShopUpdateTest::changeLinesNameItemPriceAndLocation()
{
    ShopUpdate update = postedUpdate(ShopUpdate::Trigger::Automatic, 1, 1);
    update.earlier = {EarlierPost::Kind::Known, 1000, 2};
    update.changes.added = {posted("1", "New Ring", "b/o 4 chaos", R"(character "Me")")};
    update.changes.removed = {posted("2", "Viper Suit", "b/o 7 chaos", R"(tab "Sale 3")")};
    update.changes.repriced = {{posted("3", "Cheap", "b/o 9 chaos", R"(tab "A")"),
                                posted("3", "Cheap", "b/o 5 chaos", R"(tab "A")")}};
    QCOMPARE(shopUpdateChangeLines(update),
             (QStringList{R"(added "New Ring", b/o 4 chaos, character "Me")",
                          R"(removed "Viper Suit", b/o 7 chaos, tab "Sale 3")",
                          R"(repriced "Cheap", b/o 9 chaos to b/o 5 chaos, tab "A")"}));
    QCOMPARE(postedItemLine(posted("1", "New Ring", "b/o 4 chaos", R"(character "Me")")),
             QString(R"(posted "New Ring", b/o 4 chaos, character "Me")"));
}

ACQ_TEST_GUILESS_MAIN(ShopUpdateTest)

#include "tst_shopupdate.moc"
