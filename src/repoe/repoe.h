// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2025 Tom Holz

#pragma once

#include <QByteArray>
#include <QObject>
#include <QString>
#include <QStringList>

#include <memory>
#include <vector>

class QNetworkReply;
class QNetworkRequest;

class GameData;
class NetworkManager;
enum class ProgramState;

class RePoE : public QObject
{
    Q_OBJECT
public:
    RePoE(NetworkManager &network_manager);
    void Init(const QString &data_dir);
    // The game data, once Init has emitted finished(); null before. It holds
    // whatever could be loaded, fresh or local, and its tables may be empty
    // if neither was available.
    std::shared_ptr<const GameData> game_data() const { return m_game_data; }
    bool IsInitialized() const { return m_game_data != nullptr; }
signals:
    void StatusUpdate(ProgramState state, const QString &status);
    // Emitted exactly once per Init, whether or not the update succeeded.
    void finished();
public slots:
    void OnVersionReceived();
    void OnFileReceived();

private:
    static QNetworkRequest MakeRequest(const QString &url);
    static bool ReplySucceeded(QNetworkReply *reply, const QString &what, QString &reason);
    void BeginUpdate();
    void RequestNextFile();
    void DiscardDownloads();
    void InstallDownloads();
    void FinishWithLocalFiles(const QString &reason);
    void Finish(std::shared_ptr<const GameData> data);
    // Builds the game data from the files on disk: those in use, or with
    // PART_SUFFIX those just downloaded.
    std::shared_ptr<const GameData> Build(const QString &suffix = {});
    QByteArray ReadFile(const QString &filename);

    std::shared_ptr<const GameData> m_game_data;
    NetworkManager &m_network_manager;
    QString m_data_dir;
    std::vector<QString> m_needed_files;
    std::vector<QString> m_downloaded_files;
    QByteArray m_remote_version;
};
