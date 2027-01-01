// SPDX-License-Identifier: GPL-3.0-or-later

#include <QTest>

#include <QAbstractButton>
#include <QAbstractItemView>
#include <QCheckBox>
#include <QComboBox>
#include <QCompleter>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScopeGuard>
#include <QScreen>
#include <QStringListModel>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <QWidget>

#include <algorithm>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <sstream>
#include <utility>

#include <spdlog/sinks/ostream_sink.h>
#include <spdlog/spdlog.h>

#include "filters/filterspec.h"
#include "filters/filterstate.h"
#include "gamedata.h"
#include "item.h"
#include "modnamelist.h"
#include "search.h"
#include "testfixtures.h"
#include "testsuite.h"
#include "ui/modsfilterform.h"
#include "ui/searchcombobox.h"
#include "ui/searchform.h"

class SearchFormTest : public QObject
{
    Q_OBJECT

private slots:
    void filterStateRestoresAcrossTabSwitch();
    void backgroundSearchIgnoresCurrentFormState();
    void categoryAnySentinelDeactivatesFilter();
    void booleanFormAdapterRoundTrip();
    // #836: the list of the kinds of legacy item.
    void legacyFormAdapterRoundTrip();
    void theWheelOverAListPicksNothing_data();
    void theWheelOverAListPicksNothing();
    void minMaxFormAdapterRoundTrip();
    void socketsFormAdapterRoundTrip();
    void colourBoxSaysItsColour();
    void modsEditSurvivesTabSwitchBeforeDebouncedRefresh();
    void modsFormAdapterRoundTrip();
    void typingAModLogsNothingAtInfo();
    // #541: the row's list of names.
    void typingAModOffersTheBestNamesAtOnce();
    void typingAModOffersTheNamesOfMoreItemsFirst();
    void movingThroughTheModListKeepsWhatWasTyped();
    void modListOffersAtMostItsLimit();
    void restoredModRowOpensNoList();
    void modsFormAdapterFreeTextPersistsAndRestores();
    void modsFormAdapterBlankTextChoosesNoMod();
    void modsRowKeepsWhatItHoldsWhenNamesJoinTheList();
    void numberFieldsRejectTextThatIsNotANumber();
    void modsNameListIsAsWideAsItsLongestName();
    void modsNameListStopsAtTheScreenEdge();
    void nameListMeasuresOnlyItsFirstRows();
    void modsFormAdapterDisconnectsOnDestruction();
    void searchFormUnbindsDeletedSearch();
    // #765: the groups of the Stat Filters.
    void statGroupsAreAddedTypedAndRemoved();
    void statGroupShowsTheFieldsOfItsType();
    void statGroupsRoundTrip();
    void statRowCanBeSwitchedOff();
    void statGroupCanBeSwitchedOff();
    void statNameShowsItsStartWhenNotEdited();
    void statRowThatNamesNoModIsMarked();
    void statRowThatIsOffIsDisabled();
    void statFieldsSayWhatTheyAre();
    void tabWalksTheStatRowsInOrder();
    void textAndComboFormAdapterRoundTrip();
    // #761: the trade site's groups, which collapse.
    void formFollowsTheTradeSitesGroupsAndNames();
    void groupsStartClosedAndOpenAtTheirHeading();
    void groupHoldingAValueIsShownOpen();
    void editNeverClosesAGroup();
    void groupTheUserOpenedStaysOpenInEverySearch();
    void resetClosesTheGroupsItsValuesHeldOpen();
    void flagsCollapseWithMiscellaneous();
    // #784: a group is switched off and keeps what it holds.
    void everyGroupButTheStatFiltersHasASwitch();
    void groupSwitchedOffClosesAndKeepsWhatItHolds();
    void switchesFollowTheirSearch();
    void statFiltersStartOpenAndCanBeClosed();
    void openingAGroupAsksForNoWiderForm();
    void resetListTakesTheSameChoiceAgain();
    // #777: text of the Type list that is none of its entries.
    void typedTypeComesBackWithItsSearch();
    // #779: the Type list's sets of classes, and typing in it.
    void typingATypeFilters();
    void typeListOffersChoicesForWhatIsTypedOnly();
    void typeThatIsASetComesBackWithItsSearch();
    void typeLoadedBeforeItsChoicesIsKept();
    // Last: it loads more item classes, for every test after it.
    void refreshedChoicesKeepTheChosenCategory();
};

static qsizetype findTextFilterIndex(const FilterCatalog &catalog, const QString &caption)
{
    for (qsizetype index = 0; index < catalog.size(); ++index) {
        const auto &spec = catalog[index];
        if ((spec.caption == caption) && std::holds_alternative<TextPayload>(spec.payload)) {
            return index;
        }
    }
    return -1;
}

static qsizetype findComboFilterIndex(const FilterCatalog &catalog, const QString &caption)
{
    for (qsizetype index = 0; index < catalog.size(); ++index) {
        const auto &spec = catalog[index];
        if ((spec.caption == caption) && std::holds_alternative<ComboPayload>(spec.payload)) {
            return index;
        }
    }
    return -1;
}

static qsizetype findMinMaxFilterIndex(const FilterCatalog &catalog, const QString &caption)
{
    for (qsizetype index = 0; index < catalog.size(); ++index) {
        const auto &spec = catalog[index];
        if ((spec.caption == caption) && std::holds_alternative<MinMaxPayload>(spec.payload)) {
            return index;
        }
    }
    return -1;
}

static qsizetype findSocketsFilterIndex(const FilterCatalog &catalog, SocketsScope scope)
{
    for (qsizetype index = 0; index < catalog.size(); ++index) {
        const auto *payload = std::get_if<SocketsPayload>(&catalog[index].payload);
        if (payload && payload->scope == scope) {
            return index;
        }
    }
    return -1;
}

static qsizetype findModsFilterIndex(const FilterCatalog &catalog)
{
    for (qsizetype index = 0; index < catalog.size(); ++index) {
        const auto &spec = catalog[index];
        if ((spec.caption == "Mods") && std::holds_alternative<ModsPayload>(spec.payload)) {
            return index;
        }
    }
    return -1;
}

// SearchForm materializes its combo models at construction, from the
// catalog, which takes the category choices from this game data. Declared
// ahead of the catalog and form so it initializes first.
static std::shared_ptr<const GameData> searchFormTestGameData()
{
    return GameData::build({
        .item_classes = R"json({"TestClass":{"name":"Weapons"}})json",
        .base_items
        = R"json({"Metadata/Items/TestSword":{"item_class":"TestClass","name":"Test Sword","release_state":"released"}})json",
    });
}

struct SearchHarness
{
    // The Mods filter offers `modNames`; this harness's list, no other's.
    explicit SearchHarness(const QStringList &modNames = {}) { modNameList.setNames(modNames); }

    BuyoutManagerFixture buyoutFixture;
    const std::shared_ptr<const GameData> gameData = searchFormTestGameData();
    QWidget host;
    QVBoxLayout layout{&host};
    QObject receiver;
    int immediateChanges = 0;
    int delayedChanges = 0;
    FilterCallbacks callbacks{
        &receiver,
        [this] { ++immediateChanges; },
        [this] { ++delayedChanges; },
    };
    FilterCatalog catalog{buildFilterCatalog(*buyoutFixture.manager, *gameData)};
    ModNameList modNameList;
    SearchForm form{layout, catalog, modNameList, callbacks};

    template<typename Widget>
    Widget *findByLabel(const QString &labelText,
                        const std::function<bool(const Widget *)> &matches = {})
    {
        for (auto *label : host.findChildren<QLabel *>()) {
            if (caption(label) != labelText) {
                continue;
            }
            for (auto *widget : label->parentWidget()->findChildren<Widget *>()) {
                if (!matches || matches(widget)) {
                    return widget;
                }
            }
        }
        return nullptr;
    }

    // What a label says. One too narrow for its caption shows it cut short,
    // and whole as its tool tip.
    static QString caption(const QLabel *label)
    {
        return label->toolTip().isEmpty() ? label->text() : label->toolTip();
    }

    // The heading of a group, which is a button.
    QAbstractButton *heading(const QString &text)
    {
        for (auto *button : host.findChildren<QAbstractButton *>()) {
            if (button->text() == text) {
                return button;
            }
        }
        return nullptr;
    }

    // The box beside the heading that switches the group on and off.
    QCheckBox *groupSwitch(const QString &text)
    {
        return heading(text)->parentWidget()->findChild<QCheckBox *>("searchGroupEnabled");
    }

    // Whether the form shows the filter labelled `labelText`: `host` itself
    // is never on screen.
    bool shows(const QString &labelText)
    {
        for (auto *label : host.findChildren<QLabel *>()) {
            if (caption(label) == labelText) {
                return label->isVisibleTo(&host);
            }
        }
        qFatal("SearchHarness: no filter labelled %s", qPrintable(labelText));
    }

    // The box of the filter labelled `labelText` that says `placeholder`
    // while it is empty.
    QLineEdit *box(const QString &labelText, const QString &placeholder)
    {
        return findByLabel<QLineEdit>(labelText, [&placeholder](const QLineEdit *edit) {
            return edit->placeholderText() == placeholder;
        });
    }

    // The minimum box of the number filter labelled `labelText`.
    QLineEdit *minimumBox(const QString &labelText) { return box(labelText, "min"); }
};

static std::shared_ptr<Item> makeFormItem(const QString &id,
                                          const QString &name,
                                          const ItemLocation &location)
{
    const QByteArray json = QString(R"json({
        "baseType": "Test Item",
        "frameType": 2,
        "frameTypeId": "Rare",
        "h": 1,
        "icon": "https://web.poecdn.com/image/test.png",
        "id": "%1",
        "identified": true,
        "ilvl": 1,
        "name": "%2",
        "typeLine": "Test Item",
        "verified": false,
        "w": 1,
        "x": 0,
        "y": 0
    })json")
                                .arg(id, name)
                                .toUtf8();
    return std::make_shared<Item>(makeTestItem(json.constData(), location));
}

// The text box of the first Mods row, and the completer that lists names
// under it.
static QLineEdit *modNameBox(QWidget &host)
{
    return host.findChild<QLineEdit *>("modsRowName");
}

static QCompleter *modNameCompleter(QLineEdit *box)
{
    return box ? box->findChild<QCompleter *>() : nullptr;
}

// The names the row's list shows, in order; none while it is closed.
static QStringList offeredNames(QLineEdit *box)
{
    const QCompleter *completer = modNameCompleter(box);
    if (!completer || !completer->popup()->isVisible()) {
        return {};
    }
    const QAbstractItemModel *list = completer->popup()->model();
    QStringList names;
    for (int row = 0; row < list->rowCount(); ++row) {
        names << list->index(row, 0).data().toString();
    }
    return names;
}

// The highlighted name of the row's list, if one is.
static QString highlightedName(QLineEdit *box)
{
    const QModelIndexList highlighted
        = modNameCompleter(box)->popup()->selectionModel()->selectedIndexes();
    return highlighted.isEmpty() ? QString() : highlighted.first().data().toString();
}

// A key pressed while the row's list is open, which the list receives.
static void pressInList(QLineEdit *box, Qt::Key key)
{
    QTest::keyClick(modNameCompleter(box)->popup(), key);
}

// Where the keyboard sends a key: to the row's list while it is open, which
// passes keys other than its own on to the box, else to the box.
static QWidget *keyReceiver(QLineEdit *box)
{
    QAbstractItemView *list = modNameCompleter(box)->popup();
    return list->isVisible() ? static_cast<QWidget *>(list) : box;
}

// Types `text` as the keyboard does, into the box with the keyboard's focus,
// as a click in it gives. The row's list closes on a key it passes on to a
// box without the focus.
static void typeInto(QLineEdit *box, const QString &text)
{
    if (!box->hasFocus()) {
        QWidget *window = box->window();
        window->show();
        window->activateWindow();
        (void) QTest::qWaitForWindowActive(window);
        box->setFocus();
    }
    for (const QChar character : text) {
        QTest::keyClick(keyReceiver(box), character.toLatin1());
    }
}

// Chooses `name` as the user does: types it in place of what the box
// holds, moves down the list to it and takes it with Return.
static bool chooseModName(QLineEdit *box, const QString &name)
{
    box->selectAll();
    typeInto(box, name);
    const qsizetype offered = offeredNames(box).size();
    for (qsizetype moves = 0; moves < offered && highlightedName(box) != name; ++moves) {
        pressInList(box, Qt::Key_Down);
    }
    if (highlightedName(box) != name) {
        return false;
    }
    pressInList(box, Qt::Key_Return);
    return box->text() == name;
}

void SearchFormTest::filterStateRestoresAcrossTabSwitch()
{
    SearchHarness harness;
    auto *tab = harness.findByLabel<QLineEdit>("Tab");
    auto *name = harness.findByLabel<QLineEdit>("Name");
    auto *critMin = harness.findByLabel<QLineEdit>("Critical Chance", [](const QLineEdit *edit) {
        return edit->placeholderText() == "min";
    });
    auto *critMax = harness.findByLabel<QLineEdit>("Critical Chance", [](const QLineEdit *edit) {
        return edit->placeholderText() == "max";
    });
    auto *colorR = harness.box("Sockets", "R");
    auto *colorG = harness.box("Sockets", "G");
    auto *rarity = harness.findByLabel<QComboBox>("Rarity");
    auto *corrupted = harness.findByLabel<QComboBox>("Corrupted");
    QVERIFY(tab);
    QVERIFY(name);
    QVERIFY(critMin);
    QVERIFY(critMax);
    QVERIFY(colorR);
    QVERIFY(colorG);
    QVERIFY(rarity);
    QVERIFY(corrupted);

    tab->setText("Alpha Tab");
    name->setText("alpha");
    critMin->setText("5");
    critMax->setText("10");
    colorR->setText("2");
    colorG->setText("1");
    rarity->setCurrentText("Rare");
    corrupted->setCurrentText("No");

    Search searchA(*harness.buyoutFixture.manager, "A", harness.catalog);
    harness.form.saveTo(searchA);

    Search searchB(*harness.buyoutFixture.manager, "B", harness.catalog);
    harness.form.reset();
    harness.form.saveTo(searchB);
    harness.form.loadFrom(searchA);

    QCOMPARE(tab->text(), "Alpha Tab");
    QCOMPARE(name->text(), "alpha");
    QCOMPARE(critMin->text(), "5");
    QCOMPARE(critMax->text(), "10");
    QCOMPARE(colorR->text(), "2");
    QCOMPARE(colorG->text(), "1");
    QCOMPARE(rarity->currentText(), "Rare");
    QCOMPARE(corrupted->currentText(), "No");
}

// F33, driven through the form the way MainWindow does: the user fills in a
// name on search A, switches to B (which empties the form), and a background
// refilter of A must still use A's saved query. The old shared activity flag
// lived on the Filter object, so an empty form made the name filter inactive
// for every search and A came back with both items.
void SearchFormTest::backgroundSearchIgnoresCurrentFormState()
{
    SearchHarness harness;
    const ItemLocation firstTab = makeTestStashLocation("stash-a", "Alpha Tab", 0);
    const ItemLocation secondTab = makeTestStashLocation("stash-b", "Beta Tab", 1);
    harness.buyoutFixture.manager->setStashTabLocations({firstTab, secondTab});

    Items items;
    items.push_back(makeFormItem("alpha-item", "Alpha Bite", firstTab));
    items.push_back(makeFormItem("beta-item", "Beta Guard", secondTab));

    auto *name = harness.findByLabel<QLineEdit>("Name");
    QVERIFY(name);

    Search background(*harness.buyoutFixture.manager, "Background", harness.catalog);
    name->setText("alpha");
    harness.form.saveTo(background);

    Search current(*harness.buyoutFixture.manager, "Current", harness.catalog);
    harness.form.reset();
    harness.form.saveTo(current);
    harness.form.loadFrom(current);
    QCOMPARE(name->text(), "");

    background.filterItems(items);

    QCOMPARE(background.getCaption(), "Background [1]");
    QCOMPARE(background.items().size(), 1);
    QCOMPARE(background.items().front()->id(), "alpha-item");
}

void SearchFormTest::categoryAnySentinelDeactivatesFilter()
{
    SearchHarness harness;
    const ItemLocation tab = makeTestStashLocation("stash-a", "Alpha Tab", 0);
    harness.buyoutFixture.manager->setStashTabLocations({tab});

    Items items;
    items.push_back(makeFormItem("alpha-item", "Alpha Bite", tab));
    items.push_back(makeFormItem("beta-item", "Beta Guard", tab));

    const qsizetype categoryIndex = findComboFilterIndex(harness.catalog, "Category");
    QVERIFY(categoryIndex >= 0);
    const auto *payload = std::get_if<ComboPayload>(&harness.catalog[categoryIndex].payload);
    QVERIFY(payload);

    auto *category = harness.findByLabel<QComboBox>("Type");
    QVERIFY(category);

    Search search(*harness.buyoutFixture.manager, "Search", harness.catalog);

    const int weaponsIndex = category->findText("Weapons", Qt::MatchFixedString);
    QVERIFY(weaponsIndex >= 0);
    category->setCurrentIndex(weaponsIndex);
    harness.form.saveTo(search);
    QCOMPARE(std::get<ComboState>(search.filterStateAt(categoryIndex)).value, "weapons");
    QVERIFY(isActive(search.filterStateAt(categoryIndex)));

    // Neither test item is a weapon, so an active category filter excludes both.
    search.filterItems(items);
    QCOMPARE(search.items().size(), 0);

    // <any> saves as an empty string, which is what makes the filter inactive
    // and therefore match every item.
    const int anyIndex = category->findText(payload->anySentinel, Qt::MatchFixedString);
    QCOMPARE(anyIndex, 0);
    category->setCurrentIndex(anyIndex);
    harness.form.saveTo(search);
    QCOMPARE(std::get<ComboState>(search.filterStateAt(categoryIndex)).value, "");
    QVERIFY(!isActive(search.filterStateAt(categoryIndex)));

    search.filterItems(items);
    QCOMPARE(search.items().size(), 2);
}

// #762: a flag is a list of Any, Yes and No. A pick filters at once; loading
// a search and emptying the form pick nothing.
void SearchFormTest::booleanFormAdapterRoundTrip()
{
    SearchHarness harness;
    auto *corrupted = harness.findByLabel<QComboBox>("Corrupted");
    QVERIFY(corrupted);

    QCOMPARE(harness.immediateChanges, 0);
    QCOMPARE(harness.delayedChanges, 0);
    QCOMPARE(corrupted->currentText(), "Any");
    QCOMPARE(corrupted->count(), 3);
    qsizetype index = 0;
    while (harness.catalog[index].caption != "Corrupted") {
        ++index;
    }

    Search searchA(*harness.buyoutFixture.manager, "A", harness.catalog);
    harness.form.saveTo(searchA);
    QCOMPARE(std::get<BoolState>(searchA.filterStateAt(index)), BoolState{});
    QTest::keyClick(corrupted, Qt::Key_Down);
    QCOMPARE(corrupted->currentText(), "Yes");
    QCOMPARE(harness.immediateChanges, 1);
    harness.form.saveTo(searchA);
    QCOMPARE(std::get<BoolState>(searchA.filterStateAt(index)), BoolState{true});
    QTest::keyClick(corrupted, Qt::Key_Down);
    QCOMPARE(corrupted->currentText(), "No");
    QCOMPARE(harness.immediateChanges, 2);
    QCOMPARE(harness.delayedChanges, 0);
    harness.form.saveTo(searchA);
    QCOMPARE(std::get<BoolState>(searchA.filterStateAt(index)), BoolState{false});

    harness.form.reset();
    QCOMPARE(corrupted->currentText(), "Any");
    Search searchB(*harness.buyoutFixture.manager, "B", harness.catalog);
    harness.form.saveTo(searchB);
    harness.form.loadFrom(searchA);

    QCOMPARE(corrupted->currentText(), "No");
    searchA.setFilterState(index, BoolState{true});
    harness.form.loadFrom(searchA);
    QCOMPARE(corrupted->currentText(), "Yes");
    QCOMPARE(harness.immediateChanges, 2);
    QCOMPARE(harness.delayedChanges, 0);
}

void SearchFormTest::legacyFormAdapterRoundTrip()
{
    SearchHarness harness;
    auto *legacy = harness.findByLabel<QComboBox>("Legacy");
    QVERIFY(legacy);
    QVERIFY(!legacy->isEditable());
    QStringList offered;
    for (int entry = 0; entry < legacy->count(); ++entry) {
        offered << legacy->itemText(entry);
    }
    QCOMPARE(offered, legacyChoices());
    QCOMPARE(legacy->currentText(), "<any>");
    // The closed box is no narrower than a flag's list. It has room for its
    // longest entry only if the cell has (#837: "Harvest flask enchantment"
    // is too long, and openingAGroupAsksForNoWiderForm says what a wider box
    // would do), so the choice it shows is whole in its tool tip.
    QVERIFY(legacy->width() >= harness.findByLabel<QComboBox>("Corrupted")->width());
    QVERIFY(legacy->width() < legacy->sizeHint().width());
    QCOMPARE(legacy->toolTip(), "<any>");
    legacy->setCurrentText("Harvest flask enchantment");
    QCOMPARE(legacy->toolTip(), "Harvest flask enchantment");
    legacy->setCurrentIndex(0);
    const qsizetype index = harness.catalog.indexOf("acquisition.legacy");
    QVERIFY(index >= 0);

    Search searchA(*harness.buyoutFixture.manager, "A", harness.catalog);
    harness.form.saveTo(searchA);
    QCOMPARE(std::get<ComboState>(searchA.filterStateAt(index)), ComboState{});
    QVERIFY(!isActive(searchA.filterStateAt(index)));

    // A pick filters at once, as a flag's does.
    QTest::keyClick(legacy, Qt::Key_Down);
    QCOMPARE(legacy->currentText(), "Any legacy");
    QCOMPARE(harness.immediateChanges, 1);
    QCOMPARE(harness.delayedChanges, 0);
    harness.form.saveTo(searchA);
    QCOMPARE(std::get<ComboState>(searchA.filterStateAt(index)), ComboState{"Any legacy"});
    QVERIFY(isActive(searchA.filterStateAt(index)));
    QTest::keyClick(legacy, Qt::Key_Down);
    QCOMPARE(legacy->currentText(), "Crucible");
    QCOMPARE(harness.immediateChanges, 2);
    harness.form.saveTo(searchA);
    QCOMPARE(std::get<ComboState>(searchA.filterStateAt(index)), ComboState{"Crucible"});

    harness.form.reset();
    QCOMPARE(legacy->currentText(), "<any>");
    Search searchB(*harness.buyoutFixture.manager, "B", harness.catalog);
    harness.form.saveTo(searchB);
    QCOMPARE(std::get<ComboState>(searchB.filterStateAt(index)), ComboState{});
    harness.form.loadFrom(searchA);
    QCOMPARE(legacy->currentText(), "Crucible");
    searchA.setFilterState(index, ComboState{"Scourged"});
    harness.form.loadFrom(searchA);
    QCOMPARE(legacy->currentText(), "Scourged");
    // A kind this version does not have is shown as no choice.
    searchA.setFilterState(index, ComboState{"Of a later version"});
    harness.form.loadFrom(searchA);
    QCOMPARE(legacy->currentText(), "<any>");
    // Loading a search is no pick.
    QCOMPARE(harness.immediateChanges, 2);
    QCOMPARE(harness.delayedChanges, 0);
}

// #762: the wheel scrolls the form, whose lists stand one under the other.
// Turned over a list it went to the next entry and filtered by it.
void SearchFormTest::theWheelOverAListPicksNothing_data()
{
    QTest::addColumn<QString>("caption");
    QTest::newRow("flag") << "Corrupted";
    QTest::newRow("rarity") << "Rarity";
    QTest::newRow("legacy") << "Legacy";
    QTest::newRow("type") << "Type";
    QTest::newRow("type of a stat group") << QString();
}

void SearchFormTest::theWheelOverAListPicksNothing()
{
    QFETCH(QString, caption);
    SearchHarness harness;
    auto *list = caption.isEmpty() ? harness.host.findChild<QComboBox *>("modsGroupType")
                                   : harness.findByLabel<QComboBox>(caption);
    QVERIFY(list);
    // An entry with one before it and one after it to go to.
    list->setCurrentIndex(1);
    QVERIFY(list->count() > 2);
    Search search(*harness.buyoutFixture.manager, "A", harness.catalog);
    harness.form.saveTo(search);
    std::vector<FilterState> before;
    for (qsizetype index = 0; index < harness.catalog.size(); ++index) {
        before.push_back(search.filterStateAt(index));
    }
    const int changes = harness.immediateChanges + harness.delayedChanges;

    for (const int turn : {120, -120}) {
        const QPoint at = list->rect().center();
        QWheelEvent wheel(at,
                          list->mapToGlobal(at),
                          QPoint(),
                          QPoint(0, turn),
                          Qt::NoButton,
                          Qt::NoModifier,
                          Qt::NoScrollPhase,
                          false);
        QApplication::sendEvent(list, &wheel);
        QCOMPARE(list->currentIndex(), 1);
    }
    QCOMPARE(harness.immediateChanges + harness.delayedChanges, changes);
    harness.form.saveTo(search);
    for (qsizetype index = 0; index < harness.catalog.size(); ++index) {
        QVERIFY(search.filterStateAt(index) == before.at(static_cast<size_t>(index)));
    }
}

void SearchFormTest::minMaxFormAdapterRoundTrip()
{
    SearchHarness harness;
    auto *critMin = harness.findByLabel<QLineEdit>("Critical Chance", [](const QLineEdit *edit) {
        return edit->placeholderText() == "min";
    });
    auto *critMax = harness.findByLabel<QLineEdit>("Critical Chance", [](const QLineEdit *edit) {
        return edit->placeholderText() == "max";
    });
    QVERIFY(critMin);
    QVERIFY(critMax);
    const qsizetype critIndex = findMinMaxFilterIndex(harness.catalog, "Critical Chance");
    QVERIFY(critIndex >= 0);

    QCOMPARE(harness.immediateChanges, 0);
    QCOMPARE(harness.delayedChanges, 0);
    critMin->setFocus();
    QTest::keyClick(critMin, Qt::Key_1);
    QCOMPARE(harness.immediateChanges, 0);
    QCOMPARE(harness.delayedChanges, 1);

    critMin->setText("garbage");
    critMax->setText("12.5");
    Search searchA(*harness.buyoutFixture.manager, "A", harness.catalog);
    harness.form.saveTo(searchA);

    // #270: text that is not a number leaves its bound unset, never 0.
    const auto &state = std::get<MinMaxState>(searchA.filterStateAt(critIndex));
    QVERIFY(!state.min.has_value());
    QVERIFY(state.max.has_value());
    QCOMPARE(*state.max, 12.5);
    QVERIFY(state.isActive());

    harness.form.reset();
    Search searchB(*harness.buyoutFixture.manager, "B", harness.catalog);
    harness.form.saveTo(searchB);
    harness.form.loadFrom(searchB);
    QCOMPARE(critMin->text(), "");
    QCOMPARE(critMax->text(), "");
    harness.form.loadFrom(searchA);

    QCOMPARE(critMin->text(), "");
    QCOMPARE(critMax->text(), "12.5");
    QCOMPARE(harness.immediateChanges, 0);
    QCOMPARE(harness.delayedChanges, 1);

    // #766: every digit is shown, because the box is saved without an edit.
    const FilterState exact = MinMaxState{.min = 1.500001, .max = 100000};
    searchA.setFilterState(critIndex, exact);
    harness.form.loadFrom(searchA);
    QCOMPARE(critMin->text(), "1.500001");
    QCOMPARE(critMax->text(), "100000");
    harness.form.saveTo(searchA);
    QVERIFY(searchA.filterStateAt(critIndex) == exact);
}

// #763: a socket filter has six boxes, whose edits are applied when the user
// stops typing, as every number field's are.
void SearchFormTest::socketsFormAdapterRoundTrip()
{
    SearchHarness harness;
    const qsizetype socketsIndex = findSocketsFilterIndex(harness.catalog, SocketsScope::Item);
    const qsizetype groupsIndex = findSocketsFilterIndex(harness.catalog, SocketsScope::LinkGroup);
    QVERIFY(socketsIndex >= 0);
    QVERIFY(groupsIndex >= 0);

    const QStringList placeholders{"R", "G", "B", "W", "min", "max"};
    std::vector<QLineEdit *> sockets;
    std::vector<QLineEdit *> groups;
    for (const QString &placeholder : placeholders) {
        sockets.push_back(harness.box("Sockets", placeholder));
        groups.push_back(harness.box("Link Groups", placeholder));
        QVERIFY2(sockets.back(), qPrintable(placeholder));
        QVERIFY2(groups.back(), qPrintable(placeholder));
    }
    int edits = 0;
    for (const auto &boxes : {sockets, groups}) {
        for (QLineEdit *box : boxes) {
            QTest::keyClick(box, Qt::Key_1);
            QCOMPARE(harness.immediateChanges, 0);
            QCOMPARE(harness.delayedChanges, ++edits);
        }
    }

    const auto fill = [](const std::vector<QLineEdit *> &boxes, const QStringList &texts) {
        for (size_t index = 0; index < boxes.size(); ++index) {
            boxes[index]->setText(texts.at(static_cast<qsizetype>(index)));
        }
    };
    const auto texts = [](const std::vector<QLineEdit *> &boxes) {
        QStringList shown;
        for (const QLineEdit *box : boxes) {
            shown.append(box->text());
        }
        return shown;
    };
    fill(sockets, {"garbage", "2", "", "1", "3", "5%"});
    fill(groups, {"1", "", "3", "", "", "6"});

    Search searchA(*harness.buyoutFixture.manager, "A", harness.catalog);
    harness.form.saveTo(searchA);

    // #270: text that is not a number leaves its box unset, never 0.
    const SocketsState socketsState{.g = 2, .w = 1, .min = 3};
    const SocketsState groupsState{.r = 1, .b = 3, .max = 6};
    QVERIFY(std::get<SocketsState>(searchA.filterStateAt(socketsIndex)) == socketsState);
    QVERIFY(std::get<SocketsState>(searchA.filterStateAt(groupsIndex)) == groupsState);

    harness.form.reset();
    Search searchB(*harness.buyoutFixture.manager, "B", harness.catalog);
    harness.form.saveTo(searchB);
    QVERIFY(!isActive(searchB.filterStateAt(socketsIndex)));
    QVERIFY(!isActive(searchB.filterStateAt(groupsIndex)));

    harness.form.loadFrom(searchA);
    QCOMPARE(texts(sockets), QStringList({"", "2", "", "1", "3", ""}));
    QCOMPARE(texts(groups), QStringList({"1", "", "3", "", "", "6"}));

    // Every digit is shown, because the box is saved without an edit.
    const FilterState exact = SocketsState{.r = 1234567, .min = 5.000001};
    searchA.setFilterState(socketsIndex, exact);
    harness.form.loadFrom(searchA);
    harness.form.saveTo(searchA);
    QVERIFY(searchA.filterStateAt(socketsIndex) == exact);

    // Neither a reset nor a load is an edit.
    QCOMPARE(harness.immediateChanges, 0);
    QCOMPARE(harness.delayedChanges, edits);
}

// #763: a colour's letter is gone once its box is filled, so the tool tip says
// the colour. Text that is not a number has its own tip for as long as it is
// there.
void SearchFormTest::colourBoxSaysItsColour()
{
    SearchHarness harness;
    const std::vector<std::pair<QString, QString>> rows{{"Sockets", ""},
                                                        {"Link Groups", " in one link group"}};
    const std::vector<std::pair<QString, QString>> colours{{"R", "Red"},
                                                           {"G", "Green"},
                                                           {"B", "Blue"},
                                                           {"W", "White"}};
    for (const auto &[row, where] : rows) {
        for (const auto &[letter, colour] : colours) {
            QLineEdit *box = harness.box(row, letter);
            QVERIFY(box);
            const QString tip = colour + " sockets, at least" + where;
            QCOMPARE(box->toolTip(), tip);
            box->setText("2");
            QCOMPARE(box->toolTip(), tip);
            box->setText("x");
            QVERIFY(box->toolTip().startsWith("Not a whole number"));
            box->setText("3");
            QCOMPARE(box->toolTip(), tip);
            box->setText("x");
            harness.form.reset();
            QCOMPARE(box->toolTip(), tip);
        }
    }
}

void SearchFormTest::modsEditSurvivesTabSwitchBeforeDebouncedRefresh()
{
    SearchHarness harness(QStringList{"Saved mod"});
    const ItemLocation tab = makeTestStashLocation("stash-a", "Alpha Tab", 0);
    harness.buyoutFixture.manager->setStashTabLocations({tab});

    Items items;
    items.push_back(makeFormItem("alpha-item", "Alpha Bite", tab));
    items.push_back(makeFormItem("beta-item", "Beta Guard", tab));

    const qsizetype modsIndex = findModsFilterIndex(harness.catalog);
    QVERIFY(modsIndex >= 0);

    Search searchA(*harness.buyoutFixture.manager, "A", harness.catalog);
    Search searchB(*harness.buyoutFixture.manager, "B", harness.catalog);
    harness.form.saveTo(searchA);
    searchA.filterItems(items);
    QCOMPARE(searchA.items().size(), 2);

    // Edit a mod row on A. Neither test item carries the mod, so A should end
    // up matching nothing.
    auto *addButton = harness.host.findChild<QPushButton *>("modsAddButton");
    QVERIFY(addButton);
    addButton->click();
    QLineEdit *box = modNameBox(harness.host);
    QVERIFY(box);
    QVERIFY(chooseModName(box, "Saved mod"));
    QCOMPARE(std::get<ModsState>(searchA.filterStateAt(modsIndex)).groups.front().rows.front().mod,
             "Saved mod");

    // Switch to B before the debounced refresh fires, then come back to A. The
    // tab-change path never re-runs the filters on its own.
    harness.form.loadFrom(searchB);
    harness.form.loadFrom(searchA);
    searchA.setRefreshReason(Search::RefreshReason::TabChanged);
    searchA.filterItems(items);

    QCOMPARE(searchA.items().size(), 0);
    QCOMPARE(searchA.getCaption(), "A [0]");
}

// #541: adding a Mods row and typing in it writes nothing at the info level,
// the level Acquisition logs at by default. Its matching wrote one line per
// row added and one per refilter of the list.
void SearchFormTest::typingAModLogsNothingAtInfo()
{
    SearchHarness harness(QStringList{"+# to maximum Life", "#% increased maximum Life"});

    // The default logger is replaced, never its sinks (F42), and restored.
    std::ostringstream output;
    const auto previous = spdlog::default_logger();
    auto logger = std::make_shared<spdlog::logger>("searchform-log-capture",
                                                   std::make_shared<spdlog::sinks::ostream_sink_mt>(
                                                       output));
    logger->set_level(spdlog::level::info);
    logger->set_pattern("%v");
    spdlog::set_default_logger(logger);
    const auto restore = qScopeGuard([&] { spdlog::set_default_logger(previous); });

    auto *addButton = harness.host.findChild<QPushButton *>("modsAddButton");
    QVERIFY(addButton);
    addButton->click();
    QLineEdit *box = modNameBox(harness.host);
    QVERIFY(box);
    QTest::keyClicks(box, "~max life");
    QVERIFY(!offeredNames(box).isEmpty()); // the list was filtered

    logger->flush();
    QCOMPARE(QString::fromStdString(output.str()), QString());
}

// #541: the list follows what is typed at once, with no wait, and offers
// the best names first (ModNameList::matches), the first highlighted. A
// box emptied offers nothing. Names of the game data.
void SearchFormTest::typingAModOffersTheBestNamesAtOnce()
{
    SearchHarness harness(QStringList{"#% increased maximum Life",
                                      "#% less Life",
                                      "+# to maximum Life",
                                      "+# to maximum Mana"});
    auto *addButton = harness.host.findChild<QPushButton *>("modsAddButton");
    QVERIFY(addButton);
    addButton->click();
    QLineEdit *box = modNameBox(harness.host);
    QVERIFY(box);

    typeInto(box, "~life");
    QCOMPARE(offeredNames(box),
             QStringList({"#% less Life", "+# to maximum Life", "#% increased maximum Life"}));
    QCOMPARE(highlightedName(box), "#% less Life");

    typeInto(box, " max");
    QCOMPARE(offeredNames(box), QStringList({"+# to maximum Life", "#% increased maximum Life"}));
    QCOMPARE(highlightedName(box), "+# to maximum Life");

    for (int i = 0; i < 9; ++i) {
        QTest::keyClick(keyReceiver(box), Qt::Key_Backspace);
    }
    QCOMPARE(box->text(), "");
    QCOMPARE(offeredNames(box), QStringList());
}

// #541: moving through the list is not typing. The box keeps what was
// typed while a name is highlighted, the list keeps its names, and the
// search is not changed. Return puts the highlighted name in the box and
// the search, and closes the list without opening it again on that name.
// Tab chooses nothing: it closes the list and moves on, as leaving the box
// does, and the row keeps what was typed.
void SearchFormTest::movingThroughTheModListKeepsWhatWasTyped()
{
    SearchHarness harness(QStringList{"#% increased maximum Life",
                                      "#% less Life",
                                      "+# to maximum Life",
                                      "+# to maximum Mana"});
    const qsizetype modsIndex = findModsFilterIndex(harness.catalog);
    QVERIFY(modsIndex >= 0);
    Search search(*harness.buyoutFixture.manager, "A", harness.catalog);
    harness.form.saveTo(search);
    const auto heldMod = [&] {
        return std::get<ModsState>(search.filterStateAt(modsIndex)).groups.front().rows.front().mod;
    };
    auto *addButton = harness.host.findChild<QPushButton *>("modsAddButton");
    QVERIFY(addButton);
    addButton->click();
    QLineEdit *box = modNameBox(harness.host);
    QVERIFY(box);

    typeInto(box, "~max life");
    const QStringList offered = offeredNames(box);
    QCOMPARE(offered, QStringList({"+# to maximum Life", "#% increased maximum Life"}));
    const int changes = harness.delayedChanges;

    pressInList(box, Qt::Key_Down);
    QCOMPARE(highlightedName(box), "#% increased maximum Life");
    QCOMPARE(box->text(), "~max life");
    QCOMPARE(offeredNames(box), offered);
    pressInList(box, Qt::Key_Up);
    QCOMPARE(highlightedName(box), "+# to maximum Life");
    QCOMPARE(box->text(), "~max life");
    QCOMPARE(offeredNames(box), offered);
    QCOMPARE(heldMod(), "~max life");
    QCOMPARE(harness.delayedChanges, changes);

    pressInList(box, Qt::Key_Return);
    QCOMPARE(box->text(), "+# to maximum Life");
    QCOMPARE(heldMod(), "+# to maximum Life");
    QCOMPARE(harness.delayedChanges, changes + 1);
    QCOMPARE(offeredNames(box), QStringList());

    box->selectAll();
    typeInto(box, "~max life");
    QCOMPARE(highlightedName(box), "+# to maximum Life");
    pressInList(box, Qt::Key_Tab);
    QCOMPARE(offeredNames(box), QStringList());
    QVERIFY(!box->hasFocus());
    QCOMPARE(box->text(), "~max life");
    QCOMPARE(heldMod(), "~max life");
}

// #541: the list shows the first OFFERED_NAMES names of their order, never
// all that match.
void SearchFormTest::modListOffersAtMostItsLimit()
{
    QStringList names;
    for (int i = 0; i < ModsFilterForm::OFFERED_NAMES + 10; ++i) {
        names << QString("Socketed %1").arg(i, 4, 10, QChar('0'));
    }
    SearchHarness harness(names);
    auto *addButton = harness.host.findChild<QPushButton *>("modsAddButton");
    QVERIFY(addButton);
    addButton->click();
    QLineEdit *box = modNameBox(harness.host);
    QVERIFY(box);

    typeInto(box, "socketed");
    const QStringList offered = offeredNames(box);
    QCOMPARE(offered.size(), ModsFilterForm::OFFERED_NAMES);
    QCOMPARE(offered.front(), "Socketed 0000");
    QCOMPARE(offered.back(), names.at(ModsFilterForm::OFFERED_NAMES - 1));
}

// Adding a row and restoring one are not typing: neither opens a list, and
// a restored row changes no search.
void SearchFormTest::restoredModRowOpensNoList()
{
    SearchHarness harness(QStringList{"Default mod", "Saved mod"});
    const qsizetype modsIndex = findModsFilterIndex(harness.catalog);
    QVERIFY(modsIndex >= 0);
    Search searchA(*harness.buyoutFixture.manager, "A", harness.catalog);
    harness.form.saveTo(searchA);

    auto *addButton = harness.host.findChild<QPushButton *>("modsAddButton");
    QVERIFY(addButton);
    addButton->click();
    QLineEdit *box = modNameBox(harness.host);
    QVERIFY(box);
    QCOMPARE(offeredNames(box), QStringList());

    searchA.setFilterState(modsIndex,
                           ModsState{
                               {StatGroup{StatGroupType::And,
                                          {ModRow{"Saved mod", std::nullopt, std::nullopt}}}}});
    harness.immediateChanges = 0;
    harness.delayedChanges = 0;
    harness.form.loadFrom(searchA);
    box = modNameBox(harness.host);
    QVERIFY(box);
    QCOMPARE(box->text(), "Saved mod");
    QCOMPARE(offeredNames(box), QStringList());
    QCOMPARE(harness.immediateChanges, 0);
    QCOMPARE(harness.delayedChanges, 0);
}

void SearchFormTest::modsFormAdapterRoundTrip()
{
    SearchHarness harness(QStringList{"Default mod", "Saved mod"});
    const qsizetype modsIndex = findModsFilterIndex(harness.catalog);
    QVERIFY(modsIndex >= 0);
    auto *addButton = harness.host.findChild<QPushButton *>("modsAddButton");
    QVERIFY(addButton);
    QCOMPARE(addButton->text(), "+ Add Stat Filter");
    const auto rowCount = [&] { return harness.host.findChildren<QWidget *>("modsRow").size(); };
    QCOMPARE(rowCount(), 0);

    Search searchA(*harness.buyoutFixture.manager, "A", harness.catalog);
    harness.form.saveTo(searchA);

    harness.immediateChanges = 0;
    harness.delayedChanges = 0;
    addButton->click();
    QCOMPARE(harness.immediateChanges, 0);
    QCOMPARE(harness.delayedChanges, 1);

    const auto &blankState = std::get<ModsState>(searchA.filterStateAt(modsIndex));
    QCOMPARE(blankState.groups.front().rows.size(), 1);
    QVERIFY(blankState.groups.front().rows.front().mod.isEmpty());
    // #271: the blank row is saved (F36(a)) but filters nothing.
    QVERIFY(!blankState.isActive());
    QCOMPARE(rowCount(), 1);

    // F36(a): adding a blank row saves it before a tab switch can rebuild the form.
    Search searchB(*harness.buyoutFixture.manager, "B", harness.catalog);
    harness.form.loadFrom(searchB);
    QCOMPARE(rowCount(), 0);
    harness.form.loadFrom(searchA);
    QLineEdit *box = modNameBox(harness.host);
    QVERIFY(box);
    QCOMPARE(box->text(), "");
    QCOMPARE(rowCount(), 1);

    // F36(b): rebuilt rows show their state value rather than the model's first entry.
    searchA.setFilterState(modsIndex,
                           ModsState{
                               {StatGroup{StatGroupType::And, {ModRow{"Saved mod", 1.0, 2.0}}}}});
    harness.form.loadFrom(searchB);
    QCOMPARE(rowCount(), 0);
    harness.form.loadFrom(searchA);
    box = modNameBox(harness.host);
    QVERIFY(box);
    QCOMPARE(box->text(), "Saved mod");
    QCOMPARE(rowCount(), 1);

    // Row edits and deletes keep the existing delayed, not immediate, refresh path.
    harness.immediateChanges = 0;
    harness.delayedChanges = 0;
    QVERIFY(chooseModName(box, "Default mod"));
    QCOMPARE(harness.immediateChanges, 0);
    QVERIFY(harness.delayedChanges > 0);
    QCOMPARE(std::get<ModsState>(searchA.filterStateAt(modsIndex)).groups.front().rows.front().mod,
             "Default mod");
    const int delayedBeforeDelete = harness.delayedChanges;

    auto *deleteButton = harness.host.findChild<QPushButton *>("modsRowDelete");
    QVERIFY(deleteButton);
    deleteButton->click();
    QCOMPARE(harness.immediateChanges, 0);
    QCOMPARE(harness.delayedChanges, delayedBeforeDelete + 1);
    QVERIFY(std::get<ModsState>(searchA.filterStateAt(modsIndex)).groups.front().rows.empty());

    // F36(c): the rows shown are the current search's.
    QCOMPARE(rowCount(), 0);
    harness.form.loadFrom(searchB);
    QCOMPARE(rowCount(), 0);
}

void SearchFormTest::modsFormAdapterFreeTextPersistsAndRestores()
{
    SearchHarness harness(QStringList{"First mod", "Saved mod"});
    const qsizetype modsIndex = findModsFilterIndex(harness.catalog);
    QVERIFY(modsIndex >= 0);

    Search searchA(*harness.buyoutFixture.manager, "A", harness.catalog);
    Search searchB(*harness.buyoutFixture.manager, "B", harness.catalog);
    harness.form.saveTo(searchA);

    auto *addButton = harness.host.findChild<QPushButton *>("modsAddButton");
    QVERIFY(addButton);
    addButton->click();

    QLineEdit *box = modNameBox(harness.host);
    QVERIFY(box);
    QCOMPARE(box->text(), "");
    QTest::keyClicks(box, "Free typed mod");

    const auto &typedState = std::get<ModsState>(searchA.filterStateAt(modsIndex));
    QCOMPARE(typedState.groups.front().rows.size(), 1);
    QCOMPARE(typedState.groups.front().rows.front().mod, "Free typed mod");

    harness.form.loadFrom(searchB);
    harness.form.loadFrom(searchA);
    box = modNameBox(harness.host);
    QVERIFY(box);
    QCOMPARE(box->text(), "Free typed mod");

    searchA.setFilterState(modsIndex,
                           ModsState{
                               {StatGroup{StatGroupType::And,
                                          {ModRow{"Saved mod", std::nullopt, std::nullopt}}}}});
    harness.form.loadFrom(searchA);
    box = modNameBox(harness.host);
    QVERIFY(box);
    QCOMPARE(box->text(), "Saved mod");

    QVERIFY(chooseModName(box, "First mod"));
    QCOMPARE(std::get<ModsState>(searchA.filterStateAt(modsIndex)).groups.front().rows.front().mod,
             "First mod");
}

// A rare item with these mods, as the game sends them.
static std::shared_ptr<Item> makeItemWithMods(const QString &id, const QString &mods)
{
    const QByteArray json = QString(R"json({
        "baseType": "Leather Belt",
        "frameType": 2,
        "h": 1,
        "icon": "https://web.poecdn.com/image/test.png",
        "id": "%1",
        "identified": true,
        "ilvl": 84,
        "name": "Test Item",
        "typeLine": "Leather Belt",
        "verified": false,
        "w": 2,
        "x": 0,
        "y": 0,
        %2
    })json")
                                .arg(id, mods)
                                .toUtf8();
    return std::make_shared<Item>(makeTestItem(json.constData(), makeTestStashLocation()));
}

// A rare item with one enchant line.
static std::shared_ptr<Item> makeItemWithEnchant(const QString &id, const QString &line)
{
    return makeItemWithMods(id, QString(R"json("enchantMods": ["%1"])json").arg(line));
}

// A rare item with these explicit lines.
static std::shared_ptr<Item> makeItemWithExplicits(const QString &id, const QStringList &lines)
{
    QStringList mods;
    for (const QString &line : lines) {
        mods << QString(R"json({"description": "%1"})json").arg(line);
    }
    return makeItemWithMods(id, QString(R"json("explicitMods": [%1])json").arg(mods.join(',')));
}

// #541, ruled 2026-12-07: the row's list offers the names that more of the
// counted items have first, the first of them highlighted, and after them
// the names no item has. A row shows the name alone: no count, no values.
// An open list keeps its order until the next key, whatever is counted
// meanwhile. No game data is loaded, so each line is filed under its own
// text, which is here the name the game data has for it.
void SearchFormTest::typingAModOffersTheNamesOfMoreItemsFirst()
{
    SearchHarness harness(QStringList{"#% increased maximum Life",
                                      "Cannot Leech Life",
                                      "+# to maximum Life",
                                      "Regenerate # Life per second",
                                      "+# to maximum Mana"});
    auto *addButton = harness.host.findChild<QPushButton *>("modsAddButton");
    QVERIFY(addButton);
    addButton->click();
    QLineEdit *box = modNameBox(harness.host);
    QVERIFY(box);

    // Before any item is counted, the rank by word starts and length.
    typeInto(box, "~life");
    const QStringList uncounted = {"Cannot Leech Life",
                                   "+# to maximum Life",
                                   "#% increased maximum Life",
                                   "Regenerate # Life per second"};
    QCOMPARE(offeredNames(box), uncounted);

    harness.modNameList.countItems({
        makeItemWithExplicits("regen", {"Regenerate 30 Life per second"}),
        makeItemWithExplicits("regen-and-life",
                              {"+92 to maximum Life", "Regenerate 12.5 Life per second"}),
        makeItemWithExplicits("life", {"+75 to maximum Life", "8% increased maximum Life"}),
        makeItemWithExplicits("regen-too", {"Regenerate 7.2 Life per second"}),
    });
    QCOMPARE(offeredNames(box), uncounted);
    QCOMPARE(highlightedName(box), "Cannot Leech Life");

    QTest::keyClick(keyReceiver(box), Qt::Key_Backspace);
    QCOMPARE(box->text(), "~lif");
    QCOMPARE(offeredNames(box),
             QStringList({"Regenerate # Life per second",
                          "+# to maximum Life",
                          "#% increased maximum Life",
                          "Cannot Leech Life"}));
    QCOMPARE(highlightedName(box), "Regenerate # Life per second");

    typeInto(box, "e max");
    QCOMPARE(offeredNames(box), QStringList({"+# to maximum Life", "#% increased maximum Life"}));
    QCOMPARE(highlightedName(box), "+# to maximum Life");
}

// #429: the own-text names of loaded items join the list while mod rows are
// in use. A row keeps what it holds, typed or chosen, and the search keeps
// its mod; the new names can be chosen. No game data is loaded, so each
// line is its own name.
void SearchFormTest::modsRowKeepsWhatItHoldsWhenNamesJoinTheList()
{
    SearchHarness harness(QStringList{"First mod", "Saved mod"});
    const qsizetype modsIndex = findModsFilterIndex(harness.catalog);
    QVERIFY(modsIndex >= 0);

    Search search(*harness.buyoutFixture.manager, "A", harness.catalog);
    harness.form.saveTo(search);
    const auto heldMod = [&] {
        return std::get<ModsState>(search.filterStateAt(modsIndex)).groups.front().rows.front().mod;
    };

    auto *addButton = harness.host.findChild<QPushButton *>("modsAddButton");
    QVERIFY(addButton);
    addButton->click();
    QLineEdit *box = modNameBox(harness.host);
    QVERIFY(box);
    QTest::keyClicks(box, "Free typed mod");
    QCOMPARE(heldMod(), "Free typed mod");

    harness.modNameList.addOwnTextNames(
        {makeItemWithEnchant("typed", "Allocates [totem_ranged_notable2670|Watchtowers]")});
    QCOMPARE(box->text(), "Free typed mod");
    QCOMPARE(heldMod(), "Free typed mod");
    QVERIFY(harness.modNameList.contains("Allocates Watchtowers"));

    QVERIFY(chooseModName(box, "Saved mod"));
    QCOMPARE(heldMod(), "Saved mod");
    harness.modNameList.addOwnTextNames(
        {makeItemWithEnchant("chosen",
                             "Added Small Passive Skills grant: 12% increased Totem Damage")});
    QCOMPARE(box->text(), "Saved mod");
    QCOMPARE(heldMod(), "Saved mod");
    // The two given, and each line's text with and without its source.
    QCOMPARE(harness.modNameList.size(), 6);

    QVERIFY(chooseModName(box, "Allocates Watchtowers"));
    QCOMPARE(heldMod(), "Allocates Watchtowers");
}

// #271: a mods row whose text is only whitespace is the same as a row with
// no mod chosen — inactive, and it rejects nothing. Text that names no mod
// still filters.
void SearchFormTest::modsFormAdapterBlankTextChoosesNoMod()
{
    SearchHarness harness(QStringList{"First mod"});
    const qsizetype modsIndex = findModsFilterIndex(harness.catalog);
    QVERIFY(modsIndex >= 0);

    Search search(*harness.buyoutFixture.manager, "A", harness.catalog);
    harness.form.saveTo(search);
    auto *addButton = harness.host.findChild<QPushButton *>("modsAddButton");
    QVERIFY(addButton);
    addButton->click();
    QLineEdit *lineEdit = modNameBox(harness.host);
    QVERIFY(lineEdit);

    QTest::keyClicks(lineEdit, "   ");
    {
        const auto &state = std::get<ModsState>(search.filterStateAt(modsIndex));
        QCOMPARE(state.groups.front().rows.size(), 1);
        QVERIFY(state.groups.front().rows.front().mod.isEmpty());
        QVERIFY(!state.isActive());
    }

    QTest::keyClicks(lineEdit, "not a mod");
    const auto &state = std::get<ModsState>(search.filterStateAt(modsIndex));
    QCOMPARE(state.groups.front().rows.front().mod, "not a mod");
    QVERIFY(state.isActive());
}

// #270: a min field, a colour field and a mod-value field holding text
// that is not a number leave their bound unset — the filter stays inactive,
// the mod row keeps no bound — and show the text marked (red, with a
// tooltip saying what is accepted). Valid text, a decimal comma included,
// sets the bound and clears the mark.
void SearchFormTest::numberFieldsRejectTextThatIsNotANumber()
{
    SearchHarness harness(QStringList{"First mod"});
    auto *critMin = harness.findByLabel<QLineEdit>("Critical Chance", [](const QLineEdit *edit) {
        return edit->placeholderText() == "min";
    });
    auto *socketR = harness.box("Sockets", "R");
    auto *groupsW = harness.box("Link Groups", "W");
    auto *groupsMax = harness.box("Link Groups", "max");
    QVERIFY(critMin && socketR && groupsW && groupsMax);
    const qsizetype critIndex = findMinMaxFilterIndex(harness.catalog, "Critical Chance");
    const qsizetype socketsIndex = findSocketsFilterIndex(harness.catalog, SocketsScope::Item);
    const qsizetype modsIndex = findModsFilterIndex(harness.catalog);
    QVERIFY(critIndex >= 0 && socketsIndex >= 0 && modsIndex >= 0);

    auto *addButton = harness.host.findChild<QPushButton *>("modsAddButton");
    QVERIFY(addButton);
    addButton->click();
    QLineEdit *box = modNameBox(harness.host);
    QVERIFY(box);
    box->setText("First mod");
    auto *modMin = harness.host.findChild<QLineEdit *>("modsRowMin");
    QVERIFY(modMin);

    const auto marked = [](const QLineEdit *edit) {
        return !edit->toolTip().isEmpty() && !edit->styleSheet().isEmpty();
    };

    critMin->setText("5%");
    socketR->setText("abc");
    groupsW->setText("1.5");
    groupsMax->setText("6l");
    modMin->setText("1,000");
    Search search(*harness.buyoutFixture.manager, "A", harness.catalog);
    harness.form.saveTo(search);
    {
        const auto &crit = std::get<MinMaxState>(search.filterStateAt(critIndex));
        QVERIFY(!crit.min.has_value());
        QVERIFY(!crit.isActive());
        const auto &sockets = std::get<SocketsState>(search.filterStateAt(socketsIndex));
        QVERIFY(!sockets.r.has_value());
        QVERIFY(!sockets.isActive());
        const auto &mods = std::get<ModsState>(search.filterStateAt(modsIndex));
        QCOMPARE(mods.groups.front().rows.size(), 1);
        QVERIFY(!mods.groups.front().rows.front().min.has_value());
    }
    QVERIFY(marked(critMin));
    QVERIFY(marked(socketR));
    QVERIFY(marked(groupsW));
    QVERIFY(marked(groupsMax));
    QVERIFY(marked(modMin));

    critMin->setText("0,5");
    socketR->setText(" 2 ");
    groupsW->setText("1");
    groupsMax->setText("6");
    modMin->setText("-3");
    harness.form.saveTo(search);
    const auto &crit = std::get<MinMaxState>(search.filterStateAt(critIndex));
    QCOMPARE(crit.min, std::optional<double>(0.5));
    const auto &sockets = std::get<SocketsState>(search.filterStateAt(socketsIndex));
    QCOMPARE(sockets.r, std::optional<int>(2));
    const auto &mods = std::get<ModsState>(search.filterStateAt(modsIndex));
    QCOMPARE(mods.groups.front().rows.front().min, std::optional<double>(-3.0));
    QVERIFY(!marked(critMin));
    QVERIFY(!marked(socketR));
    QVERIFY(!marked(groupsW));
    QVERIFY(!marked(groupsMax));
    QVERIFY(!marked(modMin));
}

// The list a mods row opens, after typing `text` into the row of a form
// `width` pixels wide. Null if the list did not open.
static QAbstractItemView *openModsNameList(SearchHarness &harness, int width, const QString &text)
{
    harness.host.resize(width, 400);
    harness.host.show();
    if (!QTest::qWaitForWindowExposed(&harness.host)) {
        return nullptr;
    }
    auto *addButton = harness.host.findChild<QPushButton *>("modsAddButton");
    if (!addButton) {
        return nullptr;
    }
    addButton->click();
    QCoreApplication::processEvents(); // lays the row out
    QLineEdit *box = modNameBox(harness.host);
    QCompleter *completer = modNameCompleter(box);
    if (!completer) {
        return nullptr;
    }
    QTest::keyClicks(box, text);
    QAbstractItemView *list = completer->popup();
    return list->isVisible() ? list : nullptr;
}

// #424. The names #421 added share their first 38 characters, and the filter
// panel is narrower than that: a list as wide as the box showed the same cut
// text for every one of them.
void SearchFormTest::modsNameListIsAsWideAsItsLongestName()
{
    SearchHarness harness(QStringList{
        "Socketed Gems are Supported by Level # Added Fire Damage Support",
        "Socketed Gems are Supported by Level # Spell Totem Support",
        "+# to maximum Life",
    });
    QAbstractItemView *list = openModsNameList(harness, 220, "Socketed");
    QVERIFY(list);

    const QLineEdit *box = modNameBox(harness.host);
    QCOMPARE(list->model()->rowCount(), 2);
    const int longest = list->sizeHintForColumn(0);
    // The case is only this one if the names do not fit the box.
    QVERIFY2(longest > box->width(),
             qPrintable(
                 QString("the names need %1 and the box is %2 wide").arg(longest).arg(box->width())));
    QVERIFY2(list->viewport()->width() >= longest,
             qPrintable(QString("the names need %1 and the list shows %2")
                            .arg(longest)
                            .arg(list->viewport()->width())));
}

// The game data has names of 387 characters. The list does not leave the
// screen for them.
void SearchFormTest::modsNameListStopsAtTheScreenEdge()
{
    SearchHarness harness(QStringList{QString("Socketed %1").arg(QString(600, 'm'))});
    QAbstractItemView *list = openModsNameList(harness, 220, "Socketed");
    QVERIFY(list);

    const QLineEdit *box = modNameBox(harness.host);
    const QRect screen = box->screen()->availableGeometry();
    QVERIFY(list->sizeHintForColumn(0) > screen.width());
    const QRect shown = list->frameGeometry();
    QVERIFY2(shown.right() <= screen.right(),
             qPrintable(QString("the list ends at %1 and the screen at %2")
                            .arg(shown.right())
                            .arg(screen.right())));
    // Still wider than the box: as wide as the screen allows.
    QVERIFY(shown.width() > box->width());
}

// Measuring takes time a name at a time, so only the first rows set the
// width; a longer name further down is cut off until more is typed. No list
// shown today is that long (see SearchComboCompleter::complete).
void SearchFormTest::nameListMeasuresOnlyItsFirstRows()
{
    QStringList names;
    for (int i = 0; i < SearchComboCompleter::MEASURED_ROWS; ++i) {
        names << QString("Socketed %1").arg(i, 4, 10, QChar('0'));
    }
    const QString last = "Socketed z, and a name much wider than the box and the others";
    names << last;
    QStringListModel model(names);
    QLineEdit box;
    box.resize(120, box.sizeHint().height());
    box.show();
    QVERIFY(QTest::qWaitForWindowExposed(&box));
    SearchComboCompleter completer(&model);
    completer.setCompletionMode(QCompleter::UnfilteredPopupCompletion);
    completer.setWidget(&box);
    completer.complete();
    QAbstractItemView *list = completer.popup();
    QVERIFY(list->isVisible());

    const QAbstractItemModel *shown = list->model();
    QCOMPARE(shown->rowCount(), SearchComboCompleter::MEASURED_ROWS + 1);
    const QModelIndex first = shown->index(0, 0);
    const QModelIndex beyond = shown->index(SearchComboCompleter::MEASURED_ROWS, 0);
    QCOMPARE(beyond.data().toString(), last);
    QVERIFY(list->viewport()->width() >= list->sizeHintForIndex(first).width());
    QVERIFY(list->viewport()->width() < list->sizeHintForIndex(beyond).width());
}

void SearchFormTest::modsFormAdapterDisconnectsOnDestruction()
{
    QWidget host;
    QVBoxLayout layout{&host};
    QObject receiver;
    int delayedChanges = 0;
    int stateChanges = 0;
    const FilterCallbacks callbacks{
        &receiver,
        [] {},
        [&delayedChanges] { ++delayedChanges; },
    };
    QPushButton *addButton = nullptr;
    ModNameList modNames;
    {
        auto form = std::make_unique<ModsFilterForm>(&layout,
                                                     modNames,
                                                     callbacks,
                                                     RefreshMode::Debounced,
                                                     [&stateChanges] { ++stateChanges; });
        addButton = host.findChild<QPushButton *>("modsAddGroupButton");
        QVERIFY(addButton);
    }

    addButton->click();
    QCOMPARE(stateChanges, 0);
    QCOMPARE(delayedChanges, 0);
}

// The widgets named `name` in the form, in the order of the groups and rows.
template<typename Widget>
static QList<Widget *> named(const SearchHarness &harness, const QString &name)
{
    return harness.host.findChildren<Widget *>(name);
}

// #765: a new form has one empty And group. Adding and removing a group or a
// row, and changing a group's type, are written into the search at once and
// filter it after the delay. The last group can be removed, and one added.
void SearchFormTest::statGroupsAreAddedTypedAndRemoved()
{
    SearchHarness harness;
    const qsizetype modsIndex = findModsFilterIndex(harness.catalog);
    QVERIFY(modsIndex >= 0);
    Search search(*harness.buyoutFixture.manager, "A", harness.catalog);
    harness.form.loadFrom(search);
    const auto groups = [&] { return std::get<ModsState>(search.filterStateAt(modsIndex)).groups; };
    QCOMPARE(named<QWidget>(harness, "modsGroup").size(), 1);
    harness.form.saveTo(search);
    QCOMPARE(groups(), std::vector{StatGroup{}});

    auto *addGroup = harness.host.findChild<QPushButton *>("modsAddGroupButton");
    QVERIFY(addGroup);
    QCOMPARE(addGroup->text(), "+ Add Stat Group");
    addGroup->click();
    QCOMPARE(harness.delayedChanges, 1);
    QCOMPARE(groups().size(), 2);

    // A row is added to the group whose button it is.
    named<QPushButton>(harness, "modsAddButton").at(1)->click();
    QTest::keyClicks(modNameBox(harness.host), "Some mod");
    QTest::keyClicks(harness.host.findChild<QLineEdit *>("modsRowMin"), "7");
    const std::vector<ModRow> rows{ModRow{"Some mod", 7.0, std::nullopt}};
    QCOMPARE(groups().at(0).rows, std::vector<ModRow>{});
    QCOMPARE(groups().at(1).rows, rows);

    // Another type, the same rows.
    auto *type = named<QComboBox>(harness, "modsGroupType").at(1);
    const std::vector<std::pair<QString, StatGroupType>> types{{"Not", StatGroupType::Not},
                                                               {"If", StatGroupType::If},
                                                               {"Count", StatGroupType::Count},
                                                               {"Weighted Sum v2",
                                                                StatGroupType::WeightedSum},
                                                               {"And", StatGroupType::And}};
    QCOMPARE(type->count(), static_cast<int>(types.size()));
    for (const auto &[text, expected] : types) {
        const int before = harness.delayedChanges;
        type->setCurrentText(text);
        QCOMPARE(harness.delayedChanges, before + 1);
        QCOMPARE(groups().at(1).type, expected);
        QCOMPARE(groups().at(1).rows, rows);
    }

    named<QPushButton>(harness, "modsGroupDelete").at(0)->click();
    QCOMPARE(groups().size(), 1);
    QCOMPARE(groups().at(0).rows, rows);
    named<QPushButton>(harness, "modsGroupDelete").at(0)->click();
    QCOMPARE(groups().size(), 0);
    QCOMPARE(named<QWidget>(harness, "modsGroup").size(), 0);
    QCOMPARE(named<QWidget>(harness, "modsRow").size(), 0);
    addGroup->click();
    QCOMPARE(groups(), std::vector{StatGroup{}});
    QCOMPARE(harness.immediateChanges, 0);

    // A reset is one empty And group again.
    named<QPushButton>(harness, "modsGroupDelete").at(0)->click();
    harness.form.reset();
    harness.form.saveTo(search);
    QCOMPARE(groups(), std::vector{StatGroup{}});
}

// #765: a Count and a Weighted Sum have bounds, and the rows of a Weighted
// Sum weights. What was typed is kept while another type hides it.
void SearchFormTest::statGroupShowsTheFieldsOfItsType()
{
    SearchHarness harness;
    const qsizetype modsIndex = findModsFilterIndex(harness.catalog);
    QVERIFY(modsIndex >= 0);
    Search search(*harness.buyoutFixture.manager, "A", harness.catalog);
    harness.form.loadFrom(search);
    auto *addRow = harness.host.findChild<QPushButton *>("modsAddButton");
    auto *type = harness.host.findChild<QComboBox *>("modsGroupType");
    auto *groupMin = harness.host.findChild<QLineEdit *>("modsGroupMin");
    auto *groupMax = harness.host.findChild<QLineEdit *>("modsGroupMax");
    QVERIFY(addRow && type && groupMin && groupMax);
    const auto shown = [&] {
        QStringList names;
        for (const char *name : {"modsGroupMin", "modsGroupMax", "modsRowWeight", "modsRowMin"}) {
            for (auto *box : named<QLineEdit>(harness, name)) {
                if (box->isVisibleTo(&harness.host)) {
                    names << name;
                }
            }
        }
        return names;
    };

    addRow->click();
    QCOMPARE(shown(), QStringList({"modsRowMin"}));
    type->setCurrentText("Count");
    QCOMPARE(shown(), QStringList({"modsGroupMin", "modsGroupMax", "modsRowMin"}));
    type->setCurrentText("Weighted Sum v2");
    addRow->click();
    QCOMPARE(shown(),
             QStringList({"modsGroupMin",
                          "modsGroupMax",
                          "modsRowWeight",
                          "modsRowWeight",
                          "modsRowMin",
                          "modsRowMin"}));

    QTest::keyClicks(groupMin, "1,5");
    QTest::keyClicks(groupMax, "9%");
    QTest::keyClicks(harness.host.findChild<QLineEdit *>("modsRowWeight"), "-2");
    type->setCurrentText("Not");
    QCOMPARE(shown(), QStringList({"modsRowMin", "modsRowMin"}));
    const auto &group = std::get<ModsState>(search.filterStateAt(modsIndex)).groups.front();
    QCOMPARE(group.min, std::optional<double>(1.5));
    // #270: text that is not a number is no bound, and is marked.
    QCOMPARE(group.max, std::optional<double>());
    QVERIFY(groupMax->toolTip().startsWith("Not a number"));
    QCOMPARE(group.rows.front().weight, std::optional<double>(-2.0));
}

// #765: a search's groups come back as they were, and loading them is no
// edit.
void SearchFormTest::statGroupsRoundTrip()
{
    SearchHarness harness;
    const qsizetype modsIndex = findModsFilterIndex(harness.catalog);
    QVERIFY(modsIndex >= 0);
    Search search(*harness.buyoutFixture.manager, "A", harness.catalog);
    Search other(*harness.buyoutFixture.manager, "B", harness.catalog);
    const ModsState state{
        {StatGroup{StatGroupType::WeightedSum,
                   {ModRow{"First", 100000, 200000, 300000},
                    ModRow{"Third", 1.0, 2.0, 0.1234567},
                    ModRow{"Second", 3.0, {}, {}, false}},
                   400000,
                   1234567.5},
         StatGroup{},
         StatGroup{StatGroupType::Count, {ModRow{"Third", {}, {}}, ModRow{}}, {}, 1.0, false}}};
    search.setFilterState(modsIndex, state);
    harness.form.loadFrom(search);

    // Every digit, and no exponent, in a row's boxes and in a group's.
    QStringList texts;
    for (const auto *box : harness.host.findChildren<QLineEdit *>()) {
        texts << box->text();
    }
    for (const char *text : {"100000", "200000", "300000", "400000", "1234567.5", "0.1234567"}) {
        QVERIFY2(texts.contains(text), text);
    }

    harness.form.loadFrom(other);
    harness.form.saveTo(other);
    QCOMPARE(std::get<ModsState>(other.filterStateAt(modsIndex)), ModsState{});
    harness.form.loadFrom(search);
    harness.form.saveTo(search);
    QCOMPARE(std::get<ModsState>(search.filterStateAt(modsIndex)), state);
    QCOMPARE(harness.immediateChanges + harness.delayedChanges, 0);
}

// #765: a new row is on. Switched off, it keeps what it holds.
void SearchFormTest::statRowCanBeSwitchedOff()
{
    SearchHarness harness;
    const qsizetype modsIndex = findModsFilterIndex(harness.catalog);
    QVERIFY(modsIndex >= 0);
    Search search(*harness.buyoutFixture.manager, "A", harness.catalog);
    harness.form.loadFrom(search);
    harness.host.findChild<QPushButton *>("modsAddButton")->click();
    QTest::keyClicks(modNameBox(harness.host), "Some mod");
    QVERIFY(isActive(search.filterStateAt(modsIndex)));

    auto *enabled = harness.host.findChild<QCheckBox *>("modsRowEnabled");
    QVERIFY(enabled && enabled->isChecked());
    const int before = harness.delayedChanges;
    enabled->click();
    QCOMPARE(harness.delayedChanges, before + 1);
    const auto &row
        = std::get<ModsState>(search.filterStateAt(modsIndex)).groups.front().rows.front();
    QVERIFY(!row.enabled);
    QCOMPARE(row.mod, "Some mod");
    QVERIFY(!isActive(search.filterStateAt(modsIndex)));
}

// #784: a stat group that is off is only its header, and keeps its rows and
// bounds.
void SearchFormTest::statGroupCanBeSwitchedOff()
{
    SearchHarness harness;
    const qsizetype modsIndex = findModsFilterIndex(harness.catalog);
    QVERIFY(modsIndex >= 0);
    Search search(*harness.buyoutFixture.manager, "A", harness.catalog);
    StatGroup group{StatGroupType::Count, {ModRow{"Some mod", 1.0, {}}}, 1.0, {}};
    search.setFilterState(modsIndex, ModsState{{group}});
    harness.form.loadFrom(search);
    const auto shown = [&] {
        QStringList names;
        for (const char *name : {"modsGroupType",
                                 "modsGroupEnabled",
                                 "modsGroupDelete",
                                 "modsGroupMin",
                                 "modsRowName",
                                 "modsAddButton"}) {
            if (harness.host.findChild<QWidget *>(name)->isVisibleTo(&harness.host)) {
                names << name;
            }
        }
        return names;
    };
    auto *enabled = harness.host.findChild<QCheckBox *>("modsGroupEnabled");
    QVERIFY(enabled);
    QCOMPARE(shown().size(), 6);

    enabled->click();
    QCOMPARE(harness.delayedChanges, 1);
    QCOMPARE(shown(), QStringList({"modsGroupType", "modsGroupEnabled", "modsGroupDelete"}));
    group.enabled = false;
    QCOMPARE(std::get<ModsState>(search.filterStateAt(modsIndex)), ModsState{{group}});

    // It comes back so with its search.
    harness.form.reset();
    QVERIFY(harness.host.findChild<QCheckBox *>("modsGroupEnabled")->isChecked());
    harness.form.loadFrom(search);
    QCOMPARE(shown(), QStringList({"modsGroupType", "modsGroupEnabled", "modsGroupDelete"}));
    harness.host.findChild<QCheckBox *>("modsGroupEnabled")->click();
    QCOMPARE(shown().size(), 6);
    group.enabled = true;
    QCOMPARE(std::get<ModsState>(search.filterStateAt(modsIndex)), ModsState{{group}});
}

// #765: a name longer than its box shows its start unless it is being
// edited, and is whole in the tool tip.
void SearchFormTest::statNameShowsItsStartWhenNotEdited()
{
    const QString name = "Socketed Gems are Supported by Level # Added Fire Damage Support";
    const QString other = "Socketed Gems are Supported by Level # Spell Totem Support";
    SearchHarness harness({name, other});
    const qsizetype modsIndex = findModsFilterIndex(harness.catalog);
    QVERIFY(modsIndex >= 0);
    Search search(*harness.buyoutFixture.manager, "A", harness.catalog);
    search.setFilterState(modsIndex,
                          ModsState{{StatGroup{StatGroupType::And, {ModRow{name, {}, {}}}}}});
    harness.form.loadFrom(search);
    QLineEdit *box = modNameBox(harness.host);
    QVERIFY(box);
    QCOMPARE(box->cursorPosition(), 0);
    QCOMPARE(box->toolTip(), name);

    QVERIFY(chooseModName(box, other));
    QCOMPARE(box->cursorPosition(), 0);
    QCOMPARE(box->toolTip(), other);

    // Moved through without an edit, then left.
    QVERIFY(box->hasFocus());
    QTest::keyClick(box, Qt::Key_End);
    QCOMPARE(box->cursorPosition(), other.size());
    QTest::keyClick(box, Qt::Key_Tab);
    QVERIFY(!box->hasFocus());
    QCOMPARE(box->cursorPosition(), 0);
}

// #778: a row whose text names no mod shows it, as a number box shows text
// that is not a number (#270); typed, or loaded with a search. The names are
// those the row's list offers, case ignored. The row still filters.
void SearchFormTest::statRowThatNamesNoModIsMarked()
{
    SearchHarness harness(QStringList{"+# to maximum Life"});
    const qsizetype modsIndex = findModsFilterIndex(harness.catalog);
    QVERIFY(modsIndex >= 0);
    Search search(*harness.buyoutFixture.manager, "A", harness.catalog);
    const auto load = [&](const QString &name) {
        search.setFilterState(modsIndex,
                              ModsState{{StatGroup{StatGroupType::Not, {ModRow{name, {}, {}}}}}});
        harness.form.loadFrom(search);
    };
    const auto marked = [&harness] {
        const QLineEdit *box = modNameBox(harness.host);
        return box->toolTip().startsWith("Not a stat's name") && !box->styleSheet().isEmpty();
    };

    load("maximum life");
    QVERIFY(marked());
    QVERIFY(isActive(search.filterStateAt(modsIndex)));
    load("");
    QVERIFY(!marked());
    // An empty box says what can be typed (#800).
    QVERIFY(modNameBox(harness.host)->toolTip().contains("~"));
    load("+# TO maximum life");
    QVERIFY(!marked());
    QCOMPARE(modNameBox(harness.host)->toolTip(), "+# TO maximum life");

    QLineEdit *box = modNameBox(harness.host);
    box->selectAll();
    typeInto(box, "maximum life");
    QVERIFY(marked());
    QVERIFY(chooseModName(box, "+# to maximum Life"));
    QVERIFY(!marked());
    typeInto(box, " ");
    QVERIFY(!marked());
    box->selectAll();
    typeInto(box, "  ");
    QVERIFY(!marked());

    // Before the game data loads there are no names to know one by.
    harness.modNameList.setNames({});
    load("maximum life");
    QVERIFY(!marked());
}

// #765: the boxes of a row that is off cannot be edited, and look it. Its
// check box and its remove button still work.
void SearchFormTest::statRowThatIsOffIsDisabled()
{
    SearchHarness harness;
    const qsizetype modsIndex = findModsFilterIndex(harness.catalog);
    QVERIFY(modsIndex >= 0);
    Search search(*harness.buyoutFixture.manager, "A", harness.catalog);
    search.setFilterState(modsIndex,
                          ModsState{{StatGroup{StatGroupType::WeightedSum,
                                               {ModRow{"Some mod", 1.0, 2.0, 3.0, false}}}}});
    harness.form.loadFrom(search);
    const auto enabledBoxes = [&] {
        QStringList names;
        for (const char *name : {"modsRowName", "modsRowWeight", "modsRowMin", "modsRowMax"}) {
            if (harness.host.findChild<QLineEdit *>(name)->isEnabledTo(&harness.host)) {
                names << name;
            }
        }
        return names;
    };
    auto *enabled = harness.host.findChild<QCheckBox *>("modsRowEnabled");
    auto *remove = harness.host.findChild<QPushButton *>("modsRowDelete");
    QVERIFY(enabled && remove);
    QCOMPARE(enabledBoxes(), QStringList());
    QVERIFY(enabled->isEnabledTo(&harness.host));
    QVERIFY(remove->isEnabledTo(&harness.host));
    enabled->click();
    QCOMPARE(enabledBoxes().size(), 4);
    enabled->click();
    QCOMPARE(enabledBoxes(), QStringList());
}

// #765: the bounds of a group say what they bound, which its type decides,
// and a weight says what it does. Text that is not a number has the tool tip
// that says so (#270) until it is one again, whatever the type.
void SearchFormTest::statFieldsSayWhatTheyAre()
{
    SearchHarness harness;
    harness.host.findChild<QPushButton *>("modsAddButton")->click();
    auto *type = harness.host.findChild<QComboBox *>("modsGroupType");
    auto *min = harness.host.findChild<QLineEdit *>("modsGroupMin");
    auto *max = harness.host.findChild<QLineEdit *>("modsGroupMax");
    auto *weight = harness.host.findChild<QLineEdit *>("modsRowWeight");
    QVERIFY(type && min && max && weight);
    QCOMPARE(modNameBox(harness.host)->placeholderText(), "stat");
    QCOMPARE(weight->placeholderText(), "wt");

    type->setCurrentText("Count");
    QCOMPARE(min->toolTip(), "At least this many of the group's stats must match");
    QCOMPARE(max->toolTip(), "At most this many of the group's stats must match");
    type->setCurrentText("Weighted Sum v2");
    QCOMPARE(min->toolTip(), "The weighted sum must be at least this");
    QCOMPARE(max->toolTip(), "The weighted sum must be at most this");

    const QString weightTip = "Weight: what a match adds is its value times this; 1 when empty";
    QCOMPARE(weight->toolTip(), weightTip);
    for (QLineEdit *box : {min, weight}) {
        box->setText("5%");
        QVERIFY(box->toolTip().startsWith("Not a number"));
    }
    type->setCurrentText("Count");
    QVERIFY(min->toolTip().startsWith("Not a number"));
    min->setText("5");
    weight->setText("5");
    QCOMPARE(min->toolTip(), "At least this many of the group's stats must match");
    QCOMPARE(weight->toolTip(), weightTip);
}

// #765: Tab goes through a row's boxes and on to the next row, and through
// the groups in the order they are shown, whenever a row or a group was added.
void SearchFormTest::tabWalksTheStatRowsInOrder()
{
    SearchHarness harness;
    const qsizetype modsIndex = findModsFilterIndex(harness.catalog);
    QVERIFY(modsIndex >= 0);
    Search search(*harness.buyoutFixture.manager, "A", harness.catalog);
    search.setFilterState(modsIndex,
                          ModsState{{StatGroup{StatGroupType::WeightedSum, {ModRow{"a1", {}, {}}}},
                                     StatGroup{StatGroupType::And, {ModRow{"b1", {}, {}}}}}});
    harness.form.loadFrom(search);
    harness.host.show();
    harness.host.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&harness.host));
    named<QPushButton>(harness, "modsAddButton").at(0)->click();
    named<QPushButton>(harness, "modsAddGroupButton").at(0)->click();
    QCoreApplication::processEvents(); // shows them
    named<QLineEdit>(harness, "modsRowName").at(1)->setText("a2");

    // The boxes the keyboard goes to, from the first row's name to the end
    // of the form. A platform can leave buttons and check boxes out.
    named<QLineEdit>(harness, "modsRowName").at(0)->setFocus();
    QStringList walked;
    for (int step = 0; step < 40; ++step) {
        const QWidget *at = QApplication::focusWidget();
        QVERIFY(at);
        if (const auto *box = qobject_cast<const QLineEdit *>(at)) {
            walked << (box->objectName() == "modsRowName" ? box->text() : box->objectName());
        }
        if (at->objectName() == "modsGroupType") {
            walked << "modsGroupType";
        }
        if (at->objectName() == "modsAddGroupButton") {
            break;
        }
        QTest::keyClick(QApplication::focusWidget(), Qt::Key_Tab);
    }
    QCOMPARE(walked,
             QStringList({"a1",
                          "modsRowWeight",
                          "modsRowMin",
                          "modsRowMax",
                          "a2",
                          "modsRowWeight",
                          "modsRowMin",
                          "modsRowMax",
                          "modsGroupType",
                          "b1",
                          "modsRowMin",
                          "modsRowMax",
                          "modsGroupType"}));
}

void SearchFormTest::searchFormUnbindsDeletedSearch()
{
    SearchHarness harness(QStringList{"Saved mod"});
    const qsizetype modsIndex = findModsFilterIndex(harness.catalog);
    QVERIFY(modsIndex >= 0);

    auto search = std::make_unique<Search>(*harness.buyoutFixture.manager, "A", harness.catalog);
    harness.form.saveTo(*search);
    harness.form.unbind(*search);

    auto *addButton = harness.host.findChild<QPushButton *>("modsAddButton");
    QVERIFY(addButton);
    addButton->click();
    QVERIFY(std::get<ModsState>(search->filterStateAt(modsIndex)).groups.front().rows.empty());

    search.reset();
    addButton->click();
}

void SearchFormTest::textAndComboFormAdapterRoundTrip()
{
    SearchHarness harness;
    const qsizetype tabIndex = findTextFilterIndex(harness.catalog, "Tab");
    const qsizetype nameIndex = findTextFilterIndex(harness.catalog, "Name");
    const qsizetype categoryIndex = findComboFilterIndex(harness.catalog, "Category");
    const qsizetype rarityIndex = findComboFilterIndex(harness.catalog, "Rarity");
    QVERIFY(tabIndex >= 0);
    QVERIFY(nameIndex >= 0);
    QVERIFY(categoryIndex >= 0);
    QVERIFY(rarityIndex >= 0);

    auto *tab = harness.findByLabel<QLineEdit>("Tab");
    auto *name = harness.findByLabel<QLineEdit>("Name");
    auto *category = harness.findByLabel<QComboBox>("Type");
    auto *rarity = harness.findByLabel<QComboBox>("Rarity");
    QVERIFY(tab);
    QVERIFY(name);
    QVERIFY(category);
    QVERIFY(rarity);

    const auto *categoryPayload = std::get_if<ComboPayload>(&harness.catalog[categoryIndex].payload);
    const auto *rarityPayload = std::get_if<ComboPayload>(&harness.catalog[rarityIndex].payload);
    QVERIFY(categoryPayload);
    QVERIFY(rarityPayload);
    const QStringList categoryChoices = categoryPayload->choices;
    const QStringList rarityChoices = rarityPayload->choices;
    QCOMPARE(category->count(), categoryChoices.size());
    QCOMPARE(rarity->count(), rarityChoices.size());
    for (qsizetype index = 0; index < categoryChoices.size(); ++index) {
        QCOMPARE(category->itemText(static_cast<int>(index)), categoryChoices.at(index));
    }
    for (qsizetype index = 0; index < rarityChoices.size(); ++index) {
        QCOMPARE(rarity->itemText(static_cast<int>(index)), rarityChoices.at(index));
    }

    const int weaponsIndex = category->findText("Weapons", Qt::MatchFixedString);
    QVERIFY(weaponsIndex >= 0);
    const int rareIndex = rarity->findText("Rare", Qt::MatchFixedString);
    QVERIFY(rareIndex >= 0);

    harness.immediateChanges = 0;
    harness.delayedChanges = 0;
    tab->setFocus();
    QTest::keyClick(tab, Qt::Key_T);
    QCOMPARE(harness.immediateChanges, 0);
    QCOMPARE(harness.delayedChanges, 1);
    name->setFocus();
    QTest::keyClick(name, Qt::Key_N);
    QCOMPARE(harness.immediateChanges, 0);
    QCOMPARE(harness.delayedChanges, 2);

    tab->setText("Alpha Tab");
    name->setText("Alpha");
    QCOMPARE(harness.immediateChanges, 0);
    QCOMPARE(harness.delayedChanges, 2);

    QVERIFY(category->currentIndex() != weaponsIndex);
    category->setCurrentIndex(weaponsIndex);
    QCOMPARE(harness.immediateChanges, 0);
    QCOMPARE(harness.delayedChanges, 3);
    QVERIFY(rarity->currentIndex() != rareIndex);
    rarity->setCurrentIndex(rareIndex);
    QCOMPARE(harness.immediateChanges, 0);
    QCOMPARE(harness.delayedChanges, 4);

    Search searchA(*harness.buyoutFixture.manager, "A", harness.catalog);
    harness.form.saveTo(searchA);
    QCOMPARE(std::get<TextState>(searchA.filterStateAt(tabIndex)).query, "Alpha Tab");
    QCOMPARE(std::get<TextState>(searchA.filterStateAt(nameIndex)).query, "Alpha");
    QCOMPARE(std::get<ComboState>(searchA.filterStateAt(categoryIndex)).value, "weapons");
    QCOMPARE(std::get<ComboState>(searchA.filterStateAt(rarityIndex)).value, "Rare");

    harness.form.reset();
    Search searchB(*harness.buyoutFixture.manager, "B", harness.catalog);
    harness.form.saveTo(searchB);
    QCOMPARE(std::get<ComboState>(searchB.filterStateAt(categoryIndex)).value, "");
    QCOMPARE(std::get<ComboState>(searchB.filterStateAt(rarityIndex)).value, "");

    category->setCurrentText("");
    harness.form.saveTo(searchB);
    QCOMPARE(std::get<ComboState>(searchB.filterStateAt(categoryIndex)).value, "");

    searchB.setFilterState(rarityIndex, ComboState{"Rare"});
    harness.immediateChanges = 0;
    harness.delayedChanges = 0;
    harness.form.loadFrom(searchB);
    QCOMPARE(rarity->currentText(), "Rare");
    QCOMPARE(harness.immediateChanges, 0);
    // The rarity, and the type, whose empty text is the first entry again.
    QCOMPARE(harness.delayedChanges, 2);

    searchB.setFilterState(rarityIndex, ComboState{"Missing rarity"});
    harness.immediateChanges = 0;
    harness.delayedChanges = 0;
    harness.form.loadFrom(searchB);
    QCOMPARE(rarity->currentIndex(), 0);
    QCOMPARE(rarity->currentText(), rarityPayload->anySentinel);
    QCOMPARE(harness.immediateChanges, 0);
    QCOMPARE(harness.delayedChanges, 1);

    category->setCurrentIndex(weaponsIndex);
    searchB.setFilterState(categoryIndex, ComboState{"Missing category"});
    harness.form.loadFrom(searchB);
    QCOMPARE(category->currentText(), "Missing category");

    harness.form.loadFrom(searchA);
    QCOMPARE(tab->text(), "Alpha Tab");
    QCOMPARE(name->text(), "Alpha");
    QCOMPARE(category->currentText(), "Weapons");
    QCOMPARE(rarity->currentText(), "Rare");
}

// #761: the form's groups, their order and the names of their filters are
// the trade site's. The filters the site lacks (Chaos DPS, and the flags from
// Influenced on) are last in their group.
void SearchFormTest::formFollowsTheTradeSitesGroupsAndNames()
{
    SearchHarness harness;
    // The form's widgets from top to bottom: a heading, then what it opens.
    QStringList shown;
    for (int index = 0; index < harness.layout.count(); ++index) {
        QWidget *widget = harness.layout.itemAt(index)->widget();
        QVERIFY(widget);
        if (const auto *heading = widget->findChild<QToolButton *>()) {
            shown.append(heading->text() + ":");
            continue;
        }
        QStringList captions;
        for (const auto *label : widget->findChildren<QLabel *>()) {
            captions.append(SearchHarness::caption(label));
        }
        shown.append(captions.join(", "));
    }
    const QStringList expected{
        "Tab",
        "Name",
        "Type",
        "Rarity",
        "Weapon Filters:",
        "Attacks per Second, Critical Chance, Damage per Second, Physical DPS, Elemental DPS, "
        "Chaos DPS",
        "Armour Filters:",
        "Armour, Evasion, Energy Shield, Ward, Block",
        "Socket Filters:",
        "Sockets, Link Groups",
        "Requirements:",
        "Level, Strength, Dexterity, Intelligence",
        "Map Filters:",
        "Map Tier, Pack Size, Item Quantity, Item Rarity, Atlas Drops, Area Level",
        "Miscellaneous:",
        "Quality, Item Level, Gem Level, Fractured Item, Synthesised Item, Searing Exarch Item, "
        "Eater of Worlds Item, Identified, Corrupted, Twice Corrupted, Mirrored, Split, Crafted, "
        "Veiled, Stack Size, Alternate Art, Foulborn, Influenced, Enchanted, Priced, Guardian, "
        "Wickerman, Skill, Legacy",
        "Stat Filters:",
        "",
    };
    QCOMPARE(shown, expected);
}

// #761: a group is closed until its heading is clicked, and closed again at
// the next click.
void SearchFormTest::groupsStartClosedAndOpenAtTheirHeading()
{
    SearchHarness harness;
    for (const char *caption : {"Tab", "Name", "Type", "Rarity"}) {
        QVERIFY2(harness.shows(caption), caption);
    }
    for (const char *caption : {"Attacks per Second", "Armour", "Sockets", "Level", "Map Tier"}) {
        QVERIFY2(!harness.shows(caption), caption);
    }

    auto *weapon = harness.heading("Weapon Filters");
    QVERIFY(weapon);
    weapon->click();
    QVERIFY(harness.shows("Attacks per Second"));
    QVERIFY(harness.shows("Chaos DPS"));
    // Only the group whose heading it is.
    QVERIFY(!harness.shows("Armour"));
    // Opening a group is no edit: nothing is filtered again.
    QCOMPARE(harness.immediateChanges, 0);
    QCOMPARE(harness.delayedChanges, 0);

    weapon->click();
    QVERIFY(!harness.shows("Attacks per Second"));
}

// #761: a filter in force is never hidden. A group that holds a value in the
// search the form shows is open without a click, and cannot be closed while
// the value is there.
void SearchFormTest::groupHoldingAValueIsShownOpen()
{
    SearchHarness harness;
    const qsizetype armourIndex = findMinMaxFilterIndex(harness.catalog, "Armour");
    QVERIFY(armourIndex >= 0);
    Search armoured(*harness.buyoutFixture.manager, "A", harness.catalog);
    armoured.setFilterState(armourIndex, MinMaxState{100.0, std::nullopt});
    Search plain(*harness.buyoutFixture.manager, "B", harness.catalog);

    harness.form.loadFrom(armoured);
    QVERIFY(harness.shows("Armour"));
    QVERIFY(!harness.shows("Attacks per Second"));

    // The heading cannot hide the value.
    auto *armour = harness.heading("Armour Filters");
    QVERIFY(armour);
    armour->click();
    QVERIFY(harness.shows("Armour"));

    // Another search has no value there.
    harness.form.loadFrom(plain);
    QVERIFY(!harness.shows("Armour"));
    harness.form.loadFrom(armoured);
    QVERIFY(harness.shows("Armour"));
}

// #761: an edit never closes a group. An edit can only be made in a group
// that is shown, so deciding again when one is applied could only close the
// group under the cursor: when the number is deleted to type another, or
// when the text is not a number and the box is red. A group that only its
// value held open stays open when the value goes. It closes when a search
// without the value is loaded, at a reset, and at a click on its heading.
void SearchFormTest::editNeverClosesAGroup()
{
    SearchHarness harness;
    const qsizetype armourIndex = findMinMaxFilterIndex(harness.catalog, "Armour");
    const qsizetype socketsIndex = findSocketsFilterIndex(harness.catalog, SocketsScope::Item);
    QVERIFY(armourIndex >= 0);
    QVERIFY(socketsIndex >= 0);
    Search valued(*harness.buyoutFixture.manager, "A", harness.catalog);
    valued.setFilterState(armourIndex, MinMaxState{100.0, std::nullopt});
    valued.setFilterState(socketsIndex, SocketsState{.r = 2});
    Search plain(*harness.buyoutFixture.manager, "B", harness.catalog);
    auto *armourMin = harness.minimumBox("Armour");
    auto *red = harness.box("Sockets", "R");
    QVERIFY(armourMin);
    QVERIFY(red);

    harness.form.loadFrom(valued);
    QVERIFY(harness.shows("Armour"));
    QVERIFY(harness.shows("Sockets"));
    QCOMPARE(armourMin->text(), QString("100"));
    QCOMPARE(red->text(), QString("2"));

    // The values are deleted, and the edits applied as the window applies
    // them, when the user stops typing.
    armourMin->clear();
    red->clear();
    harness.form.saveTo(valued);
    QVERIFY(!isActive(valued.filterStateAt(armourIndex)));
    QVERIFY(!isActive(valued.filterStateAt(socketsIndex)));
    QVERIFY(harness.shows("Armour"));
    QVERIFY(harness.shows("Sockets"));

    // Text that is not a number is no value either, and stays in sight.
    armourMin->setText("5%");
    harness.form.saveTo(valued);
    QVERIFY(!isActive(valued.filterStateAt(armourIndex)));
    QVERIFY(harness.shows("Armour"));

    // A search without the values, which this one now is too.
    harness.form.loadFrom(plain);
    QVERIFY(!harness.shows("Armour"));
    QVERIFY(!harness.shows("Sockets"));
    harness.form.loadFrom(valued);
    QVERIFY(!harness.shows("Armour"));
    QVERIFY(!harness.shows("Sockets"));

    // A reset, which is what Clear does.
    valued.setFilterState(armourIndex, MinMaxState{100.0, std::nullopt});
    harness.form.loadFrom(valued);
    armourMin->clear();
    harness.form.saveTo(valued);
    QVERIFY(harness.shows("Armour"));
    harness.form.reset();
    QVERIFY(!harness.shows("Armour"));

    // A click on the heading of a group left open with nothing in it.
    valued.setFilterState(armourIndex, MinMaxState{100.0, std::nullopt});
    harness.form.loadFrom(valued);
    armourMin->clear();
    harness.form.saveTo(valued);
    QVERIFY(harness.shows("Armour"));
    auto *armour = harness.heading("Armour Filters");
    QVERIFY(armour);
    armour->click();
    QVERIFY(!harness.shows("Armour"));
}

// #761: which groups the user opened is the form's, not a search's.
void SearchFormTest::groupTheUserOpenedStaysOpenInEverySearch()
{
    SearchHarness harness;
    Search first(*harness.buyoutFixture.manager, "A", harness.catalog);
    Search second(*harness.buyoutFixture.manager, "B", harness.catalog);
    harness.form.loadFrom(first);

    auto *requirements = harness.heading("Requirements");
    QVERIFY(requirements);
    requirements->click();
    QVERIFY(harness.shows("Strength"));

    auto *strengthMin = harness.minimumBox("Strength");
    QVERIFY(strengthMin);
    strengthMin->setText("50");
    harness.form.saveTo(first);

    // In a search with no value there, and in a new one.
    harness.form.loadFrom(second);
    QVERIFY(harness.shows("Strength"));
    harness.form.reset();
    QVERIFY(harness.shows("Strength"));

    // Closed by the user where it is empty, it is still open where it holds
    // a value, and closed again where it does not.
    harness.form.loadFrom(second);
    requirements->click();
    QVERIFY(!harness.shows("Strength"));
    harness.form.loadFrom(first);
    QVERIFY(harness.shows("Strength"));
    harness.form.loadFrom(second);
    QVERIFY(!harness.shows("Strength"));
}

// #761: emptying the form closes the groups that only their values held
// open, and leaves open the ones the user opened.
void SearchFormTest::resetClosesTheGroupsItsValuesHeldOpen()
{
    SearchHarness harness;
    const qsizetype tierIndex = findMinMaxFilterIndex(harness.catalog, "Map Tier");
    QVERIFY(tierIndex >= 0);
    Search search(*harness.buyoutFixture.manager, "A", harness.catalog);
    search.setFilterState(tierIndex, MinMaxState{std::nullopt, 16.0});
    harness.form.loadFrom(search);
    auto *weapon = harness.heading("Weapon Filters");
    QVERIFY(weapon);
    weapon->click();
    QVERIFY(harness.shows("Map Tier"));
    QVERIFY(harness.shows("Physical DPS"));

    harness.form.reset();
    QVERIFY(!harness.shows("Map Tier"));
    QVERIFY(harness.shows("Physical DPS"));
}

// #761: the flags are part of Miscellaneous.
void SearchFormTest::flagsCollapseWithMiscellaneous()
{
    SearchHarness harness;
    QVERIFY(!harness.shows("Quality"));
    QVERIFY(!harness.shows("Corrupted"));

    qsizetype corruptedIndex = -1;
    for (qsizetype index = 0; index < harness.catalog.size(); ++index) {
        if (harness.catalog[index].caption == "Corrupted") {
            corruptedIndex = index;
        }
    }
    QVERIFY(corruptedIndex >= 0);
    Search search(*harness.buyoutFixture.manager, "A", harness.catalog);
    search.setFilterState(corruptedIndex, BoolState{false});
    harness.form.loadFrom(search);
    QVERIFY(harness.shows("Corrupted"));
    QVERIFY(harness.shows("Quality"));

    harness.form.reset();
    QVERIFY(!harness.shows("Corrupted"));

    auto *misc = harness.heading("Miscellaneous");
    QVERIFY(misc);
    misc->click();
    QVERIFY(harness.shows("Corrupted"));
}

// #784: as on the trade site, but for the Stat Filters, whose groups have one
// each.
void SearchFormTest::everyGroupButTheStatFiltersHasASwitch()
{
    SearchHarness harness;
    for (const char *text : {"Weapon Filters",
                             "Armour Filters",
                             "Socket Filters",
                             "Requirements",
                             "Map Filters",
                             "Miscellaneous"}) {
        const auto *box = harness.groupSwitch(text);
        QVERIFY2(box, text);
        QVERIFY2(box->isChecked(), text);
        QCOMPARE(box->toolTip(), "Use the filters of this group");
    }
    QVERIFY(!harness.groupSwitch("Stat Filters"));
    const auto *box = harness.host.findChild<QCheckBox *>("modsGroupEnabled");
    QVERIFY(box && box->isChecked());
    QCOMPARE(box->toolTip(), "Use the filters of this group");
}

// #784: switching a group off closes it, and its value no longer holds it
// open. The heading opens and closes it as any other. Switched on again, it is
// open when it holds a value.
void SearchFormTest::groupSwitchedOffClosesAndKeepsWhatItHolds()
{
    SearchHarness harness;
    const qsizetype armourIndex = findMinMaxFilterIndex(harness.catalog, "Armour");
    QVERIFY(armourIndex >= 0);
    Search search(*harness.buyoutFixture.manager, "A", harness.catalog);
    search.setFilterState(armourIndex, MinMaxState{100.0, std::nullopt});
    harness.form.loadFrom(search);
    auto *armour = harness.groupSwitch("Armour Filters");
    auto *weapon = harness.groupSwitch("Weapon Filters");
    QVERIFY(armour && weapon);
    QVERIFY(harness.shows("Armour"));
    // The user has opened it too.
    harness.heading("Weapon Filters")->click();
    QVERIFY(harness.shows("Physical DPS"));
    QCOMPARE(harness.immediateChanges, 0);

    armour->click();
    weapon->click();
    QCOMPARE(harness.immediateChanges, 2);
    QVERIFY(!harness.shows("Armour"));
    QVERIFY(!harness.shows("Physical DPS"));
    harness.form.saveTo(search);
    QCOMPARE(search.groupsOff(), (std::set{FilterGroup::Weapon, FilterGroup::Armour}));
    QCOMPARE(std::get<MinMaxState>(search.filterStateAt(armourIndex)),
             (MinMaxState{100.0, std::nullopt}));

    harness.heading("Armour Filters")->click();
    QVERIFY(harness.shows("Armour"));
    QVERIFY(harness.minimumBox("Armour")->isEnabledTo(&harness.host));
    harness.heading("Armour Filters")->click();
    QVERIFY(!harness.shows("Armour"));

    armour->click();
    weapon->click();
    QCOMPARE(harness.immediateChanges, 4);
    QVERIFY(harness.shows("Armour"));
    QVERIFY(!harness.shows("Physical DPS"));
    harness.form.saveTo(search);
    QCOMPARE(search.groupsOff(), std::set<FilterGroup>());
}

// #784: which groups are off is the search's, as its values are, and an empty
// form has every group on.
void SearchFormTest::switchesFollowTheirSearch()
{
    SearchHarness harness;
    const qsizetype tierIndex = findMinMaxFilterIndex(harness.catalog, "Map Tier");
    QVERIFY(tierIndex >= 0);
    Search off(*harness.buyoutFixture.manager, "A", harness.catalog);
    off.setFilterState(tierIndex, MinMaxState{16.0, std::nullopt});
    off.setGroupsOff({FilterGroup::Map});
    Search on(*harness.buyoutFixture.manager, "B", harness.catalog);
    on.setFilterState(tierIndex, MinMaxState{14.0, std::nullopt});
    const auto *map = harness.groupSwitch("Map Filters");
    QVERIFY(map);

    harness.form.loadFrom(off);
    QVERIFY(!map->isChecked());
    QVERIFY(!harness.shows("Map Tier"));
    harness.form.loadFrom(on);
    QVERIFY(map->isChecked());
    QVERIFY(harness.shows("Map Tier"));
    harness.form.saveTo(on);
    QCOMPARE(on.groupsOff(), std::set<FilterGroup>());
    harness.form.loadFrom(off);
    harness.form.saveTo(off);
    QCOMPARE(off.groupsOff(), std::set{FilterGroup::Map});
    QCOMPARE(std::get<MinMaxState>(off.filterStateAt(tierIndex)), (MinMaxState{16.0, std::nullopt}));
    // Loading is no edit.
    QCOMPARE(harness.immediateChanges + harness.delayedChanges, 0);

    harness.form.reset();
    QVERIFY(map->isChecked());
    harness.form.saveTo(off);
    QCOMPARE(off.groupsOff(), std::set<FilterGroup>());
}

// #765: the Stat Filters start open. The user can close them as any group:
// they stay closed in every search with no stat filter in force, and one
// that is in force holds them open.
void SearchFormTest::statFiltersStartOpenAndCanBeClosed()
{
    SearchHarness harness;
    auto *addGroup = harness.host.findChild<QPushButton *>("modsAddGroupButton");
    auto *heading = harness.heading("Stat Filters");
    QVERIFY(addGroup);
    QVERIFY(heading);
    const auto open = [&] { return addGroup->isVisibleTo(&harness.host); };
    QVERIFY(open());
    harness.form.reset();
    QVERIFY(open());

    heading->click();
    QVERIFY(!open());
    harness.form.reset();
    QVERIFY(!open());

    const qsizetype modsIndex = findModsFilterIndex(harness.catalog);
    QVERIFY(modsIndex >= 0);
    ModRow row{"Adds # to # Fire Damage", 10.0, std::nullopt};
    Search search(*harness.buyoutFixture.manager, "A", harness.catalog);
    search.setFilterState(modsIndex, ModsState{{StatGroup{StatGroupType::And, {row}}}});
    harness.form.loadFrom(search);
    QVERIFY(open());
    row.enabled = false;
    search.setFilterState(modsIndex, ModsState{{StatGroup{StatGroupType::And, {row}}}});
    harness.form.loadFrom(search);
    QVERIFY(!open());
}

// #761: the form's column is as wide as the form asks at the least
// (VerticalScrollArea), so a group that asked for more than the top row
// would widen the column when it opened. A caption too long for that is cut
// short and is whole in the label's tool tip.
void SearchFormTest::openingAGroupAsksForNoWiderForm()
{
    SearchHarness harness;
    // The Stat Filters start open.
    auto *stats = harness.heading("Stat Filters");
    QVERIFY(stats);
    stats->click();
    const int closed = harness.host.minimumSizeHint().width();
    for (const char *text : {"Weapon Filters",
                             "Armour Filters",
                             "Socket Filters",
                             "Requirements",
                             "Map Filters",
                             "Miscellaneous",
                             "Stat Filters"}) {
        auto *heading = harness.heading(text);
        QVERIFY2(heading, text);
        heading->click();
    }
    QVERIFY(harness.shows("Attacks per Second"));
    QVERIFY(harness.shows("Wickerman"));
    QCOMPARE(harness.host.minimumSizeHint().width(), closed);

    for (const auto *label : harness.host.findChildren<QLabel *>()) {
        const int needed = label->fontMetrics().horizontalAdvance(label->text());
        QVERIFY2(needed <= label->width() || needed <= label->maximumWidth(),
                 qPrintable(label->text()));
        if (!label->toolTip().isEmpty()) {
            QVERIFY2(label->text() != label->toolTip(), qPrintable(label->toolTip()));
            QVERIFY2(label->text().endsWith(QChar(0x2026)), qPrintable(label->text()));
        }
    }
}

// #761: emptying the form sets a list back to its first entry, and not only
// the text it shows. The Type list is one the user can type in, and setting
// its text left its entry chosen: choosing the same entry again was then no
// change, and nothing was filtered by it. Clear makes that one search's
// business: choose a type, clear, choose it again.
void SearchFormTest::resetListTakesTheSameChoiceAgain()
{
    SearchHarness harness;
    auto *category = harness.findByLabel<QComboBox>("Type");
    auto *rarity = harness.findByLabel<QComboBox>("Rarity");
    QVERIFY(category);
    QVERIFY(rarity);
    const int weapons = category->findText("Weapons");
    const int rare = rarity->findText("Rare");
    QVERIFY(weapons > 0);
    QVERIFY(rare > 0);

    category->setCurrentIndex(weapons);
    rarity->setCurrentIndex(rare);
    QCOMPARE(harness.delayedChanges, 2);

    harness.form.reset();
    QCOMPARE(category->currentText(), kAnyFilterChoice);
    QCOMPARE(category->currentIndex(), 0);
    QCOMPARE(rarity->currentIndex(), 0);

    const int before = harness.delayedChanges;
    category->setCurrentIndex(weapons);
    QCOMPARE(harness.delayedChanges, before + 1);
    rarity->setCurrentIndex(rare);
    QCOMPARE(harness.delayedChanges, before + 2);
    Search search(*harness.buyoutFixture.manager, "A", harness.catalog);
    harness.form.saveTo(search);
    const qsizetype categoryIndex = findComboFilterIndex(harness.catalog, "Category");
    QCOMPARE(std::get<ComboState>(search.filterStateAt(categoryIndex)).value, QString("weapons"));
}

// #777: text typed into the Type list that is none of its entries filters by
// a part of the class, and comes back with its search. It opens no list of
// choices then: nobody is typing. A list that takes no text has no such value.
void SearchFormTest::typedTypeComesBackWithItsSearch()
{
    SearchHarness harness;
    const qsizetype categoryIndex = findComboFilterIndex(harness.catalog, "Category");
    QVERIFY(categoryIndex >= 0);
    auto *category = harness.findByLabel<QComboBox>("Type");
    QVERIFY(category);
    harness.host.show();
    QVERIFY(QTest::qWaitForWindowExposed(&harness.host));
    const auto typeOf = [categoryIndex](const Search &search) {
        return std::get<ComboState>(search.filterStateAt(categoryIndex)).value;
    };

    Search blank(*harness.buyoutFixture.manager, "Blank", harness.catalog);
    Search typed(*harness.buyoutFixture.manager, "Typed", harness.catalog);
    category->setCurrentText("Weap");
    harness.form.saveTo(typed);
    QCOMPARE(typeOf(typed), "weap");

    harness.form.loadFrom(blank);
    QCOMPARE(category->currentText(), kAnyFilterChoice);
    harness.form.loadFrom(typed);
    QCOMPARE(category->currentText(), "weap");
    harness.form.saveTo(typed);
    QCOMPARE(typeOf(typed), "weap");
    settleEvents(); // the list of choices opens from a timer after an edit
    QVERIFY(!category->findChild<QCompleter *>()->popup()->isVisible());

    harness.form.loadFrom(blank);
    harness.form.saveTo(blank);
    QCOMPARE(typeOf(blank), "");
}

// #779: text typed into the Type list filters as it is typed, after the delay
// every box has, and so does a name taken from the choices it then offers.
void SearchFormTest::typingATypeFilters()
{
    SearchHarness harness;
    const qsizetype categoryIndex = findComboFilterIndex(harness.catalog, "Category");
    QVERIFY(categoryIndex >= 0);
    auto *category = harness.findByLabel<QComboBox>("Type");
    QVERIFY(category);
    Search search(*harness.buyoutFixture.manager, "A", harness.catalog);
    const auto type = [&] {
        harness.form.saveTo(search);
        return std::get<ComboState>(search.filterStateAt(categoryIndex)).value;
    };

    category->lineEdit()->selectAll();
    QTest::keyClicks(category->lineEdit(), "wea");
    QCOMPARE(type(), "wea");
    QCOMPARE(harness.delayedChanges, 3);
    QCOMPARE(harness.immediateChanges, 0);

    emit category->findChild<QCompleter *>()->activated(QString("Weapons"));
    QCOMPARE(type(), "weapons");
    QCOMPARE(harness.delayedChanges, 4);
    QCOMPARE(category->lineEdit()->cursorPosition(), 0);
}

// #999: the Type list offers its choices for what the user types, and for
// nothing the program shows in it. `Jewels` is part of `Abyss Jewels` too:
// shown with its search, or chosen in the list, it opened the list of the two
// as if it had been typed, and so did an edit that still waited when another
// search was shown.
void SearchFormTest::typeListOffersChoicesForWhatIsTypedOnly()
{
    SearchHarness harness;
    const qsizetype categoryIndex = findComboFilterIndex(harness.catalog, "Category");
    QVERIFY(categoryIndex >= 0);
    harness.catalog.setGameData(*GameData::build(
        {.item_classes
         = R"json({"Jewel":{"name":"Jewels"},"AbyssJewel":{"name":"Abyss Jewels"}})json"}));
    harness.form.refreshChoices();
    auto *category = harness.findByLabel<QComboBox>("Type");
    QVERIFY(category);
    const int jewels = category->findText("Jewels");
    QVERIFY(jewels > 0);
    harness.host.show();
    QVERIFY(QTest::qWaitForWindowExposed(&harness.host));
    QAbstractItemView *offered = category->findChild<QCompleter *>()->popup();
    const auto offers = [offered] {
        settleEvents(); // the list of choices opens from a timer after an edit
        return offered->isVisible();
    };
    Search blank(*harness.buyoutFixture.manager, "Blank", harness.catalog);
    Search search(*harness.buyoutFixture.manager, "Jewels", harness.catalog);
    search.setFilterState(categoryIndex, ComboState{"jewels"});

    // Shown with its search.
    harness.form.loadFrom(search);
    QCOMPARE(category->currentIndex(), jewels);
    QVERIFY(!offers());

    // Chosen in the list.
    harness.form.loadFrom(blank);
    category->setCurrentIndex(jewels);
    QVERIFY(!offers());

    // Shown again while an edit still waits.
    QTest::keyClicks(category->lineEdit(), "x");
    QCOMPARE(category->currentText(), "xJewels");
    harness.form.loadFrom(search);
    QCOMPARE(category->currentText(), "Jewels");
    QVERIFY(!offers());

    // Typed, it offers them. One that is taken closes the list, and typing
    // offers them again.
    const auto typeJew = [category] {
        category->lineEdit()->selectAll();
        QTest::keyClicks(category->lineEdit(), "jew");
    };
    typeJew();
    QVERIFY(offers());
    QVERIFY(offered->model()->rowCount() >= 2);
    const QString first = offered->model()->index(0, 0).data().toString();
    QTest::keyClick(offered, Qt::Key_Down);
    QTest::keyClick(offered, Qt::Key_Return);
    QVERIFY(!offers());
    QCOMPARE(category->currentText(), first);
    typeJew();
    QVERIFY(offers());

    // So does one taken as it was typed, while that edit still waits.
    category->lineEdit()->selectAll();
    QTest::keyClicks(category->lineEdit(), "Jewels");
    for (int row = 0; offered->currentIndex().data().toString() != "Jewels"; ++row) {
        QVERIFY(row < offered->model()->rowCount());
        QTest::keyClick(offered, Qt::Key_Down);
    }
    QTest::keyClick(offered, Qt::Key_Return);
    QVERIFY(!offers());
}

// #779: a set of classes is a choice like any other. The box shows the start
// of a name it has no room for: two of the sets differ only there.
void SearchFormTest::typeThatIsASetComesBackWithItsSearch()
{
    SearchHarness harness;
    const qsizetype categoryIndex = findComboFilterIndex(harness.catalog, "Category");
    QVERIFY(categoryIndex >= 0);
    harness.catalog.setGameData(
        *GameData::build({.item_classes = R"json({"Other":{"name":"Amulets"}})json"}));
    harness.form.refreshChoices();
    auto *category = harness.findByLabel<QComboBox>("Type");
    QVERIFY(category);
    const int set = category->findText("Any Accessory");
    QCOMPARE(set, 1);
    Search blank(*harness.buyoutFixture.manager, "Blank", harness.catalog);
    Search search(*harness.buyoutFixture.manager, "A", harness.catalog);
    category->setCurrentIndex(set);
    harness.form.saveTo(search);
    QCOMPARE(std::get<ComboState>(search.filterStateAt(categoryIndex)).value, "any accessory");

    harness.form.loadFrom(blank);
    QCOMPARE(category->currentIndex(), 0);
    harness.form.loadFrom(search);
    QCOMPARE(category->currentIndex(), set);
    QCOMPARE(category->lineEdit()->cursorPosition(), 0);
}

// #777: a search can be loaded before the game data has filled the Type list.
// Its class is still its type then, and is the entry once there is one.
void SearchFormTest::typeLoadedBeforeItsChoicesIsKept()
{
    SearchHarness harness;
    const qsizetype categoryIndex = findComboFilterIndex(harness.catalog, "Category");
    QVERIFY(categoryIndex >= 0);
    auto *category = harness.findByLabel<QComboBox>("Type");
    QVERIFY(category);
    Search search(*harness.buyoutFixture.manager, "A", harness.catalog);
    const auto savedType = [&] {
        harness.form.saveTo(search);
        return std::get<ComboState>(search.filterStateAt(categoryIndex)).value;
    };
    search.setFilterState(categoryIndex, ComboState{"amulets"});
    harness.form.loadFrom(search);
    QCOMPARE(savedType(), "amulets");

    // Game data without the class, then with it.
    harness.catalog.setGameData(
        *GameData::build({.item_classes = R"json({"Other":{"name":"Rings"}})json"}));
    harness.form.refreshChoices();
    QCOMPARE(savedType(), "amulets");
    harness.catalog.setGameData(
        *GameData::build({.item_classes = R"json({"Other":{"name":"Amulets"}})json"}));
    harness.form.refreshChoices();
    QCOMPARE(category->currentText(), "Amulets");
    QCOMPARE(category->currentIndex(), category->findText("Amulets"));
    QCOMPARE(savedType(), "amulets");
}

void SearchFormTest::refreshedChoicesKeepTheChosenCategory()
{
    SearchHarness harness;
    auto *category = harness.findByLabel<QComboBox>("Type");
    QVERIFY(category);
    // The sentinel, the application's own Captured Beasts (#561) and Weapons.
    QCOMPARE(category->count(), 3);
    category->setCurrentIndex(category->findText("Weapons"));
    QCOMPARE(category->currentIndex(), 2);
    const int changes = harness.immediateChanges + harness.delayedChanges;

    // The game data arrives with a class that sorts ahead of the chosen one
    // (#386), and with it the set that class is of (#779): the list grows, the
    // choice is still Weapons, now two places further down, and nothing is
    // filtered again.
    harness.catalog.setGameData(*GameData::build({
        .item_classes = R"json({"TestClass":{"name":"Weapons"},"Other":{"name":"Amulets"}})json",
    }));
    harness.form.refreshChoices();
    QCOMPARE(category->count(), 5);
    QCOMPARE(category->currentText(), QString("Weapons"));
    QCOMPARE(category->currentIndex(), 4);
    QCOMPARE(harness.immediateChanges + harness.delayedChanges, changes);

    // Asking again with nothing new changes nothing.
    harness.form.refreshChoices();
    QCOMPARE(category->count(), 5);
    QCOMPARE(category->currentText(), QString("Weapons"));
}

ACQ_TEST_MAIN(SearchFormTest)

#include "tst_searchform.moc"
