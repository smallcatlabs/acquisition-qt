// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2025 Tom Holz

#pragma once

#include <QByteArray>
#include <QObject>
#include <QString>
#include <QStringList>

#include <memory>

#include "poe/realm.h"

class QNetworkReply;
class QNetworkRequest;

class GameData;
class NetworkManager;
enum class ProgramState;

class RePoE : public QObject
{
    Q_OBJECT
public:
    explicit RePoE(NetworkManager &network_manager);
    // Loads the game data of one game: its export is downloaded from its own
    // address and kept in its own directory, with a version of its own.
    //
    // Files saved by an earlier start are used at once, before Init returns,
    // and a newer export is installed for the next start (ruled in #644).
    // Without usable ones the export is downloaded first. The game data
    // never changes once it is there.
    void Init(const QString &data_dir, poe::Game game);
    // The game data, once finished() is emitted; null before. It holds
    // whatever could be loaded, fresh or local, and its tables may be empty
    // if neither was available.
    std::shared_ptr<const GameData> game_data() const { return m_game_data; }
    bool IsInitialized() const { return m_game_data != nullptr; }
signals:
    void StatusUpdate(ProgramState state, const QString &status);
    // Emitted exactly once per Init, whether or not the update succeeded.
    void finished();
    // A newer export was installed while the session runs on the saved one:
    // the next start uses it. After finished(), at most once per Init.
    void updateInstalled();

private:
    // Where one game's export is, and where it is kept (repoe.cpp).
    struct Source;
    static const Source &SourceOf(poe::Game game);

    static QNetworkRequest MakeRequest(const QString &url);
    static bool ReplySucceeded(QNetworkReply *reply, const QString &what, QString &reason);
    void OnVersionReceived(QNetworkReply *reply);
    void BeginUpdate();
    void RequestNextFile();
    void OnFileReceived(QNetworkReply *reply);
    void DiscardDownloads();
    void InstallDownloads();
    void FinishWithLocalFiles(const QString &reason);
    void Finish(std::shared_ptr<const GameData> data);
    // Whether every file is saved, and the version, which is recorded last:
    // without it the files can be of two exports.
    bool HaveCompleteExport() const;
    // Builds the game data from the files on disk: those in use, or with
    // PART_SUFFIX those just downloaded.
    std::shared_ptr<const GameData> Build(const QString &suffix = {});
    QByteArray ReadFile(const QString &filename);
    // The files of the game's export, by their names there.
    QStringList Filenames() const;
    // Where a file of the export is kept.
    QString LocalPath(const QString &filename) const;

    std::shared_ptr<const GameData> m_game_data;
    NetworkManager &m_network_manager;
    QString m_data_dir;
    const Source *m_source{nullptr}; // set by Init
    QStringList m_needed_files;
    QStringList m_downloaded_files;
    QByteArray m_remote_version;
};
