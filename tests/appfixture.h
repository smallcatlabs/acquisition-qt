// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QApplication>
#include <QBuffer>
#include <QComboBox>
#include <QDateTime>
#include <QDeadlineTimer>
#include <QDialog>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QSettings>
#include <QStandardPaths>
#include <QStatusBar>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QToolButton>
#include <QTreeView>

#include <algorithm>
#include <chrono>
#include <functional>
#include <memory>
#include <optional>
#include <unordered_map>
#include <utility>
#include <vector>

#include "application.h"
#include "applicationtestaccess.h"
#include "appsettings.h"
#include "buyout.h"
#include "datastore/buyoutrepo.h"
#include "datastore/characterrepo.h"
#include "datastore/globalstore.h"
#include "datastore/stashrepo.h"
#include "datastore/userstore.h"
#include "itemsmanager.h"
#include "poe/types/character.h"
#include "poe/types/stashtab.h"
#include "priceeditordriver.h"
#include "refreshoutcome.h"
#include "scenarioclock.h"
#include "scriptednetwork.h"
#include "testfixtures.h"
#include "ui/logindialog.h"
#include "ui/mainwindow.h"
#include "ui/menuchoicebutton.h"
#include "util/json_readers.h"
#include "util/oauthmanager.h"
#include "util/oauthtoken.h"

// The real Application in a test (#377): everything main() builds, over a
// temporary data directory, with the network answered by a ScriptedNetwork
// and on a clock the scenario can skip (ScenarioClock). Nothing else is
// replaced: the login dialog, the session, the rate limiter, the worker, the
// stores on disk and the main window are the application's own, wired by the
// application.
//
// The clock is what the session waits on between requests: the rate
// limiter's pacing and spacing, and the shop's pauses. It runs in real time,
// so a scenario that waits with QTest::qWaitFor sees the application as a
// user does, a quarter of a second for each request. waitFor() and settle()
// below, and refresh(), skip those waits instead of sitting through them:
// use them for whatever the session is waited for.
//
// One scenario per process (acq_add_scenario_test): a process holds one user
// session, and the session's owners may only be destroyed once no further
// event is processed. The fixture is therefore a local of the test function,
// destroyed when it returns; only Qt Test's own clean-up follows.
//
// The application starts as one that is installed and signed in, the state
// a user is in at nearly every start:
//   - the data directory is one this version of Acquisition made. Its global
//     store was made, and the version recorded in it, by the application's
//     own start-up (OpenGlobalStore) while the directory was empty, as
//     at a first run; so the start under test finds its own version and
//     makes no backup (#292). A directory the fixture filled without it is
//     one of "UNKNOWN-VERSION", which every start backs up and says so;
//   - that store holds the login an earlier run left (kStoredToken), which
//     the application refreshes as it starts, at the scripted token
//     endpoint (kRenewedToken). The session logIn() starts is then one of a
//     login in force, the only kind the login window starts (F77).
// A scenario about another start says so before the application is built:
// noStoredLogin(), removeAccountData(), or what it writes itself.
//
// What it does not exercise: the cookies Qt attaches to a request, and the
// values of the headers NetworkManager adds, which are added but not recorded
// (scriptednetwork.h). logIn() starts where the login dialog ends; the
// dialog and the OAuth exchange before it are the login's scenario files'
// (tests/scenarios).
// The scripted API has one rate-limit rule with room to spare, so the
// limiter's waits beyond its own spacing between sends never happen here,
// unless a scenario scripts a rule of its own.
//
// The scene is three stash tabs from tests/fixtures/scenes, real replies:
// they are in the user store before the application starts, as after an
// earlier run, and the scripted API serves the same replies to a refresh.
//
// Scene::Poe2Characters is a session of the realm `poe2` instead (#643): an
// account's real character list, of which the store holds the entries of the
// session's league, and no character read yet. The API serves the three of
// them that are scenes; a request for another is one the script does not
// answer.
class AppFixture
{
public:
    static constexpr const char *kAccount = "ExampleAccount#0000";
    static constexpr const char *kRealm = "pc";
    static constexpr const char *kLeague = "Hardcore";
    static constexpr const char *kPoe2Realm = "poe2";
    static constexpr const char *kPoe2League = "Early Access";

    // The login an earlier run stored, and the one the token endpoint
    // grants for it, by the names their two parts are made from
    // (tokenPart).
    static constexpr const char *kStoredToken = "kept";
    static constexpr const char *kRenewedToken = "renewed";
    static constexpr const char *kTokenUrl = "https://www.pathofexile.com/oauth/token";

    enum class Scene { StashTabs, Poe2Characters };

    // The session the stash scene logs in as.
    static SessionIdentity identity() { return makeTestIdentity(kAccount, kRealm, kLeague); }
    // The session this fixture's scene logs in as.
    SessionIdentity session() const
    {
        return (m_scene == Scene::Poe2Characters)
                   ? makeTestIdentity(kAccount, kPoe2Realm, kPoe2League)
                   : identity();
    }

    // One tab of the scene, as the API sent it.
    struct Tab
    {
        QString id;
        QString name;
        QByteArray reply; // the reply's `stash` object, byte for byte
    };

    // `before_start` runs once the scene and the script are in place and
    // before the application is built: what the application reads or asks
    // for while it is built (a stored OAuth token, the token endpoint) has to
    // be there by then.
    explicit AppFixture(const std::function<void(AppFixture &)> &before_start = {},
                        Scene scene = Scene::StashTabs)
        : m_scene(scene)
    {
        QStandardPaths::setTestModeEnabled(true);
        if (!dir.isValid()) {
            qFatal("AppFixture: no temporary directory");
        }
        // In the order of a first run: the start makes the global store,
        // the login the account's.
        seedGlobalStore();
        if (m_scene == Scene::Poe2Characters) {
            seedPoe2CharacterList();
        } else {
            for (const char *file : {"stash-two-items.json",
                                     "stash-priced-by-name.json",
                                     "stash-priced-by-note.json"}) {
                const QByteArray reply = readScene(file);
                const auto stash = json::readStash(reply);
                if (!stash) {
                    qFatal("AppFixture: %s does not read as a stash", file);
                }
                tabs.push_back({stash->id, stash->name, reply});
            }
            m_rows = int(tabs.size());
            seedUserStore();
        }
        m_settings = std::make_unique<QSettings>(dir.filePath("settings.ini"), QSettings::IniFormat);
        seedSettings();

        // A modal dialog would block the test until CTest's timeout; close it
        // and keep its title and text, so the scenario fails with what it said.
        QObject::connect(&m_dialog_watch, &QTimer::timeout, &m_dialog_watch, [this] {
            for (QWidget *window : QApplication::topLevelWidgets()) {
                if (!window->isVisible() || !window->isModal()) {
                    continue;
                }
                // A dialog that asks for a text and has an answer waiting
                // gets it, as from a user who types it and presses OK.
                if (auto *input = qobject_cast<QInputDialog *>(window);
                    input && !m_input_answers.isEmpty()) {
                    input->setTextValue(m_input_answers.takeFirst());
                    input->accept();
                    continue;
                }
                // A message box is known by what it says: it has no title
                // on macOS (QMessageBox::setWindowTitle does nothing there,
                // as Apple's guidelines ask), so its title is in no
                // expectation.
                const auto *box = qobject_cast<QMessageBox *>(window);
                const QString said = box ? box->text() : window->windowTitle();
                if (dialogs.isEmpty() || (dialogs.last() != said)) {
                    dialogs << said;
                }
                // done(), not close(): a message box with no single escape
                // button ignores a close, and no button is clicked this way.
                if (auto *dialog = qobject_cast<QDialog *>(window)) {
                    dialog->done(QDialog::Rejected);
                } else {
                    window->close();
                }
            }
        });
        m_dialog_watch.start(100);

        start(before_start);
    }

    // Ends the application and builds it again over the same data directory,
    // with a new script, as when the user quits Acquisition and starts it
    // again. `before_start` runs as the constructor's does. Only while
    // nobody has logged in: a process holds one user session.
    void restart(const std::function<void(AppFixture &)> &before_start = {})
    {
        if (access().hasSession()) {
            qFatal("AppFixture: restart() after a login");
        }
        app.reset();
        start(before_start);
    }

    // The settings file by its raw keys, sharing what the application's own
    // AppSettings holds, as every QSettings on one file in a process does.
    QSettings &settings() const { return *m_settings; }

    ApplicationTestAccess access() const { return ApplicationTestAccess(*app); }

    // What the login dialog does once the user is authenticated and presses
    // Login. The OAuth exchange before it is the login's scenario files'.
    // The dialog offers Login once the stored login is refreshed, so that
    // is waited for: no session starts on a login still being renewed.
    void logIn()
    {
        (void) QTest::qWaitFor(
            [this] { return access().oauth().state() != OAuthManager::LoginState::Renewing; },
            10000);
        emit access().login().LoginRequested(session());
    }

    MainWindow &window() const { return access().mainWindow(); }

    QTreeView &tree() const
    {
        auto *view = window().findChild<QTreeView *>("treeView");
        if (!view) {
            qFatal("AppFixture: the main window has no treeView");
        }
        return *view;
    }

    // Logs in and waits until the cached items are in the tree.
    bool logInAndLoad()
    {
        logIn();
        return QTest::qWaitFor([this] { return tree().model()->rowCount() == m_rows; }, 10000);
    }

    // The first row, a tab's header or an item, whose name contains `text`.
    // A scenario names rows it knows are shown, so none found is fatal.
    QModelIndex row(const QString &text) const
    {
        const QAbstractItemModel &model = *tree().model();
        for (int tab = 0; tab < model.rowCount(); ++tab) {
            const QModelIndex header = model.index(tab, 0);
            if (header.data().toString().contains(text)) {
                return header;
            }
            for (int item = 0; item < model.rowCount(header); ++item) {
                const QModelIndex index = model.index(item, 0, header);
                if (index.data().toString().contains(text)) {
                    return index;
                }
            }
        }
        qFatal("AppFixture: the tree shows no row named %s", qPrintable(text));
    }

    // Makes `text`'s row the current row and the only selected one, as a
    // click on it does.
    void select(const QString &text)
    {
        tree().selectionModel()->setCurrentIndex(row(text),
                                                 QItemSelectionModel::ClearAndSelect
                                                     | QItemSelectionModel::Rows);
    }

    // Waits until `done` says so, without sitting through the application's
    // own waits: whenever the event loop has nothing left to deliver and
    // `done` is not yet true, the clock is moved to the next thing the
    // application waits for on it. So everything a wait's end causes has
    // happened before the next wait is skipped. False if `done` was not true
    // in time.
    bool waitFor(const std::function<bool()> &done,
                 std::chrono::milliseconds timeout = std::chrono::seconds(10))
    {
        const QDeadlineTimer deadline(timeout);
        while (true) {
            settleEvents();
            if (done()) {
                return true;
            }
            if (deadline.hasExpired()) {
                return false;
            }
            if (!clock->skipToNext()) {
                // What is waited for is outside the clock: another thread,
                // a socket, a timer of Qt's.
                QTest::qWait(1);
            }
        }
    }

    // Lets everything the application has put off happen: runs the event
    // loop and the clock until nothing is left in the one and nothing waits
    // on the other. A scenario that expects nothing more to happen calls
    // this and then looks; it does not sleep past a pause. What another
    // thread brings, or a timer that is not on the clock, is not waited for.
    void settle()
    {
        for (int skipped = 0; skipped < 10000; ++skipped) {
            settleEvents();
            if (!clock->skipToNext()) {
                return;
            }
        }
        qFatal("AppFixture: the application still waits on its clock after 10000 skips");
    }

    // Runs `start`, which asks for a refresh, and waits for the refresh's one
    // terminal event, skipping the limiter's waits. Empty if none came in
    // time.
    std::optional<RefreshOutcome> refresh(const std::function<void()> &start)
    {
        std::optional<RefreshOutcome> outcome;
        const auto connection = QObject::connect(&access().itemsManager(),
                                                 &ItemsManager::RefreshFinished,
                                                 &access().itemsManager(),
                                                 [&outcome](const RefreshOutcome &finished) {
                                                     outcome = finished;
                                                 });
        start();
        const bool finished = waitFor([&outcome] { return outcome.has_value(); },
                                      std::chrono::seconds(30));
        QObject::disconnect(connection);
        return finished ? outcome : std::nullopt;
    }

    // True for a refresh that completed with every source fetched.
    static bool isClean(const std::optional<RefreshOutcome> &outcome)
    {
        const auto *completed = outcome ? std::get_if<CompletedRefresh>(&*outcome) : nullptr;
        return completed && completed->skipped.empty();
    }

    // The item named `text` in a menu of the application, the tree's context
    // menu included: what a click on that menu entry triggers.
    QAction &menuAction(const QString &text) const
    {
        for (QWidget *widget : QApplication::allWidgets()) {
            if (const auto *menu = qobject_cast<QMenu *>(widget)) {
                for (QAction *action : menu->actions()) {
                    if (action->text() == text) {
                        return *action;
                    }
                }
            }
        }
        qFatal("AppFixture: no menu has an item named %s", qPrintable(text));
    }

    // Triggers the menu item named `menu_text`, which asks for a text in a
    // dialog, and gives the dialog `answer`. False if no dialog took it.
    bool answerMenuDialog(const QString &menu_text, const QString &answer)
    {
        return answerDialog([&] { menuAction(menu_text).trigger(); }, answer);
    }

    // The same for anything that asks for a text in a dialog: `asks` is a
    // click on a button, or a menu item triggered.
    bool answerDialog(const std::function<void()> &asks, const QString &answer)
    {
        m_input_answers << answer;
        // The dialog runs its own event loop inside `asks`; the dialog
        // watch answers it from there.
        asks();
        const bool taken = m_input_answers.isEmpty();
        m_input_answers.clear();
        return taken;
    }

    // The forum from now on, for the thread the captured pages in
    // tests/fixtures/forum belong to: the website's list of stash tabs, the
    // thread's edit page, and the page a saved edit answers with. A scenario
    // that never calls this fails on any request to the website.
    static constexpr const char *kForumThread = "3445874";
    static QString forumEditUrl()
    {
        return QString("https://www.pathofexile.com/forum/edit-thread/") + kForumThread;
    }
    void serveForum()
    {
        // The tab list is a real reply of the website (#630), of another
        // league than the fixture's tabs. Each of them takes the place its
        // own reply's `index` gives, with its name and with its id for the
        // first ten characters of the id there. The fixture has no folder, so
        // the website's number is that index (T24).
        QJsonObject reply = QJsonDocument::fromJson(readScene("website-stash-index.json")).object();
        QJsonArray listed = reply["tabs"].toArray();
        for (const Tab &tab : tabs) {
            const int place = QJsonDocument::fromJson(tab.reply).object()["index"].toInt(-1);
            QJsonObject entry = listed.at(place).toObject();
            if (entry.isEmpty()) {
                qFatal("AppFixture: the website's tab list has no place %d", place);
            }
            entry["n"] = tab.name;
            entry["id"] = tab.id + entry["id"].toString().sliced(tab.id.size());
            listed.replace(place, entry);
        }
        reply["tabs"] = listed;
        const QByteArray index = QJsonDocument(reply).toJson(QJsonDocument::Compact);
        network->answer([index](QNetworkAccessManager::Operation,
                                const QUrl &asked) -> std::optional<ScriptedNetwork::Answer> {
            if (asked.toString(QUrl::RemoveQuery)
                == "https://www.pathofexile.com/character-window/get-stash-items") {
                return apiAnswer("backend-item-request-limit", index);
            }
            return std::nullopt;
        });
        const QByteArray edit_page = readFixture("forum/edit-thread.html");
        const QByteArray saved_page = readFixture("forum/after-edit-thread.html");
        network->answer(
            [edit_page, saved_page](QNetworkAccessManager::Operation op,
                                    const QUrl &asked) -> std::optional<ScriptedNetwork::Answer> {
                if (asked.toString() != forumEditUrl()) {
                    return std::nullopt;
                }
                const bool post = (op == QNetworkAccessManager::PostOperation);
                return ScriptedNetwork::Answer{.body = post ? saved_page : edit_page};
            });
    }

    // The forms posted to the forum so far, as sent.
    QList<QByteArray> forumPosts() const
    {
        QList<QByteArray> bodies;
        for (const ScriptedNetwork::Request &request : network->requests()) {
            if ((request.op == QNetworkAccessManager::PostOperation)
                && (request.url.toString() == forumEditUrl())) {
                bodies << request.body;
            }
        }
        return bodies;
    }

    // One field of a posted form, decoded as a form decoder reads it: "+"
    // is a space and "%xx" a byte.
    static QString formField(const QByteArray &form, const QByteArray &name)
    {
        for (const QByteArray &pair : form.split('&')) {
            const qsizetype equals = pair.indexOf('=');
            if ((equals >= 0) && (pair.first(equals) == name)) {
                QByteArray value = pair.mid(equals + 1);
                value.replace('+', ' ');
                return QString::fromUtf8(QByteArray::fromPercentEncoding(value));
            }
        }
        return "(no field " + QString::fromUtf8(name) + ")";
    }

    // Every request made to the website so far, as "GET /forum/edit-thread/1",
    // in order, the login's posts to the token endpoint among them.
    QStringList websiteRequests() const
    {
        QStringList found;
        for (const ScriptedNetwork::Request &request : network->requests()) {
            if (request.url.host() != "www.pathofexile.com") {
                continue;
            }
            const char *verb = (request.op == QNetworkAccessManager::HeadOperation)   ? "HEAD "
                               : (request.op == QNetworkAccessManager::PostOperation) ? "POST "
                                                                                      : "GET ";
            found << verb + request.url.toString(QUrl::RemoveScheme | QUrl::RemoveAuthority);
        }
        return found;
    }

    // Every stash and character request made so far, probes included, as
    // "HEAD /stash/Hardcore" or "GET /stash/Hardcore/<id>", in order.
    QStringList apiRequests() const
    {
        QStringList found;
        for (const ScriptedNetwork::Request &request : network->requests()) {
            const QString url = request.url.toString();
            const QString path = url.mid(apiUrl("").size());
            if (url.startsWith(apiUrl(""))
                && (path.startsWith("/stash") || path.startsWith("/character"))) {
                const bool head = (request.op == QNetworkAccessManager::HeadOperation);
                found << (head ? "HEAD " : "GET ") + path;
            }
        }
        return found;
    }

    // The stash and character requests made so far, as "/stash/Hardcore/<id>",
    // in the order they were made.
    QStringList apiGets() const
    {
        QStringList paths;
        for (const QString &url :
             network->requested(QNetworkAccessManager::GetOperation, apiUrl(""))) {
            const QString path = url.mid(apiUrl("").size());
            if (path.startsWith("/stash") || path.startsWith("/character")) {
                paths << path;
            }
        }
        return paths;
    }

    // The titles of the window's menus, in the order of its menu bar, and
    // the entries of the one titled `title`: those that are shown.
    QStringList menuTitles() const { return shownTexts(window().menuBar()->actions()); }
    QStringList menuEntries(const QString &title) const
    {
        for (const QAction *action : window().menuBar()->actions()) {
            if (action->isVisible() && (action->text() == title)) {
                return shownTexts(action->menu()->actions());
            }
        }
        return {};
    }

    // The price box under the tree, with the type and the currency (by its
    // tag) chosen the way a user picks them from the two lists.
    QLineEdit &priceBox(int type = Buyout::BUYOUT_TYPE_BUYOUT,
                        const QString &currency = QStringLiteral("chaos")) const
    {
        auto *types = window().findChild<MenuChoiceButton *>("buyoutTypeButton");
        auto *currencies = window().findChild<MenuChoiceButton *>("buyoutCurrencyButton");
        auto *value = window().findChild<QLineEdit *>("buyoutValueLineEdit");
        if (!types || !currencies || !value) {
            qFatal("AppFixture: the main window has no price editor");
        }
        if (types->isEnabled()) {
            chooseEntry(types, type);
            if (currencies->isEnabled()) {
                chooseEntry(currencies, currency);
            }
        }
        return *value;
    }

    // Types `text` into the price box for the selected rows and presses Enter.
    void typePrice(const QString &text)
    {
        QLineEdit &box = priceBox();
        box.selectAll();
        QTest::keyClicks(&box, text);
        QTest::keyClick(&box, Qt::Key_Return);
    }

    // Opens the group of the search form under `heading` if it is closed, as
    // the user must before a filter in it can be reached.
    void openGroup(const QString &heading) const
    {
        for (QToolButton *button : window().findChildren<QToolButton *>()) {
            if (button->text() == heading) {
                if (button->arrowType() != Qt::DownArrow) {
                    button->click();
                }
                return;
            }
        }
        qFatal("AppFixture: the search form has no group %s", qPrintable(heading));
    }

    // The two boxes, minimum and maximum, of the search form's number filter
    // labelled `caption`.
    QList<QLineEdit *> numberBoxes(const QString &caption) const
    {
        for (const QLabel *label : window().findChildren<QLabel *>()) {
            if ((label->text() == caption) && label->parentWidget()) {
                const auto boxes = label->parentWidget()->findChildren<QLineEdit *>();
                if (boxes.size() == 2) {
                    return boxes;
                }
            }
        }
        qFatal("AppFixture: no number filter labelled %s", qPrintable(caption));
    }

    // The search form's list of item categories, labelled "Type".
    QComboBox &categoryBox() const
    {
        for (const QLabel *label : window().findChildren<QLabel *>()) {
            if ((label->text() == "Type") && label->parentWidget()) {
                if (auto *box = label->parentWidget()->findChild<QComboBox *>()) {
                    return *box;
                }
            }
        }
        qFatal("AppFixture: the search form has no category list");
    }
    // Picks an entry of the search form's Priced filter: Any, Yes or No.
    void pickPriced(const QString &entry) const
    {
        for (const QLabel *label : window().findChildren<QLabel *>()) {
            if ((label->text() == "Priced") && label->parentWidget()) {
                if (auto *box = label->parentWidget()->findChild<QComboBox *>()) {
                    box->setCurrentText(entry);
                    emit box->activated(box->currentIndex());
                    return;
                }
            }
        }
        qFatal("AppFixture: the search form has no Priced list");
    }

    // The status bar's message and labels, joined.
    QString statusText() const
    {
        QStringList texts{window().statusBar()->currentMessage()};
        for (const QLabel *label : window().statusBar()->findChildren<QLabel *>()) {
            texts.append(label->text());
        }
        return texts.join('|');
    }

    // What is in the user store on disk, read through a second connection:
    // the prices of items by item id, and of tabs by tab id.
    std::unordered_map<QString, Buyout> storedItemPrices() const
    {
        return openTestUserStore(QDir(dir.filePath("data")), session())
            ->buyouts()
            .loadItemBuyouts()
            .value();
    }
    std::unordered_map<QString, Buyout> storedTabPrices() const
    {
        return openTestUserStore(QDir(dir.filePath("data")), session())
            ->buyouts()
            .loadLocationBuyouts()
            .value();
    }

    // One stored price as the application writes it out ("b/o 7 chaos"), or
    // "(none)".
    static QString priceText(const std::unordered_map<QString, Buyout> &prices, const QString &id)
    {
        const auto it = prices.find(id);
        return (it == prices.end()) ? QString("(none)") : it->second.AsText();
    }

    // The id of the item named `name` in tab `index` of the scene.
    QString itemId(size_t index, const QString &name) const
    {
        const QJsonArray items
            = QJsonDocument::fromJson(tabs.at(index).reply).object().value("items").toArray();
        for (const QJsonValue &item : items) {
            if (item.toObject().value("name").toString() == name) {
                return item.toObject().value("id").toString();
            }
        }
        qFatal("AppFixture: tab %zu has no item named %s", index, qPrintable(name));
    }

    // Renames tab `index` from now on, in the list and in its own reply.
    // Every tab is served from `tabs` again, so a serveStash() made before
    // this is undone.
    void renameTab(size_t index, const QString &name)
    {
        Tab &tab = tabs.at(index);
        QJsonObject stash = QJsonDocument::fromJson(tab.reply).object();
        stash.insert("name", name);
        tab.name = name;
        tab.reply = QJsonDocument(stash).toJson(QJsonDocument::Compact);
        answerApi();
    }

    // The tab, or the character, of that name is deleted in the game: no
    // list the API serves from now on holds it. Only the list is served
    // anew, so what a tab answers, or keeps back, stays as it is.
    void deleteFromList(const QString &name)
    {
        m_deleted << name;
        answerList();
    }

    // The character of that name is flagged in the game: its entry in every
    // list the API serves from now on has the flag, as the game sends one
    // (`"deleted": true`). False where the scene's list has no such
    // character.
    bool flagInList(const QString &name, const QString &flag)
    {
        if (m_scene != Scene::Poe2Characters) {
            return false;
        }
        for (const QJsonValue character :
             QJsonDocument::fromJson(readScene("poe2-characters-two-leagues.json"))["characters"]
                 .toArray()) {
            if (character["name"].toString() == name) {
                m_flagged.push_back({name, flag});
                answerList();
                return true;
            }
        }
        return false;
    }

    // Replaces what the API serves for one tab from now on.
    void serveStash(const QString &id, const QByteArray &stash_object)
    {
        answerApiUrl(QString("/stash/%1/%2").arg(kLeague, id),
                     "stash-request-limit",
                     "{\"stash\":" + stash_object + "}");
    }

    // Keeps the reply to a refresh of one tab back until network->release():
    // a refresh of the tab runs until then. Only the tab's own reply, not
    // the probe before it.
    void holdStash(const Tab &tab)
    {
        const QString url = apiUrl(QString("/stash/%1/%2").arg(kLeague, tab.id));
        network->answer([url,
                         body = "{\"stash\":" + tab.reply
                                + "}"](QNetworkAccessManager::Operation op,
                                       const QUrl &asked) -> std::optional<ScriptedNetwork::Answer> {
            if ((op != QNetworkAccessManager::GetOperation) || (asked.toString() != url)) {
                return std::nullopt;
            }
            ScriptedNetwork::Answer answer = apiAnswer("stash-request-limit", body);
            answer.hold = true;
            return answer;
        });
    }

    static QString apiUrl(const QString &path) { return "https://api.pathofexile.com" + path; }

    // One part, `access` or `refresh`, of the token named `name`: invented,
    // and recognisable in a log.
    static QString tokenPart(const QString &name, const QString &part)
    {
        return QString("fake-%1-%2-token").arg(name, part);
    }

    // The token `name` as the token endpoint grants it to `account`. No
    // reply of that endpoint was ever captured; tst_applogin.cpp says what
    // this shape is taken from.
    static QByteArray grantedToken(const QString &name, const QString &account)
    {
        return QJsonDocument(
                   QJsonObject{{"access_token", tokenPart(name, "access")},
                               {"expires_in", 36000},
                               {"token_type", "bearer"},
                               {"scope", "account:leagues account:characters account:stashes"},
                               {"username", account},
                               {"sub", "00000000-0000-4000-8000-000000000000"},
                               {"refresh_token", tokenPart(name, "refresh")}})
            .toJson(QJsonDocument::Compact);
    }

    // The headers the token endpoint sends with every answer, errors
    // included (N33).
    static QList<QNetworkReply::RawHeaderPair> tokenHeaders()
    {
        return {{"Content-Type", "application/json"},
                {"X-Rate-Limit-Policy", "token-request-limit"},
                {"X-Rate-Limit-Rules", "Ip"},
                {"X-Rate-Limit-Ip", "60:30:30"},
                {"X-Rate-Limit-Ip-State", "1:30:0"}};
    }

    // The directory the stores are in, which is what GlobalStore is given.
    QDir dataDir() const { return QDir(dir.filePath("data")); }

    // The three below are for before the application is built: it has the
    // global store open from then on.

    // The login an earlier run stored is the token `name`, written the way
    // OAuthManager stores the one it is granted.
    void storeLogin(const QString &name)
    {
        const QVariantMap fields
            = QJsonDocument::fromJson(grantedToken(name, kAccount)).object().toVariantMap();
        GlobalStore(dataDir()).setToken(serializeTestToken(OAuthToken::fromTokens(fields)));
    }

    // Nobody is signed in: the store holds no login, as OAuthManager leaves
    // it when a login has ended.
    void noStoredLogin() { GlobalStore(dataDir()).setToken(""); }

    // The account has no data here, as when its user has signed in and never
    // logged in: the store of the account is made at the first login. What
    // the start made stays, the global store with its version and the login.
    void removeAccountData()
    {
        QDir data(dir.filePath("data"));
        for (const QString &file : data.entryList({"userstore-*"}, QDir::Files | QDir::Hidden)) {
            if (!data.remove(file)) {
                qFatal("AppFixture: cannot remove %s", qPrintable(file));
            }
        }
    }

    static QByteArray readFixture(const QString &name)
    {
        QFile file(QFINDTESTDATA(QString("fixtures/%1").arg(name)));
        if (!file.open(QIODevice::ReadOnly)) {
            qFatal("AppFixture: cannot read fixture %s", qPrintable(name));
        }
        return file.readAll();
    }

    QTemporaryDir dir;
    std::vector<Tab> tabs;
    ScriptedNetwork *network = nullptr; // owned by the application
    ScenarioClock *clock = nullptr;     // owned by the application
    QStringList dialogs;                // every modal dialog that opened
    std::unique_ptr<Application> app;

private:
    static QStringList shownTexts(const QList<QAction *> &actions)
    {
        QStringList texts;
        for (const QAction *action : actions) {
            if (action->isVisible() && !action->isSeparator()) {
                texts << action->text();
            }
        }
        return texts;
    }

    // Builds the application over the data directory, with a new script and
    // a new clock.
    void start(const std::function<void(AppFixture &)> &before_start)
    {
        auto scripted = std::make_unique<ScriptedNetwork>();
        network = scripted.get();
        auto scenario_clock = std::make_unique<ScenarioClock>();
        clock = scenario_clock.get();
        answerStartUp();
        answerApi();
        if (before_start) {
            before_start(*this);
        }
        app = std::make_unique<Application>(QDir(dir.path()),
                                            std::move(scripted),
                                            std::move(scenario_clock));
    }

    // The rate-limit headers the API sends with every reply, HEAD included:
    // one rule with room to spare, so the limiter never has to wait for more
    // than its own spacing between sends.
    static ScriptedNetwork::Answer apiAnswer(const QByteArray &policy, const QByteArray &body)
    {
        return {.body = body,
                .headers = {
                    {"X-Rate-Limit-Policy", policy},
                    {"X-Rate-Limit-Rules", "Account"},
                    {"X-Rate-Limit-Account", "30:10:60"},
                    {"X-Rate-Limit-Account-State", "1:10:0"},
                    {"Date", httpDateNow()},
                }};
    }

    // Answers an API path with `body` and the rate-limit headers. The answer
    // is made when the request arrives, so its Date is the time of the reply.
    void answerApiUrl(const QString &path, const QByteArray &policy, const QByteArray &body)
    {
        const QString url = apiUrl(path);
        network->answer(
            [url, policy, body](QNetworkAccessManager::Operation,
                                const QUrl &asked) -> std::optional<ScriptedNetwork::Answer> {
                if (asked.toString() == url) {
                    return apiAnswer(policy, body);
                }
                return std::nullopt;
            });
    }

    // A stash as the list reply carries it: without its items.
    static QJsonObject withoutItems(const QByteArray &stash_object)
    {
        QJsonObject stash = QJsonDocument::fromJson(stash_object).object();
        stash.remove("items");
        return stash;
    }

    // The global store as a start of this version leaves it: made, and the
    // version recorded in it, by the application's own function, over the
    // directory while it holds nothing, as at a first run. Then the login an
    // earlier run stored.
    void seedGlobalStore()
    {
        {
            AppSettings settings{QDir(dir.path())};
            const OpenedGlobalStore made = OpenGlobalStore(QDir(dir.path()), settings.version);
            if (made.refusal || made.backup_notice) {
                qFatal("AppFixture: the first start did not leave a plain global store");
            }
        }
        storeLogin(kStoredToken);
    }

    void seedUserStore()
    {
        const QDir data_dir(dir.filePath("data"));
        if (!QDir().mkpath(data_dir.path())) {
            qFatal("AppFixture: cannot create the data directory");
        }
        const auto store = openTestUserStore(data_dir, identity());
        std::vector<poe::StashTab> list;
        for (const Tab &tab : tabs) {
            poe::StashTab stash = *json::readStash(tab.reply);
            if (!store->stashes().saveStash(stash, tab.reply, kRealm, kLeague)) {
                qFatal("AppFixture: could not save tab %s", qPrintable(tab.id));
            }
            stash.items.reset();
            list.push_back(std::move(stash));
        }
        if (!store->stashes().saveStashList(list, kRealm, kLeague)) {
            qFatal("AppFixture: could not save the tab list");
        }
    }

    void seedPoe2CharacterList()
    {
        const auto listed = json::readCharacterListWrapper(
            readScene("poe2-characters-two-leagues.json"));
        const QDir data_dir(dir.filePath("data"));
        if (!listed || !QDir().mkpath(data_dir.path())
            || !openTestUserStore(data_dir, session())
                    ->characters()
                    .saveCharacterList(listed->characters)) {
            qFatal("AppFixture: could not save the character list");
        }
        m_rows = int(std::ranges::count(listed->characters,
                                        std::optional<QString>(kPoe2League),
                                        &poe::Character::league));
    }

    void answerPoe2Characters()
    {
        for (const char *file : {"poe2-character-level-one.json",
                                 "poe2-character-granted-skill.json",
                                 "poe2-character-supported-granted-skill.json"}) {
            const QByteArray character = readScene(file);
            const QString name = QJsonDocument::fromJson(character).object().value("name").toString();
            answerApiUrl("/character/poe2/" + name,
                         "character-request-limit-poe2",
                         "{\"character\":" + character + "}");
        }
    }

    // The last login was in `pc`, whatever realm the scene's session is of.
    void seedSettings()
    {
        m_settings->setValue("realm", kRealm);
        m_settings->setValue("league", kLeague);
        m_settings->setValue("account", kAccount);
    }

    // What the application asks for before anyone has logged in, the release
    // list, the league list and a token for the stored login, and at a login
    // the game data.
    void answerStartUp()
    {
        const QString repoe = "https://repoe-fork.github.io/";
        network->answer(repoe + "version.txt", {.body = "3.29.3.6"});
        network->answer(repoe + "item_classes.min.json",
                        {.body = readFixture("repoe/item_classes.min.json")});
        network->answer(repoe + "base_items.min.json",
                        {.body = readFixture("repoe/base_items.json")});
        network->answer(repoe + "mods.min.json", {.body = readFixture("repoe/mods.json")});
        network->answer(repoe + "stat_translations.min.json",
                        {.body = readFixture("repoe/stat_translations.json")});
        network->answer(repoe + "stat_translations/necropolis.min.json", {.body = "[]"});
        // Entries of Path of Exile 2's export for two items of its scenes.
        // Path of Exile 1's data has neither.
        const QString repoe2 = repoe + "poe2/";
        network->answer(repoe2 + "version.txt", {.body = "1.0.0.5.3"});
        network->answer(repoe2 + "item_classes.min.json",
                        {.body = R"({"ManaFlask":{"name":"Mana Flasks"},"Belt":{"name":"Belts"}})"});
        network->answer(
            repoe2 + "base_items.min.json",
            {.body
             = R"({"Metadata/Items/Flasks/FourFlaskMana1":{"domain":"flask","item_class":"ManaFlask","name":"Lesser Mana Flask","release_state":"released","tags":[]},"Metadata/Items/Belts/FourBelt2":{"domain":"item","item_class":"Belt","name":"Linen Belt","release_state":"released","tags":[]}})"});
        network->answer(repoe2 + "mods.min.json", {.body = "{}"});
        network->answer(
            repoe2 + "stat_translations/stat_descriptions.min.json",
            {.body = R"([{"English":[{"format":["#"],"string":"+{0} to [Strength|Strength]"}]}])"});
        network->answer("https://api.github.com/repos/smallcatlabs/acquisition-qt/releases",
                        {.body = "[]"});
        // The stored login is refreshed at every start.
        network->answer(kTokenUrl,
                        {.body = grantedToken(kRenewedToken, kAccount), .headers = tokenHeaders()});
        network->answer("https://api.pathofexile.com/leagues?type=main&compact=1&realm=pc",
                        {.body
                         = R"([{"id":"Standard","realm":"pc"},{"id":"Hardcore","realm":"pc"}])"});
        // Every item icon is the same small picture.
        QByteArray png;
        QBuffer buffer(&png);
        QImage icon(8, 8, QImage::Format_ARGB32);
        icon.fill(Qt::darkGray);
        if (!buffer.open(QIODevice::WriteOnly) || !icon.save(&buffer, "PNG")) {
            qFatal("AppFixture: cannot make an icon");
        }
        network->answer([png](QNetworkAccessManager::Operation,
                              const QUrl &url) -> std::optional<ScriptedNetwork::Answer> {
            if (url.host() == "web.poecdn.com") {
                return ScriptedNetwork::Answer{.body = png};
            }
            return std::nullopt;
        });
    }

    // The list the session's realm serves, of characters or of stashes,
    // without what was deleted (deleteFromList), and with the flags that
    // were put on a character (flagInList).
    void answerList()
    {
        if (m_scene == Scene::Poe2Characters) {
            // The scene's reply as it is, until a character is deleted or
            // flagged.
            QByteArray list = readScene("poe2-characters-two-leagues.json");
            if (!m_deleted.isEmpty() || !m_flagged.empty()) {
                QJsonArray characters;
                for (const QJsonValue character :
                     QJsonDocument::fromJson(list)["characters"].toArray()) {
                    if (m_deleted.contains(character["name"].toString())) {
                        continue;
                    }
                    QJsonObject entry = character.toObject();
                    for (const auto &[name, flag] : m_flagged) {
                        if (name == entry["name"].toString()) {
                            entry.insert(flag, true);
                        }
                    }
                    characters.append(entry);
                }
                list = QJsonDocument(QJsonObject{{"characters", characters}}).toJson();
            }
            answerApiUrl("/character/poe2", "character-list-request-limit-poe2", list);
            return;
        }
        QJsonArray list;
        for (const Tab &tab : tabs) {
            if (!m_deleted.contains(tab.name)) {
                list.append(withoutItems(tab.reply));
            }
        }
        answerApiUrl(QString("/stash/%1").arg(kLeague),
                     "stash-list-request-limit",
                     QJsonDocument(QJsonObject{{"stashes", list}}).toJson(QJsonDocument::Compact));
    }

    // The account's stashes and characters, as the API serves them.
    void answerApi()
    {
        answerList();
        if (m_scene == Scene::Poe2Characters) {
            answerPoe2Characters();
            return;
        }
        for (const Tab &tab : tabs) {
            serveStash(tab.id, tab.reply);
        }
        answerApiUrl("/character", "character-list-request-limit", R"({"characters":[]})");
    }

    Scene m_scene;
    QStringList m_deleted; // tabs and characters, by name (deleteFromList)
    std::vector<std::pair<QString, QString>> m_flagged; // a character and a flag (flagInList)
    std::unique_ptr<QSettings> m_settings;
    int m_rows{0}; // of the tree, once the cached items are loaded
    QTimer m_dialog_watch;
    QStringList m_input_answers; // for the next dialogs that ask for a text
};
