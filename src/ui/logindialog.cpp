// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2014 Ilya Zhuravlev

#include "ui/logindialog.h"
#include "ui_logindialog.h"

#include <optional>
#include <utility>

#include <QDesktopServices>
#include <QFile>
#include <QLayout>
#include <QMessageBox>
#include <QNetworkCookie>
#include <QNetworkCookieJar>
#include <QNetworkProxyFactory>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPushButton>
#include <QRegularExpression>
#include <QSettings>
#include <QSysInfo>
#include <QUrl>

#include "datastore/datastore.h"
#include "poe/poe_utils.h"
#include "poe/types/league.h"
#include "util/json_readers.h"
#include "util/logging.h"
#include "util/networkmanager.h"
#include "util/oauthmanager.h"
#include "util/spdlog_qt.h" // IWYU pragma: keep
#include "util/updatechecker.h"
#include "util/util.h"
#include "version_defines.h"

#include "mainwindow.h"

// The league list's state machine (LeagueList). It changes only through
// EnterLeagueList(), and only in Have can a league be chosen or Login pressed.
//   any --the dialog is built, or another realm is chosen--> Asking
//   Failed --the same realm is chosen again--> Asking
//   Asking --a list with a league in it--> Have
//   Asking --no answer, an unreadable one, or no league--> Failed
//   any --the realm chosen has no list to ask for--> Failed
// Nothing else moves it: the same realm chosen again in Asking or Have asks
// nothing. A request on its way when another realm is chosen is dropped, and
// its answer never arrives here (RequestLeagues).

LoginDialog::LoginDialog(QSettings &settings,
                         NetworkManager &network_manager,
                         OAuthManager &oauth_manager,
                         DataStore &datastore)
    : QDialog(nullptr)
    , m_settings(settings)
    , m_network_manager(network_manager)
    , m_oauth_manager(oauth_manager)
    , m_datastore(datastore)
    , ui(new Ui::LoginDialog)
{
    // Setup the dialog box.
    spdlog::trace("LoginDialog::LoginDialog() calling UI setup");
    ui->setupUi(this);

    // Set window properties.
    spdlog::trace("LoginDialog::LoginDialog() setting window properties");
    setWindowTitle(QString("Acquisition Login [") + APP_VERSION_STRING + "]");
    setWindowIcon(QIcon(":/icons/icon.svg"));
    setWindowFlags(windowFlags() & ~Qt::WindowContextHelpButtonHint);

    // Setup the realm options.
    ui->realmComboBox->addItems({"pc", "sony", "xbox"});

    // Setup theme.
    ui->themeComboBox->addItems({"default", "light", "dark"});

    // Setup logging levels.
    for (const auto &[level, name] : logging::LEVELS) {
        ui->loggingLevelComboBox->addItem(name, int(level));
    }

    // The login as it stands: a stored one is being refreshed already. No
    // attempt has failed yet.
    ShowAuthentication();
    ShowErrors();
    ui->errorLabel->setStyleSheet("QLabel {color: red;}");
    // An error can quote the server (a refused login's description), so it
    // is shown as written, never rendered as rich text.
    ui->errorLabel->setTextFormat(Qt::PlainText);
    // An error can name a file whose path is wider than the screen (#295).
    // It wraps within the width the rest of the dialog takes, never widening
    // it, and can be selected, so the path can be copied.
    ui->errorLabel->setWordWrap(true);
    ui->errorLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    QSizePolicy error_policy = ui->errorLabel->sizePolicy();
    error_policy.setHorizontalPolicy(QSizePolicy::Ignored);
    ui->errorLabel->setSizePolicy(error_policy);

    // Load saved settings.
    LoadSettings();

    // Set the proxy.
    QNetworkProxyFactory::setUseSystemConfiguration(ui->proxyCheckBox->isChecked());

    // Connect main UI buttons.
    connect(ui->loginTabs, &QTabWidget::currentChanged, this, &LoginDialog::OnLoginTabChanged);
    connect(ui->authenticateButton,
            &QPushButton::clicked,
            this,
            &LoginDialog::OnAuthenticateButtonClicked);
    connect(ui->loginButton, &QPushButton::clicked, this, &LoginDialog::OnLoginButtonClicked);

    // Connects options UI elements.
    connect(ui->advancedCheckBox,
            &QCheckBox::checkStateChanged,
            this,
            &LoginDialog::OnAdvancedCheckBoxChanged);
    connect(ui->rememberMeCheckBox,
            &QCheckBox::checkStateChanged,
            this,
            &LoginDialog::OnRememberMeCheckBoxChanged);
    connect(ui->reportCrashesCheckBox,
            &QCheckBox::checkStateChanged,
            this,
            &LoginDialog::OnReportCrashesCheckBoxChanged);
    connect(ui->proxyCheckBox,
            &QCheckBox::checkStateChanged,
            this,
            &LoginDialog::OnProxyCheckBoxChanged);
    connect(ui->loggingLevelComboBox,
            &QComboBox::currentIndexChanged,
            this,
            &LoginDialog::OnLoggingLevelChanged);
    connect(ui->themeComboBox, &QComboBox::currentTextChanged, this, &LoginDialog::OnThemeChanged);
    connect(ui->realmComboBox, &QComboBox::currentTextChanged, this, &LoginDialog::OnRealmChanged);
    connect(ui->realmComboBox, &QComboBox::activated, this, &LoginDialog::OnRealmActivated);

    // Listen for access from the OAuth manager, and for a login that fails.
    connect(&m_oauth_manager, &OAuthManager::grantAccess, this, &LoginDialog::OnOAuthAccessGranted);
    connect(&m_oauth_manager, &OAuthManager::loginFailed, this, &LoginDialog::OnOAuthLoginFailed);
    // What the dialog shows and offers of the login follows its state.
    connect(&m_oauth_manager, &OAuthManager::stateChanged, this, &LoginDialog::ShowLogin);

    // Use OnLoginTabChanged to do things like enable the login button.
    OnLoginTabChanged(ui->loginTabs->currentIndex());

    // Request the list of leagues.
    spdlog::trace("Login: requesting leagues");
    RequestLeagues();
}

LoginDialog::~LoginDialog()
{
    if (!ui->rememberMeCheckBox->isChecked()) {
        if (auto lg = spdlog::default_logger(); lg) {
            lg->trace("Login: forgetting the user's credentials");
        }
        // "Remember me" governs credentials only. Every other setting (theme,
        // proxy, log level, crash reporting, the recorded version, ...) stays.
        m_settings.remove("session_id");
        m_settings.remove("account");
        m_datastore.Set(DataStore::ReplaceOnly::OAuthToken, "");
    }
    delete ui;
}

void LoginDialog::LoadSettings()
{
    const QString realm = m_settings.value("realm").toString();
    ui->realmComboBox->setCurrentText(realm);

    const QString league = m_settings.value("league").toString();
    ui->leagueComboBox->setCurrentText(league);

    ui->loggingLevelComboBox->setCurrentIndex(
        ui->loggingLevelComboBox->findData(int(spdlog::get_level())));

    const QString theme = m_settings.value("theme").toString();
    ui->themeComboBox->setCurrentText(theme);

    const bool show_advanced = m_settings.value("show_advanced_login_options").toBool();
    ui->advancedCheckBox->setChecked(show_advanced);

    const bool remember_user = m_settings.value("remember_user", true).toBool();
    ui->rememberMeCheckBox->setChecked(remember_user);

    const bool use_proxy = m_settings.value("use_system_proxy").toBool();
    ui->proxyCheckBox->setChecked(use_proxy);

    const bool report_crashes = m_settings.value("report_crashes", true).toBool();
    ui->reportCrashesCheckBox->setChecked(report_crashes);

    const QString login_tab = m_settings.value("login_tab").toString();
    spdlog::trace("LoginDialog::LoadSettings() login_tab = {}", login_tab);
    for (auto i = 0; i < ui->loginTabs->count(); ++i) {
        const QString tab_name = ui->loginTabs->widget(i)->objectName();
        if (0 == login_tab.compare(tab_name, Qt::CaseInsensitive)) {
            ui->loginTabs->setCurrentIndex(i);
            break;
        }
    }
}

void LoginDialog::RequestLeagues()
{
    // A request still on its way is for a realm no longer chosen (#287): it
    // is dropped, and says nothing.
    if (const auto *asking = std::get_if<Asking>(&m_league_list); asking && asking->reply) {
        QNetworkReply *previous = asking->reply;
        disconnect(previous, nullptr, this, nullptr);
        previous->abort();
        previous->deleteLater();
    }

    // The leagues of one realm, from the list that needs no login. That list
    // is rate limited by address: its first limit is five requests in five
    // seconds, and one more is refused, for ten seconds (`ladder-view`, N56).
    // The request is sent from here, outside the rate limiter, and by ruling
    // of 2026-12-14 (#643) the login keeps this endpoint until it has to
    // change.
    const QString realm = ui->realmComboBox->currentText();
    const std::optional<QNetworkRequest> request = poe::MakeLeagueListRequest(realm);
    if (!request) {
        // No request can be built for a realm that is not known to serve a
        // league list (#642). Every realm the box offers is.
        LeaguesRequestError(QString("the realm '%1' has no league list to ask for").arg(realm), {});
        return;
    }

    // Send the request and handle errors.
    spdlog::trace("LoginDialog::RequestLeagues() sending request: {}", request->url().toString());
    QNetworkReply *reply = m_network_manager.get(*request);
    // A failed request is said when it finishes (OnLeaguesReceived).
    connect(reply, &QNetworkReply::finished, this, &LoginDialog::OnLeaguesReceived);
    connect(reply, &QNetworkReply::sslErrors, this, [](const QList<QSslError> &errors) {
        for (const auto &error : errors) {
            spdlog::error("SSL Error requesting leagues: {}", error.errorString());
        }
    });
    EnterLeagueList(Asking{.reply = reply, .error = LeagueListError()});
}

void LoginDialog::OnLeaguesReceived()
{
    spdlog::trace("LoginDialog::OnLeaguesReceived() reply recieved");
    QNetworkReply *reply = qobject_cast<QNetworkReply *>(QObject::sender());
    const QByteArray bytes = reply->readAll();
    reply->deleteLater();

    // Check for network errors.
    if (reply->error()) {
        spdlog::trace("LoginDialog::OnLeaguesReceived() reply error {}", reply->error());
        LeaguesRequestError(reply->errorString(), bytes);
        return;
    }

    // Parse the leagues.
    const auto leagues = json::readLeagueList(bytes);
    if (!leagues) {
        LeaguesRequestError("the reply could not be read", bytes);
        return;
    }
    if (leagues->empty()) {
        LeaguesRequestError("the list held no leagues", bytes);
        return;
    }

    // Refilling the box for another realm must not reach OnLeagueChanged:
    // clearing it would save an empty league.
    const QSignalBlocker blocker(ui->leagueComboBox);
    ui->leagueComboBox->clear();
    for (const auto &league : *leagues) {
        ui->leagueComboBox->addItem(league.id);
    }
    // editable so private-league ids (absent from the public list) can be typed
    ui->leagueComboBox->setEditable(true);

    // The saved league is shown even when this list lacks it: it may be a
    // private league. With none saved, the box shows the list's first league,
    // and nothing is saved: the setting is written only from the box, when
    // the user picks a league (OnLeagueChanged) or logs in (#480).
    const QString saved_league = m_settings.value("league").toString();
    if (!saved_league.isEmpty()) {
        spdlog::trace("LoginDialog::OnLeaguesReceived() setting league to saved value: {}",
                      saved_league);
        ui->leagueComboBox->setCurrentText(saved_league);
    }

    // Now that leagues have been received, start listening for changes. A
    // later list, for another realm, finds the connection made.
    connect(ui->leagueComboBox,
            &QComboBox::currentTextChanged,
            this,
            &LoginDialog::OnLeagueChanged,
            Qt::UniqueConnection);

    EnterLeagueList(Have{});
}

void LoginDialog::LeaguesRequestError(const QString &error, const QByteArray &reply)
{
    spdlog::error("League reply was: {}", reply);
    const QString said = "Error requesting leagues: " + error;
    spdlog::error("LoginDialog: {}", said);
    EnterLeagueList(Failed{.error = said});
}

void LoginDialog::EnterLeagueList(LeagueList next)
{
    m_league_list = std::move(next);
    ui->leagueComboBox->setEnabled(std::holds_alternative<Have>(m_league_list));
    ShowErrors();
    UpdateLoginButton();
}

QString LoginDialog::LeagueListError() const
{
    if (const auto *asking = std::get_if<Asking>(&m_league_list)) {
        return asking->error;
    }
    if (const auto *failed = std::get_if<Failed>(&m_league_list)) {
        return failed->error;
    }
    return {};
}

void LoginDialog::OnAuthenticateButtonClicked()
{
    spdlog::trace("LoginDialog::OnAuthenticateButtonClicked() entered");
    ClearError();
    // The button stays usable while the browser is out (#401): the browser
    // may never come back, and pressing the button again drops this attempt
    // and starts another.
    m_authenticating = true;
    ShowAuthentication();
    if (!m_oauth_manager.initLogin()) {
        DisplayAuthenticationError("Cannot start authentication: Acquisition could not listen "
                                   "for the browser's reply on 127.0.0.1.");
    }
}

void LoginDialog::OnLoginButtonClicked()
{
    spdlog::trace("LoginDialog::OnLoginButtonClicked() entered");
    ClearError();
    // Until the login is decided; EndLoginAttempt gives the button back.
    ui->loginButton->setEnabled(false);
    ui->loginButton->setText("Logging in...");

    // Refuse the login here: a session only starts from a complete identity
    // (LoginWithOAuth builds it, and writes it to the settings only once it
    // is valid), and once a session exists it cannot be replaced (the
    // shutdown invariant in network-redesign.md), so a failure after that
    // point would leave no way back to this dialog.
    if (ui->leagueComboBox->currentText().isEmpty()) {
        DisplayError("Please select a league before logging in.");
        return;
    }

    LoginWithOAuth();
}

void LoginDialog::LoginWithOAuth()
{
    spdlog::info("Starting OAuth authentication");
    // A session starts only on an Active login. UpdateLoginButton offers
    // Login for no other; the press is checked here all the same, so that
    // nothing that calls this slot starts a session on another.
    switch (m_oauth_manager.state()) {
    case OAuthManager::LoginState::Active:
        break;
    case OAuthManager::LoginState::None:
        DisplayError("You are not authenticated.");
        return;
    case OAuthManager::LoginState::Renewing:
        // No error of the user's, so nothing is said: Login waits, and is
        // offered again once the login is Active.
        EndLoginAttempt();
        return;
    case OAuthManager::LoginState::Retrying:
    case OAuthManager::LoginState::Ended:
        // ShowErrors says these already, from the state.
        EndLoginAttempt();
        return;
    }
    const QString account = m_oauth_manager.account();
    const auto identity = SessionIdentity::Make(account,
                                                ui->realmComboBox->currentText(),
                                                ui->leagueComboBox->currentText());
    if (!identity) {
        // A session cannot run without an account, realm and league; the
        // account is the one the login's token names.
        DisplayError(account.isEmpty()
                         ? "The OAuth token does not name an account; please authenticate again."
                         : "Please select a realm and a league before logging in.");
        return;
    }
    // Nothing is saved or ended yet: the application answers with
    // AcceptLogin or RefuseLogin (#295).
    emit LoginRequested(*identity);
}

void LoginDialog::OnOAuthAccessGranted()
{
    spdlog::trace("LoginDialog::OnOAuthAccessGranted() entered");
    // Any token taken answers the press of Authenticate, a refresh's too:
    // the button offers again what the login now held allows.
    m_authenticating = false;
    ui->authenticateButton->setEnabled(true);
    // An error of the last attempt was about the account it was made as (a
    // user store that cannot be used, #295): it is not shown beside another.
    if (!m_login_error.isEmpty() && (m_login_error_account != m_oauth_manager.account())) {
        ClearError();
    }
    ShowLogin();
}

void LoginDialog::OnOAuthLoginFailed(const QString &reason)
{
    spdlog::trace("LoginDialog::OnOAuthLoginFailed() entered");
    DisplayAuthenticationError(reason);
}

void LoginDialog::OnLoginTabChanged(int index)
{
    spdlog::trace("LoginDialog::OnLoginTabChanged() entered");
    const QWidget *tab = ui->loginTabs->widget(index);
    if (tab == nullptr) {
        spdlog::error("LoginDialog: current tab widget is null");
        return;
    }
    const bool hide_options = false;
    const bool hide_advanced = !ui->advancedCheckBox->isChecked();
    const bool hide_error = ui->errorLabel->text().isEmpty();
    ui->optionsWidget->setHidden(hide_options);
    ui->advancedOptionsFrame->setHidden(hide_options || hide_advanced);
    ui->errorLabel->setHidden(hide_options || hide_error);
    ui->loginButton->setHidden(hide_options);
    UpdateLoginButton();
    m_settings.setValue("login_tab", tab->objectName());
};

// Another realm has its own leagues (#287): its list is asked for.
void LoginDialog::OnRealmChanged(const QString &realm)
{
    spdlog::trace("LoginDialog::OnRealmChanged() requesting leagues for realm {}", realm);
    RequestLeagues();
}

// The realm chosen again, after its list could not be had, asks again.
void LoginDialog::OnRealmActivated(int index)
{
    Q_UNUSED(index);
    if (std::holds_alternative<Failed>(m_league_list)) {
        spdlog::trace("LoginDialog::OnRealmActivated() requesting leagues again");
        RequestLeagues();
    }
}

void LoginDialog::OnLeagueChanged(const QString &league)
{
    spdlog::trace("LoginDialog::OnLeagueChanged() entered");
    m_settings.setValue("league", league);
}

void LoginDialog::OnAdvancedCheckBoxChanged(Qt::CheckState state)
{
    spdlog::trace("LoginDialog: advanced options checkbox changed to {}", state);
    const bool checked = (state == Qt::Checked);
    const bool hide_options = false;
    ui->advancedOptionsFrame->setHidden(!checked || hide_options);
    m_settings.setValue("show_advanced_login_options", checked);
}

void LoginDialog::OnProxyCheckBoxChanged(Qt::CheckState state)
{
    spdlog::trace("LoginDialog: proxy checkbox changed to {}", state);
    const bool checked = (state == Qt::Checked);
    QNetworkProxyFactory::setUseSystemConfiguration(checked);
    m_settings.setValue("use_system_proxy", checked);
}

void LoginDialog::OnRememberMeCheckBoxChanged(Qt::CheckState state)
{
    spdlog::trace("LoginDialog: remember me checkbox changed to {}", state);
    const bool checked = (state == Qt::Checked);
    m_settings.setValue("remember_user", checked);
}

void LoginDialog::OnReportCrashesCheckBoxChanged(Qt::CheckState state)
{
    spdlog::trace("LoginDialog: crash reporting checkbox changed to {}", state);
    const bool checked = (state == Qt::Checked);
    QMessageBox msgbox(this);
    msgbox.setWindowTitle("Acquisition Crash Reporting");

    // Crash reporting is decided once, at startup (main.cpp), so a change here
    // takes effect the next time Acquisition runs. Correcting the box after a
    // refusal must not re-enter this slot.
    const auto restore_checkbox = [this](bool value) {
        const QSignalBlocker blocker(ui->reportCrashesCheckBox);
        ui->reportCrashesCheckBox->setChecked(value);
    };

    if (checked) {
        msgbox.setText("Crash reporting will start the next time Acquisition "
                       "runs.\n\nDo you want to enable crash reporting?");
        auto yes = msgbox.addButton("  Enable crash reports  ", msgbox.YesRole);
        msgbox.addButton("  Cancel  ", msgbox.NoRole);
        msgbox.exec();
        const bool enable_reporting = (msgbox.clickedButton() == yes);
        m_settings.setValue("report_crashes", enable_reporting);
        if (enable_reporting) {
            spdlog::info("Crash reporting will be enabled the next time Acquisition runs");
        } else {
            restore_checkbox(false);
        }

    } else {
        // Since crashpad cannot be stopped once it is started, acquisition
        // will have to be exited and restarted to disable crash reporting,
        // so make sure the user accepts and agrees to this.
        msgbox.setText("Acquisition will have to restart to disable crash "
                       "reporting.\n\nDo you want Acquisition to exit now and disable "
                       "crash reporting the next time it runs?");
        auto yes = msgbox.addButton("  Yes, exit now  ", msgbox.YesRole);
        msgbox.addButton("  No, keep crash reporting on  ", msgbox.NoRole);
        msgbox.exec();
        const bool disable_reporting = (msgbox.clickedButton() == yes);
        m_settings.setValue("report_crashes", !disable_reporting);
        if (disable_reporting) {
            spdlog::info("Crash reporting will be disabled the next time Acquisition runs");
            close();
        } else {
            restore_checkbox(true);
        }
    }
}

void LoginDialog::OnLoggingLevelChanged(int index)
{
    const auto level = spdlog::level::level_enum(ui->loggingLevelComboBox->itemData(index).toInt());
    spdlog::set_level(level);
    m_settings.setValue("log_level", to_qstring(level));
}

void LoginDialog::OnThemeChanged(const QString &theme)
{
    emit ChangeTheme(theme);
}

void LoginDialog::AcceptLogin(const SessionIdentity &identity)
{
    m_settings.setValue("account", identity.account());
    m_settings.setValue("realm", identity.realm());
    m_settings.setValue("league", identity.league());
    // The session is this token's account's from here on. A browser login
    // still waiting, started to authenticate as someone else, must not
    // finish under it (#408).
    m_oauth_manager.endLogin();
}

void LoginDialog::RefuseLogin(const QString &reason)
{
    DisplayError(reason);
}

void LoginDialog::DisplayError(const QString &error)
{
    spdlog::error("LoginDialog: {}", error);
    m_login_error = error;
    m_login_error_account = m_oauth_manager.account();
    ShowErrors();
    EndLoginAttempt();
}

// The user tries again: the last attempt's error is over. The league list's
// error is not: Login stays unavailable for that reason, and the label still
// says so.
void LoginDialog::ClearError()
{
    m_login_error.clear();
    m_login_error_account.clear();
    ShowErrors();
}

// A press of Login is over without a session: OnLoginButtonClicked()
// disabled the button for the attempt, and it is Login's again, offered as
// the login's state says.
void LoginDialog::EndLoginAttempt()
{
    ui->loginButton->setText("Login");
    UpdateLoginButton();
}

// Everything the dialog shows and offers of the login, derived again from
// OAuthManager's state: when that state changes, and when a token is taken,
// which can change the account without changing the state.
void LoginDialog::ShowLogin()
{
    ShowAuthentication();
    ShowErrors();
    UpdateLoginButton();
}

// Who is authenticated, and what the Authenticate button offers, from the
// login OAuthManager holds: its account, and another login in its place;
// or, with none held, a first login. A login is held while it is renewed or
// retried too. While the browser is out, the button says that instead.
void LoginDialog::ShowAuthentication()
{
    bool held = false;
    switch (m_oauth_manager.state()) {
    case OAuthManager::LoginState::Renewing:
    case OAuthManager::LoginState::Retrying:
    case OAuthManager::LoginState::Active:
        held = true;
        break;
    case OAuthManager::LoginState::None:
    case OAuthManager::LoginState::Ended:
        break;
    }
    ui->authenticateLabel->setText(
        held ? QString("You are authenticated as \"%1\"").arg(m_oauth_manager.account())
             : QString("You must be authenticated to login."));
    ui->authenticateButton->setText(m_authenticating ? "Authenticating..."
                                    : held           ? "Re-authenticate (as someone else)."
                                                     : "Authenticate");
}

// The error label's text is set only here, from the errors that stand
// (#480): the stored login's, as its state says (#500), the last attempt's,
// then the league list's, so none hides another. A login being renewed is
// no error, and nothing is said of it.
void LoginDialog::ShowErrors()
{
    QString login_state;
    switch (m_oauth_manager.state()) {
    case OAuthManager::LoginState::Retrying:
        login_state = "Could not refresh the stored login: the Path of Exile server could not be "
                      "reached. Trying again.";
        break;
    case OAuthManager::LoginState::Ended:
        login_state = "The stored login was refused by Path of Exile. Please authenticate again.";
        break;
    case OAuthManager::LoginState::None:
    case OAuthManager::LoginState::Renewing:
    case OAuthManager::LoginState::Active:
        break;
    }
    QStringList errors;
    for (const QString &error : {login_state, m_login_error, LeagueListError()}) {
        if (!error.isEmpty()) {
            errors << error;
        }
    }
    ui->errorLabel->setText(errors.join('\n'));
    ui->errorLabel->setHidden(errors.isEmpty());
}

// Login is offered exactly when the login is Active and the realm's league
// list is in: not while the login is renewed or retried, nor after it has
// ended.
void LoginDialog::UpdateLoginButton()
{
    ui->loginButton->setEnabled((m_oauth_manager.state() == OAuthManager::LoginState::Active)
                                && std::holds_alternative<Have>(m_league_list));
}

// An authentication attempt is over without access: says why, and the
// button offers again what the login held, if one is, allows.
void LoginDialog::DisplayAuthenticationError(const QString &error)
{
    m_authenticating = false;
    DisplayError(error);
    ShowAuthentication();
}

bool LoginDialog::event(QEvent *e)
{
    if (e->type() == QEvent::LayoutRequest) {
        // The width is what the widgets ask for, the error label aside; the
        // height is what the layout needs at that width, wrapped lines
        // included.
        const QSize hint = sizeHint();
        const int height = (layout() && layout()->hasHeightForWidth())
                               ? qMax(hint.height(), layout()->totalHeightForWidth(hint.width()))
                               : hint.height();
        setFixedSize(hint.width(), height);
    }
    return QDialog::event(e);
}
