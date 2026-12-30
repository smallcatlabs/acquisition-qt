// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include <QTest>

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QSet>

#include <memory>

#include "filters/filtermatchers.h"
#include "filters/filterspec.h"
#include "filters/itemcategories.h"
#include "gamedata.h"
#include "pseudomods.h"
#include "testfixtures.h"
#include "testsuite.h"
#include "tradelink.h"
#include "util/gunzip.h"

// Reading a search link of the trade site (#766). The links are real searches
// of the maintainer's (tests/fixtures/trade-links), read with the excerpt of
// the real game data in tests/fixtures/repoe. What no real link here
// holds is a query written by hand in the shape the site's own page writes.
class TradeLinkTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void aRealSearchBecomesAStateForEachFilter_data();
    void aRealSearchBecomesAStateForEachFilter();
    void aLinkIsReadWholeOrAsItsId_data();
    void aLinkIsReadWholeOrAsItsId();
    void whatIsNoLinkIsRefusedInOneSentence_data();
    void whatIsNoLinkIsRefusedInOneSentence();
    void aQueryBecomesStatesAndNotes_data();
    void aQueryBecomesStatesAndNotes();
    void aNegativeBoundFindsTheNegatedLine_data();
    void aNegativeBoundFindsTheNegatedLine();
    void aTotalNamedLikeAModFindsWhatTheTotalCounts();
    void aQueryThatIsNotTheSitesIsRefused_data();
    void aQueryThatIsNotTheSitesIsRefused();
    void aQueryWithMoreStatsThanTheFormCanShowIsRefused();
    void aRealSearchIsWrittenAsTheSiteWroteIt_data();
    void aRealSearchIsWrittenAsTheSiteWroteIt();
    void whatWasReadIsWrittenAndReadAgain_data();
    void whatWasReadIsWrittenAndReadAgain();
    void aSearchBecomesAQueryAndNotes_data();
    void aSearchBecomesAQueryAndNotes();
    void aLinkNamesItsRealmAndLeague_data();
    void aLinkNamesItsRealmAndLeague();
    void everyPseudoModHasTheSitesIdForIt();
    void everyCategoryIsAChoiceOfTheFilter();
    void everyRarityIsAChoiceOfTheFilter();

private:
    // What a search asks, a line for each filter in force: the filter's id
    // and its value, after "(off) " when its group is. Then the notes, each
    // after "* ", and the keys that nothing read, each after "! ".
    QStringList describe(const TradeSearch &search) const;
    // A search that asks only this of these filters, by their ids.
    TradeSearch searchFor(const std::map<QString, FilterState> &asked) const;

    BuyoutManagerFixture m_buyouts;
    std::shared_ptr<const GameData> m_game_data;
    std::unique_ptr<FilterCatalog> m_catalog;
    QMap<QString, QString> m_ids; // of the real searches, by name
};

namespace {

    QByteArray fixture(const QString &path)
    {
        QFile file(QFINDTESTDATA("fixtures/" + path));
        if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
            qFatal("missing fixture %s", qPrintable(path));
        }
        return file.readAll();
    }

    QString bounds(const std::optional<double> &min, const std::optional<double> &max)
    {
        const auto end = [](const std::optional<double> &value) {
            return value ? QString::number(*value) : QString();
        };
        return end(min) + ".." + end(max);
    }

    QString valueOf(const TextState &state)
    {
        return state.query;
    }
    QString valueOf(const ComboState &state)
    {
        return state.value;
    }
    QString valueOf(const MinMaxState &state)
    {
        return bounds(state.min, state.max);
    }
    QString valueOf(const BoolState &state)
    {
        return *state.choice ? "yes" : "no";
    }
    QString valueOf(const SocketsState &state)
    {
        QString text;
        for (const auto &[name, count] :
             {std::pair{'r', state.r}, {'g', state.g}, {'b', state.b}, {'w', state.w}}) {
            if (count) {
                text += QString("%1%2 ").arg(QChar(name)).arg(*count);
            }
        }
        return text + bounds(state.min, state.max);
    }
    QString valueOf(const ModsState &state)
    {
        static const QStringList types{"and", "not", "if", "count", "sum"};
        QStringList groups;
        for (const StatGroup &group : state.groups) {
            QStringList rows;
            for (const ModRow &row : group.rows) {
                rows << QString("%1%2 %3%4")
                            .arg(row.enabled ? "" : "(off) ",
                                 row.mod,
                                 bounds(row.min, row.max),
                                 row.weight ? QString(" x%1").arg(*row.weight) : "");
            }
            groups << QString("%1%2 %3 [%4]")
                          .arg(group.enabled ? "" : "(off) ",
                               types.at(int(group.type)),
                               bounds(group.min, group.max),
                               rows.join("; "));
        }
        return groups.join(" + ");
    }

} // namespace

QStringList TradeLinkTest::describe(const TradeSearch &search) const
{
    QStringList lines;
    for (qsizetype index = 0; index < m_catalog->size(); ++index) {
        const FilterState &state = search.states.at(size_t(index));
        if (IsActive(state)) {
            const FilterSpec &spec = (*m_catalog)[index];
            lines << (search.groups_off.contains(spec.group) ? "(off) " : "") + spec.id + ": "
                         + std::visit([](const auto &value) { return valueOf(value); }, state);
        }
    }
    for (const QString &note : search.notes) {
        lines << "* " + note;
    }
    for (const QString &key : search.unread) {
        lines << "! " + key;
    }
    return lines;
}

void TradeLinkTest::initTestCase()
{
    m_game_data = GameData::Build({
        .item_classes = fixture("repoe/item_classes.min.json"),
        .base_items = fixture("repoe/base_items.json"),
        .stat_translations = {fixture("repoe/stat_translations.json")},
        .mods = "{}",
    });
    QCOMPARE(m_game_data->errors(), QStringList());
    m_catalog = std::make_unique<FilterCatalog>(
        BuildFilterCatalog(*m_buyouts.manager, *m_game_data));
    for (const QByteArray &line : fixture("trade-links/searches.txt").split('\n')) {
        if (!line.isEmpty() && !line.startsWith('#')) {
            const QByteArrayList search = line.split('\t');
            m_ids[search.at(0)] = search.at(1);
        }
    }
    QCOMPARE(m_ids.size(), 14);
}

void TradeLinkTest::aRealSearchBecomesAStateForEachFilter_data()
{
    QTest::addColumn<QStringList>("expected");
    // The query of each is beside its id in the fixture.
    QTest::newRow("q1") << QStringList{
        "type_filters.category: rings",
        "type_filters.rarity: Rare",
        "acquisition.stats: and .. [explicit +# to maximum Life 60..; explicit +#% to Fire "
        "Resistance 30..]",
    };
    QTest::newRow("q2") << QStringList{
        "type_filters.category: boots",
        "type_filters.rarity: Rare",
        "acquisition.stats: and .. [explicit +#% chance to Suppress Spell Damage ..]",
    };
    // The trade filters are switched off, and ask nothing.
    QTest::newRow("q2b") << QStringList{
        "type_filters.category: boots",
        "type_filters.rarity: Rare",
        "acquisition.stats: and .. [explicit +#% chance to Suppress Spell Damage ..]",
    };
    // The site adds "(Local)" to the text of this stat, and its category is
    // two item classes, a set of the Type list.
    QTest::newRow("q3") << QStringList{
        "type_filters.category: any one-handed sword",
        "type_filters.rarity: Rare",
        "acquisition.stats: and .. [explicit Adds # to # Physical Damage 20..]",
    };
    QTest::newRow("q3b") << QStringList{
        "type_filters.category: any one-handed sword",
        "type_filters.rarity: Rare",
        "acquisition.stats: and .. [explicit Adds # to # Physical Damage ..25]",
    };
    // An empty group leaves none.
    QTest::newRow("q4") << QStringList{
        "type_filters.category: body armours",
        "type_filters.rarity: Rare",
        "acquisition.stats: and .. [+# total maximum Life 50..] + "
        "sum 60.. [explicit +#% to Fire Resistance .. x1; "
        "explicit +#% to Cold Resistance .. x1; explicit +#% to Lightning Resistance .. x1] + "
        "count 2.. [explicit +#% to Fire Resistance ..; explicit +#% to Cold Resistance ..; "
        "explicit +#% to Lightning Resistance ..]",
    };
    QTest::newRow("q5") << QStringList{
        "type_filters.category: amulets",
        "type_filters.rarity: Rare",
        "misc_filters.mirrored: no",
        "acquisition.stats: and .. [+#% total to Fire Resistance 80..]",
    };
    QTest::newRow("q6") << QStringList{
        "type_filters.category: body armours",
        "type_filters.rarity: Rare",
        "(off) misc_filters.mirrored: no",
        "acquisition.stats: and .. [explicit #% increased Armour ..; explicit +# to maximum Life "
        "150..]",
    };
    QTest::newRow("covens") << QStringList{
        "acquisition.stats: and .. [+#% total to Cold Resistance ..]",
    };
    QTest::newRow("onemelee") << QStringList{
        "type_filters.category: one-handed melee weapon",
        "acquisition.stats: and .. [+#% total Attack Speed 20..]",
    };
    QTest::newRow("weighted") << QStringList{
        "acquisition.stats: sum 40.. [+# total maximum Life .. x2; explicit +# to maximum Mana .. "
        "x1; "
        "+# total maximum Energy Shield .. x1]",
    };
    // The site's pseudo stat of this text is the mod's total here (#780).
    QTest::newRow("negative") << QStringList{
        "acquisition.stats: and .. [#% increased Movement Speed ..-10]",
    };
    QTest::newRow("fractured") << QStringList{
        "acquisition.stats: and .. [fractured +#% to Lightning Resistance 20..]",
    };
    QTest::newRow("crafted") << QStringList{
        "acquisition.stats: and .. [crafted #% increased Movement Speed 20..]",
    };
}

void TradeLinkTest::aRealSearchBecomesAStateForEachFilter()
{
    QFETCH(QStringList, expected);
    const auto search = ReadTradeLink(m_ids.value(QTest::currentDataTag()),
                                      *m_catalog,
                                      *m_game_data);
    QVERIFY2(search, qPrintable(search ? QString() : search.error()));
    QCOMPARE(describe(*search), expected);
}

void TradeLinkTest::aLinkIsReadWholeOrAsItsId_data()
{
    QTest::addColumn<QString>("link");
    const QString site = "https://www.pathofexile.com/trade/search/";
    QTest::newRow("a link") << site + "Covens/%1";
    QTest::newRow("a league with a space") << site + "Hardcore%20Covens/%1";
    QTest::newRow("the live view") << site + "Covens/%1/live";
    QTest::newRow("a console's") << site + "xbox/Covens/%1";
    QTest::newRow("a console's live view") << site + "sony/Covens/%1/live";
    QTest::newRow("another language")
        << QString("https://br.pathofexile.com/trade/search/Covens/%1");
    QTest::newRow("without https") << QString("www.pathofexile.com/trade/search/Covens/%1");
    QTest::newRow("with spaces around it") << " " + site + "Covens/%1 \n";
    QTest::newRow("the id") << QString("%1");
}

void TradeLinkTest::aLinkIsReadWholeOrAsItsId()
{
    QFETCH(QString, link);
    const QString id = m_ids.value("q1");
    const auto whole = ReadTradeLink(id, *m_catalog, *m_game_data);
    // The id of a link holds a % of its own, so it is not put in with arg().
    const auto search = ReadTradeLink(QString(link).replace("%1", id), *m_catalog, *m_game_data);
    QVERIFY(whole);
    QVERIFY2(search, qPrintable(search ? QString() : search.error()));
    QVERIFY(IsActive(search->states.at(size_t(m_catalog->indexOf("type_filters.rarity")))));
    QCOMPARE(describe(*search), describe(*whole));
}

void TradeLinkTest::whatIsNoLinkIsRefusedInOneSentence_data()
{
    QTest::addColumn<QString>("link");
    QTest::addColumn<QString>("says");
    const QString site = "https://www.pathofexile.com/";
    const QString id = m_ids.value("q1");
    const QString poe2 = "This is a link of the Path of Exile 2 trade site";
    const QString short_id = "This link does not hold its search.";
    const QString none = "This is not a search link of the Path of Exile trade site.";
    const QString unreadable = "The search in this link could not be read.";
    QTest::newRow("Path of Exile 2") << site + "trade2/search/poe2/Standard/" + id << poe2;
    QTest::newRow("Path of Exile 2, no realm") << site + "trade2/search/Standard/" + id << poe2;
    QTest::newRow("the realm poe2") << site + "trade/search/poe2/Standard/" + id << poe2;
    QTest::newRow("a short link") << site + "trade/search/Standard/Q3rKXnTn" << short_id;
    QTest::newRow("its live view") << site + "trade/search/Standard/Q3rKXnTn/live" << short_id;
    QTest::newRow("a short id") << "Q3rKXnTn" << short_id;
    QTest::newRow("no search") << site + "trade/search/Standard" << none;
    QTest::newRow("the bulk exchange") << site + "trade/exchange/Standard/" + id << none;
    QTest::newRow("another site") << "https://example.com/trade/search/Standard/" + id << none;
    QTest::newRow("words") << "a ring with life" << none;
    QTest::newRow("nothing") << "" << none;
    QTest::newRow("an id cut short") << id.first(100) << unreadable;
}

void TradeLinkTest::whatIsNoLinkIsRefusedInOneSentence()
{
    QFETCH(QString, link);
    QFETCH(QString, says);
    const auto search = ReadTradeLink(link, *m_catalog, *m_game_data);
    QVERIFY(!search);
    QVERIFY2(search.error().startsWith(says), qPrintable(search.error()));
}

void TradeLinkTest::aQueryBecomesStatesAndNotes_data()
{
    QTest::addColumn<QByteArray>("query");
    QTest::addColumn<QStringList>("expected");
    const auto filters = [](const char *text) {
        return R"({"filters":{)" + QByteArray(text) + "}}";
    };
    const auto stats = [](const char *text) { return R"({"stats":[)" + QByteArray(text) + "]}"; };

    QTest::newRow("nothing") << QByteArray("{}") << QStringList();
    QTest::newRow("a term") << QByteArray(R"({"status":{"option":"online"},"term":"kaom"})")
                            << QStringList{"acquisition.name: kaom"};
    QTest::newRow("a name and a type")
        << QByteArray(R"({"name":"Kaom's Heart","type":"Glorious Plate"})")
        << QStringList{"acquisition.name: Kaom's Heart Glorious Plate"};
    QTest::newRow("a type") << QByteArray(R"({"type":"Glorious Plate"})")
                            << QStringList{"acquisition.name: Glorious Plate"};
    QTest::newRow("a variant") << QByteArray(
        R"({"type":{"option":"Vaal Grace","discriminator":"alt_x"},"name":null})")
                               << QStringList{"acquisition.name: Vaal Grace",
                                              "* The variant \"alt_x\" of \"Vaal Grace\" is not "
                                              "told apart from the others."};
    // Without its option a name or a type asks nothing, and nothing of it
    // is read: what it has beside is said, as any key that nothing reads.
    QTest::newRow("a name and a type without their option")
        << QByteArray(R"({"name":{},"type":{"discriminator":"alt_x"},"term":"kaom"})")
        << QStringList{"acquisition.name: kaom",
                       "* Nothing here reads \"type.discriminator\" of the link's search.",
                       "! type.discriminator"};
    QTest::newRow("a name that is empty")
        << QByteArray(R"({"name":"","term":"kaom"})")
        << QStringList{"acquisition.name: kaom",
                       "* Nothing here reads \"name\" of the link's search.",
                       "! name"};
    QTest::newRow("a type whose option is empty")
        << QByteArray(R"({"type":{"option":""},"term":"kaom"})")
        << QStringList{"acquisition.name: kaom",
                       "* Nothing here reads \"type.option\" of the link's search.",
                       "! type.option"};

    // The shape the site's API takes a search in. What orders the listings
    // beside it is the site's.
    QTest::newRow("wrapped as the site's API takes it")
        << QByteArray(R"({"query":{"status":{"option":"online"},)"
                      R"("filters":{"misc_filters":{"filters":{"ilvl":{"min":75}}}}},)"
                      R"("sort":{"price":"asc"}})")
        << QStringList{"misc_filters.ilvl: 75..",
                       "* \"sort\" is about the order of the site's listings and has no meaning "
                       "here."};
    // A key that nothing reads is said, wherever it is: the search is not
    // the one that was written (#985).
    QTest::newRow("a key of no meaning")
        << QByteArray(R"({"filter":{"misc_filters":{"filters":{"ilvl":{"min":75}}}}})")
        << QStringList{"* Nothing here reads \"filter\" of the link's search.", "! filter"};
    QTest::newRow("a key of no meaning in a filter")
        << filters(R"("misc_filters":{"filters":{"ilvl":{"minimum":75},"quality":{"min":20}}})")
        << QStringList{"misc_filters.quality: 20..",
                       "* Nothing here reads \"filters.misc_filters.filters.ilvl.minimum\" of the "
                       "link's search.",
                       "! filters.misc_filters.filters.ilvl.minimum"};
    QTest::newRow("a key of no meaning in a group of filters")
        << filters(R"("misc_filters":{"filter":{"ilvl":{"min":75}}})")
        << QStringList{"* Nothing here reads \"filters.misc_filters.filter\" of the link's "
                       "search.",
                       "! filters.misc_filters.filter"};
    QTest::newRow("a key of no meaning in a stat")
        << stats(R"({"type":"and","filters":[{"id":"explicit.stat_3299347043"},
                    {"id":"explicit.stat_3372524247","val":{"min":60}}]})")
        << QStringList{"acquisition.stats: and .. [explicit +# to maximum Life ..; "
                       "explicit +#% to Fire Resistance ..]",
                       "* Nothing here reads \"stats[0].filters[1].val\" of the link's search.",
                       "! stats[0].filters[1].val"};
    QTest::newRow("a key of no meaning beside a wrapped search")
        << QByteArray(R"({"query":{"term":"kaom"},"sorted":{"price":"asc"}})")
        << QStringList{"acquisition.name: kaom",
                       "* Nothing here reads \"sorted\" of the link's search.",
                       "! sorted"};
    // A name or a type with variants is an object, and no other than the
    // rest of the search: a key of it that nothing reads is said too.
    QTest::newRow("a key of no meaning in a type")
        << QByteArray(R"({"type":{"opton":"Glorious Plate"}})")
        << QStringList{"* Nothing here reads \"type.opton\" of the link's search.", "! type.opton"};
    QTest::newRow("a key of no meaning beside a type's option")
        << QByteArray(R"({"type":{"option":"Vaal Grace","discriminater":"alt_x"}})")
        << QStringList{"acquisition.name: Vaal Grace",
                       "* Nothing here reads \"type.discriminater\" of the link's search.",
                       "! type.discriminater"};
    // A filter reads of its value what its kind has: a bound, a choice,
    // the sockets. What is written beside that is a key that nothing reads.
    QTest::newRow("a choice in a range")
        << filters(R"("misc_filters":{"filters":{"ilvl":{"min":75,"option":"false"}}})")
        << QStringList{"misc_filters.ilvl: 75..",
                       "* Nothing here reads \"filters.misc_filters.filters.ilvl.option\" of the "
                       "link's search.",
                       "! filters.misc_filters.filters.ilvl.option"};
    QTest::newRow("a bound in a flag")
        << filters(R"("misc_filters":{"filters":{"corrupted":{"option":"true","min":1}}})")
        << QStringList{"misc_filters.corrupted: yes",
                       "* Nothing here reads \"filters.misc_filters.filters.corrupted.min\" of "
                       "the link's search.",
                       "! filters.misc_filters.filters.corrupted.min"};
    QTest::newRow("a socket colour in a choice")
        << filters(R"("type_filters":{"filters":{"rarity":{"option":"rare","r":1}}})")
        << QStringList{"type_filters.rarity: Rare",
                       "* Nothing here reads \"filters.type_filters.filters.rarity.r\" of the "
                       "link's search.",
                       "! filters.type_filters.filters.rarity.r"};
    QTest::newRow("a text in sockets")
        << filters(R"("socket_filters":{"filters":{"links":{"min":5,"input":"x"}}})")
        << QStringList{"socket_filters.links: 5..",
                       "* Nothing here reads \"filters.socket_filters.filters.links.input\" of "
                       "the link's search.",
                       "! filters.socket_filters.filters.links.input"};
    // The site writes null for what was emptied, which asks nothing.
    QTest::newRow("a key of no meaning that is null")
        << QByteArray(R"({"filter":null,"term":"kaom"})") << QStringList{"acquisition.name: kaom"};

    // Each source is a mod name of its own.
    QTest::newRow("a stat from several sources in one group")
        << stats(R"({"type":"count","value":{"min":1},"filters":[
                        {"id":"explicit.stat_3299347043","value":{"min":60}},
                        {"id":"implicit.stat_3299347043","value":{"min":20}},
                        {"id":"crafted.stat_3299347043"},
                        {"id":"fractured.stat_3299347043"},
                        {"id":"enchant.stat_2250533757"}]})")
        << QStringList{"acquisition.stats: count 1.. [explicit +# to maximum Life 60..; "
                       "implicit +# to maximum Life 20..; crafted +# to maximum Life ..; "
                       "fractured +# to maximum Life ..; enchant #% increased Movement Speed ..]"};
    QTest::newRow("a stat of a source that is not told apart here")
        << stats(R"({"type":"and","filters":[{"id":"scourge.stat_3299347043"},
                                             {"id":"explicit.stat_3372524247"}]})")
        << QStringList{"acquisition.stats: and .. [explicit +#% to Fire Resistance ..]",
                       "* The stat \"+# to maximum Life\" (scourge.stat_3299347043) has no "
                       "counterpart here."};

    // The site has two stats of this one text, as it has others whose texts
    // differ only by a "(Local)" at the end. Each pair is one mod name here.
    const QString one_mod = "* Two of the site's stats are one mod here, which a group asks for "
                            "once, with the bounds of the first.";
    // Said once, whatever the number of them.
    QTest::newRow("two stats that are one mod in one group")
        << stats(R"({"type":"weight2","value":{"min":9},"filters":[
                        {"id":"explicit.stat_3680664274","value":{"min":20}},
                        {"id":"explicit.stat_492027537","value":{"min":5}},
                        {"id":"explicit.stat_492027537"},
                        {"id":"implicit.stat_492027537"}]})")
        << QStringList{
               "acquisition.stats: sum 9.. [explicit +#% chance to Suppress Spell Damage 20..; "
               "implicit +#% chance to Suppress Spell Damage ..]",
               one_mod};
    QTest::newRow("two stats that are one mod in a group each")
        << stats(R"({"type":"and","filters":[{"id":"explicit.stat_3680664274"}]},
                    {"type":"and","filters":[{"id":"explicit.stat_492027537"}]})")
        << QStringList{
               "acquisition.stats: and .. [explicit +#% chance to Suppress Spell Damage ..] + "
               "and .. [explicit +#% chance to Suppress Spell Damage ..]"};
    // A row that is switched off counts nothing, so it takes no other's place.
    QTest::newRow("two stats that are one mod, the first switched off")
        << stats(R"({"type":"and","filters":[{"id":"explicit.stat_3680664274","disabled":true},
                                             {"id":"explicit.stat_492027537"}]})")
        << QStringList{
               "acquisition.stats: and .. [(off) explicit +#% chance to Suppress Spell Damage ..; "
               "explicit +#% chance to Suppress Spell Damage ..]"};

    QTest::newRow("bounds, a flag and sockets")
        << filters(R"("weapon_filters":{"filters":{"aps":{"min":1.5,"max":null}}},
                      "req_filters":{"filters":{"lvl":{"max":60}}},
                      "misc_filters":{"filters":{"corrupted":{"option":"true"},
                                                 "split":{"option":"any"},"quality":null,
                                                 "ilvl":{"min":null,"max":null}}},
                      "socket_filters":{"filters":{"sockets":{"r":1,"w":2,"min":5},
                                                   "links":{"b":3,"max":4}}})")
        << QStringList{"weapon_filters.aps: 1.5..",
                       "socket_filters.sockets: r1 w2 5..",
                       "socket_filters.links: b3 ..4",
                       "req_filters.lvl: ..60",
                       "misc_filters.corrupted: yes"};
    // Said once, whatever the number of them.
    QTest::newRow("what the site compares at maximum quality")
        << filters(R"("weapon_filters":{"filters":{"pdps":{"min":300}}},
                      "armour_filters":{"filters":{"ar":{"min":1000},"es":{"min":100}}})")
        << QStringList{"weapon_filters.pdps: 300..",
                       "armour_filters.ar: 1000..",
                       "armour_filters.es: 100..",
                       "* Armour, evasion, energy shield, ward and damage per second are compared "
                       "as the item shows them; the site compares them at maximum quality."};
    QTest::newRow("filters with no counterpart")
        << filters(R"("heist_filters":{"filters":{"heist_wings":{"min":2}}},
                      "type_filters":{"filters":{"category":{"option":"map.scarab"}}},
                      "trade_filters":{"filters":{"price":{"min":null,"max":1,"option":"chaos"},
                                                  "account":{"input":"someone"},
                                                  "sale_type":{"option":"any"}}})")
        << QStringList{
               "* There is no filter here for \"heist_filters.heist_wings\".",
               "* \"trade_filters.account\" is about a listing on the site and has no meaning "
               "here.",
               "* \"trade_filters.price\" is about a listing on the site and has no meaning here.",
               "* There is no choice here for \"map.scarab\" of \"type_filters.category\"."};
    // Nothing of it is read, so it is said as a key that nothing reads.
    QTest::newRow("a filter with a value of another kind")
        << filters(R"("misc_filters":{"filters":{"corrupted":{"min":1}}})")
        << QStringList{"* Nothing here reads \"filters.misc_filters.filters.corrupted.min\" of "
                       "the link's search.",
                       "! filters.misc_filters.filters.corrupted.min"};
    // A choice the filter has not is of its kind, and has its own sentence.
    QTest::newRow("a flag with a choice that is none")
        << filters(R"("misc_filters":{"filters":{"corrupted":{"option":"maybe"}}})")
        << QStringList{"* There is no choice here for \"maybe\" of \"misc_filters.corrupted\"."};

    QTest::newRow("the types of a group")
        << stats(R"({"type":"and","filters":[{"id":"explicit.stat_3299347043"}]},
                    {"type":"not","filters":[{"id":"implicit.stat_3299347043"}]},
                    {"type":"if","filters":[{"id":"crafted.stat_3299347043","value":{"max":9}}]},
                    {"type":"weight2","value":{"max":50},
                     "filters":[{"id":"explicit.stat_3299347043","value":{"min":2,"weight":0.5}}]},
                    {"type":"mercenary","filters":[{"id":"mercenary.skill_1"}]},
                    {"type":"crucible","filters":[]})")
        << QStringList{"acquisition.stats: and .. [explicit +# to maximum Life ..] + "
                       "not .. [implicit +# to maximum Life ..] + "
                       "if .. [crafted +# to maximum Life ..9] + "
                       "sum ..50 [explicit +# to maximum Life 2.. x0.5]",
                       "* A stat group of the type \"mercenary\" has no counterpart here.",
                       "* A stat group of the type \"crucible\" has no counterpart here."};
    QTest::newRow("a bound in the site's first weighted sum")
        << stats(R"({"type":"weight","filters":[{"id":"explicit.stat_3299347043",
                                                 "value":{"min":2,"weight":3}}]})")
        << QStringList{"acquisition.stats: sum .. [explicit +# to maximum Life 2.. x3]",
                       "* The site's \"Weighted Sum\" group is opened as a \"Weighted Sum v2\" "
                       "group, which reads the min and max of a stat differently."};
    QTest::newRow("what is switched off")
        << stats(R"({"type":"and","filters":[{"id":"explicit.stat_3299347043","disabled":true},
                                             {"id":"explicit.stat_3372524247","disabled":false}]},
                    {"type":"count","disabled":true,"value":{"min":1},
                     "filters":[{"id":"explicit.stat_4220027924"}]})")
        << QStringList{"acquisition.stats: and .. [(off) explicit +# to maximum Life ..; "
                       "explicit +#% to Fire Resistance ..] + "
                       "(off) count 1.. [explicit +#% to Cold Resistance ..]"};
    // Type and Rarity are the site's group, and have no switch here.
    QTest::newRow("filter groups that are switched off")
        << filters(R"("armour_filters":{"disabled":true,"filters":{"block":{"min":20}}},
                      "map_filters":{"disabled":false,"filters":{"map_tier":{"min":16}}},
                      "misc_filters":{"disabled":true,"filters":{"split":{"option":"any"}}},
                      "type_filters":{"disabled":true,"filters":{"rarity":{"option":"rare"}}})")
        << QStringList{"(off) armour_filters.block: 20..",
                       "map_filters.map_tier: 16..",
                       "* \"type_filters\" is switched off in the link."};
    // A group whose only stat has no counterpart leaves none.
    QTest::newRow("a total of the site's that is none here")
        << stats(R"({"type":"and","filters":[{"id":"pseudo.pseudo_count_resistances"}]},
                    {"type":"and","filters":[{"id":"explicit.stat_3299347043"}]})")
        << QStringList{"acquisition.stats: and .. [explicit +# to maximum Life ..]",
                       "* The stat \"pseudo.pseudo_count_resistances\" has no counterpart here."};
    // Said once, whatever the number of them, and not of a total that is
    // counted here as the site counts it.
    QTest::newRow("totals that are read as the plain stat")
        << stats(R"({"type":"and","filters":[{"id":"pseudo.pseudo_adds_fire_damage"}]},
                    {"type":"not","filters":[{"id":"pseudo.pseudo_adds_fire_damage"}]},
                    {"type":"and","filters":[{"id":"pseudo.pseudo_adds_damage_to_attacks"}]})")
        << QStringList{"acquisition.stats: and .. [Adds # to # Fire Damage ..] + "
                       "not .. [Adds # to # Fire Damage ..] + "
                       "and .. [Adds # to # Damage to Attacks ..]",
                       "* The site's totals of added damage, other than those to Attacks, are read "
                       "here as the plain stat of the same text, which can find other items."};
    QTest::newRow("a stat with an option, and one the game data lacks")
        << stats(R"({"type":"and","filters":[{"id":"explicit.stat_3299347043","value":{"option":3}},
                                             {"id":"explicit.stat_1"}]})")
        << QStringList{"* The stat \"+# to maximum Life\" (explicit.stat_3299347043) is asked with "
                       "an option, which has no counterpart here.",
                       "* The stat \"explicit.stat_1\" has no counterpart here."};
}

void TradeLinkTest::aQueryBecomesStatesAndNotes()
{
    QFETCH(QByteArray, query);
    QFETCH(QStringList, expected);
    const auto search = ReadTradeQuery(query, *m_catalog, *m_game_data);
    QVERIFY2(search, qPrintable(search ? QString() : search.error()));
    QCOMPARE(describe(*search), expected);
    // Without a stat group the filter is as in a new search.
    const auto stats = m_catalog->indexOf("acquisition.stats");
    QVERIFY(!std::get<ModsState>(search->states.at(size_t(stats))).groups.empty());
}

// #780: the site asks for "10% reduced Movement Speed" as its increased stat
// at -10, and the search a link opens finds such an item: the explicit stat's
// or, in a real search, its pseudo stat's.
void TradeLinkTest::aNegativeBoundFindsTheNegatedLine_data()
{
    QTest::addColumn<QByteArray>("query");
    QTest::addColumn<QString>("stat");
    QTest::newRow("explicit") << QByteArray(R"({"stats":[{"type":"and","filters":[
        {"id":"explicit.stat_2250533757","value":{"max":-10}}]}]})")
                              << "explicit #% increased Movement Speed";
    QTest::newRow("pseudo") << QByteArray() << "#% increased Movement Speed";
}

void TradeLinkTest::aNegativeBoundFindsTheNegatedLine()
{
    QFETCH(QByteArray, query);
    QFETCH(QString, stat);
    const auto search = query.isEmpty()
                            ? ReadTradeLink(m_ids.value("negative"), *m_catalog, *m_game_data)
                            : ReadTradeQuery(query, *m_catalog, *m_game_data);
    QVERIFY(search);
    QCOMPARE(describe(*search), QStringList{"acquisition.stats: and .. [" + stat + " ..-10]"});

    const auto boots = [this](const QString &line) {
        const QString json = R"json({
            "baseType": "Iron Greaves", "frameType": 2, "frameTypeId": "Rare", "h": 2,
            "icon": "https://web.poecdn.com/image/test.png", "id": "boots", "identified": true,
            "ilvl": 84, "name": "Alpha Pace", "typeLine": "Iron Greaves", "verified": false,
            "w": 2, "x": 0, "y": 0, "explicitMods": [{"description": "%1"}]
        })json";
        return makeTestItem(*m_game_data,
                            json.arg(line).toUtf8().constData(),
                            makeTestStashLocation());
    };
    const auto stats = m_catalog->indexOf("acquisition.stats");
    const auto finds = [&](const Item &item) {
        return MatchesFilter(item, (*m_catalog)[stats], search->states.at(size_t(stats)));
    };
    QVERIFY(finds(boots("10% reduced Movement Speed")));
    QVERIFY(!finds(boots("5% reduced Movement Speed")));
    QVERIFY(!finds(boots("10% increased Movement Speed")));
}

// The site's total of increased Cold Damage counts increased Elemental Damage,
// and its explicit stat of the same text does not.
void TradeLinkTest::aTotalNamedLikeAModFindsWhatTheTotalCounts()
{
    const QString json = R"json({
        "baseType": "Iron Ring", "frameType": 2, "frameTypeId": "Rare", "h": 1,
        "icon": "https://web.poecdn.com/image/test.png", "id": "ring", "identified": true,
        "ilvl": 84, "name": "Alpha Loop", "typeLine": "Iron Ring", "verified": false,
        "w": 1, "x": 0, "y": 0,
        "explicitMods": [{"description": "12% increased Elemental Damage"}]
    })json";
    const Item ring = makeTestItem(*m_game_data, json.toUtf8().constData(), makeTestStashLocation());
    const auto stats = m_catalog->indexOf("acquisition.stats");
    const auto read = [this](const char *id) {
        return ReadTradeQuery(R"({"stats":[{"type":"and","filters":[{"id":")" + QByteArray(id)
                                  + R"(","value":{"min":10}}]}]})",
                              *m_catalog,
                              *m_game_data);
    };
    const auto total = read("pseudo.pseudo_increased_cold_damage");
    QVERIFY(total);
    QCOMPARE(describe(*total),
             QStringList{"acquisition.stats: and .. [pseudo #% increased Cold Damage 10..]"});
    QVERIFY(MatchesFilter(ring, (*m_catalog)[stats], total->states.at(size_t(stats))));

    const auto mod = read("explicit.stat_3291658075");
    QVERIFY(mod);
    QCOMPARE(describe(*mod),
             QStringList{"acquisition.stats: and .. [explicit #% increased Cold Damage 10..]"});
    QVERIFY(!MatchesFilter(ring, (*m_catalog)[stats], mod->states.at(size_t(stats))));
}

void TradeLinkTest::aQueryThatIsNotTheSitesIsRefused_data()
{
    QTest::addColumn<QByteArray>("query");
    QTest::newRow("empty") << QByteArray();
    QTest::newRow("not JSON") << QByteArray("stats");
    QTest::newRow("cut short") << QByteArray(R"({"stats":[{"type":"and")");
    QTest::newRow("a list") << QByteArray("[]");
    // What is read is the text whole: a search with text after it is none,
    // and is not read as far as it goes.
    QTest::newRow("text after it") << QByteArray(R"({"term":"kaom"}junk)");
    QTest::newRow("a second search after it") << QByteArray(R"({"term":"kaom"}{"term":"heart"})");
    QTest::newRow("a name that is a number") << QByteArray(R"({"name":5})");
    QTest::newRow("a bound that is a text")
        << QByteArray(R"({"filters":{"misc_filters":{"filters":{"ilvl":{"min":"x"}}}}})");
    QTest::newRow("deeper than any query") << R"({"stats":)" + QByteArray(1000000, '[');
    QTest::newRow("deeper, where nothing reads it") << R"({"x":)" + QByteArray(1000000, '[');
    QTest::newRow("deeper, in a name") << R"({"name":)" + QByteArray(1000000, '[');
}

void TradeLinkTest::aQueryThatIsNotTheSitesIsRefused()
{
    QFETCH(QByteArray, query);
    const auto search = ReadTradeQuery(query, *m_catalog, *m_game_data);
    QVERIFY(!search);
    QCOMPARE(search.error(), QString("The search in this link could not be read."));
}

// The form builds its widgets for every stat, and a few bytes of gzip can hold
// thousands of them.
void TradeLinkTest::aQueryWithMoreStatsThanTheFormCanShowIsRefused()
{
    const auto query = [](int stats) {
        const QByteArray stat = R"({"id":"explicit.stat_3299347043"},)";
        return R"({"stats":[{"type":"and","filters":[)" + stat.repeated(stats).chopped(1) + "]}]}";
    };
    QVERIFY(ReadTradeQuery(query(100), *m_catalog, *m_game_data));
    const auto refused = ReadTradeQuery(query(101), *m_catalog, *m_game_data);
    QVERIFY(!refused);
    QCOMPARE(refused.error(), QString("The search in this link has more than 100 stats."));
}

TradeSearch TradeLinkTest::searchFor(const std::map<QString, FilterState> &asked) const
{
    TradeSearch search;
    for (const FilterSpec &spec : *m_catalog) {
        const auto found = asked.find(spec.id);
        search.states.push_back(found == asked.end() ? MakeDefaultState(spec) : found->second);
    }
    return search;
}

// A query without what asks nothing, which is not read: the site writes it for
// what was opened and emptied, or switched and switched back.
static QJsonObject withoutWhatAsksNothing(const QByteArray &json)
{
    const auto on = [](QJsonObject object) {
        if (object.value("disabled") == false) {
            object.remove("disabled");
        }
        return object;
    };
    QJsonObject query = QJsonDocument::fromJson(json).object();
    QJsonArray groups;
    for (const QJsonValue &group : query["stats"].toArray()) {
        QJsonObject kept = on(group.toObject());
        QJsonArray stats;
        for (const QJsonValue &stat : kept["filters"].toArray()) {
            stats.append(on(stat.toObject()));
        }
        kept["filters"] = stats;
        if (!stats.isEmpty()) {
            groups.append(kept);
        }
    }
    query["stats"] = groups;
    QJsonObject filters;
    const QJsonObject site = query["filters"].toObject();
    for (auto group = site.begin(); group != site.end(); ++group) {
        QJsonObject kept = on(group->toObject());
        QJsonObject asked = kept["filters"].toObject();
        for (const QString &id : asked.keys()) {
            if (asked[id] == QJsonObject{{"option", "any"}}) {
                asked.remove(id);
            }
        }
        kept["filters"] = asked;
        if (!asked.isEmpty()) {
            filters[group.key()] = kept;
        }
    }
    query["filters"] = filters;
    return query;
}

// Each real search, read and written again, is the site's own query.
void TradeLinkTest::aRealSearchIsWrittenAsTheSiteWroteIt_data()
{
    QTest::addColumn<bool>("exactly");
    for (const char *name : {"q1", "q2", "covens", "negative", "fractured", "crafted"}) {
        QTest::newRow(name) << true;
    }
    for (const char *name : {"q2b", "q3", "q3b", "q4", "q5", "q6", "weighted", "onemelee"}) {
        QTest::newRow(name) << false;
    }
}

void TradeLinkTest::aRealSearchIsWrittenAsTheSiteWroteIt()
{
    QFETCH(bool, exactly);
    const auto decoded = [](const QString &id) {
        return Util::Gunzip(QByteArray::fromBase64(id.toLatin1(), QByteArray::Base64UrlEncoding))
            .value_or(QByteArray());
    };
    const QString id = m_ids.value(QTest::currentDataTag());
    const auto search = ReadTradeLink(id, *m_catalog, *m_game_data);
    QVERIFY(search);
    const TradeLink written = WriteTradeLink(*search, *m_catalog, *m_game_data, "pc", "Standard");
    const QString address = "https://www.pathofexile.com/trade/search/Standard/";
    QVERIFY2(written.link.startsWith(address), qPrintable(written.link));

    QByteArray original = decoded(id);
    const QByteArray query = decoded(written.link.sliced(address.size()));
    // The site has two stats of this text, which are one here: the first of
    // them is written, whichever was read.
    const bool twin = original.contains("492027537");
    original.replace("492027537", "3680664274");
    // The weighted sum here is the site's second type, whichever was read.
    const bool first_sum = original.contains(R"("type":"weight")");
    original.replace(R"("type":"weight")", R"("type":"weight2")");
    QCOMPARE(QJsonDocument(withoutWhatAsksNothing(query)).toJson(),
             QJsonDocument(withoutWhatAsksNothing(original)).toJson());
    QCOMPARE(!twin && !first_sum
                 && (QJsonDocument::fromJson(query) == QJsonDocument::fromJson(original)),
             exactly);

    const auto again = ReadTradeLink(written.link, *m_catalog, *m_game_data);
    QVERIFY2(again, qPrintable(again ? QString() : again.error()));
    QCOMPARE(describe(*again), describe(*search));
}

void TradeLinkTest::whatWasReadIsWrittenAndReadAgain_data()
{
    aQueryBecomesStatesAndNotes_data();
}

// Whatever a query leaves of itself here is in the link that is written.
void TradeLinkTest::whatWasReadIsWrittenAndReadAgain()
{
    QFETCH(QByteArray, query);
    const auto asked = [this](const TradeSearch &search) {
        QStringList lines = describe(search);
        // A note is of the reading, and a key that nothing read left
        // nothing of itself.
        lines.removeIf(
            [](const QString &line) { return line.startsWith("* ") || line.startsWith("! "); });
        // A weight that is absent is 1, which is written.
        lines.replaceInStrings(" x1", "");
        // The site's totals that are read as the plain stat are not what that
        // stat is, so it is written as the explicit one.
        return lines.replaceInStrings("[Adds # to # Fire Damage",
                                      "[explicit Adds # to # Fire Damage");
    };
    const auto search = ReadTradeQuery(query, *m_catalog, *m_game_data);
    QVERIFY(search);
    QStringList notes;
    const QByteArray written = WriteTradeQuery(*search, *m_catalog, *m_game_data, notes);
    const auto again = ReadTradeQuery(written, *m_catalog, *m_game_data);
    QVERIFY2(again, written.constData());
    QCOMPARE(asked(*again), asked(*search));
}

void TradeLinkTest::aSearchBecomesAQueryAndNotes_data()
{
    QTest::addColumn<TradeSearch>("search");
    QTest::addColumn<QByteArray>("stats");
    QTest::addColumn<QByteArray>("filters");
    QTest::addColumn<QStringList>("notes");
    const auto stats = [this](std::vector<StatGroup> groups) {
        return searchFor({{"acquisition.stats", ModsState{std::move(groups)}}});
    };
    const QByteArray no_stats = R"({"type":"and","filters":[]})";
    const QString any_source
        = "A stat with no source before its name is one of any source here; "
          "the link asks for the explicit one, or for that of the first source "
          "the site has.";

    QTest::newRow("nothing") << searchFor({}) << no_stats << QByteArray() << QStringList();
    // A row that was just added and one that is switched off, in a group of
    // each kind of bounds.
    QTest::newRow("groups")
        << stats({{.type = StatGroupType::Not,
                   .rows = {{.mod = "implicit +# to maximum Life", .weight = 3}, {}},
                   .min = 7},
                  {.rows = {{}}},
                  {.type = StatGroupType::Count,
                   .rows = {{.mod = "crafted +# to maximum Life", .min = 1.5, .enabled = false}},
                   .min = 2,
                   .max = 3,
                   .enabled = false},
                  {.type = StatGroupType::WeightedSum,
                   .rows = {{.mod = "explicit +# to maximum Life", .min = 5, .weight = -0.5},
                            {.mod = "explicit +# to maximum Mana"}},
                   .max = 40}})
        << no_stats
               + R"(,{"type":"not","filters":[{"id":"implicit.stat_3299347043"}]},)"
                 R"({"type":"count","filters":[{"id":"crafted.stat_3299347043","value":{"min":1.5},)"
                 R"("disabled":true}],"value":{"min":2,"max":3},"disabled":true},)"
                 R"({"type":"weight2","filters":[{"id":"explicit.stat_3299347043",)"
                 R"("value":{"min":5,"weight":-0.5},"disabled":false},)"
                 R"({"id":"explicit.stat_1050105434","value":{"weight":1},"disabled":false}],)"
                 R"("value":{"max":40}})"
        << QByteArray() << QStringList();
    // The site's pseudo stat of this text is the mod from every source, as
    // the name is here; of the others the explicit one is the nearest.
    QTest::newRow("stats of any source")
        << stats({{.rows = {{.mod = "#% increased Movement Speed"},
                            {.mod = "+# to maximum life"},
                            {.mod = "+# to maximum Mana"}}}})
        << QByteArray(R"({"type":"and","filters":[{"id":"pseudo.pseudo_increased_movement_speed"},)"
                      R"({"id":"explicit.stat_3299347043"},{"id":"explicit.stat_1050105434"}]})")
        << QByteArray() << QStringList{any_source};
    // The site has one stat for both ways the game writes it (T37).
    QTest::newRow("a negated name")
        << stats({{.rows = {{.mod = "explicit #% reduced Movement Speed", .min = 5, .max = 10},
                            {.mod = "explicit #% reduced Movement Speed"}}}})
        << QByteArray(R"({"type":"and","filters":[{"id":"explicit.stat_2250533757",)"
                      R"("value":{"min":-10,"max":-5},"disabled":false},)"
                      R"({"id":"explicit.stat_2250533757","value":{"max":0},"disabled":false}]})")
        << QByteArray()
        << QStringList{"\"#% reduced Movement Speed\" is asked for as the site's \"#% increased "
                       "Movement Speed\", below zero."};
    QTest::newRow("a negated name with a bound below zero")
        << stats({{.rows = {{.mod = "explicit #% reduced Movement Speed", .min = -5}}}})
        << QByteArray(R"({"type":"and","filters":[{"id":"explicit.stat_2250533757",)"
                      R"("value":{"max":0},"disabled":false}]})")
        << QByteArray()
        << QStringList{"\"#% reduced Movement Speed\" is asked for as the site's \"#% increased "
                       "Movement Speed\", below zero."};
    QTest::newRow("a total of added damage in another case")
        << stats({{.rows = {{.mod = "adds # to # damage to attacks"}}}})
        << QByteArray(R"({"type":"and","filters":[{"id":"pseudo.pseudo_adds_damage_to_attacks"}]})")
        << QByteArray() << QStringList();
    // A name is one whatever its case, and so is its source.
    QTest::newRow("a source in another case")
        << stats({{.rows = {{.mod = "Implicit +# to Maximum Life"}}}})
        << QByteArray(R"({"type":"and","filters":[{"id":"implicit.stat_3299347043"}]})")
        << QByteArray() << QStringList();
    QTest::newRow("a stat the site lacks")
        << stats({{.rows = {{.mod = "no such stat"}, {.mod = "implicit no such stat"}}}})
        << no_stats << QByteArray()
        << QStringList{"The site has no stat \"no such stat\".",
                       "The site has no stat \"implicit no such stat\"."};

    // Which of the two is meant is only known with the Type.
    const auto asked_of = [this](const QString &category, const QString &mod) {
        return searchFor({{"acquisition.stats", ModsState{{{.rows = {{.mod = mod}}}}}},
                          {"type_filters.category", ComboState{category}}});
    };
    const auto of_type = [](const char *id) {
        return R"("type_filters":{"disabled":false,"filters":{"category":{"option":")"
               + QByteArray(id) + R"("}}})";
    };
    const auto one_stat = [](const char *id) {
        return R"({"type":"and","filters":[{"id":")" + QByteArray(id) + R"("}]})";
    };
    QTest::newRow("a defence of an armour")
        << asked_of("boots", "explicit #% increased Armour") << one_stat("explicit.stat_1062208444")
        << of_type("armour.boots") << QStringList();
    QTest::newRow("a defence of an armour, in another case")
        << asked_of("boots", "explicit #% increased armour") << one_stat("explicit.stat_1062208444")
        << of_type("armour.boots") << QStringList();
    QTest::newRow("a defence on a weapon")
        << asked_of("bows", "explicit #% increased Armour") << one_stat("explicit.stat_2866361420")
        << of_type("weapon.bow") << QStringList();
    QTest::newRow("a defence of another item")
        << asked_of("rings", "explicit #% increased Armour") << one_stat("explicit.stat_2866361420")
        << of_type("accessory.ring") << QStringList();
    QTest::newRow("attack speed of a weapon")
        << asked_of("any weapon", "implicit #% increased Attack Speed")
        << one_stat("implicit.stat_210067635") << of_type("weapon") << QStringList();
    QTest::newRow("attack speed of an armour")
        << asked_of("gloves", "explicit #% increased Attack Speed")
        << one_stat("explicit.stat_681332047") << of_type("armour.gloves") << QStringList();
    QTest::newRow("a stat the site has twice")
        << asked_of("", "explicit #% increased Armour") << one_stat("explicit.stat_2866361420")
        << QByteArray()
        << QStringList{"The site has several stats \"#% increased Armour\"; the link asks for "
                       "\"#% increased Armour\" (explicit.stat_2866361420)."};

    QTest::newRow("filters the site lacks")
        << searchFor({{"acquisition.tab", TextState{"dump"}},
                      {"acquisition.name", TextState{"kaom \"x\""}},
                      {"acquisition.priced", BoolState{false}},
                      {"type_filters.category", ComboState{"some words"}},
                      {"type_filters.rarity", ComboState{"Unique (Foil)"}}})
        << no_stats
        << QByteArray(R"("type_filters":{"disabled":false,"filters":{"rarity":)"
                      R"({"option":"uniquefoil"}}})")
        << QStringList{"The site has no filter \"Tab\".",
                       "The site has no type \"some words\".",
                       "The site has no filter \"Priced\"."};
    // #836: the Legacy filter is ours, and the site has a filter for some
    // of its kinds.
    QTest::newRow("a legacy kind the site has: Crucible")
        << searchFor({{"acquisition.legacy", ComboState{"Crucible"}}}) << no_stats
        << QByteArray(R"("misc_filters":{"disabled":false,"filters":{"crucible_item":)"
                      R"({"option":"true"}}})")
        << QStringList();
    QTest::newRow("a legacy kind the site has: Scourged")
        << searchFor({{"acquisition.legacy", ComboState{"Scourged"}},
                      {"misc_filters.corrupted", BoolState{true}}})
        << no_stats
        << QByteArray(R"("misc_filters":{"disabled":false,"filters":{"corrupted":)"
                      R"({"option":"true"},"scourge_tier":{"min":1}}})")
        << QStringList();
    QTest::newRow("any legacy kind")
        << searchFor({{"acquisition.legacy", ComboState{"Any legacy"}}}) << no_stats << QByteArray()
        << QStringList{"The site has no filter for \"Legacy: Any legacy\"."};
    // #841: the site has no filter for what can no longer be obtained.
    QTest::newRow("a legacy kind the site has none for: Discontinued")
        << searchFor({{"acquisition.legacy", ComboState{"Discontinued"}}}) << no_stats
        << QByteArray() << QStringList{"The site has no filter for \"Legacy: Discontinued\"."};
    QTest::newRow("a legacy kind that is none")
        << searchFor({{"acquisition.legacy", ComboState{"Of a later version"}}}) << no_stats
        << QByteArray()
        << QStringList{"The site has no filter for \"Legacy: Of a later version\"."};
    TradeSearch legacy_off = searchFor({{"acquisition.legacy", ComboState{"Crucible"}}});
    legacy_off.groups_off = {FilterGroup::Misc};
    QTest::newRow("a legacy kind in a group that is off")
        << legacy_off << no_stats
        << QByteArray(R"("misc_filters":{"disabled":true,"filters":{"crucible_item":)"
                      R"({"option":"true"}}})")
        << QStringList();
    TradeSearch any_legacy_off = searchFor({{"acquisition.legacy", ComboState{"Any legacy"}}});
    any_legacy_off.groups_off = {FilterGroup::Misc};
    QTest::newRow("any legacy kind in a group that is off")
        << any_legacy_off << no_stats << QByteArray() << QStringList();

    // A filter of ours in a group that is off is not in force.
    TradeSearch off = searchFor({{"acquisition.priced", BoolState{true}},
                                 {"misc_filters.corrupted", BoolState{true}},
                                 {"armour_filters.ar", MinMaxState{.min = 100, .max = {}}},
                                 {"socket_filters.links", SocketsState{.r = 1, .min = 5}}});
    off.groups_off = {FilterGroup::Misc};
    QTest::newRow("a group that is off")
        << off << no_stats
        << QByteArray(R"("armour_filters":{"disabled":false,"filters":{"ar":{"min":100}}},)"
                      R"("misc_filters":{"disabled":true,"filters":{"corrupted":)"
                      R"({"option":"true"}}},)"
                      R"("socket_filters":{"disabled":false,"filters":{"links":{"min":5,"r":1}}})")
        << QStringList{"Armour, evasion, energy shield, ward and damage per second are compared as "
                       "the item shows them; the site compares them at maximum quality."};
}

void TradeLinkTest::aSearchBecomesAQueryAndNotes()
{
    QFETCH(TradeSearch, search);
    QFETCH(QByteArray, stats);
    QFETCH(QByteArray, filters);
    QFETCH(QStringList, notes);
    QStringList said;
    const QByteArray query = WriteTradeQuery(search, *m_catalog, *m_game_data, said);
    const auto &name = std::get<TextState>(
        search.states.at(size_t(m_catalog->indexOf("acquisition.name"))));
    QByteArray expected = R"({"status":{"option":"any"},)";
    if (name.isActive()) {
        expected += R"("term":"kaom \"x\"",)";
    }
    expected += R"("stats":[)" + stats + "]";
    if (!filters.isEmpty()) {
        expected += R"(,"filters":{)" + filters + "}";
    }
    QCOMPARE(query, expected + "}");
    QCOMPARE(said, notes);
}

void TradeLinkTest::aLinkNamesItsRealmAndLeague_data()
{
    QTest::addColumn<QString>("realm");
    QTest::addColumn<QString>("league");
    QTest::addColumn<QString>("path");
    QTest::newRow("pc") << "pc" << "Standard" << "Standard";
    QTest::newRow("a space") << "pc" << "Hardcore Covens" << "Hardcore%20Covens";
    QTest::newRow("a private league") << "pc" << "A/B? (PL123)" << "A%2FB%3F%20%28PL123%29";
    QTest::newRow("a console") << "sony" << "Standard" << "sony/Standard";
    QTest::newRow("the other console") << "xbox" << "Standard" << "xbox/Standard";
}

void TradeLinkTest::aLinkNamesItsRealmAndLeague()
{
    QFETCH(QString, realm);
    QFETCH(QString, league);
    QFETCH(QString, path);
    const TradeLink written = WriteTradeLink(searchFor({}), *m_catalog, *m_game_data, realm, league);
    const QString address = "https://www.pathofexile.com/trade/search/" + path + "/H4sI";
    QVERIFY2(written.link.startsWith(address), qPrintable(written.link));
    QVERIFY(!written.link.endsWith('='));
    QVERIFY(ReadTradeLink(written.link, *m_catalog, *m_game_data));
}

// The site's ids are in the fixture; the game data has none of the totals.
void TradeLinkTest::everyPseudoModHasTheSitesIdForIt()
{
    const QByteArrayList site = fixture("trade-links/pseudo-ids.txt").split('\n');
    QSet<QString> ids;
    for (const auto &[name, pseudo_mod] : PseudoMods()) {
        const QString &id = pseudo_mod.trade_id;
        QVERIFY2(!id.isEmpty(), qPrintable(name));
        QVERIFY2(site.contains(id.toLatin1()), qPrintable(id));
        QVERIFY2(!ids.contains(id), qPrintable(id));
        ids.insert(id);
        QCOMPARE(m_game_data->TradeStatOf(id).mod_name, name);
        QCOMPARE(m_game_data->TradeIdsOf(name), QStringList{id});
    }
}

// #779: a link's category that is made of whole classes is a choice of the
// Type list, whether it is one class or a set of them.
void TradeLinkTest::everyCategoryIsAChoiceOfTheFilter()
{
    const auto index = m_catalog->indexOf("type_filters.category");
    const auto &choices = std::get<ComboPayload>((*m_catalog)[index].payload).choices;
    for (const ItemCategory &category : ItemCategories()) {
        const auto search = ReadTradeQuery(
            QString(R"({"filters":{"type_filters":{"filters":{"category":{"option":"%1"}}}}})")
                .arg(category.id)
                .toUtf8(),
            *m_catalog,
            *m_game_data);
        QVERIFY(search);
        QCOMPARE(search->notes, QStringList());
        QCOMPARE(std::get<ComboState>(search->states.at(size_t(index))).value,
                 category.name.toLower());
        QStringList notes;
        const QByteArray written = WriteTradeQuery(*search, *m_catalog, *m_game_data, notes);
        QVERIFY2(written.contains("{\"option\":\"" + category.id.toLatin1() + "\"}"),
                 written.constData());
        static const std::map<QString, QString> LEFT_OUT{{"jewel.base", "cluster jewels"},
                                                         {"gem.supportgem", "awakened gems"}};
        const auto left_out = LEFT_OUT.find(category.id);
        QCOMPARE(notes,
                 left_out == LEFT_OUT.end()
                     ? QStringList()
                     : QStringList{QString("The site's type for \"%1\" leaves out %2.")
                                       .arg(category.name, left_out->second)});
        QVERIFY2(choices.contains(category.name), qPrintable(category.id));
    }
}

void TradeLinkTest::everyRarityIsAChoiceOfTheFilter()
{
    QStringList read{kAnyFilterChoice};
    for (const char *option : {"normal", "magic", "rare", "unique", "uniquefoil", "nonunique"}) {
        const auto search = ReadTradeQuery(
            QString(R"({"filters":{"type_filters":{"filters":{"rarity":{"option":"%1"}}}}})")
                .arg(option)
                .toUtf8(),
            *m_catalog,
            *m_game_data);
        QVERIFY(search);
        QStringList notes;
        const QByteArray written = WriteTradeQuery(*search, *m_catalog, *m_game_data, notes);
        QVERIFY2(written.contains(QByteArray("{\"option\":\"") + option + "\"}"),
                 written.constData());
        read << std::get<ComboState>(
                    search->states.at(size_t(m_catalog->indexOf("type_filters.rarity"))))
                    .value;
    }
    QCOMPARE(read, RarityChoices());
}

ACQ_TEST_GUILESS_MAIN(TradeLinkTest)
#include "tst_tradelink.moc"
