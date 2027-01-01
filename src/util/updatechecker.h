// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2015 Ilya Zhuravlev

#pragma once

#include <QList>
#include <QNetworkReply>
#include <QObject>
#include <QSslError>
#include <QString>
#include <QTimer>

#include <semver/semver.hpp>

class AppSettings;
class NetworkManager;

class UpdateChecker : public QObject
{
    Q_OBJECT
public:
    explicit UpdateChecker(AppSettings &settings, NetworkManager &network_manager);

    // What the user can answer when an update is offered (askUserToUpdate,
    // ui/updateprompt.h, asks).
    enum class UpdateChoice {
        Download,      // open the downloads page; ask again next time
        AskAgainLater, // ask again next time
        DontAskAgain,  // do not offer these versions again
    };
    // Whether a check has found a version the user has not declined.
    bool updateOffered() const;
    // What there is to offer, as a few lines for the user.
    QString updateMessage() const;
    // Records the user's answer to the offer, and acts on it.
    void applyUpdateChoice(UpdateChoice choice);

signals:
    // true when a check finds a version the user has not declined; false
    // once the user declines it with "don't ask again", so nothing is left
    // to offer.
    void updateAvailable(bool available);

public:
    void checkForUpdates();

private:
    void onUpdateSslErrors(const QList<QSslError> &errors);
    void onUpdateReplyReceived(QNetworkReply *reply);

    struct ReleaseTag
    {
        semver::version version;
        bool prerelease{false};
    };
    std::vector<ReleaseTag> parseReleaseTags(const QByteArray &bytes);

    bool hasNewerRelease() const;
    bool hasNewerPrerelease() const;

    AppSettings &m_settings;
    NetworkManager &m_nm;

    // Trigger periodic update checks.
    QTimer m_timer;

    // The running version
    const semver::version m_running_version;

    // The latest github release
    semver::version m_latest_release;
    semver::version m_latest_prerelease;

    // What the user asked not to be offered again: nothing up to these is.
    semver::version m_skipped_release;
    semver::version m_skipped_prerelease;
};
