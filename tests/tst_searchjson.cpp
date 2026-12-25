// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include <QTest>

#include <variant>

#include "filters/filterspec.h"
#include "filters/filterstate.h"
#include "logcapture.h"
#include "search.h"
#include "searchjson.h"
#include "testfixtures.h"
#include "testsuite.h"

// A search as the text it is stored as, and back.
class SearchJsonTest : public QObject
{
    Q_OBJECT

private slots:
    void everyKindOfFilterComesBack();
    void theTextIsTheStoredFormat();
    void statsThatAreAllOffAreKept();
    void anyTextOfANameComesBack();
    void whatIsNotKnownIsLeftOutAndLogged_data();
    void whatIsNotKnownIsLeftOutAndLogged();
    void whatIsNoSearchIsRefusedWhole_data();
    void whatIsNoSearchIsRefusedWhole();

private:
    Search makeSearch(const QString &name) { return {*m_buyouts.manager, name, m_catalog}; }
    void ask(Search &search, const char *id, FilterState state)
    {
        const qsizetype index = m_catalog.indexOf(id);
        QVERIFY2(index >= 0, id);
        search.setFilterState(index, std::move(state));
    }

    BuyoutManagerFixture m_buyouts;
    const FilterCatalog m_catalog = BuildFilterCatalog(*m_buyouts.manager, emptyGameData());
};

namespace {

    // A state with every member set, for each kind of filter there is. There
    // is no case for the rest: a new kind of filter does not compile here
    // until it has one, and then the test asks that it comes back.
    struct FullState
    {
        FilterState operator()(const TextPayload &) const
        {
            return TextState{.query = "dump \"1\""};
        }
        // An entry of no list: it is text like any other.
        FilterState operator()(const ComboPayload &) const
        {
            return ComboState{.value = "no entry"};
        }
        FilterState operator()(const MinMaxPayload &) const
        {
            return MinMaxState{.min = -1.25, .max = 1e9};
        }
        FilterState operator()(const BoolPayload &) const { return BoolState{.choice = false}; }
        FilterState operator()(const SocketsPayload &) const
        {
            return SocketsState{.r = 1, .g = 2, .b = 3, .w = 0, .min = 4, .max = 6};
        }
        FilterState operator()(const ModsPayload &) const
        {
            ModsState state{.groups = {}};
            for (const auto type : {StatGroupType::And,
                                    StatGroupType::Not,
                                    StatGroupType::If,
                                    StatGroupType::Count,
                                    StatGroupType::WeightedSum}) {
                state.groups.push_back(
                    {.type = type,
                     .rows = {{.mod = "implicit +# to maximum Life", .min = 60, .max = 90},
                              {.mod = "a stat of no list",
                               .min = {},
                               .max = {},
                               .weight = 0.5,
                               .enabled = false},
                              {.mod = "", .min = {}, .max = {}}},
                     .min = 1,
                     .max = 2.5,
                     .enabled = type != StatGroupType::Not});
            }
            return state;
        }
    };

} // namespace

void SearchJsonTest::everyKindOfFilterComesBack()
{
    Search written = makeSearch("Rings");
    std::set<FilterGroup> groups;
    for (qsizetype index = 0; index < m_catalog.size(); ++index) {
        written.setFilterState(index, std::visit(FullState{}, m_catalog[index].payload));
        QVERIFY2(IsActive(written.filterStateAt(index)), qPrintable(m_catalog[index].id));
        groups.insert(m_catalog[index].group);
    }
    written.setGroupsOff(groups);
    written.SetViewMode(Search::ViewMode::ByItem);

    const LogCapture log(spdlog::level::warn);
    Search read = makeSearch("another");
    const auto done = ReadSearch(WriteSearch(written), read);
    QVERIFY2(done, done ? "" : qPrintable(done.error()));
    QCOMPARE(LogCapture::withLevels(log.lines()), QStringList());
    QCOMPARE(read.caption(), "Rings");
    QCOMPARE(read.GetViewMode(), Search::ViewMode::ByItem);
    QVERIFY(read.groupsOff() == groups);
    for (qsizetype index = 0; index < m_catalog.size(); ++index) {
        QVERIFY2(read.filterStateAt(index) == written.filterStateAt(index),
                 qPrintable(m_catalog[index].id));
    }
}

// What users have stored is in this text: a change to it needs a reader for
// the text as it was.
void SearchJsonTest::theTextIsTheStoredFormat()
{
    const QString stored
        = R"({"version":1,"name":"Rings","view":"by_item","off":["armour"],"filters":{)"
          R"("acquisition.stats":{"groups":[{"type":"count","rows":[)"
          R"({"mod":"implicit +# to maximum Life","min":60,"enabled":true},)"
          R"({"mod":"+#% to Fire Resistance","weight":0.5,"enabled":false}],"min":1,"enabled":true}]},)"
          R"("acquisition.tab":{"query":"dump"},)"
          R"("armour_filters.ar":{"min":300},)"
          R"("misc_filters.corrupted":{"choice":false},)"
          R"("socket_filters.links":{"r":1,"min":4},)"
          R"("type_filters.category":{"value":"rings"}}})";

    Search search = makeSearch("Rings");
    search.SetViewMode(Search::ViewMode::ByItem);
    search.setGroupsOff({FilterGroup::Armour});
    ask(search,
        "acquisition.stats",
        ModsState{.groups = {{.type = StatGroupType::Count,
                              .rows = {{.mod = "implicit +# to maximum Life", .min = 60, .max = {}},
                                       {.mod = "+#% to Fire Resistance",
                                        .min = {},
                                        .max = {},
                                        .weight = 0.5,
                                        .enabled = false}},
                              .min = 1}}});
    ask(search, "acquisition.tab", TextState{.query = "dump"});
    ask(search, "armour_filters.ar", MinMaxState{.min = 300, .max = {}});
    ask(search, "misc_filters.corrupted", BoolState{.choice = false});
    ask(search, "socket_filters.links", SocketsState{.r = 1, .min = 4});
    ask(search, "type_filters.category", ComboState{.value = "rings"});
    QCOMPARE(WriteSearch(search), stored);

    Search read = makeSearch("another");
    QVERIFY(ReadSearch(stored, read));
    QCOMPARE(WriteSearch(read), stored);

    QCOMPARE(WriteSearch(makeSearch("Search 1")),
             R"({"version":1,"name":"Search 1","view":"by_tab","off":[],"filters":{}})");
}

// They filter nothing, and are the user's all the same.
void SearchJsonTest::statsThatAreAllOffAreKept()
{
    const FilterState off = ModsState{
        .groups = {
            {.rows = {{.mod = "+# to maximum Life", .min = 60, .max = {}}}, .enabled = false}}};
    QVERIFY(!IsActive(off));
    Search written = makeSearch("Off");
    ask(written, "acquisition.stats", off);
    Search read = makeSearch("another");
    QVERIFY(ReadSearch(WriteSearch(written), read));
    QVERIFY(read.filterStateAt(m_catalog.indexOf("acquisition.stats")) == off);
}

void SearchJsonTest::anyTextOfANameComesBack()
{
    const QString name = QString("\"\\/ {}\t\n") + QChar(1) + QString::fromUtf8("Größe 🗡");
    Search read = makeSearch("another");
    const auto done = ReadSearch(WriteSearch(makeSearch(name)), read);
    QVERIFY2(done, done ? "" : qPrintable(done.error()));
    QCOMPARE(read.caption(), name);
}

void SearchJsonTest::whatIsNotKnownIsLeftOutAndLogged_data()
{
    QTest::addColumn<QString>("filter");
    QTest::addColumn<QString>("named");
    QTest::newRow("no such filter") << R"("misc_filters.gone":{"min":1})" << "misc_filters.gone";
    QTest::newRow("the state of another kind")
        << R"("armour_filters.ar":{"query":"300"})" << "armour_filters.ar";
    QTest::newRow("a value of another kind")
        << R"("armour_filters.ar":{"min":"300"})" << "armour_filters.ar";
    QTest::newRow("half a state") << R"("armour_filters.ar":{"min":300,"max":true})"
                                  << "armour_filters.ar";
    QTest::newRow("no state") << R"("armour_filters.ar":[])" << "armour_filters.ar";
    QTest::newRow("no such type of stat group")
        << R"("acquisition.stats":{"groups":[{"type":"some"}]})" << "acquisition.stats";
}

void SearchJsonTest::whatIsNotKnownIsLeftOutAndLogged()
{
    QFETCH(QString, filter);
    QFETCH(QString, named);
    const LogCapture log(spdlog::level::warn);
    Search read = makeSearch("another");
    const auto done
        = ReadSearch(R"({"version":1,"name":"Kept","view":"by_tab","off":["map"],"filters":{)"
                         + filter + R"(,"acquisition.tab":{"query":"dump"}}})",
                     read);
    QVERIFY2(done, done ? "" : qPrintable(done.error()));
    // The rest of the search is there, and nothing of what is left out.
    QCOMPARE(WriteSearch(read),
             R"({"version":1,"name":"Kept","view":"by_tab","off":["map"],"filters":{)"
             R"("acquisition.tab":{"query":"dump"}}})");
    const QStringList lines = LogCapture::withLevels(log.lines());
    QCOMPARE(lines.size(), 1);
    QVERIFY2(lines.first().contains(named) && lines.first().contains("Kept"),
             qPrintable(lines.first()));
}

void SearchJsonTest::whatIsNoSearchIsRefusedWhole_data()
{
    QTest::addColumn<QString>("json");
    const QString whole
        = R"({"version":1,"name":"N","view":"by_item","off":["map"],"filters":{"acquisition.tab":{"query":"dump"}}})";
    QTest::newRow("nothing") << QString();
    QTest::newRow("no JSON") << "Rings";
    QTest::newRow("another value") << "[1]";
    QTest::newRow("cut short") << whole.chopped(1);
    QTest::newRow("cut in a filter") << whole.chopped(6);
    QTest::newRow("text after it") << whole + "x";
    QTest::newRow("no format") << QString(whole).remove(R"("version":1,)");
    QTest::newRow("a later format") << QString(whole).replace(R"("version":1)", R"("version":2)");
    QTest::newRow("no such view") << QString(whole).replace("by_item", "by_price");
    QTest::newRow("no such group") << QString(whole).replace("map", "graft");
    QTest::newRow("a key of no meaning") << QString(whole).replace("off", "of");
    QTest::newRow("deeply nested") << QString("[").repeated(100000);
    QTest::newRow("deeply nested in a filter")
        << QString(whole).replace(R"({"query":"dump"})", QString("[").repeated(100000));
}

void SearchJsonTest::whatIsNoSearchIsRefusedWhole()
{
    QFETCH(QString, json);
    Search read = makeSearch("as it was");
    const QString before = WriteSearch(read);
    const auto done = ReadSearch(json, read);
    QVERIFY(!done);
    QVERIFY(!done.error().isEmpty());
    QCOMPARE(WriteSearch(read), before);
}

ACQ_TEST_GUILESS_MAIN(SearchJsonTest)
#include "tst_searchjson.moc"
