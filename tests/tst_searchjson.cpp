// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include <QTest>

#include <QJsonDocument>
#include <QJsonObject>

#include <variant>

#include "filters/filterspec.h"
#include "filters/filterstate.h"
#include "logcapture.h"
#include "modnamelist.h"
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
    void whatACallerAsksIsWhatASearchIsStoredAs();
    void whatACallerAsksInWordsIsWhatTheStoredFormAsks_data();
    void whatACallerAsksInWordsIsWhatTheStoredFormAsks();
    void whatAStoreLeavesOutACallerIsRefused_data() { whatIsNotKnownIsLeftOutAndLogged_data(); }
    void whatAStoreLeavesOutACallerIsRefused();
    void whatACallerWritesWronglyIsRefusedWithWhatThereIs_data();
    void whatACallerWritesWronglyIsRefusedWithWhatThereIs();
    void aChoiceIsReadWhateverItsCase();
    void statsThatNameNothingAreNotWrittenForACaller();

private:
    Search makeSearch(const QString &name) { return {*m_buyouts.manager, name, m_catalog}; }
    void ask(Search &search, const char *id, FilterState state)
    {
        const qsizetype index = m_catalog.indexOf(id);
        QVERIFY2(index >= 0, id);
        search.setFilterState(index, std::move(state));
    }

    // The names a caller's modifier is looked for in (ReadFilters).
    static ModNameList modNames()
    {
        ModNameList names;
        names.SetNames({"+#% to Cold Resistance",
                        "+#% to Fire and Cold Resistances",
                        "+# to maximum Life",
                        "#% increased Cold Damage"});
        return names;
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

// A caller writes the `filters` and the `off` of a stored search, as they are
// stored, and asks what the stored search asks.
void SearchJsonTest::whatACallerAsksIsWhatASearchIsStoredAs()
{
    Search stored = makeSearch("Stored");
    for (qsizetype index = 0; index < m_catalog.size(); ++index) {
        const FilterSpec &spec = m_catalog[index];
        FilterState state = std::visit(FullState{}, spec.payload);
        // What the search form can show: a choice of the list, held as the
        // form holds it, and stats of the list.
        if (auto *choice = std::get_if<ComboState>(&state)) {
            const auto &list = std::get<ComboPayload>(spec.payload);
            QVERIFY2(list.choices.size() > 1, qPrintable(spec.id));
            choice->value = (list.matchKind == ComboMatchKind::CategoryContains)
                                ? list.choices.at(1).toLower()
                                : list.choices.at(1);
        } else if (auto *mods = std::get_if<ModsState>(&state)) {
            for (StatGroup &group : mods->groups) {
                group.rows = {{.mod = "implicit +# to maximum Life", .min = 60, .max = 90},
                              {.mod = "+#% to Cold Resistance",
                               .min = {},
                               .max = {},
                               .weight = 0.5,
                               .enabled = false}};
            }
        }
        QVERIFY2(IsActive(state), qPrintable(spec.id));
        stored.setFilterState(index, std::move(state));
    }
    stored.setGroupsOff({FilterGroup::Weapon, FilterGroup::Misc});

    const QJsonObject written = QJsonDocument::fromJson(WriteSearch(stored).toUtf8()).object();
    const QJsonObject asked{{"filters", written.value("filters")}, {"off", written.value("off")}};
    QCOMPARE(asked.value("filters").toObject().size(), m_catalog.size());
    const auto read = ReadFilters(QJsonDocument(asked).toJson(QJsonDocument::Compact),
                                  m_catalog,
                                  modNames());
    QVERIFY2(read, read ? "" : qPrintable(read.error()));
    QVERIFY(read->groups_off == stored.groupsOff());
    for (qsizetype index = 0; index < m_catalog.size(); ++index) {
        QVERIFY2(read->states.at(static_cast<size_t>(index)) == stored.filterStateAt(index),
                 qPrintable(m_catalog[index].id));
    }

    // Nothing asked is a search that asks nothing, and so are stats with no
    // group, as a range with no bound is.
    for (const char *json : {"{}", R"({"filters":{"acquisition.stats":{"groups":[]}}})"}) {
        const auto nothing = ReadFilters(json, m_catalog, modNames());
        QVERIFY2(nothing, nothing ? json : qPrintable(nothing.error()));
        QVERIFY(nothing->groups_off.empty());
        QVERIFY(std::ranges::none_of(nothing->states, IsActive));
    }
}

// A caller names a filter by its key, a word (FilterSpec::key), or by the id
// it is stored under (#998). Each row is `filters` as a caller writes them in
// words, and the same in the stored form under the ids, which
// whatACallerAsksIsWhatASearchIsStoredAs holds to what a stored search asks:
// both are read to the same states.
void SearchJsonTest::whatACallerAsksInWordsIsWhatTheStoredFormAsks_data()
{
    QTest::addColumn<QString>("in_words");
    QTest::addColumn<QString>("stored");
    // The stored form under the key.
    QTest::newRow("a range under its key")
        << R"({"item_level":{"min":75}})" << R"({"misc_filters.ilvl":{"min":75}})";
    QTest::newRow("a flag's state under its key")
        << R"({"corrupted":{"choice":true}})" << R"({"misc_filters.corrupted":{"choice":true}})";
    QTest::newRow("a list's state under its key")
        << R"({"rarity":{"value":"rare"}})" << R"({"type_filters.rarity":{"value":"Rare"}})";
    QTest::newRow("a text's state under its key")
        << R"({"place":{"query":"dump"}})" << R"({"acquisition.tab":{"query":"dump"}})";
    QTest::newRow("sockets under their key")
        << R"({"links":{"r":1,"min":4}})" << R"({"socket_filters.links":{"r":1,"min":4}})";
    QTest::newRow("the mods' state under their key")
        << R"({"mods":{"groups":[{"type":"count","rows":[{"mod":"+# to maximum Life","min":60}],"min":1}]}})"
        << R"({"acquisition.stats":{"groups":[{"type":"count","rows":[{"mod":"+# to maximum Life","min":60}],"min":1}]}})";
    QTest::newRow("a key beside an id")
        << R"({"item_level":{"min":75},"type_filters.rarity":{"value":"Rare"},"price":{"choice":false}})"
        << R"({"misc_filters.ilvl":{"min":75},"type_filters.rarity":{"value":"Rare"},"acquisition.priced":{"choice":false}})";
    // The plainest value the filter's kind has, under the key or the id.
    QTest::newRow("a flag as true")
        << R"({"corrupted":true})" << R"({"misc_filters.corrupted":{"choice":true}})";
    QTest::newRow("a flag as false")
        << R"({"price":false})" << R"({"acquisition.priced":{"choice":false}})";
    QTest::newRow("a list as its choice")
        << R"({"rarity":"rare"})" << R"({"type_filters.rarity":{"value":"Rare"}})";
    QTest::newRow("the category as its choice")
        << R"({"category":"Captured Beasts"})"
        << R"({"type_filters.category":{"value":"captured beasts"}})";
    QTest::newRow("a text as the text")
        << R"({"name":"dump \"1\" Gr\u00f6\u00dfe"})"
        << QString::fromUtf8(R"({"acquisition.name":{"query":"dump \"1\" Größe"}})");
    QTest::newRow("a plain value under an id")
        << R"({"misc_filters.corrupted":true,"type_filters.rarity":"Rare","acquisition.tab":"dump"})"
        << R"({"misc_filters.corrupted":{"choice":true},"type_filters.rarity":{"value":"Rare"},"acquisition.tab":{"query":"dump"}})";
    QTest::newRow("the kinds beside each other")
        << R"({"category":"Captured Beasts","corrupted":true,"item_level":{"min":75},"name":"dump"})"
        << R"({"type_filters.category":{"value":"captured beasts"},"misc_filters.corrupted":{"choice":true},"misc_filters.ilvl":{"min":75},"acquisition.name":{"query":"dump"}})";
    // The modifiers in their short form: a range or true under each name,
    // for one group that asks all of them, which is the group the search
    // form starts with.
    QTest::newRow("a modifier within a range")
        << R"({"mods":{"+# to maximum Life":{"min":60,"max":90}}})"
        << R"({"acquisition.stats":{"groups":[{"type":"and","rows":[{"mod":"+# to maximum Life","min":60,"max":90}]}]}})";
    QTest::newRow("a modifier the item has")
        << R"({"mods":{"+#% to Cold Resistance":true}})"
        << R"({"acquisition.stats":{"groups":[{"type":"and","rows":[{"mod":"+#% to Cold Resistance"}]}]}})";
    QTest::newRow("a modifier with no bound")
        << R"({"mods":{"+#% to Cold Resistance":{}}})"
        << R"({"acquisition.stats":{"groups":[{"type":"and","rows":[{"mod":"+#% to Cold Resistance"}]}]}})";
    QTest::newRow("modifiers, all of which are asked")
        << R"({"mods":{"+#% to Cold Resistance":true,"+# to maximum Life":{"min":60}}})"
        << R"({"acquisition.stats":{"groups":[{"type":"and","rows":[{"mod":"+# to maximum Life","min":60},{"mod":"+#% to Cold Resistance"}]}]}})";
    QTest::newRow("the short form under the id")
        << R"({"acquisition.stats":{"implicit +# to maximum Life":{"max":40}}})"
        << R"({"acquisition.stats":{"groups":[{"type":"and","rows":[{"mod":"implicit +# to maximum Life","max":40}]}]}})";
    QTest::newRow("a modifier with white space around its name")
        << R"({"mods":{" +# to maximum Life ":true}})"
        << R"({"acquisition.stats":{"groups":[{"rows":[{"mod":"+# to maximum Life"}]}]}})";
    QTest::newRow("modifiers beside the other kinds")
        << R"({"category":"Captured Beasts","mods":{"+#% to Cold Resistance":{"min":30}}})"
        << R"({"type_filters.category":{"value":"captured beasts"},"acquisition.stats":{"groups":[{"rows":[{"mod":"+#% to Cold Resistance","min":30}]}]}})";
}

void SearchJsonTest::whatACallerAsksInWordsIsWhatTheStoredFormAsks()
{
    QFETCH(QString, in_words);
    QFETCH(QString, stored);
    const auto asked = ReadFilters(R"({"filters":)" + in_words + "}", m_catalog, modNames());
    QVERIFY2(asked, asked ? "" : qPrintable(asked.error()));
    const auto same = ReadFilters(R"({"filters":)" + stored + "}", m_catalog, modNames());
    QVERIFY2(same, same ? "" : qPrintable(same.error()));
    QVERIFY(std::ranges::any_of(same->states, IsActive));
    for (qsizetype index = 0; index < m_catalog.size(); ++index) {
        QVERIFY2(asked->states.at(static_cast<size_t>(index))
                     == same->states.at(static_cast<size_t>(index)),
                 qPrintable(m_catalog[index].key));
    }
}

// The rows a store leaves out and logs: a caller is refused for each, by the
// filter's id, and gets no search with the rest.
void SearchJsonTest::whatAStoreLeavesOutACallerIsRefused()
{
    QFETCH(QString, filter);
    QFETCH(QString, named);
    const LogCapture log(spdlog::level::warn);
    const auto read = ReadFilters(R"({"off":["map"],"filters":{)" + filter
                                      + R"(,"acquisition.tab":{"query":"dump"}}})",
                                  m_catalog,
                                  modNames());
    QVERIFY(!read);
    QVERIFY2(read.error().contains('`' + named + '`'), qPrintable(read.error()));
    // One sentence, for whoever called: nothing of it is the log's.
    QVERIFY2(!read.error().contains('\n'), qPrintable(read.error()));
    QCOMPARE(LogCapture::withLevels(log.lines()), QStringList());
}

void SearchJsonTest::whatACallerWritesWronglyIsRefusedWithWhatThereIs_data()
{
    QTest::addColumn<QString>("json");
    // What the sentence names: what was written, and what there is.
    QTest::addColumn<QStringList>("named");
    // The filters there are, by their keys, whichever way the one that is
    // none was written.
    QTest::newRow("no such filter")
        << R"({"filters":{"misc_filters.itemlevel":{"min":75}}})"
        << QStringList{"`misc_filters.itemlevel`", "`item_level`", "`mods`"};
    QTest::newRow("no such key") << R"({"filters":{"itemlevel":{"min":75}}})"
                                 << QStringList{"`itemlevel`", "`item_level`", "`mods`"};
    // One filter under its key and under its id: nothing says which is
    // meant.
    QTest::newRow("a filter given twice")
        << R"({"filters":{"item_level":{"min":75},"misc_filters.ilvl":{"max":80}}})"
        << QStringList{"`item_level`", "`misc_filters.ilvl`", "one filter"};
    // A filter is named in the sentence as it was written.
    QTest::newRow("the state of another kind under a key")
        << R"({"filters":{"item_level":{"value":75}}})"
        << QStringList{"`item_level`", R"({"value":75})", R"({"min":1,"max":2})"};
    QTest::newRow("a choice the list does not have under a key")
        << R"({"filters":{"rarity":{"value":"Rara"}}})"
        << QStringList{"`rarity`", "`Rara`", "`Rare`", "`Unique (Foil)`"};
    QTest::newRow("a modifier nothing is near under a key")
        << R"({"filters":{"mods":{"groups":[{"rows":[{"mod":"Gain Onslaught"}]}]}}})"
        << QStringList{"`mods`", "`Gain Onslaught`", "#"};
    QTest::newRow("a stat group without rows under a key")
        << R"({"filters":{"mods":{"groups":[{"type":"count","min":1}]}}})"
        << QStringList{"`mods`", "`rows`"};
    QTest::newRow("the state of another kind")
        << R"({"filters":{"misc_filters.ilvl":{"value":75}}})"
        << QStringList{"`misc_filters.ilvl`", R"({"value":75})", R"({"min":1,"max":2})"};
    QTest::newRow("a choice the list does not have")
        << R"({"filters":{"type_filters.rarity":{"value":"Rara"}}})"
        << QStringList{"`type_filters.rarity`", "`Rara`", "`Rare`", "`Unique (Foil)`"};
    QTest::newRow("a choice of which the list has more")
        << R"({"filters":{"type_filters.rarity":{"value":"uniq"}}})"
        << QStringList{"`Unique`", "`Unique (Foil)`", "`Any Non-Unique`"};
    QTest::newRow("a modifier that is part of a name")
        << R"({"filters":{"acquisition.stats":{"groups":[{"rows":[{"mod":"cold resistance"}]}]}}})"
        << QStringList{"`cold resistance`",
                       "`+#% to Cold Resistance`",
                       "`+#% to Fire and Cold Resistances`"};
    QTest::newRow("a modifier with its number")
        << R"({"filters":{"acquisition.stats":{"groups":[{"rows":[{"mod":"+30% to Cold Resistance"}]}]}}})"
        << QStringList{"`+30% to Cold Resistance`", "`+#% to Cold Resistance`"};
    QTest::newRow("a modifier whose words are a name's")
        << R"({"filters":{"acquisition.stats":{"groups":[{"rows":[{"mod":"increased cold damage"}]}]}}})"
        << QStringList{"`#% increased Cold Damage`"};
    QTest::newRow("a modifier nothing is near")
        << R"({"filters":{"acquisition.stats":{"groups":[{"rows":[{"mod":"Gain Onslaught"}]}]}}})"
        << QStringList{"`Gain Onslaught`", "#"};
    QTest::newRow("a modifier in a row that is off")
        << R"({"filters":{"acquisition.stats":{"groups":[{"rows":[{"mod":"Gain Onslaught","enabled":false}]}]}}})"
        << QStringList{"`Gain Onslaught`"};
    QTest::newRow("a row that names no modifier")
        << R"({"filters":{"acquisition.stats":{"groups":[{"type":"count","rows":[{"min":30}],"min":1}]}}})"
        << QStringList{"`acquisition.stats`", "`mod`"};
    // A group asks what its rows name: one without rows takes no part, and
    // every item would match the search that has it.
    QTest::newRow("a stat group without rows")
        << R"({"filters":{"acquisition.stats":{"groups":[{"type":"count","min":1}]}}})"
        << QStringList{"`acquisition.stats`", "`rows`"};
    QTest::newRow("a stat group whose rows are none")
        << R"({"filters":{"acquisition.stats":{"groups":[{"rows":[{"mod":"+# to maximum Life"}]},{"type":"not","rows":[]}]}}})"
        << QStringList{"`acquisition.stats`", "`rows`"};
    // A value that is not of the filter's kind, with what the kind takes in
    // its plain form.
    QTest::newRow("a flag that is a text")
        << R"({"filters":{"corrupted":"yes"}})"
        << QStringList{"`corrupted`", "flag", "true or false", R"("yes" is not read)"};
    QTest::newRow("a flag that is a number")
        << R"({"filters":{"misc_filters.corrupted":1}})"
        << QStringList{"`misc_filters.corrupted`", "true or false", "1 is not read"};
    // A list is refused with its own choices, as a choice it does not have
    // is: `{"legacy": true}` is what a row takes, and what is written here
    // by whoever has read a row.
    QTest::newRow("a list that is a flag")
        << R"({"filters":{"rarity":true}})"
        << QStringList{"`rarity`",
                       "list",
                       R"(written "Normal")",
                       "`Normal`, `Magic`, `Rare`, `Unique`, `Unique (Foil)`, `Any Non-Unique`",
                       "true is not read"};
    QTest::newRow("another list that is a flag") << R"({"filters":{"legacy":true}})"
                                                 << QStringList{"`legacy`",
                                                                "list",
                                                                R"(written "Any legacy")",
                                                                "`Any legacy`, `Crucible`",
                                                                "`Base implicit`",
                                                                "true is not read"};
    QTest::newRow("a list that is a state of another kind")
        << R"({"filters":{"legacy":{"choice":true}}})"
        << QStringList{"`legacy`", R"(written "Any legacy")", "`Any legacy`, `Crucible`"};
    QTest::newRow("a text that is a number")
        << R"({"filters":{"name":5}})"
        << QStringList{"`name`", "text", R"(written "dump")", "5 is not read"};
    QTest::newRow("a range that is a number")
        << R"({"filters":{"item_level":75}})"
        << QStringList{"`item_level`", "range", R"({"min":1,"max":2})", "75 is not read"};
    QTest::newRow("sockets that are a number")
        << R"({"filters":{"sockets":6}})"
        << QStringList{"`sockets`", R"({"r":1,"g":1,"b":1,"w":1,"min":4,"max":6})", "6 is not read"};
    QTest::newRow("a plain choice the list does not have")
        << R"({"filters":{"rarity":"Rara"}})"
        << QStringList{"`rarity`", "`Rara`", "`Rare`", "`Unique (Foil)`"};
    // The modifiers in their short form take a range or true under a
    // name, and a name is refused as a row's of the stored form is.
    QTest::newRow("a modifier asked for a number")
        << R"({"filters":{"mods":{"+# to maximum Life":60}}})"
        << QStringList{"`mods`", "`+# to maximum Life`", "60", R"({"min":1,"max":2})", "true"};
    QTest::newRow("a modifier asked for false")
        << R"({"filters":{"mods":{"+# to maximum Life":false}}})"
        << QStringList{"`mods`", "`+# to maximum Life`", "false", "`groups`"};
    QTest::newRow("a modifier asked for a range with another key")
        << R"({"filters":{"mods":{"+# to maximum Life":{"minimum":60}}}})"
        << QStringList{"`mods`",
                       "`+# to maximum Life`",
                       R"({"minimum":60})",
                       R"({"min":1,"max":2})"};
    QTest::newRow("a short modifier that is part of a name")
        << R"({"filters":{"mods":{"cold resistance":true}}})"
        << QStringList{"`mods`",
                       "`cold resistance`",
                       "`+#% to Cold Resistance`",
                       "`+#% to Fire and Cold Resistances`"};
    QTest::newRow("a short modifier of no name")
        << R"({"filters":{"mods":{" ":true}}})" << QStringList{"`mods`", "names no modifier"};
    // The stored form's own key says which form it is.
    QTest::newRow("the short form beside the stored one")
        << R"({"filters":{"mods":{"groups":[],"+# to maximum Life":true}}})"
        << QStringList{"`mods`", "kind mods", "is not read", "unknown_key"};
    QTest::newRow("mods that are a text")
        << R"({"filters":{"mods":"+# to maximum Life"}})"
        << QStringList{"`mods`",
                       "kind mods",
                       R"({"+# to maximum Life":{"min":60,"max":90},"+#% to Cold Resistance":true})",
                       "is not read"};
    // As the stored form without a key is: the stats the search form starts
    // with, one group that has no row.
    QTest::newRow("mods that name nothing")
        << R"({"filters":{"mods":{}}})" << QStringList{"`mods`", "`rows`"};
    QTest::newRow("no such group")
        << R"({"off":["graft"]})" << QStringList{"`graft`", "`weapon`", "`misc`"};
    // Neither has a switch in the search form: a search with it off would
    // ask less than the form shows.
    QTest::newRow("the top row off") << R"({"off":["top"]})" << QStringList{"`top`", "`weapon`"};
    QTest::newRow("the stats off") << R"({"off":["stats"]})" << QStringList{"`stats`", "`weapon`"};
    QTest::newRow("a key that is neither")
        << R"({"filter":{"misc_filters.ilvl":{"min":75}}})" << QStringList{"`filters`", "`off`"};
    QTest::newRow("a name of a stored search")
        << R"({"name":"Rings","filters":{}})" << QStringList{"`filters`", "`off`"};
    QTest::newRow("no object") << R"([{"misc_filters.ilvl":{"min":75}}])"
                               << QStringList{"`filters`", "`off`"};
    QTest::newRow("filters that are no object")
        << R"({"filters":["misc_filters.ilvl"]})" << QStringList{"`filters`"};
    QTest::newRow("no JSON") << "ilvl 75" << QStringList{"`filters`", "`off`"};
}

void SearchJsonTest::whatACallerWritesWronglyIsRefusedWithWhatThereIs()
{
    QFETCH(QString, json);
    QFETCH(QStringList, named);
    const auto read = ReadFilters(json, m_catalog, modNames());
    QVERIFY(!read);
    for (const QString &part : named) {
        QVERIFY2(read.error().contains(part), qPrintable(part + " is not in: " + read.error()));
    }
    QVERIFY2(!read.error().contains('\n'), qPrintable(read.error()));
}

// A caller writes a choice as the list shows it, or as a stored search
// holds it: the state is the one the search form would hold.
void SearchJsonTest::aChoiceIsReadWhateverItsCase()
{
    const auto held = [this](const QString &id, const QString &written) -> QString {
        const auto read
            = ReadFilters(QString(R"({"filters":{"%1":{"value":"%2"}}})").arg(id, written),
                          m_catalog,
                          modNames());
        if (!read) {
            return "refused: " + read.error();
        }
        const auto index = static_cast<size_t>(m_catalog.indexOf(id));
        return std::get<ComboState>(read->states.at(index)).value;
    };
    QCOMPARE(held("type_filters.rarity", "rare"), "Rare");
    QCOMPARE(held("type_filters.rarity", "Rare"), "Rare");
    // The Type list's choice is held in lower case, as an item's class is.
    QCOMPARE(held("type_filters.category", "Captured Beasts"), "captured beasts");
    QCOMPARE(held("type_filters.category", "captured beasts"), "captured beasts");
    QCOMPARE(held("acquisition.legacy", "any LEGACY"), kAnyLegacyChoice);
    // The list's first entry asks nothing, as it does in the form.
    QCOMPARE(held("type_filters.rarity", kAnyFilterChoice), "");
    QCOMPARE(held("type_filters.rarity", ""), "");
}

// The search form holds a group the user added and a row not yet filled. A
// caller is refused both, so they are not written for one: what is written
// is read, and asks what the search asks. The store keeps them.
void SearchJsonTest::statsThatNameNothingAreNotWrittenForACaller()
{
    const ModRow life{.mod = "+# to maximum Life", .min = 60, .max = {}};
    const ModRow cold{.mod = "+#% to Cold Resistance", .min = {}, .max = {}, .enabled = false};
    const ModRow blank{.mod = "", .min = {}, .max = {}};
    Search held = makeSearch("Held");
    held.setGroupsOff({FilterGroup::Armour});
    ask(held, "misc_filters.ilvl", MinMaxState{.min = 75, .max = {}});
    ask(held,
        "acquisition.stats",
        ModsState{.groups = {
                      // As the form starts, and as it is after Add Stat Group.
                      {},
                      // A row added before and after the one that is filled;
                      // a bound typed into a row that has no name yet.
                      {.type = StatGroupType::Count,
                       .rows = {blank, life, {.mod = "", .min = 1, .max = {}}},
                       .min = 1},
                      // Nothing but a row that is not filled, in any type.
                      {.type = StatGroupType::Not, .rows = {blank}, .enabled = false},
                      // Switched off, and named: the user's, and a caller's.
                      {.rows = {cold}, .enabled = false},
                  }});
    const QString written
        = R"({"filters":{"acquisition.stats":{"groups":[)"
          R"({"type":"count","rows":[{"mod":"+# to maximum Life","min":60,"enabled":true}],)"
          R"("min":1,"enabled":true},)"
          R"({"type":"and","rows":[{"mod":"+#% to Cold Resistance","enabled":false}],)"
          R"("enabled":false}]},)"
          R"("misc_filters.ilvl":{"min":75}},"off":["armour"]})";
    QCOMPARE(WriteFilters(held), written);

    const auto read = ReadFilters(written, m_catalog, modNames());
    QVERIFY2(read, read ? "" : qPrintable(read.error()));
    QVERIFY(read->groups_off == held.groupsOff());
    const FilterState named = ModsState{
        .groups = {{.type = StatGroupType::Count, .rows = {life}, .min = 1},
                   {.rows = {cold}, .enabled = false}}};
    for (qsizetype index = 0; index < m_catalog.size(); ++index) {
        const bool stats = m_catalog[index].id == "acquisition.stats";
        QVERIFY2(read->states.at(static_cast<size_t>(index))
                     == (stats ? named : held.filterStateAt(index)),
                 qPrintable(m_catalog[index].id));
    }
    QVERIFY(WriteSearch(held).contains(R"("rows":[{"mod":"","enabled":true}])"));

    // Stats of which nothing is named are no filter, as any that is empty.
    ask(held, "acquisition.stats", ModsState{.groups = {{}, {.rows = {blank}}}});
    QCOMPARE(WriteFilters(held), R"({"filters":{"misc_filters.ilvl":{"min":75}},"off":["armour"]})");
    QCOMPARE(WriteFilters(makeSearch("Search 1")), R"({"filters":{},"off":[]})");

    // A name is what the search takes for one (ModRow::named): white space
    // is a name no item has, so the row takes part and no item matches. It
    // is written, since without it the search would be another, and a
    // caller is refused it.
    const ModRow spaced{.mod = " ", .min = {}, .max = {}};
    const FilterState spaces = ModsState{.groups = {{.rows = {blank, spaced}}}};
    QVERIFY(IsActive(spaces));
    ask(held, "acquisition.stats", spaces);
    const QString with_spaces
        = R"({"filters":{"acquisition.stats":{"groups":[)"
          R"({"type":"and","rows":[{"mod":" ","enabled":true}],"enabled":true}]},)"
          R"("misc_filters.ilvl":{"min":75}},"off":["armour"]})";
    QCOMPARE(WriteFilters(held), with_spaces);
    const auto refused = ReadFilters(with_spaces, m_catalog, modNames());
    QVERIFY(!refused);
    QVERIFY2(refused.error().contains("names no modifier"), qPrintable(refused.error()));
}

ACQ_TEST_GUILESS_MAIN(SearchJsonTest)
#include "tst_searchjson.moc"
