// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2014 Ilya Zhuravlev

#include "ui/logindialog.h"
#include "ui_logindialog.h"

#include <algorithm>
#include <chrono>
#include <utility>

#include <QDateTime>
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
#include <QTimer>
#include <QUrl>

#include "datastore/datastore.h"
#include "poe/poe_utils.h"
#include "poe/realm.h"
#include "poe/types/character.h"
#include "poe/types/league.h"
#include "ratelimit/ratelimit.h"
#include "util/json_readers.h"
#include "util/logging.h"
#include "util/networkmanager.h"
#include "util/oauthmanager.h"
#include "util/spdlog_qt.h" // IWYU pragma: keep
#include "util/updatechecker.h"
#include "util/util.h"
#include "version_defines.h"

#include "mainwindow.h"

using namespace std::chrono_literals;

// The two league lists' state machines (LeagueList). They change only through
// EnterLeagueList(), and only while the list of the realm chosen is in Have
// can a league be chosen or Login pressed.
//
// m_league_list, of the realms that serve a league list:
//   any --the dialog is built, or another such realm is chosen--> Asking
//   any --a realm without a league list is chosen--> NotAsked
//   Failed --the same realm is chosen again--> Asking
//   Asking --a list with a league in it--> Have
//   Asking --no answer, an unreadable one, or no league--> Failed
//
// m_character_leagues, for a realm that serves characters and no league list
// (#643). "Chosen" is such a realm being chosen in the box:
//   NotAsked --chosen, and the login is Active, whichever comes last--> Asking
//   Asking --a list with a character in a league--> Have
//   Asking --a list without one--> NoLeague
//   Asking --a 429--> Waiting, for Retry-After and RETRY_PAD
//   Asking --any other answer, or none--> Waiting, for FAILURE_WAIT
//   Waiting --the wait is over--> NotAsked, and on to Asking as above
//   any but Waiting --the login ended, or is another account's--> NotAsked
//   the dialog is built during the wait of an earlier run --> Waiting
// Nothing else moves them. Another realm chosen leaves the characters'
// leagues as they are: a request on its way is let finish, and a list that
// arrived, Have or NoLeague, serves the rest of the sign-in. A wait holds for
// whatever account is signed in next.
//
// A request on its way when its list leaves Asking otherwise is dropped, and
// its answer never arrives here (EnterLeagueList).

namespace {

    // Added to Retry-After, as the rate limiter does (network-redesign D3):
    // the server counts the longer limit in steps of a minute (N12).
    constexpr std::chrono::seconds RETRY_PAD = 61s;

    // From one request that gave no list to the next. The server allows two
    // requests in ten seconds and five in five minutes (N41), and counts the
    // five minutes in steps of one (N12), so for six. Four requests of the
    // login's in any six minutes leave the session's first refresh its one:
    // 360 s / 4, and one second more.
    constexpr std::chrono::seconds FAILURE_WAIT = 91s;

    // The longest Retry-After taken. The longest seen is ten minutes (N23).
    constexpr std::chrono::seconds RETRY_AFTER_MOST = 24h;

    // The setting that holds until when nothing is asked, in UTC.
    constexpr const char *NOT_BEFORE = "poe2_characters_not_before";

    QString LeaguesError(const QString &reason)
    {
        return "Error requesting leagues: " + reason;
    }

    std::expected<QStringList, QString> ReadLeagueList(const QByteArray &reply)
    {
        const auto leagues = json::readLeagueList(reply);
        if (!leagues) {
            return std::unexpected(LeaguesError("the reply could not be read"));
        }
        if (leagues->empty()) {
            return std::unexpected(LeaguesError("the list held no leagues"));
        }
        QStringList ids;
        for (const auto &league : *leagues) {
            ids << league.id;
        }
        return ids;
    }

    // The leagues the characters of a list are in, each once; there may be none.
    std::expected<QStringList, QString> ReadCharacterLeagues(const QByteArray &reply)
    {
        const auto list = json::readCharacterListWrapper(reply);
        if (!list) {
            return std::unexpected(LeaguesError("the reply could not be read"));
        }
        QStringList leagues;
        for (const auto &character : list->characters) {
            const QString league = character.league.value_or(QString());
            if (!league.isEmpty() && !leagues.contains(league)) {
                leagues << league;
            }
        }
        return leagues;
    }

} // namespace

LoginDialog::LoginDialog(QSettings &settings,
                         NetworkManager &network_manager,
                         OAuthManager &oauth_manager,
                         DataStore &datastore)
    : QDialog(nullptr)
    , m_settings(settings)
    , m_network_manager(network_manager)
    , m_oauth_manager(oauth_manager)
    , m_datastore(datastore)
    , m_character_leagues_wait(new QTimer(this))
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
#ifdef Q_OS_MACOS
    // Qt makes a dialog on macOS a panel that moves to the active Space, and
    // such a window is put behind another when its desktop is come back to
    // (#799). This one stands alone until a session starts, so there it is
    // an ordinary window, with the title bar buttons it had.
    setWindowFlags((windowFlags() & ~Qt::WindowType_Mask) | Qt::Window);
#endif

    // Setup the realm options.
    ui->realmComboBox->addItems({"pc", "sony", "xbox", "poe2"});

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
    connect(ui->leagueComboBox, &QComboBox::currentTextChanged, this, &LoginDialog::OnLeagueChanged);

    m_character_leagues_wait->setObjectName("characterLeaguesWait");
    m_character_leagues_wait->setSingleShot(true);
    // Any other timer may fire 5% early, which can be before the server allows.
    m_character_leagues_wait->setTimerType(Qt::PreciseTimer);
    connect(m_character_leagues_wait, &QTimer::timeout, this, [this] {
        m_settings.remove(NOT_BEFORE);
        EnterLeagueList(m_character_leagues, NotAsked{});
        FollowLogin();
    });
    RestoreWaitForCharacters();

    // Listen for access from the OAuth manager, and for a login that fails.
    connect(&m_oauth_manager, &OAuthManager::grantAccess, this, &LoginDialog::OnOAuthAccessGranted);
    connect(&m_oauth_manager, &OAuthManager::loginFailed, this, &LoginDialog::OnOAuthLoginFailed);
    // What the dialog shows and offers of the login follows its state.
    connect(&m_oauth_manager, &OAuthManager::stateChanged, this, &LoginDialog::ShowLogin);

    // Use OnLoginTabChanged to do things like enable the login button.
    OnLoginTabChanged(ui->loginTabs->currentIndex());

    ChooseRealm();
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

void LoginDialog::ChooseRealm()
{
    ui->realmNoteLabel->setHidden(
        poe::RealmServes(ui->realmComboBox->currentText(), poe::RealmService::Stashes));
    if (RealmHasLeagueList()) {
        RequestLeagues();
        return;
    }
    EnterLeagueList(m_league_list, NotAsked{});
    ShowLeagueList();
    FollowLogin();
}

void LoginDialog::RequestLeagues()
{
    // The leagues of one realm, from the list that needs no login. That list
    // is rate limited by address: its first limit is five requests in five
    // seconds, and one more is refused, for ten seconds (`ladder-view`, N56).
    // The request is sent from here, outside the rate limiter, and by ruling
    // of 2026-12-14 (#643) the login keeps this endpoint until it has to
    // change.
    const QString realm = ui->realmComboBox->currentText();
    if (const auto request = poe::MakeLeagueListRequest(realm)) {
        SendLeagueRequest(m_league_list, *request, ReadLeagueList);
    }
}

void LoginDialog::FollowLogin()
{
    // The name is empty once the login has ended.
    const QString account = m_oauth_manager.account();
    if (account != m_character_leagues_account) {
        m_character_leagues_account = account;
        if (!std::holds_alternative<Waiting>(m_character_leagues)) {
            EnterLeagueList(m_character_leagues, NotAsked{});
        } else if (!RealmHasLeagueList()) {
            // The wait stays, but what the box says depends on the account too.
            ShowLeagueList();
        }
    }
    if (!RealmHasLeagueList() && std::holds_alternative<NotAsked>(m_character_leagues)
        && (m_oauth_manager.state() == OAuthManager::LoginState::Active)) {
        RequestCharacterLeagues();
    }
}

void LoginDialog::RequestCharacterLeagues()
{
    // The one rate-limited API call that does not go through PoeApiClient
    // (network-redesign D7), by ruling of 2026-12-14 (#643): there is no
    // session, and so no rate limiter, yet. Nothing paces it. Two requests in
    // ten seconds and five in five minutes are allowed, and one more locks
    // the account's list for one minute or five (N41, N48). The session's
    // refresh asks for the same list, so the login keeps a list it got
    // for the rest of the sign-in, and waits before it asks again without one.
    const QString realm = ui->realmComboBox->currentText();
    if (const auto request = poe::MakeCharacterListRequest(realm)) {
        SendLeagueRequest(m_character_leagues, request->second, ReadCharacterLeagues);
    }
}

void LoginDialog::SendLeagueRequest(LeagueList &list,
                                    const QNetworkRequest &request,
                                    LeagueReader read)
{
    spdlog::trace("LoginDialog::SendLeagueRequest() sending request: {}", request.url().toString());
    QNetworkReply *reply = m_network_manager.get(request);
    connect(reply, &QNetworkReply::finished, this, [this, &list, reply, read] {
        EnterLeagueList(list, LeaguesAnswered(list, reply, read));
    });
    connect(reply, &QNetworkReply::sslErrors, this, [](const QList<QSslError> &errors) {
        for (const auto &error : errors) {
            spdlog::error("SSL Error requesting leagues: {}", error.errorString());
        }
    });
    EnterLeagueList(list, Asking{.reply = reply, .error = LeagueListError(list)});
}

LoginDialog::LeagueList LoginDialog::LeaguesAnswered(const LeagueList &list,
                                                     QNetworkReply *reply,
                                                     LeagueReader read)
{
    const QByteArray bytes = reply->readAll();
    reply->deleteLater();

    const bool characters = (&list == &m_character_leagues);
    if (characters && (RateLimit::ParseStatus(reply) == 429)) {
        // Without a time that can be read, the longest wait the rate limiter
        // would accept.
        const QByteArray retry_after = reply->rawHeader("Retry-After");
        bool ok = false;
        const int seconds = retry_after.toInt(&ok);
        const std::chrono::seconds told{(ok && (seconds >= 0)) ? seconds
                                                               : RateLimit::RETRY_AFTER_CAP_SECS};
        spdlog::error("LoginDialog: the character list got a 429 (Retry-After: '{}')", retry_after);
        return WaitForCharacters(std::min(told, RETRY_AFTER_MOST) + RETRY_PAD,
                                 "Path of Exile allows no more requests for this account's "
                                 "characters for now.");
    }

    const auto leagues = reply->error() ? std::unexpected(LeaguesError(reply->errorString()))
                                        : read(bytes);
    if (!leagues) {
        spdlog::error("League reply was: {}", bytes);
        spdlog::error("LoginDialog: {}", leagues.error());
        if (characters) {
            return WaitForCharacters(FAILURE_WAIT, leagues.error() + ".");
        }
        return Failed{.error = leagues.error()};
    }
    if (leagues->isEmpty()) {
        return NoLeague{.error = "This account has no Path of Exile 2 character in a league. "
                                 "Once it has one, restart Acquisition."};
    }
    return Have{.leagues = *leagues};
}

LoginDialog::Waiting LoginDialog::WaitForCharacters(std::chrono::milliseconds wait,
                                                    const QString &reason)
{
    const QDateTime until = QDateTime::currentDateTime().addDuration(wait);
    m_settings.setValue(NOT_BEFORE, until.toUTC().toString(Qt::ISODateWithMs));
    m_character_leagues_wait->start(wait);
    const bool today = (until.date() == QDate::currentDate());
    const QString again = QString("Acquisition asks again at %1.")
                              .arg(until.toString(today ? "HH:mm:ss" : "yyyy-MM-dd HH:mm:ss"));
    const QString error = reason.isEmpty()
                              ? "Your Path of Exile 2 characters cannot be asked for yet. " + again
                              : reason + " " + again;
    spdlog::warn("LoginDialog: {}", error);
    return Waiting{.error = error};
}

void LoginDialog::RestoreWaitForCharacters()
{
    if (!m_settings.contains(NOT_BEFORE)) {
        return;
    }
    // A time that is past, or cannot be read, holds nobody up. Nor does one
    // further away than any the login sets: the clock was set back since.
    const QDateTime until = QDateTime::fromString(m_settings.value(NOT_BEFORE).toString(),
                                                  Qt::ISODateWithMs);
    const std::chrono::milliseconds wait = until.isValid() ? until - QDateTime::currentDateTimeUtc()
                                                           : 0ms;
    if ((wait <= 0ms) || (wait > RETRY_AFTER_MOST + RETRY_PAD)) {
        m_settings.remove(NOT_BEFORE);
        return;
    }
    EnterLeagueList(m_character_leagues, WaitForCharacters(wait, {}));
}

void LoginDialog::EnterLeagueList(LeagueList &list, LeagueList next)
{
    if (const auto *asking = std::get_if<Asking>(&list);
        asking && asking->reply && asking->reply->isRunning()) {
        QNetworkReply *dropped = asking->reply;
        disconnect(dropped, nullptr, this, nullptr);
        dropped->abort();
        dropped->deleteLater();
    }
    list = std::move(next);
    if (&list == &ShownLeagueList()) {
        ShowLeagueList();
    }
}

bool LoginDialog::RealmHasLeagueList() const
{
    return poe::RealmServes(ui->realmComboBox->currentText(), poe::RealmService::LeagueList);
}

const LoginDialog::LeagueList &LoginDialog::ShownLeagueList() const
{
    return RealmHasLeagueList() ? m_league_list : m_character_leagues;
}

QStringList LoginDialog::Leagues() const
{
    const auto *have = std::get_if<Have>(&ShownLeagueList());
    return have ? have->leagues : QStringList();
}

void LoginDialog::ShowLeagueList()
{
    QComboBox &box = *ui->leagueComboBox;
    const auto *have = std::get_if<Have>(&ShownLeagueList());
    // Private-league ids, absent from a league list, can be typed. The
    // characters' leagues are all there is to open, private ones included.
    const bool editable = RealmHasLeagueList();

    // While a league list is on its way the box keeps what it held of the
    // one before. The characters' leagues are never left standing.
    if (have || !editable || !box.isEditable()) {
        // Refilling the box must not reach OnLeagueChanged: clearing it would
        // save an empty league.
        const QSignalBlocker blocker(box);
        box.clear();
        box.setEditable(editable && have);
        if (editable) {
            box.setPlaceholderText({});
        } else if (have) {
            box.setPlaceholderText("Choose a league");
        } else {
            box.setPlaceholderText(
                m_character_leagues_account.isEmpty() ? "Authenticate to see your leagues" : "");
        }
        if (have) {
            box.addItems(have->leagues);
            // A saved league is shown even when a league list lacks it: it may
            // be a private league. When no character is in it any more, none
            // is chosen for the user. With none saved, the box shows the
            // first league, and nothing is saved: the setting is written only
            // from the box, when the user picks a league (OnLeagueChanged) or
            // logs in (#480).
            const QString saved = m_settings.value(LeagueSetting(ui->realmComboBox->currentText()))
                                      .toString();
            if (saved.isEmpty()) {
                box.setCurrentIndex(0);
            } else if (editable) {
                box.setCurrentText(saved);
            } else {
                box.setCurrentIndex(box.findText(saved));
            }
        }
    }
    box.setEnabled(have);
    ShowErrors();
    UpdateLoginButton();
}

QString LoginDialog::LeagueSetting(const QString &realm)
{
    // `league` is shared by the realms with a league list, as earlier
    // versions wrote it.
    return poe::RealmServes(realm, poe::RealmService::LeagueList) ? "league" : "league_" + realm;
}

QString LoginDialog::LeagueListError(const LeagueList &list)
{
    if (const auto *asking = std::get_if<Asking>(&list)) {
        return asking->error;
    }
    if (const auto *none = std::get_if<NoLeague>(&list)) {
        return none->error;
    }
    if (const auto *failed = std::get_if<Failed>(&list)) {
        return failed->error;
    }
    if (const auto *waiting = std::get_if<Waiting>(&list)) {
        return waiting->error;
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

// Another realm has its own leagues (#287).
void LoginDialog::OnRealmChanged(const QString &realm)
{
    spdlog::trace("LoginDialog::OnRealmChanged() realm {}", realm);
    ChooseRealm();
}

// The realm chosen again, after its list could not be had, asks again.
void LoginDialog::OnRealmActivated(int index)
{
    Q_UNUSED(index);
    if (std::holds_alternative<Failed>(ShownLeagueList())) {
        spdlog::trace("LoginDialog::OnRealmActivated() requesting leagues again");
        ChooseRealm();
    }
}

void LoginDialog::OnLeagueChanged(const QString &league)
{
    spdlog::trace("LoginDialog::OnLeagueChanged() entered");
    m_settings.setValue(LeagueSetting(ui->realmComboBox->currentText()), league);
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
    m_settings.setValue(LeagueSetting(identity.realm()), identity.league());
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
    FollowLogin();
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
    for (const QString &error : {login_state, m_login_error, LeagueListError(ShownLeagueList())}) {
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
                                && std::holds_alternative<Have>(ShownLeagueList()));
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
