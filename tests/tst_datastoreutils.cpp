// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2027 Tom Holz

#include <QTest>

#include <QScopeGuard>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QString>
#include <QStringList>
#include <QVariant>

#include "datastore/datastore_utils.h"
#include "logcapture.h"
#include "testsuite.h"

// What the stores' helpers do (datastore/datastore_utils.h).
class DatastoreUtilsTest : public QObject
{
    Q_OBJECT

private slots:
    void theLogNamesTheStatementThatFailed_data();
    void theLogNamesTheStatementThatFailed();
};

void DatastoreUtilsTest::theLogNamesTheStatementThatFailed_data()
{
    QTest::addColumn<QString>("statement");
    QTest::addColumn<QVariantList>("values");
    QTest::addColumn<QString>("named");

    QTest::newRow("one that cannot be prepared")
        << "ALTER TABLE t ADD COLUMN b TEXT" << QVariantList{}
        << "executing 'ALTER TABLE t ADD COLUMN b TEXT' with ";
    QTest::newRow("one that fails as it runs")
        << "INSERT INTO t (a, b) VALUES (1, 'y')" << QVariantList{}
        << "executing 'INSERT INTO t (a, b) VALUES (1, 'y')' with ";
    QTest::newRow("a prepared one, with its values by name")
        << "INSERT INTO t (a, b) VALUES (:a, :b)" << QVariantList{1, "y"}
        << "executing 'INSERT INTO t (a, b) VALUES (:a, :b)' with :a='1', :b='y'";
    QTest::newRow("a prepared one, with its values by position")
        << "INSERT INTO t (a, b) VALUES (?, ?)" << QVariantList{1, "y"}
        << "executing 'INSERT INTO t (a, b) VALUES (?, ?)' with :0='1', :1='y'";
}

// #1036: a query that has run other statements fails on `statement`, and the
// line logged for it names that statement, as the call was given it. A row
// with values prepares the statement and binds them in order.
void DatastoreUtilsTest::theLogNamesTheStatementThatFailed()
{
    QFETCH(const QString, statement);
    QFETCH(const QVariantList, values);
    QFETCH(const QString, named);

    QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", "tst_datastoreutils");
    const auto removed = qScopeGuard([&db] { ds::removeConnection(db); });
    db.setDatabaseName(":memory:");
    QVERIFY(db.open());

    QSqlQuery q(db);
    QVERIFY(q.exec("CREATE TABLE t (a INTEGER PRIMARY KEY, b TEXT)"));
    QVERIFY(q.exec("INSERT INTO t (a, b) VALUES (1, 'x')"));
    if (values.isEmpty()) {
        QVERIFY(!q.exec(statement));
    } else {
        QVERIFY(q.prepare(statement));
        for (const QVariant &value : values) {
            q.addBindValue(value);
        }
        QVERIFY(!q.exec());
    }

    const LogCapture log;
    ds::logQueryError("the caller", q);
    const QStringList lines = LogCapture::withLevels(log.lines());
    QVERIFY2(lines.size() == 1, qPrintable(lines.join('\n')));
    const QString &line = lines.constFirst();
    QVERIFY2(line.startsWith("[error] the caller: exec failed: '"), qPrintable(line));
    QVERIFY2(line.endsWith(named), qPrintable(line));
}

ACQ_TEST_GUILESS_MAIN(DatastoreUtilsTest)

#include "tst_datastoreutils.moc"
