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
#include <QStatusBar>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTimer>
#include <QUrlQuery>
#include <QVersionNumber>

#include <algorithm>
#include <chrono>
#include <functional>
#include <future>
#include <memory>
#include <optional>

#include <semver/semver.hpp>
#include <spdlog/logger.h>
#include <spdlog/sinks/callback_sink.h>
#include <spdlog/sinks/dist_sink.h>
#include <spdlog/spdlog.h>

#include "application.h"
#include "appsettings.h"
#include "datastore/globalstore.h"
#include "datastore/userstore.h"
#include "fakenetworkmanager.h"
#include "imagecache.h"
#include "logcapture.h"
#include "mainwindowfixture.h"
#include "scriptednetwork.h"
#include "testsuite.h"
#include "ui/logindialog.h"
#include "ui/mainwindow_bridge.h"
#include "ui/updateprompt.h"
#include "util/checkmsvc.h"
#include "util/databackup.h"
#include "util/datadirlock.h"
#include "util/fatalerror.h"
#include "util/logging.h"
#include "util/networkmanager.h"
#include "util/oauthmanager.h"
#include "util/programstate.h"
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
    void logLevelParsing_data();
    void logLevelParsing();
    void logFileOpensUnderNonAnsiDirectory();
    void qtWarningsGoToTheLogFileOnly();
    void qtWarningDoesNotWaitForTheLoggerRegistry();
    void forgettingUserKeepsOtherSettings();
    void theWindowOffersTheLogLevelsItReads();
    void tokenWithoutAccountNameDoesNotLogIn();
    void refusalWithALongPathStaysInTheDialog();
    void backupSkippedWhenVersionCurrent();
    void backupSkippedWithoutDataDir();
    void backupSkippedForEmptyDataDir();
    void backupTakenOnNewVersion();
    void existingBackupsMoveIntoTheBackupsFolder();
    void backupThatCannotBeMovedStays();
    void backupsMoveOnlyWhenABackupIsMade();
    void backupsSizeAddsUpTheBackupsFolder();
    void backupSkipsAFolderInData();
    void backupWithNoFreeNameIsSaid();
    void failedCopyLeavesNoBackup();
    void backupFolderThatCannotBeMadeFails();
    void partialCopyOfAnInterruptedStartIsLeftAlone();
    void stagingFolderOfAnEarlierVersionIsLeftAlone();
    void unreadableDataFailsTheBackup();
    void relativeDataDirFindsTheNextFreeName();
    void hiddenFileIsBackedUp();
    void updateButtonOpensUpdatePrompt();
    void skippedReleaseIsNotOfferedAgain();
    void declinedUpdateBeforeLoginOpensOnePrompt();
    void prereleaseOfADeclinedReleaseIsNotOffered();
    void imageCacheDeletesReplies_data();
    void imageCacheDeletesReplies();
    void updateCheckerDeletesReplies_data();
    void updateCheckerDeletesReplies();
    void failedUpdateCheckIsLoggedOnce();
    void unansweredRequestEndsAtTheDefaultTimeout_data();
    void unansweredRequestEndsAtTheDefaultTimeout();
    void unreadableSkippedVersionSkipsNothing_data();
    void unreadableSkippedVersionSkipsNothing();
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
    void brokenGlobalStoreRefusesNothing();
    void brokenGlobalStoreIsBackedUpOnce();
    void legacyStoreVersionNamesTheBackup();
    void fullBackupSeriesStillRecordsVersion();
    void clearedSettingsTakeNoBackup();
    void settingsVersionMovesIntoTheStore();
    void failedBackupRecordsNoVersionAndRefuses();
    void backupMadeAtStartIsAnnounced();
    void backupNoticeOpensTheBackupsFolder();
    void settingsMenuOpensTheBackupsFolder();
    void imageCacheSignalsFailedFetch();
    void imageCacheKeepsNoFileForUndecodableBody();
    void imageCacheKeysOnRequestedUrl();
    void dataDirLockRefusesSecondHolder();
    void dataDirLockTakesOverStaleLock();
    void dataDirLockRefusesForeignHostLock();
    void dataDirLockRefusalNamesHolderAndFile();

private:
    // Runs logging::init on `path` and, when the returned guard goes, shuts it
    // down and puts the suite's loggers back. Declare it after the directory
    // the file is in: Windows does not remove a file that is open.
    auto openLog(const QString &path)
    {
        auto restore = qScopeGuard([this, previous = spdlog::default_logger()] {
            logging::shutdown();
            spdlog::set_default_logger(previous);
            spdlog::register_logger(m_main_logger);
        });
        logging::init(path);
        return restore;
    }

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

    const auto restore = openLog(log_path);
    spdlog::info("written under a non-ANSI directory");
    spdlog::default_logger()->flush();

    QVERIFY2(QFileInfo::exists(log_path), qPrintable(log_path));
    QFile file(log_path);
    QVERIFY(file.open(QIODevice::ReadOnly));
    QVERIFY(file.readAll().contains("written under a non-ANSI directory"));
}

void ShellTest::qtWarningsGoToTheLogFileOnly()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString log_path = dir.filePath("log.txt");
    const auto restore = openLog(log_path);

    // Where the log panel listens. Qt's messages must not come here: one
    // raised while the panel writes a line would wait for the panel's lock.
    QStringList panel;
    for (const auto &sink : spdlog::default_logger()->sinks()) {
        if (const auto hub = std::dynamic_pointer_cast<spdlog::sinks::dist_sink_mt>(sink)) {
            hub->add_sink(std::make_shared<spdlog::sinks::callback_sink_mt>(
                [&panel](const spdlog::details::log_msg &message) {
                    panel << QString::fromUtf8(message.payload.data(),
                                               qsizetype(message.payload.size()));
                }));
        }
    }

    // As Qt says it when no browser opens for a login.
    const char *launch
        = "Launch failed (xdg-open https://example.test/authorize?scope=a b&state=s1)";
    QTest::ignoreMessage(QtInfoMsg, "an info message");
    QTest::ignoreMessage(QtWarningMsg, launch);
    QTest::ignoreMessage(QtWarningMsg, "while the log is off");
    QTest::ignoreMessage(QtCriticalMsg, "an error message");
    spdlog::warn("the application's own warning");
    qInfo("an info message");
    qWarning("%s", launch);
    spdlog::set_level(spdlog::level::off);
    qWarning("while the log is off");
    spdlog::set_level(spdlog::level::info);
    qCritical("an error message");
    spdlog::default_logger()->flush();

    QFile file(log_path);
    QVERIFY(file.open(QIODevice::ReadOnly | QIODevice::Text));
    QStringList lines = QString::fromUtf8(file.readAll()).split('\n', Qt::SkipEmptyParts);
    for (QString &line : lines) {
        line = line.section("] ", 1); // without the time
    }
    QCOMPARE(lines,
             QStringList({"[warning] the application's own warning",
                          "[warning] Qt: default: Launch failed (xdg-open "
                          "https://example.test/authorize",
                          "[error] Qt: default: an error message"}));
    QCOMPARE(panel, QStringList{"the application's own warning"});
}

// spdlog's periodic flush holds the registry's lock while it waits for the log
// panel's. A Qt warning raised while the panel takes a line must not wait for
// the registry in turn.
void ShellTest::qtWarningDoesNotWaitForTheLoggerRegistry()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto restore = openLog(dir.filePath("log.txt"));

    QTest::ignoreMessage(QtWarningMsg, "while the registry is locked");
    std::future<void> warned;
    bool finished = false;
    spdlog::apply_all([&](const std::shared_ptr<spdlog::logger> &) {
        if (!warned.valid()) {
            warned = std::async(std::launch::async,
                                [] { qWarning("while the registry is locked"); });
            finished = warned.wait_for(std::chrono::seconds(5)) == std::future_status::ready;
        }
    });
    warned.wait();
    QVERIFY(finished);
}

// The services a LoginDialog needs, all offline and in a temporary directory.
struct LoginDialogServices
{
    LoginDialogServices()
        : settings(dir.filePath("settings.ini"), QSettings::IniFormat)
        , appSettings(QDir(dir.path()))
        , global_store(QDir(dir.filePath("data")))
        , oauth(network, global_store)
    {}

    std::unique_ptr<LoginDialog> makeDialog()
    {
        return std::make_unique<LoginDialog>(appSettings, network, oauth, global_store);
    }

    QTemporaryDir dir;
    QSettings settings;
    AppSettings appSettings;
    FakeNetworkManager network;
    GlobalStore global_store;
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
    services.global_store.setToken(R"({"username":"TestAccount"})");

    services.makeDialog().reset();

    // Credentials are forgotten...
    QVERIFY(!settings.contains("session_id"));
    QVERIFY(!settings.contains("account"));
    QCOMPARE(services.global_store.token(), QString());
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
    AppSettings appSettings(QDir(dir.path()));
    FakeNetworkManager network;
    GlobalStore global_store(QDir(dir.filePath("data")));
    global_store.setToken(R"({"refresh_token":"old-refresh"})");
    OAuthManager oauth(network, global_store);
    LoginDialog dialog(appSettings, network, oauth, global_store);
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

    // The folders in the backups folder of app_data_dir (#292).
    QStringList backupDirs(const QDir &app_data_dir)
    {
        return QDir(app_data_dir.filePath("backups"))
            .entryList({"data-backup-*"}, QDir::Dirs | QDir::NoDotAndDotDot);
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
        writeFile(GlobalStore::path(QDir(app_dir.filePath("data"))), "global");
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

    // The staging folder versions before #292's lighter copy made beside
    // 'data'. This version neither makes nor removes it.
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
    QCOMPARE(made->path, app_dir.filePath("backups/data-backup-1.2.2"));
    QCOMPARE(backupDirs(app_dir), QStringList{"data-backup-1.2.2"});
    checkCompleteBackup(app_dir, made->path);
    // No partial copy is left beside it.
    QCOMPARE(entriesOf(app_dir.filePath("backups")), QStringList{"data-backup-1.2.2"});
}

// #292: a start that makes a backup first moves the backups beside 'data'
// into the backups folder, under their own names and with what they hold:
// every folder whose name begins "data-backup-", a user's own among them.
// A file under such a name, the staging folder's name and other folders
// stay where they are.
void ShellTest::existingBackupsMoveIntoTheBackupsFolder()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QDir app_dir(dir.path());
    writeData(app_dir);
    QVERIFY(app_dir.mkpath("data-backup-1.0.0"));
    writeFile(app_dir.filePath("data-backup-1.0.0/userstore-TestAccount.db"), "old rows");
    QVERIFY(app_dir.mkpath("data-backup-mine"));
    writeFile(app_dir.filePath("data-backup-file"), "a file");
    QVERIFY(app_dir.mkpath("my-backup"));

    const BackupOutcome outcome = BackupDataOnNewVersion(app_dir, "1.2.2", "1.2.3");
    QVERIFY(std::holds_alternative<BackupMade>(outcome));
    QCOMPARE(backupDirs(app_dir),
             QStringList({"data-backup-1.0.0", "data-backup-1.2.2", "data-backup-mine"}));
    QCOMPARE(readFile(app_dir.filePath("backups/data-backup-1.0.0/userstore-TestAccount.db")),
             QByteArray("old rows"));
    QCOMPARE(entriesOf(app_dir.path()),
             QStringList({"backups", "data", "data-backup-file", "my-backup"}));
}

// #292: a backup whose name is taken in the backups folder stays where it
// is, as it is, and the log says so. The start goes on and makes its own.
void ShellTest::backupThatCannotBeMovedStays()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QDir app_dir(dir.path());
    writeData(app_dir);
    QVERIFY(app_dir.mkpath("data-backup-1.0.0"));
    writeFile(app_dir.filePath("data-backup-1.0.0/userstore-TestAccount.db"), "beside");
    QVERIFY(app_dir.mkpath("backups/data-backup-1.0.0"));
    writeFile(app_dir.filePath("backups/data-backup-1.0.0/userstore-TestAccount.db"), "inside");

    const LogCapture log(spdlog::level::warn);
    const BackupOutcome outcome = BackupDataOnNewVersion(app_dir, "1.2.2", "1.2.3");
    QVERIFY(std::holds_alternative<BackupMade>(outcome));
    QCOMPARE(readFile(app_dir.filePath("data-backup-1.0.0/userstore-TestAccount.db")),
             QByteArray("beside"));
    QCOMPARE(readFile(app_dir.filePath("backups/data-backup-1.0.0/userstore-TestAccount.db")),
             QByteArray("inside"));
    QCOMPARE(backupDirs(app_dir), QStringList({"data-backup-1.0.0", "data-backup-1.2.2"}));
    const QStringList said = LogCapture::withLevels(log.lines()).filter("data-backup-1.0.0");
    QCOMPARE(said.size(), 1);
    QVERIFY2(said.first().startsWith("[warning] "), qPrintable(said.first()));
}

// #292: backups are moved only at a start that makes one.
void ShellTest::backupsMoveOnlyWhenABackupIsMade()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QDir app_dir(dir.path());
    writeData(app_dir);
    QVERIFY(app_dir.mkpath("data-backup-1.0.0"));

    QVERIFY(
        std::holds_alternative<BackupNotNeeded>(BackupDataOnNewVersion(app_dir, "1.2.3", "1.2.3")));
    QCOMPARE(entriesOf(app_dir.path()), QStringList({"data", "data-backup-1.0.0"}));
}

// #292: the space the backups use is the size of every file in the backups
// folder, at any depth; 'data' is not counted. With no folder it is none.
void ShellTest::backupsSizeAddsUpTheBackupsFolder()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QDir app_dir(dir.path());
    writeData(app_dir);
    QCOMPARE(BackupsFolder(app_dir), app_dir.absoluteFilePath("backups"));
    QCOMPARE(BackupsSize(app_dir), qint64(0));

    QVERIFY(app_dir.mkpath("backups/data-backup-1.0.0/inner"));
    QVERIFY(app_dir.mkpath("backups/data-backup-1.1.0"));
    writeFile(app_dir.filePath("backups/data-backup-1.0.0/a.db"), "123");
    writeFile(app_dir.filePath("backups/data-backup-1.0.0/inner/b.db"), "12345");
    writeFile(app_dir.filePath("backups/data-backup-1.1.0/.hidden"), "1234567");
    writeFile(app_dir.filePath("backups/notes.txt"), "12");
    QCOMPARE(BackupsSize(app_dir), qint64(17));

    QCOMPARE(BackupsSizeText(0), QString("0 bytes"));
    QCOMPARE(BackupsSizeText(999), QString("999 bytes"));
    QCOMPARE(BackupsSizeText(1500), QString("1.5 kB"));
    QCOMPARE(BackupsSizeText(512'300'000), QString("512.3 MB"));
    QCOMPARE(BackupsSizeText(1'234'000'000), QString("1.2 GB"));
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
             QStringList({"b99834bc19bbad24580b3adfa04fb947",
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
    QCOMPARE(no_name->base, app_dir.filePath("backups/data-backup-1.2.2"));
    QCOMPARE(backupDirs(app_dir).size(), 21);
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
// be copied and where to. The partial copy, which this start made, is
// removed: nothing is left under the backup's name or its partial one, and
// the name stays free for the next start.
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
    QVERIFY2(failed->reason.contains(app_dir.filePath(
                 "backups/data-backup-1.2.2.partial/userstore-TestAccount.db-wal")),
             qPrintable(failed->reason));
    QCOMPARE(entriesOf(app_dir.filePath("backups")), QStringList());
    QCOMPARE(entriesOf(app_dir.filePath("data")).size(), 3);
}

// #577: the folder the backup is copied into cannot be made, here because a
// file has the backups folder's name. The backup fails, and the file is not
// Acquisition's to remove.
void ShellTest::backupFolderThatCannotBeMadeFails()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QDir app_dir(dir.path());
    writeData(app_dir);
    writeFile(app_dir.filePath("backups"), "in the way");

    const BackupOutcome outcome = BackupDataOnNewVersion(app_dir, "1.2.2", "1.2.3");
    const auto *failed = std::get_if<BackupFailed>(&outcome);
    QVERIFY(failed);
    QVERIFY2(failed->reason.contains(app_dir.filePath("backups")), qPrintable(failed->reason));
    QCOMPARE(readFile(app_dir.filePath("backups")), QByteArray("in the way"));
}

// #292: a partial copy an interrupted start left is the user's to look at
// and delete: it is neither reused nor removed, and the backup takes the
// next name.
void ShellTest::partialCopyOfAnInterruptedStartIsLeftAlone()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QDir app_dir(dir.path());
    writeData(app_dir);
    QVERIFY(app_dir.mkpath("backups/data-backup-1.2.2.partial"));
    writeFile(app_dir.filePath("backups/data-backup-1.2.2.partial/userstore-TestAccount.db"),
              "half");

    const BackupOutcome outcome = BackupDataOnNewVersion(app_dir, "1.2.2", "1.2.3");
    const auto *made = std::get_if<BackupMade>(&outcome);
    QVERIFY(made);
    QCOMPARE(made->path, app_dir.filePath("backups/data-backup-1.2.2-1"));
    checkCompleteBackup(app_dir, made->path);
    QCOMPARE(readFile(
                 app_dir.filePath("backups/data-backup-1.2.2.partial/userstore-TestAccount.db")),
             QByteArray("half"));
}

// #292: a staging folder an earlier version left beside 'data' is neither
// in the way nor removed: the backup is made, and the folder stays as it
// is, for the user to delete.
void ShellTest::stagingFolderOfAnEarlierVersionIsLeftAlone()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QDir app_dir(dir.path());
    writeData(app_dir);
    QVERIFY(app_dir.mkpath(QString(kUnfinishedBackup) + "/files"));
    writeFile(app_dir.filePath(QString(kUnfinishedBackup) + "/.acquisition-unfinished-backup"), "");
    writeFile(app_dir.filePath(QString(kUnfinishedBackup) + "/files/userstore-TestAccount.db"),
              "half");

    const BackupOutcome outcome = BackupDataOnNewVersion(app_dir, "1.2.2", "1.2.3");
    const auto *made = std::get_if<BackupMade>(&outcome);
    QVERIFY(made);
    checkCompleteBackup(app_dir, made->path);
    QCOMPARE(entriesOf(app_dir.filePath(kUnfinishedBackup)),
             QStringList({".acquisition-unfinished-backup", "files"}));
    QCOMPARE(readFile(
                 app_dir.filePath(QString(kUnfinishedBackup) + "/files/userstore-TestAccount.db")),
             QByteArray("half"));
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
    const QString expected = dir.filePath("profile/backups/data-backup-1.2.2-1");
    QVERIFY2(QFileInfo(made->path).isDir(), qPrintable(made->path));
    QVERIFY2(QFileInfo(expected).isDir(), qPrintable(expected));
    QCOMPARE(QFileInfo(made->path).canonicalFilePath(), QFileInfo(expected).canonicalFilePath());
    QCOMPARE(entriesOf(dir.filePath("profile/backups/data-backup-1.2.2")), QStringList());
    checkCompleteBackup(QDir(dir.filePath("profile")),
                        dir.filePath("profile/backups/data-backup-1.2.2-1"));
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

    // Run `trigger`, and answer the first modal dialog of type T that it
    // opens with `answer`. Returns whether such a dialog was opened.
    template<typename T>
    bool answerModal(const std::function<void()> &trigger, const std::function<void(T &)> &answer)
    {
        bool answered = false;
        QTimer poll;
        poll.setInterval(10);
        QObject::connect(&poll, &QTimer::timeout, &poll, [&] {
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
    UpdateChecker checker(*fixture.appSettings, network);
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
    UpdateChecker checker(*fixture.appSettings, network);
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
    AppSettings appSettings(QDir(dir.path()));
    FakeNetworkManager network;
    UpdateChecker checker(appSettings, network);
    QObject::connect(&checker, &UpdateChecker::UpdateAvailable, &checker, [&checker] {
        AskUserToUpdate(checker);
    });

    // Answer every modal that opens: the first with "don't ask again", any
    // later one by closing it.
    int prompts = 0;
    QTimer poll;
    poll.setInterval(10);
    QObject::connect(&poll, &QTimer::timeout, &poll, [&] {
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
    UpdateChecker checker(*fixture.appSettings, network);
    ConnectUpdateChecker(*fixture.window, checker);
    // The connection Application makes before login.
    QObject::connect(&checker, &UpdateChecker::UpdateAvailable, &checker, [&checker] {
        AskUserToUpdate(checker);
    });
    QSignalSpy available(&checker, &UpdateChecker::UpdateAvailable);

    int prompts = 0;
    QTimer poll;
    poll.setInterval(10);
    QObject::connect(&poll, &QTimer::timeout, &poll, [&] {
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
    AppSettings settings(QDir(dir.path()));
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

void ShellTest::failedUpdateCheckIsLoggedOnce()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    AppSettings settings(QDir(dir.path()));
    FakeNetworkManager network;
    UpdateChecker checker(settings, network);
    checker.CheckForUpdates();
    auto reply = network.sent(0).reply;
    QVERIFY(reply);

    LogCapture log(spdlog::level::err);
    // Qt announces an error just before the end; the fake reply does not.
    emit reply->errorOccurred(QNetworkReply::ServiceUnavailableError);
    reply->finish({}, 503, QNetworkReply::ServiceUnavailableError);
    const QStringList lines = LogCapture::withLevels(log.take());
    QVERIFY2(lines.size() == 1 && lines[0].contains("ServiceUnavailableError")
                 && lines[0].contains("fake network error"),
             qPrintable(lines.join('\n')));
}

// The two requests that set no transfer timeout of their own: a server that
// takes one and never answers is given up on, once, and nothing asks again.
void ShellTest::unansweredRequestEndsAtTheDefaultTimeout_data()
{
    QTest::addColumn<bool>("image");
    QTest::newRow("item image") << true;
    QTest::newRow("update check") << false;
}

void ShellTest::unansweredRequestEndsAtTheDefaultTimeout()
{
    QFETCH(bool, image);
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    AppSettings settings(QDir(dir.path()));
    ScriptedNetwork network;
    network.answer([](QNetworkAccessManager::Operation, const QUrl &) {
        return std::optional(ScriptedNetwork::Answer{.silent = true});
    });
    network.silent_wait = std::chrono::milliseconds(100);
    ImageCache cache(network, dir.filePath("cache"));
    UpdateChecker checker(settings, network);
    QSignalSpy ready(&cache, &ImageCache::imageReady);

    const LogCapture log(spdlog::level::err);
    if (image) {
        cache.fetch("https://web.poecdn.com/image/Art/2DItems/Rings/Ring1.png");
    } else {
        checker.CheckForUpdates();
    }
    // The server never answers, so only the timeout can end the request; how
    // long that takes on a busy machine does not matter.
    QTRY_VERIFY_WITH_TIMEOUT(!log.lines().empty(), 10000);

    const QStringList lines = LogCapture::withLevels(log.lines());
    QVERIFY2(lines.size() == 1 && lines[0].contains("Operation timed out"),
             qPrintable(lines.join('\n')));
    QCOMPARE(ready.count(), image ? 1 : 0);
    QCOMPARE(network.requests().size(), size_t(1));
    // The wait above stands in for this one.
    QCOMPARE(network.transferTimeoutAsDuration(), QNetworkRequest::DefaultTransferTimeout);
}

void ShellTest::unreadableSkippedVersionSkipsNothing_data()
{
    QTest::addColumn<QString>("key");
    QTest::addColumn<QString>("other_key");
    QTest::addColumn<QString>("stored");
    QTest::addColumn<QString>("offered");

    const QString release = "A newer release is available:\n   99.0.0";
    const QString prerelease = "A newer prerelease is available:\n   100.0.0-beta.1";
    // Acquisition 0.11.0 stored the tag as GitHub gives it.
    QTest::newRow("release, a tag") << "skip_release" << "skip_prerelease" << "v99.0.0" << release;
    QTest::newRow("release, garbage")
        << "skip_release" << "skip_prerelease" << "garbage" << release;
    QTest::newRow("prerelease, a tag")
        << "skip_prerelease" << "skip_release" << "v100.0.0-beta.1" << prerelease;
}

// A stored version that does not parse used to throw out of the constructor
// and end the application at every start. It now skips nothing, while the
// other key still holds, and the setting stays as it was.
void ShellTest::unreadableSkippedVersionSkipsNothing()
{
    QFETCH(QString, key);
    QFETCH(QString, other_key);
    QFETCH(QString, stored);
    QFETCH(QString, offered);
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QSettings settings(dir.filePath("settings.ini"), QSettings::IniFormat);
    AppSettings appSettings(QDir(dir.path()));
    settings.setValue(key, stored);
    settings.setValue(other_key, "100.0.0");
    FakeNetworkManager network;

    LogCapture log(spdlog::level::warn);
    UpdateChecker checker(appSettings, network);
    const auto lines = log.take();
    QCOMPARE(lines.size(), size_t(1));
    QVERIFY2(lines[0].text.contains(key) && lines[0].text.contains(stored),
             qPrintable(lines[0].withLevel()));

    checker.CheckForUpdates();
    answerUpdateCheck(network,
                      R"json([{"tag_name":"v99.0.0","draft":false,"prerelease":false},
                              {"tag_name":"v100.0.0-beta.1","draft":false,"prerelease":true}])json");
    QCOMPARE(checker.UpdateMessage(), offered);
    QCOMPARE(settings.value(key).toString(), stored);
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
    GlobalStore global_store(QDir(dir.filePath("data")));
    global_store.setToken(R"({"username":"TestAccount","refresh_token":"old-refresh"})");
    OAuthManager oauth(network, global_store);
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
    UpdateChecker checker(*fixture.appSettings, network);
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
    AppSettings settings(data_dir);

    const OpenedGlobalStore opened = OpenGlobalStore(data_dir, settings.version);
    const auto &store = opened.store;
    QVERIFY(store);
    const QStringList backups = data_dir.entryList({"data-backup-*", "backups"}, QDir::AllEntries);
    QVERIFY2(backups.isEmpty(), qPrintable(backups.join(", ")));
    // The file's name, which every version has used: another name would be a
    // new file, without the user's login.
    QCOMPARE(entriesOf(data_dir.filePath("data")), QStringList{"b99834bc19bbad24580b3adfa04fb947"});
    QCOMPARE(store->version(), QString(APP_VERSION_STRING));
    // No backup, so nothing is said of backups (#292).
    QVERIFY(!opened.backup_notice);
}

// The application starts, and accepts a login, on a global store that is not
// a database.
void ShellTest::brokenGlobalStoreRefusesNothing()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QDir data_dir(dir.path());
    writeData(data_dir);
    AppSettings settings(data_dir);

    const OpenedGlobalStore opened = OpenGlobalStore(data_dir, settings.version);
    QVERIFY(opened.store);
    QVERIFY(!opened.refusal);
    QCOMPARE(opened.store->token(), QString());
}

// #909: a global store that cannot take the version does not lose it, nor
// back the data up again at every start.
void ShellTest::brokenGlobalStoreIsBackedUpOnce()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QDir data_dir(dir.path());
    writeData(data_dir);
    AppSettings settings(data_dir);
    settings.version.set("0.18.0");

    for (int start = 1; start <= 3; ++start) {
        OpenGlobalStore(data_dir, settings.version);
        QCOMPARE(backupDirs(data_dir), QStringList{"data-backup-0.18.0"});
    }

    // Once the file can be used again, the version moves into it.
    QVERIFY(QFile::remove(GlobalStore::path(QDir(data_dir.filePath("data")))));
    const auto store = OpenGlobalStore(data_dir, settings.version).store;
    QCOMPARE(store->version(), QString(APP_VERSION_STRING));
    QVERIFY(!settings.version.isStored());
    QCOMPARE(backupDirs(data_dir), QStringList{"data-backup-0.18.0"});
}

void ShellTest::legacyStoreVersionNamesTheBackup()
{
    // The version in the global store names the backup.
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QDir data_dir(dir.path());
    GlobalStore(QDir(data_dir.filePath("data"))).setVersion("0.9.0");
    AppSettings settings(data_dir);

    const auto store = OpenGlobalStore(data_dir, settings.version).store;
    QVERIFY(store);
    QVERIFY(data_dir.exists("backups/data-backup-0.9.0"));
    QCOMPARE(store->version(), QString(APP_VERSION_STRING));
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
    AppSettings settings(data_dir);

    {
        const OpenedGlobalStore opened = OpenGlobalStore(data_dir, settings.version);
        QVERIFY(opened.store);
        QCOMPARE(opened.store->version(), QString(APP_VERSION_STRING));
        // The application goes on, and a login is accepted.
        QVERIFY(!opened.refusal);
        // No backup was made, so none is said.
        QVERIFY(!opened.backup_notice);
    }
    QCOMPARE(backupDirs(data_dir).size(), 21);

    // With a name free again, a start that still saw an unknown version would
    // fill it.
    QVERIFY(QDir(data_dir.filePath("backups/data-backup-UNKNOWN-VERSION-20")).removeRecursively());
    const auto store = OpenGlobalStore(data_dir, settings.version).store;
    QVERIFY(store);
    QVERIFY(!data_dir.exists("backups/data-backup-UNKNOWN-VERSION-20"));
}

void ShellTest::clearedSettingsTakeNoBackup()
{
    // The version is kept with the data it describes: losing settings.ini
    // does not make the data look like it came from an unknown version (#446).
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QDir data_dir(dir.path());
    QSettings settings(data_dir.filePath("settings.ini"), QSettings::IniFormat);
    AppSettings appSettings(data_dir);

    {
        const auto store = OpenGlobalStore(data_dir, appSettings.version).store;
        QVERIFY(store);
    }
    writeFile(data_dir.filePath("data/userstore-TestAccount.db"), "rows");
    settings.clear();

    const auto store = OpenGlobalStore(data_dir, appSettings.version).store;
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
    // Left in the store by a version older still; the setting is the later word.
    GlobalStore(QDir(data_dir.filePath("data"))).setVersion("0.9.0");
    QSettings settings(data_dir.filePath("settings.ini"), QSettings::IniFormat);
    AppSettings appSettings(data_dir);
    settings.setValue("version", "0.0.1-old");

    const auto store = OpenGlobalStore(data_dir, appSettings.version).store;
    QVERIFY(store);
    QCOMPARE(backupDirs(data_dir), QStringList{"data-backup-0.0.1-old"});
    QVERIFY(!settings.contains("version"));
    QCOMPARE(store->version(), QString(APP_VERSION_STRING));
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
    GlobalStore(QDir(data_dir.filePath("data"))).setVersion("0.9.0");
    writeFile(data_dir.filePath("data/userstore-TestAccount.db"), "rows");
    QSettings settings(data_dir.filePath("settings.ini"), QSettings::IniFormat);
    AppSettings appSettings(data_dir);
    settings.setValue("version", "0.0.1-old");
    // A file where the backups folder is made.
    writeFile(data_dir.filePath("backups"), "in the way");

    {
        const OpenedGlobalStore opened = OpenGlobalStore(data_dir, appSettings.version);
        QVERIFY(opened.store);
        QVERIFY(opened.refusal);
        QVERIFY2(opened.refusal->contains(QDir::toNativeSeparators(data_dir.absolutePath())),
                 qPrintable(*opened.refusal));
        QVERIFY(!opened.backup_notice);
        QCOMPARE(opened.store->version(), QString("0.9.0"));
        QCOMPARE(settings.value("version").toString(), QString("0.0.1-old"));
        QCOMPARE(backupDirs(data_dir), QStringList());
    }

    QVERIFY(QFile::remove(data_dir.filePath("backups")));
    const OpenedGlobalStore opened = OpenGlobalStore(data_dir, appSettings.version);
    QVERIFY(opened.store);
    QVERIFY(!opened.refusal);
    QCOMPARE(backupDirs(data_dir), QStringList{"data-backup-0.0.1-old"});
    QVERIFY(!settings.contains("version"));
    QCOMPARE(opened.store->version(), QString(APP_VERSION_STRING));
}

// #292: a start that backs up the data of an earlier version says how much
// space the backups use, once in the log, with the folder they are in, and
// in what it returns for the session's window. The next start, of the same
// version, makes no backup and says nothing.
void ShellTest::backupMadeAtStartIsAnnounced()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QDir data_dir(dir.path());
    GlobalStore(QDir(data_dir.filePath("data"))).setVersion("0.9.0");
    writeFile(data_dir.filePath("data/userstore-TestAccount.db"), "rows");
    // An earlier upgrade's backup, beside 'data' as earlier versions left it.
    QVERIFY(data_dir.mkpath("data-backup-0.8.0"));
    writeFile(data_dir.filePath("data-backup-0.8.0/userstore-TestAccount.db"),
              QByteArray(3000, 'x'));
    AppSettings settings(data_dir);

    {
        const LogCapture log(spdlog::level::info);
        const OpenedGlobalStore opened = OpenGlobalStore(data_dir, settings.version);
        QVERIFY(opened.store);
        QVERIFY(!opened.refusal);
        QCOMPARE(backupDirs(data_dir), QStringList({"data-backup-0.8.0", "data-backup-0.9.0"}));
        QVERIFY(BackupsSize(data_dir) > 3000);
        const QString line = "Backups use " + BackupsSizeText(BackupsSize(data_dir));
        QVERIFY(opened.backup_notice);
        QCOMPARE(*opened.backup_notice, line);
        const QStringList said = LogCapture::withLevels(log.lines()).filter("Backups use");
        QCOMPARE(said.size(), 1);
        QVERIFY2(said.first().startsWith("[info] " + line), qPrintable(said.first()));
        QVERIFY2(said.first().contains(QDir::toNativeSeparators(BackupsFolder(data_dir))),
                 qPrintable(said.first()));
    }

    const LogCapture log(spdlog::level::info);
    const OpenedGlobalStore opened = OpenGlobalStore(data_dir, settings.version);
    QVERIFY(opened.store);
    QVERIFY(!opened.backup_notice);
    QCOMPARE(LogCapture::withLevels(log.lines()).filter("Backups use"), QStringList());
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

// #292: the window shows the line it is given at the right of its status
// bar, where what the status bar says meanwhile leaves it, and none when it
// is given none. A click opens the backups folder, and the line goes.
void ShellTest::backupNoticeOpensTheBackupsFolder()
{
    MainWindowFixture fixture;
    fixture.window->show();
    QVERIFY(QTest::qWaitForWindowExposed(fixture.window.get()));
    auto *notice = fixture.window->statusBar()->findChild<QPushButton *>("backupNotice");
    QVERIFY(notice);
    QVERIFY(!notice->isVisible());

    fixture.window->ShowBackupNotice("Backups use 1.2 GB");
    QVERIFY(notice->isVisible());
    QCOMPARE(notice->text(), QString("Backups use 1.2 GB"));
    fixture.window->statusBar()->showMessage("Price saved", 60000);
    fixture.window->OnStatusUpdate(ProgramState::Ready, "Ready");
    QVERIFY(notice->isVisible());
    QCOMPARE(notice->text(), QString("Backups use 1.2 GB"));

    UrlCatcher files("file");
    notice->click();
    QCOMPARE(files.urls,
             QList<QUrl>{QUrl::fromLocalFile(BackupsFolder(QDir(fixture.tempDir.path())))});
    QVERIFY(!notice->isVisible());
}

// #292: Settings > Open backups folder, the last item of the menu, opens
// the backups folder whenever the user wants to find it, the notice gone or
// never shown. A data directory with no backups yet gets the empty folder,
// so there is something to open.
void ShellTest::settingsMenuOpensTheBackupsFolder()
{
    MainWindowFixture fixture;
    const QDir data_dir(fixture.tempDir.path());
    QVERIFY(!data_dir.exists("backups"));
    const auto *menu = fixture.window->findChild<QMenu *>("menuSettings");
    QVERIFY(menu);
    auto *action = fixture.window->findChild<QAction *>("actionOpenBackupsFolder");
    QVERIFY(action);
    QCOMPARE(menu->actions().last(), action);
    QCOMPARE(action->text(), QString("Open backups folder"));

    UrlCatcher files("file");
    action->trigger();
    QCOMPARE(files.urls, QList<QUrl>{QUrl::fromLocalFile(BackupsFolder(data_dir))});
    QVERIFY(QFileInfo(BackupsFolder(data_dir)).isDir());
}

ACQ_TEST_MAIN(ShellTest)
#include "tst_shell.moc"
