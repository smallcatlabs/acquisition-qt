// SPDX-License-Identifier: GPL-3.0-or-later

#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QTest>

#include <vector>

#include "cruciblerecords.h"
#include "item.h"
#include "itemlegacy/itemlegacy.h"
#include "itemlocation.h"
#include "poe/types/stashtab.h"
#include "testfixtures.h"
#include "testsuite.h"

// The kinds of legacy item an Item is of (#836): worked out once when it is
// built, each kind by a rule of its own, and none for an item outside a
// permanent league of Path of Exile 1.
class ItemLegacyTest : public QObject
{
    Q_OBJECT

private slots:
    void everyKindHasANameOfItsOwn();
    void aLeagueNamedWithTheStandingWordsAloneIsPermanent_data();
    void aLeagueNamedWithTheStandingWordsAloneIsPermanent();
    void anOrdinaryItemIsOfNoKind();
    void anItemWithACrucibleTreeIsCrucible();
    void aTreeWithNoNodeAllocatedIsEnough();
    void aScourgedItemIsScourged_data();
    void aScourgedItemIsScourged();
    void anItemCanBeOfTwoKinds();
    void onlyAnItemOfAPermanentLeagueHasKinds_data();
    void onlyAnItemOfAPermanentLeagueHasKinds();
    void anItemOfPathOfExile2HasNoKinds();
};

namespace {

    // A rare belt as the stash API sends one, in `league`, with `members`
    // after its own. No league at all when `league` is null.
    QByteArray belt(const QString &league, const QString &members = {})
    {
        return QString(R"json({
            "verified": false,
            "w": 2,
            "h": 1,
            "icon": "https://web.poecdn.com/image/test.png",
            %1
            "id": "0f1e2d3c4b5a69788796a5b4c3d2e1f00f1e2d3c4b5a69788796a5b4c3d2e1f0",
            "name": "Rune Clasp",
            "typeLine": "Leather Belt",
            "baseType": "Leather Belt",
            "rarity": "Rare",
            "identified": true,
            "ilvl": 84,
            "explicitMods": [{"description": "+12 to Intelligence"}],
            "frameType": 2,
            "x": 0,
            "y": 0%2
        })json")
            .arg(league.isNull() ? QString() : QString(R"("league": "%1",)").arg(league), members)
            .toUtf8();
    }

    Item build(const QByteArray &json, const ItemLocation &location = makeTestStashLocation())
    {
        return makeTestItem(json.constData(), location);
    }

    // `record` with its league replaced.
    QByteArray inLeague(const char *record, const QString &league)
    {
        QJsonObject item = QJsonDocument::fromJson(record).object();
        item.insert("league", league);
        return QJsonDocument(item).toJson();
    }

    std::vector<LegacyKind> kindsOf(const Item &item)
    {
        std::vector<LegacyKind> kinds;
        for (const ItemLegacy &entry : item.legacy()) {
            kinds.push_back(entry.kind);
        }
        return kinds;
    }

    const QString kScourged = R"json(,
        "scourgeMods": [
            "+1 to maximum number of Raised Zombies",
            "53% reduced Effect of Non-Damaging Ailments"
        ],
        "scourged": {"tier": 3},
        "corrupted": true)json";

} // namespace

void ItemLegacyTest::everyKindHasANameOfItsOwn()
{
    QSet<QString> names;
    for (const LegacyKind kind : LegacyKinds()) {
        QVERIFY(!LegacyKindName(kind).isEmpty());
        names.insert(LegacyKindName(kind));
    }
    QCOMPARE(names.size(), qsizetype(LegacyKinds().size()));
    QCOMPARE(LegacyKindName(LegacyKind::Crucible), "Crucible");
    QCOMPARE(LegacyKindName(LegacyKind::Scourged), "Scourged");
    QCOMPARE(LegacyKindName(LegacyKind::BaseImplicit), "Base implicit");
}

void ItemLegacyTest::aLeagueNamedWithTheStandingWordsAloneIsPermanent_data()
{
    QTest::addColumn<QString>("league");
    QTest::addColumn<bool>("permanent");
    // As the stash API names them in the repository's sample.
    QTest::newRow("Standard") << "Standard" << true;
    QTest::newRow("Hardcore") << "Hardcore" << true;
    QTest::newRow("Solo Self-Found") << "Solo Self-Found" << true;
    // The other spellings of the permanent leagues.
    QTest::newRow("Hardcore SSF") << "Hardcore SSF" << true;
    QTest::newRow("SSF Standard") << "SSF Standard" << true;
    QTest::newRow("SSF Hardcore") << "SSF Hardcore" << true;
    QTest::newRow("Ruthless") << "Ruthless" << true;
    QTest::newRow("Hardcore Ruthless") << "Hardcore Ruthless" << true;
    QTest::newRow("SSF Ruthless") << "SSF Ruthless" << true;
    QTest::newRow("Hardcore SSF Ruthless") << "Hardcore SSF Ruthless" << true;
    // A challenge league and its forms, an event, a private league.
    QTest::newRow("Covens") << "Covens" << false;
    QTest::newRow("Hardcore Covens") << "Hardcore Covens" << false;
    QTest::newRow("SSF Covens") << "SSF Covens" << false;
    QTest::newRow("Ruthless Covens") << "Ruthless Covens" << false;
    QTest::newRow("Conquerors of Wraeclast") << "Conquerors of Wraeclast" << false;
    QTest::newRow("a private league") << "Covens (PL12345)" << false;
    QTest::newRow("a private league of Standard") << "Standard (PL12345)" << false;
    QTest::newRow("no name") << "" << false;
    QTest::newRow("spaces") << "  " << false;
    QTest::newRow("another case") << "standard" << false;
}

void ItemLegacyTest::aLeagueNamedWithTheStandingWordsAloneIsPermanent()
{
    QFETCH(QString, league);
    QFETCH(bool, permanent);
    QCOMPARE(IsPermanentLeague(league), permanent);
}

void ItemLegacyTest::anOrdinaryItemIsOfNoKind()
{
    const Item item = build(belt("Standard"));
    QVERIFY(item.legacy().empty());
    for (const LegacyKind kind : LegacyKinds()) {
        QVERIFY(!item.IsLegacy(kind));
    }
}

// The five records are items of Standard, as the stash API sent them.
void ItemLegacyTest::anItemWithACrucibleTreeIsCrucible()
{
    for (const char *record :
         {kCrucibleMaul, kCrucibleWand, kCrucibleStaff, kCrucibleBow, kCrucibleAxe}) {
        const Item item = makeTestItem(record, makeTestStashLocation());
        QCOMPARE(item.legacy(),
                 (std::vector<ItemLegacy>{
                     {LegacyKind::Crucible, "has a crucible passive skill tree"}}));
        QVERIFY(item.IsLegacy(LegacyKind::Crucible));
        QVERIFY(!item.IsLegacy(LegacyKind::Scourged));
    }
}

// The tree is what cannot be made any more, not what was allocated in it.
void ItemLegacyTest::aTreeWithNoNodeAllocatedIsEnough()
{
    QJsonObject maul = QJsonDocument::fromJson(kCrucibleMaul).object();
    QJsonObject crucible = maul.value("crucible").toObject();
    QJsonObject nodes = crucible.value("nodes").toObject();
    int allocated = 0;
    for (const QString &key : nodes.keys()) {
        QJsonObject node = nodes.value(key).toObject();
        allocated += node.contains("allocated") ? 1 : 0;
        node.remove("allocated");
        nodes.insert(key, node);
    }
    QVERIFY(allocated > 0);
    crucible.insert("nodes", nodes);
    maul.insert("crucible", crucible);
    maul.remove("crucibleMods");

    const Item item = build(QJsonDocument(maul).toJson());
    QVERIFY(item.text_mods().at("crucibleMods").empty());
    QCOMPARE(kindsOf(item), std::vector{LegacyKind::Crucible});
}

void ItemLegacyTest::aScourgedItemIsScourged_data()
{
    QTest::addColumn<QString>("members");
    QTest::addColumn<QString>("reason");
    // Scourged gear has the tier and the mods the scourging gave it.
    QTest::newRow("tier and mods") << kScourged << "is scourged (tier 3)";
    // A scourged map has the tier alone.
    QTest::newRow("tier alone") << R"json(, "scourged": {"tier": 10})json"
                                << "is scourged (tier 10)";
    QTest::newRow("mods alone") << R"json(,
        "scourgeMods": ["+1 to maximum number of Raised Zombies"])json"
                                << "has a scourge mod";
}

void ItemLegacyTest::aScourgedItemIsScourged()
{
    QFETCH(QString, members);
    QFETCH(QString, reason);
    const Item item = build(belt("Standard", members));
    QCOMPARE(item.legacy(), (std::vector<ItemLegacy>{{LegacyKind::Scourged, reason}}));
    QVERIFY(item.IsLegacy(LegacyKind::Scourged));
    QVERIFY(!item.IsLegacy(LegacyKind::Crucible));
}

// In the order of LegacyKinds(), whatever the order of the item's members.
void ItemLegacyTest::anItemCanBeOfTwoKinds()
{
    QJsonObject maul = QJsonDocument::fromJson(kCrucibleMaul).object();
    maul.insert("scourged", QJsonObject{{"tier", 1}});
    const Item item = build(QJsonDocument(maul).toJson());
    QCOMPARE(kindsOf(item), (std::vector{LegacyKind::Crucible, LegacyKind::Scourged}));
}

void ItemLegacyTest::onlyAnItemOfAPermanentLeagueHasKinds_data()
{
    QTest::addColumn<QString>("league");
    QTest::addColumn<bool>("legacy");
    QTest::newRow("Standard") << "Standard" << true;
    QTest::newRow("Hardcore") << "Hardcore" << true;
    QTest::newRow("Solo Self-Found") << "Solo Self-Found" << true;
    QTest::newRow("a challenge league") << "Covens" << false;
    QTest::newRow("its hardcore form") << "Hardcore Covens" << false;
    // The API's `league` is optional.
    QTest::newRow("no league") << QString() << false;
}

void ItemLegacyTest::onlyAnItemOfAPermanentLeagueHasKinds()
{
    QFETCH(QString, league);
    QFETCH(bool, legacy);
    const Item scourged = build(belt(league, kScourged));
    QCOMPARE(!scourged.legacy().empty(), legacy);
    QCOMPARE(scourged.IsLegacy(LegacyKind::Scourged), legacy);
    if (!league.isNull()) {
        const Item crucible = build(inLeague(kCrucibleWand, league));
        QCOMPARE(crucible.IsLegacy(LegacyKind::Crucible), legacy);
    }
}

// Path of Exile 2 has a Standard league of its own, and no legacy kinds for
// now. The realm is the location's, as for everything that follows the game.
void ItemLegacyTest::anItemOfPathOfExile2HasNoKinds()
{
    poe::StashTab tab;
    tab.id = "stash00001";
    tab.name = "Test Tab";
    tab.type = "PremiumStash";
    const QByteArray json = belt("Standard", kScourged);
    QVERIFY(!build(json, ItemLocation(tab, "pc")).legacy().empty());
    QVERIFY(!build(json, ItemLocation(tab, "sony")).legacy().empty());
    QVERIFY(build(json, ItemLocation(tab, "poe2")).legacy().empty());
}

ACQ_TEST_GUILESS_MAIN(ItemLegacyTest)
#include "tst_itemlegacy.moc"
