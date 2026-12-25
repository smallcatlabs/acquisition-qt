// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include <QTest>

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QNetworkReply>
#include <QSignalSpy>
#include <QTemporaryDir>

#include <map>

#include "fakenetworkmanager.h"
#include "gamedata.h"
#include "logcapture.h"
#include "repoe/repoe.h"
#include "testsuite.h"

// #261: RePoE always finishes. Item loading waits for RePoE::finished, so
// every outcome of Init — a failed or refused version check, a data file that
// fails mid-update, or a clean update — must emit it exactly once, with the
// tables loaded from whatever is on disk. A download is good only when the
// reply has no error and a 2xx status, and a partial update leaves the
// previous files and version.txt in place.
//
// Before finished() there is no game data to hand out (#296). Each test
// loads its own item-class name for the same base type, so the lookup below
// names the files that load read.
class RePoETest : public QObject
{
    Q_OBJECT

private slots:
    void versionFailureLoadsLocalFilesAndFinishes();
    // #644: files saved by an earlier start are used at once, and what is
    // downloaded beside them is for the next start.
    void savedFilesAreUsedAtOnceAndANewerExportAtTheNextStart();
    void closingDuringADownloadLeavesTheSavedFilesUsable();
    void filesWithoutARecordedVersionWaitForTheDownload();
    void filesWithoutARecordedVersionAreUsedWhenTheDownloadFails();
    void version404WritesNothingAndFinishes();
    void dataFileFailureKeepsOldFilesAndFinishes();
    void successfulUpdateWritesFilesAndVersion();
    // #551: the mods, which an installation from before them does not have.
    void anInstallationWithoutTheModsDownloadsThem();
    void withoutTheModsAndWithoutTheNetworkItRunsOn();
    // #644: an export whose stat translations are all empty.
    void aBadExportIsNotKept_data();
    void aBadExportIsNotKept();
    void aBadExportSavedByAnEarlierVersionIsReplaced();
    void theSameVersionWithItsNamesFilledIsTaken();
    void withNoGoodFilesAnExportWithoutNamesIsUsedButNotRecorded();
    // #644: each game's data is downloaded and kept apart.
    void pathOfExile2sFilesAreItsOwn();
    void pathOfExile1sFilesAreUsedAsTheyAreBesidePathOfExile2s();
    void anExportOfPathOfExile2ThatNamesNoModsIsNotKept();
    // #840: the legacy reference dataset is carried, not downloaded.
    void pathOfExile1sGameDataHasTheLegacyReferenceWithoutADownload();
    void pathOfExile2sGameDataHasNoLegacyReference();
};

namespace {

    constexpr const char *kBaseType = "Iron Ring";

    // The files RePoE keeps, relative to <data>/repoe.
    const QStringList kDataFiles = {"item_classes.min.json",
                                    "base_items.min.json",
                                    "mods.min.json",
                                    "stat_translations.min.json",
                                    "stat_translations/necropolis.min.json"};

    // The same for Path of Exile 2, relative to <data>/repoe/poe2, which is
    // also what they are called under the site's /poe2/.
    const QStringList kPoe2DataFiles = {"item_classes.min.json",
                                        "base_items.min.json",
                                        "mods.min.json",
                                        "stat_translations/stat_descriptions.min.json"};

    // The one of them an installation from before #551 does not have.
    const QStringList kAffixFiles = {"mods.min.json"};

    // Minimal RePoE-shaped payloads: only the fields Acquisition reads.
    QByteArray itemClassesJson(const QString &class_name)
    {
        return QString(R"({"Ring":{"name":"%1"}})").arg(class_name).toUtf8();
    }

    QByteArray baseItemsJson()
    {
        return QString(
                   R"({"Metadata/Items/Rings/Ring1":{"domain":"item","item_class":"Ring","name":"%1","release_state":"released","tags":["ring","default"]}})")
            .arg(kBaseType)
            .toUtf8();
    }

    QByteArray statTranslationsJson()
    {
        return R"([{"English":[{"format":["#"],"string":"+{0} to maximum Life"}]}])";
    }

    // One prefix a ring rolls, which shows the line above.
    QByteArray modsJson()
    {
        return R"({"IncreasedLife1":{"domain":"item","generation_type":"prefix","is_essence_only":false,"spawn_weights":[{"tag":"ring","weight":1000},{"tag":"default","weight":0}],"stats":[{"id":"base_maximum_life","max":9,"min":3}],"text":"+(3-9) to maximum Life"}})";
    }

    std::map<QString, QByteArray> dataFiles(const QString &class_name)
    {
        return {{"item_classes.min.json", itemClassesJson(class_name)},
                {"base_items.min.json", baseItemsJson()},
                {"mods.min.json", modsJson()},
                {"stat_translations.min.json", statTranslationsJson()},
                {"stat_translations/necropolis.min.json", statTranslationsJson()}};
    }

    // Path of Exile 2's export, by the names it is asked for.
    std::map<QString, QByteArray> poe2DataFiles(const QString &class_name)
    {
        return {{"poe2/item_classes.min.json", itemClassesJson(class_name)},
                {"poe2/base_items.min.json", baseItemsJson()},
                {"poe2/mods.min.json", modsJson()},
                {"poe2/stat_translations/stat_descriptions.min.json", statTranslationsJson()}};
    }

    // The same export as it has been published with every stat translation
    // empty: the entries are there, and none has any English text (#644).
    std::map<QString, QByteArray> withoutNames(std::map<QString, QByteArray> files)
    {
        for (auto &[name, data] : files) {
            if (name.contains("stat_translations")) {
                data = R"([{"English":[],"ids":["base_maximum_life"]}])";
            }
        }
        return files;
    }

    void writeFile(const QString &path, const QByteArray &data)
    {
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly) || (file.write(data) != data.size())) {
            qFatal("test bug: could not write %s", qPrintable(path));
        }
    }

    QByteArray readFile(const QString &path)
    {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) {
            return {};
        }
        return file.readAll();
    }

    // Seed <data>/repoe with a complete local copy at `version`.
    void seedLocal(const QString &data_dir, const QByteArray &version, const QString &class_name)
    {
        QDir dir(data_dir);
        if (!dir.mkpath("repoe/stat_translations")) {
            qFatal("test bug: could not create the repoe directory");
        }
        for (const auto &[name, data] : dataFiles(class_name)) {
            writeFile(dir.filePath("repoe/" + name), data);
        }
        writeFile(dir.filePath("repoe/version.txt"), version);
    }

    // The file name a RePoE request asks for, relative to the site root.
    QString requestedFile(const FakeNetworkManager::Sent &sent)
    {
        return sent.request.url().path().mid(1);
    }

    // Every file in <data>/repoe, recursively, relative to it.
    QStringList repoeTree(const QString &data_dir)
    {
        QStringList files;
        const QDir root(data_dir + "/repoe");
        QDirIterator it(root.path(), QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            files.append(root.relativeFilePath(it.next()));
        }
        files.sort();
        return files;
    }

    QStringList expectedTree()
    {
        QStringList files = kDataFiles;
        files.append("version.txt");
        files.sort();
        return files;
    }

    // Answers the version check with `version` and then each file asked for
    // from `files`, and returns the names asked for, sorted.
    QStringList serve(FakeNetworkManager &network,
                      const QByteArray &version,
                      const std::map<QString, QByteArray> &files)
    {
        QStringList requested;
        network.sent(0).reply->finish({}, 200, QNetworkReply::NoError, version);
        for (int i = 1; i < network.count(); ++i) {
            const QString name = requestedFile(network.sent(i));
            requested.append(name);
            network.sent(i).reply->finish({}, 200, QNetworkReply::NoError, files.at(name));
        }
        requested.sort();
        return requested;
    }

    QString categoryOf(const RePoE &repoe)
    {
        return repoe.game_data()->ClassOf(kBaseType, poe::FrameType::Rare, std::nullopt).category();
    }

    // The side the loaded game data gives the ring's life line, which only
    // the mods file says.
    AffixSide lifeSide(const RePoE &repoe)
    {
        const auto data = repoe.game_data();
        return data->SideOf(data->ClassOf(kBaseType, poe::FrameType::Rare, std::nullopt),
                            "+52 to maximum Life");
    }

} // namespace

void RePoETest::versionFailureLoadsLocalFilesAndFinishes()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    seedLocal(temp.path(), "v1", "Local Rings");

    FakeNetworkManager network;
    RePoE repoe(network);
    QSignalSpy finished(&repoe, &RePoE::finished);

    repoe.Init(temp.path(), poe::Game::PathOfExile1);
    QCOMPARE(network.count(), 1);
    QCOMPARE(requestedFile(network.sent(0)), QString("version.txt"));
    // The request carries a transfer timeout.
    QVERIFY(network.sent(0).request.transferTimeoutAsDuration().count() > 0);

    network.sent(0).reply->finish({}, 0, QNetworkReply::HostNotFoundError);

    QCOMPARE(finished.count(), 1);
    QVERIFY(repoe.IsInitialized());
    QCOMPARE(network.count(), 1);
    QCOMPARE(repoe.game_data()->ClassOf(kBaseType, poe::FrameType::Rare, std::nullopt).category(),
             QString("local rings"));
    QCOMPARE(readFile(temp.filePath("repoe/version.txt")), QByteArray("v1"));
}

// The server need not answer for the saved files to be used. What it then
// gives is installed and said once, and the running session keeps its data.
void RePoETest::savedFilesAreUsedAtOnceAndANewerExportAtTheNextStart()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    seedLocal(temp.path(), "v1", "Saved Rings");
    LogCapture log(spdlog::level::warn);

    {
        FakeNetworkManager network;
        RePoE repoe(network);
        QSignalSpy finished(&repoe, &RePoE::finished);
        repoe.Init(temp.path(), poe::Game::PathOfExile1);
        QCOMPARE(finished.count(), 1);
        const auto data = repoe.game_data();
        QVERIFY(data);
        QCOMPARE(categoryOf(repoe), QString("saved rings"));

        QCOMPARE(serve(network, "v2", dataFiles("New Rings")).size(), kDataFiles.size());
        QCOMPARE(finished.count(), 1);
        QCOMPARE(repoe.game_data(), data);
        QCOMPARE(readFile(temp.filePath("repoe/version.txt")), QByteArray("v2"));
        QCOMPARE(repoeTree(temp.path()), expectedTree());
        QCOMPARE(int(log.lines().size()), 1);
        QVERIFY2(log.lines().front().text.contains("Restart Acquisition"),
                 qPrintable(log.lines().front().text));
    }

    FakeNetworkManager network;
    RePoE repoe(network);
    repoe.Init(temp.path(), poe::Game::PathOfExile1);
    QVERIFY(repoe.game_data());
    QCOMPARE(categoryOf(repoe), QString("new rings"));
    QCOMPARE(serve(network, "v2", {}), QStringList());
    QCOMPARE(int(log.lines().size()), 1);
}

void RePoETest::closingDuringADownloadLeavesTheSavedFilesUsable()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    seedLocal(temp.path(), "v1", "Saved Rings");

    {
        FakeNetworkManager network;
        RePoE repoe(network);
        repoe.Init(temp.path(), poe::Game::PathOfExile1);
        network.sent(0).reply->finish({}, 200, QNetworkReply::NoError, "v2");
        network.sent(1).reply->finish({},
                                      200,
                                      QNetworkReply::NoError,
                                      dataFiles("New Rings").at(requestedFile(network.sent(1))));
        QCOMPARE(network.count(), 3);
    }

    FakeNetworkManager network;
    RePoE repoe(network);
    repoe.Init(temp.path(), poe::Game::PathOfExile1);
    QVERIFY(repoe.game_data());
    QCOMPARE(categoryOf(repoe), QString("saved rings"));
    QCOMPARE(serve(network, "v2", dataFiles("New Rings")).size(), kDataFiles.size());
    QCOMPARE(repoeTree(temp.path()), expectedTree());
}

// A process killed while it moved downloads into place leaves files of two
// exports, or all the new ones, and no version. They are not used at once,
// and what replaces them is this session's: there is nothing to restart for.
void RePoETest::filesWithoutARecordedVersionWaitForTheDownload()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    seedLocal(temp.path(), "v1", "Old Rings");
    writeFile(temp.filePath("repoe/item_classes.min.json"), itemClassesJson("Mixed Rings"));
    QVERIFY(QFile::remove(temp.filePath("repoe/version.txt")));

    FakeNetworkManager network;
    RePoE repoe(network);
    QSignalSpy finished(&repoe, &RePoE::finished);
    QSignalSpy installed(&repoe, &RePoE::updateInstalled);
    repoe.Init(temp.path(), poe::Game::PathOfExile1);
    QVERIFY(!repoe.game_data());
    QCOMPARE(serve(network, "v2", dataFiles("New Rings")).size(), kDataFiles.size());

    QCOMPARE(finished.count(), 1);
    QCOMPARE(installed.count(), 0);
    QCOMPARE(categoryOf(repoe), QString("new rings"));
    QCOMPARE(readFile(temp.filePath("repoe/version.txt")), QByteArray("v2"));
}

void RePoETest::filesWithoutARecordedVersionAreUsedWhenTheDownloadFails()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    seedLocal(temp.path(), "v1", "Saved Rings");
    QVERIFY(QFile::remove(temp.filePath("repoe/version.txt")));

    FakeNetworkManager network;
    RePoE repoe(network);
    QSignalSpy finished(&repoe, &RePoE::finished);
    repoe.Init(temp.path(), poe::Game::PathOfExile1);
    QVERIFY(!repoe.game_data());
    // The wait is bounded by the request's own timeout.
    QVERIFY(network.sent(0).request.transferTimeoutAsDuration().count() > 0);
    network.sent(0).reply->finish({}, 0, QNetworkReply::OperationCanceledError);

    QCOMPARE(finished.count(), 1);
    QCOMPARE(categoryOf(repoe), QString("saved rings"));
    QVERIFY(!QFile::exists(temp.filePath("repoe/version.txt")));
}

void RePoETest::version404WritesNothingAndFinishes()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    seedLocal(temp.path(), "v1", "Rings Before 404");

    FakeNetworkManager network;
    RePoE repoe(network);
    QSignalSpy finished(&repoe, &RePoE::finished);

    repoe.Init(temp.path(), poe::Game::PathOfExile1);
    QCOMPARE(network.count(), 1);
    network.sent(0).reply->finish({},
                                  404,
                                  QNetworkReply::ContentNotFoundError,
                                  "<html><body>404 Not Found</body></html>");

    QCOMPARE(finished.count(), 1);
    // The 404 body is not taken as a version: nothing is downloaded and
    // nothing on disk changes.
    QCOMPARE(network.count(), 1);
    QCOMPARE(readFile(temp.filePath("repoe/version.txt")), QByteArray("v1"));
    QCOMPARE(repoeTree(temp.path()), expectedTree());
    QCOMPARE(repoe.game_data()->ClassOf(kBaseType, poe::FrameType::Rare, std::nullopt).category(),
             QString("rings before 404"));
}

void RePoETest::dataFileFailureKeepsOldFilesAndFinishes()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    seedLocal(temp.path(), "v1", "Old Rings");
    std::map<QString, QByteArray> old_files;
    for (const auto &name : kDataFiles) {
        old_files[name] = readFile(temp.filePath("repoe/" + name));
    }

    FakeNetworkManager network;
    RePoE repoe(network);
    QSignalSpy finished(&repoe, &RePoE::finished);

    repoe.Init(temp.path(), poe::Game::PathOfExile1);
    network.sent(0).reply->finish({}, 200, QNetworkReply::NoError, "v2");

    // The first data file arrives; the second fails.
    const auto fresh = dataFiles("New Rings");
    QCOMPARE(network.count(), 2);
    QVERIFY(network.sent(1).request.transferTimeoutAsDuration().count() > 0);
    network.sent(1).reply->finish({},
                                  200,
                                  QNetworkReply::NoError,
                                  fresh.at(requestedFile(network.sent(1))));
    QCOMPARE(network.count(), 3);
    network.sent(2).reply->finish({}, 503, QNetworkReply::ServiceUnavailableError, "busy");

    QCOMPARE(finished.count(), 1);
    QVERIFY(repoe.IsInitialized());
    QCOMPARE(network.count(), 3);
    QCOMPARE(readFile(temp.filePath("repoe/version.txt")), QByteArray("v1"));
    for (const auto &name : kDataFiles) {
        QCOMPARE(readFile(temp.filePath("repoe/" + name)), old_files.at(name));
    }
    // No partial download is left behind.
    QCOMPARE(repoeTree(temp.path()), expectedTree());
    QCOMPARE(repoe.game_data()->ClassOf(kBaseType, poe::FrameType::Rare, std::nullopt).category(),
             QString("old rings"));
}

void RePoETest::successfulUpdateWritesFilesAndVersion()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());

    FakeNetworkManager network;
    RePoE repoe(network);
    QSignalSpy finished(&repoe, &RePoE::finished);

    repoe.Init(temp.path(), poe::Game::PathOfExile1);
    network.sent(0).reply->finish({}, 200, QNetworkReply::NoError, "v3");

    const auto fresh = dataFiles("Fresh Rings");
    QStringList requested;
    for (int i = 1; i <= int(fresh.size()); ++i) {
        QCOMPARE(network.count(), i + 1);
        // version.txt is written last, after every data file has arrived.
        QVERIFY(!QFile::exists(temp.filePath("repoe/version.txt")));
        const QString name = requestedFile(network.sent(i));
        requested.append(name);
        network.sent(i).reply->finish({}, 200, QNetworkReply::NoError, fresh.at(name));
    }
    requested.sort();
    QStringList expected_requests = kDataFiles;
    expected_requests.sort();
    QCOMPARE(requested, expected_requests);

    QCOMPARE(finished.count(), 1);
    QVERIFY(repoe.IsInitialized());
    QCOMPARE(readFile(temp.filePath("repoe/version.txt")), QByteArray("v3"));
    for (const auto &[name, data] : fresh) {
        QCOMPARE(readFile(temp.filePath("repoe/" + name)), data);
    }
    QCOMPARE(repoeTree(temp.path()), expectedTree());
    QCOMPARE(repoe.game_data()->ClassOf(kBaseType, poe::FrameType::Rare, std::nullopt).category(),
             QString("fresh rings"));
    // The mods were downloaded and read with the rest.
    QCOMPARE(lifeSide(repoe), AffixSide::Prefix);
}

// An installation from before #551 holds four files and the version they
// came from. The first start after the upgrade finds the new file, the mods,
// missing and downloads every file again, though the version has not moved:
// the files are only ever replaced together.
void RePoETest::anInstallationWithoutTheModsDownloadsThem()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    seedLocal(temp.path(), "v1", "Rings Before The Upgrade");
    for (const QString &name : kAffixFiles) {
        QVERIFY(QFile::remove(temp.filePath("repoe/" + name)));
    }

    FakeNetworkManager network;
    RePoE repoe(network);
    QSignalSpy finished(&repoe, &RePoE::finished);

    repoe.Init(temp.path(), poe::Game::PathOfExile1);
    network.sent(0).reply->finish({}, 200, QNetworkReply::NoError, "v1");

    const auto fresh = dataFiles("Rings After The Upgrade");
    QStringList requested;
    for (int i = 1; i <= int(fresh.size()); ++i) {
        QCOMPARE(network.count(), i + 1);
        const QString name = requestedFile(network.sent(i));
        requested.append(name);
        network.sent(i).reply->finish({}, 200, QNetworkReply::NoError, fresh.at(name));
    }
    requested.sort();
    QStringList expected_requests = kDataFiles;
    expected_requests.sort();
    QCOMPARE(requested, expected_requests);

    QCOMPARE(finished.count(), 1);
    QCOMPARE(readFile(temp.filePath("repoe/version.txt")), QByteArray("v1"));
    QCOMPARE(repoeTree(temp.path()), expectedTree());
    QCOMPARE(repoe.game_data()->ClassOf(kBaseType, poe::FrameType::Rare, std::nullopt).category(),
             QString("rings after the upgrade"));
    QCOMPARE(lifeSide(repoe), AffixSide::Prefix);
}

// The same installation started without the network: it runs on the four
// files it has, as before the upgrade, and no line has a side.
void RePoETest::withoutTheModsAndWithoutTheNetworkItRunsOn()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    seedLocal(temp.path(), "v1", "Rings Before The Upgrade");
    for (const QString &name : kAffixFiles) {
        QVERIFY(QFile::remove(temp.filePath("repoe/" + name)));
    }
    const QStringList before = repoeTree(temp.path());

    FakeNetworkManager network;
    RePoE repoe(network);
    QSignalSpy finished(&repoe, &RePoE::finished);

    repoe.Init(temp.path(), poe::Game::PathOfExile1);
    network.sent(0).reply->finish({}, 0, QNetworkReply::HostNotFoundError);

    QCOMPARE(finished.count(), 1);
    QVERIFY(repoe.IsInitialized());
    QCOMPARE(network.count(), 1);
    QCOMPARE(repoeTree(temp.path()), before);
    QCOMPARE(repoe.game_data()->ClassOf(kBaseType, poe::FrameType::Rare, std::nullopt).category(),
             QString("rings before the upgrade"));
    QVERIFY(repoe.game_data()->IsModName("+# to maximum Life"));
    QCOMPARE(lifeSide(repoe), AffixSide::Undecided);
}

void RePoETest::aBadExportIsNotKept_data()
{
    using Files = std::map<QString, QByteArray>;
    QTest::addColumn<Files>("bad");

    // An export went out this way (Path of Exile 2, version 1.0.0.5.3).
    QTest::newRow("no stat translation has text") << withoutNames(dataFiles("Bad Rings"));
    Files main_empty = dataFiles("Bad Rings");
    main_empty["stat_translations.min.json"] = withoutNames(main_empty)
                                                   .at("stat_translations.min.json");
    QTest::newRow("the main stat translations have no text") << main_empty;
    Files broken = dataFiles("Bad Rings");
    broken["base_items.min.json"].chop(5);
    QTest::newRow("a file cannot be read") << broken;
}

// A bad export never replaces good files: those stay, are used, and keep the
// version they came from, so the next start asks again.
void RePoETest::aBadExportIsNotKept()
{
    using Files = std::map<QString, QByteArray>;
    QFETCH(Files, bad);
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    seedLocal(temp.path(), "v1", "Good Rings");

    FakeNetworkManager network;
    RePoE repoe(network);
    QSignalSpy finished(&repoe, &RePoE::finished);
    repoe.Init(temp.path(), poe::Game::PathOfExile1);
    QCOMPARE(serve(network, "v2", bad).size(), kDataFiles.size());

    QCOMPARE(finished.count(), 1);
    QCOMPARE(categoryOf(repoe), QString("good rings"));
    QVERIFY(repoe.game_data()->IsModName("+# to maximum Life"));
    QCOMPARE(readFile(temp.filePath("repoe/version.txt")), QByteArray("v1"));
    for (const auto &[name, data] : dataFiles("Good Rings")) {
        QCOMPARE(readFile(temp.filePath("repoe/" + name)), data);
    }
    QCOMPARE(repoeTree(temp.path()), expectedTree());
}

// An earlier version of Acquisition recorded such an export as current. It
// is no reason not to ask for the files again.
void RePoETest::aBadExportSavedByAnEarlierVersionIsReplaced()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    seedLocal(temp.path(), "v1", "Bad Rings");
    for (const auto &[name, data] : withoutNames(dataFiles("Bad Rings"))) {
        writeFile(temp.filePath("repoe/" + name), data);
    }

    FakeNetworkManager network;
    RePoE repoe(network);
    repoe.Init(temp.path(), poe::Game::PathOfExile1);
    QCOMPARE(serve(network, "v1", dataFiles("Filled Rings")).size(), kDataFiles.size());
    QCOMPARE(categoryOf(repoe), QString("filled rings"));
}

// The empty export was later filled under the same version. A start that met
// the empty one leaves nothing that stops the next from taking the other.
void RePoETest::theSameVersionWithItsNamesFilledIsTaken()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());

    {
        FakeNetworkManager network;
        RePoE repoe(network);
        repoe.Init(temp.path(), poe::Game::PathOfExile1);
        serve(network, "1.0.0.5.3", withoutNames(dataFiles("Nameless Rings")));
        QVERIFY(repoe.IsInitialized());
        QVERIFY(!repoe.game_data()->IsModName("+# to maximum Life"));
    }

    FakeNetworkManager network;
    RePoE repoe(network);
    QSignalSpy finished(&repoe, &RePoE::finished);
    repoe.Init(temp.path(), poe::Game::PathOfExile1);
    QCOMPARE(serve(network, "1.0.0.5.3", dataFiles("Filled Rings")).size(), kDataFiles.size());

    QCOMPARE(finished.count(), 1);
    QCOMPARE(categoryOf(repoe), QString("filled rings"));
    QVERIFY(repoe.game_data()->IsModName("+# to maximum Life"));
    QCOMPARE(readFile(temp.filePath("repoe/version.txt")), QByteArray("1.0.0.5.3"));
    QCOMPARE(repoeTree(temp.path()), expectedTree());
}

// With no files that name mods to fall back on, the export's item classes
// are better than nothing. A version already on disk goes with the files it
// described, so it cannot make the empty export look current.
void RePoETest::withNoGoodFilesAnExportWithoutNamesIsUsedButNotRecorded()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    seedLocal(temp.path(), "v1", "Old Rings");
    for (const char *name :
         {"stat_translations.min.json", "stat_translations/necropolis.min.json", "mods.min.json"}) {
        QVERIFY(QFile::remove(temp.filePath(QString("repoe/") + name)));
    }

    FakeNetworkManager network;
    RePoE repoe(network);
    QSignalSpy finished(&repoe, &RePoE::finished);
    repoe.Init(temp.path(), poe::Game::PathOfExile1);
    serve(network, "v1", withoutNames(dataFiles("Nameless Rings")));

    QCOMPARE(finished.count(), 1);
    QCOMPARE(categoryOf(repoe), QString("nameless rings"));
    QCOMPARE(lifeSide(repoe), AffixSide::Prefix);
    QStringList data_files = kDataFiles;
    data_files.sort();
    QCOMPARE(repoeTree(temp.path()), data_files);
}

// Path of Exile 2's export has an address, a directory, a version and stat
// translation files of its own, and loading it touches nothing of Path of
// Exile 1's.
void RePoETest::pathOfExile2sFilesAreItsOwn()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    seedLocal(temp.path(), "3.30", "First Game Rings");

    FakeNetworkManager network;
    RePoE repoe(network);
    QSignalSpy finished(&repoe, &RePoE::finished);
    repoe.Init(temp.path(), poe::Game::PathOfExile2);
    QCOMPARE(requestedFile(network.sent(0)), QString("poe2/version.txt"));
    const auto files = poe2DataFiles("Second Game Rings");
    QStringList expected_requests;
    for (const QString &name : kPoe2DataFiles) {
        expected_requests.append("poe2/" + name);
    }
    expected_requests.sort();
    QCOMPARE(serve(network, "1.0", files), expected_requests);

    QCOMPARE(finished.count(), 1);
    QCOMPARE(categoryOf(repoe), QString("second game rings"));
    QVERIFY(repoe.game_data()->IsModName("+# to maximum Life"));

    QCOMPARE(readFile(temp.filePath("repoe/version.txt")), QByteArray("3.30"));
    for (const auto &[name, data] : dataFiles("First Game Rings")) {
        QCOMPARE(readFile(temp.filePath("repoe/" + name)), data);
    }
    QCOMPARE(readFile(temp.filePath("repoe/poe2/version.txt")), QByteArray("1.0"));
    for (const auto &[name, data] : files) {
        QCOMPARE(readFile(temp.filePath("repoe/" + name)), data);
    }
    QStringList tree = expectedTree() + expected_requests + QStringList{"poe2/version.txt"};
    tree.sort();
    QCOMPARE(repoeTree(temp.path()), tree);
}

// The files an installation already has stay where they are and are used
// without a download, whatever Path of Exile 2's beside them hold; and the
// same the other way round.
void RePoETest::pathOfExile1sFilesAreUsedAsTheyAreBesidePathOfExile2s()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    seedLocal(temp.path(), "3.30", "First Game Rings");
    QVERIFY(QDir(temp.path()).mkpath("repoe/poe2/stat_translations"));
    for (const auto &[name, data] : poe2DataFiles("Second Game Rings")) {
        writeFile(temp.filePath("repoe/" + name), data);
    }
    writeFile(temp.filePath("repoe/poe2/version.txt"), "1.0");
    const QStringList before = repoeTree(temp.path());

    const auto load = [&](poe::Game game, const QByteArray &version, int &requests) {
        FakeNetworkManager network;
        RePoE repoe(network);
        repoe.Init(temp.path(), game);
        network.sent(0).reply->finish({}, 200, QNetworkReply::NoError, version);
        requests = network.count();
        return repoe.IsInitialized() ? categoryOf(repoe) : QString("(not loaded)");
    };
    int requests = 0;
    QCOMPARE(load(poe::Game::PathOfExile1, "3.30", requests), QString("first game rings"));
    QCOMPARE(requests, 1);
    QCOMPARE(load(poe::Game::PathOfExile2, "1.0", requests), QString("second game rings"));
    QCOMPARE(requests, 1);
    QCOMPARE(repoeTree(temp.path()), before);
}

// What happened with version 1.0.0.5.3: exported with every stat translation
// empty, and later filled under the same version.
void RePoETest::anExportOfPathOfExile2ThatNamesNoModsIsNotKept()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());

    const auto start = [&](const QByteArray &version, const std::map<QString, QByteArray> &files) {
        FakeNetworkManager network;
        RePoE repoe(network);
        repoe.Init(temp.path(), poe::Game::PathOfExile2);
        serve(network, version, files);
        return QString("%1, %2 requests, recorded: %3")
            .arg(repoe.IsInitialized() ? categoryOf(repoe) : QString("(not loaded)"))
            .arg(network.count())
            .arg(QString::fromUtf8(readFile(temp.filePath("repoe/poe2/version.txt"))));
    };
    QCOMPARE(start("1.0.0.4", poe2DataFiles("Good Rings")),
             QString("good rings, 5 requests, recorded: 1.0.0.4"));
    QCOMPARE(start("1.0.0.5.3", withoutNames(poe2DataFiles("Nameless Rings"))),
             QString("good rings, 5 requests, recorded: 1.0.0.4"));
    QCOMPARE(start("1.0.0.5.3", poe2DataFiles("Filled Rings")),
             QString("good rings, 5 requests, recorded: 1.0.0.5.3"));
    QCOMPARE(start("1.0.0.5.3", poe2DataFiles("Filled Rings")),
             QString("filled rings, 1 requests, recorded: 1.0.0.5.3"));
}

// The dataset is in the application: it is there with saved files and no
// server, it is asked of no server, and nothing of it is written beside the
// export.
void RePoETest::pathOfExile1sGameDataHasTheLegacyReferenceWithoutADownload()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    seedLocal(temp.path(), "v1", "Local Rings");

    FakeNetworkManager network;
    RePoE repoe(network);
    QSignalSpy finished(&repoe, &RePoE::finished);
    repoe.Init(temp.path(), poe::Game::PathOfExile1);
    network.sent(0).reply->finish({}, 0, QNetworkReply::HostNotFoundError);

    QCOMPARE(finished.count(), 1);
    QCOMPARE(network.count(), 1);
    QVERIFY(repoe.game_data()->errors().isEmpty());
    QCOMPARE(repoe.game_data()->legacy_reference().UniquesNamed("Kaom's Heart").size(), size_t(1));
    QCOMPARE(repoeTree(temp.path()), expectedTree());
}

// Path of Exile 2 is out of the legacy filters for now (#835), and its game
// data is none the worse for having no dataset.
void RePoETest::pathOfExile2sGameDataHasNoLegacyReference()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());

    FakeNetworkManager network;
    RePoE repoe(network);
    QSignalSpy finished(&repoe, &RePoE::finished);
    repoe.Init(temp.path(), poe::Game::PathOfExile2);
    serve(network, "1.0", poe2DataFiles("Second Game Rings"));

    QCOMPARE(finished.count(), 1);
    QVERIFY(repoe.game_data()->errors().isEmpty());
    QVERIFY(repoe.game_data()->legacy_reference().uniques().empty());
}

ACQ_TEST_GUILESS_MAIN(RePoETest)

#include "tst_repoe.moc"
