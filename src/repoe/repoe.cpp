// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2025 Tom Holz

#include "repoe.h"

#include <QDir>
#include <QFile>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSaveFile>
#include <QString>

#include <algorithm>
#include <array>

#include "gamedata.h"
#include "pseudomods.h"
#include "replytimeout.h"
#include "util/fatalerror.h"
#include "util/networkmanager.h"
#include "util/programstate.h"
#include "util/spdlog_qt.h" // IWYU pragma: keep

// The files both games' exports have, under the same names. A file added here
// is missing from every installation older than it: the first start after the
// upgrade then downloads every file again, whatever the version
// (OnVersionReceived), and until that has succeeded the game data is built
// without the file. mods.min.json is 23 MB for Path of Exile 1, 1.6 MB as
// served compressed (#551).
constexpr std::array REPOE_FILES = {"item_classes.min.json", "base_items.min.json", "mods.min.json"};

// Appended to a file's name while its download waits to be moved into place.
constexpr const char *PART_SUFFIX = ".part";

struct RePoE::Source
{
    QString url;
    QString folder; // under the data directory
    // The stat translations, which the two exports name differently, the
    // main one first.
    QStringList stat_translations;
    // The legacy reference dataset the application carries for the game
    // (#840), in its resources; empty for a game that has none.
    QString legacy_reference;
};

// Path of Exile 1's files stay in the directory they have always been in:
// an installation goes on using them, and so does an older version started
// on the same data.
const RePoE::Source &RePoE::SourceOf(poe::Game game)
{
    static const Source poe1{.url = "https://repoe-fork.github.io",
                             .folder = "repoe",
                             .stat_translations = {"stat_translations.min.json",
                                                   "stat_translations/necropolis.min.json"},
                             .legacy_reference = LegacyReference::BundledPath()};
    static const Source poe2{.url = "https://repoe-fork.github.io/poe2",
                             .folder = "repoe/poe2",
                             .stat_translations = {"stat_translations/stat_descriptions.min.json"},
                             .legacy_reference = {}};
    switch (game) {
    case poe::Game::PathOfExile1:
        return poe1;
    case poe::Game::PathOfExile2:
        return poe2;
    }
    FatalError("RePoE: no game data source for this game");
}

namespace {

    // Whether game data is good enough to replace what is saved, or to start
    // on without asking for better. An export has gone out with every stat
    // translation empty, and was filled later under the same version (#644).
    bool IsUsable(const GameData &data)
    {
        return data.errors().isEmpty() && data.NamesMods();
    }

} // namespace

RePoE::RePoE(NetworkManager &network_manager)
    : m_network_manager(network_manager)
{
    spdlog::trace("RePoE::RePoE() entered");
}

void RePoE::Init(const QString &data_dir, poe::Game game)
{
    if (IsInitialized()) {
        spdlog::info("RePoE is already initialized.");
        return;
    }

    m_data_dir = data_dir;
    m_source = &SourceOf(game);
    spdlog::info("Initializing RePoE from {}", m_source->url);

    if (HaveCompleteExport()) {
        if (auto saved = Build(); IsUsable(*saved)) {
            Finish(std::move(saved));
        }
    }

    emit StatusUpdate(ProgramState::Initializing, "Waiting for RePoE version.");

    const QString url = m_source->url + "/version.txt";

    // We start be requesting the current version from Github to see if we need to update.
    spdlog::debug("RePoE: requesting version.txt");
    QNetworkReply *reply = m_network_manager.get(MakeRequest(url));
    connect(reply, &QNetworkReply::finished, this, &RePoE::OnVersionReceived);
}

QNetworkRequest RePoE::MakeRequest(const QString &url)
{
    QNetworkRequest request{QUrl(url)};
    // Without a transfer timeout an unresponsive host would hold item
    // loading, which waits for finished(), indefinitely (#261).
    request.setTransferTimeout(kPoeApiTimeout);
    return request;
}

bool RePoE::ReplySucceeded(QNetworkReply *reply, const QString &what, QString &reason)
{
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (reply->error() != QNetworkReply::NoError) {
        reason = QString("error requesting %1: HTTP %2: %3")
                     .arg(what, QString::number(status), reply->errorString());
        return false;
    }
    if ((status < 200) || (status > 299)) {
        reason = QString("error requesting %1: HTTP %2").arg(what, QString::number(status));
        return false;
    }
    return true;
}

void RePoE::OnVersionReceived()
{
    QNetworkReply *reply = qobject_cast<QNetworkReply *>(QObject::sender());
    reply->deleteLater();

    QString reason;
    if (!ReplySucceeded(reply, "version.txt", reason)) {
        FinishWithLocalFiles(reason);
        return;
    }
    spdlog::debug("RePoE: received version.txt");

    // Grab the version from the reply.
    m_remote_version = reply->readAll();
    const QString remote_version = QString::fromUtf8(m_remote_version);
    spdlog::debug("RePoE: remote version is {}", remote_version);

    if (!QDir().mkpath(LocalPath("stat_translations"))) {
        FinishWithLocalFiles("cannot create the repoe directory");
        return;
    }

    // Saved files that are not usable are asked for again, whatever their
    // version.
    bool update = !IsInitialized();

    QFile version_file(LocalPath("version.txt"));
    if (version_file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        QTextStream in(&version_file);
        const QString local_version = in.readAll();
        version_file.close();
        spdlog::debug("RePoE: local version is {}", local_version);
        if (local_version != remote_version) {
            update = true;
        }
    } else {
        spdlog::debug("RePoE: no local version");
        update = true;
    }

    if (update) {
        BeginUpdate();
    } else {
        spdlog::info("RePoE: an update is not needed");
    }
}

void RePoE::BeginUpdate()
{
    spdlog::info("RePoE: beginning update");
    emit StatusUpdate(ProgramState::Initializing, "Waiting for RePoE item classes.");

    m_needed_files = Filenames();
    m_downloaded_files.clear();
    RequestNextFile();
}

void RePoE::RequestNextFile()
{
    if (m_needed_files.isEmpty()) {
        InstallDownloads();

    } else {
        const QString &filename = m_needed_files.constLast();
        emit StatusUpdate(ProgramState::Initializing, "Waiting for RePoE file: " + filename);

        spdlog::debug("RePoE: requesting {}", filename);
        const QString url = m_source->url + "/" + filename;
        QNetworkReply *reply = m_network_manager.get(MakeRequest(url));
        connect(reply, &QNetworkReply::finished, this, &RePoE::OnFileReceived);
    }
}

void RePoE::OnFileReceived()
{
    const QString filename = m_needed_files.takeLast();

    QNetworkReply *reply = qobject_cast<QNetworkReply *>(QObject::sender());
    reply->deleteLater();

    QString reason;
    if (!ReplySucceeded(reply, filename, reason)) {
        DiscardDownloads();
        FinishWithLocalFiles(reason);
        return;
    }

    // Each download lands beside its destination under a temporary name;
    // nothing replaces a current file until every download has succeeded.
    const QString partfile = LocalPath(filename) + PART_SUFFIX;
    const QByteArray data = reply->readAll();

    QFile file(partfile);
    if (!file.open(QIODevice::WriteOnly) || (file.write(data) < 0)) {
        const QString error = file.errorString();
        file.close();
        QFile::remove(partfile);
        DiscardDownloads();
        FinishWithLocalFiles(QString("cannot write %1: %2").arg(partfile, error));
        return;
    }
    file.close();
    m_downloaded_files.push_back(filename);

    RequestNextFile();
}

void RePoE::DiscardDownloads()
{
    for (const auto &filename : m_downloaded_files) {
        QFile::remove(LocalPath(filename) + PART_SUFFIX);
    }
    m_downloaded_files.clear();
    m_needed_files.clear();
}

void RePoE::InstallDownloads()
{
    auto downloaded = Build(PART_SUFFIX);
    const bool usable = IsUsable(*downloaded);
    if (!usable) {
        // It never replaces files that name mods, and its version is not
        // recorded, so the next start asks again.
        spdlog::warn("RePoE: version {} of the game data cannot be read or names no mods, so it "
                     "is not recorded as current; the next start asks again",
                     QString::fromUtf8(m_remote_version));
        if (IsInitialized()) {
            for (const QString &error : downloaded->errors()) {
                spdlog::warn("{}", error);
            }
            DiscardDownloads();
            return;
        }
        if (auto local = Build(); local->NamesMods()) {
            spdlog::warn("RePoE: using the local files, so game data may be stale");
            DiscardDownloads();
            Finish(std::move(local));
            return;
        }
    }

    // Move every download into place, then record the version last, so an
    // update that stops part-way is never recorded as current.
    const QString version_path = LocalPath("version.txt");
    QFile::remove(version_path);
    for (const auto &filename : m_downloaded_files) {
        const QString target = LocalPath(filename);
        const QString partfile = target + PART_SUFFIX;
        QFile::remove(target);
        if (!QFile::rename(partfile, target)) {
            DiscardDownloads();
            FinishWithLocalFiles(QString("cannot move %1 into place").arg(target));
            return;
        }
    }
    m_downloaded_files.clear();

    if (!usable) {
        Finish(std::move(downloaded));
        return;
    }
    QSaveFile version_file(version_path);
    if (!version_file.open(QIODevice::WriteOnly) || (version_file.write(m_remote_version) < 0)
        || !version_file.commit()) {
        FinishWithLocalFiles(
            QString("cannot write %1: %2").arg(version_path, version_file.errorString()));
        return;
    }
    if (IsInitialized()) {
        spdlog::warn("New game data was downloaded. Restart Acquisition to use it, so that new "
                     "items get their category and mod names.");
        emit updateInstalled();
        return;
    }
    Finish(std::move(downloaded));
}

void RePoE::FinishWithLocalFiles(const QString &reason)
{
    spdlog::warn("RePoE: {}; using the local files, so game data may be stale or missing", reason);
    if (!IsInitialized()) {
        Finish(Build());
    }
}

std::shared_ptr<const GameData> RePoE::Build(const QString &suffix)
{
    emit StatusUpdate(ProgramState::Initializing,
                      "RePoE updating item classes, base types, and mods");

    GameDataFiles files{.item_classes = ReadFile("item_classes.min.json" + suffix),
                        .base_items = ReadFile("base_items.min.json" + suffix),
                        .stat_translations = {},
                        .mods = ReadFile("mods.min.json" + suffix),
                        .legacy_reference = {}};
    // Carried in the application, so the same for the saved files and for a
    // download.
    if (QFile bundled{m_source->legacy_reference};
        !m_source->legacy_reference.isEmpty() && bundled.open(QIODevice::ReadOnly)) {
        files.legacy_reference = bundled.readAll();
    }
    for (const auto &filename : m_source->stat_translations) {
        files.stat_translations.push_back(ReadFile(filename + suffix));
    }
    return GameData::Build(files);
}

void RePoE::Finish(std::shared_ptr<const GameData> data)
{
    for (const QString &error : data->errors()) {
        spdlog::error("{}", error);
    }
    for (const auto &[name, pseudo_mod] : PseudoModManager::SUMMING_MODS) {
        for (const SummedMod &summed : pseudo_mod.sums) {
            if (!data->IsModName(summed.mod)) {
                spdlog::debug("Pseudo-mod {} sums {}, which no stat translation names",
                              name,
                              summed.mod);
            }
        }
    }

    spdlog::info("RePoE: the game data is loaded");
    m_game_data = std::move(data);
    emit finished();
}

QStringList RePoE::Filenames() const
{
    return QStringList(REPOE_FILES.begin(), REPOE_FILES.end()) + m_source->stat_translations;
}

bool RePoE::HaveCompleteExport() const
{
    return QFile::exists(LocalPath("version.txt"))
           && std::ranges::all_of(Filenames(), [this](const QString &filename) {
                  return QFile::exists(LocalPath(filename));
              });
}

QString RePoE::LocalPath(const QString &filename) const
{
    return m_data_dir + "/" + m_source->folder + "/" + filename;
}

QByteArray RePoE::ReadFile(const QString &filename)
{
    const QString filepath = LocalPath(filename);
    QFile file(filepath);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        spdlog::error("RePoE: cannot open file for reading: {}", filepath);
        return QByteArray();
    } else {
        const QByteArray data = file.readAll();
        return data;
    }
}
