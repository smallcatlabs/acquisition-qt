// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

// A user store the session cannot use (#295), on the real Application
// (appfixture.h). One scenario per process.

#include <QTest>

#include <QLabel>
#include <QPushButton>
#include <QSqlDatabase>
#include <QSqlQuery>

#include <spdlog/sinks/dist_sink.h>
#include <spdlog/spdlog.h>

#include "appfixture.h"
#include "testsuite.h"

class AppUserStoreTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void cleanupTestCase();

    void newerStoreIsRefusedAtLogin();
    void unreadableStoreIsRefusedAtLogin();

private:
    std::shared_ptr<spdlog::logger> m_main_logger;
    std::shared_ptr<spdlog::sinks::dist_sink_mt> m_sink_hub;
};

namespace {

    QString userStorePath(const AppFixture &f)
    {
        return QDir(f.dir.filePath("data"))
            .filePath(QString("userstore-%1.db").arg(AppFixture::kAccount));
    }

    // Runs `statements` on the user store through a connection of the
    // test's own, and returns the first column of the last one's first row.
    QVariant onStore(const AppFixture &f, const QStringList &statements)
    {
        QVariant answer;
        {
            QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", "appuserstore-test");
            db.setDatabaseName(userStorePath(f));
            if (!db.open()) {
                qFatal("onStore: cannot open the user store");
            }
            QSqlQuery q(db);
            for (const QString &sql : statements) {
                if (!q.exec(sql)) {
                    qFatal("onStore: %s failed", qPrintable(sql));
                }
            }
            if (q.next()) {
                answer = q.value(0);
            }
            db.close();
        }
        QSqlDatabase::removeDatabase("appuserstore-test");
        return answer;
    }

} // namespace

void AppUserStoreTest::initTestCase()
{
    // The log panel attaches its sink through the hub logging::init installs
    // on the main logger (F42), so the test's logger needs one too.
    m_main_logger = std::make_shared<spdlog::logger>("main");
    m_sink_hub = std::make_shared<spdlog::sinks::dist_sink_mt>();
    m_main_logger->sinks().push_back(m_sink_hub);
    spdlog::register_logger(m_main_logger);
}

void AppUserStoreTest::cleanupTestCase()
{
    spdlog::drop("main");
}

namespace {

    QByteArray fileBytes(const QString &path)
    {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) {
            qFatal("fileBytes: cannot read %s", qPrintable(path));
        }
        return file.readAll();
    }

    // Every request made to the API, but the login dialog's league list.
    QStringList apiRequestsBeyondLeagues(const AppFixture &fixture)
    {
        QStringList found;
        for (const ScriptedNetwork::Request &request : fixture.network->requests()) {
            if ((request.url.host() == "api.pathofexile.com")
                && !request.url.path().startsWith("/leagues")) {
                found << request.url.toString();
            }
        }
        return found;
    }

    template<typename T>
    T &child(QWidget &parent, const char *name)
    {
        auto *found = parent.findChild<T *>(name);
        if (!found) {
            qFatal("no child named %s", name);
        }
        return *found;
    }

    // Logs in to the fixture's account, whose store cannot be used, and
    // checks that the login is refused as the user is told: no session, no
    // request to the API, no byte of the store written, and the dialog still
    // up, saying `said`, with Login offered again.
    void checkLoginRefused(AppFixture &fixture, const QString &said)
    {
        QVERIFY(QTest::qWaitFor([&] { return fixture.access().gameDataLoaded(); }, 10000));
        const QByteArray before = fileBytes(userStorePath(fixture));
        LoginDialog &dialog = fixture.access().login();
        QVERIFY(dialog.isVisible());

        fixture.logIn();

        QVERIFY(!fixture.access().hasSession());
        QVERIFY(dialog.isVisible());
        auto &error = child<QLabel>(dialog, "errorLabel");
        QVERIFY(!error.isHidden());
        QCOMPARE(error.text(), said);
        QCOMPARE(child<QPushButton>(dialog, "loginButton").text(), QString("Login"));
        // A session would ask for something once the limiter's spacing
        // between sends had passed.
        QTest::qWait(1000);
        QCOMPARE(apiRequestsBeyondLeagues(fixture).join(' '), QString());
        QCOMPARE(fileBytes(userStorePath(fixture)), before);
        QCOMPARE(fixture.dialogs.join('\n'), QString());
    }

} // namespace

// #295: a store a newer build wrote is not this build's to read or write.
// The session is not started on it, and the user is told to run that build.
// Closing the dialog then leaves no window, and the application quits.
void AppUserStoreTest::newerStoreIsRefusedAtLogin()
{
    AppFixture fixture([](AppFixture &f) { onStore(f, {"PRAGMA user_version = 4"}); });
    checkLoginRefused(fixture,
                      "The data for this account was written by a newer version of Acquisition, "
                      "which this version cannot use. Please run that version or a later one. "
                      "The file is "
                          + QDir::toNativeSeparators(userStorePath(fixture)));
    QCOMPARE(onStore(fixture, {"PRAGMA user_version"}).toInt(), 4);

    // With the dialog closed no window is left, so the application quits
    // (quitOnLastWindowClosed; the signal itself comes only from exec()).
    QVERIFY(QApplication::quitOnLastWindowClosed());
    QVERIFY(fixture.access().login().close());
    QStringList visible;
    for (const QWidget *window : QApplication::topLevelWidgets()) {
        if (window->isVisible()) {
            visible << window->metaObject()->className();
        }
    }
    QCOMPARE(visible.join(' '), QString());
    QVERIFY(!fixture.access().hasSession());
}

// #295: a store that is not a database at all cannot be opened. The user is
// told so and pointed at the log, and can log in as another account.
void AppUserStoreTest::unreadableStoreIsRefusedAtLogin()
{
    AppFixture fixture([](AppFixture &f) {
        QFile file(userStorePath(f));
        if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)
            || (file.write(QByteArray(4096, 'x')) != 4096)) {
            qFatal("unreadableStoreIsRefusedAtLogin: cannot overwrite the store");
        }
    });
    checkLoginRefused(fixture,
                      "The data for this account could not be opened or read; the log says why. "
                      "The file is "
                          + QDir::toNativeSeparators(userStorePath(fixture)));

    // Another account's store opens, and its session starts.
    emit fixture.access().login().LoginComplete(
        makeTestIdentity("OtherAccount#1111", AppFixture::kRealm, AppFixture::kLeague));
    QVERIFY(fixture.access().hasSession());
    QCOMPARE(fixture.access().identity().account(), QString("OtherAccount#1111"));
    QVERIFY(!fixture.access().login().isVisible());
    QVERIFY(fixture.window().isVisible());
}

ACQ_TEST_GUI_SCENARIO_MAIN(AppUserStoreTest)
#include "tst_appuserstore.moc"
