// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2014 Ilya Zhuravlev

#pragma once

#include <QDialog>
#include <QPointer>

#include "sessionidentity.h"
#include "util/oauthtoken.h"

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

    // The login was decided, but the session it asked for cannot start
    // (#295): `reason` says why, as the error of this attempt, and Login is
    // offered again.
    void RefuseLogin(const QString &reason);
signals:
    void ChangeTheme(const QString &theme);
    // The login is decided: the session runs as `identity` (#299). The
    // settings are written too, for "remember me" and the next launch, but
    // they are not how the session learns who it is.
    void LoginComplete(const SessionIdentity &identity);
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
    void OnLoggingLevelChanged(const QString &level);
    void OnThemeChanged(const QString &theme);
    void OnOAuthAccessGranted(const OAuthToken &token);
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
    void ShowErrors();
    void UpdateLoginButton();

    QSettings &m_settings;
    NetworkManager &m_network_manager;
    OAuthManager &m_oauth_manager;
    DataStore &m_datastore;

    std::optional<OAuthToken> m_current_token;

    // The league list request for the realm now chosen, while it is on its
    // way; any earlier one is aborted when the realm changes, so its reply
    // never fills the list.
    QPointer<QNetworkReply> m_leagues_reply;
    // Why the last league list could not be had; empty once one is in.
    QString m_leagues_error;
    // Why the last sign-in or login attempt failed; empty until one does,
    // and again once the user tries again.
    QString m_login_error;

    Ui::LoginDialog *ui;
};
