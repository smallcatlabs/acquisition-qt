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

    // The answers to LoginRequested (#295). Accepted, the identity is saved
    // for "remember me" and the next launch (the session does not read it
    // back from the settings), and a browser login still waiting is ended.
    // Refused, nothing is saved or ended: `reason` is shown as the error of
    // this attempt, and Login is offered again.
    void AcceptLogin(const SessionIdentity &identity);
    void RefuseLogin(const QString &reason);
    // The leagues of the realm chosen, as its league box offers them; none
    // while there is no list.
    QStringList Leagues() const;
signals:
    void ChangeTheme(const QString &theme);
    // Login was pressed with a complete identity (#299): a session as
    // `identity` is asked for. The receiver answers before the emit returns,
    // with AcceptLogin or RefuseLogin; until it accepts, nothing is saved
    // and a waiting browser login goes on (#295).
    void LoginRequested(const SessionIdentity &identity);

private: // reactions to signals
    void OnAuthenticateButtonClicked();
    void OnLoginTabChanged(int index);

private slots: // called by name: the login bench uses QMetaObject::invokeMethod
    void OnLoginButtonClicked();

private: // reactions to signals
    void OnRealmChanged(const QString &realm);
    void OnRealmActivated(int index);
    void OnLeagueChanged(const QString &league);
    void OnAdvancedCheckBoxChanged(Qt::CheckState state);
    void OnProxyCheckBoxChanged(Qt::CheckState state);
    void OnRememberMeCheckBoxChanged(Qt::CheckState state);
    void OnReportCrashesCheckBoxChanged(Qt::CheckState state);
    void OnLoggingLevelChanged(int index);
    void OnThemeChanged(const QString &theme);
    void OnOAuthAccessGranted();
    void OnOAuthLoginFailed(const QString &reason);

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

    void LoadSettings();
    // Asks for the leagues of the realm chosen, if that is due.
    void ChooseRealm();
    void RequestLeagues();
    // Brings the characters' leagues in line with the login held, and asks
    // for them if the realm chosen needs them.
    void FollowLogin();
    void RequestCharacterLeagues();
    void LoginWithOAuth();
    void SendLeagueRequest(LeagueList &list, const QNetworkRequest &request, LeagueReader read);
    LeagueList LeaguesAnswered(const LeagueList &list, QNetworkReply *reply, LeagueReader read);
    // Forbids to ask for the characters for `wait`, over a restart too.
    // `reason` is why, for the user; it may be empty.
    Waiting WaitForCharacters(std::chrono::milliseconds wait, const QString &reason);
    void RestoreWaitForCharacters();
    // The one place a league list's state changes.
    void EnterLeagueList(LeagueList &list, LeagueList next);
    bool RealmHasLeagueList() const;
    // The list the realm chosen uses.
    const LeagueList &ShownLeagueList() const;
    void ShowLeagueList();
    // Why there is no list; empty if there is one, or none was asked for.
    static QString LeagueListError(const LeagueList &list);
    void DisplayError(const QString &error);
    void DisplayAuthenticationError(const QString &error);
    void ClearError();
    void EndLoginAttempt();
    void ShowLogin();
    void ShowAuthentication();
    void ShowErrors();
    void UpdateLoginButton();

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
