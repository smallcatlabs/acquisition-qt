// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

// A live capture (#378): build the real Application on a data directory in
// which the user has already logged in, log in to one league with the stored
// token, refresh every tab once against the real API, and exit. The replies
// land in that directory's user store exactly as a refresh in the
// application stores them.
//
// Not a test and never run by ctest: it talks to the live API under the
// project's identity. Run it by hand:
//
//   live_capture --data-dir <dir> --account <name#1234> --league <league>
//                [--out <dir>]
//
// The directory and the account may come from the environment instead
// (ACQ_LIVE_DIR, ACQ_LIVE_ACCOUNT).
//
// With --out it leaves what the window shows when the refresh has ended, as
// text and as a picture (tests/liverecord.h).
//
// With --poe2-characters it refreshes nothing (#640). It logs in the same
// way, asks for the account's Path of Exile 2 characters and nothing else of
// that realm, and leaves each reply in --out as it arrived
// (tests/poe2capture.h):
//
//   live_capture --poe2-characters --data-dir <dir> --account <name#1234>
//                --league <league> --out <dir>
//
// It refuses (tests/liveguards.h) a directory under the platform's
// application-data location, a directory logged in as another account, a
// session that could post to the forum, and a source tree whose branch
// changes the refresh or network code. It never authenticates: without a
// usable stored token it stops and says so. Sentry is never started here;
// only src/main.cpp does that.

#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QCommandLineParser>
#include <QDir>
#include <QElapsedTimer>
#include <QLabel>
#include <QLocale>
#include <QMessageBox>
#include <QPushButton>
#include <QScopeGuard>
#include <QSslSocket>
#include <QTextStream>
#include <QTimer>
#include <QTreeView>

#include <chrono>
#include <clocale>
#include <cstdlib>
#include <memory>
#include <optional>
#include <variant>

#include <spdlog/spdlog.h>

#include "application.h"
#include "applicationtestaccess.h"
#include "itemsmanager.h"
#include "liveguards.h"
#include "liverecord.h"
#include "poe2capture.h"
#include "refreshoutcome.h"
#include "shop.h"
#include "ui/logindialog.h"
#include "ui/mainwindow.h"
#include "util/datadirlock.h"
#include "util/logging.h"
#include "util/networkmanager.h"

namespace {

    using namespace std::chrono_literals;

    void say(const QString &line)
    {
        QTextStream(stdout) << line << '\n';
    }

    // Drives the login dialog and the main window the way a user would, from
    // inside the event loop, and stops the loop when the refresh has ended or
    // something went wrong. Nothing here runs a nested event loop: the
    // Application is destroyed only after QApplication::exec has returned.
    //
    // With `poe2_characters` there is no refresh: once logged in it asks for
    // the Path of Exile 2 characters (poe2capture.h) and stops the loop when
    // that has ended.
    class Capture : public QObject
    {
    public:
        Capture(Application &app,
                QString account,
                QString league,
                QString out,
                bool poe2_characters,
                std::chrono::minutes limit)
            : m_access(app)
            , m_account(std::move(account))
            , m_league(std::move(league))
            , m_out(std::move(out))
            , m_poe2_characters(poe2_characters)
            , m_limit(limit)
        {
            m_clock.start();
            connect(&m_tick, &QTimer::timeout, this, &Capture::step);
            m_tick.start(200ms);
        }

        bool succeeded() const { return m_succeeded; }

    private:
        enum class Stage { LoggingIn, Refreshing, Leaving };

        void fail(const QString &why)
        {
            say("FAILED: " + why);
            leave();
        }

        void leave()
        {
            m_stage = Stage::Leaving;
            m_tick.stop();
            // exit(), not quit(): quit() first asks every window to close,
            // and the main window answers with "Are you sure you want to
            // quit?", which nobody is here to answer.
            QCoreApplication::exit();
        }

        void step()
        {
            // Nobody is here to answer a dialog (the update prompt, for one).
            if (auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
                say("Dismissed a dialog: " + box->text().simplified());
                box->reject();
                return;
            }
            if (m_clock.durationElapsed() > m_limit) {
                fail(m_stage == Stage::LoggingIn ? "timed out waiting to log in"
                     : m_poe2_characters ? "timed out waiting for the Path of Exile 2 characters"
                                         : "timed out waiting for the refresh to finish");
                return;
            }
            if (m_stage == Stage::LoggingIn) {
                logIn();
            }
        }

        void logIn()
        {
            LoginDialog &login = m_access.login();
            auto *leagues = login.findChild<QComboBox *>("leagueComboBox");
            auto *button = login.findChild<QPushButton *>("loginButton");
            auto *error = login.findChild<QLabel *>("errorLabel");
            if (!leagues || !button || !error) {
                fail("the login dialog is not laid out as expected");
                return;
            }
            if (!error->text().isEmpty()) {
                fail("the login dialog reports: " + error->text());
                return;
            }
            // The button is enabled once the stored token has been refreshed;
            // the list is enabled once the leagues have arrived.
            if (!button->isEnabled() || !leagues->isEnabled()) {
                return;
            }
            const int index = leagues->findText(m_league, Qt::MatchExactly);
            if (index < 0) {
                QStringList offered;
                for (int i = 0; i < leagues->count(); ++i) {
                    offered.append(leagues->itemText(i));
                }
                fail("no league named '" + m_league + "'; the leagues are: " + offered.join(", "));
                return;
            }
            leagues->setCurrentIndex(index);
            button->click();

            // The click runs the whole login synchronously: either the
            // session now exists or the dialog says why not.
            if (!m_access.hasSession()) {
                fail("login was refused: " + error->text());
                return;
            }
            const QString refusal = LiveSessionRefusal(m_access.identity().account(),
                                                       m_account,
                                                       m_access.shop().threads(),
                                                       m_access.shop().auto_update());
            if (!refusal.isEmpty()) {
                fail(refusal);
                return;
            }
            if (m_access.identity().league() != m_league) {
                fail("the session is for league '" + m_access.identity().league() + "'");
                return;
            }
            if (m_poe2_characters) {
                // Before the session has asked the API for anything: the
                // capture's record of the exchanges starts with the first.
                say("Logged in to '" + m_league + "'; asking for the Path of Exile 2 characters.");
                m_stage = Stage::Refreshing;
                m_poe2_capture = std::make_unique<Poe2CharacterCapture>(m_access.rateLimiter(),
                                                                        QDir(m_out),
                                                                        [this](bool complete) {
                                                                            onPoe2Captured(complete);
                                                                        });
                m_poe2_capture->start();
                return;
            }
            auto *refresh = m_access.mainWindow().findChild<QAction *>("actionRefreshAllTabs");
            if (!refresh) {
                fail("the main window has no 'Refresh All Tabs' action");
                return;
            }
            connect(&m_access.itemsManager(),
                    &ItemsManager::RefreshFinished,
                    this,
                    &Capture::onRefreshFinished);
            say("Logged in to '" + m_league + "'; refreshing every tab.");
            m_stage = Stage::Refreshing;
            // Queued by the worker until the cached items have loaded.
            refresh->trigger();
        }

        void onRefreshFinished(const RefreshOutcome &outcome)
        {
            if (m_stage != Stage::Refreshing) {
                return;
            }
            if (const auto *completed = std::get_if<CompletedRefresh>(&outcome)) {
                m_succeeded = completed->skipped.empty();
                say(QString("Refresh completed; %1 source(s) skipped.")
                        .arg(completed->skipped.size()));
            } else {
                // The error's text and URL can name a character; the log in
                // the data directory has them.
                const auto &error = std::get<FailedRefresh>(outcome).error;
                say(QString("Refresh FAILED (error kind %1, HTTP status %2); see log.txt in the "
                            "data directory.")
                        .arg(static_cast<int>(error.kind))
                        .arg(error.http_status));
            }
            // Let whatever the terminal event queued run before the loop ends.
            m_stage = Stage::Leaving;
            QTimer::singleShot(1s, this, &Capture::recordAndLeave);
        }

        void onPoe2Captured(bool complete)
        {
            if (m_stage != Stage::Refreshing) {
                return;
            }
            // The summary names no character; the replies do.
            for (const QString &line : m_poe2_capture->summary()) {
                say(line);
            }
            m_succeeded = complete;
            say(QString("%1; the replies are in %2.")
                    .arg(QString(complete ? "Every reply arrived"
                                          : "FAILED: the capture ended early"),
                         m_out));
            leave();
        }

        void recordAndLeave()
        {
            auto *tree = m_access.mainWindow().findChild<QTreeView *>("treeView");
            if (!m_out.isEmpty() && !tree) {
                m_succeeded = false;
                say("FAILED: the main window has no item tree to write down");
            } else if (!m_out.isEmpty()) {
                const QString problem = WriteLiveRecord(m_access.mainWindow(), *tree, QDir(m_out));
                m_succeeded = m_succeeded && problem.isEmpty();
                // Where they are, not what they hold: the rows name the
                // user's tabs and characters.
                say(problem.isEmpty()
                        ? QString("Wrote transcript.txt and window.png to %1.").arg(m_out)
                        : "FAILED: " + problem);
            }
            leave();
        }

        ApplicationTestAccess m_access;
        const QString m_account;
        const QString m_league;
        const QString m_out;
        const bool m_poe2_characters;
        const std::chrono::minutes m_limit;
        QElapsedTimer m_clock;
        QTimer m_tick;
        Stage m_stage{Stage::LoggingIn};
        bool m_succeeded{false};
        // Last, so that it goes first: what it still waits for is withdrawn
        // while the session it asked is there.
        std::unique_ptr<Poe2CharacterCapture> m_poe2_capture;
    };

} // namespace

int main(int argc, char *argv[])
{
    Q_INIT_RESOURCE(darkstyle);
    Q_INIT_RESOURCE(lightstyle);

    // No window is needed to see what happened; set QT_QPA_PLATFORM to watch.
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM")) {
        qputenv("QT_QPA_PLATFORM", "offscreen");
    }

    // As src/main.cpp sets them up (#132).
    QLocale::setDefault(QLocale::C);
    QApplication a(argc, argv);
    std::setlocale(LC_NUMERIC, "C");

    QCommandLineOption option_data_dir("data-dir", "The live data directory.", "dir");
    QCommandLineOption option_account("account", "The account logged in there.", "account");
    QCommandLineOption option_league("league", "The league to refresh.", "league");
    QCommandLineOption option_out("out", "Where to leave what the window shows.", "dir");
    QCommandLineOption option_minutes("minutes", "Give up after this many minutes.", "n", "30");
    QCommandLineOption option_poe2("poe2-characters",
                                   "Refresh nothing: ask for the account's Path of Exile 2 "
                                   "characters and leave the replies in --out.");
    QCommandLineParser parser;
    parser.addHelpOption();
    parser.addOptions(
        {option_data_dir, option_account, option_league, option_out, option_minutes, option_poe2});
    parser.process(a);
    // The directory and the account are local settings: given here, or set
    // once in the environment so that they are not typed into commands.
    const QString dir_given = LiveSetting(parser.value(option_data_dir), "ACQ_LIVE_DIR");
    const QString account = LiveSetting(parser.value(option_account), "ACQ_LIVE_ACCOUNT");
    if (dir_given.isEmpty() || account.isEmpty() || !parser.isSet(option_league)) {
        say("FAILED: --league is required, and so are --data-dir and --account unless "
            "ACQ_LIVE_DIR and ACQ_LIVE_ACCOUNT are set");
        return EXIT_FAILURE;
    }

    if (parser.isSet(option_poe2) && !parser.isSet(option_out)) {
        say("FAILED: --poe2-characters leaves the replies in --out, which is required with it");
        return EXIT_FAILURE;
    }

    const QDir dir(dir_given);
    const QString refusal = LiveDirectoryRefusal(dir, account, PlatformDataRoots());
    if (!refusal.isEmpty()) {
        say("FAILED: " + refusal);
        return EXIT_FAILURE;
    }
    // The source tree this program was built from, as it is now.
    const QString branch_refusal = LiveBranchRefusal(QDir(ACQ_SOURCE_DIR));
    if (!branch_refusal.isEmpty()) {
        say("FAILED: " + branch_refusal);
        return EXIT_FAILURE;
    }
    if (parser.isSet(option_poe2)) {
        const QString refresh_refusal = LiveAutoRefreshRefusal(dir);
        if (!refresh_refusal.isEmpty()) {
            say("FAILED: " + refresh_refusal);
            return EXIT_FAILURE;
        }
    }
    if (parser.isSet(option_out)) {
        QStringList forbidden = PlatformDataRoots() << ACQ_SOURCE_DIR;
        // The replies of a Path of Exile 2 capture are stored nowhere in the
        // live directory.
        if (parser.isSet(option_poe2)) {
            forbidden << dir.absolutePath();
        }
        const QString out_refusal = LiveOutputRefusal(QDir(parser.value(option_out)), forbidden);
        if (!out_refusal.isEmpty()) {
            say("FAILED: " + out_refusal);
            return EXIT_FAILURE;
        }
    }
    if (!QSslSocket::supportsSsl()) {
        say("FAILED: this Qt has no TLS backend that supports SSL");
        return EXIT_FAILURE;
    }

    // One instance per data directory, as in src/main.cpp.
    const auto lock = LockDataDirectory(dir);
    if (!lock) {
        say("FAILED: " + DataDirLockRefusal(dir));
        return EXIT_FAILURE;
    }

    // Logging outlives the Application, as in src/main.cpp (F29).
    logging::init(dir.filePath("log.txt"));
    auto loggingShutdown = qScopeGuard([] { logging::shutdown(); });
    spdlog::set_level(spdlog::level::info);
    spdlog::flush_on(spdlog::level::info);
    spdlog::info("-------------------------------------------------------------------------------");
    spdlog::info("live_capture: a live run from a test program (#378)");

    Application app(dir, std::make_unique<NetworkManager>());
    Capture capture(app,
                    account,
                    parser.value(option_league),
                    parser.isSet(option_out) ? QDir(parser.value(option_out)).absolutePath()
                                             : QString(),
                    parser.isSet(option_poe2),
                    std::chrono::minutes(parser.value(option_minutes).toInt()));
    a.exec();
    return capture.succeeded() ? EXIT_SUCCESS : EXIT_FAILURE;
}
