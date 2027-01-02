// SPDX-License-Identifier: GPL-3.0-or-later

// The driver (appdriver.h): the scenario language, a line at a time, on the
// application of appfixture.h. tests/scenarios/README.md has the words as a
// person reads them; the two tables below are what is dispatched on.

#include "appdriver.h"

#include <QAbstractItemModelTester>
#include <QClipboard>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDesktopServices>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLocalSocket>
#include <QNetworkCookie>
#include <QNetworkCookieJar>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QRegularExpression>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QStatusBar>
#include <QTabBar>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>
#include <QTreeWidget>
#include <QUrlQuery>

#include <algorithm>
#include <map>
#include <mutex>

#include <spdlog/sinks/callback_sink.h>
#include <spdlog/sinks/dist_sink.h>
#include <spdlog/spdlog.h>

#include "appfixture.h"
#include "appsettings.h"
#include "control/controlclient.h"
#include "datastore/globalstore.h"
#include "oauthtestaccess.h"
#include "ui/uidelays.h"
#include "util/databackup.h"
#include "util/gunzip.h"
#include "util/mcpprotocol.h"
#include "util/oauthtoken.h"
#include "viewtranscript.h"

// Stands in for the user's browser: QDesktopServices hands it every http and
// https address the application asks to open, and it opens nothing.
class DriverBrowser : public QObject
{
    Q_OBJECT
public:
    QStringList opened;
public slots:
    void open(const QUrl &url) { opened << url.toString(); }
};

namespace {

    constexpr const char *kTokenUrl = AppFixture::kTokenUrl;

    // A file a `restart` leaves in the data directory it hands on. The next
    // process takes over, and removes at its end, only a directory that
    // holds it: never one that somebody named on the command line.
    constexpr const char *kHandedOn = "scenario-handed-on";

    // Everything logged while the driver lives, the application's log and
    // Qt's own messages; and of it the lines that break a rule: an error the
    // application logged, and what the model tester found.
    std::mutex g_log_mutex;
    QStringList g_log;
    QStringList g_told; // of g_log, the lines at info and above
    QStringList g_errors;
    std::function<void(const QString &)> g_said;

    // `said`: at info or above, which is what a trace prints.
    void appendLog(const QString &line, bool error, bool said)
    {
        std::function<void(const QString &)> tell;
        {
            const std::lock_guard lock(g_log_mutex);
            g_log << line;
            if (said) {
                g_told << line;
            }
            if (error) {
                g_errors << line;
            }
            tell = said ? g_said : nullptr;
        }
        // Outside the lock, and not for what the callback itself logs.
        thread_local bool telling = false;
        if (tell && !std::exchange(telling, true)) {
            tell(line);
            telling = false;
        }
    }

    void captureQtMessage(QtMsgType, const QMessageLogContext &context, const QString &message)
    {
        // QAbstractItemModelTester reports through this category.
        const bool tester = context.category && (qstrcmp(context.category, "qt.modeltest") == 0);
        appendLog("qt: " + message, tester, true);
    }

    // The application's logger, built as logging::init builds it (F42): the
    // log panel attaches through the hub, and every level is kept. Once in a
    // process.
    void captureLog()
    {
        static bool captured = false;
        if (std::exchange(captured, true)) {
            return;
        }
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
    }

    // The reply for a tab with the item named `name` taken out of it, or,
    // where a note is given, with that note on it, as the game sets one when
    // the item is priced there. Empty when the tab has no such item.
    QByteArray withItem(const AppFixture::Tab &tab,
                        const QString &name,
                        const std::optional<QString> &note)
    {
        QJsonObject stash = QJsonDocument::fromJson(tab.reply).object();
        QJsonArray kept;
        bool found = false;
        for (const QJsonValue &value : stash.value("items").toArray()) {
            QJsonObject item = value.toObject();
            const bool named = (item.value("name").toString() == name);
            found |= named;
            if (named && note) {
                item.insert("note", *note);
            }
            if (!named || note) {
                kept.append(item);
            }
        }
        stash.insert("items", kept);
        return found ? QJsonDocument(stash).toJson(QJsonDocument::Compact) : QByteArray();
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

    QString verbOf(const ScriptedNetwork::Request &request)
    {
        return (request.op == QNetworkAccessManager::HeadOperation)   ? "HEAD"
               : (request.op == QNetworkAccessManager::PostOperation) ? "POST"
                                                                      : "GET";
    }

    // A list's current entry, and its entries when they are few.
    QString entriesOf(const QComboBox &list)
    {
        QStringList all;
        for (int i = 0; i < list.count(); ++i) {
            all << list.itemText(i);
        }
        return QString("%1 of %2")
            .arg(list.currentText().isEmpty() ? "(nothing)" : list.currentText(),
                 (all.size() > 8) ? QString("%1 entries").arg(all.size()) : all.join(", "));
    }

    // A list by the name its object has, by a short word for it, or by the
    // caption beside it in the search form.
    QComboBox *listNamed(const QString &name)
    {
        static const QHash<QString, QString> words{{"league", "leagueComboBox"},
                                                   {"realm", "realmComboBox"},
                                                   {"view", "viewComboBox"},
                                                   {"theme", "themeComboBox"},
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

    // The words a form begins with, by which a line is known: `serve stash`
    // of `serve stash <n> [without <item> | as <text>]`.
    QString keyOf(const char *form)
    {
        const QString text = QString::fromLatin1(form);
        const qsizetype end = text.indexOf(QRegularExpression("[<\\[]"));
        return ((end < 0) ? text : text.first(end)).trimmed();
    }

    // The entry of a table that `text` is written in: the one with the most
    // words. `rest` is what follows them.
    template<typename Entry>
    const Entry *match(const std::vector<Entry> &table, const QString &text, QString &rest)
    {
        const Entry *found = nullptr;
        qsizetype longest = -1;
        for (const Entry &entry : table) {
            const QString key = keyOf(entry.form);
            const bool takes = (qsizetype(qstrlen(entry.form)) > key.size());
            const bool is = (text == key) || (takes && text.startsWith(key + ' '));
            if (is && (key.size() > longest)) {
                found = &entry;
                longest = key.size();
                rest = text.mid(key.size()).trimmed();
            }
        }
        return found;
    }

    template<typename Entry>
    std::vector<AppDriver::Word> listed(const std::vector<Entry> &table)
    {
        std::vector<AppDriver::Word> words;
        for (const Entry &entry : table) {
            words.push_back({entry.form, entry.meaning, entry.script});
        }
        return words;
    }

} // namespace

// The themes' style sheets are resources of the static qdarkstyle library,
// which main() makes available; the driver does the same.
static void initThemeResources()
{
    Q_INIT_RESOURCE(darkstyle);
    Q_INIT_RESOURCE(lightstyle);
}

class AppDriver::Impl
{
public:
    explicit Impl(Options options)
        : m_options(std::move(options))
    {
        captureLog();
        initThemeResources();
        // What the window puts off (ui/uidelays.h) happens at once, as in
        // every test (testrunner.cpp): settling does not wait on those.
        UiDelays &delays = UiDelays::instance();
        delays.details_pane = delays.search_form = delays.delta_resize = delays.combo_edit
            = std::chrono::milliseconds{0};
        {
            const std::lock_guard lock(g_log_mutex);
            g_said = m_options.said;
        }
        // The fixture's own login, stored and renewed, is a secret of every
        // scenario: written `<kept access>`, and never for the log.
        nameToken(AppFixture::kStoredToken);
        nameToken(AppFixture::kRenewedToken);
        QDesktopServices::setUrlHandler("https", &m_browser, "open");
        QDesktopServices::setUrlHandler("http", &m_browser, "open");
    }

    ~Impl()
    {
        QDesktopServices::unsetUrlHandler("https");
        QDesktopServices::unsetUrlHandler("http");
        const std::lock_guard lock(g_log_mutex);
        g_said = nullptr;
    }

    // When a line may be written.
    enum class When {
        BeforeStart, // what the application starts over
        Any,
        Started, // an application, logged in or not
        Session, // somebody is logged in
    };

    struct Line
    {
        const char *form;
        When when;
        bool script;
        QString (Impl::*run)(const QString &rest);
        const char *meaning;
    };

    struct Thing
    {
        const char *form;
        bool session; // of the main window: "(no session)" before a login
        bool script;
        std::optional<QStringList> (Impl::*show)(const QString &rest);
        const char *meaning;
    };

    // clang-format off
    static const std::vector<Line> &lines()
    {
        static const std::vector<Line> table{
            {"empty store", When::BeforeStart, true, &Impl::emptyStore,
             "no account data: what is shown later came by a refresh. Without it the store "
             "holds the scene's three tabs. The login an earlier run stored stays"},
            {"scene poe2", When::BeforeStart, true, &Impl::scenePoe2,
             "a session of the realm poe2: characters and no stashes, its list of characters stored"},
            {"data of version <version>", When::BeforeStart, true, &Impl::dataOfVersion,
             "the data directory is one that version of Acquisition used last"},
            {"setting <key> <value>", When::BeforeStart, true, &Impl::setting,
             "a line of settings.ini, by a key src/appsettings.h names"},
            {"stored token <name>", When::BeforeStart, true, &Impl::storedToken,
             "the login an earlier run stored is this token, for a scenario that names it. "
             "Without it one is stored all the same, and refreshed at the start"},
            {"no stored token", When::BeforeStart, true, &Impl::noStoredToken,
             "nobody is signed in: no run stored a login, or the one stored has ended"},
            {"serve token <name> [as <account>]", When::Any, true, &Impl::serveToken,
             "the token endpoint grants this token from now on, to the fixture's account or the one named"},
            {"serve token refusal", When::Any, true, &Impl::serveTokenRefusal,
             "the token endpoint refuses the login: HTTP 400 naming invalid_grant (also after `start`)"},
            {"serve token failure", When::Any, true, &Impl::serveTokenFailure,
             "the token endpoint cannot be reached (also after `start`)"},
            {"secret <name> <value>", When::Any, false, &Impl::secret,
             "a text that must never be logged; write it <name> afterwards"},
            {"expect log <text>", When::Any, false, &Impl::expectLog,
             "an error line that is meant to be logged"},
            {"start", When::BeforeStart, false, &Impl::start,
             "builds the application; the login window is shown"},
            {"login", When::Started, false, &Impl::login,
             "what the login window does once Login is pressed, for the login in force, then "
             "the load of what the store holds"},
            {"click <button>", When::Started, false, &Impl::click,
             "a button by its text (click Login)"},
            {"choose <entry> in <list>", When::Started, false, &Impl::choose,
             "league, realm, theme, view, trade league, price type, price currency, or a list of "
             "the search form by its caption (Type, Priced)"},
            {"browser returns", When::Started, false, &Impl::browserReturns,
             "the browser comes back from the address it was sent to last, with a code: a request "
             "to the login's own listener"},
            {"login refresh is due", When::Started, false, &Impl::loginRefreshIsDue,
             "makes the login's refresh timer fire now, in place of the hours it runs"},
            {"auto refresh is due", When::Session, false, &Impl::autoRefreshIsDue,
             "what the automatic refresh's timer does when it fires, now"},
            {"reject stash list once", When::Started, true, &Impl::rejectStashListOnce,
             "the API answers 401 to the next request for the stash list, once"},
            {"write user store as a later version", When::Started, true, &Impl::writeUserStoreAsALaterVersion,
             "before `login`: writes the account's store as a later version of Acquisition leaves it, "
             "which this one cannot use (#295)"},
            {"select <row>", When::Session, false, &Impl::select,
             "the first row of the tree whose name contains the text"},
            {"select shop history <n>", When::Session, false, &Impl::selectShopHistory,
             "the nth row of the update history window, from the top"},
            {"expand <row|all>", When::Session, false, &Impl::expand, "opens a row of the tree"},
            {"collapse <row|all>", When::Session, false, &Impl::collapse, "closes a row of the tree"},
            {"type <text> in <field>", When::Session, false, &Impl::type,
             "price, <filter> min, <filter> max, Type; replaces what the box holds"},
            {"clear <field>", When::Session, false, &Impl::clear, "empties the box"},
            {"press enter", When::Session, false, &Impl::pressEnter, "in the box typed in last"},
            {"open group <heading>", When::Session, false, &Impl::openGroup,
             "a group of the search form"},
            {"name search tab <n> <name>", When::Session, false, &Impl::nameSearchTab,
             "renames the nth search tab from the left, as Rename Tab of the tab's menu does"},
            {"menu <item>", When::Session, false, &Impl::menu,
             "a menu item by its text, the tree's context menu included"},
            {"answer <text>", When::Session, false, &Impl::answer,
             "for the dialog the next menu or click line opens to ask for a text"},
            {"refresh <menu item>", When::Session, false, &Impl::refresh,
             "the menu item, and a refresh must then end; use menu where a reply is kept back"},
            {"serve stash <n> [without <item> | with note <note> on <item> | named <name> | as <text>]",
             When::Session, true, &Impl::serveStash,
             "what the API answers for tab 1, 2 or 3 from now on: an item gone, an item priced "
             "by a note, the tab renamed (which stays), any text; nothing more for the tab's "
             "own reply again"},
            {"serve list without <name>", When::Session, true, &Impl::serveListWithout,
             "the tab, or the character, of that name is deleted in the game: no list holds it"},
            {"serve list with <name> flagged <flag>", When::Session, true,
             &Impl::serveListWithFlag,
             "the character of that name is flagged in the game, as deleted, expired, current or "
             "ruthless: its entry in every list says so"},
            {"hold newer version <version>", When::BeforeStart, true, &Impl::holdNewerVersion,
             "the list of releases names that version, and is kept back until `release`"},
            {"hold stash <n>", When::Session, true, &Impl::holdStash,
             "keeps that tab's reply back until release"},
            {"serve game data version <version>", When::Any, true, &Impl::serveGameDataVersion,
             "the version the game data's server says it has"},
            {"hold game data", When::Any, true, &Impl::holdGameData,
             "keeps back what the game data's server says its version is"},
            {"release", When::Started, true, &Impl::release, "lets the replies kept back go"},
            {"release game data", When::Session, true, &Impl::releaseGameData,
             "lets only the game data server's reply go"},
            {"damage stored stash <n> <unreadable|outdated>", When::Started, true, &Impl::damageStoredStash,
             "before the login: the tab's stored reply cannot be read, or is of an earlier payload version"},
            {"serve forum", When::Session, true, &Impl::serveForum, "the captured forum pages"},
            {"serve forum signed out", When::Session, true, &Impl::serveForumSignedOut,
             "the forum as it answers a session id that is not logged in"},
            {"restart", When::Started, false, &Impl::restart,
             "quits and starts again over the same data directory, in a new process, with the "
             "script as at start"},
            {"check <what>", When::Started, false, &Impl::check, "shows one thing, a line each"},
        };
        return table;
    }

    static const std::vector<Thing> &things()
    {
        static const std::vector<Thing> table{
            {"tree", true, false, &Impl::showTree,
             "name and price of every visible row, with the marks of the selection and the "
             "current row"},
            {"rows", true, false, &Impl::showRows,
             "the same without the marks, where nothing is selected"},
            {"tree changes", true, false, &Impl::showTreeChanges,
             "the lines that differ from the last check tree"},
            {"rows changes", true, false, &Impl::showRowsChanges,
             "the lines that differ from the last check rows"},
            {"row <name>", true, false, &Impl::showRow, "one row"},
            {"boxes", true, false, &Impl::showBoxes,
             "the check box of every visible row that has one: ticked, empty, or partly filled"},
            {"status", true, false, &Impl::showStatus, "the status bar"},
            {"editor", true, false, &Impl::showEditor, "the price editor"},
            {"field <field>", true, false, &Impl::showField,
             "what a box holds (price, <filter> min, <filter> max, Type), and what it says of it "
             "where it marks it as wrong"},
            {"menu <title>", true, false, &Impl::showMenu,
             "a menu's entries, one that is off marked (off); `item list` is the item list's own menu"},
            {"menus", true, false, &Impl::showMenus, "the menus of the menu bar"},
            {"search tabs", true, false, &Impl::showSearchTabs,
             "the search tabs above the item list as they are labelled, the one shown after `>`"},
            {"shop history", true, false, &Impl::showShopHistory,
             "the update history window, once a menu line opened it: its rows, and what it says of the marked one"},
            {"backups", false, false, &Impl::showBackups,
             "the backups in the data directory, and where they were said"},
            {"game data", false, true, &Impl::showGameData,
             "the requests to the game data's server since the last look"},
            {"list <list>", false, false, &Impl::showList, "a list's entry, and its entries"},
            {"prices", true, false, &Impl::showPrices, "the prices in the user store on disk"},
            {"refresh", true, false, &Impl::showRefresh,
             "how each refresh since the last look ended: clean; completed, 1 skipped; failed"},
            {"api", false, true, &Impl::showApi, "the API requests made since the last look"},
            {"website", false, true, &Impl::showWebsite,
             "the requests to the website made since the last look, without the token posts"},
            {"post <fields>", false, true, &Impl::showPost,
             "those fields of each form posted to the forum since the last look"},
            {"token posts", false, true, &Impl::showTokenPosts,
             "each form posted to the token endpoint since the last look"},
            {"dialogs", false, false, &Impl::showDialogs, "the dialogs that opened since"},
            {"browser", false, false, &Impl::showBrowser,
             "the addresses the browser was sent to since"},
            {"login", false, false, &Impl::showLogin, "the login window"},
            {"listener", false, false, &Impl::showListener,
             "whether the login listens for the browser to come back"},
            {"session", false, false, &Impl::showSession, "who is logged in, and which window is shown"},
            {"stored token", false, false, &Impl::showStoredToken, "the stored login"},
            {"cookie", false, false, &Impl::showCookie, "the POESESSID the website would be sent"},
            {"clipboard", false, false, &Impl::showClipboard, "the clipboard"},
            {"theme", false, false, &Impl::showTheme, "the theme whose style sheet is in force"},
            {"control <tool> [arguments]", false, false, &Impl::showControl,
             "what a tool of the local control answers, called over its socket as `acquisition "
             "control <tool> [arguments]` calls it; a tool that acts is called too, and acts"},
            {"icon", true, false, &Impl::showIcon,
             "whether the picture of the selected item is shown"},
            {"log", false, false, &Impl::showLog,
             "the lines logged at info and above since the last look; for reading, not for a "
             "file to expect"},
        };
        return table;
    }
    // clang-format on

    void before(const QString &text)
    {
        QString rest;
        const Line *line = match(lines(), text.trimmed(), rest);
        if (line && (line->run == &Impl::scenePoe2)) {
            (void) scenePoe2({});
        }
        if (!line || rest.isEmpty()) {
            m_before_started |= (line && (line->run == &Impl::start));
            if (line && !m_before_started
                && ((line->run == &Impl::serveTokenRefusal)
                    || (line->run == &Impl::serveTokenFailure))) {
                (void) (this->*line->run)({});
            }
        } else if ((line->run == &Impl::secret) || (line->run == &Impl::expectLog)
                   || (line->run == &Impl::holdNewerVersion)
                   || ((line->run == &Impl::serveToken) && !m_before_started)) {
            (void) (this->*line->run)(unnamed(rest));
        } else if ((line->run == &Impl::serveToken) || (line->run == &Impl::storedToken)) {
            nameToken(rest.section(" as ", 0, 0));
        }
    }

    Answer line(const QString &text)
    {
        Answer answer;
        if (m_ended) {
            answer.problem = "the application has quit: after `restart` a new process goes on";
            return answer;
        }
        resume();
        // The rules are looked at on both sides of a line: what came since
        // the line before, and what this one did and set off.
        QStringList problems{settle(), brokenRules()};
        if (problems.first().isEmpty()) {
            m_did = false;
            problems << act(text.trimmed());
            answer.done = problems.last().isEmpty() || m_did;
            watchSession();
            problems << settle() << brokenRules();
        }
        problems.removeAll(QString());
        answer.problem = problems.join('\n');
        answer.shown = std::exchange(m_shown, std::nullopt);
        answer.varies = std::exchange(m_varies, false);
        answer.handed_on = std::exchange(m_handed_on, QString());
        return answer;
    }

    Answer end()
    {
        Answer answer;
        if (m_ended) {
            return answer;
        }
        resume();
        answer.problem = settle();
        if (answer.problem.isEmpty()) {
            answer.problem = brokenRules();
        }
        if (answer.problem.isEmpty()) {
            answer.problem = endRules();
        }
        return answer;
    }

    QImage picture()
    {
        resume();
        if (!m_fixture) {
            return {};
        }
        if (m_fixture->access().hasSession()) {
            return m_fixture->window().grab().toImage();
        }
        return m_fixture->access().login().grab().toImage();
    }

    QStringList news()
    {
        QStringList lines;
        if (!m_fixture) {
            return lines;
        }
        const auto &requests = m_fixture->network->requests();
        for (; m_told < requests.size(); ++m_told) {
            lines << "request: " + verbOf(requests[m_told]) + ' ' + requests[m_told].url.toString();
        }
        if (m_fixture->access().hasSession()) {
            const QStringList shown = QStringList{"status: " + showStatus({})->join(" | ")}
                                      + viewTranscript(m_fixture->tree(), 2);
            if (shown != m_told_window) {
                lines << shown;
                m_told_window = shown;
            }
        }
        return lines;
    }

private:
    // The start after a `restart`: over what the process before this one
    // left, with the script as it was at its `start`.
    void resume()
    {
        if (m_options.handed_on.isEmpty() || m_fixture || std::exchange(m_resumed, true)) {
            return;
        }
        // Only a directory a `restart` left is taken, and later removed.
        if (!isHandedOn(m_options.handed_on)) {
            qFatal("AppDriver: %s is not a directory a `restart` left",
                   qPrintable(m_options.handed_on));
        }
        m_fixture = std::make_unique<AppFixture>(
            [this](AppFixture &f) {
                if (!QDir(f.dir.path()).removeRecursively()
                    || !QDir().rename(m_options.handed_on, f.dir.path())
                    || !QFile::remove(f.dir.filePath(kHandedOn))) {
                    qFatal("AppDriver: cannot take over %s", qPrintable(m_options.handed_on));
                }
                for (const auto &given : m_given) {
                    given(f);
                }
            },
            m_scene);
    }

    // A line finds the application settled, and leaves it so: everything set
    // off has happened, with the waits on the application's clock skipped
    // (AppFixture::settle), so no line says how long to wait. What is still
    // open is what the script keeps back (`hold`). The stored items are
    // waited for by name: another thread loads them at login, which neither
    // the event loop nor the clock knows of.
    QString settle()
    {
        if (!m_fixture) {
            return {};
        }
        m_fixture->settle();
        // The items load once the session has its game data. A session
        // whose first game data is kept back has none, and loads nothing
        // until `release`. One started on the game data an earlier start
        // saved has it at login, and loads at once: what is kept back there
        // is only the server's word on a newer version (#951).
        const bool game_data_awaited = m_game_data_held && !m_fixture->access().gameDataLoaded();
        if (m_fixture->access().hasSession() && !m_loaded && !game_data_awaited) {
            if (!waitFor([this] { return m_loaded; })) {
                return "the stored items did not load";
            }
            m_fixture->settle();
        }
        // A modal dialog that is open now is noted and closed by the
        // fixture's watch, which looks ten times a second: it is waited
        // for, so that a checkpoint prints the dialog whichever of the two
        // came first.
        const auto open = [] {
            return std::ranges::any_of(QApplication::topLevelWidgets(), [](const QWidget *window) {
                return window->isVisible() && window->isModal();
            });
        };
        if (open() && !QTest::qWaitFor([&open] { return !open(); }, 5000)) {
            return "a dialog stayed open";
        }
        return {};
    }

    // Until `done`, for what a line itself waits for: the end of the refresh
    // it asked for.
    bool waitFor(const std::function<bool()> &done)
    {
        return m_fixture->waitFor(done, m_options.timeout);
    }

    QString act(const QString &text)
    {
        QString rest;
        const Line *line = match(lines(), text, rest);
        if (!line) {
            return "no such word; tests/scenarios/README.md lists them";
        }
        if (rest.isEmpty() && (keyOf(line->form) != line->form)) {
            return QString("it is written: %1").arg(line->form);
        }
        const bool started = (m_fixture != nullptr);
        if ((line->when == When::BeforeStart) && started) {
            return "this comes before `start`";
        }
        if (((line->when == When::Started) || (line->when == When::Session)) && !started) {
            return "the application is not started: `start` comes first";
        }
        if ((line->when == When::Session) && !m_fixture->access().hasSession()) {
            return "nobody has logged in yet";
        }
        return (this->*line->run)((line->run == &Impl::check) ? rest : unnamed(rest));
    }

    // A secret is written by its name, `answer <session id>`.
    QString unnamed(QString rest) const
    {
        for (const auto &[name, value] : m_secrets) {
            rest.replace("<" + name + ">", value);
        }
        return rest;
    }

    // --- before `start`: what the application starts over ---

    QString emptyStore(const QString &)
    {
        m_given.push_back([](AppFixture &f) { f.removeAccountData(); });
        return {};
    }

    QString scenePoe2(const QString &)
    {
        m_scene = AppFixture::Scene::Poe2Characters;
        return {};
    }

    // A data directory another version used last is backed up at the start
    // (#292). The version is all that is written, over the one the fixture's
    // global store records: the store is the scene's.
    QString dataOfVersion(const QString &version)
    {
        m_given.push_back(
            [version](AppFixture &f) { GlobalStore(f.dataDir()).setVersion(version); });
        return {};
    }

    // The key is one AppSettings names, or the line is refused: any other
    // would be written, read by nothing, and the scenario run with the
    // default (#1025). What AppSettings names is the same over any
    // directory; the one asked here stays empty, since nothing is set.
    QString setting(const QString &rest)
    {
        const QString key = rest.section(' ', 0, 0);
        const QTemporaryDir nowhere;
        if (!AppSettings(QDir(nowhere.path())).names(key)) {
            return QString("settings.ini has no key `%1`; src/appsettings.h names them").arg(key);
        }
        m_given.push_back([key, value = rest.section(' ', 1)](AppFixture &f) {
            QSettings settings(f.dir.filePath("settings.ini"), QSettings::IniFormat);
            settings.setValue(key, value);
        });
        return {};
    }

    // A line that names a token names its two parts, as secrets.
    void nameToken(const QString &name)
    {
        for (const char *part : {"access", "refresh"}) {
            m_secrets.push_back({name + ' ' + part, AppFixture::tokenPart(name, part)});
        }
    }

    // The token an earlier run stored, by a name the scenario gives it, in
    // place of the fixture's own.
    QString storedToken(const QString &name)
    {
        nameToken(name);
        m_given.push_back([name](AppFixture &f) { f.storeLogin(name); });
        return {};
    }

    // Nobody is signed in, in place of the fixture's stored login.
    QString noStoredToken(const QString &)
    {
        m_given.push_back([](AppFixture &f) { f.noStoredLogin(); });
        return {};
    }

    // `serve token other as OtherAccount#1111`: the account Path of Exile
    // names with the token, for a browser login as someone else.
    QString serveToken(const QString &rest)
    {
        const QString name = rest.section(" as ", 0, 0);
        const QString account = rest.contains(" as ") ? rest.section(" as ", 1)
                                                      : QString(AppFixture::kAccount);
        nameToken(name);
        const auto serve = [name, account](AppFixture &f) {
            f.network->answer(kTokenUrl,
                              {.body = AppFixture::grantedToken(name, account),
                               .headers = AppFixture::tokenHeaders()});
        };
        if (m_fixture) {
            serve(*m_fixture);
        } else {
            m_given.push_back(serve);
        }
        return {};
    }

    void serveTokenAnswer(const ScriptedNetwork::Answer &answer)
    {
        const auto serve = [answer](AppFixture &f) { f.network->answer(kTokenUrl, answer); };
        if (m_fixture) {
            serve(*m_fixture);
        } else {
            m_given.push_back(serve);
        }
    }

    // The token endpoint's refusal of a refresh token (N46), in the error
    // body of N34. No such reply was ever captured; the description is the
    // one tst_applogin always used.
    QString serveTokenRefusal(const QString &)
    {
        serveTokenAnswer(
            {.body = R"({"error":"invalid_grant",)"
                     R"("error_description":"Refresh token doesn't exist or has expired"})",
             .status = 400,
             .headers = AppFixture::tokenHeaders(),
             .error = QNetworkReply::ProtocolInvalidOperationError});
        return {};
    }

    // No status, no headers, no body.
    QString serveTokenFailure(const QString &)
    {
        serveTokenAnswer({.status = 0, .error = QNetworkReply::ConnectionRefusedError});
        return {};
    }

    // `secret session id 0011...` names its last word, shown as <session id>.
    QString secret(const QString &rest)
    {
        m_secrets.push_back({rest.section(' ', 0, -2), rest.section(' ', -1)});
        return {};
    }

    QString expectLog(const QString &text)
    {
        m_expected_errors << text;
        return {};
    }

    QString start(const QString &)
    {
        m_fixture = std::make_unique<AppFixture>(
            [this](AppFixture &f) {
                for (const auto &given : m_given) {
                    given(f);
                }
            },
            m_scene);
        return {};
    }

    // --- the application ---

    QString login(const QString &)
    {
        if (m_fixture->access().hasSession()) {
            return "somebody is logged in already: a process holds one session";
        }
        // The login window offers Login for a login in force and for no
        // other (F77), so no line starts a session without one: a status bar
        // that reads "Logged out" from the first moment is a window no user
        // is shown.
        if (m_fixture->access().oauth().state() != OAuthManager::LoginState::Active) {
            return "nobody is signed in: the login window offers no Login (`check login`)";
        }
        // Nor one for another account than the login's: the window starts
        // the session of the account its token names.
        if (m_fixture->access().oauth().account() != m_fixture->session().account()) {
            return "the login in force is another account's: `click Login` starts its session";
        }
        m_fixture->logIn();
        return m_fixture->access().hasSession() ? QString() : "the login was refused";
    }

    QString click(const QString &text)
    {
        QPushButton *button = nullptr;
        for (QWidget *widget : QApplication::allWidgets()) {
            auto *candidate = qobject_cast<QPushButton *>(widget);
            if (candidate && candidate->isVisible() && (candidate->text() == text)) {
                button = candidate;
            }
        }
        if (!button || !button->isEnabled()) {
            return button ? "the button is not enabled" : "no button with this text is shown";
        }
        if (m_answer) {
            const QString answer = *std::exchange(m_answer, std::nullopt);
            m_did = true;
            if (!m_fixture->answerDialog([button] { button->click(); }, answer)) {
                return "no dialog took the answer";
            }
        } else {
            button->click();
        }
        return {};
    }

    // The login's listener, if it listens: Qt's handler for the redirect is
    // a server of the login's. Asked of the listener itself, not by
    // connecting: a port nobody listens on takes Windows seconds to refuse.
    const QTcpServer *listener() const
    {
        for (const QTcpServer *server : m_fixture->access().oauth().findChildren<QTcpServer *>()) {
            if (server->isListening()) {
                return server;
            }
        }
        return nullptr;
    }

    // What the authorize address the browser was sent to last asked for.
    QUrlQuery authorizeAsked() const
    {
        return m_browser.opened.isEmpty() ? QUrlQuery() : QUrlQuery(QUrl(m_browser.opened.last()));
    }

    // The user has approved in the browser, which goes to the redirect
    // address with a code and the state it was given: a request over the
    // loopback, as a browser makes it, answered by the login's listener.
    QString browserReturns(const QString &)
    {
        const QUrlQuery asked = authorizeAsked();
        const QUrl redirect(asked.queryItemValue("redirect_uri", QUrl::FullyDecoded));
        if (!redirect.isValid() || (redirect.port() <= 0)) {
            return "the browser was not sent to a login";
        }
        const QTcpServer *listening = listener();
        if (!listening || (listening->serverPort() != redirect.port())) {
            return "the login does not listen where the browser was told to come back";
        }
        // Neither the code nor the state it comes back with is for the log.
        const QString code = "fake-authorization-code-5555";
        const QString state = asked.queryItemValue("state", QUrl::FullyDecoded);
        for (const auto &[name, value] : {std::pair{"code", code}, std::pair{"state", state}}) {
            const auto known = [&](const auto &secret) { return secret.second == value; };
            if (!value.isEmpty() && std::ranges::none_of(m_secrets, known)) {
                m_secrets.push_back({name, value});
            }
        }
        QUrlQuery query;
        query.addQueryItem("code", code);
        query.addQueryItem("state", state);
        QTcpSocket socket;
        socket.connectToHost(QHostAddress::LocalHost, quint16(redirect.port()));
        (void) QTest::qWaitFor(
            [&] {
                return (socket.state() == QAbstractSocket::ConnectedState)
                       || (socket.error() != QAbstractSocket::UnknownSocketError);
            },
            5000);
        if (socket.state() != QAbstractSocket::ConnectedState) {
            return "the listener took no connection";
        }
        socket.write("GET " + redirect.path(QUrl::FullyEncoded).toLatin1() + '?'
                     + query.toString(QUrl::FullyEncoded).toLatin1()
                     + " HTTP/1.1\r\nHost: 127.0.0.1:" + QByteArray::number(redirect.port())
                     + "\r\nConnection: close\r\n\r\n");
        QByteArray answer;
        (void) QTest::qWaitFor(
            [&] {
                answer += socket.readAll();
                return socket.state() == QAbstractSocket::UnconnectedState;
            },
            5000);
        answer += socket.readAll();
        // The same page whether the login then succeeds or not (#409).
        return answer.contains("You can close this page and return to Acquisition.")
                   ? QString()
                   : "the listener did not answer the browser with its page";
    }

    // A seam, and the line says so: the timer is the login's own, set for
    // the hours a token lives, and it is made to fire now. What follows is
    // what the application has connected to it.
    QString loginRefreshIsDue(const QString &)
    {
        return OAuthTestAccess(m_fixture->access().oauth()).fireRefreshTimer()
                   ? QString()
                   : "the login's refresh timer did not fire";
    }

    // A seam too: the slot the automatic refresh's timer is connected to.
    QString autoRefreshIsDue(const QString &)
    {
        m_fixture->access().itemsManager().onAutoRefreshTimer();
        return {};
    }

    // The stash list's next GET is turned away. (A HEAD turned away would
    // also hold the endpoint in the rate limiter's setup cooldown, network-redesign D4, which
    // is not the login's business.)
    QString rejectStashListOnce(const QString &)
    {
        const QString url = m_fixture->apiUrl(QString("/stash/%1").arg(AppFixture::kLeague));
        m_fixture->network->answer(
            [url, rejected = false](QNetworkAccessManager::Operation op, const QUrl &asked) mutable
                -> std::optional<ScriptedNetwork::Answer> {
                if (rejected || (op != QNetworkAccessManager::GetOperation)
                    || (asked.toString() != url)) {
                    return std::nullopt;
                }
                rejected = true;
                return ScriptedNetwork::Answer{.status = 401,
                                               .error = QNetworkReply::AuthenticationRequiredError};
            });
        return {};
    }

    // Nothing a user does here leaves a store so: another, later version of
    // Acquisition does, which is why the line says it writes. Only the
    // version is written: a store of a version this one does not know is
    // not opened, whatever it holds (#295).
    QString writeUserStoreAsALaterVersion(const QString &)
    {
        if (m_fixture->access().hasSession()) {
            return "this comes before `login`: the session has the store open";
        }
        return onUserStore({"PRAGMA user_version = 9999"});
    }

    // The price editor's type and currency are buttons that open a menu,
    // not lists: an entry is chosen in the menu, by its text.
    QString chooseInEditor(const QString &entry, bool type)
    {
        if (!m_fixture->access().hasSession()) {
            return "nobody has logged in yet";
        }
        const PriceEditorControls editor(m_fixture->window());
        MenuChoiceButton *button = type ? editor.type : editor.currency;
        if (!button->isEnabled()) {
            return "the button is not enabled";
        }
        for (int i = 0; i < button->count(); ++i) {
            if (button->entryText(i) == entry) {
                chooseEntry(button, button->entryData(i));
                m_price_chosen = true;
                return {};
            }
        }
        return "the list has no such entry";
    }

    QString choose(const QString &rest)
    {
        const qsizetype in = rest.lastIndexOf(" in ");
        if ((in >= 0) && rest.mid(in + 4).startsWith("price ")) {
            const QString which = rest.mid(in + 10);
            return ((which == "type") || (which == "currency"))
                       ? chooseInEditor(rest.first(in), which == "type")
                       : QString("the price editor has `price type` and `price currency`");
        }
        QComboBox *list = (in < 0) ? nullptr : listNamed(rest.mid(in + 4));
        if (!list) {
            return "choose <entry> in <list>: no such list";
        }
        const int index = list->findText(rest.first(in));
        if (index < 0) {
            return "the list has no such entry";
        }
        list->setCurrentIndex(index);
        emit list->activated(index);
        return {};
    }

    // A line that names what is not there (a row, a menu item, a group) is
    // refused: AppFixture's own helpers stop the process for it, which is
    // right for a suite and wrong for somebody finding their way.
    bool hasRow(const QString &name) const
    {
        // The rows AppFixture::row looks through.
        const QAbstractItemModel &model = *m_fixture->tree().model();
        for (int tab = 0; tab < model.rowCount(); ++tab) {
            const QModelIndex header = model.index(tab, 0);
            if (header.data().toString().contains(name)) {
                return true;
            }
            for (int item = 0; item < model.rowCount(header); ++item) {
                if (model.index(item, 0, header).data().toString().contains(name)) {
                    return true;
                }
            }
        }
        return false;
    }

    QString select(const QString &row)
    {
        if (!hasRow(row)) {
            return "the tree shows no such row";
        }
        m_fixture->select(row);
        m_price_chosen = false;
        return {};
    }

    QString expand(const QString &row)
    {
        QTreeView &tree = m_fixture->tree();
        if ((row != "all") && !hasRow(row)) {
            return "the tree shows no such row";
        }
        (row == "all") ? tree.expandAll() : tree.expand(m_fixture->row(row));
        return {};
    }

    QString collapse(const QString &row)
    {
        QTreeView &tree = m_fixture->tree();
        if ((row != "all") && !hasRow(row)) {
            return "the tree shows no such row";
        }
        (row == "all") ? tree.collapseAll() : tree.collapse(m_fixture->row(row));
        return {};
    }

    static bool hasMenuItem(const QString &text)
    {
        for (QWidget *widget : QApplication::allWidgets()) {
            if (const auto *menu = qobject_cast<QMenu *>(widget)) {
                for (const QAction *action : menu->actions()) {
                    if (action->text() == text) {
                        return true;
                    }
                }
            }
        }
        return false;
    }

    // `type 7 in price`, `clear Item Level min`: what the box holds is
    // replaced, as by a user who selects it all first.
    QString box(const QString &field)
    {
        QLineEdit *found = nullptr;
        const QString problem = boxNamed(field, found);
        if (!problem.isEmpty()) {
            return problem;
        }
        // The price box, as the fixture gives it: with a buyout in chaos
        // chosen where the type and the currency can be. Not where a line
        // chose one of the two for the rows selected: that choice stands.
        m_box = ((field == "price") && !m_price_chosen) ? &m_fixture->priceBox() : found;
        if (!m_box->isEnabled()) {
            return "the box is not enabled";
        }
        m_box->selectAll();
        return {};
    }

    // The box a field names, or why there is none; selects nothing.
    QString boxNamed(const QString &field, QLineEdit *&found) const
    {
        AppFixture &f = *m_fixture;
        if (field == "price") {
            found = PriceEditorControls(f.window()).value;
            return {};
        }
        // The list of the search form that takes text, by its caption: text
        // that is none of its entries is a search too (#777).
        if (const QComboBox *list = listNamed(field); list && list->isEditable()) {
            found = list->lineEdit();
            return {};
        }
        if (!field.endsWith(" min") && !field.endsWith(" max")) {
            return "the fields are `price`, `<filter> min`, `<filter> max` and `Type`";
        }
        // As AppFixture::numberBoxes finds them.
        const bool labelled
            = std::ranges::any_of(f.window().findChildren<QLabel *>(), [&](const QLabel *label) {
                  return (label->text() == field.chopped(4)) && label->parentWidget()
                         && (label->parentWidget()->findChildren<QLineEdit *>().size() == 2);
              });
        if (!labelled) {
            return "the search form has no such filter";
        }
        const auto boxes = f.numberBoxes(field.chopped(4));
        found = field.endsWith(" min") ? boxes.first() : boxes.last();
        return {};
    }

    QString type(const QString &rest)
    {
        const qsizetype in = rest.lastIndexOf(" in ");
        if (in < 0) {
            return "type <text> in <field>";
        }
        const QString problem = box(rest.mid(in + 4));
        if (problem.isEmpty()) {
            QTest::keyClicks(m_box, rest.first(in));
        }
        return problem;
    }

    QString clear(const QString &field)
    {
        const QString problem = box(field);
        if (problem.isEmpty()) {
            QTest::keyClick(m_box, Qt::Key_Backspace);
        }
        return problem;
    }

    QString pressEnter(const QString &)
    {
        if (!m_box) {
            return "nothing was typed in";
        }
        QTest::keyClick(m_box, Qt::Key_Return);
        return {};
    }

    QString openGroup(const QString &heading)
    {
        const bool shown = std::ranges::any_of(m_fixture->window().findChildren<QToolButton *>(),
                                               [&](const QToolButton *button) {
                                                   return button->text() == heading;
                                               });
        if (!shown) {
            return "the search form has no such group";
        }
        m_fixture->openGroup(heading);
        return {};
    }

    // `name search tab 2 Rings`: what Rename Tab does, of the menu a
    // right-click on a search tab opens, with the name typed into its
    // dialog. Two tabs can be given one name.
    QString nameSearchTab(const QString &rest)
    {
        const int tabs = int(m_fixture->window().searchTabs().size());
        bool ok = false;
        const int tab = rest.section(' ', 0, 0).toInt(&ok);
        const QString name = rest.section(' ', 1).trimmed();
        if (!ok || name.isEmpty()) {
            return "name search tab <n> <name>";
        }
        if ((tab < 1) || (tab > tabs)) {
            return QString("the window has %1 search tabs").arg(tabs);
        }
        m_did = true;
        return m_fixture->answerDialog([&] { m_fixture->window().onRenameTabClicked(tab - 1); },
                                       name)
                   ? QString()
                   : "no dialog took the answer";
    }

    QString answer(const QString &text)
    {
        m_answer = text;
        return {};
    }

    // Why the item cannot be chosen, or nothing. Triggering an item that is
    // off does nothing and says nothing, so the line is refused instead.
    QString menuItemProblem(const QString &item) const
    {
        if (!hasMenuItem(item)) {
            return "no menu has such an item";
        }
        return m_fixture->menuAction(item).isEnabled() ? QString() : "the menu item is off";
    }

    QString menu(const QString &item)
    {
        if (const QString problem = menuItemProblem(item); !problem.isEmpty()) {
            return problem;
        }
        if (m_answer) {
            const QString answer = *std::exchange(m_answer, std::nullopt);
            m_did = true;
            if (!m_fixture->answerMenuDialog(item, answer)) {
                return "no dialog took the answer";
            }
        } else {
            m_fixture->menuAction(item).trigger();
        }
        return {};
    }

    // The menu item, and then the refresh's one terminal event, which must
    // come.
    QString refresh(const QString &item)
    {
        if (const QString problem = menuItemProblem(item); !problem.isEmpty()) {
            return problem;
        }
        const qsizetype before = m_refreshes.size();
        m_did = true;
        m_fixture->menuAction(item).trigger();
        return waitFor([&] { return m_refreshes.size() > before; }) ? QString()
                                                                    : "no refresh ended";
    }

    // --- the script ---

    // 0 where `text` names no tab.
    size_t tabNumber(const QString &text) const
    {
        const size_t tab = text.toUInt();
        return (tab <= m_fixture->tabs.size()) ? tab : 0;
    }

    // `serve stash 2 without Sol Buckle`, `serve stash 1 with note ~b/o 5
    // chaos on Viper Suit`, `serve stash 1 named ~price 9 chaos`, `serve
    // stash 2 as "text"`, `serve stash 2`: the tab's own reply again.
    QString serveStash(const QString &rest)
    {
        static const char *const form
            = "serve stash <1 to 3> [without <item> | with note <note> on <item> | named <name> "
              "| as <text>]";
        AppFixture &f = *m_fixture;
        const size_t tab = tabNumber(rest.section(' ', 0, 0));
        if (tab == 0) {
            return form;
        }
        const AppFixture::Tab &served = f.tabs[tab - 1];
        const QString how = rest.section(' ', 1, 1);
        const QString what = rest.section(' ', 2);
        QByteArray reply = served.reply;
        if (how == "named") {
            // In the list and in the tab's own reply, as a tab renamed in the
            // game. The fixture then serves every tab from its own reply, so
            // what a line said a tab answers is served again, this tab's
            // under its new name.
            f.renameTab(tab - 1, what);
            if (m_served.contains(tab)) {
                QJsonParseError error;
                QJsonObject stash = QJsonDocument::fromJson(m_served[tab], &error).object();
                if (error.error == QJsonParseError::NoError) {
                    stash.insert("name", what);
                    m_served[tab] = QJsonDocument(stash).toJson(QJsonDocument::Compact);
                }
            }
            for (const auto &[number, answer] : m_served) {
                f.serveStash(f.tabs[number - 1].id, answer);
            }
            return {};
        }
        if (how == "as") {
            reply = what.toUtf8();
        } else if (how == "without") {
            reply = withItem(served, what, std::nullopt);
        } else if ((how == "with") && what.startsWith("note ") && what.contains(" on ")) {
            const qsizetype on = what.lastIndexOf(" on ");
            reply = withItem(served, what.mid(on + 4), what.first(on).mid(5));
        } else if (!how.isEmpty()) {
            return form;
        }
        if (reply.isEmpty()) {
            return "the tab has no such item";
        }
        f.serveStash(served.id, reply);
        m_served[tab] = reply;
        return {};
    }

    // `serve list without Market`: deleted in the game.
    QString serveListWithout(const QString &name)
    {
        m_fixture->deleteFromList(name);
        return {};
    }

    // `serve list with ExampleCharacter2 flagged deleted`: the game's list
    // says so of the character from now on, as it sends a flag: in the
    // character's entry, `true`.
    QString serveListWithFlag(const QString &rest)
    {
        static const char *const form
            = "serve list with <name> flagged <deleted | expired | current | ruthless>";
        const QStringList said = rest.split(" flagged ");
        if ((said.size() != 2)
            || !QStringList{"deleted", "expired", "current", "ruthless"}.contains(said[1])) {
            return form;
        }
        return m_fixture->flagInList(said[0], said[1])
                   ? QString()
                   : "the scene's list has no such character: only `scene poe2` has characters";
    }

    // `hold newer version 99.0.0`: the answer to the check for updates made
    // at every start, kept back so that a scenario says when it arrives:
    // while the login window is shown, or once the main window is.
    QString holdNewerVersion(const QString &version)
    {
        m_given.push_back([version](AppFixture &f) {
            f.network->answer("https://api.github.com/repos/smallcatlabs/acquisition-qt/releases",
                              {.body = QString(R"([{"tag_name":"v%1"}])").arg(version).toUtf8(),
                               .hold = true});
        });
        return {};
    }

    // `hold stash 3`: the reply for that tab is kept back until `release`,
    // to look at the window while a refresh is on its way.
    QString holdStash(const QString &rest)
    {
        AppFixture &f = *m_fixture;
        const size_t tab = tabNumber(rest);
        if (tab == 0) {
            return "hold stash <1 to 3>";
        }
        const QString url = f.apiUrl(QString("/stash/%1/%2").arg(f.kLeague, f.tabs[tab - 1].id));
        // What the tab answers now, only later.
        const QByteArray body = "{\"stash\":"
                                + (m_served.contains(tab) ? m_served[tab] : f.tabs[tab - 1].reply)
                                + "}";
        // Only the tab's own reply, not the probe before it, and only until
        // `release`: after it the fixture answers again.
        const auto on = std::make_shared<bool>(true);
        f.network->answer([url, body, on](QNetworkAccessManager::Operation op, const QUrl &asked)
                              -> std::optional<ScriptedNetwork::Answer> {
            if (!*on || (op != QNetworkAccessManager::GetOperation) || (asked.toString() != url)) {
                return std::nullopt;
            }
            return ScriptedNetwork::Answer{.body = body,
                                           .headers = apiHeaders("stash-request-limit"),
                                           .hold = true};
        });
        m_holds.push_back(on);
        return {};
    }

    // The game data's server is asked for its version first, and for the
    // files when that is not the version saved.
    // Each game has its own, and a session asks its game's.
    QString gameDataVersionUrl() const
    {
        return (m_scene == AppFixture::Scene::Poe2Characters)
                   ? "https://repoe-fork.github.io/poe2/version.txt"
                   : "https://repoe-fork.github.io/version.txt";
    }

    // The version a line said the server has, or the one the fixture serves.
    QByteArray gameDataVersion() const
    {
        if (!m_game_data_version.isEmpty()) {
            return m_game_data_version;
        }
        return (m_scene == AppFixture::Scene::Poe2Characters) ? "1.0.0.5.3" : "3.29.3.6";
    }

    QString serveGameDataVersion(const QString &version)
    {
        m_game_data_version = version.toUtf8();
        const auto serve = [version, url = gameDataVersionUrl()](AppFixture &f) {
            f.network->answer(url, {.body = version.toUtf8()});
        };
        if (m_fixture) {
            serve(*m_fixture);
        } else {
            m_given.push_back(serve);
        }
        return {};
    }

    QString holdGameData(const QString &)
    {
        const auto hold = [version = gameDataVersion(), url = gameDataVersionUrl()](AppFixture &f) {
            f.network->answer(url, {.body = version, .hold = true});
        };
        if (m_fixture) {
            hold(*m_fixture);
        } else {
            m_given.push_back(hold);
        }
        m_game_data_held = true;
        return {};
    }

    // From then on the server answers at once, as it did before the hold.
    QString releaseGameData(const QString &)
    {
        if (!std::exchange(m_game_data_held, false)) {
            return "the game data's reply is not kept back";
        }
        const QString url = gameDataVersionUrl();
        m_fixture->network->answer(url, {.body = gameDataVersion()});
        return (m_fixture->network->release(url) == 0) ? "the game data was not asked for yet"
                                                       : QString();
    }

    QString selectShopHistory(const QString &rest)
    {
        const auto *window = m_fixture->window().findChild<QDialog *>("shopUpdateHistory");
        auto *rows = (window && window->isVisible())
                         ? window->findChild<QTreeWidget *>("shopUpdateRows")
                         : nullptr;
        if (!rows) {
            return "the update history window is not open";
        }
        bool ok = false;
        const int row = rest.toInt(&ok);
        if (!ok || (row < 1) || (row > rows->topLevelItemCount())) {
            return QString("the window lists %1 rows").arg(rows->topLevelItemCount());
        }
        rows->setCurrentItem(rows->topLevelItem(row - 1));
        return {};
    }

    // Runs statements on the account's store, on the file: no session has
    // it open before the login.
    QString onUserStore(const QStringList &statements)
    {
        AppFixture &f = *m_fixture;
        QString problem;
        const QString connection = "appdriver-damage";
        {
            QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", connection);
            db.setDatabaseName(QDir(f.dir.filePath("data"))
                                   .filePath(QString("userstore-%1.db").arg(AppFixture::kAccount)));
            if (!db.open()) {
                problem = "the user store does not open";
            }
            QSqlQuery query(db);
            for (const QString &statement : statements) {
                if (problem.isEmpty() && !query.exec(statement)) {
                    problem = "the user store refused it: " + query.lastError().text();
                }
            }
            db.close();
        }
        QSqlDatabase::removeDatabase(connection);
        return problem;
    }

    // `damage stored stash 1 unreadable`, `... outdated`: what a scenario
    // about a store that lost a tab starts over (#518, #521). Nothing a user
    // does leaves a store so, which is why the line says it; it is written
    // on the store's file, which no session has open before the login.
    QString damageStoredStash(const QString &rest)
    {
        AppFixture &f = *m_fixture;
        const size_t tab = tabNumber(rest.section(' ', 0, 0));
        const QString how = rest.section(' ', 1);
        if ((tab == 0) || ((how != "unreadable") && (how != "outdated"))) {
            return "damage stored stash <1 to 3> <unreadable|outdated>";
        }
        if (f.access().hasSession()) {
            return "this comes before `login`: the session has the store open";
        }
        const QString id = f.tabs[tab - 1].id;
        // Unreadable: the store opens, and the read of this tab's row fails.
        const QStringList statements
            = (how == "outdated")
                  ? QStringList{QString("UPDATE stashes SET json_version = 0 WHERE id = '%1'")
                                    .arg(id)}
                  : QStringList{"ALTER TABLE stashes RENAME TO stashes_stored",
                                QString("CREATE VIEW stashes AS SELECT id, realm, league, parent,"
                                        " folder, name, type, stash_index, meta_public,"
                                        " meta_folder, meta_colour, listed_at, json_fetched_at,"
                                        " CASE WHEN id = '%1' THEN abs(-9223372036854775807 - 1)"
                                        " ELSE json_data END AS json_data, json_version"
                                        " FROM stashes_stored")
                                    .arg(id)};
        return onUserStore(statements);
    }

    QString release(const QString &)
    {
        for (const auto &on : std::exchange(m_holds, {})) {
            *on = false;
        }
        if (std::exchange(m_game_data_held, false)) {
            m_fixture->network->answer(gameDataVersionUrl(), {.body = gameDataVersion()});
        }
        return (m_fixture->network->release() == 0) ? "no reply was kept back" : QString();
    }

    QString serveForum(const QString &)
    {
        m_fixture->serveForum();
        return {};
    }

    // The captured page headed "Login Required" (#362) in place of the
    // thread's edit page.
    QString serveForumSignedOut(const QString &)
    {
        AppFixture &f = *m_fixture;
        f.serveForum();
        f.network->answer(f.forumEditUrl(), {.body = f.readFixture("forum/login-required.html")});
        return {};
    }

    // `restart`: the user quits and starts the application again. A process
    // holds one session, so the application ends here, held to the rules of
    // an end, and leaves its data directory for a driver in a new process.
    QString restart(const QString &)
    {
        const QString problem = endRules();
        if (!problem.isEmpty()) {
            return problem;
        }
        m_fixture->dir.setAutoRemove(false);
        const QString data = m_fixture->dir.path();
        m_fixture.reset();
        m_ended = true;
        if (QFile mark(QDir(data).filePath(kHandedOn)); !mark.open(QIODevice::WriteOnly)) {
            QDir(data).removeRecursively();
            return "cannot mark the data directory for the next process";
        }
        m_handed_on = data;
        return {};
    }

    // --- what `check` shows ---

    QString check(const QString &what)
    {
        m_total = -1;
        m_what = what;
        QString rest;
        const Thing *thing = match(things(), what, rest);
        const bool written = thing && (!rest.isEmpty() || (keyOf(thing->form) == thing->form));
        if (!written) {
            return "no such thing to check; tests/scenarios/README.md lists them";
        }
        QStringList lines = (thing->session && !m_fixture->access().hasSession())
                                ? QStringList{"(no session)"}
                                : *(this->*thing->show)(rest);
        for (QString &line : lines) {
            for (const auto &[name, value] : m_secrets) {
                line.replace(value, "<" + name + ">");
            }
            // A file the application names is in a directory that is another
            // at every run, and is written the way the platform writes it.
            for (const QString &directory :
                 {QDir::toNativeSeparators(m_fixture->dir.path()), m_fixture->dir.path()}) {
                for (qsizetype at = line.indexOf(directory); at >= 0;
                     at = line.indexOf(directory, at)) {
                    qsizetype end = at + directory.size();
                    while ((end < line.size()) && !line[end].isSpace()) {
                        ++end;
                    }
                    const QString within = line.mid(at + directory.size(),
                                                    end - at - directory.size());
                    line.replace(at,
                                 end - at,
                                 "<data directory>" + QDir::fromNativeSeparators(within));
                }
            }
            line.replace('\n', "\\n");
            while (line.endsWith(' ')) {
                line.chop(1);
            }
        }
        if (m_total >= 0) {
            m_seen[what] = m_total;
        }
        if ((what == "tree") || (what == "rows")) {
            m_printed[what] = lines;
        }
        m_shown = lines;
        return {};
    }

    // The part of a list that grows (requests, dialogs) which no earlier
    // look at the same thing has shown.
    QStringList since(const QStringList &all)
    {
        m_total = all.size();
        return all.mid(m_seen.value(m_what));
    }

    // `rows` is the tree without its marks, where nothing is selected: which
    // row is current at a start depends on whether the items were in when
    // the tree got the focus.
    QStringList treeLines(bool marks) const
    {
        QStringList lines = viewTranscript(m_fixture->tree(), 2);
        // What the list says in place of rows (#971), after the rows it
        // has, so that a line said beside rows is seen too.
        if (const auto *hint = m_fixture->tree().findChild<QLabel *>("emptyListHint");
            hint && !hint->isHidden()) {
            lines.append(QString("  (%1)").arg(hint->text()));
        }
        for (QString &line : lines) {
            line = marks ? line : line.mid(2);
        }
        return lines;
    }

    std::optional<QStringList> showTree(const QString &) { return treeLines(true); }
    std::optional<QStringList> showRows(const QString &) { return treeLines(false); }
    std::optional<QStringList> showTreeChanges(const QString &)
    {
        return viewTranscriptChanges(m_printed.value("tree"), treeLines(true), {});
    }
    std::optional<QStringList> showRowsChanges(const QString &)
    {
        return viewTranscriptChanges(m_printed.value("rows"), treeLines(false), {});
    }

    std::optional<QStringList> showRow(const QString &name)
    {
        for (const QString &row : viewTranscript(m_fixture->tree(), 2)) {
            if (row.contains(name)) {
                return QStringList{row.mid(2).trimmed()};
            }
        }
        return QStringList{"(no such row)"};
    }

    // The check box of every visible row that has one, which is a tab, a
    // character or a folder, as the tree draws it: ticked, empty, or partly
    // filled, which is a tab that is always refreshed, or a folder whose
    // tabs are not all alike (docs/user/searching.md).
    std::optional<QStringList> showBoxes(const QString &)
    {
        const QTreeView &tree = m_fixture->tree();
        QStringList lines;
        for (QModelIndex row = tree.model()->index(0, 0, tree.rootIndex()); row.isValid();
             row = tree.indexBelow(row)) {
            const QVariant box = row.data(Qt::CheckStateRole);
            if (!box.isValid()) {
                continue;
            }
            const QString drawn = (box.toInt() == Qt::Checked)     ? "ticked"
                                  : (box.toInt() == Qt::Unchecked) ? "empty"
                                                                   : "partly filled";
            lines << drawn + ": " + row.data().toString();
        }
        return lines;
    }

    // The status bar's message, and its labels that are shown.
    std::optional<QStringList> showStatus(const QString &)
    {
        MainWindow &window = m_fixture->window();
        QStringList texts{window.statusBar()->currentMessage()};
        for (const QLabel *label : window.statusBar()->findChildren<QLabel *>()) {
            if (label->isVisible()) {
                texts << label->text();
            }
        }
        texts.removeAll(QString());
        return texts;
    }

    std::optional<QStringList> showMenus(const QString &) { return m_fixture->menuTitles(); }

    // The rows without their time, the marked one after `>`, then what the
    // window says of that one, a time in it as `<time>`.
    std::optional<QStringList> showShopHistory(const QString &)
    {
        const auto *window = m_fixture->window().findChild<QDialog *>("shopUpdateHistory");
        if (!window || !window->isVisible()) {
            return QStringList{"(not open)"};
        }
        const auto *rows = window->findChild<QTreeWidget *>("shopUpdateRows");
        const auto *detail = window->findChild<QPlainTextEdit *>("shopUpdateDetail");
        QStringList lines;
        for (int i = 0; i < rows->topLevelItemCount(); ++i) {
            const QTreeWidgetItem *row = rows->topLevelItem(i);
            QStringList cells;
            for (int column = 1; column < rows->columnCount(); ++column) {
                cells << (row->text(column).isEmpty() ? "-" : row->text(column));
            }
            lines << ((row == rows->currentItem()) ? "> " : "  ") + cells.join(" | ");
        }
        static const QRegularExpression time(R"(\d{4}-\d\d-\d\d \d\d:\d\d:\d\d)");
        for (const QString &line : detail->toPlainText().split('\n', Qt::SkipEmptyParts)) {
            lines << "says: " + QString(line).replace(time, "<time>");
        }
        return lines;
    }

    // The backups folder's entries; whether the status bar says what they
    // use, which is a size of files written here; and how often the log
    // said it.
    std::optional<QStringList> showBackups(const QString &)
    {
        AppFixture &f = *m_fixture;
        const QDir dir(f.dir.path());
        QStringList lines = QDir(backupsFolder(dir))
                                .entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
        const QString said = "Backups use " + backupsSizeText(backupsSize(dir));
        if (f.access().hasSession()) {
            const auto *notice = f.window().statusBar()->findChild<QPushButton *>("backupNotice");
            if (notice && notice->isVisible()) {
                lines << ((notice->text() == said) ? "the status bar says what they use"
                                                   : "the status bar says: " + notice->text());
            }
        }
        const std::lock_guard lock(g_log_mutex);
        if (const qsizetype logged = g_told.filter("Backups use ").size(); logged > 0) {
            lines << QString("the log said what they use: %1 time%2")
                         .arg(logged)
                         .arg((logged == 1) ? "" : "s");
        }
        return lines.isEmpty() ? QStringList{"(none)"} : lines;
    }

    std::optional<QStringList> showGameData(const QString &)
    {
        QStringList found;
        for (const ScriptedNetwork::Request &request : m_fixture->network->requests()) {
            if (request.url.host() == "repoe-fork.github.io") {
                found << verbOf(request) + ' ' + request.url.path();
            }
        }
        return since(found);
    }

    std::optional<QStringList> showEditor(const QString &)
    {
        const PriceEditorControls editor(m_fixture->window());
        if (!editor.value->isVisible()) {
            return QStringList{"(not shown)"};
        }
        const auto shown = [](const QString &name, const QWidget *widget, const QString &text) {
            return QString("%1: %2 (%3)").arg(name, text, widget->isEnabled() ? "on" : "off");
        };
        return QStringList{shown("type", editor.type, editor.type->text()),
                           shown("currency", editor.currency, editor.currency->text()),
                           shown("amount", editor.value, editor.value->text())};
    }

    // A box that holds what it cannot take says so in its tool tip, and
    // shows it in red (ui/fieldvalidity.h).
    std::optional<QStringList> showField(const QString &field)
    {
        QLineEdit *box = nullptr;
        const QString problem = boxNamed(field, box);
        if (!problem.isEmpty()) {
            return QStringList{"(" + problem + ")"};
        }
        const bool marked = !box->toolTip().isEmpty() && !box->styleSheet().isEmpty();
        return QStringList{box->text() + (marked ? "  ! " + box->toolTip() : QString())};
    }

    // `item list` is the menu a right-click on the item list opens, which
    // has no title.
    std::optional<QStringList> showMenu(const QString &title)
    {
        const QMenu *found = nullptr;
        if (title == "item list") {
            for (const QWidget *widget : QApplication::allWidgets()) {
                if (widget->objectName() == "itemListMenu") {
                    found = qobject_cast<const QMenu *>(widget);
                }
            }
        }
        for (const QAction *menu : m_fixture->window().menuBar()->actions()) {
            if (!found && menu->isVisible() && (menu->text() == title)) {
                found = menu->menu();
            }
        }
        if (!found) {
            return QStringList{"(no such menu)"};
        }
        QStringList shown;
        for (const QAction *action : found->actions()) {
            if (action->isVisible() && !action->isSeparator()) {
                shown << (action->isChecked() ? "[x] " : "") + action->text()
                             + (action->isEnabled() ? "" : " (off)");
            }
        }
        return shown;
    }

    std::optional<QStringList> showList(const QString &name)
    {
        const QComboBox *list = listNamed(name);
        return QStringList{list ? entriesOf(*list) : "(no such list)"};
    }

    // What the user store holds on disk, by the names of the scene.
    std::optional<QStringList> showPrices(const QString &)
    {
        QStringList lines;
        for (const auto &[id, price] : m_fixture->storedItemPrices()) {
            lines << "item " + nameOf(id) + ": " + price.asText();
        }
        for (const auto &[id, price] : m_fixture->storedTabPrices()) {
            lines << "tab " + nameOf(id) + ": " + price.asText();
        }
        lines.sort();
        return lines;
    }

    std::optional<QStringList> showRefresh(const QString &) { return since(m_refreshes); }

    std::optional<QStringList> showApi(const QString &) { return since(m_fixture->apiRequests()); }

    // The token endpoint is on the website's host, and `token posts` shows it.
    std::optional<QStringList> showWebsite(const QString &)
    {
        QStringList asked = m_fixture->websiteRequests();
        asked.removeAll("POST " + QUrl(kTokenUrl).path());
        return since(asked);
    }

    // `post hash content`: those fields of each form posted to the forum.
    // `token posts`: every field of each form posted to the token endpoint,
    // on one line.
    QStringList posts(bool forum, const QStringList &wanted)
    {
        QList<QByteArray> forms;
        for (const ScriptedNetwork::Request &request : m_fixture->network->requests()) {
            if ((request.op == QNetworkAccessManager::PostOperation)
                && (request.url.toString() == (forum ? m_fixture->forumEditUrl() : kTokenUrl))) {
                forms << request.body;
            }
        }
        QStringList found;
        for (const QByteArray &form : forms.mid(m_seen.value(m_what))) {
            QStringList fields;
            for (const QByteArray &pair : form.split('&')) {
                const QByteArray name = pair.first(qMax(pair.indexOf('='), 0));
                if (forum && wanted.contains(QString::fromUtf8(name))) {
                    fields << QString::fromUtf8(name) + '=' + AppFixture::formField(form, name);
                } else if (!forum) {
                    fields << QString::fromUtf8(name) + '='
                                  + tokenField(name, AppFixture::formField(form, name));
                }
            }
            found << (forum ? fields : QStringList{fields.join("  ")});
            for (const char unencoded : {'[', ']', '"', ' ', '+', '\''}) {
                if (forum && form.contains(unencoded)) {
                    found << "! the form holds an unencoded character";
                    break;
                }
            }
        }
        m_total = forms.size();
        return found;
    }

    // A field of a request to the token endpoint. Two are others at every
    // run, and are written by what they must be: the verifier the challenge
    // of the browser's address was made from, and the address the browser
    // was told to come back to.
    QString tokenField(const QByteArray &name, const QString &value) const
    {
        const QUrlQuery asked = authorizeAsked();
        if (name == "code_verifier") {
            const QString challenge = QString::fromLatin1(
                QCryptographicHash::hash(value.toLatin1(), QCryptographicHash::Sha256)
                    .toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
            return (challenge == asked.queryItemValue("code_challenge", QUrl::FullyDecoded))
                       ? "<the verifier of the challenge>"
                       : "<a verifier of another challenge>";
        }
        if (name == "redirect_uri") {
            return (value == asked.queryItemValue("redirect_uri", QUrl::FullyDecoded))
                       ? "<where the browser was told to come back>"
                       : "<another address>";
        }
        return value;
    }

    std::optional<QStringList> showPost(const QString &fields)
    {
        return posts(true, fields.split(' '));
    }
    std::optional<QStringList> showTokenPosts(const QString &) { return posts(false, {}); }

    std::optional<QStringList> showDialogs(const QString &) { return since(m_fixture->dialogs); }
    // An address the browser was sent to. The login's holds a state, a
    // challenge and a port that are others at every run: each is written by
    // its name when it is there, so a file can expect the line, and the
    // state, which is a secret, is never printed.
    std::optional<QStringList> showBrowser(const QString &)
    {
        QStringList shown;
        for (const QString &address : m_browser.opened) {
            const QUrl url(address);
            if (!url.hasQuery() || !QUrlQuery(url).hasQueryItem("code_challenge")) {
                shown << address;
                continue;
            }
            QStringList asked;
            for (const auto &[name, value] : QUrlQuery(url).queryItems(QUrl::FullyDecoded)) {
                QString written = value;
                if (((name == "state") || (name == "code_challenge")) && !value.isEmpty()) {
                    written = "<" + QString(name).remove("code_") + ">";
                } else if (name == "redirect_uri") {
                    written.replace(QRegularExpression(":\\d+/"), ":<port>/");
                }
                asked << name + '=' + written;
            }
            shown << url.toString(QUrl::RemoveQuery) + "  " + asked.join("  ");
        }
        return since(shown);
    }

    std::optional<QStringList> showListener(const QString &)
    {
        return QStringList{listener() ? "open" : "closed"};
    }

    // The style sheet in force, by the name of the theme it is.
    std::optional<QStringList> showTheme(const QString &)
    {
        const QString sheet = qApp->styleSheet();
        for (const QString theme : {"light", "dark"}) {
            QFile file(QString(":qdarkstyle/%1/%1style.qss").arg(theme));
            if (file.open(QFile::ReadOnly | QFile::Text) && (sheet == file.readAll())) {
                return QStringList{theme};
            }
        }
        return QStringList{sheet.isEmpty() ? "default" : "(a style sheet of no theme)"};
    }

    // What stands where the selected item's picture goes: the picture, or
    // what is written there while there is none.
    std::optional<QStringList> showIcon(const QString &)
    {
        const auto *picture = m_fixture->window().findChild<QLabel *>("imageLabel");
        if (!picture || !picture->isVisible()) {
            return QStringList{"(not shown)"};
        }
        return QStringList{picture->pixmap().isNull() ? picture->text() : "shown"};
    }

    std::optional<QStringList> showLogin(const QString &)
    {
        // A button that cannot be pressed and an error that is not shown
        // are said: the text alone would read the same.
        const LoginDialog &dialog = m_fixture->access().login();
        const auto *button = dialog.findChild<QPushButton *>("authenticateButton");
        const auto *error = dialog.findChild<QLabel *>("errorLabel");
        return QStringList{
            "button: " + button->text() + (button->isEnabled() ? "" : " (off)"),
            "says: " + dialog.findChild<QLabel *>("authenticateLabel")->text(),
            "error: " + error->text()
                + ((error->isHidden() && !error->text().isEmpty()) ? " (not shown)" : ""),
            "realm: " + entriesOf(*dialog.findChild<QComboBox *>("realmComboBox")),
            "league: " + entriesOf(*dialog.findChild<QComboBox *>("leagueComboBox")),
            QString("Login: ")
                + (dialog.findChild<QPushButton *>("loginButton")->isEnabled() ? "on" : "off"),
        };
    }

    std::optional<QStringList> showSession(const QString &)
    {
        AppFixture &f = *m_fixture;
        const bool session = f.access().hasSession();
        QStringList lines;
        if (session) {
            const SessionIdentity &who = f.access().identity();
            lines << QString("account %1, realm %2, league %3")
                         .arg(who.account(), who.realm(), who.league());
        } else {
            lines << "(no session)";
        }
        const QSettings &saved = f.settings();
        lines << QString("saved: account %1, realm %2, league %3")
                     .arg(saved.value("account").toString(),
                          saved.value("realm").toString(),
                          saved.value("league").toString());
        lines << QString("login window %1, main window %2")
                     .arg(f.access().login().isVisible() ? "shown" : "hidden",
                          (session && f.window().isVisible()) ? "shown" : "hidden");
        return lines;
    }

    std::optional<QStringList> showStoredToken(const QString &)
    {
        // A connection of its own beside the application's.
        const QString stored = GlobalStore(m_fixture->dataDir()).token();
        // Nothing stored is not read: the reader logs what it cannot read.
        if (stored.isEmpty()) {
            return QStringList{"(none)"};
        }
        const auto token = json::readOAuthToken(stored.toUtf8());
        if (!token) {
            return QStringList{"(cannot be read)"};
        }
        return QStringList{"account " + token->username,
                           "access " + token->access_token.reveal(),
                           "refresh " + token->refresh_token.reveal()};
    }

    // The session id the network would send to the website.
    std::optional<QStringList> showCookie(const QString &)
    {
        for (const QNetworkCookie &cookie :
             m_fixture->network->cookieJar()->cookiesForUrl(QUrl(m_fixture->forumEditUrl()))) {
            if (cookie.name() == "POESESSID") {
                return QStringList{"POESESSID=" + QString::fromUtf8(cookie.value())};
            }
        }
        return QStringList{"(no POESESSID cookie)"};
    }

    // A tool of the control (src/control, #930), called as `acquisition
    // control` calls it: over the socket of the application's data directory.
    // The application answers on this thread's event loop, so the socket is
    // waited for there and never blocked on.
    std::optional<QStringList> showControl(const QString &rest)
    {
        QJsonObject arguments;
        if (const QString given = rest.section(' ', 1).trimmed(); !given.isEmpty()) {
            const QJsonDocument document = QJsonDocument::fromJson(given.toUtf8());
            if (!document.isObject()) {
                return QStringList{"(the arguments are not a JSON object)"};
            }
            arguments = document.object();
        }
        const QDir dir(m_fixture->dir.path());
        QLocalSocket socket;
        socket.connectToServer(controlSocketName(dir));
        waitFor([&] { return socket.state() != QLocalSocket::ConnectingState; });
        if (socket.state() != QLocalSocket::ConnectedState) {
            return QStringList{controlNotListening(dir)};
        }
        socket.write(mcp::line(mcp::callRequest(rest.section(' ', 0, 0), arguments)));
        waitFor([&] {
            return socket.canReadLine() || (socket.state() != QLocalSocket::ConnectedState);
        });
        if (!socket.canReadLine()) {
            return QStringList{"(no answer)"};
        }
        const auto answer = mcp::readCallAnswer(socket.readLine());
        if (!answer) {
            return QStringList{"(refused: " + answer.error() + ")"};
        }
        QStringList lines = withFetchTimes(withTradeSearches(controlText(*answer))).split('\n');
        if (answer->failed) {
            lines.prepend("(the tool could not)");
        }
        return lines;
    }

    // A trade link that the application wrote ends in its search, gzipped
    // (T36), and the bytes of that differ with the zlib Qt was built on. So
    // an answer is printed with the search each link holds, between `<` and
    // `>`, in place of those bytes.
    static QString withTradeSearches(QString text)
    {
        static const QRegularExpression link(
            "(https://www\\.pathofexile\\.com/trade/search/[^\"\\s]*/)([A-Za-z0-9_-]+)");
        qsizetype from = 0;
        for (auto found = link.match(text, from); found.hasMatch(); found = link.match(text, from)) {
            const auto search = Util::gunzip(QByteArray::fromBase64(found.captured(2).toLatin1(),
                                                                    QByteArray::Base64UrlEncoding));
            const QString shown = search ? '<' + QString::fromUtf8(*search) + '>'
                                         : found.captured(2);
            text.replace(found.capturedStart(2), found.capturedLength(2), shown);
            from = found.capturedStart(2) + shown.size();
        }
        return text;
    }

    // A place's row says when its items were fetched, and `status` when the
    // last refresh ended (`last_refresh_ended`), which are other times at
    // every run. So an answer is printed with `<just now>` in place of a
    // time under either key that is written as a row writes one, in UTC to
    // the second, and lies in the ten minutes before now: the fixture stores
    // its tabs when a scenario begins, and a refresh of the scenario stores
    // what it fetches. Any other time, and a time written otherwise, is
    // printed as it is, and so fails the scenario.
    static QString withFetchTimes(QString text)
    {
        static const QRegularExpression fetched(
            R"re("(?:fetched|last_refresh_ended)": ?"(\d{4}-\d\d-\d\dT\d\d:\d\d:\d\dZ)")re");
        const QDateTime now = QDateTime::currentDateTimeUtc();
        qsizetype from = 0;
        for (auto found = fetched.match(text, from); found.hasMatch();
             found = fetched.match(text, from)) {
            const QDateTime at = QDateTime::fromString(found.captured(1), Qt::ISODate);
            const qint64 ago = at.isValid() ? at.secsTo(now) : -1;
            const QString shown = ((ago >= 0) && (ago <= 600)) ? QString("<just now>")
                                                               : found.captured(1);
            text.replace(found.capturedStart(1), found.capturedLength(1), shown);
            from = found.capturedStart(1) + shown.size();
        }
        return text;
    }

    // The bar of search tabs, without the "+" at its end that adds one.
    std::optional<QStringList> showSearchTabs(const QString &)
    {
        QStringList lines;
        for (const QTabBar *bar : m_fixture->window().findChildren<QTabBar *>()) {
            if ((bar->count() == 0) || (bar->tabText(bar->count() - 1) != "+")) {
                continue;
            }
            for (int tab = 0; tab + 1 < bar->count(); ++tab) {
                lines << ((tab == bar->currentIndex()) ? "> " : "  ") + bar->tabText(tab);
            }
        }
        return lines;
    }

    std::optional<QStringList> showClipboard(const QString &)
    {
        return QApplication::clipboard()->text().split('\n');
    }

    // For a look and not for a file: a line of the log may hold a path
    // or a time.
    std::optional<QStringList> showLog(const QString &)
    {
        m_varies = true;
        const std::lock_guard lock(g_log_mutex);
        const QStringList lines = g_told.mid(m_told_seen).join('\n').split('\n', Qt::SkipEmptyParts);
        m_told_seen = g_told.size();
        return lines;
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

    // --- the rules every line is held to ---

    // Once somebody has logged in: the tree's model is checked by Qt's model
    // tester at every change, and is not reset inside a refresh. A search
    // tab has its own model, so the tree's is looked at again after every
    // line.
    void watchSession()
    {
        if (!m_fixture || !m_fixture->access().hasSession()) {
            return;
        }
        ItemsManager &items = m_fixture->access().itemsManager();
        if (!items.property("acq_driver_watched").toBool()) {
            // When the stored items are in; how each refresh ends; and from
            // the worker's refreshStarted to its refreshFinished, a refresh
            // is on its way.
            items.setProperty("acq_driver_watched", true);
            QObject::connect(&items, &ItemsManager::itemsRefreshed, &items, [this](bool initial) {
                m_loaded |= initial;
            });
            // The pair is the worker's own: once each for an update it
            // accepts. A request is not a refresh: one the worker refuses,
            // or drops without a word, sets nothing, and one it keeps while
            // the stored items load (#994) starts after they are published,
            // so the first filling of the tree, which may reset its model,
            // is inside no refresh.
            QObject::connect(&m_fixture->access().itemsWorker(),
                             &RefreshWorker::refreshStarted,
                             &items,
                             [this] { m_in_refresh = true; });
            QObject::connect(&items,
                             &ItemsManager::refreshFinished,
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
        if (!model || model->property("acq_driver_watched").toBool()) {
            return;
        }
        model->setProperty("acq_driver_watched", true);
        new QAbstractItemModelTester(model,
                                     QAbstractItemModelTester::FailureReportingMode::Warning,
                                     model);
        QObject::connect(model, &QAbstractItemModel::modelReset, model, [this] {
            m_resets_in_refresh += m_in_refresh ? 1 : 0;
        });
    }

    // Empty when every rule holds.
    QString brokenRules()
    {
        // Each is told once: the driver may go on after it.
        QStringList found;
        if (m_fixture) {
            // The verifier of a code exchange is the login's own making, and
            // no more for the log than the code: it is known from the
            // request that carried it.
            for (const ScriptedNetwork::Request &request : m_fixture->network->requests()) {
                if (request.url.toString() != kTokenUrl) {
                    continue;
                }
                const QString verifier = AppFixture::formField(request.body, "code_verifier");
                const auto known = [&](const auto &secret) { return secret.second == verifier; };
                if (!verifier.isEmpty() && std::ranges::none_of(m_secrets, known)) {
                    m_secrets.push_back({"verifier", verifier});
                }
            }
            const QStringList unanswered = m_fixture->network->unanswered();
            for (const QString &url : unanswered.mid(m_unanswered)) {
                found << "a request the script does not answer: " + url;
            }
            m_unanswered = unanswered.size();
        }
        const std::lock_guard lock(g_log_mutex);
        for (const auto &[name, value] : m_secrets) {
            if (!m_leaked.contains(name) && g_log.join('\n').contains(value)) {
                found << "the log holds the secret <" + name + ">";
                m_leaked << name;
            }
        }
        for (const QString &line : std::exchange(g_errors, {})) {
            const bool expected = std::ranges::any_of(m_expected_errors, [&](const QString &text) {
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

    // At an end: nothing opened that no `check` showed, and the search for
    // secrets in the log would have found one.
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
            // Not a secret itself: the log goes on being looked at.
            const QString control = "the driver's log capture control";
            spdlog::trace("{}", control.toStdString());
            const std::lock_guard lock(g_log_mutex);
            if (!g_log.contains(control)) {
                found << "the log is not captured: a logged secret would not be seen";
            }
        }
        return found.join('\n');
    }

    const Options m_options;
    std::vector<std::function<void(AppFixture &)>> m_given;
    std::vector<std::pair<QString, QString>> m_secrets; // name, value
    QStringList m_expected_errors;
    DriverBrowser m_browser;
    bool m_before_started = false; // before(): the earlier process was past its `start`
    bool m_resumed = false;
    bool m_ended = false;  // `restart` ended the application
    bool m_did = false;    // the line being done did what it says, though it has a problem
    bool m_varies = false; // what the line being done shows is not for a file to expect
    std::optional<QStringList> m_shown;         // by the line being done, a `check`
    QString m_handed_on;                        // by the line being done, a `restart`
    QString m_what;                             // what the `check` being done shows
    QHash<QString, qsizetype> m_seen;           // of a list that grows, by what shows it
    qsizetype m_total = -1;                     // of the list the last look read
    QHash<QString, QStringList> m_printed;      // the tree, and its rows, as last shown in full
    QStringList m_refreshes;                    // how each refresh ended
    std::vector<std::shared_ptr<bool>> m_holds; // the replies kept back: whether each still is
    std::map<size_t, QByteArray> m_served;      // what a tab answers, where a line said
    bool m_loaded = false;                      // the session's stored items are in
    QPointer<QLineEdit> m_box;                  // the one typed in last
    AppFixture::Scene m_scene{AppFixture::Scene::StashTabs};
    QByteArray m_game_data_version; // where a line said it; else the fixture's
    bool m_game_data_held{false};
    bool m_price_chosen{false}; // a line chose the price's type or currency for these rows
    std::optional<QString> m_answer;
    bool m_in_refresh = false;
    int m_resets_in_refresh = 0;
    qsizetype m_unanswered = 0; // unanswered requests a line was told of
    QStringList m_leaked;       // secrets found in the log, by name
    qsizetype m_told_seen = 0;  // of g_told, what `check log` has shown
    size_t m_told = 0;          // requests news() has told of
    QStringList m_told_window;  // the status bar and the tree, as it last told them
    // Last, so it goes first: the application ends before what it uses.
    std::unique_ptr<AppFixture> m_fixture;
};

std::vector<AppDriver::Word> AppDriver::words()
{
    return listed(Impl::lines());
}

std::vector<AppDriver::Word> AppDriver::things()
{
    return listed(Impl::things());
}

bool AppDriver::isHandedOn(const QString &directory)
{
    return QFile::exists(QDir(directory).filePath(kHandedOn));
}

AppDriver::AppDriver()
    : AppDriver(Options{})
{}

AppDriver::AppDriver(Options options)
    : d(std::make_unique<Impl>(std::move(options)))
{}

AppDriver::~AppDriver() = default;

void AppDriver::before(const QString &line)
{
    d->before(line);
}

AppDriver::Answer AppDriver::line(const QString &line)
{
    return d->line(line);
}

AppDriver::Answer AppDriver::end()
{
    return d->end();
}

QImage AppDriver::picture()
{
    return d->picture();
}

QStringList AppDriver::news()
{
    return d->news();
}

#include "appdriver.moc"
