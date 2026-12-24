// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include <QTest>

#include <QByteArray>
#include <QFile>

#include "testsuite.h"
#include "util/gunzip.h"

// Util::Gunzip reads text a user pastes (#766), so what it refuses counts as
// much as what it reads. Run this suite under the `asan` preset too.
class GunzipTest : public QObject
{
    Q_OBJECT

private slots:
    void aTradeSitesIdInflatesToItsQuery_data();
    void aTradeSitesIdInflatesToItsQuery();
    void everyKindOfBlockAndHeaderIsRead_data();
    void everyKindOfBlockAndHeaderIsRead();
    void whatIsNotOneWholeMemberIsRefused_data();
    void whatIsNotOneWholeMemberIsRefused();
    void aTruncatedMemberIsRefusedWhereverItIsCut();
    void aDamagedMemberIsNeverReadAsSomethingElse();
    void aMemberOverTheBoundsIsRefused();
    void whatGzipWritesIsReadBack_data();
    void whatGzipWritesIsReadBack();
};

namespace {

    // The searches of tests/fixtures/trade-links, a line each.
    QList<QByteArrayList> searches()
    {
        QFile file(QFINDTESTDATA("fixtures/trade-links/searches.txt"));
        if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
            qFatal("missing fixtures/trade-links/searches.txt");
        }
        QList<QByteArrayList> lines;
        for (const QByteArray &line : file.readAll().split('\n')) {
            if (!line.isEmpty() && !line.startsWith('#')) {
                lines.append(line.split('\t'));
            }
        }
        return lines;
    }

    QByteArray bytesOf(const QByteArray &id)
    {
        return QByteArray::fromBase64(id, QByteArray::Base64UrlEncoding);
    }

    // `text` as one stored block of deflate.
    QByteArray stored(const QByteArray &text, bool last = true)
    {
        const auto word = [](qsizetype value) {
            return QByteArray(1, char(value & 0xff)) + char((value >> 8) & 0xff);
        };
        return QByteArray(1, last ? 1 : 0) + word(text.size()) + word(~text.size()) + text;
    }

    const QByteArray HEADER = QByteArray::fromHex("1f8b0800000000000003");
    const QByteArray QUERY = R"({"stats":[]})";
    // The checksum and the length of QUERY.
    const QByteArray TRAILER = QByteArray::fromHex("dbd9c3ac0c000000");

} // namespace

void GunzipTest::aTradeSitesIdInflatesToItsQuery_data()
{
    QTest::addColumn<QByteArray>("id");
    QTest::addColumn<QByteArray>("query");
    for (const QByteArrayList &search : searches()) {
        QTest::newRow(search.at(0).constData()) << search.at(1) << search.at(2);
    }
}

void GunzipTest::aTradeSitesIdInflatesToItsQuery()
{
    QFETCH(QByteArray, id);
    QFETCH(QByteArray, query);
    QCOMPARE(Util::Gunzip(bytesOf(id)), query);
}

void GunzipTest::everyKindOfBlockAndHeaderIsRead_data()
{
    QTest::addColumn<QByteArray>("gzip");
    const QByteArray fixed = QByteArray::fromHex("ab562a2e492c2956b28a8ead0500");
    QTest::newRow("a stored block") << HEADER + stored(QUERY) + TRAILER;
    QTest::newRow("two stored blocks")
        << HEADER + stored(QUERY.first(5), false) + stored(QUERY.sliced(5)) + TRAILER;
    QTest::newRow("a fixed block") << HEADER + fixed + TRAILER;
    QTest::newRow("every optional field")
        << QByteArray::fromHex("1f8b081e000000000003") + QByteArray::fromHex("0200abcd")
               + QByteArray("name\0comment\0", 13) + QByteArray::fromHex("bc25") + fixed + TRAILER;
}

void GunzipTest::everyKindOfBlockAndHeaderIsRead()
{
    QFETCH(QByteArray, gzip);
    QCOMPARE(Util::Gunzip(gzip), QUERY);
}

void GunzipTest::whatIsNotOneWholeMemberIsRefused_data()
{
    QTest::addColumn<QByteArray>("gzip");
    const QByteArray whole = HEADER + stored(QUERY) + TRAILER;
    const auto block = [](const char *hex) {
        return HEADER + QByteArray::fromHex(hex) + QByteArray(8, '\0');
    };
    QTest::newRow("nothing") << QByteArray();
    QTest::newRow("text") << QByteArray("Q3rKXnTn");
    QTest::newRow("another method") << QByteArray(whole).replace(2, 1, "\x07");
    QTest::newRow("a reserved flag") << QByteArray(whole).replace(3, 1, "\x20");
    QTest::newRow("a name without an end")
        << QByteArray(HEADER).replace(3, 1, "\x08") + QByteArray(50, 'x');
    QTest::newRow("an extra field past the end")
        << QByteArray(HEADER).replace(3, 1, "\x04") + QByteArray::fromHex("ffff00");
    QTest::newRow("another checksum of the header")
        << QByteArray(HEADER).replace(3, 1, "\x02") + QByteArray(2, '\0') + stored(QUERY) + TRAILER;
    QTest::newRow("a byte after it") << whole + 'x';
    QTest::newRow("a second member") << whole + whole;
    QTest::newRow("another checksum") << HEADER + stored("{\"stats\":{}}") + TRAILER;
    QTest::newRow("another length")
        << HEADER + stored(QUERY) + QByteArray(TRAILER).replace(4, 1, "\x0d");
    QTest::newRow("a block of no kind") << block("07");
    QTest::newRow("a stored block with a wrong length") << block("010c000c00");
    // A fixed block that begins with a copy of what is not there.
    QTest::newRow("a copy from before the start") << block("030200");
    // Nineteen codes of one bit.
    QTest::newRow("more codes than fit") << block("fdffffffffffffffffffffffffff");
}

void GunzipTest::whatIsNotOneWholeMemberIsRefused()
{
    QFETCH(QByteArray, gzip);
    QVERIFY(!Util::Gunzip(gzip));
}

void GunzipTest::aTruncatedMemberIsRefusedWhereverItIsCut()
{
    for (const QByteArrayList &search : searches()) {
        const QByteArray gzip = bytesOf(search.at(1));
        for (qsizetype length = 0; length < gzip.size(); ++length) {
            QVERIFY(!Util::Gunzip(gzip.first(length)));
        }
    }
}

void GunzipTest::aDamagedMemberIsNeverReadAsSomethingElse()
{
    for (const QByteArrayList &search : searches()) {
        const QByteArray gzip = bytesOf(search.at(1));
        for (qsizetype bit = 0; bit < gzip.size() * 8; ++bit) {
            QByteArray damaged = gzip;
            damaged[bit / 8] = static_cast<char>(damaged[bit / 8] ^ (1 << (bit % 8)));
            // A header's time says nothing about the content, so a change
            // there may still be read.
            const auto read = Util::Gunzip(damaged);
            QVERIFY2(!read || (*read == search.at(2)), search.at(0).constData());
        }
    }
}

void GunzipTest::aMemberOverTheBoundsIsRefused()
{
    // 32 KiB of zeros and one more.
    const QByteArray start = QByteArray::fromHex("1f8b08000000000002ffedc101010000008090feafee080a")
                             + QByteArray(31, '\0');
    const QByteArray most = start + QByteArray::fromHex("18a6fc1f0100800000");
    const QByteArray more = start + QByteArray::fromHex("68acf6b6ed01800000");
    const auto read = Util::Gunzip(most);
    QVERIFY(read);
    QCOMPARE(read->size(), qsizetype{32 * 1024});
    QVERIFY(!Util::Gunzip(more));

    // As long as may be, by the length of its name, and one byte longer.
    const QByteArray name(64 * 1024 - HEADER.size() - stored(QUERY).size() - 9, 'n');
    const QByteArray named = QByteArray(HEADER).replace(3, 1, "\x08");
    const QByteArray rest = QByteArray(1, '\0') + stored(QUERY) + TRAILER;
    QCOMPARE(Util::Gunzip(named + name + rest), QUERY);
    QVERIFY(!Util::Gunzip(named + name + 'n' + rest));
}

void GunzipTest::whatGzipWritesIsReadBack_data()
{
    QTest::addColumn<QByteArray>("bytes");
    QTest::newRow("a byte") << QByteArray("x");
    QTest::newRow("a query") << searches().first().at(2);
    QTest::newRow("a long run") << QByteArray(30000, 'x');
}

void GunzipTest::whatGzipWritesIsReadBack()
{
    QFETCH(QByteArray, bytes);
    QCOMPARE(Util::Gunzip(Util::Gzip(bytes)), bytes);
}

ACQ_TEST_GUILESS_MAIN(GunzipTest)
#include "tst_gunzip.moc"
