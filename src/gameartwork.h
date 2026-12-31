// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QByteArray>
#include <QDir>
#include <QImage>
#include <QObject>
#include <QString>
#include <QUrl>

#include <QCoroTask>

#include <expected>
#include <map>

class NetworkManager;

// The game's own artwork for the item tooltip, which the user can download
// in place of the images the application carries (#982). It is fetched from
// ggpk.exposed, a community service that serves the game's files, and only
// when the user asks.
//
// The tooltip names an image "art:<file>", a Qt search path: the file is
// the downloaded one if it is there, else the application's own. So the
// artwork is in use exactly when its folder is there. A downloaded image
// has the size of the one it stands in for.
class GameArtwork : public QObject
{
    Q_OBJECT
public:
    GameArtwork(NetworkManager &network_manager, const QDir &data_dir);
    bool installed() const { return QDir(m_folder).exists(); }
    // Downloads every image, and puts them in place of those downloaded
    // before only once all are there. Does nothing while a download runs.
    void download();
    // Whether nothing is left of the downloaded artwork.
    bool remove();
signals:
    // A download has ended; `problem` is empty where the artwork is installed.
    void finished(const QString &problem);

private:
    using Images = std::map<QString, QImage>;

    QCoro::Task<> run();
    QCoro::Task<std::expected<Images, QString>> fetchImages();
    QCoro::Task<std::expected<QByteArray, QString>> fetch(QUrl url);
    std::expected<void, QString> install(const Images &images);

    NetworkManager &m_network_manager;
    const QString m_folder;
    bool m_running{false};
    QCoro::Task<> m_task;
};
