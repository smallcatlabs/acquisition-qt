// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2015 Ilya Zhuravlev

#pragma once

#include <QList>
#include <QNetworkReply>
#include <QObject>
#include <QSslError>
#include <QString>
#include <QTimer>
#include <QVersionNumber>

#include <semver/semver.hpp>

class QSettings;

class NetworkManager;

class UpdateChecker : public QObject
{
    Q_OBJECT
public:
    explicit UpdateChecker(QSettings &settings, NetworkManager &network_manager);

    // What the user can answer when an update is offered (AskUserToUpdate,
    // ui/updateprompt.h, asks).
    enum class UpdateChoice {
        Download,      // open the downloads page; ask again next time
        AskAgainLater, // ask again next time
        DontAskAgain,  // do not offer these versions again
    };
    // Whether a check has found a version the user has not declined.
    bool UpdateOffered() const;
    // What there is to offer, as a few lines for the user.
    QString UpdateMessage() const;
    // Records the user's answer to the offer, and acts on it.
    void ApplyUpdateChoice(UpdateChoice choice);

signals:
    // true when a check finds a version the user has not declined; false
    // once the user declines it with "don't ask again", so nothing is left
    // to offer.
    void UpdateAvailable(bool available);
public slots:
    void CheckForUpdates();
private slots:
    void OnUpdateSslErrors(const QList<QSslError> &errors);

private:
    void OnUpdateReplyReceived(QNetworkReply *reply);
    void OnUpdateErrorOccurred(QNetworkReply *reply, QNetworkReply::NetworkError code);

    struct ReleaseTag
    {
        semver::version version;
        bool prerelease{false};
    };
    std::vector<ReleaseTag> ParseReleaseTags(const QByteArray &bytes);

    bool has_newer_release() const;
    bool has_newer_prerelease() const;

    QSettings &m_settings;
    NetworkManager &m_nm;

    // Trigger periodic update checks.
    QTimer m_timer;

    // The running version
    const semver::version m_running_version;

    // The latest github release
    semver::version m_latest_release;
    semver::version m_latest_prerelease;

    semver::version m_previous_release;
    semver::version m_previous_prerelease;
};
