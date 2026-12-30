// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include <QTest>

#include <QBuffer>
#include <QFile>
#include <QImage>
#include <QSignalSpy>
#include <QTemporaryDir>

#include "fakenetworkmanager.h"
#include "gameartwork.h"
#include "testsuite.h"

// #982: the game's own artwork stands in for the application's while it is
// installed, all of it or none. The index is an excerpt of the game's; a
// sheet is of one colour.
class GameArtworkTest : public QObject
{
    Q_OBJECT

private slots:
    void aDownloadIsUsedUntilItIsRemoved();
    void aFailedDownloadChangesNothing();
    void aLinkedFolderIsUnlinkedAndNotEmptied();
};

namespace {

    QByteArray sheetOf(const QColor &color)
    {
        QImage image(2048, 2048, QImage::Format_RGB32);
        image.fill(color);
        QByteArray png;
        QBuffer buffer(&png);
        buffer.open(QIODevice::WriteOnly);
        image.save(&buffer, "PNG");
        return png;
    }

    // Answers the requests of one download, the last of the sheets with an
    // error where it is to fail.
    void answer(FakeNetworkManager &network, GameArtwork &artwork, const QColor &color, bool fail)
    {
        const QSignalSpy finished(&artwork, &GameArtwork::finished);
        const int first = network.count();
        QFile index(QFINDTESTDATA("fixtures/artwork/UIImages1.txt"));
        QVERIFY(index.open(QIODevice::ReadOnly));
        artwork.download();
        const QByteArray sheet = sheetOf(color);
        for (int i = first;; ++i) {
            // The download goes on in the event loop.
            QTRY_VERIFY((network.count() > i) || !finished.isEmpty());
            if (!finished.isEmpty()) {
                break;
            }
            const auto &sent = network.sent(i);
            if (i == first) {
                sent.reply->finish({}, 200, QNetworkReply::NoError, index.readAll());
            } else if (fail && (i == first + 2)) {
                sent.reply->finish({}, 500, QNetworkReply::InternalServerError);
            } else {
                sent.reply->finish({}, 200, QNetworkReply::NoError, sheet);
            }
        }
        QCOMPARE(finished.count(), 1);
        QCOMPARE(finished.at(0).at(0).toString().isEmpty(), !fail);
    }

    QColor middleOf(const QString &path)
    {
        const QImage image(path);
        return image.pixelColor(image.rect().center());
    }

} // namespace

void GameArtworkTest::aDownloadIsUsedUntilItIsRemoved()
{
    const QTemporaryDir dir;
    FakeNetworkManager network;
    GameArtwork artwork(network, QDir(dir.path()));
    QVERIFY(!artwork.installed());

    answer(network, artwork, Qt::green, false);
    QVERIFY(artwork.installed());
    for (const char *folder : {"headers", "separators", "sockets", "symbols"}) {
        for (const QString &name : QDir(QString(":/") + folder).entryList(QDir::Files)) {
            const QString file = QString("%1/%2").arg(folder, name);
            QCOMPARE(middleOf("art:" + file), QColor(Qt::green));
            QCOMPARE(QImage("art:" + file).size(), QImage(":/" + file).size());
        }
    }

    QVERIFY(artwork.remove());
    QVERIFY(!artwork.installed());
    QCOMPARE(QImage("art:headers/RareLeft.png"), QImage(":/headers/RareLeft.png"));
}

void GameArtworkTest::aFailedDownloadChangesNothing()
{
    const QTemporaryDir dir;
    FakeNetworkManager network;
    GameArtwork artwork(network, QDir(dir.path()));

    answer(network, artwork, Qt::green, true);
    QVERIFY(!artwork.installed());

    answer(network, artwork, Qt::green, false);
    answer(network, artwork, Qt::blue, true);
    QCOMPARE(middleOf("art:headers/RareLeft.png"), QColor(Qt::green));
    QCOMPARE(QDir(dir.path()).entryList(QDir::AllEntries | QDir::NoDotAndDotDot),
             QStringList{"artwork"});
}

void GameArtworkTest::aLinkedFolderIsUnlinkedAndNotEmptied()
{
    const QTemporaryDir dir;
    const QDir root(dir.path());
    QVERIFY(root.mkpath("elsewhere"));
    QVERIFY(root.mkpath("data"));
    QFile keep(root.filePath("elsewhere/keep.txt"));
    QVERIFY(keep.open(QIODevice::WriteOnly));
    keep.close();
    const QString link = root.filePath("data/artwork");
    if (!QFile::link(root.filePath("elsewhere"), link) || !QFileInfo(link).isSymbolicLink()) {
        QSKIP("symbolic links to directories cannot be created here");
    }
    FakeNetworkManager network;
    GameArtwork artwork(network, QDir(root.filePath("data")));

    const bool removed = artwork.remove();
    QVERIFY(keep.exists());
    QVERIFY(removed);
    QVERIFY(!QFileInfo(link).isSymbolicLink());
    QVERIFY(!artwork.installed());
}

ACQ_TEST_MAIN(GameArtworkTest)

#include "tst_gameartwork.moc"
