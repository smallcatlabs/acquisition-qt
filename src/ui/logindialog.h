// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2014 Ilya Zhuravlev

#pragma once

#include <QDialog>
#include <QPointer>
#include <QString>

#include <variant>

#include "sessionidentity.h"

class QNetworkReply;
class QSettings;

class NetworkManager;
class OAuthManager;

class DataStore;
namespace Ui {
    class LoginDialog;
}

class LoginDialog : public QDialog
{
    Q_OBJECT
public:
    explicit LoginDialog(QSettings &settings,
                         NetworkManager &network_manager,
                         OAuthManager &oauth_manager,
                         DataStore &data_store);
    ~LoginDialog();

    // The answers to LoginRequested (#295). Accepted, the identity is saved
    // for "remember me" and the next launch (the session does not read it
    // back from the settings), and a browser login still waiting is ended.
    // Refused, nothing is saved or ended: `reason` is shown as the error of
    // this attempt, and Login is offered again.
    void AcceptLogin(const SessionIdentity &identity);
    void RefuseLogin(const QString &reason);
signals:
    void ChangeTheme(const QString &theme);
    // Login was pressed with a complete identity (#299): a session as
    // `identity` is asked for. The receiver answers before the emit returns,
    // with AcceptLogin or RefuseLogin; until it accepts, nothing is saved
    // and a waiting browser login goes on (#295).
    void LoginRequested(const SessionIdentity &identity);
private slots:
    void OnLeaguesReceived();
    void OnAuthenticateButtonClicked();
    void OnLoginTabChanged(int index);
    void OnLoginButtonClicked();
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
    bool event(QEvent *e);

private:
    // The league list of the realm chosen, a state machine (logindialog.cpp
    // has its transitions). The league box, the list's error and Login are
    // shown from it.
    struct Asking // its request is on its way
    {
        QPointer<QNetworkReply> reply;
        QString error; // why the request before it failed; shown until this one is answered
    };
    struct Have // the league box holds it
    {};
    struct Failed // it could not be had
    {
        QString error;
    };
    using LeagueList = std::variant<Asking, Have, Failed>;

    void LoadSettings();
    void RequestLeagues();
    void LoginWithOAuth();
    void LeaguesRequestError(const QString &error, const QByteArray &reply);
    // The one place the league list's state changes.
    void EnterLeagueList(LeagueList next);
    // Why the last answered request gave no list; empty if it gave one.
    QString LeagueListError() const;
    void DisplayError(const QString &error);
    void DisplayAuthenticationError(const QString &error);
    void ClearError();
    void EndLoginAttempt();
    void ShowLogin();
    void ShowAuthentication();
    void ShowErrors();
    void UpdateLoginButton();

    QSettings &m_settings;
    NetworkManager &m_network_manager;
    // The login is OAuthManager's (F77). The dialog keeps no copy of it:
    // what it shows and offers of the login is read from here each time.
    OAuthManager &m_oauth_manager;
    DataStore &m_datastore;

    // Authenticate was pressed, and neither a grant nor a failed attempt
    // has answered since: the button reads "Authenticating...". This is
    // about the dialog's own button, not about the login.
    bool m_authenticating = false;

    LeagueList m_league_list; // the constructor sends the first request
    // Why the last sign-in or login attempt failed; empty until one does,
    // and again once the user tries again.
    QString m_login_error;
    // The account the held login was for when that attempt failed, empty if
    // none was held. The error is about that account (#295), and goes when
    // a login for another one is taken.
    QString m_login_error_account;

    Ui::LoginDialog *ui;
};
