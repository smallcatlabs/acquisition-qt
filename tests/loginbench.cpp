// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "loginbench.h"

#include <QComboBox>
#include <QCryptographicHash>
#include <QDesktopServices>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QPointer>
#include <QPushButton>
#include <QRegularExpression>
#include <QSettings>
#include <QTcpServer>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QUrlQuery>

#include <algorithm>
#include <cmath>
#include <mutex>
#include <optional>
#include <set>
#include <utility>
#include <vector>

#include "appsettings.h"
#include "datastore/globalstore.h"
#include "fakesender.h"
#include "logcapture.h"
#include "oauthtestaccess.h"
#include "replytimeout.h"
#include "testfixtures.h"
#include "ui/logindialog.h"
#include "util/json_readers.h"
#include "util/networkmanager.h"
#include "util/oauthmanager.h"
#include "util/oauthtoken.h"

// Stands in for the user's browser: QDesktopServices hands it every http and
// https address the login asks to open, and it opens nothing.
class BenchBrowser : public QObject
{
    Q_OBJECT
public:
    QList<QUrl> opened;
public slots:
    void open(const QUrl &url) { opened << url; }
};

namespace {

    constexpr const char *kTokenUrl = "https://www.pathofexile.com/oauth/token";
    constexpr const char *kAuthorizeUrl = "https://www.pathofexile.com/oauth/authorize";
    constexpr const char *kApiHost = "api.pathofexile.com";
    // The setting the login keeps the characters' wait in (logindialog.cpp).
    constexpr const char *kNotBefore = "poe2_characters_not_before";
    constexpr const char *kScope = "account:leagues account:characters account:stashes";

    // The lines of the window that the tables write by a name.
    const std::vector<std::pair<QString, QString>> &names()
    {
        static const std::vector<std::pair<QString, QString>> list{
            {"<ended>", "The stored login was refused by Path of Exile. Please authenticate again."},
            {"<retrying>",
             "Could not refresh the stored login: the Path of Exile server could not be reached. "
             "Trying again."},
            {"<mismatch>",
             "Authentication failed: the reply from the browser did not match this login attempt."},
            {"<no token>", "Authentication failed: no token was received from Path of Exile."},
            {"<no league>", "Please select a league before logging in."},
            {"<no character>",
             "This account has no Path of Exile 2 character in a league. Once it has one, restart "
             "Acquisition."},
            {"<too many>",
             "Path of Exile allows no more requests for this account's characters for now."},
        };
        return list;
    }

    // Every secret the bench makes up begins so, and nothing else it sends does.
    const QString kMadeUp = "fake-";

    QString accessOf(const QString &tag)
    {
        return kMadeUp + "access-token-" + tag;
    }

    QString refreshOf(const QString &tag)
    {
        return kMadeUp + "refresh-token-" + tag;
    }

    // The name a token of the bench was made from.
    QString tagOf(const QString &token)
    {
        return token.startsWith(kMadeUp) ? token.section('-', -1) : "(not the bench's)";
    }

    // A2 is the second token of account A.
    QString accountOf(QString tag)
    {
        while (!tag.isEmpty() && tag.back().isDigit()) {
            tag.chop(1);
        }
        return tag;
    }

    // A granted token, as the token endpoint sends it for either grant. No
    // reply of that endpoint was ever captured: its shape is the fields
    // OAuthToken::fromTokens reads, with the values the ground truth records
    // (expires_in 36000, the scope reordered; N33).
    QJsonObject tokenFields(const QString &tag, int expires_in)
    {
        return QJsonObject{{"access_token", accessOf(tag)},
                           {"expires_in", expires_in},
                           {"token_type", "bearer"},
                           {"scope", kScope},
                           {"username", accountOf(tag)},
                           {"sub", "00000000-0000-4000-8000-000000000000"},
                           {"refresh_token", refreshOf(tag)}};
    }

    // The headers the token endpoint sends with every answer, errors
    // included (N33).
    QList<QNetworkReply::RawHeaderPair> tokenHeaders()
    {
        return {{"Content-Type", "application/json"},
                {"X-Rate-Limit-Policy", "token-request-limit"},
                {"X-Rate-Limit-Rules", "Ip"},
                {"X-Rate-Limit-Ip", "60:30:30"},
                {"X-Rate-Limit-Ip-State", "1:30:0"}};
    }

    QString challengeOf(const QString &verifier)
    {
        return QString::fromLatin1(
            QCryptographicHash::hash(verifier.toLatin1(), QCryptographicHash::Sha256)
                .toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
    }

    // The fields of a posted form, decoded.
    QMap<QString, QString> formFields(const QByteArray &form)
    {
        QMap<QString, QString> fields;
        for (const QByteArray &pair : form.split('&')) {
            const qsizetype equals = pair.indexOf('=');
            const QByteArray name = (equals < 0) ? pair : pair.first(equals);
            const QByteArray value = (equals < 0) ? QByteArray() : pair.mid(equals + 1);
            fields.insert(QString::fromUtf8(name), QUrl::fromPercentEncoding(value));
        }
        return fields;
    }

    // A network that sends nothing: each request is kept, with what was
    // posted, and answered when the bench says so.
    class BenchNetwork : public NetworkManager
    {
    public:
        struct Sent
        {
            QNetworkAccessManager::Operation op;
            QNetworkRequest request;
            QByteArray body;
            QPointer<InFlightReply> reply;
        };
        std::vector<Sent> sent;

        // A request to the API as it would leave now, sent to nobody: what
        // the manager adds to it is what the next real one carries.
        QNetworkRequest probe()
        {
            m_probing = true;
            QNetworkReply *reply = get(
                QNetworkRequest(QUrl(QString("https://%1/probe").arg(kApiHost))));
            m_probing = false;
            reply->abort();
            reply->deleteLater();
            return m_probe;
        }

    protected:
        QNetworkReply *send(QNetworkAccessManager::Operation op,
                            const QNetworkRequest &request,
                            QIODevice *data) override
        {
            auto *reply = new InFlightReply(request, this);
            if (m_probing) {
                m_probe = request;
            } else {
                sent.push_back({op, request, data ? data->peek(data->size()) : QByteArray(), reply});
            }
            return reply;
        }

    private:
        bool m_probing = false;
        QNetworkRequest m_probe;
    };

    enum class Kind { Token, Leagues, Characters, Other };

    Kind kindOf(const BenchNetwork::Sent &sent)
    {
        const QUrl &url = sent.request.url();
        if (url.toString() == kTokenUrl) {
            return Kind::Token;
        }
        if (url.host() == kApiHost) {
            if (url.path() == "/leagues") {
                return Kind::Leagues;
            }
            if (url.path().startsWith("/character")) {
                return Kind::Characters;
            }
        }
        return Kind::Other;
    }

    // What Qt says while a bench lives, of any category and at any level:
    // the log of the application is not all that is written (Qt's own
    // listener for the redirect logs through Qt). Each message goes on to
    // the handler before, Qt Test's, which fails a test on a warning.
    std::mutex g_qt_mutex;
    QStringList g_qt_said;
    QtMessageHandler g_qt_before = nullptr;

    void keepQtMessage(QtMsgType type, const QMessageLogContext &context, const QString &message)
    {
        {
            const std::lock_guard lock(g_qt_mutex);
            g_qt_said << message;
        }
        if (g_qt_before) {
            g_qt_before(type, context, message);
        }
    }

    QStringList takeQtMessages()
    {
        const std::lock_guard lock(g_qt_mutex);
        return std::exchange(g_qt_said, {});
    }

    // A browser login the window started: what its authorize address held.
    struct Attempt
    {
        QString state;
        QString challenge;
        QString redirect;
    };

} // namespace

class LoginBench::Impl
{
public:
    Impl()
    {
        if (!dir.isValid()) {
            qFatal("LoginBench: no temporary directory");
        }
        QDesktopServices::setUrlHandler("https", &browser, "open");
        QDesktopServices::setUrlHandler("http", &browser, "open");
        g_qt_before = qInstallMessageHandler(keepQtMessage);
        before_start << std::pair<QString, QString>{"realm", "pc"}
                     << std::pair<QString, QString>{"league", "Hardcore"};
    }

    ~Impl()
    {
        dialog.reset();
        oauth.reset();
        qInstallMessageHandler(g_qt_before);
        g_qt_before = nullptr;
        (void) takeQtMessages();
        QDesktopServices::unsetUrlHandler("https");
        QDesktopServices::unsetUrlHandler("http");
    }

    // What an event is compared with afterwards.
    struct Look
    {
        std::vector<bool> running;
        QString stored;
        qsizetype opened = 0;
        QMap<QString, QVariant> settings;
        std::optional<int> wait;
    };

    QString event(const QString &line)
    {
        const QStringList words = line.split(' ', Qt::SkipEmptyParts);
        const QString verb = words.value(0);
        if (!oauth) {
            if (verb == "setting") {
                before_start.removeIf(
                    [&](const auto &entry) { return entry.first == words.value(1); });
                if (words.size() > 2) {
                    before_start << std::pair<QString, QString>{words[1], words.mid(2).join(' ')};
                }
                return {};
            }
            if (line == "leagues at once") {
                leagues_at_once = true;
                return {};
            }
            if (verb != "start") {
                return "not started: " + line;
            }
        }
        if (verb == "start") {
            if (oauth) {
                return "started already";
            }
            const QString rest = words.mid(1).join(' ');
            if (!rest.isEmpty() && (rest != "stored")) {
                return "not understood: " + line;
            }
            prepare(rest == "stored");
        }
        if (verb == "asleep") {
            // Nothing runs, no timer either.
            QTest::qSleep(words.value(1).toInt());
            return {};
        }
        Look before = look();
        if (verb == "restart") {
            // The window after it is another: a wait it has, it began.
            before.wait.reset();
        }
        heard.clear();
        session.clear();
        answered.clear();
        const size_t sent_before = network.sent.size();

        const QString problem = run(line, words);
        if (!problem.isEmpty()) {
            return problem;
        }
        answerLeaguesAtOnce();
        settleEvents();
        answerLeaguesAtOnce();

        did = describe(before, sent_before);
        checkRules(sent_before);
        const QString found = broken.join('\n');
        broken.clear();
        return found;
    }

    QString state() const
    {
        if (!oauth) {
            return "(not started)";
        }
        const OAuthTestAccess access(*oauth);
        QString state = access.state();
        if (const QString account = oauth->account(); !account.isEmpty()) {
            state += " / " + account;
        }
        if (const auto due = access.refreshDue()) {
            int seconds = int(std::lround(double(due->count()) / 1000.0));
            if (seconds >= 20) {
                // A coarse timer may report a second either way.
                seconds = int(std::lround(seconds / 10.0)) * 10;
            }
            state += QString(" / due %1").arg(seconds);
        }
        return state;
    }

    QString says() const
    {
        if (!dialog) {
            return "(not started)";
        }
        QString button = child<QPushButton>("authenticateButton").text();
        if (button == "Re-authenticate (as someone else).") {
            button = "Re-authenticate";
        }
        QString who = child<QLabel>("authenticateLabel").text();
        static const QRegularExpression as("^You are authenticated as \"(.*)\"$");
        if (who
            == "Sign in on Path of Exile's own page, in your browser. Acquisition never sees your "
               "password, and may only read your account name, leagues, stash tabs and "
               "characters.") {
            who = "nobody";
        } else if (const auto match = as.match(who); match.hasMatch()) {
            who = "as " + match.captured(1);
        }
        const auto &login = child<QPushButton>("loginButton");
        QString said = QString("%1 | %2 | Login %3")
                           .arg(button, who, login.isEnabled() ? "on" : "off");
        if (login.text() != "Login") {
            said += QString(" \"%1\"").arg(login.text());
        }
        const auto &error = child<QLabel>("errorLabel");
        if (!error.isHidden() || !error.text().isEmpty()) {
            QStringList lines;
            for (const QString &line : error.text().split('\n')) {
                lines << LoginBench::named(line);
            }
            said += " | ! " + lines.join(" // ");
        }
        return said;
    }

    QString leagues() const
    {
        if (!dialog) {
            return "(not started)";
        }
        const auto &box = child<QComboBox>("leagueComboBox");
        QStringList offered;
        for (int i = 0; i < box.count(); ++i) {
            offered << box.itemText(i);
        }
        QString shown = child<QComboBox>("realmComboBox").currentText() + ":";
        if (!box.isEnabled()) {
            shown += " off";
        }
        if (!box.currentText().isEmpty()) {
            shown += " " + box.currentText();
        } else if (!box.placeholderText().isEmpty()) {
            shown += QString(" \"%1\"").arg(box.placeholderText());
        } else if (box.isEnabled()) {
            shown += " (none chosen)";
        }
        if (!offered.isEmpty()) {
            shown += " of " + offered.join(", ");
        }
        if (box.isEditable()) {
            shown += " typed";
        }
        if (!child<QLabel>("realmNoteLabel").isHidden()) {
            shown += " +note";
        }
        return shown;
    }

    QString did;
    std::unique_ptr<LoginDialog> dialog;

private:
    template<class Widget>
    Widget &child(const char *name) const
    {
        auto *widget = dialog->findChild<Widget *>(name);
        if (!widget) {
            qFatal("LoginBench: the login window has no %s", name);
        }
        return *widget;
    }

    // What an earlier run left: its settings, and its login if it had one.
    void prepare(bool stored)
    {
        open();
        for (const auto &[key, value] : before_start) {
            settings->setValue(key, value);
        }
        if (stored) {
            // As OAuthManager stores the token it receives.
            datastore->setToken(
                serializeTestToken(OAuthToken::fromTokens(tokenFields("A", 36000).toVariantMap())));
        }
    }

    void open()
    {
        // The window's settings, and the same file as its keys are written:
        // every QSettings on one file in a process holds the same values.
        app_settings.emplace(QDir(dir.path()));
        settings.emplace(dir.filePath("settings.ini"), QSettings::IniFormat);
        datastore.emplace(QDir(dir.path()));
    }

    void build()
    {
        oauth.emplace(network, *datastore);
        heard_state = oauth->state();
        QObject::connect(
            &*oauth, &OAuthManager::grantAccess, &context, [this](const OAuthToken &token) {
                heard << "granted " + tagOf(token.access_token.reveal());
                // The token is in force before anybody hears of it.
                const QByteArray carried = network.probe().rawHeader("Authorization");
                if (carried != "Bearer " + token.access_token.reveal().toUtf8()) {
                    broken << "a token was granted, and a request to the API does not carry it";
                }
            });
        QObject::connect(&*oauth, &OAuthManager::loginFailed, &context, [this] {
            heard << "failed";
        });
        QObject::connect(&*oauth,
                         &OAuthManager::stateChanged,
                         &context,
                         [this](OAuthManager::LoginState state) {
                             if (state == heard_state) {
                                 broken << "stateChanged was heard without a change of state";
                             }
                             if (state != oauth->state()) {
                                 broken << "stateChanged named a state the login is not in";
                             }
                             heard_state = state;
                         });
        dialog = std::make_unique<LoginDialog>(*app_settings, network, *oauth, *datastore);
        QObject::connect(dialog.get(),
                         &LoginDialog::loginRequested,
                         &context,
                         [this](const SessionIdentity &identity) {
                             session = QString("session %1, %2, %3")
                                           .arg(identity.account(),
                                                identity.realm(),
                                                identity.league());
                             if (refuse) {
                                 session += ", refused";
                                 dialog->refuseLogin("The bench cannot start this session.");
                             } else {
                                 dialog->acceptLogin(identity);
                             }
                         });
    }

    // The nth request of a kind, if it is still on its way.
    InFlightReply *running(Kind kind, const QString &n, QString &problem)
    {
        bool ok = false;
        int left = n.toInt(&ok);
        if (ok) {
            for (size_t i = 0; i < network.sent.size(); ++i) {
                if ((kindOf(network.sent[i]) == kind) && (left-- == 0)) {
                    InFlightReply *reply = network.sent[i].reply;
                    if (!reply || !reply->isRunning()) {
                        problem = "request " + n + " is not on its way any more";
                        return nullptr;
                    }
                    answered.insert(i);
                    return reply;
                }
            }
        }
        problem = "there is no request " + n + " of that kind";
        return nullptr;
    }

    QString run(const QString &line, const QStringList &words)
    {
        const QString verb = words.value(0);
        const QString rest = words.mid(1).join(' ');
        QString problem;
        if (verb == "start") {
            build();
        } else if (verb == "restart") {
            dialog.reset();
            oauth.reset();
            datastore.reset();
            settings.reset();
            app_settings.reset();
            open();
            build();
        } else if (verb == "authenticate") {
            child<QPushButton>("authenticateButton").click();
        } else if (verb == "redirect") {
            return redirect(rest);
        } else if (verb == "timer") {
            if (!OAuthTestAccess(*oauth).fireRefreshTimer()) {
                return "the refresh timer did not fire";
            }
        } else if (verb == "reject") {
            emit network.bearerRejected(Credential(accessOf(rest)));
        } else if ((verb == "grant") || (verb == "refuse") || (verb == "answer") || (verb == "fail")
                   || (verb == "timeout")) {
            InFlightReply *reply = running(Kind::Token, words.value(1), problem);
            if (!reply) {
                return problem;
            }
            answerToken(*reply, verb, words.mid(2));
        } else if (line == "login" || line == "login refused") {
            auto &login = child<QPushButton>("loginButton");
            if (!login.isEnabled()) {
                return "Login is not offered";
            }
            refuse = (line == "login refused");
            login.click();
            refuse = false;
        } else if (line == "press login") {
            // The button's signal, which a click does not send while the
            // button is disabled.
            emit child<QPushButton>("loginButton").clicked();
        } else if (verb == "league") {
            auto &box = child<QComboBox>("leagueComboBox");
            const int index = (rest == "none") ? -1 : box.findText(rest);
            if ((rest != "none") && (index < 0)) {
                return "the league box does not offer " + rest;
            }
            box.setCurrentIndex(index);
        } else if (verb == "realm") {
            auto &box = child<QComboBox>("realmComboBox");
            if (box.findText(rest) < 0) {
                return "the realm box does not offer " + rest;
            }
            // As Qt reports a user's choice: the text changes if another
            // realm was chosen, and the choice is told either way.
            box.setCurrentText(rest);
            emit box.activated(box.currentIndex());
        } else if (verb == "leagues") {
            InFlightReply *reply = running(Kind::Leagues, words.value(1), problem);
            if (!reply) {
                return problem;
            }
            return answerLeagues(*reply, words.mid(2).join(' '));
        } else if (verb == "characters") {
            InFlightReply *reply = running(Kind::Characters, words.value(1), problem);
            if (!reply) {
                return problem;
            }
            return answerCharacters(*reply, words.mid(2));
        } else if (line == "wait over") {
            auto &wait = child<QTimer>("characterLeaguesWait");
            if (!wait.isActive()) {
                return "the login waits for nothing";
            }
            wait.start(0);
            if (!QTest::qWaitFor([&] { return !wait.isActive() || (wait.interval() != 0); }, 5000)) {
                return "the wait did not end";
            }
        } else {
            return "not understood: " + line;
        }
        return {};
    }

    QString redirect(const QString &how)
    {
        if (attempts.empty()) {
            return "no browser login was started";
        }
        const Attempt &attempt = attempts.back();
        QVariantMap query;
        if (how == "again") {
            if (last_redirect.isEmpty()) {
                return "no redirect was sent before";
            }
            query = last_redirect;
        } else if (how.isEmpty() || (how == "wrong") || (how == "stale")) {
            if ((how == "stale") && (attempts.size() < 2)) {
                return "there is no attempt before this one";
            }
            last_code = kMadeUp + QString("code-%1").arg(++codes);
            query = {{"code", last_code},
                     {"state",
                      how.isEmpty()      ? attempt.state
                      : (how == "wrong") ? attempt.state + "-wrong"
                                         : attempts[attempts.size() - 2].state}};
        } else if (how == "denied") {
            query = {{"error", "access_denied"},
                     {"error_description", "The user denied the request"},
                     {"state", attempt.state}};
        } else if (how == "denied wrong") {
            query = {{"error", "access_denied"},
                     {"error_description", "Forged words"},
                     {"state", attempt.state + "-wrong"}};
        } else if (how == "bare") {
            query = {{"state", attempt.state}};
        } else if (how == "tokens") {
            query = tokenFields("Forged", 36000).toVariantMap();
            query["expires_in"] = "36000";
            query["state"] = attempt.state;
        } else {
            return "not understood: redirect " + how;
        }
        last_redirect = query;
        OAuthTestAccess(*oauth).redirect(query);
        return {};
    }

    void answerToken(InFlightReply &reply, const QString &verb, const QStringList &rest)
    {
        if (verb == "grant") {
            const bool bare = (rest.value(1) == "bare");
            QJsonObject fields = tokenFields(rest.value(0),
                                             bare ? 36000 : rest.value(1, "36000").toInt());
            if (bare) {
                fields.remove("refresh_token");
            }
            reply.finish(tokenHeaders(),
                         200,
                         QNetworkReply::NoError,
                         QJsonDocument(fields).toJson(QJsonDocument::Compact));
        } else if (verb == "refuse") {
            // The token endpoint's refusal (N46), in the error body of N34;
            // the description is invented.
            reply.finish(tokenHeaders(),
                         400,
                         QNetworkReply::ProtocolInvalidOperationError,
                         QJsonDocument(QJsonObject{{"error", rest.value(0, "invalid_grant")},
                                                   {"error_description", "Invented words"}})
                             .toJson(QJsonDocument::Compact));
        } else if (verb == "answer") {
            const int status = rest.value(0).toInt();
            if (rest.value(1) == "page") {
                reply.finish({{"Content-Type", "text/html"}},
                             status,
                             QNetworkReply::ServiceUnavailableError,
                             "<html><body>Service Unavailable</body></html>");
                return;
            }
            QList<QNetworkReply::RawHeaderPair> headers = tokenHeaders();
            if (rest.size() > 1) {
                headers.append({"Retry-After", rest[1].toLatin1()});
            }
            reply.finish(headers,
                         status,
                         (status == 429) ? QNetworkReply::UnknownContentError
                                         : QNetworkReply::InternalServerError,
                         (status == 429) ? R"({"error":"rate_limited"})"
                                         : R"({"error":"server_error"})");
        } else if (verb == "fail") {
            reply.finish({}, 0, QNetworkReply::ConnectionRefusedError);
        } else {
            // As Qt leaves a reply it abandons at its transfer timeout: closed.
            reply.close();
            reply.finish({}, 0, QNetworkReply::OperationCanceledError);
        }
    }

    // A league list in the shape json::readLeagueList reads (`compact=1`: an
    // id and a realm for each league). No reply of it was ever captured.
    static QByteArray leagueList(const QString &realm, const QStringList &ids)
    {
        QJsonArray list;
        for (const QString &id : ids) {
            list << QJsonObject{{"id", id.trimmed()}, {"realm", realm}};
        }
        return QJsonDocument(list).toJson(QJsonDocument::Compact);
    }

    QString answerLeagues(InFlightReply &reply, const QString &what)
    {
        const QString realm = QUrlQuery(reply.url()).queryItemValue("realm");
        if (what == "ok") {
            reply.finish({},
                         200,
                         QNetworkReply::NoError,
                         leagueList(realm, {"Standard", "Hardcore"}));
        } else if (what.startsWith("of ")) {
            reply.finish({}, 200, QNetworkReply::NoError, leagueList(realm, what.mid(3).split(',')));
        } else if (what == "empty") {
            reply.finish({}, 200, QNetworkReply::NoError, "[]");
        } else if (what == "page") {
            reply.finish({}, 200, QNetworkReply::NoError, "<html>Maintenance</html>");
        } else if (what == "fail") {
            reply.finish({}, 503, QNetworkReply::ServiceUnavailableError);
        } else {
            return "not understood: leagues ... " + what;
        }
        return {};
    }

    QString answerCharacters(InFlightReply &reply, const QStringList &what)
    {
        const QString how = what.value(0);
        if (how == "two") {
            reply.finish({},
                         200,
                         QNetworkReply::NoError,
                         readScene("poe2-characters-two-leagues.json"));
        } else if (how == "in") {
            // The scene's first character, in another league: the repository
            // has no second list.
            QJsonObject list
                = QJsonDocument::fromJson(readScene("poe2-characters-two-leagues.json")).object();
            QJsonObject entry = list["characters"].toArray().first().toObject();
            const QString league = what.mid(1).join(' ');
            if (league == "nothing") {
                entry.remove("league");
            } else {
                entry["league"] = league;
            }
            list["characters"] = QJsonArray{entry};
            reply.finish({},
                         200,
                         QNetworkReply::NoError,
                         QJsonDocument(list).toJson(QJsonDocument::Compact));
        } else if (how == "none") {
            reply.finish({}, 200, QNetworkReply::NoError, R"({"characters":[]})");
        } else if (how == "page") {
            reply.finish({}, 200, QNetworkReply::NoError, "<html>Maintenance</html>");
        } else if (how == "fail") {
            reply.finish({}, 503, QNetworkReply::ServiceUnavailableError);
        } else if (how == "401") {
            reply.finish({}, 401, QNetworkReply::AuthenticationRequiredError);
        } else if (how == "429") {
            QList<QNetworkReply::RawHeaderPair> headers;
            if (what.size() > 1) {
                headers.append({"Retry-After", what[1].toLatin1()});
            }
            reply.finish(headers, 429, QNetworkReply::UnknownContentError);
        } else {
            return "not understood: characters ... " + what.join(' ');
        }
        return {};
    }

    void answerLeaguesAtOnce()
    {
        if (!leagues_at_once) {
            return;
        }
        for (size_t i = 0; i < network.sent.size(); ++i) {
            InFlightReply *reply = network.sent[i].reply;
            if ((kindOf(network.sent[i]) == Kind::Leagues) && reply && reply->isRunning()) {
                answered.insert(i);
                answerLeagues(*reply, "ok");
            }
        }
        settleEvents();
    }

    bool isRunning(size_t i) const
    {
        const InFlightReply *reply = network.sent[i].reply;
        return reply && reply->isRunning();
    }

    // Read through a connection that is gone at once: the login's own holds
    // the file, and writes every change to it as it is made.
    QString storedToken() const { return datastore ? datastore->token() : QString(); }

    std::optional<int> waitLeft() const
    {
        if (!dialog) {
            return std::nullopt;
        }
        const auto &wait = child<QTimer>("characterLeaguesWait");
        if (!wait.isActive()) {
            return std::nullopt;
        }
        return int(std::ceil(double(wait.remainingTime()) / 1000.0));
    }

    Look look() const
    {
        Look now;
        for (size_t i = 0; i < network.sent.size(); ++i) {
            now.running.push_back(isRunning(i));
        }
        now.stored = storedToken();
        now.opened = browser.opened.size();
        if (settings) {
            settings->sync();
            for (const char *key : {"account", "realm", "league", "league_poe2", kNotBefore}) {
                now.settings.insert(key, settings->value(key));
            }
        }
        now.wait = waitLeft();
        return now;
    }

    QString nameOf(const BenchNetwork::Sent &sent) const
    {
        switch (kindOf(sent)) {
        case Kind::Token: {
            const QMap<QString, QString> form = formFields(sent.body);
            return (form.value("grant_type") == "refresh_token")
                       ? "refresh " + tagOf(form.value("refresh_token"))
                       : QString("exchange");
        }
        case Kind::Leagues:
            return "leagues " + QUrlQuery(sent.request.url()).queryItemValue("realm");
        case Kind::Characters: {
            const QByteArray carried = sent.request.rawHeader("Authorization");
            return carried.isEmpty()
                       ? QString("characters without a token")
                       : "characters as " + tagOf(QString::fromUtf8(carried).remove("Bearer "));
        }
        case Kind::Other:
            break;
        }
        return sent.request.url().toString();
    }

    QString describe(const Look &before, size_t sent_before) const
    {
        const Look now = look();
        QStringList parts = heard;
        for (size_t i = sent_before; i < network.sent.size(); ++i) {
            parts << nameOf(network.sent[i]);
        }
        for (size_t i = 0; i < network.sent.size(); ++i) {
            const bool was_running = (i >= before.running.size()) || before.running[i];
            if (was_running && !now.running[i] && !answered.contains(i)) {
                QString what = nameOf(network.sent[i]);
                if (kindOf(network.sent[i]) == Kind::Token) {
                    what = what.section(' ', 0, 0);
                } else if (kindOf(network.sent[i]) == Kind::Characters) {
                    what = "characters";
                }
                parts << "drops the " + what;
            }
        }
        if (now.stored != before.stored) {
            const auto token = json::readOAuthToken(now.stored.toUtf8());
            if (now.stored.isEmpty()) {
                parts << "removes the token";
            } else if (!token) {
                parts << "stores what cannot be read";
            } else {
                const QString access = tagOf(token->access_token.reveal());
                const QString refresh = tagOf(token->refresh_token.reveal());
                parts << ((access == refresh)
                              ? "stores " + access
                              : QString("stores access %1, refresh %2").arg(access, refresh));
            }
        }
        for (qsizetype i = before.opened; i < now.opened; ++i) {
            parts << "opens the browser";
        }
        if (!session.isEmpty()) {
            parts << session;
        }
        for (const char *key : {"account", "realm", "league", "league_poe2", kNotBefore}) {
            const QVariant was = before.settings.value(key);
            const QVariant is = now.settings.value(key);
            if (was == is) {
                continue;
            }
            if (QString(key) == kNotBefore) {
                parts << (is.isValid() ? "saves the wait" : "forgets the wait");
            } else {
                parts << (is.isValid() ? QString("saves %1=%2").arg(key, is.toString())
                                       : QString("forgets %1").arg(key));
            }
        }
        if (now.wait && (!before.wait || (std::abs(*now.wait - *before.wait) > 2))) {
            parts << QString("waits %1 s").arg(*now.wait);
        }
        return parts.join("; ");
    }

    void checkAuthorizeAddress(const QUrl &url)
    {
        const QUrlQuery asked(url);
        QStringList scopes = asked.queryItemValue("scope", QUrl::FullyDecoded).split(' ');
        scopes.sort();
        const QUrl back(asked.queryItemValue("redirect_uri", QUrl::FullyDecoded));
        const Attempt attempt{.state = asked.queryItemValue("state", QUrl::FullyDecoded),
                              .challenge = asked.queryItemValue("code_challenge",
                                                                QUrl::FullyDecoded),
                              .redirect = back.toString()};
        if ((url.toString(QUrl::RemoveQuery) != kAuthorizeUrl)
            || (asked.queryItemValue("response_type") != "code")
            || (asked.queryItemValue("client_id") != "acquisition")
            || (scopes != QStringList{"account:characters", "account:leagues", "account:stashes"})
            || (asked.queryItemValue("code_challenge_method") != "S256")
            || attempt.challenge.isEmpty() || attempt.state.isEmpty() || (back.scheme() != "http")
            || (back.host() != "127.0.0.1") || (back.path() != "/auth/path-of-exile")
            || (back.port() <= 0)) {
            broken << "the browser was sent to an address that is not the authorize address of a "
                      "login with PKCE and a loopback redirect";
        }
        for (const Attempt &earlier : attempts) {
            if ((earlier.state == attempt.state) || (earlier.challenge == attempt.challenge)) {
                broken << "a browser login uses the state or the challenge of one before it";
            }
        }
        attempts.push_back(attempt);
    }

    void checkTokenRequest(const BenchNetwork::Sent &sent)
    {
        const QMap<QString, QString> form = formFields(sent.body);
        if (sent.request.transferTimeoutAsDuration() != kOAuthTokenTimeout) {
            broken << "a request to the token endpoint does not carry its transfer timeout (F60)";
        }
        if ((sent.op != QNetworkAccessManager::PostOperation)
            || (sent.request.header(QNetworkRequest::ContentTypeHeader).toString()
                != "application/x-www-form-urlencoded")
            || (form.value("client_id") != "acquisition") || form.contains("client_secret")) {
            broken << "a request to the token endpoint is not a form with the client's id and no "
                      "client secret";
        }
        if (form.value("grant_type") == "refresh_token") {
            return;
        }
        // The attempt whose redirect was taken is the last one begun: a
        // redirect is taken only for the attempt that waits.
        const Attempt &attempt = attempts.back();
        verifiers << form.value("code_verifier");
        if ((form.value("grant_type") != "authorization_code") || (form.value("code") != last_code)
            || (form.value("redirect_uri") != attempt.redirect)
            || (challengeOf(form.value("code_verifier")) != attempt.challenge)) {
            broken << "a code exchange does not carry the redirect's code, its attempt's redirect "
                      "address and the verifier of its attempt's challenge";
        }
    }

    void checkRules(size_t sent_before)
    {
        if (heard_state != oauth->state()) {
            broken << "the login changed its state and stateChanged was not heard";
        }
        if ((oauth->state() == OAuthManager::LoginState::Ended) && !storedToken().isEmpty()) {
            broken << "the login has ended and its token is still in the store";
        }
        while (qsizetype(attempts.size()) < browser.opened.size()) {
            checkAuthorizeAddress(browser.opened[qsizetype(attempts.size())]);
        }
        for (size_t i = sent_before; i < network.sent.size(); ++i) {
            const BenchNetwork::Sent &sent = network.sent[i];
            switch (kindOf(sent)) {
            case Kind::Token:
                checkTokenRequest(sent);
                break;
            case Kind::Leagues:
                if (sent.request.hasRawHeader("Authorization")) {
                    broken << "a league list was asked for with the login's token (#737)";
                }
                [[fallthrough]];
            case Kind::Characters:
                if (sent.request.transferTimeoutAsDuration() != kPoeApiTimeout) {
                    broken << "a request to the API does not carry its transfer timeout (F60)";
                }
                break;
            case Kind::Other:
                broken << "a request nobody expected: " + sent.request.url().toString();
                break;
            }
        }
        const auto servers = oauth->findChildren<QTcpServer *>();
        const auto listening = std::ranges::count_if(servers, [](const QTcpServer *server) {
            return server->isListening();
        });
        const bool under_way = !OAuthTestAccess(*oauth).state().contains("NoBrowser");
        if (listening != (under_way ? 1 : 0)) {
            broken << QString("%1 listeners are open, and %2 browser login is under way")
                          .arg(listening)
                          .arg(under_way ? "a" : "no");
        }
        const auto &error = child<QLabel>("errorLabel");
        if (error.textFormat() != Qt::PlainText) {
            broken << "the error is not shown as plain text";
        }
        if (error.isHidden() != error.text().isEmpty()) {
            broken << "the error label is hidden with an error, or shown without one";
        }
        checkTheTimeSaid(error.text());
        checkTheLog();
    }

    // The time the window says it asks again at is when its wait ends, and
    // it names the day exactly when that is not today.
    void checkTheTimeSaid(const QString &error)
    {
        static const QRegularExpression at(
            "asks again at (?:(\\d{4}-\\d\\d-\\d\\d) )?(\\d\\d:\\d\\d:\\d\\d)");
        const auto match = at.match(error);
        const auto &wait = child<QTimer>("characterLeaguesWait");
        if (!match.hasMatch() || !wait.isActive()) {
            return;
        }
        const QDateTime now = QDateTime::currentDateTime();
        const QDateTime due = now.addMSecs(wait.remainingTime());
        const QTime said = QTime::fromString(match.captured(2), "HH:mm:ss");
        const int apart = std::abs(said.secsTo(due.time()));
        if (!said.isValid() || (std::min(apart, 86400 - apart) > 3)) {
            broken << "the window says it asks again at a time that is not when its wait ends";
        }
        const QString day = (due.date() == now.date()) ? QString()
                                                       : due.date().toString("yyyy-MM-dd");
        if (match.captured(1) != day) {
            broken << "the window names the day its wait ends on when that is today, or does not "
                      "when it is another";
        }
    }

    void checkTheLog()
    {
        QStringList secrets{kMadeUp};
        for (const Attempt &attempt : attempts) {
            secrets << attempt.state;
        }
        secrets << verifiers;
        QStringList said = takeQtMessages();
        for (const LogCapture::Line &line : log.take()) {
            said << line.text;
        }
        for (const QString &line : said) {
            for (const QString &secret : secrets) {
                if (!secret.isEmpty() && line.contains(secret)) {
                    broken << "the log holds a token, a code, a verifier or a state";
                    return;
                }
            }
        }
    }

    // Declared in the order they are built; the network outlives what sends
    // through it.
    LogCapture log;
    QTemporaryDir dir;
    BenchBrowser browser;
    BenchNetwork network;
    QObject context;
    // Read by what only describes: a store and a settings file have no
    // reading that is const.
    std::optional<AppSettings> app_settings;
    mutable std::optional<QSettings> settings;
    mutable std::optional<GlobalStore> datastore;
    mutable std::optional<OAuthManager> oauth;

    QList<std::pair<QString, QString>> before_start;
    bool leagues_at_once = false;
    bool refuse = false;

    OAuthManager::LoginState heard_state = OAuthManager::LoginState::None;
    QStringList heard;
    QString session;
    std::set<size_t> answered;
    QStringList broken;

    std::vector<Attempt> attempts;
    QStringList verifiers;
    QVariantMap last_redirect;
    QString last_code;
    int codes = 0;
};

LoginBench::LoginBench()
    : d(std::make_unique<Impl>())
{}

LoginBench::~LoginBench() = default;

void LoginBench::failOnWarnings()
{
    static const QRegularExpression any_other("^(?!Populating font family aliases took )");
    QTest::failOnWarning(any_other);
}

QString LoginBench::event(const QString &event)
{
    return d->event(event);
}

QString LoginBench::state() const
{
    return d->state();
}

QString LoginBench::does() const
{
    return d->did;
}

QString LoginBench::says() const
{
    return d->says();
}

QString LoginBench::leagues() const
{
    return d->leagues();
}

QString LoginBench::named(const QString &text)
{
    QString line = text;
    for (const auto &[name, said] : names()) {
        line.replace(said, name);
    }
    // A time is another at every run, and so is whether it is of today:
    // that the day is named exactly when it is another is a rule of the
    // bench.
    static const QRegularExpression at("at (\\d{4}-\\d\\d-\\d\\d )?\\d\\d:\\d\\d:\\d\\d");
    line.replace(at, "at <time>");
    return line;
}

LoginDialog &LoginBench::window() const
{
    return *d->dialog;
}

#include "loginbench.moc"
