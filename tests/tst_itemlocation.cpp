// SPDX-License-Identifier: GPL-3.0-or-later

#include <QColor>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStringList>
#include <QTest>

#include <optional>

#include "itemlocation.h"
#include "poe/types/character.h"
#include "poe/types/item.h"
#include "poe/types/stashtab.h"
#include "testsuite.h"
#include "util/json_readers.h"

// Pins the fetch-source id contract (items-pipeline M1): the fetch id keys
// the per-reply atomic item replacement in RefreshWorker, defaults to
// the location's own id, can be redirected to a child stash, and must never
// influence equality, ordering, or buyout hashing.
class ItemLocationTest : public QObject
{
    Q_OBJECT

private slots:
    void stashFetchIdDefaultsToOwnId();
    void characterFetchIdDefaultsToOwnId();
    void childFetchIdLeavesDisplayLocationAlone();
    void fetchIdDoesNotAffectIdentity();

    // Folder-tree D1: folder membership and the folder test.
    void folderIdComesFromStash();
    void folderTestFollowsTabType();
    void rebaseCopiesFolderId();
    void folderIdDoesNotAffectIdentity();

    void colourIsReadFromTheTabsHexDigits_data();
    void colourIsReadFromTheTabsHexDigits();

    // #418, F63: a guardian's and the Wickerman's items.
    void containerIsWhereAnItemSitsNotWhichRow();

    // #641: the realm a location was read under.
    void realmIsTheOneTheLocationWasMadeWith();
    void realmIsKeptByEveryLocationMadeFromOne();
    void realmDoesNotAffectIdentity();
    void forumCodeNamesTheRealmItIsHanded();

    // #985: a character the list flags as deleted or expired.
    void aFlaggedCharacterIsMarkedInItsHeader_data();
    void aFlaggedCharacterIsMarkedInItsHeader();
    void aFlagThatChangesIsAChangeOfTheRow();
};

static poe::StashTab makeStash(const QString &id, const QString &name, unsigned index = 0)
{
    poe::StashTab stash;
    stash.id = id;
    stash.name = name;
    stash.type = "PremiumStash";
    stash.index = index;
    return stash;
}

void ItemLocationTest::stashFetchIdDefaultsToOwnId()
{
    const ItemLocation location(makeStash("stash00001", "Test Tab"));
    QCOMPARE(location.fetch_id(), QString("stash00001"));
    QCOMPARE(location.fetch_id(), location.id());
}

void ItemLocationTest::characterFetchIdDefaultsToOwnId()
{
    poe::Character character;
    character.id = "abcdef0123456789";
    character.name = "TestCharacter";
    const ItemLocation location(character);
    QCOMPARE(location.fetch_id(), QString("abcdef0123456789"));
    QCOMPARE(location.fetch_id(), location.id());
}

void ItemLocationTest::childFetchIdLeavesDisplayLocationAlone()
{
    const ItemLocation parent(makeStash("parent0001", "Map Stash"));
    ItemLocation child_fetch = parent;
    child_fetch.setFetchId("child00001");

    QCOMPARE(child_fetch.fetch_id(), QString("child00001"));
    // The display location is still the parent tab.
    QCOMPARE(child_fetch.id(), parent.id());
    QCOMPARE(child_fetch.tab_label(), parent.tab_label());
    QCOMPARE(child_fetch.GetHeader(), parent.GetHeader());
}

void ItemLocationTest::fetchIdDoesNotAffectIdentity()
{
    const ItemLocation a(makeStash("stash00001", "Test Tab", 4));
    ItemLocation b = a;
    b.setFetchId("child00001");

    // Equality and ordering must ignore the fetch id; buyouts and sort order
    // would silently change otherwise.
    QVERIFY(a == b);
    QVERIFY(!(a < b));
    QVERIFY(!(b < a));
}

void ItemLocationTest::folderIdComesFromStash()
{
    poe::StashTab stash = makeStash("stash00001", "Test Tab");
    QVERIFY(ItemLocation(stash).folder_id().isEmpty());
    stash.folder = "folder0001";
    QCOMPARE(ItemLocation(stash).folder_id(), QString("folder0001"));

    // A Map/Unique child's parent is not a folder membership.
    poe::StashTab child = makeStash("child00001", "Child");
    child.parent = "parent0001";
    QVERIFY(ItemLocation(child).folder_id().isEmpty());

    poe::Character character;
    character.id = "abcdef0123456789";
    character.name = "TestCharacter";
    QVERIFY(ItemLocation(character).folder_id().isEmpty());
}

void ItemLocationTest::folderTestFollowsTabType()
{
    poe::StashTab folder = makeStash("folder0001", "Folder");
    folder.type = "Folder";
    QVERIFY(ItemLocation(folder).IsFolder());
    QVERIFY(!ItemLocation(makeStash("stash00001", "Test Tab")).IsFolder());

    poe::Character character;
    character.id = "abcdef0123456789";
    character.name = "Folder";
    QVERIFY(!ItemLocation(character).IsFolder());
    QVERIFY(!ItemLocation().IsFolder());
}

void ItemLocationTest::rebaseCopiesFolderId()
{
    poe::StashTab before = makeStash("stash00001", "Test Tab", 2);
    before.folder = "folder0001";
    poe::StashTab after = before;
    after.folder = "folder0002";

    ItemLocation location(before);
    location.rebaseTabMetadata(ItemLocation(after));
    QCOMPARE(location.folder_id(), QString("folder0002"));

    after.folder.reset();
    location.rebaseTabMetadata(ItemLocation(after));
    QVERIFY(location.folder_id().isEmpty());

    // The folder test is tab metadata too.
    poe::StashTab folder = makeStash("stash00001", "Test Tab", 2);
    folder.type = "Folder";
    location.rebaseTabMetadata(ItemLocation(folder));
    QVERIFY(location.IsFolder());
}

void ItemLocationTest::folderIdDoesNotAffectIdentity()
{
    poe::StashTab in_folder = makeStash("stash00001", "Test Tab", 4);
    in_folder.folder = "folder0001";
    const ItemLocation a(makeStash("stash00001", "Test Tab", 4));
    const ItemLocation b(in_folder);
    QCOMPARE(b.folder_id(), QString("folder0001"));

    QVERIFY(a == b);
    QVERIFY(!(a < b));
    QVERIFY(!(b < a));
    QCOMPARE(a.GetHeader(), b.GetHeader());
}

// The game leaves out leading zeros of a tab's colour. One that cannot be
// read is black, as for a tab without one: it threw, which failed the refresh.
void ItemLocationTest::colourIsReadFromTheTabsHexDigits_data()
{
    QTest::addColumn<std::optional<QString>>("colour");
    QTest::addColumn<QColor>("expected");
    const auto row = [](const char *name, std::optional<QString> colour, const QColor &expected) {
        QTest::newRow(name) << colour << expected;
    };
    row("six digits", "638000", QColor(0x63, 0x80, 0x00));
    row("capitals", "7C5436", QColor(0x7c, 0x54, 0x36));
    row("four digits", "8001", QColor(0x00, 0x80, 0x01));
    row("two digits", "7f", QColor(0x00, 0x00, 0x7f));
    row("five digits", "12345", QColor(0x01, 0x23, 0x45));
    row("three digits", "fff", QColor(0x00, 0x0f, 0xff));
    row("not hex", "gggggg", QColor(0, 0, 0));
    row("a leading #", "#63800", QColor(0, 0, 0));
    row("eight digits", "ff638000", QColor(0, 0, 0));
    row("empty", "", QColor(0, 0, 0));
    row("none", std::nullopt, QColor(0, 0, 0));
}

void ItemLocationTest::colourIsReadFromTheTabsHexDigits()
{
    QFETCH(std::optional<QString>, colour);
    poe::StashTab stash = makeStash("stash00001", "Test Tab");
    stash.metadata.colour = colour;
    QTEST(ItemLocation(stash).color(), "expected");
}

// #418: an item on a character's guardian or Wickerman shows under the
// character: its location is the character's, the same row, order and fetch.
// Where it sits is its own: it cannot be listed (so it has no forum code), it
// is not drawn at the character's slot it names, and its location line says
// where it is. A rebase onto the character's fresh metadata keeps that.
void ItemLocationTest::containerIsWhereAnItemSitsNotWhichRow()
{
    poe::Character character;
    character.id = "abcdef0123456789";
    character.name = "Builder";
    const ItemLocation self(character);
    const ItemLocation guardian = self.inContainer(ItemLocation::Container::Guardian);
    const ItemLocation wickerman = self.inContainer(ItemLocation::Container::Wickerman);

    QVERIFY(guardian == self);
    QVERIFY(!(guardian < self) && !(self < guardian));
    QCOMPARE(guardian.id(), self.id());
    QCOMPARE(guardian.fetch_id(), self.fetch_id());
    QCOMPARE(guardian.GetHeader(), QString("Builder"));

    QVERIFY(self.CanBeListed());
    QVERIFY(!guardian.CanBeListed());
    QVERIFY(!wickerman.CanBeListed());

    // A guardian's item carries the character's own slot name, at 0,0.
    poe::Item item;
    item.w = 2;
    item.h = 2;
    item.x = 0;
    item.y = 0;
    item.inventoryId = "Helm";
    ItemLocation placed = guardian.getItemLocation(item);
    const ItemLocation own = self.getItemLocation(item);
    QVERIFY(!placed.CanBeListed());
    QVERIFY(!own.GetRect().isEmpty());
    QVERIFY(placed.GetRect().isEmpty());
    QVERIFY(!own.GetForumCode("pc", "Standard", 0).isEmpty());
    QVERIFY(placed.GetForumCode("pc", "Standard", 0).isEmpty());
    QCOMPARE(own.GetItemHeader(self), QString("Builder"));
    QCOMPARE(placed.GetItemHeader(self), QString("Builder (Guardian)"));
    QCOMPARE(wickerman.getItemLocation(item).GetItemHeader(self), QString("Builder (Wickerman)"));

    poe::Character renamed = character;
    renamed.name = "Mason";
    placed.rebaseTabMetadata(ItemLocation(renamed));
    QVERIFY(!placed.CanBeListed());
    QCOMPARE(placed.GetItemHeader(ItemLocation(renamed)), QString("Mason (Guardian)"));
}

// #641: a location is of the realm its maker says, the realm of the request
// it came from. One made without a realm is of none.
void ItemLocationTest::realmIsTheOneTheLocationWasMadeWith()
{
    poe::Character character;
    character.id = "abcdef0123456789";
    character.name = "Builder";
    // A character says its own realm. The location's is the request's: the
    // two are the same in a refresh, which takes no character of another.
    character.realm = "pc";

    QCOMPARE(ItemLocation(makeStash("stash00001", "Test Tab"), "xbox").realm(), QString("xbox"));
    QCOMPARE(ItemLocation(character, "poe2").realm(), QString("poe2"));

    QVERIFY(ItemLocation(makeStash("stash00001", "Test Tab")).realm().isEmpty());
    QVERIFY(ItemLocation(character).realm().isEmpty());
    QVERIFY(ItemLocation().realm().isEmpty());
}

// An item's location, a container's, a child's fetch location and a rebased
// one are all made from a tab's or a character's location, and are of its
// realm.
void ItemLocationTest::realmIsKeptByEveryLocationMadeFromOne()
{
    poe::Character character;
    character.id = "abcdef0123456789";
    character.name = "Builder";
    const ItemLocation self(character, "sony");
    const ItemLocation tab(makeStash("stash00001", "Test Tab", 2), "sony");

    poe::Item item;
    item.w = 1;
    item.h = 1;
    item.x = 3;
    item.y = 4;
    // A Path of Exile 2 item says its realm and a Path of Exile 1 item says
    // none (N43). Neither is where a location's realm comes from.
    item.realm = "poe2";
    QCOMPARE(tab.getItemLocation(item).realm(), QString("sony"));
    QCOMPARE(self.getItemLocation(item).realm(), QString("sony"));
    QCOMPARE(self.inContainer(ItemLocation::Container::Guardian).realm(), QString("sony"));

    ItemLocation child_fetch = tab;
    child_fetch.setFetchId("child00001");
    QCOMPARE(child_fetch.realm(), QString("sony"));

    // The fresh metadata of a tab is the same session's, so of the same
    // realm. A rebase is of the tab's metadata and leaves the realm alone.
    ItemLocation placed = tab.getItemLocation(item);
    placed.rebaseTabMetadata(ItemLocation(makeStash("stash00001", "Renamed", 5), "sony"));
    QCOMPARE(placed.tab_label(), QString("Renamed"));
    QCOMPARE(placed.realm(), QString("sony"));
    placed.rebaseTabMetadata(ItemLocation(makeStash("stash00001", "Renamed again", 5)));
    QCOMPARE(placed.realm(), QString("sony"));
}

// The realm is no part of what a location is to the store or the window: an
// id alone keys a stash, a character and a price. So the same tab read under
// two realms compares, sorts and shows the same.
void ItemLocationTest::realmDoesNotAffectIdentity()
{
    const poe::StashTab stash = makeStash("stash00001", "Test Tab", 4);
    const ItemLocation none(stash);
    const ItemLocation pc(stash, "pc");
    const ItemLocation poe2(stash, "poe2");

    for (const ItemLocation &other : {pc, poe2}) {
        QVERIFY(none == other);
        QVERIFY(!(none < other));
        QVERIFY(!(other < none));
        QCOMPARE(other.GetHeader(), none.GetHeader());
        QVERIFY(other.RendersSameAs(none));
        QCOMPARE(other.id(), none.id());
        QCOMPARE(other.fetch_id(), none.fetch_id());
    }

    poe::Character character;
    character.id = "abcdef0123456789";
    character.name = "Builder";
    const ItemLocation self(character);
    const ItemLocation self_of_xbox(character, "xbox");
    QVERIFY(self == self_of_xbox);
    QVERIFY(!(self < self_of_xbox) && !(self_of_xbox < self));
}

// The forum's link to an item names the realm its caller hands it, the
// shop's (the session's), as before #641: the text does not change with the
// realm the location carries, which the caller's is in a session anyway.
void ItemLocationTest::forumCodeNamesTheRealmItIsHanded()
{
    poe::Item item;
    item.w = 1;
    item.h = 1;
    item.x = 3;
    item.y = 4;
    item.inventoryId = "Helm";

    const poe::StashTab stash = makeStash("stash00001", "Test Tab", 4);
    const QString stash_code
        = R"([linkItem location="Stash5" league="Standard" x="3" y="4" realm="pc"])";
    for (const QString &realm : {QString(), QString("pc"), QString("xbox")}) {
        const ItemLocation placed = ItemLocation(stash, realm).getItemLocation(item);
        QCOMPARE(placed.GetForumCode("pc", "Standard", 4), stash_code);
    }

    poe::Character character;
    character.id = "abcdef0123456789";
    character.name = "Builder";
    const QString character_code
        = R"([linkItem location="Helm" character="Builder" x="3" y="4" realm="sony"])";
    for (const QString &realm : {QString(), QString("sony"), QString("pc")}) {
        const ItemLocation placed = ItemLocation(character, realm).getItemLocation(item);
        QCOMPARE(placed.GetForumCode("sony", "Standard", 0), character_code);
    }
}

namespace {

    // A character as the character list has it: the entry the game sends,
    // read as a list is, with the flags named, each `true`.
    poe::Character listedCharacter(const QString &name, const QStringList &flags = {})
    {
        QJsonObject entry{{"id", "abcdef0123456789"},
                          {"name", name},
                          {"realm", "pc"},
                          {"class", "Necromancer"},
                          {"league", "Standard"},
                          {"level", 94},
                          {"experience", 0}};
        for (const QString &flag : flags) {
            entry.insert(flag, true);
        }
        const auto listed = json::readCharacterListWrapper(
            QJsonDocument(QJsonObject{{"characters", QJsonArray{entry}}}).toJson());
        if (!listed || (listed->characters.size() != 1)) {
            qFatal("tst_itemlocation: the entry of %s was not read", qPrintable(name));
        }
        return listed->characters.front();
    }

} // namespace

// The game lists a character it flags as deleted or expired, and nobody
// knows when it sets either flag, so such a character is a place and is shown
// (ruled on #985): the window says the flag after the character's name. The
// header is where a place's row, the item panel's location line and the Tab
// filter read the name from. The other flags are not said there.
void ItemLocationTest::aFlaggedCharacterIsMarkedInItsHeader_data()
{
    QTest::addColumn<QStringList>("flags");
    QTest::addColumn<QString>("header");

    QTest::newRow("no flag") << QStringList{} << "Builder";
    QTest::newRow("deleted") << QStringList{"deleted"} << "Builder (deleted)";
    QTest::newRow("expired") << QStringList{"expired"} << "Builder (expired)";
    QTest::newRow("both") << QStringList{"deleted", "expired"} << "Builder (deleted) (expired)";
    QTest::newRow("the other flags are not marked")
        << QStringList{"current", "ruthless"} << "Builder";
}

void ItemLocationTest::aFlaggedCharacterIsMarkedInItsHeader()
{
    QFETCH(QStringList, flags);
    QFETCH(QString, header);

    const ItemLocation row(listedCharacter("Builder", flags));
    QCOMPARE(row.GetHeader(), header);
    // The name itself is the character's, as a forum code and a posted shop
    // write it.
    QCOMPARE(row.character(), QString("Builder"));
    // An item on the character's guardian says where it is after the mark.
    const ItemLocation guardian = row.inContainer(ItemLocation::Container::Guardian);
    QCOMPARE(guardian.GetItemHeader(row), header + " (Guardian)");
}

// A flag that a later list has, or no longer has, changes what the row
// shows, so the row is drawn again (RendersSameAs is what the model asks),
// and the place is the same place, at the same position. An item under it
// takes the flag on with the rest of what the list says.
void ItemLocationTest::aFlagThatChangesIsAChangeOfTheRow()
{
    const ItemLocation before(listedCharacter("Builder"));
    const ItemLocation after(listedCharacter("Builder", {"deleted"}));
    QVERIFY(!before.RendersSameAs(after));
    QVERIFY(!after.RendersSameAs(before));
    QVERIFY(before.RendersSameAs(ItemLocation(listedCharacter("Builder", {"current"}))));
    QVERIFY(before == after);
    QVERIFY(!(before < after));
    QVERIFY(!(after < before));

    poe::Item item;
    item.inventoryId = "Helm";
    ItemLocation of_an_item = before.getItemLocation(item);
    QCOMPARE(of_an_item.GetHeader(), QString("Builder"));
    of_an_item.rebaseTabMetadata(after);
    QCOMPARE(of_an_item.GetHeader(), QString("Builder (deleted)"));
}

ACQ_TEST_GUILESS_MAIN(ItemLocationTest)

#include "tst_itemlocation.moc"
