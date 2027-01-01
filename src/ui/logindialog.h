// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2014 Ilya Zhuravlev

#pragma once

#include <QDialog>
#include <QPointer>
#include <QString>
#include <QStringList>

#include <chrono>
#include <expected>
#include <variant>

#include "sessionidentity.h"

class QNetworkReply;
class QNetworkRequest;
class QTimer;

class AppSettings;
class NetworkManager;
class OAuthManager;

class GlobalStore;
namespace Ui {
    class LoginDialog;
}

class LoginDialog : public QDialog
{
    Q_OBJECT
public:
    explicit LoginDialog(AppSettings &settings,
                         NetworkManager &network_manager,
                         OAuthManager &oauth_manager,
                         GlobalStore &global_store);
    ~LoginDialog();

    // The answers to loginRequested (#295). Accepted, the identity is saved
    // for "remember me" and the next launch (the session does not read it
    // back from the settings), and a browser login still waiting is ended.
    // Refused, nothing is saved or ended: `reason` is shown as the error of
    // this attempt, and Login is offered again.
    void acceptLogin(const SessionIdentity &identity);
    void refuseLogin(const QString &reason);
    // The leagues of the realm chosen, as its league box offers them; none
    // while there is no list.
    QStringList leagues() const;
signals:
    void changeTheme(const QString &theme);
    // Login was pressed with a complete identity (#299): a session as
    // `identity` is asked for. The receiver answers before the emit returns,
    // with acceptLogin or refuseLogin; until it accepts, nothing is saved
    // and a waiting browser login goes on (#295).
    void loginRequested(const SessionIdentity &identity);

private: // reactions to signals
    void onAuthenticateButtonClicked();
    void onLoginTabChanged(int index);

private slots: // called by name: the login bench uses QMetaObject::invokeMethod
    void onLoginButtonClicked();

private: // reactions to signals
    void onRealmChanged(const QString &realm);
    void onRealmActivated(int index);
    void onLeagueChanged(const QString &league);
    void onAdvancedCheckBoxChanged(Qt::CheckState state);
    void onProxyCheckBoxChanged(Qt::CheckState state);
    void onRememberMeCheckBoxChanged(Qt::CheckState state);
    void onReportCrashesCheckBoxChanged(Qt::CheckState state);
    void onLoggingLevelChanged(int index);
    void onThemeChanged(const QString &theme);
    void onOAuthAccessGranted();
    void onOAuthLoginFailed(const QString &reason);

protected:
    bool event(QEvent *e) override;

private:
    // A list of leagues, a state machine (logindialog.cpp has its
    // transitions). There are two: the realm chosen has a league list, or its
    // leagues are those of the account's characters. The league box, the
    // list's error and Login are shown from the one the realm chosen uses.
    struct NotAsked // nothing has been asked that still counts
    {};
    struct Asking // its request is on its way
    {
        QPointer<QNetworkReply> reply;
        QString error; // why the request before it failed; shown until this one is answered
    };
    struct Have
    {
        QStringList leagues;
    };
    struct NoLeague // an answer like Have, with no league in it
    {
        QString error;
    };
    struct Failed // it could not be had
    {
        QString error;
    };
    struct Waiting // nothing is asked until m_character_leagues_wait fires
    {
        QString error;
    };
    using LeagueList = std::variant<NotAsked, Asking, Have, NoLeague, Failed, Waiting>;
    // The leagues in a reply, or why there are none, for the user.
    using LeagueReader = std::expected<QStringList, QString> (*)(const QByteArray &reply);

    void loadSettings();
    // Asks for the leagues of the realm chosen, if that is due.
    void chooseRealm();
    void requestLeagues();
    // Brings the characters' leagues in line with the login held, and asks
    // for them if the realm chosen needs them.
    void followLogin();
    void requestCharacterLeagues();
    void loginWithOAuth();
    void sendLeagueRequest(LeagueList &list, const QNetworkRequest &request, LeagueReader read);
    LeagueList leaguesAnswered(const LeagueList &list, QNetworkReply *reply, LeagueReader read);
    // Forbids to ask for the characters for `wait`, over a restart too.
    // `reason` is why, for the user; it may be empty.
    Waiting waitForCharacters(std::chrono::milliseconds wait, const QString &reason);
    void restoreWaitForCharacters();
    // The one place a league list's state changes.
    void enterLeagueList(LeagueList &list, LeagueList next);
    bool realmHasLeagueList() const;
    // The list the realm chosen uses.
    const LeagueList &shownLeagueList() const;
    void showLeagueList();
    // Why there is no list; empty if there is one, or none was asked for.
    static QString leagueListError(const LeagueList &list);
    void displayError(const QString &error);
    void displayAuthenticationError(const QString &error);
    void clearError();
    void endLoginAttempt();
    void showLogin();
    void showAuthentication();
    void showErrors();
    void updateLoginButton();

    AppSettings &m_settings;
    NetworkManager &m_network_manager;
    // The login is OAuthManager's (F77). The dialog keeps no copy of it:
    // what it shows and offers of the login is read from here each time.
    OAuthManager &m_oauth_manager;
    GlobalStore &m_global_store;

    // Authenticate was pressed, and neither a grant nor a failed attempt
    // has answered since: the button reads "Authenticating...". This is
    // about the dialog's own button, not about the login.
    bool m_authenticating = false;

    // The league list of the realm chosen; NotAsked while that has none.
    LeagueList m_league_list;
    // The leagues of the characters of m_character_leagues_account. They are
    // kept whatever realm is chosen (#643).
    LeagueList m_character_leagues;
    QString m_character_leagues_account;
    QTimer *m_character_leagues_wait;
    // Why the last sign-in or login attempt failed; empty until one does,
    // and again once the user tries again.
    QString m_login_error;
    // The account the held login was for when that attempt failed, empty if
    // none was held. The error is about that account (#295), and goes when
    // a login for another one is taken.
    QString m_login_error_account;

    Ui::LoginDialog *ui;
};
