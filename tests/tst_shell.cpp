// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include <QTest>

#include <QAction>
#include <QApplication>
#include <QBuffer>
#include <QComboBox>
#include <QDesktopServices>
#include <QDirIterator>
#include <QFileInfo>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QOAuthHttpServerReplyHandler>
#include <QProcess>
#include <QPushButton>
#include <QScopeGuard>
#include <QSettings>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTimer>
#include <QUrlQuery>
#include <QVersionNumber>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <functional>
#include <memory>
#include <system_error>

#include <semver/semver.hpp>
#include <spdlog/logger.h>
#include <spdlog/sinks/callback_sink.h>
#include <spdlog/sinks/dist_sink.h>
#include <spdlog/spdlog.h>

#include "application.h"
#include "datastore/datastore.h"
#include "datastore/sqlitedatastore.h"
#include "datastore/userstore.h"
#include "fakenetworkmanager.h"
#include "imagecache.h"
#include "logcapture.h"
#include "mainwindowfixture.h"
#include "testsuite.h"
#include "ui/logindialog.h"
#include "ui/mainwindow_bridge.h"
#include "ui/updateprompt.h"
#include "util/checkmsvc.h"
#include "util/crashreporting.h"
#include "util/databackup.h"
#include "util/datadirlock.h"
#include "util/fatalerror.h"
#include "util/logging.h"
#include "util/networkmanager.h"
#include "util/oauthmanager.h"
#include "util/updatechecker.h"
#include "version_defines.h"
#include "viewtranscript.h"

class ShellTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void cleanupTestCase();
    void defaultDataDirIgnoresExecutableName();
    void crashReportingDefaultsOn();
    void crashReportingFollowsSetting_data();
    void crashReportingFollowsSetting();
    void logLevelParsing_data();
    void logLevelParsing();
    void logFileOpensUnderNonAnsiDirectory();
    void forgettingUserKeepsOtherSettings();
    void theWindowOffersTheLogLevelsItReads();
    void tokenWithoutAccountNameDoesNotLogIn();
    void refusalWithALongPathStaysInTheDialog();
    void backupSkippedWhenVersionCurrent();
    void backupSkippedWithoutDataDir();
    void backupSkippedForEmptyDataDir();
    void backupTakenOnNewVersion();
    void backupSkipsAFolderInData();
    void backupWithNoFreeNameIsSaid();
    void failedCopyLeavesNoBackup();
    void backupFolderThatCannotBeMadeFails();
    void unfinishedBackupIsReplaced();
    void emptyUnfinishedFolderIsReplaced();
    void unfinishedBackupWithAnEmptyMarkerIsReplaced();
    void unfinishedBackupWithAMarkerCutShortIsReplaced();
    void stagingFolderWithAnotherMarkerIsLeftAlone();
    void entryNeitherFileNorFolderIsSaid();
    void foreignEntryInALeftoverKeepsTheMarker();
    void folderInALeftoversCopiesIsNotEmptied();
    void linkInALeftoversCopiesIsRemovedAsItself();
    void unlistableLeftoverKeepsTheMarker();
    void dataThatCannotBeLookedUpFailsTheBackup();
    void unfinishedBackupRemovedInPartIsReplaced();
    void fileNamedLikeTheMarkerIsBackedUp();
    void linkThatLeadsNowhereTakesABackupName();
    void foreignFolderInTheWayIsLeftAlone();
    void unreadableDataFailsTheBackup();
    void relativeDataDirFindsTheNextFreeName();
    void hiddenFileIsBackedUp();
    void olderBackupsAreRemovedOnceANewOneIsMade();
    void noBackupIsRemovedUnlessOneWasMade();
    void backupNamesOfEveryShapeAreRead_data();
    void backupNamesOfEveryShapeAreRead();
    void backupOfAnEarlierVersionIsNotNewer_data();
    void backupOfAnEarlierVersionIsNotNewer();
    void downgradeLeavesTheBackupsOfLaterVersions();
    void backupsWithOneDateAreAllKept();
    void backupJustMadeIsKeptWhateverItsDate();
    void backupOfAnUnknownVersionIsLeftAlone();
    void lookAlikesOfABackupAreLeftAlone();
    void linkInAnOldBackupIsNotFollowed();
    void backupLeftHalfRemovedGoesAtTheNextBackup();
    void olderBackupWhoseWayOutIsTakenStays();
    void updateButtonOpensUpdatePrompt();
    void skippedReleaseIsNotOfferedAgain();
    void declinedUpdateBeforeLoginOpensOnePrompt();
    void prereleaseOfADeclinedReleaseIsNotOffered();
    void imageCacheDeletesReplies_data();
    void imageCacheDeletesReplies();
    void updateCheckerDeletesReplies_data();
    void updateCheckerDeletesReplies();
    void networkManagerHasNoDiskCache();
    void repeatedGetIsNotServedFromCache();
    void legacyNetworkCacheIsRemoved();
    void legacyNetworkCacheLinkIsNotFollowed();
    void loginListensOnLoopbackAfterClose();
    void everyLoginRedirectsToTheListenerItBinds();
    void startupRefreshClosesTheListener();
    void updatePromptAnswersAreApplied();
    void msvcCheckPassesWithoutLibraries();
    void msvcCheckAnswer_data();
    void msvcCheckAnswer();
    void fatalErrorReportsWithLoggingOff();
    void freshDataDirTakesNoBackup();
    void legacyStoreVersionNamesTheBackup();
    void fullBackupSeriesStillRecordsVersion();
    void clearedSettingsTakeNoBackup();
    void settingsVersionMovesIntoTheStore();
    void failedBackupRecordsNoVersionAndRefuses();
    void oldBackupThatCannotBeRemovedStopsNothing();
    void imageCacheSignalsFailedFetch();
    void imageCacheKeepsNoFileForUndecodableBody();
    void imageCacheKeysOnRequestedUrl();
    void dataDirLockRefusesSecondHolder();
    void dataDirLockTakesOverStaleLock();
    void dataDirLockRefusesForeignHostLock();
    void dataDirLockRefusalNamesHolderAndFile();

private:
    std::shared_ptr<spdlog::logger> m_main_logger;
};

void ShellTest::initTestCase()
{
    // Keep any QStandardPaths lookup in Qt's test sandbox.
    QStandardPaths::setTestModeEnabled(true);
    // MainWindowFixture needs the 'main' logger, with the dist-sink hub that
    // logging::init installs (F42) for LogPanel to attach to.
    m_main_logger = std::make_shared<spdlog::logger>("main");
    m_main_logger->sinks().push_back(std::make_shared<spdlog::sinks::dist_sink_mt>());
    spdlog::register_logger(m_main_logger);
}

void ShellTest::cleanupTestCase()
{
    spdlog::drop("main");
    m_main_logger.reset();
}

void ShellTest::defaultDataDirIgnoresExecutableName()
{
    // Until the application named itself, Qt took the name from the
    // executable, and a release AppImage's file name carries its version: each
    // release opened a new, empty data directory (#468).
    const QString suite_name = QCoreApplication::applicationName();
    const auto restore = qScopeGuard([&] { QCoreApplication::setApplicationName(suite_name); });
    const auto default_data_dir = [](const QString &executable_name) {
        QCoreApplication::setApplicationName(executable_name);
        SetApplicationIdentity();
        return QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    };
    const QString data_dir = default_data_dir("acquisition");
    QCOMPARE(QFileInfo(data_dir).fileName(), "acquisition");
    QCOMPARE(default_data_dir("Acquisition-0.18.11-x86_64.AppImage"), data_dir);
    QCOMPARE(default_data_dir("Acquisition"), data_dir);
    QCOMPARE(QCoreApplication::applicationVersion(), APP_VERSION_STRING);
}

void ShellTest::crashReportingDefaultsOn()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QSettings settings(dir.filePath("settings.ini"), QSettings::IniFormat);
    QVERIFY(!settings.contains("report_crashes"));
    QCOMPARE(CrashReportingEnabled(settings), true);
}

void ShellTest::crashReportingFollowsSetting_data()
{
    QTest::addColumn<bool>("stored");
    QTest::newRow("false") << false;
    QTest::newRow("true") << true;
}

void ShellTest::crashReportingFollowsSetting()
{
    QFETCH(bool, stored);
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath("settings.ini");
    {
        QSettings writer(path, QSettings::IniFormat);
        writer.setValue("report_crashes", stored);
    }
    // Read back through a fresh object, as main() does at startup.
    const QSettings settings(path, QSettings::IniFormat);
    QCOMPARE(CrashReportingEnabled(settings), stored);
}

// --log-level and the stored setting read a level's name. Every name the
// documentation, the Logging menu and the login dialog offer is read, without
// regard to case, and so is spdlog's own name for a level, which is what the
// setting holds. A name that is no level gives the fallback, and says so.
void ShellTest::logLevelParsing_data()
{
    QTest::addColumn<QString>("name");
    QTest::addColumn<int>("expected");
    // The fallback is 'warn' so that it differs from every parsed case but
    // WARN's own.
    QTest::newRow("OFF") << "OFF" << int(spdlog::level::off);
    QTest::newRow("FATAL") << "FATAL" << int(spdlog::level::critical);
    QTest::newRow("ERROR") << "ERROR" << int(spdlog::level::err);
    QTest::newRow("WARN") << "WARN" << int(spdlog::level::warn);
    QTest::newRow("INFO") << "INFO" << int(spdlog::level::info);
    QTest::newRow("DEBUG") << "DEBUG" << int(spdlog::level::debug);
    QTest::newRow("TRACE") << "TRACE" << int(spdlog::level::trace);
    QTest::newRow("fatal") << "fatal" << int(spdlog::level::critical);
    QTest::newRow("Info") << "Info" << int(spdlog::level::info);
    QTest::newRow("stored critical") << "critical" << int(spdlog::level::critical);
    QTest::newRow("stored warning") << "warning" << int(spdlog::level::warn);
    QTest::newRow("stored error") << "error" << int(spdlog::level::err);
    QTest::newRow("spdlog's short err") << "ERR" << int(spdlog::level::err);
    QTest::newRow("nonsense") << "nonsense" << -1;
    QTest::newRow("empty") << "" << -1;
}

void ShellTest::logLevelParsing()
{
    QFETCH(QString, name);
    QFETCH(int, expected);

    QStringList warnings;
    const auto previous = spdlog::default_logger();
    auto capture = std::make_shared<spdlog::sinks::callback_sink_mt>(
        [&warnings](const spdlog::details::log_msg &msg) {
            if (msg.level == spdlog::level::warn) {
                warnings << QString::fromUtf8(msg.payload.data(), qsizetype(msg.payload.size()));
            }
        });
    spdlog::set_default_logger(std::make_shared<spdlog::logger>("parse-level", capture));
    // The capture leaves the registry too: its sink writes to this row's list.
    const auto restore = qScopeGuard([&previous] {
        spdlog::set_default_logger(previous);
        spdlog::drop("parse-level");
    });

    const auto level = logging::parseLevel(name, spdlog::level::warn);
    if (expected < 0) {
        QCOMPARE(int(level), int(spdlog::level::warn));
        QCOMPARE(warnings.size(), 1);
        QVERIFY(warnings.front().startsWith("Unknown logging level"));
    } else {
        QCOMPARE(int(level), expected);
        QCOMPARE(warnings, QStringList());
    }
}

void ShellTest::logFileOpensUnderNonAnsiDirectory()
{
    // A Windows profile whose name is outside the ANSI code page puts the
    // data directory there too, and the log must still open in it (#288).
    QTemporaryDir root;
    QVERIFY(root.isValid());
    const QString dir_path = QDir(root.path()).filePath(QStringLiteral("日本-журнал"));
    QVERIFY(QDir().mkpath(dir_path));
    const QString log_path = QDir(dir_path).filePath(QStringLiteral("log.txt"));

    // logging::init replaces the default logger and the registry's 'main'
    // entry; put back the suite's own before the directory goes, so that the
    // file sink is closed first.
    const auto previous = spdlog::default_logger();
    const auto restore = qScopeGuard([&] {
        spdlog::drop("main");
        spdlog::set_default_logger(previous);
        spdlog::register_logger(m_main_logger);
    });
    logging::init(log_path);
    spdlog::info("written under a non-ANSI directory");
    spdlog::default_logger()->flush();

    QVERIFY2(QFileInfo::exists(log_path), qPrintable(log_path));
    QFile file(log_path);
    QVERIFY(file.open(QIODevice::ReadOnly));
    QVERIFY(file.readAll().contains("written under a non-ANSI directory"));
}

// The services a LoginDialog needs, all offline and in a temporary directory.
struct LoginDialogServices
{
    LoginDialogServices()
        : settings(dir.filePath("settings.ini"), QSettings::IniFormat)
        , datastore(dir.filePath("data/global.db"))
        , oauth(network, datastore)
    {}

    std::unique_ptr<LoginDialog> makeDialog()
    {
        return std::make_unique<LoginDialog>(settings, network, oauth, datastore);
    }

    QTemporaryDir dir;
    QSettings settings;
    FakeNetworkManager network;
    SqliteDataStore datastore;
    OAuthManager oauth;
};

void ShellTest::forgettingUserKeepsOtherSettings()
{
    LoginDialogServices services;
    QVERIFY(services.dir.isValid());
    auto &settings = services.settings;
    settings.setValue("remember_user", false);
    settings.setValue("session_id", "test-session-id");
    settings.setValue("account", "TestAccount");
    settings.setValue("league", "Standard");
    settings.setValue("realm", "pc");
    settings.setValue("theme", "dark");
    settings.setValue("version", "0.0.1-test");
    settings.setValue("report_crashes", false);
    services.datastore.Set(DataStore::ReplaceOnly::OAuthToken, R"({"username":"TestAccount"})");

    services.makeDialog().reset();

    // Credentials are forgotten...
    QVERIFY(!settings.contains("session_id"));
    QVERIFY(!settings.contains("account"));
    QCOMPARE(services.datastore.Get(DataStore::ReplaceOnly::OAuthToken, "absent"), QString());
    // ...and nothing else is.
    QCOMPARE(settings.value("theme").toString(), QString("dark"));
    QCOMPARE(settings.value("version").toString(), QString("0.0.1-test"));
    QCOMPARE(settings.value("report_crashes").toBool(), false);
    QCOMPARE(settings.value("remember_user").toBool(), false);
    QCOMPARE(settings.value("league").toString(), QString("Standard"));
    QCOMPARE(settings.value("realm").toString(), QString("pc"));
}

// The Logging menu and the login dialog offer the same levels, by the same
// names and in the same order. A name offered is a name read: choosing one
// sets the level its name parses to, and stores a setting that parses back
// to it at the next start.
void ShellTest::theWindowOffersTheLogLevelsItReads()
{
    const auto level = spdlog::get_level();
    const auto restore = qScopeGuard([level] { spdlog::set_level(level); });
    // A name is read as a level when it parses to it and not to the
    // fallback, which here is another level.
    const auto reads = [](const QString &name, spdlog::level::level_enum level) {
        const auto other = (level == spdlog::level::off) ? spdlog::level::trace
                                                         : spdlog::level::off;
        return logging::parseLevel(name, other) == level;
    };

    QStringList menu_names;
    {
        MainWindowFixture fixture;
        const auto *menu = fixture.window->findChild<QMenu *>("menuLogging");
        QVERIFY(menu);
        for (QAction *action : menu->actions()) {
            menu_names << action->text();
            action->trigger();
            QVERIFY(action->isChecked());
            QVERIFY2(reads(action->text(), spdlog::get_level()), qPrintable(action->text()));
            const QString stored = fixture.settings->value("log_level").toString();
            QVERIFY2(reads(stored, spdlog::get_level()), qPrintable(stored));
        }
    }
    QCOMPARE(menu_names, QStringList({"OFF", "FATAL", "ERROR", "WARN", "INFO", "DEBUG", "TRACE"}));

    LoginDialogServices services;
    QVERIFY(services.dir.isValid());
    auto dialog = services.makeDialog();
    auto *levels = dialog->findChild<QComboBox *>("loggingLevelComboBox");
    QVERIFY(levels);
    QStringList dialog_names;
    for (int i = 0; i < levels->count(); ++i) {
        dialog_names << levels->itemText(i);
        levels->setCurrentIndex(i);
        QVERIFY2(reads(levels->itemText(i), spdlog::get_level()), qPrintable(levels->itemText(i)));
        const QString stored = services.settings.value("log_level").toString();
        QVERIFY2(reads(stored, spdlog::get_level()), qPrintable(stored));
    }
    QCOMPARE(dialog_names, menu_names);
}

// #295: a refusal names the store's file, whose path can be longer than the
// screen is wide. The error wraps within the dialog's own width, the path
// whole on lines of its own, and the dialog does not grow sideways. The
// login's own errors, which share the label, still show.
void ShellTest::refusalWithALongPathStaysInTheDialog()
{
    LoginDialogServices services;
    QVERIFY(services.dir.isValid());
    auto dialog = services.makeDialog();
    dialog->show();
    QVERIFY(QTest::qWaitForWindowExposed(dialog.get()));
    QCoreApplication::processEvents();
    const int normal_width = dialog->width();
    auto *error = dialog->findChild<QLabel *>("errorLabel");
    QVERIFY(error);

    QString data_dir;
    for (int i = 0; i < 25; ++i) {
        data_dir += QString("/a-long-folder-name-%1").arg(i, 2, 10, QChar('0'));
    }
    const QString message = UserStoreError{UserStoreError::Kind::NewerVersion,
                                           data_dir + "/data/userstore-ExampleAccount#0000.db"}
                                .message();
    QVERIFY(message.contains(QDir::toNativeSeparators(data_dir)));
    dialog->RefuseLogin(message);
    QCoreApplication::processEvents();
    QCoreApplication::processEvents();
    saveTestScreenshot(*dialog, "long-refusal");

    QVERIFY(!error->isHidden());
    QCOMPARE(error->text(), message);
    QVERIFY2(dialog->width() <= normal_width,
             qPrintable(QString("%1 > %2").arg(dialog->width()).arg(normal_width)));
    // The whole label is inside the dialog, and tall enough for every line.
    QVERIFY(dialog->rect().contains(error->geometry()));
    QVERIFY2(error->height() >= error->heightForWidth(error->width()),
             qPrintable(
                 QString("%1 < %2").arg(error->height()).arg(error->heightForWidth(error->width()))));
    // It can be selected, so the path can be copied.
    QVERIFY(error->textInteractionFlags() & Qt::TextSelectableByMouse);

    // A short error, as the login's own are, shows on the same label, and
    // the dialog keeps its width.
    dialog->RefuseLogin("Please select a league before logging in.");
    QCoreApplication::processEvents();
    QCoreApplication::processEvents();
    saveTestScreenshot(*dialog, "short-error");
    QCOMPARE(error->text(), QString("Please select a league before logging in."));
    QVERIFY(dialog->width() <= normal_width);
    QVERIFY(error->height() >= error->heightForWidth(error->width()));
}

// #299: an OAuth token whose user name is empty cannot become a session's
// account. The dialog refuses the login with a message instead of letting an
// incomplete identity reach the session.
void ShellTest::tokenWithoutAccountNameDoesNotLogIn()
{
    // The dialog reads the login from OAuthManager, so the manager is given
    // such a token: a stored login, whose refresh is granted without a user
    // name.
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QSettings settings(dir.filePath("settings.ini"), QSettings::IniFormat);
    FakeNetworkManager network;
    SqliteDataStore datastore(dir.filePath("data/global.db"));
    datastore.Set(DataStore::ReplaceOnly::OAuthToken, R"({"refresh_token":"old-refresh"})");
    OAuthManager oauth(network, datastore);
    LoginDialog dialog(settings, network, oauth, datastore);
    int completions = 0;
    QObject::connect(&dialog, &LoginDialog::LoginRequested, &dialog, [&] { ++completions; });

    // The refresh, then the dialog's league list.
    QCOMPARE(network.count(), 2);
    auto refresh = network.sent(0).reply;
    QVERIFY(refresh);
    QVERIFY(refresh->url().path().endsWith("/oauth/token"));
    refresh->finish({{"Content-Type", "application/json"}},
                    200,
                    QNetworkReply::NoError,
                    R"({"access_token":"new-access","expires_in":36000,"token_type":"bearer",)"
                    R"("scope":"account:leagues account:stashes account:characters",)"
                    R"("sub":"id","refresh_token":"new-refresh"})");
    QCOMPARE(oauth.state(), OAuthManager::LoginState::Active);
    QCOMPARE(oauth.account(), QString());

    auto *league = dialog.findChild<QComboBox *>("leagueComboBox");
    auto *login = dialog.findChild<QPushButton *>("loginButton");
    auto *error = dialog.findChild<QLabel *>("errorLabel");
    QVERIFY(league);
    QVERIFY(login);
    QVERIFY(error);

    // Login waits for the realm's league list (#287).
    QVERIFY(!login->isEnabled());
    auto leagues = network.sent(1).reply;
    QVERIFY(leagues);
    QCOMPARE(leagues->url().path(), QString("/leagues"));
    leagues->finish({}, 200, QNetworkReply::NoError, R"([{"id":"Standard","realm":"pc"}])");
    QVERIFY(QTest::qWaitFor([&] { return login->isEnabled(); }, 1000));
    QCOMPARE(league->currentText(), QString("Standard"));
    // The list chose the league; the refused login must not change it.
    const QVariant listed_league = settings.value("league");
    login->click();

    QCOMPARE(completions, 0);
    QCOMPARE(error->text(),
             QString("The OAuth token does not name an account; please authenticate again."));
    // A refused login saves no part of the identity it refused.
    QVERIFY(!settings.contains("realm"));
    QCOMPARE(settings.value("league"), listed_league);
    QVERIFY(!settings.contains("account"));
}

namespace {

    QStringList backupDirs(const QDir &app_data_dir)
    {
        return app_data_dir.entryList({"data-backup-*"}, QDir::Dirs | QDir::NoDotAndDotDot);
    }

    void writeFile(const QString &path, const QByteArray &bytes)
    {
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write(bytes), bytes.size());
    }

} // namespace

void ShellTest::backupSkippedWhenVersionCurrent()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QDir app_dir(dir.path());
    QVERIFY(app_dir.mkpath("data"));
    writeFile(app_dir.filePath("data/userstore-TestAccount.db"), "rows");

    QVERIFY(
        std::holds_alternative<BackupNotNeeded>(BackupDataOnNewVersion(app_dir, "1.2.3", "1.2.3")));
    QCOMPARE(backupDirs(app_dir), QStringList());
}

void ShellTest::backupSkippedWithoutDataDir()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QDir app_dir(dir.path());

    QVERIFY(
        std::holds_alternative<BackupNotNeeded>(BackupDataOnNewVersion(app_dir, "1.2.2", "1.2.3")));
    QCOMPARE(backupDirs(app_dir), QStringList());
}

void ShellTest::backupSkippedForEmptyDataDir()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QDir app_dir(dir.path());
    QVERIFY(app_dir.mkpath("data"));

    QVERIFY(
        std::holds_alternative<BackupNotNeeded>(BackupDataOnNewVersion(app_dir, "1.2.2", "1.2.3")));
    QCOMPARE(backupDirs(app_dir), QStringList());
}

namespace {

    // Every entry of a folder but "." and "..", hidden ones too.
    QStringList entriesOf(const QString &path)
    {
        return QDir(path).entryList(QDir::AllEntries | QDir::Hidden | QDir::System
                                    | QDir::NoDotAndDotDot);
    }

    QByteArray readFile(const QString &path)
    {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) {
            return "(cannot read " + path.toUtf8() + ")";
        }
        return file.readAll();
    }

    // The data folder of a user store, its write-ahead log and the global
    // store, as a run that ended without closing its stores leaves it.
    void writeData(const QDir &app_dir)
    {
        QVERIFY(app_dir.mkpath("data"));
        writeFile(app_dir.filePath("data/userstore-TestAccount.db"), "rows");
        writeFile(app_dir.filePath("data/userstore-TestAccount.db-wal"), "log");
        writeFile(app_dir.filePath("data/" + SqliteDataStore::MakeFilename("", "")), "global");
    }

    // A backup that holds every file of the data folder, byte for byte.
    void checkCompleteBackup(const QDir &app_dir, const QString &backup)
    {
        const QStringList files = entriesOf(app_dir.filePath("data"));
        QCOMPARE(entriesOf(backup), files);
        for (const QString &file : files) {
            QCOMPARE(readFile(QDir(backup).filePath(file)),
                     readFile(app_dir.filePath("data/" + file)));
        }
    }

    constexpr const char *kUnfinishedBackup = "data-backup.unfinished";

} // namespace

void ShellTest::backupTakenOnNewVersion()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QDir app_dir(dir.path());
    writeData(app_dir);

    const BackupOutcome outcome = BackupDataOnNewVersion(app_dir, "1.2.2", "1.2.3");
    const auto *made = std::get_if<BackupMade>(&outcome);
    QVERIFY(made);
    QCOMPARE(made->path, app_dir.filePath("data-backup-1.2.2"));
    QCOMPARE(backupDirs(app_dir), QStringList{"data-backup-1.2.2"});
    checkCompleteBackup(app_dir, made->path);
    QVERIFY(!app_dir.exists(kUnfinishedBackup));
}

// Nothing Acquisition writes in the data folder is a folder: one there is
// not copied, as before, and does not stop the backup.
void ShellTest::backupSkipsAFolderInData()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QDir app_dir(dir.path());
    writeData(app_dir);
    QVERIFY(app_dir.mkpath("data/folder"));
    writeFile(app_dir.filePath("data/folder/file"), "inside");

    const BackupOutcome outcome = BackupDataOnNewVersion(app_dir, "1.2.2", "1.2.3");
    const auto *made = std::get_if<BackupMade>(&outcome);
    QVERIFY(made);
    QCOMPARE(entriesOf(made->path),
             QStringList({SqliteDataStore::MakeFilename("", ""),
                          "userstore-TestAccount.db",
                          "userstore-TestAccount.db-wal"}));
}

// #446: with every name taken no backup is made, and that is said.
void ShellTest::backupWithNoFreeNameIsSaid()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QDir app_dir(dir.path());
    writeData(app_dir);
    QVERIFY(app_dir.mkpath("data-backup-1.2.2"));
    for (int n = 1; n <= 20; ++n) {
        QVERIFY(app_dir.mkpath(QString("data-backup-1.2.2-%1").arg(n)));
    }

    const BackupOutcome outcome = BackupDataOnNewVersion(app_dir, "1.2.2", "1.2.3");
    const auto *no_name = std::get_if<BackupNoFreeName>(&outcome);
    QVERIFY(no_name);
    QCOMPARE(no_name->base, app_dir.filePath("data-backup-1.2.2"));
    QCOMPARE(backupDirs(app_dir).size(), 21);
    QVERIFY(!app_dir.exists(kUnfinishedBackup));
}

namespace {

    // A copy that fails for the user store's write-ahead log, as one on a
    // full disk does; no portable way makes the real copy fail for one file
    // of several, under root too.
    bool copyAllButTheLog(const QString &from, const QString &to)
    {
        return !from.endsWith(".db-wal") && CopyBackupFile(from, to);
    }

} // namespace

// #577: a copy that fails fails the backup, and says which file could not
// be copied and where to. What was copied before it is removed: nothing is
// left under the backup's name, nor under the unfinished one, and the name
// stays free for the next start.
void ShellTest::failedCopyLeavesNoBackup()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QDir app_dir(dir.path());
    writeData(app_dir);

    const BackupOutcome outcome = BackupDataOnNewVersion(app_dir,
                                                         "1.2.2",
                                                         "1.2.3",
                                                         &copyAllButTheLog);
    const auto *failed = std::get_if<BackupFailed>(&outcome);
    QVERIFY(failed);
    QVERIFY2(failed->reason.contains(app_dir.filePath("data/userstore-TestAccount.db-wal")),
             qPrintable(failed->reason));
    QVERIFY2(failed->reason.contains(app_dir.filePath(QString(kUnfinishedBackup)
                                                      + "/files/userstore-TestAccount.db-wal")),
             qPrintable(failed->reason));
    QCOMPARE(backupDirs(app_dir), QStringList());
    QVERIFY(!app_dir.exists(kUnfinishedBackup));
    QCOMPARE(entriesOf(app_dir.filePath("data")).size(), 3);
}

// #577: the folder the backup is copied into cannot be made, here because a
// file has its name. The backup fails, and the file is not Acquisition's to
// remove.
void ShellTest::backupFolderThatCannotBeMadeFails()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QDir app_dir(dir.path());
    writeData(app_dir);
    writeFile(app_dir.filePath(kUnfinishedBackup), "in the way");

    const BackupOutcome outcome = BackupDataOnNewVersion(app_dir, "1.2.2", "1.2.3");
    const auto *failed = std::get_if<BackupFailed>(&outcome);
    QVERIFY(failed);
    QVERIFY2(failed->reason.contains(app_dir.filePath(kUnfinishedBackup)),
             qPrintable(failed->reason));
    QCOMPARE(backupDirs(app_dir), QStringList());
    QCOMPARE(readFile(app_dir.filePath(kUnfinishedBackup)), QByteArray("in the way"));
}

namespace {

    // Where snapshotThenFail() leaves what the staging folder holds, and
    // the one folder it copies from: the test's own staging folder.
    QString g_snapshot;
    QString g_staging;

    // Copies the folder `from`, and everything in it, to `to`.
    void copyTree(const QString &from, const QString &to)
    {
        QDir().mkpath(to);
        for (const QFileInfo &entry :
             QDir(from).entryInfoList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot)) {
            const QString target = QDir(to).filePath(entry.fileName());
            if (entry.isDir()) {
                copyTree(entry.filePath(), target);
            } else {
                QFile::copy(entry.filePath(), target);
            }
        }
    }

    // A start that ends while it copies the write-ahead log: what it leaves
    // is the staging folder as it stands then, kept at g_snapshot because
    // the failed attempt removes its own.
    bool snapshotThenFail(const QString &from, const QString &to)
    {
        if (!from.endsWith(".db-wal")) {
            return CopyBackupFile(from, to);
        }
        // Only the test's own staging folder is ever copied. A destination
        // outside it would be a defect of the code under test: then nothing
        // is copied, and the test fails for want of a snapshot.
        if (!g_staging.isEmpty() && QDir::cleanPath(to).startsWith(g_staging + '/')) {
            copyTree(g_staging, g_snapshot);
        }
        return false;
    }

    // Whether a file named `name` is anywhere under `path`.
    bool holdsFile(const QString &path, const QString &name)
    {
        QDirIterator it(path, {name}, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
        return it.hasNext();
    }

} // namespace

namespace {

    // Leaves in app_dir the staging folder a start that ended while it
    // copied leaves, with the files it had copied, and gives the path of
    // the one file at its top that is not of the data folder: the marker.
    QString leaveUnfinishedBackup(const QTemporaryDir &dir, const QDir &app_dir)
    {
        g_snapshot = dir.filePath("snapshot");
        g_staging = QDir::cleanPath(app_dir.filePath(kUnfinishedBackup));
        if (!std::holds_alternative<BackupFailed>(
                BackupDataOnNewVersion(app_dir, "1.2.2", "1.2.3", &snapshotThenFail))
            || app_dir.exists(kUnfinishedBackup)
            || !QDir().rename(g_snapshot, app_dir.filePath(kUnfinishedBackup))) {
            return {};
        }
        const QString staging = app_dir.filePath(kUnfinishedBackup);
        const QStringList data = entriesOf(app_dir.filePath("data"));
        QStringList others;
        for (const QString &name : QDir(staging).entryList(QDir::Files | QDir::Hidden)) {
            if (!data.contains(name)) {
                others << name;
            }
        }
        if ((others.size() != 1) || !holdsFile(staging, "userstore-TestAccount.db")) {
            return {};
        }
        return QDir(staging).filePath(others.first());
    }

    // The backup made, complete, under its first name, with no staging
    // folder left.
    void checkBackupMade(const QDir &app_dir, const BackupOutcome &outcome)
    {
        const auto *made = std::get_if<BackupMade>(&outcome);
        QVERIFY(made);
        QCOMPARE(made->path, app_dir.filePath("data-backup-1.2.2"));
        checkCompleteBackup(app_dir, made->path);
        QVERIFY(!app_dir.exists(kUnfinishedBackup));
    }

} // namespace

// #577: a start that ended while it copied leaves an unfinished backup.
// The next start removes it and makes the backup afresh.
void ShellTest::unfinishedBackupIsReplaced()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QDir app_dir(dir.path());
    writeData(app_dir);
    QVERIFY(!leaveUnfinishedBackup(dir, app_dir).isEmpty());

    checkBackupMade(app_dir, BackupDataOnNewVersion(app_dir, "1.2.2", "1.2.3"));
}

// #577: a start that ended once it had made the marker, before its text
// was written, leaves the marker empty; it is the marker all the same.
void ShellTest::unfinishedBackupWithAnEmptyMarkerIsReplaced()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QDir app_dir(dir.path());
    writeData(app_dir);
    const QString marker = leaveUnfinishedBackup(dir, app_dir);
    QVERIFY(!marker.isEmpty());
    QVERIFY(QFile::resize(marker, 0));

    checkBackupMade(app_dir, BackupDataOnNewVersion(app_dir, "1.2.2", "1.2.3"));
}

// #577: the same, with the marker's text cut short.
void ShellTest::unfinishedBackupWithAMarkerCutShortIsReplaced()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QDir app_dir(dir.path());
    writeData(app_dir);
    const QString marker = leaveUnfinishedBackup(dir, app_dir);
    QVERIFY(!marker.isEmpty());
    QVERIFY(QFile::resize(marker, QFileInfo(marker).size() / 2));
    QVERIFY(QFileInfo(marker).size() > 0);

    checkBackupMade(app_dir, BackupDataOnNewVersion(app_dir, "1.2.2", "1.2.3"));
}

// #577: a file of the marker's name with other text is not the marker: the
// folder is left as it is, and the backup fails.
void ShellTest::stagingFolderWithAnotherMarkerIsLeftAlone()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QDir app_dir(dir.path());
    writeData(app_dir);
    const QString marker = leaveUnfinishedBackup(dir, app_dir);
    QVERIFY(!marker.isEmpty());
    writeFile(marker, "someone else's");
    const QStringList left = entriesOf(app_dir.filePath(kUnfinishedBackup));

    const BackupOutcome outcome = BackupDataOnNewVersion(app_dir, "1.2.2", "1.2.3");
    QVERIFY(std::holds_alternative<BackupFailed>(outcome));
    QCOMPARE(entriesOf(app_dir.filePath(kUnfinishedBackup)), left);
    QCOMPARE(readFile(marker), QByteArray("someone else's"));
    QCOMPARE(backupDirs(app_dir), QStringList());
}

// #577: an entry of the data folder that is neither a file nor a folder,
// here a link that leads nowhere, cannot be copied and is no data of
// Acquisition's. It is not copied, the log names it, and the files are
// backed up.
void ShellTest::entryNeitherFileNorFolderIsSaid()
{
#ifdef Q_OS_WIN
    QSKIP("a link that leads nowhere needs a privilege on Windows");
#endif
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QDir app_dir(dir.path());
    writeData(app_dir);
    const QStringList files = entriesOf(app_dir.filePath("data"));
    const QString dangling = app_dir.filePath("data/dangling");
    QVERIFY(QFile::link(app_dir.filePath("nowhere"), dangling));

    QStringList warnings;
    const auto previous = spdlog::default_logger();
    auto capture = std::make_shared<spdlog::sinks::callback_sink_mt>(
        [&warnings](const spdlog::details::log_msg &msg) {
            if (msg.level == spdlog::level::warn) {
                warnings << QString::fromUtf8(msg.payload.data(), qsizetype(msg.payload.size()));
            }
        });
    spdlog::set_default_logger(std::make_shared<spdlog::logger>("backup-entries", capture));
    const auto restore = qScopeGuard([&previous] {
        spdlog::set_default_logger(previous);
        spdlog::drop("backup-entries");
    });

    const BackupOutcome outcome = BackupDataOnNewVersion(app_dir, "1.2.2", "1.2.3");
    const auto *made = std::get_if<BackupMade>(&outcome);
    QVERIFY(made);
    QCOMPARE(entriesOf(made->path), files);
    QVERIFY2(std::ranges::any_of(warnings,
                                 [&](const QString &line) { return line.contains(dangling); }),
             qPrintable(warnings.join('\n')));
}

// #577: a start that ended before it wrote anything into the staging folder
// leaves it empty; an empty folder is removed whoever made it.
void ShellTest::emptyUnfinishedFolderIsReplaced()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QDir app_dir(dir.path());
    writeData(app_dir);
    QVERIFY(app_dir.mkpath(kUnfinishedBackup));

    const BackupOutcome outcome = BackupDataOnNewVersion(app_dir, "1.2.2", "1.2.3");
    const auto *made = std::get_if<BackupMade>(&outcome);
    QVERIFY(made);
    checkCompleteBackup(app_dir, made->path);
    QVERIFY(!app_dir.exists(kUnfinishedBackup));
}

// #577: a folder with the staging folder's name that Acquisition did not
// make is not removed for its name: it is left as it is, and the backup
// fails, saying what is in the way.
void ShellTest::foreignFolderInTheWayIsLeftAlone()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QDir app_dir(dir.path());
    writeData(app_dir);
    QVERIFY(app_dir.mkpath(kUnfinishedBackup));
    writeFile(app_dir.filePath(QString(kUnfinishedBackup) + "/mine"), "keep");

    const BackupOutcome outcome = BackupDataOnNewVersion(app_dir, "1.2.2", "1.2.3");
    const auto *failed = std::get_if<BackupFailed>(&outcome);
    QVERIFY(failed);
    QVERIFY2(failed->reason.contains(app_dir.filePath(kUnfinishedBackup)),
             qPrintable(failed->reason));
    QCOMPARE(entriesOf(app_dir.filePath(kUnfinishedBackup)), QStringList{"mine"});
    QCOMPARE(readFile(app_dir.filePath(QString(kUnfinishedBackup) + "/mine")), QByteArray("keep"));
    QCOMPARE(backupDirs(app_dir), QStringList());
}

// #577: a data folder that cannot be listed is not an empty one: nothing
// can be said of what it holds, so the backup fails.
void ShellTest::unreadableDataFailsTheBackup()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QDir app_dir(dir.path());
    writeData(app_dir);
    const QString data = app_dir.filePath("data");
    // The folder keeps every permission but the one to list it. (Windows
    // refuses a folder no permission at all, and takes this set without
    // closing the folder, which the check below then finds.)
    const auto permissions = QFile::permissions(data);
    QVERIFY(QFile::setPermissions(data, QFile::WriteOwner | QFile::ExeOwner));
    const auto restore = qScopeGuard([&] { QFile::setPermissions(data, permissions); });
    if (!QDir(data).entryList(QDir::Files).isEmpty()) {
        QSKIP("the folder can be listed without permission here (Windows, or running as root)");
    }

    const BackupOutcome outcome = BackupDataOnNewVersion(app_dir, "1.2.2", "1.2.3");
    const auto *failed = std::get_if<BackupFailed>(&outcome);
    QVERIFY(failed);
    QVERIFY2(failed->reason.contains(data), qPrintable(failed->reason));
    QCOMPARE(backupDirs(app_dir), QStringList());
    QVERIFY(!app_dir.exists(kUnfinishedBackup));
}

// #577: a data directory given relative to the current one (--data-dir
// profile) finds the backups already made, and the backup takes the next
// free name.
void ShellTest::relativeDataDirFindsTheNextFreeName()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString previous = QDir::currentPath();
    QVERIFY(QDir::setCurrent(dir.path()));
    const auto restore = qScopeGuard([&] { QDir::setCurrent(previous); });
    const QDir app_dir("profile");
    writeData(app_dir);
    QVERIFY(QDir(dir.path()).mkpath("profile/data-backup-1.2.2"));

    const BackupOutcome outcome = BackupDataOnNewVersion(app_dir, "1.2.2", "1.2.3");
    const auto *made = std::get_if<BackupMade>(&outcome);
    QVERIFY(made);
    // The two are compared with their links resolved (#623). The backup's
    // path is made absolute from the current directory, which the system
    // names without the links on the way to it; the temporary directory's
    // own name may have one, and on macOS always does (/var is a link to
    // /private/var). Both must exist, or each would resolve to nothing.
    const QString expected = dir.filePath("profile/data-backup-1.2.2-1");
    QVERIFY2(QFileInfo(made->path).isDir(), qPrintable(made->path));
    QVERIFY2(QFileInfo(expected).isDir(), qPrintable(expected));
    QCOMPARE(QFileInfo(made->path).canonicalFilePath(), QFileInfo(expected).canonicalFilePath());
    QCOMPARE(entriesOf(dir.filePath("profile/data-backup-1.2.2")), QStringList());
    checkCompleteBackup(QDir(dir.filePath("profile")), dir.filePath("profile/data-backup-1.2.2-1"));
}

// #577: a marked leftover that holds something Acquisition does not put
// there, here a folder beside the marker, is not emptied: nothing in it is
// removed, the copies and the marker included, and the backup fails naming
// what is in the way. With it gone the next start removes the leftover.
void ShellTest::foreignEntryInALeftoverKeepsTheMarker()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QDir app_dir(dir.path());
    writeData(app_dir);
    const QString marker = leaveUnfinishedBackup(dir, app_dir);
    QVERIFY(!marker.isEmpty());
    const QString foreign = app_dir.filePath(QString(kUnfinishedBackup) + "/locked");
    QVERIFY(QDir().mkpath(foreign));
    writeFile(QDir(foreign).filePath("file"), "stays");
    const QStringList left = entriesOf(app_dir.filePath(kUnfinishedBackup));
    const QStringList copies = entriesOf(app_dir.filePath(QString(kUnfinishedBackup) + "/files"));

    const BackupOutcome stopped = BackupDataOnNewVersion(app_dir, "1.2.2", "1.2.3");
    const auto *failed = std::get_if<BackupFailed>(&stopped);
    QVERIFY(failed);
    QVERIFY2(failed->reason.contains(foreign), qPrintable(failed->reason));
    QCOMPARE(entriesOf(app_dir.filePath(kUnfinishedBackup)), left);
    QCOMPARE(entriesOf(app_dir.filePath(QString(kUnfinishedBackup) + "/files")), copies);
    QVERIFY(QFileInfo::exists(marker));
    QCOMPARE(readFile(QDir(foreign).filePath("file")), QByteArray("stays"));
    QCOMPARE(backupDirs(app_dir), QStringList());

    QVERIFY(QDir(foreign).removeRecursively());
    checkBackupMade(app_dir, BackupDataOnNewVersion(app_dir, "1.2.2", "1.2.3"));
}

// #577: the copies of a leftover are files; a folder among them is not
// Acquisition's, and nothing removes a tree: the folder and the file in it
// stay, the marker too, and the backup fails naming the folder.
void ShellTest::folderInALeftoversCopiesIsNotEmptied()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QDir app_dir(dir.path());
    writeData(app_dir);
    const QString marker = leaveUnfinishedBackup(dir, app_dir);
    QVERIFY(!marker.isEmpty());
    const QString sub = app_dir.filePath(QString(kUnfinishedBackup) + "/files/sub");
    QVERIFY(QDir().mkpath(sub));
    writeFile(QDir(sub).filePath("file"), "stays");
    const QString files = app_dir.filePath(QString(kUnfinishedBackup) + "/files");
    const QStringList copies = entriesOf(files);

    const BackupOutcome outcome = BackupDataOnNewVersion(app_dir, "1.2.2", "1.2.3");
    const auto *failed = std::get_if<BackupFailed>(&outcome);
    QVERIFY(failed);
    QVERIFY2(failed->reason.contains(sub), qPrintable(failed->reason));
    QCOMPARE(entriesOf(files), copies);
    QCOMPARE(readFile(QDir(sub).filePath("file")), QByteArray("stays"));
    QVERIFY(QFileInfo::exists(marker));
    QCOMPARE(backupDirs(app_dir), QStringList());
}

// #577: a link among a leftover's copies is removed as itself; the folder
// it leads to, outside, keeps its file. A Windows junction cannot be made
// portably here: what holds it is that nothing removes a tree.
void ShellTest::linkInALeftoversCopiesIsRemovedAsItself()
{
#ifdef Q_OS_WIN
    QSKIP("a link to a folder needs a privilege on Windows");
#endif
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QDir app_dir(dir.path());
    writeData(app_dir);
    QVERIFY(!leaveUnfinishedBackup(dir, app_dir).isEmpty());
    const QString outside = dir.filePath("outside");
    QVERIFY(QDir().mkpath(outside));
    writeFile(QDir(outside).filePath("keep"), "kept");
    const QString link = app_dir.filePath(QString(kUnfinishedBackup) + "/files/link");
    QVERIFY(QFile::link(outside, link));

    checkBackupMade(app_dir, BackupDataOnNewVersion(app_dir, "1.2.2", "1.2.3"));
    QVERIFY(!QFileInfo(link).isSymLink());
    QCOMPARE(readFile(QDir(outside).filePath("keep")), QByteArray("kept"));
}

// #577: a leftover that cannot be listed, here one that may be searched and
// written but not read, cannot be known to hold only what Acquisition puts
// there. The removal stops before the marker, and the backup fails; with
// the folder readable again the next start removes it.
void ShellTest::unlistableLeftoverKeepsTheMarker()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QDir app_dir(dir.path());
    writeData(app_dir);
    const QString marker = leaveUnfinishedBackup(dir, app_dir);
    QVERIFY(!marker.isEmpty());
    const QString staging = app_dir.filePath(kUnfinishedBackup);
    const auto permissions = QFile::permissions(staging);
    QVERIFY(QFile::setPermissions(staging, QFile::WriteOwner | QFile::ExeOwner));
    auto restore = qScopeGuard([&] { QFile::setPermissions(staging, permissions); });
    if (!QDir(staging).entryList(QDir::AllEntries | QDir::Hidden).isEmpty()) {
        QSKIP("the folder can be listed without permission here (Windows, or running as root)");
    }

    const BackupOutcome stopped = BackupDataOnNewVersion(app_dir, "1.2.2", "1.2.3");
    const auto *failed = std::get_if<BackupFailed>(&stopped);
    QVERIFY(failed);
    QVERIFY2(failed->reason.contains(staging), qPrintable(failed->reason));
    QVERIFY(QFileInfo::exists(marker));
    QCOMPARE(backupDirs(app_dir), QStringList());

    restore.dismiss();
    QVERIFY(QFile::setPermissions(staging, permissions));
    checkBackupMade(app_dir, BackupDataOnNewVersion(app_dir, "1.2.2", "1.2.3"));
}

// #577: a data folder that cannot be looked up, here a link into a folder
// that may not be searched, is not one that is missing: the backup fails.
void ShellTest::dataThatCannotBeLookedUpFailsTheBackup()
{
#ifdef Q_OS_WIN
    QSKIP("a link to a folder needs a privilege on Windows");
#endif
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QDir app_dir(dir.path());
    const QString closed = dir.filePath("closed");
    QVERIFY(QDir().mkpath(closed + "/data"));
    writeFile(closed + "/data/userstore-TestAccount.db", "rows");
    QVERIFY(QFile::link(closed + "/data", app_dir.filePath("data")));
    const auto permissions = QFile::permissions(closed);
    QVERIFY(QFile::setPermissions(closed, QFile::ReadOwner | QFile::WriteOwner));
    const auto restore = qScopeGuard([&] { QFile::setPermissions(closed, permissions); });
    if (QFileInfo::exists(app_dir.filePath("data"))) {
        QSKIP("the folder can be searched without permission here (running as root?)");
    }

    const BackupOutcome outcome = BackupDataOnNewVersion(app_dir, "1.2.2", "1.2.3");
    const auto *failed = std::get_if<BackupFailed>(&outcome);
    QVERIFY(failed);
    QVERIFY2(failed->reason.contains(app_dir.filePath("data")), qPrintable(failed->reason));
    QCOMPARE(backupDirs(app_dir), QStringList());
}

// #577: a leftover some of whose files are gone, as a removal that ended
// partway leaves it, still holds the marker, and is replaced.
void ShellTest::unfinishedBackupRemovedInPartIsReplaced()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QDir app_dir(dir.path());
    writeData(app_dir);
    QVERIFY(!leaveUnfinishedBackup(dir, app_dir).isEmpty());
    QDirIterator it(app_dir.filePath(kUnfinishedBackup),
                    {"userstore-TestAccount.db"},
                    QDir::Files,
                    QDirIterator::Subdirectories);
    QVERIFY(it.hasNext());
    QVERIFY(QFile::remove(it.next()));

    checkBackupMade(app_dir, BackupDataOnNewVersion(app_dir, "1.2.2", "1.2.3"));
}

// #577: a file of the marker's name in the data folder, as a restored
// backup that held one brings back, is data like any other: it is backed
// up, and the backup holds no marker of its own beside it.
void ShellTest::fileNamedLikeTheMarkerIsBackedUp()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QDir app_dir(dir.path());
    writeData(app_dir);
    // The marker's name, as Acquisition writes it.
    writeFile(app_dir.filePath("data/.acquisition-unfinished-backup"), "restored");

    const BackupOutcome outcome = BackupDataOnNewVersion(app_dir, "1.2.2", "1.2.3");
    checkBackupMade(app_dir, outcome);
    const auto *made = std::get_if<BackupMade>(&outcome);
    QVERIFY(made);
    QCOMPARE(readFile(QDir(made->path).filePath(".acquisition-unfinished-backup")),
             QByteArray("restored"));
}

// #577: a link that leads nowhere under a backup's name takes that name: the
// backup takes the next, and the link is left as it is.
void ShellTest::linkThatLeadsNowhereTakesABackupName()
{
#ifdef Q_OS_WIN
    QSKIP("a link that leads nowhere needs a privilege on Windows");
#endif
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QDir app_dir(dir.path());
    writeData(app_dir);
    const QString link = app_dir.filePath("data-backup-1.2.2");
    const QString nowhere = app_dir.filePath("nowhere");
    QVERIFY(QFile::link(nowhere, link));

    const BackupOutcome outcome = BackupDataOnNewVersion(app_dir, "1.2.2", "1.2.3");
    const auto *made = std::get_if<BackupMade>(&outcome);
    QVERIFY(made);
    QCOMPARE(made->path, app_dir.filePath("data-backup-1.2.2-1"));
    checkCompleteBackup(app_dir, made->path);
    QVERIFY(QFileInfo(link).isSymLink());
    QCOMPARE(QFileInfo(link).symLinkTarget(), nowhere);
    QVERIFY(!QFileInfo::exists(nowhere));
}

// #577: a hidden file in the data folder is opened by its name like any
// other, so a complete backup holds it. Nothing is left out for being
// hidden, so the dot-file stands for a hidden file on every system.
void ShellTest::hiddenFileIsBackedUp()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QDir app_dir(dir.path());
    writeData(app_dir);
    const QString hidden = app_dir.filePath("data/.hidden.db");
    writeFile(hidden, "hidden");

    const BackupOutcome outcome = BackupDataOnNewVersion(app_dir, "1.2.2", "1.2.3");
    const auto *made = std::get_if<BackupMade>(&outcome);
    QVERIFY(made);
    QVERIFY(entriesOf(made->path).contains(".hidden.db"));
    checkCompleteBackup(app_dir, made->path);
}

namespace {

    // Sets when the folder `path` was last written: `days_ago` days before a
    // moment fixed at the first call, or after it for a negative count. That
    // is the date a backup was made by: nothing is written into one again.
    void setLastWritten(const QString &path, int days_ago)
    {
        namespace fs = std::filesystem;
        static const fs::file_time_type now = fs::file_time_type::clock::now();
        std::error_code error;
        fs::last_write_time(QFileInfo(path).filesystemFilePath(),
                            now - std::chrono::hours(24 * days_ago),
                            error);
        QVERIFY2(!error, error.message().c_str());
    }

    // A backup as Acquisition leaves one: a folder of files beside 'data',
    // here of one file that holds the folder's name, made `days_ago` days ago.
    void writeBackup(const QDir &app_dir, const QString &name, int days_ago)
    {
        QVERIFY(app_dir.mkpath(name));
        writeFile(app_dir.filePath(name + "/userstore-TestAccount.db"), name.toUtf8());
        setLastWritten(app_dir.filePath(name), days_ago);
    }

    // Whether the backup writeBackup() wrote under `name` is there as written.
    bool holdsBackup(const QDir &app_dir, const QString &name)
    {
        return (entriesOf(app_dir.filePath(name)) == QStringList{"userstore-TestAccount.db"})
               && (readFile(app_dir.filePath(name + "/userstore-TestAccount.db")) == name.toUtf8());
    }

    // What is at `path` and, for a folder, everything under it: what each
    // entry is, and what a file holds or a link names. No link is followed.
    QStringList treeOf(const QString &path)
    {
        QStringList lines;
        const auto describe = [&lines](const QFileInfo &info) {
            if (info.isSymLink()) {
                lines << "link " + info.filePath() + " -> " + info.symLinkTarget();
            } else if (info.isDir()) {
                lines << "folder " + info.filePath();
            } else {
                lines << "file " + info.filePath() + ": " + readFile(info.filePath());
            }
        };
        const QFileInfo top(path);
        describe(top);
        if (top.isDir() && !top.isSymLink()) {
            QDirIterator it(path,
                            QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot,
                            QDirIterator::Subdirectories);
            while (it.hasNext()) {
                describe(it.nextFileInfo());
            }
        }
        lines.sort();
        return lines;
    }

    // The names of the backups of `versions`.
    QStringList backupsOf(const QStringList &versions)
    {
        QStringList names;
        for (const QString &version : versions) {
            names << "data-backup-" + version;
        }
        return names;
    }

} // namespace

// #292: the newest three backups are kept. With four there and a fifth made,
// the two oldest go, and the three that stay are the one just made and the
// two before it, each as it was.
void ShellTest::olderBackupsAreRemovedOnceANewOneIsMade()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QDir app_dir(dir.path());
    writeData(app_dir);
    writeBackup(app_dir, "data-backup-1.1.8", 40);
    writeBackup(app_dir, "data-backup-1.1.9", 30);
    writeBackup(app_dir, "data-backup-1.2.0", 20);
    writeBackup(app_dir, "data-backup-1.2.1", 10);

    const BackupOutcome outcome = BackupDataOnNewVersion(app_dir, "1.2.2", "1.2.3");
    const auto *made = std::get_if<BackupMade>(&outcome);
    QVERIFY(made);
    QCOMPARE(made->path, app_dir.filePath("data-backup-1.2.2"));
    checkCompleteBackup(app_dir, made->path);
    QVERIFY(holdsBackup(app_dir, "data-backup-1.2.0"));
    QVERIFY(holdsBackup(app_dir, "data-backup-1.2.1"));
    // Nothing is left of the two that went, under any name.
    QCOMPARE(entriesOf(app_dir.path()),
             QStringList({"data", "data-backup-1.2.0", "data-backup-1.2.1", "data-backup-1.2.2"}));
}

namespace {

    bool copyNothing(const QString &, const QString &)
    {
        return false;
    }

} // namespace

// #292: backups are removed only once a new one is made, whole. A start of
// the version that last used the data makes none; nor does one with nothing
// to back up, one whose copy fails, or one that finds every name taken. Each
// leaves every backup there.
void ShellTest::noBackupIsRemovedUnlessOneWasMade()
{
    const QStringList old = backupsOf({"1.1.7", "1.1.8", "1.1.9", "1.2.0", "1.2.1"});
    const auto withOldBackups = [&old](const QDir &app_dir) {
        for (qsizetype i = 0; i < old.size(); ++i) {
            writeBackup(app_dir, old[i], 50 - (10 * int(i)));
        }
    };
    const auto checkAllThere = [&old](const QDir &app_dir) {
        for (const QString &name : old) {
            QVERIFY2(holdsBackup(app_dir, name), qPrintable(name));
        }
    };

    {
        // The version is current.
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QDir app_dir(dir.path());
        writeData(app_dir);
        withOldBackups(app_dir);
        QVERIFY(std::holds_alternative<BackupNotNeeded>(
            BackupDataOnNewVersion(app_dir, "1.2.3", "1.2.3")));
        checkAllThere(app_dir);
        QCOMPARE(backupDirs(app_dir), old);
    }
    {
        // There is no data.
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QDir app_dir(dir.path());
        withOldBackups(app_dir);
        QVERIFY(std::holds_alternative<BackupNotNeeded>(
            BackupDataOnNewVersion(app_dir, "1.2.2", "1.2.3")));
        checkAllThere(app_dir);
        QCOMPARE(backupDirs(app_dir), old);
    }
    {
        // The copy fails.
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QDir app_dir(dir.path());
        writeData(app_dir);
        withOldBackups(app_dir);
        QVERIFY(std::holds_alternative<BackupFailed>(
            BackupDataOnNewVersion(app_dir, "1.2.2", "1.2.3", &copyNothing)));
        checkAllThere(app_dir);
        QCOMPARE(backupDirs(app_dir), old);
    }
    {
        // Every name of the backup is taken.
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QDir app_dir(dir.path());
        writeData(app_dir);
        withOldBackups(app_dir);
        writeBackup(app_dir, "data-backup-1.2.2", 5);
        for (int n = 1; n <= 20; ++n) {
            writeBackup(app_dir, QString("data-backup-1.2.2-%1").arg(n), 5);
        }
        QVERIFY(std::holds_alternative<BackupNoFreeName>(
            BackupDataOnNewVersion(app_dir, "1.2.2", "1.2.3")));
        checkAllThere(app_dir);
        QCOMPARE(backupDirs(app_dir).size(), old.size() + 21);
    }
}

// #292: a backup's name is "data-backup-", a version Acquisition gives
// itself, and the number a name already taken adds. Each of these is read as
// one, and goes when three newer are there; the version of this build is one
// of them, or the backup of this version's data would never be removed.
void ShellTest::backupNamesOfEveryShapeAreRead_data()
{
    QTest::addColumn<QString>("name");
    for (const char *version : {"1.2.0",
                                "0.0.0",
                                "1.2.0-dev",
                                "1.2.0-alpha.12",
                                "1.2.0-beta.1",
                                "1.2.0-rc.3",
                                "1.2.0-1",
                                "1.2.0-20",
                                "1.2.0-dev-1",
                                "1.2.0-beta.1-20",
                                APP_VERSION_STRING}) {
        QTest::newRow(version) << QString("data-backup-") + version;
    }
}

void ShellTest::backupNamesOfEveryShapeAreRead()
{
    QFETCH(QString, name);
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QDir app_dir(dir.path());
    writeData(app_dir);
    writeBackup(app_dir, name, 40);
    writeBackup(app_dir, "data-backup-9999.0.0", 30);
    writeBackup(app_dir, "data-backup-9999.0.1", 20);

    QVERIFY(std::holds_alternative<BackupMade>(
        BackupDataOnNewVersion(app_dir, "9999.0.2", "9999.0.3")));
    QCOMPARE(backupDirs(app_dir), backupsOf({"9999.0.0", "9999.0.1", "9999.0.2"}));
}

// #292: one backup is newer than another when it was made later and is not
// of an earlier version. The first backup here is the oldest of four by its
// date; it goes only if the second, made after it, is of its version or a
// later one, in the order Acquisition's versions are released in: a "-dev"
// build, then the alphas, the betas and the release candidates by their
// numbers, then the release.
void ShellTest::backupOfAnEarlierVersionIsNotNewer_data()
{
    QTest::addColumn<QString>("oldest");
    QTest::addColumn<QString>("later");
    QTest::addColumn<bool>("removed");
    const auto row = [](const char *oldest, const char *later, bool removed) {
        QTest::addRow("%s then %s", oldest, later)
            << QString("data-backup-") + oldest << QString("data-backup-") + later << removed;
    };
    row("1.2.0", "1.2.0-1", true);
    row("1.2.0-1", "1.2.0", true);
    row("1.2.0", "1.2.1", true);
    row("1.2.1", "1.2.0", false);
    row("1.9.0", "1.10.0", true);
    row("1.10.0", "1.9.0", false);
    row("1.2.0", "2.0.0", true);
    row("2.0.0", "1.99.99", false);
    row("1.2.0-rc.1", "1.2.0", true);
    row("1.2.0", "1.2.0-rc.1", false);
    row("1.2.0-dev", "1.2.0-alpha.1", true);
    row("1.2.0-beta.1", "1.2.0-dev", false);
    row("1.2.0-alpha.3", "1.2.0-beta.1", true);
    row("1.2.0-beta.1", "1.2.0-alpha.3", false);
    row("1.2.0-beta.2", "1.2.0-beta.10", true);
    row("1.2.0-beta.10", "1.2.0-beta.2", false);
    row("1.2.0-beta.4", "1.2.0-rc.1", true);
    row("1.2.0-rc.1", "1.2.0-beta.4", false);
    row("1.2.0-beta.1", "1.2.0-beta.1-1", true);
}

void ShellTest::backupOfAnEarlierVersionIsNotNewer()
{
    QFETCH(QString, oldest);
    QFETCH(QString, later);
    QFETCH(bool, removed);
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QDir app_dir(dir.path());
    writeData(app_dir);
    writeBackup(app_dir, oldest, 40);
    writeBackup(app_dir, later, 30);
    writeBackup(app_dir, "data-backup-9999.0.1", 20);

    QVERIFY(std::holds_alternative<BackupMade>(
        BackupDataOnNewVersion(app_dir, "9999.0.2", "9999.0.3")));
    QCOMPARE(app_dir.exists(oldest), !removed);
    if (!removed) {
        QVERIFY(holdsBackup(app_dir, oldest));
    }
    QVERIFY(holdsBackup(app_dir, later));
    QVERIFY(holdsBackup(app_dir, "data-backup-9999.0.1"));
    QVERIFY(app_dir.exists("data-backup-9999.0.2"));
}

// #292: a user who went back from 1.5.0, 1.5.1 and 1.5.2 to 1.2.x has a
// backup of each, and now one of 1.2.1, just made. By their dates the newest
// three leave 1.5.0 out; by their versions they leave out the one just made.
// Neither is removed: a backup goes only when three others were made later
// and are of its version or a later one, as is true of 1.2.0 alone.
void ShellTest::downgradeLeavesTheBackupsOfLaterVersions()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QDir app_dir(dir.path());
    writeData(app_dir);
    writeBackup(app_dir, "data-backup-1.2.0", 50);
    writeBackup(app_dir, "data-backup-1.5.0", 40);
    writeBackup(app_dir, "data-backup-1.5.1", 30);
    writeBackup(app_dir, "data-backup-1.5.2", 20);

    QVERIFY(std::holds_alternative<BackupMade>(BackupDataOnNewVersion(app_dir, "1.2.1", "1.2.2")));
    QCOMPARE(backupDirs(app_dir), backupsOf({"1.2.1", "1.5.0", "1.5.1", "1.5.2"}));
}

// #292: a copy of the data directory can give every folder in it the date
// of the copy. Backups of one date are none of them newer than another, so
// only the one just made is newer than any, and all are kept.
void ShellTest::backupsWithOneDateAreAllKept()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QDir app_dir(dir.path());
    writeData(app_dir);
    const QStringList old = backupsOf({"1.1.7", "1.1.8", "1.1.9", "1.2.0", "1.2.1"});
    for (const QString &name : old) {
        writeBackup(app_dir, name, 10);
    }

    QVERIFY(std::holds_alternative<BackupMade>(BackupDataOnNewVersion(app_dir, "1.2.2", "1.2.3")));
    QCOMPARE(backupDirs(app_dir), old + backupsOf({"1.2.2"}));
}

// #292: the backup just made is the newest because it was just made, not by
// its date: with a clock that was set back it is older by date than every
// other, and it stays. Here it is the second backup of its version, so its
// name carries a number.
void ShellTest::backupJustMadeIsKeptWhateverItsDate()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QDir app_dir(dir.path());
    writeData(app_dir);
    writeBackup(app_dir, "data-backup-1.1.9", -10);
    writeBackup(app_dir, "data-backup-1.2.0", -20);
    writeBackup(app_dir, "data-backup-1.2.1", -30);
    writeBackup(app_dir, "data-backup-1.2.2", -40);

    const BackupOutcome outcome = BackupDataOnNewVersion(app_dir, "1.2.2", "1.2.3");
    const auto *made = std::get_if<BackupMade>(&outcome);
    QVERIFY(made);
    QCOMPARE(made->path, app_dir.filePath("data-backup-1.2.2-1"));
    QCOMPARE(backupDirs(app_dir), backupsOf({"1.2.1", "1.2.2", "1.2.2-1"}));
    checkCompleteBackup(app_dir, made->path);
}

// #292: "UNKNOWN-VERSION" names the backup of data whose version was not
// recorded. Such a backup cannot be placed among the others: it is not
// removed, old as it is, and the one just made does not count as newer than
// any, so three stay beside the two.
void ShellTest::backupOfAnUnknownVersionIsLeftAlone()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QDir app_dir(dir.path());
    writeData(app_dir);
    writeBackup(app_dir, "data-backup-UNKNOWN-VERSION", 90);
    writeBackup(app_dir, "data-backup-1.1.8", 40);
    writeBackup(app_dir, "data-backup-1.1.9", 30);
    writeBackup(app_dir, "data-backup-1.2.0", 20);
    writeBackup(app_dir, "data-backup-1.2.1", 10);

    const BackupOutcome outcome = BackupDataOnNewVersion(app_dir, "UNKNOWN-VERSION", "1.2.3");
    const auto *made = std::get_if<BackupMade>(&outcome);
    QVERIFY(made);
    QCOMPARE(made->path, app_dir.filePath("data-backup-UNKNOWN-VERSION-1"));
    QCOMPARE(backupDirs(app_dir),
             backupsOf({"1.1.9", "1.2.0", "1.2.1", "UNKNOWN-VERSION", "UNKNOWN-VERSION-1"}));
    QVERIFY(holdsBackup(app_dir, "data-backup-UNKNOWN-VERSION"));
}

// #292: only what Acquisition made is removed. Each of these is older than
// three backups of later versions, and is not a backup of Acquisition's: a
// folder whose name is not exactly one Acquisition gives, a user's own copy
// among them; a file or a link under a backup's name, or under the name of
// a backup on its way out; a folder under either that holds a folder, or
// under a backup's name that holds nothing. All stay as they are, and so
// does what the links lead to; the one old backup among them goes.
void ShellTest::lookAlikesOfABackupAreLeftAlone()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QVERIFY(QDir(dir.path()).mkpath("profile"));
    const QDir app_dir(dir.filePath("profile"));
    writeData(app_dir);

    QStringList alike;
    for (const char *name : {"data-backup-mine",
                             "data-backup-",
                             "data-backup-1.1.0-keep",
                             "data-backup-1.1.0 - Copy",
                             "data-backup-1.1.0.old",
                             "data-backup-1.1",
                             "data-backup-1.1.0.0",
                             "data-backup-01.1.0",
                             "data-backup-v1.1.0",
                             "data-backup-1.1.0-beta",
                             "data-backup-1.1.0-beta.01",
                             "data-backup-1.1.0-beta.1.2",
                             "data-backup-1.1.0-alpha-trace.4",
                             "data-backup-1.1.0-dev.1",
                             "data-backup-1.1.0-0",
                             "data-backup-1.1.0-01",
                             "data-backup-1.1.0-21",
                             "data-backup-1.1.0-1-1",
                             "data-backup-1.1.0+build",
                             "data-backup-UNKNOWN-VERSION",
                             "data-backup.unfinished.old",
                             "data-backup.removed-mine",
                             "data-backup.removed-",
                             "data-backup.removed-1.1.0-keep",
                             "data-backup.removed.1.1.0",
                             "data-backup.removed-UNKNOWN-VERSION",
                             "data-backup.1.1.0",
                             "my-data-backup-1.1.0",
                             "backup-1.1.0"}) {
        writeBackup(app_dir, name, 60);
        alike << name;
    }
#ifndef Q_OS_WIN
    // No name ends in a line break on Windows.
    writeBackup(app_dir, "data-backup-1.1.0\n", 60);
    alike << "data-backup-1.1.0\n";
#endif

    // Under the name of a backup, and under that of one on its way out.
    const QString outside = dir.filePath("outside");
    QVERIFY(QDir().mkpath(outside));
    writeFile(QDir(outside).filePath("userstore-TestAccount.db"), "kept");
    for (const QString &prefix : {QString("data-backup-"), QString("data-backup.removed-")}) {
        writeFile(app_dir.filePath(prefix + "1.1.1"), "a file");
        alike << prefix + "1.1.1";

        QVERIFY(app_dir.mkpath(prefix + "1.1.3/folder"));
        writeFile(app_dir.filePath(prefix + "1.1.3/folder/file"), "inside");
        writeFile(app_dir.filePath(prefix + "1.1.3/userstore-TestAccount.db"), "rows");
        setLastWritten(app_dir.filePath(prefix + "1.1.3"), 60);
        alike << prefix + "1.1.3";
#ifndef Q_OS_WIN
        // A link needs a privilege on Windows.
        QVERIFY(QFile::link(outside, app_dir.filePath(prefix + "1.1.4")));
        QVERIFY(QFile::link(dir.filePath("nowhere"), app_dir.filePath(prefix + "1.1.5")));
        alike << prefix + "1.1.4" << prefix + "1.1.5";
#endif
    }
    QVERIFY(app_dir.mkpath("data-backup-1.1.2"));
    setLastWritten(app_dir.filePath("data-backup-1.1.2"), 60);
    alike << "data-backup-1.1.2";

    writeBackup(app_dir, "data-backup-1.0.0", 90);
    writeBackup(app_dir, "data-backup-9999.0.0", 30);
    writeBackup(app_dir, "data-backup-9999.0.1", 20);

    QStringList before;
    for (const QString &name : alike) {
        before << treeOf(app_dir.filePath(name));
    }
    const QStringList outside_before = treeOf(outside);

    QVERIFY(std::holds_alternative<BackupMade>(
        BackupDataOnNewVersion(app_dir, "9999.0.2", "9999.0.3")));

    QStringList after;
    for (const QString &name : alike) {
        after << treeOf(app_dir.filePath(name));
    }
    QCOMPARE(after, before);
    QCOMPARE(treeOf(outside), outside_before);
    QVERIFY(!app_dir.exists("data-backup-1.0.0"));
    QVERIFY(holdsBackup(app_dir, "data-backup-9999.0.0"));
    QVERIFY(holdsBackup(app_dir, "data-backup-9999.0.1"));
    QVERIFY(app_dir.exists("data-backup-9999.0.2"));
    QVERIFY(!app_dir.exists(kUnfinishedBackup));
}

// #292: Acquisition puts files in a backup, and nothing else. A folder
// under a backup's name that holds a link, to a folder or to a file outside
// it, is not as Acquisition made it: it is left as it is, the link too, and
// nothing is removed through the link.
void ShellTest::linkInAnOldBackupIsNotFollowed()
{
#ifdef Q_OS_WIN
    QSKIP("a link needs a privilege on Windows");
#endif
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QVERIFY(QDir(dir.path()).mkpath("profile"));
    const QDir app_dir(dir.filePath("profile"));
    writeData(app_dir);
    const QString outside = dir.filePath("outside");
    QVERIFY(QDir().mkpath(outside));
    writeFile(QDir(outside).filePath("keep"), "kept");

    writeBackup(app_dir, "data-backup-1.0.0", 90);
    QVERIFY(QFile::link(outside, app_dir.filePath("data-backup-1.0.0/folder")));
    setLastWritten(app_dir.filePath("data-backup-1.0.0"), 90);
    writeBackup(app_dir, "data-backup-1.0.1", 80);
    QVERIFY(QFile::link(QDir(outside).filePath("keep"), app_dir.filePath("data-backup-1.0.1/file")));
    setLastWritten(app_dir.filePath("data-backup-1.0.1"), 80);
    writeBackup(app_dir, "data-backup-1.0.2", 70);
    writeBackup(app_dir, "data-backup-9999.0.0", 30);
    writeBackup(app_dir, "data-backup-9999.0.1", 20);
    const QStringList with_links = treeOf(app_dir.filePath("data-backup-1.0.0"))
                                   + treeOf(app_dir.filePath("data-backup-1.0.1"));
    const QStringList outside_before = treeOf(outside);

    QVERIFY(std::holds_alternative<BackupMade>(
        BackupDataOnNewVersion(app_dir, "9999.0.2", "9999.0.3")));

    QCOMPARE(treeOf(outside), outside_before);
    QCOMPARE(treeOf(app_dir.filePath("data-backup-1.0.0"))
                 + treeOf(app_dir.filePath("data-backup-1.0.1")),
             with_links);
    // The old backup beside them, which holds files alone, is removed.
    QVERIFY(!app_dir.exists("data-backup-1.0.2"));
}

// #292: an older backup leaves its name before any of it is removed: it is
// renamed to the name of a backup on its way out. A start that ended then
// leaves it under that name, with the files it had not removed, or with
// none. A start that makes no backup leaves it there; the next backup made
// removes what is left. A link among what is left is removed as itself, and
// what it leads to stays.
void ShellTest::backupLeftHalfRemovedGoesAtTheNextBackup()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QVERIFY(QDir(dir.path()).mkpath("profile"));
    const QDir app_dir(dir.filePath("profile"));
    writeData(app_dir);
    writeBackup(app_dir, "data-backup.removed-1.1.7", 50);
    QVERIFY(app_dir.mkpath("data-backup.removed-1.1.6-beta.1-2"));
    const QString outside = dir.filePath("outside");
    QVERIFY(QDir().mkpath(outside));
    writeFile(QDir(outside).filePath("keep"), "kept");
#ifndef Q_OS_WIN
    // A link needs a privilege on Windows.
    QVERIFY(QFile::link(outside, app_dir.filePath("data-backup.removed-1.1.7/link")));
#endif
    const QStringList left = treeOf(app_dir.filePath("data-backup.removed-1.1.7"))
                             + treeOf(app_dir.filePath("data-backup.removed-1.1.6-beta.1-2"));

    QVERIFY(
        std::holds_alternative<BackupNotNeeded>(BackupDataOnNewVersion(app_dir, "1.2.3", "1.2.3")));
    QCOMPARE(treeOf(app_dir.filePath("data-backup.removed-1.1.7"))
                 + treeOf(app_dir.filePath("data-backup.removed-1.1.6-beta.1-2")),
             left);

    QVERIFY(std::holds_alternative<BackupMade>(BackupDataOnNewVersion(app_dir, "1.2.2", "1.2.3")));
    QCOMPARE(entriesOf(app_dir.path()), QStringList({"data", "data-backup-1.2.2"}));
    QCOMPARE(readFile(QDir(outside).filePath("keep")), QByteArray("kept"));
}

// #292: the name an older backup would leave under is taken, here by a
// file. The backup stays under its own name, whole, and the log says so;
// the file is left as it is, and the other older backup is removed.
void ShellTest::olderBackupWhoseWayOutIsTakenStays()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QDir app_dir(dir.path());
    writeData(app_dir);
    writeBackup(app_dir, "data-backup-1.1.8", 40);
    writeBackup(app_dir, "data-backup-1.1.9", 30);
    writeBackup(app_dir, "data-backup-1.2.0", 20);
    writeBackup(app_dir, "data-backup-1.2.1", 10);
    writeFile(app_dir.filePath("data-backup.removed-1.1.8"), "in the way");

    LogCapture log(spdlog::level::warn);
    const BackupOutcome outcome = BackupDataOnNewVersion(app_dir, "1.2.2", "1.2.3");
    const QStringList logged = LogCapture::withLevels(log.lines());

    QVERIFY(std::holds_alternative<BackupMade>(outcome));
    QCOMPARE(backupDirs(app_dir), backupsOf({"1.1.8", "1.2.0", "1.2.1", "1.2.2"}));
    QVERIFY(holdsBackup(app_dir, "data-backup-1.1.8"));
    QCOMPARE(readFile(app_dir.filePath("data-backup.removed-1.1.8")), QByteArray("in the way"));
    QVERIFY2(std::ranges::any_of(logged,
                                 [](const QString &line) {
                                     return line.startsWith("[warning]")
                                            && line.contains("data-backup-1.1.8");
                                 }),
             qPrintable(logged.join('\n')));
}

namespace {

    // Run `trigger`, and answer the first modal dialog of type T that it
    // opens with `answer`. Returns whether such a dialog was opened.
    template<typename T>
    bool answerModal(const std::function<void()> &trigger, const std::function<void(T &)> &answer)
    {
        bool answered = false;
        QTimer poll;
        poll.setInterval(10);
        QObject::connect(&poll, &QTimer::timeout, [&] {
            if (auto *modal = qobject_cast<T *>(QApplication::activeModalWidget())) {
                poll.stop();
                answered = true;
                answer(*modal);
            }
        });
        poll.start();
        trigger();
        return answered;
    }

    constexpr const char *NEWER_RELEASES
        = R"json([{"tag_name":"v99.0.0","draft":false,"prerelease":false}])json";

    QPushButton *findUpdateButton(MainWindow &window)
    {
        for (auto *button : window.findChildren<QPushButton *>()) {
            if (button->text() == "Update available") {
                return button;
            }
        }
        return nullptr;
    }

    // Answer the most recent update check with the given GitHub releases.
    void answerUpdateCheck(FakeNetworkManager &network, const QByteArray &releases)
    {
        QVERIFY(network.count() > 0);
        auto reply = network.sent(size_t(network.count() - 1)).reply;
        QVERIFY(reply);
        reply->finish({}, 200, QNetworkReply::NoError, releases);
    }

    // Press `button` and answer the update prompt by clicking the button
    // labelled `choice`. Returns the prompt's text, or a null string when no
    // prompt opened.
    QString answerUpdatePrompt(QPushButton &button, const QString &choice)
    {
        QString text;
        answerModal<QMessageBox>([&button] { button.click(); },
                                 [&](QMessageBox &prompt) {
                                     text = prompt.text();
                                     for (auto *option : prompt.buttons()) {
                                         if (option->text().trimmed() == choice) {
                                             option->click();
                                             return;
                                         }
                                     }
                                     prompt.reject();
                                 });
        return text;
    }

} // namespace

void ShellTest::updateButtonOpensUpdatePrompt()
{
    MainWindowFixture fixture;
    FakeNetworkManager network;
    UpdateChecker checker(*fixture.settings, network);
    ConnectUpdateChecker(*fixture.window, checker);

    checker.CheckForUpdates();
    answerUpdateCheck(network, NEWER_RELEASES);
    auto *button = findUpdateButton(*fixture.window);
    QVERIFY(button);
    QVERIFY(!button->isHidden());
    const int checks = network.count();

    const QString prompt = answerUpdatePrompt(*button, "Ignore");
    QVERIFY2(!prompt.isNull(), "clicking 'Update available' opened no prompt");
    QVERIFY(prompt.contains("99.0.0"));
    // The click asks the user; it does not start another check.
    QCOMPARE(network.count(), checks);
    // "Ignore" asks again later, so the button stays.
    QVERIFY(!button->isHidden());
}

void ShellTest::skippedReleaseIsNotOfferedAgain()
{
    MainWindowFixture fixture;
    FakeNetworkManager network;
    UpdateChecker checker(*fixture.settings, network);
    ConnectUpdateChecker(*fixture.window, checker);
    QSignalSpy available(&checker, &UpdateChecker::UpdateAvailable);

    checker.CheckForUpdates();
    answerUpdateCheck(network, NEWER_RELEASES);
    QCOMPARE(available.count(), 1);
    auto *button = findUpdateButton(*fixture.window);
    QVERIFY(button);

    const QString prompt = answerUpdatePrompt(*button, "Ignore, and don't ask again");
    QVERIFY2(!prompt.isNull(), "clicking 'Update available' opened no prompt");
    QCOMPARE(fixture.settings->value("skip_release").toString(), QString("99.0.0"));
    // #284: nothing newer is left to offer, so the button goes.
    QVERIFY(button->isHidden());

    QCOMPARE(available.count(), 2);
    QCOMPARE(available.last().at(0).toBool(), false);

    // The periodic check finds the same release: it is not offered again.
    checker.CheckForUpdates();
    answerUpdateCheck(network, NEWER_RELEASES);
    QCOMPARE(available.count(), 2);
    QVERIFY(button->isHidden());
}

// Before login, Application connects UpdateAvailable straight to the prompt.
// Declining with "don't ask again" reports that nothing is left to offer,
// which must not open a second prompt.
void ShellTest::declinedUpdateBeforeLoginOpensOnePrompt()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QSettings settings(dir.filePath("settings.ini"), QSettings::IniFormat);
    FakeNetworkManager network;
    UpdateChecker checker(settings, network);
    QObject::connect(&checker, &UpdateChecker::UpdateAvailable, &checker, [&checker] {
        AskUserToUpdate(checker);
    });

    // Answer every modal that opens: the first with "don't ask again", any
    // later one by closing it.
    int prompts = 0;
    QTimer poll;
    poll.setInterval(10);
    QObject::connect(&poll, &QTimer::timeout, [&] {
        auto *modal = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
        if (!modal) {
            return;
        }
        if (++prompts == 1) {
            for (auto *option : modal->buttons()) {
                if (option->text().trimmed() == "Ignore, and don't ask again") {
                    option->click();
                    return;
                }
            }
        }
        modal->reject();
    });
    poll.start();
    checker.CheckForUpdates();
    answerUpdateCheck(network, NEWER_RELEASES);
    poll.stop();

    QCOMPARE(prompts, 1);
    QCOMPARE(settings.value("skip_release").toString(), QString("99.0.0"));
}

// The button and the prompt agree on what there is to offer. Running R, the
// user declined release R+1 for good before any prerelease existed; then
// R+1-beta.1 is listed. It is older than the declined release, so it is not
// offered: no button, and before login no prompt at all (it used to open
// "No updates appear to be available").
void ShellTest::prereleaseOfADeclinedReleaseIsNotOffered()
{
    const QVersionNumber running = QVersionNumber::fromString(APP_VERSION_STRING);
    const QString next = QString("%1.%2.%3")
                             .arg(running.majorVersion())
                             .arg(running.minorVersion())
                             .arg(running.microVersion() + 1);
    const QByteArray releases = QString(R"json([
        {"tag_name":"v%1","draft":false,"prerelease":false},
        {"tag_name":"v%1-beta.1","draft":false,"prerelease":true}])json")
                                    .arg(next)
                                    .toUtf8();

    MainWindowFixture fixture;
    // What "Ignore, and don't ask again" stores when no prerelease exists.
    fixture.settings->setValue("skip_release", next);
    fixture.settings->setValue("skip_prerelease", QString::fromStdString(semver::version().str()));
    FakeNetworkManager network;
    UpdateChecker checker(*fixture.settings, network);
    ConnectUpdateChecker(*fixture.window, checker);
    // The connection Application makes before login.
    QObject::connect(&checker, &UpdateChecker::UpdateAvailable, &checker, [&checker] {
        AskUserToUpdate(checker);
    });
    QSignalSpy available(&checker, &UpdateChecker::UpdateAvailable);

    int prompts = 0;
    QTimer poll;
    poll.setInterval(10);
    QObject::connect(&poll, &QTimer::timeout, [&] {
        if (auto *modal = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
            ++prompts;
            modal->reject();
        }
    });
    poll.start();
    checker.CheckForUpdates();
    answerUpdateCheck(network, releases);
    poll.stop();

    QCOMPARE(prompts, 0);
    QCOMPARE(available.count(), 0);
    auto *button = findUpdateButton(*fixture.window);
    QVERIFY(button);
    QVERIFY(button->isHidden());
}

void ShellTest::imageCacheDeletesReplies_data()
{
    QTest::addColumn<bool>("fails");
    QTest::newRow("success") << false;
    QTest::newRow("network error") << true;
}

void ShellTest::imageCacheDeletesReplies()
{
    QFETCH(bool, fails);
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    FakeNetworkManager network;
    ImageCache cache(network, dir.filePath("cache"));

    QByteArray png;
    {
        QImage image(1, 1, QImage::Format_ARGB32);
        image.fill(Qt::red);
        QBuffer buffer(&png);
        QVERIFY(buffer.open(QIODevice::WriteOnly));
        QVERIFY(image.save(&buffer, "PNG"));
    }

    cache.fetch("https://web.poecdn.com/image/Art/2DItems/Rings/Ring1.png");
    QCOMPARE(network.count(), 1);
    QPointer<InFlightReply> reply = network.sent(0).reply;
    QVERIFY(reply);
    if (fails) {
        reply->finish({}, 404, QNetworkReply::ContentNotFoundError);
    } else {
        reply->finish({}, 200, QNetworkReply::NoError, png);
    }
    QTRY_VERIFY_WITH_TIMEOUT(reply.isNull(), 500);
}

void ShellTest::updateCheckerDeletesReplies_data()
{
    QTest::addColumn<bool>("fails");
    QTest::newRow("success") << false;
    QTest::newRow("network error") << true;
}

void ShellTest::updateCheckerDeletesReplies()
{
    QFETCH(bool, fails);
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QSettings settings(dir.filePath("settings.ini"), QSettings::IniFormat);
    FakeNetworkManager network;
    UpdateChecker checker(settings, network);

    checker.CheckForUpdates();
    QCOMPARE(network.count(), 1);
    QPointer<InFlightReply> reply = network.sent(0).reply;
    QVERIFY(reply);
    if (fails) {
        reply->finish({}, 503, QNetworkReply::ServiceUnavailableError);
    } else {
        reply->finish({}, 200, QNetworkReply::NoError, "[]");
    }
    QTRY_VERIFY_WITH_TIMEOUT(reply.isNull(), 500);
}

void ShellTest::networkManagerHasNoDiskCache()
{
    // The old cache lived under AppLocalDataLocation whatever --data-dir
    // said (#232). In test mode that location is Qt's test sandbox, never
    // the user's real data directory.
    QVERIFY(QStandardPaths::isTestModeEnabled());
    const QString location = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    // Qt's test directory: ~/.qttest on Unix and macOS, a "qttest" directory
    // under %APPDATA% on Windows. Refuse to delete anything outside it.
    const QStringList segments = QDir::fromNativeSeparators(location).split('/');
    QVERIFY2(segments.contains(".qttest") || segments.contains("qttest"), qPrintable(location));
    QDir cache_dir(location + "/network_cache");
    QVERIFY(cache_dir.removeRecursively());

    NetworkManager network;
    QVERIFY(!cache_dir.exists());
    QVERIFY(network.cache() == nullptr);
}

// A one-shot HTTP server on loopback that answers every request with the
// same cacheable reply and counts the requests it received.
class CacheableReplyServer : public QTcpServer
{
public:
    int requests = 0;

protected:
    void incomingConnection(qintptr handle) override
    {
        auto *socket = new QTcpSocket(this);
        socket->setSocketDescriptor(handle);
        connect(socket, &QTcpSocket::readyRead, socket, [this, socket]() {
            m_buffer += socket->readAll();
            if (!m_buffer.contains("\r\n\r\n")) {
                return;
            }
            m_buffer.clear();
            ++requests;
            socket->write("HTTP/1.1 200 OK\r\n"
                          "Content-Type: text/plain\r\n"
                          "Cache-Control: public, max-age=3600\r\n"
                          "Last-Modified: Mon, 02 Nov 2026 00:00:00 GMT\r\n"
                          "Content-Length: 5\r\n"
                          "Connection: close\r\n"
                          "\r\n"
                          "hello");
            socket->disconnectFromHost();
        });
        connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
    }

private:
    QByteArray m_buffer;
};

void ShellTest::repeatedGetIsNotServedFromCache()
{
    CacheableReplyServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    const QUrl url(QString("http://127.0.0.1:%1/cacheable").arg(server.serverPort()));

    NetworkManager network;
    for (int i = 0; i < 2; ++i) {
        QNetworkReply *reply = network.get(QNetworkRequest(url));
        QSignalSpy finished(reply, &QNetworkReply::finished);
        QVERIFY(finished.wait(5000));
        QCOMPARE(reply->error(), QNetworkReply::NoError);
        QCOMPARE(reply->readAll(), QByteArray("hello"));
        QVERIFY(!reply->attribute(QNetworkRequest::SourceIsFromCacheAttribute).toBool());
        reply->deleteLater();
    }
    QCOMPARE(server.requests, 2);
}

void ShellTest::legacyNetworkCacheIsRemoved()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QDir data_dir(dir.path());
    QVERIFY(data_dir.mkpath("network_cache/data9/0"));
    QVERIFY(data_dir.mkpath("cache"));
    for (const QString name : {"network_cache/data9/0/entry.d", "cache/icon.png", "settings.ini"}) {
        QFile file(data_dir.filePath(name));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("x");
    }

    NetworkManager::removeLegacyDiskCache(data_dir);
    QVERIFY(!data_dir.exists("network_cache"));
    QVERIFY(data_dir.exists("cache/icon.png"));
    QVERIFY(data_dir.exists("settings.ini"));

    // Idempotent: nothing to remove is not an error.
    NetworkManager::removeLegacyDiskCache(data_dir);
    QVERIFY(!data_dir.exists("network_cache"));
}

// Receives the URLs QDesktopServices would open, so an OAuth grant() in a
// test never starts a browser.
class UrlCatcher : public QObject
{
    Q_OBJECT

public:
    explicit UrlCatcher(const QString &scheme)
        : m_scheme(scheme)
    {
        QDesktopServices::setUrlHandler(m_scheme, this, "open");
    }
    ~UrlCatcher() override { QDesktopServices::unsetUrlHandler(m_scheme); }

    QList<QUrl> urls;

public slots:
    void open(const QUrl &url) { urls.append(url); }

private:
    QString m_scheme;
};

// The address the OAuth callback server is bound to, or a null address
// when it is not listening.
static QHostAddress callbackAddress(const OAuthManager &oauth)
{
    const auto *handler = oauth.findChild<QOAuthHttpServerReplyHandler *>();
    if (!handler || !handler->isListening()) {
        return {};
    }
    const auto servers = handler->findChildren<QTcpServer *>();
    for (const QTcpServer *server : servers) {
        if (server->isListening()) {
            return server->serverAddress();
        }
    }
    return {};
}

void ShellTest::legacyNetworkCacheLinkIsNotFollowed()
{
    // A network_cache that is a link to a directory elsewhere: the clean-up
    // must not delete what the link points at.
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QDir root(dir.path());
    QVERIFY(root.mkpath("elsewhere"));
    QVERIFY(root.mkpath("data"));
    {
        QFile keep(root.filePath("elsewhere/keep.txt"));
        QVERIFY(keep.open(QIODevice::WriteOnly));
        keep.write("x");
    }
    const QString link = root.filePath("data/network_cache");
    if (!QFile::link(root.filePath("elsewhere"), link) || !QFileInfo(link).isSymbolicLink()) {
        QSKIP("symbolic links to directories cannot be created here");
    }

    NetworkManager::removeLegacyDiskCache(QDir(root.filePath("data")));
    QVERIFY(root.exists("elsewhere/keep.txt"));
    QVERIFY(!QFileInfo(link).isSymbolicLink());
    QVERIFY(!QFileInfo::exists(link));
}

void ShellTest::loginListensOnLoopbackAfterClose()
{
    UrlCatcher browser("https");
    LoginDialogServices services;
    QVERIFY(services.dir.isValid());
    auto *handler = services.oauth.findChild<QOAuthHttpServerReplyHandler *>();
    QVERIFY(handler);

    // As constructed, nothing listens: only a browser login that waits does.
    QVERIFY(!handler->isListening());

    // A login listens on loopback, not on every interface; and again after
    // the listener was closed.
    QVERIFY(services.oauth.initLogin());
    QVERIFY(callbackAddress(services.oauth).isLoopback());
    services.oauth.endLogin();
    QVERIFY(!handler->isListening());
    QVERIFY(services.oauth.initLogin());
    const QHostAddress address = callbackAddress(services.oauth);
    QVERIFY2(address.isLoopback(), qPrintable(address.toString()));
    QCOMPARE(browser.urls.size(), 2);
}

void ShellTest::everyLoginRedirectsToTheListenerItBinds()
{
    // Each login binds IPv4 loopback itself, and the authorization url sent
    // to the browser names the port that listener has.
    UrlCatcher browser("https");
    LoginDialogServices services;
    QVERIFY(services.dir.isValid());
    auto *handler = services.oauth.findChild<QOAuthHttpServerReplyHandler *>();
    QVERIFY(handler);

    for (int login = 1; login <= 2; ++login) {
        QVERIFY(services.oauth.initLogin());
        QCOMPARE(callbackAddress(services.oauth), QHostAddress(QHostAddress::LocalHost));
        QCOMPARE(browser.urls.size(), login);
        const QUrl redirect(
            QUrlQuery(browser.urls.last()).queryItemValue("redirect_uri", QUrl::FullyDecoded));
        QCOMPARE(redirect.host(), QString("127.0.0.1"));
        QCOMPARE(redirect.port(), int(handler->port()));
    }
}

void ShellTest::startupRefreshClosesTheListener()
{
    // A stored token is refreshed when OAuthManager is constructed. Nothing
    // listens for a redirect then, nor once the refresh is granted: the
    // listener is open only while a browser login waits, and the login
    // dialog's "Re-authenticate" opens it in initLogin().
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    FakeNetworkManager network;
    SqliteDataStore datastore(dir.filePath("data/global.db"));
    datastore.Set(DataStore::ReplaceOnly::OAuthToken,
                  R"({"username":"TestAccount","refresh_token":"old-refresh"})");
    OAuthManager oauth(network, datastore);
    QSignalSpy granted(&oauth, &OAuthManager::grantAccess);
    QVERIFY(callbackAddress(oauth).isNull());

    QTRY_COMPARE_WITH_TIMEOUT(network.count(), 1, 1000);
    QVERIFY(network.sent(0).request.url().path().endsWith("/oauth/token"));
    QPointer<InFlightReply> reply = network.sent(0).reply;
    QVERIFY(reply);
    reply->finish({{"Content-Type", "application/json"}},
                  200,
                  QNetworkReply::NoError,
                  R"({"access_token":"new-access","expires_in":36000,"token_type":"bearer",)"
                  R"("scope":"account:leagues account:stashes account:characters",)"
                  R"("username":"TestAccount","sub":"id","refresh_token":"new-refresh"})");

    QTRY_COMPARE_WITH_TIMEOUT(granted.count(), 1, 1000);
    QVERIFY(callbackAddress(oauth).isNull());
}

// The update prompt as the user sees it, and what its other two answers do:
// "Go to Github" opens the downloads page, and "Ignore", like it, forgets a
// release declined for good earlier. Either way the button stays.
void ShellTest::updatePromptAnswersAreApplied()
{
    MainWindowFixture fixture;
    // An older release, declined for good earlier.
    fixture.settings->setValue("skip_release", "98.0.0");
    fixture.settings->setValue("skip_prerelease", "98.0.0");
    FakeNetworkManager network;
    UpdateChecker checker(*fixture.settings, network);
    ConnectUpdateChecker(*fixture.window, checker);
    UrlCatcher browser("https");

    checker.CheckForUpdates();
    answerUpdateCheck(network,
                      R"json([{"tag_name":"v99.0.0","draft":false,"prerelease":false},
                              {"tag_name":"v100.0.0-beta.1","draft":false,"prerelease":true}])json");
    auto *button = findUpdateButton(*fixture.window);
    QVERIFY(button);
    QVERIFY(!button->isHidden());

    QString text;
    QString default_button;
    QStringList options;
    const bool prompted
        = answerModal<QMessageBox>([&] { button->click(); },
                                   [&](QMessageBox &prompt) {
                                       text = prompt.text();
                                       default_button = prompt.defaultButton()->text();
                                       for (auto *option : prompt.buttons()) {
                                           options << option->text();
                                       }
                                       for (auto *option : prompt.buttons()) {
                                           if (option->text().trimmed() == "Go to Github") {
                                               option->click();
                                               return;
                                           }
                                       }
                                       prompt.reject();
                                   });
    QVERIFY(prompted);
    QCOMPARE(text,
             QString("A newer release is available:\n   99.0.0\n\n"
                     "A newer prerelease is available:\n   100.0.0-beta.1"));
    options.sort();
    QCOMPARE(options,
             (QStringList{"  Go to Github  ", "  Ignore  ", "  Ignore, and don't ask again  "}));
    QCOMPARE(default_button, QString("  Ignore, and don't ask again  "));
    QCOMPARE(browser.urls,
             QList<QUrl>{QUrl("https://github.com/smallcatlabs/acquisition-qt/releases")});
    QCOMPARE(fixture.settings->value("skip_release").toString(), QString());
    QCOMPARE(fixture.settings->value("skip_prerelease").toString(), QString());
    QVERIFY(!button->isHidden());

    // "Ignore" forgets a declined release too, and opens nothing.
    fixture.settings->setValue("skip_release", "98.0.0");
    fixture.settings->setValue("skip_prerelease", "98.0.0");
    QVERIFY(!answerUpdatePrompt(*button, "Ignore").isNull());
    QCOMPARE(fixture.settings->value("skip_release").toString(), QString());
    QCOMPARE(fixture.settings->value("skip_prerelease").toString(), QString());
    QCOMPARE(browser.urls.size(), 1);
    QVERIFY(!button->isHidden());
}

void ShellTest::msvcCheckPassesWithoutLibraries()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    bool result = false;
    const bool prompted = answerModal<QMessageBox>(
        [&] { result = checkApplicationDirectory(QDir(dir.path()), {"msvcp140.dll"}); },
        [](QMessageBox &box) { box.reject(); });
    QVERIFY(!prompted);
    QVERIFY(result);
}

void ShellTest::msvcCheckAnswer_data()
{
    QTest::addColumn<QString>("choice");
    QTest::addColumn<bool>("continues");
    QTest::addColumn<bool>("opensFolder");
    QTest::newRow("ignore") << "Ignore and continue" << true << false;
    QTest::newRow("quit") << "Quit" << false << false;
    QTest::newRow("open folder") << "Open folder and quit" << false << true;
}

void ShellTest::msvcCheckAnswer()
{
    // An app-local runtime DLL beside the executable: the user's choice
    // decides, and quitting is a clean exit, not an abort.
    QFETCH(QString, choice);
    QFETCH(bool, continues);
    QFETCH(bool, opensFolder);
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    {
        QFile dll(dir.filePath("vcruntime140.dll"));
        QVERIFY(dll.open(QIODevice::WriteOnly));
    }
    UrlCatcher folder("file");

    bool result = !continues;
    const bool prompted = answerModal<QMessageBox>(
        [&] {
            result = checkApplicationDirectory(QDir(dir.path()),
                                               {"msvcp140.dll", "vcruntime140.dll"});
        },
        [&](QMessageBox &box) {
            for (auto *button : box.buttons()) {
                if (button->text() == choice) {
                    button->click();
                    return;
                }
            }
            box.reject();
        });
    QVERIFY(prompted);
    QCOMPARE(result, continues);
    QCOMPARE(folder.urls.size(), opensFolder ? 1 : 0);
}

void ShellTest::fatalErrorReportsWithLoggingOff()
{
    // "off" is a selectable log level; the report must not depend on it.
    const auto level = spdlog::get_level();
    spdlog::set_level(spdlog::level::off);
    std::FILE *out = std::tmpfile();
    QVERIFY(out);
    ReportFatalError("invariant broken: test", out);
    spdlog::set_level(level);

    std::fflush(out);
    std::rewind(out);
    char buffer[256] = {};
    const size_t n = std::fread(buffer, 1, sizeof(buffer) - 1, out);
    std::fclose(out);
    QVERIFY2(QByteArray(buffer, qsizetype(n)).contains("invariant broken: test"), buffer);
}

void ShellTest::freshDataDirTakesNoBackup()
{
    // A first run has nothing to back up: opening the global store must not
    // make its own brand-new database look like old data (#292).
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QDir data_dir(dir.path());
    QSettings settings(data_dir.filePath("settings.ini"), QSettings::IniFormat);

    const auto store = OpenGlobalDataStore(data_dir, settings).store;
    QVERIFY(store);
    const QStringList backups = data_dir.entryList({"data-backup-*"}, QDir::AllEntries);
    QVERIFY2(backups.isEmpty(), qPrintable(backups.join(", ")));
    QCOMPARE(store->Get(DataStore::ReplaceOnly::Version), QString(APP_VERSION_STRING));
}

void ShellTest::legacyStoreVersionNamesTheBackup()
{
    // The version in the global store names the backup.
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QDir data_dir(dir.path());
    const QString global_file = data_dir.filePath("data/" + SqliteDataStore::MakeFilename("", ""));
    SqliteDataStore(global_file).Set(DataStore::ReplaceOnly::Version, "0.9.0");
    QSettings settings(data_dir.filePath("settings.ini"), QSettings::IniFormat);

    const auto store = OpenGlobalDataStore(data_dir, settings).store;
    QVERIFY(store);
    QVERIFY(data_dir.exists("data-backup-0.9.0"));
    QCOMPARE(store->Get(DataStore::ReplaceOnly::Version), QString(APP_VERSION_STRING));
}

void ShellTest::fullBackupSeriesStillRecordsVersion()
{
    // Every backup name for the stored version is taken (#446): no backup can
    // be made, and the version must be recorded all the same, or every later
    // start comes back here.
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QDir data_dir(dir.path());
    QVERIFY(data_dir.mkpath("data"));
    writeFile(data_dir.filePath("data/userstore-TestAccount.db"), "rows");
    QVERIFY(data_dir.mkpath("data-backup-UNKNOWN-VERSION"));
    for (int n = 1; n <= 20; ++n) {
        QVERIFY(data_dir.mkpath(QString("data-backup-UNKNOWN-VERSION-%1").arg(n)));
    }
    QSettings settings(data_dir.filePath("settings.ini"), QSettings::IniFormat);

    {
        const GlobalDataStore opened = OpenGlobalDataStore(data_dir, settings);
        QVERIFY(opened.store);
        QCOMPARE(opened.store->Get(DataStore::ReplaceOnly::Version), QString(APP_VERSION_STRING));
        // The application goes on, and a login is accepted.
        QVERIFY(!opened.refusal);
    }
    QCOMPARE(backupDirs(data_dir).size(), 21);

    // With a name free again, a start that still saw an unknown version would
    // fill it.
    QVERIFY(QDir(data_dir.filePath("data-backup-UNKNOWN-VERSION-20")).removeRecursively());
    const auto store = OpenGlobalDataStore(data_dir, settings).store;
    QVERIFY(store);
    QVERIFY(!data_dir.exists("data-backup-UNKNOWN-VERSION-20"));
}

void ShellTest::clearedSettingsTakeNoBackup()
{
    // The version is kept with the data it describes: losing settings.ini
    // does not make the data look like it came from an unknown version (#446).
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QDir data_dir(dir.path());
    QSettings settings(data_dir.filePath("settings.ini"), QSettings::IniFormat);

    {
        const auto store = OpenGlobalDataStore(data_dir, settings).store;
        QVERIFY(store);
    }
    writeFile(data_dir.filePath("data/userstore-TestAccount.db"), "rows");
    settings.clear();

    const auto store = OpenGlobalDataStore(data_dir, settings).store;
    QVERIFY(store);
    QCOMPARE(backupDirs(data_dir), QStringList());
}

void ShellTest::settingsVersionMovesIntoTheStore()
{
    // v0.16 to v0.18 recorded the version in settings.ini. It still names the
    // backup of an upgrade from one of them, and then moves into the store.
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QDir data_dir(dir.path());
    const QString global_file = data_dir.filePath("data/" + SqliteDataStore::MakeFilename("", ""));
    // Left in the store by a version older still; the setting is the later word.
    SqliteDataStore(global_file).Set(DataStore::ReplaceOnly::Version, "0.9.0");
    QSettings settings(data_dir.filePath("settings.ini"), QSettings::IniFormat);
    settings.setValue("version", "0.0.1-old");

    const auto store = OpenGlobalDataStore(data_dir, settings).store;
    QVERIFY(store);
    QCOMPARE(backupDirs(data_dir), QStringList{"data-backup-0.0.1-old"});
    QVERIFY(!settings.contains("version"));
    QCOMPARE(store->Get(DataStore::ReplaceOnly::Version), QString(APP_VERSION_STRING));
}

// #577: a backup that cannot be made leaves the version as it was, the
// setting of an earlier version too, so the next start tries again; until
// one is made every login is refused, and the refusal names the folder. With
// the obstacle gone the next start makes the backup and records the version.
void ShellTest::failedBackupRecordsNoVersionAndRefuses()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QDir data_dir(dir.path());
    const QString global_file = data_dir.filePath("data/" + SqliteDataStore::MakeFilename("", ""));
    SqliteDataStore(global_file).Set(DataStore::ReplaceOnly::Version, "0.9.0");
    writeFile(data_dir.filePath("data/userstore-TestAccount.db"), "rows");
    QSettings settings(data_dir.filePath("settings.ini"), QSettings::IniFormat);
    settings.setValue("version", "0.0.1-old");
    // A file where the backup is copied into.
    writeFile(data_dir.filePath(kUnfinishedBackup), "in the way");

    {
        const GlobalDataStore opened = OpenGlobalDataStore(data_dir, settings);
        QVERIFY(opened.store);
        QVERIFY(opened.refusal);
        QVERIFY2(opened.refusal->contains(QDir::toNativeSeparators(data_dir.absolutePath())),
                 qPrintable(*opened.refusal));
        QCOMPARE(opened.store->Get(DataStore::ReplaceOnly::Version), QString("0.9.0"));
        QCOMPARE(settings.value("version").toString(), QString("0.0.1-old"));
        QCOMPARE(backupDirs(data_dir), QStringList());
    }

    QVERIFY(QFile::remove(data_dir.filePath(kUnfinishedBackup)));
    const GlobalDataStore opened = OpenGlobalDataStore(data_dir, settings);
    QVERIFY(opened.store);
    QVERIFY(!opened.refusal);
    QCOMPARE(backupDirs(data_dir), QStringList{"data-backup-0.0.1-old"});
    QVERIFY(!settings.contains("version"));
    QCOMPARE(opened.store->Get(DataStore::ReplaceOnly::Version), QString(APP_VERSION_STRING));
}

// #292: an old backup whose files cannot be removed, here because its folder
// may not be written to, has left its name and is whole under the name of a
// backup on its way out; the log names both. It stops nothing: the backup
// made stays made, the version is recorded, and a login is accepted. With
// the folder writable again, the next backup made removes it.
void ShellTest::oldBackupThatCannotBeRemovedStopsNothing()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QDir data_dir(dir.path());
    const QString global_file = data_dir.filePath("data/" + SqliteDataStore::MakeFilename("", ""));
    SqliteDataStore(global_file).Set(DataStore::ReplaceOnly::Version, "0.9.3");
    writeFile(data_dir.filePath("data/userstore-TestAccount.db"), "rows");
    QSettings settings(data_dir.filePath("settings.ini"), QSettings::IniFormat);
    writeBackup(data_dir, "data-backup-0.9.0", 40);
    writeBackup(data_dir, "data-backup-0.9.1", 30);
    writeBackup(data_dir, "data-backup-0.9.2", 20);
    const QString stuck = data_dir.filePath("data-backup-0.9.0");
    const QString left = data_dir.filePath("data-backup.removed-0.9.0");
    const auto permissions = QFile::permissions(stuck);
    QVERIFY(QFile::setPermissions(stuck, QFile::ReadOwner | QFile::ExeOwner));
    const auto restore = qScopeGuard([&] {
        QFile::setPermissions(stuck, permissions);
        QFile::setPermissions(left, permissions);
    });
    QFile probe(QDir(stuck).filePath("probe"));
    if (probe.open(QIODevice::WriteOnly)) {
        probe.close();
        QVERIFY(probe.remove());
        QSKIP("the folder can be written to without permission here (Windows, or running as "
              "root)");
    }

    {
        LogCapture log(spdlog::level::warn);
        const GlobalDataStore opened = OpenGlobalDataStore(data_dir, settings);
        const QStringList logged = LogCapture::withLevels(log.lines());

        QVERIFY(opened.store);
        QVERIFY(!opened.refusal);
        QCOMPARE(opened.store->Get(DataStore::ReplaceOnly::Version), QString(APP_VERSION_STRING));
        QCOMPARE(backupDirs(data_dir), backupsOf({"0.9.1", "0.9.2", "0.9.3"}));
        QCOMPARE(entriesOf(left), QStringList{"userstore-TestAccount.db"});
        QCOMPARE(readFile(QDir(left).filePath("userstore-TestAccount.db")),
                 QByteArray("data-backup-0.9.0"));
        QVERIFY2(std::ranges::any_of(logged,
                                     [](const QString &line) {
                                         return line.startsWith("[warning]")
                                                && line.contains("data-backup-0.9.0")
                                                && line.contains("data-backup.removed-0.9.0");
                                     }),
                 qPrintable(logged.join('\n')));
    }

    QVERIFY(QFile::setPermissions(left, permissions));
    QVERIFY(std::holds_alternative<BackupMade>(BackupDataOnNewVersion(data_dir, "0.9.4", "0.9.5")));
    QVERIFY(!QFileInfo::exists(left));
    QCOMPARE(backupDirs(data_dir), backupsOf({"0.9.2", "0.9.3", "0.9.4"}));
}

void ShellTest::imageCacheSignalsFailedFetch()
{
    // The item panel waits for imageReady to replace "Loading..."; a failed
    // fetch must say it is done too.
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    FakeNetworkManager network;
    ImageCache cache(network, dir.filePath("cache"));
    QSignalSpy ready(&cache, &ImageCache::imageReady);

    const QString url = "https://web.poecdn.com/image/Art/2DItems/Rings/Ring1.png";
    cache.fetch(url);
    QCOMPARE(network.count(), 1);
    network.sent(0).reply->finish({}, 404, QNetworkReply::ContentNotFoundError);

    QCOMPARE(ready.count(), 1);
    QCOMPARE(ready.at(0).at(0).toString(), url);
    QVERIFY(!cache.contains(url));
    QVERIFY(cache.load(url).isNull());
}

// A reply whose url() is not the one requested, as after a redirect.
class RedirectedReply : public InFlightReply
{
public:
    RedirectedReply(const QNetworkRequest &request, const QUrl &final_url, QObject *parent)
        : InFlightReply(request, parent)
    {
        setUrl(final_url);
    }
};

class RedirectingNetworkManager : public NetworkManager
{
public:
    QList<QPointer<InFlightReply>> replies;

protected:
    QNetworkReply *createRequest(QNetworkAccessManager::Operation,
                                 const QNetworkRequest &request,
                                 QIODevice *) override
    {
        auto *reply = new RedirectedReply(request,
                                          QUrl("https://web.poecdn.com/redirected/Ring1.png"),
                                          this);
        replies.append(reply);
        return reply;
    }
};

void ShellTest::imageCacheKeysOnRequestedUrl()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    RedirectingNetworkManager network;
    ImageCache cache(network, dir.filePath("cache"));
    QSignalSpy ready(&cache, &ImageCache::imageReady);

    QByteArray png;
    {
        QImage image(1, 1, QImage::Format_ARGB32);
        image.fill(Qt::red);
        QBuffer buffer(&png);
        QVERIFY(buffer.open(QIODevice::WriteOnly));
        QVERIFY(image.save(&buffer, "PNG"));
    }

    const QString url = "https://web.poecdn.com/image/Art/2DItems/Rings/Ring1.png";
    cache.fetch(url);
    QCOMPARE(network.replies.size(), 1);
    QVERIFY(network.replies.at(0)->url() != QUrl(url));
    network.replies.at(0)->finish({}, 200, QNetworkReply::NoError, png);

    QCOMPARE(ready.count(), 1);
    QCOMPARE(ready.at(0).at(0).toString(), url);
    QVERIFY(cache.contains(url));
    QVERIFY(!cache.load(url).isNull());
}

void ShellTest::imageCacheKeepsNoFileForUndecodableBody()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    FakeNetworkManager network;
    ImageCache cache(network, dir.filePath("cache"));
    QSignalSpy ready(&cache, &ImageCache::imageReady);

    const QString url = "https://web.poecdn.com/image/Art/2DItems/Rings/Ring1.png";
    cache.fetch(url);
    QCOMPARE(network.count(), 1);
    network.sent(0).reply->finish({}, 200, QNetworkReply::NoError, "<html>not an image</html>");

    QCOMPARE(ready.count(), 1);
    QVERIFY(!cache.contains(url));
    const QStringList files = QDir(dir.filePath("cache")).entryList(QDir::Files);
    QVERIFY2(files.isEmpty(), qPrintable(files.join(", ")));
}

void ShellTest::dataDirLockRefusesSecondHolder()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QDir data_dir(dir.filePath("fresh")); // not created yet

    auto first = LockDataDirectory(data_dir);
    QVERIFY(first);
    QVERIFY(first->isLocked());
    QVERIFY(LockDataDirectory(data_dir) == nullptr);

    first.reset();
    auto again = LockDataDirectory(data_dir);
    QVERIFY(again);
    QVERIFY(again->isLocked());
}

void ShellTest::dataDirLockTakesOverStaleLock()
{
    // A crashed instance leaves its lock file behind. Build that file from
    // a real lock file's content with the PID of a process that has exited.
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QDir data_dir(dir.path());

    // A process that has exited: this suite, asked only for its help text,
    // which needs no shell or other program on any platform. The application
    // name is the suite's name (testsuite.h).
    QProcess child;
    child.start(QCoreApplication::applicationFilePath(),
                {QCoreApplication::applicationName(), "-help"});
    QVERIFY(child.waitForStarted());
    const qint64 dead_pid = child.processId();
    QVERIFY(child.waitForFinished());
    {
        QLockFile probe(data_dir.filePath("probe.lock"));
        QVERIFY(probe.lock());
        qint64 pid = 0;
        QString host;
        QString app;
        QVERIFY(probe.getLockInfo(&pid, &host, &app));
        QFile file(data_dir.filePath("probe.lock"));
        QVERIFY(file.open(QIODevice::ReadOnly));
        QByteArray content = file.readAll();
        file.close();
        // Control: the same file naming a live process is not stale.
        {
            QFile live(data_dir.filePath("acquisition.lock"));
            QVERIFY(live.open(QIODevice::WriteOnly));
            live.write(content);
        }
        QVERIFY(LockDataDirectory(data_dir) == nullptr);

        // Replace the PID in its own line (the first) only: its digits may
        // also occur in the host name or machine id lines.
        QList<QByteArray> lines = content.split('\n');
        QCOMPARE(lines.at(0), QByteArray::number(pid));
        lines[0] = QByteArray::number(dead_pid);
        content = lines.join('\n');
        QFile stale(data_dir.filePath("acquisition.lock"));
        QVERIFY(stale.open(QIODevice::WriteOnly | QIODevice::Truncate));
        stale.write(content);
    }

    auto lock = LockDataDirectory(data_dir);
    QVERIFY(lock);
    QVERIFY(lock->isLocked());
}

// Writes acquisition.lock as a lock taken on another computer would be:
// a real lock file's content with the host name line replaced.
static bool writeForeignHostLock(const QDir &data_dir)
{
    QLockFile probe(data_dir.filePath("probe.lock"));
    if (!probe.lock()) {
        return false;
    }
    QFile file(data_dir.filePath("probe.lock"));
    if (!file.open(QIODevice::ReadOnly)) {
        return false;
    }
    QList<QByteArray> lines = file.readAll().split('\n');
    if (lines.size() < 3) {
        return false;
    }
    lines[2] = "another-computer.example";
    QFile foreign(data_dir.filePath("acquisition.lock"));
    return foreign.open(QIODevice::WriteOnly) && (foreign.write(lines.join('\n')) > 0);
}

void ShellTest::dataDirLockRefusesForeignHostLock()
{
    // A lock taken on another computer (a shared or synced data directory)
    // cannot be judged stale from here, so it is refused, not taken over.
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QDir data_dir(dir.path());
    QVERIFY(writeForeignHostLock(data_dir));
    QVERIFY(LockDataDirectory(data_dir) == nullptr);

    const QString message = DataDirLockRefusal(data_dir);
    QVERIFY2(message.contains("another-computer.example"), qPrintable(message));
    QVERIFY2(message.contains(QDir::toNativeSeparators(data_dir.filePath("acquisition.lock"))),
             qPrintable(message));
}

void ShellTest::dataDirLockRefusalNamesHolderAndFile()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QDir data_dir(dir.path());
    const auto held = LockDataDirectory(data_dir);
    QVERIFY(held && held->isLocked());

    const QString message = DataDirLockRefusal(data_dir);
    const QString lock_path = QDir::toNativeSeparators(data_dir.filePath("acquisition.lock"));
    QVERIFY2(message.contains(QDir::toNativeSeparators(data_dir.absolutePath())),
             qPrintable(message));
    QVERIFY2(message.contains(lock_path), qPrintable(message));
    QVERIFY2(message.contains(QString::number(QCoreApplication::applicationPid())),
             qPrintable(message));

    // An unreadable lock file: the message still names the file.
    QTemporaryDir other;
    QVERIFY(other.isValid());
    {
        QFile garbage(QDir(other.path()).filePath("acquisition.lock"));
        QVERIFY(garbage.open(QIODevice::WriteOnly));
        garbage.write("not a lock file");
    }
    const QString unknown = DataDirLockRefusal(QDir(other.path()));
    QVERIFY2(unknown.contains(
                 QDir::toNativeSeparators(QDir(other.path()).filePath("acquisition.lock"))),
             qPrintable(unknown));
}

ACQ_TEST_MAIN(ShellTest)
#include "tst_shell.moc"
