// SPDX-License-Identifier: GPL-3.0-or-later

// The scenario runner (docs/design/scenario-harness.md): one compiled
// interpreter for scenarios written as text files, on the real Application
// (appfixture.h). A prototype, beside the suites it could come to replace.
//
//   acq_tests scenario <file.scenario> [--trace[=<directory>]] [--update]
//   acq_tests scenario <directory>     runs each file of it, a process each
//
// A file is read a line at a time. A line does something (`select Viper
// Suit`), or is a checkpoint (`check tree`) followed by the lines it expects,
// each after a `|`. Lines that begin with `#` are comments. tests/scenarios
// has the files and README.md there the words.
//
// A plain run prints one line, PASS or FAIL, and for a failure the line of
// the file and the first lines that differ. --trace (or ACQ_SCENARIO_TRACE)
// prints every step with what the window shows after it, every request and
// every line logged, and saves a picture of the window after each step when
// a directory is named. --update (or ACQ_UPDATE_GOLDEN, as for tst_golden)
// rewrites the expected lines of the file with what is shown now.
//
// One file per process, as for every scenario that builds a session
// (appfixture.h says why): the runner refuses more than one.

#include <QAbstractItemModelTester>
#include <QClipboard>
#include <QDeadlineTimer>
#include <QDesktopServices>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QNetworkCookie>
#include <QNetworkCookieJar>
#include <QPointer>
#include <QProcess>
#include <QPushButton>
#include <QTest>

#include <cstdio>
#include <mutex>
#include <thread>

#include <spdlog/sinks/callback_sink.h>
#include <spdlog/sinks/dist_sink.h>
#include <spdlog/spdlog.h>

#include "appfixture.h"
#include "datastore/sqlitedatastore.h"
#include "testsuite.h"
#include "util/oauthtoken.h"
#include "viewtranscript.h"

// Stands in for the user's browser: QDesktopServices hands it every http and
// https address the application asks to open, and it opens nothing.
class ScenarioBrowser : public QObject
{
    Q_OBJECT
public:
    QStringList opened;
public slots:
    void open(const QUrl &url) { opened << url.toString(); }
};

namespace {

    constexpr const char *kTokenUrl = "https://www.pathofexile.com/oauth/token";

    // A file a `restart` leaves in the data directory it hands on. The next
    // process takes over, and removes at its end, only a directory that
    // holds it: never one that somebody named on the command line.
    constexpr const char *kHandedOn = "scenario-handed-on";

    // Everything logged while the scenario runs, the application's log and
    // Qt's own messages; and of it the lines that fail a scenario: an error
    // the application logged, and what the model tester found.
    std::mutex g_log_mutex;
    QStringList g_log;
    QStringList g_errors;
    bool g_print_log = false;

    // `said`: worth a line of a trace, which leaves the debug lines out.
    void appendLog(const QString &line, bool error, bool said)
    {
        const std::lock_guard lock(g_log_mutex);
        g_log << line;
        if (error) {
            g_errors << line;
        }
        if (g_print_log && said) {
            std::fprintf(stderr, "      log: %s\n", qPrintable(line));
        }
    }

    void captureQtMessage(QtMsgType, const QMessageLogContext &context, const QString &message)
    {
        // QAbstractItemModelTester reports through this category.
        const bool tester = context.category && (qstrcmp(context.category, "qt.modeltest") == 0);
        appendLog("qt: " + message, tester, true);
    }

    struct Options
    {
        bool trace = false;
        QString trace_dir; // pictures go here, when named
        bool update = false;
        int timeout_ms = 30000; // how long a checkpoint or a wait may take
        // For the process that goes on after a `restart`: the line to go on
        // from, counted in lines that do something, and the data directory
        // the process before it left.
        qsizetype from = 0;
        QString data;
        // To start that process: this one's suite name and flags.
        QString suite;
        QStringList flags;
    };

    // One line of the file that does something: where it is, its first word
    // and the rest, and for a checkpoint the lines the file expects.
    struct Step
    {
        qsizetype line = 0; // counted from 0
        QString text;
        QString verb;
        QString rest;
        QStringList expected = {};
        QStringList shown = {}; // what an update writes in their place
    };

    // The lines that differ, the file's as "-" and the window's as "+".
    QString difference(const QStringList &expected, const QStringList &shown)
    {
        QStringList changes = viewTranscriptChanges(expected, shown, {});
        const qsizetype count = changes.size();
        if (count > 12) {
            changes = changes.first(12);
            changes << QString("... and %1 more lines").arg(count - 12);
        }
        return "(- the file, + now)\n" + changes.join('\n');
    }

    // The reply for a tab with the item named `name` taken out of it.
    QByteArray withoutItem(const AppFixture::Tab &tab, const QString &name)
    {
        QJsonObject stash = QJsonDocument::fromJson(tab.reply).object();
        QJsonArray kept;
        for (const QJsonValue &item : stash.value("items").toArray()) {
            if (item.toObject().value("name").toString() != name) {
                kept.append(item);
            }
        }
        stash.insert("items", kept);
        return QJsonDocument(stash).toJson(QJsonDocument::Compact);
    }

    // The rate-limit headers the scripted API sends with every reply, as
    // AppFixture's own answers carry them: one rule with room to spare.
    QList<QNetworkReply::RawHeaderPair> apiHeaders(const QByteArray &policy)
    {
        return {{"X-Rate-Limit-Policy", policy},
                {"X-Rate-Limit-Rules", "Account"},
                {"X-Rate-Limit-Account", "30:10:60"},
                {"X-Rate-Limit-Account-State", "1:10:0"},
                {"Date", httpDateNow()}};
    }

    // A token the scenario names: invented, and recognisable in a log.
    QString tokenPart(const QString &name, const QString &part)
    {
        return QString("fake-%1-%2-token").arg(name, part);
    }

    // The token `name` as the token endpoint grants it. No reply of that
    // endpoint was ever captured; tst_applogin.cpp says what this shape is
    // taken from.
    QByteArray grantedToken(const QString &name)
    {
        return QJsonDocument(
                   QJsonObject{{"access_token", tokenPart(name, "access")},
                               {"expires_in", 36000},
                               {"token_type", "bearer"},
                               {"scope", "account:leagues account:characters account:stashes"},
                               {"username", AppFixture::kAccount},
                               {"sub", "00000000-0000-4000-8000-000000000000"},
                               {"refresh_token", tokenPart(name, "refresh")}})
            .toJson(QJsonDocument::Compact);
    }

    QString globalStorePath(const AppFixture &fixture)
    {
        return fixture.dir.filePath("data/" + SqliteDataStore::MakeFilename("", ""));
    }

    class Scenario
    {
    public:
        Scenario(const QString &path, const Options &options)
            : m_path(path)
            , m_options(options)
        {
            QDesktopServices::setUrlHandler("https", &m_browser, "open");
            QDesktopServices::setUrlHandler("http", &m_browser, "open");
        }

        ~Scenario()
        {
            QDesktopServices::unsetUrlHandler("https");
            QDesktopServices::unsetUrlHandler("http");
        }

        // Runs the file. Empty when it passed; otherwise what to print.
        QString run()
        {
            QFile file(m_path);
            if (!file.open(QIODevice::ReadOnly)) {
                return "cannot read " + m_path;
            }
            m_lines = QString::fromUtf8(file.readAll()).split('\n');
            file.close();
            for (qsizetype i = 0; i < m_lines.size(); ++i) {
                const QString text = m_lines[i].trimmed();
                if (text.startsWith('|')) {
                    if (m_steps.empty() || (m_steps.back().verb != "check")) {
                        return at(i, text, "expected lines follow a check");
                    }
                    m_steps.back().expected << text.mid(text.startsWith("| ") ? 2 : 1);
                } else if (!text.isEmpty() && !text.startsWith('#')) {
                    m_steps.push_back({.line = i,
                                       .text = text,
                                       .verb = text.section(' ', 0, 0),
                                       .rest = text.section(' ', 1).trimmed()});
                }
            }
            for (Step &step : m_steps) {
                step.shown = step.expected;
            }

            if (!m_options.data.isEmpty()) {
                // The start after a `restart`: over what the process before
                // this one left, with a new script.
                m_fixture = std::make_unique<AppFixture>([this](AppFixture &f) {
                    if (!QDir(f.dir.path()).removeRecursively()
                        || !QDir().rename(m_options.data, f.dir.path())
                        || !QFile::remove(f.dir.filePath(kHandedOn))) {
                        qFatal("scenario: cannot take over %s", qPrintable(m_options.data));
                    }
                });
            }
            for (qsizetype i = 0; i < qsizetype(m_steps.size()); ++i) {
                Step &step = m_steps[i];
                if (i < m_options.from) {
                    declare(step, step.rest);
                    continue;
                }
                if (m_options.trace) {
                    std::fprintf(stderr,
                                 "%4lld  %s\n",
                                 qlonglong(step.line + 1),
                                 qPrintable(step.text));
                }
                QString problem = (step.text == "restart") ? restart(i) : act(step);
                if (m_handed_on) {
                    return problem;
                }
                if (problem.isEmpty()) {
                    watchSession();
                    problem = brokenRules();
                }
                if (m_options.trace) {
                    trace(step);
                }
                if (!problem.isEmpty()) {
                    return at(step.line, step.text, problem);
                }
            }
            const QString problem = endRules();
            if (!problem.isEmpty()) {
                return at(m_lines.size() - 1, "the end", problem);
            }
            return m_options.update ? rewrite() : QString();
        }

    private:
        QString at(qsizetype line, const QString &text, const QString &problem) const
        {
            return QString("%1:%2: %3\n%4").arg(m_path).arg(line + 1).arg(text, problem);
        }

        // --- what a line does ---

        QString act(Step &step)
        {
            const QString &verb = step.verb;
            // A secret is written by its name, `answer <session id>`.
            QString rest = step.rest;
            for (const auto &[name, value] : m_secrets) {
                rest.replace("<" + name + ">", value);
            }
            if (declare(step, rest)) {
                return {};
            }
            if (verb == "expect") {
                // `expect log <text>`: an error line the scenario is about.
                if (!rest.startsWith("log ")) {
                    return "expect is followed by `log` and a text";
                }
                m_expected_errors << rest.mid(4);
                return {};
            }
            if ((verb == "serve") && rest.startsWith("token ")) {
                // The token endpoint grants this token from now on.
                const QString name = rest.mid(6);
                const auto serve = [name](AppFixture &f) {
                    f.network->answer(kTokenUrl,
                                      {.body = grantedToken(name),
                                       .headers = {{"Content-Type", "application/json"},
                                                   {"X-Rate-Limit-Policy", "token-request-limit"},
                                                   {"X-Rate-Limit-Rules", "Ip"},
                                                   {"X-Rate-Limit-Ip", "60:30:30"},
                                                   {"X-Rate-Limit-Ip-State", "1:30:0"}}});
                };
                if (m_fixture) {
                    serve(*m_fixture);
                } else {
                    m_given.push_back(serve);
                }
                return {};
            }
            if (!m_fixture) {
                return given(step);
            }
            AppFixture &f = *m_fixture;
            if (verb == "check") {
                return check(step);
            }
            if ((verb == "login") && rest.isEmpty()) {
                // What the login dialog does once the user is authenticated
                // and presses Login; then what the store holds is loaded,
                // which begins some turns of the event loop later.
                f.logIn();
                if (!f.access().hasSession()) {
                    return "the login was refused";
                }
                bool loaded = false;
                const ItemsManager &items = f.access().itemsManager();
                const auto connection = QObject::connect(&items,
                                                         &ItemsManager::ItemsRefreshed,
                                                         &items,
                                                         [&loaded](bool initial) {
                                                             loaded |= initial;
                                                         });
                (void) QTest::qWaitFor([&] { return loaded; }, m_options.timeout_ms);
                QObject::disconnect(connection);
                return loaded ? QString() : "the stored items did not load";
            }
            if (verb == "click") {
                QPushButton *button = nullptr;
                const bool ready = QTest::qWaitFor(
                    [&] {
                        button = nullptr;
                        for (QWidget *widget : QApplication::allWidgets()) {
                            auto *candidate = qobject_cast<QPushButton *>(widget);
                            if (candidate && candidate->isVisible() && (candidate->text() == rest)) {
                                button = candidate;
                            }
                        }
                        return button && button->isEnabled();
                    },
                    m_options.timeout_ms);
                if (!ready) {
                    return button ? "the button is not enabled"
                                  : "no button with this text is shown";
                }
                button->click();
                return {};
            }
            if (verb == "choose") {
                const qsizetype in = rest.lastIndexOf(" in ");
                QComboBox *list = (in < 0) ? nullptr : listNamed(rest.mid(in + 4));
                if (!list) {
                    return "choose <entry> in <list>: no such list";
                }
                int index = -1;
                (void) QTest::qWaitFor(
                    [&] {
                        index = list->findText(rest.first(in));
                        return index >= 0;
                    },
                    m_options.timeout_ms);
                if (index < 0) {
                    return "the list has no such entry";
                }
                list->setCurrentIndex(index);
                emit list->activated(index);
                return {};
            }
            if (!f.access().hasSession()) {
                return "nobody has logged in yet";
            }
            if (verb == "expand") {
                (rest == "all") ? f.tree().expandAll() : f.tree().expand(f.row(rest));
            } else if (verb == "collapse") {
                (rest == "all") ? f.tree().collapseAll() : f.tree().collapse(f.row(rest));
            } else if (verb == "select") {
                f.select(rest);
            } else if ((verb == "type") || (verb == "clear")) {
                // `type 7 in price`, `clear Item Level min`: what the box
                // holds is replaced, as by a user who selects it all first.
                const qsizetype in = rest.lastIndexOf(" in ");
                const QString field = (verb == "clear") ? rest : rest.mid(in + 4);
                if ((verb == "type") && (in < 0)) {
                    return "type <text> in <field>";
                }
                if (field == "price") {
                    m_box = &f.priceBox();
                } else if (field.endsWith(" min") || field.endsWith(" max")) {
                    const auto boxes = f.numberBoxes(field.chopped(4));
                    m_box = field.endsWith(" min") ? boxes.first() : boxes.last();
                } else {
                    return "the fields are `price`, `<filter> min` and `<filter> max`";
                }
                if (!m_box->isEnabled()) {
                    return "the box is not enabled";
                }
                m_box->selectAll();
                if (verb == "clear") {
                    QTest::keyClick(m_box, Qt::Key_Backspace);
                } else {
                    QTest::keyClicks(m_box, rest.first(in));
                }
            } else if (step.text == "press enter") {
                if (!m_box) {
                    return "nothing was typed in";
                }
                QTest::keyClick(m_box, Qt::Key_Return);
            } else if ((verb == "open") && rest.startsWith("group ")) {
                f.openGroup(rest.mid(6));
            } else if (verb == "answer") {
                // For the dialog the next menu item opens to ask for a text.
                m_answer = rest;
            } else if (verb == "menu") {
                if (m_answer) {
                    const QString answer = *std::exchange(m_answer, std::nullopt);
                    if (!f.answerMenuDialog(rest, answer)) {
                        return "no dialog took the answer";
                    }
                } else {
                    f.menuAction(rest).trigger();
                }
            } else if (verb == "refresh") {
                // `refresh Refresh checked tabs`: the menu item, and then the
                // wait for the refresh's one terminal event.
                f.menuAction(rest).trigger();
                return wait("refresh");
            } else if ((verb == "hold") && rest.startsWith("stash ")) {
                // `hold stash 3`: the reply for that tab is kept back until
                // `release`, for a scenario that looks at the window while a
                // refresh is on its way.
                const size_t tab = rest.mid(6).toUInt();
                if ((tab < 1) || (tab > f.tabs.size())) {
                    return "hold stash <1 to 3>";
                }
                const QString url = f.apiUrl(
                    QString("/stash/%1/%2").arg(f.kLeague, f.tabs[tab - 1].id));
                const QByteArray body = "{\"stash\":" + f.tabs[tab - 1].reply + "}";
                // Only the tab's own reply, not the probe before it, and only
                // until `release`: after it the fixture answers again.
                const auto on = std::make_shared<bool>(true);
                f.network->answer(
                    [url, body, on](QNetworkAccessManager::Operation op,
                                    const QUrl &asked) -> std::optional<ScriptedNetwork::Answer> {
                        if (!*on || (op != QNetworkAccessManager::GetOperation)
                            || (asked.toString() != url)) {
                            return std::nullopt;
                        }
                        return ScriptedNetwork::Answer{.body = body,
                                                       .headers = apiHeaders("stash-request-limit"),
                                                       .hold = true};
                    });
                m_holds.push_back({url, f.network->requests().size(), on});
            } else if (step.text == "release") {
                for (const Hold &hold : std::exchange(m_holds, {})) {
                    *hold.on = false;
                }
                if (f.network->release() == 0) {
                    return "no reply was kept back";
                }
            } else if (verb == "serve") {
                return serve(rest);
            } else if (verb == "wait") {
                return wait(rest);
            } else {
                return "no such word; tests/scenarios/README.md lists them";
            }
            return {};
        }

        // The lines before `start`: what the application starts over.
        QString given(const Step &step)
        {
            const QString &rest = step.rest;
            if ((step.verb == "start") && rest.isEmpty()) {
                m_fixture = std::make_unique<AppFixture>([this](AppFixture &f) {
                    for (const auto &line : m_given) {
                        line(f);
                    }
                });
            } else if (step.verb == "setting") {
                // `setting league Standard`: a line of settings.ini.
                m_given.push_back([rest](AppFixture &f) {
                    QSettings settings(f.dir.filePath("settings.ini"), QSettings::IniFormat);
                    settings.setValue(rest.section(' ', 0, 0), rest.section(' ', 1));
                });
            } else if ((step.verb == "stored") && rest.startsWith("token ")) {
                // A token an earlier run stored, the way OAuthManager does.
                const QString name = rest.mid(6);
                m_given.push_back([name](AppFixture &f) {
                    const QVariantMap fields
                        = QJsonDocument::fromJson(grantedToken(name)).object().toVariantMap();
                    SqliteDataStore(globalStorePath(f))
                        .Set(DataStore::ReplaceOnly::OAuthToken,
                             serializeTestToken(OAuthToken::fromTokens(fields)));
                });
            } else if (step.text == "empty store") {
                // No account data: what is shown later came by a refresh.
                m_given.push_back([](AppFixture &f) {
                    if (!QDir(f.dir.filePath("data")).removeRecursively()) {
                        qFatal("scenario: cannot empty the data directory");
                    }
                });
            } else {
                return "before `start` come `empty store`, `setting`, `stored token`, `serve "
                       "token` "
                       "and `secret`";
            }
            return {};
        }

        QString serve(const QString &what)
        {
            AppFixture &f = *m_fixture;
            if (what == "forum") {
                f.serveForum();
                return {};
            }
            if (what == "forum signed out") {
                // The forum as it answers a session id that is not logged
                // in: the captured page headed "Login Required" (#362) in
                // place of the thread's edit page.
                f.serveForum();
                f.network->answer(f.forumEditUrl(),
                                  {.body = f.readFixture("forum/login-required.html")});
                return {};
            }
            // `serve stash 2 without Sol Buckle`, `serve stash 2 as "text"`,
            // `serve stash 2`: the tab's own reply again.
            const QStringList words = what.split(' ');
            const size_t tab = (words.size() < 2) ? 0 : words[1].toUInt();
            if ((words[0] != "stash") || (tab < 1) || (tab > f.tabs.size())) {
                return "serve forum, or serve stash <1 to 3> [without <item> | as <text>]";
            }
            const AppFixture::Tab &served = f.tabs[tab - 1];
            const QString how = what.section(' ', 2, 2);
            const QString rest = what.section(' ', 3);
            if (how.isEmpty()) {
                f.serveStash(served.id, served.reply);
            } else if (how == "as") {
                f.serveStash(served.id, rest.toUtf8());
            } else if (how == "without") {
                const QByteArray reply = withoutItem(served, rest);
                if (reply.size()
                    == QJsonDocument::fromJson(served.reply).toJson(QJsonDocument::Compact).size()) {
                    return "the tab has no such item";
                }
                f.serveStash(served.id, reply);
            } else {
                return "serve stash <n> [without <item> | as <text>]";
            }
            return {};
        }

        // `wait 1000 ms`, on the real clock (the design note, "Time");
        // `wait status <text>`, until the status bar says it; or
        // `wait refresh`, until a refresh no line has waited for has ended.
        QString wait(const QString &what)
        {
            if (what == "held") {
                // Until every reply told to be kept back has been asked for.
                const bool asked = QTest::qWaitFor(
                    [&] {
                        const auto &requests = m_fixture->network->requests();
                        return std::ranges::all_of(m_holds, [&](const Hold &hold) {
                            return std::ranges::any_of(
                                requests.begin() + qsizetype(hold.from),
                                requests.end(),
                                [&](const ScriptedNetwork::Request &asked) {
                                    return (asked.op == QNetworkAccessManager::GetOperation)
                                           && (asked.url.toString() == hold.url);
                                });
                        });
                    },
                    m_options.timeout_ms);
                return asked ? QString() : "a reply to keep back was never asked for";
            }
            if (what == "refresh") {
                const bool ended = QTest::qWaitFor([&] { return m_refreshes.size() > m_awaited; },
                                                   m_options.timeout_ms);
                m_awaited = m_refreshes.size();
                return ended ? QString() : "no refresh ended";
            }
            if (what.startsWith("status ")) {
                const QString text = what.mid(7);
                return QTest::qWaitFor([&] { return m_fixture->statusText().contains(text); },
                                       m_options.timeout_ms)
                           ? QString()
                           : "the status bar says: " + m_fixture->statusText();
            }
            if (!what.endsWith(" ms") || (what.chopped(3).toInt() <= 0)) {
                return "wait <n> ms, wait status <text>, wait refresh, or wait held";
            }
            QTest::qWait(what.chopped(3).toInt());
            return {};
        }

        // --- what a checkpoint prints ---

        // A checkpoint passes once what is shown is what the file expects,
        // which it may take a moment to become. An update takes what is shown
        // once it has stopped changing.
        QString check(Step &step)
        {
            if (!observe(step.rest)) {
                return "no such thing to check; tests/scenarios/README.md lists them";
            }
            if (m_options.update) {
                step.shown = *observe(step.rest);
                QElapsedTimer unchanged;
                unchanged.start();
                const QDeadlineTimer deadline(m_options.timeout_ms);
                while ((unchanged.elapsed() < 500) && !deadline.hasExpired()) {
                    QTest::qWait(20);
                    if (const QStringList now = *observe(step.rest); now != step.shown) {
                        step.shown = now;
                        unchanged.restart();
                    }
                }
            } else if (!QTest::qWaitFor(
                           [&] {
                               step.shown = *observe(step.rest);
                               return step.shown == step.expected;
                           },
                           m_options.timeout_ms)) {
                return difference(step.expected, step.shown);
            }
            if (m_total >= 0) {
                m_seen[step.rest] = m_total;
            }
            if ((step.rest == "tree") || (step.rest == "rows")) {
                m_printed[step.rest] = step.shown;
            }
            return {};
        }

        // The part of a list that grows (requests, dialogs) which no earlier
        // checkpoint of the same thing has printed.
        QStringList since(const QString &aspect, const QStringList &all)
        {
            m_total = all.size();
            return all.mid(m_seen.value(aspect));
        }

        std::optional<QStringList> observe(const QString &aspect)
        {
            m_total = -1;
            std::optional<QStringList> lines = observed(aspect);
            if (lines) {
                for (QString &line : *lines) {
                    for (const auto &[name, value] : m_secrets) {
                        line.replace(value, "<" + name + ">");
                    }
                    line.replace('\n', "\\n");
                    while (line.endsWith(' ')) {
                        line.chop(1);
                    }
                }
            }
            return lines;
        }

        std::optional<QStringList> observed(const QString &aspect)
        {
            AppFixture &f = *m_fixture;
            const QString word = aspect.section(' ', 0, 0);
            const QString rest = aspect.section(' ', 1);
            const bool session = f.access().hasSession();

            // Any time: the network, the dialogs, the browser, the login.
            if (aspect == "api") {
                return since(aspect, f.apiRequests());
            }
            if (aspect == "website") {
                QStringList found;
                for (const ScriptedNetwork::Request &request : f.network->requests()) {
                    if (request.url.host() == "www.pathofexile.com") {
                        found << verbOf(request) + ' '
                                     + request.url.toString(QUrl::RemoveScheme
                                                            | QUrl::RemoveAuthority);
                    }
                }
                return since(aspect, found);
            }
            if ((word == "post") || (aspect == "token posts")) {
                // `post hash content`: those fields of each form posted to
                // the forum. `token posts`: every field of each form posted
                // to the token endpoint, on one line.
                const bool forum = (word == "post");
                QList<QByteArray> forms;
                for (const ScriptedNetwork::Request &request : f.network->requests()) {
                    if ((request.op == QNetworkAccessManager::PostOperation)
                        && (request.url.toString() == (forum ? f.forumEditUrl() : kTokenUrl))) {
                        forms << request.body;
                    }
                }
                QStringList found;
                for (const QByteArray &form : forms.mid(m_seen.value(aspect))) {
                    QStringList fields;
                    for (const QByteArray &pair : form.split('&')) {
                        const QByteArray name = pair.first(qMax(pair.indexOf('='), 0));
                        if (!forum || rest.split(' ').contains(QString::fromUtf8(name))) {
                            fields << QString::fromUtf8(name) + '='
                                          + AppFixture::formField(form, name);
                        }
                    }
                    found << (forum ? fields : QStringList{fields.join("  ")});
                    for (const char unencoded : {'[', ']', '"', ' ', '\''}) {
                        if (forum && form.contains(unencoded)) {
                            found << "! the form holds an unencoded character";
                            break;
                        }
                    }
                }
                m_total = forms.size();
                return found;
            }
            if (aspect == "dialogs") {
                return since(aspect, f.dialogs);
            }
            if (aspect == "browser") {
                return since(aspect, m_browser.opened);
            }
            if (aspect == "clipboard") {
                return QApplication::clipboard()->text().split('\n');
            }
            if (aspect == "cookie") {
                // The session id the network would send to the website.
                for (const QNetworkCookie &cookie :
                     f.network->cookieJar()->cookiesForUrl(QUrl(f.forumEditUrl()))) {
                    if (cookie.name() == "POESESSID") {
                        return QStringList{"POESESSID=" + QString::fromUtf8(cookie.value())};
                    }
                }
                return QStringList{"(no POESESSID cookie)"};
            }
            if (aspect == "stored token") {
                // Read from a thread of its own: SqliteDataStore names its
                // connection by file and thread, and the application's store
                // holds that name on this thread.
                QString stored;
                std::thread([&] {
                    stored = SqliteDataStore(globalStorePath(f))
                                 .Get(DataStore::ReplaceOnly::OAuthToken);
                }).join();
                const auto token = json::readOAuthToken(stored.toUtf8());
                if (stored.isEmpty() || !token) {
                    return QStringList{"(none)"};
                }
                return QStringList{"account " + token->username,
                                   "access " + token->access_token.reveal(),
                                   "refresh " + token->refresh_token.reveal()};
            }
            if (aspect == "login") {
                const LoginDialog &dialog = f.access().login();
                return QStringList{
                    "button: " + dialog.findChild<QPushButton *>("authenticateButton")->text(),
                    "says: " + dialog.findChild<QLabel *>("authenticateLabel")->text(),
                    "error: " + dialog.findChild<QLabel *>("errorLabel")->text(),
                    "realm: " + entries(*dialog.findChild<QComboBox *>("realmComboBox")),
                    "league: " + entries(*dialog.findChild<QComboBox *>("leagueComboBox")),
                    QString("Login: ")
                        + (dialog.findChild<QPushButton *>("loginButton")->isEnabled() ? "on"
                                                                                       : "off"),
                };
            }
            if (aspect == "session") {
                QStringList lines;
                if (session) {
                    const SessionIdentity &who = f.access().identity();
                    lines << QString("account %1, realm %2, league %3")
                                 .arg(who.account(), who.realm(), who.league());
                } else {
                    lines << "(no session)";
                }
                const QSettings &saved = f.access().settings();
                lines << QString("saved: account %1, realm %2, league %3")
                             .arg(saved.value("account").toString(),
                                  saved.value("realm").toString(),
                                  saved.value("league").toString());
                lines << QString("login window %1, main window %2")
                             .arg(f.access().login().isVisible() ? "shown" : "hidden",
                                  (session && f.window().isVisible()) ? "shown" : "hidden");
                return lines;
            }
            if (word == "list") {
                const QComboBox *list = listNamed(rest);
                return QStringList{list ? entries(*list) : "(no such list)"};
            }
            if (!session) {
                static const QStringList of_the_window{"tree",
                                                       "rows",
                                                       "row",
                                                       "status",
                                                       "refresh",
                                                       "editor",
                                                       "prices",
                                                       "menu"};
                if (of_the_window.contains(word)) {
                    return QStringList{"(no session)"};
                }
                return std::nullopt;
            }

            // In a session: the window.
            if ((word == "tree") || (word == "rows")) {
                // `rows` is the tree without its marks, for a scenario that
                // selects nothing: which row is current at a start depends
                // on whether the items were in when the tree got the focus.
                QStringList lines = viewTranscript(f.tree(), 2);
                for (QString &line : lines) {
                    line = (word == "rows") ? line.mid(2) : line;
                }
                if (rest == "changes") {
                    // Against what the last `check tree`, or `check rows`,
                    // printed in full.
                    return viewTranscriptChanges(m_printed.value(word), lines, {});
                }
                return rest.isEmpty() ? std::optional(lines) : std::nullopt;
            }
            if (word == "row") {
                for (const QString &row : viewTranscript(f.tree(), 2)) {
                    if (row.contains(rest)) {
                        return QStringList{row.mid(2).trimmed()};
                    }
                }
                return QStringList{"(no such row)"};
            }
            if (aspect == "status") {
                // The status bar's message, and its labels that are shown.
                QStringList texts{f.window().statusBar()->currentMessage()};
                for (const QLabel *label : f.window().statusBar()->findChildren<QLabel *>()) {
                    if (label->isVisible()) {
                        texts << label->text();
                    }
                }
                texts.removeAll(QString());
                return texts;
            }
            if (aspect == "refresh") {
                return since(aspect, m_refreshes);
            }
            if (aspect == "editor") {
                const PriceEditorControls editor(f.window());
                const auto shown = [](const QString &name,
                                      const QWidget *widget,
                                      const QString &text) {
                    return QString("%1: %2 (%3)").arg(name, text, widget->isEnabled() ? "on" : "off");
                };
                return QStringList{shown("type", editor.type, editor.type->text()),
                                   shown("currency", editor.currency, editor.currency->text()),
                                   shown("amount", editor.value, editor.value->text())};
            }
            if (aspect == "prices") {
                // What the user store holds on disk, by the names of the scene.
                QStringList lines;
                for (const auto &[id, price] : f.storedItemPrices()) {
                    lines << "item " + nameOf(id) + ": " + price.AsText();
                }
                for (const auto &[id, price] : f.storedTabPrices()) {
                    lines << "tab " + nameOf(id) + ": " + price.AsText();
                }
                lines.sort();
                return lines;
            }
            if (word == "menu") {
                for (const QAction *menu : f.window().menuBar()->actions()) {
                    if (menu->isVisible() && (menu->text() == rest)) {
                        QStringList shown;
                        for (const QAction *action : menu->menu()->actions()) {
                            if (action->isVisible() && !action->isSeparator()) {
                                shown << (action->isChecked() ? "[x] " : "") + action->text();
                            }
                        }
                        return shown;
                    }
                }
                return QStringList{"(no such menu)"};
            }
            return std::nullopt;
        }

        static QString verbOf(const ScriptedNetwork::Request &request)
        {
            return (request.op == QNetworkAccessManager::HeadOperation)   ? "HEAD"
                   : (request.op == QNetworkAccessManager::PostOperation) ? "POST"
                                                                          : "GET";
        }

        // A list's current entry, and its entries when they are few.
        static QString entries(const QComboBox &list)
        {
            QStringList all;
            for (int i = 0; i < list.count(); ++i) {
                all << list.itemText(i);
            }
            return QString("%1 of %2")
                .arg(list.currentText().isEmpty() ? "(nothing)" : list.currentText(),
                     (all.size() > 8) ? QString("%1 entries").arg(all.size()) : all.join(", "));
        }

        // A list by the name its object has, by a short word for it, or by
        // the caption beside it in the search form.
        QComboBox *listNamed(const QString &name) const
        {
            static const QHash<QString, QString> words{{"league", "leagueComboBox"},
                                                       {"realm", "realmComboBox"},
                                                       {"view", "viewComboBox"},
                                                       {"trade league", "tradeLeagueComboBox"}};
            QComboBox *found = nullptr;
            for (QWidget *widget : QApplication::allWidgets()) {
                auto *list = qobject_cast<QComboBox *>(widget);
                const auto *caption = qobject_cast<QLabel *>(widget);
                if (list && (list->objectName() == words.value(name, name))) {
                    found = list;
                } else if (caption && (caption->text() == name) && caption->parentWidget()) {
                    if (auto *beside = caption->parentWidget()->findChild<QComboBox *>()) {
                        found = beside;
                    }
                }
            }
            return found;
        }

        // The name of a tab or an item of the scene, for its id.
        QString nameOf(const QString &id) const
        {
            for (const AppFixture::Tab &tab : m_fixture->tabs) {
                if (tab.id == id) {
                    return tab.name;
                }
                const QJsonObject stash = QJsonDocument::fromJson(tab.reply).object();
                for (const QJsonValue &item : stash.value("items").toArray()) {
                    if (item.toObject().value("id").toString() == id) {
                        const QString name = item.toObject().value("name").toString();
                        return name.isEmpty() ? item.toObject().value("typeLine").toString() : name;
                    }
                }
            }
            return id;
        }

        // --- the rules every scenario is held to ---

        // What a line says must never be logged: `secret session id 0011...`
        // names its last word, printed as <session id>; a line that names a
        // token names its two parts. True for a line that does nothing else.
        bool declare(const Step &step, const QString &rest)
        {
            if (step.verb == "secret") {
                m_secrets.push_back({rest.section(' ', 0, -2), rest.section(' ', -1)});
                return true;
            }
            if (rest.startsWith("token ") && ((step.verb == "stored") || (step.verb == "serve"))) {
                for (const char *part : {"access", "refresh"}) {
                    m_secrets.push_back({rest.mid(6) + ' ' + part, tokenPart(rest.mid(6), part)});
                }
            }
            return false;
        }

        // `restart`: the user quits and starts the application again. A
        // process holds one session, so this one ends here, held to the rules
        // of an end, and a new one goes on with the file over the data
        // directory this one leaves. The script is new, as at `start`.
        QString restart(qsizetype index)
        {
            if (!m_fixture) {
                return "the application was never started";
            }
            QString problem = endRules();
            if (problem.isEmpty() && m_options.update) {
                problem = rewrite();
            }
            if (!problem.isEmpty()) {
                return problem;
            }
            m_fixture->dir.setAutoRemove(false);
            const QString data = m_fixture->dir.path();
            m_fixture.reset();
            if (QFile mark(QDir(data).filePath(kHandedOn)); !mark.open(QIODevice::WriteOnly)) {
                return "cannot mark the data directory for the next process";
            }
            m_handed_on = QProcess::execute(QCoreApplication::applicationFilePath(),
                                            QStringList{m_options.suite,
                                                        m_path,
                                                        QString("--from=%1").arg(index + 1),
                                                        "--data=" + data}
                                                + m_options.flags);
            QDir(data).removeRecursively(); // if the new process did not take it
            return {};
        }

    public:
        // The verdict of the process that went on after a `restart`, which
        // has printed it.
        std::optional<int> handedOn() const { return m_handed_on; }

    private:
        // Once somebody has logged in: the tree's model is checked by Qt's
        // model tester at every change, and is not reset inside a refresh.
        // A search tab has its own model, so the tree's is looked at again
        // after every line.
        void watchSession()
        {
            if (!m_fixture || !m_fixture->access().hasSession()) {
                return;
            }
            ItemsManager &items = m_fixture->access().itemsManager();
            if (!items.property("acq_scenario_watched").toBool()) {
                // How each refresh ends; and from the request to its one
                // terminal event, a refresh is on its way.
                items.setProperty("acq_scenario_watched", true);
                // A refresh the timer asks for is run, or dropped without a
                // word, nearly always because one is on its way already. (One
                // dropped before the first load would leave this set; the
                // sure form of the rule is a check in the product code.)
                QObject::connect(&items, &ItemsManager::UpdateSignal, &items, [this] {
                    m_in_refresh = true;
                });
                QObject::connect(&items, &ItemsManager::AutoUpdateSignal, &items, [this] {
                    m_in_refresh = true;
                });
                QObject::connect(&items,
                                 &ItemsManager::RefreshFinished,
                                 &items,
                                 [this](const RefreshOutcome &outcome) {
                                     m_in_refresh = false;
                                     const auto *completed = std::get_if<CompletedRefresh>(&outcome);
                                     m_refreshes << (!completed ? QString("failed")
                                                     : completed->skipped.empty()
                                                         ? QString("clean")
                                                         : QString("completed, %1 skipped")
                                                               .arg(completed->skipped.size()));
                                 });
            }
            QAbstractItemModel *model = m_fixture->tree().model();
            if (!model || model->property("acq_scenario_watched").toBool()) {
                return;
            }
            model->setProperty("acq_scenario_watched", true);
            new QAbstractItemModelTester(model,
                                         QAbstractItemModelTester::FailureReportingMode::Warning,
                                         model);
            QObject::connect(model, &QAbstractItemModel::modelReset, model, [this] {
                m_resets_in_refresh += m_in_refresh ? 1 : 0;
            });
        }

        // After every line. Empty when every rule holds.
        QString brokenRules()
        {
            QStringList found;
            if (m_fixture) {
                for (const QString &url : m_fixture->network->unanswered()) {
                    found << "a request the script does not answer: " + url;
                }
            }
            const std::lock_guard lock(g_log_mutex);
            for (const auto &[name, value] : m_secrets) {
                if (g_log.join('\n').contains(value)) {
                    found << "the log holds the secret <" + name + ">";
                }
            }
            for (const QString &line : std::exchange(g_errors, {})) {
                const bool expected = std::ranges::any_of(m_expected_errors,
                                                          [&](const QString &text) {
                                                              return line.contains(text);
                                                          });
                if (!expected) {
                    found << "an error was logged: " + line;
                }
            }
            if (std::exchange(m_resets_in_refresh, 0) > 0) {
                found << "the tree's model was reset inside a refresh";
            }
            return found.join('\n');
        }

        // At the end: nothing opened that no checkpoint printed, and the
        // search for secrets in the log would have found one.
        QString endRules()
        {
            if (!m_fixture) {
                return "the scenario never starts the application";
            }
            QStringList found;
            for (const QString &dialog : m_fixture->dialogs.mid(m_seen.value("dialogs"))) {
                found << "a dialog no checkpoint printed: " + dialog;
            }
            for (const QString &url : m_browser.opened.mid(m_seen.value("browser"))) {
                found << "the browser was sent to an address no checkpoint printed: " + url;
            }
            if (!m_secrets.empty()) {
                const QString &control = m_secrets.front().second;
                spdlog::trace("leak check control: {}", control.toStdString());
                const std::lock_guard lock(g_log_mutex);
                if (!g_log.join('\n').contains(control)) {
                    found << "the log is not captured: a logged secret would not be seen";
                }
            }
            return found.join('\n');
        }

        // --- the other modes ---

        // After one line: every request it made, and the status bar and the
        // tree where the line changed them.
        void trace(const Step &step)
        {
            QStringList lines;
            if (m_fixture) {
                const auto &requests = m_fixture->network->requests();
                for (; m_traced < requests.size(); ++m_traced) {
                    lines << "request: " + verbOf(requests[m_traced]) + ' '
                                 + requests[m_traced].url.toString();
                }
                if (m_fixture->access().hasSession()) {
                    const QStringList shown = QStringList{"status: "
                                                          + observed("status")->join(" | ")}
                                              + viewTranscript(m_fixture->tree(), 2);
                    if (shown != m_traced_window) {
                        lines << shown;
                        m_traced_window = shown;
                    }
                    if (!m_options.trace_dir.isEmpty()) {
                        QString name
                            = QString("%1-%2").arg(step.line + 1, 3, 10, QChar('0')).arg(step.text);
                        name.replace(QRegularExpression("[^A-Za-z0-9_.-]"), "_");
                        QDir().mkpath(m_options.trace_dir);
                        m_fixture->window().grab().save(
                            QDir(m_options.trace_dir)
                                .filePath(name.first(qMin(name.size(), 60)) + ".png"));
                    }
                }
            }
            for (const QString &line : lines) {
                std::fprintf(stderr, "      %s\n", qPrintable(line));
            }
        }

        // The file again, with what each checkpoint showed in place of what
        // it expected.
        QString rewrite() const
        {
            QStringList lines;
            auto step = m_steps.begin();
            for (qsizetype i = 0; i < m_lines.size(); ++i) {
                if (m_lines[i].trimmed().startsWith('|')) {
                    continue;
                }
                lines << m_lines[i];
                if ((step != m_steps.end()) && (step->line == i)) {
                    for (const QString &shown : step->shown) {
                        lines << QString("  | " + shown).trimmed().prepend("  ");
                    }
                    ++step;
                }
            }
            if (lines == m_lines) {
                return {};
            }
            QFile file(m_path);
            if (!file.open(QIODevice::WriteOnly) || (file.write(lines.join('\n').toUtf8()) < 0)) {
                return "cannot write " + m_path;
            }
            std::fprintf(stderr, "rewritten: %s\n", qPrintable(m_path));
            return {};
        }

        const QString m_path;
        const Options m_options;
        QStringList m_lines;
        std::vector<Step> m_steps;
        std::vector<std::function<void(AppFixture &)>> m_given;
        std::vector<std::pair<QString, QString>> m_secrets; // name, value
        QStringList m_expected_errors;
        ScenarioBrowser m_browser;
        QHash<QString, qsizetype> m_seen;      // of a list that grows, by what prints it
        qsizetype m_total = -1;                // of the list the last observation read
        QHash<QString, QStringList> m_printed; // the tree, and its rows, as last printed in full
        QStringList m_refreshes;               // how each refresh ended
        qsizetype m_awaited = 0;               // refreshes a line has waited for
        // A reply kept back: its address, how many requests had been made
        // when it was told to be, and whether it still is.
        struct Hold
        {
            QString url;
            size_t from;
            std::shared_ptr<bool> on;
        };
        std::vector<Hold> m_holds;
        QPointer<QLineEdit> m_box; // the one typed in last
        std::optional<QString> m_answer;
        std::optional<int> m_handed_on;
        bool m_in_refresh = false;
        int m_resets_in_refresh = 0;
        size_t m_traced = 0;         // requests the trace has printed
        QStringList m_traced_window; // the status bar and the tree, as it last printed them
        // Last, so it goes first: the application ends before what it uses.
        std::unique_ptr<AppFixture> m_fixture;
    };

    int scenarioMain(const char *name, int argc, char **argv)
    {
        QTEST_MAIN_SETUP()
        QCoreApplication::setApplicationName(QString::fromUtf8(name));
        QTEST_SET_MAIN_SOURCE_PATH

        Options options;
        QString target;
        QStringList flags;
        const QString trace = qEnvironmentVariable("ACQ_SCENARIO_TRACE");
        for (const QString &argument :
             QCoreApplication::arguments().mid(1)
                 + QStringList{trace.isEmpty() ? QString() : "--trace=" + trace,
                               qEnvironmentVariableIsEmpty("ACQ_UPDATE_GOLDEN") ? QString()
                                                                                : "--update"}) {
            if (argument == "--update") {
                options.update = true;
            } else if (argument.startsWith("--from=") || argument.startsWith("--data=")) {
                if (argument.startsWith("--from=")) {
                    options.from = argument.mid(7).toLongLong();
                } else {
                    options.data = argument.mid(7);
                }
                continue;
            } else if (argument.startsWith("--trace")) {
                options.trace = true;
                const QString value = argument.section('=', 1);
                options.trace_dir = (value == "1") ? QString() : value;
            } else {
                target = argument.isEmpty() ? target : argument;
                continue;
            }
            flags << argument;
        }
        options.suite = QString::fromUtf8(name);
        options.flags = flags;
        if (!options.data.isEmpty() && !QFile::exists(QDir(options.data).filePath(kHandedOn))) {
            std::fprintf(stderr,
                         "acq_tests %s: --data is for the process a `restart` starts, and %s is "
                         "not a directory one left\n",
                         name,
                         qPrintable(options.data));
            return 2;
        }
        if (target.isEmpty() || target.startsWith('-')) {
            std::fprintf(stderr,
                         "Usage: acq_tests %s <file.scenario | directory> [--trace[=<directory>]] "
                         "[--update]\n",
                         name);
            return 2;
        }

        if (QFileInfo(target).isDir()) {
            // A process for each file, one after another.
            int failed = 0;
            const QStringList files = QDir(target).entryList({"*.scenario"},
                                                             QDir::Files,
                                                             QDir::Name);
            for (const QString &file : files) {
                failed += (QProcess::execute(QCoreApplication::applicationFilePath(),
                                             QStringList{name, QDir(target).filePath(file)} + flags)
                           != 0);
            }
            std::fprintf(stderr, "%d of %lld scenarios failed\n", failed, qlonglong(files.size()));
            return (failed || files.isEmpty()) ? 1 : 0;
        }

        // The application's logger, built as logging::init builds it (F42):
        // the log panel attaches through the hub, and every level is kept.
        g_print_log = options.trace;
        auto capture = std::make_shared<spdlog::sinks::callback_sink_mt>(
            [](const spdlog::details::log_msg &message) {
                appendLog(QString::fromUtf8(message.payload.data(),
                                            qsizetype(message.payload.size())),
                          message.level >= spdlog::level::err,
                          message.level >= spdlog::level::info);
            });
        auto hub = std::make_shared<spdlog::sinks::dist_sink_mt>();
        const std::vector<spdlog::sink_ptr> sinks{capture, hub};
        auto logger = std::make_shared<spdlog::logger>("main", sinks.begin(), sinks.end());
        logger->set_level(spdlog::level::trace);
        spdlog::register_logger(logger);
        spdlog::set_default_logger(logger);
        qInstallMessageHandler(captureQtMessage);

        QElapsedTimer clock;
        clock.start();
        QString problem;
        {
            Scenario scenario(target, options);
            problem = scenario.run();
            if (scenario.handedOn()) {
                return *scenario.handedOn();
            }
        }
        if (problem.isEmpty()) {
            std::fprintf(stderr,
                         "PASS  %s (%lld ms)\n",
                         qPrintable(target),
                         qlonglong(clock.elapsed()));
            return 0;
        }
        std::fprintf(stderr,
                     "FAIL  %s\n%s --trace prints every step, --update takes what is shown now.\n",
                     qPrintable(problem),
                     options.trace ? "" : "Run it again by hand (tests/scenarios/README.md):");
        return 1;
    }

    const acq_test::Registrar registrar(__FILE__, scenarioMain, true);

} // namespace

#include "scenario.moc"
