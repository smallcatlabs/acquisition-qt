// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2015 Ilya Zhuravlev

#include "util/updatechecker.h"

#include <QDesktopServices>
#include <QNetworkRequest>
#include <QUrl>

#include <chrono>

#include <semver/semver.hpp>

#include "appsettings.h"
#include "util/json_glaze.h"
#include "util/networkmanager.h"
#include "util/spdlog_qt.h" // IWYU pragma: keep
#include "version_defines.h"

constexpr const char *GITHUB_RELEASES_URL
    = "https://api.github.com/repos/smallcatlabs/acquisition-qt/releases";
constexpr const char *GITHUB_DOWNLOADS_URL
    = "https://github.com/smallcatlabs/acquisition-qt/releases";

// This are just the fields used by acquisition. See https://docs.github.com/en/rest/releases/releases
struct GitHubReleaseTag
{
    QString tag_name;
    bool prerelease;
};

// How often to check for updates.
constexpr std::chrono::hours UPDATE_INTERVAL{24};

// The version stored in `skipped` when the user asked not to be offered it
// again. One that does not parse skips nothing: Acquisition 0.11.0 stored
// tags such as "v0.11.0" here.
static semver::version SkippedVersion(const Setting<QString> &skipped)
{
    const QString stored = skipped.get();
    if (stored.isEmpty()) {
        return semver::version();
    }
    try {
        return semver::version::parse(stored.toStdString());
    } catch (const semver::semver_exception &e) {
        spdlog::warn("UpdateChecker: ignoring the setting {} '{}': {}",
                     skipped.key(),
                     stored,
                     e.what());
        return semver::version();
    }
}

UpdateChecker::UpdateChecker(AppSettings &settings, NetworkManager &network_manager)
    : m_settings(settings)
    , m_nm(network_manager)
    , m_running_version(semver::version::parse(APP_VERSION_STRING))
    , m_skipped_release(SkippedVersion(settings.skipRelease))
    , m_skipped_prerelease(SkippedVersion(settings.skipPrerelease))
{
    spdlog::debug("UpdateChecker: running version is {}", m_running_version.str());
    spdlog::debug("UpdateChecker: skipped release is {}", m_skipped_release.str());
    spdlog::debug("UpdateChecker: skipped prerelease is {}", m_skipped_prerelease.str());

    m_timer.setInterval(UPDATE_INTERVAL);
    m_timer.start();
    connect(&m_timer, &QTimer::timeout, this, &UpdateChecker::CheckForUpdates);
}

void UpdateChecker::CheckForUpdates()
{
    // Get the releases from GitHub as a json object.
    spdlog::trace("UpdateChecker: requesting GitHub releases: {}", GITHUB_RELEASES_URL);
    QNetworkRequest request = QNetworkRequest(QUrl(GITHUB_RELEASES_URL));
    QNetworkReply *reply = m_nm.get(request);
    // A failed reply finishes too, and OnUpdateReplyReceived logs its error.
    // That error names only the first SSL error, so those are logged here.
    connect(reply, &QNetworkReply::sslErrors, this, &UpdateChecker::OnUpdateSslErrors);
    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        OnUpdateReplyReceived(reply);
    });
}

void UpdateChecker::OnUpdateSslErrors(const QList<QSslError> &errors)
{
    const int n = errors.size();
    spdlog::error("{} SSL error(s) checking for an update:", n);
    for (int i = 0; i < n; ++i) {
        spdlog::error("SSL error # {} is {}", i, errors[i].errorString());
    }
}

void UpdateChecker::OnUpdateReplyReceived(QNetworkReply *reply)
{
    // Process the releases received from GitHub.
    spdlog::trace("UpdateChecker: received an update reply from GitHub.");

    // Check for network errors.
    // The reply is ours to release on every path; it stays readable until
    // control returns to the event loop.
    reply->deleteLater();
    if (reply->error() != QNetworkReply::NoError) {
        spdlog::error("Network error {} occurred while checking for an update: {}",
                      reply->error(),
                      reply->errorString());
        return;
    }

    // Parse release tags from the json object.
    const QByteArray bytes = reply->readAll();
    const std::vector<ReleaseTag> releases = ParseReleaseTags(bytes);

    m_latest_release = semver::version();
    m_latest_prerelease = semver::version();

    for (const auto &release : releases) {
        if (release.prerelease) {
            if ((release.version > m_latest_prerelease)) {
                m_latest_prerelease = release.version;
            }
        } else {
            if ((release.version > m_latest_release)) {
                m_latest_release = release.version;
            }
        }
    }

    // Make sure at least one tag was found.
    if ((m_latest_release == semver::version()) && (m_latest_prerelease == semver::version())) {
        spdlog::warn("Unable to find any github releases or pre-releases!");
        return;
    }
    if (m_latest_release > semver::version()) {
        spdlog::debug("UpdateChecker: latest release found: {}", m_latest_release.str());
    }
    if (m_latest_prerelease > semver::version()) {
        spdlog::debug("UpdateChecker: latest prerelease found: {}", m_latest_prerelease.str());
    }

    // Send a signal if there's a new version from the last check.
    if (has_newer_release() || has_newer_prerelease()) {
        emit UpdateAvailable(true);
    }
}

std::vector<UpdateChecker::ReleaseTag> UpdateChecker::ParseReleaseTags(const QByteArray &bytes)
{
    std::vector<GitHubReleaseTag> github_releases;

    constexpr const glz::opts permissive{.error_on_unknown_keys = false};
    const std::string_view sv{bytes.constData(), size_t(bytes.size())};
    const auto ec = glz::read<permissive>(github_releases, sv);
    if (ec) {
        const auto msg = glz::format_error(ec, sv);
        spdlog::error("Error parsing GitHub release tags: {}", msg);
        return {};
    }

    // Reserve the output vector.
    std::vector<ReleaseTag> releases;
    releases.reserve(github_releases.size());

    // Check each of the release objects.
    for (const auto &github_release : github_releases) {
        ReleaseTag release;

        // Parse the release version
        QString version_string = github_release.tag_name;
        if (version_string.startsWith("v", Qt::CaseInsensitive)) {
            version_string.remove(0, 1);
        }
        try {
            release.version = semver::version::parse(version_string.toStdString());
        } catch (const semver::semver_exception &e) {
            spdlog::warn("Unable to parse version from GitHub release tag '{}': {}",
                         version_string,
                         e.what());
            continue;
        }

        // Make sure we found a parseable version number
        if (release.version == semver::version()) {
            spdlog::warn("Error parsing GitHub release version from '{}'", version_string);
        }

        // Parse the release flags
        release.prerelease = github_release.prerelease;

        // Add this release to the list.
        releases.push_back(release);
    }
    return releases;
}

bool UpdateChecker::has_newer_release() const
{
    return (m_latest_release > m_skipped_release) && (m_running_version < m_latest_release);
}

bool UpdateChecker::has_newer_prerelease() const
{
    // A prerelease is offered only when it is newer than the latest release
    // too: one older than that release (its beta, say) is not worth asking
    // about, whether or not the release itself was declined.
    return (m_latest_prerelease > m_skipped_prerelease) && (m_latest_prerelease > m_latest_release)
           && (m_running_version < m_latest_prerelease);
}

bool UpdateChecker::UpdateOffered() const
{
    return has_newer_release() || has_newer_prerelease();
}

QString UpdateChecker::UpdateMessage() const
{
    QStringList lines;
    if (has_newer_release()) {
        lines.append("A newer release is available:");
        lines.append("   " + QString::fromStdString(m_latest_release.str()));
    }
    if (has_newer_prerelease()) {
        if (!lines.isEmpty()) {
            lines.append("");
        }
        lines.append("A newer prerelease is available:");
        lines.append("   " + QString::fromStdString(m_latest_prerelease.str()));
    }
    return lines.join("\n");
}

void UpdateChecker::ApplyUpdateChoice(UpdateChoice choice)
{
    // Save the latest releases into the settings file oinly if the
    // user asked to skip them in the future.
    // The in-memory copies are updated too, so the choice holds for the
    // periodic checks of this run and not only from the next start.
    if (choice == UpdateChoice::DontAskAgain) {
        m_skipped_release = m_latest_release;
        m_skipped_prerelease = m_latest_prerelease;
        m_settings.skipRelease.set(QString::fromStdString(m_latest_release.str()));
        m_settings.skipPrerelease.set(QString::fromStdString(m_latest_prerelease.str()));
        emit UpdateAvailable(false);
    } else {
        m_skipped_release = semver::version();
        m_skipped_prerelease = semver::version();
        m_settings.skipRelease.set("");
        m_settings.skipPrerelease.set("");
    }

    // Open a desktop web browser window if the user asked for it.
    if (choice == UpdateChoice::Download) {
        QDesktopServices::openUrl(QUrl(GITHUB_DOWNLOADS_URL));
    }
}
