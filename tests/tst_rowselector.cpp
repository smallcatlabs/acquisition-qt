// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStringList>
#include <QTest>

#include <vector>

#include "control/rowselector.h"
#include "testsuite.h"

// The rule by which the local control's tools select rows
// (src/control/rowselector.h, #995), by itself: the rows here are of no
// place and no item. What the rule selects of places is in
// tst_placeselector.cpp, and of items in the scenario files of
// `check control items`.
class RowSelectorTest : public QObject
{
    Q_OBJECT

private slots:
    void aRowIsSelectedByWhatItSays_data();
    void aRowIsSelectedByWhatItSays();

    void whatCannotBeReadIsRefusedWithTheKeysNamed_data();
    void whatCannotBeReadIsRefusedWithTheKeysNamed();
};

namespace {

    // The keys a row here can have: one of each kind, and a second text.
    const std::vector<RowKey> kKeys{
        {"name", RowKeyKind::Text},
        {"shape", RowKeyKind::Text, "`round` or `square`"},
        {"marks", RowKeyKind::Text},
        {"size", RowKeyKind::Number},
        {"open", RowKeyKind::Flag},
        {"seen", RowKeyKind::Time},
    };

    // The rows there are. A row leaves out what says nothing of it, a flag
    // is true or false, a number's key can hold a text that is no number
    // (the cell of a window's column that is read as no number stays its
    // text), and a text's key a list of texts, as an item's `influences`
    // does.
    const char *kRows = R"([
        {"name": "one", "shape": "round", "size": 1, "open": true, "seen": "2026-12-30T10:11:12Z"},
        {"name": "two", "shape": "square", "size": 2, "open": false},
        {"name": "three", "size": 3.5, "marks": ["dented", "new"]},
        {"name": "four", "shape": "round", "size": "5/40", "open": true},
        {"name": "two", "shape": "round", "marks": ["new"]}
    ])";

    QJsonValue json(const QString &text)
    {
        return QJsonDocument::fromJson(QString("[%1]").arg(text).toUtf8()).array().at(0);
    }

} // namespace

void RowSelectorTest::aRowIsSelectedByWhatItSays_data()
{
    QTest::addColumn<QString>("argument");
    QTest::addColumn<QString>("selected");
    QTest::addColumn<QString>("matched_nothing");

    // clang-format off
    QTest::newRow("no key: every row")
        << R"({})" << "one two three four two" << R"({})";
    QTest::newRow("a null is as no argument")
        << R"(null)" << "one two three four two" << R"({})";
    QTest::newRow("a key that is null says nothing")
        << R"({"name": null})" << "one two three four two" << R"({})";
    QTest::newRow("a text, exact")
        << R"({"name": "two"})" << "two two" << R"({})";
    QTest::newRow("a text is exact, capitals included")
        << R"({"name": "Two"})" << "" << R"({"name": ["Two"]})";
    QTest::newRow("a list of texts are alternatives")
        << R"({"name": ["one", "three", "five", "five", "six"]})" << "one three" << R"({"name": ["five", "six"]})";
    QTest::newRow("a list that is empty means no row")
        << R"({"name": []})" << "" << R"({})";
    QTest::newRow("a row without the key answers to no text")
        << R"({"shape": ["round", "square"]})" << "one two four two" << R"({})";
    QTest::newRow("a number within both bounds, which are of the range")
        << R"({"size": {"min": 2, "max": 3.5}})" << "two three" << R"({})";
    QTest::newRow("a number with one bound")
        << R"({"size": {"max": 2}})" << "one two" << R"({})";
    QTest::newRow("a text under a number's key is within no bounds")
        << R"({"size": {"min": 0}})" << "one two three" << R"({})";
    QTest::newRow("bounds that hold no number mean no row")
        << R"({"size": {"min": 3, "max": 2}})" << "" << R"({})";
    QTest::newRow("a flag that is true")
        << R"({"open": true})" << "one four" << R"({})";
    // Any key takes true or false: whether the row says it. A row says a key
    // that it has with a value other than false.
    QTest::newRow("false of a flag: the rows that do not say it, by false or by nothing")
        << R"({"open": false})" << "two three two" << R"({})";
    QTest::newRow("true of a time: the rows that have one")
        << R"({"seen": true})" << "one" << R"({})";
    QTest::newRow("false of a time: the rows that have none")
        << R"({"seen": false})" << "two three four two" << R"({})";
    QTest::newRow("true of a text: the rows that have one, whatever it is")
        << R"({"shape": true})" << "one two four two" << R"({})";
    QTest::newRow("false of a text: the rows that have none")
        << R"({"shape": false})" << "three" << R"({})";
    QTest::newRow("true of a number: the rows that say it, also by a text")
        << R"({"size": true})" << "one two three four" << R"({})";
    QTest::newRow("false of a number")
        << R"({"size": false})" << "two" << R"({})";
    QTest::newRow("whether a row says a key narrows as any key does")
        << R"({"shape": "round", "open": false})" << "two" << R"({})";
    // Where a row says a list of texts, one of them equal is enough.
    QTest::newRow("a text of a list")
        << R"({"marks": "dented"})" << "three" << R"({})";
    QTest::newRow("alternatives of a list, and one that no list has")
        << R"({"marks": ["new", "old"]})" << "three two" << R"({"marks": ["old"]})";
    QTest::newRow("a list is said, whatever it holds")
        << R"({"marks": true})" << "three two" << R"({})";
    QTest::newRow("a text of a list has matched, also where another key leaves the row out")
        << R"({"marks": "dented", "shape": "round"})" << "" << R"({})";
    QTest::newRow("the keys narrow each other")
        << R"({"shape": "round", "size": {"min": 1}})" << "one" << R"({})";
    QTest::newRow("a text that a row has has matched, also where another key leaves the row out")
        << R"({"name": ["three", "nine"], "shape": "round"})" << "" << R"({"name": ["nine"]})";
    QTest::newRow("what matched nothing is said by key")
        << R"({"name": "nine", "shape": ["oval", "round"]})" << "" << R"({"name": ["nine"], "shape": ["oval"]})";
    // clang-format on
}

void RowSelectorTest::aRowIsSelectedByWhatItSays()
{
    QFETCH(QString, argument);
    QFETCH(QString, selected);
    QFETCH(QString, matched_nothing);

    auto asked = RowSelector::read("things", kKeys, json(argument));
    QVERIFY2(asked.has_value(), qPrintable(asked.error_or(QString())));
    QCOMPARE(asked->asksNothing(), json(argument).toObject().isEmpty() || argument.contains("null"));

    QStringList names;
    for (const QJsonValue row : json(kRows).toArray()) {
        asked->sees(row.toObject());
        if (asked->selects(row.toObject())) {
            names << row["name"].toString();
        }
    }
    QCOMPARE(names.join(' '), selected);
    QCOMPARE(asked->matchedNothing(), json(matched_nothing).toObject());
}

void RowSelectorTest::whatCannotBeReadIsRefusedWithTheKeysNamed_data()
{
    QTest::addColumn<QString>("argument");
    QTest::addColumn<QString>("why");

    QTest::newRow("no JSON object") << R"("one")" << "things is not a JSON object";
    QTest::newRow("a list") << R"(["one"])" << "things is not a JSON object";
    QTest::newRow("a key that no row has") << R"({"colour": "red"})"
                                           << "things has no key `colour`";
    QTest::newRow("a key that no row has, with nothing asked of it")
        << R"({"colour": null})" << "things has no key `colour`";
    QTest::newRow("a number for a text") << R"({"name": 7})"
                                         << "`name` is neither a text nor a list of texts";
    QTest::newRow("a list that holds a number")
        << R"({"name": ["one", 7]})" << "`name` is neither a text nor a list of texts";
    QTest::newRow("a range for a text") << R"({"name": {"min": 1}})"
                                        << "`name` is neither a text nor a list of texts";
    QTest::newRow("a number for a range") << R"({"size": 2})" << "`size` is not a range of numbers";
    QTest::newRow("a range without a bound") << R"({"size": {}})"
                                             << "`size` is not a range of numbers";
    QTest::newRow("a bound that is no number")
        << R"({"size": {"min": "2"}})" << "`size` is not a range of numbers";
    QTest::newRow("a bound that is neither") << R"({"size": {"min": 1, "most": 2}})"
                                             << "`size` is not a range of numbers";
    QTest::newRow("a text for a flag")
        << R"({"open": "yes"})" << "`open` is neither true nor false";
    QTest::newRow("a text for a time")
        << R"({"seen": "2026-12-30T10:11:12Z"})" << "`seen` is neither true nor false";
}

void RowSelectorTest::whatCannotBeReadIsRefusedWithTheKeysNamed()
{
    QFETCH(QString, argument);
    QFETCH(QString, why);

    const auto asked = RowSelector::read("things", kKeys, json(argument));
    QVERIFY(!asked.has_value());
    // The sentence says what is wrong, then the keys there are by their
    // kind, each kind with what it takes, and then what any key takes.
    QCOMPARE(asked.error(),
             QString("%1: things takes %2. Any key also takes true or false: whether a row says it")
                 .arg(why, rowKeysListed(kKeys)));
    QVERIFY2(asked.error().contains(
                 "`name`, `shape` (`round` or `square`), `marks` (one exact text, or a "
                 "list of alternatives); `size` ({\"min\": 1, \"max\": 9}, "
                 "with either or both); `open` (true or false); `seen` (a "
                 "time: true or false)"),
             qPrintable(asked.error()));
}

ACQ_TEST_GUILESS_MAIN(RowSelectorTest)

#include "tst_rowselector.moc"
