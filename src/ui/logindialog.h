// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2014 Ilya Zhuravlev

#pragma once

#include <QDialog>
#include <QPointer>

#include "sessionidentity.h"

class QNetworkReply;
class QSettings;
class QString;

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
    void LoadSettings();
    void RequestLeagues();
    void LoginWithOAuth();
    void LeaguesRequestError(const QString &error, const QByteArray &reply);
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

    // The league list request for the realm now chosen, while it is on its
    // way; any earlier one is aborted when the realm changes, so its reply
    // never fills the list.
    QPointer<QNetworkReply> m_leagues_reply;
    // Why the last league list could not be had; empty once one is in.
    QString m_leagues_error;
    // Why the last sign-in or login attempt failed; empty until one does,
    // and again once the user tries again.
    QString m_login_error;
    // The account the held login was for when that attempt failed, empty if
    // none was held. The error is about that account (#295), and goes when
    // a login for another one is taken.
    QString m_login_error_account;

    Ui::LoginDialog *ui;
};
